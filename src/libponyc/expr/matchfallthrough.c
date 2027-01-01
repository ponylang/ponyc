#include "matchfallthrough.h"
#include "match.h"
#include "../pass/expr.h"
#include "../type/alias.h"
#include "../type/assemble.h"
#include "../type/matchtype.h"
#include "../type/overlap.h"
#include "../type/subtype.h"
#include "../type/typealias.h"
#include "../type/typeparam.h"
#include "../type/union_fold.h"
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
// design/language/patterns-matching-and-casting.md.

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
  // A guard or a value pattern references it, or a value pattern passes it to
  // eq(). takes_shared_values finds whether the case can fall through after
  // that.
  bool exposed;
  // The type a value must have for the case to make this access: see
  // required_type.
  ast_t* required;
  // Whether a value of the operand alternative that is being checked can have
  // that type, when `reach_known` is true.
  bool reach_known;
  overlap_t reach;
} access_t;

// Whether one value can reach an exposure in one case and a use in a later
// case. This doesn't depend on the operand.
typedef struct pair_overlap_t
{
  // False until `overlap` is computed.
  bool known;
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
  // path, so required_type() requires nothing of a value at a cut position.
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
  access.required = NULL;
  access_push(list, &access);
}

// Each alternative of the type, with unions distributed over tuples, is a
// separate access, so each member that a value can reach is checked with the
// value's own reachability. The alternatives live in `owned`.
static void add_access(access_list_t* list, path_t* cap_path,
  path_t* reach_path, ast_t* type, ast_t* node, access_kind_t kind,
  bool exposed, ast_t* owned, pass_opt_t* opt)
{
  ast_t* alts = expand_type_alternatives(type, MAX_ALTERNATIVES, opt);

  if(alts == NULL)
  {
    push_access(list, cap_path, reach_path, type, node, kind, exposed);
    return;
  }

  ast_append(owned, alts);

  for(ast_t* alt = ast_child(alts); alt != NULL; alt = ast_sibling(alt))
    push_access(list, cap_path, reach_path, alt, node, kind, exposed);
}

static void collect_accesses(ast_t* pattern, ast_t* type, path_t* path,
  access_list_t* list, ast_t* owned, pass_opt_t* opt)
{
  pattern = unwrap_pattern(pattern);

  switch(ast_id(pattern))
  {
    case TK_NONE:
    case TK_DONTCAREREF:
    case TK_MATCH_DONTCARE:
      return;

    case TK_MATCH_CAPTURE:
      add_access(list, path, path, type, pattern, ACCESS_CAPTURE, false, owned,
        opt);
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
        collect_accesses(p_child, t_child, &child_path, list, owned, opt);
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
  add_access(list, path, path, type, pattern, ACCESS_VALUE, true, owned, opt);

  size_t count = list->count;

  for(size_t i = 0; i < count; i++)
  {
    access_t* access = &list->items[i];

    if((access->kind == ACCESS_CAPTURE) &&
      references_node(pattern, access->node))
    {
      access_t copy = *access;
      add_access(list, &copy.cap_path, path, copy.type, copy.node,
        ACCESS_VALUE_CAPTURE, true, owned, opt);
    }
  }
}

// `type` is the type of the case's pattern, from held_case_type.
static void case_accesses(ast_t* the_case, ast_t* type, access_list_t* list,
  ast_t* owned, pass_opt_t* opt)
{
  AST_GET_CHILDREN(the_case, pattern, guard, body);
  path_t root;
  root.len = 0;
  collect_accesses(pattern, type, &root, list, owned, opt);

  if(ast_id(guard) == TK_NONE)
    return;

  for(size_t i = 0; i < list->count; i++)
  {
    access_t* access = &list->items[i];

    if((access->kind == ACCESS_CAPTURE) &&
      references_node(guard, access->node))
      access->exposed = true;
  }
}

// has_ephemeral_iso_or_trn for `type`, which can be a part of a larger type.
// `without` has the aliases found so far for which the answer is false. This
// goes through members and elements itself because
// viewpoint_left_is_ephemeral_isolated does not traverse TK_TUPLETYPE.
static bool find_ephemeral_iso_or_trn(ast_t* type, alias_memo_t** without,
  pass_opt_t* opt)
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
        if(find_ephemeral_iso_or_trn(child, without, opt))
          return true;
      }

      return false;
    }

    case TK_TYPEALIASREF:
    {
      const void* found;

      if(alias_memo_get(*without, type, &found))
        return false;

      ast_t* unfolded = typealias_unfold(type);
      bool result = (unfolded != NULL) &&
        find_ephemeral_iso_or_trn(unfolded, without, opt);
      ast_free_unattached(unfolded);

      if(!result)
        alias_memo_add(without, type, NULL);

      return result;
    }

    default:
      return false;
  }
}

// Whether a type has an ephemeral component whose capability changes when it
// is aliased: an iso^ or trn^, or a type parameter or viewpoint-adapted type
// that can be one.
static bool has_ephemeral_iso_or_trn(ast_t* type, pass_opt_t* opt)
{
  alias_memo_t* without = NULL;
  bool result = find_ephemeral_iso_or_trn(type, &without, opt);
  alias_memo_free(without);
  return result;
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
  OVERLAP_CAPTURE,
  OVERLAP_EARLIER_ELEMENT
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
      if(in_typearg && !viewpoint_left_is_known(type))
        return true;

      return type_has_unreified_view_scan(ast_childidx(type, 1), scan,
        in_typearg);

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
// as a class marked \nosupertype\), except an element for which
// is_bare_element_in_cap_set is true. Under OVERLAP_CAPTURE, `operand` and
// `pattern` are asymmetric (used for capture soundness): recursive calls must
// preserve `(operand, pattern)` order, same-arity tuples give OVERLAP_MAYBE (a
// later element must not exempt an earlier binding), and so does a top-type
// `operand` against a tuple `pattern`. OVERLAP_EARLIER_ELEMENT is for a tuple
// element that a match has checked completely before the element that a capture
// check is about. It's like OVERLAP_CAPTURE, but two same-arity tuples are
// disjoint if any element pair is.
static overlap_t types_overlap_depth(ast_t* operand, ast_t* pattern,
  pass_opt_t* opt, int depth, overlap_mode_t mode)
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
    if(mode != OVERLAP_REACHABILITY)
      return OVERLAP_MAYBE;

    overlap_t acc = OVERLAP_MAYBE;

    for(ast_t* child = ast_child(pattern);
      (child != NULL) && (acc != OVERLAP_NO); child = ast_sibling(child))
    {
      if(is_bare_element_in_cap_set(child, operand, opt))
        continue;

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
      if(is_bare_element_in_cap_set(child, pattern, opt))
        continue;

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

  // Of the types that are left, only a top type can hold a tuple, and that is
  // handled above. check_unguarded_declarations (traits.c) makes is_top_type
  // exact for an interface. If that rule is relaxed, this answer is wrong for
  // an interface whose methods can all be missing.
  if((ast_id(operand) == TK_TUPLETYPE) != (ast_id(pattern) == TK_TUPLETYPE))
    return OVERLAP_NO;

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

    viewpoint_reify_free(split, NULL);
    return acc;
  }

  if(type_has_unreified_typearg_view(operand) ||
    type_has_unreified_typearg_view(pattern))
    return OVERLAP_MAYBE;

  return could_overlap(operand, pattern, opt);
}

