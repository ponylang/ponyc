#include "matchfallthrough.h"
#include "match.h"
#include "../pass/expr.h"
#include "../type/cap.h"
#include "../type/matchtype.h"
#include "../type/subtype.h"
#include "../type/typealias.h"
#include "../type/typeparam.h"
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
#define TYPES_DISJOINT_MAX_DEPTH 32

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
} access_t;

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
  // path, so reachable() treats every cut position as reachable.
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

static void case_accesses(ast_t* the_case, access_list_t* list, ast_t* owned)
{
  AST_GET_CHILDREN(the_case, pattern, guard, body);
  path_t root;
  root.len = 0;
  collect_accesses(pattern, ast_type(the_case), &root, list, owned);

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
// is aliased: an iso^ or trn^, or a type parameter that can be one.
static bool has_ephemeral_iso_or_trn(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    {
      token_id cap = type_cap(type);
      token_id eph = type_eph(type);

      if(eph != TK_EPHEMERAL)
        return false;

      cap_aliasing(&cap, &eph);
      return eph == TK_EPHEMERAL;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    {
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(has_ephemeral_iso_or_trn(child))
          return true;
      }

      return false;
    }

    case TK_ARROW:
      return has_ephemeral_iso_or_trn(ast_childidx(type, 1));

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return false;

      bool result = has_ephemeral_iso_or_trn(unfolded);
      ast_free_unattached(unfolded);
      return result;
    }

    default:
      return false;
  }
}

