#include "matchfallthrough.h"
#include "match.h"
#include "../pass/expr.h"
#include "../type/alias.h"
#include "../type/matchtype.h"
#include "../type/overlap.h"
#include "../type/subtype.h"
#include "../type/typealias.h"
#include "../type/typeparam.h"
#include "../type/viewpoint.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <string.h>

// A match can bind its operand in one case, expose it, fail and fall through
// to a later case. When the operand is ephemeral, the later case can then hold
// the same object with a capability that can't alias what the earlier case
// exposed. This check compares, for every runtime value that can take that
// path, what the earlier case exposes with what the later case uses. The rule
// is "Cross-case fallthrough on ephemeral operands" in
// design/PONY_LANGUAGE_DESIGN.md.

#define PATH_MAX_DEPTH 16
#define MAX_ALTERNATIVES 64
#define TYPES_OVERLAP_MAX_DEPTH 32
#define VIEW_SCAN_BUDGET 256
#define VIEW_SCAN_MAX_SEEN 64

typedef struct path_t
{
  size_t len;
  size_t idx[PATH_MAX_DEPTH];
} path_t;

typedef enum access_kind_t
{
  // A capture. Reachability covers the whole pattern.
  ACCESS_CAPTURE,
  // A value pattern, which passes the operand to eq(). Reachability stops at
  // the value pattern.
  ACCESS_VALUE,
  // A capture that a value pattern references. Reachability stops at the
  // value pattern.
  ACCESS_VALUE_CAPTURE
} access_kind_t;

typedef struct access_t
{
  // Where the capability lives: the capture's or value pattern's position.
  path_t cap_path;
  // The value pattern position that bounds reachability, or the capture's
  // own position for a capture.
  path_t reach_path;
  ast_t* type;
  ast_t* node;
  access_kind_t kind;
  // Exposed by a guard that references it, or by passing it to eq(), while
  // the case can still fall through.
  bool exposed;
  // access_reach's result for the operand alternative that is being checked,
  // when `reach_known` is true.
  bool reach_known;
  overlap_t reach;
} access_t;

// Whether the patterns of an exposure in one case and a use in a later case
// can share a value. This doesn't depend on the operand.
typedef struct pair_overlap_t
{
  // False until the other fields are computed.
  bool known;

  // The two patterns must be compared with the operand together: see
  // reachable_overlap.
  bool joint;

  overlap_t overlap;
} pair_overlap_t;

typedef struct access_list_t
{
  access_t* items;
  size_t count;
  size_t size;
} access_list_t;

typedef struct leaf_t
{
  path_t path;
  ast_t* type;
} leaf_t;

typedef struct leaf_list_t
{
  leaf_t* items;
  size_t count;
  size_t size;
} leaf_list_t;

static void access_push(access_list_t* list, access_t* access)
{
  if(list->count == list->size)
  {
    size_t old_size = list->size;
    list->size = (old_size == 0) ? 8 : old_size * 2;
    list->items = (access_t*)ponyint_pool_realloc_size(
      old_size * sizeof(access_t), list->size * sizeof(access_t),
      list->items);
  }

  list->items[list->count++] = *access;
}

static void access_list_free(access_list_t* list)
{
  if(list->items != NULL)
    ponyint_pool_free_size(list->size * sizeof(access_t), list->items);
}

static void leaf_push(leaf_list_t* list, path_t* path, ast_t* type)
{
  if(list->count == list->size)
  {
    size_t old_size = list->size;
    list->size = (old_size == 0) ? 8 : old_size * 2;
    list->items = (leaf_t*)ponyint_pool_realloc_size(
      old_size * sizeof(leaf_t), list->size * sizeof(leaf_t), list->items);
  }

  list->items[list->count].path = *path;
  list->items[list->count].type = type;
  list->count++;
}

static void leaf_list_free(leaf_list_t* list)
{
  if(list->items != NULL)
    ponyint_pool_free_size(list->size * sizeof(leaf_t), list->items);
}

static path_t path_child(path_t* path, size_t idx)
{
  path_t child = *path;

  // A deeper path is cut at the maximum depth. Siblings below the cut share a
  // path, so reachable_overlap() treats every cut position as reachable.
  if(child.len < PATH_MAX_DEPTH)
    child.idx[child.len++] = idx;

  return child;
}

// Whether `a` is `b` or encloses it.
static bool path_is_prefix(path_t* a, path_t* b)
{
  if(a->len > b->len)
    return false;

  for(size_t i = 0; i < a->len; i++)
  {
    if(a->idx[i] != b->idx[i])
      return false;
  }

  return true;
}

// Whether `a` comes strictly before `b` in left-to-right pattern order and
// doesn't enclose it.
static bool path_is_before(path_t* a, path_t* b)
{
  for(size_t i = 0; (i < a->len) && (i < b->len); i++)
  {
    if(a->idx[i] != b->idx[i])
      return a->idx[i] < b->idx[i];
  }

  return false;
}

static ast_t* unwrap_pattern(ast_t* pattern)
{
  while(true)
  {
    pattern = pattern_unwrap_seq(pattern);

    if((ast_id(pattern) == TK_TUPLE) && (ast_childcount(pattern) == 1))
    {
      pattern = ast_child(pattern);
      continue;
    }

    return pattern;
  }
}

static bool is_multi_tuple(ast_t* pattern)
{
  return (ast_id(pattern) == TK_TUPLE) && (ast_childcount(pattern) > 1);
}

static bool references_node(ast_t* ast, ast_t* def)
{
  switch(ast_id(ast))
  {
    case TK_LETREF:
    case TK_VARREF:
      if(ast_data(ast) == def)
        return true;
      break;

    default: {}
  }

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    if(references_node(child, def))
      return true;
  }

  return false;
}

static bool alternatives(ast_t* type, ast_t** out, size_t* count);
static bool is_bool_literal(ast_t* pattern, token_id* which);

static void push_access(access_list_t* list, path_t* cap_path,
  path_t* reach_path, ast_t* type, ast_t* node, access_kind_t kind,
  bool exposed)
{
  access_t access;
  access.cap_path = *cap_path;
  access.reach_path = *reach_path;
  access.type = type;
  access.node = node;
  access.kind = kind;
  access.exposed = exposed;
  access_push(list, &access);
}

// Each alternative of the type, with unions distributed over tuples, is a
// separate access, so each member that a value can reach is checked with the
// value's own reachability. The alternatives live in `owned`.
static void add_access(access_list_t* list, path_t* cap_path,
  path_t* reach_path, ast_t* type, ast_t* node, access_kind_t kind,
  bool exposed, ast_t* owned)
{
  ast_t* alts[MAX_ALTERNATIVES];
  size_t count = 0;

  if(!alternatives(type, alts, &count))
  {
    for(size_t i = 0; i < count; i++)
      ast_free_unattached(alts[i]);

    push_access(list, cap_path, reach_path, type, node, kind, exposed);
    return;
  }

  for(size_t i = 0; i < count; i++)
  {
    ast_append(owned, alts[i]);
    push_access(list, cap_path, reach_path, alts[i], node, kind, exposed);
  }
}