// How many tuples enclose the most deeply nested element of a tuple type,
// through directly nested tuples only.
static int tuple_nesting(ast_t* type)
{
  if((type == NULL) || (ast_id(type) != TK_TUPLETYPE))
    return 0;

  int deepest = 0;

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    int nesting = tuple_nesting(child);

    if(nesting > deepest)
      deepest = nesting;
  }

  return deepest + 1;
}

// Directly nested tuples don't count toward the depth limit, so the type of an
// element can be as deep as it can outside a tuple.
static overlap_t types_overlap_nested(ast_t* a, ast_t* b, pass_opt_t* opt,
  overlap_mode_t mode)
{
  int a_nesting = tuple_nesting(a);
  int b_nesting = tuple_nesting(b);
  int nesting = (a_nesting > b_nesting) ? a_nesting : b_nesting;
  return types_overlap_depth(a, b, opt, -nesting, mode);
}

static overlap_t match_types_overlap_sym(ast_t* a, ast_t* b, pass_opt_t* opt)
{
  return types_overlap_nested(a, b, opt, OVERLAP_REACHABILITY);
}

overlap_t match_types_overlap(ast_t* operand, ast_t* pattern, pass_opt_t* opt)
{
  return types_overlap_depth(operand, pattern, opt, 0, OVERLAP_CAPTURE);
}

overlap_t match_earlier_element_overlap(ast_t* operand, ast_t* pattern,
  pass_opt_t* opt)
{
  return types_overlap_nested(operand, pattern, opt, OVERLAP_EARLIER_ELEMENT);
}

typedef enum
{
  CONSTRAINT_NONE,
  CONSTRAINT_STRUCTURE,
  CONSTRAINT_VALUE_TYPE,
  CONSTRAINT_FULL
} constraint_t;

// What a value at `path` must satisfy in a pattern for the case to make
// `access`.
static constraint_t access_constraint(access_t* access, path_t* path)
{
  if(access->kind == ACCESS_CAPTURE)
    return CONSTRAINT_FULL;

  if(path_is_prefix(path, &access->reach_path))
  {
    if(path->len == access->reach_path.len)
      return CONSTRAINT_VALUE_TYPE;

    return CONSTRAINT_STRUCTURE;
  }

  if(path_is_before(path, &access->reach_path))
    return CONSTRAINT_FULL;

  return CONSTRAINT_NONE;
}

// The type a pattern leaf requires of the value it matches. A qualifying
// primitive pattern that must fully match requires that primitive itself, and
// its eq must take it. Returns a new tree.
static ast_t* leaf_requirement(ast_t* pattern, ast_t* type,
  constraint_t constraint, pass_opt_t* opt)
{
  if((constraint == CONSTRAINT_FULL) && (ast_id(pattern) != TK_MATCH_CAPTURE)
    && (ast_id(pattern) != TK_MATCH_DONTCARE) &&
    case_expr_takes_only_type(opt, pattern))
  {
    ast_t* own = ast_type(pattern);

    if((own != NULL) && is_subtype_ignore_cap(own, type, NULL, opt))
      return ast_dup(own);

    if(own != NULL)
    {
      ast_t* both = ast_from(pattern, TK_ISECTTYPE);
      ast_append(both, ast_dup(own));
      ast_append(both, ast_dup(type));
      return both;
    }
  }

  return ast_dup(type);
}

// The type a value must have for the case to make `access`: the type of
// `pattern`, with a `_` for each part that the case doesn't test first.
// `pattern` is the part of the case's pattern at `path`, and `type` is the same
// part of the type from held_case_type. Returns a new tree.
static ast_t* required_type(access_t* access, ast_t* pattern, ast_t* type,
  path_t* path, pass_opt_t* opt)
{
  constraint_t constraint = (path->len < PATH_MAX_DEPTH) ?
    access_constraint(access, path) : CONSTRAINT_NONE;

  if(constraint != CONSTRAINT_NONE)
    pattern = unwrap_pattern(pattern);

  if((constraint == CONSTRAINT_NONE) || (ast_id(pattern) == TK_DONTCAREREF) ||
    (ast_id(pattern) == TK_NONE))
    return ast_from(pattern, TK_DONTCARETYPE);

  // The access can be for one member of the pattern's type here: see
  // add_access.
  if((path->len == access->cap_path.len) &&
    path_is_prefix(path, &access->cap_path))
    type = access->type;

  if(!is_multi_tuple(pattern))
    return leaf_requirement(pattern, type, constraint, opt);

  ast_t* tuple = ast_from(pattern, TK_TUPLETYPE);
  ast_t* p_child = ast_child(pattern);
  ast_t* t_child = ast_child(type);

  for(size_t i = 0; p_child != NULL; i++)
  {
    path_t child = path_child(path, i);
    ast_append(tuple, required_type(access, p_child, t_child, &child, opt));
    p_child = ast_sibling(p_child);
    t_child = ast_sibling(t_child);
  }

  return tuple;
}