// Positions in an operand alternative that are ephemeral iso or trn.
//
// An intersection with a tuple member, such as ((C iso, C iso) & Any iso),
// takes its positions from its tuple members. Every value of the intersection
// is a value of each tuple member. is_isect_match_x in type/matchtype.c
// accepts a case only when every member of an operand intersection accepts
// it, so no case binds an element beyond what the tuple member's element type
// allows. If it accepted a case that only another member accepts, a later
// case could bind as iso an element that an earlier case exposed.
static void ephemeral_positions(ast_t* type, path_t* path, leaf_list_t* out)
{
  if(ast_id(type) == TK_ISECTTYPE)
  {
    bool has_tuple = false;

    for(ast_t* member = ast_child(type); member != NULL;
      member = ast_sibling(member))
    {
      if(ast_id(member) == TK_TUPLETYPE)
      {
        ephemeral_positions(member, path, out);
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
      ephemeral_positions(elem, &child, out);
    }

    return;
  }

  if(has_ephemeral_iso_or_trn(type))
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

// Whether two types share no runtime type. For a top type vs a tuple, checks
// each element directly so MATCHTYPE_DENY_CAP or MATCHTYPE_DENY_NODESC from
// is_matchtype() doesn't hide a rejecting element (such as a class marked
// \nosupertype\). At leaves, both directions of is_matchtype() must reject
// because it is asymmetric; types that only fail capability checks still share
// a runtime type.
static bool types_disjoint_depth(ast_t* a, ast_t* b, pass_opt_t* opt,
  size_t depth)
{
  if((a == NULL) || (b == NULL) || (ast_id(a) == TK_DONTCARETYPE) ||
    (ast_id(b) == TK_DONTCARETYPE) || (depth >= TYPES_DISJOINT_MAX_DEPTH))
    return false;

  if(ast_id(a) == TK_ARROW)
    return types_disjoint_depth(ast_childidx(a, 1), b, opt, depth + 1);

  if(ast_id(b) == TK_ARROW)
    return types_disjoint_depth(a, ast_childidx(b, 1), opt, depth + 1);

  if(ast_id(a) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(a);
    if(unfolded == NULL)
      return false;

    bool r = types_disjoint_depth(unfolded, b, opt, depth + 1);
    ast_free_unattached(unfolded);
    return r;
  }

  if(ast_id(b) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(b);
    if(unfolded == NULL)
      return false;

    bool r = types_disjoint_depth(a, unfolded, opt, depth + 1);
    ast_free_unattached(unfolded);
    return r;
  }

  if(ast_id(a) == TK_UNIONTYPE)
  {
    for(ast_t* child = ast_child(a); child != NULL; child = ast_sibling(child))
    {
      if(!types_disjoint_depth(child, b, opt, depth + 1))
        return false;
    }

    return true;
  }

  if(ast_id(b) == TK_UNIONTYPE)
  {
    for(ast_t* child = ast_child(b); child != NULL; child = ast_sibling(child))
    {
      if(!types_disjoint_depth(a, child, opt, depth + 1))
        return false;
    }

    return true;
  }

  if(ast_id(a) == TK_ISECTTYPE)
  {
    for(ast_t* child = ast_child(a); child != NULL; child = ast_sibling(child))
    {
      if(types_disjoint_depth(child, b, opt, depth + 1))
        return true;
    }

    return false;
  }

  if(ast_id(b) == TK_ISECTTYPE)
  {
    for(ast_t* child = ast_child(b); child != NULL; child = ast_sibling(child))
    {
      if(types_disjoint_depth(a, child, opt, depth + 1))
        return true;
    }

    return false;
  }

  if((ast_id(a) == TK_TUPLETYPE) && (ast_id(b) == TK_TUPLETYPE))
  {
    if(ast_childcount(a) != ast_childcount(b))
      return true;

    ast_t* ac = ast_child(a);
    ast_t* bc = ast_child(b);

    while(ac != NULL)
    {
      if(types_disjoint_depth(ac, bc, opt, depth + 1))
        return true;

      ac = ast_sibling(ac);
      bc = ast_sibling(bc);
    }

    return false;
  }

  if((ast_id(a) == TK_NOMINAL) && is_top_type(a, true, opt) &&
    (ast_id(b) == TK_TUPLETYPE))
  {
    for(ast_t* child = ast_child(b); child != NULL; child = ast_sibling(child))
    {
      if(types_disjoint_depth(a, child, opt, depth + 1))
        return true;
    }

    return false;
  }

  if((ast_id(b) == TK_NOMINAL) && is_top_type(b, true, opt) &&
    (ast_id(a) == TK_TUPLETYPE))
  {
    for(ast_t* child = ast_child(a); child != NULL; child = ast_sibling(child))
    {
      if(types_disjoint_depth(b, child, opt, depth + 1))
        return true;
    }

    return false;
  }

  if((ast_id(a) == TK_TYPEPARAMREF) &&
    ((ast_id(b) == TK_TUPLETYPE) || (ast_id(b) == TK_TYPEPARAMREF) ||
      ((ast_id(b) == TK_NOMINAL) && is_top_type(b, true, opt))))
  {
    ast_t* upper = typeparam_upper(a);
    if(upper == NULL)
      return false;

    bool r = types_disjoint_depth(upper, b, opt, depth + 1);
    ast_free_unattached(upper);
    return r;
  }

  if((ast_id(b) == TK_TYPEPARAMREF) &&
    ((ast_id(a) == TK_TUPLETYPE) ||
      ((ast_id(a) == TK_NOMINAL) && is_top_type(a, true, opt))))
  {
    ast_t* upper = typeparam_upper(b);
    if(upper == NULL)
      return false;

    bool r = types_disjoint_depth(a, upper, opt, depth + 1);
    ast_free_unattached(upper);
    return r;
  }

  return (is_matchtype(a, b, NULL, opt) == MATCHTYPE_REJECT) &&
    (is_matchtype(b, a, NULL, opt) == MATCHTYPE_REJECT);
}

static bool types_disjoint(ast_t* a, ast_t* b, pass_opt_t* opt)
{
  return types_disjoint_depth(a, b, opt, 0);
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

// Whether some value of operand alternative `operand` can satisfy both
// patterns, each limited as its side says.
static bool reachable(ast_t* operand, ast_t* p1, ast_t* t1, side_t* s1,
  ast_t* p2, ast_t* t2, side_t* s2, path_t* path, pass_opt_t* opt)
{
  // Below the path cut, siblings share a path, so nothing can be ruled out.
  if(path->len >= PATH_MAX_DEPTH)
    return true;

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
    return true;

  if((c1 != CONSTRAINT_NONE) && (path->len == s1->at.len) &&
    path_is_prefix(path, &s1->at))
    t1 = s1->type;

  if((c2 != CONSTRAINT_NONE) && (path->len == s2->at.len) &&
    path_is_prefix(path, &s2->at))
    t2 = s2->type;

  bool tuple1 = (c1 != CONSTRAINT_NONE) && is_multi_tuple(p1);
  bool tuple2 = (c2 != CONSTRAINT_NONE) && is_multi_tuple(p2);

  if(tuple1 || tuple2)
  {
    size_t arity = tuple1 ? ast_childcount(p1) : ast_childcount(p2);

    if(tuple1 && tuple2 && (ast_childcount(p2) != arity))
      return false;

    if((operand != NULL) && (ast_id(operand) == TK_TUPLETYPE) &&
      (ast_childcount(operand) != arity))
      return false;

    // A non-tuple pattern whose type is a tuple type constrains each element
    // by that type's element type, and stays the pattern node for the
    // elements.
    bool leaf1 = !tuple1 && (c1 != CONSTRAINT_NONE) &&
      (ast_id(t1) == TK_TUPLETYPE);
    bool leaf2 = !tuple2 && (c2 != CONSTRAINT_NONE) &&
      (ast_id(t2) == TK_TUPLETYPE);

    if((leaf1 && (ast_childcount(t1) != arity)) ||
      (leaf2 && (ast_childcount(t2) != arity)))
      return false;

    // A pattern of any other type must still share a runtime type with the
    // operand here.
    if(!tuple1 && !leaf1 && (c1 != CONSTRAINT_NONE) &&
      types_disjoint(operand, leaf_requirement(p1, t1, c1, opt), opt))
      return false;

    if(!tuple2 && !leaf2 && (c2 != CONSTRAINT_NONE) &&
      types_disjoint(operand, leaf_requirement(p2, t2, c2, opt), opt))
      return false;

    ast_t* o_child = ((operand != NULL) && (ast_id(operand) == TK_TUPLETYPE))
      ? ast_child(operand) : NULL;
    ast_t* p1_child = tuple1 ? ast_child(p1) : (leaf1 ? p1 : NULL);
    ast_t* t1_child = (tuple1 || leaf1) ? ast_child(t1) : NULL;
    ast_t* p2_child = tuple2 ? ast_child(p2) : (leaf2 ? p2 : NULL);
    ast_t* t2_child = (tuple2 || leaf2) ? ast_child(t2) : NULL;

    for(size_t i = 0; i < arity; i++)
    {
      path_t child = path_child(path, i);

      if(!reachable(o_child, p1_child, t1_child, s1, p2_child, t2_child, s2,
        &child, opt))
        return false;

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

    return true;
  }

  // Two leaves, or one leaf and no constraint.
  token_id b1;
  token_id b2;

  if((c1 != CONSTRAINT_NONE) && (c2 != CONSTRAINT_NONE) &&
    (c1 != CONSTRAINT_VALUE_TYPE) && (c2 != CONSTRAINT_VALUE_TYPE) &&
    is_bool_literal(p1, &b1) && is_bool_literal(p2, &b2) && (b1 != b2))
    return false;

  ast_t* r1 = (c1 == CONSTRAINT_NONE) ? NULL :
    leaf_requirement(p1, t1, c1, opt);
  ast_t* r2 = (c2 == CONSTRAINT_NONE) ? NULL :
    leaf_requirement(p2, t2, c2, opt);

  if(types_disjoint(r1, r2, opt))
    return false;

  if(types_disjoint(operand, r1, opt) || types_disjoint(operand, r2, opt))
    return false;

  return true;
}

static void report_conflict(access_t* exposure, leaf_t* e_leaf,
  access_t* use, leaf_t* u_leaf, pass_opt_t* opt)
{
  const char* text;
  bool element = u_leaf->path.len > 0;

  switch(use->kind)
  {
    case ACCESS_CAPTURE:
      text = element ?
        "this case can bind an element of the match operand as %s, but an "
        "earlier case can expose it as %s and fall through; these "
        "capabilities can't alias one object" :
        "this case can bind the match operand as %s, but an earlier case can "
        "expose it as %s and fall through; these capabilities can't alias "
        "one object";
      break;

    case ACCESS_VALUE:
      text = element ?
        "this case can pass an element of the match operand to eq() as %s, "
        "but an earlier case can expose it as %s and fall through; these "
        "capabilities can't alias one object" :
        "this case can pass the match operand to eq() as %s, but an earlier "
        "case can expose it as %s and fall through; these capabilities can't "
        "alias one object";
      break;

    default:
      text = "this case can pass a capture of the match operand to a value "
        "pattern as %s, but an earlier case can expose it as %s and fall "
        "through; these capabilities can't alias one object";
      break;
  }

  errorframe_t frame = NULL;
  ast_error_frame(&frame, use->node, text,
    ast_print_type(u_leaf->type, opt->strtab),
    ast_print_type(e_leaf->type, opt->strtab));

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

  errorframe_report(&frame, opt->check.errors);
}

// Compares what `exposure` exposes with what `use` uses, at each ephemeral
// operand position that both touch. Reports and returns false on a conflict.
static bool check_pair(leaf_list_t* positions, access_t* exposure,
  access_t* use, pass_opt_t* opt)
{
  ast_t* owned = ast_from(exposure->node, TK_TUPLETYPE);
  leaf_list_t e_leaves = {NULL, 0, 0};
  leaf_list_t u_leaves = {NULL, 0, 0};
  type_leaves(exposure->type, &exposure->cap_path, &e_leaves, owned);
  type_leaves(use->type, &use->cap_path, &u_leaves, owned);
  bool ok = true;

  for(size_t q = 0; ok && (q < positions->count); q++)
  {
    path_t* position = &positions->items[q].path;

    for(size_t i = 0; ok && (i < e_leaves.count); i++)
    {
      if(!leaf_touches(&e_leaves.items[i], position))
        continue;

      for(size_t j = 0; ok && (j < u_leaves.count); j++)
      {
        if(!leaf_touches(&u_leaves.items[j], position))
          continue;

        if(!is_alias_compat_type(e_leaves.items[i].type,
          u_leaves.items[j].type, opt))
        {
          report_conflict(exposure, &e_leaves.items[i], use,
            &u_leaves.items[j], opt);
          ok = false;
        }
      }
    }
  }

  leaf_list_free(&e_leaves);
  leaf_list_free(&u_leaves);
  ast_free_unattached(owned);
  return ok;
}

static bool check_cases(ast_t* operand, leaf_list_t* positions, ast_t* c1,
  access_list_t* a1, ast_t* c2, access_list_t* a2, pass_opt_t* opt)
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
    s1.limited = exposure->kind != ACCESS_CAPTURE;
    s1.limit = exposure->reach_path;
    s1.at = exposure->cap_path;
    s1.type = exposure->type;

    for(size_t j = 0; j < a2->count; j++)
    {
      access_t* use = &a2->items[j];
      side_t s2;
      s2.limited = use->kind != ACCESS_CAPTURE;
      s2.limit = use->reach_path;
      s2.at = use->cap_path;
      s2.type = use->type;

      if(!reachable(operand, p1, t1, &s1, p2, t2, &s2, &root, opt))
        continue;

      if(!check_pair(positions, exposure, use, opt))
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

bool check_match_fallthrough(pass_opt_t* opt, ast_t* match)
{
  pony_assert(ast_id(match) == TK_MATCH);
  AST_GET_CHILDREN(match, expr, cases, else_clause);
  ast_t* operand_type = ast_type(expr);

  if((operand_type == NULL) || !has_ephemeral_iso_or_trn(operand_type))
    return true;

  size_t case_count = ast_childcount(cases);

  if(case_count < 2)
    return true;

  access_list_t* accesses = (access_list_t*)ponyint_pool_alloc_size(
    case_count * sizeof(access_list_t));
  memset(accesses, 0, case_count * sizeof(access_list_t));
  ast_t* owned = ast_from(cases, TK_TUPLETYPE);
  bool any_exposed = false;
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

    case_accesses(the_case, &accesses[i], owned);

    for(size_t j = 0; j < accesses[i].count; j++)
    {
      if(accesses[i].items[j].exposed && (the_case != ast_childlast(cases)))
        any_exposed = true;
    }

    i++;
  }

  bool ok = true;

  if(any_exposed)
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

    for(size_t a = 0; ok && (a < alt_count); a++)
    {
      leaf_list_t positions = {NULL, 0, 0};
      ephemeral_positions(alts[a], &root, &positions);
      size_t i1 = 0;

      for(ast_t* c1 = ast_child(cases); ok && (positions.count > 0) &&
        (c1 != NULL); c1 = ast_sibling(c1), i1++)
      {
        size_t i2 = i1 + 1;

        for(ast_t* c2 = ast_sibling(c1); ok && (c2 != NULL);
          c2 = ast_sibling(c2), i2++)
        {
          ok = check_cases(alts[a], &positions, c1, &accesses[i1], c2,
            &accesses[i2], opt);
        }
      }

      leaf_list_free(&positions);
    }

    for(size_t a = 0; a < alt_count; a++)
      ast_free_unattached(alts[a]);
  }

  free_accesses(accesses, case_count);
  ast_free_unattached(owned);
  return ok;
}