static void collect_accesses(ast_t* pattern, ast_t* type, path_t* path,
  access_list_t* list, ast_t* owned)
{
  pattern = unwrap_pattern(pattern);

  switch(ast_id(pattern))
  {
    case TK_NONE:
    case TK_DONTCAREREF:
    case TK_MATCH_DONTCARE:
      return;

    case TK_MATCH_CAPTURE:
      add_access(list, path, path, ast_type(pattern), pattern, ACCESS_CAPTURE,
        false, owned);
      return;

    case TK_TUPLE:
    {
      pony_assert(ast_id(type) == TK_TUPLETYPE);
      ast_t* p_child = ast_child(pattern);
      ast_t* t_child = ast_child(type);
      size_t i = 0;

      while((p_child != NULL) && (t_child != NULL))
      {
        path_t child_path = path_child(path, i++);
        collect_accesses(p_child, t_child, &child_path, list, owned);
        p_child = ast_sibling(p_child);
        t_child = ast_sibling(t_child);
      }

      return;
    }

    default:
      break;
  }

  // A value pattern passes the operand at this position to eq(), and may
  // reference captures from earlier positions.
  add_access(list, path, path, type, pattern, ACCESS_VALUE, true, owned);

  size_t count = list->count;

  for(size_t i = 0; i < count; i++)
  {
    access_t* access = &list->items[i];

    if((access->kind == ACCESS_CAPTURE) &&
      references_node(pattern, access->node))
    {
      access_t copy = *access;
      add_access(list, &copy.cap_path, path, copy.type, copy.node,
        ACCESS_VALUE_CAPTURE, true, owned);
    }
  }
}

// Whether every element of `pattern` after `path` is `_`.
static bool ignores_rest(ast_t* pattern, path_t* path)
{
  // At the path cut, siblings share a path.
  if(path->len >= PATH_MAX_DEPTH)
    return false;

  for(size_t i = 0; i < path->len; i++)
  {
    pattern = unwrap_pattern(pattern);
    pony_assert(is_multi_tuple(pattern));
    pattern = ast_childidx(pattern, path->idx[i]);

    for(ast_t* rest = ast_sibling(pattern); rest != NULL;
      rest = ast_sibling(rest))
    {
      if(ast_id(unwrap_pattern(rest)) != TK_DONTCAREREF)
        return false;
    }
  }

  return true;
}

// Whether a case without a guard always runs once it has passed a value that
// matches the type of `access`, a value pattern, to its eq(). That's so for a
// primitive whose eq() compares the identity, if the type is that primitive and
// the case ignores everything after it. A Bool isn't such a primitive.
static bool always_matches(access_t* access, ast_t* pattern, pass_opt_t* opt)
{
  pony_assert(access->kind == ACCESS_VALUE);
  token_id literal;

  return !is_bool_literal(access->node, &literal) &&
    case_expr_matches_type_alone(opt, access->node) &&
    is_subtype_ignore_cap(access->type, ast_type(access->node), NULL, opt) &&
    ignores_rest(pattern, &access->reach_path);
}

// Drop the exposures of a case without a guard that the case can't fall through
// after. A value pattern exposes the captures that it names to every value that
// it's compared with. So that ends only if the case always runs for each
// alternative of what the eq() takes.
static void drop_final_exposures(access_list_t* list, ast_t* pattern,
  pass_opt_t* opt)
{
  for(size_t i = 0; i < list->count; i++)
  {
    access_t* access = &list->items[i];

    if(access->kind != ACCESS_VALUE_CAPTURE)
      continue;

    bool always = true;

    for(size_t j = 0; always && (j < list->count); j++)
    {
      access_t* value = &list->items[j];

      if((value->kind == ACCESS_VALUE) &&
        (value->reach_path.len == access->reach_path.len) &&
        path_is_prefix(&value->reach_path, &access->reach_path))
        always = always_matches(value, pattern, opt);
    }

    access->exposed = !always;
  }

  for(size_t i = 0; i < list->count; i++)
  {
    access_t* access = &list->items[i];

    if((access->kind == ACCESS_VALUE) && always_matches(access, pattern, opt))
      access->exposed = false;
  }
}

static void case_accesses(ast_t* the_case, access_list_t* list, ast_t* owned,
  pass_opt_t* opt)
{
  AST_GET_CHILDREN(the_case, pattern, guard, body);
  path_t root;
  root.len = 0;
  collect_accesses(pattern, ast_type(the_case), &root, list, owned);

  if(ast_id(guard) == TK_NONE)
  {
    drop_final_exposures(list, pattern, opt);
    return;
  }

  for(size_t i = 0; i < list->count; i++)
  {
    access_t* access = &list->items[i];

    if((access->kind == ACCESS_CAPTURE) &&
      references_node(guard, access->node))
      access->exposed = true;
  }
}

// Distribute unions over tuples, after unfolding aliases, into a list of
// alternatives. Each alternative is a new tree. Returns false when
// there are too many; `out` may then hold alternatives the caller must free.
static bool alternatives(ast_t* type, ast_t** out, size_t* count)
{
  switch(ast_id(type))
  {
    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        break;

      bool ok = alternatives(unfolded, out, count);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_UNIONTYPE:
    {
      for(ast_t* member = ast_child(type); member != NULL;
        member = ast_sibling(member))
      {
        if(!alternatives(member, out, count))
          return false;
      }

      return true;
    }

    case TK_TUPLETYPE:
    {
      // Cartesian product of each element's alternatives.
      ast_t* partial[MAX_ALTERNATIVES];
      size_t partial_count = 1;
      partial[0] = ast_from(type, TK_TUPLETYPE);

      for(ast_t* elem = ast_child(type); elem != NULL; elem = ast_sibling(elem))
      {
        ast_t* elem_alts[MAX_ALTERNATIVES];
        size_t elem_count = 0;
        bool ok = alternatives(elem, elem_alts, &elem_count);

        if(!ok || ((partial_count * elem_count) > MAX_ALTERNATIVES))
        {
          for(size_t i = 0; i < partial_count; i++)
            ast_free_unattached(partial[i]);

          for(size_t i = 0; i < elem_count; i++)
            ast_free_unattached(elem_alts[i]);

          return false;
        }

        ast_t* next[MAX_ALTERNATIVES];
        size_t next_count = 0;

        for(size_t i = 0; i < partial_count; i++)
        {
          for(size_t j = 0; j < elem_count; j++)
          {
            ast_t* t = ast_dup(partial[i]);
            ast_append(t, elem_alts[j]);
            next[next_count++] = t;
          }

          ast_free_unattached(partial[i]);
        }

        for(size_t j = 0; j < elem_count; j++)
          ast_free_unattached(elem_alts[j]);

        memcpy(partial, next, next_count * sizeof(ast_t*));
        partial_count = next_count;
      }

      if((*count + partial_count) > MAX_ALTERNATIVES)
      {
        for(size_t i = 0; i < partial_count; i++)
          ast_free_unattached(partial[i]);

        return false;
      }

      for(size_t i = 0; i < partial_count; i++)
        out[(*count)++] = partial[i];

      return true;
    }

    default:
      break;
  }

  if(*count >= MAX_ALTERNATIVES)
    return false;

  out[(*count)++] = ast_dup(type);
  return true;
}