// Whether two cases test one value for `true` and for `false` before they make
// their accesses.
static bool bool_literals_differ(access_t* a1, ast_t* p1, access_t* a2,
  ast_t* p2, path_t* path)
{
  if((path->len >= PATH_MAX_DEPTH) ||
    (access_constraint(a1, path) == CONSTRAINT_NONE) ||
    (access_constraint(a2, path) == CONSTRAINT_NONE))
    return false;

  p1 = unwrap_pattern(p1);
  p2 = unwrap_pattern(p2);

  if(is_multi_tuple(p1) && is_multi_tuple(p2))
  {
    ast_t* c1 = ast_child(p1);
    ast_t* c2 = ast_child(p2);

    for(size_t i = 0; (c1 != NULL) && (c2 != NULL); i++)
    {
      path_t child = path_child(path, i);

      if(bool_literals_differ(a1, c1, a2, c2, &child))
        return true;

      c1 = ast_sibling(c1);
      c2 = ast_sibling(c2);
    }

    return false;
  }

  token_id b1;
  token_id b2;

  // At a value pattern that makes the access, the literal isn't tested yet.
  return (access_constraint(a1, path) == CONSTRAINT_FULL) &&
    (access_constraint(a2, path) == CONSTRAINT_FULL) &&
    is_bool_literal(p1, &b1) && is_bool_literal(p2, &b2) && (b1 != b2);
}

// The error for a conflict between what `exposure` exposes and what `use`
// uses. With `indet`, a check of whether a value can fall through from one to
// the other stopped before it decided, so the error says the conflict may
// happen.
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
      "the check of whether a value can fall through from the earlier case to "
      "this one stopped before it decided");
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

// Whether `e_type`, which is at `e_path`, and `u_type`, which is at `u_path`,
// give one object capabilities that can't alias. The object is at `e_pos` in
// the first and at `u_pos` in the second. If so, sets `*e_leaf` and `*u_leaf`
// to the first two leaves that conflict. Their types can be in `owned`.
static bool caps_conflict(ast_t* e_type, path_t* e_path, path_t* e_pos,
  ast_t* u_type, path_t* u_path, path_t* u_pos, ast_t* owned, leaf_t* e_leaf,
  leaf_t* u_leaf, pass_opt_t* opt)
{
  leaf_list_t e_leaves = {NULL, 0, 0};
  leaf_list_t u_leaves = {NULL, 0, 0};
  type_leaves(e_type, e_path, &e_leaves, owned);
  type_leaves(u_type, u_path, &u_leaves, owned);
  bool conflict = false;

  for(size_t i = 0; !conflict && (i < e_leaves.count); i++)
  {
    if(!leaf_touches(&e_leaves.items[i], e_pos))
      continue;

    for(size_t j = 0; !conflict && (j < u_leaves.count); j++)
    {
      if(!leaf_touches(&u_leaves.items[j], u_pos) ||
        is_alias_compat_type(e_leaves.items[i].type, u_leaves.items[j].type,
          opt))
        continue;

      *e_leaf = e_leaves.items[i];
      *u_leaf = u_leaves.items[j];
      conflict = true;
    }
  }

  leaf_list_free(&e_leaves);
  leaf_list_free(&u_leaves);
  return conflict;
}

// Whether what `exposure` exposes and what `use` uses conflict at an ephemeral
// operand position that both touch. On a conflict, sets `*e_leaf` and `*u_leaf`
// as caps_conflict does.
static bool pair_conflicts(leaf_list_t* positions, access_t* exposure,
  access_t* use, ast_t* owned, leaf_t* e_leaf, leaf_t* u_leaf, pass_opt_t* opt)
{
  for(size_t q = 0; q < positions->count; q++)
  {
    path_t* position = &positions->items[q].path;

    if(caps_conflict(exposure->type, &exposure->cap_path, position, use->type,
      &use->cap_path, position, owned, e_leaf, u_leaf, opt))
      return true;
  }

  return false;
}

// Whether a value of the operand alternative `operand` can have the type that
// `access` requires. Every pair of cases needs this result for the same access,
// so it is kept in the access.
static overlap_t access_reach(ast_t* operand, access_t* access,
  pass_opt_t* opt)
{
  if(!access->reach_known)
  {
    access->reach = match_types_overlap_sym(operand, access->required, opt);
    access->reach_known = true;
  }

  return access->reach;
}

// Whether one value can reach access `a1` of `c1` and access `a2` of `c2`,
// whatever the operand is. Computes `pair` on the first call for it.
static overlap_t accesses_overlap(pair_overlap_t* pair, ast_t* c1,
  access_t* a1, ast_t* c2, access_t* a2, pass_opt_t* opt)
{
  if(!pair->known)
  {
    path_t root;
    root.len = 0;
    pair->overlap = bool_literals_differ(a1, ast_child(c1), a2, ast_child(c2),
      &root) ? OVERLAP_NO :
      match_types_overlap_sym(a1->required, a2->required, opt);
    pair->known = true;
  }

  return pair->overlap;
}

// The three types that a check compares at one position of the operand.
typedef enum
{
  SIDE_OPERAND,
  SIDE_EXPOSURE,
  SIDE_USE,
  SIDE_COUNT
} side_id_t;

typedef struct side_t
{
  // The type at the position, and the position as its path. Inside a type that
  // isn't a tuple, they are that enclosing type and its path.
  ast_t* type;
  path_t path;
} side_t;

// The types of one side at a position: the type of its side_t first, and then
// its members if it can be split.
typedef struct side_types_t
{
  path_t path;
  ast_t** types;
  size_t count;
  // The bound of a type parameter is too large to split.
  bool too_many;
} side_types_t;

typedef enum
{
  NOT_KNOWN,
  KNOWN_FALSE,
  KNOWN_TRUE
} known_t;

// A position of the operand where none of the three types is a tuple, or one at
// PATH_MAX_DEPTH, where a type can still be a tuple.
typedef struct position_t
{
  path_t path;
  side_types_t sides[SIDE_COUNT];
  // overlaps[i] is for each type of side i with each type of the next side.
  pair_overlap_t* overlaps[SIDE_COUNT];
  // Whether the capabilities conflict, for each type of the exposure with each
  // type of the use.
  known_t* conflicts;
  // Whether one value can have all three types.
  overlap_t reach;
} position_t;

typedef struct position_list_t
{
  position_t* items;
  size_t count;
  size_t size;
  // The overlap of the types that aren't tuples with the tuples that they are
  // compared with.
  overlap_t reach;
  // Holds the types that the check makes.
  ast_t* owned;
} position_list_t;

static int next_side(int side)
{
  return (side + 1) % SIDE_COUNT;
}

static size_t overlaps_size(position_t* pos, int side)
{
  return pos->sides[side].count * pos->sides[next_side(side)].count *
    sizeof(pair_overlap_t);
}

static size_t conflicts_size(position_t* pos)
{
  return pos->sides[SIDE_EXPOSURE].count * pos->sides[SIDE_USE].count *
    sizeof(known_t);
}

static void* alloc_zeroed(size_t size)
{
  void* p = ponyint_pool_alloc_size(size);
  memset(p, 0, size);
  return p;
}

static void position_push(position_list_t* list, side_t* sides, path_t* path,
  pass_opt_t* opt)
{
  if(list->count == list->size)
  {
    size_t old_size = list->size;
    list->size = (old_size == 0) ? 8 : old_size * 2;
    list->items = (position_t*)ponyint_pool_realloc_size(
      old_size * sizeof(position_t), list->size * sizeof(position_t),
      list->items);
  }

  position_t* pos = &list->items[list->count++];
  pos->path = *path;

  for(int i = 0; i < SIDE_COUNT; i++)
  {
    side_types_t* side = &pos->sides[i];
    ast_t* members = NULL;
    side->path = sides[i].path;
    side->too_many = false;

    // The type of an enclosing position stays whole.
    if(sides[i].path.len == path->len)
      side->too_many = !split_type_members(sides[i].type, &members, opt);

    side->count = 1 + ((members != NULL) ? ast_childcount(members) : 0);
    side->types = (ast_t**)ponyint_pool_alloc_size(
      side->count * sizeof(ast_t*));
    side->types[0] = sides[i].type;

    if(members != NULL)
    {
      size_t t = 1;

      for(ast_t* member = ast_child(members); member != NULL;
        member = ast_sibling(member))
        side->types[t++] = member;

      ast_append(list->owned, members);
    }
  }

  for(int i = 0; i < SIDE_COUNT; i++)
    pos->overlaps[i] = (pair_overlap_t*)alloc_zeroed(overlaps_size(pos, i));

  pos->conflicts = (known_t*)alloc_zeroed(conflicts_size(pos));
}

static void position_list_free(position_list_t* list)
{
  for(size_t p = 0; p < list->count; p++)
  {
    position_t* pos = &list->items[p];
    ponyint_pool_free_size(conflicts_size(pos), pos->conflicts);

    for(int i = 0; i < SIDE_COUNT; i++)
      ponyint_pool_free_size(overlaps_size(pos, i), pos->overlaps[i]);

    for(int i = 0; i < SIDE_COUNT; i++)
      ponyint_pool_free_size(pos->sides[i].count * sizeof(ast_t*),
        pos->sides[i].types);
  }

  if(list->items != NULL)
    ponyint_pool_free_size(list->size * sizeof(position_t), list->items);

  ast_free_unattached(list->owned);
}

static bool side_is_tuple(side_t* side, path_t* path)
{
  return (side->path.len == path->len) && (ast_id(side->type) == TK_TUPLETYPE);
}

// Sets `children` to the sides at element `e` of the tuple at `path`, which has
// `count` elements. A side that isn't such a tuple stays as it is.
static void child_sides(side_t* sides, path_t* path, size_t count, size_t e,
  side_t* children)
{
  for(int i = 0; i < SIDE_COUNT; i++)
  {
    children[i] = sides[i];

    if(side_is_tuple(&sides[i], path) &&
      (ast_childcount(sides[i].type) == count))
    {
      children[i].type = ast_childidx(sides[i].type, e);
      children[i].path = path_child(path, e);
    }
  }
}

// The overlap of `type` with each side that is a tuple at `path`.
static overlap_t overlap_with_tuples(ast_t* type, side_t* sides, path_t* path,
  pass_opt_t* opt)
{
  overlap_t result = OVERLAP_MAYBE;

  for(int i = 0; (i < SIDE_COUNT) && (result != OVERLAP_NO); i++)
  {
    if(side_is_tuple(&sides[i], path))
      result = overlap_all(result, match_types_overlap_sym(type, sides[i].type,
        opt));
  }

  return result;
}

// Compares `side`, which isn't a tuple at `path`, with the sides that are. If
// its type can be split, the type becomes a union of the members that can hold
// the tuple.
static overlap_t narrow_to_tuple(side_t* side, side_t* sides, path_t* path,
  ast_t* owned, pass_opt_t* opt)
{
  ast_t* members;

  if(!split_type_members(side->type, &members, opt))
    return overlap_all(OVERLAP_INDETERMINATE,
      overlap_with_tuples(side->type, sides, path, opt));

  if(members == NULL)
    return overlap_with_tuples(side->type, sides, path, opt);

  ast_t* holders = ast_from(side->type, TK_UNIONTYPE);
  overlap_t result = OVERLAP_NO;

  for(ast_t* member = ast_child(members); member != NULL;
    member = ast_sibling(member))
  {
    overlap_t r = overlap_with_tuples(member, sides, path, opt);
    result = overlap_any(result, r);

    if(r != OVERLAP_NO)
      ast_append(holders, member);
  }

  ast_free_unattached(members);
  ast_append(owned, holders);
  side->type = holders;
  return result;
}

// Adds to `list` each position_t at or below `path`. `sides` has the types at
// `path`. Combines the overlap of tuples with other types into `list->reach`,
// and stops when that is OVERLAP_NO.
static void add_positions(position_list_t* list, side_t* sides, path_t* path,
  pass_opt_t* opt)
{
  size_t arity = 0;

  for(int i = 0; (i < SIDE_COUNT) && (path->len < PATH_MAX_DEPTH); i++)
  {
    if(side_is_tuple(&sides[i], path))
    {
      size_t count = ast_childcount(sides[i].type);
      pony_assert((arity == 0) || (arity == count));
      arity = count;
    }
  }

  if(arity == 0)
  {
    position_push(list, sides, path, opt);
    return;
  }

  for(int i = 0; i < SIDE_COUNT; i++)
  {
    if((sides[i].path.len == path->len) && !side_is_tuple(&sides[i], path))
      list->reach = overlap_all(list->reach, narrow_to_tuple(&sides[i], sides,
        path, list->owned, opt));
  }

  for(size_t e = 0; (e < arity) && (list->reach != OVERLAP_NO); e++)
  {
    path_t child = path_child(path, e);
    side_t children[SIDE_COUNT];
    child_sides(sides, path, arity, e, children);
    add_positions(list, children, &child, opt);
  }
}