// Whether a type has an ephemeral component whose capability changes when it
// is aliased: an iso^ or trn^, or a type parameter or viewpoint-adapted type
// that can be one. Containers stay here because
// viewpoint_left_is_ephemeral_isolated does not traverse TK_TUPLETYPE.
static bool has_ephemeral_iso_or_trn(ast_t* type, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    case TK_ARROW:
      return viewpoint_left_is_ephemeral_isolated(type, NULL, opt);

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    {
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(has_ephemeral_iso_or_trn(child, opt))
          return true;
      }

      return false;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return false;

      bool result = has_ephemeral_iso_or_trn(unfolded, opt);
      ast_free_unattached(unfolded);
      return result;
    }

    default:
      return false;
  }
}

// Positions in an operand alternative that are ephemeral iso or trn.
//
// check_isect_types rejects an intersection with a tuple member, but the check
// goes on after that error. The positions of such a type are those of its tuple
// members. Every value of the intersection is a value of each tuple member.
// is_isect_match_x in type/matchtype.c accepts a case only when every member of
// an operand intersection accepts it, so no case binds an element beyond what
// the tuple member's element type allows. If it accepted a case that only
// another member accepts, a later case could bind as iso an element that an
// earlier case exposed.
static void ephemeral_positions(ast_t* type, path_t* path,
  leaf_list_t* out, pass_opt_t* opt)
{
  if(ast_id(type) == TK_ISECTTYPE)
  {
    bool has_tuple = false;

    for(ast_t* member = ast_child(type); member != NULL;
      member = ast_sibling(member))
    {
      if(ast_id(member) == TK_TUPLETYPE)
      {
        ephemeral_positions(member, path, out, opt);
        has_tuple = true;
      }
    }

    if(has_tuple)
      return;
  }

  if(ast_id(type) == TK_TUPLETYPE)
  {
    size_t i = 0;

    for(ast_t* elem = ast_child(type); elem != NULL; elem = ast_sibling(elem))
    {
      path_t child = path_child(path, i++);
      ephemeral_positions(elem, &child, out, opt);
    }

    return;
  }

  if(has_ephemeral_iso_or_trn(type, opt))
    leaf_push(out, path, type);
}

// Leaves of a type: its tuple elements, recursively, after unfolding aliases.
// Unfolded types are kept in `owned` so they live as long as the leaves.
static void type_leaves(ast_t* type, path_t* path, leaf_list_t* out,
  ast_t* owned)
{
  switch(ast_id(type))
  {
    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        break;

      ast_append(owned, unfolded);
      ast_t* kept = ast_childlast(owned);
      ast_free_unattached(unfolded);
      type_leaves(kept, path, out, owned);
      return;
    }

    case TK_TUPLETYPE:
    {
      size_t i = 0;

      for(ast_t* elem = ast_child(type); elem != NULL; elem = ast_sibling(elem))
      {
        path_t child = path_child(path, i++);
        type_leaves(elem, &child, out, owned);
      }

      return;
    }

    case TK_UNIONTYPE:
    {
      // A union with a tuple member is split, so that the tuple's elements
      // are compared at their own positions.
      bool has_tuple = false;

      for(ast_t* member = ast_child(type); member != NULL;
        member = ast_sibling(member))
      {
        if(ast_id(member) == TK_TUPLETYPE)
          has_tuple = true;
      }

      if(!has_tuple)
        break;

      for(ast_t* member = ast_child(type); member != NULL;
        member = ast_sibling(member))
        type_leaves(member, path, out, owned);

      return;
    }

    default:
      break;
  }

  leaf_push(out, path, type);
}

// Whether a leaf is at, below or above an ephemeral operand position. A leaf
// above the position isn't a tuple type, so its capability covers every
// element below it.
static bool leaf_touches(leaf_t* leaf, path_t* position)
{
  return path_is_prefix(position, &leaf->path) ||
    path_is_prefix(&leaf->path, position);
}

static bool is_bool_literal(ast_t* pattern, token_id* which)
{
  ast_t* value = pattern_value(unwrap_pattern(pattern));

  if((ast_id(value) == TK_TRUE) || (ast_id(value) == TK_FALSE))
  {
    *which = ast_id(value);
    return true;
  }

  return false;
}

typedef struct view_scan_t
{
  ast_t* seen_tp[VIEW_SCAN_MAX_SEEN];
  size_t seen_tp_len;
  ast_t* seen_alias[TYPES_OVERLAP_MAX_DEPTH];
  bool seen_alias_in_arg[TYPES_OVERLAP_MAX_DEPTH];
  size_t seen_alias_len;
  size_t budget;
} view_scan_t;

typedef enum overlap_mode_t
{
  OVERLAP_REACHABILITY,
  OVERLAP_CAPTURE
} overlap_mode_t;