// The overlap of one type of side `a` and one type of the next side. For each
// side i, `which[i]` is an index into `sides[i].types`.
static overlap_t sides_overlap(position_t* pos, int a, size_t* which,
  pass_opt_t* opt)
{
  int b = next_side(a);
  side_types_t* a_side = &pos->sides[a];
  side_types_t* b_side = &pos->sides[b];

  // add_positions compared the type of an enclosing position with the tuples
  // there, and check_cases compared the whole types.
  if((a_side->path.len < pos->path.len) || (b_side->path.len < pos->path.len))
    return OVERLAP_MAYBE;

  pair_overlap_t* pair =
    &pos->overlaps[a][(which[a] * b_side->count) + which[b]];

  if(!pair->known)
  {
    pair->overlap = match_types_overlap_sym(a_side->types[which[a]],
      b_side->types[which[b]], opt);
    pair->known = true;
  }

  return pair->overlap;
}

// Whether the type `e` of the exposure at `e_pos` and the type `u` of the use
// at `u_pos` have capabilities that can't alias one object.
static bool types_conflict(position_t* e_pos, size_t e, position_t* u_pos,
  size_t u, pass_opt_t* opt)
{
  side_types_t* exposure = &e_pos->sides[SIDE_EXPOSURE];
  side_types_t* use = &u_pos->sides[SIDE_USE];
  ast_t* owned = ast_from(exposure->types[e], TK_TUPLETYPE);
  leaf_t e_leaf;
  leaf_t u_leaf;
  bool conflict = caps_conflict(exposure->types[e], &exposure->path,
    &e_pos->path, use->types[u], &use->path, &u_pos->path, owned, &e_leaf,
    &u_leaf, opt);
  ast_free_unattached(owned);
  return conflict;
}

// types_conflict for two types at the same position.
static bool types_conflict_at(position_t* pos, size_t e, size_t u,
  pass_opt_t* opt)
{
  known_t* known = &pos->conflicts[(e * pos->sides[SIDE_USE].count) + u];

  if(*known == NOT_KNOWN)
    *known = types_conflict(pos, e, pos, u, opt) ? KNOWN_TRUE : KNOWN_FALSE;

  return *known == KNOWN_TRUE;
}

// Whether one value can have the three types `which` at `pos`, and, with
// `conflict`, whether the capabilities also conflict for it. A 0 in `which` is
// the whole type of that side, and the result then covers each of its members.
static overlap_t split_position(position_t* pos, size_t* which, bool conflict,
  pass_opt_t* opt)
{
  overlap_t whole = OVERLAP_MAYBE;

  for(int i = 0; (i < SIDE_COUNT) && (whole != OVERLAP_NO); i++)
    whole = overlap_all(whole, sides_overlap(pos, i, which, opt));

  if(whole == OVERLAP_NO)
    return OVERLAP_NO;

  if(conflict)
  {
    if(!types_conflict_at(pos, which[SIDE_EXPOSURE], which[SIDE_USE], opt))
      return OVERLAP_NO;
  } else if((ast_id(pos->sides[SIDE_EXPOSURE].types[0]) == TK_DONTCARETYPE) ||
    (ast_id(pos->sides[SIDE_USE].types[0]) == TK_DONTCARETYPE)) {
    // `_` overlaps every type. That leaves two types at most, and the whole
    // ones overlap only if some of their members do.
    return whole;
  }

  for(int i = 0; i < SIDE_COUNT; i++)
  {
    if((which[i] != 0) || (pos->sides[i].count == 1))
      continue;

    overlap_t result = OVERLAP_NO;

    for(size_t t = 1; (t < pos->sides[i].count) && (result != OVERLAP_MAYBE);
      t++)
    {
      which[i] = t;
      result = overlap_any(result, split_position(pos, which, conflict, opt));
    }

    which[i] = 0;
    return result;
  }

  for(int i = 0; i < SIDE_COUNT; i++)
  {
    if(pos->sides[i].too_many)
      return OVERLAP_INDETERMINATE;
  }

  return whole;
}

// Whether a value can have the types at both positions with a conflict between
// the exposure at `e_pos` and the use at `u_pos`, which are in one operand type
// that isn't a tuple.
static overlap_t split_two_positions(position_t* e_pos, position_t* u_pos,
  pass_opt_t* opt)
{
  if(!types_conflict(e_pos, 0, u_pos, 0, opt))
    return OVERLAP_NO;

  side_types_t* exposures = &e_pos->sides[SIDE_EXPOSURE];
  side_types_t* uses = &u_pos->sides[SIDE_USE];
  overlap_t result = OVERLAP_NO;

  for(size_t e = (exposures->count > 1) ? 1 : 0;
    (e < exposures->count) && (result != OVERLAP_MAYBE); e++)
  {
    size_t which_e[SIDE_COUNT] = {0, e, 0};
    overlap_t e_reach = split_position(e_pos, which_e, false, opt);

    for(size_t u = (uses->count > 1) ? 1 : 0;
      (e_reach != OVERLAP_NO) && (u < uses->count) &&
      (result != OVERLAP_MAYBE); u++)
    {
      if(!types_conflict(e_pos, e, u_pos, u, opt))
        continue;

      size_t which_u[SIDE_COUNT] = {0, 0, u};
      result = overlap_any(result, overlap_all(e_reach,
        split_position(u_pos, which_u, false, opt)));
    }
  }

  // split_position doesn't look at this when the other case has a `_` there.
  if(exposures->too_many || uses->too_many)
    result = overlap_all(result, OVERLAP_INDETERMINATE);

  return result;
}

// Whether the positions are in one operand type that isn't a tuple. Such an
// operand, for example an Any iso, can be a tuple with one object in two
// elements.
static bool same_operand_type(position_t* a, position_t* b)
{
  path_t* path = &a->sides[SIDE_OPERAND].path;
  return (path->len < a->path.len) &&
    (path->len == b->sides[SIDE_OPERAND].path.len) &&
    path_is_prefix(path, &b->path);
}