static bool type_has_unreified_view_scan(ast_t* type, view_scan_t* scan,
  bool in_typearg)
{
  if(scan->budget == 0)
    return true;

  scan->budget--;

  switch(ast_id(type))
  {
    case TK_TYPEALIASREF:
    {
      ast_t* typeargs = ast_childidx(type, 1);

      if(ast_id(typeargs) == TK_TYPEARGS)
      {
        for(ast_t* arg = ast_child(typeargs); arg != NULL;
          arg = ast_sibling(arg))
        {
          if(type_has_unreified_view_scan(arg, scan, true))
            return true;
        }
      }

      ast_t* def = (ast_t*)ast_data(type);

      for(size_t i = 0; i < scan->seen_alias_len; i++)
      {
        if((scan->seen_alias[i] == def) &&
          (scan->seen_alias_in_arg[i] || !in_typearg))
          return false;
      }

      if(scan->seen_alias_len >= TYPES_OVERLAP_MAX_DEPTH)
        return true;

      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return true;

      size_t slot = scan->seen_alias_len++;
      scan->seen_alias[slot] = def;
      scan->seen_alias_in_arg[slot] = in_typearg;
      bool r = type_has_unreified_view_scan(unfolded, scan, in_typearg);
      scan->seen_alias_len--;
      ast_free_unattached(unfolded);
      return r;
    }

    case TK_ARROW:
      if(in_typearg)
        return true;

      return type_has_unreified_view_scan(ast_childidx(type, 1), scan, false);

    case TK_TYPEPARAMREF:
    {
      if(!in_typearg)
        return false;

      ast_t* def = (ast_t*)ast_data(type);

      for(size_t i = 0; i < scan->seen_tp_len; i++)
      {
        if(scan->seen_tp[i] == def)
          return false;
      }

      if(scan->seen_tp_len >= VIEW_SCAN_MAX_SEEN)
        return true;

      scan->seen_tp[scan->seen_tp_len++] = def;
      ast_t* constraint = typeparam_constraint(type);

      if(constraint == NULL)
        return false;

      if(type_contains_thistype(constraint))
        return true;

      return type_has_unreified_view_scan(constraint, scan, true);
    }

    case TK_NOMINAL:
    {
      ast_t* typeargs = ast_childidx(type, 2);

      if(ast_id(typeargs) != TK_TYPEARGS)
        return false;

      for(ast_t* arg = ast_child(typeargs); arg != NULL;
        arg = ast_sibling(arg))
      {
        if(type_has_unreified_view_scan(arg, scan, true))
          return true;
      }

      return false;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    {
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(type_has_unreified_view_scan(child, scan, in_typearg))
          return true;
      }

      return false;
    }

    default:
      return false;
  }
}

static bool type_has_unreified_typearg_view(ast_t* type)
{
  view_scan_t scan;
  scan.seen_tp_len = 0;
  scan.seen_alias_len = 0;
  scan.budget = VIEW_SCAN_BUDGET;
  return type_has_unreified_view_scan(type, &scan, false);
}

// Combines the results for types of which a value has any one: the members
// of a union, or the instances of a `this->` split. One that can overlap
// makes the whole overlap, and one that stopped before it decided leaves the
// whole undecided unless another can overlap.
static overlap_t overlap_any(overlap_t acc, overlap_t r)
{
  if((acc == OVERLAP_MAYBE) || (r == OVERLAP_MAYBE))
    return OVERLAP_MAYBE;

  if((acc == OVERLAP_INDETERMINATE) || (r == OVERLAP_INDETERMINATE))
    return OVERLAP_INDETERMINATE;

  return OVERLAP_NO;
}

// Combines the results for parts that a value must match together: the
// members of an intersection, or the elements of a tuple. One proof that a
// part can't overlap proves the whole can't.
static overlap_t overlap_all(overlap_t acc, overlap_t r)
{
  if((acc == OVERLAP_NO) || (r == OVERLAP_NO))
    return OVERLAP_NO;

  if((acc == OVERLAP_INDETERMINATE) || (r == OVERLAP_INDETERMINATE))
    return OVERLAP_INDETERMINATE;

  return OVERLAP_MAYBE;
}

// Whether `operand` and `pattern` can share a runtime type, ignoring
// top-level capabilities. OVERLAP_NO is a proof that they can't,
// OVERLAP_INDETERMINATE means a check stopped before it decided, and
// OVERLAP_MAYBE means no proof was found. Under OVERLAP_REACHABILITY, the
// relation is symmetric (used for cross-case fallthrough reachability): two
// same-arity tuples are disjoint if any element pair is disjoint, and a top
// type and a tuple are disjoint if any element can't match the top type (such
// as a class marked \nosupertype\). Under OVERLAP_CAPTURE, `operand` and
// `pattern` are asymmetric (used for capture soundness): recursive calls must
// preserve `(operand, pattern)` order, same-arity tuples give OVERLAP_MAYBE (a
// later element must not exempt an earlier binding), and so does a top-type
// `operand` against a tuple `pattern`.
static overlap_t types_overlap_depth(ast_t* operand, ast_t* pattern,
  pass_opt_t* opt, size_t depth, overlap_mode_t mode)
{
  if((operand == NULL) || (pattern == NULL) ||
    (ast_id(operand) == TK_DONTCARETYPE) ||
    (ast_id(pattern) == TK_DONTCARETYPE))
    return OVERLAP_MAYBE;

  if(depth >= TYPES_OVERLAP_MAX_DEPTH)
    return OVERLAP_INDETERMINATE;

  if(ast_id(operand) == TK_ARROW)
    return types_overlap_depth(ast_childidx(operand, 1), pattern, opt,
      depth + 1, mode);

  if(ast_id(pattern) == TK_ARROW)
    return types_overlap_depth(operand, ast_childidx(pattern, 1), opt,
      depth + 1, mode);

  if(ast_id(operand) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(operand);
    if(unfolded == NULL)
      return OVERLAP_MAYBE;

    overlap_t r = types_overlap_depth(unfolded, pattern, opt, depth + 1,
      mode);
    ast_free_unattached(unfolded);
    return r;
  }

  if(ast_id(pattern) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(pattern);
    if(unfolded == NULL)
      return OVERLAP_MAYBE;

    overlap_t r = types_overlap_depth(operand, unfolded, opt, depth + 1,
      mode);
    ast_free_unattached(unfolded);
    return r;
  }

  if(ast_id(operand) == TK_UNIONTYPE)
  {
    overlap_t acc = OVERLAP_NO;

    for(ast_t* child = ast_child(operand);
      (child != NULL) && (acc != OVERLAP_MAYBE); child = ast_sibling(child))
    {
      acc = overlap_any(acc, types_overlap_depth(child, pattern, opt,
        depth + 1, mode));
    }

    return acc;
  }

  if(ast_id(pattern) == TK_UNIONTYPE)
  {
    overlap_t acc = OVERLAP_NO;

    for(ast_t* child = ast_child(pattern);
      (child != NULL) && (acc != OVERLAP_MAYBE); child = ast_sibling(child))
    {
      acc = overlap_any(acc, types_overlap_depth(operand, child, opt,
        depth + 1, mode));
    }

    return acc;
  }

  if(ast_id(operand) == TK_ISECTTYPE)
  {
    overlap_t acc = OVERLAP_MAYBE;

    for(ast_t* child = ast_child(operand);
      (child != NULL) && (acc != OVERLAP_NO); child = ast_sibling(child))
    {
      acc = overlap_all(acc, types_overlap_depth(child, pattern, opt,
        depth + 1, mode));
    }

    return acc;
  }

  if(ast_id(pattern) == TK_ISECTTYPE)
  {
    overlap_t acc = OVERLAP_MAYBE;

    for(ast_t* child = ast_child(pattern);
      (child != NULL) && (acc != OVERLAP_NO); child = ast_sibling(child))
    {
      acc = overlap_all(acc, types_overlap_depth(operand, child, opt,
        depth + 1, mode));
    }

    return acc;
  }

  if((ast_id(operand) == TK_TUPLETYPE) && (ast_id(pattern) == TK_TUPLETYPE))
  {
    if(ast_childcount(operand) != ast_childcount(pattern))
      return OVERLAP_NO;

    // For a capture, a later tuple element must not exempt an
    // earlier element that binds before the later element is checked.
    if(mode == OVERLAP_CAPTURE)
      return OVERLAP_MAYBE;

    overlap_t acc = OVERLAP_MAYBE;
    ast_t* oc = ast_child(operand);
    ast_t* pc = ast_child(pattern);

    while((oc != NULL) && (acc != OVERLAP_NO))
    {
      acc = overlap_all(acc, types_overlap_depth(oc, pc, opt, depth + 1,
        mode));
      oc = ast_sibling(oc);
      pc = ast_sibling(pc);
    }

    return acc;
  }

  if((ast_id(operand) == TK_NOMINAL) && is_top_type(operand, true, opt) &&
    (ast_id(pattern) == TK_TUPLETYPE))
  {
    if(mode == OVERLAP_CAPTURE)
      return OVERLAP_MAYBE;

    overlap_t acc = OVERLAP_MAYBE;

    for(ast_t* child = ast_child(pattern);
      (child != NULL) && (acc != OVERLAP_NO); child = ast_sibling(child))
    {
      acc = overlap_all(acc, types_overlap_depth(operand, child, opt,
        depth + 1, mode));
    }

    return acc;
  }

  if((ast_id(pattern) == TK_NOMINAL) && is_top_type(pattern, true, opt) &&
    (ast_id(operand) == TK_TUPLETYPE))
  {
    overlap_t acc = OVERLAP_MAYBE;

    for(ast_t* child = ast_child(operand);
      (child != NULL) && (acc != OVERLAP_NO); child = ast_sibling(child))
    {
      acc = overlap_all(acc, types_overlap_depth(child, pattern, opt,
        depth + 1, mode));
    }

    return acc;
  }

  if((ast_id(operand) == TK_TYPEPARAMREF) &&
    (ast_id(pattern) == TK_TYPEPARAMREF) &&
    (typeparam_root((ast_t*)ast_data(operand)) ==
      typeparam_root((ast_t*)ast_data(pattern))))
    return OVERLAP_MAYBE;

  if(ast_id(operand) == TK_TYPEPARAMREF)
  {
    ast_t* upper = typeparam_upper(operand, opt);
    if(upper == NULL)
      return OVERLAP_MAYBE;

    overlap_t r = types_overlap_depth(upper, pattern, opt, depth + 1, mode);
    ast_free_unattached(upper);
    return r;
  }

  if(ast_id(pattern) == TK_TYPEPARAMREF)
  {
    ast_t* upper = typeparam_upper(pattern, opt);
    if(upper == NULL)
      return OVERLAP_MAYBE;

    overlap_t r = types_overlap_depth(operand, upper, opt, depth + 1, mode);
    ast_free_unattached(upper);
    return r;
  }

  if(is_distinct_concrete_nominal(operand, pattern))
    return OVERLAP_NO;

  if(type_contains_thistype(operand) || type_contains_thistype(pattern))
  {
    ast_t* pair = ast_from(operand, TK_TUPLETYPE);
    ast_append(pair, ast_dup(operand));
    ast_append(pair, ast_dup(pattern));
    ast_t* split = viewpoint_reifythis(pair, opt);
    ast_free_unattached(pair);
    pony_assert(split != NULL);

    overlap_t acc = OVERLAP_NO;

    for(ast_t* inst = ast_child(split);
      (inst != NULL) && (acc != OVERLAP_MAYBE); inst = ast_sibling(inst))
    {
      acc = overlap_any(acc, types_overlap_depth(ast_child(inst),
        ast_childidx(inst, 1), opt, depth + 1, mode));
    }

    ast_free_unattached(split);
    return acc;
  }

  if(type_has_unreified_typearg_view(operand) ||
    type_has_unreified_typearg_view(pattern))
    return OVERLAP_MAYBE;

  return could_overlap(operand, pattern, opt);
}

static overlap_t match_types_overlap_sym(ast_t* a, ast_t* b, pass_opt_t* opt)
{
  return types_overlap_depth(a, b, opt, 0, OVERLAP_REACHABILITY);
}

overlap_t match_types_overlap(ast_t* operand, ast_t* pattern, pass_opt_t* opt)
{
  return types_overlap_depth(operand, pattern, opt, 0, OVERLAP_CAPTURE);
}

typedef struct side_t
{
  // Reachability stops at this position when `limited`.
  bool limited;
  path_t limit;
  // The access's own type at its position: one member when the pattern's
  // type there is a union.
  path_t at;
  ast_t* type;
} side_t;

typedef enum
{
  CONSTRAINT_NONE,
  CONSTRAINT_STRUCTURE,
  CONSTRAINT_VALUE_TYPE,
  CONSTRAINT_FULL
} constraint_t;

static constraint_t side_constraint(side_t* side, path_t* path)
{
  if(!side->limited)
    return CONSTRAINT_FULL;

  if(path_is_prefix(path, &side->limit))
  {
    if(path->len == side->limit.len)
      return CONSTRAINT_VALUE_TYPE;

    return CONSTRAINT_STRUCTURE;
  }

  if(path_is_before(path, &side->limit))
    return CONSTRAINT_FULL;

  return CONSTRAINT_NONE;
}

// The type a pattern leaf requires of the value it matches. A qualifying
// primitive pattern that must fully match requires that primitive itself.
static ast_t* leaf_requirement(ast_t* pattern, ast_t* type,
  constraint_t constraint, pass_opt_t* opt)
{
  if((constraint == CONSTRAINT_FULL) && (ast_id(pattern) != TK_MATCH_CAPTURE)
    && (ast_id(pattern) != TK_MATCH_DONTCARE) &&
    case_expr_matches_type_alone(opt, pattern))
  {
    ast_t* own = ast_type(pattern);

    if(own != NULL)
      return own;
  }

  return type;
}