// Whether `exposure` and `use`, which conflict as whole types, still conflict
// for a value of `operand` when each type is split into its members. A value of
// a type is a value of at least one member, so there's no conflict if there's
// none for each member. `whole` is the result for the whole types, for accesses
// that this can't split.
//
// The types are compared at each position by itself. A value has a conflict if
// the types conflict at one position, or at two positions in one operand type
// that isn't a tuple, and it can have the types at every other position. Two
// elements of a tuple operand can be one object too, such as an iso and a tag
// alias of it, but the operand's type then gives them capabilities that can
// alias one object.
//
// Returns OVERLAP_NO if there's no conflict, and OVERLAP_MAYBE if the conflict
// stays. Returns OVERLAP_INDETERMINATE if a check stopped before it decided, or
// if a bound is too large to split.
static overlap_t split_conflict(ast_t* operand, access_t* exposure,
  access_t* use, overlap_t whole, pass_opt_t* opt)
{
  // Siblings share a path at the cut, and `required` has no type there.
  if((exposure->cap_path.len >= PATH_MAX_DEPTH) ||
    (use->cap_path.len >= PATH_MAX_DEPTH))
    return whole;

  path_t root;
  root.len = 0;
  side_t sides[SIDE_COUNT] = {{operand, root}, {exposure->required, root},
    {use->required, root}};
  position_list_t list = {NULL, 0, 0, OVERLAP_MAYBE,
    ast_from(operand, TK_TUPLETYPE)};
  add_positions(&list, sides, &root, opt);
  overlap_t reach = list.reach;

  for(size_t p = 0; (p < list.count) && (reach != OVERLAP_NO); p++)
  {
    size_t which[SIDE_COUNT] = {0, 0, 0};
    list.items[p].reach = split_position(&list.items[p], which, false, opt);
    reach = overlap_all(reach, list.items[p].reach);
  }

  overlap_t result = OVERLAP_NO;

  for(size_t e = 0; (e < list.count) && (reach != OVERLAP_NO); e++)
  {
    position_t* e_pos = &list.items[e];

    if(!path_is_prefix(&exposure->cap_path, &e_pos->path))
      continue;

    for(size_t u = 0; (u < list.count) && (result != OVERLAP_MAYBE); u++)
    {
      position_t* u_pos = &list.items[u];

      if(!path_is_prefix(&use->cap_path, &u_pos->path) ||
        ((e != u) && !same_operand_type(e_pos, u_pos)))
        continue;

      size_t which[SIDE_COUNT] = {0, 0, 0};
      overlap_t r = (e == u) ? split_position(e_pos, which, true, opt) :
        split_two_positions(e_pos, u_pos, opt);
      r = overlap_all(r, list.reach);

      for(size_t p = 0; (p < list.count) && (r != OVERLAP_NO); p++)
      {
        if((p != e) && (p != u))
          r = overlap_all(r, list.items[p].reach);
      }

      result = overlap_any(result, r);
    }
  }

  position_list_free(&list);
  return result;
}

typedef enum
{
  TAKEN_NO,
  TAKEN_UNDECIDED, // A check stopped before it decided.
  TAKEN_ALL
} taken_t;

// Whether `type` has a type parameter in it, outside the type arguments of a
// type and the left side of a viewpoint.
static bool has_typeparam_outside_args(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_TYPEPARAMREF:
      return true;

    case TK_ARROW:
      return has_typeparam_outside_args(ast_childidx(type, 1));

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);
      bool r = (unfolded == NULL) || has_typeparam_outside_args(unfolded);
      ast_free_unattached(unfolded);
      return r;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(has_typeparam_outside_args(child))
          return true;
      }

      return false;

    default:
      return false;
  }
}

// Whether both types are the same type parameter, whatever their capabilities
// are.
static bool is_same_typeparam(ast_t* a, ast_t* b)
{
  if(ast_id(a) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(a);
    bool r = (unfolded != NULL) && is_same_typeparam(unfolded, b);
    ast_free_unattached(unfolded);
    return r;
  }

  if(ast_id(b) == TK_TYPEALIASREF)
    return is_same_typeparam(b, a);

  return (ast_id(a) == TK_TYPEPARAMREF) && (ast_id(b) == TK_TYPEPARAMREF) &&
    (ast_data(a) == ast_data(b));
}

// Whether `pattern`, a part of a case that isn't a tuple, matches every value
// that has all the types of `sides` at `path`. `type` is the same part of the
// type that the whole case requires.
static taken_t leaf_takes(ast_t* pattern, ast_t* type, side_t* sides,
  path_t* path, pass_opt_t* opt)
{
  // A runtime type check ignores capabilities. But is_subtype_ignore_cap
  // compares a type parameter by its constraint, and a type argument doesn't
  // have to take what the constraint takes.
  bool ignore_cap = !has_typeparam_outside_args(type);

  // Of the value patterns, only a qualifying primitive takes every value of its
  // type.
  if((ast_id(pattern) != TK_MATCH_CAPTURE) &&
    (ast_id(pattern) != TK_MATCH_DONTCARE) &&
    !case_expr_matches_type_alone(opt, pattern))
    return TAKEN_NO;

  taken_t result = TAKEN_NO;

  // One side that fits is enough, because the value has the types of all. A `_`
  // in a side is only a subtype of a `_`, and `type` has none.
  for(int i = 0; i < SIDE_COUNT; i++)
  {
    if(sides[i].path.len != path->len)
      continue;

    // The capabilities make no difference, and neither does the type argument.
    if(is_same_typeparam(sides[i].type, type))
      return TAKEN_ALL;

    bool stopped = false;

    if(ignore_cap ?
      is_subtype_ignore_cap_noting_guard(sides[i].type, type, &stopped, opt) :
      is_subtype_noting_guard(sides[i].type, type, &stopped, opt))
      return TAKEN_ALL;

    if(stopped)
      result = TAKEN_UNDECIDED;
  }

  return result;
}

// Whether every value of `type` is a tuple with `count` elements.
static bool is_always_tuple(ast_t* type, size_t count)
{
  switch(ast_id(type))
  {
    case TK_TUPLETYPE:
      return ast_childcount(type) == count;

    case TK_UNIONTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(!is_always_tuple(child, count))
          return false;
      }

      return true;

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);
      bool r = (unfolded != NULL) && is_always_tuple(unfolded, count);
      ast_free_unattached(unfolded);
      return r;
    }

    default:
      return false;
  }
}