// Whether one value can satisfy two patterns, each limited as its side says,
// in two parts that the caller combines with overlap_all: without `operand`,
// whether the patterns can share a value, and with it, whether a value of the
// operand alternative `operand` can satisfy each pattern, without comparing
// the patterns with each other. Every constraint must hold, so one OVERLAP_NO
// proves that no value can, and otherwise one OVERLAP_INDETERMINATE leaves it
// undecided. A NULL pattern doesn't constrain the value.
//
// The part with `operand` is the overlap_all of the parts for each pattern
// alone, except where a tuple pattern meets a pattern that isn't a tuple but
// has a tuple type: the tuple pattern decides how the other is compared. Sets
// `*joint`, when it isn't NULL, where that happens.
static overlap_t reachable_overlap(ast_t* operand, ast_t* p1, ast_t* t1,
  side_t* s1, ast_t* p2, ast_t* t2, side_t* s2, path_t* path, bool* joint,
  pass_opt_t* opt)
{
  bool patterns = operand == NULL;

  // Below the path cut, siblings share a path, so nothing can be ruled out.
  if(path->len >= PATH_MAX_DEPTH)
    return OVERLAP_MAYBE;

  constraint_t c1 = (p1 == NULL) ? CONSTRAINT_NONE : side_constraint(s1, path);
  constraint_t c2 = (p2 == NULL) ? CONSTRAINT_NONE : side_constraint(s2, path);

  if(c1 != CONSTRAINT_NONE)
    p1 = unwrap_pattern(p1);

  if(c2 != CONSTRAINT_NONE)
    p2 = unwrap_pattern(p2);

  if((c1 != CONSTRAINT_NONE) && ((ast_id(p1) == TK_DONTCAREREF) ||
    (ast_id(p1) == TK_NONE)))
    c1 = CONSTRAINT_NONE;

  if((c2 != CONSTRAINT_NONE) && ((ast_id(p2) == TK_DONTCAREREF) ||
    (ast_id(p2) == TK_NONE)))
    c2 = CONSTRAINT_NONE;

  if((c1 == CONSTRAINT_NONE) && (c2 == CONSTRAINT_NONE))
    return OVERLAP_MAYBE;

  if((c1 != CONSTRAINT_NONE) && (path->len == s1->at.len) &&
    path_is_prefix(path, &s1->at))
    t1 = s1->type;

  if((c2 != CONSTRAINT_NONE) && (path->len == s2->at.len) &&
    path_is_prefix(path, &s2->at))
    t2 = s2->type;

  bool tuple1 = (c1 != CONSTRAINT_NONE) && is_multi_tuple(p1);
  bool tuple2 = (c2 != CONSTRAINT_NONE) && is_multi_tuple(p2);
  overlap_t acc = OVERLAP_MAYBE;

  if(tuple1 || tuple2)
  {
    size_t arity = tuple1 ? ast_childcount(p1) : ast_childcount(p2);

    if(tuple1 && tuple2 && (ast_childcount(p2) != arity))
      return OVERLAP_NO;

    if((operand != NULL) && (ast_id(operand) == TK_TUPLETYPE) &&
      (ast_childcount(operand) != arity))
      return OVERLAP_NO;

    // A non-tuple pattern whose type is a tuple type constrains each element
    // by that type's element type, and stays the pattern node for the
    // elements.
    bool leaf1 = !tuple1 && (c1 != CONSTRAINT_NONE) &&
      (ast_id(t1) == TK_TUPLETYPE);
    bool leaf2 = !tuple2 && (c2 != CONSTRAINT_NONE) &&
      (ast_id(t2) == TK_TUPLETYPE);

    if((leaf1 && (ast_childcount(t1) != arity)) ||
      (leaf2 && (ast_childcount(t2) != arity)))
      return OVERLAP_NO;

    if((joint != NULL) && ((tuple1 && leaf2) || (tuple2 && leaf1)))
      *joint = true;

    // A pattern of any other type must still share a runtime type with the
    // operand here.
    if(!tuple1 && !leaf1 && (c1 != CONSTRAINT_NONE))
    {
      acc = overlap_all(acc, match_types_overlap_sym(operand,
        leaf_requirement(p1, t1, c1, opt), opt));

      if(acc == OVERLAP_NO)
        return acc;
    }

    if(!tuple2 && !leaf2 && (c2 != CONSTRAINT_NONE))
    {
      acc = overlap_all(acc, match_types_overlap_sym(operand,
        leaf_requirement(p2, t2, c2, opt), opt));

      if(acc == OVERLAP_NO)
        return acc;
    }

    ast_t* o_child = ((operand != NULL) && (ast_id(operand) == TK_TUPLETYPE))
      ? ast_child(operand) : NULL;
    ast_t* p1_child = tuple1 ? ast_child(p1) : (leaf1 ? p1 : NULL);
    ast_t* t1_child = (tuple1 || leaf1) ? ast_child(t1) : NULL;
    ast_t* p2_child = tuple2 ? ast_child(p2) : (leaf2 ? p2 : NULL);
    ast_t* t2_child = (tuple2 || leaf2) ? ast_child(t2) : NULL;

    // Elements of an operand that isn't a tuple have no type to compare.
    if(!patterns && (o_child == NULL))
      return acc;

    for(size_t i = 0; i < arity; i++)
    {
      path_t child = path_child(path, i);

      acc = overlap_all(acc, reachable_overlap(o_child, p1_child, t1_child, s1,
        p2_child, t2_child, s2, &child, joint, opt));

      if(acc == OVERLAP_NO)
        return acc;

      if(o_child != NULL)
        o_child = ast_sibling(o_child);

      if(tuple1)
        p1_child = ast_sibling(p1_child);

      if(tuple2)
        p2_child = ast_sibling(p2_child);

      if(t1_child != NULL)
        t1_child = ast_sibling(t1_child);

      if(t2_child != NULL)
        t2_child = ast_sibling(t2_child);
    }

    return acc;
  }

  // Two leaves, or one leaf and no constraint.
  token_id b1;
  token_id b2;

  if((c1 != CONSTRAINT_NONE) && (c2 != CONSTRAINT_NONE) &&
    (c1 != CONSTRAINT_VALUE_TYPE) && (c2 != CONSTRAINT_VALUE_TYPE) &&
    is_bool_literal(p1, &b1) && is_bool_literal(p2, &b2) && (b1 != b2))
    return OVERLAP_NO;

  ast_t* r1 = (c1 == CONSTRAINT_NONE) ? NULL :
    leaf_requirement(p1, t1, c1, opt);
  ast_t* r2 = (c2 == CONSTRAINT_NONE) ? NULL :
    leaf_requirement(p2, t2, c2, opt);

  if(patterns)
    return match_types_overlap_sym(r1, r2, opt);

  acc = overlap_all(acc, match_types_overlap_sym(operand, r1, opt));

  if(acc == OVERLAP_NO)
    return acc;

  return overlap_all(acc, match_types_overlap_sym(operand, r2, opt));
}

// The error for a conflict between what `exposure` exposes and what `use`
// uses. With `indet`, the check of whether one value can reach both cases
// stopped before it decided, so the error says the conflict may happen.
static errorframe_t conflict_frame(access_t* exposure, leaf_t* e_leaf,
  access_t* use, leaf_t* u_leaf, bool indet, pass_opt_t* opt)
{
  const char* text;
  bool element = u_leaf->path.len > 0;

  switch(use->kind)
  {
    case ACCESS_CAPTURE:
      if(indet)
      {
        text = element ?
          "this case may bind an element of the match operand as %s while "
          "an earlier case exposes it as %s and falls through; these "
          "capabilities can't alias one object" :
          "this case may bind the match operand as %s while an earlier case "
          "exposes it as %s and falls through; these capabilities can't "
          "alias one object";
      } else {
        text = element ?
          "this case can bind an element of the match operand as %s, but an "
          "earlier case can expose it as %s and fall through; these "
          "capabilities can't alias one object" :
          "this case can bind the match operand as %s, but an earlier case "
          "can expose it as %s and fall through; these capabilities can't "
          "alias one object";
      }
      break;

    case ACCESS_VALUE:
      if(indet)
      {
        text = element ?
          "this case may pass an element of the match operand to eq() as %s "
          "while an earlier case exposes it as %s and falls through; these "
          "capabilities can't alias one object" :
          "this case may pass the match operand to eq() as %s while an "
          "earlier case exposes it as %s and falls through; these "
          "capabilities can't alias one object";
      } else {
        text = element ?
          "this case can pass an element of the match operand to eq() as %s, "
          "but an earlier case can expose it as %s and fall through; these "
          "capabilities can't alias one object" :
          "this case can pass the match operand to eq() as %s, but an earlier "
          "case can expose it as %s and fall through; these capabilities "
          "can't alias one object";
      }
      break;

    default:
      text = indet ?
        "this case may pass a capture of the match operand to a value "
        "pattern as %s while an earlier case exposes it as %s and falls "
        "through; these capabilities can't alias one object" :
        "this case can pass a capture of the match operand to a value "
        "pattern as %s, but an earlier case can expose it as %s and fall "
        "through; these capabilities can't alias one object";
      break;
  }

  errorframe_t frame = NULL;
  ast_error_frame(&frame, use->node, text,
    ast_print_type(u_leaf->type, opt->strtab),
    ast_print_type(e_leaf->type, opt->strtab));

  if(indet)
  {
    ast_error_frame(&frame, use->node,
      "the check of whether one value can reach both cases stopped before it "
      "decided");
    matchtype_note_stopped(&frame, use->node, STOPPED_FALLTHROUGH,
      e_leaf->type, u_leaf->type, opt);
  }

  switch(exposure->kind)
  {
    case ACCESS_VALUE:
      ast_error_frame(&frame, exposure->node,
        "the earlier case passes it to eq() here");
      break;

    case ACCESS_VALUE_CAPTURE:
      ast_error_frame(&frame, exposure->node,
        "the earlier case binds it here, and a value pattern that references "
        "it can keep it");
      break;

    default:
      ast_error_frame(&frame, exposure->node,
        "the earlier case binds it here, and its guard can keep it; if the "
        "guard only reads it, test it with an if in one case body and put "
        "the later case's code in the else branch");
      break;
  }

  return frame;
}

// Compares what `exposure` exposes with what `use` uses, at each ephemeral
// operand position that both touch. Returns the error for the first conflict,
// or NULL. The caller reports or discards it.
static errorframe_t check_pair(leaf_list_t* positions, access_t* exposure,
  access_t* use, bool indet, pass_opt_t* opt)
{
  ast_t* owned = ast_from(exposure->node, TK_TUPLETYPE);
  leaf_list_t e_leaves = {NULL, 0, 0};
  leaf_list_t u_leaves = {NULL, 0, 0};
  type_leaves(exposure->type, &exposure->cap_path, &e_leaves, owned);
  type_leaves(use->type, &use->cap_path, &u_leaves, owned);
  errorframe_t frame = NULL;

  for(size_t q = 0; (frame == NULL) && (q < positions->count); q++)
  {
    path_t* position = &positions->items[q].path;

    for(size_t i = 0; (frame == NULL) && (i < e_leaves.count); i++)
    {
      if(!leaf_touches(&e_leaves.items[i], position))
        continue;

      for(size_t j = 0; (frame == NULL) && (j < u_leaves.count); j++)
      {
        if(!leaf_touches(&u_leaves.items[j], position))
          continue;

        if(!is_alias_compat_type(e_leaves.items[i].type,
          u_leaves.items[j].type, opt))
        {
          frame = conflict_frame(exposure, &e_leaves.items[i], use,
            &u_leaves.items[j], indet, opt);
        }
      }
    }
  }

  leaf_list_free(&e_leaves);
  leaf_list_free(&u_leaves);
  ast_free_unattached(owned);
  return frame;
}

static void access_side(access_t* access, side_t* side)
{
  side->limited = access->kind != ACCESS_CAPTURE;
  side->limit = access->reach_path;
  side->at = access->cap_path;
  side->type = access->type;
}

// Whether a value of the operand alternative `operand` can satisfy the pattern
// of `the_case` as far as `access` needs. Every pair of cases needs this result
// for the same access, so it is kept in the access.
static overlap_t access_reach(ast_t* operand, ast_t* the_case,
  access_t* access, pass_opt_t* opt)
{
  if(!access->reach_known)
  {
    path_t root;
    root.len = 0;
    side_t side;
    access_side(access, &side);
    access->reach = reachable_overlap(operand, ast_child(the_case),
      ast_type(the_case), &side, NULL, NULL, NULL, &root, NULL, opt);
    access->reach_known = true;
  }

  return access->reach;
}

// Whether the pattern of `c1`, limited as `s1` says, and the pattern of `c2`,
// limited as `s2` says, can share a value, whatever the operand is. Computes
// `pair` on the first call for it.
static overlap_t patterns_overlap(pair_overlap_t* pair, ast_t* c1, side_t* s1,
  ast_t* c2, side_t* s2, pass_opt_t* opt)
{
  if(!pair->known)
  {
    path_t root;
    root.len = 0;
    pair->overlap = reachable_overlap(NULL, ast_child(c1), ast_type(c1), s1,
      ast_child(c2), ast_type(c2), s2, &root, &pair->joint, opt);
    pair->known = true;
  }

  return pair->overlap;
}