// Whether a case without a guard takes every value that reaches both an
// exposure in it and a use in a later case. Then no such value falls through.
//
// `pattern` is the part of the case at `path`, and `type` is the same part of
// the type that the whole case requires. `sides` has the types that the value
// has there: in the operand, and for reaching the exposure and the use. Where
// one of those isn't a tuple, its side has the type of the enclosing part, and
// that part's shorter path. `use_pattern` is the part of the later case at
// `path`, or NULL.
static taken_t takes_shared_values(ast_t* pattern, ast_t* type, side_t* sides,
  path_t* path, access_t* exposure, access_t* use, ast_t* use_pattern,
  pass_opt_t* opt)
{
  // The value has passed what comes before the exposure.
  if(path_is_before(path, &exposure->reach_path))
    return TAKEN_ALL;

  pattern = unwrap_pattern(pattern);

  if((ast_id(pattern) == TK_DONTCAREREF) || (ast_id(pattern) == TK_NONE))
    return TAKEN_ALL;

  // At the path cut, siblings share a path, and required_type gives a `_`.
  if(path->len >= PATH_MAX_DEPTH)
    return TAKEN_NO;

  if(use_pattern != NULL)
    use_pattern = unwrap_pattern(use_pattern);

  token_id literal;

  if(is_bool_literal(pattern, &literal))
  {
    // This case tests its literal after the exposure. So the later case must
    // have tested the same literal before the use.
    token_id use_literal;
    return ((use_pattern != NULL) &&
      (access_constraint(use, path) == CONSTRAINT_FULL) &&
      is_bool_literal(use_pattern, &use_literal) && (literal == use_literal)) ?
      TAKEN_ALL : TAKEN_NO;
  }

  if(!is_multi_tuple(pattern))
    return leaf_takes(pattern, type, sides, path, opt);

  pony_assert(ast_id(type) == TK_TUPLETYPE);
  size_t count = ast_childcount(pattern);

  // The value has to be a tuple of this size, even if every element is a `_`.
  ast_t* owned = ast_from(type, TK_TUPLETYPE);
  side_t unfolded[SIDE_COUNT];
  bool is_tuple = false;

  for(int i = 0; i < SIDE_COUNT; i++)
  {
    unfolded[i] = sides[i];

    if(ast_id(sides[i].type) == TK_TYPEALIASREF)
    {
      ast_t* alias = typealias_unfold(sides[i].type);

      if(alias != NULL)
      {
        ast_append(owned, alias);
        unfolded[i].type = alias;
      }
    }

    if((unfolded[i].path.len == path->len) &&
      is_always_tuple(unfolded[i].type, count))
      is_tuple = true;
  }

  if((use_pattern != NULL) && (!is_multi_tuple(use_pattern) ||
    (ast_childcount(use_pattern) != count)))
    use_pattern = NULL;

  taken_t result = is_tuple ? TAKEN_ALL : TAKEN_NO;

  for(size_t e = 0; (e < count) && (result != TAKEN_NO); e++)
  {
    path_t child = path_child(path, e);
    side_t children[SIDE_COUNT];
    child_sides(unfolded, path, count, e, children);

    // A tuple is an Any only if each of its elements is one.
    for(int i = 0; i < SIDE_COUNT; i++)
    {
      if((unfolded[i].path.len == path->len) &&
        is_top_type(unfolded[i].type, true, opt))
        children[i].path = child;
    }

    taken_t r = takes_shared_values(ast_childidx(pattern, e),
      ast_childidx(type, e), children, &child, exposure, use,
      (use_pattern != NULL) ? ast_childidx(use_pattern, e) : NULL, opt);

    if(r < result)
      result = r;
  }

  ast_free_unattached(owned);
  return result;
}

// The type that a case without a guard requires of a value that it takes, or
// NULL if it has a guard. `type` is the type of its pattern, from
// held_case_type. Returns a new tree.
static ast_t* whole_requirement(ast_t* the_case, ast_t* type, path_t* root,
  pass_opt_t* opt)
{
  AST_GET_CHILDREN(the_case, pattern, guard);

  if(ast_id(guard) != TK_NONE)
    return NULL;

  access_t whole;
  memset(&whole, 0, sizeof(access_t));
  whole.cap_path = *root;
  whole.reach_path = *root;
  whole.type = type;
  whole.kind = ACCESS_CAPTURE;
  return required_type(&whole, pattern, type, root, opt);
}