// Checks every exposure of `c1` against every use of `c2`. Reports a conflict
// on a pair with no proof that one value can't reach both, and returns false.
// A conflict on a pair whose reachability check stopped before it decided
// isn't definite: the first such conflict goes to `*pending` if that is NULL,
// and the check goes on. `shared` has an entry for each access of `c1` with
// each access of `c2`, and every call for one pair of cases takes the same
// array.
static bool check_cases(ast_t* operand, leaf_list_t* positions, ast_t* c1,
  access_list_t* a1, ast_t* c2, access_list_t* a2, pair_overlap_t* shared,
  errorframe_t* pending, pass_opt_t* opt)
{
  path_t root;
  root.len = 0;
  ast_t* p1 = ast_child(c1);
  ast_t* p2 = ast_child(c2);
  ast_t* t1 = ast_type(c1);
  ast_t* t2 = ast_type(c2);

  for(size_t i = 0; i < a1->count; i++)
  {
    access_t* exposure = &a1->items[i];

    if(!exposure->exposed)
      continue;

    side_t s1;
    access_side(exposure, &s1);

    for(size_t j = 0; j < a2->count; j++)
    {
      access_t* use = &a2->items[j];
      side_t s2;
      access_side(use, &s2);

      pair_overlap_t* pair = &shared[(i * a2->count) + j];
      overlap_t reach = patterns_overlap(pair, c1, &s1, c2, &s2, opt);

      if((reach != OVERLAP_NO) && pair->joint)
      {
        reach = overlap_all(reach, reachable_overlap(operand, p1, t1, &s1, p2,
          t2, &s2, &root, NULL, opt));
      } else {
        if(reach != OVERLAP_NO)
          reach = overlap_all(reach, access_reach(operand, c1, exposure, opt));

        if(reach != OVERLAP_NO)
          reach = overlap_all(reach, access_reach(operand, c2, use, opt));
      }

      if(reach == OVERLAP_NO)
        continue;

      bool indet = reach == OVERLAP_INDETERMINATE;

      if(indet && (*pending != NULL))
        continue;

      errorframe_t frame = check_pair(positions, exposure, use, indet, opt);

      if(frame == NULL)
        continue;

      if(indet)
      {
        *pending = frame;
        continue;
      }

      errorframe_report(&frame, opt->check.errors);
      return false;
    }
  }

  return true;
}

static void free_accesses(access_list_t* accesses, size_t case_count)
{
  for(size_t j = 0; j < case_count; j++)
    access_list_free(&accesses[j]);

  ponyint_pool_free_size(case_count * sizeof(access_list_t), accesses);
}

// The size of check_cases's `shared` for two cases.
static size_t shared_size(access_list_t* a1, access_list_t* a2)
{
  return a1->count * a2->count * sizeof(pair_overlap_t);
}

static bool any_exposed(access_list_t* accesses)
{
  for(size_t i = 0; i < accesses->count; i++)
  {
    if(accesses->items[i].exposed)
      return true;
  }

  return false;
}

bool check_match_fallthrough(pass_opt_t* opt, ast_t* match)
{
  pony_assert(ast_id(match) == TK_MATCH);
  AST_GET_CHILDREN(match, expr, cases, else_clause);
  ast_t* operand_type = ast_type(expr);

  if((operand_type == NULL) || !has_ephemeral_iso_or_trn(operand_type, opt))
    return true;

  size_t case_count = ast_childcount(cases);

  if(case_count < 2)
    return true;

  access_list_t* accesses = (access_list_t*)ponyint_pool_alloc_size(
    case_count * sizeof(access_list_t));
  memset(accesses, 0, case_count * sizeof(access_list_t));
  ast_t* owned = ast_from(cases, TK_TUPLETYPE);
  bool exposed = false;
  size_t i = 0;

  for(ast_t* the_case = ast_child(cases); the_case != NULL;
    the_case = ast_sibling(the_case))
  {
    // A case that failed its own checks has an error type, or no type when
    // it failed early; don't add to its errors.
    if((ast_type(the_case) == NULL) || is_typecheck_error(ast_type(the_case)))
    {
      free_accesses(accesses, case_count);
      ast_free_unattached(owned);
      return true;
    }

    case_accesses(the_case, &accesses[i], owned, opt);

    if((the_case != ast_childlast(cases)) && any_exposed(&accesses[i]))
      exposed = true;

    i++;
  }

  bool ok = true;

  if(exposed)
  {
    ast_t* alts[MAX_ALTERNATIVES];
    size_t alt_count = 0;

    // Too many alternatives: the operand type as one alternative is
    // conservative. Its ephemeral positions sit at or above every ephemeral
    // element, and no alternative is ruled out.
    if(!alternatives(operand_type, alts, &alt_count))
    {
      for(size_t a = 0; a < alt_count; a++)
        ast_free_unattached(alts[a]);

      alt_count = 0;
      alts[alt_count++] = ast_dup(operand_type);
    }

    path_t root;
    root.len = 0;

    // A definite conflict ends the check. A conflict that rests on a check
    // that stopped before it decided is reported only when the check finds
    // no definite one.
    errorframe_t pending = NULL;

    // check_cases's `shared` for each pair of cases, or NULL.
    size_t shared_len = case_count * case_count;
    pair_overlap_t** shared = (pair_overlap_t**)ponyint_pool_alloc_size(
      shared_len * sizeof(pair_overlap_t*));
    memset(shared, 0, shared_len * sizeof(pair_overlap_t*));

    for(size_t a = 0; ok && (a < alt_count); a++)
    {
      for(size_t c = 0; c < case_count; c++)
      {
        for(size_t j = 0; j < accesses[c].count; j++)
          accesses[c].items[j].reach_known = false;
      }

      leaf_list_t positions = {NULL, 0, 0};
      ephemeral_positions(alts[a], &root, &positions, opt);
      size_t i1 = 0;

      for(ast_t* c1 = ast_child(cases); ok && (positions.count > 0) &&
        (c1 != NULL); c1 = ast_sibling(c1), i1++)
      {
        // Only an exposure can conflict with a later case.
        if(!any_exposed(&accesses[i1]))
          continue;

        size_t i2 = i1 + 1;

        for(ast_t* c2 = ast_sibling(c1); ok && (c2 != NULL);
          c2 = ast_sibling(c2), i2++)
        {
          pair_overlap_t** pair = &shared[(i1 * case_count) + i2];
          size_t size = shared_size(&accesses[i1], &accesses[i2]);

          if(size == 0)
            continue;

          if(*pair == NULL)
          {
            *pair = (pair_overlap_t*)ponyint_pool_alloc_size(size);
            memset(*pair, 0, size);
          }

          ok = check_cases(alts[a], &positions, c1, &accesses[i1], c2,
            &accesses[i2], *pair, &pending, opt);
        }
      }

      leaf_list_free(&positions);
    }

    for(size_t p = 0; p < shared_len; p++)
    {
      if(shared[p] != NULL)
        ponyint_pool_free_size(shared_size(&accesses[p / case_count],
          &accesses[p % case_count]), shared[p]);
    }

    ponyint_pool_free_size(shared_len * sizeof(pair_overlap_t*), shared);

    if(pending != NULL)
    {
      if(ok)
      {
        errorframe_report(&pending, opt->check.errors);
        ok = false;
      } else {
        errorframe_discard(&pending);
      }
    }

    for(size_t a = 0; a < alt_count; a++)
      ast_free_unattached(alts[a]);
  }

  free_accesses(accesses, case_count);
  ast_free_unattached(owned);
  return ok;
}