// Checks every exposure of `c1` against every use of `c2`. Reports the first
// definite conflict and returns false. There's no conflict if a check proves
// that one value can't reach both, if the capabilities can alias one object, if
// split_conflict returns OVERLAP_NO, or if `c1` takes every value that reaches
// both. `full` is the type that `c1` requires of a value that it takes, or NULL
// if it has a guard. A conflict isn't definite if one of these checks stopped
// before it decided, or if a bound is too large to split. The first such
// conflict goes to `*pending` if that is NULL, and the check goes on. `shared`
// has an entry for each access of `c1` with each access of `c2`, and every call
// for one pair of cases takes the same array.
static bool check_cases(ast_t* operand, leaf_list_t* positions, ast_t* c1,
  ast_t* full, access_list_t* a1, ast_t* c2, access_list_t* a2,
  pair_overlap_t* shared, errorframe_t* pending, pass_opt_t* opt)
{
  for(size_t i = 0; i < a1->count; i++)
  {
    access_t* exposure = &a1->items[i];

    if(!exposure->exposed)
      continue;

    for(size_t j = 0; j < a2->count; j++)
    {
      access_t* use = &a2->items[j];
      overlap_t reach = accesses_overlap(&shared[(i * a2->count) + j], c1,
        exposure, c2, use, opt);

      if(reach != OVERLAP_NO)
        reach = overlap_all(reach, access_reach(operand, exposure, opt));

      if(reach != OVERLAP_NO)
        reach = overlap_all(reach, access_reach(operand, use, opt));

      if((reach == OVERLAP_NO) ||
        ((reach == OVERLAP_INDETERMINATE) && (*pending != NULL)))
        continue;

      ast_t* owned = ast_from(exposure->node, TK_TUPLETYPE);
      leaf_t e_leaf;
      leaf_t u_leaf;
      overlap_t conflict = OVERLAP_NO;

      if(pair_conflicts(positions, exposure, use, owned, &e_leaf, &u_leaf,
        opt))
      {
        taken_t taken = TAKEN_NO;

        if(full != NULL)
        {
          path_t root;
          root.len = 0;
          side_t sides[SIDE_COUNT] = {{operand, root},
            {exposure->required, root}, {use->required, root}};
          taken = takes_shared_values(ast_child(c1), full, sides, &root,
            exposure, use, ast_child(c2), opt);
        }

        // split_conflict is much slower, so it's last.
        if(taken != TAKEN_ALL)
          conflict = split_conflict(operand, exposure, use, reach, opt);

        if(taken == TAKEN_UNDECIDED)
          conflict = overlap_all(conflict, OVERLAP_INDETERMINATE);
      }

      if(conflict == OVERLAP_MAYBE)
      {
        errorframe_t frame = conflict_frame(exposure, &e_leaf, use, &u_leaf,
          false, opt);
        errorframe_report(&frame, opt->check.errors);
      } else if((conflict == OVERLAP_INDETERMINATE) && (*pending == NULL)) {
        *pending = conflict_frame(exposure, &e_leaf, use, &u_leaf, true, opt);
      }

      ast_free_unattached(owned);

      if(conflict == OVERLAP_MAYBE)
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

// The type of the case's pattern, as the captures and the parameters of eq hold
// it: a value in a `(C iso^ | C val)` is a `C val`. A new type is in `owned`.
static ast_t* held_case_type(ast_t* the_case, ast_t* owned, pass_opt_t* opt)
{
  ast_t* type = ast_type(the_case);
  ast_t* held = fold_as_held(type, NULL, opt);

  if(held != type)
    ast_append(owned, held);

  return held;
}

// The tuples that a value of `type` can be if `type` is a type parameter or a
// viewpoint that can only be a tuple, as in an `iftype A <: (C iso, U8)`. NULL
// for any other type. Each element keeps all the capabilities that it can have.
// The caller frees the result.
static ast_t* operand_tuples(pass_opt_t* opt, ast_t* type)
{
  if((ast_id(type) != TK_TYPEPARAMREF) && (ast_id(type) != TK_ARROW))
    return NULL;

  ast_t* tuple = type_tuple_bound(opt, type);

  if(tuple == NULL)
    return NULL;

  ast_free_unattached(tuple);
  return type_condition_alts(opt, type, COND_PARAMS_BOUND, NULL);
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

  ast_t* tuples = operand_tuples(opt, operand_type);

  access_list_t* accesses = (access_list_t*)ponyint_pool_alloc_size(
    case_count * sizeof(access_list_t));
  memset(accesses, 0, case_count * sizeof(access_list_t));
  ast_t** types = (ast_t**)ponyint_pool_alloc_size(
    case_count * sizeof(ast_t*));
  ast_t* owned = ast_from(cases, TK_TUPLETYPE);
  bool exposed = false;
  size_t i = 0;

  // The positions in the operand are the elements of the tuple.
  if(tuples != NULL)
  {
    ast_append(owned, tuples);
    operand_type = tuples;
  }

  for(ast_t* the_case = ast_child(cases); the_case != NULL;
    the_case = ast_sibling(the_case))
  {
    // A case that failed its own checks has an error type, or no type when
    // it failed early; don't add to its errors.
    if((ast_type(the_case) == NULL) || is_typecheck_error(ast_type(the_case)))
    {
      free_accesses(accesses, case_count);
      ponyint_pool_free_size(case_count * sizeof(ast_t*), types);
      ast_free_unattached(owned);
      return true;
    }

    types[i] = held_case_type(the_case, owned, opt);
    case_accesses(the_case, types[i], &accesses[i], owned, opt);

    if((the_case != ast_childlast(cases)) && any_exposed(&accesses[i]))
      exposed = true;

    i++;
  }

  bool ok = true;

  if(exposed)
  {
    ast_t* alts = expand_type_alternatives(operand_type, MAX_ALTERNATIVES,
      opt);

    if(alts == NULL)
    {
      // Too many alternatives: the operand type as one alternative is
      // conservative. Its ephemeral positions sit at or above every ephemeral
      // element, and an access is ruled out only when no value of the whole
      // operand type can reach it.
      alts = ast_from(operand_type, TK_UNIONTYPE);
      ast_append(alts, operand_type);
    }

    path_t root;
    root.len = 0;
    ast_t** full = (ast_t**)ponyint_pool_alloc_size(
      case_count * sizeof(ast_t*));
    i = 0;

    for(ast_t* the_case = ast_child(cases); the_case != NULL;
      the_case = ast_sibling(the_case), i++)
    {
      for(size_t j = 0; j < accesses[i].count; j++)
      {
        access_t* access = &accesses[i].items[j];
        access->required = required_type(access, ast_child(the_case), types[i],
          &root, opt);
        ast_append(owned, access->required);
      }

      full[i] = whole_requirement(the_case, types[i], &root, opt);

      if(full[i] != NULL)
        ast_append(owned, full[i]);
    }

    // A definite conflict ends the check. A conflict that rests on a check
    // that stopped before it decided is reported only when the check finds
    // no definite one.
    errorframe_t pending = NULL;

    // check_cases's `shared` for each pair of cases, or NULL.
    size_t shared_len = case_count * case_count;
    pair_overlap_t** shared = (pair_overlap_t**)ponyint_pool_alloc_size(
      shared_len * sizeof(pair_overlap_t*));
    memset(shared, 0, shared_len * sizeof(pair_overlap_t*));

    for(ast_t* alt = ast_child(alts); ok && (alt != NULL);
      alt = ast_sibling(alt))
    {
      for(size_t c = 0; c < case_count; c++)
      {
        for(size_t j = 0; j < accesses[c].count; j++)
          accesses[c].items[j].reach_known = false;
      }

      leaf_list_t positions = {NULL, 0, 0};
      ephemeral_positions(alt, &root, &positions, opt);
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

          ok = check_cases(alt, &positions, c1, full[i1], &accesses[i1], c2,
            &accesses[i2], *pair, &pending, opt);
        }
      }

      leaf_list_free(&positions);
    }

    ponyint_pool_free_size(case_count * sizeof(ast_t*), full);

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

    ast_free_unattached(alts);
  }

  free_accesses(accesses, case_count);
  ponyint_pool_free_size(case_count * sizeof(ast_t*), types);
  ast_free_unattached(owned);
  return ok;
}
