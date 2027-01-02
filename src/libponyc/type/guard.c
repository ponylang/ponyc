#include "guard.h"
#include "union_fold.h"
#include "alias.h"
#include "assemble.h"
#include "cap.h"
#include "isect.h"
#include "lookup.h"
#include "overlap.h"
#include "reify.h"
#include "subtype.h"
#include "type_assume.h"
#include "typealias.h"
#include "typeparam.h"
#include "type_pairs.h"
#include "viewpoint.h"
#include "../ast/astbuild.h"
#include "../ast/id.h"
#include "../ast/printbuf.h"
#include "../ast/symtab.h"
#include "../expr/infer.h"
#include "../pkg/package.h"
#include "../pkg/program.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct alias_visit_t
{
  ast_t* def;
  const struct alias_visit_t* prev;
} alias_visit_t;

typedef enum
{
  REFUTE_CAP_CONSTRAINT,
  REFUTE_CAP_SUB,
  REFUTE_CAP_VALUE_INHABITED
} refute_cap_t;

typedef struct unrefuted_t
{
  ast_t* l;
  ast_t* r;
  uint64_t hash;
  refute_cap_t cap_mode;
  bool indet;
} unrefuted_t;

// The pairs that guard_refute has finished and not refuted. The bounds of two
// type parameters give a pair for each two of them, and each of those can give
// the same pairs again. Without this, the work multiplies with each type
// parameter that bounds another.
typedef struct unrefuted_vec_t
{
  unrefuted_t* items;
  size_t count;
  size_t alloc;
} unrefuted_vec_t;

// How much of the C stack a refutation with its conjunction searches, or an
// enumeration of capabilities, can use for the levels of its types. A check
// that needs more has no definite answer. A Pony program that uses libponyc can
// check types on a scheduler thread, which can have a stack of 1 MB (see
// OVERLAP_MAX_DEPTH in overlap.c).
//
// The unit is about 150 bytes in a debug build for x86-64, so the limit is
// about 660 KB there. That leaves room for the overlap check that a refutation
// can end in. The numbers below the limit are about what the functions of each
// recursive call use together. The limit doesn't count every chain of type
// parameters that each name the next one in their constraints. It also doesn't
// count a collection of members without a search, or a search of one type for
// bare types (has_bare_tp, type_allows_bare_leaves).
//
// A check that another check starts has a limit of its own, so the two can use
// more than 1 MB together. Otherwise, the result of a check would depend on the
// check around it, and results are kept for other checks.
#define GUARD_DEPTH_LIMIT 4400
#define DEPTH_REFUTE 5
#define DEPTH_REFUTE_BY_CONJ 4
#define DEPTH_CONJ 4
#define DEPTH_CONJ_ATOMS 6
#define DEPTH_CONJ_PAIR 5
#define DEPTH_CONJ_TUPLE 9
#define DEPTH_COLLECT 6
#define DEPTH_FILTER_DECL 6
#define DEPTH_CAPS 4
#define DEPTH_CAPS_UNION 1
#define DEPTH_EXCLUDES_BARE 3

// A pair in progress. The outermost entry has no pair (refute_from_outside).
// All entries share the caller's `unrefuted`. `depth` counts towards
// GUARD_DEPTH_LIMIT.
typedef struct refute_cycle_t
{
  ast_t* l;
  ast_t* r;
  refute_cap_t cap_mode;
  size_t depth;
  unrefuted_vec_t* unrefuted;
  const struct refute_cycle_t* prev;
} refute_cycle_t;

static bool alias_visit_has(const alias_visit_t* visit, ast_t* def)
{
  for(; visit != NULL; visit = visit->prev)
  {
    if(visit->def == def)
      return true;
  }

  return false;
}

static void unrefuted_init(unrefuted_vec_t* v)
{
  memset(v, 0, sizeof(unrefuted_vec_t));
}

static void unrefuted_rollback(unrefuted_vec_t* v, size_t count)
{
  while(v->count > count)
  {
    v->count--;
    ast_free_unattached(v->items[v->count].l);
    ast_free_unattached(v->items[v->count].r);
  }
}

static void unrefuted_free(unrefuted_vec_t* v)
{
  unrefuted_rollback(v, 0);

  if(v->items != NULL)
    ponyint_pool_free_size(v->alloc * sizeof(unrefuted_t), v->items);
}

static refute_cycle_t refute_from_outside(unrefuted_vec_t* unrefuted)
{
  refute_cycle_t outside = {NULL, NULL, REFUTE_CAP_CONSTRAINT, 0,
    unrefuted, NULL};
  return outside;
}

static bool refute_cycle_has(const refute_cycle_t* cycle, ast_t* l, ast_t* r,
  refute_cap_t cap_mode)
{
  for(; cycle != NULL; cycle = cycle->prev)
  {
    if((cycle->cap_mode == cap_mode) &&
      type_assume_same(l, cycle->l, true) &&
      type_assume_same(r, cycle->r, true))
      return true;
  }

  return false;
}

static bool origin_belongs_to_owner(ast_t* origin, ast_t* owner)
{
  if((origin == NULL) || (owner == NULL))
    return false;

  if(ast_id(origin) != TK_IFTYPEGUARD)
    return false;

  for(ast_t* n = origin; n != NULL; n = ast_parent(n))
  {
    if(n == owner)
      return true;
  }

  return false;
}

void guard_strip_method_narrowings(ast_t* ast, ast_t* narrowing_owner)
{
  if((ast == NULL) || (narrowing_owner == NULL))
    return;

  pony_assert((ast_id(narrowing_owner) == TK_FUN) ||
    (ast_id(narrowing_owner) == TK_BE) ||
    (ast_id(narrowing_owner) == TK_NEW));

  if(ast_id(ast) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(ast);

    // A narrowing in a method's guard is of the declared type parameter, or of
    // an earlier narrowing in the same guard. So the root is the declaration.
    if(origin_belongs_to_owner(typeparam_origin(def), narrowing_owner))
    {
      ast_setdata(ast, typeparam_root(def));
      typeparam_set_cap(ast);
    }
  }

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
    guard_strip_method_narrowings(child, narrowing_owner);
}

static void rebind_method_tp_pass1(ast_t* ast, ast_t* src_tps, ast_t* dst_tps,
  size_t dst_count)
{
  if(ast == NULL)
    return;

  if(ast_id(ast) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(ast);

    if(def != NULL)
    {
      int idx = typeparam_root_index(src_tps, typeparam_root(def));

      if((idx >= 0) && ((size_t)idx < dst_count))
        ast_setdata(ast, ast_childidx(dst_tps, (size_t)idx));
    }
  }

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
    rebind_method_tp_pass1(child, src_tps, dst_tps, dst_count);
}

static bool is_direct_child_of(ast_t* node, ast_t* list)
{
  for(ast_t* c = ast_child(list); c != NULL; c = ast_sibling(c))
  {
    if(c == node)
      return true;
  }

  return false;
}

void guard_refresh_method_typeparam_caps(ast_t* ast, ast_t* typeparams)
{
  if(ast == NULL)
    return;

  if(ast_id(ast) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(ast);

    if((def != NULL) && is_direct_child_of(def, typeparams))
      typeparam_set_cap(ast);
  }

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
    guard_refresh_method_typeparam_caps(child, typeparams);
}

void guard_rebind_method_typeparams(ast_t* ast, ast_t* src_tps,
  ast_t* dst_tps)
{
  if((ast == NULL) || (src_tps == NULL) || (dst_tps == NULL))
    return;

  size_t dst_count = ast_childcount(dst_tps);

  if(dst_count == 0)
    return;

  rebind_method_tp_pass1(ast, src_tps, dst_tps, dst_count);
  guard_refresh_method_typeparam_caps(ast, dst_tps);
}

ast_t* guard_dup_rebound_typeparams(ast_t* tps)
{
  if(tps == NULL)
    return NULL;

  ast_t* dup = ast_dup(tps);

  if(ast_id(dup) == TK_TYPEPARAMS)
    guard_rebind_method_typeparams(dup, tps, dup);

  return dup;
}

struct guard_bounds_t
{
  // An `and` guard that isn't attached to the program. Each clause holds
  // copies of its two types, and the store with its narrowed type parameter if
  // it has one. typeparam_parent finds an earlier narrowing of the same type
  // parameter through this shape, as it does in a written `and` guard.
  ast_t* guard;

  // The narrowings of type parameters whose constraints lead to a narrowed one,
  // in the store of a clause that isn't in `guard`.
  ast_t* dependent;

  // Whether bounds_close_cycles has run.
  bool cycles_closed;
  bool omits_clause;
};

// The last narrowing of `root` in `store`.
static ast_t* narrowing_in(ast_t* store, ast_t* root)
{
  ast_t* found = NULL;

  for(ast_t* tp = ast_child(store); tp != NULL; tp = ast_sibling(tp))
  {
    if(typeparam_root(tp) == root)
      found = tp;
  }

  return found;
}

// The narrowing of `root` in the last clause of `guard` that has one.
static ast_t* bounds_last_narrowing(ast_t* guard, ast_t* root)
{
  ast_t* found = NULL;

  for(ast_t* clause = ast_child(guard); clause != NULL;
    clause = ast_sibling(clause))
  {
    ast_t* n = narrowing_in(ast_childidx(clause, 2), root);

    if(n != NULL)
      found = n;
  }

  return found;
}

static void bounds_narrow(ast_t* guard, ast_t* type)
{
  for(ast_t* clause = ast_child(guard); clause != NULL;
    clause = ast_sibling(clause))
  {
    ast_t* store = ast_childidx(clause, 2);

    if(ast_id(store) == TK_TYPEPARAMS)
      typeparam_narrow(type, store);
  }
}

// Unfold the aliases in `type`, the constraint of a narrowing, that name a type
// parameter, but not the ones in the type arguments of a named type. With
// `type Id[X] is X`, a constraint Id[B] can close a cycle just like B, and the
// code that looks for cycles has to see that. `type` must have a parent.
static void bounds_unfold_aliases(ast_t* type)
{
  if((ast_id(type) == TK_TYPEALIASREF) && type_has_typeparamref(type))
  {
    ast_t* unfolded = typealias_unfold(type);

    if(unfolded == NULL)
      return;

    ast_replace(&type, unfolded);
  }

  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    case TK_ARROW:
    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
    {
      ast_t* child = ast_child(type);

      while(child != NULL)
      {
        ast_t* next = ast_sibling(child);
        bounds_unfold_aliases(child);
        child = next;
      }

      return;
    }

    default: {}
  }
}

static ast_t* guard_flat_copy(ast_t* type);

static ast_t* bounds_any_narrowing(guard_bounds_t* bounds, ast_t* root);

// bounds_reach, where `seen` holds the definitions already followed. With
// `follow_all`, the constraint of each type parameter counts. If `bounds` isn't
// NULL, that is the constraint of its last narrowing.
static bool bounds_reach_within(ast_t* within, bool follow_all,
  guard_bounds_t* bounds, ast_t* root, ast_t* type, astlist_t** seen)
{
  bool reaches = false;

  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(type);

    if(typeparam_root(def) == root)
      return true;

    if(bounds != NULL)
    {
      ast_t* n = bounds_any_narrowing(bounds, typeparam_root(def));

      if(n != NULL)
        def = n;
    }

    if((!follow_all && ((within == NULL) || (ast_parent(def) != within))) ||
      (astlist_find(*seen, def) != NULL))
      return false;

    *seen = astlist_push(*seen, def);
    return bounds_reach_within(within, follow_all, bounds, root,
      ast_childidx(def, 1), seen);
  }

  ast_t* flat = (ast_id(type) == TK_TYPEALIASREF) ? typealias_unfold(type) :
    guard_flat_copy(type);

  if(flat == NULL)
    return false;

  switch(ast_id(flat))
  {
    case TK_TYPEPARAMREF:
    case TK_TYPEALIASREF:
      reaches = bounds_reach_within(within, follow_all, bounds, root, flat,
        seen);
      break;

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* child = ast_child(flat); (child != NULL) && !reaches;
        child = ast_sibling(child))
        reaches = bounds_reach_within(within, follow_all, bounds, root, child,
          seen);
      break;

    case TK_ARROW:
      reaches = bounds_reach_within(within, follow_all, bounds, root,
        ast_childidx(flat, 1), seen);
      break;

    default: {}
  }

  ast_free_unattached(flat);
  return reaches;
}

// Whether `type` names the type parameter `root` outside the type arguments of
// a named type and the left side of a viewpoint. If `within` isn't NULL, it is
// a list of type parameters, and the constraint of each one that `type` names
// counts too.
static bool bounds_reach(ast_t* within, ast_t* root, ast_t* type)
{
  astlist_t* seen = NULL;
  bool reaches = bounds_reach_within(within, false, NULL, root, type, &seen);
  astlist_free(seen);
  return reaches;
}

// Whether `type` names the type parameter `root` outside type arguments, itself
// or through the constraints of others. If `bounds` isn't NULL, each type
// parameter has the constraint of its last narrowing, even if the reference
// names an older one.
static bool bounds_lead_to(guard_bounds_t* bounds, ast_t* root, ast_t* type)
{
  astlist_t* seen = NULL;
  bool leads = bounds_reach_within(NULL, true, bounds, root, type, &seen);
  astlist_free(seen);
  return leads;
}

// Add each member of `type` to `isect` that isn't there yet.
static void isect_add(ast_t* isect, ast_t* type)
{
  if(ast_id(type) == TK_ISECTTYPE)
  {
    for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      isect_add(isect, c);

    return;
  }

  for(ast_t* c = ast_child(isect); c != NULL; c = ast_sibling(c))
  {
    if(type_same_tree(c, type))
      return;
  }

  ast_append(isect, ast_dup(type));
}

// The intersection of two bounds, which the caller frees. It keeps both, even
// if one gives the other. If both are the same type, it's that type. In a check
// of a recursive type, a bound can have the bounds of all earlier steps, so
// without the check for the same member, it can double at each step.
static ast_t* isect_keeping_both(ast_t* a, ast_t* b)
{
  ast_t* isect = ast_from(a, TK_ISECTTYPE);
  isect_add(isect, a);
  isect_add(isect, b);

  if(ast_childcount(isect) > 1)
    return isect;

  ast_t* only = ast_dup(ast_child(isect));
  ast_set_scope(only, NULL);
  ast_free_unattached(isect);
  return only;
}

// The intersection of two bounds, which the caller frees. It leaves out a bound
// that every type argument within the other one meets. Being a subtype isn't
// enough: C #read is a subtype of C box, but a C val meets only C #read.
//
// It keeps both if one names a type parameter. With Y: Z, the clause Z <: Y can
// make Z's constraint Y, and Y's is Z. Without its declared constraint, Z would
// then have none. Also, to compare the bounds, the compiler compares their
// methods. For a bound such as T[X], the guards of those methods can lead back
// to here with a new type parameter, again and again.
static ast_t* isect_of_bounds(ast_t* a, ast_t* b, pass_opt_t* opt)
{
  if(type_same_tree(a, b))
    return ast_dup(a);

  if(!type_has_typeparamref(a) && !type_has_typeparamref(b))
  {
    if(is_subtype_constraint(a, b, NULL, opt))
      return ast_dup(a);

    if(is_subtype_constraint(b, a, NULL, opt))
      return ast_dup(b);
  }

  return isect_keeping_both(a, b);
}

// Whether a clause with `sub` on its left bounds a type parameter: `sub` is a
// plain reference to one. M! isn't, because a bound on M! doesn't bound M.
static bool clause_can_bound(ast_t* sub)
{
  return is_plain_typeparamref(sub);
}

// Whether `current`, the constraint of the type parameter `root` so far, says
// nothing more about a type argument that is within `sup`. True only for an
// interface with no methods, such as Any #any: with no methods to compare,
// `sup` can name a type parameter here, unlike in isect_of_bounds. If `sup`
// leads to `root`, `root` needs `current` too.
static bool current_adds_nothing(guard_bounds_t* bounds, ast_t* root,
  ast_t* current, ast_t* sup, pass_opt_t* opt)
{
  return is_top_type(current, true, opt) &&
    !bounds_lead_to(bounds, root, sup) &&
    is_subtype_constraint(sup, current, NULL, opt);
}

// As guard_bounds_make. With `leave_out`, a constraint leaves out the one
// before it if that adds nothing.
static guard_bounds_t* bounds_make(ast_t** subs, ast_t** sups, size_t count,
  bool leave_out, pass_opt_t* opt)
{
  guard_bounds_t* bounds = POOL_ALLOC(guard_bounds_t);
  bounds->omits_clause = false;
  bounds->cycles_closed = false;
  bounds->guard = NULL;
  bounds->dependent = NULL;

  for(size_t i = 0; i < count; i++)
  {
    ast_t* sub = subs[i];
    ast_t* sup = sups[i];

    if(bounds->guard == NULL)
    {
      bounds->guard = ast_from(sub, TK_IFTYPEGUARD_AND);
      BUILD(clause, sub, NODE(TK_IFTYPEGUARD, NONE NONE NODE(TK_TYPEPARAMS)));
      bounds->dependent = ast_childidx(clause, 2);
    }

    ast_t* store = NULL;

    // Z <: Z and Z <: (Z | None) give no bound. As a constraint, the right side
    // would make Z bound itself, and a subtype check would never end. Z in a
    // type argument, as in Z <: Get[Z] val, doesn't do that.
    if(clause_can_bound(sub) &&
      !bounds_reach(NULL, typeparam_root((ast_t*)ast_data(sub)), sup))
    {
      ast_t* def = (ast_t*)ast_data(sub);
      ast_t* root = typeparam_root(def);
      ast_t* prev = bounds_last_narrowing(bounds->guard, root);
      ast_t* current = ast_childidx((prev != NULL) ? prev : def, 1);

      // A type parameter with no constraint has itself as its constraint.
      bool self = (ast_id(current) == TK_TYPEPARAMREF) &&
        (typeparam_root((ast_t*)ast_data(current)) == root);
      ast_t* constraint = (self || (leave_out &&
        current_adds_nothing(bounds, root, current, sup, opt))) ?
        ast_dup(sup) : isect_of_bounds(current, sup, opt);

      ast_setflag_tree(constraint, AST_FLAG_SYNTHESIZED);

      BUILD(typeparam, def,
        NODE(TK_TYPEPARAM,
          ID(ast_name(ast_child(def)))
          TREE(constraint)
          NONE));

      ast_setdata(typeparam, root);
      store = ast_from(sub, TK_TYPEPARAMS);
      ast_append(store, typeparam);
    } else {
      bounds->omits_clause = true;
    }

    BUILD(clause, sub,
      NODE(TK_IFTYPEGUARD,
        TREE(ast_dup(sub))
        TREE(ast_dup(sup))
        TREE((store != NULL) ? store : ast_from(sub, TK_NONE))));

    ast_append(bounds->guard, clause);

    // The right side and the new constraint can name the type parameters that
    // the clauses up to this one narrow, this one included.
    if(store != NULL)
    {
      bounds_unfold_aliases(ast_childidx(ast_child(store), 1));
      bounds_narrow(bounds->guard, ast_childidx(ast_child(store), 1));
    }

    bounds_narrow(bounds->guard, ast_childidx(clause, 1));
  }

  return bounds;
}

guard_bounds_t* guard_bounds_make(ast_t** subs, ast_t** sups, size_t count,
  pass_opt_t* opt)
{
  return bounds_make(subs, sups, count, false, opt);
}

bool guard_bounds_omits_clause(guard_bounds_t* bounds)
{
  return bounds->omits_clause;
}

// Add to `found` each type parameter that `bounds` doesn't narrow but whose
// constraint leads to one that it does. Follows the type parameters in `type`
// and in their constraints. Returns whether `type` leads to a narrowed one.
// `seen` has the type parameters whose constraints the search has followed.
static bool bounds_find_dependent(guard_bounds_t* bounds, ast_t* type,
  astlist_t** seen, astlist_t** found)
{
  bool leads = false;

  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(type);
    ast_t* root = typeparam_root(def);

    if((bounds_last_narrowing(bounds->guard, root) != NULL) ||
      (narrowing_in(bounds->dependent, root) != NULL) ||
      astlist_find(*found, def))
    {
      leads = true;
    } else if(!astlist_find(*seen, def)) {
      *seen = astlist_push(*seen, def);

      if(bounds_find_dependent(bounds, ast_childidx(def, 1), seen, found))
      {
        *found = astlist_push(*found, def);
        leads = true;
      }
    }
  }

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    if(bounds_find_dependent(bounds, child, seen, found))
      leads = true;
  }

  return leads;
}

// The last narrowing of the type parameter `root`, or NULL if it has none.
static ast_t* bounds_any_narrowing(guard_bounds_t* bounds, ast_t* root)
{
  ast_t* n = narrowing_in(bounds->dependent, root);
  return (n != NULL) ? n : bounds_last_narrowing(bounds->guard, root);
}

// Whether `ref`, a reference to a type parameter, is the same type without its
// `!` and `^`. `narrowing` is the last narrowing of the type parameter. If it
// makes M a val, M! is M. If it's NULL, this is false for M!.
static bool bounds_same_unmodified(ast_t* ref, ast_t* narrowing)
{
  if(!type_has_eph_modifier(ref))
    return is_plain_typeparamref(ref);

  if((narrowing == NULL) || !cap_series_only_modifiers(ref))
    return false;

  ast_t* narrowed = ast_dup(ref);
  ast_setdata(narrowed, narrowing);
  typeparam_set_cap(narrowed);
  bool same = !cap_tracks_eph(type_start_cap(narrowed));
  ast_free_unattached(narrowed);
  return same;
}

// Append to `out` a copy of each bound that `type` gives and that doesn't lead
// to `root`. Follows the type parameters that do, and appends a reference to
// each of those as it is declared. `seen` has their roots.
static void bounds_outside_cycle(guard_bounds_t* bounds, ast_t* root,
  ast_t* type, astlist_t** seen, ast_t* out)
{
  if(ast_id(type) == TK_ISECTTYPE)
  {
    for(ast_t* child = ast_child(type); child != NULL;
      child = ast_sibling(child))
      bounds_outside_cycle(bounds, root, child, seen, out);

    return;
  }

  // A reference that closes a cycle doesn't name the last narrowing. So look at
  // that one's constraint.
  ast_t* def_root = NULL;
  ast_t* n = NULL;

  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    def_root = typeparam_root((ast_t*)ast_data(type));
    n = bounds_any_narrowing(bounds, def_root);
  }

  if((def_root != NULL) && bounds_same_unmodified(type, n))
  {
    ast_t* def = (ast_t*)ast_data(type);

    if((def_root == root) || (astlist_find(*seen, def_root) != NULL))
      return;

    ast_t* constraint = ast_childidx((n != NULL) ? n : def, 1);

    if(bounds_lead_to(bounds, root, constraint))
    {
      *seen = astlist_push(*seen, def_root);
      ast_t* declared = ast_dup(type);
      type_clear_changes(declared);
      type_set_eph(declared, TK_NONE);
      ast_setdata(declared, def_root);
      typeparam_set_cap(declared);
      ast_append(out, declared);
      bounds_outside_cycle(bounds, root, constraint, seen, out);
      return;
    }
  }

  if(!bounds_lead_to(bounds, root, type))
    ast_append(out, ast_dup(type));
}

// Add to `narrowings` each one in `typeparams` that is part of a cycle, and to
// `constraints` the constraint that closes it.
static void bounds_find_cycles(guard_bounds_t* bounds, ast_t* typeparams,
  astlist_t** narrowings, astlist_t** constraints)
{
  for(ast_t* tp = ast_child(typeparams); tp != NULL; tp = ast_sibling(tp))
  {
    ast_t* root = typeparam_root(tp);

    // Only the last narrowing of a type parameter counts.
    if(bounds_any_narrowing(bounds, root) != tp)
      continue;

    ast_t* constraint = ast_childidx(tp, 1);
    astlist_t* seen = NULL;
    ast_t* all = ast_from(constraint, TK_ISECTTYPE);
    ast_append(all, ast_dup(constraint));
    bounds_outside_cycle(bounds, root, constraint, &seen, all);

    if(seen != NULL)
    {
      ast_setflag_tree(all, AST_FLAG_SYNTHESIZED);
      *narrowings = astlist_push(*narrowings, tp);
      *constraints = astlist_push(*constraints, all);
    } else {
      ast_free_unattached(all);
    }

    astlist_free(seen);
  }
}

// The clauses of two guards can bound type parameters by each other, as in
// `X <: Y` and `Y <: X`. A constraint can't do that. So add to the constraint
// of each narrowing the others in the cycle as they are declared, and the
// bounds that those have from outside it. Returns whether a constraint changed.
static bool bounds_close_cycles(guard_bounds_t* bounds)
{
  astlist_t* narrowings = NULL;
  astlist_t* constraints = NULL;
  bounds_find_cycles(bounds, bounds->dependent, &narrowings, &constraints);

  for(ast_t* clause = ast_child(bounds->guard); clause != NULL;
    clause = ast_sibling(clause))
    bounds_find_cycles(bounds, ast_childidx(clause, 2), &narrowings,
      &constraints);

  // Each new constraint has copies of the bounds of the others, so all of them
  // come from the old constraints.
  astlist_t* c = constraints;

  for(astlist_t* n = narrowings; n != NULL; n = astlist_next(n))
  {
    ast_t* old = ast_childidx((ast_t*)astlist_data(n), 1);
    ast_replace(&old, (ast_t*)astlist_data(c));
    c = astlist_next(c);
  }

  bool changed = narrowings != NULL;
  astlist_free(narrowings);
  astlist_free(constraints);
  return changed;
}

// Make the references in `type` name the last narrowing of their type
// parameter, but not in type arguments unless `in_typeargs`. Returns whether
// `type` changed.
//
// If `type` is the constraint of a narrowing of `root`, a reference that would
// make `root` bound itself stays as it is. Otherwise `root` is NULL.
static bool bounds_narrow_all(guard_bounds_t* bounds, ast_t* type, ast_t* root,
  bool in_typeargs)
{
  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(type);
    ast_t* def_root = typeparam_root(def);
    ast_t* n = bounds_any_narrowing(bounds, def_root);

    if((n == NULL) || (def_root == root) ||
      ((root != NULL) && bounds_lead_to(NULL, root, ast_childidx(n, 1))))
      return false;

    // A reference that names the last narrowing already can have the capability
    // from before that one's constraint changed.
    token_id cap = type_start_cap(type);
    ast_setdata(type, n);
    typeparam_set_cap(type);
    return (n != def) || (type_start_cap(type) != cap);
  }

  if(ast_id(type) == TK_TYPEARGS)
  {
    if(!in_typeargs)
      return false;

    // In a type argument, `root` doesn't bound itself.
    root = NULL;
  }

  bool changed = false;

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    if(bounds_narrow_all(bounds, child, root, in_typeargs))
      changed = true;
  }

  return changed;
}

// Add each type parameter that `type` or a clause of the guard names, and whose
// constraint leads to a narrowed one, to `bounds->dependent`.
static void bounds_add_dependent(guard_bounds_t* bounds, ast_t* type)
{
  astlist_t* found = NULL;
  size_t count;

  // A search stops at a constraint that leads back to a type parameter it
  // followed before, so it can miss some.
  do
  {
    count = astlist_length(found);
    astlist_t* seen = NULL;
    bounds_find_dependent(bounds, type, &seen, &found);

    for(ast_t* clause = ast_child(bounds->guard); clause != NULL;
      clause = ast_sibling(clause))
      bounds_find_dependent(bounds, ast_childidx(clause, 2), &seen, &found);

    astlist_free(seen);
  } while(astlist_length(found) > count);

  for(astlist_t* f = found; f != NULL; f = astlist_next(f))
  {
    ast_t* def = astlist_data(f);

    // One type parameter can have two definitions here.
    if(narrowing_in(bounds->dependent, typeparam_root(def)) != NULL)
      continue;

    BUILD(typeparam, def,
      NODE(TK_TYPEPARAM,
        TREE(ast_child(def))
        TREE(ast_childidx(def, 1))
        NONE));

    ast_setdata(typeparam, typeparam_root(def));
    ast_append(bounds->dependent, typeparam);
  }

  astlist_free(found);
}

bool guard_bounds_apply_dependent(guard_bounds_t* bounds, ast_t* type,
  bool in_typeargs)
{
  if(bounds->guard == NULL)
    return false;

  bounds_add_dependent(bounds, type);
  bool changed = false;
  bool again = true;

  // The capability of a reference comes from the constraints behind it. And
  // while an old narrowing in those leads back to `root`, bounds_narrow_all
  // leaves a reference as it is. So each pass can take the narrowings one step
  // further along a chain of constraints, which has at most `steps` steps.
  size_t steps = ast_childcount(bounds->dependent) +
    ast_childcount(bounds->guard) + 1;

  for(size_t i = 0; again && (i <= steps); i++)
  {
    again = false;

    for(ast_t* tp = ast_child(bounds->dependent); tp != NULL;
      tp = ast_sibling(tp))
    {
      if(bounds_narrow_all(bounds, ast_childidx(tp, 1), typeparam_root(tp),
        true))
        again = true;
    }

    // guard_bounds_make uses the clauses in the order in which they come. With
    // `Y: X`, the clauses `Y <: Stringable and X <: String` also make `Y` a
    // `String`, and with `Z <: Y`, `Z` too.
    for(ast_t* clause = ast_child(bounds->guard); clause != NULL;
      clause = ast_sibling(clause))
    {
      for(ast_t* tp = ast_child(ast_childidx(clause, 2)); tp != NULL;
        tp = ast_sibling(tp))
      {
        ast_t* constraint = ast_childidx(tp, 1);

        if(bounds_narrow_all(bounds, constraint, typeparam_root(tp),
          in_typeargs))
          again = true;
      }
    }

    if(!bounds->cycles_closed)
    {
      bounds->cycles_closed = true;

      if(bounds_close_cycles(bounds))
        again = true;
    }

    if(again)
      changed = true;
  }

  bounds_narrow(bounds->guard, type);
  return bounds_narrow_all(bounds, type, NULL, in_typeargs) || changed;
}

void guard_bounds_apply(guard_bounds_t* bounds, ast_t* type)
{
  if(bounds->guard != NULL)
    bounds_narrow(bounds->guard, type);
}

void guard_bounds_free(guard_bounds_t* bounds)
{
  ast_free_unattached(bounds->guard);

  if(bounds->dependent != NULL)
    ast_free(ast_parent(bounds->dependent));

  POOL_FREE(guard_bounds_t, bounds);
}

typedef struct closed_env_t
{
  const alias_visit_t* visit;
  pass_opt_t* opt;
  bool closed;
} closed_env_t;

static bool is_type_closed_rec(ast_t* type, const alias_visit_t* visit,
  pass_opt_t* opt);

static void closed_ctx_type(ast_t** typep, void* env)
{
  closed_env_t* e = (closed_env_t*)env;

  if(e->closed && !is_type_closed_rec(*typep, e->visit, e->opt))
    e->closed = false;
}

// Type-closed predicate (see "Pony evaluates `iftype` clauses using four-valued
// evaluation and constructive refutation" in design/PONY_LANGUAGE_DESIGN.md).
static bool is_type_closed_rec(ast_t* type, const alias_visit_t* visit,
  pass_opt_t* opt)
{
  if(type == NULL)
    return true;

  switch(ast_id(type))
  {
    case TK_TYPEPARAMREF:
    case TK_THISTYPE:
      return false;

    case TK_NOMINAL:
    {
      ast_t* typeargs = ast_childidx(type, 2);

      for(ast_t* arg = ast_child(typeargs); arg != NULL;
        arg = ast_sibling(arg))
      {
        if(!is_type_closed_rec(arg, visit, opt))
          return false;
      }

      return true;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* def = (ast_t*)ast_data(type);

      if(def == NULL)
        return true;

      ast_t* typeargs = ast_childidx(type, 1);
      bool has_occurring_this = false;
      bool all_occurring_closed = true;
      size_t i = 0;

      for(ast_t* arg = ast_child(typeargs); arg != NULL;
        arg = ast_sibling(arg), i++)
      {
        if(typealias_param_paths(def, i) == 0)
          continue;

        if(!is_type_closed_rec(arg, visit, opt))
        {
          all_occurring_closed = false;

          if(type_contains_thistype(arg))
            has_occurring_this = true;
        }
      }

      if(all_occurring_closed)
        return true;

      // Unfold at most once per path when `this` might simplify away.
      if(has_occurring_this && !alias_visit_has(visit, def))
      {
        ast_t* unfolded = typealias_unfold(type);

        if(unfolded != NULL)
        {
          alias_visit_t next = { def, visit };
          bool closed = is_type_closed_rec(unfolded, &next, opt);
          ast_free_unattached(unfolded);
          return closed;
        }
      }

      return false;
    }

    case TK_ARROW:
    {
      AST_GET_CHILDREN(type, left, right);

      if(type_contains_thistype(type))
      {
        ast_t* simplified = viewpoint_rebuild_arrow(type, left, right, opt);

        if((simplified != NULL) && !type_contains_thistype(simplified))
        {
          bool closed = is_type_closed_rec(simplified, visit, opt);
          ast_free_unattached(simplified);
          return closed;
        }

        if(simplified != NULL)
          ast_free_unattached(simplified);
      }

      if(!is_type_closed_rec(left, visit, opt) ||
        !is_type_closed_rec(right, visit, opt))
        return false;

      // The view context's types are part of the arrow's type.
      closed_env_t env = {visit, opt, true};
      viewpoint_ctx_each_type(type, closed_ctx_type, &env);
      return env.closed;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
    {
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(!is_type_closed_rec(child, visit, opt))
          return false;
      }

      return true;
    }

    case TK_FUNTYPE:
    {
      AST_GET_CHILDREN(type, cap, typeparams, params, result);

      for(ast_t* p = ast_child(params); p != NULL; p = ast_sibling(p))
      {
        if(!is_type_closed_rec(p, visit, opt))
          return false;
      }

      return is_type_closed_rec(result, visit, opt);
    }

    default:
      return true;
  }
}

bool is_type_closed(ast_t* type, pass_opt_t* opt)
{
  return is_type_closed_rec(type, NULL, opt);
}

static bool add_cap_pair(token_id cap, token_id eph, token_id* caps,
  token_id* ephs, int* count)
{
  cap_aliasing(&cap, &eph);

  for(int i = 0; i < *count; i++)
  {
    if((caps[i] == cap) && (ephs[i] == eph))
      return true;
  }

  if(*count == CAP_SPLIT_MAX)
    return false;

  caps[*count] = cap;
  ephs[*count] = eph;
  (*count)++;
  return true;
}

// Apply `outer_eph`, the type_eph of a type, to a capability that the type can
// have before its `!` or `^`. `cap` can't be #send* or #any*.
static void apply_outer_eph(token_id outer_eph, token_id* cap, token_id* eph)
{
  if(outer_eph != TK_NONE)
    *eph = cap_apply_eph(*cap, *eph, cap_eph_op(outer_eph));

  cap_aliasing(cap, eph);
}

typedef struct exact_capset_ctx_t exact_capset_ctx_t;

// Step budget for DNF union splitting, capability enumeration, and
// declared-constraint filtering in a single conjunction_unsatisfiable search
// tree, or for one type parameter in an exact-capset search (see
// exact_capset_ctx_t). When exceeded, the solver stops expanding and reports
// indeterminate / satisfiable, which is sound.
#define CONJ_WORK_LIMIT 16384

// The limit on `repeated_steps` in exact_capset_ctx_t. A search that is already
// running when they go over it can still use its own CONJ_WORK_LIMIT.
#define REPEATED_WORK_LIMIT (CONJ_WORK_LIMIT * 8)

// Counts a step of such a search, also as work under subtype_limit_work.
// Returns false if the search has to stop. It's then over CONJ_WORK_LIMIT, also
// if it was the other limit that ran out.
static bool conj_step(size_t* steps)
{
  subtype_count_limited(NULL);

  if(subtype_work_spent())
    *steps = CONJ_WORK_LIMIT;

  return ++(*steps) <= CONJ_WORK_LIMIT;
}

// Stops such a search as if its steps had run out, so its result is undecided.
static void conj_stop(size_t* steps)
{
  if(*steps <= CONJ_WORK_LIMIT)
    *steps = CONJ_WORK_LIMIT + 1;
}

static size_t* exact_capset_ctx_steps(exact_capset_ctx_t* ctx);

static capset_t resolve_declared_exact_capset(ast_t* root,
  size_t* min_cycle_depth, exact_capset_ctx_t* ctx, capset_status_t* status,
  pass_opt_t* opt);

static bool guard_possible_caps(ast_t* type, token_id* caps, token_id* ephs,
  int* count, bool* stopped, pass_opt_t* opt);

static bool guard_possible_caps_ex(ast_t* type, token_id* caps, token_id* ephs,
  int* count, bool declared_only, size_t* min_cycle_depth,
  exact_capset_ctx_t* ctx, bool* stopped, pass_opt_t* opt);

// Keep absorbed_alias, start_eph, keeps_eph, and outer_eph handling aligned
// with replay_capset_to_capset in alias.c.
static bool replay_typeparam_start_cap(ast_t* type, token_id base_cap,
  token_id base_eph, token_id outer_eph, bool alias_empty, token_id* caps,
  token_id* ephs, int* count)
{
  if(cap_series_empty(type))
  {
    apply_outer_eph(outer_eph, &base_cap, &base_eph);

    if(alias_empty)
      cap_aliasing(&base_cap, &base_eph);

    return add_cap_pair(base_cap, base_eph, caps, ephs, count);
  }

  token_id r_caps[CAP_SPLIT_MAX];
  token_id r_ephs[CAP_SPLIT_MAX];
  int r_count = 0;
  cap_member_t start = {base_cap, base_eph};

  if(!cap_series_replay_split(type, start, r_caps, r_ephs, &r_count))
    return false;

  bool has_conv = cap_series_has_conversion(type);
  bool keeps_eph = has_conv && cap_series_conversion_keeps_eph(type);

  // Only after a conversion to #send* or #any* does the replay give a `^` that
  // the start doesn't have.
  pony_assert(!has_conv || !is_cap_star(type_cap(type)));

  for(int j = 0; j < r_count; j++)
  {
    token_id rc = r_caps[j];
    token_id re = r_ephs[j];

    if(keeps_eph && ((rc == TK_ISO) || (rc == TK_TRN)))
    {
      // cap_series_replay_split overwrites ephemerality with type_eph(type) on
      // a conversion, losing an ephemeral input (e.g. a consume/recover
      // conversion on an `iso^` input followed by `!` producing `iso`).
      // Combine base_eph with outer_eph directly.
      re = base_eph;
      apply_outer_eph(outer_eph, &rc, &re);
    } else {
      cap_aliasing(&rc, &re);
    }

    if(!add_cap_pair(rc, re, caps, ephs, count))
      return false;
  }

  return true;
}

// Lossless encoding of a guard_possible_caps_rec result into an alias_memo_t
// pointer: bits 0..7 store the 8 canonical capset_t bits, bit 8 stores
// (TK_ISO, TK_ALIASED), bit 9 stores (TK_TRN, TK_ALIASED), bit 10 stores
// `complete`, and bit 11 ensures every stored value is non-NULL.
pony_static_assert(sizeof(capset_t) == sizeof(uint8_t),
  "GCAP bit layout assumes 8-bit capset_t");
enum
{
  GCAP_ISO_ALIASED = 1u << 8,
  GCAP_TRN_ALIASED = 1u << 9,
  GCAP_COMPLETE    = 1u << 10,
  GCAP_PRESENT     = 1u << 11
};

static const void* gcap_encode(bool ok, const token_id* caps,
  const token_id* ephs, int count)
{
  uintptr_t bits = GCAP_PRESENT;

  if(ok)
  {
    bits |= GCAP_COMPLETE;

    for(int i = 0; i < count; i++)
    {
      if((caps[i] == TK_ISO) && (ephs[i] == TK_ALIASED))
        bits |= GCAP_ISO_ALIASED;
      else if((caps[i] == TK_TRN) && (ephs[i] == TK_ALIASED))
        bits |= GCAP_TRN_ALIASED;
      else
        bits |= (uintptr_t)capset_of(caps[i], ephs[i]);
    }
  }

  return (const void*)bits;
}

static bool gcap_decode_into(const void* encoded, token_id* caps,
  token_id* ephs, int* count)
{
  uintptr_t bits = (uintptr_t)encoded;

  if((bits & GCAP_COMPLETE) == 0)
    return false;

  cap_member_t members[CAP_MEMBERS_MAX];
  int n = capset_members((capset_t)(bits & 0xFFu), members);

  for(int i = 0; i < n; i++)
  {
    if(!add_cap_pair(members[i].cap, members[i].eph, caps, ephs, count))
      return false;
  }

  if((bits & GCAP_ISO_ALIASED) != 0)
  {
    if(!add_cap_pair(TK_ISO, TK_ALIASED, caps, ephs, count))
      return false;
  }

  if((bits & GCAP_TRN_ALIASED) != 0)
  {
    if(!add_cap_pair(TK_TRN, TK_ALIASED, caps, ephs, count))
      return false;
  }

  return true;
}

typedef struct guard_caps_memo_t
{
  alias_memo_t* seen;
  cap_dispatch_memo_t dispatch_memo[CAP_DISPATCH_POS_COUNT];
  astlist_t* active_aliases;
  size_t* steps;
  size_t local_steps;
  // Counts towards GUARD_DEPTH_LIMIT.
  size_t depth;
} guard_caps_memo_t;

static bool active_aliases_has(astlist_t* active, ast_t* alias_ref)
{
  for(astlist_t* p = active; p != NULL; p = astlist_next(p))
  {
    if(type_same_tree((ast_t*)astlist_data(p), alias_ref))
      return true;
  }

  return false;
}

static ast_t* guard_capset_tp_target(ast_t* def)
{
  if(def == NULL)
    return NULL;

  if(typeparam_origin(def) != NULL)
    def = unwrap_narrowed_typeparam(def);

  if(def == NULL)
    return NULL;

  return typeparam_is_temporary(def) ? def : typeparam_root(def);
}

static ast_t* guard_capset_tp_constraint(ast_t* tp)
{
  if(tp == NULL)
    return NULL;

  if(!typeparam_is_temporary(tp))
    return typeparam_declared_constraint(tp);

  return ast_childidx(tp, 1);
}

static bool guard_possible_caps_rec(ast_t* type, token_id* caps,
  token_id* ephs, int* count, guard_caps_memo_t* memo, bool* hit_cycle,
  bool declared_only, size_t* min_cycle_depth, exact_capset_ctx_t* ctx,
  pass_opt_t* opt);

typedef struct guard_dispatch_ctx_t
{
  guard_caps_memo_t* memo;
  bool* hit_cycle;
  bool declared_only;
  size_t* min_cycle_depth;
  exact_capset_ctx_t* ctx;
  pass_opt_t* opt;
  size_t cycle_epoch;
} guard_dispatch_ctx_t;

static bool guard_dispatch_tp_can_be_union(ast_t* ref, void* ctx)
{
  guard_dispatch_ctx_t* g = (guard_dispatch_ctx_t*)ctx;
  return viewpoint_typeparam_can_be_union(ref, g->declared_only);
}

static bool guard_dispatch_can_be_tuple(ast_t* recv, void* ctx)
{
  guard_dispatch_ctx_t* g = (guard_dispatch_ctx_t*)ctx;

  if(!g->declared_only)
    return type_can_be_tuple(recv, g->opt);

  return type_can_be_tuple_declared(recv, g->opt);
}

static bool guard_dispatch_step_ok(void* ctx)
{
  guard_dispatch_ctx_t* g = (guard_dispatch_ctx_t*)ctx;
  return conj_step(g->memo->steps);
}

static cap_dispatch_memo_t* guard_dispatch_memo_slot(cap_dispatch_pos_t pos,
  void* ctx)
{
  guard_dispatch_ctx_t* g = (guard_dispatch_ctx_t*)ctx;
  return &g->memo->dispatch_memo[pos];
}

static size_t guard_dispatch_cycle_epoch(void* ctx)
{
  guard_dispatch_ctx_t* g = (guard_dispatch_ctx_t*)ctx;
  return (*g->memo->steps > CONJ_WORK_LIMIT) ?
    CAP_CYCLE_EPOCH_NO_MEMO : g->cycle_epoch;
}

static cap_dispatch_status_t guard_dispatch_leaf_caps(ast_t* node,
  token_id* caps, token_id* ephs, int* count, void* ctx)
{
  guard_dispatch_ctx_t* g = (guard_dispatch_ctx_t*)ctx;
  bool sub_cyc = false;
  size_t sub_tp = SIZE_MAX;

  bool ok = guard_possible_caps_rec(node, caps, ephs, count, g->memo, &sub_cyc,
    g->declared_only, (g->min_cycle_depth != NULL) ? &sub_tp : NULL, g->ctx,
    g->opt);

  if(sub_cyc)
  {
    g->cycle_epoch++;
    *g->hit_cycle = true;
  }

  if((g->min_cycle_depth != NULL) && (sub_tp != SIZE_MAX))
  {
    g->cycle_epoch++;

    if(sub_tp < *g->min_cycle_depth)
      *g->min_cycle_depth = sub_tp;
  }

  return (ok && (*count > 0)) ? CAP_DISPATCH_OK : CAP_DISPATCH_UNKNOWN;
}

// The cases of guard_possible_caps_rec. They aren't inlined, so that a level of
// a type takes only the stack that its own case needs.
static PONY_NOINLINE bool guard_leaf_possible_caps(ast_t* type, token_id* caps,
  token_id* ephs, int* count, guard_caps_memo_t* memo, bool* hit_cycle,
  bool declared_only, size_t* min_cycle_depth, exact_capset_ctx_t* ctx,
  pass_opt_t* opt)
{
  cap_member_t members[CAP_MEMBERS_MAX];

  switch(ast_id(type))
  {
    case TK_ISO:
    case TK_TRN:
    case TK_REF:
    case TK_VAL:
    case TK_BOX:
    case TK_TAG:
      return add_cap_pair(ast_id(type), ast_bare_cap_eph(type), caps, ephs,
        count);

    case TK_THISTYPE:
    {
      static const token_id this_caps[3] = { TK_REF, TK_VAL, TK_BOX };

      for(int i = 0; i < 3; i++)
      {
        if(!add_cap_pair(this_caps[i], TK_NONE, caps, ephs, count))
          return false;
      }

      return true;
    }

    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
    {
      ast_t* recv = ast_child(type);
      guard_dispatch_ctx_t dctx = {
        memo, hit_cycle, declared_only, min_cycle_depth, ctx, opt, 0
      };
      cap_dispatch_ops_t dops = {
        guard_dispatch_leaf_caps,
        guard_dispatch_tp_can_be_union,
        guard_dispatch_can_be_tuple,
        NULL,
        guard_dispatch_memo_slot,
        guard_dispatch_step_ok,
        guard_dispatch_cycle_epoch,
        false,
        false,
        &dctx
      };
      uint8_t mask = CAP_DISPATCH_MASK_NONE;

      if(cap_dispatch_mask_eval(recv, ast_dispatch_this_kept(type), &dops,
        &mask) == CAP_DISPATCH_CYCLE)
        *hit_cycle = true;

      if(mask == CAP_DISPATCH_MASK_NONE)
        return false;

      if((mask & CAP_DISPATCH_MASK_REF) &&
        !add_cap_pair(TK_REF, TK_NONE, caps, ephs, count))
        return false;

      if((mask & CAP_DISPATCH_MASK_VAL) &&
        !add_cap_pair(TK_VAL, TK_NONE, caps, ephs, count))
        return false;

      if((mask & CAP_DISPATCH_MASK_BOX) &&
        !add_cap_pair(TK_BOX, TK_NONE, caps, ephs, count))
        return false;

      return true;
    }

    case TK_NOMINAL:
    {
      if(!cap_series_empty(type) && cap_series_ends_in_view(type))
      {
        token_id v_caps[CAP_SPLIT_MAX];
        token_id v_ephs[CAP_SPLIT_MAX];
        int v_count = 0;

        if(!cap_series_possible_caps(type, v_caps, v_ephs, &v_count, false))
          return false;

        for(int i = 0; i < v_count; i++)
        {
          if(!add_cap_pair(v_caps[i], v_ephs[i], caps, ephs, count))
            return false;
        }
      } else {
        int n = cap_members(type_cap(type), type_eph(type), members);

        if(n == 0)
          return false;

        for(int i = 0; i < n; i++)
        {
          if(!add_cap_pair(members[i].cap, members[i].eph, caps, ephs, count))
            return false;
        }
      }

      return true;
    }

    case TK_TYPEPARAMREF:
    {
      if(type_starts_with_pending_capset(type))
      {
        int n = 0;

        if(!cap_typeparam_possible_caps(type, members, &n))
          return false;

        for(int i = 0; i < n; i++)
        {
          if(!add_cap_pair(members[i].cap, members[i].eph, caps, ephs, count))
            return false;
        }

        return true;
      }

      token_id outer_eph = type_eph(type);
      ast_t* tp_def = (ast_t*)ast_data(type);
      bool written_cap = ast_checkflag(ast_childidx(type, 1),
        AST_FLAG_WRITTEN_CAP) != 0;

      if(!written_cap &&
        (declared_only ||
          ((tp_def != NULL) && !type_is_instance(type) &&
            typeparam_is_temporary(tp_def))))
      {
        bool absorbed_alias = viewpoint_typeparam_has_absorbed_star_alias(type);
        capset_t cached = CAPSET_NONE;

        if(declared_only)
        {
          ast_t* root = guard_capset_tp_target(tp_def);

          if(root == NULL)
            return false;

          // An undecided set has every capability that is possible, as this
          // function's result must.
          capset_status_t status;
          cached = resolve_declared_exact_capset(root, min_cycle_depth,
            ctx, &status, opt);
        } else {
          // Temporary TK_TYPEPARAMs carry exact capsets (distinguishing
          // iso/iso^ and trn/trn^). Narrow by a concrete non-set start cap
          // from non-ephemeral case-split instances; return false on an empty
          // intersection so mismatches fall back conservatively.
          cached = typeparam_capset(tp_def);

          if(!absorbed_alias)
          {
            token_id sc_start = type_start_cap(type);

            if((sc_start != TK_NONE) && !is_cap_set(sc_start))
            {
              capset_t before = cached;
              cached &= capset_of(sc_start, TK_NONE);

              if((before != CAPSET_NONE) && (cached == CAPSET_NONE))
                return false;
            }
          }
        }

        if(!cap_series_empty(type) && cap_series_has_view(type) &&
          ((cached & (CAPSET_ISO | CAPSET_ISO_EPH | CAPSET_TRN |
            CAPSET_TRN_EPH)) != 0))
          return false;

        token_id start_eph = cap_series_empty(type) ?
          TK_NONE : type_start_eph(type);
        cap_member_t starts[CAP_MEMBERS_MAX];
        int sn = capset_members(cached, starts);

        for(int i = 0; i < sn; i++)
        {
          token_id sc = starts[i].cap;
          token_id se = starts[i].eph;

          if(absorbed_alias)
            se = cap_apply_eph(sc, se, CAP_EPH_ALIAS);

          if(start_eph != TK_NONE)
            se = cap_apply_eph(sc, se, cap_eph_op(start_eph));

          if(!replay_typeparam_start_cap(type, sc, se, outer_eph, true,
            caps, ephs, count))
            return false;
        }

        return true;
      }

      token_id start_cap = type_start_cap(type);

      if(start_cap == TK_NONE)
        return false;

      // cap_series_replay_split uses each view entry's recorded in_eph rather
      // than start_eph, so be conservative when a view entry exists and start
      // allows iso/trn.
      if(!cap_series_empty(type) && cap_series_has_view(type) &&
        cap_has_iso_or_trn(start_cap))
        return false;

      int n = cap_members(start_cap, TK_NONE, members);

      for(int i = 0; i < n; i++)
      {
        token_id m = members[i].cap;
        int eph_variants = ((m == TK_ISO) || (m == TK_TRN)) ? 2 : 1;

        for(int v = 0; v < eph_variants; v++)
        {
          token_id base_eph = (v == 1) ? TK_EPHEMERAL : TK_NONE;

          if(!replay_typeparam_start_cap(type, m, base_eph, outer_eph, false,
            caps, ephs, count))
            return false;
        }
      }

      return true;
    }

    default:
      return false;
  }
}

static PONY_NOINLINE bool guard_isect_possible_caps(ast_t* type, token_id* caps,
  token_id* ephs, int* count, guard_caps_memo_t* memo, bool* hit_cycle,
  bool declared_only, size_t* min_cycle_depth, exact_capset_ctx_t* ctx,
  pass_opt_t* opt)
{
  cap_member_t members[CAP_MEMBERS_MAX];

  if(!declared_only)
  {
    for(ast_t* child = ast_child(type); child != NULL;
      child = ast_sibling(child))
    {
      if(!guard_possible_caps_rec(child, caps, ephs, count, memo,
        hit_cycle, declared_only, min_cycle_depth, ctx, opt))
        return false;
    }

    return *count > 0;
  }

  capset_t isect_cs = CAPSET_ANY_STAR;
  bool any_complete = false;

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    token_id c_caps[CAP_SPLIT_MAX];
    token_id c_ephs[CAP_SPLIT_MAX];
    int c_count = 0;

    if(guard_possible_caps_rec(child, c_caps, c_ephs, &c_count, memo,
      hit_cycle, declared_only, min_cycle_depth, ctx, opt))
    {
      capset_t child_cs = CAPSET_NONE;

      for(int i = 0; i < c_count; i++)
        child_cs |= capset_of(c_caps[i], c_ephs[i]);

      any_complete = true;
      isect_cs &= child_cs;

      if(isect_cs == CAPSET_NONE)
        break;
    }

    if(*memo->steps > CONJ_WORK_LIMIT)
      return false;
  }

  if(!any_complete)
    return false;

  int mn = capset_members(isect_cs, members);

  for(int i = 0; i < mn; i++)
  {
    if(!add_cap_pair(members[i].cap, members[i].eph, caps, ephs, count))
      return false;
  }

  return true;
}

static PONY_NOINLINE bool guard_alias_possible_caps(ast_t* type, token_id* caps,
  token_id* ephs, int* count, guard_caps_memo_t* memo, bool* hit_cycle,
  bool declared_only, size_t* min_cycle_depth, exact_capset_ctx_t* ctx,
  pass_opt_t* opt)
{
  const void* cached = NULL;

  if(alias_memo_get(memo->seen, type, &cached))
    return gcap_decode_into(cached, caps, ephs, count);

  if(active_aliases_has(memo->active_aliases, type))
  {
    *hit_cycle = true;
    return false;
  }

  ast_t* unfolded = typealias_unfold_nested(type);

  if(unfolded == NULL)
    return false;

  memo->active_aliases = astlist_push(memo->active_aliases, type);

  token_id sub_caps[CAP_SPLIT_MAX];
  token_id sub_ephs[CAP_SPLIT_MAX];
  int sub_count = 0;
  bool sub_cycle = false;
  size_t sub_tp_min = SIZE_MAX;

  bool ok = guard_possible_caps_rec(unfolded, sub_caps, sub_ephs,
    &sub_count, memo, &sub_cycle, declared_only,
    (min_cycle_depth != NULL) ? &sub_tp_min : NULL, ctx, opt);
  ast_free_unattached(unfolded);

  ast_t* popped = NULL;
  memo->active_aliases = astlist_pop(memo->active_aliases, &popped);

  if(sub_cycle)
    *hit_cycle = true;

  if((min_cycle_depth != NULL) && (sub_tp_min < *min_cycle_depth))
    *min_cycle_depth = sub_tp_min;

  if(!sub_cycle && (sub_tp_min == SIZE_MAX) &&
    (*memo->steps <= CONJ_WORK_LIMIT))
    alias_memo_add(&memo->seen, type,
      gcap_encode(ok, sub_caps, sub_ephs, sub_count));

  if(!ok)
    return false;

  for(int i = 0; i < sub_count; i++)
  {
    if(!add_cap_pair(sub_caps[i], sub_ephs[i], caps, ephs, count))
      return false;
  }

  return true;
}

static PONY_NOINLINE bool guard_arrow_possible_caps(ast_t* type, token_id* caps,
  token_id* ephs, int* count, guard_caps_memo_t* memo, bool* hit_cycle,
  bool declared_only, size_t* min_cycle_depth, exact_capset_ctx_t* ctx,
  pass_opt_t* opt)
{
  AST_GET_CHILDREN(type, left, right);
  token_id l_caps[CAP_SPLIT_MAX];
  token_id l_ephs[CAP_SPLIT_MAX];
  token_id r_caps[CAP_SPLIT_MAX];
  token_id r_ephs[CAP_SPLIT_MAX];
  int l_count = 0;
  int r_count = 0;

  if(!guard_possible_caps_rec(left, l_caps, l_ephs, &l_count, memo,
      hit_cycle, declared_only, min_cycle_depth, ctx, opt) ||
    !guard_possible_caps_rec(right, r_caps, r_ephs, &r_count, memo,
      hit_cycle, declared_only, min_cycle_depth, ctx, opt) ||
    !viewpoint_arrow_combine_caps(type, l_caps, l_ephs, l_count,
      r_caps, r_ephs, r_count, caps, ephs, count, opt))
    return false;

  return declared_only ? true : (*count > 0);
}

// Enumerate possible (cap, eph) pairs for `type` into `caps`/`ephs`/`count`,
// sharing `memo` across intersection and arrow subtrees so alias DAGs stay
// linear. Set `*hit_cycle = true` when an active alias cycle is hit so
// cycle-dependent results are not cached in `memo->seen`.
static bool guard_possible_caps_rec(ast_t* type, token_id* caps,
  token_id* ephs, int* count, guard_caps_memo_t* memo, bool* hit_cycle,
  bool declared_only, size_t* min_cycle_depth, exact_capset_ctx_t* ctx,
  pass_opt_t* opt)
{
  if(type == NULL)
    return false;

  if(!conj_step(memo->steps))
    return false;

  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    {
      bool ok = true;
      memo->depth += DEPTH_CAPS_UNION;

      for(ast_t* child = ast_child(type); ok && (child != NULL);
        child = ast_sibling(child))
        ok = guard_possible_caps_rec(child, caps, ephs, count, memo, hit_cycle,
          declared_only, min_cycle_depth, ctx, opt);

      memo->depth -= DEPTH_CAPS_UNION;
      return ok && (declared_only || (*count > 0));
    }

    case TK_ISECTTYPE:
    case TK_TYPEALIASREF:
    case TK_ARROW:
    {
      if((memo->depth + DEPTH_CAPS) > GUARD_DEPTH_LIMIT)
      {
        conj_stop(memo->steps);
        return false;
      }

      bool ok;
      memo->depth += DEPTH_CAPS;

      if(ast_id(type) == TK_ISECTTYPE)
        ok = guard_isect_possible_caps(type, caps, ephs, count, memo,
          hit_cycle, declared_only, min_cycle_depth, ctx, opt);
      else if(ast_id(type) == TK_TYPEALIASREF)
        ok = guard_alias_possible_caps(type, caps, ephs, count, memo,
          hit_cycle, declared_only, min_cycle_depth, ctx, opt);
      else
        ok = guard_arrow_possible_caps(type, caps, ephs, count, memo,
          hit_cycle, declared_only, min_cycle_depth, ctx, opt);

      memo->depth -= DEPTH_CAPS;
      return ok;
    }

    default:
      return guard_leaf_possible_caps(type, caps, ephs, count, memo, hit_cycle,
        declared_only, min_cycle_depth, ctx, opt);
  }
}

// guard_possible_caps, with the context of a search. Sets `*stopped`, if it
// isn't NULL, when the enumeration went over its limit. An enumeration can also
// be incomplete for other reasons, and then `*stopped` doesn't change.
static bool guard_possible_caps_ex(ast_t* type, token_id* caps, token_id* ephs,
  int* count, bool declared_only, size_t* min_cycle_depth,
  exact_capset_ctx_t* ctx, bool* stopped, pass_opt_t* opt)
{
  guard_caps_memo_t memo;
  memo.seen = NULL;
  memset(memo.dispatch_memo, 0, sizeof(memo.dispatch_memo));
  memo.active_aliases = NULL;
  memo.local_steps = 0;
  memo.depth = 0;
  memo.steps = (ctx != NULL) ? exact_capset_ctx_steps(ctx) : &memo.local_steps;
  bool hit_cycle = false;
  bool ok = guard_possible_caps_rec(type, caps, ephs, count, &memo, &hit_cycle,
    declared_only, min_cycle_depth, ctx, opt);
  pony_assert(memo.active_aliases == NULL);
  alias_memo_free(memo.seen);

  for(int i = 0; i < CAP_DISPATCH_POS_COUNT; i++)
    cap_dispatch_memo_free(&memo.dispatch_memo[i]);

  if(!ok && (stopped != NULL) && (*memo.steps > CONJ_WORK_LIMIT))
    *stopped = true;

  return ok;
}

// Enumerate every concrete (cap, eph) pair that a type can have under open
// instantiation, returning false conservatively if enumeration is incomplete.
// `stopped` is as for guard_possible_caps_ex.
static bool guard_possible_caps(ast_t* type, token_id* caps, token_id* ephs,
  int* count, bool* stopped, pass_opt_t* opt)
{
  return guard_possible_caps_ex(type, caps, ephs, count, false, NULL, NULL,
    stopped, opt);
}

// Whether no capability of `l` fits one of `r`. Sets `*indet` if an enumeration
// of capabilities went over its limit.
static bool guard_caps_incompatible(ast_t* l, ast_t* r, refute_cap_t cap_mode,
  bool* indet, pass_opt_t* opt)
{
  token_id l_caps[CAP_SPLIT_MAX];
  token_id l_ephs[CAP_SPLIT_MAX];
  token_id r_caps[CAP_SPLIT_MAX];
  token_id r_ephs[CAP_SPLIT_MAX];
  int l_count = 0;
  int r_count = 0;

  if(!guard_possible_caps(l, l_caps, l_ephs, &l_count, indet, opt) ||
    !guard_possible_caps(r, r_caps, r_ephs, &r_count, indet, opt))
    return false;

  cap_compare_t* cmp = (cap_mode == REFUTE_CAP_SUB) ?
    is_cap_sub_cap : is_cap_sub_cap_constraint;

  for(int i = 0; i < l_count; i++)
  {
    for(int j = 0; j < r_count; j++)
    {
      if(cmp(l_caps[i], l_ephs[i], r_caps[j], r_ephs[j]))
        return false;
    }
  }

  return true;
}

// The set of all `count` capabilities.
static capset_t capset_of_all(const token_id* caps, const token_id* ephs,
  int count)
{
  capset_t set = CAPSET_NONE;

  for(int i = 0; i < count; i++)
    set |= capset_of(caps[i], ephs[i]);

  return set;
}

// Whether two non-tuple, non-union atoms in an intersection (a & b) have no
// common concrete capability instantiation under constraint matching. Sets
// `*indet` if an enumeration of capabilities went over its limit.
static bool caps_intersection_empty(ast_t* a, ast_t* b, bool* indet,
  pass_opt_t* opt)
{
  token_id a_caps[CAP_SPLIT_MAX];
  token_id a_ephs[CAP_SPLIT_MAX];
  token_id b_caps[CAP_SPLIT_MAX];
  token_id b_ephs[CAP_SPLIT_MAX];
  int a_count = 0;
  int b_count = 0;

  if(!guard_possible_caps(a, a_caps, a_ephs, &a_count, indet, opt) ||
    !guard_possible_caps(b, b_caps, b_ephs, &b_count, indet, opt))
    return false;

  return (capset_of_all(a_caps, a_ephs, a_count) &
    capset_of_all(b_caps, b_ephs, b_count)) == 0;
}

// Whether two non-tuple, non-union atoms in an intersection (a & b) have no
// common concrete capability under value subtyping. Ephemeral iso^ and trn^
// are considered only when at least one atom carries TK_EPHEMERAL. Sets
// `*indet` if an enumeration of capabilities went over its limit.
static bool caps_value_intersection_empty(ast_t* a, ast_t* b, bool* indet,
  pass_opt_t* opt)
{
  token_id a_caps[CAP_SPLIT_MAX];
  token_id a_ephs[CAP_SPLIT_MAX];
  token_id b_caps[CAP_SPLIT_MAX];
  token_id b_ephs[CAP_SPLIT_MAX];
  int a_count = 0;
  int b_count = 0;

  if(!guard_possible_caps(a, a_caps, a_ephs, &a_count, indet, opt) ||
    !guard_possible_caps(b, b_caps, b_ephs, &b_count, indet, opt))
    return false;

  bool any_eph = false;

  for(int i = 0; !any_eph && (i < a_count); i++)
  {
    if(a_ephs[i] == TK_EPHEMERAL)
      any_eph = true;
  }

  for(int j = 0; !any_eph && (j < b_count); j++)
  {
    if(b_ephs[j] == TK_EPHEMERAL)
      any_eph = true;
  }

  static const token_id all_caps[8] = {
    TK_ISO, TK_TRN, TK_REF, TK_VAL, TK_BOX, TK_TAG, TK_ISO, TK_TRN
  };
  static const token_id all_ephs[8] = {
    TK_NONE, TK_NONE, TK_NONE, TK_NONE, TK_NONE, TK_NONE,
    TK_EPHEMERAL, TK_EPHEMERAL
  };
  int limit = any_eph ? 8 : 6;

  for(int k = 0; k < limit; k++)
  {
    bool in_a = false;
    bool in_b = false;

    for(int i = 0; !in_a && (i < a_count); i++)
      in_a = is_cap_sub_cap(all_caps[k], all_ephs[k], a_caps[i], a_ephs[i]);

    if(!in_a)
      continue;

    for(int j = 0; !in_b && (j < b_count); j++)
      in_b = is_cap_sub_cap(all_caps[k], all_ephs[k], b_caps[j], b_ephs[j]);

    if(in_b)
      return false;
  }

  return true;
}

// `seen` has the definitions that the search has been in. Two traits can list
// the same ones, so there can be exponentially many ways to a definition.
static bool provides_def_rec(ast_t* entity_def, ast_t* target_def,
  astlist_t** seen)
{
  if(entity_def == target_def)
    return true;

  if(astlist_find(*seen, entity_def) != NULL)
    return false;

  *seen = astlist_push(*seen, entity_def);

  switch(ast_id(entity_def))
  {
    case TK_CLASS:
    case TK_ACTOR:
    case TK_PRIMITIVE:
    case TK_TRAIT:
    case TK_INTERFACE:
      break;

    default:
      return false;
  }

  ast_t* provides = ast_childidx(entity_def, 3);

  for(ast_t* p = ast_child(provides); p != NULL; p = ast_sibling(p))
  {
    if(ast_id(p) == TK_NOMINAL)
    {
      ast_t* p_def = (ast_t*)ast_data(p);

      if((p_def != NULL) && provides_def_rec(p_def, target_def, seen))
        return true;
    }
  }

  return false;
}

bool entity_provides_def(ast_t* entity_def, ast_t* target_def)
{
  astlist_t* seen = NULL;
  bool provides = provides_def_rec(entity_def, target_def, &seen);
  astlist_free(seen);
  return provides;
}

static bool is_concrete_nominal_def(ast_t* def)
{
  if(def == NULL)
    return false;

  switch(ast_id(def))
  {
    case TK_CLASS:
    case TK_ACTOR:
    case TK_PRIMITIVE:
    case TK_STRUCT:
      return true;

    default:
      return false;
  }
}

static bool guard_provable_rec(ast_t* l, ast_t* r, bool* indet,
  const alias_visit_t* visit, pass_opt_t* opt)
{
  if(subtype_work_spent())
  {
    *indet = true;
    return false;
  }

  if(ast_id(l) == TK_TYPEALIASREF)
  {
    ast_t* def = (ast_t*)ast_data(l);

    if((def != NULL) && !alias_visit_has(visit, def))
    {
      ast_t* unfolded = typealias_unfold(l);

      if(unfolded != NULL)
      {
        alias_visit_t next = { def, visit };
        bool ok = guard_provable_rec(unfolded, r, indet, &next, opt);
        ast_free_unattached(unfolded);
        return ok;
      }
    }
  }

  if(ast_id(r) == TK_TYPEALIASREF)
  {
    ast_t* def = (ast_t*)ast_data(r);

    if((def != NULL) && !alias_visit_has(visit, def))
    {
      ast_t* unfolded = typealias_unfold(r);

      if(unfolded != NULL)
      {
        alias_visit_t next = { def, visit };
        bool ok = guard_provable_rec(l, unfolded, indet, &next, opt);
        ast_free_unattached(unfolded);
        return ok;
      }
    }
  }

  if(ast_id(l) == TK_UNIONTYPE)
  {
    bool all_ok = true;
    bool any_indet = false;

    for(ast_t* child = ast_child(l); child != NULL; child = ast_sibling(child))
    {
      bool child_indet = false;

      if(!guard_provable_rec(child, r, &child_indet, visit, opt))
      {
        all_ok = false;

        if(!child_indet)
        {
          *indet = false;
          return false;
        }

        any_indet = true;
      }
    }

    *indet = !all_ok && any_indet;
    return all_ok;
  }

  if(ast_id(r) == TK_ISECTTYPE)
  {
    bool all_ok = true;
    bool any_indet = false;

    for(ast_t* child = ast_child(r); child != NULL; child = ast_sibling(child))
    {
      bool child_indet = false;

      if(!guard_provable_rec(l, child, &child_indet, visit, opt))
      {
        all_ok = false;

        if(!child_indet)
        {
          *indet = false;
          return false;
        }

        any_indet = true;
      }
    }

    *indet = !all_ok && any_indet;
    return all_ok;
  }

  bool stopped = false;
  bool ok = is_subtype_constraint_noting_guard(l, r, &stopped, opt);
  *indet = !ok && stopped;
  return ok;
}

static bool guard_provable(ast_t* l, ast_t* r, bool* indet, pass_opt_t* opt)
{
  return guard_provable_rec(l, r, indet, NULL, opt);
}

typedef struct ast_vec_t
{
  ast_t* stack[32];
  ast_t** items;
  size_t count;
  size_t cap;
} ast_vec_t;

static void ast_vec_init(ast_vec_t* v)
{
  v->items = v->stack;
  v->count = 0;
  v->cap = 32;
}

static void ast_vec_push(ast_vec_t* v, ast_t* item)
{
  if(v->count == v->cap)
  {
    size_t new_cap = v->cap * 2;
    ast_t** next;

    if(v->items == v->stack)
    {
      next = (ast_t**)ponyint_pool_alloc_size(new_cap * sizeof(ast_t*));
      memcpy(next, v->stack, v->count * sizeof(ast_t*));
    } else {
      next = (ast_t**)ponyint_pool_realloc_size(v->cap * sizeof(ast_t*),
        new_cap * sizeof(ast_t*), v->items);
    }

    v->items = next;
    v->cap = new_cap;
  }

  v->items[v->count++] = item;
}

static void ast_vec_free(ast_vec_t* v)
{
  if(v->items != v->stack)
    ponyint_pool_free_size(v->cap * sizeof(ast_t*), v->items);
}

static bool ast_vec_has(const ast_vec_t* v, ast_t* item);

typedef struct conj_atom_t
{
  ast_t* type;
  size_t hash;
  size_t depth;
  bool from_r_tp;

  // There is more than one of these. That matters because a type can be
  // unsatisfiable together with itself, such as Foo[P] when no type fits P.
  bool repeated;
} conj_atom_t;

// How many members of an intersection a search keeps on the C stack. A search
// can go through many levels, so this is small. More members go on the heap.
#define CONJ_STACK_ATOMS 8

typedef struct conj_atom_vec_t
{
  conj_atom_t* items;
  size_t count;
  size_t cap;
  conj_atom_t stack[CONJ_STACK_ATOMS];
} conj_atom_vec_t;

static void conj_atom_vec_init(conj_atom_vec_t* v)
{
  v->items = v->stack;
  v->count = 0;
  v->cap = CONJ_STACK_ATOMS;
}

// Adds `type`. If it's already in `v` with the same `from_r_tp`, sets
// `repeated` on that one instead.
static void conj_atom_vec_add(conj_atom_vec_t* v, ast_t* type, bool from_r_tp,
  size_t depth)
{
  size_t hash = type_tree_hash(type);

  for(size_t i = 0; i < v->count; i++)
  {
    if((v->items[i].hash == hash) && (v->items[i].from_r_tp == from_r_tp) &&
      type_same_tree(v->items[i].type, type))
    {
      v->items[i].repeated = true;

      if(depth < v->items[i].depth)
        v->items[i].depth = depth;

      return;
    }
  }

  if(v->count == v->cap)
  {
    size_t new_cap = v->cap * 2;
    conj_atom_t* next;

    if(v->items == v->stack)
    {
      next = (conj_atom_t*)ponyint_pool_alloc_size(
        new_cap * sizeof(conj_atom_t));
      memcpy(next, v->stack, v->count * sizeof(conj_atom_t));
    } else {
      next = (conj_atom_t*)ponyint_pool_realloc_size(
        v->cap * sizeof(conj_atom_t), new_cap * sizeof(conj_atom_t), v->items);
    }

    v->items = next;
    v->cap = new_cap;
  }

  v->items[v->count].type = type;
  v->items[v->count].hash = hash;
  v->items[v->count].depth = depth;
  v->items[v->count].from_r_tp = from_r_tp;
  v->items[v->count].repeated = false;
  v->count++;
}

static void conj_atom_vec_free(conj_atom_vec_t* v)
{
  if(v->items != v->stack)
    ponyint_pool_free_size(v->cap * sizeof(conj_atom_t), v->items);
}

static ast_t* extract_constraint_upper(ast_t* type,
  bool* owned, pass_opt_t* opt);

typedef struct exact_capset_memo_t
{
  ast_t* tp;
  capset_t capset;
  capset_status_t status;
  size_t min_cycle_depth;
  // Minimum tp_stack length required for this entry to remain valid. 0 means
  // valid across all unwinds (no ancestor dependency).
  size_t valid_depth;
} exact_capset_memo_t;

struct exact_capset_ctx_t
{
  ast_vec_t tp_stack;
  bool cache_deps;

  // The steps so far for the type parameter that is being solved, without those
  // for the type parameters that it needs.
  size_t steps;

  // The type parameters that were already solved once. An answer that depends
  // on the type parameters above it in `tp_stack` is only kept while they are
  // there. Below others, ponyc has to solve the same one again.
  ast_vec_t solved;

  // The steps of all searches for a type parameter that was in `solved`. The
  // number of these searches can grow exponentially with the size of a cycle.
  size_t repeated_steps;

  // How many times an answer was used that depends on `tp_stack`, or that
  // wasn't found because of REPEATED_WORK_LIMIT.
  size_t stack_uses;

  exact_capset_memo_t* local_memo;
  size_t memo_count;
  size_t memo_cap;
  exact_capset_memo_t memo_inline[16];
  alias_memo_t* filtered_decls;
  ast_vec_t filtered_owned;
};

static size_t* exact_capset_ctx_steps(exact_capset_ctx_t* ctx)
{
  return &ctx->steps;
}

static void exact_capset_ctx_init(exact_capset_ctx_t* ctx, bool cache_deps)
{
  ast_vec_init(&ctx->tp_stack);
  ctx->cache_deps = cache_deps;
  ctx->steps = 0;
  ast_vec_init(&ctx->solved);
  ctx->repeated_steps = 0;
  ctx->stack_uses = 0;
  ctx->local_memo = ctx->memo_inline;
  ctx->memo_count = 0;
  ctx->memo_cap = 16;
  ctx->filtered_decls = NULL;
  ast_vec_init(&ctx->filtered_owned);
}

static void exact_capset_ctx_free(exact_capset_ctx_t* ctx)
{
  ast_vec_free(&ctx->tp_stack);
  ast_vec_free(&ctx->solved);

  if(ctx->local_memo != ctx->memo_inline)
    ponyint_pool_free_size(ctx->memo_cap * sizeof(exact_capset_memo_t),
      ctx->local_memo);

  alias_memo_free(ctx->filtered_decls);

  for(size_t i = 0; i < ctx->filtered_owned.count; i++)
    ast_free_unattached(ctx->filtered_owned.items[i]);

  ast_vec_free(&ctx->filtered_owned);
}

static bool exact_capset_ctx_get(const exact_capset_ctx_t* ctx, ast_t* tp,
  capset_t* out, capset_status_t* status, size_t* out_min_depth)
{
  if(ctx == NULL)
    return false;

  for(size_t i = 0; i < ctx->memo_count; i++)
  {
    if(ctx->local_memo[i].tp == tp)
    {
      *out = ctx->local_memo[i].capset;
      *status = ctx->local_memo[i].status;

      if(out_min_depth != NULL)
        *out_min_depth = ctx->local_memo[i].min_cycle_depth;

      return true;
    }
  }

  return false;
}

static void exact_capset_ctx_put(exact_capset_ctx_t* ctx, ast_t* tp,
  capset_t capset, capset_status_t status, size_t min_cycle_depth,
  size_t valid_depth)
{
  if(ctx == NULL)
    return;

  for(size_t i = 0; i < ctx->memo_count; i++)
  {
    if(ctx->local_memo[i].tp == tp)
    {
      ctx->local_memo[i].capset = capset;
      ctx->local_memo[i].status = status;
      ctx->local_memo[i].min_cycle_depth = min_cycle_depth;
      ctx->local_memo[i].valid_depth = valid_depth;
      return;
    }
  }

  if(ctx->memo_count == ctx->memo_cap)
  {
    size_t new_cap = ctx->memo_cap * 2;
    exact_capset_memo_t* grown = (exact_capset_memo_t*)ponyint_pool_alloc_size(
      new_cap * sizeof(exact_capset_memo_t));
    memcpy(grown, ctx->local_memo,
      ctx->memo_count * sizeof(exact_capset_memo_t));

    if(ctx->local_memo != ctx->memo_inline)
      ponyint_pool_free_size(ctx->memo_cap * sizeof(exact_capset_memo_t),
        ctx->local_memo);

    ctx->local_memo = grown;
    ctx->memo_cap = new_cap;
  }

  ctx->local_memo[ctx->memo_count].tp = tp;
  ctx->local_memo[ctx->memo_count].capset = capset;
  ctx->local_memo[ctx->memo_count].status = status;
  ctx->local_memo[ctx->memo_count].min_cycle_depth = min_cycle_depth;
  ctx->local_memo[ctx->memo_count].valid_depth = valid_depth;
  ctx->memo_count++;
}

static void exact_capset_ctx_pop(exact_capset_ctx_t* ctx)
{
  if(ctx == NULL)
    return;

  pony_assert(ctx->tp_stack.count > 0);
  size_t popped_depth = --ctx->tp_stack.count;

  size_t write = 0;

  for(size_t i = 0; i < ctx->memo_count; i++)
  {
    if(ctx->local_memo[i].valid_depth <= popped_depth)
      ctx->local_memo[write++] = ctx->local_memo[i];
  }

  ctx->memo_count = write;
}

static size_t exact_capset_ctx_stack_depth(const exact_capset_ctx_t* ctx,
  ast_t* tp)
{
  if(ctx == NULL)
    return SIZE_MAX;

  for(size_t i = 0; i < ctx->tp_stack.count; i++)
  {
    if(ctx->tp_stack.items[i] == tp)
      return i;
  }

  return SIZE_MAX;
}

static bool exact_capset_ctx_over_limit(const exact_capset_ctx_t* ctx)
{
  return (ctx != NULL) && (ctx->steps > CONJ_WORK_LIMIT);
}

// A result of conjunction_unsatisfiable. `a` and `b` are what conj_type_key
// gives for the two types, and `active_id` identifies the active_unions stack
// (0 when active_unions is NULL).
typedef struct conj_result_t
{
  size_t a;
  size_t b;
  size_t active_id;
  size_t min_cycle_depth;
  bool unsat;
  bool indet;
} conj_result_t;

static size_t conj_result_hash(conj_result_t* r)
{
  size_t h = ponyint_hash_size(ponyint_hash_size(r->a) + r->b);
  return ponyint_hash_size(h + r->active_id);
}

static bool conj_result_cmp(conj_result_t* a, conj_result_t* b)
{
  return (a->a == b->a) && (a->b == b->b) && (a->active_id == b->active_id);
}

static void conj_result_free(conj_result_t* r)
{
  POOL_FREE(conj_result_t, r);
}

DECLARE_HASHMAP(conj_results, conj_results_t, conj_result_t);
DEFINE_HASHMAP(conj_results, conj_results_t, conj_result_t, conj_result_hash,
  conj_result_cmp, conj_result_free);

typedef struct active_union_t
{
  ast_t* type;
  size_t hash;
  const struct active_union_t* prev;
} active_union_t;

static bool active_unions_has(const active_union_t* list, ast_t* type,
  size_t hash)
{
  for(const active_union_t* p = list; p != NULL; p = p->prev)
  {
    if((p->hash == hash) && type_same_tree(p->type, type))
      return true;
  }

  return false;
}

// The results that conjunction_unsatisfiable has so far. An alias can use
// another one twice, so without them, the work multiplies with each level of
// aliases. The results depend on `cap_mode` and `cycles`, so a search with
// other values needs its own conj_search_t. A result can also be undecided
// because of the `depth` where the search first came to it.
typedef struct conj_search_t
{
  refute_cap_t cap_mode;
  const refute_cycle_t* cycles;
  // Counts towards GUARD_DEPTH_LIMIT, from the depth of `cycles`.
  size_t depth;
  capset_t cap_filter;
  bool cap_filter_all_elems;
  bool declared_only;
  size_t* min_cycle_depth;
  exact_capset_ctx_t* exact_ctx;
  struct conj_search_t* unfiltered;

  // If `bare_tp` isn't NULL, the search assumes that the type argument for this
  // type parameter has a bare type in it. `bare` has the results so far for the
  // other type parameters.
  ast_t* bare_tp;
  bare_search_t* bare;

  const active_union_t* active_unions;
  size_t active_id;
  size_t next_active_id;
  bool used_active_union;
  size_t local_steps;
  size_t* steps;

  alias_memo_t* local_filtered_decls;
  ast_vec_t local_filtered_owned;
  alias_memo_t** filtered_decls;
  ast_vec_t* filtered_owned;

  // Gives each type a number for the keys in `results`, so that a type is
  // copied once and not once for each type that it's compared with.
  alias_memo_t* types;
  size_t type_count;
  conj_results_t results;
} conj_search_t;

static void conj_search_init(conj_search_t* search, refute_cap_t cap_mode,
  const refute_cycle_t* cycles)
{
  search->cap_mode = cap_mode;
  search->cycles = cycles;
  search->depth = cycles->depth;
  search->cap_filter = CAPSET_NONE;
  search->cap_filter_all_elems = false;
  search->declared_only = false;
  search->min_cycle_depth = NULL;
  search->exact_ctx = NULL;
  search->unfiltered = NULL;
  search->bare_tp = NULL;
  search->bare = NULL;
  search->active_unions = NULL;
  search->active_id = 0;
  search->next_active_id = 0;
  search->used_active_union = false;
  search->local_steps = 0;
  search->steps = &search->local_steps;
  search->local_filtered_decls = NULL;
  ast_vec_init(&search->local_filtered_owned);
  search->filtered_decls = &search->local_filtered_decls;
  search->filtered_owned = &search->local_filtered_owned;
  search->types = NULL;
  search->type_count = 0;
  conj_results_init(&search->results, 0);
}

static void conj_search_attach_exact_ctx(conj_search_t* search,
  exact_capset_ctx_t* ctx)
{
  if(ctx == NULL)
    return;

  search->exact_ctx = ctx;
  search->steps = &ctx->steps;
  search->filtered_decls = &ctx->filtered_decls;
  search->filtered_owned = &ctx->filtered_owned;
}

// The search needs more of the C stack than GUARD_DEPTH_LIMIT. With
// `declared_only`, `filtered_decls` can keep what the search finds for a use at
// another depth, so the whole search ends.
static void conj_stop_deep(conj_search_t* search, bool* indet)
{
  if(search->declared_only)
    conj_stop(search->steps);

  *indet = true;
}

static void conj_search_init_from(conj_search_t* dst, const conj_search_t* src,
  capset_t cap_filter, bool cap_filter_all_elems)
{
  conj_search_init(dst, src->cap_mode, src->cycles);
  dst->depth = src->depth;
  dst->cap_filter = cap_filter;
  dst->cap_filter_all_elems = cap_filter_all_elems;
  dst->declared_only = src->declared_only;
  dst->min_cycle_depth = src->min_cycle_depth;
  dst->exact_ctx = src->exact_ctx;
  dst->unfiltered = src->unfiltered;
  dst->bare_tp = src->bare_tp;
  dst->bare = src->bare;
  dst->steps = src->steps;
  dst->filtered_decls = src->filtered_decls;
  dst->filtered_owned = src->filtered_owned;
}

static void conj_search_free(conj_search_t* search)
{
  alias_memo_free(search->local_filtered_decls);

  for(size_t i = 0; i < search->local_filtered_owned.count; i++)
    ast_free_unattached(search->local_filtered_owned.items[i]);

  ast_vec_free(&search->local_filtered_owned);
  alias_memo_free(search->types);
  conj_results_destroy(&search->results);
}

// A value for `type`, which can be NULL, and `from_r_tp`. Two calls with the
// same `search` give the same value exactly when `from_r_tp` is the same, and
// the types are both NULL or type_same_tree is true for them.
static size_t conj_type_key(conj_search_t* search, ast_t* type, bool from_r_tp)
{
  if(type == NULL)
    return from_r_tp ? 1 : 0;

  const void* number;

  if(!alias_memo_get(search->types, type, &number))
  {
    number = (const void*)(++search->type_count);
    alias_memo_add(&search->types, type, number);
  }

  return ((size_t)number * 2) + (from_r_tp ? 1 : 0);
}

static bool conjunction_unsatisfiable(ast_t* a, bool a_from_r_tp, ast_t* b,
  bool b_from_r_tp, conj_search_t* search, bool* indet, pass_opt_t* opt);

static bool guard_refute(ast_t* l, ast_t* r, refute_cap_t cap_mode,
  bool* indet, const refute_cycle_t* cycles, pass_opt_t* opt);

// subtype_never_related, but sets `indet` when a stop decides the check.
static bool never_related(ast_t* sub, ast_t* super, subtype_check_t* check,
  bool* indet, pass_opt_t* opt)
{
  bool stopped = false;
  bool never = subtype_never_related(sub, super, check, &stopped, opt);

  if(stopped)
    *indet = true;

  return never;
}

// Whether no value of the class `conc` has the trait or interface type `abs`,
// whatever the type arguments are. This ignores the types' own capabilities,
// and sets `indet` when a stop decides the check.
static bool class_never_fits(ast_t* conc, ast_t* abs, bool* indet,
  pass_opt_t* opt)
{
  if(is_type_closed(conc, opt) && is_type_closed(abs, opt))
    return never_related(conc, abs, is_subtype_ignore_cap_noting_guard, indet,
      opt);

  overlap_t result = could_overlap(conc, abs, opt);

  if(result == OVERLAP_INDETERMINATE)
    *indet = true;

  return result == OVERLAP_NO;
}

typedef struct atom_cap_info_t
{
  capset_t capset;
  bool has_capset;
  bool is_bare;
  bool open_or_bare_set;
  bool is_top_nominal;

  // The search for the capabilities went over its limit.
  bool stopped;
} atom_cap_info_t;

static void prepare_atom_cap_info(const conj_atom_vec_t* atoms,
  atom_cap_info_t* info, const conj_search_t* search, pass_opt_t* opt)
{
  for(size_t i = 0; i < atoms->count; i++)
  {
    ast_t* atom = atoms->items[i].type;
    info[i].capset = CAPSET_ANY_STAR;
    info[i].has_capset = false;
    info[i].is_bare = false;
    info[i].open_or_bare_set = false;
    info[i].is_top_nominal = false;
    info[i].stopped = false;

    if((ast_id(atom) == TK_UNIONTYPE) || (ast_id(atom) == TK_TUPLETYPE))
      continue;

    ast_t* base = atom;

    while(ast_id(base) == TK_ARROW)
      base = ast_childidx(base, 1);

    info[i].open_or_bare_set = (ast_id(base) == TK_TYPEPARAMREF) ||
      is_bare_cap_set(base);
    info[i].is_top_nominal = search->declared_only &&
      (ast_id(base) == TK_NOMINAL) && is_top_type(base, true, opt);

    if(!info[i].open_or_bare_set)
      info[i].is_bare = is_bare(atom, opt);

    if(info[i].is_bare)
    {
      info[i].capset = CAPSET_VAL;
      info[i].has_capset = true;
    } else if(search->declared_only ||
      (search->cap_mode == REFUTE_CAP_CONSTRAINT)) {
      token_id a_caps[CAP_SPLIT_MAX];
      token_id a_ephs[CAP_SPLIT_MAX];
      int a_count = 0;

      if(guard_possible_caps_ex(atom, a_caps, a_ephs, &a_count,
        search->declared_only, search->min_cycle_depth, search->exact_ctx,
        &info[i].stopped, opt))
      {
        info[i].capset = capset_of_all(a_caps, a_ephs, a_count);
        info[i].has_capset = true;
      }
    }
  }
}

// Whether the type arguments of two named types with the same definition can't
// be the same.
static bool typeargs_never_same(ast_t* a, ast_t* b, bool* indet,
  const refute_cycle_t* cycles, pass_opt_t* opt)
{
  ast_t* a_arg = ast_child(ast_childidx(a, 2));
  ast_t* b_arg = ast_child(ast_childidx(b, 2));

  while((a_arg != NULL) && (b_arg != NULL))
  {
    if(guard_refute(a_arg, b_arg, REFUTE_CAP_SUB, indet, cycles, opt) ||
      guard_refute(b_arg, a_arg, REFUTE_CAP_SUB, indet, cycles, opt))
      return true;

    a_arg = ast_sibling(a_arg);
    b_arg = ast_sibling(b_arg);
  }

  return false;
}

// Whether `a` and `b` are named types with the same class, actor, primitive or
// struct.
static bool same_concrete_def(ast_t* a, ast_t* b)
{
  return (ast_id(a) == TK_NOMINAL) && (ast_id(b) == TK_NOMINAL) &&
    (ast_data(a) != NULL) && (ast_data(a) == ast_data(b)) &&
    is_concrete_nominal_def((ast_t*)ast_data(a));
}

// Whether a bare type in the type argument for `search->bare_tp` is also in
// `type`. A type argument inside a named type doesn't count.
static bool has_bare_tp(ast_t* type, const conj_search_t* search)
{
  switch(ast_id(type))
  {
    case TK_TYPEPARAMREF:
      return typeparam_root(unwrap_narrowed_typeparam(
        (ast_t*)ast_data(type))) == search->bare_tp;

    case TK_ARROW:
      return has_bare_tp(ast_childidx(type, 1), search);

    case TK_UNIONTYPE:
    case TK_TUPLETYPE:
    {
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(has_bare_tp(child, search))
          return true;
      }

      return false;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold_nested(type);

      if(unfolded == NULL)
        return false;

      bool res = has_bare_tp(unfolded, search);
      ast_free_unattached(unfolded);
      return res;
    }

    default:
      return false;
  }
}

static bool typeargs_exclude_bare(ast_t* a, ast_t* b,
  const conj_search_t* search, size_t depth, bool* indet);

// Whether `a` and `b` can't be the same type if the type argument for
// `search->bare_tp` has a bare type in it. `depth` counts towards
// GUARD_DEPTH_LIMIT. Sets `*indet` if it can't tell.
static bool typearg_excludes_bare(ast_t* a, ast_t* b,
  const conj_search_t* search, size_t depth, bool* indet)
{
  if(depth > GUARD_DEPTH_LIMIT)
  {
    *indet = true;
    return false;
  }

  if((has_bare_tp(a, search) && !type_allows_bare_leaves(b, search->bare)) ||
    (has_bare_tp(b, search) && !type_allows_bare_leaves(a, search->bare)))
    return true;

  if((ast_id(a) == TK_TYPEALIASREF) || (ast_id(b) == TK_TYPEALIASREF))
  {
    // A recursive alias always leads through a union, and this doesn't go into
    // one, so it ends.
    bool first = ast_id(a) == TK_TYPEALIASREF;
    ast_t* unfolded = typealias_unfold_nested(first ? a : b);

    if(unfolded == NULL)
      return false;

    bool res = typearg_excludes_bare(first ? unfolded : a, first ? b : unfolded,
      search, depth + DEPTH_EXCLUDES_BARE, indet);
    ast_free_unattached(unfolded);
    return res;
  }

  if(ast_id(a) != ast_id(b))
    return false;

  switch(ast_id(a))
  {
    case TK_NOMINAL:
      return (ast_data(a) == ast_data(b)) && (ast_data(a) != NULL) &&
        is_concrete_nominal_def((ast_t*)ast_data(a)) &&
        typeargs_exclude_bare(a, b, search, depth, indet);

    case TK_TUPLETYPE:
    {
      ast_t* b_elem = ast_child(b);

      for(ast_t* a_elem = ast_child(a); (a_elem != NULL) && (b_elem != NULL);
        a_elem = ast_sibling(a_elem), b_elem = ast_sibling(b_elem))
      {
        if(typearg_excludes_bare(a_elem, b_elem, search,
          depth + DEPTH_EXCLUDES_BARE, indet))
          return true;
      }

      return false;
    }

    default:
      return false;
  }
}

// typearg_excludes_bare, for the type arguments of two named types with the
// same class, actor, primitive or struct.
static bool typeargs_exclude_bare(ast_t* a, ast_t* b,
  const conj_search_t* search, size_t depth, bool* indet)
{
  ast_t* b_arg = ast_child(ast_childidx(b, 2));

  for(ast_t* a_arg = ast_child(ast_childidx(a, 2));
    (a_arg != NULL) && (b_arg != NULL);
    a_arg = ast_sibling(a_arg), b_arg = ast_sibling(b_arg))
  {
    if(typearg_excludes_bare(a_arg, b_arg, search, depth + DEPTH_EXCLUDES_BARE,
      indet))
      return true;
  }

  return false;
}

// Return true when two non-union, non-isect, non-alias atoms cannot share a
// common inhabitant under `search->cap_mode`.
static bool atom_pair_unsatisfiable(ast_t* a, bool a_from_r_tp,
  atom_cap_info_t* a_info, ast_t* b, bool b_from_r_tp,
  atom_cap_info_t* b_info, conj_search_t* search, bool* indet,
  pass_opt_t* opt)
{
  if((a == NULL) || (b == NULL))
    return false;

  // Tuples run before bare checks because is_bare recurses into tuple
  // elements.
  if((ast_id(a) == TK_TUPLETYPE) || (ast_id(b) == TK_TUPLETYPE))
  {
    if((ast_id(a) == TK_TUPLETYPE) && (ast_id(b) == TK_TUPLETYPE))
    {
      if(ast_childcount(a) != ast_childcount(b))
        return true;

      // In declared_only mode, atoms_conjunction_unsatisfiable joins all
      // tuple elements and top-type atoms in a single pass; recursing here
      // too would double-visit every level of nested tuples.
      if(search->declared_only)
        return false;

      ast_t* ca = ast_child(a);
      ast_t* cb = ast_child(b);

      bool unsat = false;
      search->depth += DEPTH_CONJ_PAIR;

      while(!unsat && (ca != NULL) && (cb != NULL))
      {
        unsat = conjunction_unsatisfiable(ca, a_from_r_tp, cb, b_from_r_tp,
          search, indet, opt);
        ca = ast_sibling(ca);
        cb = ast_sibling(cb);
      }

      search->depth -= DEPTH_CONJ_PAIR;
      return unsat;
    }

    ast_t* tup = (ast_id(a) == TK_TUPLETYPE) ? a : b;
    bool tup_from_r = (ast_id(a) == TK_TUPLETYPE) ? a_from_r_tp : b_from_r_tp;
    ast_t* other = (ast_id(a) == TK_TUPLETYPE) ? b : a;
    bool other_from_r = (ast_id(a) == TK_TUPLETYPE) ? b_from_r_tp : a_from_r_tp;
    ast_t* other_base = other;

    while(ast_id(other_base) == TK_ARROW)
      other_base = ast_childidx(other_base, 1);

    if(ast_id(other_base) == TK_NOMINAL)
    {
      if(is_top_type(other_base, true, opt))
      {
        if(search->declared_only)
          return false;

        bool unsat = false;
        search->depth += DEPTH_CONJ_PAIR;

        for(ast_t* tc = ast_child(tup); !unsat && (tc != NULL);
          tc = ast_sibling(tc))
          unsat = conjunction_unsatisfiable(tc, tup_from_r, other,
            other_from_r, search, indet, opt);

        search->depth -= DEPTH_CONJ_PAIR;
        return unsat;
      }

      return true;
    }

    return false;
  }

  bool a_open_or_bare_set = a_info->open_or_bare_set;
  bool b_open_or_bare_set = b_info->open_or_bare_set;

  if(!a_open_or_bare_set && !b_open_or_bare_set)
  {
    if(a_info->is_bare != b_info->is_bare)
    {
      ast_t* non_bare = a_info->is_bare ? b : a;

      while(ast_id(non_bare) == TK_ARROW)
        non_bare = ast_childidx(non_bare, 1);

      if((ast_id(non_bare) == TK_NOMINAL) && !is_bare_cap_set(non_bare))
        return true;
    }
  }

  if((search->cap_mode == REFUTE_CAP_CONSTRAINT) &&
    a_info->has_capset && b_info->has_capset &&
    ((a_info->capset & b_info->capset) == CAPSET_NONE))
    return true;

  if(a_info->stopped || b_info->stopped)
    *indet = true;

  if((search->cap_mode == REFUTE_CAP_VALUE_INHABITED) &&
    caps_value_intersection_empty(a, b, indet, opt))
    return true;

  while(ast_id(a) == TK_ARROW)
    a = ast_childidx(a, 1);

  while(ast_id(b) == TK_ARROW)
    b = ast_childidx(b, 1);

  if((ast_id(a) != TK_NOMINAL) || (ast_id(b) != TK_NOMINAL))
    return false;

  ast_t* a_def = (ast_t*)ast_data(a);
  ast_t* b_def = (ast_t*)ast_data(b);

  if((a_def == NULL) || (b_def == NULL))
    return false;

  bool a_conc = is_concrete_nominal_def(a_def);
  bool b_conc = is_concrete_nominal_def(b_def);

  if(a_conc && b_conc)
  {
    if(a_def != b_def)
      return true;

    refute_cycle_t cycles = *search->cycles;
    cycles.depth = search->depth + DEPTH_CONJ_PAIR;
    return typeargs_never_same(a, b, indet, &cycles, opt) ||
      ((search->bare_tp != NULL) &&
      typeargs_exclude_bare(a, b, search, cycles.depth, indet));
  }

  if(a_conc != b_conc)
  {
    ast_t* conc = a_conc ? a : b;
    ast_t* conc_def = a_conc ? a_def : b_def;
    ast_t* abs = a_conc ? b : a;
    ast_t* abs_def = a_conc ? b_def : a_def;
    bool abs_from_r_tp = a_conc ? b_from_r_tp : a_from_r_tp;

    if(ast_id(abs_def) == TK_TRAIT)
    {
      if((ast_id(conc_def) == TK_STRUCT) ||
        !entity_provides_def(conc_def, abs_def))
        return true;

      return class_never_fits(conc, abs, indet, opt);
    }

    if(is_bare_cap_set(abs))
      return false;

    if(ast_id(abs_def) == TK_INTERFACE)
    {
      if((ast_id(conc_def) == TK_STRUCT) ||
        ast_has_annotation(conc_def, "nosupertype", opt->strtab))
        return true;

      // If the interface is the bound of a type parameter on the right side,
      // the class isn't checked against it. That check can stop, and the
      // comparison of two guards would then be undecided even when another
      // bound shows that they differ.
      return !abs_from_r_tp && class_never_fits(conc, abs, indet, opt);
    }
  }

  return false;
}

// The aliases to intersections and the type parameters whose members
// collect_conjunction_atoms has already added. The index for aliases is
// from_r_tp. The index for type parameters is whether from_r_tp or is_r_side is
// set.
typedef struct conj_seen_t
{
  alias_memo_t* once[2];
  alias_memo_t* twice[2];
  ast_vec_t tp_done[2];
  alias_memo_t* mod_tp_done[2];

  // Shallowest tp_visit depth hit by a cycle back-edge (SIZE_MAX if none).
  size_t min_cycle_depth;
  bool hit_limit;
} conj_seen_t;

static void collect_conjunction_atoms_rec(ast_t* type, bool is_r_side,
  bool from_r_tp, size_t depth, size_t tp_depth, conj_atom_vec_t* atoms,
  ast_vec_t* owned, conj_seen_t* seen, const alias_visit_t* tp_visit,
  conj_search_t* search, bool* unsat, pass_opt_t* opt);

static void collect_conjunction_atoms(ast_t* type, bool is_r_side,
  bool from_r_tp, conj_atom_vec_t* atoms, ast_vec_t* owned,
  conj_search_t* search, bool* unsat, pass_opt_t* opt);

static bool apply_eph_op_to_type(ast_t** type_p, cap_eph_op_t op, ast_t* pos,
  size_t* steps, pass_opt_t* opt)
{
  if((type_p == NULL) || (*type_p == NULL))
    return true;

  if((steps != NULL) && !conj_step(steps))
    return false;

  ast_t* type = *type_p;

  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* child = ast_child(type); child != NULL; )
      {
        ast_t* next = ast_sibling(child);

        if(!apply_eph_op_to_type(&child, op, pos, steps, opt))
          return false;

        child = next;
      }
      break;

    case TK_ARROW:
      viewpoint_arrow_apply_eph(type, op, pos, opt);
      break;

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
      if((op == CAP_EPH_ALIAS) || (op == CAP_EPH_CONSUME))
      {
        token_id mod = (op == CAP_EPH_ALIAS) ? TK_ALIASED : TK_EPHEMERAL;
        ast_t* m = apply_modifier(type, mod, opt);

        if(m != type)
          ast_replace(type_p, m);
      } else {
        type_change_eph(type, op, pos);
      }
      break;

    case TK_TYPEALIASREF:
      if(((op == CAP_EPH_ALIAS) || (op == CAP_EPH_CONSUME)) &&
        (type_cap(type) == TK_NONE) && (type_eph(type) == TK_NONE))
      {
        type_set_eph(type, (op == CAP_EPH_ALIAS) ? TK_ALIASED : TK_EPHEMERAL);
      } else {
        // Unfold an already-modified alias ref or non-simple eph op so
        // `^`/`!`/unalias/strip compose on the underlying type.
        ast_t* unfolded = typealias_unfold(type);

        if((unfolded != NULL) && (ast_id(unfolded) != TK_TYPEALIASREF))
        {
          ast_replace(type_p, unfolded);

          if(!apply_eph_op_to_type(type_p, op, pos, steps, opt))
            return false;
        } else if(unfolded != NULL) {
          ast_free_unattached(unfolded);
        }
      }
      break;

    default: {}
  }

  return true;
}

static ast_t* apply_tp_modifiers_to_decl(ast_t* decl, ast_t* tp_ref,
  size_t* steps, pass_opt_t* opt)
{
  if(cap_series_eph_only(tp_ref))
  {
    ast_t* r = ast_dup(decl);
    cap_eph_op_t ops[CAP_EPH_OPS_MAX];
    int count = cap_series_eph_ops(tp_ref, ops);

    for(int i = 0; i < count; i++)
    {
      if(!apply_eph_op_to_type(&r, ops[i], tp_ref, steps, opt))
      {
        ast_free_unattached(r);
        return NULL;
      }
    }

    return r;
  }

  if(!cap_series_empty(tp_ref))
  {
    ast_t* r = typeparam_apply_series_bounded(decl, tp_ref, opt, steps,
      CONJ_WORK_LIMIT);

    if(r == NULL)
      return NULL;

    if(!cap_series_owns_eph(tp_ref) && (type_eph(tp_ref) != TK_NONE) &&
      !apply_eph_op_to_type(&r, cap_eph_op(type_eph(tp_ref)), tp_ref, steps,
        opt))
    {
      ast_free_unattached(r);
      return NULL;
    }

    return r;
  }

  ast_t* r = ast_dup(decl);

  if((type_eph(tp_ref) != TK_NONE) &&
    !apply_eph_op_to_type(&r, cap_eph_op(type_eph(tp_ref)), tp_ref, steps,
      opt))
  {
    ast_free_unattached(r);
    return NULL;
  }

  return r;
}

static ast_t* build_conj_from_atoms(const conj_atom_vec_t* atoms,
  size_t skip_idx)
{
  ast_t* first = NULL;
  ast_t* isect = NULL;
  ast_t* last = NULL;

  for(size_t i = 0; i < atoms->count; i++)
  {
    if(i == skip_idx)
      continue;

    if(first == NULL)
    {
      first = ast_dup(atoms->items[i].type);
    } else {
      if(isect == NULL)
      {
        isect = ast_from(first, TK_ISECTTYPE);
        ast_list_append(isect, &last, first);
      }

      ast_list_append(isect, &last, ast_dup(atoms->items[i].type));
    }
  }

  return (isect != NULL) ? isect : first;
}

static void append_union_member(ast_t** dst, ast_t** dst_last, ast_t* branch,
  alias_memo_t** seen_members)
{
  if(branch == NULL)
    return;

  if(ast_id(branch) == TK_UNIONTYPE)
  {
    while(ast_child(branch) != NULL)
    {
      ast_t* c = ast_pop(branch);
      append_union_member(dst, dst_last, c, seen_members);
    }

    ast_free_unattached(branch);
    return;
  }

  const void* ignored;

  if(alias_memo_get(*seen_members, branch, &ignored))
  {
    ast_free_unattached(branch);
    return;
  }

  alias_memo_add(seen_members, branch, NULL);

  if(*dst == NULL)
  {
    *dst = branch;
    *dst_last = NULL;
    return;
  }

  if(ast_id(*dst) != TK_UNIONTYPE)
  {
    ast_t* u = ast_from(*dst, TK_UNIONTYPE);
    *dst_last = NULL;
    ast_list_append(u, dst_last, *dst);
    *dst = u;
  }

  ast_list_append(*dst, dst_last, branch);
}

static bool atoms_pair_unsatisfiable(const conj_atom_vec_t* atoms,
  atom_cap_info_t* cap_info, conj_search_t* search, bool* indet,
  pass_opt_t* opt)
{
  if(atoms->count == 0)
    return false;

  if((search->cap_mode != REFUTE_CAP_CONSTRAINT) && (atoms->count == 1) &&
    !atoms->items[0].repeated)
    return false;

  atom_cap_info_t stack_info[CONJ_STACK_ATOMS];
  atom_cap_info_t* owned_info = NULL;

  if(cap_info == NULL)
  {
    owned_info = (atoms->count <= CONJ_STACK_ATOMS) ? stack_info :
      (atom_cap_info_t*)ponyint_pool_alloc_size(
        atoms->count * sizeof(atom_cap_info_t));
    prepare_atom_cap_info(atoms, owned_info, search, opt);
    cap_info = owned_info;
  }

  bool unsat = false;

  if(search->cap_mode == REFUTE_CAP_CONSTRAINT)
  {
    capset_t joint = CAPSET_ANY_STAR;
    bool has_any_capset = false;

    for(size_t i = 0; i < atoms->count; i++)
    {
      ast_t* atom = atoms->items[i].type;

      if((ast_id(atom) == TK_UNIONTYPE) || (ast_id(atom) == TK_TUPLETYPE))
        continue;

      if(cap_info[i].has_capset)
      {
        has_any_capset = true;
        joint &= cap_info[i].capset;
      }
    }

    if(has_any_capset && (joint == CAPSET_NONE))
      unsat = true;
  }

  bool pair_indet = false;

  for(size_t i = 0; !unsat && (i < atoms->count); i++)
  {
    if(ast_id(atoms->items[i].type) == TK_UNIONTYPE)
      continue;

    for(size_t j = atoms->items[i].repeated ? i : i + 1; j < atoms->count; j++)
    {
      if(ast_id(atoms->items[j].type) == TK_UNIONTYPE)
        continue;

      if(!conj_step(search->steps))
      {
        pair_indet = true;
        break;
      }

      if(atom_pair_unsatisfiable(atoms->items[i].type,
        atoms->items[i].from_r_tp, &cap_info[i], atoms->items[j].type,
        atoms->items[j].from_r_tp, &cap_info[j], search, &pair_indet, opt))
      {
        unsat = true;
        break;
      }
    }

    if(*search->steps > CONJ_WORK_LIMIT)
      break;
  }

  if(!unsat && pair_indet)
    *indet = true;

  if((owned_info != NULL) && (owned_info != stack_info))
    ponyint_pool_free_size(atoms->count * sizeof(atom_cap_info_t), owned_info);

  return unsat;
}

#define FILTER_DECL_UNSAT ((const void*)(uintptr_t)1)

// Recursively prune unsatisfiable DNF branches of `decl` before applying a
// capability or modifier (`<cap>`, `!`, or `^`) on a TK_TYPEPARAMREF. Only
// writes cycle-independent results (`sub_min == SIZE_MAX`) into
// `*local->filtered_decls` so cached entries never leak across
// `exact_capset_ctx_pop`.
static ast_t* filter_satisfiable_decl_rec(ast_t* decl, conj_search_t* local,
  pass_opt_t* opt)
{
  if(decl == NULL)
    return NULL;

  if((local->depth + DEPTH_FILTER_DECL) > GUARD_DEPTH_LIMIT)
    conj_stop(local->steps);

  if(!conj_step(local->steps))
    return ast_dup(decl);

  const void* cached_val = NULL;

  if(alias_memo_get(*local->filtered_decls, decl, &cached_val))
    return (cached_val == FILTER_DECL_UNSAT) ? NULL :
      ast_dup((ast_t*)cached_val);

  size_t* caller_min = local->min_cycle_depth;
  size_t sub_min = SIZE_MAX;
  local->min_cycle_depth = &sub_min;

  // Keep a satisfiable unmodified type parameter reference lazy; expanding it
  // later filters its constraint on demand, avoiding exponential blowup on
  // diamond type-parameter DAGs.
  if((ast_id(decl) == TK_TYPEPARAMREF) && cap_series_empty(decl) &&
    (type_eph(decl) == TK_NONE))
  {
    bool indet = false;
    bool is_unsat = conjunction_unsatisfiable(decl, false, NULL, false, local,
      &indet, opt);
    local->min_cycle_depth = caller_min;

    if((caller_min != NULL) && (sub_min < *caller_min))
      *caller_min = sub_min;

    if(is_unsat)
    {
      if((sub_min == SIZE_MAX) && (*local->steps <= CONJ_WORK_LIMIT))
        alias_memo_add(local->filtered_decls, decl, FILTER_DECL_UNSAT);

      return NULL;
    }

    ast_t* res = ast_dup(decl);

    if((sub_min == SIZE_MAX) && (*local->steps <= CONJ_WORK_LIMIT))
    {
      ast_t* store = ast_dup(res);
      ast_vec_push(local->filtered_owned, store);
      alias_memo_add(local->filtered_decls, decl, store);
    }

    return res;
  }

  conj_atom_vec_t atoms;
  ast_vec_t owned;
  conj_atom_vec_init(&atoms);
  ast_vec_init(&owned);

  bool col_unsat = false;
  collect_conjunction_atoms(decl, false, false, &atoms, &owned, local,
    &col_unsat, opt);

  ast_t* result = NULL;
  bool hit_limit = (*local->steps > CONJ_WORK_LIMIT);

  if(!col_unsat && !hit_limit)
  {
    bool indet = false;
    bool pair_unsat = atoms_pair_unsatisfiable(&atoms, NULL, local, &indet,
      opt);

    if(!pair_unsat)
    {
      size_t u_idx = atoms.count;
      bool has_tuple = false;

      for(size_t i = 0; i < atoms.count; i++)
      {
        if((u_idx == atoms.count) &&
          (ast_id(atoms.items[i].type) == TK_UNIONTYPE))
          u_idx = i;

        if(ast_id(atoms.items[i].type) == TK_TUPLETYPE)
          has_tuple = true;
      }

      if(u_idx == atoms.count)
      {
        result = build_conj_from_atoms(&atoms, atoms.count);

        if((result != NULL) && has_tuple)
        {
          bool t_indet = false;

          if(conjunction_unsatisfiable(result, false, NULL, false, local,
            &t_indet, opt))
          {
            ast_free_unattached(result);
            result = NULL;
          }
        }
      } else {
        ast_t* rest = build_conj_from_atoms(&atoms, u_idx);
        alias_memo_t* seen_members = NULL;
        ast_t* result_last = NULL;

        for(ast_t* member = ast_child(atoms.items[u_idx].type); member != NULL;
          member = ast_sibling(member))
        {
          if(*local->steps > CONJ_WORK_LIMIT)
          {
            hit_limit = true;
            break;
          }

          ast_t* branch;

          if(rest == NULL)
          {
            branch = ast_dup(member);
          } else {
            branch = ast_from(member, TK_ISECTTYPE);
            ast_t* b_last = NULL;
            ast_list_append(branch, &b_last, ast_dup(member));
            ast_list_append(branch, &b_last, ast_dup(rest));
          }

          local->depth += DEPTH_FILTER_DECL;
          ast_t* filtered = filter_satisfiable_decl_rec(branch, local, opt);
          local->depth -= DEPTH_FILTER_DECL;
          ast_free_unattached(branch);
          append_union_member(&result, &result_last, filtered, &seen_members);
        }

        alias_memo_free(seen_members);
        ast_free_unattached(rest);
      }
    }
  }

  if(hit_limit)
  {
    ast_free_unattached(result);
    result = ast_dup(decl);
  }

  for(size_t i = 0; i < owned.count; i++)
    ast_free_unattached(owned.items[i]);

  conj_atom_vec_free(&atoms);
  ast_vec_free(&owned);

  local->min_cycle_depth = caller_min;

  if((caller_min != NULL) && (sub_min < *caller_min))
    *caller_min = sub_min;

  if(!hit_limit && (sub_min == SIZE_MAX) && (*local->steps <= CONJ_WORK_LIMIT))
  {
    if(result != NULL)
    {
      ast_t* store = ast_dup(result);
      ast_vec_push(local->filtered_owned, store);
      alias_memo_add(local->filtered_decls, decl, store);
    } else {
      alias_memo_add(local->filtered_decls, decl, FILTER_DECL_UNSAT);
    }
  }

  return result;
}

static ast_t* filter_satisfiable_decl(ast_t* decl, const conj_search_t* parent,
  pass_opt_t* opt)
{
  const void* cached_val = NULL;

  if(alias_memo_get(*parent->filtered_decls, decl, &cached_val))
    return (cached_val == FILTER_DECL_UNSAT) ? NULL :
      ast_dup((ast_t*)cached_val);

  conj_search_t local;
  conj_search_init_from(&local, parent, CAPSET_NONE, false);

  ast_t* result = filter_satisfiable_decl_rec(decl, &local, opt);

  conj_search_free(&local);
  return result;
}

static size_t alias_visit_depth(const alias_visit_t* list, ast_t* def,
  size_t cur_depth)
{
  size_t d = cur_depth;

  for(const alias_visit_t* p = list; p != NULL; p = p->prev)
  {
    pony_assert(d > 0);
    d--;

    if(p->def == def)
      return d;
  }

  return SIZE_MAX;
}

static void collect_conjunction_atoms_rec(ast_t* type, bool is_r_side,
  bool from_r_tp, size_t depth, size_t tp_depth, conj_atom_vec_t* atoms,
  ast_vec_t* owned, conj_seen_t* seen, const alias_visit_t* tp_visit,
  conj_search_t* search, bool* unsat, pass_opt_t* opt)
{
  if((type == NULL) || ((unsat != NULL) && *unsat) || seen->hit_limit)
    return;

  if((search != NULL) &&
    ((search->depth + (depth * DEPTH_COLLECT)) > GUARD_DEPTH_LIMIT))
    conj_stop(search->steps);

  if((search != NULL) && !conj_step(search->steps))
  {
    seen->hit_limit = true;
    return;
  }

  if(ast_id(type) == TK_TYPEALIASREF)
  {
    // The second time sets `repeated` on the members, so the third time
    // changes nothing.
    size_t side = from_r_tp ? 1 : 0;
    const void* ignored;

    if(alias_memo_get(seen->twice[side], type, &ignored))
      return;

    ast_t* unfolded = typealias_unfold(type);

    if(unfolded != NULL)
    {
      ast_vec_push(owned, unfolded);
      size_t outer_min = seen->min_cycle_depth;
      seen->min_cycle_depth = SIZE_MAX;
      collect_conjunction_atoms_rec(unfolded, is_r_side, from_r_tp, depth + 1,
        tp_depth, atoms, owned, seen, tp_visit, search, unsat, opt);
      size_t sub_min = seen->min_cycle_depth;

      // Somewhere else, an expansion that stopped can have more members.
      if((ast_id(unfolded) == TK_ISECTTYPE) && !seen->hit_limit &&
        (sub_min >= tp_depth))
      {
        bool again = alias_memo_get(seen->once[side], type, &ignored);
        alias_memo_add(again ? &seen->twice[side] : &seen->once[side], type,
          NULL);
      }

      seen->min_cycle_depth = (sub_min < outer_min) ? sub_min : outer_min;
      return;
    }
  }

  if((ast_id(type) == TK_TYPEPARAMREF) &&
    !type_starts_with_pending_capset(type))
  {
    bool declared_only = (search != NULL) && search->declared_only;
    ast_t* def = declared_only ?
      guard_capset_tp_target((ast_t*)ast_data(type)) :
      (ast_t*)ast_data(type);
    size_t hit_d = (def != NULL) ?
      alias_visit_depth(tp_visit, def, tp_depth) : SIZE_MAX;

    if(hit_d < SIZE_MAX)
    {
      if(hit_d < seen->min_cycle_depth)
        seen->min_cycle_depth = hit_d;
    } else if(def != NULL) {
      bool modified = !cap_series_empty(type) || (type_eph(type) != TK_NONE);
      size_t side = (from_r_tp || is_r_side) ? 1 : 0;

      if(!modified)
      {
        if(ast_vec_has(&seen->tp_done[side], def))
          return;
      } else {
        const void* mod_ignored;

        if(alias_memo_get(seen->mod_tp_done[side], type, &mod_ignored))
          return;
      }

      ast_t* target = NULL;

      if(declared_only)
      {
        ast_t* decl = guard_capset_tp_constraint(def);

        if((decl != NULL) && (ast_id(decl) != TK_NONE) &&
          !is_own_constraint(decl, def))
        {
          if(!modified)
          {
            target = decl;
          } else {
            size_t collected = depth * DEPTH_COLLECT;
            search->depth += collected;
            ast_t* filtered = filter_satisfiable_decl(decl, search, opt);
            search->depth -= collected;

            if(filtered == NULL)
            {
              if(unsat != NULL)
                *unsat = true;

              return;
            }

            ast_t* applied = apply_tp_modifiers_to_decl(filtered, type,
              search->steps, opt);
            ast_free_unattached(filtered);

            if(applied == NULL)
            {
              seen->hit_limit = true;
              return;
            }

            ast_vec_push(owned, applied);
            target = applied;
          }
        }
      } else {
        bool u_owned = false;
        ast_t* upper = extract_constraint_upper(type, &u_owned, opt);

        if((upper != NULL) && (upper != type))
        {
          if(u_owned)
            ast_vec_push(owned, upper);

          target = upper;
        }
      }

      if(target != NULL)
      {
        alias_visit_t next_tp = { def, tp_visit };
        size_t my_depth = tp_depth;
        size_t outer_min = seen->min_cycle_depth;
        seen->min_cycle_depth = SIZE_MAX;
        collect_conjunction_atoms_rec(target, is_r_side,
          from_r_tp || is_r_side, depth + 1, tp_depth + 1, atoms, owned,
          seen, &next_tp, search, unsat, opt);
        size_t sub_min = seen->min_cycle_depth;

        if(!seen->hit_limit && (sub_min >= my_depth) &&
          ((unsat == NULL) || !*unsat))
        {
          if(!modified)
            ast_vec_push(&seen->tp_done[side], def);
          else
            alias_memo_add(&seen->mod_tp_done[side], type, NULL);
        }

        seen->min_cycle_depth = ((sub_min < my_depth) &&
          (sub_min < outer_min)) ? sub_min : outer_min;
        return;
      }
    }
  }

  if(ast_id(type) == TK_ISECTTYPE)
  {
    for(ast_t* child = ast_child(type); child != NULL;
      child = ast_sibling(child))
    {
      collect_conjunction_atoms_rec(child, is_r_side, from_r_tp, depth,
        tp_depth, atoms, owned, seen, tp_visit, search, unsat, opt);

      if(((unsat != NULL) && *unsat) || seen->hit_limit)
        return;
    }

    return;
  }

  conj_atom_vec_add(atoms, type, from_r_tp, depth);
}

// Adds each different member of `type` to `atoms`: those of an intersection, an
// alias's type or a type parameter's constraint in place of the type itself.
// With `type B is (A & A)`, `type C is (B & B)` and so on, each level doubles
// the number of members, so an alias to an intersection is completely expanded
// at most twice.
static void collect_conjunction_atoms(ast_t* type, bool is_r_side,
  bool from_r_tp, conj_atom_vec_t* atoms, ast_vec_t* owned,
  conj_search_t* search, bool* unsat, pass_opt_t* opt)
{
  conj_seen_t seen;
  seen.once[0] = NULL;
  seen.once[1] = NULL;
  seen.twice[0] = NULL;
  seen.twice[1] = NULL;
  ast_vec_init(&seen.tp_done[0]);
  ast_vec_init(&seen.tp_done[1]);
  seen.mod_tp_done[0] = NULL;
  seen.mod_tp_done[1] = NULL;
  seen.min_cycle_depth = SIZE_MAX;
  seen.hit_limit = false;

  collect_conjunction_atoms_rec(type, is_r_side, from_r_tp, 0, 0, atoms, owned,
    &seen, NULL, search, unsat, opt);

  for(size_t i = 0; i < 2; i++)
  {
    alias_memo_free(seen.once[i]);
    alias_memo_free(seen.twice[i]);
    ast_vec_free(&seen.tp_done[i]);
    alias_memo_free(seen.mod_tp_done[i]);
  }
}

static bool atoms_violate_cap_filter(const conj_atom_vec_t* atoms,
  const atom_cap_info_t* cap_info, const conj_search_t* search)
{
  for(size_t i = 0; i < atoms->count; i++)
  {
    ast_t* atom = atoms->items[i].type;

    if((ast_id(atom) == TK_UNIONTYPE) || (ast_id(atom) == TK_TUPLETYPE))
      continue;

    if((cap_info[i].capset & search->cap_filter) == CAPSET_NONE)
      return true;
  }

  return false;
}

static bool eval_tuple_elems_conj(ast_t* const* elem_conjs, size_t arity,
  conj_search_t* search, capset_t cap_filter, bool cap_filter_all_elems,
  bool existential, bool* indet, pass_opt_t* opt);

static bool declared_tuple_atoms_unsatisfiable(const conj_atom_vec_t* atoms,
  const atom_cap_info_t* cap_info, conj_search_t* search, bool* indet,
  pass_opt_t* opt)
{
  ast_t* first_tuple = NULL;

  for(size_t i = 0; i < atoms->count; i++)
  {
    if(ast_id(atoms->items[i].type) == TK_TUPLETYPE)
    {
      first_tuple = atoms->items[i].type;
      break;
    }
  }

  if(first_tuple == NULL)
    return false;

  size_t arity = ast_childcount(first_tuple);
  ast_t** elem_conjs = (ast_t**)ponyint_pool_alloc_size(
    arity * sizeof(ast_t*));
  bool* elem_owned = (bool*)ponyint_pool_alloc_size(arity * sizeof(bool));

  ast_t* stack_cur[CONJ_STACK_ATOMS];
  bool stack_is_tup[CONJ_STACK_ATOMS];
  ast_t** cur = (atoms->count <= CONJ_STACK_ATOMS) ? stack_cur :
    (ast_t**)ponyint_pool_alloc_size(atoms->count * sizeof(ast_t*));
  bool* is_tup = (atoms->count <= CONJ_STACK_ATOMS) ? stack_is_tup :
    (bool*)ponyint_pool_alloc_size(atoms->count * sizeof(bool));

  for(size_t i = 0; i < atoms->count; i++)
  {
    ast_t* atom = atoms->items[i].type;

    if(ast_id(atom) == TK_TUPLETYPE)
    {
      cur[i] = ast_child(atom);
      is_tup[i] = true;
    } else {
      is_tup[i] = false;
      cur[i] = cap_info[i].is_top_nominal ? atom : NULL;
    }
  }

  for(size_t p = 0; p < arity; p++)
  {
    ast_t* e_first = NULL;
    ast_t* e_isect = NULL;
    ast_t* e_last = NULL;

    for(size_t i = 0; i < atoms->count; i++)
    {
      ast_t* add_node = cur[i];

      if(is_tup[i] && (cur[i] != NULL))
        cur[i] = ast_sibling(cur[i]);

      if(add_node == NULL)
        continue;

      if(e_first == NULL)
      {
        e_first = add_node;
      } else {
        if(e_isect == NULL)
        {
          e_isect = ast_from(e_first, TK_ISECTTYPE);
          ast_list_append(e_isect, &e_last, ast_dup(e_first));
        }

        ast_list_append(e_isect, &e_last, ast_dup(add_node));
      }
    }

    elem_conjs[p] = (e_isect != NULL) ? e_isect : e_first;
    elem_owned[p] = (e_isect != NULL);
  }

  capset_t combined_other = ((search->cap_filter != CAPSET_NONE) &&
    search->cap_filter_all_elems) ? search->cap_filter : CAPSET_ANY_STAR;

  for(size_t i = 0; i < atoms->count; i++)
  {
    if(is_tup[i] || (cur[i] != NULL))
      continue;

    if(cap_info[i].has_capset)
      combined_other &= cap_info[i].capset;
  }

  if(cur != stack_cur)
    ponyint_pool_free_size(atoms->count * sizeof(ast_t*), cur);

  if(is_tup != stack_is_tup)
    ponyint_pool_free_size(atoms->count * sizeof(bool), is_tup);

  bool unsat = false;

  if(combined_other == CAPSET_NONE)
  {
    unsat = true;
  } else if(combined_other != CAPSET_ANY_STAR) {
    // Universal check subsumes both unfiltered satisfiability and any incoming
    // universal cap_filter (since combined_other <= cap_filter).
    unsat = eval_tuple_elems_conj(elem_conjs, arity, search, combined_other,
      true, false, indet, opt);
  } else {
    unsat = eval_tuple_elems_conj(elem_conjs, arity, search, CAPSET_NONE,
      false, false, indet, opt);
  }

  // Apply an existential cap_filter across tuple elements (universal
  // cap_filter_all_elems was already enforced by combined_other above).
  if(!unsat && (search->cap_filter != CAPSET_NONE) &&
    !search->cap_filter_all_elems)
  {
    capset_t eff_filter = search->cap_filter & combined_other;

    if(eff_filter == CAPSET_NONE)
      unsat = true;
    else
      unsat = eval_tuple_elems_conj(elem_conjs, arity, search, eff_filter,
        false, true, indet, opt);
  }

  for(size_t p = 0; p < arity; p++)
  {
    if(elem_owned[p])
      ast_free_unattached(elem_conjs[p]);
  }

  ponyint_pool_free_size(arity * sizeof(bool), elem_owned);
  ponyint_pool_free_size(arity * sizeof(ast_t*), elem_conjs);
  return unsat;
}

// conjunction_unsatisfiable, for two types that are neither a union nor an
// alias that can unfold.
static bool atoms_conjunction_unsatisfiable(ast_t* a, bool a_from_r_tp,
  ast_t* b, bool b_from_r_tp, conj_search_t* search, bool* indet,
  pass_opt_t* opt);

// compute_conjunction_unsatisfiable, for two types that aren't aliases that can
// unfold.
static bool unfolded_conjunction_unsatisfiable(ast_t* a, bool a_from_r_tp,
  ast_t* b, bool b_from_r_tp, conj_search_t* search, bool* indet,
  pass_opt_t* opt)
{
  if((a != NULL) && (ast_id(a) == TK_UNIONTYPE))
  {
    bool all_unsat = true;
    bool any_indet = false;
    bool any_definite_sat = false;

    for(ast_t* child = ast_child(a); child != NULL; child = ast_sibling(child))
    {
      bool child_indet = false;

      if(!conjunction_unsatisfiable(child, a_from_r_tp, b, b_from_r_tp,
        search, &child_indet, opt))
      {
        all_unsat = false;

        if(child_indet)
        {
          any_indet = true;
        } else {
          any_definite_sat = true;
          break;
        }
      }
    }

    if(!all_unsat && any_indet && !any_definite_sat)
      *indet = true;

    return all_unsat;
  }

  if((b != NULL) && (ast_id(b) == TK_UNIONTYPE))
  {
    bool all_unsat = true;
    bool any_indet = false;
    bool any_definite_sat = false;

    for(ast_t* child = ast_child(b); child != NULL; child = ast_sibling(child))
    {
      bool child_indet = false;

      if(!conjunction_unsatisfiable(a, a_from_r_tp, child, b_from_r_tp,
        search, &child_indet, opt))
      {
        all_unsat = false;

        if(child_indet)
        {
          any_indet = true;
        } else {
          any_definite_sat = true;
          break;
        }
      }
    }

    if(!all_unsat && any_indet && !any_definite_sat)
      *indet = true;

    return all_unsat;
  }

  if((search->depth + DEPTH_CONJ_ATOMS) > GUARD_DEPTH_LIMIT)
  {
    conj_stop_deep(search, indet);
    return false;
  }

  search->depth += DEPTH_CONJ_ATOMS;
  bool unsat = atoms_conjunction_unsatisfiable(a, a_from_r_tp, b, b_from_r_tp,
    search, indet, opt);
  search->depth -= DEPTH_CONJ_ATOMS;
  return unsat;
}

// Computes a result for conjunction_unsatisfiable. An alias can contain itself
// only in the type argument of a named type, and guard_refute, which compares
// those, stops at a pair in `cycles`. The flatten pass rejects a type parameter
// that is a member of its own constraint. One with no constraint, or in a loop
// such as `X: Y, Y: X`, has no upper bound, so it isn't expanded.
static bool compute_conjunction_unsatisfiable(ast_t* a, bool a_from_r_tp,
  ast_t* b, bool b_from_r_tp, conj_search_t* search, bool* indet,
  pass_opt_t* opt)
{
  if((a == NULL) && (b == NULL))
    return false;

  // The caller can have built these for this call.
  subtype_count_limited(a);
  subtype_count_limited(b);

  if(!conj_step(search->steps))
  {
    *indet = true;
    return false;
  }

  // An alias and the type that it stands for are one level.
  ast_t* a_unfolded = ((a != NULL) && (ast_id(a) == TK_TYPEALIASREF)) ?
    typealias_unfold(a) : NULL;
  ast_t* b_unfolded = ((b != NULL) && (ast_id(b) == TK_TYPEALIASREF)) ?
    typealias_unfold(b) : NULL;

  if(a_unfolded != NULL)
    subtype_count_limited(a_unfolded);

  if(b_unfolded != NULL)
    subtype_count_limited(b_unfolded);

  bool unsat = unfolded_conjunction_unsatisfiable(
    (a_unfolded != NULL) ? a_unfolded : a, a_from_r_tp,
    (b_unfolded != NULL) ? b_unfolded : b, b_from_r_tp, search, indet, opt);
  ast_free_unattached(a_unfolded);
  ast_free_unattached(b_unfolded);
  return unsat;
}

// Not inlined, so that an alias or a union doesn't take the stack for the
// buffers here.
static PONY_NOINLINE bool atoms_conjunction_unsatisfiable(ast_t* a,
  bool a_from_r_tp, ast_t* b, bool b_from_r_tp, conj_search_t* search,
  bool* indet, pass_opt_t* opt)
{
  conj_atom_vec_t atoms;
  ast_vec_t owned;
  conj_atom_vec_init(&atoms);
  ast_vec_init(&owned);

  bool unsat = false;
  bool local_indet = false;
  atom_cap_info_t stack_cap_info[CONJ_STACK_ATOMS];
  atom_cap_info_t* cap_info = NULL;

  collect_conjunction_atoms(a, false, a_from_r_tp, &atoms, &owned, search,
    &unsat, opt);

  if(!unsat)
    collect_conjunction_atoms(b, true, b_from_r_tp, &atoms, &owned, search,
      &unsat, opt);

  if(*search->steps > CONJ_WORK_LIMIT)
  {
    local_indet = true;
    unsat = false;
    goto done;
  }

  if(!unsat && search->declared_only)
  {
    if(atoms.count > 0)
    {
      cap_info = (atoms.count <= CONJ_STACK_ATOMS) ? stack_cap_info :
        (atom_cap_info_t*)ponyint_pool_alloc_size(
          atoms.count * sizeof(atom_cap_info_t));
      prepare_atom_cap_info(&atoms, cap_info, search, opt);
    }

    if((search->cap_filter != CAPSET_NONE) &&
      atoms_violate_cap_filter(&atoms, cap_info, search))
      unsat = true;

    if(!unsat && atoms_pair_unsatisfiable(&atoms, cap_info, search,
      &local_indet, opt))
      unsat = true;

    if(!unsat)
    {
      // Split the shallowest (outermost) union not already active on this
      // branch so alias DAGs peel without re-introducing split unions.
      size_t u_idx = atoms.count;
      size_t best_depth = SIZE_MAX;

      for(size_t i = 0; i < atoms.count; i++)
      {
        if(ast_id(atoms.items[i].type) != TK_UNIONTYPE)
          continue;

        if(active_unions_has(search->active_unions, atoms.items[i].type,
          atoms.items[i].hash))
        {
          search->used_active_union = true;
          continue;
        }

        if(atoms.items[i].depth < best_depth)
        {
          u_idx = i;
          best_depth = atoms.items[i].depth;
        }
      }

      if(u_idx < atoms.count)
      {
        ast_t* rest = NULL;
        bool rest_owned = false;
        ast_t* first_rest = NULL;
        ast_t* rest_isect = NULL;
        ast_t* rest_last = NULL;

        for(size_t i = 0; i < atoms.count; i++)
        {
          if(i == u_idx)
            continue;

          if((ast_id(atoms.items[i].type) == TK_UNIONTYPE) &&
            active_unions_has(search->active_unions, atoms.items[i].type,
              atoms.items[i].hash))
          {
            search->used_active_union = true;
            continue;
          }

          if(first_rest == NULL)
          {
            first_rest = atoms.items[i].type;
          } else {
            if(rest_isect == NULL)
            {
              rest_isect = ast_from(first_rest, TK_ISECTTYPE);
              ast_list_append(rest_isect, &rest_last, ast_dup(first_rest));
              rest_owned = true;
            }

            ast_list_append(rest_isect, &rest_last,
              ast_dup(atoms.items[i].type));
          }
        }

        rest = (rest_isect != NULL) ? rest_isect : first_rest;

        active_union_t next_u = { atoms.items[u_idx].type,
          atoms.items[u_idx].hash, search->active_unions };
        const active_union_t* prev_active = search->active_unions;
        size_t prev_active_id = search->active_id;
        search->active_unions = &next_u;
        search->active_id = ++search->next_active_id;

        bool all_u = true;
        bool any_i = false;
        bool any_definite_sat = false;

        for(ast_t* member = ast_child(atoms.items[u_idx].type); member != NULL;
          member = ast_sibling(member))
        {
          bool member_indet = false;

          if(!conjunction_unsatisfiable(member, false, rest, false, search,
            &member_indet, opt))
          {
            all_u = false;

            if(member_indet)
            {
              any_i = true;
            } else {
              any_definite_sat = true;
              break;
            }
          }

          if(*search->steps > CONJ_WORK_LIMIT)
          {
            all_u = false;
            any_i = true;
            break;
          }
        }

        search->active_unions = prev_active;
        search->active_id = prev_active_id;

        if(rest_owned)
          ast_free_unattached(rest);

        if(all_u)
          unsat = true;
        else if(any_i && !any_definite_sat)
          local_indet = true;

        goto done;
      }
    }
  }

  for(size_t i = 0; !unsat && !search->declared_only && (i < atoms.count); i++)
  {
    if(ast_id(atoms.items[i].type) == TK_UNIONTYPE)
    {
      bool all_u = true;
      bool any_i = false;
      bool any_definite_sat = false;

      for(ast_t* member = ast_child(atoms.items[i].type); member != NULL;
        member = ast_sibling(member))
      {
        bool member_unsat = false;
        bool member_indet = false;

        for(size_t j = 0; !member_unsat && (j < atoms.count); j++)
        {
          if((j == i) && !atoms.items[i].repeated)
            continue;

          if(conjunction_unsatisfiable(member, atoms.items[i].from_r_tp,
            atoms.items[j].type, atoms.items[j].from_r_tp, search,
            &member_indet, opt))
            member_unsat = true;
        }

        if(!member_unsat)
        {
          all_u = false;

          if(member_indet)
            any_i = true;
          else
            any_definite_sat = true;
        }
      }

      if(all_u)
        unsat = true;
      else if(any_i && !any_definite_sat)
        local_indet = true;
    }
  }

  if(!unsat && !search->declared_only &&
    atoms_pair_unsatisfiable(&atoms, NULL, search, &local_indet, opt))
    unsat = true;

  if(!unsat && search->declared_only &&
    declared_tuple_atoms_unsatisfiable(&atoms, cap_info, search, &local_indet,
      opt))
    unsat = true;

done:
  if(!unsat && local_indet)
    *indet = true;

  if((cap_info != NULL) && (cap_info != stack_cap_info))
    ponyint_pool_free_size(atoms.count * sizeof(atom_cap_info_t), cap_info);

  for(size_t i = 0; i < owned.count; i++)
    ast_free_unattached(owned.items[i]);

  conj_atom_vec_free(&atoms);
  ast_vec_free(&owned);
  return unsat;
}

static bool eval_tuple_elems_conj(ast_t* const* elem_conjs, size_t arity,
  conj_search_t* search, capset_t cap_filter, bool cap_filter_all_elems,
  bool existential, bool* indet, pass_opt_t* opt)
{
  conj_search_t local_s;
  conj_search_t* target_s = NULL;
  bool owned = false;

  if((cap_filter == CAPSET_NONE) && (search->cap_filter != CAPSET_NONE) &&
    (search->unfiltered != NULL))
  {
    target_s = search->unfiltered;
  } else if((search->cap_filter == cap_filter) &&
    ((cap_filter == CAPSET_NONE) ||
      (search->cap_filter_all_elems == cap_filter_all_elems))) {
    target_s = search;
  } else {
    conj_search_init_from(&local_s, search, cap_filter, cap_filter_all_elems);
    target_s = &local_s;
    owned = true;
  }

  const active_union_t* saved_au = target_s->active_unions;
  size_t saved_id = target_s->active_id;
  bool saved_used = target_s->used_active_union;
  size_t saved_depth = target_s->depth;

  // `target_s` can be `search->unfiltered`, which has a depth of its own.
  target_s->depth = search->depth + DEPTH_CONJ_TUPLE;

  if(!owned)
  {
    target_s->active_unions = NULL;
    target_s->active_id = 0;
    target_s->used_active_union = false;
  }

  bool unsat = false;

  if(!existential)
  {
    bool any_e_indet = false;

    for(size_t p = 0; !unsat && (p < arity); p++)
    {
      bool e_indet = false;

      if(conjunction_unsatisfiable(elem_conjs[p], false, NULL, false, target_s,
        &e_indet, opt))
        unsat = true;
      else if(e_indet)
        any_e_indet = true;
    }

    if(!unsat && any_e_indet)
      *indet = true;
  } else {
    bool all_killed = true;
    bool any_e_indet = false;
    bool any_definite_sat = false;

    for(size_t p = 0; p < arity; p++)
    {
      bool e_indet = false;

      if(!conjunction_unsatisfiable(elem_conjs[p], false, NULL, false, target_s,
        &e_indet, opt))
      {
        all_killed = false;

        if(e_indet)
        {
          any_e_indet = true;
        } else {
          any_definite_sat = true;
          break;
        }
      }
    }

    unsat = all_killed;

    if(!unsat && any_e_indet && !any_definite_sat)
      *indet = true;
  }

  target_s->depth = saved_depth;

  if(!owned)
  {
    target_s->active_unions = saved_au;
    target_s->active_id = saved_id;
    target_s->used_active_union = saved_used;
  } else {
    conj_search_free(&local_s);
  }

  return unsat;
}

static bool has_conjunction_parts(ast_t* type)
{
  if(type == NULL)
    return false;

  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    case TK_TYPEALIASREF:
    case TK_TYPEPARAMREF:
      return true;

    default:
      return false;
  }
}

// Whether no type can be both `a` and `b`, with capabilities compared as
// `search->cap_mode` says. A NULL `a` or `b` stands for any type. False can
// also mean that it can't tell. Sets `indet` when a comparison that stopped
// early could change a result of false. `indet` means nothing when the result is
// true.
static bool conjunction_unsatisfiable(ast_t* a, bool a_from_r_tp, ast_t* b,
  bool b_from_r_tp, conj_search_t* search, bool* indet, pass_opt_t* opt)
{
  if(*search->steps > CONJ_WORK_LIMIT)
  {
    *indet = true;
    return false;
  }

  if(!has_conjunction_parts(a) && !has_conjunction_parts(b))
    return compute_conjunction_unsatisfiable(a, a_from_r_tp, b, b_from_r_tp,
      search, indet, opt);

  conj_result_t key;
  key.a = conj_type_key(search, a, a_from_r_tp);
  key.b = conj_type_key(search, b, b_from_r_tp);
  key.active_id = 0;
  size_t index = HASHMAP_UNKNOWN;
  conj_result_t* r = conj_results_get(&search->results, &key, &index);

  if((r == NULL) && (search->active_id != 0))
  {
    key.active_id = search->active_id;
    index = HASHMAP_UNKNOWN;
    r = conj_results_get(&search->results, &key, &index);

    if(r != NULL)
      search->used_active_union = true;
  }

  if(r == NULL)
  {
    if((search->depth + DEPTH_CONJ) > GUARD_DEPTH_LIMIT)
    {
      conj_stop_deep(search, indet);
      return false;
    }

    bool prev_used = search->used_active_union;
    search->used_active_union = false;
    size_t* prev_min = search->min_cycle_depth;
    size_t local_min = SIZE_MAX;

    if(prev_min != NULL)
      search->min_cycle_depth = &local_min;

    bool local_indet = false;
    search->depth += DEPTH_CONJ;
    bool unsat = compute_conjunction_unsatisfiable(a, a_from_r_tp, b,
      b_from_r_tp, search, &local_indet, opt);
    search->depth -= DEPTH_CONJ;
    search->min_cycle_depth = prev_min;
    bool child_used = search->used_active_union;
    search->used_active_union = prev_used || child_used;

    if((prev_min != NULL) && (local_min < *prev_min))
      *prev_min = local_min;

    if(*search->steps > CONJ_WORK_LIMIT)
    {
      if(!unsat && local_indet)
        *indet = true;

      return unsat;
    }

    r = POOL_ALLOC(conj_result_t);
    r->a = key.a;
    r->b = key.b;
    r->active_id = child_used ? search->active_id : 0;
    r->min_cycle_depth = local_min;
    r->indet = unsat ? false : local_indet;
    r->unsat = unsat;
    conj_result_t* prev = conj_results_put(&search->results, r);

    if(prev != NULL)
      conj_result_free(prev);
  } else if((search->min_cycle_depth != NULL) &&
    (r->min_cycle_depth < *search->min_cycle_depth)) {
    *search->min_cycle_depth = r->min_cycle_depth;
  }

  if(!r->unsat && r->indet)
    *indet = true;

  return r->unsat;
}

static ast_t* extract_constraint_upper(ast_t* type,
  bool* owned, pass_opt_t* opt)
{
  *owned = false;

  if(type == NULL)
    return NULL;

  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    *owned = true;
    ast_t* upper = typeparam_upper_nested(type, opt);

    // An aliased type parameter `B!` whose constraint permits iso^ or trn^ can
    // be instantiated with an ephemeral value (`(iso^)! = iso`, `(trn^)! =
    // trn`), whereas the upper bound of `B!` is a nominal carrying `!` that
    // aliases iso->tag and trn->box. Union with the unaliased upper bound so
    // both ephemeral and non-ephemeral instantiations remain represented.
    if((upper != NULL) && (type_eph(type) == TK_ALIASED) &&
      ((typeparam_capset((ast_t*)ast_data(type)) &
        (CAPSET_ISO_EPH | CAPSET_TRN_EPH)) != 0))
    {
      ast_t* unaliased = ast_dup(type);

      // The `!` can be a recorded change.
      if(cap_series_eph_only(unaliased))
        type_clear_changes(unaliased);

      type_set_eph(unaliased, TK_NONE);
      ast_t* upper_unaliased = typeparam_upper_nested(unaliased, opt);
      ast_free_unattached(unaliased);

      if(upper_unaliased != NULL)
      {
        ast_t* both = ast_from(type, TK_UNIONTYPE);
        ast_append(both, upper);
        ast_append(both, upper_unaliased);
        return both;
      }
    }

    return upper;
  }

  return type;
}

static bool refute_by_conjunction(ast_t* l, ast_t* r, refute_cap_t cap_mode,
  bool* indet, const refute_cycle_t* cycles, pass_opt_t* opt)
{
  bool l_owned = false;
  ast_t* l_upper = extract_constraint_upper(l, &l_owned, opt);

  conj_search_t search;
  conj_search_init(&search, cap_mode, cycles);
  search.depth += DEPTH_REFUTE_BY_CONJ;
  bool unsat = conjunction_unsatisfiable(l_upper, false, r, false, &search,
    indet, opt);
  conj_search_free(&search);

  if(l_owned)
    ast_free_unattached(l_upper);

  return unsat;
}

static bool bare_lambda_refute(ast_t* l, ast_t* l_def, ast_t* r, ast_t* r_def,
  bool* indet, const refute_cycle_t* cycles, pass_opt_t* opt)
{
  if((ast_id(l_def) != TK_INTERFACE) || (ast_id(r_def) != TK_INTERFACE))
    return false;

  const char* apply_name = stringtab(opt->strtab, "apply");
  ast_t* l_apply = ast_get(l_def, apply_name);
  ast_t* r_apply = ast_get(r_def, apply_name);

  if((l_apply == NULL) || (r_apply == NULL) ||
    (ast_id(l_apply) != TK_FUN) || (ast_id(r_apply) != TK_FUN))
    return false;

  ast_t* l_reified = NULL;
  ast_t* r_reified = NULL;
  ast_t* l_typeargs = ast_childidx(l, 2);
  ast_t* r_typeargs = ast_childidx(r, 2);

  if(ast_childcount(l_typeargs) > 0)
  {
    l_reified = reify(l_apply, ast_childidx(l_def, 1), l_typeargs, NULL, true);

    if(l_reified == NULL)
      return false;

    l_apply = l_reified;
  }

  if(ast_childcount(r_typeargs) > 0)
  {
    r_reified = reify(r_apply, ast_childidx(r_def, 1), r_typeargs, NULL, true);

    if(r_reified == NULL)
    {
      ast_free_unattached(l_reified);
      return false;
    }

    r_apply = r_reified;
  }

  bool refuted = false;
  ast_t* l_params = ast_childidx(l_apply, 3);
  ast_t* r_params = ast_childidx(r_apply, 3);
  ast_t* l_res = ast_childidx(l_apply, 4);
  ast_t* r_res = ast_childidx(r_apply, 4);
  ast_t* l_err = ast_childidx(l_apply, 6);
  ast_t* r_err = ast_childidx(r_apply, 6);

  if((ast_childcount(l_params) != ast_childcount(r_params)) ||
    ((ast_id(l_err) == TK_QUESTION) && (ast_id(r_err) != TK_QUESTION)))
  {
    refuted = true;
  } else {
    ast_t* lp = ast_child(l_params);
    ast_t* rp = ast_child(r_params);

    while(!refuted && (lp != NULL) && (rp != NULL))
    {
      ast_t* lpt = consume_type(ast_childidx(lp, 1), TK_NONE, false, NULL, opt);
      ast_t* rpt = consume_type(ast_childidx(rp, 1), TK_NONE, false, NULL, opt);

      if((lpt != NULL) && (rpt != NULL) &&
        guard_refute(rpt, lpt, REFUTE_CAP_SUB, indet, cycles, opt))
        refuted = true;

      ast_free_unattached(lpt);
      ast_free_unattached(rpt);
      lp = ast_sibling(lp);
      rp = ast_sibling(rp);
    }

    if(!refuted && guard_refute(l_res, r_res, REFUTE_CAP_SUB, indet, cycles,
      opt))
      refuted = true;
  }

  ast_free_unattached(l_reified);
  ast_free_unattached(r_reified);
  return refuted;
}

// refute_pair, for two types that aren't aliases.
static bool refute_unfolded_pair(ast_t* l, ast_t* r, refute_cap_t cap_mode,
  bool* indet, const refute_cycle_t* cycles, pass_opt_t* opt)
{
  ast_t* l_opened = viewpoint_open(l, opt);

  if(l_opened != NULL)
  {
    bool res = guard_refute(l_opened, r, cap_mode, indet, cycles, opt);
    ast_free_unattached(l_opened);
    return res;
  }

  ast_t* r_opened = viewpoint_open(r, opt);

  if(r_opened != NULL)
  {
    bool res = guard_refute(l, r_opened, cap_mode, indet, cycles, opt);
    ast_free_unattached(r_opened);
    return res;
  }

  if(is_type_closed(l, opt) && is_type_closed(r, opt))
  {
    if(cap_mode == REFUTE_CAP_SUB)
      return never_related(l, r, is_subtype_noting_guard, indet, opt);

    bool stopped = false;
    bool ok = is_subtype_constraint_noting_guard(l, r, &stopped, opt);

    if(stopped)
      *indet = true;

    return !ok && !stopped;
  }

  if(ast_id(l) == TK_UNIONTYPE)
  {
    for(ast_t* child = ast_child(l); child != NULL;
      child = ast_sibling(child))
    {
      if(guard_refute(child, r, cap_mode, indet, cycles, opt))
        return true;
    }

    return false;
  }

  if(ast_id(r) == TK_ISECTTYPE)
  {
    for(ast_t* child = ast_child(r); child != NULL;
      child = ast_sibling(child))
    {
      if(guard_refute(l, child, cap_mode, indet, cycles, opt))
        return true;
    }

    return refute_by_conjunction(l, r, cap_mode, indet, cycles, opt);
  }

  ast_t* l_base = l;

  while(ast_id(l_base) == TK_ARROW)
    l_base = ast_childidx(l_base, 1);

  ast_t* r_base = r;

  while(ast_id(r_base) == TK_ARROW)
    r_base = ast_childidx(r_base, 1);

  // Union on R runs before the capability and bare checks, because a branch can
  // be an exception to them: a bare type matches a capability set without a
  // type, such as `#share`. Skip when L can instantiate to a union or
  // intersection.
  if(ast_id(r) == TK_UNIONTYPE)
  {
    if((ast_id(l_base) != TK_TYPEPARAMREF) && (ast_id(l_base) != TK_ISECTTYPE))
    {
      bool all_refuted = true;
      bool any_indet = false;
      bool any_definite_false = false;

      for(ast_t* child = ast_child(r); child != NULL;
        child = ast_sibling(child))
      {
        bool child_indet = false;

        if(!guard_refute(l, child, cap_mode, &child_indet, cycles, opt))
        {
          all_refuted = false;

          if(child_indet)
            any_indet = true;
          else
            any_definite_false = true;
        }
      }

      if(all_refuted)
        return true;

      if(any_indet && !any_definite_false)
        *indet = true;

      return false;
    }

    return refute_by_conjunction(l, r, cap_mode, indet, cycles, opt);
  }

  // An intersection without a union in it subtypes a tuple, concrete nominal,
  // or trait only when at least one intersection member individually subtypes
  // it. This rule doesn't hold for a constraint whose members have different
  // capabilities, such as `(T #any & Any #share)` (see is_isect_sub_x in
  // type/subtype.c). `l` is a type and not a constraint, and all members of an
  // intersection type have the same capability (see type/isect.c). With a
  // union, a constraint can leave only some of the union's members (see
  // distributed_isect_sub_x in type/subtype.c). The rule also doesn't hold
  // for a condition with tuples, because what meets
  // `(C, Any val) & (Any val, D)` is a `(C, D)`. A type can't have such an `&`.
  if((ast_id(l) == TK_ISECTTYPE) && !isect_has_union_part(l))
  {
    bool per_member_only = (ast_id(r) == TK_TUPLETYPE);

    if(!per_member_only && (ast_id(r_base) == TK_NOMINAL))
    {
      ast_t* r_def = (ast_t*)ast_data(r_base);

      if((r_def != NULL) && (is_concrete_nominal_def(r_def) ||
        (ast_id(r_def) == TK_TRAIT)))
        per_member_only = true;
    }

    if(per_member_only)
    {
      bool all_refuted = true;
      bool any_indet = false;
      bool any_definite_false = false;

      for(ast_t* child = ast_child(l); child != NULL;
        child = ast_sibling(child))
      {
        bool child_indet = false;

        if(!guard_refute(child, r, cap_mode, &child_indet, cycles, opt))
        {
          all_refuted = false;

          if(child_indet)
            any_indet = true;
          else
            any_definite_false = true;
        }
      }

      if(all_refuted)
        return true;

      if(any_indet && !any_definite_false)
        *indet = true;
    }
  }

  // Tuples run before bare checks because is_bare recurses into tuple
  // elements.
  if((ast_id(l) == TK_TUPLETYPE) || (ast_id(r) == TK_TUPLETYPE))
  {
    if((ast_id(l) == TK_TUPLETYPE) && (ast_id(r) == TK_TUPLETYPE))
    {
      if(ast_childcount(l) != ast_childcount(r))
        return true;

      ast_t* lc = ast_child(l);
      ast_t* rc = ast_child(r);

      while((lc != NULL) && (rc != NULL))
      {
        if(guard_refute(lc, rc, cap_mode, indet, cycles, opt))
          return true;

        lc = ast_sibling(lc);
        rc = ast_sibling(rc);
      }

      return false;
    }

    if(ast_id(l) == TK_TUPLETYPE)
    {
      if(ast_id(r_base) == TK_NOMINAL)
      {
        if(is_top_type(r_base, true, opt))
        {
          for(ast_t* lc = ast_child(l); lc != NULL; lc = ast_sibling(lc))
          {
            if(guard_refute(lc, r, cap_mode, indet, cycles, opt))
              return true;
          }

          return false;
        }

        return true;
      }
    }
    else if(ast_id(l_base) == TK_NOMINAL)
    {
      return true;
    }

    return refute_by_conjunction(l, r, cap_mode, indet, cycles, opt);
  }

  if(guard_caps_incompatible(l, r, cap_mode, indet, opt))
    return true;

  // With REFUTE_CAP_SUB, refute_by_conjunction doesn't compare capabilities.
  // For two uses of the same definition, that leaves only the type arguments.
  if((cap_mode == REFUTE_CAP_SUB) && same_concrete_def(l_base, r_base))
    return typeargs_never_same(l_base, r_base, indet, cycles, opt);

  if(refute_by_conjunction(l, r, cap_mode, indet, cycles, opt))
    return true;

  if((ast_id(l_base) == TK_NOMINAL) && (ast_id(r_base) == TK_NOMINAL))
  {
    bool l_bare = is_bare(l_base, opt);
    bool r_bare = is_bare(r_base, opt);

    if(l_bare != r_bare)
      return !l_bare || !is_bare_cap_set(r_base);

    ast_t* l_def = (ast_t*)ast_data(l_base);
    ast_t* r_def = (ast_t*)ast_data(r_base);

    if((l_def == NULL) || (r_def == NULL))
      return false;

    if(l_bare && r_bare &&
      bare_lambda_refute(l_base, l_def, r_base, r_def, indet, cycles, opt))
      return true;

    bool l_conc = is_concrete_nominal_def(l_def);
    bool r_conc = is_concrete_nominal_def(r_def);

    if(!l_conc && r_conc)
      return true;

    if((ast_id(l_def) == TK_INTERFACE) && (ast_id(r_def) == TK_TRAIT))
      return true;

    if(l_conc && r_conc)
    {
      // For the same definition, refute_by_conjunction has compared the type
      // arguments.
      return l_def != r_def;
    }

    if(l_conc && (ast_id(r_def) == TK_TRAIT))
    {
      if((ast_id(l_def) == TK_STRUCT) || !entity_provides_def(l_def, r_def))
        return true;
    }

    if(l_conc && (ast_id(r_def) == TK_INTERFACE) &&
      !is_bare_cap_set(r_base))
    {
      if((ast_id(l_def) == TK_STRUCT) ||
        ast_has_annotation(l_def, "nosupertype", opt->strtab))
        return true;
    }
  }

  return false;
}

// guard_refute, for a pair that `cycles` starts with.
static bool refute_pair(ast_t* l, ast_t* r, refute_cap_t cap_mode,
  bool* indet, const refute_cycle_t* cycles, pass_opt_t* opt)
{
  bool l_alias = ast_id(l) == TK_TYPEALIASREF;
  bool r_alias = ast_id(r) == TK_TYPEALIASREF;

  // An alias and the type that it stands for are one level.
  ast_t* l_type = l_alias ? typealias_unfold(l) : l;
  ast_t* r_type = r_alias ? typealias_unfold(r) : r;
  bool refuted = false;

  if((l_type != NULL) && (r_type != NULL))
  {
    if(l_alias)
      subtype_count_limited(l_type);

    if(r_alias)
      subtype_count_limited(r_type);

    refuted = refute_unfolded_pair(l_type, r_type, cap_mode, indet, cycles,
      opt);
  }

  if(l_alias)
    ast_free_unattached(l_type);

  if(r_alias)
    ast_free_unattached(r_type);

  return refuted;
}

static uint64_t pair_hash(ast_t* l, ast_t* r)
{
  return (type_assume_hash(l, NULL, NULL) * 31) +
    type_assume_hash(r, NULL, NULL);
}

static const unrefuted_t* find_unrefuted(const unrefuted_vec_t* v, ast_t* l,
  ast_t* r, uint64_t hash, refute_cap_t cap_mode)
{
  for(size_t i = 0; i < v->count; i++)
  {
    const unrefuted_t* u = &v->items[i];

    if((u->hash == hash) && (u->cap_mode == cap_mode) &&
      type_assume_same(l, u->l, true) && type_assume_same(r, u->r, true))
      return u;
  }

  return NULL;
}

static void unrefuted_push(unrefuted_vec_t* v, ast_t* l, ast_t* r,
  uint64_t hash, refute_cap_t cap_mode, bool indet)
{
  if(v->count == v->alloc)
  {
    size_t alloc = (v->alloc == 0) ? 8 : (v->alloc * 2);
    v->items = (unrefuted_t*)ponyint_pool_realloc_size(
      v->alloc * sizeof(unrefuted_t), alloc * sizeof(unrefuted_t), v->items);
    v->alloc = alloc;
  }

  unrefuted_t* u = &v->items[v->count++];
  u->l = ast_dup(l);
  u->r = ast_dup(r);
  u->hash = hash;
  u->cap_mode = cap_mode;
  u->indet = indet;
}

// Constructive refutation (see "Pony evaluates `iftype` clauses using
// four-valued evaluation and constructive refutation" in
// design/PONY_LANGUAGE_DESIGN.md). Returns true only when no instantiation
// can satisfy `l <: r` under `cap_mode`.
static bool guard_refute(ast_t* l, ast_t* r, refute_cap_t cap_mode,
  bool* indet, const refute_cycle_t* cycles, pass_opt_t* opt)
{
  if((l == NULL) || (r == NULL))
    return false;

  subtype_count_limited(l);
  subtype_count_limited(r);

  if(subtype_work_spent())
  {
    *indet = true;
    return false;
  }

  if(refute_cycle_has(cycles, l, r, cap_mode))
    return false;

  unrefuted_vec_t* unrefuted = cycles->unrefuted;
  uint64_t hash = pair_hash(l, r);
  const unrefuted_t* known = find_unrefuted(unrefuted, l, r, hash, cap_mode);

  if(known != NULL)
  {
    if(known->indet)
      *indet = true;

    return false;
  }

  size_t depth = cycles->depth + DEPTH_REFUTE;

  if(depth > GUARD_DEPTH_LIMIT)
  {
    *indet = true;
    return false;
  }

  size_t mark = unrefuted->count;
  bool pair_indet = false;
  refute_cycle_t next_cycle = { l, r, cap_mode, depth, unrefuted, cycles };
  bool refuted = refute_pair(l, r, cap_mode, &pair_indet, &next_cycle, opt);

  if(pair_indet)
    *indet = true;

  // A pair inside this one may have stayed unrefuted only because this one was
  // in progress. That holds while this one isn't refuted either.
  if(refuted)
    unrefuted_rollback(unrefuted, mark);
  else
    unrefuted_push(unrefuted, l, r, hash, cap_mode, pair_indet);

  return refuted;
}

static iftype_eval_t guard_eval_flat_types(ast_t* l, ast_t* r,
  pass_opt_t* opt);

// Whether `type` has no trait, interface, type parameter or lambda type in it,
// so that a type equivalent to it is the same type written another way. Gives
// false for some types that have none, such as a recursive type alias, and when
// the work of subtype_limit_work ran out.
static bool has_no_equivalent(ast_t* type, const alias_visit_t* visit)
{
  if(subtype_work_spent())
    return false;

  ast_t* parts;

  switch(ast_id(type))
  {
    case TK_NOMINAL:
      if(!is_concrete_nominal_def((ast_t*)ast_data(type)))
        return false;

      parts = ast_childidx(type, 2);
      break;

    case TK_UNIONTYPE:
    case TK_TUPLETYPE:
      parts = type;
      break;

    case TK_TYPEALIASREF:
    {
      ast_t* def = (ast_t*)ast_data(type);
      ast_t* unfolded = alias_visit_has(visit, def) ? NULL :
        typealias_unfold(type);

      if(unfolded == NULL)
        return false;

      alias_visit_t next = { def, visit };
      bool ok = has_no_equivalent(unfolded, &next);
      ast_free_unattached(unfolded);
      return ok;
    }

    default:
      return false;
  }

  for(ast_t* part = ast_child(parts); part != NULL; part = ast_sibling(part))
  {
    if(!has_no_equivalent(part, visit))
      return false;
  }

  return true;
}

// Whether each type that satisfies the bound `upper` fails against `r`, where
// `upper` is one type that has_no_equivalent accepts, or a union of them, with
// or without aliases. Sets `indet` when a stop decides the result.
static bool exact_bound_fails(ast_t* upper, ast_t* r, bool* indet,
  pass_opt_t* opt)
{
  if(subtype_work_spent())
  {
    *indet = true;
    return false;
  }

  if(ast_id(upper) == TK_UNIONTYPE)
  {
    bool any_stopped = false;

    for(ast_t* member = ast_child(upper); member != NULL;
      member = ast_sibling(member))
    {
      bool stopped = false;

      if(exact_bound_fails(member, r, &stopped, opt))
        continue;

      // This member doesn't fail, so it doesn't matter where another stops.
      if(!stopped)
        return false;

      any_stopped = true;
    }

    if(any_stopped)
      *indet = true;

    return !any_stopped;
  }

  if(ast_id(upper) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(upper);
    bool fails = (unfolded != NULL) &&
      exact_bound_fails(unfolded, r, indet, opt);
    ast_free_unattached(unfolded);
    return fails;
  }

  if((ast_id(upper) != TK_NOMINAL) || !has_no_equivalent(upper, NULL))
    return false;

  bool stopped = false;
  bool ok = is_subtype_ignore_cap_noting_guard(upper, r, &stopped, opt);

  if(stopped)
    *indet = true;

  return !ok && !stopped;
}

// exact_bound_fails, for the bound of the type parameter `l`.
static bool exact_typeparam_fails(ast_t* l, ast_t* r, bool* indet,
  pass_opt_t* opt)
{
  if((ast_id(l) != TK_TYPEPARAMREF) || !is_type_closed(r, opt))
    return false;

  bool owned = false;
  ast_t* upper = extract_constraint_upper(l, &owned, opt);
  bool fails = (upper != NULL) && exact_bound_fails(upper, r, indet, opt);

  if(owned)
    ast_free_unattached(upper);

  return fails;
}

// Evaluate `l <: r`. The two types have no narrowings of the guard's own
// method.
static iftype_eval_t guard_eval_types(ast_t* l, ast_t* r, pass_opt_t* opt)
{
  ast_t* flat_l = guard_flat_copy(l);
  ast_t* flat_r = guard_flat_copy(r);
  iftype_eval_t res = guard_eval_flat_types(flat_l, flat_r, opt);
  ast_free_unattached(flat_l);
  ast_free_unattached(flat_r);
  return res;
}

static iftype_eval_t guard_eval_inhabited(ast_t* l, ast_t* r, pass_opt_t* opt);

static guard_rel_t clause_holds_if_joined(ast_t* l, ast_t* r,
  pass_opt_t* opt);

// guard_eval_types, for types that guard_flat_copy made.
static iftype_eval_t guard_eval_flat_types(ast_t* l, ast_t* r,
  pass_opt_t* opt)
{
  // A type parameter in `l` can have a constraint that no type satisfies.
  // Constructive refutation treats that as uninhabited, which decides nothing
  // about `r`.
  if(guard_type_has_unsatisfiable_isect(l, NULL, opt))
    return IFTYPE_INDETERMINATE;

  return guard_eval_inhabited(l, r, opt);
}

// guard_eval_flat_types, for an `l` that has no unsatisfiable intersection.
static iftype_eval_t guard_eval_inhabited(ast_t* l, ast_t* r, pass_opt_t* opt)
{
  size_t unshown = subtype_unshown_count();
  bool closed = is_type_closed(l, opt) && is_type_closed(r, opt);
  bool prov_indet = false;

  if(guard_provable(l, r, &prov_indet, opt))
    return IFTYPE_TRUE;

  if(closed)
    return prov_indet ? IFTYPE_INDETERMINATE : IFTYPE_FALSE;

  bool ref_indet = false;
  unrefuted_vec_t unrefuted;
  unrefuted_init(&unrefuted);
  refute_cycle_t outside = refute_from_outside(&unrefuted);
  bool refuted = guard_refute(l, r, REFUTE_CAP_CONSTRAINT, &ref_indet, &outside,
    opt);
  unrefuted_free(&unrefuted);

  if(refuted || exact_typeparam_fails(l, r, &ref_indet, opt))
    return IFTYPE_FALSE;

  guard_rel_t joined = clause_holds_if_joined(l, r, opt);

  if(joined == GUARD_REL_YES)
    return IFTYPE_TRUE;

  if(joined == GUARD_REL_INDETERMINATE)
    prov_indet = true;

  if(!prov_indet && !ref_indet)
    return IFTYPE_UNDECIDED;

  if(!subtype_can_recheck(unshown))
    return IFTYPE_INDETERMINATE;

  // Once the type arguments are known, a later evaluation decides the clause.
  // So it can stay undecided if all that is missing is a proof.
  subtype_set_unshown_is_no(true);
  iftype_eval_t again = guard_eval_inhabited(l, r, opt);
  subtype_set_unshown_is_no(false);

  if(again == IFTYPE_INDETERMINATE)
    return again;

  subtype_set_rechecks(subtype_rechecks() + 1);
  return IFTYPE_UNDECIDED;
}

// The clauses that one written clause `L <: R` splits into. All of them must
// hold for the written clause to hold.
typedef struct guard_parts_t
{
  ast_vec_t subs;
  ast_vec_t sups;

  // Splitting stopped early, so the parts say less than the written clause.
  bool cut_off;
} guard_parts_t;

// The most parts that one guard splits into.
#define GUARD_PARTS_LIMIT 256

// Split `l <: r` into clauses that must all hold: a union on the left gives a
// clause for each member, an intersection on the right likewise, two tuples
// with the same number of elements give a clause for each element, and a
// tuple against an interface that every type provides gives a clause for
// each element. So `(M, N) <: (U8, U16)` is `M <: U8 and N <: U16`. A union on
// the right isn't split: one member is enough there. A clause under a
// viewpoint, and a type parameter that stands for a tuple, aren't split either:
// such a clause is evaluated whole. An alias is split like the type that it
// names, with a `!` or a `^` on it put onto each member. Takes ownership of `l`
// and `r`.
static void guard_split_clause(ast_t* l, ast_t* r, guard_parts_t* parts,
  pass_opt_t* opt)
{
  subtype_count_limited(l);
  subtype_count_limited(r);

  if((parts->subs.count >= GUARD_PARTS_LIMIT) || subtype_work_spent())
  {
    parts->cut_off = true;
  } else {
    for(int side = 0; side < 2; side++)
    {
      ast_t* alias = (side == 0) ? l : r;

      // A recursive alias names itself only inside a named type's type
      // arguments, which aren't split, so this ends.
      if(ast_id(alias) != TK_TYPEALIASREF)
        continue;

      ast_t* unfolded = typealias_unfold(alias);

      if(unfolded == NULL)
        continue;

      ast_free_unattached(alias);
      guard_split_clause((side == 0) ? unfolded : l,
        (side == 0) ? r : unfolded, parts, opt);
      return;
    }

    bool each_l = false;
    bool each_r = false;
    bool pairwise = false;

    if(ast_id(l) == TK_UNIONTYPE)
    {
      each_l = true;
    } else if(ast_id(r) == TK_ISECTTYPE) {
      each_r = true;
    } else if(ast_id(l) == TK_TUPLETYPE) {
      if((ast_id(r) == TK_TUPLETYPE) &&
        (ast_childcount(l) == ast_childcount(r)))
        pairwise = true;
      else if((ast_id(r) == TK_NOMINAL) && is_top_type(r, true, opt))
        each_l = true;
    }

    if(pairwise)
    {
      ast_t* rc = ast_child(r);

      for(ast_t* lc = ast_child(l); (lc != NULL) && !subtype_work_spent();
        lc = ast_sibling(lc))
      {
        guard_split_clause(ast_dup(lc), ast_dup(rc), parts, opt);
        rc = ast_sibling(rc);
      }
    } else if(each_l) {
      for(ast_t* lc = ast_child(l); (lc != NULL) && !subtype_work_spent();
        lc = ast_sibling(lc))
        guard_split_clause(ast_dup(lc), ast_dup(r), parts, opt);
    } else if(each_r) {
      for(ast_t* rc = ast_child(r); (rc != NULL) && !subtype_work_spent();
        rc = ast_sibling(rc))
        guard_split_clause(ast_dup(l), ast_dup(rc), parts, opt);
    }

    if(pairwise || each_l || each_r)
    {
      ast_free_unattached(l);
      ast_free_unattached(r);
      return;
    }
  }

  ast_vec_push(&parts->subs, l);
  ast_vec_push(&parts->sups, r);
}

static void guard_parts_init(guard_parts_t* parts)
{
  ast_vec_init(&parts->subs);
  ast_vec_init(&parts->sups);
  parts->cut_off = false;
}

static void guard_parts_free(guard_parts_t* parts)
{
  for(size_t i = 0; i < parts->subs.count; i++)
  {
    ast_free_unattached(parts->subs.items[i]);
    ast_free_unattached(parts->sups.items[i]);
  }

  ast_vec_free(&parts->subs);
  ast_vec_free(&parts->sups);
}

// Add the parts of the written clause `clause` to `parts`.
static void guard_clause_parts_rebound(ast_t* clause, ast_t* narrowing_owner,
  ast_t* src_tps, ast_t* dst_tps, guard_parts_t* parts, pass_opt_t* opt)
{
  pony_assert(ast_id(clause) == TK_IFTYPEGUARD);
  AST_GET_CHILDREN(clause, sub, super);

  ast_t* l = ast_dup(sub);
  ast_t* r = ast_dup(super);

  if(narrowing_owner != NULL)
  {
    guard_strip_method_narrowings(l, narrowing_owner);
    guard_strip_method_narrowings(r, narrowing_owner);
  }

  if((src_tps != NULL) && (dst_tps != NULL))
  {
    guard_rebind_method_typeparams(l, src_tps, dst_tps);
    guard_rebind_method_typeparams(r, src_tps, dst_tps);
  }

  guard_split_clause(l, r, parts, opt);
}

static void guard_clause_parts(ast_t* clause, ast_t* narrowing_owner,
  guard_parts_t* parts, pass_opt_t* opt)
{
  guard_clause_parts_rebound(clause, narrowing_owner, NULL, NULL, parts, opt);
}

static guard_rel_t guard_parts_unsatisfiable(ast_t** subs, ast_t** sups,
  size_t count, pass_opt_t* opt);

// For a check without an answer when all that could be missing is a proof (see
// subtype_set_unshown_is_no). `res` is the result of the check, and `unshown`
// is subtype_unshown_count from before it. If recheck_begin returns true, the
// caller runs the check again and gives the result to recheck_end. The final
// result is indeterminate if a check stopped again, and a no otherwise. A yes
// also becomes a no, because it can rest on a no without a proof. Use these
// only where a no means that ponyc can't show a yes.
static bool recheck_begin(guard_rel_t res, size_t unshown)
{
  if((res != GUARD_REL_INDETERMINATE) || subtype_work_spent() ||
    !subtype_can_recheck(unshown))
    return false;

  subtype_set_unshown_is_no(true);
  return true;
}

static guard_rel_t recheck_end(guard_rel_t second)
{
  subtype_set_unshown_is_no(false);

  if(second == GUARD_REL_INDETERMINATE)
    return second;

  subtype_set_rechecks(subtype_rechecks() + 1);
  return GUARD_REL_NO;
}

// Whether ponyc can show that the clauses can't all hold.
static guard_rel_t guard_parts_shown_unsatisfiable(guard_parts_t* parts,
  pass_opt_t* opt)
{
  size_t unshown = subtype_unshown_count();
  guard_rel_t res = guard_parts_unsatisfiable(parts->subs.items,
    parts->sups.items, parts->subs.count, opt);

  if(recheck_begin(res, unshown))
    res = recheck_end(guard_parts_unsatisfiable(parts->subs.items,
      parts->sups.items, parts->subs.count, opt));

  return res;
}

// Evaluate the parts, which must all hold. They are those of one written
// clause, or of all the clauses of an `and` guard. Parts that can each hold
// are also checked together: `A <: U8` and `A <: String` can't both hold.
static iftype_eval_t guard_eval_parts(guard_parts_t* parts, pass_opt_t* opt)
{
  bool any_indet = parts->cut_off;
  bool any_undec = false;
  guard_parts_t open;
  guard_parts_init(&open);
  iftype_eval_t res = IFTYPE_TRUE;

  for(size_t i = 0; (i < parts->subs.count) && (res != IFTYPE_FALSE) &&
    !subtype_work_spent(); i++)
  {
    iftype_eval_t e = guard_eval_types(parts->subs.items[i],
      parts->sups.items[i], opt);

    if(e == IFTYPE_FALSE)
      res = IFTYPE_FALSE;
    else if(e == IFTYPE_INDETERMINATE)
      any_indet = true;
    else if(e == IFTYPE_UNDECIDED)
      any_undec = true;

    if(e != IFTYPE_TRUE)
    {
      ast_vec_push(&open.subs, parts->subs.items[i]);
      ast_vec_push(&open.sups, parts->sups.items[i]);
    }
  }

  if(subtype_work_spent())
    any_indet = true;

  if((res != IFTYPE_FALSE) && (open.subs.count > 1))
  {
    guard_rel_t unsat = guard_parts_shown_unsatisfiable(&open, opt);

    if(unsat == GUARD_REL_YES)
      res = IFTYPE_FALSE;
    else if(unsat == GUARD_REL_INDETERMINATE)
      any_indet = true;
  }

  // guard_parts_free would free the types too, and those belong to `parts`.
  ast_vec_free(&open.subs);
  ast_vec_free(&open.sups);

  if(res == IFTYPE_FALSE)
    return res;

  if(any_indet)
    return IFTYPE_INDETERMINATE;

  return any_undec ? IFTYPE_UNDECIDED : IFTYPE_TRUE;
}

static iftype_eval_t guard_eval_single(ast_t* clause, ast_t* narrowing_owner,
  pass_opt_t* opt)
{
  guard_parts_t parts;
  guard_parts_init(&parts);
  guard_clause_parts(clause, narrowing_owner, &parts, opt);
  iftype_eval_t res = guard_eval_parts(&parts, opt);
  guard_parts_free(&parts);
  return res;
}

// Record what the evaluation of a whole `and` guard adds to the results of its
// clauses: clauses that can each hold may not be able to hold together.
static void note_joint_eval(iftype_eval_t together, bool* any_false,
  bool* any_indet)
{
  if(together == IFTYPE_FALSE)
    *any_false = true;
  else if(together == IFTYPE_INDETERMINATE)
    *any_indet = true;
}

static iftype_eval_t combine_compound_eval(token_id gid, bool any_true,
  bool any_false, bool any_indet, bool any_undec)
{
  if(gid == TK_IFTYPEGUARD_AND)
  {
    if(any_false)
      return IFTYPE_FALSE;

    if(any_indet)
      return IFTYPE_INDETERMINATE;

    return any_undec ? IFTYPE_UNDECIDED : IFTYPE_TRUE;
  }

  pony_assert(gid == TK_IFTYPEGUARD_OR);

  if(any_true)
    return IFTYPE_TRUE;

  if(any_indet)
    return IFTYPE_INDETERMINATE;

  return any_undec ? IFTYPE_UNDECIDED : IFTYPE_FALSE;
}

static iftype_eval_t guard_eval_inner(ast_t* guard, ast_t* narrowing_owner,
  pass_opt_t* opt)
{
  if((guard == NULL) || (ast_id(guard) == TK_NONE))
    return IFTYPE_TRUE;

  token_id gid = ast_id(guard);

  if(gid == TK_IFTYPEGUARD)
    return guard_eval_single(guard, narrowing_owner, opt);

  if(gid == TK_IFTYPEGUARD_AND)
  {
    guard_parts_t parts;
    guard_parts_init(&parts);

    for(ast_t* c = ast_child(guard); c != NULL; c = ast_sibling(c))
      guard_clause_parts(c, narrowing_owner, &parts, opt);

    iftype_eval_t res = guard_eval_parts(&parts, opt);
    guard_parts_free(&parts);
    return res;
  }

  if(gid == TK_IFTYPEGUARD_OR)
  {
    bool any_true = false;
    bool any_false = false;
    bool any_indet = false;
    bool any_undec = false;

    for(ast_t* c = ast_child(guard); c != NULL; c = ast_sibling(c))
    {
      iftype_eval_t e = guard_eval_inner(c, narrowing_owner, opt);

      if(e == IFTYPE_TRUE)
        any_true = true;
      else if(e == IFTYPE_FALSE)
        any_false = true;
      else if(e == IFTYPE_INDETERMINATE)
        any_indet = true;
      else if(e == IFTYPE_UNDECIDED)
        any_undec = true;
    }

    return combine_compound_eval(gid, any_true, any_false, any_indet,
      any_undec);
  }

  pony_assert(0);
  return IFTYPE_UNDECIDED;
}

iftype_eval_t guard_eval(ast_t* guard, ast_t* narrowing_owner,
  pass_opt_t* opt)
{
  pony_assert((narrowing_owner == NULL) ||
    (ast_id(narrowing_owner) == TK_FUN) ||
    (ast_id(narrowing_owner) == TK_BE) ||
    (ast_id(narrowing_owner) == TK_NEW));
  subtype_non_monotone_state_t saved_nm = subtype_non_monotone_begin();

  iftype_eval_t res = guard_eval_inner(guard, narrowing_owner, opt);

  subtype_non_monotone_end(saved_nm);
  return res;
}

iftype_eval_t guard_eval_iftype(ast_t* iftype, pass_opt_t* opt)
{
  pony_assert(ast_id(iftype) == TK_IFTYPE);
  AST_GET_CHILDREN(iftype, sub, super);

  ast_t* clause = ast_from(iftype, TK_IFTYPEGUARD);
  ast_append(clause, typeparam_write_parents(sub, iftype));
  ast_append(clause, typeparam_write_parents(super, iftype));
  iftype_eval_t res = guard_eval(clause, NULL, opt);
  ast_free_unattached(clause);
  return res;
}

iftype_eval_t guard_combine_iftype_eval(iftype_eval_t pre, iftype_eval_t post)
{
  if((pre == IFTYPE_TRUE) || (pre == IFTYPE_FALSE))
    return pre;

  // Substituting an open caller type parameter strips enclosing iftype
  // narrowings, so IFTYPE_UNDECIDED must not downgrade IFTYPE_INDETERMINATE.
  if((post == IFTYPE_UNDECIDED) && (pre == IFTYPE_INDETERMINATE))
    return IFTYPE_INDETERMINATE;

  return post;
}

iftype_eval_t guard_eval_iftype_reified(ast_t* iftype,
  deferred_reification_t* reify, pass_opt_t* opt)
{
  iftype_eval_t eval = guard_eval_iftype(iftype, opt);

  if((eval == IFTYPE_TRUE) || (eval == IFTYPE_FALSE) || (reify == NULL))
    return eval;

  AST_GET_CHILDREN(iftype, sub, super);
  ast_t* p_sub = typeparam_write_parents(sub, iftype);
  ast_t* p_super = typeparam_write_parents(super, iftype);
  ast_t* r_sub = deferred_reify_keep_isects(reify, p_sub, opt);
  ast_t* r_super = deferred_reify_keep_isects(reify, p_super, opt);
  ast_free_unattached(p_sub);
  ast_free_unattached(p_super);

  ast_t* clause = ast_from(iftype, TK_IFTYPEGUARD);
  ast_append(clause, r_sub);
  ast_append(clause, r_super);
  iftype_eval_t r_eval = guard_eval(clause, NULL, opt);
  ast_free_unattached(clause);

  return guard_combine_iftype_eval(eval, r_eval);
}

static ast_t* find_last_surviving_narrowing(ast_t* surviving_guard,
  ast_t* root)
{
  if((surviving_guard == NULL) || (ast_id(surviving_guard) == TK_NONE))
    return NULL;

  ast_t* found = NULL;

  if(ast_id(surviving_guard) == TK_IFTYPEGUARD)
  {
    ast_t* store = typeparam_narrowing_store(surviving_guard);

    if(store != NULL)
    {
      for(ast_t* tp = ast_child(store); tp != NULL; tp = ast_sibling(tp))
      {
        if(typeparam_root(tp) == root)
          found = tp;
      }
    }

    return found;
  }

  for(ast_t* c = ast_child(surviving_guard); c != NULL; c = ast_sibling(c))
  {
    ast_t* sub = find_last_surviving_narrowing(c, root);

    if(sub != NULL)
      found = sub;
  }

  return found;
}

void guard_replace_typeparam(ast_t* node, ast_t* old_tp, ast_t* new_tp)
{
  if(node == NULL)
    return;

  if((ast_id(node) == TK_TYPEPARAMREF) && (ast_data(node) == old_tp))
  {
    ast_setdata(node, new_tp);
    typeparam_set_cap(node);
  }
  else if(((ast_id(node) == TK_REFERENCE) ||
    ((ast_id(node) == TK_TYPEPARAM) && (node != old_tp))) &&
    (ast_data(node) == old_tp))
  {
    ast_setdata(node, new_tp);
  }

  ast_t* type = ast_type(node);

  if((type != NULL) && (type != node))
    guard_replace_typeparam(type, old_tp, new_tp);

  for(ast_t* child = ast_child(node); child != NULL; child = ast_sibling(child))
    guard_replace_typeparam(child, old_tp, new_tp);
}

void guard_drop_narrowed_refs(ast_t* ast, ast_t* guard)
{
  if((guard == NULL) || (ast_id(guard) == TK_NONE))
    return;

  if(ast_id(guard) != TK_IFTYPEGUARD)
  {
    for(ast_t* c = ast_child(guard); c != NULL; c = ast_sibling(c))
      guard_drop_narrowed_refs(ast, c);

    return;
  }

  ast_t* store = typeparam_narrowing_store(guard);

  if((store == NULL) || (ast_id(store) != TK_TYPEPARAMS))
    return;

  for(ast_t* tp = ast_child(store); tp != NULL; tp = ast_sibling(tp))
    guard_replace_typeparam(ast, tp, typeparam_root(tp));
}

static void rewrite_removed_guard_store(ast_t* method, ast_t* removed_store,
  ast_t* surviving_guard, pass_opt_t* opt)
{
  if((removed_store == NULL) || (ast_id(removed_store) != TK_TYPEPARAMS))
    return;

  ast_t* method_tps = ast_childidx(method, 2);
  symtab_t* symtab = ast_get_symtab(method);

  for(ast_t* tp = ast_child(removed_store); tp != NULL; tp = ast_sibling(tp))
  {
    ast_t* root = typeparam_root(tp);
    ast_t* rep = find_last_surviving_narrowing(surviving_guard, root);
    bool keep_in_symtab = (rep != NULL);

    if(rep == NULL)
    {
      rep = root;
      keep_in_symtab = is_direct_child_of(rep, method_tps);
    }

    if(symtab != NULL)
    {
      if(keep_in_symtab)
      {
        // Collect matching keys first so symtab is not mutated mid-iteration.
        size_t total = 0;
        size_t i = HASHMAP_BEGIN;
        symbol_t* sym;

        while((sym = symtab_next(symtab, &i)) != NULL)
        {
          if(sym->def == tp)
            total++;
        }

        if(total > 0)
        {
          const char* stack_keys[16];
          const char** keys = (total <= 16) ? stack_keys :
            (const char**)ponyint_pool_alloc_size(total * sizeof(const char*));
          size_t key_count = 0;
          i = HASHMAP_BEGIN;

          while((sym = symtab_next(symtab, &i)) != NULL)
          {
            if(sym->def == tp)
              keys[key_count++] = sym->name;
          }

          for(size_t k = 0; k < key_count; k++)
            symtab_replace(symtab, keys[k], rep, opt->strtab);

          if(keys != stack_keys)
            ponyint_pool_free_size(total * sizeof(const char*), keys);
        }
      } else {
        symtab_remove_def(symtab, tp);
      }
    }

    if(ast_type(method) != NULL)
      guard_replace_typeparam(ast_type(method), tp, rep);

    static const size_t child_idxs[5] = { 2, 3, 4, 5, 7 };

    for(size_t ci = 0; ci < 5; ci++)
    {
      ast_t* c = ast_childidx(method, child_idxs[ci]);

      if(c != NULL)
        guard_replace_typeparam(c, tp, rep);
    }
  }
}

static void rewrite_all_guard_stores(ast_t* method, ast_t* guard,
  ast_t* surviving_guard, pass_opt_t* opt)
{
  if((guard == NULL) || (ast_id(guard) == TK_NONE))
    return;

  if(ast_id(guard) == TK_IFTYPEGUARD)
  {
    rewrite_removed_guard_store(method, typeparam_narrowing_store(guard),
      surviving_guard, opt);
    return;
  }

  for(ast_t* c = ast_child(guard); c != NULL; c = ast_sibling(c))
    rewrite_all_guard_stores(method, c, surviving_guard, opt);
}

void guard_clear_on_method(ast_t* method, pass_opt_t* opt)
{
  ast_t* old_guard = ast_childidx(method, 5);

  if((old_guard == NULL) || (ast_id(old_guard) == TK_NONE))
    return;

  ast_t* none = ast_from(old_guard, TK_NONE);
  ast_swap(old_guard, none);
  rewrite_all_guard_stores(method, old_guard, NULL, opt);
  ast_free_unattached(old_guard);
}

iftype_eval_t guard_simplify_on_method(ast_t* method, pass_opt_t* opt)
{
  ast_t* guard = ast_childidx(method, 5);

  if((guard == NULL) || (ast_id(guard) == TK_NONE))
    return IFTYPE_TRUE;

  token_id gid = ast_id(guard);

  if(gid == TK_IFTYPEGUARD)
  {
    iftype_eval_t overall = guard_eval(guard, method, opt);

    if(overall == IFTYPE_TRUE)
      guard_clear_on_method(method, opt);

    return overall;
  }

  pony_assert((gid == TK_IFTYPEGUARD_AND) || (gid == TK_IFTYPEGUARD_OR));

  // Evaluate every clause once before detaching any, so method-owned narrowing
  // stores remain reachable via parent links during evaluation.
  size_t n = ast_childcount(guard);
  iftype_eval_t stack_evals[32];
  iftype_eval_t* evals = (n <= 32) ? stack_evals :
    (iftype_eval_t*)ponyint_pool_alloc_size(n * sizeof(iftype_eval_t));
  ast_t* stack_clauses[32];
  ast_t** clauses = (n <= 32) ? stack_clauses :
    (ast_t**)ponyint_pool_alloc_size(n * sizeof(ast_t*));

  subtype_non_monotone_state_t saved_nm = subtype_non_monotone_begin();

  bool any_true = false;
  bool any_false = false;
  bool any_indet = false;
  bool any_undec = false;
  size_t idx = 0;

  for(ast_t* c = ast_child(guard); c != NULL; c = ast_sibling(c), idx++)
  {
    clauses[idx] = c;
    iftype_eval_t e = guard_eval_inner(c, method, opt);
    evals[idx] = e;

    if(e == IFTYPE_TRUE)
      any_true = true;
    else if(e == IFTYPE_FALSE)
      any_false = true;
    else if(e == IFTYPE_INDETERMINATE)
      any_indet = true;
    else if(e == IFTYPE_UNDECIDED)
      any_undec = true;
  }

  if((gid == TK_IFTYPEGUARD_AND) && !any_false)
    note_joint_eval(guard_eval_inner(guard, method, opt), &any_false,
      &any_indet);

  subtype_non_monotone_end(saved_nm);

  iftype_eval_t overall = combine_compound_eval(gid, any_true, any_false,
    any_indet, any_undec);

  if(overall == IFTYPE_TRUE)
  {
    guard_clear_on_method(method, opt);
  }
  else if(overall == IFTYPE_UNDECIDED)
  {
    if(gid == TK_IFTYPEGUARD_AND)
    {
      for(size_t i = 0; i < n; i++)
      {
        if(evals[i] == IFTYPE_TRUE)
        {
          ast_t* ph = ast_from(clauses[i], TK_NONE);
          ast_swap(clauses[i], ph);
          ast_remove(ph);
        }
      }

      for(size_t i = 0; i < n; i++)
      {
        if(evals[i] == IFTYPE_TRUE)
        {
          rewrite_all_guard_stores(method, clauses[i], guard, opt);
          ast_free_unattached(clauses[i]);
        }
      }
    } else {
      ast_t* first_clause = clauses[0];
      ast_t* moved_store = NULL;
      bool dropped_any = false;

      for(size_t i = 0; i < n; i++)
      {
        if(evals[i] == IFTYPE_FALSE)
        {
          dropped_any = true;

          if(clauses[i] == first_clause)
          {
            ast_t* store0 = typeparam_narrowing_store(clauses[i]);

            if(store0 != NULL)
            {
              ast_swap(store0, ast_from(store0, TK_NONE));
              moved_store = store0;
            }
          }

          ast_remove(clauses[i]);
        }
      }

      if(moved_store != NULL)
      {
        ast_t* new_first = ast_child(guard);
        pony_assert(new_first != NULL);
        ast_t* existing_store = ast_childidx(new_first, 2);

        if(existing_store != NULL)
        {
          ast_replace(&existing_store, moved_store);
        } else {
          ast_append(new_first, moved_store);
        }
      }

      // Rebuild the narrowed typeparam's constraint from only the surviving
      // OR branches so dropped branches do not widen it.
      if(dropped_any)
      {
        ast_t* first = ast_child(guard);
        ast_t* store0 = typeparam_narrowing_store(first);

        if(store0 != NULL)
        {
          ast_t* union_super = NULL;
          bool modified = false;

          for(ast_t* c = ast_child(guard); c != NULL; c = ast_sibling(c))
          {
            ast_t* sup = typeparam_subject_right(ast_childidx(c, 1),
              ast_child(c), &modified);

            if(union_super == NULL)
            {
              union_super = sup;
            } else {
              ast_t* u = ast_from(union_super, TK_UNIONTYPE);
              ast_append(u, union_super);
              ast_append(u, sup);
              union_super = u;
            }
          }

          if(union_super != NULL)
          {
            for(ast_t* narrowed = ast_child(store0); narrowed != NULL;
              narrowed = ast_sibling(narrowed))
            {
              if(typeparam_is_dependent_narrowing(narrowed))
                continue;

              ast_t* new_constraint = ast_dup(union_super);
              ast_t* parent_tp = typeparam_parent(narrowed);

              if(parent_tp != NULL)
              {
                ast_t* parent_c = ast_childidx(parent_tp, 1);

                if(!is_own_constraint(parent_c, parent_tp) || modified)
                {
                  new_constraint = typeparam_narrowed_constraint(
                    ast_dup(parent_c), new_constraint, modified);
                }
              }

              ast_setflag_tree(new_constraint, AST_FLAG_SYNTHESIZED);
              ast_t* old_constraint = ast_childidx(narrowed, 1);
              ast_replace(&old_constraint, new_constraint);
              ast_t* narrowing = typeparam_modified_narrowing(narrowed);

              if(narrowing != NULL)
                typeparam_finish_narrowing(narrowed, narrowing, true, opt);

              if(ast_type(method) != NULL)
                guard_replace_typeparam(ast_type(method), narrowed, narrowed);

              static const size_t child_idxs[5] = { 2, 3, 4, 5, 7 };

              for(size_t ci = 0; ci < 5; ci++)
              {
                ast_t* mc = ast_childidx(method, child_idxs[ci]);

                if(mc != NULL)
                  guard_replace_typeparam(mc, narrowed, narrowed);
              }
            }

            ast_free_unattached(union_super);
          }
        }
      }
    }

    if(ast_childcount(guard) == 1)
    {
      ast_t* only = ast_pop(guard);
      ast_replace(&guard, only);
    }
  }

  if(evals != stack_evals)
    ponyint_pool_free_size(n * sizeof(iftype_eval_t), evals);

  if(clauses != stack_clauses)
    ponyint_pool_free_size(n * sizeof(ast_t*), clauses);

  return overall;
}

static ast_t* make_clean_clause_copy(ast_t* clause, ast_t* narrowing_owner,
  ast_t* src_tps, ast_t* dst_tps)
{
  pony_assert(ast_id(clause) == TK_IFTYPEGUARD);
  AST_GET_CHILDREN(clause, sub, super);

  ast_t* copy = ast_from(clause, TK_IFTYPEGUARD);
  ast_t* c_sub = ast_dup(sub);
  ast_t* c_super = ast_dup(super);

  if(narrowing_owner != NULL)
  {
    guard_strip_method_narrowings(c_sub, narrowing_owner);
    guard_strip_method_narrowings(c_super, narrowing_owner);
  }

  if((src_tps != NULL) && (dst_tps != NULL))
  {
    guard_rebind_method_typeparams(c_sub, src_tps, dst_tps);
    guard_rebind_method_typeparams(c_super, src_tps, dst_tps);
  }

  ast_append(copy, c_sub);
  ast_append(copy, c_super);
  return copy;
}

// Evaluates the guard `test`, which names the type parameters of the subtype's
// method. With `can_reeval`, evaluates it again with those of the supertype's
// method if that can give more, and gives only that result. Changes `test`.
static iftype_eval_t eval_for_copy(ast_t* test, ast_t* sub_method_tps,
  ast_t* super_method_tps, bool can_reeval, pass_opt_t* opt)
{
  size_t rechecks = subtype_rechecks();
  iftype_eval_t e = guard_eval(test, NULL, opt);

  if(can_reeval && ((e == IFTYPE_UNDECIDED) || (e == IFTYPE_INDETERMINATE)))
  {
    subtype_set_rechecks(rechecks);
    guard_rebind_method_typeparams(test, sub_method_tps, super_method_tps);
    e = guard_eval(test, NULL, opt);
  }

  // A result that is decided doesn't depend on a missing proof.
  if(e != IFTYPE_UNDECIDED)
    subtype_set_rechecks(rechecks);

  return e;
}

static iftype_eval_t eval_clause_for_copy(ast_t* clause,
  ast_t* narrowing_owner, ast_t* sub_method_tps, ast_t* super_method_tps,
  bool can_reeval, pass_opt_t* opt)
{
  ast_t* test = make_clean_clause_copy(clause, narrowing_owner, sub_method_tps,
    sub_method_tps);
  iftype_eval_t e = eval_for_copy(test, sub_method_tps, super_method_tps,
    can_reeval, opt);
  ast_free_unattached(test);
  return e;
}

ast_t* guard_simplify_copy(ast_t* guard, ast_t* narrowing_owner,
  ast_t* sub_method_tps, ast_t* super_method_tps, iftype_eval_t* out_eval,
  pass_opt_t* opt)
{
  pony_assert((narrowing_owner == NULL) ||
    (ast_id(narrowing_owner) == TK_FUN) ||
    (ast_id(narrowing_owner) == TK_BE) ||
    (ast_id(narrowing_owner) == TK_NEW));

  if((guard == NULL) || (ast_id(guard) == TK_NONE))
  {
    *out_eval = IFTYPE_TRUE;
    return NULL;
  }

  bool can_reeval = (sub_method_tps != NULL) && (super_method_tps != NULL) &&
    (ast_childcount(sub_method_tps) == ast_childcount(super_method_tps));
  ast_t* final_dst_tps = can_reeval ? super_method_tps : sub_method_tps;

  if(ast_id(guard) == TK_IFTYPEGUARD)
  {
    iftype_eval_t e = eval_clause_for_copy(guard, narrowing_owner,
      sub_method_tps, super_method_tps, can_reeval, opt);
    *out_eval = e;

    if((e == IFTYPE_UNDECIDED) || (e == IFTYPE_TRUE))
      return make_clean_clause_copy(guard, narrowing_owner, sub_method_tps,
        final_dst_tps);

    return NULL;
  }

  token_id gid = ast_id(guard);

  if((gid == TK_IFTYPEGUARD_AND) || (gid == TK_IFTYPEGUARD_OR))
  {
    bool any_true = false;
    bool any_false = false;
    bool any_indet = false;
    bool any_undec = false;
    ast_t* kept = ast_from(guard, gid);
    ast_t* true_copy = (gid == TK_IFTYPEGUARD_AND) ?
      ast_from(guard, TK_IFTYPEGUARD_AND) : NULL;

    for(ast_t* c = ast_child(guard); c != NULL; c = ast_sibling(c))
    {
      iftype_eval_t e = eval_clause_for_copy(c, narrowing_owner,
        sub_method_tps, super_method_tps, can_reeval, opt);

      if(e == IFTYPE_TRUE)
      {
        if((gid == TK_IFTYPEGUARD_OR) && !any_true)
          true_copy = make_clean_clause_copy(c, narrowing_owner,
            sub_method_tps, final_dst_tps);

        any_true = true;
      }
      else if(e == IFTYPE_FALSE)
        any_false = true;
      else if(e == IFTYPE_INDETERMINATE)
        any_indet = true;
      else if(e == IFTYPE_UNDECIDED)
      {
        any_undec = true;
        ast_append(kept, make_clean_clause_copy(c, narrowing_owner,
          sub_method_tps, final_dst_tps));
      }

      if((gid == TK_IFTYPEGUARD_AND) && !any_false && !any_indet && !any_undec)
        ast_append(true_copy, make_clean_clause_copy(c, narrowing_owner,
          sub_method_tps, final_dst_tps));
    }

    if((gid == TK_IFTYPEGUARD_AND) && !any_false)
    {
      ast_t* whole = ast_from(guard, TK_IFTYPEGUARD_AND);

      for(ast_t* c = ast_child(guard); c != NULL; c = ast_sibling(c))
        ast_append(whole, make_clean_clause_copy(c, narrowing_owner,
          sub_method_tps, sub_method_tps));

      iftype_eval_t together = eval_for_copy(whole, sub_method_tps,
        super_method_tps, can_reeval, opt);
      ast_free_unattached(whole);
      note_joint_eval(together, &any_false, &any_indet);
    }

    iftype_eval_t overall = combine_compound_eval(gid, any_true, any_false,
      any_indet, any_undec);
    *out_eval = overall;

    if(overall == IFTYPE_UNDECIDED)
    {
      ast_free_unattached(true_copy);

      if(ast_childcount(kept) == 1)
      {
        ast_t* only = ast_pop(kept);
        ast_free_unattached(kept);
        return only;
      }

      return kept;
    }

    ast_free_unattached(kept);

    if(overall == IFTYPE_TRUE)
    {
      if((gid == TK_IFTYPEGUARD_AND) && (ast_childcount(true_copy) == 1))
      {
        ast_t* only = ast_pop(true_copy);
        ast_free_unattached(true_copy);
        return only;
      }

      return true_copy;
    }

    ast_free_unattached(true_copy);
    return NULL;
  }

  pony_assert(0);
  *out_eval = IFTYPE_INDETERMINATE;
  return NULL;
}

static bool is_subj_arrow_left_token(token_id id)
{
  switch(id)
  {
    case TK_THISTYPE:
    case TK_ISO:
    case TK_TRN:
    case TK_REF:
    case TK_VAL:
    case TK_BOX:
    case TK_TAG:
    case TK_CAP_READ:
    case TK_CAP_SEND:
    case TK_CAP_SHARE:
    case TK_CAP_ALIAS:
    case TK_CAP_ANY:
    case TK_CAP_SEND_STAR:
    case TK_CAP_ANY_STAR:
      return true;

    default:
      return false;
  }
}

// Whether two references to a type parameter have the same `!` or `^` and the
// same recorded changes of the capability. A `!` or a `^` doesn't count if it
// makes no difference for the capability of either reference: if `A` is a
// `ref`, `A!` and `A` are the same type. This doesn't compare the capabilities.
// They can be different for the same type parameter: in the `T[C ref]` of a
// `trait T[X: C #any]`, a reference to the `M` of a method `f[M: X]` still has
// `#any`.
static bool typeparamref_same_modifiers(ast_t* a, ast_t* b)
{
  bool same = (type_eph(a) == type_eph(b)) ||
    (!cap_tracks_eph(type_cap(a)) && !cap_tracks_eph(type_cap(b)));
  return same && cap_series_equal(a, b);
}

guard_rel_t guard_rel_and(guard_rel_t a, guard_rel_t b)
{
  if((a == GUARD_REL_NO) || (b == GUARD_REL_NO))
    return GUARD_REL_NO;

  if((a == GUARD_REL_INDETERMINATE) || (b == GUARD_REL_INDETERMINATE))
    return GUARD_REL_INDETERMINATE;

  return GUARD_REL_YES;
}

guard_rel_t guard_rel_not(guard_rel_t a)
{
  if(a == GUARD_REL_INDETERMINATE)
    return a;

  return (a == GUARD_REL_YES) ? GUARD_REL_NO : GUARD_REL_YES;
}

guard_rel_t guard_rel_or(guard_rel_t a, guard_rel_t b)
{
  if((a == GUARD_REL_YES) || (b == GUARD_REL_YES))
    return GUARD_REL_YES;

  if((a == GUARD_REL_INDETERMINATE) || (b == GUARD_REL_INDETERMINATE))
    return GUARD_REL_INDETERMINATE;

  return GUARD_REL_NO;
}

// The type parameters of a pair of lambda types, and those of the lambda types
// around them, innermost first.
typedef struct guard_binders_t
{
  ast_t* a_tps;
  ast_t* b_tps;
  struct guard_binders_t* outer;

  // The methods of the two lambda types. `fun_a` declares `a_tps`. `fun_b`
  // declares `b_tps`, except in AGREE_MERGE_EQUIVALENT and AGREE_NARROWED,
  // where `b_tps` is `a_tps`.
  ast_t* fun_a;
  ast_t* fun_b;

  // For each type parameter of `a_tps` and then of `b_tps`, whether it's
  // constructable: 0 until guard_binder_constructable finds out, and then 1 if
  // it is or 2 if it isn't. NULL until the first one is needed.
  uint8_t* constructable;

  // Set when a guard_finished_t is added for this or for a lambda type inside
  // it. Then guard_shared_end frees this.
  bool keep;
  struct guard_binders_t* next_kept;
} guard_binders_t;

// A pair of types inside the lambda types `binders`.
typedef struct guard_pair_t
{
  ast_t* a;
  ast_t* b;
  guard_binders_t* binders;
} guard_pair_t;

// A pair of types that is being compared. At least one of them is a type alias,
// or a union or an intersection with one as a member.
typedef struct guard_alias_pair_t
{
  guard_pair_t types;

  // What `finished_agree` in guard_shared_t was when this comparison began.
  struct guard_finished_t* finished_agree;
  const struct guard_alias_pair_t* outer;
} guard_alias_pair_t;

// A pair of types that has been compared.
//
// While a pair is being compared, it counts as one that agrees. So a result
// that two types agree can depend on the pairs around them. If one of those
// turns out to differ, or stays undecided, guard_drop_finished drops the pairs
// that were found to agree since work on it began. A pair that differs stays
// that way, because assuming that another pair agrees can't make it differ.
typedef struct guard_finished_t
{
  guard_pair_t types;
  size_t hash;
  bool agree;
  struct guard_finished_t* next;

  // If `agree`, the newest pair that agreed when this one was added.
  struct guard_finished_t* older;
} guard_finished_t;

#define GUARD_FINISHED_BUCKETS 1024

// The limit for `work` in guard_shared_t: the most that one comparison of two
// types for agreement does, apart from `search`. For AGREE_MERGE_EQUIVALENT,
// it's four times this (see guard_types_agree_in). Through a lambda type, the
// type arguments of a recursive alias can grow at each level, so a comparison
// might not end.
#define GUARD_WORK_LIMIT 100000

// The unions whose equivalent tuples a comparison has joined.
typedef struct guard_joins_t
{
  // The type that each union becomes, or NULL if it stays as it is.
  alias_memo_t* memo;

  // The types in `memo`.
  astlist_t* types;
} guard_joins_t;

// What one whole comparison shares.
typedef struct guard_shared_t
{
  // The work that is left.
  size_t work;

  // The pairs of types that have been compared, by hash. Without these, the
  // work can double with each level of aliases. It's NULL until there is one.
  guard_finished_t** finished;

  // The newest one that agrees.
  guard_finished_t* finished_agree;

  // The work that is left for guard_renamed_pair, which also uses it for pairs
  // that turn out not to match. There can be many of those: all type parameters
  // of lambda types have the same hash, and the constraints of an alias can
  // grow at each level. If it's used up, a pair that names type parameters of
  // lambda types is compared again, unless the same pair is already being
  // compared inside the same lambda types.
  size_t search;

  // A list of each guard_binders_t that has `keep` set and whose comparison has
  // ended.
  guard_binders_t* kept;

  // Two lambda types that are written in different places don't agree if a type
  // parameter of their methods has a constraint that nothing might satisfy. The
  // type parameters of the two would count as the same, but they're different
  // viewpoint origins.
  bool same_origins;

  // What guard_joins returns if `joins` is NULL.
  guard_joins_t own_joins;

  // Set if this uses the joined unions of something else: a comparison of two
  // lambda types has its own, because the type parameters in them can be those
  // of the lambda types. A join compares the elements of the tuples, which can
  // need the same joins again, so those comparisons use the ones of the
  // comparison that needs the join (guard_types_agree_in).
  guard_joins_t* joins;
} guard_shared_t;

static guard_joins_t* guard_joins(guard_shared_t* shared)
{
  return (shared->joins != NULL) ? shared->joins : &shared->own_joins;
}

// Set while guard_join_tuples joins tuples, to what the comparison that needs
// the join shares. The join compares the tuples and their elements.
static __pony_thread_local guard_shared_t* guard_joining = NULL;

// How two types are compared. A `!` or a `^` on a type parameter never counts
// if it makes no difference for the capability. In all but AGREE_MERGE,
// generic lambda types also have to be the same for a call
// (guard_counts_lambda_calls). In each mode, equivalent tuples in a union count
// as the tuple that they join to (guard_joins_tuples).
typedef enum
{
  // Two types agree if they are the same type.
  AGREE_SAME,

  // As AGREE_SAME, for two inherited methods, but a recursive alias is compared
  // as in AGREE_MERGE. Only one of the two signatures is used, and the types of
  // two arguments are compared with AGREE_MERGE. So if this opened the alias,
  // the order of the two methods would matter for a call that infers a type
  // argument.
  AGREE_INHERITED,

  // As AGREE_SAME, but a recursive alias is compared as written, not by what it
  // names, unless it has a capability that it can't keep
  // (typealias_needs_open).
  AGREE_MERGE,

  // As AGREE_SAME, for two types that are subtypes of each other. Viewpoints,
  // and the capabilities of type parameters, don't count.
  AGREE_EQUIVALENT,

  // As AGREE_MERGE, for two types that are subtypes of each other. Viewpoints
  // don't count in two parts that are equivalent, and neither does a `!` or a
  // `^` that a viewpoint makes irrelevant.
  AGREE_MERGE_EQUIVALENT,

  // As AGREE_MERGE, but a type parameter in the first type, or a viewpoint
  // that names one, also agrees with a type that is equivalent to it. That type
  // can't be a type parameter or a viewpoint that names one, and two viewpoints
  // only agree part by part.
  AGREE_NARROWED
} guard_agree_mode_t;

// Whether two generic lambda types are only the same in `mode` if they take the
// same type arguments, have defaults for the same ones, and let a call infer the
// same ones. That's so if one of the two types is used for both.
static bool guard_counts_lambda_calls(guard_agree_mode_t mode)
{
  return mode != AGREE_MERGE;
}

// Whether `mode` compares two types by all that they can depend on, and not two
// that are equivalent or that are merged to one.
static bool guard_agrees_exactly(guard_agree_mode_t mode)
{
  return (mode == AGREE_SAME) || (mode == AGREE_INHERITED);
}

typedef struct guard_coupled_pair_t
{
  ast_t* a_tp;
  ast_t* b_tp;
  const struct guard_coupled_pair_t* outer;
} guard_coupled_pair_t;

// What two types are compared under.
typedef struct guard_agree_t
{
  // The type parameters of the methods that the two types are from, or NULL.
  // They match by position.
  ast_t* a_tps;
  ast_t* b_tps;

  guard_binders_t* binders;
  const guard_alias_pair_t* aliases;

  guard_shared_t* shared;

  guard_agree_mode_t mode;

  const guard_coupled_pair_t* coupled;
  bool require_coupled;
} guard_agree_t;

static guard_rel_t guard_types_agree_rec(ast_t* a, ast_t* b,
  const guard_agree_t* with, pass_opt_t* opt);

static guard_rel_t guard_typeparamref_caps_agree_3val(ast_t* a, ast_t* a_tp,
  ast_t* b, ast_t* b_tp, const guard_agree_t* with, pass_opt_t* opt);

static bool guard_names_typeparam(ast_t* type, ast_t* tps);

// A type parameter of a pair of lambda types: the one at `index` in both lists
// of `binders`.
typedef struct guard_binder_ref_t
{
  guard_binders_t* binders;
  int index;
} guard_binder_ref_t;

// The type parameter that `ref` names, looked up in `binders` and then in the
// lambda types around it: in `a_tps` if `use_a` is set, or else in `b_tps`. The
// result has NULL for `binders` if none of them has it. A lambda type can be
// inside a copy of itself, so more than one of them can have it. The innermost
// one is meant: if the type arguments of a lambda type mention its own type
// parameters, reify_receiver in reify.c gives it copies of them.
static guard_binder_ref_t guard_find_binder(guard_binders_t* binders,
  ast_t* ref, bool use_a)
{
  ast_t* root = typeparam_root((ast_t*)ast_data(ref));

  for(; binders != NULL; binders = binders->outer)
  {
    int index = typeparam_root_index(use_a ? binders->a_tps : binders->b_tps,
      root);

    if(index >= 0)
      return (guard_binder_ref_t){binders, index};
  }

  return (guard_binder_ref_t){NULL, -1};
}

static bool guard_same_binder(guard_binder_ref_t a, guard_binder_ref_t b)
{
  return (a.binders == b.binders) && (a.index == b.index);
}

// Whether two type parameter references name the same type parameter. One of a
// lambda type matches only the one at the same position of the lambda type that
// is compared with it.
static guard_rel_t guard_typeparamrefs_agree(ast_t* a, ast_t* b,
  const guard_agree_t* with, bool semantic_caps, pass_opt_t* opt)
{
  ast_t* a_root = typeparam_root((ast_t*)ast_data(a));
  ast_t* b_root = typeparam_root((ast_t*)ast_data(b));
  bool use_cap_3val = semantic_caps && guard_agrees_exactly(with->mode);
  pony_assert(!use_cap_3val || (opt != NULL));

  guard_binder_ref_t in_a = guard_find_binder(with->binders, a, true);
  guard_binder_ref_t in_b = guard_find_binder(with->binders, b, false);

  if(!guard_same_binder(in_a, in_b))
    return GUARD_REL_NO;

  if(in_a.binders != NULL)
  {
    if(with->mode == AGREE_EQUIVALENT)
      return GUARD_REL_YES;

    if(use_cap_3val)
    {
      // A lambda type further in can have the same type parameters, but the
      // constraints never refer to those.
      size_t index = (size_t)in_a.index;
      guard_agree_t declared = *with;
      declared.binders = in_a.binders;
      return guard_typeparamref_caps_agree_3val(a,
        ast_childidx(in_a.binders->a_tps, index), b,
        ast_childidx(in_a.binders->b_tps, index), &declared, opt);
    }

    return typeparamref_same_modifiers(a, b) ? GUARD_REL_YES : GUARD_REL_NO;
  }

  if(with->mode == AGREE_EQUIVALENT)
    return (a_root == b_root) ? GUARD_REL_YES : GUARD_REL_NO;

  ast_t* a_tp = NULL;
  ast_t* b_tp = NULL;
  bool same_enclosing = false;

  if((with->a_tps == NULL) && (with->b_tps == NULL))
  {
    switch(typeparam_method_refs_compare(a, b))
    {
      case TYPEPARAM_MATCH_SAME:
        a_tp = guard_capset_tp_target((ast_t*)ast_data(a));
        b_tp = guard_capset_tp_target((ast_t*)ast_data(b));
        break;

      case TYPEPARAM_MATCH_DIFFERENT:
        return GUARD_REL_NO;

      case TYPEPARAM_MATCH_NEITHER_METHOD:
        break;
    }
  }

  if(a_tp == NULL)
  {
    int a_idx = (with->a_tps != NULL) ?
      typeparam_root_index(with->a_tps, a_root) : -1;
    int b_idx = (with->b_tps != NULL) ?
      typeparam_root_index(with->b_tps, b_root) : -1;

    if((a_idx >= 0) || (b_idx >= 0))
    {
      if(a_idx != b_idx)
        return GUARD_REL_NO;

      a_tp = ast_childidx(with->a_tps, (size_t)a_idx);
      b_tp = ast_childidx(with->b_tps, (size_t)b_idx);
    } else {
      if((a_root == NULL) || (a_root != b_root))
        return GUARD_REL_NO;

      a_tp = a_root;
      b_tp = b_root;
      same_enclosing = true;
    }
  }

  if(!use_cap_3val)
  {
    if(same_enclosing && (type_start_cap(a) != type_start_cap(b)))
      return GUARD_REL_NO;

    return typeparamref_same_modifiers(a, b) ? GUARD_REL_YES : GUARD_REL_NO;
  }

  return guard_typeparamref_caps_agree_3val(a, a_tp, b, b_tp, with, opt);
}

static bool guard_ref_allows_explicit_canon(ast_t* ref);

typedef struct guard_renamed_t
{
  guard_binder_ref_t from;
  guard_binder_ref_t to;
  struct guard_renamed_t* next;
} guard_renamed_t;

// A one-to-one match between the type parameters of lambda types that an
// earlier pair of types names and those that a later pair names. `from` and
// `to` are the lambda types to look in for the earlier and the later pair. For
// a constraint, they start at the lambda type that declares it. With `use_a`,
// the first types of the pairs are compared, and their type parameters are in
// `a_tps`. Otherwise, it's the second types, and `b_tps` has them.
typedef struct guard_renaming_t
{
  guard_binders_t* from;
  guard_binders_t* to;
  bool use_a;
  guard_renamed_t* first;
  guard_renamed_t* last;
} guard_renaming_t;

// Whether the type parameter that `to` names can stand for the one that `from`
// names in the earlier pair. If neither has a match yet, this adds one to
// `renaming`. If one has, it has to be the other. A type parameter that no
// lambda type around the pair declares only stands for itself.
static bool guard_rename_ref(ast_t* to, ast_t* from, guard_renaming_t* renaming)
{
  guard_binder_ref_t t = guard_find_binder(renaming->to, to, renaming->use_a);
  guard_binder_ref_t f = guard_find_binder(renaming->from, from,
    renaming->use_a);

  if((t.binders == NULL) || (f.binders == NULL))
    return (t.binders == f.binders) &&
      (typeparam_root((ast_t*)ast_data(to)) ==
      typeparam_root((ast_t*)ast_data(from)));

  for(guard_renamed_t* r = renaming->first; r != NULL; r = r->next)
  {
    bool same_to = guard_same_binder(r->to, t);

    if(same_to || guard_same_binder(r->from, f))
      return same_to && guard_same_binder(r->from, f);
  }

  guard_renamed_t* added = POOL_ALLOC(guard_renamed_t);
  *added = (guard_renamed_t){f, t, NULL};

  if(renaming->last != NULL)
    renaming->last->next = added;
  else
    renaming->first = added;

  renaming->last = added;
  return true;
}

// How guard_same_tree_by compares type parameters. At least one of these is
// NULL.
typedef struct same_tree_env_t
{
  const guard_agree_t* with;
  guard_renaming_t* renaming;
} same_tree_env_t;

static bool guard_same_tree_by(ast_t* a, ast_t* b, same_tree_env_t* env);

static bool same_tree_type(ast_t* a, ast_t* b, void* env)
{
  return guard_same_tree_by(a, b, (same_tree_env_t*)env);
}

// Whether two types are written the same, node for node, with
// AST_FLAG_NOT_CONSTRUCTABLE on the same types. Type parameters are compared by
// guard_typeparamrefs_agree, or if `with` is NULL, by definition.
static bool guard_same_tree(ast_t* a, ast_t* b, const guard_agree_t* with)
{
  same_tree_env_t env = {with, NULL};
  return guard_same_tree_by(a, b, &env);
}

// As guard_same_tree. With `env->renaming`, a type parameter of a lambda type
// can also stand for another one (see guard_rename_ref). Then `a` is inside
// `env->renaming->to`, and `b` is inside `env->renaming->from`.
static bool guard_same_tree_by(ast_t* a, ast_t* b, same_tree_env_t* env)
{
  const guard_agree_t* with = env->with;
  pony_assert((with == NULL) || (env->renaming == NULL));

  if((ast_id(a) != ast_id(b)) || (ast_childcount(a) != ast_childcount(b)) ||
    (ast_checkflag(a, AST_FLAG_NOT_CONSTRUCTABLE) !=
    ast_checkflag(b, AST_FLAG_NOT_CONSTRUCTABLE)))
    return false;

  switch(ast_id(a))
  {
    case TK_TYPEPARAMREF:
      if(with != NULL)
      {
        if(guard_agrees_exactly(with->mode))
        {
          ast_t* a_def = (ast_t*)ast_data(a);
          ast_t* b_def = (ast_t*)ast_data(b);

          if((a_def == NULL) || (a_def != b_def) ||
            (guard_ref_allows_explicit_canon(a) !=
            guard_ref_allows_explicit_canon(b)) ||
            (is_cap_star(type_start_cap(a)) != is_cap_star(type_start_cap(b))))
            return false;
        }

        return guard_typeparamrefs_agree(a, b, with, false, NULL) ==
          GUARD_REL_YES;
      }

      return ((env->renaming != NULL) ? guard_rename_ref(a, b, env->renaming) :
          (typeparam_root((ast_t*)ast_data(a)) ==
          typeparam_root((ast_t*)ast_data(b)))) &&
        (type_cap(a) == type_cap(b)) && (type_eph(a) == type_eph(b)) &&
        cap_series_equal(a, b);

    case TK_NOMINAL:
    case TK_TYPEALIASREF:
      if(ast_data(a) != ast_data(b))
        return false;
      break;

    case TK_ARROW:
      if(!viewpoint_arrow_same_marks(a, b, same_tree_type, env))
        return false;
      break;

    default: {}
  }

  ast_t* a_child = ast_child(a);
  ast_t* b_child = ast_child(b);

  while(a_child != NULL)
  {
    if(!guard_same_tree_by(a_child, b_child, env))
      return false;

    a_child = ast_sibling(a_child);
    b_child = ast_sibling(b_child);
  }

  return true;
}

// Whether the children of `a` and `b` agree, in order.
static guard_rel_t guard_children_agree(ast_t* a, ast_t* b,
  const guard_agree_t* with, pass_opt_t* opt)
{
  if(ast_childcount(a) != ast_childcount(b))
    return GUARD_REL_NO;

  guard_rel_t res = GUARD_REL_YES;
  ast_t* a_child = ast_child(a);
  ast_t* b_child = ast_child(b);

  while((a_child != NULL) && (res != GUARD_REL_NO))
  {
    res = guard_rel_and(res, guard_types_agree_rec(a_child, b_child, with,
      opt));
    a_child = ast_sibling(a_child);
    b_child = ast_sibling(b_child);
  }

  return res;
}

// Use up some of the work that is left. False if there isn't enough.
static bool guard_spend_work(const guard_agree_t* with, size_t work)
{
  guard_shared_t* shared = with->shared;

  if(shared->work < work)
  {
    shared->work = 0;
    return false;
  }

  shared->work -= work;
  return true;
}

static void guard_joins_free(guard_joins_t* joins);

static void guard_binders_free(guard_binders_t* binders)
{
  if(binders->constructable != NULL)
    ponyint_pool_free_size(ast_childcount(binders->a_tps) * 2,
      binders->constructable);

  ast_free_unattached(binders->fun_a);
  ast_free_unattached(binders->fun_b);
  POOL_FREE(guard_binders_t, binders);
}

// Whether two methods have the same signature: the capability, the `?`, and the
// types of the parameters, the result and the type parameters. `a_tps` and
// `b_tps` are what the types name as the type parameters of the methods. The
// names of the parameters, and whether the type parameters are constructable,
// are the caller's to compare.
static guard_rel_t guard_signatures_agree(ast_t* a, ast_t* a_tps, ast_t* b,
  ast_t* b_tps, const guard_agree_t* with, pass_opt_t* opt)
{
  AST_GET_CHILDREN(a, a_cap, a_id, a_typeparams, a_params, a_result, a_guard,
    a_partial);
  AST_GET_CHILDREN(b, b_cap, b_id, b_typeparams, b_params, b_result, b_guard,
    b_partial);
  (void)a_id;
  (void)b_id;
  (void)a_guard;
  (void)b_guard;

  if((ast_id(a_cap) != ast_id(b_cap)) ||
    (ast_id(a_partial) != ast_id(b_partial)) ||
    (ast_childcount(a_typeparams) != ast_childcount(b_typeparams)) ||
    (ast_childcount(a_params) != ast_childcount(b_params)))
    return GUARD_REL_NO;

  bool calls = guard_counts_lambda_calls(with->mode);
  guard_rel_t res = guard_types_agree_rec(a_result, b_result, with, opt);

  for(ast_t* ap = ast_child(a_params), *bp = ast_child(b_params);
    (ap != NULL) && (res != GUARD_REL_NO);
    ap = ast_sibling(ap), bp = ast_sibling(bp))
  {
    ast_t* a_type = ast_childidx(ap, 1);
    ast_t* b_type = ast_childidx(bp, 1);

    // A call can infer X from a parameter of type X, but not from one whose
    // type is an alias for X.
    if(calls && (infer_bindable_position(a_type, a_tps) !=
      infer_bindable_position(b_type, b_tps)))
      return GUARD_REL_NO;

    res = guard_rel_and(res, guard_types_agree_rec(a_type, b_type, with, opt));
  }

  for(ast_t* ap = ast_child(a_typeparams), *bp = ast_child(b_typeparams);
    (ap != NULL) && (res != GUARD_REL_NO);
    ap = ast_sibling(ap), bp = ast_sibling(bp))
  {
    res = guard_rel_and(res, guard_types_agree_rec(ast_childidx(ap, 1),
      ast_childidx(bp, 1), with, opt));

    // Default type arguments count if both have one. If a call can't infer a
    // type argument, it can only leave it out if there is a default. So a
    // default that only one method has counts too if one of the two is used for
    // both.
    ast_t* a_default = ast_childidx(ap, 2);
    ast_t* b_default = ast_childidx(bp, 2);
    bool a_has = ast_id(a_default) != TK_NONE;
    bool b_has = ast_id(b_default) != TK_NONE;

    if(calls && (a_has != b_has))
      return GUARD_REL_NO;

    if(a_has && b_has)
      res = guard_rel_and(res, guard_types_agree_rec(a_default, b_default,
        with, opt));
  }

  return res;
}

static bool guard_all_satisfiable(ast_t* typeparams, pass_opt_t* opt)
{
  for(ast_t* tp = ast_child(typeparams); tp != NULL; tp = ast_sibling(tp))
  {
    typeparam_domain_t domain = guard_typeparam_domain(tp, opt);

    if((domain == TYPEPARAM_NONE) || (domain == TYPEPARAM_UNDECIDED))
      return false;
  }

  return true;
}

// Whether two lambda types have the same method name and signature, wherever
// each of them is written. Their capabilities are the caller's to compare.
static guard_rel_t guard_lambda_types_agree(ast_t* a, ast_t* b,
  const guard_agree_t* with, pass_opt_t* opt)
{
  const char* name_a = ast_name(ast_childidx(ast_child(
    ast_childidx((ast_t*)ast_data(a), 4)), 1));
  const char* name_b = ast_name(ast_childidx(ast_child(
    ast_childidx((ast_t*)ast_data(b), 4)), 1));

  if(name_a != name_b)
    return GUARD_REL_NO;

  deferred_reification_t* def_a = lookup_try(opt, NULL, a, name_a, true);
  deferred_reification_t* def_b = lookup_try(opt, NULL, b, name_b, true);
  guard_rel_t res = GUARD_REL_NO;

  if((def_a != NULL) && (def_b != NULL))
  {
    // In these modes, the type parameters of `b` are renamed to those of `a`
    // below. If `b` already mentions those of `a`, `fun_a` has to declare
    // copies instead. Otherwise, those that `b` already mentions and the
    // renamed ones would be the same.
    bool rename_b = (with->mode == AGREE_MERGE_EQUIVALENT) ||
      (with->mode == AGREE_NARROWED);
    ast_t* fun_a = deferred_reify_method_def_apart(def_a, def_a->ast,
      rename_b ? b : NULL, opt);
    ast_t* fun_b = deferred_reify_method_def(def_b, def_b->ast, opt);

    ast_t* tps_a = ast_childidx(fun_a, 2);
    ast_t* tps_b = ast_childidx(fun_b, 2);

    guard_binders_t* binders = POOL_ALLOC(guard_binders_t);
    *binders = (guard_binders_t){tps_a, tps_b, with->binders, fun_a, fun_b,
      NULL, false, NULL};

    // guard_find_binder takes the innermost lambda type that has a type
    // parameter, so `a` and `b` can't name those that their own methods
    // declare. With `rename_b`, `b` can't name those of `fun_a` either.
    pony_assert(!guard_names_typeparam(a, tps_a) &&
      !guard_names_typeparam(b, tps_b) &&
      (!rename_b || !guard_names_typeparam(b, tps_a)));

    // A lambda type has no specializations.
    pony_assert((ast_id(ast_childidx(fun_a, 5)) == TK_NONE) &&
      (ast_id(ast_childidx(fun_b, 5)) == TK_NONE));

    bool same_origins = !with->shared->same_origins ||
      (ast_data(a) == ast_data(b)) || (guard_all_satisfiable(tps_a, opt) &&
      guard_all_satisfiable(tps_b, opt));

    if(same_origins && (ast_childcount(tps_a) == ast_childcount(tps_b)))
    {
      // Name the type parameters of `b` as those of `a`, because is_eqtype
      // compares them by definition.
      if(rename_b)
      {
        guard_rebind_method_typeparams(fun_b, tps_b, tps_a);
        tps_b = tps_a;
      }

      binders->b_tps = tps_b;
      guard_agree_t inner = *with;
      inner.binders = binders;

      // The joined types can name the type parameters, and `fun_a` can be freed
      // before `shared` is.
      guard_joins_t* outer_joins = with->shared->joins;
      guard_joins_t joins = {NULL, NULL};
      with->shared->joins = &joins;

      res = guard_signatures_agree(fun_a, tps_a, fun_b, tps_b, &inner, opt);

      // Constructability comes from the declared constraint. In an
      // `iftype A <: C` with an A: Any val, [X: A] and [X: C] have equivalent
      // constraints, but only the second one is constructable.
      for(ast_t* tp_a = ast_child(tps_a), *tp_b = ast_child(ast_childidx(fun_b,
        2)); guard_counts_lambda_calls(with->mode) && (tp_a != NULL) &&
        (res != GUARD_REL_NO);
        tp_a = ast_sibling(tp_a), tp_b = ast_sibling(tp_b))
      {
        if(is_constructable_in(tp_a, a, opt) !=
          is_constructable_in(tp_b, b, opt))
          res = GUARD_REL_NO;
      }

      guard_joins_free(&joins);
      with->shared->joins = outer_joins;
    }

    if(binders->keep)
    {
      binders->next_kept = with->shared->kept;
      with->shared->kept = binders;
    } else {
      guard_binders_free(binders);
    }
  }

  if(def_a != NULL)
    deferred_reify_free(def_a);

  if(def_b != NULL)
    deferred_reify_free(def_b);

  return res;
}

static guard_rel_t guard_parts_unsatisfiable(ast_t** subs, ast_t** sups,
  size_t count, pass_opt_t* opt)
{
  guard_rel_t res = GUARD_REL_NO;
  unrefuted_vec_t unrefuted;
  unrefuted_init(&unrefuted);
  refute_cycle_t outside = refute_from_outside(&unrefuted);

  for(size_t i = 0; (i < count) && (res != GUARD_REL_YES) &&
    !subtype_work_spent(); i++)
  {
    bool first = true;
    bool indet = false;

    for(size_t j = 0; first && (j < i); j++)
      first = !guard_same_tree(subs[i], subs[j], NULL);

    // An earlier iteration checked every clause with this left side.
    if(!first)
      continue;

    // What the left side has to be a subtype of: all of the right sides of
    // the clauses that have it.
    ast_t* all = sups[i];
    ast_vec_t owned;
    ast_vec_init(&owned);

    for(size_t j = i + 1; (j < count) && !subtype_work_spent(); j++)
    {
      if(!guard_same_tree(subs[i], subs[j], NULL))
        continue;

      // A guard needs the exact capability, so nothing fits both a C val and a
      // C tag, although a C val is a subtype of a C tag.
      for(size_t k = i; (k < j) && (res != GUARD_REL_YES); k++)
      {
        if(guard_same_tree(subs[i], subs[k], NULL) &&
          caps_intersection_empty(sups[k], sups[j], &indet, opt))
          res = GUARD_REL_YES;
      }

      all = isect_of_bounds(all, sups[j], opt);
      subtype_count_limited(all);
      ast_vec_push(&owned, all);
    }

    if((res != GUARD_REL_YES) && refute_by_conjunction(subs[i], all,
      REFUTE_CAP_CONSTRAINT, &indet, &outside, opt))
      res = GUARD_REL_YES;
    else if((res != GUARD_REL_YES) && indet)
      res = GUARD_REL_INDETERMINATE;

    for(size_t k = 0; k < owned.count; k++)
      ast_free_unattached(owned.items[k]);

    ast_vec_free(&owned);
  }

  if((res == GUARD_REL_NO) && subtype_work_spent())
    res = GUARD_REL_INDETERMINATE;

  unrefuted_free(&unrefuted);
  return res;
}

static void guard_alt_parts(ast_t* alt, ast_t* owner, ast_t* src_tps,
  ast_t* dst_tps, guard_parts_t* parts, pass_opt_t* opt);

// The declaration of the type parameter that `ref` names.
static ast_t* declared_typeparam(ast_t* ref)
{
  ast_t* def = (ast_t*)ast_data(ref);

  // The clause of a narrowing is a separate bound. For a clause on M!, the
  // constraint of the narrowing can allow more than the clause.
  for(ast_t* parent = typeparam_parent(def); parent != NULL;
    parent = typeparam_parent(def))
    def = parent;

  return def;
}

static bool has_typeparam(ast_vec_t* params, ast_t* def)
{
  for(size_t i = 0; i < params->count; i++)
  {
    if(typeparam_root(params->items[i]) == typeparam_root(def))
      return true;
  }

  return false;
}

// Add each type parameter that `type` names, or that the constraint of one of
// those leads to, to `params`. Unlike case_typeparams_add_named, this includes
// the ones in type arguments: with X: Array[P] val, P <: U8 and
// X <: Array[String] val can't both hold.
static void collect_typeparams(ast_t* type, ast_vec_t* params)
{
  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    ast_t* def = declared_typeparam(type);

    if(!has_typeparam(params, def))
    {
      ast_vec_push(params, def);
      collect_typeparams(ast_childidx(def, 1), params);
    }

    return;
  }

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
    collect_typeparams(child, params);
}

// Add the type parameters in the list `tps`, which can be NULL, and those that
// their constraints lead to. In a reified method, a constraint can name the
// original of a type parameter in the list. Add the whole list first, so that
// `params` gets the one in the list and not the original.
static void collect_method_typeparams(ast_t* tps, ast_vec_t* params)
{
  size_t first = params->count;

  for(ast_t* tp = (tps != NULL) ? ast_child(tps) : NULL; tp != NULL;
    tp = ast_sibling(tp))
  {
    if(!has_typeparam(params, tp))
      ast_vec_push(params, tp);
  }

  for(size_t i = first, end = params->count; i < end; i++)
    collect_typeparams(ast_childidx(params->items[i], 1), params);
}

// Whether `type` names one of `params`.
static bool names_typeparam(ast_t* type, ast_vec_t* params)
{
  if((ast_id(type) == TK_TYPEPARAMREF) &&
    has_typeparam(params, (ast_t*)ast_data(type)))
    return true;

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if(names_typeparam(child, params))
      return true;
  }

  return false;
}

// Add each type parameter that is declared beside one of `params` and whose
// constraint names one of them. With X: (M & N), M and N can't be a U8 and a
// String, because X has to be both.
static void collect_related_typeparams(ast_vec_t* params)
{
  // This also goes through the ones that it adds.
  for(size_t i = 0; i < params->count; i++)
  {
    ast_t* list = ast_parent(params->items[i]);

    if((list == NULL) || (ast_id(list) != TK_TYPEPARAMS))
      continue;

    for(ast_t* tp = ast_child(list); tp != NULL; tp = ast_sibling(tp))
    {
      if(has_typeparam(params, tp) ||
        !names_typeparam(ast_childidx(tp, 1), params))
        continue;

      ast_vec_push(params, tp);
      collect_typeparams(ast_childidx(tp, 1), params);
    }
  }
}

// Whether `type` is a reference to a type parameter, without a `!` or `^` that
// can change the capability. If M is a val, M! is the same as M.
//
// This uses the capability in the declared constraint. A narrowing can allow
// fewer capabilities, but the clause that narrows isn't always one of the
// clauses that the caller compares. Don't use type_cap(type), the capability
// after the `!` and `^`. For `(A!)!` with #any*, that's #alias. Another `!`
// can't change #alias, but the first two can change an iso^ to a tag.
static bool is_plain_ref(ast_t* type, pass_opt_t* opt)
{
  if((ast_id(type) != TK_TYPEPARAMREF) || !cap_series_only_modifiers(type))
    return false;

  if(!type_has_eph_modifier(type))
    return true;

  ast_t* ref = typeparam_plain_ref(declared_typeparam(type), opt);
  bool plain = !cap_tracks_eph(type_cap(ref));
  ast_free_unattached(ref);
  return plain;
}

// Add the bounds that `type` gives to the intersection `bounds`. A plain
// reference to a type parameter gives its constraint and the right sides of the
// clauses that have it on the left. Any other type that isn't an intersection
// is a bound itself. `seen` holds the type parameters already followed.
static void collect_bounds(ast_t* type, ast_t** subs, ast_t** sups,
  size_t count, ast_t* bounds, astlist_t** seen, pass_opt_t* opt)
{
  if(ast_id(type) == TK_ISECTTYPE)
  {
    for(ast_t* child = ast_child(type); child != NULL;
      child = ast_sibling(child))
      collect_bounds(child, subs, sups, count, bounds, seen, opt);

    return;
  }

  if(is_plain_ref(type, opt))
  {
    ast_t* def = declared_typeparam(type);
    ast_t* root = typeparam_root(def);

    if(astlist_find(*seen, root) != NULL)
      return;

    *seen = astlist_push(*seen, root);
    ast_t* constraint = ast_childidx(def, 1);

    if(!is_own_constraint(constraint, def))
      collect_bounds(constraint, subs, sups, count, bounds, seen, opt);

    for(size_t i = 0; i < count; i++)
    {
      if(is_plain_ref(subs[i], opt) &&
        (typeparam_root((ast_t*)ast_data(subs[i])) == root))
        collect_bounds(sups[i], subs, sups, count, bounds, seen, opt);
    }

    return;
  }

  for(ast_t* child = ast_child(bounds); child != NULL;
    child = ast_sibling(child))
  {
    if(type_same_tree(child, type))
      return;
  }

  ast_append(bounds, ast_dup(type));
}

// The bounds that the clauses and the constraints give the type parameter
// `def`, as an intersection.
static ast_t* typeparam_bounds(ast_t* def, ast_t** subs, ast_t** sups,
  size_t count, pass_opt_t* opt)
{
  ast_t* bounds = ast_from(def, TK_ISECTTYPE);
  ast_t* ref = typeparam_plain_ref(def, opt);
  astlist_t* seen = NULL;
  collect_bounds(ref, subs, sups, count, bounds, &seen, opt);
  astlist_free(seen);
  ast_free_unattached(ref);
  return bounds;
}

static size_t closed_bound_count(ast_t* bounds)
{
  size_t count = 0;

  for(ast_t* bound = ast_child(bounds); bound != NULL;
    bound = ast_sibling(bound))
  {
    if(!type_has_typeparamref(bound))
      count++;
  }

  return count;
}

// Copies of the members of `bounds` that name no type parameter, as an
// intersection.
static ast_t* closed_bounds(ast_t* bounds)
{
  ast_t* closed = ast_from(bounds, TK_ISECTTYPE);

  for(ast_t* bound = ast_child(bounds); bound != NULL;
    bound = ast_sibling(bound))
  {
    if(!type_has_typeparamref(bound))
      ast_append(closed, ast_dup(bound));
  }

  return closed;
}

static guard_rel_t bounds_unsatisfiable_3val(ast_t* bounds, pass_opt_t* opt)
{
  unrefuted_vec_t unrefuted;
  unrefuted_init(&unrefuted);
  refute_cycle_t outside = refute_from_outside(&unrefuted);
  conj_search_t search;
  conj_search_init(&search, REFUTE_CAP_CONSTRAINT, &outside);
  bool indet = false;
  bool unsat = conjunction_unsatisfiable(bounds, false, NULL, false, &search,
    &indet, opt);
  conj_search_free(&search);
  unrefuted_free(&unrefuted);

  if(unsat)
    return GUARD_REL_YES;

  return indet ? GUARD_REL_INDETERMINATE : GUARD_REL_NO;
}

// Whether no type arguments satisfy all the clauses, going by the constraints
// of the type parameters and by clauses on different ones, or on a type
// parameter and its narrowing. In a method with X: P, the clauses P <: U8 and
// X <: String can't both hold. With X: (P & String val), P <: U8 can't hold.
// GUARD_REL_NO doesn't show that the clauses can hold. `tps` are the type
// parameters of the method, or NULL. With `related`, a type parameter that is
// declared beside another one and whose constraint names that one counts too.
static guard_rel_t parts_rule_each_other_out_3val(ast_t** subs, ast_t** sups,
  size_t count, ast_t* tps, bool related, bool check_declared_unsat,
  pass_opt_t* opt)
{
  ast_vec_t params;
  ast_vec_init(&params);
  collect_method_typeparams(tps, &params);

  for(size_t i = 0; i < count; i++)
  {
    collect_typeparams(subs[i], &params);
    collect_typeparams(sups[i], &params);
  }

  if(related)
    collect_related_typeparams(&params);

  if(params.count == 0)
  {
    ast_vec_free(&params);
    return GUARD_REL_NO;
  }

  // The bounds of each type parameter. If a clause adds a bound that names no
  // type parameter, a copy that has all such bounds as its constraint takes the
  // place of the type parameter in the other bounds. Leaving out a bound can
  // only make the check miss something. If the copies also had the bounds that
  // name type parameters, they would lead to each other, and comparing them
  // would take much longer.
  ast_t* copies = ast_from(params.items[0], TK_TYPEPARAMS);
  ast_vec_t all_bounds;
  ast_vec_init(&all_bounds);
  size_t size = params.count * sizeof(bool);
  bool* clause_adds = (bool*)ponyint_pool_alloc_size(size);

  for(size_t i = 0; i < params.count; i++)
  {
    ast_t* def = params.items[i];
    ast_t* declared = typeparam_bounds(def, NULL, NULL, 0, opt);
    ast_t* bounds = typeparam_bounds(def, subs, sups, count, opt);
    clause_adds[i] = ast_childcount(bounds) > ast_childcount(declared);
    ast_vec_push(&all_bounds, bounds);

    if(closed_bound_count(bounds) > closed_bound_count(declared))
    {
      ast_t* closed = closed_bounds(bounds);
      ast_setflag_tree(closed, AST_FLAG_SYNTHESIZED);

      BUILD(copy, def,
        NODE(TK_TYPEPARAM,
          ID(ast_name(ast_child(def)))
          TREE(closed)
          NONE));

      ast_setdata(copy, typeparam_root(def));
      ast_append(copies, copy);
    }

    ast_free_unattached(declared);
  }

  subtype_non_monotone_state_t saved_nm = subtype_non_monotone_begin();
  subtype_temp_typeparam_enter();
  guard_rel_t res = GUARD_REL_NO;

  for(size_t i = 0; i < all_bounds.count; i++)
  {
    bool narrowed = typeparam_narrow(all_bounds.items[i], copies);

    // Skip a type parameter that the clauses say nothing about.
    if((res != GUARD_REL_YES) && (narrowed || clause_adds[i]))
      res = guard_rel_or(res, bounds_unsatisfiable_3val(all_bounds.items[i],
        opt));

    ast_free_unattached(all_bounds.items[i]);
  }

  ast_vec_free(&all_bounds);
  ponyint_pool_free_size(size, clause_adds);

  unrefuted_vec_t unrefuted;
  unrefuted_init(&unrefuted);
  refute_cycle_t outside = refute_from_outside(&unrefuted);

  // A clause whose left side isn't a plain reference isn't in the bounds.
  for(size_t i = 0; (i < count) && (res != GUARD_REL_YES); i++)
  {
    if(is_plain_ref(subs[i], opt))
      continue;

    ast_t* sub = ast_dup(subs[i]);
    ast_t* sup = ast_dup(sups[i]);
    typeparam_narrow(sub, copies);
    typeparam_narrow(sup, copies);
    bool indet = false;
    bool unsat = refute_by_conjunction(sub, sup, REFUTE_CAP_CONSTRAINT, &indet,
      &outside, opt);
    guard_rel_t step = unsat ? GUARD_REL_YES :
      (indet ? GUARD_REL_INDETERMINATE : GUARD_REL_NO);
    res = guard_rel_or(res, step);
    ast_free_unattached(sub);
    ast_free_unattached(sup);
  }

  unrefuted_free(&unrefuted);
  subtype_temp_typeparam_leave();
  ast_free_unattached(copies);

  // If no type satisfies the constraints alone, that says nothing about the
  // clauses, so it isn't a yes when checking clauses relative to constraints.
  if(check_declared_unsat)
  {
    for(size_t i = 0; (i < params.count) && (res != GUARD_REL_NO); i++)
    {
      ast_t* bounds = typeparam_bounds(params.items[i], NULL, NULL, 0, opt);
      guard_rel_t decl_unsat = bounds_unsatisfiable_3val(bounds, opt);
      res = guard_rel_and(res, guard_rel_not(decl_unsat));
      ast_free_unattached(bounds);
    }
  }

  subtype_non_monotone_end(saved_nm);
  ast_vec_free(&params);
  return res;
}

static bool parts_rule_each_other_out(ast_t** subs, ast_t** sups,
  size_t count, ast_t* tps, bool related, pass_opt_t* opt)
{
  return parts_rule_each_other_out_3val(subs, sups, count, tps, related, true,
    opt) == GUARD_REL_YES;
}

// Add the condition `sub <: super` to `parts` as a bound of the type parameter
// that `sub` names. The left side of the bound is the type parameter as it is
// declared, and not a narrowing of it. A tuple gives a bound for each element.
// A condition that isn't about a type parameter adds nothing.
static void add_condition(guard_parts_t* parts, ast_t* sub, ast_t* super,
  pass_opt_t* opt)
{
  if((ast_id(sub) == TK_TUPLETYPE) && (ast_id(super) == TK_TUPLETYPE) &&
    (ast_childcount(sub) == ast_childcount(super)))
  {
    ast_t* right = ast_child(super);

    for(ast_t* left = ast_child(sub); left != NULL; left = ast_sibling(left))
    {
      add_condition(parts, left, right, opt);
      right = ast_sibling(right);
    }

    return;
  }

  if(ast_id(sub) != TK_TYPEPARAMREF)
    return;

  ast_t* root = typeparam_root((ast_t*)ast_data(sub));

  // `A! <: R` bounds A! and not A. typeparam_narrow_argument finds the bound of
  // A. It needs a narrowing in the store of a clause for that.
  BUILD(clause, root,
    NODE(TK_IFTYPEGUARD,
      NONE
      NONE
      NODE(TK_TYPEPARAMS,
        NODE(TK_TYPEPARAM,
          ID(ast_name(ast_child(root)))
          TREE(ast_dup(super))
          NONE))));

  ast_t* narrowing = ast_child(typeparam_narrowing_store(clause));
  ast_setdata(narrowing, root);
  subtype_temp_typeparam_enter();
  typeparam_narrow_argument(narrowing, sub, opt);
  subtype_temp_typeparam_leave();

  ast_vec_push(&parts->subs, typeparam_plain_ref(root, opt));
  ast_vec_push(&parts->sups, ast_dup(ast_childidx(narrowing, 1)));
  ast_free_unattached(clause);
}

// Add the conditions of `iftypes` to `parts`, and then `clause`, which adds one
// at most. Returns the index of that one, or the count if it adds none.
static size_t add_clause_conditions(guard_parts_t* parts, ast_t* clause,
  astlist_t* iftypes, pass_opt_t* opt)
{
  for(astlist_t* p = iftypes; p != NULL; p = astlist_next(p))
  {
    ast_t* iftype = astlist_data(p);
    add_condition(parts, ast_child(iftype), ast_childidx(iftype, 1), opt);
  }

  size_t index = parts->subs.count;
  add_condition(parts, ast_child(clause), ast_childidx(clause, 1), opt);
  return index;
}

guard_bounds_t* guard_clause_bounds(ast_t* clause, astlist_t* iftypes,
  pass_opt_t* opt)
{
  guard_parts_t parts;
  guard_parts_init(&parts);
  add_clause_conditions(&parts, clause, iftypes, opt);
  guard_bounds_t* bounds = guard_bounds_make(parts.subs.items,
    parts.sups.items, parts.subs.count, opt);
  guard_parts_free(&parts);
  return bounds;
}

bool guard_clause_never_holds(ast_t* clause, astlist_t* iftypes,
  pass_opt_t* opt)
{
  guard_parts_t parts;
  guard_parts_init(&parts);
  size_t index = add_clause_conditions(&parts, clause, iftypes, opt);
  bool never = false;

  if(index < parts.subs.count)
  {
    ast_t* ref = parts.subs.items[index];
    ast_t* bounds = typeparam_bounds((ast_t*)ast_data(ref), parts.subs.items,
      parts.sups.items, parts.subs.count, opt);
    never = guard_conjunction_unsatisfiable(&ref, &bounds, 1, opt) ==
      GUARD_REL_YES;
    ast_free_unattached(bounds);
  }

  guard_parts_free(&parts);
  return never;
}

guard_rel_t guard_conjunction_unsatisfiable(ast_t** subs, ast_t** sups,
  size_t count, pass_opt_t* opt)
{
  subtype_non_monotone_state_t saved_nm = subtype_non_monotone_begin();
  guard_rel_t res = guard_parts_unsatisfiable(subs, sups, count, opt);
  subtype_non_monotone_end(saved_nm);
  return res;
}

// Per-call budgets. GUARD_POSSIBLE_BRANCH_BUDGET divides evenly across sibling
// arms in multi-union intersections, across compound arms in non-standalone
// nested compound unions, and across uncached compound arms in standalone
// nested compound unions. GUARD_POSSIBLE_MOD_BUDGET divides evenly across `&`
// members that contain a nested `&` so unordered siblings receive identical
// budgets. GUARD_POSSIBLE_WIDEN_BUDGET caps AST nodes visited in a single
// capability-widening call.
#define GUARD_POSSIBLE_BRANCH_BUDGET 1024
#define GUARD_POSSIBLE_MOD_BUDGET 256
#define GUARD_POSSIBLE_WIDEN_BUDGET 4096

// 2 `#any*` states x 0..2 trailing `!` steps (`cap_aliasing` saturates after
// two `!`).
#define POSSIBLE_MOD_STATES 6
#define POSSIBLE_STANDALONE_SLOTS (2 * POSSIBLE_MOD_STATES)

// A `!`, a `^`, a viewpoint or another change of the capability around a type.
// The value satisfies the type with these around it, while
// guard_possible_type_t holds the inner type without them.
typedef struct possible_modifier_t
{
  // Whether this is only a `!`.
  bool aliased;
  // The TK_TYPEPARAMREF or TK_ARROW AST that introduced this modifier.
  ast_t* origin;
  // The one around this one, or NULL.
  const struct possible_modifier_t* outer;
} possible_modifier_t;

// Ancestor alias or type-parameter currently being expanded along this entry's
// derivation chain. Propagated strictly downward (never across siblings) so
// cycle termination never conflates distinct sibling modifier scopes.
typedef struct possible_ancestor_t
{
  token_id kind;
  ast_t* node;
  uint8_t mod_state;
  size_t depth;
  const struct possible_ancestor_t* prev;
} possible_ancestor_t;

typedef struct possible_list_t
{
  guard_possible_type_t t;
  // Whether `t.type` comes from the constraint of a type parameter.
  bool in_constraint;
  // The innermost modifier around `t.type`, or NULL.
  const possible_modifier_t* modifier;
  const possible_ancestor_t* ancestors;
  // Remaining `&`-split budget checked before modifier-bearing expansion.
  size_t mod_budget;
  // Whether this entry passed through an `&` with >= 2 members containing a
  // nested `&`.
  bool in_isect;
  // Whether a modifier was pushed below an `&` split on this entry's path.
  bool mod_under_isect;
  struct possible_list_t* next;
} possible_list_t;

// A named or tuple type that has been taken.
typedef struct possible_taken_t
{
  const possible_list_t* entry;
  struct possible_taken_t* next;
} possible_taken_t;

// A type parameter that the value has as its type. The value's type can have a
// modifier around the reference.
typedef struct possible_param_t
{
  ast_t* ref;
  ast_t* def;
  ast_t* self;
  const possible_modifier_t* modifier;
  size_t anc_depth;
  size_t mod_budget;
  bool in_isect;
  bool mod_under_isect;
  const struct possible_param_t* next;
} possible_param_t;

// An arrow already unwrapped on the current branch under a given scope.
typedef struct possible_arrow_t
{
  ast_t* type;
  ast_t* self;
  const possible_modifier_t* modifier;
  size_t mod_budget;
  bool in_isect;
  bool mod_under_isect;
  const struct possible_arrow_t* next;
} possible_arrow_t;

// A type alias already expanded on the current branch under a given scope.
typedef struct possible_alias_t
{
  ast_t* type;
  ast_t* self;
  bool in_constraint;
  const possible_modifier_t* modifier;
  size_t mod_budget;
  bool in_isect;
  bool mod_under_isect;
  const struct possible_alias_t* next;
} possible_alias_t;

// Union expansion priority.
typedef enum possible_order_t
{
  // Every flattened arm is a concrete nominal type.
  POSSIBLE_ALL_CONCRETE,
  // At least one arm can be concrete, bare, a tuple, or an unconstrained or
  // cyclic type parameter.
  POSSIBLE_CONCRETE,
  // Every arm is purely abstract (traits, interfaces, regular lambda types, or
  // bare capability sets), and at least one arm is relevant to `check`.
  POSSIBLE_RELEVANT,
  // Every arm is purely abstract, and none is relevant to `check`.
  POSSIBLE_IRRELEVANT
} possible_order_t;

// A deduplicated, sorted multi-arm union pending expansion.
typedef struct possible_union_t
{
  ast_t* self;
  bool in_constraint;
  const possible_modifier_t* modifier;
  const possible_ancestor_t* ancestors;
  size_t mod_budget;
  bool in_isect;
  bool mod_under_isect;
  ast_vec_t arms;
  ast_vec_t owned;
  possible_order_t bucket;
  bool bucket_ready;
  printbuf_t* key;
  struct possible_union_t* next;
} possible_union_t;

typedef struct possible_todo_t
{
  possible_list_t* types;
  possible_union_t* unions;
} possible_todo_t;

// What the types that have been taken say about a value.
typedef struct possible_result_t
{
  // Taken nominals and tuples on this branch.
  possible_taken_t* taken;
  // The type parameters whose constraints the types came from.
  const possible_param_t* params;
  const possible_arrow_t* arrows;
  const possible_alias_t* aliases;
  // The first type for which `check` gave GUARD_PROPERTY_NEVER. If there is
  // none, the first one for which it gave GUARD_PROPERTY_FAILS, or NULL.
  const guard_possible_type_t* failed;
  // Whether `check` gave GUARD_PROPERTY_NEVER for `failed`.
  bool never;
  // Whether `check` gave GUARD_PROPERTY_PRESUMED for a type.
  bool presumed;
  // Whether `check` gave GUARD_PROPERTY_INDETERMINATE for a concrete member,
  // or modifier expansion hit its limit on a non-abstract member.
  bool concrete_indet;
  // Whether `check` gave GUARD_PROPERTY_INDETERMINATE for an abstract member,
  // or modifier expansion hit its limit on a purely abstract member.
  bool abstract_indet;
  // Whether pairwise refutation was indeterminate on this branch.
  bool branch_sat_indet;
  // Whether modifier expansion hit its limit on this branch.
  bool mod_cutoff;
} possible_result_t;

typedef struct single_target_t
{
  ast_t* type;
  bool from_indet;
  struct single_target_t* next;
} single_target_t;

typedef struct single_state_t
{
  single_target_t* targets;
  bool has_definite_branch;
  bool has_indet_branch;
  bool saw_indet;
} single_state_t;

typedef enum possible_mode_t
{
  POSSIBLE_MODE_PROPERTY,
  POSSIBLE_MODE_SINGLE
} possible_mode_t;

typedef struct standalone_tp_entry_t
{
  size_t slot;
  ast_t* def;
  ast_t* self;
  size_t self_hash;
  guard_property_t result;
} standalone_tp_entry_t;

static size_t standalone_tp_hash(standalone_tp_entry_t* e)
{
  size_t h = ponyint_hash_ptr(e->def);
  h = ponyint_hash_size(h + e->slot);

  if(e->self != NULL)
    h = ponyint_hash_size(h + e->self_hash);

  return h;
}

static bool standalone_tp_cmp(standalone_tp_entry_t* a,
  standalone_tp_entry_t* b)
{
  if((a->slot != b->slot) || (a->def != b->def))
    return false;

  if((a->self == NULL) || (b->self == NULL))
    return a->self == b->self;

  return (a->self_hash == b->self_hash) && type_same_tree(a->self, b->self);
}

static void standalone_tp_free(standalone_tp_entry_t* e)
{
  if(e->self != NULL)
    ast_free_unattached(e->self);

  POOL_FREE(standalone_tp_entry_t, e);
}

DECLARE_HASHMAP(standalone_tp_map, standalone_tp_map_t, standalone_tp_entry_t);
DEFINE_HASHMAP(standalone_tp_map, standalone_tp_map_t, standalone_tp_entry_t,
  standalone_tp_hash, standalone_tp_cmp, standalone_tp_free);

typedef struct standalone_alias_entry_t
{
  size_t slot;
  ast_t* type;
  size_t type_hash;
  ast_t* self;
  size_t self_hash;
  guard_property_t result;
} standalone_alias_entry_t;

static size_t standalone_alias_hash(standalone_alias_entry_t* e)
{
  size_t h = ponyint_hash_size(e->type_hash + e->slot);

  if(e->self != NULL)
    h = ponyint_hash_size(h + e->self_hash);

  return h;
}

static bool standalone_alias_cmp(standalone_alias_entry_t* a,
  standalone_alias_entry_t* b)
{
  if((a->slot != b->slot) || (a->type_hash != b->type_hash) ||
    !type_same_tree(a->type, b->type))
    return false;

  if((a->self == NULL) || (b->self == NULL))
    return a->self == b->self;

  return (a->self_hash == b->self_hash) && type_same_tree(a->self, b->self);
}

static void standalone_alias_free(standalone_alias_entry_t* e)
{
  ast_free_unattached(e->type);

  if(e->self != NULL)
    ast_free_unattached(e->self);

  POOL_FREE(standalone_alias_entry_t, e);
}

DECLARE_HASHMAP(standalone_alias_map, standalone_alias_map_t,
  standalone_alias_entry_t);
DEFINE_HASHMAP(standalone_alias_map, standalone_alias_map_t,
  standalone_alias_entry_t, standalone_alias_hash, standalone_alias_cmp,
  standalone_alias_free);

struct canon_memo_map_t;
static void canon_memo_free(struct canon_memo_map_t* map);

typedef struct possible_engine_t
{
  possible_mode_t mode;
  union
  {
    const guard_possible_check_t* check;
    single_state_t* single;
  } u;
  standalone_tp_map_t* standalone_tp;
  standalone_alias_map_t* standalone_alias;
  struct canon_memo_map_t* canon_memo;
  struct canon_memo_map_t* canon_strict_memo;
  size_t union_depth;
} possible_engine_t;

static void possible_engine_destroy(possible_engine_t* engine)
{
  if(engine->standalone_tp != NULL)
  {
    standalone_tp_map_destroy(engine->standalone_tp);
    POOL_FREE(standalone_tp_map_t, engine->standalone_tp);
    engine->standalone_tp = NULL;
  }

  if(engine->standalone_alias != NULL)
  {
    standalone_alias_map_destroy(engine->standalone_alias);
    POOL_FREE(standalone_alias_map_t, engine->standalone_alias);
    engine->standalone_alias = NULL;
  }

  canon_memo_free(engine->canon_memo);
  engine->canon_memo = NULL;
  canon_memo_free(engine->canon_strict_memo);
  engine->canon_strict_memo = NULL;
}

static bool standalone_tp_get(const possible_engine_t* engine, size_t slot,
  ast_t* def, ast_t* self, size_t self_hash, guard_property_t* out)
{
  pony_assert(slot < POSSIBLE_STANDALONE_SLOTS);

  if(engine->standalone_tp == NULL)
    return false;

  standalone_tp_entry_t key = {slot, def,
    (engine->mode == POSSIBLE_MODE_PROPERTY) ? self : NULL,
    (engine->mode == POSSIBLE_MODE_PROPERTY) ? self_hash : 0,
    GUARD_PROPERTY_HOLDS};
  size_t index = HASHMAP_UNKNOWN;
  standalone_tp_entry_t* p = standalone_tp_map_get(engine->standalone_tp, &key,
    &index);

  if(p == NULL)
    return false;

  *out = p->result;
  return true;
}

static void standalone_tp_put(possible_engine_t* engine, size_t slot,
  ast_t* def, ast_t* self, size_t self_hash, guard_property_t result)
{
  pony_assert(slot < POSSIBLE_STANDALONE_SLOTS);

  if(engine->standalone_tp == NULL)
  {
    engine->standalone_tp = POOL_ALLOC(standalone_tp_map_t);
    standalone_tp_map_init(engine->standalone_tp, 8);
  }

  standalone_tp_entry_t* node = POOL_ALLOC(standalone_tp_entry_t);
  node->slot = slot;
  node->def = def;
  node->self = (engine->mode == POSSIBLE_MODE_PROPERTY) ? ast_dup(self) : NULL;
  node->self_hash = (engine->mode == POSSIBLE_MODE_PROPERTY) ? self_hash : 0;
  node->result = result;
  standalone_tp_entry_t* prev = standalone_tp_map_put(engine->standalone_tp,
    node);

  if(prev != NULL)
    standalone_tp_free(prev);
}

static bool standalone_alias_get(const possible_engine_t* engine, size_t slot,
  ast_t* type, size_t type_hash, ast_t* self, size_t self_hash,
  guard_property_t* out)
{
  pony_assert(slot < POSSIBLE_STANDALONE_SLOTS);

  if(engine->standalone_alias == NULL)
    return false;

  standalone_alias_entry_t key = {slot, type, type_hash,
    (engine->mode == POSSIBLE_MODE_PROPERTY) ? self : NULL,
    (engine->mode == POSSIBLE_MODE_PROPERTY) ? self_hash : 0,
    GUARD_PROPERTY_HOLDS};
  size_t index = HASHMAP_UNKNOWN;
  standalone_alias_entry_t* a = standalone_alias_map_get(
    engine->standalone_alias, &key, &index);

  if(a == NULL)
    return false;

  *out = a->result;
  return true;
}

static void standalone_alias_put(possible_engine_t* engine, size_t slot,
  ast_t* type, size_t type_hash, ast_t* self, size_t self_hash,
  guard_property_t result)
{
  pony_assert(slot < POSSIBLE_STANDALONE_SLOTS);

  if(engine->standalone_alias == NULL)
  {
    engine->standalone_alias = POOL_ALLOC(standalone_alias_map_t);
    standalone_alias_map_init(engine->standalone_alias, 8);
  }

  standalone_alias_entry_t* node = POOL_ALLOC(standalone_alias_entry_t);
  node->slot = slot;
  node->type = ast_dup(type);
  node->type_hash = type_hash;
  node->self = (engine->mode == POSSIBLE_MODE_PROPERTY) ? ast_dup(self) : NULL;
  node->self_hash = (engine->mode == POSSIBLE_MODE_PROPERTY) ? self_hash : 0;
  node->result = result;
  standalone_alias_entry_t* prev = standalone_alias_map_put(
    engine->standalone_alias, node);

  if(prev != NULL)
    standalone_alias_free(prev);
}

static bool typeparamref_is_alias_only(ast_t* type)
{
  return cap_series_empty(type) && !type_starts_with_pending_capset(type) &&
    (ast_id(ast_childidx(type, 2)) == TK_ALIASED);
}

static uint8_t possible_mod_state(const possible_modifier_t* m)
{
  bool has_any = false;
  uint8_t alias_after_any = 0;

  // Walk innermost to outermost matching apply_modifiers_to_type: an outer
  // non-aliased modifier resets to `#any*`, clearing any inner `!` steps.
  for(; m != NULL; m = m->outer)
  {
    if(m->aliased)
    {
      if(alias_after_any < 2)
        alias_after_any++;
    } else {
      has_any = true;
      alias_after_any = 0;
    }
  }

  uint8_t state = (uint8_t)((has_any ? 3 : 0) + alias_after_any);
  pony_assert(state < POSSIBLE_MOD_STATES);
  return state;
}

static uint8_t possible_mod_state_with_tp(const possible_modifier_t* m,
  ast_t* tp_ref)
{
  if(is_plain_typeparamref(tp_ref))
    return possible_mod_state(m);

  possible_modifier_t inner = {typeparamref_is_alias_only(tp_ref), tp_ref, m};
  return possible_mod_state(&inner);
}

static size_t ancestor_tp_depth(const possible_ancestor_t* anc, ast_t* def,
  uint8_t mod_state)
{
  for(; anc != NULL; anc = anc->prev)
  {
    if((anc->kind == TK_TYPEPARAMREF) && (anc->node == def) &&
      (anc->mod_state == mod_state))
      return anc->depth;
  }

  return SIZE_MAX;
}

static size_t ancestor_alias_depth(const possible_ancestor_t* anc, ast_t* ref,
  uint8_t mod_state)
{
  for(; anc != NULL; anc = anc->prev)
  {
    if((anc->kind == TK_TYPEALIASREF) && (anc->mod_state == mod_state) &&
      type_same_tree(anc->node, ref))
      return anc->depth;
  }

  return SIZE_MAX;
}

static bool has_taken_param(const possible_param_t* params, ast_t* def,
  ast_t* ref, ast_t* self, const possible_modifier_t* modifier,
  size_t mod_budget, bool in_isect, bool mod_under_isect, bool compare_self)
{
  for(; params != NULL; params = params->next)
  {
    if((params->def == def) && (params->modifier == modifier) &&
      (params->mod_budget == mod_budget) && (params->in_isect == in_isect) &&
      (params->mod_under_isect == mod_under_isect) &&
      type_same_tree(params->ref, ref) &&
      (!compare_self || type_same_tree(params->self, self)))
      return true;
  }

  return false;
}

static bool has_taken_arrow(const possible_arrow_t* arrows, ast_t* type,
  ast_t* self, const possible_modifier_t* modifier, size_t mod_budget,
  bool in_isect, bool mod_under_isect, bool compare_self)
{
  for(; arrows != NULL; arrows = arrows->next)
  {
    if((arrows->modifier == modifier) && (arrows->mod_budget == mod_budget) &&
      (arrows->in_isect == in_isect) &&
      (arrows->mod_under_isect == mod_under_isect) &&
      type_same_tree(arrows->type, type) &&
      (!compare_self || type_same_tree(arrows->self, self)))
      return true;
  }

  return false;
}

static bool has_taken_alias(const possible_alias_t* aliases, ast_t* type,
  ast_t* self, bool in_constraint, const possible_modifier_t* modifier,
  size_t mod_budget, bool in_isect, bool mod_under_isect, bool compare_self)
{
  for(; aliases != NULL; aliases = aliases->next)
  {
    if((aliases->in_constraint == in_constraint) &&
      (aliases->modifier == modifier) && (aliases->mod_budget == mod_budget) &&
      (aliases->in_isect == in_isect) &&
      (aliases->mod_under_isect == mod_under_isect) &&
      type_same_tree(aliases->type, type) &&
      (!compare_self || type_same_tree(aliases->self, self)))
      return true;
  }

  return false;
}

static bool type_has_active_explicit_cap(ast_t* ref,
  const possible_modifier_t* modifier)
{
  return (modifier == NULL) && !cap_series_ends_in_view(ref) &&
    !cap_series_ends_in_chain(ref) && !is_plain_typeparamref(ref) &&
    !typeparamref_is_alias_only(ref) && (type_cap(ref) != TK_NONE);
}

static bool param_has_active_explicit_cap(const possible_param_t* p)
{
  return type_has_active_explicit_cap(p->ref, p->modifier);
}

static bool all_params_unnarrowed(const possible_param_t* params)
{
  for(; params != NULL; params = params->next)
  {
    if((typeparam_parent(params->def) != NULL) ||
      param_has_active_explicit_cap(params))
      return false;
  }

  return true;
}

static bool has_taken_entry(const possible_taken_t* taken,
  const possible_list_t* entry, bool compare_self)
{
  for(; taken != NULL; taken = taken->next)
  {
    if((taken->entry->modifier == entry->modifier) &&
      type_same_tree(taken->entry->t.type, entry->t.type) &&
      (!compare_self || type_same_tree(taken->entry->t.self, entry->t.self)))
      return true;
  }

  return false;
}

// The entry `list` with the type `type`, and nothing after it.
static possible_list_t in_place_of(possible_list_t* list, ast_t* type)
{
  possible_list_t r = *list;
  r.t.type = type;
  r.next = NULL;
  return r;
}

// As in_place_of, for a member of a union or an intersection.
static possible_list_t member_in_place_of(possible_list_t* list, ast_t* member)
{
  possible_list_t r = in_place_of(list, member);

  if(!r.in_constraint)
    r.t.self = member;

  return r;
}

static possible_list_t member_in_place_of_union(const possible_union_t* u,
  ast_t* member)
{
  possible_list_t r = {{member, u->in_constraint ? u->self : member},
    u->in_constraint, u->modifier, u->ancestors, u->mod_budget, u->in_isect,
    u->mod_under_isect, NULL};
  return r;
}

typedef struct bucket_visit_t
{
  token_id kind;
  ast_t* node;
  const struct bucket_visit_t* prev;
} bucket_visit_t;

static bool bucket_visit_has(const bucket_visit_t* visit, token_id kind,
  ast_t* node)
{
  for(; visit != NULL; visit = visit->prev)
  {
    if(visit->kind != kind)
      continue;

    if((kind == TK_TYPEPARAMREF) ? (visit->node == node) :
      type_same_tree(visit->node, node))
      return true;
  }

  return false;
}

// The innermost modifier that is around both entries, or NULL.
static const possible_modifier_t* common_modifier(const possible_list_t* a,
  const possible_list_t* b)
{
  for(const possible_modifier_t* m = a->modifier; m != NULL; m = m->outer)
  {
    for(const possible_modifier_t* n = b->modifier; n != NULL; n = n->outer)
    {
      if(m == n)
        return m;
    }
  }

  return NULL;
}

static ast_t* apply_modifiers_to_type(ast_t* orig,
  const possible_modifier_t* start, const possible_modifier_t* end,
  const bucket_visit_t* visit, size_t* budget)
{
  if(*budget == 0)
    return NULL;

  (*budget)--;

  switch(ast_id(orig))
  {
    case TK_TUPLETYPE:
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      ast_t* dup = ast_from(orig, ast_id(orig));

      for(ast_t* c = ast_child(orig); c != NULL; c = ast_sibling(c))
      {
        ast_t* child = apply_modifiers_to_type(c, start, end, visit, budget);

        if(child == NULL)
        {
          ast_free_unattached(dup);
          return NULL;
        }

        ast_append(dup, child);
      }

      return dup;
    }

    case TK_TYPEALIASREF:
    {
      if(bucket_visit_has(visit, TK_TYPEALIASREF, orig))
        return NULL;

      ast_t* unfolded = typealias_unfold(orig);

      if(unfolded == NULL)
        return NULL;

      bucket_visit_t next = {TK_TYPEALIASREF, orig, visit};
      ast_t* res = apply_modifiers_to_type(unfolded, start, end, &next, budget);
      ast_free_unattached(unfolded);
      return res;
    }

    case TK_ARROW:
    {
      possible_modifier_t inner = {false, orig, start};
      return apply_modifiers_to_type(ast_childidx(orig, 1), &inner, end, visit,
        budget);
    }

    case TK_NOMINAL:
      break;

    default:
      return NULL;
  }

  token_id cap_id;
  token_id eph_id;

  if(!cap_series_empty(orig) && cap_series_ends_in_view(orig))
  {
    cap_id = TK_CAP_ANY_STAR;
    eph_id = TK_NONE;
  } else {
    cap_id = type_cap(orig);
    eph_id = type_eph(orig);
    cap_aliasing(&cap_id, &eph_id);
  }

  for(const possible_modifier_t* m = start; m != end; m = m->outer)
  {
    if(m->aliased)
    {
      if(eph_id == TK_NONE)
      {
        eph_id = TK_ALIASED;
        cap_aliasing(&cap_id, &eph_id);
      } else {
        // Aliasing an ephemeral capability drops ephemerality; widening to
        // `#any` stays sound for subtyping such as `iso^ <: trn^`.
        cap_id = TK_CAP_ANY;
        eph_id = TK_NONE;
      }
    } else {
      cap_id = TK_CAP_ANY_STAR;
      eph_id = TK_NONE;
    }
  }

  ast_t* type = ast_dup(orig);
  type_replace_cap(type, cap_id);
  ast_setid(ast_childidx(type, 4), eph_id);
  return type;
}

// The type in `entry` with every capability that the modifiers inside `end` can
// give it, or NULL if an inner type cannot be widened safely. The caller frees
// the result if it isn't the type itself.
static ast_t* apply_modifiers(const possible_list_t* entry,
  const possible_modifier_t* end)
{
  if(entry->modifier == end)
    return entry->t.type;

  size_t budget = GUARD_POSSIBLE_WIDEN_BUDGET;
  return apply_modifiers_to_type(entry->t.type, entry->modifier, end, NULL,
    &budget);
}

bool is_concrete_nominal(ast_t* type)
{
  return (ast_id(type) == TK_NOMINAL) &&
    is_concrete_nominal_def((ast_t*)ast_data(type));
}

// Whether `iface` is an interface with a method that the concrete type `type`
// doesn't have.
static bool lacks_interface_method(ast_t* type, ast_t* iface)
{
  if((ast_id(iface) != TK_NOMINAL) || !is_concrete_nominal(type))
    return false;

  ast_t* def = (ast_t*)ast_data(iface);

  if((def == NULL) || (ast_id(def) != TK_INTERFACE))
    return false;

  for(ast_t* m = ast_child(ast_childidx(def, 4)); m != NULL;
    m = ast_sibling(m))
  {
    ast_t* method = (ast_id(m) == TK_METHODGROUP) ? ast_child(m) : m;

    if(((ast_id(method) == TK_FUN) || (ast_id(method) == TK_BE)) &&
      !lookup_has_method(type, ast_name(ast_childidx(method, 1))))
      return true;
  }

  return false;
}

// Whether `trait` is a trait that the concrete type `type` only provides with
// other type arguments, or not at all.
static guard_rel_t never_provides(ast_t* type, ast_t* trait, pass_opt_t* opt)
{
  if((ast_id(trait) != TK_NOMINAL) || !is_concrete_nominal(type))
    return GUARD_REL_NO;

  ast_t* def = (ast_t*)ast_data(trait);

  if((def == NULL) || (ast_id(def) != TK_TRAIT))
    return GUARD_REL_NO;

  if(!entity_provides_def((ast_t*)ast_data(type), def))
    return GUARD_REL_YES;

  if(ast_child(ast_childidx(trait, 2)) == NULL)
    return GUARD_REL_NO;

  subtype_non_monotone_state_t nm = subtype_non_monotone_begin();
  unrefuted_vec_t unrefuted;
  unrefuted_init(&unrefuted);
  refute_cycle_t outside = refute_from_outside(&unrefuted);
  ast_t* list = ast_from(type, TK_PROVIDES);
  subtype_append_provided(type, list, opt);
  guard_rel_t never = GUARD_REL_YES;

  for(ast_t* p = ast_child(list); (never != GUARD_REL_NO) && (p != NULL);
    p = ast_sibling(p))
  {
    if(ast_data(p) != def)
      continue;

    bool indet = false;
    bool diff = typeargs_never_same(p, trait, &indet, &outside, opt);
    guard_rel_t step = diff ? GUARD_REL_YES :
      (indet ? GUARD_REL_INDETERMINATE : GUARD_REL_NO);
    never = guard_rel_and(never, step);
  }

  ast_free_unattached(list);
  unrefuted_free(&unrefuted);
  subtype_non_monotone_end(nm);
  return never;
}

// Whether the compiler can tell that no value has both types.
static guard_rel_t never_both(const possible_list_t* a,
  const possible_list_t* b, pass_opt_t* opt)
{
  ast_t* a_type = a->t.type;
  ast_t* b_type = b->t.type;
  bool a_concrete = is_concrete_nominal(a_type);
  bool b_concrete = is_concrete_nominal(b_type);

  if(a_concrete && b_concrete && (ast_data(a_type) != ast_data(b_type)))
    return GUARD_REL_YES;

  if((a_concrete && (ast_id(b_type) == TK_TUPLETYPE)) ||
    (b_concrete && (ast_id(a_type) == TK_TUPLETYPE)))
    return GUARD_REL_YES;

  if(lacks_interface_method(a_type, b_type) ||
    lacks_interface_method(b_type, a_type))
    return GUARD_REL_YES;

  guard_rel_t res = never_provides(a_type, b_type, opt);

  if(res == GUARD_REL_YES)
    return GUARD_REL_YES;

  res = guard_rel_or(res, never_provides(b_type, a_type, opt));

  if(res == GUARD_REL_YES)
    return GUARD_REL_YES;

  // Leave out the modifiers that are around both types. With
  // B: (T iso & U tag), no type satisfies B, so nothing has the type B!.
  const possible_modifier_t* common = common_modifier(a, b);
  a_type = apply_modifiers(a, common);
  b_type = apply_modifiers(b, common);

  if((a_type == NULL) || (b_type == NULL))
  {
    if((a_type != NULL) && (a_type != a->t.type))
      ast_free_unattached(a_type);

    if((b_type != NULL) && (b_type != b->t.type))
      ast_free_unattached(b_type);

    return res;
  }

  if(a_concrete && !b_concrete)
  {
    res = guard_rel_or(res,
      guard_conjunction_unsatisfiable(&a_type, &b_type, 1, opt));
  } else if(!a_concrete && b_concrete) {
    res = guard_rel_or(res,
      guard_conjunction_unsatisfiable(&b_type, &a_type, 1, opt));
  } else {
    res = guard_rel_or(res,
      guard_conjunction_unsatisfiable(&a_type, &b_type, 1, opt));

    if((res != GUARD_REL_YES) && !type_same_tree(a_type, b_type))
      res = guard_rel_or(res,
        guard_conjunction_unsatisfiable(&b_type, &a_type, 1, opt));
  }

  if(a_type != a->t.type)
    ast_free_unattached(a_type);

  if(b_type != b->t.type)
    ast_free_unattached(b_type);

  return res;
}

static ast_t* with_any_cap_rec(ast_t* type, const bucket_visit_t* visit,
  size_t* budget)
{
  if(*budget == 0)
    return NULL;

  (*budget)--;

  switch(ast_id(type))
  {
    case TK_NOMINAL:
    {
      ast_t* copy = ast_dup(type);
      type_replace_cap(copy, TK_CAP_ANY_STAR);
      ast_setid(ast_childidx(copy, 4), TK_NONE);
      return copy;
    }

    case TK_TYPEALIASREF:
    {
      if(bucket_visit_has(visit, TK_TYPEALIASREF, type))
        return NULL;

      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return NULL;

      bucket_visit_t next = {TK_TYPEALIASREF, type, visit};
      ast_t* copy = with_any_cap_rec(unfolded, &next, budget);
      ast_free_unattached(unfolded);
      return copy;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    {
      ast_t* copy = ast_from(type, ast_id(type));

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        ast_t* member = with_any_cap_rec(child, visit, budget);

        if(member == NULL)
        {
          ast_free_unattached(copy);
          return NULL;
        }

        ast_append(copy, member);
      }

      return copy;
    }

    default:
      return NULL;
  }
}

// A copy of `type` that allows every capability. NULL if `type` has a part
// other than a named type, outside of type arguments, or exceeds the widen
// budget.
static ast_t* with_any_cap(ast_t* type)
{
  size_t budget = GUARD_POSSIBLE_WIDEN_BUDGET;
  return with_any_cap_rec(type, NULL, &budget);
}

// Add the clause that `sub` is a subtype of `sup`, without regard to their
// capabilities. A clause compares capabilities as a constraint does, but a
// method can take a tag where it gets a val. Leaving out a clause can only make
// the check miss something.
static void add_subtype_clause(ast_t* sub, ast_t* sup, guard_parts_t* parts)
{
  if((ast_id(sub) != TK_TYPEPARAMREF) && (ast_id(sub) != TK_NOMINAL))
    return;

  ast_t* any_sup = with_any_cap(sup);
  ast_t* any_sub = (any_sup == NULL) ? with_any_cap(sub) : NULL;

  if((any_sup == NULL) && (any_sub == NULL))
    return;

  ast_vec_push(&parts->subs, (any_sub != NULL) ? any_sub : ast_dup(sub));
  ast_vec_push(&parts->sups, (any_sup != NULL) ? any_sup : ast_dup(sup));
}

// Add the clauses that make each type in the list `a` the same as the one in
// the list `b`. A clause on a type parameter says the most, so this goes into
// tuples and type arguments, but not into those of an interface: one interface
// can be the same type for different type arguments.
static void add_same_types(ast_t* a, ast_t* b, guard_parts_t* parts)
{
  ast_t* a_type = ast_child(a);
  ast_t* b_type = ast_child(b);

  while((a_type != NULL) && (b_type != NULL))
  {
    ast_vec_push(&parts->subs, ast_dup(a_type));
    ast_vec_push(&parts->sups, ast_dup(b_type));
    ast_vec_push(&parts->subs, ast_dup(b_type));
    ast_vec_push(&parts->sups, ast_dup(a_type));

    if((ast_id(a_type) == TK_TUPLETYPE) && (ast_id(b_type) == TK_TUPLETYPE))
      add_same_types(a_type, b_type, parts);
    else if((ast_id(a_type) == TK_NOMINAL) && (ast_id(b_type) == TK_NOMINAL) &&
      (ast_data(a_type) != NULL) && (ast_data(a_type) == ast_data(b_type)) &&
      (ast_id((ast_t*)ast_data(a_type)) != TK_INTERFACE))
      add_same_types(ast_childidx(a_type, 2), ast_childidx(b_type, 2), parts);

    a_type = ast_sibling(a_type);
    b_type = ast_sibling(b_type);
  }
}

// Add the clauses that make the type arguments of `a` and `b` the same. They
// are named types with the same definition.
static void add_same_typeargs(ast_t* a, ast_t* b, guard_parts_t* parts)
{
  add_same_types(ast_childidx(a, 2), ast_childidx(b, 2), parts);
}

// Add what has to hold for the parameters and the results if the concrete type
// `type` has the methods of the interface `iface`.
static void add_interface_clauses(ast_t* type, ast_t* iface,
  guard_parts_t* parts, pass_opt_t* opt)
{
  ast_t* members = ast_childidx((ast_t*)ast_data(iface), 4);

  for(ast_t* m = ast_child(members); m != NULL; m = ast_sibling(m))
  {
    if((ast_id(m) != TK_FUN) && (ast_id(m) != TK_BE))
      continue;

    const char* name = ast_name(ast_childidx(m, 1));
    deferred_reification_t* sub = lookup_try(opt, NULL, type, name, true);
    deferred_reification_t* super = lookup_try(opt, NULL, iface, name, true);

    if((sub != NULL) && (super != NULL) &&
      ((ast_id(sub->ast) == TK_FUN) || (ast_id(sub->ast) == TK_BE)) &&
      (ast_id(ast_parent(sub->ast)) != TK_METHODGROUP) &&
      (ast_id(ast_childidx(sub->ast, 2)) == TK_NONE) &&
      (ast_id(ast_childidx(super->ast, 2)) == TK_NONE))
    {
      ast_t* sub_fun = deferred_reify_method_def(sub, sub->ast, opt);
      ast_t* super_fun = deferred_reify_method_def(super, super->ast, opt);
      ast_t* sub_param = ast_child(ast_childidx(sub_fun, 3));
      ast_t* super_param = ast_child(ast_childidx(super_fun, 3));

      while((sub_param != NULL) && (super_param != NULL))
      {
        add_subtype_clause(ast_childidx(super_param, 1),
          ast_childidx(sub_param, 1), parts);
        sub_param = ast_sibling(sub_param);
        super_param = ast_sibling(super_param);
      }

      add_subtype_clause(ast_childidx(sub_fun, 4), ast_childidx(super_fun, 4),
        parts);
      ast_free_unattached(sub_fun);
      ast_free_unattached(super_fun);
    }

    deferred_reify_free(sub);
    deferred_reify_free(super);
  }
}

// Add what has to hold for a value of the concrete type `type` that also has
// the type `other`.
static void add_other_type_clauses(ast_t* type, ast_t* other,
  guard_parts_t* parts, pass_opt_t* opt)
{
  ast_t* def = (ast_t*)ast_data(other);

  if(def == NULL)
    return;

  if(def == (ast_t*)ast_data(type))
  {
    add_same_typeargs(type, other, parts);
    return;
  }

  if(ast_id(def) == TK_INTERFACE)
  {
    add_interface_clauses(type, other, parts, opt);
    return;
  }

  if(ast_child(ast_childidx(other, 2)) == NULL)
    return;

  ast_t* list = ast_from(type, TK_PROVIDES);
  subtype_append_provided(type, list, opt);
  ast_t* provided = NULL;
  size_t count = 0;

  for(ast_t* p = ast_child(list); p != NULL; p = ast_sibling(p))
  {
    if(ast_data(p) == def)
    {
      provided = p;
      count++;
    }
  }

  // If there are more, the value only needs one of them to fit.
  if(count == 1)
    add_same_typeargs(provided, other, parts);

  ast_free_unattached(list);
}

static bool has_same_nominal(const ast_vec_t* vec, ast_t* type)
{
  for(size_t i = 0; i < vec->count; i++)
  {
    if(type_assume_same(vec->items[i], type, true))
      return true;
  }

  return false;
}

static bool type_mentions_tp_root(ast_t* type, ast_t* root)
{
  if((type == NULL) || (root == NULL))
    return false;

  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(type);
    return (def != NULL) && (typeparam_root(def) == root);
  }

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
  {
    if(type_mentions_tp_root(c, root))
      return true;
  }

  return false;
}

static bool vec_mentions_tp_root(const ast_vec_t* vec, ast_t* root)
{
  for(size_t i = 0; i < vec->count; i++)
  {
    if(type_mentions_tp_root(vec->items[i], root))
      return true;
  }

  return false;
}

static int expand_cap_members(token_id cap, token_id eph,
  cap_member_t out[CAP_MEMBERS_MAX])
{
  cap_aliasing(&cap, &eph);

  if(is_cap_star(cap) && (eph != TK_NONE))
    cap = cap_star_plain(cap);

  int count = cap_members(cap, eph, out);

  for(int i = 0; i < count; i++)
    cap_aliasing(&out[i].cap, &out[i].eph);

  return count;
}

static bool cap_members_accept(token_id sub_cap, token_id sub_eph,
  const cap_member_t* members, int count)
{
  for(int i = 0; i < count; i++)
  {
    if(is_cap_sub_cap(sub_cap, sub_eph, members[i].cap, members[i].eph))
      return true;
  }

  return false;
}

// Whether an explicit capability on `p->ref` (not wrapped in an outer
// modifier) rules out every value on `so_far` without expanding `p->def`'s
// union constraint. Only primitives (always `val`) and actors (never `iso`,
// `trn`, `val`, `iso^`, or `trn^`) are refuted here; classes and structs can
// satisfy incompatible capabilities simultaneously via `iso^` or `trn^`.
static bool param_cap_refutes_branch(const possible_param_t* p,
  const ast_vec_t* concretes)
{
  if(!param_has_active_explicit_cap(p))
    return false;

  cap_member_t p_members[CAP_MEMBERS_MAX];
  int p_count = expand_cap_members(type_cap(p->ref), type_eph(p->ref),
    p_members);

  if(p_count == 0)
    return false;

  for(size_t i = 0; i < concretes->count; i++)
  {
    ast_t* def = (ast_t*)ast_data(concretes->items[i]);

    if(def == NULL)
      continue;

    if((ast_id(def) == TK_PRIMITIVE) &&
      !cap_members_accept(TK_VAL, TK_NONE, p_members, p_count))
      return true;

    // Inside an actor's own methods, `this` can be `ref` or `box` (and
    // `ref <: box <: tag`), so an actor is only ruled out by capabilities that
    // exclude `ref` (i.e. `iso`, `trn`, `val`, `iso^`, `trn^`).
    if((ast_id(def) == TK_ACTOR) &&
      !cap_members_accept(TK_REF, TK_NONE, p_members, p_count))
      return true;
  }

  return false;
}

// Whether the compiler can tell that no type arguments let a value have all the
// types in `so_far`. never_both compares only two types.
static guard_rel_t never_all_ex(const possible_result_t* so_far,
  bool include_params, size_t* param_dep_depth, pass_opt_t* opt)
{
  if(param_dep_depth != NULL)
    *param_dep_depth = SIZE_MAX;

  const possible_param_t* params = include_params ? so_far->params : NULL;

  if((so_far->taken == NULL) ||
    ((so_far->taken->next == NULL) && (params == NULL)))
    return GUARD_REL_NO;

  ast_vec_t concretes;
  ast_vec_init(&concretes);

  for(const possible_taken_t* t = so_far->taken; t != NULL; t = t->next)
  {
    ast_t* ty = t->entry->t.type;

    if(is_concrete_nominal(ty) && !has_same_nominal(&concretes, ty))
      ast_vec_push(&concretes, ty);
  }

  if(concretes.count == 0)
  {
    ast_vec_free(&concretes);
    return GUARD_REL_NO;
  }

  // Active explicit-cap params already disable caching at and below `p`
  // (`all_params_unnarrowed` / `has_explicit_cap`), and frames above `p` have
  // `cur_depth < p->anc_depth`, so leaving `*param_dep_depth` untouched skips
  // a redundant `without_params` pass.
  for(const possible_param_t* p = params; p != NULL; p = p->next)
  {
    if(param_cap_refutes_branch(p, &concretes))
    {
      ast_vec_free(&concretes);
      return GUARD_REL_YES;
    }
  }

  ast_vec_t others;
  ast_vec_init(&others);

  for(const possible_taken_t* t = so_far->taken; t != NULL; t = t->next)
  {
    ast_t* ty = t->entry->t.type;

    if((ast_id(ty) == TK_NOMINAL) && !is_concrete_nominal(ty) &&
      !has_same_nominal(&others, ty))
      ast_vec_push(&others, ty);
  }

  guard_parts_t parts;
  guard_parts_init(&parts);

  // Collect clauses against every distinct concrete member on the branch so
  // the result does not depend on which concrete member was taken first.
  for(size_t i = 0; i < concretes.count; i++)
  {
    ast_t* type = concretes.items[i];

    for(size_t j = i + 1; j < concretes.count; j++)
      add_other_type_clauses(type, concretes.items[j], &parts, opt);

    for(size_t j = 0; j < others.count; j++)
      add_other_type_clauses(type, others.items[j], &parts, opt);
  }

  ast_vec_t param_defs;
  ast_vec_init(&param_defs);
  size_t min_used_depth = SIZE_MAX;

  // Only include an outer type parameter when it is narrowed (carrying extra
  // declared bounds outside the narrowing) or referenced by a collected
  // branch clause in `parts`. An unnarrowed outer parameter with no cross-type
  // clause in `parts` already has its current-branch constraint expanded onto
  // `so_far->taken`, and explicit cap modifiers are checked above.
  for(const possible_param_t* p = params; p != NULL; p = p->next)
  {
    pony_assert(p->def != NULL);
    ast_t* root = typeparam_root(p->def);

    if((typeparam_parent(p->def) == NULL) &&
      !vec_mentions_tp_root(&parts.subs, root) &&
      !vec_mentions_tp_root(&parts.sups, root))
      continue;

    if(p->anc_depth < min_used_depth)
      min_used_depth = p->anc_depth;

    ast_t* def = declared_typeparam(p->ref);
    bool seen = false;

    for(size_t i = 0; i < param_defs.count; i++)
    {
      if(param_defs.items[i] == def)
      {
        seen = true;
        break;
      }
    }

    if(!seen)
      ast_vec_push(&param_defs, def);
  }

  for(size_t i = 0; i < concretes.count; i++)
  {
    ast_t* type = concretes.items[i];

    // The type argument can be a union that has more types than `type`. So
    // `type` is on the left.
    for(size_t j = 0; j < param_defs.count; j++)
    {
      ast_t* any_type = with_any_cap(type);

      if(any_type != NULL)
      {
        ast_vec_push(&parts.subs, any_type);
        ast_vec_push(&parts.sups,
          typeparam_plain_ref(param_defs.items[j], opt));

        if((param_dep_depth != NULL) && (min_used_depth < *param_dep_depth))
          *param_dep_depth = min_used_depth;
      }
    }
  }

  ast_vec_free(&concretes);
  ast_vec_free(&others);
  ast_vec_free(&param_defs);

  if(parts.subs.count == 0)
  {
    guard_parts_free(&parts);
    return GUARD_REL_NO;
  }

  guard_rel_t never = parts_rule_each_other_out_3val(parts.subs.items,
    parts.sups.items, parts.subs.count, NULL, false, false, opt);
  guard_parts_free(&parts);
  return never;
}

typedef struct bucket_memo_t
{
  ast_vec_t tp_done;
  alias_memo_t* alias_done;
} bucket_memo_t;

static void bucket_memo_init(bucket_memo_t* memo)
{
  ast_vec_init(&memo->tp_done);
  memo->alias_done = NULL;
}

static void bucket_memo_free(bucket_memo_t* memo)
{
  ast_vec_free(&memo->tp_done);
  alias_memo_free(memo->alias_done);
}

static bool arm_is_purely_abstract(ast_t* m, const bucket_visit_t* visit,
  bucket_memo_t memo[2], bool in_param_alias)
{
  size_t slot = in_param_alias ? 1 : 0;

  switch(ast_id(m))
  {
    case TK_NOMINAL:
    {
      if(is_bare_cap_set(m))
        return true;

      ast_t* def = (ast_t*)ast_data(m);
      return (def != NULL) && !is_concrete_nominal(m) && !is_bare_nominal(m);
    }

    case TK_ARROW:
      return arm_is_purely_abstract(ast_childidx(m, 1), visit, memo,
        in_param_alias);

    case TK_TYPEALIASREF:
    {
      bool is_param = ast_child(ast_childidx(m, 1)) != NULL;

      if(is_param && in_param_alias)
        return false;

      const void* dummy = NULL;

      if(alias_memo_get(memo[slot].alias_done, m, &dummy))
        return true;

      if(bucket_visit_has(visit, TK_TYPEALIASREF, m))
        return false;

      ast_t* unfolded = typealias_unfold(m);

      if(unfolded == NULL)
        return false;

      bucket_visit_t next = {TK_TYPEALIASREF, m, visit};
      bool ok = arm_is_purely_abstract(unfolded, &next, memo,
        in_param_alias || is_param);
      ast_free_unattached(unfolded);

      if(ok)
        alias_memo_add(&memo[slot].alias_done, m, NULL);

      return ok;
    }

    case TK_TYPEPARAMREF:
    {
      ast_t* def = (ast_t*)ast_data(m);

      if((def == NULL) || (typeparam_constraint(m) == NULL))
        return false;

      if(ast_vec_has(&memo[slot].tp_done, def))
        return true;

      if(bucket_visit_has(visit, TK_TYPEPARAMREF, def))
        return false;

      bucket_visit_t next = {TK_TYPEPARAMREF, def, visit};
      bool ok = arm_is_purely_abstract(ast_childidx(def, 1), &next, memo,
        in_param_alias);

      if(ok)
        ast_vec_push(&memo[slot].tp_done, def);

      return ok;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      if(ast_child(m) == NULL)
        return false;

      for(ast_t* c = ast_child(m); c != NULL; c = ast_sibling(c))
      {
        if(!arm_is_purely_abstract(c, visit, memo, in_param_alias))
          return false;
      }

      return true;
    }

    default:
      return false;
  }
}

static bool arm_is_concrete_nominal(ast_t* m, const bucket_visit_t* visit,
  bool in_param_alias)
{
  switch(ast_id(m))
  {
    case TK_NOMINAL:
      return is_concrete_nominal(m);

    case TK_ARROW:
      return arm_is_concrete_nominal(ast_childidx(m, 1), visit,
        in_param_alias);

    case TK_TYPEALIASREF:
    {
      bool is_param = ast_child(ast_childidx(m, 1)) != NULL;

      if(is_param && in_param_alias)
        return false;

      if(bucket_visit_has(visit, TK_TYPEALIASREF, m))
        return false;

      ast_t* unfolded = typealias_unfold(m);

      if(unfolded == NULL)
        return false;

      bucket_visit_t next = {TK_TYPEALIASREF, m, visit};
      bool ok = arm_is_concrete_nominal(unfolded, &next,
        in_param_alias || is_param);
      ast_free_unattached(unfolded);
      return ok;
    }

    default:
      return false;
  }
}

static bool arm_is_relevant(const guard_possible_check_t* check, ast_t* m,
  const bucket_visit_t* visit, bucket_memo_t memo[2], bool in_param_alias,
  bool* hit_cycle)
{
  size_t slot = in_param_alias ? 1 : 0;

  switch(ast_id(m))
  {
    case TK_NOMINAL:
      return !is_bare_cap_set(m) && check->relevant(m, check->arg);

    case TK_ARROW:
      return arm_is_relevant(check, ast_childidx(m, 1), visit, memo,
        in_param_alias, hit_cycle);

    case TK_TYPEALIASREF:
    {
      bool is_param = ast_child(ast_childidx(m, 1)) != NULL;

      if(is_param && in_param_alias)
        return true;

      const void* dummy = NULL;

      if(alias_memo_get(memo[slot].alias_done, m, &dummy))
        return false;

      if(bucket_visit_has(visit, TK_TYPEALIASREF, m))
      {
        *hit_cycle = true;
        return false;
      }

      ast_t* unfolded = typealias_unfold(m);

      if(unfolded == NULL)
        return false;

      bucket_visit_t next = {TK_TYPEALIASREF, m, visit};
      bool sub_cycle = false;
      bool rel = arm_is_relevant(check, unfolded, &next, memo,
        in_param_alias || is_param, &sub_cycle);
      ast_free_unattached(unfolded);
      *hit_cycle |= sub_cycle;

      if(!rel && !sub_cycle)
        alias_memo_add(&memo[slot].alias_done, m, NULL);

      return rel;
    }

    case TK_TYPEPARAMREF:
    {
      ast_t* def = (ast_t*)ast_data(m);

      if((def == NULL) || (typeparam_constraint(m) == NULL))
        return false;

      if(ast_vec_has(&memo[slot].tp_done, def))
        return false;

      if(bucket_visit_has(visit, TK_TYPEPARAMREF, def))
      {
        *hit_cycle = true;
        return false;
      }

      bucket_visit_t next = {TK_TYPEPARAMREF, def, visit};
      bool sub_cycle = false;
      bool rel = arm_is_relevant(check, ast_childidx(def, 1), &next, memo,
        in_param_alias, &sub_cycle);
      *hit_cycle |= sub_cycle;

      if(!rel && !sub_cycle)
        ast_vec_push(&memo[slot].tp_done, def);

      return rel;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      for(ast_t* c = ast_child(m); c != NULL; c = ast_sibling(c))
      {
        if(arm_is_relevant(check, c, visit, memo, in_param_alias, hit_cycle))
          return true;
      }

      return false;
    }

    default:
      return false;
  }
}

static possible_order_t classify_union_bucket(
  const guard_possible_check_t* check, const ast_vec_t* arms)
{
  bool all_concrete = arms->count > 0;
  bool all_abstract = arms->count > 0;
  bucket_memo_t abs_memo[2];
  bucket_memo_init(&abs_memo[0]);
  bucket_memo_init(&abs_memo[1]);

  for(size_t i = 0; (all_concrete || all_abstract) && (i < arms->count); i++)
  {
    if(all_concrete)
    {
      if(arm_is_concrete_nominal(arms->items[i], NULL, false))
      {
        all_abstract = false;
        continue;
      }

      all_concrete = false;
    }

    if(all_abstract &&
      !arm_is_purely_abstract(arms->items[i], NULL, abs_memo, false))
      all_abstract = false;
  }

  bucket_memo_free(&abs_memo[0]);
  bucket_memo_free(&abs_memo[1]);

  if(all_concrete)
    return POSSIBLE_ALL_CONCRETE;

  if(!all_abstract)
    return POSSIBLE_CONCRETE;

  if((check != NULL) && (check->relevant != NULL))
  {
    bucket_memo_t rel_memo[2];
    bucket_memo_init(&rel_memo[0]);
    bucket_memo_init(&rel_memo[1]);

    for(size_t i = 0; i < arms->count; i++)
    {
      bool hit_cycle = false;

      if(arm_is_relevant(check, arms->items[i], NULL, rel_memo, false,
        &hit_cycle))
      {
        bucket_memo_free(&rel_memo[0]);
        bucket_memo_free(&rel_memo[1]);
        return POSSIBLE_RELEVANT;
      }
    }

    bucket_memo_free(&rel_memo[0]);
    bucket_memo_free(&rel_memo[1]);
  }

  return POSSIBLE_IRRELEVANT;
}

typedef enum canon_frame_kind_t
{
  CANON_FRAME_LAMBDA,
  CANON_FRAME_TP
} canon_frame_kind_t;

typedef struct canon_memo_entry_t
{
  ast_t* def;
  uint8_t kind_tag;
  size_t lam_depth;
  size_t tp_depth;
  size_t other_outer_depth;
  ast_t** cycle_defs;
  size_t cycle_def_count;
  char digest[33];
} canon_memo_entry_t;

static size_t canon_memo_hash(canon_memo_entry_t* e)
{
  size_t h = ponyint_hash_ptr(e->def);
  h = ponyint_hash_size(h ^ ((size_t)e->kind_tag * 1315423911u));
  h = ponyint_hash_size(h ^ (e->lam_depth * 2654435761u));
  return ponyint_hash_size(h ^ e->tp_depth);
}

static bool canon_memo_cmp(canon_memo_entry_t* a, canon_memo_entry_t* b)
{
  return (a->def == b->def) && (a->kind_tag == b->kind_tag) &&
    (a->lam_depth == b->lam_depth) && (a->tp_depth == b->tp_depth);
}

static void canon_memo_entry_free(canon_memo_entry_t* e)
{
  if(e->cycle_defs != NULL)
    ponyint_pool_free_size(e->cycle_def_count * sizeof(ast_t*), e->cycle_defs);

  POOL_FREE(canon_memo_entry_t, e);
}

DECLARE_HASHMAP(canon_memo_map, canon_memo_map_t, canon_memo_entry_t);
DEFINE_HASHMAP(canon_memo_map, canon_memo_map_t, canon_memo_entry_t,
  canon_memo_hash, canon_memo_cmp, canon_memo_entry_free);

typedef struct canon_frame_t
{
  canon_frame_kind_t kind;
  ast_t* def;
  size_t depth;
  size_t lam_depth;
  size_t tp_depth;
  size_t max_outer;
  size_t max_outer_lam;
  size_t max_outer_tp;
  ast_vec_t cycle_defs;
  canon_memo_map_t* scoped_memo;
  struct canon_frame_t* prev;
} canon_frame_t;

typedef struct canon_key_ctx_t
{
  canon_frame_t* frames;
  canon_memo_map_t** memo;
  bool strict_identity;
  bool may_collide;
  pass_opt_t* opt;
} canon_key_ctx_t;

static void canon_memo_free(canon_memo_map_t* map)
{
  if(map != NULL)
  {
    canon_memo_map_destroy(map);
    POOL_FREE(canon_memo_map_t, map);
  }
}

static void ast_vec_add_unique(ast_vec_t* dst, ast_t* item)
{
  if(!ast_vec_has(dst, item))
    ast_vec_push(dst, item);
}

static bool canon_cycle_conflicts(ast_t* const* cycle_defs, size_t count,
  const canon_frame_t* top, const canon_frame_t* stop)
{
  if(count == 0)
    return false;

  for(const canon_frame_t* cur = top; (cur != NULL) && (cur != stop);
    cur = cur->prev)
  {
    for(size_t i = 0; i < count; i++)
    {
      if(cycle_defs[i] == cur->def)
        return true;
    }
  }

  return false;
}

static bool canon_memo_get(canon_memo_map_t* map, ast_t* def, uint8_t kind_tag,
  size_t lam_depth, size_t tp_depth, const canon_frame_t* top,
  const canon_frame_t* stop, const char** digest_out, size_t* other_outer_out)
{
  if(map == NULL)
    return false;

  canon_memo_entry_t key;
  memset(&key, 0, sizeof(key));
  key.def = def;
  key.kind_tag = kind_tag;
  key.lam_depth = lam_depth;
  key.tp_depth = tp_depth;
  size_t index = HASHMAP_UNKNOWN;
  canon_memo_entry_t* e = canon_memo_map_get(map, &key, &index);

  if((e == NULL) || canon_cycle_conflicts(e->cycle_defs, e->cycle_def_count,
    top, stop))
    return false;

  *digest_out = e->digest;
  *other_outer_out = e->other_outer_depth;
  return true;
}

static void canon_memo_put(canon_memo_map_t** map_ptr, ast_t* def,
  uint8_t kind_tag, size_t lam_depth, size_t tp_depth,
  size_t other_outer_depth, const ast_vec_t* cycle_defs,
  const char digest[33])
{
  if(*map_ptr == NULL)
  {
    *map_ptr = POOL_ALLOC(canon_memo_map_t);
    canon_memo_map_init(*map_ptr, 8);
  }

  canon_memo_entry_t* node = POOL_ALLOC(canon_memo_entry_t);
  node->def = def;
  node->kind_tag = kind_tag;
  node->lam_depth = lam_depth;
  node->tp_depth = tp_depth;
  node->other_outer_depth = other_outer_depth;
  node->cycle_def_count = cycle_defs->count;

  if(cycle_defs->count > 0)
  {
    size_t sz = cycle_defs->count * sizeof(ast_t*);
    node->cycle_defs = (ast_t**)ponyint_pool_alloc_size(sz);
    memcpy(node->cycle_defs, cycle_defs->items, sz);
  } else {
    node->cycle_defs = NULL;
  }

  memcpy(node->digest, digest, 33);
  canon_memo_entry_t* prev = canon_memo_map_put(*map_ptr, node);

  if(prev != NULL)
    canon_memo_entry_free(prev);
}

static void canon_mark_dep(canon_key_ctx_t* ctx, canon_frame_t* target)
{
  for(canon_frame_t* f = ctx->frames; (f != NULL) && (f != target);
    f = f->prev)
  {
    if(target->depth > f->max_outer)
      f->max_outer = target->depth;

    if((target->kind == CANON_FRAME_LAMBDA) &&
      (target->depth > f->max_outer_lam))
      f->max_outer_lam = target->depth;
    else if((target->kind == CANON_FRAME_TP) &&
      (target->depth > f->max_outer_tp))
      f->max_outer_tp = target->depth;
  }
}

static canon_frame_t* canon_frame_at_depth(canon_frame_t* start, size_t depth)
{
  for(canon_frame_t* f = start; f != NULL; f = f->prev)
  {
    if(f->depth == depth)
      return f;
  }

  return NULL;
}

static bool canon_memo_lookup(canon_key_ctx_t* ctx, ast_t* def,
  uint8_t kind_tag, size_t cur_lam_depth, size_t cur_tp_depth,
  const char** digest_out)
{
  pony_assert(ctx->memo != NULL);
  size_t other_outer = 0;

  if(canon_memo_get(*ctx->memo, def, kind_tag, 0, 0, ctx->frames, NULL,
    digest_out, &other_outer))
    return true;

  for(canon_frame_t* f = ctx->frames; f != NULL; f = f->prev)
  {
    if(f->scoped_memo == NULL)
      continue;

    bool hit = false;

    if(f->kind == CANON_FRAME_LAMBDA)
    {
      hit = canon_memo_get(f->scoped_memo, def, kind_tag, cur_lam_depth, 0,
        ctx->frames, f, digest_out, &other_outer);

      if(!hit && (cur_tp_depth > 0))
        hit = canon_memo_get(f->scoped_memo, def, kind_tag, cur_lam_depth,
          cur_tp_depth, ctx->frames, f, digest_out, &other_outer);
    } else {
      hit = canon_memo_get(f->scoped_memo, def, kind_tag, 0, cur_tp_depth,
        ctx->frames, f, digest_out, &other_outer);

      if(!hit && (cur_lam_depth > 0))
        hit = canon_memo_get(f->scoped_memo, def, kind_tag, cur_lam_depth,
          cur_tp_depth, ctx->frames, f, digest_out, &other_outer);
    }

    if(hit)
    {
      canon_mark_dep(ctx, f);

      if(other_outer > 0)
      {
        canon_frame_t* anc = canon_frame_at_depth(f->prev, other_outer);

        if(anc != NULL)
          canon_mark_dep(ctx, anc);
      }

      return true;
    }
  }

  return false;
}

static void canon_memo_store(canon_key_ctx_t* ctx, const canon_frame_t* frame,
  uint8_t kind_tag, size_t cur_lam_depth, size_t cur_tp_depth,
  const char digest[33])
{
  if(frame->max_outer == 0)
  {
    canon_memo_put(ctx->memo, frame->def, kind_tag, 0, 0, 0,
      &frame->cycle_defs, digest);
    return;
  }

  canon_frame_t* owner = canon_frame_at_depth(ctx->frames, frame->max_outer);

  if(owner == NULL)
    return;

  ast_vec_add_unique(&owner->cycle_defs, frame->def);

  for(size_t i = 0; i < frame->cycle_defs.count; i++)
    ast_vec_add_unique(&owner->cycle_defs, frame->cycle_defs.items[i]);

  size_t ld = (frame->max_outer_lam > 0) ? cur_lam_depth : 0;
  size_t td = (frame->max_outer_tp > 0) ? cur_tp_depth : 0;
  size_t other_outer = (owner->kind == CANON_FRAME_LAMBDA) ?
    frame->max_outer_tp : frame->max_outer_lam;
  canon_memo_put(&owner->scoped_memo, frame->def, kind_tag, ld, td,
    other_outer, &frame->cycle_defs, digest);
}

static void fnv1a_mix(uint64_t* h, const void* data, size_t len)
{
  const uint8_t* p = (const uint8_t*)data;

  for(size_t i = 0; i < len; i++)
  {
    *h ^= (uint64_t)p[i];
    *h *= 1099511628211ULL;
  }
}

static void fnv1a_mix_u32_le(uint64_t* h, uint32_t v)
{
  uint8_t b[4] = {(uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16),
    (uint8_t)(v >> 24)};
  fnv1a_mix(h, b, sizeof(b));
}

static void fnv1a_mix_u64_le(uint64_t* h, uint64_t v)
{
  uint8_t b[8] = {(uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16),
    (uint8_t)(v >> 24), (uint8_t)(v >> 32), (uint8_t)(v >> 40),
    (uint8_t)(v >> 48), (uint8_t)(v >> 56)};
  fnv1a_mix(h, b, sizeof(b));
}

static void fnv1a_128_digest(const char* s, size_t len, char out[33])
{
  uint64_t h1 = 14695981039346656037ULL;
  uint64_t h2 = 0x9e3779b97f4a7c15ULL;

  for(size_t i = 0; i < len; i++)
  {
    uint8_t b = (uint8_t)s[i];
    h1 ^= (uint64_t)b;
    h1 *= 1099511628211ULL;
    h2 ^= (uint64_t)(b ^ 0x5a);
    h2 *= 1099511628211ULL;
  }

  snprintf(out, 33, "%016" PRIx64 "%016" PRIx64, h1, h2);
}

static void hash_ast_body(ast_t* node, uint64_t* h)
{
  fnv1a_mix_u32_le(h, (uint32_t)ast_id(node));

  switch(ast_id(node))
  {
    case TK_ID:
    {
      const char* s = ast_name(node);

      if(s != NULL)
      {
        if(s[0] == '$')
          fnv1a_mix(h, "$HYG", 5);
        else
          fnv1a_mix(h, s, strlen(s) + 1);
      }
      break;
    }

    case TK_STRING:
    {
      const char* s = ast_name(node);
      size_t len = (s != NULL) ? ast_name_len(node) : 0;
      fnv1a_mix_u64_le(h, (uint64_t)len);

      if(len > 0)
        fnv1a_mix(h, s, len);

      break;
    }

    case TK_INT:
    {
      lexint_t* v = ast_int(node);
      fnv1a_mix_u64_le(h, v->low);
      fnv1a_mix_u64_le(h, v->high);
      break;
    }

    case TK_FLOAT:
    {
      double d = ast_float(node);
      uint64_t bits = 0;
      memcpy(&bits, &d, sizeof(bits));
      fnv1a_mix_u64_le(h, bits);
      break;
    }

    default: {}
  }

  for(ast_t* c = ast_child(node); c != NULL; c = ast_sibling(c))
    hash_ast_body(c, h);

  uint8_t end_mark = 0xff;
  fnv1a_mix(h, &end_mark, 1);
}

static int compare_cstr_ptrs(const void* a, const void* b)
{
  return strcmp(*(const char* const*)a, *(const char* const*)b);
}

static void print_normalized_module(printbuf_t* buf, ast_t* node)
{
  ast_t* module = ast_nearest(node, TK_MODULE);

  if(module == NULL)
  {
    printbuf(buf, "$NOMOD");
    return;
  }

  size_t load_idx = module_load_index(module);

  if(load_idx == 0)
  {
    printbuf(buf, "$BUILTIN");
    return;
  }

  if(load_idx == 1)
  {
    printbuf(buf, "$MAIN");
    return;
  }

  const char* qname = module_qualified_name(module);

  if(qname == NULL)
  {
    printbuf(buf, "$NOMOD");
    return;
  }

  // Strip the main package's directory basename prefix when present so
  // relative sub-packages stay independent of the checkout directory name.
  ast_t* prog = ast_parent(module);

  if((prog != NULL) && (ast_id(prog) == TK_PROGRAM))
  {
    ast_t* main_mod = NULL;

    for(ast_t* m = ast_child(prog); m != NULL; m = ast_sibling(m))
    {
      if((ast_id(m) == TK_MODULE) && (module_load_index(m) == 1))
      {
        main_mod = m;
        break;
      }
    }

    if(main_mod != NULL)
    {
      const char* main_q = module_qualified_name(main_mod);

      if(main_q != NULL)
      {
        size_t main_len = strlen(main_q);

        if((main_len > 0) && (strncmp(qname, main_q, main_len) == 0) &&
          ((qname[main_len] == '/') || (qname[main_len] == '\\')))
        {
          printbuf(buf, "$MAIN");
          qname += main_len;
        }
      }
    }
  }

  size_t start = buf->offset;
  printbuf(buf, "%s", qname);

  for(size_t i = start; i < buf->offset; i++)
  {
    if(buf->m[i] == '\\')
      buf->m[i] = '/';
  }

  printbuf(buf, ":%zu", load_idx);
}

static void canonical_type_key(ast_t* type, printbuf_t* buf,
  canon_key_ctx_t* ctx);

static void canonical_cap_key(ast_t* type, printbuf_t* buf)
{
  printbuf(buf, ":%d:%d:%d:%d:%d:%d", (int)type_is_instance(type),
    (ast_id(type) == TK_TYPEPARAMREF) ?
      (type_starts_with_pending_capset(type) ? 1 : 0) : 0,
    (int)type_cap(type), (int)type_eph(type), (int)type_start_cap(type),
    (int)type_start_eph(type));
  ast_t* cap = (ast_id(type) == TK_NOMINAL) ? ast_childidx(type, 3) :
    ast_childidx(type, 1);

  for(ast_t* e = ast_child(cap); e != NULL; e = ast_sibling(e))
  {
    char ebuf[128];
    cap_entry_snprint(ebuf, sizeof(ebuf), e);
    printbuf(buf, "/%s", ebuf);
  }
}

static void canonical_anon_entity_key(ast_t* def, ast_t* nominal,
  ast_t* typeargs, bool bare, printbuf_t* buf, canon_key_ctx_t* ctx);

static bool is_anon_entity_def(ast_t* def)
{
  if(def == NULL)
    return false;

  switch(ast_id(def))
  {
    case TK_INTERFACE:
    case TK_CLASS:
    case TK_PRIMITIVE:
    case TK_ACTOR:
    case TK_STRUCT:
    {
      const char* name = ast_name(ast_child(def));
      return (name != NULL) && (name[0] == '$');
    }

    default:
      return false;
  }
}

static bool is_pure_anon_interface(ast_t* def)
{
  if((def == NULL) || (ast_id(def) != TK_INTERFACE) || !is_anon_entity_def(def))
    return false;

  ast_t* members = ast_childidx(def, 4);

  if(members == NULL)
    return true;

  for(ast_t* m = ast_child(members); m != NULL; m = ast_sibling(m))
  {
    if(ast_id(m) == TK_METHODGROUP)
    {
      for(ast_t* item = ast_child(m); item != NULL; item = ast_sibling(item))
      {
        ast_t* body = ast_childidx(item, 7);

        if((body != NULL) && (ast_id(body) != TK_NONE))
          return false;
      }
    } else if((ast_id(m) == TK_FUN) || (ast_id(m) == TK_BE) ||
      (ast_id(m) == TK_NEW)) {
      ast_t* body = ast_childidx(m, 7);

      if((body != NULL) && (ast_id(body) != TK_NONE))
        return false;
    } else {
      return false;
    }
  }

  return true;
}

static void print_entity_owner_identity(printbuf_t* buf, ast_t* node,
  canon_key_ctx_t* ctx)
{
  for(ast_t* p = node; p != NULL; p = ast_parent(p))
  {
    switch(ast_id(p))
    {
      case TK_FUN:
      case TK_BE:
      case TK_NEW:
      {
        ast_t* method_name = ast_childidx(p, 1);
        ast_t* parent = ast_parent(p);
        print_entity_owner_identity(buf, parent, ctx);
        printbuf(buf, ".%s",
          (method_name != NULL) ? ast_name(method_name) : "");

        if((parent != NULL) && (ast_id(parent) == TK_METHODGROUP))
          printbuf(buf, ":%zu", ast_index(p));

        return;
      }

      case TK_CLASS:
      case TK_ACTOR:
      case TK_PRIMITIVE:
      case TK_STRUCT:
      case TK_TRAIT:
      case TK_INTERFACE:
      case TK_TYPE:
      {
        if(is_anon_entity_def(p))
        {
          canonical_anon_entity_key(p, NULL, NULL, is_bare_def(p), buf, ctx);
          return;
        }

        ast_t* name = ast_child(p);
        print_normalized_module(buf, p);
        printbuf(buf, "::%s", (name != NULL) ? ast_name(name) : "");
        return;
      }

      default: {}
    }
  }

  if(!ctx->strict_identity)
    ctx->may_collide = true;

  printbuf(buf, "$NOOWNER");
}

static void collect_flat_children(ast_t* type, token_id kind, ast_vec_t* out)
{
  if(ast_id(type) == kind)
  {
    for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      collect_flat_children(c, kind, out);

    return;
  }

  ast_vec_push(out, type);
}

static void canonical_sorted_types_key(ast_t** items, size_t count,
  const char* open, const char* sep, const char* close, bool dedup,
  printbuf_t* buf, canon_key_ctx_t* ctx)
{
  printbuf_t** child_bufs = (count > 0) ?
    (printbuf_t**)ponyint_pool_alloc_size(count * sizeof(printbuf_t*)) : NULL;
  const char** keys = (count > 0) ?
    (const char**)ponyint_pool_alloc_size(count * sizeof(const char*)) : NULL;

  for(size_t i = 0; i < count; i++)
  {
    child_bufs[i] = printbuf_new();
    canonical_type_key(items[i], child_bufs[i], ctx);
    keys[i] = child_bufs[i]->m;
  }

  if(count > 1)
    qsort(keys, count, sizeof(const char*), compare_cstr_ptrs);

  printbuf(buf, "%s", open);
  bool first = true;

  for(size_t i = 0; i < count; i++)
  {
    if(dedup && (i > 0) && (strcmp(keys[i - 1], keys[i]) == 0))
      continue;

    printbuf(buf, "%s%s", first ? "" : sep, keys[i]);
    first = false;
  }

  printbuf(buf, "%s", close);

  for(size_t i = 0; i < count; i++)
    printbuf_free(child_bufs[i]);

  if(count > 0)
  {
    ponyint_pool_free_size(count * sizeof(printbuf_t*), child_bufs);
    ponyint_pool_free_size(count * sizeof(const char*), keys);
  }
}

static void canonical_typeargs_key(ast_t* typeargs, printbuf_t* buf,
  canon_key_ctx_t* ctx)
{
  if((typeargs == NULL) || (ast_id(typeargs) != TK_TYPEARGS))
    return;

  printbuf(buf, "[");
  bool first = true;

  for(ast_t* arg = ast_child(typeargs); arg != NULL; arg = ast_sibling(arg))
  {
    if(!first)
      printbuf(buf, ",");

    first = false;
    canonical_type_key(arg, buf, ctx);
  }

  printbuf(buf, "]");
}

static void canonical_typeparams_key(ast_t* typeparams, printbuf_t* buf,
  canon_key_ctx_t* ctx)
{
  if((typeparams == NULL) || (ast_id(typeparams) != TK_TYPEPARAMS))
    return;

  printbuf(buf, "[");
  bool first = true;

  for(ast_t* tp = ast_child(typeparams); tp != NULL; tp = ast_sibling(tp))
  {
    if(!first)
      printbuf(buf, ",");

    first = false;
    ast_t* constraint = ast_childidx(tp, 1);
    ast_t* defarg = ast_childidx(tp, 2);

    if(constraint != NULL)
      canonical_type_key(constraint, buf, ctx);

    if((defarg != NULL) && (ast_id(defarg) != TK_NONE))
    {
      printbuf(buf, "=");
      canonical_type_key(defarg, buf, ctx);
    }
  }

  printbuf(buf, "]");
}

static void canonical_guard_key(ast_t* guard, printbuf_t* buf,
  canon_key_ctx_t* ctx)
{
  if((guard == NULL) || (ast_id(guard) == TK_NONE))
    return;

  switch(ast_id(guard))
  {
    case TK_IFTYPEGUARD:
    {
      printbuf(buf, "G(");
      canonical_type_key(ast_child(guard), buf, ctx);
      printbuf(buf, "<:");
      canonical_type_key(ast_childidx(guard, 1), buf, ctx);
      printbuf(buf, ")");
      return;
    }

    case TK_IFTYPEGUARD_AND:
    case TK_IFTYPEGUARD_OR:
    {
      size_t count = ast_childcount(guard);
      printbuf_t** child_bufs = (count > 0) ?
        (printbuf_t**)ponyint_pool_alloc_size(count * sizeof(printbuf_t*)) :
        NULL;
      const char** keys = (count > 0) ?
        (const char**)ponyint_pool_alloc_size(count * sizeof(const char*)) :
        NULL;
      size_t idx = 0;

      for(ast_t* c = ast_child(guard); c != NULL; c = ast_sibling(c), idx++)
      {
        child_bufs[idx] = printbuf_new();
        canonical_guard_key(c, child_bufs[idx], ctx);
        keys[idx] = child_bufs[idx]->m;
      }

      if(count > 1)
        qsort(keys, count, sizeof(const char*), compare_cstr_ptrs);

      printbuf(buf, "%s",
        (ast_id(guard) == TK_IFTYPEGUARD_AND) ? "G&(" : "G|(");

      for(size_t i = 0; i < count; i++)
        printbuf(buf, "%s%s", (i > 0) ? "," : "", keys[i]);

      printbuf(buf, ")");

      for(size_t i = 0; i < count; i++)
        printbuf_free(child_bufs[i]);

      if(count > 0)
      {
        ponyint_pool_free_size(count * sizeof(printbuf_t*), child_bufs);
        ponyint_pool_free_size(count * sizeof(const char*), keys);
      }

      return;
    }

    default:
      printbuf(buf, "G%d", (int)ast_id(guard));
      return;
  }
}

static void canonical_lambda_method_key(ast_t* method, bool hash_body,
  printbuf_t* buf, canon_key_ctx_t* ctx)
{
  AST_GET_CHILDREN(method, cap, id, typeparams, params, result, guard, error,
    body);
  bool is_noalloc = (ctx->opt != NULL) &&
    ast_has_annotation(method, "noalloc", ctx->opt->strtab);
  printbuf(buf, "%d:%d:%d:%s(", (int)ast_id(method), (int)ast_id(cap),
    is_noalloc ? 1 : 0, (id != NULL) ? ast_name(id) : "");
  canonical_typeparams_key(typeparams, buf, ctx);

  if((params != NULL) && (ast_id(params) == TK_PARAMS))
  {
    bool first = true;

    for(ast_t* p = ast_child(params); p != NULL; p = ast_sibling(p))
    {
      if(!first)
        printbuf(buf, ",");

      first = false;
      canonical_type_key(ast_childidx(p, 1), buf, ctx);
      ast_t* defval = ast_childidx(p, 2);

      if((defval != NULL) && (ast_id(defval) != TK_NONE))
        printbuf(buf, "=1");
    }
  }

  printbuf(buf, "):");
  canonical_type_key(result, buf, ctx);

  if((guard != NULL) && (ast_id(guard) != TK_NONE))
  {
    printbuf(buf, ":");
    canonical_guard_key(guard, buf, ctx);
  }

  printbuf(buf, ":%d", (error != NULL) ? (int)ast_id(error) : 0);

  if(hash_body && (body != NULL) && (ast_id(body) != TK_NONE))
  {
    uint64_t bh = 14695981039346656037ULL;
    hash_ast_body(body, &bh);
    printbuf(buf, ":B%016" PRIx64, bh);
  }
}

static void collect_anon_members(ast_t* members, ast_vec_t* out)
{
  for(ast_t* m = ast_child(members); m != NULL; m = ast_sibling(m))
  {
    if(ast_id(m) == TK_METHODGROUP)
    {
      for(ast_t* item = ast_child(m); item != NULL; item = ast_sibling(item))
        ast_vec_push(out, item);
    } else {
      switch(ast_id(m))
      {
        case TK_FUN:
        case TK_BE:
        case TK_NEW:
        case TK_FVAR:
        case TK_FLET:
        case TK_EMBED:
          ast_vec_push(out, m);
          break;

        default: {}
      }
    }
  }
}

static void canonical_anon_entity_body(ast_t* def, bool pure_iface,
  bool bare, printbuf_t* buf, canon_key_ctx_t* ctx)
{
  bool is_addressof = (ctx->opt != NULL) &&
    ast_has_annotation(def, ADDRESSOF_TYPE_ANNOTATION, ctx->opt->strtab);
  printbuf(buf, "$ANON:%d:%d:%d:", (int)ast_id(def), bare ? 1 : 0,
    is_addressof ? 1 : 0);
  canonical_typeparams_key(ast_childidx(def, 1), buf, ctx);

  ast_t* provides = ast_childidx(def, 3);

  if((provides != NULL) && (ast_id(provides) == TK_PROVIDES))
  {
    ast_vec_t provs;
    ast_vec_init(&provs);

    for(ast_t* p = ast_child(provides); p != NULL; p = ast_sibling(p))
      ast_vec_push(&provs, p);

    canonical_sorted_types_key(provs.items, provs.count, "{P:", ",", "}", true,
      buf, ctx);
    ast_vec_free(&provs);
  }

  ast_t* members = ast_childidx(def, 4);

  if(members != NULL)
  {
    ast_vec_t items;
    ast_vec_init(&items);
    collect_anon_members(members, &items);

    if(items.count > 0)
    {
      size_t count = items.count;
      printbuf_t** m_bufs = (printbuf_t**)ponyint_pool_alloc_size(
        count * sizeof(printbuf_t*));
      const char** m_keys = (const char**)ponyint_pool_alloc_size(
        count * sizeof(const char*));

      for(size_t i = 0; i < count; i++)
      {
        ast_t* item = items.items[i];
        m_bufs[i] = printbuf_new();

        switch(ast_id(item))
        {
          case TK_FUN:
          case TK_BE:
          case TK_NEW:
            canonical_lambda_method_key(item, !pure_iface, m_bufs[i], ctx);
            break;

          case TK_FVAR:
          case TK_FLET:
          case TK_EMBED:
            printbuf(m_bufs[i], "%d:%s:", (int)ast_id(item),
              ast_name(ast_child(item)));
            canonical_type_key(ast_childidx(item, 1), m_bufs[i], ctx);
            break;

          default: {}
        }

        m_keys[i] = m_bufs[i]->m;
      }

      if(count > 1)
        qsort(m_keys, count, sizeof(const char*), compare_cstr_ptrs);

      for(size_t i = 0; i < count; i++)
        printbuf(buf, "%s%s", (i > 0) ? ";" : "", m_keys[i]);

      for(size_t i = 0; i < count; i++)
        printbuf_free(m_bufs[i]);

      ponyint_pool_free_size(count * sizeof(printbuf_t*), m_bufs);
      ponyint_pool_free_size(count * sizeof(const char*), m_keys);
    }

    ast_vec_free(&items);
  }
}

// Anonymous entities (desugared lambda interfaces, object/lambda literal
// classes, etc.) receive sequential `$N` hygienic IDs in written order
// (sugar.c / lambda.c). Key them by structure and de Bruijn binder depth.
static void canonical_anon_entity_key(ast_t* def, ast_t* nominal,
  ast_t* typeargs, bool bare, printbuf_t* buf, canon_key_ctx_t* ctx)
{
  if(ctx->strict_identity)
  {
    const char* dname = ast_name(ast_child(def));
    printbuf(buf, "$DEF:");
    print_normalized_module(buf, def);
    printbuf(buf, "::%s", (dname != NULL) ? dname : "");
    canonical_typeargs_key(typeargs, buf, ctx);

    if(nominal != NULL)
      canonical_cap_key(nominal, buf);

    return;
  }

  ctx->may_collide = true;

  size_t depth = 0;

  for(canon_frame_t* f = ctx->frames; f != NULL; f = f->prev)
  {
    if(f->kind != CANON_FRAME_LAMBDA)
      continue;

    if(f->def == def)
    {
      canon_mark_dep(ctx, f);
      printbuf(buf, "$ANONREC:%zu", depth);
      canonical_typeargs_key(typeargs, buf, ctx);

      if(nominal != NULL)
        canonical_cap_key(nominal, buf);

      return;
    }

    depth++;
  }

  uint8_t kind_tag = bare ? 1 : 0;
  size_t my_depth = (ctx->frames != NULL) ? (ctx->frames->depth + 1) : 1;
  size_t my_lam_depth = (ctx->frames != NULL) ?
    (ctx->frames->lam_depth + 1) : 1;
  size_t my_tp_depth = (ctx->frames != NULL) ? ctx->frames->tp_depth : 0;
  const char* cached_dig = NULL;

  if(canon_memo_lookup(ctx, def, kind_tag, my_lam_depth, my_tp_depth,
    &cached_dig))
  {
    printbuf(buf, "$ANONH:%d:%s", bare ? 1 : 0, cached_dig);
    canonical_typeargs_key(typeargs, buf, ctx);

    if(nominal != NULL)
      canonical_cap_key(nominal, buf);

    return;
  }

  canon_frame_t frame;
  memset(&frame, 0, sizeof(frame));
  frame.kind = CANON_FRAME_LAMBDA;
  frame.def = def;
  frame.depth = my_depth;
  frame.lam_depth = my_lam_depth;
  frame.tp_depth = my_tp_depth;
  ast_vec_init(&frame.cycle_defs);
  frame.prev = ctx->frames;
  printbuf_t* sub = printbuf_new();
  canon_key_ctx_t sub_ctx = {&frame, ctx->memo, ctx->strict_identity, false,
    ctx->opt};
  bool pure_iface = is_pure_anon_interface(def);
  canonical_anon_entity_body(def, pure_iface, bare, sub, &sub_ctx);
  canon_memo_free(frame.scoped_memo);

  char dig[33];
  fnv1a_128_digest(sub->m, sub->offset, dig);
  canon_memo_store(ctx, &frame, kind_tag, my_lam_depth, my_tp_depth, dig);
  ast_vec_free(&frame.cycle_defs);

  printbuf(buf, "$ANONH:%d:%s", bare ? 1 : 0, dig);
  printbuf_free(sub);
  canonical_typeargs_key(typeargs, buf, ctx);

  if(nominal != NULL)
    canonical_cap_key(nominal, buf);
}

static void canonical_arrow_ctx_slot(ast_t* slot, printbuf_t* buf,
  canon_key_ctx_t* ctx)
{
  if((slot == NULL) || (ast_id(slot) == TK_NONE))
  {
    printbuf(buf, ":0");
    return;
  }

  printbuf(buf, ":1{");
  canonical_type_key(slot, buf, ctx);
  printbuf(buf, "}");
}

static void canonical_typeparam_def_key(ast_t* def, printbuf_t* buf,
  canon_key_ctx_t* ctx)
{
  if(def == NULL)
  {
    if(!ctx->strict_identity)
      ctx->may_collide = true;

    printbuf(buf, "$TP:NULL");
    return;
  }

  ast_t* root = typeparam_root(def);
  ast_t* root_parent = ast_parent(root);
  bool matched_lambda = false;
  size_t depth = 0;

  for(canon_frame_t* f = ctx->frames; f != NULL; f = f->prev)
  {
    if(f->kind != CANON_FRAME_LAMBDA)
      continue;

    if((root_parent != NULL) && (root_parent == ast_childidx(f->def, 1)))
    {
      canon_mark_dep(ctx, f);
      printbuf(buf, "$LTP:%zu:%zu", depth, ast_index(root));
      matched_lambda = true;
      break;
    }

    if((root_parent != NULL) && (ast_id(root_parent) == TK_TYPEPARAMS))
    {
      ast_t* m = ast_parent(root_parent);

      if((m != NULL) && ((ast_id(m) == TK_FUN) || (ast_id(m) == TK_BE) ||
        (ast_id(m) == TK_NEW)) &&
        (ast_nearest(m, ast_id(f->def)) == f->def))
      {
        canon_mark_dep(ctx, f);
        printbuf(buf, "$LMTP:%zu:%zu", depth, ast_index(root));
        matched_lambda = true;
        break;
      }
    }

    depth++;
  }

  if(!matched_lambda)
  {
    if(root_parent == NULL)
    {
      ast_t* origin = program_alpha_origin(root);

      if(origin != NULL)
      {
        printbuf(buf, "$ALPHA:");
        print_entity_owner_identity(buf, origin, ctx);
        printbuf(buf, ":%zu", program_alpha_index(root));
      } else {
        const char* rname = ast_name(ast_child(root));
        printbuf(buf, "$ALPHA:%s", (rname != NULL) ? rname : "");
      }
    } else {
      printbuf(buf, "$TP:");
      print_entity_owner_identity(buf, root_parent, ctx);
      printbuf(buf, ":%s:%zu", ast_name(ast_child(root)), ast_index(root));
    }
  }

  // Distinguish iftype-narrowed definitions (and detached alpha params
  // without an origin) by encoding their constraint.
  bool need_constraint = (def != root) ||
    ((!matched_lambda) && (root_parent == NULL) &&
      (program_alpha_origin(root) == NULL));

  if(!need_constraint)
    return;

  size_t tp_depth = 0;

  for(canon_frame_t* f = ctx->frames; f != NULL; f = f->prev)
  {
    if(f->kind != CANON_FRAME_TP)
      continue;

    if(f->def == def)
    {
      canon_mark_dep(ctx, f);
      printbuf(buf, "~$TPREC:%zu", tp_depth);
      return;
    }

    tp_depth++;
  }

  size_t my_depth = (ctx->frames != NULL) ? (ctx->frames->depth + 1) : 1;
  size_t my_lam_depth = (ctx->frames != NULL) ? ctx->frames->lam_depth : 0;
  size_t my_tp_depth = (ctx->frames != NULL) ? (ctx->frames->tp_depth + 1) : 1;
  const char* cached_dig = NULL;

  if(ctx->strict_identity)
    printbuf(buf, "~D:%zu:%zu", ast_line(def), ast_pos(def));
  else
    ctx->may_collide = true;

  if(canon_memo_lookup(ctx, def, 2, my_lam_depth, my_tp_depth, &cached_dig))
  {
    printbuf(buf, "~H:%s", cached_dig);
    return;
  }

  canon_frame_t tp_frame;
  memset(&tp_frame, 0, sizeof(tp_frame));
  tp_frame.kind = CANON_FRAME_TP;
  tp_frame.def = def;
  tp_frame.depth = my_depth;
  tp_frame.lam_depth = my_lam_depth;
  tp_frame.tp_depth = my_tp_depth;
  ast_vec_init(&tp_frame.cycle_defs);
  tp_frame.prev = ctx->frames;
  printbuf_t* sub = printbuf_new();
  canon_key_ctx_t sub_ctx = {&tp_frame, ctx->memo, ctx->strict_identity, false,
    ctx->opt};
  canonical_type_key(ast_childidx(def, 1), sub, &sub_ctx);
  canon_memo_free(tp_frame.scoped_memo);

  char dig[33];
  fnv1a_128_digest(sub->m, sub->offset, dig);
  canon_memo_store(ctx, &tp_frame, 2, my_lam_depth, my_tp_depth, dig);
  ast_vec_free(&tp_frame.cycle_defs);

  printbuf(buf, "~H:%s", dig);
  printbuf_free(sub);
}

static void canonical_arrow_key(ast_t* type, ast_t* right, printbuf_t* buf,
  canon_key_ctx_t* ctx)
{
  ast_t* left = ast_child(type);
  printbuf(buf, "(");
  canonical_type_key(left, buf, ctx);
  printbuf(buf, "->");

  if(right != NULL)
    canonical_type_key(right, buf, ctx);

  printbuf(buf, "#");

  cap_eph_op_t ops[2];
  size_t op_count = arrow_mods_ops(type, ops);
  printbuf(buf, "%zu", op_count);

  for(size_t i = 0; i < op_count; i++)
    printbuf(buf, ":%u", (unsigned)ops[i]);

  ast_t* ctx_ast = ast_arrow_view_ctx(type);

  if(ctx_ast == NULL)
  {
    printbuf(buf, ":0)");
    return;
  }

  printbuf(buf, ":1");
  ast_t* leaf = ast_child(ctx_ast);
  canonical_arrow_ctx_slot(leaf, buf, ctx);
  printbuf(buf, ":%zu", ast_childcount(ctx_ast) - 1);

  for(ast_t* seg = ast_sibling(leaf); seg != NULL; seg = ast_sibling(seg))
  {
    ast_t* gate = ast_child(seg);
    ast_t* sibs = ast_sibling(gate);
    canonical_arrow_ctx_slot(gate, buf, ctx);

    if(ast_id(sibs) != TK_VIEWSIBS)
    {
      printbuf(buf, ":0");
      continue;
    }

    ast_vec_t sib_vec;
    ast_vec_init(&sib_vec);

    for(ast_t* sib = ast_child(sibs); sib != NULL; sib = ast_sibling(sib))
      ast_vec_push(&sib_vec, sib);

    printbuf(buf, ":1");
    canonical_sorted_types_key(sib_vec.items, sib_vec.count, "{", ",", "}",
      true, buf, ctx);
    ast_vec_free(&sib_vec);
  }

  printbuf(buf, ")");
}

static void canonical_type_key(ast_t* type, printbuf_t* buf,
  canon_key_ctx_t* ctx)
{
  if(type == NULL)
  {
    printbuf(buf, "$NULL");
    return;
  }

  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      token_id kind = ast_id(type);
      ast_vec_t children;
      ast_vec_init(&children);
      collect_flat_children(type, kind, &children);
      canonical_sorted_types_key(children.items, children.count,
        (kind == TK_UNIONTYPE) ? "(|" : "(&",
        (kind == TK_UNIONTYPE) ? "|" : "&", ")", true, buf, ctx);
      ast_vec_free(&children);
      return;
    }

    case TK_TUPLETYPE:
    {
      printbuf(buf, "(");
      bool first = true;

      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      {
        if(!first)
          printbuf(buf, ",");

        first = false;
        canonical_type_key(c, buf, ctx);
      }

      printbuf(buf, ")");
      return;
    }

    case TK_NOMINAL:
    {
      ast_t* typeargs = ast_childidx(type, 2);

      if(is_bare_cap_set(type))
      {
        printbuf(buf, "$CAPSET");
        canonical_cap_key(type, buf);
        return;
      }

      ast_t* def = (ast_t*)ast_data(type);

      if(def == NULL)
      {
        if(ctx->strict_identity)
          printbuf(buf, "$UNRESOLVED@%zu:%zu:", ast_line(type), ast_pos(type));
        else
          ctx->may_collide = true;

        printbuf(buf, "$UNRESOLVED:");
        ast_print_type_to(buf, type);
        return;
      }

      if(is_anon_entity_def(def))
      {
        canonical_anon_entity_key(def, type, typeargs, is_bare_nominal(type),
          buf, ctx);
        return;
      }

      const char* name = ast_name(ast_child(def));
      print_normalized_module(buf, def);
      printbuf(buf, "::%s", (name != NULL) ? name : "");
      canonical_typeargs_key(typeargs, buf, ctx);
      canonical_cap_key(type, buf);
      return;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* typeargs = ast_childidx(type, 1);
      ast_t* cap = ast_childidx(type, 2);
      ast_t* eph = ast_childidx(type, 3);
      ast_t* def = (ast_t*)ast_data(type);

      if(def == NULL)
      {
        if(ctx->strict_identity)
          printbuf(buf, "$UNRESOLVED_ALIAS@%zu:%zu:", ast_line(type),
            ast_pos(type));
        else
          ctx->may_collide = true;

        printbuf(buf, "$UNRESOLVED_ALIAS:");
        ast_print_type_to(buf, type);
        return;
      }

      const char* name = ast_name(ast_child(def));
      printbuf(buf, "$ALIAS:");
      print_normalized_module(buf, def);
      printbuf(buf, "::%s", (name != NULL) ? name : "");
      canonical_typeargs_key(typeargs, buf, ctx);
      printbuf(buf, ":%d:%d", (int)ast_id(cap), (int)ast_id(eph));
      return;
    }

    case TK_TYPEPARAMREF:
    {
      ast_t* def = (ast_t*)ast_data(type);

      if(def == NULL)
      {
        if(ctx->strict_identity)
        {
          printbuf(buf, "$TP:NULL:%zu:%zu:", ast_line(type), ast_pos(type));
        } else {
          ctx->may_collide = true;
          printbuf(buf, "$TP:NULL:");
        }

        ast_t* id = ast_child(type);
        const char* name = (id != NULL) ? ast_name(id) : NULL;
        printbuf(buf, "%s", (name != NULL) ? name : "");
        canonical_cap_key(type, buf);
        return;
      }

      canonical_typeparam_def_key(def, buf, ctx);
      canonical_cap_key(type, buf);
      return;
    }

    case TK_ARROW:
      canonical_arrow_key(type, ast_childidx(type, 1), buf, ctx);
      return;

    case TK_THISTYPE:
      printbuf(buf, "$THIS:%d",
        ast_checkflag(type, AST_FLAG_ENCLOSING_THIS) ? 1 : 0);
      return;

    case TK_DISPATCHTHIS:
      printbuf(buf, "(D.");
      canonical_type_key(ast_child(type), buf, ctx);
      printbuf(buf, ")");
      return;

    case TK_DISPATCHTHIS_KEPT:
      printbuf(buf, "(D.>");
      canonical_type_key(ast_child(type), buf, ctx);
      printbuf(buf, ")");
      return;

    case TK_ISO:
    case TK_TRN:
    case TK_REF:
    case TK_VAL:
    case TK_BOX:
    case TK_TAG:
    case TK_CAP_READ:
    case TK_CAP_SEND:
    case TK_CAP_SHARE:
    case TK_CAP_ALIAS:
    case TK_CAP_ANY:
    case TK_CAP_SEND_STAR:
    case TK_CAP_ANY_STAR:
    case TK_NONE:
    case TK_DONTCARETYPE:
    case TK_BOOL_TRUE:
    case TK_BOOL_FALSE:
    case TK_INFERTYPE:
    case TK_ERRORTYPE:
      printbuf(buf, "$TK%d", (int)ast_id(type));
      return;

    default:
      if(ctx->strict_identity)
        printbuf(buf, "$TK%d@%zu:%zu:", (int)ast_id(type), ast_line(type),
          ast_pos(type));
      else
        ctx->may_collide = true;

      printbuf(buf, "$TK%d:", (int)ast_id(type));
      ast_print_type_to(buf, type);
      return;
  }
}

static void print_modifier_chain_key(const possible_modifier_t* m,
  printbuf_t* buf, canon_key_ctx_t* ctx)
{
  if(m == NULL)
    return;

  print_modifier_chain_key(m->outer, buf, ctx);
  printbuf(buf, "/");

  if(ast_id(m->origin) == TK_ARROW)
    canonical_arrow_key(m->origin, NULL, buf, ctx);
  else
    canonical_type_key(m->origin, buf, ctx);
}

static void print_ancestor_chain_key(const possible_ancestor_t* a,
  printbuf_t* buf, canon_key_ctx_t* ctx)
{
  if(a == NULL)
    return;

  print_ancestor_chain_key(a->prev, buf, ctx);

  if(a->kind == TK_TYPEALIASREF)
  {
    printbuf(buf, "/A:%u:", (unsigned)a->mod_state);
    canonical_type_key(a->node, buf, ctx);
  } else {
    printbuf(buf, "/P:%u:", (unsigned)a->mod_state);
    canonical_typeparam_def_key(a->node, buf, ctx);
  }
}

typedef struct arm_key_t
{
  ast_t* arm;
  printbuf_t* key;
  bool may_collide;
} arm_key_t;

static int compare_arm_keys(const void* a, const void* b)
{
  const arm_key_t* ka = (const arm_key_t*)a;
  const arm_key_t* kb = (const arm_key_t*)b;
  return strcmp(ka->key->m, kb->key->m);
}

static void collect_raw_union_arms(ast_t* type, const bucket_visit_t* visit,
  alias_memo_t** seen, ast_vec_t* raw, ast_vec_t* owned)
{
  if(ast_id(type) == TK_UNIONTYPE)
  {
    for(ast_t* m = ast_child(type); m != NULL; m = ast_sibling(m))
      collect_raw_union_arms(m, visit, seen, raw, owned);

    return;
  }

  // Only flatten monomorphic aliases here; parameterized aliases can generate
  // exponentially many distinct instantiations and unfold under the engine's
  // budgets.
  if((ast_id(type) == TK_TYPEALIASREF) &&
    (ast_child(ast_childidx(type, 1)) == NULL))
  {
    if(bucket_visit_has(visit, TK_TYPEALIASREF, type))
    {
      ast_vec_push(raw, type);
      return;
    }

    const void* dummy = NULL;

    if(alias_memo_get(*seen, type, &dummy))
      return;

    ast_t* unfolded = typealias_unfold(type);

    if(unfolded != NULL)
    {
      alias_memo_add(seen, type, NULL);
      ast_vec_push(owned, unfolded);
      bucket_visit_t next = {TK_TYPEALIASREF, type, visit};
      collect_raw_union_arms(unfolded, &next, seen, raw, owned);
      return;
    }
  }

  ast_vec_push(raw, type);
}

static void free_owned_asts(ast_vec_t* owned)
{
  for(size_t i = 0; i < owned->count; i++)
    ast_free_unattached(owned->items[i]);

  ast_vec_free(owned);
}

static bool canonical_types_equal_rec(ast_t* a, ast_t* b, size_t* budget);

static bool canonical_type_sets_equal(const ast_vec_t* as, const ast_vec_t* bs,
  size_t* budget)
{
  bool stack_matched[32];
  size_t msize = bs->count * sizeof(bool);
  bool* matched_b = (bs->count <= 32) ? stack_matched :
    (bool*)ponyint_pool_alloc_size(msize);

  if(bs->count > 0)
    memset(matched_b, 0, msize);

  size_t matched_count = 0;
  bool eq = true;

  for(size_t i = 0; i < as->count; i++)
  {
    bool found = false;

    if((i < bs->count) &&
      (ast_id(as->items[i]) == ast_id(bs->items[i])) &&
      canonical_types_equal_rec(as->items[i], bs->items[i], budget))
    {
      found = true;

      if(!matched_b[i])
      {
        matched_b[i] = true;
        matched_count++;
      }
    }

    for(size_t j = 0; !found && (j < bs->count); j++)
    {
      if(j == i)
        continue;

      if((ast_id(as->items[i]) == ast_id(bs->items[j])) &&
        canonical_types_equal_rec(as->items[i], bs->items[j], budget))
      {
        found = true;

        if(!matched_b[j])
        {
          matched_b[j] = true;
          matched_count++;
        }

        break;
      }
    }

    if(!found)
    {
      eq = false;
      break;
    }
  }

  for(size_t j = 0; eq && (matched_count < bs->count) && (j < bs->count); j++)
  {
    if(matched_b[j])
      continue;

    bool found = false;

    for(size_t i = 0; i < as->count; i++)
    {
      if((ast_id(bs->items[j]) == ast_id(as->items[i])) &&
        canonical_types_equal_rec(bs->items[j], as->items[i], budget))
      {
        found = true;
        break;
      }
    }

    if(!found)
      eq = false;
  }

  if(matched_b != stack_matched)
    ponyint_pool_free_size(msize, matched_b);

  return eq;
}

static bool canonical_arrow_ctx_equal(ast_t* ctx_a, ast_t* ctx_b,
  size_t* budget)
{
  if((ctx_a == NULL) || (ctx_b == NULL))
    return ctx_a == ctx_b;

  if(ast_childcount(ctx_a) != ast_childcount(ctx_b))
    return false;

  ast_t* leaf_a = ast_child(ctx_a);
  ast_t* leaf_b = ast_child(ctx_b);

  if(!canonical_types_equal_rec(leaf_a, leaf_b, budget))
    return false;

  for(ast_t* sa = ast_sibling(leaf_a), *sb = ast_sibling(leaf_b);
    (sa != NULL) && (sb != NULL); sa = ast_sibling(sa), sb = ast_sibling(sb))
  {
    ast_t* ga = ast_child(sa);
    ast_t* gb = ast_child(sb);

    if(!canonical_types_equal_rec(ga, gb, budget))
      return false;

    ast_t* sibs_a = ast_sibling(ga);
    ast_t* sibs_b = ast_sibling(gb);

    if((ast_id(sibs_a) != TK_VIEWSIBS) || (ast_id(sibs_b) != TK_VIEWSIBS))
    {
      if(ast_id(sibs_a) != ast_id(sibs_b))
        return false;

      continue;
    }

    ast_vec_t va;
    ast_vec_t vb;
    ast_vec_init(&va);
    ast_vec_init(&vb);

    for(ast_t* s = ast_child(sibs_a); s != NULL; s = ast_sibling(s))
      ast_vec_push(&va, s);

    for(ast_t* s = ast_child(sibs_b); s != NULL; s = ast_sibling(s))
      ast_vec_push(&vb, s);

    bool eq = canonical_type_sets_equal(&va, &vb, budget);
    ast_vec_free(&va);
    ast_vec_free(&vb);

    if(!eq)
      return false;
  }

  return true;
}

static bool canonical_types_equal_rec(ast_t* a, ast_t* b, size_t* budget)
{
  if(a == b)
    return true;

  if((a == NULL) || (b == NULL) || (ast_id(a) != ast_id(b)))
    return false;

  if(*budget == 0)
    return false;

  (*budget)--;

  switch(ast_id(a))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      token_id kind = ast_id(a);
      ast_vec_t as;
      ast_vec_t bs;
      ast_vec_init(&as);
      ast_vec_init(&bs);
      collect_flat_children(a, kind, &as);
      collect_flat_children(b, kind, &bs);
      bool eq = canonical_type_sets_equal(&as, &bs, budget);
      ast_vec_free(&as);
      ast_vec_free(&bs);
      return eq;
    }

    case TK_NOMINAL:
    {
      if((ast_data(a) != ast_data(b)) || !cap_series_equal(a, b) ||
        (type_cap(a) != type_cap(b)) || (type_eph(a) != type_eph(b)) ||
        (type_start_cap(a) != type_start_cap(b)))
        return false;

      if((ast_data(a) == NULL) &&
        ((!is_bare_cap_set(a) && type_unresolved_apart(a, b)) ||
          !type_same_tree(ast_childidx(a, 0), ast_childidx(b, 0)) ||
          !type_same_tree(ast_childidx(a, 1), ast_childidx(b, 1))))
        return false;

      return canonical_types_equal_rec(ast_childidx(a, 2), ast_childidx(b, 2),
        budget);
    }

    case TK_TYPEALIASREF:
    {
      if((ast_data(a) != ast_data(b)) ||
        (ast_id(ast_childidx(a, 2)) != ast_id(ast_childidx(b, 2))) ||
        (ast_id(ast_childidx(a, 3)) != ast_id(ast_childidx(b, 3))))
        return false;

      if((ast_data(a) == NULL) &&
        (type_unresolved_apart(a, b) ||
          !type_same_tree(ast_childidx(a, 0), ast_childidx(b, 0))))
        return false;

      return canonical_types_equal_rec(ast_childidx(a, 1), ast_childidx(b, 1),
        budget);
    }

    case TK_TYPEPARAMREF:
    {
      if((ast_data(a) != ast_data(b)) || !cap_series_equal(a, b) ||
        (ast_id(ast_childidx(a, 1)) != ast_id(ast_childidx(b, 1))) ||
        (ast_id(ast_childidx(a, 2)) != ast_id(ast_childidx(b, 2))) ||
        (type_start_cap(a) != type_start_cap(b)) ||
        (type_is_instance(a) != type_is_instance(b)) ||
        (type_starts_with_pending_capset(a) !=
          type_starts_with_pending_capset(b)))
        return false;

      if((ast_data(a) == NULL) &&
        !type_same_tree(ast_childidx(a, 0), ast_childidx(b, 0)))
        return false;

      return true;
    }

    case TK_THISTYPE:
      return ast_checkflag(a, AST_FLAG_ENCLOSING_THIS) ==
        ast_checkflag(b, AST_FLAG_ENCLOSING_THIS);

    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
      return canonical_types_equal_rec(ast_child(a), ast_child(b), budget);

    case TK_ARROW:
      return arrow_mods_equal(a, b) &&
        canonical_types_equal_rec(ast_child(a), ast_child(b), budget) &&
        canonical_types_equal_rec(ast_childidx(a, 1), ast_childidx(b, 1),
          budget) &&
        canonical_arrow_ctx_equal(ast_arrow_view_ctx(a), ast_arrow_view_ctx(b),
          budget);

    case TK_TUPLETYPE:
    case TK_TYPEARGS:
    {
      if(ast_childcount(a) != ast_childcount(b))
        return false;

      for(ast_t* ca = ast_child(a), *cb = ast_child(b);
        (ca != NULL) && (cb != NULL);
        ca = ast_sibling(ca), cb = ast_sibling(cb))
      {
        if(!canonical_types_equal_rec(ca, cb, budget))
          return false;
      }

      return true;
    }

    default:
      return type_same_tree(a, b);
  }
}

static bool canonical_types_equal(ast_t* a, ast_t* b)
{
  size_t budget = 65536;
  return canonical_types_equal_rec(a, b, &budget);
}

static void canonicalize_type_list(possible_engine_t* engine,
  const ast_vec_t* raw, ast_vec_t* out, pass_opt_t* opt)
{
  if(raw->count <= 1)
  {
    if(raw->count == 1)
      ast_vec_push(out, raw->items[0]);

    return;
  }

  size_t count = raw->count;
  arm_key_t stack_pairs[8];
  arm_key_t* pairs = (count <= 8) ? stack_pairs :
    (arm_key_t*)ponyint_pool_alloc_size(count * sizeof(arm_key_t));

  for(size_t i = 0; i < count; i++)
  {
    pairs[i].arm = raw->items[i];
    pairs[i].key = printbuf_new();
    canon_key_ctx_t ctx = {NULL, &engine->canon_memo, false, false, opt};
    canonical_type_key(raw->items[i], pairs[i].key, &ctx);
    pairs[i].may_collide = ctx.may_collide;
  }

  if(count == 2)
  {
    if(strcmp(pairs[0].key->m, pairs[1].key->m) > 0)
    {
      arm_key_t tmp = pairs[0];
      pairs[0] = pairs[1];
      pairs[1] = tmp;
    }
  } else {
    qsort(pairs, count, sizeof(arm_key_t), compare_arm_keys);
  }

  size_t i = 0;

  while(i < count)
  {
    size_t run_end = i + 1;
    bool run_collide = pairs[i].may_collide;

    while((run_end < count) &&
      (strcmp(pairs[i].key->m, pairs[run_end].key->m) == 0))
    {
      if(pairs[run_end].may_collide)
        run_collide = true;

      run_end++;
    }

    // When no digest, anonymous entity, or unresolved type appeared in this
    // equal-key run, `canonical_type_key` is a bijective canonical encoding.
    if((run_end == i + 1) || !run_collide)
    {
      ast_vec_push(out, pairs[i].arm);
    } else {
      // Equal canonical keys that may collide (non-pure anonymous entities,
      // unresolved types, or digest collisions): sort by strict identity and
      // drop only canonically equal trees.
      size_t run_len = run_end - i;
      arm_key_t stack_strict[8];
      arm_key_t* strict_pairs = (run_len <= 8) ? stack_strict :
        (arm_key_t*)ponyint_pool_alloc_size(run_len * sizeof(arm_key_t));

      for(size_t j = 0; j < run_len; j++)
      {
        strict_pairs[j].arm = pairs[i + j].arm;
        strict_pairs[j].key = printbuf_new();
        strict_pairs[j].may_collide = false;
        canon_key_ctx_t s_ctx = {NULL, &engine->canon_strict_memo, true, false,
          opt};
        canonical_type_key(pairs[i + j].arm, strict_pairs[j].key, &s_ctx);
      }

      if(run_len == 2)
      {
        if(strcmp(strict_pairs[0].key->m, strict_pairs[1].key->m) > 0)
        {
          arm_key_t tmp = strict_pairs[0];
          strict_pairs[0] = strict_pairs[1];
          strict_pairs[1] = tmp;
        }
      } else {
        qsort(strict_pairs, run_len, sizeof(arm_key_t), compare_arm_keys);
      }

      size_t sj = 0;

      while(sj < run_len)
      {
        size_t s_end = sj + 1;

        while((s_end < run_len) &&
          (strcmp(strict_pairs[sj].key->m, strict_pairs[s_end].key->m) == 0))
          s_end++;

        size_t kept_start = out->count;
        ast_vec_push(out, strict_pairs[sj].arm);

        for(size_t sk = sj + 1; sk < s_end; sk++)
        {
          bool dup = false;

          for(size_t kp = kept_start; kp < out->count; kp++)
          {
            if(canonical_types_equal(out->items[kp], strict_pairs[sk].arm))
            {
              dup = true;
              break;
            }
          }

          if(!dup)
            ast_vec_push(out, strict_pairs[sk].arm);
        }

        sj = s_end;
      }

      for(size_t j = 0; j < run_len; j++)
        printbuf_free(strict_pairs[j].key);

      if(strict_pairs != stack_strict)
        ponyint_pool_free_size(run_len * sizeof(arm_key_t), strict_pairs);
    }

    i = run_end;
  }

  for(size_t k = 0; k < count; k++)
    printbuf_free(pairs[k].key);

  if(pairs != stack_pairs)
    ponyint_pool_free_size(count * sizeof(arm_key_t), pairs);
}

// Flattens `entry->t.type`, sorts arms canonically, and drops duplicate arms.
// Caller owns `arms_out` and `owned_out`.
static void canonicalize_union_entry(possible_engine_t* engine,
  const possible_list_t* entry, ast_vec_t* arms_out, ast_vec_t* owned_out,
  pass_opt_t* opt)
{
  ast_vec_t raw;
  ast_vec_init(&raw);
  alias_memo_t* seen = NULL;
  collect_raw_union_arms(entry->t.type, NULL, &seen, &raw, owned_out);
  alias_memo_free(seen);
  canonicalize_type_list(engine, &raw, arms_out, opt);
  ast_vec_free(&raw);

  // Place direct concrete arms before non-concrete arms (preserving canonical
  // order within each group) so concrete failures report specific diagnostics
  // before generic abstract ones regardless of alphabetical naming.
  if(arms_out->count >= 2)
  {
    ast_vec_t non_concrete;
    ast_vec_init(&non_concrete);
    size_t write = 0;

    for(size_t i = 0; i < arms_out->count; i++)
    {
      if(is_concrete_nominal(arms_out->items[i]))
        arms_out->items[write++] = arms_out->items[i];
      else
        ast_vec_push(&non_concrete, arms_out->items[i]);
    }

    for(size_t i = 0; i < non_concrete.count; i++)
      arms_out->items[write++] = non_concrete.items[i];

    ast_vec_free(&non_concrete);
  }
}

static void print_union_tiebreak_body(possible_union_t* u, printbuf_t* ukey,
  canon_key_ctx_t* ctx)
{
  printbuf(ukey, "(|");

  for(size_t i = 0; i < u->arms.count; i++)
  {
    if(i > 0)
      printbuf(ukey, "|");

    canonical_type_key(u->arms.items[i], ukey, ctx);
  }

  printbuf(ukey, "):%d@B:%zu:%d:%d", u->in_constraint ? 1 : 0, u->mod_budget,
    u->in_isect ? 1 : 0, u->mod_under_isect ? 1 : 0);

  if(u->in_constraint)
  {
    printbuf(ukey, "@S:");
    canonical_type_key(u->self, ukey, ctx);
  }

  if(u->modifier != NULL)
  {
    printbuf(ukey, "@M:");
    print_modifier_chain_key(u->modifier, ukey, ctx);
  }

  if(u->ancestors != NULL)
  {
    printbuf(ukey, "@A:");
    print_ancestor_chain_key(u->ancestors, ukey, ctx);
  }
}

static const char* union_tiebreak_key(possible_engine_t* engine,
  possible_union_t* u, pass_opt_t* opt)
{
  if(u->key != NULL)
    return u->key->m;

  printbuf_t* ukey = printbuf_new();
  canon_key_ctx_t ctx = {NULL, &engine->canon_memo, false, false, opt};
  print_union_tiebreak_body(u, ukey, &ctx);

  if(ctx.may_collide)
  {
    // Break structural-hash collisions on non-pure anonymous entities (such as
    // object literals) deterministically without altering pure-interface order.
    canon_key_ctx_t s_ctx = {NULL, &engine->canon_strict_memo, true, false,
      opt};
    printbuf(ukey, "@I:");
    print_union_tiebreak_body(u, ukey, &s_ctx);
  }

  u->key = ukey;
  return u->key->m;
}

// Whether two concrete nominal types have the same definition and mutually
// equivalent invariant type arguments, ignoring outer receiver capability.
// Sets `*exact_out` to true when the type arguments match structurally.
static guard_rel_t same_concrete_nominal(ast_t* a, ast_t* b, bool* exact_out,
  pass_opt_t* opt)
{
  pony_assert((ast_id(a) == TK_NOMINAL) && (ast_id(b) == TK_NOMINAL));
  *exact_out = false;

  if(ast_data(a) != ast_data(b))
    return GUARD_REL_NO;

  if(type_assume_same(ast_childidx(a, 2), ast_childidx(b, 2), true))
  {
    *exact_out = true;
    return GUARD_REL_YES;
  }

  bool stopped1 = false;
  bool ok1 = is_subtype_ignore_cap_noting_guard(a, b, &stopped1, opt);
  guard_rel_t r1 = ok1 ? GUARD_REL_YES :
    (stopped1 ? GUARD_REL_INDETERMINATE : GUARD_REL_NO);

  if(r1 == GUARD_REL_NO)
    return GUARD_REL_NO;

  bool stopped2 = false;
  bool ok2 = is_subtype_ignore_cap_noting_guard(b, a, &stopped2, opt);
  guard_rel_t r2 = ok2 ? GUARD_REL_YES :
    (stopped2 ? GUARD_REL_INDETERMINATE : GUARD_REL_NO);
  return guard_rel_and(r1, r2);
}

static void single_targets_free(single_target_t* targets)
{
  while(targets != NULL)
  {
    single_target_t* next = targets->next;
    ast_free_unattached(targets->type);
    POOL_FREE(single_target_t, targets);
    targets = next;
  }
}

static guard_rel_t never_all_checking_param_dep(const possible_result_t* so_far,
  size_t* min_param_dep, pass_opt_t* opt)
{
  size_t dep_depth = SIZE_MAX;
  guard_rel_t all_unsat = never_all_ex(so_far, true, &dep_depth, opt);

  if((dep_depth < *min_param_dep) && (all_unsat != GUARD_REL_NO))
  {
    guard_rel_t without_params = (so_far->taken->next != NULL) ?
      never_all_ex(so_far, false, NULL, opt) : GUARD_REL_NO;

    if(all_unsat != without_params)
      *min_param_dep = dep_depth;
  }

  return all_unsat;
}

static guard_property_t check_single_leaf(single_state_t* single,
  const possible_result_t* so_far, size_t* min_param_dep, pass_opt_t* opt)
{
  bool found_concrete = false;

  for(const possible_taken_t* t = so_far->taken; t != NULL; t = t->next)
  {
    if(is_concrete_nominal(t->entry->t.type))
    {
      found_concrete = true;
      break;
    }
  }

  if(!found_concrete)
    return (so_far->mod_cutoff || so_far->concrete_indet ||
      so_far->branch_sat_indet) ?
      GUARD_PROPERTY_INDETERMINATE : GUARD_PROPERTY_FAILS;

  guard_rel_t all_unsat = never_all_checking_param_dep(so_far, min_param_dep,
    opt);

  if(all_unsat == GUARD_REL_YES)
    return GUARD_PROPERTY_HOLDS;

  if(so_far->mod_cutoff || so_far->concrete_indet)
    return GUARD_PROPERTY_INDETERMINATE;

  bool leaf_indet = so_far->branch_sat_indet ||
    (all_unsat == GUARD_REL_INDETERMINATE);

  if(!leaf_indet)
    single->has_definite_branch = true;
  else
    single->has_indet_branch = true;

  for(const possible_taken_t* t = so_far->taken; t != NULL; t = t->next)
  {
    ast_t* c = t->entry->t.type;

    if(!is_concrete_nominal(c))
      continue;

    // Once `saw_indet` is set, only a conflict between two definite targets
    // can change the outcome from INDETERMINATE to NONE; skip indeterminate
    // leaves and `from_indet` targets to avoid quadratic accumulation.
    if(single->saw_indet && leaf_indet)
      continue;

    // Fast structural pre-pass before running full subtype checks.
    bool fast_skip = false;

    for(single_target_t* existing = single->targets; existing != NULL;
      existing = existing->next)
    {
      if(single->saw_indet && existing->from_indet)
        continue;

      if((!existing->from_indet || leaf_indet) &&
        (ast_data(existing->type) == ast_data(c)) &&
        type_assume_same(ast_childidx(existing->type, 2),
          ast_childidx(c, 2), true))
      {
        fast_skip = true;
        break;
      }
    }

    if(fast_skip)
      continue;

    bool exact_match = false;

    for(single_target_t* existing = single->targets; existing != NULL;
      existing = existing->next)
    {
      if(single->saw_indet && existing->from_indet)
        continue;

      bool exact = false;
      guard_rel_t rel = same_concrete_nominal(existing->type, c, &exact, opt);

      if(rel == GUARD_REL_NO)
      {
        if(!leaf_indet && !existing->from_indet)
          return GUARD_PROPERTY_FAILS;

        single->saw_indet = true;
      } else if(rel == GUARD_REL_INDETERMINATE) {
        single->saw_indet = true;
      } else if(exact) {
        bool was_from_indet = existing->from_indet;
        exact_match = true;
        existing->from_indet = was_from_indet && leaf_indet;

        if(!was_from_indet || leaf_indet)
          break;
      }
    }

    if(!exact_match && !(single->saw_indet && leaf_indet))
    {
      single_target_t* node = POOL_ALLOC(single_target_t);
      node->type = ast_dup(c);
      node->from_indet = leaf_indet;
      node->next = single->targets;
      single->targets = node;
    }
  }

  return GUARD_PROPERTY_HOLDS;
}

static guard_property_t check_property_leaf(
  const guard_possible_check_t* check, const possible_result_t* so_far,
  size_t* min_param_dep, pass_opt_t* opt)
{
  guard_property_t raw;

  if(so_far->concrete_indet)
    raw = GUARD_PROPERTY_INDETERMINATE;
  else if(so_far->never)
    raw = GUARD_PROPERTY_FAILS;
  else if(so_far->presumed)
    raw = GUARD_PROPERTY_HOLDS;
  else if(so_far->abstract_indet)
    raw = GUARD_PROPERTY_INDETERMINATE;
  else if(so_far->failed != NULL)
    raw = GUARD_PROPERTY_FAILS;
  else
    raw = GUARD_PROPERTY_UNKNOWN;

  if(raw == GUARD_PROPERTY_HOLDS)
    return GUARD_PROPERTY_HOLDS;

  guard_rel_t all_unsat = never_all_checking_param_dep(so_far, min_param_dep,
    opt);

  if(all_unsat == GUARD_REL_YES)
    return GUARD_PROPERTY_HOLDS;

  bool sat_indet = so_far->branch_sat_indet || so_far->mod_cutoff ||
    (all_unsat == GUARD_REL_INDETERMINATE);

  if(sat_indet)
    return GUARD_PROPERTY_INDETERMINATE;

  if(raw == GUARD_PROPERTY_FAILS)
  {
    check->failed(so_far->failed, check->arg, opt);
    return GUARD_PROPERTY_FAILS;
  }

  return raw;
}

static guard_property_t combine_branch_outcomes(guard_property_t a,
  guard_property_t b)
{
  if((a == GUARD_PROPERTY_FAILS) || (b == GUARD_PROPERTY_FAILS))
    return GUARD_PROPERTY_FAILS;

  if((a == GUARD_PROPERTY_UNKNOWN) || (b == GUARD_PROPERTY_UNKNOWN))
    return GUARD_PROPERTY_UNKNOWN;

  if((a == GUARD_PROPERTY_INDETERMINATE) ||
    (b == GUARD_PROPERTY_INDETERMINATE))
    return GUARD_PROPERTY_INDETERMINATE;

  return GUARD_PROPERTY_HOLDS;
}

static bool so_far_is_empty(const possible_result_t* so_far)
{
  return (so_far->taken == NULL) && (so_far->failed == NULL) &&
    !so_far->never && !so_far->presumed && !so_far->concrete_indet &&
    !so_far->abstract_indet && !so_far->branch_sat_indet &&
    !so_far->mod_cutoff;
}

static bool type_reaches_kind_rec(ast_t* m, token_id target,
  const bucket_visit_t* visit, bucket_memo_t local_seen[2],
  bucket_memo_t no_target_memo[2], bool in_param_alias, bool* hit_cycle)
{
  token_id id = ast_id(m);
  token_id dual = (target == TK_UNIONTYPE) ? TK_ISECTTYPE : TK_UNIONTYPE;

  if(id == target)
    return true;

  size_t slot = in_param_alias ? 1 : 0;

  if(id == dual)
  {
    for(ast_t* c = ast_child(m); c != NULL; c = ast_sibling(c))
    {
      if(type_reaches_kind_rec(c, target, visit, local_seen, no_target_memo,
        in_param_alias, hit_cycle))
        return true;
    }

    return false;
  }

  switch(id)
  {
    case TK_NOMINAL:
    case TK_TUPLETYPE:
      return false;

    case TK_ARROW:
      return type_reaches_kind_rec(ast_childidx(m, 1), target, visit,
        local_seen, no_target_memo, in_param_alias, hit_cycle);

    case TK_TYPEALIASREF:
    {
      bool is_param = ast_child(ast_childidx(m, 1)) != NULL;

      if(is_param && in_param_alias)
        return true;

      if(bucket_visit_has(visit, TK_TYPEALIASREF, m))
      {
        *hit_cycle = true;
        return false;
      }

      const void* dummy = NULL;

      if(alias_memo_get(no_target_memo[slot].alias_done, m, &dummy))
        return false;

      if(alias_memo_get(local_seen[slot].alias_done, m, &dummy))
      {
        *hit_cycle = true;
        return false;
      }

      alias_memo_add(&local_seen[slot].alias_done, m, NULL);
      ast_t* unfolded = typealias_unfold(m);

      if(unfolded == NULL)
        return false;

      bucket_visit_t next = {TK_TYPEALIASREF, m, visit};
      bool sub_cycle = false;
      bool found = type_reaches_kind_rec(unfolded, target, &next, local_seen,
        no_target_memo, in_param_alias || is_param, &sub_cycle);
      ast_free_unattached(unfolded);

      if(found)
        return true;

      if(sub_cycle)
        *hit_cycle = true;
      else
        alias_memo_add(&no_target_memo[slot].alias_done, m, NULL);

      return false;
    }

    case TK_TYPEPARAMREF:
    {
      ast_t* def = (ast_t*)ast_data(m);

      if((def == NULL) || (typeparam_constraint(m) == NULL))
        return false;

      if(bucket_visit_has(visit, TK_TYPEPARAMREF, def))
      {
        *hit_cycle = true;
        return false;
      }

      if(ast_vec_has(&no_target_memo[slot].tp_done, def))
        return false;

      if(ast_vec_has(&local_seen[slot].tp_done, def))
      {
        *hit_cycle = true;
        return false;
      }

      ast_vec_push(&local_seen[slot].tp_done, def);
      bucket_visit_t next = {TK_TYPEPARAMREF, def, visit};
      bool sub_cycle = false;
      bool found = type_reaches_kind_rec(ast_childidx(def, 1), target, &next,
        local_seen, no_target_memo, in_param_alias, &sub_cycle);

      if(found)
        return true;

      if(sub_cycle)
        *hit_cycle = true;
      else
        ast_vec_push(&no_target_memo[slot].tp_done, def);

      return false;
    }

    default:
      return false;
  }
}

static bool type_reaches_kind(ast_t* m, token_id target,
  bucket_memo_t no_target_memo[2])
{
  while(ast_id(m) == TK_ARROW)
    m = ast_childidx(m, 1);

  token_id id = ast_id(m);

  if(id == target)
    return true;

  if((id == TK_NOMINAL) || (id == TK_TUPLETYPE))
    return false;

  bucket_memo_t local_seen[2];
  bucket_memo_init(&local_seen[0]);
  bucket_memo_init(&local_seen[1]);
  bool hit_cycle = false;
  bool found = type_reaches_kind_rec(m, target, NULL, local_seen,
    no_target_memo, false, &hit_cycle);
  bucket_memo_free(&local_seen[0]);
  bucket_memo_free(&local_seen[1]);
  return found;
}

static bool type_mentions_params(ast_t* type, const possible_param_t* params)
{
  if((type == NULL) || (params == NULL))
    return false;

  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(type);

    if(def == NULL)
      return false;

    ast_t* root = typeparam_root(def);

    for(const possible_param_t* p = params; p != NULL; p = p->next)
    {
      if((p->def != NULL) && (typeparam_root(p->def) == root))
        return true;
    }

    return false;
  }

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
  {
    if(type_mentions_params(c, params))
      return true;
  }

  return false;
}

static bool arm_reaches_param_or_cycle_rec(ast_t* m,
  const possible_ancestor_t* ancestors, const possible_result_t* so_far,
  const bucket_visit_t* visit, bucket_memo_t* local_seen,
  bucket_memo_t* safe_memo, bool* hit_cycle)
{
  switch(ast_id(m))
  {
    case TK_NOMINAL:
      return type_mentions_params(ast_childidx(m, 2), so_far->params);

    case TK_TUPLETYPE:
      return type_mentions_params(m, so_far->params);

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      for(ast_t* c = ast_child(m); c != NULL; c = ast_sibling(c))
      {
        if(arm_reaches_param_or_cycle_rec(c, ancestors, so_far, visit,
          local_seen, safe_memo, hit_cycle))
          return true;
      }

      return false;

    case TK_ARROW:
      for(const possible_arrow_t* a = so_far->arrows; a != NULL; a = a->next)
      {
        if(type_same_tree(a->type, m))
          return true;
      }

      return type_mentions_params(ast_child(m), so_far->params) ||
        arm_reaches_param_or_cycle_rec(ast_childidx(m, 1), ancestors, so_far,
          visit, local_seen, safe_memo, hit_cycle);

    case TK_TYPEALIASREF:
    {
      if(ast_child(ast_childidx(m, 1)) != NULL)
        return true;

      for(const possible_ancestor_t* a = ancestors; a != NULL; a = a->prev)
      {
        if((a->kind == TK_TYPEALIASREF) && type_same_tree(a->node, m))
          return true;
      }

      for(const possible_alias_t* a = so_far->aliases; a != NULL; a = a->next)
      {
        if(type_same_tree(a->type, m))
          return true;
      }

      const void* dummy = NULL;

      if(alias_memo_get(safe_memo->alias_done, m, &dummy))
        return false;

      if(bucket_visit_has(visit, TK_TYPEALIASREF, m) ||
        alias_memo_get(local_seen->alias_done, m, &dummy))
      {
        *hit_cycle = true;
        return false;
      }

      alias_memo_add(&local_seen->alias_done, m, NULL);
      ast_t* unfolded = typealias_unfold(m);

      if(unfolded == NULL)
        return false;

      bucket_visit_t next = {TK_TYPEALIASREF, m, visit};
      bool sub_cycle = false;
      bool needs = arm_reaches_param_or_cycle_rec(unfolded, ancestors, so_far,
        &next, local_seen, safe_memo, &sub_cycle);
      ast_free_unattached(unfolded);

      if(needs)
        return true;

      if(sub_cycle)
        *hit_cycle = true;
      else
        alias_memo_add(&safe_memo->alias_done, m, NULL);

      return false;
    }

    case TK_TYPEPARAMREF:
    {
      ast_t* def = (ast_t*)ast_data(m);

      if(def == NULL)
        return false;

      for(const possible_ancestor_t* a = ancestors; a != NULL; a = a->prev)
      {
        if((a->kind == TK_TYPEPARAMREF) && (a->node == def))
          return true;
      }

      for(const possible_param_t* p = so_far->params; p != NULL; p = p->next)
      {
        if(p->def == def)
          return true;
      }

      if(typeparam_constraint(m) == NULL)
        return false;

      if(ast_vec_has(&safe_memo->tp_done, def))
        return false;

      if(bucket_visit_has(visit, TK_TYPEPARAMREF, def) ||
        ast_vec_has(&local_seen->tp_done, def))
      {
        *hit_cycle = true;
        return false;
      }

      ast_vec_push(&local_seen->tp_done, def);
      bucket_visit_t next = {TK_TYPEPARAMREF, def, visit};
      bool sub_cycle = false;
      bool needs = arm_reaches_param_or_cycle_rec(ast_childidx(def, 1),
        ancestors, so_far, &next, local_seen, safe_memo, &sub_cycle);

      if(needs)
        return true;

      if(sub_cycle)
        *hit_cycle = true;
      else
        ast_vec_push(&safe_memo->tp_done, def);

      return false;
    }

    default:
      return false;
  }
}

// Whether a compound arm on a standalone union path cannot rely on closed
// standalone memoization (inline union/intersection, parameterized alias, cycle
// back to an active ancestor, or reference to an outer `so_far` param, arrow,
// or alias) and must divide the downward branch budget.
static bool arm_needs_budget(ast_t* m, const possible_ancestor_t* ancestors,
  const possible_result_t* so_far, bucket_memo_t* safe_memo)
{
  ast_t* head = m;

  while(ast_id(head) == TK_ARROW)
    head = ast_childidx(head, 1);

  token_id hid = ast_id(head);

  if((hid != TK_TYPEPARAMREF) &&
    !((hid == TK_TYPEALIASREF) && (ast_child(ast_childidx(head, 1)) == NULL)))
    return true;

  bucket_memo_t local_seen;
  bucket_memo_init(&local_seen);
  bool hit_cycle = false;
  bool needs = arm_reaches_param_or_cycle_rec(m, ancestors, so_far, NULL,
    &local_seen, safe_memo, &hit_cycle);
  bucket_memo_free(&local_seen);
  return needs;
}

static possible_result_t mark_mod_cutoff(const possible_result_t* so_far,
  ast_t* type)
{
  possible_result_t r = *so_far;
  r.mod_cutoff = true;
  bucket_memo_t abs_memo[2];
  bucket_memo_init(&abs_memo[0]);
  bucket_memo_init(&abs_memo[1]);

  if(arm_is_purely_abstract(type, NULL, abs_memo, false))
    r.abstract_indet = true;
  else
    r.concrete_indet = true;

  bucket_memo_free(&abs_memo[0]);
  bucket_memo_free(&abs_memo[1]);
  return r;
}

static possible_order_t union_bucket(const possible_engine_t* engine,
  possible_union_t* u)
{
  if(!u->bucket_ready)
  {
    const guard_possible_check_t* chk =
      (engine->mode == POSSIBLE_MODE_PROPERTY) ? engine->u.check : NULL;
    u->bucket = classify_union_bucket(chk, &u->arms);
    u->bucket_ready = true;
  }

  return u->bucket;
}

static bool possible_is_standalone_context(const possible_result_t* so_far,
  uint64_t budget, bool in_multi_union, size_t mod_budget)
{
  return !in_multi_union && so_far_is_empty(so_far) &&
    all_params_unnarrowed(so_far->params) &&
    (budget == GUARD_POSSIBLE_BRANCH_BUDGET) &&
    (mod_budget == GUARD_POSSIBLE_MOD_BUDGET);
}

static bool possible_is_standalone(possible_todo_t todo,
  const possible_result_t* so_far, uint64_t budget, bool in_multi_union,
  const possible_list_t* entry)
{
  return (todo.types == NULL) && (todo.unions == NULL) &&
    possible_is_standalone_context(so_far, budget, in_multi_union,
      entry->mod_budget);
}

static size_t possible_standalone_slot(const possible_list_t* entry,
  uint8_t mod_state)
{
  return (size_t)(entry->in_constraint ? POSSIBLE_MOD_STATES : 0) +
    (size_t)mod_state;
}

// Unlinks `entry` from `todo->unions`; call restore_union after recursion
// because `prev` lives in an ancestor frame.
static void detach_union(possible_todo_t* todo, possible_union_t* prev,
  possible_union_t* entry)
{
  if(prev != NULL)
    prev->next = entry->next;
  else
    todo->unions = entry->next;
}

static void restore_union(possible_union_t* prev, possible_union_t* entry)
{
  if(prev != NULL)
    prev->next = entry;
}

// Checks a value whose type satisfies all types in `so_far->taken` and in
// `todo`. In POSSIBLE_MODE_SINGLE, returns GUARD_PROPERTY_FAILS on a definite
// GUARD_SINGLE_NONE, GUARD_PROPERTY_INDETERMINATE on budget cutoff or an
// indeterminate leaf without a concrete target, and GUARD_PROPERTY_HOLDS
// otherwise (also setting `single->saw_indet` on an indeterminate conflict).
static guard_property_t check_possible_engine(possible_engine_t* engine,
  possible_todo_t todo, const possible_result_t* so_far, uint64_t budget,
  bool in_multi_union, size_t* min_cycle_depth, size_t* min_param_dep,
  pass_opt_t* opt);

static guard_property_t check_possible_unions(possible_engine_t* engine,
  possible_todo_t todo, const possible_result_t* so_far, uint64_t budget,
  bool in_multi_union, size_t* min_cycle_depth, size_t* min_param_dep,
  pass_opt_t* opt)
{
  size_t multi_count = 0;
  bool check_presumed = (engine->mode == POSSIBLE_MODE_PROPERTY) &&
    so_far->presumed && !so_far->never && !so_far->concrete_indet;
  bool need_bucket = check_presumed || (todo.unions->next != NULL);
  bool all_unions_abstract = true;
  possible_union_t* best = NULL;
  possible_union_t* best_prev = NULL;
  possible_union_t* prev = NULL;

  for(possible_union_t* u = todo.unions; u != NULL; prev = u, u = u->next)
  {
    pony_assert(u->arms.count >= 2);
    multi_count++;

    if(need_bucket)
    {
      possible_order_t ub = union_bucket(engine, u);

      if(ub <= POSSIBLE_CONCRETE)
        all_unions_abstract = false;

      bool take = false;

      if(best == NULL)
        take = true;
      else if(ub != union_bucket(engine, best))
        take = ub < union_bucket(engine, best);
      else if(u->arms.count != best->arms.count)
        take = u->arms.count < best->arms.count;
      else
        take = strcmp(union_tiebreak_key(engine, u, opt),
          union_tiebreak_key(engine, best, opt)) < 0;

      if(take)
      {
        best = u;
        best_prev = prev;
      }
    } else {
      best = u;
      best_prev = prev;
    }
  }

  if(check_presumed && all_unions_abstract)
    return GUARD_PROPERTY_HOLDS;

  bool next_multi = in_multi_union || (multi_count >= 2);
  bool standalone_path = possible_is_standalone_context(so_far, budget,
    next_multi, best->mod_budget);
  uint64_t child_budget = budget;
  size_t compound_arms = 0;
  size_t div_arms = 0;
  bool skip_budgeted = false;
  bool arm_stack[8];
  bool* budgeted_arm = NULL;

  if(next_multi)
  {
    if(budget < (uint64_t)best->arms.count)
      return GUARD_PROPERTY_INDETERMINATE;

    child_budget = budget / (uint64_t)best->arms.count;
  } else {
    size_t arm_count = best->arms.count;
    budgeted_arm = (arm_count <= 8) ? arm_stack :
      (bool*)ponyint_pool_alloc_size(arm_count * sizeof(bool));
    bucket_memo_t no_union_memo[2];
    bucket_memo_init(&no_union_memo[0]);
    bucket_memo_init(&no_union_memo[1]);

    for(size_t i = 0; i < arm_count; i++)
    {
      budgeted_arm[i] = type_reaches_kind(best->arms.items[i], TK_UNIONTYPE,
        no_union_memo);

      if(budgeted_arm[i])
        compound_arms++;
    }

    bucket_memo_free(&no_union_memo[0]);
    bucket_memo_free(&no_union_memo[1]);

    if(compound_arms >= 2)
    {
      if(standalone_path)
      {
        bucket_memo_t safe_memo;
        bucket_memo_init(&safe_memo);

        for(size_t i = 0; i < arm_count; i++)
        {
          if(budgeted_arm[i])
          {
            budgeted_arm[i] = arm_needs_budget(best->arms.items[i],
              best->ancestors, so_far, &safe_memo);

            if(budgeted_arm[i])
              div_arms++;
          }
        }

        bucket_memo_free(&safe_memo);
      } else {
        div_arms = compound_arms;
      }

      if(div_arms >= 2)
      {
        if(budget < (uint64_t)div_arms)
          skip_budgeted = true;
        else
          child_budget = budget / (uint64_t)div_arms;
      }
    }
  }

  detach_union(&todo, best_prev, best);
  guard_property_t combined = skip_budgeted ?
    GUARD_PROPERTY_INDETERMINATE : GUARD_PROPERTY_HOLDS;
  engine->union_depth++;

  for(size_t i = 0; i < best->arms.count; i++)
  {
    bool use_div = (budgeted_arm != NULL) && (div_arms >= 2) &&
      budgeted_arm[i];

    if(skip_budgeted && use_div)
      continue;

    uint64_t arm_budget = (next_multi || use_div) ? child_budget : budget;
    possible_list_t next = member_in_place_of_union(best, best->arms.items[i]);
    todo.types = &next;
    guard_property_t r = check_possible_engine(engine, todo, so_far, arm_budget,
      next_multi, min_cycle_depth, min_param_dep, opt);
    combined = combine_branch_outcomes(combined, r);

    if(combined == GUARD_PROPERTY_FAILS)
      break;
  }

  engine->union_depth--;
  restore_union(best_prev, best);

  if((budgeted_arm != NULL) && (budgeted_arm != arm_stack))
    ponyint_pool_free_size(best->arms.count * sizeof(bool), budgeted_arm);

  return combined;
}

static guard_property_t check_possible_union(possible_engine_t* engine,
  possible_list_t* entry, possible_todo_t todo, const possible_result_t* so_far,
  uint64_t budget, bool in_multi_union, size_t* min_cycle_depth,
  size_t* min_param_dep, pass_opt_t* opt)
{
  possible_union_t u;
  u.self = entry->t.self;
  u.in_constraint = entry->in_constraint;
  u.modifier = entry->modifier;
  u.ancestors = entry->ancestors;
  u.mod_budget = entry->mod_budget;
  u.in_isect = entry->in_isect;
  u.mod_under_isect = entry->mod_under_isect;
  ast_vec_init(&u.arms);
  ast_vec_init(&u.owned);
  u.bucket = POSSIBLE_IRRELEVANT;
  u.bucket_ready = false;
  u.key = NULL;
  canonicalize_union_entry(engine, entry, &u.arms, &u.owned, opt);
  guard_property_t r;

  if(u.arms.count == 0)
  {
    r = check_possible_engine(engine, todo, so_far, budget, in_multi_union,
      min_cycle_depth, min_param_dep, opt);
  } else if(u.arms.count == 1) {
    possible_list_t next = member_in_place_of(entry, u.arms.items[0]);
    next.next = todo.types;
    todo.types = &next;
    r = check_possible_engine(engine, todo, so_far, budget, in_multi_union,
      min_cycle_depth, min_param_dep, opt);
  } else {
    u.next = todo.unions;
    todo.unions = &u;
    r = check_possible_engine(engine, todo, so_far, budget, in_multi_union,
      min_cycle_depth, min_param_dep, opt);
  }

  if(u.key != NULL)
    printbuf_free(u.key);

  ast_vec_free(&u.arms);
  free_owned_asts(&u.owned);
  return r;
}

static guard_property_t check_possible_isect(possible_engine_t* engine,
  possible_list_t* entry, possible_todo_t todo, const possible_result_t* so_far,
  uint64_t budget, bool in_multi_union, size_t* min_cycle_depth,
  size_t* min_param_dep, pass_opt_t* opt)
{
  ast_vec_t raw_members;
  ast_vec_init(&raw_members);
  collect_flat_children(entry->t.type, TK_ISECTTYPE, &raw_members);

  if(raw_members.count == 0)
  {
    ast_vec_free(&raw_members);
    return check_possible_engine(engine, todo, so_far, budget, in_multi_union,
      min_cycle_depth, min_param_dep, opt);
  }

  ast_vec_t members;
  ast_vec_init(&members);
  canonicalize_type_list(engine, &raw_members, &members, opt);
  ast_vec_free(&raw_members);

  size_t count = members.count;
  size_t branching_isects = 0;
  bucket_memo_t no_isect_memo[2];
  bucket_memo_init(&no_isect_memo[0]);
  bucket_memo_init(&no_isect_memo[1]);

  for(size_t i = 0; i < count; i++)
  {
    if(type_reaches_kind(members.items[i], TK_ISECTTYPE, no_isect_memo))
      branching_isects++;
  }

  bucket_memo_free(&no_isect_memo[0]);
  bucket_memo_free(&no_isect_memo[1]);
  size_t child_budget = (branching_isects >= 2) ?
    (entry->mod_budget / branching_isects) : entry->mod_budget;
  bool child_in_isect = entry->in_isect || (branching_isects >= 2);
  possible_list_t stack_list[8];
  size_t size = count * sizeof(possible_list_t);
  possible_list_t* list = (count <= 8) ? stack_list :
    (possible_list_t*)ponyint_pool_alloc_size(size);

  for(size_t i = 0; i < count; i++)
  {
    list[i] = member_in_place_of(entry, members.items[i]);
    list[i].mod_budget = child_budget;
    list[i].in_isect = child_in_isect;
    list[i].next = (i + 1 < count) ? &list[i + 1] : todo.types;
  }

  ast_vec_free(&members);
  todo.types = list;
  guard_property_t r = check_possible_engine(engine, todo, so_far, budget,
    in_multi_union, min_cycle_depth, min_param_dep, opt);

  if(list != stack_list)
    ponyint_pool_free_size(size, list);

  return r;
}

static guard_property_t check_possible_alias(possible_engine_t* engine,
  possible_list_t* entry, possible_todo_t todo, const possible_result_t* so_far,
  uint64_t budget, bool in_multi_union, size_t* min_cycle_depth,
  size_t* min_param_dep, pass_opt_t* opt)
{
  ast_t* type = entry->t.type;
  uint8_t mod_state = possible_mod_state(entry->modifier);
  size_t cyc = ancestor_alias_depth(entry->ancestors, type, mod_state);

  if(cyc != SIZE_MAX)
  {
    if(cyc < *min_cycle_depth)
      *min_cycle_depth = cyc;

    return check_possible_engine(engine, todo, so_far, budget, in_multi_union,
      min_cycle_depth, min_param_dep, opt);
  }

  bool is_param_alias = ast_child(ast_childidx(type, 1)) != NULL;

  if((entry->mod_under_isect || is_param_alias) && (entry->mod_budget == 0))
  {
    possible_result_t r = mark_mod_cutoff(so_far, type);
    return check_possible_engine(engine, todo, &r, budget, in_multi_union,
      min_cycle_depth, min_param_dep, opt);
  }

  if(has_taken_alias(so_far->aliases, type, entry->t.self, entry->in_constraint,
    entry->modifier, entry->mod_budget, entry->in_isect, entry->mod_under_isect,
    engine->mode == POSSIBLE_MODE_PROPERTY))
  {
    *min_cycle_depth = 0;
    return check_possible_engine(engine, todo, so_far, budget, in_multi_union,
      min_cycle_depth, min_param_dep, opt);
  }

  bool use_cache = (engine->union_depth > 0) &&
    possible_is_standalone(todo, so_far, budget, in_multi_union, entry);
  size_t slot = possible_standalone_slot(entry, mod_state);
  size_t type_hash = 0;
  size_t self_hash = 0;
  bool hashed = false;

  if(use_cache && (engine->standalone_alias != NULL))
  {
    type_hash = type_tree_hash(type);

    if(engine->mode == POSSIBLE_MODE_PROPERTY)
      self_hash = type_tree_hash(entry->t.self);

    hashed = true;
    guard_property_t cached;

    if(standalone_alias_get(engine, slot, type, type_hash, entry->t.self,
      self_hash, &cached))
      return cached;
  }

  ast_t* unfolded = typealias_unfold(type);

  if(unfolded == NULL)
    return check_possible_engine(engine, todo, so_far, budget, in_multi_union,
      min_cycle_depth, min_param_dep, opt);

  size_t cur_depth = (entry->ancestors != NULL) ?
    (entry->ancestors->depth + 1) : 1;
  possible_ancestor_t anc = {TK_TYPEALIASREF, type, mod_state, cur_depth,
    entry->ancestors};
  possible_list_t next = in_place_of(entry, unfolded);
  next.ancestors = &anc;
  next.next = todo.types;
  todo.types = &next;

  possible_alias_t alias = {type, entry->t.self, entry->in_constraint,
    entry->modifier, entry->mod_budget, entry->in_isect, entry->mod_under_isect,
    so_far->aliases};
  possible_result_t with_alias = *so_far;
  with_alias.aliases = &alias;

  size_t child_min_cycle = SIZE_MAX;
  size_t child_param_dep = SIZE_MAX;
  guard_property_t r = check_possible_engine(engine, todo, &with_alias, budget,
    in_multi_union, &child_min_cycle, &child_param_dep, opt);
  ast_free_unattached(unfolded);

  if(child_min_cycle < *min_cycle_depth)
    *min_cycle_depth = child_min_cycle;

  if(child_param_dep < *min_param_dep)
    *min_param_dep = child_param_dep;

  if(use_cache && (child_min_cycle >= cur_depth) &&
    (child_param_dep >= cur_depth) && (r != GUARD_PROPERTY_FAILS))
  {
    if(!hashed)
    {
      type_hash = type_tree_hash(type);

      if(engine->mode == POSSIBLE_MODE_PROPERTY)
        self_hash = type_tree_hash(entry->t.self);
    }

    standalone_alias_put(engine, slot, type, type_hash, entry->t.self,
      self_hash, r);
  }

  return r;
}

static guard_property_t check_possible_arrow(possible_engine_t* engine,
  possible_list_t* entry, possible_todo_t todo, const possible_result_t* so_far,
  uint64_t budget, bool in_multi_union, size_t* min_cycle_depth,
  size_t* min_param_dep, pass_opt_t* opt)
{
  ast_t* type = entry->t.type;

  if(entry->mod_budget == 0)
  {
    possible_result_t r = mark_mod_cutoff(so_far, type);
    return check_possible_engine(engine, todo, &r, budget, in_multi_union,
      min_cycle_depth, min_param_dep, opt);
  }

  if(has_taken_arrow(so_far->arrows, type, entry->t.self, entry->modifier,
    entry->mod_budget, entry->in_isect, entry->mod_under_isect,
    engine->mode == POSSIBLE_MODE_PROPERTY))
  {
    *min_cycle_depth = 0;
    return check_possible_engine(engine, todo, so_far, budget, in_multi_union,
      min_cycle_depth, min_param_dep, opt);
  }

  // A viewpoint changes only the capability.
  possible_modifier_t modifier = {false, type, entry->modifier};
  possible_list_t next = in_place_of(entry, ast_childidx(type, 1));
  next.modifier = &modifier;

  if(entry->in_isect)
    next.mod_under_isect = true;

  next.next = todo.types;
  todo.types = &next;
  possible_arrow_t arrow = {type, entry->t.self, entry->modifier,
    entry->mod_budget, entry->in_isect, entry->mod_under_isect, so_far->arrows};
  possible_result_t with_arrow = *so_far;
  with_arrow.arrows = &arrow;
  return check_possible_engine(engine, todo, &with_arrow, budget,
    in_multi_union, min_cycle_depth, min_param_dep, opt);
}

static guard_property_t check_possible_typeparam(possible_engine_t* engine,
  possible_list_t* entry, possible_todo_t todo, const possible_result_t* so_far,
  uint64_t budget, bool in_multi_union, size_t* min_cycle_depth,
  size_t* min_param_dep, pass_opt_t* opt)
{
  ast_t* type = entry->t.type;
  ast_t* def = (ast_t*)ast_data(type);

  if((def == NULL) || (typeparam_constraint(type) == NULL))
    return check_possible_engine(engine, todo, so_far, budget, in_multi_union,
      min_cycle_depth, min_param_dep, opt);

  uint8_t mod_state = possible_mod_state_with_tp(entry->modifier, type);
  size_t cyc = ancestor_tp_depth(entry->ancestors, def, mod_state);

  if(cyc != SIZE_MAX)
  {
    if(cyc < *min_cycle_depth)
      *min_cycle_depth = cyc;

    return check_possible_engine(engine, todo, so_far, budget, in_multi_union,
      min_cycle_depth, min_param_dep, opt);
  }

  bool plain = is_plain_typeparamref(type);

  if((!plain || entry->mod_under_isect) && (entry->mod_budget == 0))
  {
    possible_result_t r = mark_mod_cutoff(so_far, type);
    return check_possible_engine(engine, todo, &r, budget, in_multi_union,
      min_cycle_depth, min_param_dep, opt);
  }

  if(has_taken_param(so_far->params, def, type, entry->t.self, entry->modifier,
    entry->mod_budget, entry->in_isect, entry->mod_under_isect,
    engine->mode == POSSIBLE_MODE_PROPERTY))
  {
    // ancestor_tp_depth handles ancestor cycles earlier; do not cache a match
    // here standalone because it depends on outer `so_far` context.
    *min_cycle_depth = 0;
    return check_possible_engine(engine, todo, so_far, budget, in_multi_union,
      min_cycle_depth, min_param_dep, opt);
  }

  // An explicit capability on `type` can refute primitives/actors via
  // `param_cap_refutes_branch`, and `slot` does not distinguish `Q val` from
  // `Q ref`; skip `standalone_tp` for active explicit-cap references.
  bool has_explicit_cap = type_has_active_explicit_cap(type, entry->modifier);
  bool use_cache = (engine->union_depth > 0) && !has_explicit_cap &&
    possible_is_standalone(todo, so_far, budget, in_multi_union, entry);
  size_t slot = possible_standalone_slot(entry, mod_state);
  size_t self_hash = 0;
  bool hashed = false;

  if(use_cache && (engine->standalone_tp != NULL))
  {
    if(engine->mode == POSSIBLE_MODE_PROPERTY)
      self_hash = type_tree_hash(entry->t.self);

    hashed = true;
    guard_property_t cached;

    if(standalone_tp_get(engine, slot, def, entry->t.self, self_hash, &cached))
      return cached;
  }

  // This takes one constraint at a time, because typeparam_constraint goes
  // past a B! in the constraint of another type parameter. A B! refers to
  // the same objects as a B, and only the capability can be different.
  size_t cur_depth = (entry->ancestors != NULL) ?
    (entry->ancestors->depth + 1) : 1;
  possible_ancestor_t anc = {TK_TYPEPARAMREF, def, mod_state, cur_depth,
    entry->ancestors};
  possible_list_t next = in_place_of(entry, ast_childidx(def, 1));
  next.in_constraint = true;
  next.ancestors = &anc;

  possible_modifier_t modifier = {typeparamref_is_alias_only(type), type,
    entry->modifier};

  if(!plain)
  {
    next.modifier = &modifier;

    if(entry->in_isect)
      next.mod_under_isect = true;
  }

  next.next = todo.types;
  todo.types = &next;
  possible_param_t param = {type, def, entry->t.self, entry->modifier,
    cur_depth, entry->mod_budget, entry->in_isect, entry->mod_under_isect,
    so_far->params};
  possible_result_t with_param = *so_far;
  with_param.params = &param;

  size_t child_min_cycle = SIZE_MAX;
  size_t child_param_dep = SIZE_MAX;
  guard_property_t r = check_possible_engine(engine, todo, &with_param, budget,
    in_multi_union, &child_min_cycle, &child_param_dep, opt);

  if(child_min_cycle < *min_cycle_depth)
    *min_cycle_depth = child_min_cycle;

  if(child_param_dep < *min_param_dep)
    *min_param_dep = child_param_dep;

  if(use_cache && (child_min_cycle >= cur_depth) &&
    (child_param_dep >= cur_depth) && (r != GUARD_PROPERTY_FAILS))
  {
    if(!hashed && (engine->mode == POSSIBLE_MODE_PROPERTY))
      self_hash = type_tree_hash(entry->t.self);

    standalone_tp_put(engine, slot, def, entry->t.self, self_hash, r);
  }

  return r;
}

static guard_property_t check_possible_engine(possible_engine_t* engine,
  possible_todo_t todo, const possible_result_t* so_far, uint64_t budget,
  bool in_multi_union, size_t* min_cycle_depth, size_t* min_param_dep,
  pass_opt_t* opt)
{
  pony_assert(((engine->mode == POSSIBLE_MODE_PROPERTY) &&
    (engine->u.check != NULL)) || ((engine->mode == POSSIBLE_MODE_SINGLE) &&
    (engine->u.single != NULL)));

  if(todo.types == NULL)
  {
    if(todo.unions == NULL)
    {
      if(engine->mode == POSSIBLE_MODE_SINGLE)
        return check_single_leaf(engine->u.single, so_far, min_param_dep, opt);

      return check_property_leaf(engine->u.check, so_far, min_param_dep, opt);
    }

    return check_possible_unions(engine, todo, so_far, budget, in_multi_union,
      min_cycle_depth, min_param_dep, opt);
  }

  possible_list_t* entry = todo.types;
  ast_t* type = entry->t.type;
  todo.types = entry->next;

  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
      return check_possible_union(engine, entry, todo, so_far, budget,
        in_multi_union, min_cycle_depth, min_param_dep, opt);

    case TK_ISECTTYPE:
      return check_possible_isect(engine, entry, todo, so_far, budget,
        in_multi_union, min_cycle_depth, min_param_dep, opt);

    case TK_TYPEALIASREF:
      return check_possible_alias(engine, entry, todo, so_far, budget,
        in_multi_union, min_cycle_depth, min_param_dep, opt);

    case TK_ARROW:
      return check_possible_arrow(engine, entry, todo, so_far, budget,
        in_multi_union, min_cycle_depth, min_param_dep, opt);

    case TK_TYPEPARAMREF:
      return check_possible_typeparam(engine, entry, todo, so_far, budget,
        in_multi_union, min_cycle_depth, min_param_dep, opt);

    default: {}
  }

  bool is_trackable = (ast_id(type) == TK_NOMINAL) ||
    (ast_id(type) == TK_TUPLETYPE);

  if(is_trackable && has_taken_entry(so_far->taken, entry,
    engine->mode == POSSIBLE_MODE_PROPERTY))
    return check_possible_engine(engine, todo, so_far, budget, in_multi_union,
      min_cycle_depth, min_param_dep, opt);

  possible_result_t r = *so_far;
  possible_taken_t taken = {entry, so_far->taken};

  // Refute pairwise conflicts before invoking the property callback so dead
  // branches do not trigger stateful caller work (such as method checks).
  if(is_trackable)
  {
    for(possible_taken_t* t = taken.next; t != NULL; t = t->next)
    {
      guard_rel_t unsat = never_both(t->entry, entry, opt);

      if(unsat == GUARD_REL_YES)
        return GUARD_PROPERTY_HOLDS;

      if(unsat == GUARD_REL_INDETERMINATE)
        r.branch_sat_indet = true;
    }

    r.taken = &taken;
  }

  if(engine->mode == POSSIBLE_MODE_PROPERTY)
  {
    switch(engine->u.check->check(&entry->t, engine->u.check->arg, opt))
    {
      case GUARD_PROPERTY_HOLDS:
        return GUARD_PROPERTY_HOLDS;

      case GUARD_PROPERTY_PRESUMED:
        r.presumed = true;
        break;

      case GUARD_PROPERTY_NEVER:
        if(!r.never)
          r.failed = &entry->t;

        r.never = true;
        break;

      case GUARD_PROPERTY_FAILS:
        if(r.failed == NULL)
          r.failed = &entry->t;
        break;

      case GUARD_PROPERTY_INDETERMINATE:
        if(is_concrete_nominal(type))
          r.concrete_indet = true;
        else
          r.abstract_indet = true;
        break;

      case GUARD_PROPERTY_UNKNOWN: {}
    }
  }

  return check_possible_engine(engine, todo, &r, budget, in_multi_union,
    min_cycle_depth, min_param_dep, opt);
}

guard_property_t guard_check_possible_types(
  const guard_possible_check_t* check, ast_t* type, pass_opt_t* opt)
{
  possible_engine_t engine;
  memset(&engine, 0, sizeof(engine));
  engine.mode = POSSIBLE_MODE_PROPERTY;
  engine.u.check = check;
  possible_list_t first = {{type, type}, false, NULL, NULL,
    GUARD_POSSIBLE_MOD_BUDGET, false, false, NULL};
  possible_todo_t todo = {&first, NULL};
  possible_result_t none;
  memset(&none, 0, sizeof(none));
  size_t min_cycle_depth = SIZE_MAX;
  size_t min_param_dep = SIZE_MAX;
  guard_property_t r = check_possible_engine(&engine, todo, &none,
    GUARD_POSSIBLE_BRANCH_BUDGET, false, &min_cycle_depth, &min_param_dep,
    opt);
  possible_engine_destroy(&engine);
  return r;
}

guard_single_t guard_find_single_concrete_type(ast_t* type,
  astlist_t** targets, pass_opt_t* opt)
{
  if(targets != NULL)
    *targets = NULL;

  if(type == NULL)
    return GUARD_SINGLE_NONE;

  if(ast_id(type) == TK_TUPLETYPE)
    return GUARD_SINGLE_NONE;

  if(ast_id(type) == TK_NOMINAL)
  {
    if(!is_concrete_nominal(type))
      return GUARD_SINGLE_NONE;

    if(targets != NULL)
      *targets = astlist_push(NULL, ast_dup(type));

    return GUARD_SINGLE_OK;
  }

  if(ast_id(type) == TK_UNIONTYPE)
  {
    ast_t* first_arm = NULL;
    bool all_direct_nominal = true;

    for(ast_t* m = ast_child(type); m != NULL; m = ast_sibling(m))
    {
      if(ast_id(m) == TK_TUPLETYPE)
        return GUARD_SINGLE_NONE;

      if(ast_id(m) != TK_NOMINAL)
      {
        all_direct_nominal = false;
        break;
      }

      if(!is_concrete_nominal(m))
        return GUARD_SINGLE_NONE;

      if(first_arm == NULL)
      {
        first_arm = m;
      } else if(ast_data(m) != ast_data(first_arm)) {
        return GUARD_SINGLE_NONE;
      } else if(!type_assume_same(ast_childidx(m, 2),
        ast_childidx(first_arm, 2), true)) {
        all_direct_nominal = false;
        break;
      }
    }

    if(all_direct_nominal && (first_arm != NULL))
    {
      if(targets != NULL)
        *targets = astlist_push(NULL, ast_dup(first_arm));

      return GUARD_SINGLE_OK;
    }
  }

  single_state_t single = {NULL, false, false, false};
  possible_engine_t engine;
  memset(&engine, 0, sizeof(engine));
  engine.mode = POSSIBLE_MODE_SINGLE;
  engine.u.single = &single;
  possible_list_t first = {{type, type}, false, NULL, NULL,
    GUARD_POSSIBLE_MOD_BUDGET, false, false, NULL};
  possible_todo_t todo = {&first, NULL};
  possible_result_t none;
  memset(&none, 0, sizeof(none));
  size_t min_cycle_depth = SIZE_MAX;
  size_t min_param_dep = SIZE_MAX;
  guard_property_t r = check_possible_engine(&engine, todo, &none,
    GUARD_POSSIBLE_BRANCH_BUDGET, false, &min_cycle_depth, &min_param_dep,
    opt);
  possible_engine_destroy(&engine);

  if(r == GUARD_PROPERTY_FAILS)
  {
    single_targets_free(single.targets);
    return GUARD_SINGLE_NONE;
  }

  if(single.saw_indet || (r == GUARD_PROPERTY_INDETERMINATE))
  {
    single_targets_free(single.targets);
    return GUARD_SINGLE_INDETERMINATE;
  }

  if(!single.has_definite_branch)
  {
    single_targets_free(single.targets);
    return single.has_indet_branch ? GUARD_SINGLE_INDETERMINATE :
      GUARD_SINGLE_NONE;
  }

  if(targets != NULL)
  {
    astlist_t* out = NULL;

    for(single_target_t* p = single.targets; p != NULL; )
    {
      single_target_t* next = p->next;
      out = astlist_push(out, p->type);
      POOL_FREE(single_target_t, p);
      p = next;
    }

    *targets = out;
  } else {
    single_targets_free(single.targets);
  }

  return GUARD_SINGLE_OK;
}

void guard_targets_free(astlist_t* targets)
{
  for(astlist_t* p = targets; p != NULL; p = astlist_next(p))
    ast_free_unattached(astlist_data(p));

  astlist_free(targets);
}

// Remove the clauses that say nothing about `params`: the ones that name none
// of them, and none of the type parameters that other clauses or constraints
// connect to them. `tps` is as in parts_rule_each_other_out.
static void keep_connected_clauses(guard_parts_t* parts, ast_vec_t* params,
  ast_t* tps)
{
  ast_vec_t connected;
  ast_vec_init(&connected);

  for(size_t i = 0; i < params->count; i++)
    ast_vec_push(&connected, params->items[i]);

  size_t before;

  do
  {
    before = connected.count;
    collect_related_typeparams(&connected);

    // The constraint of a method's type parameter can name one of the type's,
    // and collect_related_typeparams looks only beside that one.
    for(ast_t* tp = (tps != NULL) ? ast_child(tps) : NULL; tp != NULL;
      tp = ast_sibling(tp))
    {
      if(!has_typeparam(&connected, tp) &&
        names_typeparam(ast_childidx(tp, 1), &connected))
      {
        ast_vec_push(&connected, tp);
        collect_typeparams(ast_childidx(tp, 1), &connected);
      }
    }

    for(size_t i = 0; i < parts->subs.count; i++)
    {
      if(names_typeparam(parts->subs.items[i], &connected) ||
        names_typeparam(parts->sups.items[i], &connected))
      {
        collect_typeparams(parts->subs.items[i], &connected);
        collect_typeparams(parts->sups.items[i], &connected);
      }
    }
  } while(connected.count > before);

  size_t kept = 0;

  for(size_t i = 0; i < parts->subs.count; i++)
  {
    ast_t* sub = parts->subs.items[i];
    ast_t* sup = parts->sups.items[i];

    // The left side of a connected clause has been added.
    if(names_typeparam(sub, &connected))
    {
      parts->subs.items[kept] = sub;
      parts->sups.items[kept] = sup;
      kept++;
    } else {
      ast_free_unattached(sub);
      ast_free_unattached(sup);
    }
  }

  parts->subs.count = kept;
  parts->sups.count = kept;
  ast_vec_free(&connected);
}

// Returns GUARD_REL_YES if, for every alternative of `guard`, its clauses and
// the `count` clauses can't all hold, GUARD_REL_NO if some alternative can
// hold, or GUARD_REL_INDETERMINATE if a check stopped before deciding. `owner`
// is as in guard_alt_parts, and `tps` as in parts_rule_each_other_out_3val.
// `related` says whether to use parts_rule_each_other_out_3val. If `about`
// isn't NULL, only the clauses that are connected to those type parameters
// count.
static guard_rel_t clauses_never_hold_rel(ast_t* guard, ast_t* owner,
  ast_t** subs, ast_t** sups, size_t count, ast_t* tps, bool related,
  ast_vec_t* about, pass_opt_t* opt)
{
  size_t alt_count = guard_alt_count(guard);
  guard_rel_t res = GUARD_REL_YES;

  for(size_t i = 0; (res != GUARD_REL_NO) && (i < alt_count); i++)
  {
    ast_t* alt = guard_alt(guard, i);
    guard_parts_t parts;

    if(alt != NULL)
      guard_alt_parts(alt, owner, NULL, NULL, &parts, opt);
    else
      guard_parts_init(&parts);

    for(size_t j = 0; j < count; j++)
      guard_split_clause(ast_dup(subs[j]), ast_dup(sups[j]), &parts, opt);

    if(about != NULL)
      keep_connected_clauses(&parts, about, tps);

    size_t total = parts.subs.count;
    guard_rel_t alt_never = GUARD_REL_NO;

    if(total > 0)
    {
      alt_never = guard_conjunction_unsatisfiable(parts.subs.items,
        parts.sups.items, total, opt);

      if((alt_never != GUARD_REL_YES) && related)
      {
        guard_rel_t pr = parts_rule_each_other_out_3val(parts.subs.items,
          parts.sups.items, total, tps, true, true, opt);
        alt_never = guard_rel_or(alt_never, pr);
      }
    }

    res = guard_rel_and(res, alt_never);
    guard_parts_free(&parts);
  }

  return res;
}

static bool clauses_never_hold(ast_t* guard, ast_t* owner, ast_t** subs,
  ast_t** sups, size_t count, ast_t* tps, bool related,
  ast_vec_t* about, pass_opt_t* opt)
{
  return clauses_never_hold_rel(guard, owner, subs, sups, count, tps, related,
    about, opt) == GUARD_REL_YES;
}

bool guard_with_clauses_unsatisfiable(ast_t* guard, ast_t** subs,
  ast_t** sups, size_t count, pass_opt_t* opt)
{
  ast_t* method = opt->check.frame->method;
  ast_t* tps = NULL;

  // The type parameters of an object literal or a lambda can have a narrowing
  // as their declared constraint.
  bool related = !ast_checkflag(opt->check.frame->type,
    AST_FLAG_OBJECT_LITERAL);

  if(method != NULL)
    tps = ast_childidx(method, 2);

  return clauses_never_hold(guard, NULL, subs, sups, count, tps, related, NULL,
    opt);
}

guard_rel_t guard_never_runs_rel(ast_t* at, ast_t* a, ast_t* b,
  pass_opt_t* opt)
{
  ast_t* method = ast_parent(at);
  ast_t* part = at;

  while((method != NULL) && (ast_id(method) != TK_FUN) &&
    (ast_id(method) != TK_BE) && (ast_id(method) != TK_NEW))
  {
    part = method;
    method = ast_parent(method);
  }

  if(method == NULL)
    return GUARD_REL_NO;

  // The guard is evaluated to select the method, so a type in it is used even
  // if no type arguments meet the guard.
  ast_t* guard = ast_childidx(method, 5);

  if(part == guard)
    guard = NULL;

  ast_vec_t subs;
  ast_vec_t sups;
  ast_vec_init(&subs);
  ast_vec_init(&sups);

  for(ast_t* p = typeparam_then_iftype(at, NULL); p != NULL;
    p = typeparam_then_iftype(p, NULL))
  {
    ast_vec_push(&subs, ast_child(p));
    ast_vec_push(&sups, ast_childidx(p, 1));
  }

  ast_vec_t about;
  ast_vec_init(&about);
  collect_typeparams(a, &about);

  if(b != NULL)
    collect_typeparams(b, &about);

  guard_rel_t never = clauses_never_hold_rel(guard, NULL, subs.items,
    sups.items, subs.count, ast_childidx(method, 2), true, &about, opt);
  ast_vec_free(&about);
  ast_vec_free(&subs);
  ast_vec_free(&sups);
  return never;
}

bool guard_never_runs_ex(ast_t* at, ast_t* a, ast_t* b, bool* out_indet,
  pass_opt_t* opt)
{
  guard_rel_t rel = guard_never_runs_rel(at, a, b, opt);

  if((rel == GUARD_REL_INDETERMINATE) && (out_indet != NULL))
    *out_indet = true;

  return rel == GUARD_REL_YES;
}

bool guard_never_runs(ast_t* at, ast_t* a, ast_t* b, pass_opt_t* opt)
{
  return guard_never_runs_rel(at, a, b, opt) == GUARD_REL_YES;
}

bool guard_never_holds(ast_t* method, pass_opt_t* opt)
{
  return clauses_never_hold(ast_childidx(method, 5), method, NULL, NULL, 0,
    ast_childidx(method, 2), true, NULL, opt);
}

static bool guard_has_same_tree(astlist_t* list, ast_t* type)
{
  for(; list != NULL; list = astlist_next(list))
  {
    if(guard_same_tree(astlist_data(list), type, NULL))
      return true;
  }

  return false;
}

// Whether `mode` compares a recursive alias as written, not by what it names. A
// `!` or a `^` that makes no difference for the alias doesn't count
// (typealias_caps_agree).
static bool guard_keeps_recursive(guard_agree_mode_t mode)
{
  return (mode != AGREE_SAME) && (mode != AGREE_EQUIVALENT);
}

// Whether a comparison looks at what `alias` names. Only a recursive alias can
// stay closed. It opens in each mode if it can't have the capability that is
// written on it.
static bool guard_alias_opens(ast_t* alias, guard_agree_mode_t mode)
{
  return !guard_keeps_recursive(mode) ||
    !typealias_is_recursive((ast_t*)ast_data(alias)) ||
    typealias_needs_open(alias, pass_active_opt());
}

// Whether a comparison in `mode` joins the equivalent tuples in a union. Inside
// a join, only AGREE_MERGE_EQUIVALENT does, because with a recursive alias, the
// comparison could need the same join again. guard_join_tuples repeats the join
// instead.
static bool guard_joins_tuples(guard_agree_mode_t mode)
{
  return (mode == AGREE_MERGE_EQUIVALENT) || (guard_joining == NULL);
}

// Whether opening `alias` stops at a recursive alias.
static bool guard_opens_to_recursive(ast_t* alias, guard_agree_mode_t mode)
{
  return guard_keeps_recursive(mode) &&
    !typealias_is_recursive((ast_t*)ast_data(alias));
}

// What `alias` names, if guard_alias_opens. The caller frees it.
static ast_t* guard_open_alias(ast_t* alias, guard_agree_mode_t mode)
{
  return guard_opens_to_recursive(alias, mode) ?
    typealias_unfold_nested_keep_recursive(alias) :
    typealias_unfold_nested(alias);
}

// What guard_collect_members needs to know for each member.
typedef struct guard_collect_t
{
  token_id kind;
  guard_agree_mode_t mode;

  // The comparison that this is for. NULL if equivalent tuples stay apart.
  const guard_agree_t* with;
  pass_opt_t* opt;

  // Set if ponyc can't tell whether the tuples in the body of a recursive alias
  // are equivalent.
  bool undecided;

  astlist_t* owned;
  astlist_t* seen;
} guard_collect_t;

static ast_t* guard_join_tuples(ast_t* type, const guard_agree_t* with,
  bool* undecided, pass_opt_t* opt);

// Collect the members of a union or intersection, through aliases, each of them
// once. Aliases can name the same alias in more than one way, so without
// `seen`, the number of members can double with each level. The caller frees
// `owned`, the types in it and `seen`.
static void guard_collect_members(ast_t* node, guard_collect_t* collect,
  astlist_t** members)
{
  if(ast_id(node) == collect->kind)
  {
    for(ast_t* child = ast_child(node); child != NULL;
      child = ast_sibling(child))
      guard_collect_members(child, collect, members);

    return;
  }

  bool view = viewpoint_can_open(node);

  if(view || ((ast_id(node) == TK_TYPEALIASREF) &&
    guard_alias_opens(node, collect->mode)))
  {
    if(guard_has_same_tree(collect->seen, node))
      return;

    collect->seen = astlist_push(collect->seen, node);
    bool recursive = !view && typealias_is_recursive((ast_t*)ast_data(node));
    ast_t* opened;

    // An alias for a recursive one opens in two steps.
    if(view)
      opened = viewpoint_open(node, NULL);
    else if(recursive)
      opened = guard_open_alias(node, collect->mode);
    else
      opened = typealias_unfold_nested_keep_recursive(node);

    if(opened != NULL)
    {
      collect->owned = astlist_push(collect->owned, opened);

      // The tuples in the body of a recursive alias are joined with each other,
      // and not with those around the alias.
      if(recursive && (collect->with != NULL) &&
        guard_joins_tuples(collect->mode))
        opened = guard_join_tuples(opened, collect->with, &collect->undecided,
          collect->opt);

      if((ast_id(opened) == collect->kind) ||
        ((ast_id(opened) == TK_TYPEALIASREF) &&
        guard_alias_opens(opened, collect->mode)))
      {
        guard_collect_members(opened, collect, members);
        return;
      }
    }
  }

  if(!guard_has_same_tree(*members, node))
    *members = astlist_push(*members, node);
}

static void guard_collect_free(guard_collect_t* collect)
{
  for(astlist_t* o = collect->owned; o != NULL; o = astlist_next(o))
    ast_free_unattached(astlist_data(o));

  astlist_free(collect->owned);
  astlist_free(collect->seen);
}

void guard_typeexpr_members(ast_t* type, token_id t, astlist_t** members,
  astlist_t** owned)
{
  guard_collect_t collect = {t, AGREE_MERGE, NULL, NULL, false, *owned, NULL};
  guard_collect_members(type, &collect, members);
  *owned = collect.owned;
  astlist_free(collect.seen);
}

// Whether `type` names one of the type parameters `tps`.
static bool guard_names_typeparam(ast_t* type, ast_t* tps)
{
  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    ast_t* root = typeparam_root((ast_t*)ast_data(type));
    return typeparam_root_index(tps, root) >= 0;
  }

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    if(guard_names_typeparam(child, tps))
      return true;
  }

  return false;
}

// is_constructable for the type parameter `ref`, from the `a_tps` of its lambda
// types if `use_a` is set, or else from the `b_tps`. A constraint can lead
// through many others, and one comparison can need the same ones many times.
//
// If a type argument of an alias changes the constraint of a type parameter,
// the method declares a copy that has the new one, and is_constructable goes by
// that. So this doesn't need is_constructable_in.
static bool guard_binder_constructable(guard_binder_ref_t ref, bool use_a)
{
  guard_binders_t* binders = ref.binders;
  size_t count = ast_childcount(binders->a_tps);

  if(binders->constructable == NULL)
  {
    binders->constructable = (uint8_t*)ponyint_pool_alloc_size(count * 2);
    memset(binders->constructable, 0, count * 2);
  }

  uint8_t* found =
    &binders->constructable[(use_a ? 0 : count) + (size_t)ref.index];

  if(*found == 0)
  {
    ast_t* tps = use_a ? binders->a_tps : binders->b_tps;
    *found = is_constructable(ast_childidx(tps, (size_t)ref.index)) ? 1 : 2;
  }

  return *found == 1;
}

// Whether the type parameter `r->to` can stand for `r->from`, going by what the
// `a_tps` of their lambda types declare if `use_a` is set, or else the `b_tps`.
static bool guard_renamed_typeparam(const guard_renamed_t* r, bool use_a,
  same_tree_env_t* env, guard_agree_mode_t mode)
{
  if(guard_counts_lambda_calls(mode) &&
    (guard_binder_constructable(r->to, use_a) !=
    guard_binder_constructable(r->from, use_a)))
    return false;

  ast_t* to = use_a ? r->to.binders->a_tps : r->to.binders->b_tps;
  ast_t* from = use_a ? r->from.binders->a_tps : r->from.binders->b_tps;
  env->renaming->use_a = use_a;
  return guard_same_tree_by(
    ast_childidx(ast_childidx(to, (size_t)r->to.index), 1),
    ast_childidx(ast_childidx(from, (size_t)r->from.index), 1), env);
}

// Whether `a` and `b`, inside the lambda types `binders`, are the pair `p`
// except for which type parameters of lambda types they name. The constraints
// of those have to match in the same way. A recursive alias can pass a type
// parameter of its generic lambda type to itself. Each opening then has a new
// lambda type, and the pair names the type parameter of that one. So it's a
// different pair, even if it's the same tree. False if there isn't enough work
// left to find out.
//
// If `b_tps` is `a_tps`, only the constraints of `a` count, because the types
// in `b` name those type parameters.
static bool guard_renamed_pair(ast_t* a, ast_t* b,
  guard_binders_t* binders, const guard_pair_t* p,
  const guard_agree_t* with, size_t* work)
{
  guard_renaming_t renaming = {p->binders, binders, true, NULL, NULL};
  same_tree_env_t env = {NULL, &renaming};
  bool same = guard_same_tree_by(a, p->a, &env);
  renaming.use_a = false;
  same = same && guard_same_tree_by(b, p->b, &env);

  // The constraints can name more type parameters, which are added at the end.
  for(guard_renamed_t* r = renaming.first; same && (r != NULL); r = r->next)
  {
    if(*work == 0)
    {
      same = false;
      break;
    }

    (*work)--;

    // A lambda type further in can have the same type parameters, but a
    // constraint never refers to those.
    renaming.to = r->to.binders;
    renaming.from = r->from.binders;
    same = guard_renamed_typeparam(r, true, &env, with->mode) &&
      guard_renamed_typeparam(r, false, &env, with->mode);
  }

  while(renaming.first != NULL)
  {
    guard_renamed_t* next = renaming.first->next;
    POOL_FREE(guard_renamed_t, renaming.first);
    renaming.first = next;
  }

  return same;
}

typedef struct guard_hash_env_t
{
  guard_binders_t* binders;
  bool use_a;
} guard_hash_env_t;

// For type_tree_hash_hooked. All type parameters of lambda types have the same
// hash, because guard_renamed_pair can match one with another.
static bool guard_hash_ref(ast_t* ref, size_t* result, void* env)
{
  guard_hash_env_t* in = (guard_hash_env_t*)env;
  guard_binder_ref_t found = guard_find_binder(in->binders, ref, in->use_a);
  *result = (found.binders != NULL) ? 1 :
    ponyint_hash_ptr(typeparam_root((ast_t*)ast_data(ref)));
  return true;
}

static size_t guard_finished_hash(ast_t* a, ast_t* b,
  guard_binders_t* binders)
{
  guard_hash_env_t in = {binders, true};
  type_tree_hook_t hook = {NULL, guard_hash_ref, &in};
  size_t hash = type_tree_hash_hooked(a, &hook);
  in.use_a = false;
  return ponyint_hash_size((hash * 31) ^ type_tree_hash_hooked(b, &hook));
}

// The pair in `finished` that guard_renamed_pair matches with `a` and `b`, or
// NULL. Two pairs that match can still have a different hash, for example
// because of AST_FLAG_DEFAULT_TYPEARG. Then this doesn't find the pair, and
// it's compared again.
static guard_finished_t* guard_find_finished(ast_t* a, ast_t* b,
  guard_binders_t* binders, const guard_agree_t* with)
{
  guard_shared_t* shared = with->shared;

  if((shared->finished == NULL) ||
    ((binders != NULL) && (shared->search == 0)))
    return NULL;

  size_t hash = guard_finished_hash(a, b, binders);
  guard_finished_t* f = shared->finished[hash % GUARD_FINISHED_BUCKETS];

  for(; f != NULL; f = f->next)
  {
    if(f->hash != hash)
      continue;

    if(guard_renamed_pair(a, b, binders, &f->types, with, &shared->search))
      return f;

    if((binders != NULL) && (shared->search > 0))
      shared->search--;
  }

  return NULL;
}

static void guard_add_finished(const guard_pair_t* types, bool agree,
  guard_shared_t* shared)
{
  if(shared->finished == NULL)
  {
    size_t size = GUARD_FINISHED_BUCKETS * sizeof(guard_finished_t*);
    shared->finished = (guard_finished_t**)ponyint_pool_alloc_size(size);
    memset(shared->finished, 0, size);
  }

  guard_finished_t* f = POOL_ALLOC(guard_finished_t);
  memset(f, 0, sizeof(guard_finished_t));
  f->types.a = ast_dup(types->a);
  f->types.b = ast_dup(types->b);
  f->types.binders = types->binders;
  f->hash = guard_finished_hash(types->a, types->b, types->binders);
  f->agree = agree;

  guard_finished_t** bucket =
    &shared->finished[f->hash % GUARD_FINISHED_BUCKETS];
  f->next = *bucket;
  *bucket = f;

  if(agree)
  {
    f->older = shared->finished_agree;
    shared->finished_agree = f;
  }

  // One that is kept has all of its outer ones kept too.
  for(guard_binders_t* b = types->binders; (b != NULL) && !b->keep;
    b = b->outer)
    b->keep = true;
}

static void guard_finished_free(guard_finished_t* f)
{
  ast_free_unattached(f->types.a);
  ast_free_unattached(f->types.b);
  POOL_FREE(guard_finished_t, f);
}

// Drop the pairs in `finished` that agree and were added after `newest` (see
// guard_finished_t).
static void guard_drop_finished(guard_shared_t* shared,
  guard_finished_t* newest)
{
  while(shared->finished_agree != newest)
  {
    guard_finished_t* f = shared->finished_agree;
    shared->finished_agree = f->older;
    guard_finished_t** link =
      &shared->finished[f->hash % GUARD_FINISHED_BUCKETS];

    while(*link != f)
      link = &(*link)->next;

    *link = f->next;
    guard_finished_free(f);
  }
}

// Whether it's known if `a` and `b` agree: they are the same tree, or
// guard_renamed_pair finds that they are a pair that has been compared before
// or, through a recursive alias, is already being compared. If it's known, or
// if there isn't enough work left to compare them, sets `res`. If not, sets
// `pair` to the entry for the two. That uses one unit of work for each
// `nodes_per_work` nodes of the two types. guard_renamed_pair uses more.
static bool guard_agreement_known(ast_t* a, ast_t* b, const guard_agree_t* with,
  size_t nodes_per_work, guard_alias_pair_t* pair, guard_rel_t* res)
{
  *res = GUARD_REL_YES;

  if(guard_same_tree(a, b, with))
    return true;

  // The result doesn't depend on the lambda types inside the innermost one
  // whose type parameters either type names.
  guard_binders_t* binders = with->binders;

  while((binders != NULL) && !guard_names_typeparam(a, binders->a_tps) &&
    !guard_names_typeparam(b, binders->b_tps))
    binders = binders->outer;

  size_t size = ast_nodecount(a) + ast_nodecount(b);

  for(const guard_alias_pair_t* p = with->aliases; p != NULL; p = p->outer)
  {
    // An alias that only passes on type parameters of the same lambda types
    // gets back to the same tree.
    if((p->types.binders == binders) ?
      (guard_same_tree(a, p->types.a, NULL) &&
        guard_same_tree(b, p->types.b, NULL)) :
      ((with->shared->search > 0) && guard_renamed_pair(a, b, binders,
        &p->types, with, &with->shared->search)))
      return true;

    size++;
  }

  guard_finished_t* f = guard_find_finished(a, b, binders, with);

  if(f != NULL)
  {
    *res = f->agree ? GUARD_REL_YES : GUARD_REL_NO;
    return true;
  }

  if(!guard_spend_work(with, (size + nodes_per_work - 1) / nodes_per_work))
  {
    *res = GUARD_REL_INDETERMINATE;
    return true;
  }

  *pair = (guard_alias_pair_t){{a, b, binders}, with->shared->finished_agree,
    with->aliases};
  return false;
}

// Record the result of comparing `pair`.
static void guard_pair_compared(const guard_alias_pair_t* pair, guard_rel_t res,
  const guard_agree_t* with)
{
  guard_shared_t* shared = with->shared;

  if(res != GUARD_REL_YES)
    guard_drop_finished(shared, pair->finished_agree);

  // guard_find_finished can't find a pair inside lambda types any more if
  // `search` is used up.
  if((res != GUARD_REL_INDETERMINATE) &&
    ((pair->types.binders == NULL) || (shared->search > 0)))
    guard_add_finished(&pair->types, res == GUARD_REL_YES, shared);
}

// Whether every type of each list agrees with one of the other list.
static guard_rel_t guard_members_agree(astlist_t* members_a,
  astlist_t* members_b, const guard_agree_t* with, pass_opt_t* opt)
{
  guard_rel_t res = GUARD_REL_YES;

  // The members of `b` that a member of `a` agrees with.
  astlist_t* matched = NULL;
  astlist_t* same_place = members_b;

  for(astlist_t* m = members_a; (m != NULL) && (res != GUARD_REL_NO);
    m = astlist_next(m))
  {
    guard_rel_t found = GUARD_REL_NO;

    // Members that are written in the same order are found at once.
    if(same_place != NULL)
    {
      found = guard_types_agree_rec(astlist_data(m), astlist_data(same_place),
        with, opt);

      if(found == GUARD_REL_YES)
        matched = astlist_push(matched, astlist_data(same_place));

      same_place = astlist_next(same_place);
    }

    for(astlist_t* n = members_b; (n != NULL) && (found != GUARD_REL_YES);
      n = astlist_next(n))
    {
      found = guard_rel_or(found, guard_types_agree_rec(astlist_data(m),
        astlist_data(n), with, opt));

      if(found == GUARD_REL_YES)
        matched = astlist_push(matched, astlist_data(n));
    }

    res = guard_rel_and(res, found);
  }

  for(astlist_t* n = members_b; (n != NULL) && (res != GUARD_REL_NO);
    n = astlist_next(n))
  {
    if(astlist_find(matched, astlist_data(n)) != NULL)
      continue;

    guard_rel_t found = GUARD_REL_NO;

    for(astlist_t* m = members_a; (m != NULL) && (found != GUARD_REL_YES);
      m = astlist_next(m))
      found = guard_rel_or(found, guard_types_agree_rec(astlist_data(m),
        astlist_data(n), with, opt));

    res = guard_rel_and(res, found);
  }

  astlist_free(matched);
  return res;
}

// Whether one of `opened`, the aliases and viewpoints that were opened, can
// lead to a recursive alias. A viewpoint counts as one that does: in a type
// argument, only a viewpoint of a recursive alias stays as written. An alias
// counts if it's recursive or has a recursive alias in its type arguments,
// because opening it can open that one too.
static bool guard_opens_recursive(astlist_t* opened)
{
  for(; opened != NULL; opened = astlist_next(opened))
  {
    ast_t* type = astlist_data(opened);

    if((ast_id(type) == TK_ARROW) || typealias_names_recursive(type))
      return true;
  }

  return false;
}

static guard_shared_t guard_shared_start()
{
  guard_shared_t shared;
  memset(&shared, 0, sizeof(guard_shared_t));
  shared.work = GUARD_WORK_LIMIT;
  shared.search = GUARD_WORK_LIMIT / 10;
  return shared;
}

static void guard_joins_free(guard_joins_t* joins)
{
  alias_memo_free(joins->memo);

  for(astlist_t* t = joins->types; t != NULL; t = astlist_next(t))
    ast_free_unattached(astlist_data(t));

  astlist_free(joins->types);
}

static void guard_shared_end(guard_shared_t* shared)
{
  guard_joins_free(&shared->own_joins);

  if(shared->finished != NULL)
  {
    for(size_t i = 0; i < GUARD_FINISHED_BUCKETS; i++)
    {
      while(shared->finished[i] != NULL)
      {
        guard_finished_t* f = shared->finished[i];
        shared->finished[i] = f->next;
        guard_finished_free(f);
      }
    }

    ponyint_pool_free_size(GUARD_FINISHED_BUCKETS * sizeof(guard_finished_t*),
      shared->finished);
  }

  while(shared->kept != NULL)
  {
    guard_binders_t* binders = shared->kept;
    shared->kept = binders->next_kept;
    guard_binders_free(binders);
  }
}

// For a comparison inside the one that `with` is for. It uses the work of that
// one, but none of its pairs. End it with guard_shared_end_nested.
static guard_shared_t guard_shared_start_nested(const guard_agree_t* with)
{
  guard_shared_t shared = guard_shared_start();
  shared.work = with->shared->work;
  shared.search = with->shared->search;
  shared.same_origins = with->shared->same_origins;
  return shared;
}

static void guard_shared_end_nested(guard_shared_t* shared,
  const guard_agree_t* with)
{
  with->shared->work = shared->work;
  with->shared->search = shared->search;
  guard_shared_end(shared);
}

// Whether a member of `members_a` and one of `members_b` don't agree in the
// other order. One of the lists has a single member, and no pair is known to
// disagree in this order.
static guard_rel_t guard_one_is_strict(astlist_t* members_a,
  astlist_t* members_b, const guard_agree_t* with, pass_opt_t* opt)
{
  // While a pair is compared, it counts as one that agrees. That can't be used
  // to find that two types don't agree, so start without such pairs.
  guard_shared_t shared = guard_shared_start_nested(with);

  // In AGREE_NARROWED, `a_tps` and `b_tps` are the same list in each of
  // `binders` (`rename_b` in guard_lambda_types_agree), so they also fit the
  // swapped order.
  pony_assert(with->mode == AGREE_NARROWED);
  guard_agree_t swapped = {with->b_tps, with->a_tps, with->binders, NULL,
    &shared, with->mode, NULL, with->require_coupled};

  guard_rel_t strict = GUARD_REL_NO;

  for(astlist_t* m = members_a; (m != NULL) && (strict != GUARD_REL_YES);
    m = astlist_next(m))
  {
    for(astlist_t* n = members_b; (n != NULL) && (strict != GUARD_REL_YES);
      n = astlist_next(n))
    {
      guard_rel_t back = guard_types_agree_rec(astlist_data(n),
        astlist_data(m), &swapped, opt);
      strict = guard_rel_or(strict, guard_rel_not(back));
    }
  }

  guard_shared_end_nested(&shared, with);
  return strict;
}

// Whether every member of each compound type agrees with one of the other. One
// of them can be a type that isn't a `kind`, which then is the only member.
// Then for AGREE_NARROWED, at least one pair must not agree in the other order:
// where A can only be an F64, an (A | F64) agrees with F64, but an (F64 | F64)
// doesn't.
static guard_rel_t guard_compounds_agree(ast_t* a, ast_t* b, token_id kind,
  const guard_agree_t* with, pass_opt_t* opt)
{
  astlist_t* members_a = NULL;
  astlist_t* members_b = NULL;
  guard_collect_t in_a = {kind, with->mode, with, opt, false, NULL, NULL};
  guard_collect_t in_b = in_a;
  guard_collect_members(a, &in_a, &members_a);
  guard_collect_members(b, &in_b, &members_b);
  bool recursive = guard_opens_recursive(in_a.seen) ||
    guard_opens_recursive(in_b.seen);
  guard_rel_t res;

  if(!recursive)
  {
    res = guard_members_agree(members_a, members_b, with, opt);
  } else {
    // The members of a recursive alias can lead back to these two types.
    guard_alias_pair_t pair;

    if(!guard_agreement_known(a, b, with, 1, &pair, &res))
    {
      guard_agree_t inner = *with;
      inner.binders = pair.types.binders;
      inner.aliases = &pair;
      res = guard_members_agree(members_a, members_b, &inner, opt);
      guard_pair_compared(&pair, res, with);
    }
  }

  if((with->mode == AGREE_NARROWED) && (res != GUARD_REL_NO) &&
    ((ast_id(a) != kind) || (ast_id(b) != kind)))
    res = guard_rel_and(res, guard_one_is_strict(members_a, members_b, with,
      opt));

  if((res == GUARD_REL_NO) && (in_a.undecided || in_b.undecided))
    res = GUARD_REL_INDETERMINATE;

  astlist_free(members_a);
  astlist_free(members_b);
  guard_collect_free(&in_a);
  guard_collect_free(&in_b);
  return res;
}

static bool guard_has_typeparamref(ast_t* type)
{
  if(ast_id(type) == TK_TYPEPARAMREF)
    return true;

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    if(guard_has_typeparamref(child))
      return true;
  }

  return false;
}

// Whether `type`, a part of the body of a type alias or of a lambda type's
// method, has a generic lambda type with a type parameter that is constructable
// or not depending on the type argument for `tp`. `seen` are the type
// parameters that have been looked for.
static bool guard_flows_to_constraint(ast_t* type, ast_t* tp, astlist_t** seen)
{
  ast_t* def = NULL;
  ast_t* args = NULL;

  if(ast_id(type) == TK_TYPEALIASREF)
  {
    def = (ast_t*)ast_data(type);
    args = ast_childidx(type, 1);
  } else if((ast_id(type) == TK_NOMINAL) &&
    is_lambda_type_def((ast_t*)ast_data(type))) {
    def = (ast_t*)ast_data(type);
    args = ast_childidx(type, 2);
  } else if(ast_id(type) == TK_TYPEPARAM) {
    if(constructable_depends_on(ast_childidx(type, 1), tp))
      return true;
  }

  if(def != NULL)
  {
    ast_t* param = ast_child(ast_childidx(def, 1));

    for(ast_t* arg = ast_child(args); (arg != NULL) && (param != NULL);
      arg = ast_sibling(arg), param = ast_sibling(param))
    {
      ast_t* root = typeparam_root(param);

      if(!constructable_depends_on(arg, tp) ||
        (astlist_find(*seen, root) != NULL))
        continue;

      *seen = astlist_push(*seen, root);

      // The body of an alias, or the method of a lambda type.
      if(guard_flows_to_constraint(ast_childidx(def,
        (ast_id(def) == TK_TYPE) ? 3 : 4), root, seen))
        return true;
    }
  }

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
  {
    if(guard_flows_to_constraint(c, tp, seen))
      return true;
  }

  return false;
}

bool guard_same_constructable(ast_t* a, ast_t* b)
{
  bool is_alias = ast_id(a) == TK_TYPEALIASREF;
  pony_assert(is_alias || is_lambda_type_def((ast_t*)ast_data(a)));

  // The body of an alias, or the method of a lambda type.
  ast_t* def = (ast_t*)ast_data(a);
  ast_t* body = ast_childidx(def, is_alias ? 3 : 4);
  ast_t* arg_a = ast_child(ast_childidx(a, is_alias ? 1 : 2));
  ast_t* arg_b = ast_child(ast_childidx(b, is_alias ? 1 : 2));
  ast_t* param = ast_child(ast_childidx(def, 1));

  while((arg_a != NULL) && (arg_b != NULL) && (param != NULL))
  {
    if(is_constructable_constraint(arg_a) !=
      is_constructable_constraint(arg_b))
    {
      ast_t* root = typeparam_root(param);
      astlist_t* seen = astlist_push(NULL, root);
      bool flows = guard_flows_to_constraint(body, root, &seen);
      astlist_free(seen);

      if(flows)
        return false;
    }

    arg_a = ast_sibling(arg_a);
    arg_b = ast_sibling(arg_b);
    param = ast_sibling(param);
  }

  return true;
}

// Whether `a` and `b` are the same type alias with the same capability, with
// type arguments that agree, and with modifiers that give the same type.
static guard_rel_t guard_same_alias_agrees(ast_t* a, ast_t* b,
  const guard_agree_t* with, pass_opt_t* opt)
{
  if((ast_id(a) != TK_TYPEALIASREF) || (ast_id(b) != TK_TYPEALIASREF) ||
    (ast_data(a) != ast_data(b)) || !typealias_caps_agree(a, b, opt) ||
    !cap_series_equal(a, b))
    return GUARD_REL_NO;

  // An alias that opens is compared by the lambda types in it instead.
  if(guard_counts_lambda_calls(with->mode) &&
    !guard_alias_opens(a, with->mode) && !guard_same_constructable(a, b))
    return GUARD_REL_NO;

  return guard_children_agree(ast_childidx(a, 1), ast_childidx(b, 1), with,
    opt);
}

// Compare two types by what they stand for. At least one of them is a type
// alias or a viewpoint that viewpoint_can_open allows.
static guard_rel_t guard_aliases_agree(ast_t* a, ast_t* b,
  const guard_agree_t* with, pass_opt_t* opt)
{
  guard_alias_pair_t pair;
  guard_rel_t res;

  if(guard_agreement_known(a, b, with, 1, &pair, &res))
    return res;

  // In other modes, type arguments that agree are nearly always the same tree.
  // If they differ in what they make constructable, the lambda types in the
  // alias decide.
  if((with->mode == AGREE_NARROWED) &&
    (guard_same_alias_agrees(a, b, with, opt) == GUARD_REL_YES) &&
    guard_same_constructable(a, b))
    return GUARD_REL_YES;

  // An alias that doesn't open agrees only with the same alias.
  bool unfold_a = (ast_id(a) == TK_TYPEALIASREF) &&
    guard_alias_opens(a, with->mode);
  bool unfold_b = !unfold_a && (ast_id(b) == TK_TYPEALIASREF) &&
    guard_alias_opens(b, with->mode);

  if(!unfold_a && !unfold_b)
  {
    unfold_a = viewpoint_can_open(a);
    unfold_b = !unfold_a && viewpoint_can_open(b);
  }

  if(!unfold_a && !unfold_b)
    return guard_same_alias_agrees(a, b, with, opt);

  ast_t* alias = unfold_a ? a : b;
  ast_t* unfolded;

  if(ast_id(alias) == TK_ARROW)
    unfolded = viewpoint_open(alias, opt);
  else
    unfolded = guard_opens_to_recursive(alias, with->mode) ?
      typealias_unfold_keep_recursive(alias) : typealias_unfold(alias);

  if(unfolded == NULL)
    return GUARD_REL_NO;

  guard_agree_t inner = *with;
  inner.binders = pair.types.binders;
  inner.aliases = &pair;

  res = guard_types_agree_rec(unfold_a ? unfolded : a,
    unfold_a ? b : unfolded, &inner, opt);
  ast_free_unattached(unfolded);
  guard_pair_compared(&pair, res, with);
  return res;
}

static guard_rel_t guard_types_agree_rec(ast_t* a, ast_t* b,
  const guard_agree_t* with, pass_opt_t* opt);

// Whether `type` is a viewpoint of a type parameter, or one through a type that
// names a type parameter.
static bool guard_view_names_typeparam(ast_t* type)
{
  if(ast_id(type) != TK_ARROW)
    return false;

  for(; ast_id(type) == TK_ARROW; type = ast_childidx(type, 1))
  {
    if(guard_has_typeparamref(ast_child(type)))
      return true;
  }

  return ast_id(type) == TK_TYPEPARAMREF;
}

static bool guard_is_open_alias(ast_t* type, guard_agree_mode_t mode)
{
  return (ast_id(type) == TK_TYPEALIASREF) && guard_alias_opens(type, mode);
}

// Whether `a` is a type parameter, or a viewpoint that names one, and is more
// specific than `b` if the two are equivalent. Not if `b` is one of those too.
// Two viewpoints are compared part by part instead, and a union or an
// intersection member by member.
static bool guard_can_stand_for(ast_t* a, ast_t* b)
{
  switch(ast_id(b))
  {
    case TK_TYPEPARAMREF:
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
      return false;

    case TK_ARROW:
      return (ast_id(a) == TK_TYPEPARAMREF) && !guard_view_names_typeparam(b);

    default:
      // The left side of a viewpoint can be `this` or a capability. That isn't
      // a type.
      return !is_subj_arrow_left_token(ast_id(b)) &&
        ((ast_id(a) == TK_TYPEPARAMREF) || guard_view_names_typeparam(a));
  }
}

// `type`, a union, with the members of the unions and with the tuples that its
// aliases name. NULL if it doesn't have two tuples with the same number of
// elements, so that there is nothing to join. The caller frees the result.
//
// A recursive alias stays in each mode, unless it can't keep its capability
// (typealias_needs_open), as in a join for JOIN_EXACT. Another alias has its
// tuples as they're written (typealias_use_written_bodies).
// Sets `differs` to whether the folded body of one can be different.
static ast_t* guard_open_tuples(ast_t* type, bool* differs)
{
  astlist_t* members = NULL;
  bool saved = typealias_use_written_bodies(true);
  guard_collect_t collect = {TK_UNIONTYPE, AGREE_MERGE, NULL, NULL, false, NULL,
    NULL};
  guard_collect_members(type, &collect, &members);
  *differs = typealias_has_folded_body(type);
  ast_t* open = ast_from(type, TK_UNIONTYPE);
  bool can_join = false;

  for(astlist_t* m = members; m != NULL; m = astlist_next(m))
  {
    // A member can still be an alias, if it names a type that isn't a union.
    ast_t* member = astlist_data(m);
    ast_t* unfolded = guard_is_open_alias(member, AGREE_MERGE) ?
      guard_open_alias(member, AGREE_MERGE) : NULL;

    if(unfolded == NULL)
      unfolded = ast_dup(member);

    for(ast_t* c = ast_child(open); !can_join && (c != NULL);
      c = ast_sibling(c))
    {
      can_join = (ast_id(c) == TK_TUPLETYPE) &&
        (ast_id(unfolded) == TK_TUPLETYPE) &&
        (ast_childcount(c) == ast_childcount(unfolded));
    }

    ast_append(open, unfolded);
  }

  typealias_use_written_bodies(saved);

  astlist_free(members);
  guard_collect_free(&collect);

  if(can_join)
    return open;

  ast_free_unattached(open);
  return NULL;
}

// What guard_shared_t's `joined` has for a union if ponyc can't tell whether
// tuples in it are equivalent.
static const char guard_undecided_join = 0;

// `type`, or if it's a union with equivalent tuples, the type with one tuple in
// their place. That can have a member more than once. `with->shared` keeps it.
// Sets `undecided` and gives `type` if ponyc can't tell whether tuples in it
// are equivalent.
static ast_t* guard_join_tuples(ast_t* type, const guard_agree_t* with,
  bool* undecided, pass_opt_t* opt)
{
  if(ast_id(type) != TK_UNIONTYPE)
    return type;

  guard_joins_t* joins = guard_joins(with->shared);
  const void* found;

  if(alias_memo_get(joins->memo, type, &found))
  {
    if(found != &guard_undecided_join)
      return (found != NULL) ? (ast_t*)found : type;

    *undecided = true;
    return type;
  }

  ast_t* joined = NULL;
  bool written;
  ast_t* open = guard_open_tuples(type, &written);
  bool stopped = false;

  // If its tuples stay, an alias still can't stay for them, because its folded
  // body has some of them joined.
  if((open != NULL) && written)
    joined = ast_dup(open);

  // The elements of the tuples can lead back to this union. It stays as it is
  // there.
  if(open != NULL)
    alias_memo_add(&joins->memo, type, NULL);

  // The comparison of two tuples here doesn't join the tuples in their elements
  // (guard_joining). So a joined tuple can be equivalent to one that its parts
  // weren't equivalent to. Each time, there are fewer tuples.
  while(open != NULL)
  {
    guard_shared_t* outer = guard_joining;
    guard_joining = with->shared;
    ast_t* next;
    stopped = type_join_equivalent_tuples(opt, JOIN_EXACT, true, open, &next) ==
      GUARD_REL_INDETERMINATE;
    guard_joining = outer;
    ast_free_unattached(open);

    if(next == NULL)
      break;

    ast_free_unattached(joined);
    joined = next;
    open = guard_open_tuples(joined, &written);
  }

  if(stopped)
  {
    ast_free_unattached(joined);
    alias_memo_add(&joins->memo, type, &guard_undecided_join);
    *undecided = true;
    return type;
  }

  if((joined != NULL) && (ast_childcount(joined) == 1))
  {
    ast_t* only = ast_dup(ast_child(joined));
    ast_free_unattached(joined);
    joined = only;
  }

  alias_memo_add(&joins->memo, type, joined);

  if(joined == NULL)
    return type;

  joins->types = astlist_push(joins->types, joined);
  return joined;
}

// Whether each member of `a` that isn't a tuple agrees with one of `b`, and the
// other way around.
static guard_rel_t guard_other_members_agree(ast_t* a, ast_t* b,
  const guard_agree_t* with, pass_opt_t* opt)
{
  astlist_t* members[2] = {NULL, NULL};
  guard_collect_t collect[2] =
  {
    {TK_UNIONTYPE, with->mode, with, opt, false, NULL, NULL},
    {TK_UNIONTYPE, with->mode, with, opt, false, NULL, NULL}
  };

  guard_collect_members(a, &collect[0], &members[0]);
  guard_collect_members(b, &collect[1], &members[1]);

  guard_rel_t result = GUARD_REL_YES;

  for(size_t i = 0; i < 2; i++)
  {
    for(astlist_t* m = members[i]; (m != NULL) && (result != GUARD_REL_NO);
      m = astlist_next(m))
    {
      // An alias here can name a tuple.
      ast_t* member = astlist_data(m);

      if((ast_id(member) == TK_TUPLETYPE) || can_have_tuple(member))
        continue;

      guard_rel_t found = GUARD_REL_NO;

      for(astlist_t* o = members[1 - i]; (o != NULL) &&
        (found != GUARD_REL_YES); o = astlist_next(o))
        found = guard_rel_or(found, guard_types_agree_rec(member,
          astlist_data(o), with, opt));

      result = guard_rel_and(result, found);
    }
  }

  for(size_t i = 0; i < 2; i++)
  {
    astlist_free(members[i]);
    guard_collect_free(&collect[i]);
  }

  return result;
}

// guard_types_agree_rec if guard_joins_tuples, for two types of which at least
// one is a union. This joins the equivalent tuples in each before it
// compares them. A tuple keeps the aliases in it as they are written. So an
// element `(W | H)`, where W and H are aliases for equivalent tuples, can be the
// same type as the tuple that those join to.
static guard_rel_t guard_unions_agree(ast_t* a, ast_t* b,
  const guard_agree_t* with, pass_opt_t* opt)
{
  bool undecided = false;
  ast_t* joined_a = guard_join_tuples(a, with, &undecided, opt);
  ast_t* joined_b = guard_join_tuples(b, with, &undecided, opt);

  // (U8 | U8) isn't the same type as U8, but the two are equivalent. Where A
  // can only be F64, an (A | F64) agrees with F64 too.
  bool same_kind = (ast_id(joined_a) == ast_id(joined_b)) ||
    (with->mode == AGREE_EQUIVALENT) || (with->mode == AGREE_NARROWED);

  if((joined_a == a) && (joined_b == b))
  {
    guard_rel_t agree = same_kind ?
      guard_compounds_agree(a, b, TK_UNIONTYPE, with, opt) : GUARD_REL_NO;

    // The tuples can still become the same ones.
    if(undecided && (agree == GUARD_REL_NO))
      agree = guard_rel_and(GUARD_REL_INDETERMINATE,
        guard_other_members_agree(a, b, with, opt));

    return agree;
  }

  // Aliases can lead to the same two unions on many paths, and a viewpoint of a
  // recursive alias can lead from two unions back to them. Two large unions
  // compare each member of one with each of the other, so a pair of members
  // only uses a part of the work that it does elsewhere.
  guard_alias_pair_t pair;
  guard_rel_t res;

  if(guard_agreement_known(a, b, with, 128, &pair, &res))
    return res;

  guard_agree_t inner = *with;
  inner.binders = pair.types.binders;
  inner.aliases = &pair;

  if(!same_kind)
    res = GUARD_REL_NO;
  else if((ast_id(joined_a) == TK_UNIONTYPE) ||
    (ast_id(joined_b) == TK_UNIONTYPE))
    res = guard_compounds_agree(joined_a, joined_b, TK_UNIONTYPE, &inner, opt);
  else
    res = guard_types_agree_rec(joined_a, joined_b, &inner, opt);

  if(undecided && (res == GUARD_REL_NO))
    res = guard_rel_and(GUARD_REL_INDETERMINATE,
      guard_other_members_agree(joined_a, joined_b, &inner, opt));

  guard_pair_compared(&pair, res, with);
  return res;
}

typedef struct agree_env_t
{
  const guard_agree_t* with;
  pass_opt_t* opt;
  guard_rel_t total;
} agree_env_t;

// The three-valued result goes in `total`; false stops the comparison at a NO.
static bool agree_type(ast_t* a, ast_t* b, void* env)
{
  agree_env_t* e = (agree_env_t*)env;
  guard_rel_t r = guard_types_agree_rec(a, b, e->with, e->opt);
  e->total = guard_rel_and(e->total, r);
  return r != GUARD_REL_NO;
}

typedef struct
{
  bool is_explicit;
  token_id conv_cap;
  token_id conv_eph;
  token_id f_eph;
  token_id f_none;
  token_id f_aliased;
} guard_cap_state_t;

static bool guard_ref_allows_explicit_canon(ast_t* ref)
{
  ast_t* def = (ast_t*)ast_data(ref);

  if((def == NULL) || is_alias_body_typeparam(ref, def))
    return false;

  return typeparam_explicit_cap_canon_root(ref) != NULL;
}

static bool guard_cap_state_for_capset(ast_t* ref, bool can_canon, capset_t cs,
  guard_cap_state_t* out)
{
  if(cap_series_has_conversion(ref))
  {
    int aliases = 0;
    bool eph = false;

    if(can_canon && (cs != CAPSET_NONE) &&
      ((cs & (capset_t)(cs - 1)) == 0) &&
      typeparam_explicit_cap_canon_plan(ref, cs, &aliases, &eph, NULL))
    {
      out->is_explicit = false;
      out->conv_cap = TK_NONE;
      out->conv_eph = TK_NONE;

      if(eph)
      {
        out->f_eph = TK_EPHEMERAL;
        out->f_none = TK_EPHEMERAL;
        out->f_aliased = TK_ALIASED;
      } else if(aliases == 0) {
        out->f_eph = TK_EPHEMERAL;
        out->f_none = TK_NONE;
        out->f_aliased = TK_ALIASED;
      } else if(aliases == 1) {
        out->f_eph = TK_NONE;
        out->f_none = TK_ALIASED;
        out->f_aliased = TK_ALIASED;
      } else {
        out->f_eph = TK_ALIASED;
        out->f_none = TK_ALIASED;
        out->f_aliased = TK_ALIASED;
      }

      return true;
    }

    out->is_explicit = true;
    out->f_eph = TK_NONE;
    out->f_none = TK_NONE;
    out->f_aliased = TK_NONE;
    return cap_series_last_conversion_resolved(ref, &out->conv_cap,
      &out->conv_eph);
  }

  out->is_explicit = false;
  out->conv_cap = TK_NONE;
  out->conv_eph = TK_NONE;
  cap_series_eph_triple(ref, NULL, &out->f_eph, &out->f_none, &out->f_aliased);
  return true;
}

static void guard_cap_collapse_state(guard_cap_state_t* state, capset_t cs)
{
  if(state->is_explicit || (cs == CAPSET_NONE))
    return;

  if((cs & (CAPSET_ISO | CAPSET_TRN)) == 0)
    state->f_none = TK_NONE;

  if((cs & (CAPSET_ISO_EPH | CAPSET_TRN_EPH)) == 0)
    state->f_eph = TK_EPHEMERAL;

  state->f_aliased = TK_ALIASED;
}

static bool guard_cap_eval_one(ast_t* a, bool a_canon, capset_t cs_a,
  ast_t* b, bool b_canon, capset_t cs_b)
{
  guard_cap_state_t sa;
  guard_cap_state_t sb;

  if(!guard_cap_state_for_capset(a, a_canon, cs_a, &sa) ||
    !guard_cap_state_for_capset(b, b_canon, cs_b, &sb))
    return false;

  guard_cap_collapse_state(&sa, cs_a);
  guard_cap_collapse_state(&sb, cs_b);

  if(sa.is_explicit || sb.is_explicit)
    return sa.is_explicit && sb.is_explicit &&
      (sa.conv_cap == sb.conv_cap) && (sa.conv_eph == sb.conv_eph);

  return (sa.f_eph == sb.f_eph) && (sa.f_none == sb.f_none) &&
    (sa.f_aliased == sb.f_aliased);
}

#define GUARD_CAP_REPS_MAX 13

static void guard_cap_rep_add(capset_t* reps, size_t* count, capset_t cs)
{
  for(size_t i = 0; i < *count; i++)
  {
    if(reps[i] == cs)
      return;
  }

  pony_assert(*count < GUARD_CAP_REPS_MAX);
  reps[(*count)++] = cs;
}

// Collect one representative capset per subset class of `[certain, possible]`
// that `guard_cap_eval_one` distinguishes: empty (also achievable when
// `sat_indet`), single-bit, and multi-bit by whether `iso|trn` and `iso^|trn^`
// are present (at most 1 + 8 + 4 = 13 representatives).
static size_t guard_cap_collect_reps(capset_t certain, capset_t possible,
  bool sat_indet, capset_t reps[GUARD_CAP_REPS_MAX])
{
  size_t count = 0;

  if(sat_indet || (certain == CAPSET_NONE))
    guard_cap_rep_add(reps, &count, CAPSET_NONE);

  for(unsigned i = 0; i < 8; i++)
  {
    capset_t bit = (capset_t)(1u << i);

    if(((possible & bit) != 0) && ((certain & (capset_t)(~bit)) == 0))
      guard_cap_rep_add(reps, &count, bit);
  }

  const capset_t drop_masks[4] = {
    CAPSET_NONE,
    CAPSET_ISO | CAPSET_TRN,
    CAPSET_ISO_EPH | CAPSET_TRN_EPH,
    CAPSET_ISO | CAPSET_TRN | CAPSET_ISO_EPH | CAPSET_TRN_EPH
  };

  for(size_t i = 0; i < 4; i++)
  {
    capset_t cand = possible & (capset_t)(~drop_masks[i]);

    if(((certain & (capset_t)(~cand)) == 0) &&
      ((cand & (capset_t)(cand - 1)) != 0))
      guard_cap_rep_add(reps, &count, cand);
  }

  return count;
}

// Whether `a_tp` and `b_tp` have structurally agreeing declared constraints,
// forcing them to have the same exact capset.
static bool guard_tp_constraints_coupled(ast_t* a_tp, ast_t* b_tp,
  const guard_agree_t* with, pass_opt_t* opt)
{
  if(a_tp == b_tp)
    return true;

  if((a_tp == NULL) || (b_tp == NULL) || (with == NULL) || (opt == NULL))
    return false;

  for(const guard_coupled_pair_t* p = with->coupled; p != NULL; p = p->outer)
  {
    if((p->a_tp == a_tp) && (p->b_tp == b_tp))
      return true;
  }

  ast_t* ca = guard_capset_tp_constraint(a_tp);
  ast_t* cb = guard_capset_tp_constraint(b_tp);
  bool a_un = (ca == NULL) || (ast_id(ca) == TK_NONE) ||
    is_own_constraint(ca, a_tp);
  bool b_un = (cb == NULL) || (ast_id(cb) == TK_NONE) ||
    is_own_constraint(cb, b_tp);

  if(a_un || b_un)
    return a_un == b_un;

  guard_coupled_pair_t pair = {a_tp, b_tp, with->coupled};
  guard_shared_t local_shared = with->require_coupled ?
    guard_shared_start_nested(with) : guard_shared_start();

  guard_agree_t inner = *with;
  inner.aliases = NULL;
  inner.shared = &local_shared;
  inner.coupled = &pair;
  inner.require_coupled = true;

  guard_rel_t res = guard_types_agree_rec(ca, cb, &inner, opt);

  if(with->require_coupled)
    guard_shared_end_nested(&local_shared, with);
  else
    guard_shared_end(&local_shared);

  return res == GUARD_REL_YES;
}

static guard_rel_t guard_typeparamref_caps_agree_3val(ast_t* a, ast_t* a_tp,
  ast_t* b, ast_t* b_tp, const guard_agree_t* with, pass_opt_t* opt)
{
  bool a_canon = guard_ref_allows_explicit_canon(a);
  bool b_canon = guard_ref_allows_explicit_canon(b);
  bool same_series = (a_canon == b_canon) &&
    (is_cap_star(type_start_cap(a)) == is_cap_star(type_start_cap(b))) &&
    cap_series_equal(a, b) && (type_eph(a) == type_eph(b));
  bool coupled = (a_tp == b_tp);

  if(!coupled && (with != NULL) && with->require_coupled)
  {
    coupled = guard_tp_constraints_coupled(a_tp, b_tp, with, opt);

    if(!coupled)
      return GUARD_REL_NO;
  }

  if(coupled && same_series)
    return GUARD_REL_YES;

  if(cap_series_ends_in_view(a) || cap_series_ends_in_chain(a) ||
    cap_series_ends_in_view(b) || cap_series_ends_in_chain(b))
    return (cap_series_equal(a, b) && (type_eph(a) == type_eph(b))) ?
      GUARD_REL_YES : GUARD_REL_NO;

  capset_t a_certain = CAPSET_ANY;
  capset_t a_possible = CAPSET_ANY;
  bool a_sat_indet = false;
  guard_constraint_capset_bounds(a_tp, &a_certain, &a_possible, &a_sat_indet,
    opt);

  capset_t b_certain = a_certain;
  capset_t b_possible = a_possible;
  bool b_sat_indet = a_sat_indet;

  if(a_tp != b_tp)
    guard_constraint_capset_bounds(b_tp, &b_certain, &b_possible,
      &b_sat_indet, opt);

  if((a_certain == a_possible) && !a_sat_indet &&
    (b_certain == b_possible) && !b_sat_indet)
    return guard_cap_eval_one(a, a_canon, a_certain, b, b_canon, b_certain) ?
      GUARD_REL_YES : GUARD_REL_NO;

  if(!coupled)
  {
    bool can_agree = false;
    bool can_differ = false;
    capset_t reps_a[GUARD_CAP_REPS_MAX];
    capset_t reps_b[GUARD_CAP_REPS_MAX];
    size_t na = guard_cap_collect_reps(a_certain, a_possible, a_sat_indet,
      reps_a);
    size_t nb = guard_cap_collect_reps(b_certain, b_possible, b_sat_indet,
      reps_b);

    for(size_t i = 0; i < na; i++)
    {
      for(size_t j = 0; j < nb; j++)
      {
        if(guard_cap_eval_one(a, a_canon, reps_a[i], b, b_canon, reps_b[j]))
          can_agree = true;
        else
          can_differ = true;
      }
    }

    if(can_agree && !can_differ)
      return GUARD_REL_YES;

    if(!can_agree && can_differ)
      return GUARD_REL_NO;

    coupled = guard_tp_constraints_coupled(a_tp, b_tp, with, opt);

    if(!coupled)
      return GUARD_REL_INDETERMINATE;

    if(same_series)
      return GUARD_REL_YES;
  }

  capset_t c_certain = a_certain | b_certain;
  capset_t c_possible = a_possible & b_possible;
  bool c_sat_indet = a_sat_indet && b_sat_indet;

  if((c_certain & (capset_t)(~c_possible)) != 0)
    c_possible |= c_certain;

  if((c_certain == c_possible) && !c_sat_indet)
    return guard_cap_eval_one(a, a_canon, c_certain, b, b_canon, c_certain) ?
      GUARD_REL_YES : GUARD_REL_NO;

  bool can_agree = false;
  bool can_differ = false;
  capset_t reps[GUARD_CAP_REPS_MAX];
  size_t n = guard_cap_collect_reps(c_certain, c_possible, c_sat_indet, reps);

  for(size_t i = 0; i < n; i++)
  {
    if(guard_cap_eval_one(a, a_canon, reps[i], b, b_canon, reps[i]))
      can_agree = true;
    else
      can_differ = true;
  }

  if(can_agree && !can_differ)
    return GUARD_REL_YES;

  if(!can_agree && can_differ)
    return GUARD_REL_NO;

  return GUARD_REL_INDETERMINATE;
}

static bool guard_is_scoped_tp(ast_t* def, ast_t* tps,
  const guard_binders_t* binders, bool use_a)
{
  if((tps != NULL) && is_direct_child_of(def, tps))
    return true;

  for(const guard_binders_t* b = binders; b != NULL; b = b->outer)
  {
    ast_t* list = use_a ? b->a_tps : b->b_tps;

    if((list != NULL) && is_direct_child_of(def, list))
      return true;
  }

  return false;
}

static bool guard_refresh_scoped_tp_caps(ast_t* ast, ast_t* tps,
  const guard_binders_t* binders, bool use_a)
{
  if(ast == NULL)
    return false;

  switch(ast_id(ast))
  {
    case TK_CAPENTRY:
    case TK_VIEWMODS:
    case TK_VIEWCTX:
      return false;

    case TK_TYPEPARAMREF:
    {
      ast_t* def = (ast_t*)ast_data(ast);

      if((def != NULL) && guard_is_scoped_tp(def, tps, binders, use_a))
      {
        token_id old_start = type_start_cap(ast);
        token_id old_cap = type_cap(ast);
        token_id old_eph = type_eph(ast);
        typeparam_set_cap(ast);
        return (type_start_cap(ast) != old_start) ||
          (type_cap(ast) != old_cap) || (type_eph(ast) != old_eph);
      }

      return false;
    }

    default:
      break;
  }

  bool changed = false;

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    if(guard_refresh_scoped_tp_caps(child, tps, binders, use_a))
      changed = true;
  }

  return changed;
}

// Whether `type` names a type parameter from the `a_tps` of `binders` if
// `use_a` is set, or else from the `b_tps`.
static bool guard_names_lambda_typeparam(ast_t* type,
  const guard_binders_t* binders, bool use_a)
{
  for(; binders != NULL; binders = binders->outer)
  {
    if(guard_names_typeparam(type, use_a ? binders->a_tps : binders->b_tps))
      return true;
  }

  return false;
}

static ast_t* guard_reduce_arrow_for_agree_rec(ast_t* arrow, ast_t* tps,
  const guard_binders_t* binders, bool use_a, bool in_typeargs, size_t* work,
  bool* exhausted, pass_opt_t* opt)
{
  if(*work == 0)
  {
    if(exhausted != NULL)
      *exhausted = true;

    return NULL;
  }

  (*work)--;

  ast_t* copy = ast_dup(arrow);
  bool refreshed = ((tps != NULL) || (binders != NULL)) &&
    guard_refresh_scoped_tp_caps(copy, tps, binders, use_a);

  bool child_reduced = false;

  if(viewpoint_recorded_type(copy) == NULL)
  {
    ast_t* lhs_child = ast_child(copy);

    if(ast_id(lhs_child) == TK_ARROW)
    {
      ast_t* red_lhs = guard_reduce_arrow_for_agree_rec(lhs_child, tps, binders,
        use_a, in_typeargs, work, exhausted, opt);

      if(red_lhs != NULL)
      {
        ast_replace(&lhs_child, red_lhs);
        child_reduced = true;
      }
    }

    ast_t* rhs_child = ast_childidx(copy, 1);

    if(ast_id(rhs_child) == TK_ARROW)
    {
      ast_t* red_rhs = guard_reduce_arrow_for_agree_rec(rhs_child, tps, binders,
        use_a, in_typeargs, work, exhausted, opt);

      if(red_rhs != NULL)
      {
        ast_replace(&rhs_child, red_rhs);
        child_reduced = true;
      }
    }
  }

  ast_t* reduced = NULL;

  if(viewpoint_can_reduce_arrow(copy))
  {
    ast_t* left = ast_child(copy);
    bool left_alias = ast_id(left) == TK_TYPEALIASREF;
    ast_t* origin = left_alias ? typealias_unfold(left) : left;

    if(origin != NULL)
    {
      if(left_alias && ((tps != NULL) || (binders != NULL)))
        guard_refresh_scoped_tp_caps(origin, tps, binders, use_a);

      reduced = viewpoint_reduce(copy, origin, in_typeargs, opt);

      if(left_alias)
        ast_free_unattached(origin);
    }
  }

  // When viewpoint_reduce keeps the same operands and modifiers and no scoped
  // type parameter changed capability, keep the original arrow so its view
  // context stays intact for viewpoint_arrow_same_marks.
  bool only_ctx_changed = !refreshed && !child_reduced &&
    (ast_arrow_view_ctx(copy) != NULL) &&
    (viewpoint_recorded_type(copy) == NULL) &&
    (reduced != NULL) && (ast_id(reduced) == TK_ARROW) &&
    (viewpoint_recorded_type(reduced) == NULL) &&
    arrow_mods_equal(reduced, copy) &&
    type_same_tree(ast_child(reduced), ast_child(copy)) &&
    type_same_tree(ast_childidx(reduced, 1), ast_childidx(copy, 1));

  if((reduced != NULL) && (only_ctx_changed || type_same_tree(reduced, copy)))
  {
    ast_free_unattached(reduced);
    reduced = NULL;
  }

  // A viewpoint that names a type parameter Z of a lambda type stays, because
  // it can change which calls are valid. A call can infer Z from an argument
  // for Array[Z], but not for Array[val->Z] (extract_nested in expr/infer.c).
  // And an argument `[]` gets its type from (Array[Q] | None), but not from
  // (Array[Z->Q] | None). In the lambda's result, it stays because the
  // comparison of two aliases or unions is stored without its position.
  // TODO(#9649): remove this when neither changes which calls are valid.
  ast_t* viewed = (reduced != NULL) ? reduced : copy;

  if((ast_id(viewed) == TK_ARROW) &&
    !guard_names_lambda_typeparam(viewed, binders, use_a))
  {
    ast_t* dropped = viewpoint_drop_identity_origin(viewed, opt);

    if(dropped != NULL)
    {
      ast_free_unattached(reduced);
      reduced = dropped;
    }
  }

  if(reduced != NULL)
  {
    ast_free_unattached(copy);

    if(type_same_tree(reduced, arrow))
    {
      ast_free_unattached(reduced);
      return NULL;
    }

    return reduced;
  }

  if(child_reduced && !type_same_tree(copy, arrow))
    return copy;

  ast_free_unattached(copy);
  return NULL;
}

static ast_t* guard_reduce_arrow_for_agree(ast_t* arrow, ast_t* tps,
  const guard_binders_t* binders, bool use_a, size_t* work, bool* exhausted,
  pass_opt_t* opt)
{
  return guard_reduce_arrow_for_agree_rec(arrow, tps, binders, use_a,
    viewpoint_in_typeargs(arrow), work, exhausted, opt);
}

static void guard_reduce_arrows_in_place(ast_t** astp, ast_t* tps,
  bool* changed, size_t* work, bool* exhausted, pass_opt_t* opt)
{
  if(*astp == NULL)
    return;

  switch(ast_id(*astp))
  {
    case TK_CAPENTRY:
    case TK_VIEWMODS:
    case TK_VIEWCTX:
      return;

    case TK_ARROW:
      if(viewpoint_recorded_type(*astp) == NULL)
      {
        ast_t* lhs = ast_child(*astp);
        ast_t* rhs = ast_childidx(*astp, 1);
        guard_reduce_arrows_in_place(&lhs, tps, changed, work, exhausted, opt);
        guard_reduce_arrows_in_place(&rhs, tps, changed, work, exhausted, opt);
      }
      break;

    default:
      for(ast_t* child = ast_child(*astp); child != NULL;
        child = ast_sibling(child))
        guard_reduce_arrows_in_place(&child, tps, changed, work, exhausted,
          opt);
      break;
  }

  while(ast_id(*astp) == TK_ARROW)
  {
    ast_t* reduced = guard_reduce_arrow_for_agree(*astp, tps, NULL, true, work,
      exhausted, opt);

    if(reduced == NULL)
      break;

    ast_replace(astp, reduced);
    *changed = true;

    if(ast_id(*astp) != TK_ARROW)
    {
      guard_reduce_arrows_in_place(astp, tps, changed, work, exhausted, opt);
      break;
    }
  }
}

static bool guard_tree_mentions_any_tp(ast_t* node, astlist_t* tps)
{
  if((node == NULL) || (tps == NULL))
    return false;

  switch(ast_id(node))
  {
    case TK_CAPENTRY:
    case TK_VIEWMODS:
    case TK_VIEWCTX:
      return false;

    case TK_TYPEPARAMREF:
    {
      ast_t* def = (ast_t*)ast_data(node);

      if(def == NULL)
        return false;

      ast_t* root = typeparam_root(def);

      for(astlist_t* p = tps; p != NULL; p = astlist_next(p))
      {
        ast_t* tp = astlist_data(p);

        if((tp == def) || ((root != NULL) && (typeparam_root(tp) == root)))
          return true;
      }

      return false;
    }

    default:
      break;
  }

  for(ast_t* child = ast_child(node); child != NULL; child = ast_sibling(child))
  {
    if(guard_tree_mentions_any_tp(child, tps))
      return true;
  }

  return false;
}

static ast_t* guard_dup_tps_for_agree(ast_t* tps, ast_t* owner,
  astlist_t** out_exhausted_tps, pass_opt_t* opt)
{
  if((tps == NULL) || (ast_id(tps) != TK_TYPEPARAMS) ||
    (ast_childcount(tps) == 0))
    return NULL;

  ast_t* dup = ast_dup(tps);
  guard_strip_method_narrowings(dup, owner);

  size_t count = ast_childcount(dup);
  rebind_method_tp_pass1(dup, tps, dup, count);

  // Anchor each temporary TK_TYPEPARAM to its lasting root so
  // `lasting_typeparam` (reify.c) never caches a raw temporary pointer in
  // `program_typeparam_copies`.
  for(ast_t* tp = ast_child(dup), *orig = ast_child(tps);
    (tp != NULL) && (orig != NULL);
    tp = ast_sibling(tp), orig = ast_sibling(orig))
    ast_setdata(tp, typeparam_root(orig));

  size_t work = GUARD_WORK_LIMIT;
  astlist_t* exhausted_tps = NULL;

  for(size_t iter = 0; iter < count; iter++)
  {
    bool changed = false;

    for(ast_t* tp = ast_child(dup); tp != NULL; tp = ast_sibling(tp))
    {
      ast_t* constraint = ast_childidx(tp, 1);
      bool tp_exhausted = false;
      guard_reduce_arrows_in_place(&constraint, dup, &changed, &work,
        &tp_exhausted, opt);

      if(tp_exhausted && (astlist_find(exhausted_tps, tp) == NULL))
        exhausted_tps = astlist_push(exhausted_tps, tp);
    }

    if(!changed || (work == 0))
      break;
  }

  if(exhausted_tps != NULL)
  {
    bool grew = true;

    while(grew)
    {
      grew = false;

      for(ast_t* tp = ast_child(dup); tp != NULL; tp = ast_sibling(tp))
      {
        if((astlist_find(exhausted_tps, tp) == NULL) &&
          guard_tree_mentions_any_tp(ast_childidx(tp, 1), exhausted_tps))
        {
          exhausted_tps = astlist_push(exhausted_tps, tp);
          grew = true;
        }
      }
    }
  }

  if(out_exhausted_tps != NULL)
    *out_exhausted_tps = exhausted_tps;
  else
    astlist_free(exhausted_tps);

  return dup;
}

guard_rel_t guard_is_subtype_3val(ast_t* sub, ast_t* super,
  pass_opt_t* opt)
{
  bool stopped = false;

  if(is_subtype_noting_guard(sub, super, &stopped, opt))
    return GUARD_REL_YES;

  return stopped ? GUARD_REL_INDETERMINATE : GUARD_REL_NO;
}

guard_rel_t guard_is_exact_subtype_3val(ast_t* sub, ast_t* super,
  pass_opt_t* opt)
{
  bool stopped = false;

  if(is_subtype_exact_dontcare_noting_guard(sub, super, &stopped, opt))
    return GUARD_REL_YES;

  return stopped ? GUARD_REL_INDETERMINATE : GUARD_REL_NO;
}

// Whether two types are the same under normalized structural type agreement
// (see "Pony compares compile-time type structure under normalized structural
// type agreement" in design/PONY_LANGUAGE_DESIGN.md).
static guard_rel_t guard_types_agree_rec(ast_t* a, ast_t* b,
  const guard_agree_t* with, pass_opt_t* opt)
{
  if(!guard_spend_work(with, 1))
    return GUARD_REL_INDETERMINATE;

  // A viewpoint that can be opened compares by the type that it gives.
  if(viewpoint_can_open(a) || viewpoint_can_open(b))
    return guard_aliases_agree(a, b, with, opt);

  if(guard_agrees_exactly(with->mode))
  {
    bool arrow_exhausted = false;
    ast_t* red_a = (ast_id(a) == TK_ARROW) ?
      guard_reduce_arrow_for_agree(a, with->a_tps, with->binders, true,
        &with->shared->work, &arrow_exhausted, opt) : NULL;
    ast_t* red_b = (ast_id(b) == TK_ARROW) ?
      guard_reduce_arrow_for_agree(b, with->b_tps, with->binders, false,
        &with->shared->work, &arrow_exhausted, opt) : NULL;

    if((red_a != NULL) || (red_b != NULL))
    {
      guard_rel_t res = guard_types_agree_rec(
        (red_a != NULL) ? red_a : a,
        (red_b != NULL) ? red_b : b, with, opt);

      if(red_a != NULL)
        ast_free_unattached(red_a);

      if(red_b != NULL)
        ast_free_unattached(red_b);

      return res;
    }

    if(arrow_exhausted)
      return GUARD_REL_INDETERMINATE;
  }

  // An alias can name a viewpoint, so it has to be open before a viewpoint is
  // dropped from the other type.
  if(guard_is_open_alias(a, with->mode) || guard_is_open_alias(b, with->mode))
    return guard_aliases_agree(a, b, with, opt);

  bool drop_views = with->mode == AGREE_EQUIVALENT;
  bool equivalent = false;

  if((with->mode == AGREE_MERGE_EQUIVALENT) &&
    ((ast_id(a) == TK_ARROW) || (ast_id(b) == TK_ARROW)))
  {
    // Two equivalent interface types can have type arguments that aren't
    // equivalent, if the interface's methods don't use the type parameter. So
    // check that these two parts are.
    guard_rel_t same = guard_rel_and(guard_is_subtype_3val(a, b, opt),
      guard_is_subtype_3val(b, a, opt));

    if(same != GUARD_REL_YES)
      return same;

    drop_views = true;
    equivalent = true;
  }

  if(drop_views)
  {
    while((ast_id(a) == TK_ARROW) &&
      !viewpoint_arrow_origin_has_declared_unsat(a, opt))
      a = ast_childidx(a, 1);

    while((ast_id(b) == TK_ARROW) &&
      !viewpoint_arrow_origin_has_declared_unsat(b, opt))
      b = ast_childidx(b, 1);
  }

  bool alias = (ast_id(a) == TK_TYPEALIASREF) ||
    (ast_id(b) == TK_TYPEALIASREF);

  // An alias that doesn't open is compared as one type.
  if(with->mode == AGREE_NARROWED)
  {
    if(guard_can_stand_for(a, b))
    {
      bool stopped = false;

      if(is_eqtype_exact_noting_guard(a, b, &stopped, opt))
        return GUARD_REL_YES;

      if(stopped)
        return GUARD_REL_INDETERMINATE;
    }

    if((ast_id(a) == TK_UNIONTYPE) || (ast_id(b) == TK_UNIONTYPE))
    {
      return guard_joins_tuples(with->mode) ?
        guard_unions_agree(a, b, with, opt) :
        guard_compounds_agree(a, b, TK_UNIONTYPE, with, opt);
    }

    if((ast_id(a) == TK_ISECTTYPE) || (ast_id(b) == TK_ISECTTYPE))
      return guard_compounds_agree(a, b, TK_ISECTTYPE, with, opt);
  }

  if(alias)
    return guard_aliases_agree(a, b, with, opt);

  if(guard_joins_tuples(with->mode) &&
    ((ast_id(a) == TK_UNIONTYPE) || (ast_id(b) == TK_UNIONTYPE)))
    return guard_unions_agree(a, b, with, opt);

  if(ast_id(a) != ast_id(b))
    return GUARD_REL_NO;

  switch(ast_id(a))
  {
    case TK_TYPEPARAMREF:
      // A viewpoint, a `!` or a `^` can leave a type parameter as it is: where
      // `A` is val, `A!` and `A` are the same. The viewpoint can also make the
      // other two irrelevant: `box->A!` and `box->A` are the same for any `A`.
      if((with->mode == AGREE_MERGE_EQUIVALENT) &&
        (typeparam_root((ast_t*)ast_data(a)) ==
        typeparam_root((ast_t*)ast_data(b))))
      {
        guard_rel_t same = equivalent ? GUARD_REL_YES :
          guard_rel_and(guard_is_subtype_3val(a, b, opt),
            guard_is_subtype_3val(b, a, opt));

        if(same != GUARD_REL_NO)
          return same;
      }

      return guard_typeparamrefs_agree(a, b, with, true, opt);

    case TK_NOMINAL:
    {
      ast_t* def_a = (ast_t*)ast_data(a);
      ast_t* def_b = (ast_t*)ast_data(b);

      if((def_a == NULL) || (def_b == NULL) ||
        !is_cap_sub_cap_constraint(type_cap(a), type_eph(a),
          type_cap(b), type_eph(b)) ||
        !is_cap_sub_cap_constraint(type_cap(b), type_eph(b),
          type_cap(a), type_eph(a)))
        return GUARD_REL_NO;

      // Not every type argument of a lambda type has to be in its signature, so
      // different ones don't settle the result. In a mode that counts what a
      // call can infer, ones that agree don't either, unless they are
      // identical: they can still make another type parameter constructable.
      // Comparing them anyway can use up the work for the signatures.
      if((def_a == def_b) && (!is_lambda_type_def(def_a) ||
        !guard_counts_lambda_calls(with->mode) || type_same_tree(a, b)))
      {
        guard_rel_t args = guard_children_agree(ast_childidx(a, 2),
          ast_childidx(b, 2), with, opt);

        if(!is_lambda_type_def(def_a) || (args == GUARD_REL_YES))
          return args;
      }

      if(!is_lambda_type_def(def_a) || !is_lambda_type_def(def_b))
        return GUARD_REL_NO;

      return guard_lambda_types_agree(a, b, with, opt);
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      return guard_compounds_agree(a, b, ast_id(a), with, opt);

    case TK_ARROW:
    {
      agree_env_t env = {with, opt, GUARD_REL_YES};

      if(!viewpoint_arrow_same_marks(a, b, agree_type, &env))
        return GUARD_REL_NO;

      // guard_children_agree would also walk the record and the view context,
      // which the marks compare above.
      guard_rel_t lhs = guard_types_agree_rec(ast_child(a), ast_child(b), with,
        opt);

      if(lhs == GUARD_REL_NO)
        return GUARD_REL_NO;

      guard_rel_t rhs = guard_types_agree_rec(ast_childidx(a, 1),
        ast_childidx(b, 1), with, opt);
      return guard_rel_and(env.total, guard_rel_and(lhs, rhs));
    }

    case TK_TUPLETYPE:
      return guard_children_agree(a, b, with, opt);

    // An absent type.
    case TK_NONE:
      return GUARD_REL_YES;

    case TK_ISO:
    case TK_TRN:
      return (ast_bare_cap_eph(a) == ast_bare_cap_eph(b)) ?
        GUARD_REL_YES : GUARD_REL_NO;

    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
      return guard_types_agree_rec(ast_child(a), ast_child(b), with, opt);

    default:
      // `this` or a capability as the left side of an arrow.
      return is_subj_arrow_left_token(ast_id(a)) ?
        GUARD_REL_YES : GUARD_REL_NO;
  }
}

static guard_rel_t guard_types_agree(ast_t* a, ast_t* a_tps, ast_t* b,
  ast_t* b_tps, pass_opt_t* opt)
{
  guard_shared_t shared = guard_shared_start();
  guard_agree_t with = {a_tps, b_tps, NULL, NULL, &shared, AGREE_SAME, NULL,
    false};
  guard_rel_t res = guard_types_agree_rec(a, b, &with, opt);
  guard_shared_end(&shared);
  return res;
}

static guard_rel_t guard_types_agree_in(ast_t* a, ast_t* b,
  guard_agree_mode_t mode, pass_opt_t* opt)
{
  guard_shared_t shared = guard_shared_start();

  // A joined tuple can have unions as its elements, and those take more work to
  // compare than the aliases in the tuples that it comes from.
  if(mode == AGREE_MERGE_EQUIVALENT)
    shared.work *= 4;

  // Without this, each level of nested tuples repeats the joins of those below
  // it. In another mode, this can be a part of a subtype check, with other
  // constraints than those of the join.
  if((mode == AGREE_MERGE_EQUIVALENT) && (guard_joining != NULL))
    shared.joins = guard_joins(guard_joining);

  guard_agree_t with = {NULL, NULL, NULL, NULL, &shared, mode, NULL, false};
  guard_rel_t res = guard_types_agree_rec(a, b, &with, opt);

  guard_shared_end(&shared);
  return res;
}

bool guard_types_merge(ast_t* a, ast_t* b, pass_opt_t* opt)
{
  return guard_types_agree_in(a, b, AGREE_MERGE, opt) == GUARD_REL_YES;
}

// Whether `a` and `b`, which agree, have the same viewpoint origins that are
// unsatisfiable or undecided. viewpoint_same_declared_unsat_origins gives up on
// a lambda type that leads back to itself. AGREE_MERGE drops no viewpoint. So
// if the two agree in that mode too, with `same_origins`, they have the same
// ones.
static bool guard_same_unsat_origins(ast_t* a, ast_t* b, pass_opt_t* opt)
{
  if(viewpoint_same_declared_unsat_origins(a, b, opt) == GUARD_REL_YES)
    return true;

  guard_shared_t shared = guard_shared_start();
  shared.same_origins = true;
  guard_agree_t with = {NULL, NULL, NULL, NULL, &shared, AGREE_MERGE, NULL,
    false};
  guard_rel_t res = guard_types_agree_rec(a, b, &with, opt);
  guard_shared_end(&shared);
  return res == GUARD_REL_YES;
}

bool guard_equivalent_types_merge(ast_t* a, ast_t* b, pass_opt_t* opt)
{
  return (guard_equivalent_types_agree_3val(a, b, opt) == GUARD_REL_YES) &&
    guard_same_unsat_origins(a, b, opt);
}

guard_rel_t guard_equivalent_types_agree_3val(ast_t* a, ast_t* b,
  pass_opt_t* opt)
{
  return guard_types_agree_in(a, b, AGREE_EQUIVALENT, opt);
}

bool guard_equivalent_types_merge_as_written(ast_t* a, ast_t* b,
  pass_opt_t* opt)
{
  return guard_equivalent_types_merge_as_written_3val(a, b, opt) ==
    GUARD_REL_YES;
}

guard_rel_t guard_equivalent_types_merge_as_written_3val(ast_t* a, ast_t* b,
  pass_opt_t* opt)
{
  // The comparison gives up on a very large type, even with itself.
  if(type_same_tree(a, b))
    return GUARD_REL_YES;

  guard_rel_t agree = guard_types_agree_in(a, b, AGREE_MERGE_EQUIVALENT, opt);

  // If ponyc can't tell whether the viewpoint origins are the same, the two
  // stay separate types, as in viewpoint_erases_declared_unsat_origin.
  if((agree == GUARD_REL_NO) ||
    guard_same_unsat_origins(a, b, opt))
    return agree;

  return GUARD_REL_NO;
}

// Whether `type` names a type parameter with a lower bound, such as an A in an
// `iftype A <: F64`, or one that can stand for a tuple, or has a generic lambda
// type with one of its own, also through aliases. `seen` are the definitions of
// the aliases and lambda types that have been looked at.
static bool guard_names_fixed_typeparam(ast_t* type, astlist_t** seen,
  pass_opt_t* opt)
{
  ast_t* body = NULL;

  switch(ast_id(type))
  {
    case TK_TYPEPARAMREF:
    {
      ast_t* lower = typeparam_lower(type, opt);
      bool fixed = (lower != NULL) || typeparam_names_tuple(type);
      ast_free_unattached(lower);
      return fixed;
    }

    case TK_TYPEPARAM:
      // The type argument for a type parameter in the constraint isn't known
      // here.
      if(guard_has_typeparamref(ast_childidx(type, 1)))
        return true;
      break;

    case TK_TYPEALIASREF:
      body = ast_childidx((ast_t*)ast_data(type), 3);
      break;

    case TK_NOMINAL:
      if(is_lambda_type_def((ast_t*)ast_data(type)))
        body = ast_childidx(ast_child(ast_childidx((ast_t*)ast_data(type), 4)),
          2);
      break;

    default: {}
  }

  ast_t* def = (ast_t*)ast_data(type);

  if((body != NULL) && (astlist_find(*seen, def) == NULL))
  {
    *seen = astlist_push(*seen, def);

    // For a lambda type, the type parameters, the parameters and the result.
    size_t parts = (ast_id(type) == TK_NOMINAL) ? 3 : 1;

    for(size_t i = 0; i < parts; i++, body = ast_sibling(body))
    {
      if(guard_names_fixed_typeparam(body, seen, opt))
        return true;
    }
  }

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    if(guard_names_fixed_typeparam(child, seen, opt))
      return true;
  }

  return false;
}

bool guard_type_is_more_specific(ast_t* a, ast_t* b, bool* undecided,
  pass_opt_t* opt)
{
  // Skip the comparison if no type parameter in `a` can be equivalent to
  // another type.
  astlist_t* seen = NULL;
  bool fixed = guard_names_fixed_typeparam(a, &seen, opt);
  astlist_free(seen);

  if(!fixed)
    return false;

  guard_rel_t res = guard_types_agree_in(a, b, AGREE_NARROWED, opt);

  if(res != GUARD_REL_NO)
    res = guard_rel_and(res, guard_rel_not(guard_types_agree_in(b, a,
      AGREE_NARROWED, opt)));

  if((res == GUARD_REL_INDETERMINATE) && (undecided != NULL))
    *undecided = true;

  return (res == GUARD_REL_YES) &&
    !viewpoint_erases_declared_unsat_origin(b, a, opt);
}

// The parts of one alternative of a guard: the clauses of an `and` guard, or
// one clause. Type parameters of `src_tps` are rebound to those of `dst_tps`.
static void guard_alt_parts(ast_t* alt, ast_t* owner, ast_t* src_tps,
  ast_t* dst_tps, guard_parts_t* parts, pass_opt_t* opt)
{
  guard_parts_init(parts);

  if(ast_id(alt) == TK_IFTYPEGUARD)
  {
    guard_clause_parts_rebound(alt, owner, src_tps, dst_tps, parts, opt);
    return;
  }

  pony_assert(ast_id(alt) == TK_IFTYPEGUARD_AND);

  for(ast_t* c = ast_child(alt); c != NULL; c = ast_sibling(c))
    guard_clause_parts_rebound(c, owner, src_tps, dst_tps, parts, opt);
}

// The most unions and intersections that one flat copy opens. Aliases that
// name the same alias in a union and in an intersection in turn double the
// number at each level.
#define GUARD_FLAT_LIMIT 64

// guard_flat_copy, with the number of unions and intersections that it can
// still open in `left`. Past that number, a member stays as it is written.
static ast_t* guard_flat_copy_within(ast_t* type, size_t* left)
{
  if(*left == 0)
    return ast_dup(type);

  ast_t* compound = type;
  ast_t* unfolded = NULL;

  if(ast_id(type) == TK_TYPEALIASREF)
  {
    unfolded = typealias_unfold(type);

    if(unfolded != NULL)
      compound = unfolded;
  }

  if((ast_id(compound) != TK_UNIONTYPE) && (ast_id(compound) != TK_ISECTTYPE))
  {
    ast_free_unattached(unfolded);
    return ast_dup(type);
  }

  (*left)--;
  astlist_t* members = NULL;
  guard_collect_t collect = {ast_id(compound), AGREE_SAME, NULL, NULL, false,
    NULL, NULL};
  guard_collect_members(compound, &collect, &members);
  ast_t* flat = ast_from(type, ast_id(compound));

  // The list has the members in reverse order. A member can be a union or an
  // intersection of the other kind, or an alias for one.
  for(astlist_t* m = members; m != NULL; m = astlist_next(m))
    ast_add(flat, guard_flat_copy_within(astlist_data(m), left));

  astlist_free(members);
  guard_collect_free(&collect);
  ast_free_unattached(unfolded);

  if(ast_childcount(flat) == 1)
  {
    ast_t* only = ast_dup(ast_child(flat));
    ast_free_unattached(flat);
    return only;
  }

  return flat;
}

// A copy of `type` in which a union or intersection, also one behind an alias
// or inside another one, has each of its members once. Aliases can name the
// same alias in more than one way, and a subtype check follows every way.
static ast_t* guard_flat_copy(ast_t* type)
{
  size_t left = GUARD_FLAT_LIMIT;
  return guard_flat_copy_within(type, &left);
}

static guard_rel_t guard_constraint_subtype(ast_t* sub, ast_t* super,
  pass_opt_t* opt)
{
  // A type is a subtype of itself. The subtype check compares the type
  // arguments level by level, and it can go over a limit before it finds that.
  if(guard_same_tree(sub, super, NULL))
    return GUARD_REL_YES;

  ast_t* flat_sub = guard_flat_copy(sub);
  ast_t* flat_super = guard_flat_copy(super);
  bool expansive = false;
  bool non_monotone = false;
  bool ok = is_subtype_constraint_noting_stops(flat_sub, flat_super,
    &expansive, &non_monotone, opt);
  ast_free_unattached(flat_sub);
  ast_free_unattached(flat_super);

  if(ok)
    return GUARD_REL_YES;

  // A check that stopped is never a no: another compiler with another limit
  // could decide it, and the two must not both accept a program and run it
  // differently.
  return (expansive || non_monotone) ? GUARD_REL_INDETERMINATE : GUARD_REL_NO;
}

// Whether the left sides of two clauses are statically equivalent.
// GUARD_REL_INDETERMINATE when a subtype check stopped.
static guard_rel_t guard_left_sides_equivalent(ast_t* a, ast_t* b,
  pass_opt_t* opt)
{
  if(guard_same_tree(a, b, NULL))
    return GUARD_REL_YES;

  bool ab_stopped = false;
  bool ba_stopped = false;

  bool ab = is_subtype_noting_guard(a, b, &ab_stopped, opt);

  if(!ab && !ab_stopped)
    return GUARD_REL_NO;

  bool ba = is_subtype_noting_guard(b, a, &ba_stopped, opt);

  if(!ba && !ba_stopped)
    return GUARD_REL_NO;

  return (ab && ba) ? GUARD_REL_YES : GUARD_REL_INDETERMINATE;
}

// Whether the clauses `e` all hold for every type that satisfies the clauses
// `l`: the alternative `e` of an earlier guard covers the alternative `l` of a
// later one. A clause of `e` holds if a clause of `l` has an equivalent left
// side, and a right side that is a subtype of the right side of the clause of
// `e`, or if it holds with the clauses of `l` as bounds on their type
// parameters. If the constraint of another type parameter leads to a bounded
// one, that bound counts there too. Clauses that no type can satisfy cover
// nothing and aren't covered.
//
// If `holds` isn't NULL, it has the result so far for each clause of `e`, which
// is GUARD_REL_NO at the start. The function skips a clause that is already a
// yes. It compares every other clause, even after one is a no, because a later
// call can find a yes for that one. It combines each new result with the one in
// `holds` by guard_rel_or, and returns whether all the clauses hold by those
// results. If no type satisfies `l`, it returns a no and leaves `holds` alone.
static guard_rel_t guard_parts_cover_clauses(guard_parts_t* e,
  guard_parts_t* l, guard_rel_t* holds, pass_opt_t* opt)
{
  if(e->subs.count == 0)
    return e->cut_off ? GUARD_REL_INDETERMINATE : GUARD_REL_YES;

  if(l->subs.count == 0)
    return GUARD_REL_NO;

  guard_rel_t unsat = guard_parts_shown_unsatisfiable(l, opt);

  if(unsat == GUARD_REL_YES)
    return GUARD_REL_NO;

  if(subtype_work_spent())
    return GUARD_REL_INDETERMINATE;

  // Making the bounds already checks types that name the narrowed type
  // parameters. An intersection with a constraint such as Any #any can make the
  // checks below take exponentially long, so that's left out. A check of
  // methods, which makes new bounds at each step, keeps it. It counts how often
  // a named type comes up, and would stop earlier with the other bound alone.
  subtype_temp_typeparam_enter();
  guard_bounds_t* bounds = bounds_make(l->subs.items, l->sups.items,
    l->subs.count, true, opt);
  guard_rel_t res = GUARD_REL_YES;

  size_t i;

  for(i = 0; (i < e->subs.count) &&
    ((holds != NULL) || (res != GUARD_REL_NO)) && !subtype_work_spent(); i++)
  {
    if((holds != NULL) && (holds[i] == GUARD_REL_YES))
      continue;

    ast_t* e_sub = e->subs.items[i];
    ast_t* e_sup = e->sups.items[i];
    guard_rel_t rel = GUARD_REL_NO;

    for(size_t j = 0;
      (j < l->subs.count) && (rel != GUARD_REL_YES) && !subtype_work_spent();
      j++)
    {
      guard_rel_t direct = guard_left_sides_equivalent(e_sub,
        l->subs.items[j], opt);

      if(direct == GUARD_REL_YES)
        direct = guard_constraint_subtype(l->sups.items[j], e_sup, opt);

      rel = guard_rel_or(rel, direct);
    }

    if((rel != GUARD_REL_YES) && !subtype_work_spent())
    {
      ast_t* n_sub = ast_dup(e_sub);
      ast_t* n_sup = ast_dup(e_sup);
      guard_bounds_apply(bounds, n_sub);
      guard_bounds_apply(bounds, n_sup);
      rel = guard_rel_or(rel, guard_constraint_subtype(n_sub, n_sup, opt));

      if((rel != GUARD_REL_YES) && !subtype_work_spent())
      {
        bool more = guard_bounds_apply_dependent(bounds, n_sub, true);
        more = guard_bounds_apply_dependent(bounds, n_sup, true) || more;

        if(more)
          rel = guard_rel_or(rel, guard_constraint_subtype(n_sub, n_sup, opt));
      }

      ast_free_unattached(n_sub);
      ast_free_unattached(n_sup);
    }

    if((rel != GUARD_REL_YES) && subtype_work_spent())
      rel = GUARD_REL_INDETERMINATE;

    if((rel == GUARD_REL_NO) && (unsat == GUARD_REL_INDETERMINATE))
      rel = GUARD_REL_INDETERMINATE;

    if(holds != NULL)
    {
      holds[i] = guard_rel_or(holds[i], rel);
      rel = holds[i];
    }

    res = guard_rel_and(res, rel);
  }

  if((i < e->subs.count) && (res != GUARD_REL_NO) && subtype_work_spent())
    res = GUARD_REL_INDETERMINATE;

  subtype_temp_typeparam_leave();
  guard_bounds_free(bounds);

  // Parts that say less than the earlier guard don't show that it holds.
  if((res == GUARD_REL_YES) && e->cut_off)
    res = GUARD_REL_INDETERMINATE;

  return res;
}

// guard_parts_cover_clauses, for one comparison with the constraints as they
// are.
static guard_rel_t guard_parts_cover_as_written(guard_parts_t* e,
  guard_parts_t* l, pass_opt_t* opt)
{
  return guard_parts_cover_clauses(e, l, NULL, opt);
}

// case_compare_each counts pairs of clauses, also for a combination of
// capabilities that it then rules out. It stops before a combination if the
// pairs of the two guards would bring the count above this.
#define GUARD_CASE_LIMIT 65536

// A type parameter that a comparison of two guards depends on.
typedef struct case_typeparam_t
{
  // The root of its definitions, and the definition that the guards use.
  ast_t* root;
  ast_t* def;

  // Whether the guards name it, or a constraint that they lead to does.
  bool in_guards;

  // Whether this parameter was added as a sibling of an in-scope parameter.
  bool sibling_in_scope;

  // Whether the type argument has to be concrete. If so, no other type argument
  // is in a constraint that is a plain reference to this type parameter.
  bool single;

  // The type parameter that stands for this one in the comparison, because the
  // two must have the same type argument. It is this one itself if none does.
  struct case_typeparam_t* same;

  // For one that stands for itself: the definition that the comparison uses,
  // and whether the comparison takes its capabilities one at a time. If so,
  // these are the capabilities and the index of the current one.
  ast_t* case_def;
  bool split;
  cap_member_t caps[CAP_MEMBERS_MAX];
  int cap_count;
  int cap;

  // Whether the comparison replaces it by its exact type, and whether
  // case_mark_reached found it.
  bool exact;
  bool reached;

  // The constraint that case_constraints_substitute replaced.
  ast_t* replaced;

  // Cached expanded constraint members (TK_TYPEARGS), populated lazily once.
  ast_t* constraint_members;

  struct case_typeparam_t* next;
} case_typeparam_t;

static case_typeparam_t* case_typeparam_find(case_typeparam_t* list,
  ast_t* def)
{
  ast_t* root = typeparam_root(def);

  while((list != NULL) && (list->root != root))
    list = list->next;

  return list;
}

// Add the type parameter `def` at the end of the list, if it isn't there yet.
static case_typeparam_t* case_typeparams_add(case_typeparam_t** list,
  ast_t* def)
{
  if(case_typeparam_find(*list, def) != NULL)
    return NULL;

  case_typeparam_t* t = POOL_ALLOC(case_typeparam_t);
  t->root = typeparam_root(def);
  t->def = def;
  t->in_guards = false;
  t->sibling_in_scope = false;
  t->single = is_constructable(t->root);
  t->same = t;
  t->case_def = NULL;
  t->split = false;
  t->cap_count = 0;
  t->cap = 0;
  t->exact = false;
  t->reached = false;
  t->replaced = NULL;
  t->constraint_members = NULL;
  t->next = NULL;

  while(*list != NULL)
    list = &(*list)->next;

  *list = t;
  return t;
}

// Add every type parameter that `type` names, but not those that only their
// constraints name.
static void case_typeparams_add_named(case_typeparam_t** list, ast_t* type)
{
  if(ast_id(type) == TK_TYPEPARAMREF)
    case_typeparams_add(list, (ast_t*)ast_data(type));

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
    case_typeparams_add_named(list, child);
}

static void case_typeparams_add_parts(case_typeparam_t** list,
  guard_parts_t* parts)
{
  for(size_t i = 0; i < parts->subs.count; i++)
  {
    case_typeparams_add_named(list, parts->subs.items[i]);
    case_typeparams_add_named(list, parts->sups.items[i]);
  }
}

// Whether `type` names a type parameter in the list outside the type arguments
// of a class, an actor, a primitive, a struct, a trait or an interface.
static bool case_typeparams_named(case_typeparam_t* list, ast_t* type)
{
  if(ast_id(type) == TK_NOMINAL)
    return false;

  if((ast_id(type) == TK_TYPEPARAMREF) &&
    (case_typeparam_find(list, (ast_t*)ast_data(type)) != NULL))
    return true;

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if(case_typeparams_named(list, child))
      return true;
  }

  return false;
}

// Active subtype-assumption scope for one guard-coverage check.
// `frame_named` caches each active frame's subtype_find_named set on first
// use (`frames_loaded`).
typedef struct case_scope_t
{
  bool in_subtype;
  bool frames_loaded;
  ast_t* method_tps;
  astlist_t** frame_named;
  size_t frame_count;
} case_scope_t;

static void case_scope_init(case_scope_t* scope)
{
  scope->in_subtype = type_assume_depth(TYPE_ASSUME_SUBTYPE) > 0;
  scope->frames_loaded = false;
  scope->method_tps = NULL;
  scope->frame_named = NULL;
  scope->frame_count = 0;
}

static void case_scope_ensure_frames(case_scope_t* scope)
{
  if(scope->frames_loaded)
  {
    pony_assert(type_assume_depth(TYPE_ASSUME_SUBTYPE) == scope->frame_count);
    return;
  }

  scope->frames_loaded = true;
  scope->frame_count = type_assume_depth(TYPE_ASSUME_SUBTYPE);

  if(scope->frame_count == 0)
    return;

  size_t size = scope->frame_count * sizeof(astlist_t*);
  scope->frame_named = (astlist_t**)ponyint_pool_alloc_size(size);
  memset(scope->frame_named, 0, size);

  for(size_t i = 0; i < scope->frame_count; i++)
  {
    subtype_count_limited(NULL);

    if(subtype_work_spent())
      break;

    ast_t* sub = NULL;
    ast_t* super = NULL;
    astlist_t* named = NULL;
    astlist_t* seen = NULL;

    if(type_assume_at(TYPE_ASSUME_SUBTYPE, i, &sub, &super))
    {
      if(sub != NULL)
      {
        subtype_count_limited(sub);
        subtype_find_named(sub, false, &named, &seen);
      }

      if(super != NULL)
      {
        subtype_count_limited(super);
        subtype_find_named(super, false, &named, &seen);
      }
    }

    astlist_free(seen);
    scope->frame_named[i] = named;
  }
}

static void case_scope_free(case_scope_t* scope)
{
  if(scope->frame_named != NULL)
  {
    for(size_t i = 0; i < scope->frame_count; i++)
      astlist_free(scope->frame_named[i]);

    ponyint_pool_free_size(scope->frame_count * sizeof(astlist_t*),
      scope->frame_named);
    scope->frame_named = NULL;
  }

  scope->frame_count = 0;
  scope->frames_loaded = false;
}

// Whether at least one active subtype assumption frame names `anchor` and
// every active frame naming `anchor` also names `target`. If an enclosing
// frame names `anchor` without `target`, is_assumption_instance (subtype.c)
// can alpha-rename `anchor` without preserving its relation to `target`.
static bool case_root_preserved_for(case_scope_t* scope, ast_t* anchor,
  ast_t* target)
{
  if(subtype_work_spent())
    return false;

  case_scope_ensure_frames(scope);

  if(subtype_work_spent())
    return false;

  bool found_anchor = false;

  for(size_t i = 0; i < scope->frame_count; i++)
  {
    if(astlist_find(scope->frame_named[i], anchor) != NULL)
    {
      found_anchor = true;

      if(astlist_find(scope->frame_named[i], target) == NULL)
        return false;
    }
  }

  return found_anchor;
}

static bool case_typeparam_in_scope(const case_typeparam_t* t)
{
  return t->sibling_in_scope || type_assume_in_scope(t->root);
}

static bool case_typeparam_is_renamable(const case_typeparam_t* t,
  const case_scope_t* scope)
{
  if(!scope->in_subtype)
    return false;

  if((scope->method_tps != NULL) && (ast_parent(t->def) == scope->method_tps))
    return false;

  return !case_typeparam_in_scope(t);
}

// The members of an intersection, or the type itself.
static ast_t* case_first_member(ast_t* type)
{
  return (ast_id(type) == TK_ISECTTYPE) ? ast_child(type) : type;
}

static ast_t* case_next_member(ast_t* type, ast_t* member)
{
  return (member == type) ? NULL : ast_sibling(member);
}

// Append a copy of each member of `constraint` to `members`, unfolding alias
// members. When `expand_unnamed` is true, this expands each plain-bound type
// parameter not preserved in every active frame naming `anchor_root` to its
// own constraint members, mirroring add_goals (subtype.c): diverging allows
// guard shadowing to correlate alpha-renamed parameters unsoundly.
static void case_constraint_members_expand(ast_t* constraint,
  bool expand_unnamed, ast_t* anchor_root, case_scope_t* scope, ast_t* members,
  astlist_t** seen, size_t* left)
{
  ast_t* flat = guard_flat_copy_within(constraint, left);

  for(ast_t* m = case_first_member(flat);
    (m != NULL) && !subtype_work_spent();
    m = case_next_member(flat, m))
  {
    ast_t* unfolded = (ast_id(m) == TK_TYPEALIASREF) ? typealias_unfold(m) :
      NULL;
    ast_t* elem = (unfolded != NULL) ? unfolded : m;

    if(expand_unnamed && (unfolded != NULL) &&
      (ast_id(unfolded) == TK_ISECTTYPE))
    {
      if((*left > 0) && !subtype_work_spent())
      {
        (*left)--;
        subtype_count_limited(NULL);
        case_constraint_members_expand(unfolded, true, anchor_root, scope,
          members, seen, left);
        ast_free_unattached(unfolded);
        continue;
      }

      ast_free_unattached(unfolded);

      if(!subtype_work_spent())
        ast_append(members, ast_dup(m));

      continue;
    }

    if(expand_unnamed && is_plain_typeparamref(elem))
    {
      ast_t* def = (ast_t*)ast_data(elem);

      if(!case_root_preserved_for(scope, anchor_root, typeparam_root(def)))
      {
        if((*left > 0) && !subtype_work_spent() && !astlist_find(*seen, def))
        {
          (*left)--;
          subtype_count_limited(NULL);
          *seen = astlist_push(*seen, def);
          case_constraint_members_expand(ast_childidx(def, 1), true,
            anchor_root, scope, members, seen, left);
        }

        if(unfolded != NULL)
          ast_free_unattached(unfolded);

        continue;
      }
    }

    ast_append(members, (unfolded != NULL) ? unfolded : ast_dup(m));
  }

  ast_free_unattached(flat);
}

static ast_t* case_constraint_members_get(case_typeparam_t* t,
  case_scope_t* scope)
{
  if(t->constraint_members == NULL)
  {
    t->constraint_members = ast_from(t->def, TK_TYPEARGS);
    bool expand_unnamed = case_typeparam_is_renamable(t, scope);
    astlist_t* seen = NULL;
    size_t left = GUARD_FLAT_LIMIT;
    case_constraint_members_expand(ast_childidx(t->def, 1), expand_unnamed,
      t->root, scope, t->constraint_members, &seen, &left);
    astlist_free(seen);
  }

  return t->constraint_members;
}

// Add the type parameters that the constraints of `t` and of those after it
// name.
static void case_typeparams_add_constraints(case_typeparam_t** list,
  case_typeparam_t* t, case_scope_t* scope)
{
  for(; (t != NULL) && !subtype_work_spent(); t = t->next)
  {
    ast_t* members = case_constraint_members_get(t, scope);

    if(!subtype_work_spent())
      case_typeparams_add_named(list, members);
  }
}

static bool case_root_in_scope(case_typeparam_t* list, ast_t* def)
{
  if(def == NULL)
    return false;

  ast_t* root = typeparam_root(def);

  if(type_assume_in_scope(root))
    return true;

  case_typeparam_t* found = case_typeparam_find(list, root);
  return (found != NULL) && found->sibling_in_scope;
}

static bool case_constraint_in_scope(case_typeparam_t* list, ast_t* type)
{
  if((ast_id(type) == TK_TYPEPARAMREF) &&
    !case_root_in_scope(list, (ast_t*)ast_data(type)))
    return false;

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if(!case_constraint_in_scope(list, child))
      return false;
  }

  return true;
}

static bool case_constraint_preserved_for(case_scope_t* scope, ast_t* tp_root,
  ast_t* type)
{
  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(type);

    if(def == NULL)
      return false;

    ast_t* p_root = typeparam_root(def);

    if(!case_root_preserved_for(scope, tp_root, p_root))
      return false;

    if(!type_assume_in_scope(p_root) &&
      !case_root_preserved_for(scope, p_root, tp_root))
      return false;
  }

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if(!case_constraint_preserved_for(scope, tp_root, child))
      return false;
  }

  return true;
}

// Add each type parameter that is declared beside one in the list, if its
// constraint names one in the list outside the type arguments of a named type.
// Also add those that the constraints of the added ones name. X: (Z & W) can
// require Z and W to have the same type argument.
//
// Inside a recursive subtype check, is_assumption_instance (subtype.c) can
// alpha-rename out-of-scope type parameters without checking sibling
// constraints. Skip siblings that renaming can separate from the parameters
// their constraints name.
static void case_typeparams_add_related(case_typeparam_t** list,
  case_scope_t* scope)
{
  bool added_any;

  do
  {
    added_any = false;

    for(case_typeparam_t* t = *list;
      (t != NULL) && !subtype_work_spent(); t = t->next)
    {
      ast_t* params = ast_parent(t->def);

      if((params == NULL) || (ast_id(params) != TK_TYPEPARAMS))
        continue;

      bool allow_all = !scope->in_subtype || (params == scope->method_tps);
      bool t_in_scope = !allow_all && case_typeparam_in_scope(t);
      ast_t* t_root_params = ast_parent(t->root);

      for(ast_t* tp = ast_child(params);
        (tp != NULL) && !subtype_work_spent(); tp = ast_sibling(tp))
      {
        subtype_count_limited(NULL);

        if(subtype_work_spent())
          return;

        if(case_typeparam_find(*list, tp) != NULL)
          continue;

        ast_t* c = ast_childidx(tp, 1);

        if(!case_typeparams_named(*list, c))
          continue;

        bool added_in_scope = false;

        if(!allow_all)
        {
          ast_t* tp_root = typeparam_root(tp);
          bool same_decl_params = (t_root_params != NULL) &&
            (ast_id(t_root_params) == TK_TYPEPARAMS) &&
            (ast_parent(tp_root) == t_root_params);
          bool ok_scope = t_in_scope && same_decl_params &&
            case_constraint_in_scope(*list, c);
          bool ok_top = !ok_scope &&
            case_root_preserved_for(scope, t->root, tp_root) &&
            case_constraint_preserved_for(scope, tp_root, c);

          if(!ok_scope && !ok_top)
            continue;

          added_in_scope = ok_scope;
        }

        case_typeparam_t* added = case_typeparams_add(list, tp);

        if(added != NULL)
        {
          if(added_in_scope)
            added->sibling_in_scope = true;

          case_typeparams_add_constraints(list, added, scope);
          added_any = true;
        }
      }
    }
  } while(added_any && !subtype_work_spent());
}

static void case_typeparams_free(case_typeparam_t* list)
{
  while(list != NULL)
  {
    case_typeparam_t* next = list->next;
    ast_free_unattached(list->constraint_members);
    POOL_FREE(case_typeparam_t, list);
    list = next;
  }
}

// The type parameter in the list that `type` is a reference to. NULL if `type`
// isn't a plain reference.
static case_typeparam_t* case_plain_ref(case_typeparam_t* list, ast_t* type,
  pass_opt_t* opt)
{
  if(!is_plain_ref(type, opt))
    return NULL;

  return case_typeparam_find(list, (ast_t*)ast_data(type));
}

// Record that `t` and `required` have the same type argument, if
// required->single. The caller found that `t`'s type argument has to be in
// constraint `required`. Returns whether this joined two that were separate.
static bool case_typeparams_join(case_typeparam_t* list, case_typeparam_t* t,
  case_typeparam_t* required)
{
  if((t == NULL) || (required == NULL) || !required->single ||
    (t->same == required->same))
    return false;

  case_typeparam_t* from = t->same;

  for(case_typeparam_t* u = list; u != NULL; u = u->next)
  {
    if(u->same == from)
    {
      u->same = required->same;
      u->single = true;
    }
  }

  return true;
}

// Find which type parameters must have the same type argument, with the same
// capability, in every type that satisfies the clauses `l`. A constructable
// constraint needs a concrete type argument, so when Z's declared constraint is
// constructable, only Z's own type argument is in constraint Z. With
// Z: C #read, where C is a class, Y: Z gives Y and Z the same type argument,
// and so does the clause Y <: Z. X: (Z & W) does the same for Z and W when W's
// declared constraint is constructable too.
static void case_typeparams_join_all(case_typeparam_t* list, guard_parts_t* l,
  case_scope_t* scope, pass_opt_t* opt)
{
  bool changed = true;

  while(changed && !subtype_work_spent())
  {
    changed = false;

    for(size_t i = 0; (i < l->subs.count) && !subtype_work_spent(); i++)
    {
      changed = case_typeparams_join(list,
        case_plain_ref(list, l->subs.items[i], opt),
        case_plain_ref(list, l->sups.items[i], opt)) || changed;
    }

    for(case_typeparam_t* t = list;
      (t != NULL) && !subtype_work_spent(); t = t->next)
    {
      ast_t* members = case_constraint_members_get(t, scope);

      for(ast_t* m = ast_child(members);
        (m != NULL) && !subtype_work_spent(); m = ast_sibling(m))
      {
        changed = case_typeparams_join(list, t,
          case_plain_ref(list, m, opt)) || changed;
      }
    }
  }
}

// Keep the capabilities in `t` that the member `m` of its constraint allows.
// A type argument for `C iso!` has capability `tag`; `C iso^` allows only
// `iso^`, and `C iso` allows only `iso`.
static void case_typeparam_keep_caps(case_typeparam_t* t, ast_t* m)
{
  cap_member_t members[CAP_MEMBERS_MAX];
  int count = cap_members(type_cap(m), type_eph(m), members);
  int kept = 0;

  for(int i = 0; i < t->cap_count; i++)
  {
    bool found = false;

    for(int j = 0; !found && (j < count); j++)
    {
      cap_member_t member = members[j];
      cap_aliasing(&member.cap, &member.eph);
      found = (t->caps[i].cap == member.cap) && (t->caps[i].eph == member.eph);
    }

    if(found)
      t->caps[kept++] = t->caps[i];
  }

  t->cap_count = kept;
}

// Make the definition of `t`, which stands for itself. Its constraint has the
// members of the constraint of each type parameter that `t` stands for. A
// concrete type argument has one capability, and each member has to allow it.
// A type argument that isn't concrete can have more than one: with a trait T,
// (T ref | T val) can be a type argument for T #read. When that is possible,
// the constraint keeps its capabilities. It also keeps them when the guards
// don't lead to the type parameter, because taking them one at a time would
// multiply the combinations.
static void case_typeparam_define(case_typeparam_t* list, case_typeparam_t* t,
  ast_t* defs, case_scope_t* scope, pass_opt_t* opt)
{
  ast_t* constraint = ast_from(t->def, TK_ISECTTYPE);
  bool in_guards = false;
  bool can_be_ephemeral = true;

  for(case_typeparam_t* u = list; u != NULL; u = u->next)
  {
    if(u->same == t)
    {
      ast_t* members = case_constraint_members_get(u, scope);

      for(ast_t* m = ast_child(members); m != NULL; m = ast_sibling(m))
        ast_append(constraint, ast_dup(m));

      in_guards = in_guards || u->in_guards;
      can_be_ephemeral = can_be_ephemeral &&
        typeparam_declared_can_be_ephemeral(u->def);
    }
  }

  bool has_nominal = false;

  // An iftype can tell an iso^ from an iso, but a type argument can be iso^ or
  // trn^ only when every joined parameter's declared constraint allows it.
  t->cap_count = cap_members(can_be_ephemeral ? TK_CAP_ANY_STAR : TK_CAP_ANY,
    TK_NONE, t->caps);

  ast_t* m = ast_child(constraint);

  while(m != NULL)
  {
    ast_t* next = ast_sibling(m);
    case_typeparam_t* named = case_plain_ref(list, m, opt);

    if((named != NULL) && (named->same == t))
    {
      ast_remove(m);
    } else if(ast_id(m) == TK_NOMINAL) {
      has_nominal = true;
      case_typeparam_keep_caps(t, m);
    }

    m = next;
  }

  t->split = t->single && has_nominal && in_guards;

  BUILD(def, t->def,
    NODE(TK_TYPEPARAM,
      ID(ast_name(ast_child(t->def)))
      TREE(constraint)
      NONE));

  ast_setdata(def, t->root);
  ast_append(defs, def);
  t->case_def = def;
}

// Leave out each member of the constraint of `def`, one of `defs`, that leads
// back to `def`, because a subtype check on it would never end. With
// V: (Z | None) and X: (Z & V), where Z and X have the same type argument, the
// constraint of Z would name V, and V's constraint names Z.
static void case_constraint_finish(ast_t* defs, ast_t* def, pass_opt_t* opt)
{
  ast_t* constraint = ast_childidx(def, 1);
  ast_t* root = typeparam_root(def);
  ast_t* m = ast_child(constraint);

  while(m != NULL)
  {
    ast_t* next = ast_sibling(m);

    if(bounds_reach(defs, root, m))
      ast_remove(m);

    m = next;
  }

  if(ast_child(constraint) == NULL)
  {
    // A type parameter with no constraint has itself as its constraint.
    BUILD(self, def,
      NODE(TK_TYPEPARAMREF,
        ID(ast_name(ast_child(def)))
        NONE
        NONE));

    ast_setdata(self, def);
    ast_replace(&constraint, self);
  } else if(ast_childcount(constraint) == 1) {
    ast_t* only = ast_pop(constraint);
    ast_replace(&constraint, only);
  }
}

// Make each reference in `type` name the case_def of its type parameter.
static void case_typeparams_apply(case_typeparam_t* list, ast_t* type)
{
  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    case_typeparam_t* found = case_typeparam_find(list,
      (ast_t*)ast_data(type));
    pony_assert(found != NULL);
    ast_setdata(type, found->same->case_def);
  }

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
    case_typeparams_apply(list, child);
}

// Give each reference in `type` the capability that typeparam_set_cap gives it
// for the constraints as they are now.
static void case_update_caps(ast_t* type)
{
  if(ast_id(type) == TK_TYPEPARAMREF)
    typeparam_set_cap(type);

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
    case_update_caps(child);
}

static void case_parts_copy(case_typeparam_t* list, guard_parts_t* parts,
  guard_parts_t* out)
{
  guard_parts_init(out);
  out->cut_off = parts->cut_off;

  for(size_t i = 0; i < parts->subs.count; i++)
  {
    ast_t* sub = ast_dup(parts->subs.items[i]);
    ast_t* sup = ast_dup(parts->sups.items[i]);
    case_typeparams_apply(list, sub);
    case_typeparams_apply(list, sup);
    ast_vec_push(&out->subs, sub);
    ast_vec_push(&out->sups, sup);
  }
}

static void case_parts_update_caps(guard_parts_t* parts)
{
  for(size_t i = 0; i < parts->subs.count; i++)
  {
    case_update_caps(parts->subs.items[i]);
    case_update_caps(parts->sups.items[i]);
  }
}

// Fill `out` with a clause for each member of a constraint in `defs` that is an
// intersection, with its current capabilities. Z: (C #read & W) gives
// Z <: C ref and Z <: W when Z's type argument is a C ref. The two can't both
// hold with W: T val.
static void case_constraint_parts(ast_t* defs, guard_parts_t* out,
  pass_opt_t* opt)
{
  guard_parts_init(out);

  for(ast_t* def = ast_child(defs); def != NULL; def = ast_sibling(def))
  {
    ast_t* constraint = ast_childidx(def, 1);

    if(ast_id(constraint) != TK_ISECTTYPE)
      continue;

    for(ast_t* m = ast_child(constraint); m != NULL; m = ast_sibling(m))
    {
      ast_vec_push(&out->subs, typeparam_plain_ref(def, opt));
      ast_vec_push(&out->sups, ast_dup(m));
    }
  }
}

// Go to the next combination of capabilities. Returns false after the last one.
static bool case_next(case_typeparam_t* list)
{
  for(case_typeparam_t* t = list; t != NULL; t = t->next)
  {
    if(t->split && (++t->cap < t->cap_count))
      return true;

    t->cap = 0;
  }

  return false;
}

// Give the constraints in `defs` the current combination of capabilities.
static void case_set_caps(case_typeparam_t* list)
{
  for(case_typeparam_t* t = list; t != NULL; t = t->next)
  {
    if(!t->split)
      continue;

    ast_t* constraint = ast_childidx(t->case_def, 1);

    for(ast_t* m = case_first_member(constraint); m != NULL;
      m = case_next_member(constraint, m))
    {
      if(ast_id(m) == TK_NOMINAL)
      {
        type_clear_changes(m);
        type_set_eph(m, TK_NONE);
        type_set_start_cap(m, t->caps[t->cap].cap);
        type_set_eph(m, t->caps[t->cap].eph);
      }
    }
  }
}

// Give each reference in the definitions and the clauses the capability that
// typeparam_set_cap gives it for the constraints as they are now.
static void case_refresh(ast_t* defs, guard_parts_t* e, guard_parts_t* l)
{
  // A reference in a constraint gets its capability from another constraint,
  // which can depend on a third one. Once for each definition brings them all
  // up to date.
  for(ast_t* def = ast_child(defs); def != NULL; def = ast_sibling(def))
    case_update_caps(defs);

  case_parts_update_caps(e);
  case_parts_update_caps(l);
}

// Whether each type parameter has a capability, with the constraints as they
// are now. With Z: (C #any & (V val | V ref)), Z's type argument can't be a
// C iso, so Z has no capability in the combination with C iso. The constraints
// can still rule out a combination for another reason.
static bool case_caps_possible(case_typeparam_t* list, pass_opt_t* opt)
{
  for(case_typeparam_t* t = list; t != NULL; t = t->next)
  {
    if(t->same != t)
      continue;

    // No capability is in every member of the constraint.
    if(t->split && (t->cap_count == 0))
      return false;

    ast_t* ref = typeparam_plain_ref(t->case_def, opt);
    bool possible = typeparam_constraint_cap(ref) != TK_NONE;
    ast_free_unattached(ref);

    if(!possible)
      return false;
  }

  return true;
}

// The class, actor or primitive that a constraint is, or that is a member of it
// if it is an intersection. NULL if there is none, also when one is only in a
// union. A struct is left out, because most type parameters can't be one.
static ast_t* case_class_member(ast_t* constraint)
{
  for(ast_t* m = case_first_member(constraint); m != NULL;
    m = case_next_member(constraint, m))
  {
    if(ast_id(m) != TK_NOMINAL)
      continue;

    switch(ast_id((ast_t*)ast_data(m)))
    {
      case TK_CLASS:
      case TK_ACTOR:
      case TK_PRIMITIVE:
        return m;

      default: {}
    }
  }

  return NULL;
}

// The class, actor or primitive in `t`'s constraint, which is the exact type of
// its type argument for the current capability. Type parameters inside it
// aren't replaced. NULL if there is none, or if the comparison doesn't take
// `t`'s capabilities one at a time.
static ast_t* case_exact_member(case_typeparam_t* t)
{
  return t->split ? case_class_member(ast_childidx(t->case_def, 1)) : NULL;
}

// Mark each type parameter that `type` names, also inside type arguments, if it
// has an exact type. Also mark those that the exact types lead to.
static void case_mark_reached(case_typeparam_t* list, ast_t* type)
{
  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    case_typeparam_t* t = case_typeparam_find(list,
      (ast_t*)ast_data(type))->same;
    ast_t* only = case_exact_member(t);

    if((only != NULL) && !t->reached)
    {
      t->reached = true;
      case_mark_reached(list, only);
    }
  }

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
    case_mark_reached(list, child);
}

// Find the type parameters that the comparison replaces by their exact types.
// The comparison takes their capabilities one at a time, and their constraints
// have a class, an actor or a primitive. So the type argument is one exact type
// for each capability. With Z: (C #read & W), it is C val for val. With
// Z: G[Z] ref, the exact type names Z, and replacing Z in it would never end.
// Such a type parameter isn't replaced.
static void case_find_exact(case_typeparam_t* list)
{
  for(case_typeparam_t* t = list; t != NULL; t = t->next)
  {
    ast_t* only = case_exact_member(t);

    if(only == NULL)
      continue;

    for(case_typeparam_t* u = list; u != NULL; u = u->next)
      u->reached = false;

    case_mark_reached(list, only);
    t->exact = !t->reached;
  }
}

// The most nodes, in all, of the types that case_exact_types or
// guard_forced_typeargs makes by replacing type parameters. A type can name
// another type parameter twice, so the size can double with each type
// parameter.
#define GUARD_EXACT_LIMIT 1024

// Fill `params` with the type parameters that case_find_exact found, and `args`
// with their exact types for the current combination of capabilities. Returns
// false if the types are too large.
static bool case_exact_types(case_typeparam_t* list, ast_t* params,
  ast_t* args, pass_opt_t* opt)
{
  for(case_typeparam_t* t = list; t != NULL; t = t->next)
  {
    if(!t->exact)
      continue;

    BUILD(param, t->case_def,
      NODE(TK_TYPEPARAM,
        ID(ast_name(ast_child(t->case_def)))
        NONE
        NONE));

    ast_setdata(param, t->root);
    ast_append(params, param);
    ast_append(args, ast_dup(case_exact_member(t)));
  }

  // case_find_exact left out each type parameter whose exact type leads back to
  // it, so this ends.
  size_t size = 0;
  bool changed = true;

  while(changed)
  {
    changed = false;

    for(ast_t* arg = ast_child(args); arg != NULL; arg = ast_sibling(arg))
    {
      if(!guard_names_typeparam(arg, params))
        continue;

      subtype_count_limited(NULL);

      if(subtype_work_spent())
        return false;

      ast_t* exact = reify(arg, params, args, opt, true);
      subtype_count_limited(exact);
      size += ast_nodecount(exact);
      ast_replace(&arg, exact);
      changed = true;

      if((size > GUARD_EXACT_LIMIT) || subtype_work_spent())
        return false;
    }
  }

  return true;
}

static void case_parts_substitute(guard_parts_t* parts, ast_t* params,
  ast_t* args, guard_parts_t* out, pass_opt_t* opt)
{
  guard_parts_init(out);
  out->cut_off = parts->cut_off;

  for(size_t i = 0; i < parts->subs.count; i++)
  {
    ast_t* sub = reify(parts->subs.items[i], params, args, opt, true);
    ast_t* sup = reify(parts->sups.items[i], params, args, opt, true);
    subtype_count_limited(sub);
    subtype_count_limited(sup);
    ast_vec_push(&out->subs, sub);
    ast_vec_push(&out->sups, sup);
  }
}

// Replace the constraints by copies that have the exact types. Returns whether
// one that is an intersection was replaced by the class, actor or primitive in
// it.
static bool case_constraints_substitute(case_typeparam_t* list, ast_t* params,
  ast_t* args, pass_opt_t* opt)
{
  bool dropped = false;

  for(case_typeparam_t* t = list; t != NULL; t = t->next)
  {
    if(t->same != t)
      continue;

    ast_t* constraint = ast_childidx(t->case_def, 1);
    ast_t* only = case_exact_member(t);
    dropped = dropped || ((only != NULL) && (only != constraint));
    ast_t* exact = reify((only != NULL) ? only : constraint, params, args, opt,
      true);
    subtype_count_limited(exact);
    ast_swap(constraint, exact);
    t->replaced = constraint;
  }

  return dropped;
}

// Put back the constraints that case_constraints_substitute replaced.
static void case_constraints_restore(case_typeparam_t* list)
{
  for(case_typeparam_t* t = list; t != NULL; t = t->next)
  {
    if(t->replaced == NULL)
      continue;

    ast_t* exact = ast_childidx(t->case_def, 1);
    ast_swap(exact, t->replaced);
    ast_free_unattached(exact);
    t->replaced = NULL;
  }
}

// Whether the clauses can't all hold. This checks each clause, and the clauses
// with the same left side together, so a no doesn't show that they can all
// hold.
static guard_rel_t case_never_holds(guard_parts_t* parts, pass_opt_t* opt)
{
  iftype_eval_t eval = guard_eval_parts(parts, opt);

  if(eval == IFTYPE_FALSE)
    return GUARD_REL_YES;

  guard_rel_t unsat = guard_parts_unsatisfiable(parts->subs.items,
    parts->sups.items, parts->subs.count, opt);

  return guard_rel_or(unsat, (eval == IFTYPE_INDETERMINATE) ?
    GUARD_REL_INDETERMINATE : GUARD_REL_NO);
}

// Whether the clauses rule out the current combination of capabilities. This
// also checks them with their own bounds on the type parameters. With
// A <: (C ref | None), E <: A and E <: C val can't both hold.
static guard_rel_t case_excluded(guard_parts_t* parts, pass_opt_t* opt)
{
  guard_rel_t res = case_never_holds(parts, opt);

  if((res == GUARD_REL_YES) || (parts->subs.count < 2))
    return res;

  subtype_temp_typeparam_enter();
  guard_bounds_t* bounds = guard_bounds_make(parts->subs.items,
    parts->sups.items, parts->subs.count, opt);
  guard_parts_t bounded;
  guard_parts_init(&bounded);

  for(size_t i = 0; i < parts->subs.count; i++)
  {
    ast_t* sub = ast_dup(parts->subs.items[i]);
    ast_t* sup = ast_dup(parts->sups.items[i]);
    guard_bounds_apply(bounds, sub);
    guard_bounds_apply(bounds, sup);
    ast_vec_push(&bounded.subs, sub);
    ast_vec_push(&bounded.sups, sup);
  }

  // Only a yes counts. With the bounds, a check can stop that gives a result
  // without them.
  if(case_never_holds(&bounded, opt) == GUARD_REL_YES)
    res = GUARD_REL_YES;

  guard_parts_free(&bounded);
  subtype_temp_typeparam_leave();
  guard_bounds_free(bounds);
  return res;
}

// Whether replacing the left side of a clause by its exact type lost a bound.
// With Z: C #read and the clause Z <: Y, Z is a subtype of Y. After Z is
// replaced, the clause is C val <: Y, which isn't a bound on a type parameter.
// A right side that is closed doesn't count, because the exact type can be
// compared with it directly.
static bool case_lost_bound(guard_parts_t* parts, guard_parts_t* exact,
  pass_opt_t* opt)
{
  for(size_t i = 0; i < parts->subs.count; i++)
  {
    if(clause_can_bound(parts->subs.items[i]) &&
      (ast_id(exact->subs.items[i]) != TK_TYPEPARAMREF) &&
      !is_type_closed(exact->sups.items[i], opt))
      return true;
  }

  return false;
}

// Whether the current combination of capabilities is excluded: no types with
// those capabilities satisfy the clauses `l`, or none satisfy the constraints.
static guard_rel_t case_combination_excluded(guard_parts_t* l,
  guard_parts_t* constraints, pass_opt_t* opt)
{
  guard_rel_t excluded = case_excluded(l, opt);

  if(excluded == GUARD_REL_YES)
    return excluded;

  return guard_rel_or(excluded, case_never_holds(constraints, opt));
}

// Whether the clauses `e` cover the clauses `l` for the current combination of
// capabilities. `params` and `args` are from case_exact_types. Sets `excluded`
// to a yes if it finds that no type arguments give the combination, or that
// none of them satisfy `l`. The result then means nothing.
//
// A clause of `e` holds if the comparison finds that it holds with the exact
// types, or with the constraints and the clauses as they are. The second
// comparison is needed if replacing the type parameters lost a bound or a
// member of a constraint, or if the first one is undecided, such as when
// comparing the exact types leads to larger types each time. One guard can need
// both. With Z: (C #read & W) and the capability val, C val <: Z holds because
// Z's type argument is C val, and Z <: W holds because W is in the constraint.
static guard_rel_t case_compare(case_typeparam_t* list, ast_t* defs,
  ast_t* params, ast_t* args, guard_parts_t* e, guard_parts_t* l,
  size_t* pairs, guard_rel_t* excluded, pass_opt_t* opt)
{
  guard_parts_t constraints;
  guard_parts_t exact_constraints;
  guard_parts_t exact_e;
  guard_parts_t exact_l;
  case_constraint_parts(defs, &constraints, opt);
  *pairs += constraints.subs.count * constraints.subs.count;
  case_parts_substitute(&constraints, params, args, &exact_constraints, opt);
  case_parts_substitute(e, params, args, &exact_e, opt);
  case_parts_substitute(l, params, args, &exact_l, opt);
  bool lost = case_constraints_substitute(list, params, args, opt) ||
    case_lost_bound(l, &exact_l, opt);
  case_refresh(defs, &exact_e, &exact_l);
  case_parts_update_caps(&exact_constraints);

  // A combination counts unless ponyc can show that it's excluded. It's unknown
  // whether it counts if a check stops.
  size_t unshown = subtype_unshown_count();
  *excluded = case_combination_excluded(&exact_l, &exact_constraints,
    opt);

  if(recheck_begin(*excluded, unshown))
    *excluded = recheck_end(case_combination_excluded(&exact_l,
      &exact_constraints, opt));

  size_t count = e->subs.count;
  size_t size = count * sizeof(guard_rel_t);
  guard_rel_t* holds = (guard_rel_t*)ponyint_pool_alloc_size(size);
  guard_rel_t res = GUARD_REL_NO;

  for(size_t i = 0; i < count; i++)
    holds[i] = GUARD_REL_NO;

  if(*excluded != GUARD_REL_YES)
  {
    if(subtype_work_spent())
      res = GUARD_REL_INDETERMINATE;
    else
      res = guard_parts_cover_clauses(&exact_e, &exact_l, holds, opt);
  }

  case_constraints_restore(list);

  if((*excluded != GUARD_REL_YES) && (res != GUARD_REL_YES) &&
    (lost || (res == GUARD_REL_INDETERMINATE)))
  {
    if(subtype_work_spent())
    {
      res = GUARD_REL_INDETERMINATE;
    }
    else
    {
      *pairs += count * l->subs.count;
      res = guard_rel_or(res, guard_parts_cover_clauses(e, l, holds, opt));
    }
  }

  ponyint_pool_free_size(size, holds);
  guard_parts_free(&constraints);
  guard_parts_free(&exact_constraints);
  guard_parts_free(&exact_e);
  guard_parts_free(&exact_l);
  return res;
}

// Whether the clauses `e` cover the clauses `l` for each combination of
// capabilities that the constraints in `defs` and `l` allow. It can be unknown
// whether they allow a combination, such as when the check needs a method that
// the compiler is still working on. A no for such a combination makes the
// result undecided, unless the result is also a no without that combination.
static guard_rel_t case_compare_each(case_typeparam_t* list, ast_t* defs,
  guard_parts_t* e, guard_parts_t* l, pass_opt_t* opt)
{
  guard_rel_t res = GUARD_REL_NO;
  bool any = false;
  bool unknown_no = false;
  size_t pairs = 0;

  do
  {
    subtype_count_limited(NULL);

    if(subtype_work_spent())
      return GUARD_REL_INDETERMINATE;

    pairs += e->subs.count * l->subs.count;

    if(pairs > GUARD_CASE_LIMIT)
      return GUARD_REL_INDETERMINATE;

    case_set_caps(list);
    case_refresh(defs, e, l);

    if(!case_caps_possible(list, opt))
      continue;

    ast_t* params = ast_from(defs, TK_TYPEPARAMS);
    ast_t* args = ast_from(defs, TK_TYPEARGS);
    bool fits = case_exact_types(list, params, args, opt);
    guard_rel_t excluded = GUARD_REL_NO;
    guard_rel_t rel = GUARD_REL_NO;

    if(fits)
      rel = case_compare(list, defs, params, args, e, l, &pairs, &excluded,
        opt);

    ast_free_unattached(params);
    ast_free_unattached(args);

    // The size is about the same for the other combinations.
    if(!fits)
      return GUARD_REL_INDETERMINATE;

    if(excluded == GUARD_REL_YES)
      continue;

    if((excluded == GUARD_REL_INDETERMINATE) && (rel == GUARD_REL_NO))
    {
      unknown_no = true;
      continue;
    }

    res = any ? guard_rel_and(res, rel) : rel;
    any = true;
  } while((!any || (res != GUARD_REL_NO)) && case_next(list));

  if(unknown_no && (res == GUARD_REL_YES))
    res = GUARD_REL_INDETERMINATE;

  return res;
}

// Whether the clauses `e` cover the clauses `l`, with one name for the type
// parameters that must have the same type argument, and for each combination of
// capabilities that the type arguments can have. With Z: C #read, where C is a
// class, A <: Z covers A <: C val and C val <: Z, because C val <: Z holds only
// when Z's type argument is a C val.
//
// The comparison doesn't find every pair of guards that hold for the same
// types. In a method with X: (Z & W), where Z and W are the class's type
// parameters, Z and W have the same type argument. That isn't used when the
// guards name none of the method's type parameters. X: (Box[Z] ref & Box[W]
// ref) also requires Z and W to have the same type argument. The comparison
// doesn't use that if the guards don't lead to X.
//
// If `only_join`, this leaves out the combinations of capabilities.
static guard_rel_t guard_parts_cover_by_case(guard_parts_t* e,
  guard_parts_t* l, bool only_join, case_scope_t* scope, pass_opt_t* opt)
{
  pony_assert(scope != NULL);
  case_typeparam_t* list = NULL;

  // case_next changes the start of the list most often. The type parameters
  // that the guards name go there, so a difference between the guards is found
  // early.
  case_typeparams_add_parts(&list, e);
  case_typeparams_add_parts(&list, l);

  if(list == NULL)
    return GUARD_REL_NO;

  case_typeparams_add_constraints(&list, list, scope);

  if(subtype_work_spent())
  {
    case_typeparams_free(list);
    return GUARD_REL_INDETERMINATE;
  }

  bool any_single = false;

  for(case_typeparam_t* t = list; t != NULL; t = t->next)
  {
    t->in_guards = true;

    if(t->single)
      any_single = true;
  }

  if(!any_single)
  {
    case_typeparams_free(list);
    return GUARD_REL_NO;
  }

  case_typeparams_add_related(&list, scope);

  if(subtype_work_spent())
  {
    case_typeparams_free(list);
    return GUARD_REL_INDETERMINATE;
  }

  case_typeparams_join_all(list, l, scope, opt);

  if(subtype_work_spent())
  {
    case_typeparams_free(list);
    return GUARD_REL_INDETERMINATE;
  }

  subtype_temp_typeparam_enter();
  ast_t* defs = ast_from(list->def, TK_TYPEPARAMS);
  bool any_joined = false;
  bool any_split = false;

  for(case_typeparam_t* t = list;
    (t != NULL) && !subtype_work_spent(); t = t->next)
  {
    if(t->same == t)
    {
      case_typeparam_define(list, t, defs, scope, opt);

      if(t->split && !only_join)
        any_split = true;
    }
    else
    {
      any_joined = true;
    }
  }

  if(subtype_work_spent())
  {
    subtype_temp_typeparam_leave();
    ast_free_unattached(defs);
    case_typeparams_free(list);
    return GUARD_REL_INDETERMINATE;
  }

  if(!any_joined && !any_split)
  {
    subtype_temp_typeparam_leave();
    ast_free_unattached(defs);
    case_typeparams_free(list);
    return GUARD_REL_NO;
  }

  for(ast_t* def = ast_child(defs); def != NULL; def = ast_sibling(def))
    case_typeparams_apply(list, ast_childidx(def, 1));

  for(ast_t* def = ast_child(defs); def != NULL; def = ast_sibling(def))
    case_constraint_finish(defs, def, opt);

  case_find_exact(list);

  guard_parts_t case_e;
  guard_parts_t case_l;
  case_parts_copy(list, e, &case_e);
  case_parts_copy(list, l, &case_l);

  // If a type parameter has no capability, `l` never holds, and nothing covers
  // it, as in guard_parts_cover_as_written. A yes from the first comparison is
  // a yes for each combination. It saves comparing them when the guards differ
  // only in the names of the type parameters.
  guard_rel_t res = GUARD_REL_NO;
  case_refresh(defs, &case_e, &case_l);
  bool possible = case_caps_possible(list, opt);

  if(possible && subtype_work_spent())
  {
    res = GUARD_REL_INDETERMINATE;
  }
  else
  {
    if(possible && any_joined)
      res = guard_parts_cover_as_written(&case_e, &case_l, opt);

    if(possible && !only_join && (res != GUARD_REL_YES) &&
      (any_split || (res == GUARD_REL_INDETERMINATE)))
    {
      if(subtype_work_spent())
        res = GUARD_REL_INDETERMINATE;
      else
        res = case_compare_each(list, defs, &case_e, &case_l, opt);
    }
  }

  guard_parts_free(&case_e);
  guard_parts_free(&case_l);
  subtype_temp_typeparam_leave();
  ast_free_unattached(defs);
  case_typeparams_free(list);
  return res;
}

// Whether `l <: r` holds for all type arguments, with one name for the type
// parameters that must have the same one. With `Y: Z`, where `Z: C #read` and C
// is a class, a Get[Z] is a Get[Y]. This doesn't try the combinations of
// capabilities. Trying them evaluates the constraints as clauses, which would
// come back here, and it can take long.
static guard_rel_t clause_holds_if_joined(ast_t* l, ast_t* r,
  pass_opt_t* opt)
{
  // It holds if it covers a clause that always holds.
  guard_parts_t clause;
  guard_parts_t always;
  guard_parts_init(&clause);
  guard_parts_init(&always);
  ast_vec_push(&clause.subs, ast_dup(l));
  ast_vec_push(&clause.sups, ast_dup(r));
  ast_vec_push(&always.subs, ast_dup(l));
  ast_vec_push(&always.sups, ast_dup(l));
  case_scope_t scope;
  case_scope_init(&scope);
  guard_rel_t res = guard_parts_cover_by_case(&clause, &always, true,
    &scope, opt);
  case_scope_free(&scope);
  guard_parts_free(&clause);
  guard_parts_free(&always);
  return res;
}

// Whether the clauses `e` cover the clauses `l`, as in
// guard_parts_cover_as_written or guard_parts_cover_by_case. The second one
// uses one name for the type parameters that must have the same type argument,
// and compares the clauses for each combination of capabilities that the type
// arguments can have.
static guard_rel_t guard_parts_cover(guard_parts_t* e, guard_parts_t* l,
  case_scope_t* scope, pass_opt_t* opt)
{
  guard_rel_t res = guard_parts_cover_as_written(e, l, opt);

  if(res == GUARD_REL_YES)
    return res;

  if(subtype_work_spent())
    return GUARD_REL_INDETERMINATE;

  return guard_rel_or(res, guard_parts_cover_by_case(e, l, false, scope,
    opt));
}

// Whether an alternative of `earlier` covers the clauses `l`. The type
// parameters of `earlier_tps` are rebound to those of `dst_tps`.
static guard_rel_t guard_covers_parts(ast_t* earlier, ast_t* earlier_owner,
  ast_t* earlier_tps, ast_t* dst_tps, guard_parts_t* l, case_scope_t* scope,
  pass_opt_t* opt)
{
  bool earlier_or = ast_id(earlier) == TK_IFTYPEGUARD_OR;
  guard_rel_t found = GUARD_REL_NO;

  for(ast_t* e_alt = earlier_or ? ast_child(earlier) : earlier;
    (e_alt != NULL) && (found != GUARD_REL_YES) && !subtype_work_spent();
    e_alt = earlier_or ? ast_sibling(e_alt) : NULL)
  {
    guard_parts_t e;
    guard_alt_parts(e_alt, earlier_owner, earlier_tps, dst_tps, &e, opt);
    found = guard_rel_or(found, guard_parts_cover(&e, l, scope, opt));
    guard_parts_free(&e);
  }

  if((found != GUARD_REL_YES) && subtype_work_spent())
    found = GUARD_REL_INDETERMINATE;

  return found;
}

// Whether the earlier guard covers one alternative of the later guard.
static guard_rel_t guard_covers_alt(ast_t* earlier, ast_t* earlier_owner,
  ast_t* earlier_tps, ast_t* l_alt, ast_t* later_owner, ast_t* later_tps,
  case_scope_t* scope, pass_opt_t* opt)
{
  if((earlier_tps != NULL) && (later_tps != NULL) &&
    (ast_childcount(earlier_tps) != ast_childcount(later_tps)))
    return GUARD_REL_NO;

  // Write both guards with type parameters that no guard narrows. With a
  // narrowing by the earlier guard, the earlier guard would always hold.
  // The bounds of a guard can also name the root of a type parameter, so these
  // don't have the roots of the earlier method. A root that the program keeps
  // lets a comparison of two generic methods keep the bounds too
  // (lasting_typeparam in reify.c). Don't give each guard its own list. When
  // the method isn't in a type, the overlap check gives type parameters of two
  // lists the same keys (see the Keys comment in overlap.c), and can then stop
  // without an answer.
  subtype_temp_typeparam_enter();
  ast_t* tps = guard_dup_rebound_typeparams(earlier_tps);

  if(tps != NULL)
  {
    ast_t* roots = guard_typeparam_copies(tps);
    ast_t* root = (roots != NULL) ? ast_child(roots) : NULL;

    for(ast_t* tp = ast_child(tps); tp != NULL; tp = ast_sibling(tp))
    {
      ast_setdata(tp, (root != NULL) ? (ast_t*)ast_data(root) : tp);
      root = (root != NULL) ? ast_sibling(root) : NULL;
    }
  }

  guard_refresh_method_typeparam_caps(tps, tps);

  guard_parts_t l;
  guard_alt_parts(l_alt, later_owner, later_tps, tps, &l, opt);
  scope->method_tps = tps;
  guard_rel_t rel = guard_covers_parts(earlier, earlier_owner, earlier_tps, tps,
    &l, scope, opt);
  scope->method_tps = NULL;
  guard_parts_free(&l);
  ast_free_unattached(tps);
  subtype_temp_typeparam_leave();
  return rel;
}

// Guard coverage: whether every type that satisfies `later` also satisfies
// `earlier`. Each alternative of `later` has to be covered by an alternative of
// `earlier`.
static guard_rel_t guard_covers(ast_t* earlier, ast_t* earlier_owner,
  ast_t* earlier_tps, ast_t* later, ast_t* later_owner, ast_t* later_tps,
  pass_opt_t* opt)
{
  bool later_or = ast_id(later) == TK_IFTYPEGUARD_OR;
  guard_rel_t res = GUARD_REL_YES;
  ast_t* l_alt = later_or ? ast_child(later) : later;
  case_scope_t scope;
  case_scope_init(&scope);

  for(; (l_alt != NULL) && (res != GUARD_REL_NO) && !subtype_work_spent();
    l_alt = later_or ? ast_sibling(l_alt) : NULL)
    res = guard_rel_and(res, guard_covers_alt(earlier, earlier_owner,
      earlier_tps, l_alt, later_owner, later_tps, &scope, opt));

  case_scope_free(&scope);

  if((l_alt != NULL) && (res != GUARD_REL_NO) && subtype_work_spent())
    res = GUARD_REL_INDETERMINATE;

  return res;
}

size_t guard_alt_count(ast_t* guard)
{
  if((guard == NULL) || (ast_id(guard) != TK_IFTYPEGUARD_OR))
    return 1;

  return ast_childcount(guard);
}

ast_t* guard_alt(ast_t* guard, size_t index)
{
  if((guard == NULL) || (ast_id(guard) == TK_NONE))
    return NULL;

  if(ast_id(guard) != TK_IFTYPEGUARD_OR)
    return guard;

  return ast_childidx(guard, index);
}

struct guard_conj_t
{
  guard_parts_t parts;
};

static void guard_conj_add(guard_conj_t* conj, ast_t* alt, ast_t* tps,
  ast_t* dst_tps, pass_opt_t* opt)
{
  if(alt == NULL)
    return;

  if(ast_id(alt) == TK_IFTYPEGUARD)
  {
    guard_clause_parts_rebound(alt, NULL, tps, dst_tps, &conj->parts, opt);
    return;
  }

  pony_assert(ast_id(alt) == TK_IFTYPEGUARD_AND);

  for(ast_t* c = ast_child(alt); c != NULL; c = ast_sibling(c))
    guard_clause_parts_rebound(c, NULL, tps, dst_tps, &conj->parts, opt);
}

guard_conj_t* guard_conj_make(ast_t* h_alt, ast_t* h_tps, ast_t* g_alt,
  ast_t* g_tps, ast_t* dst_tps, pass_opt_t* opt)
{
  guard_conj_t* conj = POOL_ALLOC(guard_conj_t);
  guard_parts_init(&conj->parts);
  guard_conj_add(conj, h_alt, h_tps, dst_tps, opt);
  guard_conj_add(conj, g_alt, g_tps, dst_tps, opt);
  return conj;
}

// The most types that the searches of guard_conj_find_typeargs try, and
// conditions that they check, before the next guard_typeargs_limit_reset. To
// check a condition can take a comparison of methods that searches again.
#define TYPEARGS_CHECK_LIMIT 2048

// The most nodes of a type argument. One can have another several times, and
// that one can have a third one several times.
#define TYPEARG_NODE_LIMIT 4096

// How far to look for type arguments inside the right side of a clause. Each
// type and each alias on the way is one level.
#define TYPEARG_NESTED_DEPTH 6

static __pony_thread_local guard_typeargs_limit_t typeargs_limit = {0, 0};

// The search for type arguments of guard_conj_find_typeargs. It chooses them
// one after the other. A condition is a constraint, a clause or an earlier
// conjunction. The search checks it as soon as all the type arguments that it
// names are chosen.
typedef struct typeargs_search_t
{
  guard_parts_t* parts;
  guard_conj_t** earlier;
  size_t earlier_count;
  guard_typeargs_fn accept;
  void* context;

  // Copies of the type parameters, and for each the types to try.
  ast_t* tps;
  size_t tp_count;
  ast_vec_t* tries;

  // The type argument for each type parameter, or NULL if there's none yet.
  ast_t** chosen;

  // For each condition, 1 more than the index of the search step at which it
  // held, or 0 if it isn't known to hold.
  size_t* held_at;
  size_t condition_count;

  // Whether type arguments met all the conditions, but `accept` said no.
  bool not_accepted;
  pass_opt_t* opt;
} typeargs_search_t;

// Whether `type` names the type parameter `root`.
static bool names_root(ast_t* type, ast_t* root)
{
  if((ast_id(type) == TK_TYPEPARAMREF) &&
    (typeparam_root((ast_t*)ast_data(type)) == root))
    return true;

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if(names_root(child, root))
      return true;
  }

  return false;
}

// Whether a clause names the type parameter `root`.
static bool parts_name_root(guard_parts_t* parts, ast_t* root)
{
  for(size_t i = 0; i < parts->subs.count; i++)
  {
    if(names_root(parts->subs.items[i], root) ||
      names_root(parts->sups.items[i], root))
      return true;
  }

  return false;
}

// Whether `type` names no type parameter but `root`.
static bool names_only_root(ast_t* type, ast_t* root)
{
  if((ast_id(type) == TK_TYPEPARAMREF) &&
    (typeparam_root((ast_t*)ast_data(type)) != root))
    return false;

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if(!names_only_root(child, root))
      return false;
  }

  return true;
}

// The type `name` of the builtin package, or NULL if there's none that `scope`
// can use without type arguments. `scope` can be NULL.
static ast_t* typearg_builtin(const char* name, ast_t* scope, pass_opt_t* opt)
{
  if(scope == NULL)
    return NULL;

  ast_t* def = ast_get(scope, stringtab(opt->strtab, name));

  if((def == NULL) || ((ast_id(def) != TK_INTERFACE) &&
    (ast_id(def) != TK_CLASS) && (ast_id(def) != TK_PRIMITIVE) &&
    (ast_id(def) != TK_STRUCT)) ||
    (ast_id(ast_childidx(def, 1)) != TK_NONE))
    return NULL;

  return type_builtin(opt, scope, name);
}

static const cap_member_t typearg_cap_candidates[CAP_MEMBERS_MAX] = {
  {TK_VAL, TK_NONE},
  {TK_REF, TK_NONE},
  {TK_ISO, TK_NONE},
  {TK_TAG, TK_NONE},
  {TK_BOX, TK_NONE},
  {TK_TRN, TK_NONE},
  {TK_ISO, TK_EPHEMERAL},
  {TK_TRN, TK_EPHEMERAL}
};

// Give each member of `*typep` that has a capability set the capability `cap`
// and ephemerality `eph`, replacing any bare capability set with `Any`. Sets
// `any_set` if there is a capability set. Returns false if a set doesn't
// include `(cap, eph)` or `Any` can't be looked up.
static bool typearg_set_cap(ast_t** typep, token_id cap, token_id eph,
  bool* any_set, ast_t* scope, pass_opt_t* opt)
{
  ast_t* type = *typep;

  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(ast_id(child) == TK_TYPEALIASREF)
        {
          ast_t* unfolded = typealias_unfold(child);

          if(unfolded == NULL)
            return false;

          ast_replace(&child, unfolded);
        }

        if(!typearg_set_cap(&child, cap, eph, any_set, scope, opt))
          return false;
      }

      return true;

    case TK_NOMINAL:
    {
      bool bare_set = is_bare_cap_set(type);
      token_id cur_cap = type_cap(type);
      token_id rep_cap = cur_cap;
      token_id rep_eph = type_eph(type);

      if(is_cap_set(cur_cap))
      {
        *any_set = true;

        if((capset_of(cur_cap, rep_eph) & capset_of(cap, eph)) == 0)
          return false;

        rep_cap = cap;
        rep_eph = eph;
      } else if(!bare_set) {
        return true;
      }

      if(bare_set)
      {
        // _CapabilitySet is not a valid type argument; substitute Any.
        ast_t* any = typearg_builtin("Any", scope, opt);

        if(any == NULL)
          return false;

        ast_replace(typep, any);
        type = *typep;
      }

      type_replace_cap(type, rep_cap);
      type_set_eph(type, rep_eph);
      return true;
    }

    default:
      return true;
  }
}

// Add `type` to the types to try. A type argument has no capability set, so if
// `type` has any, add it once with each capability and ephemerality that all
// its sets include.
static void typearg_add(ast_t* type, ast_vec_t* tries, ast_t* scope,
  pass_opt_t* opt)
{
  bool any_set = true;

  for(size_t i = 0; any_set && (i < CAP_MEMBERS_MAX); i++)
  {
    ast_t* one = ast_dup(type);
    any_set = false;

    bool add = typearg_set_cap(&one, typearg_cap_candidates[i].cap,
      typearg_cap_candidates[i].eph, &any_set, scope, opt);

    for(size_t t = 0; add && (t < tries->count); t++)
      add = !type_assume_same(tries->items[t], one, true);

    if(add)
      ast_vec_push(tries, one);
    else
      ast_free_unattached(one);
  }
}

// Add a non-Any type argument for a constraint that allows non-Any types. Most
// type parameters can't be a struct, so wrap it in a tuple.
static void typearg_add_non_any_witness(ast_t* constraint, ast_vec_t* tries,
  ast_t* scope, pass_opt_t* opt)
{
  ast_t* ro0 = typearg_builtin("RuntimeOptions", scope, opt);
  ast_t* ro1 = typearg_builtin("RuntimeOptions", scope, opt);

  if((ro0 == NULL) || (ro1 == NULL))
  {
    ast_free_unattached(ro0);
    ast_free_unattached(ro1);
    return;
  }

  token_id cap = is_bare_cap_set(constraint) ? type_cap(constraint) :
    TK_CAP_ANY_STAR;
  token_id eph = is_bare_cap_set(constraint) ? type_eph(constraint) : TK_NONE;

  type_replace_cap(ro0, cap);
  type_set_eph(ro0, eph);
  type_replace_cap(ro1, cap);
  type_set_eph(ro1, eph);

  ast_t* tup = ast_from(ro0, TK_TUPLETYPE);
  ast_append(tup, ro0);
  ast_append(tup, ro1);
  typearg_add(tup, tries, scope, opt);
  ast_free_unattached(tup);
}

// A tuple holding every member of `set` satisfies a top-type capability set
// while failing every union of strict subsets of `set`.
static void typearg_add_universal_tuple(capset_t set, ast_vec_t* tries,
  ast_t* scope, pass_opt_t* opt)
{
  cap_member_t members[CAP_MEMBERS_MAX];
  int count = capset_members(set, members);

  if(count < 2)
    return;

  ast_t* tup = ast_blank(TK_TUPLETYPE);

  for(int i = 0; i < count; i++)
  {
    ast_t* any = typearg_builtin("Any", scope, opt);

    if(any == NULL)
    {
      ast_free_unattached(tup);
      return;
    }

    type_replace_cap(any, members[i].cap);
    type_set_eph(any, members[i].eph);
    ast_append(tup, any);
  }

  typearg_add(tup, tries, scope, opt);
  ast_free_unattached(tup);
}

static void typearg_add_mixed_tuple(capset_t set, ast_vec_t* tries,
  ast_t* scope, pass_opt_t* opt)
{
  typearg_add_universal_tuple(set, tries, scope, opt);

  // A non-ephemeral outer constraint rejects iso^/trn^ elements, so also try
  // the plain subset.
  if((set & (CAPSET_ISO_EPH | CAPSET_TRN_EPH)) != 0)
    typearg_add_universal_tuple((capset_t)(set & CAPSET_ANY), tries, scope,
      opt);
}

static void typearg_add_cap_set_tuples(ast_t* type, int depth,
  ast_vec_t* tries, ast_t* scope, pass_opt_t* opt)
{
  if(depth == 0)
    return;

  ast_t* unfolded = viewpoint_or_alias_open(type, NULL);

  if(unfolded != NULL)
  {
    typearg_add_cap_set_tuples(unfolded, depth - 1, tries, scope, opt);
    ast_free_unattached(unfolded);
    return;
  }

  if(ast_id(type) == TK_NOMINAL)
  {
    token_id cap = type_cap(type);

    if(is_cap_set(cap) && is_top_type(type, true, opt))
      typearg_add_mixed_tuple(capset_of(cap, type_eph(type)), tries, scope,
        opt);

    return;
  }

  if((ast_id(type) != TK_UNIONTYPE) && (ast_id(type) != TK_ISECTTYPE))
    return;

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
    typearg_add_cap_set_tuples(child, depth - 1, tries, scope, opt);
}

static capset_t top_type_capset(ast_t* type, int depth, pass_opt_t* opt)
{
  if(depth == 0)
    return CAPSET_NONE;

  ast_t* unfolded = viewpoint_or_alias_open(type, NULL);

  if(unfolded != NULL)
  {
    capset_t set = top_type_capset(unfolded, depth - 1, opt);
    ast_free_unattached(unfolded);
    return set;
  }

  if(ast_id(type) == TK_NOMINAL)
  {
    token_id cap = type_cap(type);

    if(is_cap_set(cap) && is_top_type(type, true, opt))
      return capset_of(cap, type_eph(type));

    return CAPSET_NONE;
  }

  if(ast_id(type) != TK_ISECTTYPE)
    return CAPSET_NONE;

  capset_t set = CAPSET_ANY_STAR;
  bool found = false;

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    capset_t c = top_type_capset(child, depth - 1, opt);

    if(c != CAPSET_NONE)
    {
      set = (capset_t)(set & c);
      found = true;
    }
  }

  return found ? set : CAPSET_NONE;
}

// Add `type` and the members that it has as a union or an intersection, but no
// type that names the type parameter `root`, which they are for.
static void typearg_add_members(ast_t* type, ast_t* root, ast_vec_t* tries,
  ast_t* scope, pass_opt_t* opt)
{
  ast_t* unfolded = viewpoint_or_alias_open(type, NULL);

  if(unfolded != NULL)
  {
    typearg_add_members(unfolded, root, tries, scope, opt);
    ast_free_unattached(unfolded);
    return;
  }

  if(!names_root(type, root))
    typearg_add(type, tries, scope, opt);

  if((ast_id(type) != TK_UNIONTYPE) && (ast_id(type) != TK_ISECTTYPE))
    return;

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
    typearg_add_members(child, root, tries, scope, opt);
}

// The definition of a type that `type` names, or NULL if it names none.
static ast_t* named_definition(ast_t* type)
{
  if(ast_id(type) == TK_NOMINAL)
    return (ast_t*)ast_data(type);

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    ast_t* def = named_definition(child);

    if(def != NULL)
      return def;
  }

  return NULL;
}

// A place in the program to look up the types of the builtin package from. The
// type parameter `tp` and its root can be copies that are outside of the
// program. Then this is where a type is defined that its constraint or a clause
// names. NULL if there's none.
static ast_t* typearg_scope(guard_parts_t* parts, ast_t* tp)
{
  ast_t* file = ast_nearest(typeparam_root(tp), TK_FILE);

  if(file != NULL)
    return file;

  ast_t* def = named_definition(ast_childidx(tp, 1));

  for(size_t i = 0; (def == NULL) && (i < parts->subs.count); i++)
  {
    def = named_definition(parts->sups.items[i]);

    if(def == NULL)
      def = named_definition(parts->subs.items[i]);
  }

  return (def != NULL) ? ast_nearest(def, TK_FILE) : NULL;
}

// Add the type arguments in `type`, and those in them, to the types to try for
// the type parameter `root`. Goes `depth` levels down, because a recursive
// alias has no end.
static void typearg_add_nested(ast_t* type, ast_t* root, int depth,
  ast_vec_t* tries, ast_t* scope, pass_opt_t* opt)
{
  if(depth == 0)
    return;

  ast_t* unfolded = viewpoint_or_alias_open(type, NULL);

  if(unfolded != NULL)
  {
    typearg_add_nested(unfolded, root, depth - 1, tries, scope, opt);
    ast_free_unattached(unfolded);
    return;
  }

  bool nominal = ast_id(type) == TK_NOMINAL;
  ast_t* parts = nominal ? ast_childidx(type, 2) : type;

  if(!nominal && (ast_id(type) != TK_UNIONTYPE) &&
    (ast_id(type) != TK_ISECTTYPE) && (ast_id(type) != TK_TUPLETYPE))
    return;

  for(ast_t* part = ast_child(parts); part != NULL; part = ast_sibling(part))
  {
    if(nominal)
      typearg_add_members(part, root, tries, scope, opt);

    typearg_add_nested(part, root, depth - 1, tries, scope, opt);
  }
}

// Whether `type` is a trait or an interface, or an intersection of those.
static bool only_traits(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);
      bool ok = (unfolded != NULL) && only_traits(unfolded);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_NOMINAL:
    {
      ast_t* def = (ast_t*)ast_data(type);
      return (ast_id(def) == TK_TRAIT) || (ast_id(def) == TK_INTERFACE);
    }

    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(!only_traits(child))
          return false;
      }

      return true;

    default:
      return false;
  }
}

// Find the types to try for `tp`: the ones that the clauses say it fits, and
// its constraint. With `more`, also types that only make a difference to
// `accept`.
static void typeargs_search_add_tries(typeargs_search_t* search, ast_t* tp,
  bool more, ast_vec_t* tries)
{
  // Between them, these fit most constraints that name their type parameter,
  // such as Integer[A], FloatingPoint[A], Comparable[A] and Stringable.
  static const char* const builtins[] = {"U8", "String", "F64", "None"};

  // Two interfaces, in case the constraint is a subtype of one of them.
  static const char* const interfaces[] = {"Stringable", "InputNotify"};
  pass_opt_t* opt = search->opt;
  ast_t* root = typeparam_root(tp);
  ast_t* constraint = ast_childidx(tp, 1);
  bool in_clause = parts_name_root(search->parts, root);
  bool has_bound = false;
  bool self_naming = names_root(constraint, root);
  ast_t* scope = typearg_scope(search->parts, tp);
  ast_t* all = ast_from(tp, TK_ISECTTYPE);

  for(size_t i = 0; i < search->parts->subs.count; i++)
  {
    ast_t* sub = search->parts->subs.items[i];
    ast_t* sup = search->parts->sups.items[i];

    if((ast_id(sub) == TK_TYPEPARAMREF) &&
      (typeparam_root((ast_t*)ast_data(sub)) == root))
    {
      has_bound = true;
      typearg_add_members(sup, root, tries, scope, opt);

      if(!names_root(sup, root))
        ast_append(all, ast_dup(sup));
    }
  }

  typearg_add_members(constraint, root, tries, scope, opt);

  // With `[T, S: Seq[T]]` and `S <: Array[U8]`, T is the U8.
  if(!has_bound)
  {
    for(size_t i = 0; i < search->parts->sups.count; i++)
      typearg_add_nested(search->parts->sups.items[i], root,
        TYPEARG_NESTED_DEPTH, tries, scope, opt);
  }

  if(!self_naming && (ast_child(all) != NULL))
    ast_append(all, ast_dup(constraint));

  // Two interfaces can both fit, and then their intersection is a type
  // argument.
  if(ast_childcount(all) > 1)
    typearg_add(all, tries, scope, opt);

  ast_free_unattached(all);

  if(ast_id(constraint) == TK_TYPEPARAMREF)
  {
    // A type parameter without a constraint has itself as its constraint. Every
    // type fits.
    if(self_naming)
    {
      ast_t* any = typearg_builtin("Any", scope, opt);

      if(any != NULL)
      {
        type_replace_cap(any, TK_CAP_ANY);
        typearg_add(any, tries, scope, opt);
        ast_free_unattached(any);
      }
    }
  } else if(more && (ast_id(constraint) == TK_NOMINAL) && !self_naming) {
    // A smaller type than the constraint. It shows that a result or a parameter
    // of the constraint's type doesn't fit one of the type parameter's type.
    for(size_t i = 0; i < (sizeof(interfaces) / sizeof(interfaces[0])); i++)
    {
      ast_t* member = typearg_builtin(interfaces[i], scope, opt);

      if(member == NULL)
        continue;

      ast_t* smaller = ast_from(tp, TK_ISECTTYPE);
      type_replace_cap(member, type_cap(constraint));
      type_set_eph(member, type_eph(constraint));
      ast_append(smaller, ast_dup(constraint));
      ast_append(smaller, member);
      typearg_add(smaller, tries, scope, opt);
      ast_free_unattached(smaller);
    }
  }

  // A type fits a constraint such as Comparable[A] only if its own methods take
  // or return that type. Also include builtins when `more` is false for
  // empty-conjunction default-method searches with earlier guards, so an
  // Any-constrained type parameter can fail an earlier guard when the second
  // pass does not run.
  if(more ||
    ((search->parts->subs.count == 0) && (search->earlier_count > 0)) ||
    (self_naming && (ast_id(constraint) != TK_TYPEPARAMREF)))
  {
    token_id cap = (ast_id(constraint) == TK_NOMINAL) ?
      type_cap(constraint) : TK_NONE;
    token_id eph = (ast_id(constraint) == TK_NOMINAL) ?
      type_eph(constraint) : TK_NONE;

    for(size_t i = 0; i < (sizeof(builtins) / sizeof(builtins[0])); i++)
    {
      ast_t* builtin = typearg_builtin(builtins[i], scope, opt);

      if(builtin == NULL)
        continue;

      // Only a class can have another capability than val.
      if((cap != TK_NONE) && (ast_id((ast_t*)ast_data(builtin)) == TK_CLASS))
      {
        type_replace_cap(builtin, cap);
        type_set_eph(builtin, eph);
      }

      typearg_add(builtin, tries, scope, opt);
      ast_free_unattached(builtin);
    }
  }

  if(more || (search->earlier_count > 0))
  {
    bool unconstrained = (ast_id(constraint) == TK_TYPEPARAMREF) && self_naming;

    if(typeparam_bound_allows_any_type(constraint))
      typearg_add_non_any_witness(constraint, tries, scope, opt);

    capset_t common = CAPSET_ANY_STAR;
    bool has_common = false;

    if(unconstrained)
    {
      typearg_add_mixed_tuple(CAPSET_ANY, tries, scope, opt);
      common = CAPSET_ANY;
      has_common = true;
    } else {
      typearg_add_cap_set_tuples(constraint, TYPEARG_NESTED_DEPTH, tries,
        scope, opt);
      capset_t c = top_type_capset(constraint, TYPEARG_NESTED_DEPTH, opt);

      if(c != CAPSET_NONE)
      {
        common = (capset_t)(common & c);
        has_common = true;
      }
    }

    for(size_t i = 0; i < search->parts->subs.count; i++)
    {
      ast_t* sub = search->parts->subs.items[i];

      if((ast_id(sub) == TK_TYPEPARAMREF) &&
        (typeparam_root((ast_t*)ast_data(sub)) == root))
      {
        ast_t* sup = search->parts->sups.items[i];
        typearg_add_cap_set_tuples(sup, TYPEARG_NESTED_DEPTH, tries, scope,
          opt);

        if(type_eph(sub) == TK_NONE)
        {
          capset_t c = top_type_capset(sup, TYPEARG_NESTED_DEPTH, opt);

          if(c != CAPSET_NONE)
          {
            common = (capset_t)(common & c);
            has_common = true;
          }
        }
      }
    }

    if(has_common)
      typearg_add_mixed_tuple(common, tries, scope, opt);
  }

  // If the clauses say nothing about it, any type that fits will do. A program
  // can always have a class that fits one trait or interface. An intersection
  // of them fits itself, unless the type argument has to be a class. No class
  // fits some of them.
  if(!in_clause && names_only_root(constraint, root) &&
    only_traits(constraint) && !is_bare(constraint, opt) &&
    isect_types_valid(constraint, opt) &&
    ((ast_id(constraint) == TK_NOMINAL) || !is_constructable(tp)) &&
    !guard_type_has_unsatisfiable_isect(constraint, NULL, opt))
    ast_vec_push(tries, typeparam_plain_ref(tp, opt));
}

// The type arguments chosen so far, or a reference to the type parameter for
// one that isn't chosen. A type argument can name another type parameter, whose
// type argument takes its place. One that leads back to itself, or that gets
// too large, keeps its type parameters.
static ast_t* typeargs_search_filled(typeargs_search_t* search)
{
  pass_opt_t* opt = search->opt;
  size_t size = (search->tp_count + 1) * sizeof(bool);
  bool* closed = (bool*)ponyint_pool_alloc_size(size);
  memset(closed, 0, size);
  ast_t* args = ast_from(search->tps, TK_TYPEARGS);
  size_t index = 0;

  for(ast_t* tp = ast_child(search->tps); tp != NULL; tp = ast_sibling(tp))
  {
    ast_t* chosen = search->chosen[index++];
    ast_append(args, (chosen != NULL) ? ast_dup(chosen) :
      typeparam_plain_ref(tp, opt));
  }

  // Each round closes a type argument that names only closed ones.
  for(bool changed = true; changed;)
  {
    changed = false;
    index = 0;

    for(ast_t* arg = ast_child(args); arg != NULL; arg = ast_sibling(arg))
    {
      size_t i = index++;

      if(closed[i])
        continue;

      bool ready = true;
      size_t other = 0;

      for(ast_t* tp = ast_child(search->tps); ready && (tp != NULL);
        tp = ast_sibling(tp))
      {
        ready = closed[other] || !names_root(arg, typeparam_root(tp));
        other++;
      }

      if(!ready)
        continue;

      ast_t* filled = reify(arg, search->tps, args, opt, true);

      if(ast_nodecount(filled) > TYPEARG_NODE_LIMIT)
      {
        ast_free_unattached(filled);
        continue;
      }

      ast_replace(&arg, filled);
      closed[i] = true;
      changed = true;
    }
  }

  ponyint_pool_free_size(size, closed);
  return args;
}

// GUARD_REL_YES if `args` satisfy a clause, GUARD_REL_NO if they fail it for
// sure, and otherwise GUARD_REL_INDETERMINATE. Sets `open` if the clause still
// names a type parameter.
static guard_rel_t typeargs_satisfy_clause(typeargs_search_t* search,
  guard_parts_t* parts, size_t index, ast_t* args, bool* open)
{
  pass_opt_t* opt = search->opt;
  ast_t* sub = reify(parts->subs.items[index], search->tps, args, opt, true);
  ast_t* sup = reify(parts->sups.items[index], search->tps, args, opt, true);
  guard_rel_t res = GUARD_REL_INDETERMINATE;

  if(type_has_typeparamref(sub) || type_has_typeparamref(sup))
  {
    *open = true;
  } else {
    bool stopped = false;
    typeargs_limit.checks++;

    if(is_subtype_constraint_noting_guard(sub, sup, &stopped, opt))
      res = GUARD_REL_YES;
    else if(!stopped)
      res = GUARD_REL_NO;
  }

  ast_free_unattached(sub);
  ast_free_unattached(sup);
  return res;
}

static bool typearg_has_cap_set(ast_t* type)
{
  if(type == NULL)
    return false;

  if(is_cap_set(ast_id(type)))
    return true;

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    if(typearg_has_cap_set(child))
      return true;
  }

  return false;
}

// Whether the condition at `index` holds for `args`. Sets `open` if that isn't
// known yet, because it still names a type parameter.
static bool typeargs_condition_holds(typeargs_search_t* search, size_t index,
  ast_t* args, bool* open)
{
  pass_opt_t* opt = search->opt;

  if(index < search->tp_count)
  {
    ast_t* tp = ast_childidx(search->tps, index);
    ast_t* arg = ast_childidx(args, index);
    ast_t* chosen = search->chosen[index];

    // The type parameter itself, which was chosen as its own type argument. See
    // typeargs_search_add_tries.
    if((chosen != NULL) && (ast_id(chosen) == TK_TYPEPARAMREF) &&
      (typeparam_root((ast_t*)ast_data(chosen)) == typeparam_root(tp)))
      return true;

    ast_t* bound = reify(ast_childidx(tp, 1), search->tps, args, opt, true);
    bool holds = false;

    if(type_has_typeparamref(arg) || type_has_typeparamref(bound))
    {
      *open = true;
    } else {
      typeargs_limit.checks++;
      holds = !typearg_has_cap_set(arg) &&
        (typearg_fault(tp, arg, search->tps, args, NULL, opt) == TYPEARG_OK) &&
        isect_types_valid(arg, opt) &&
        !guard_type_has_unsatisfiable_isect(arg, bound, opt);
    }

    ast_free_unattached(bound);
    return holds;
  }

  index -= search->tp_count;

  if(index < search->parts->subs.count)
    return typeargs_satisfy_clause(search, search->parts, index, args, open) ==
      GUARD_REL_YES;

  // An earlier conjunction has to fail for sure.
  guard_parts_t* earlier =
    &search->earlier[index - search->parts->subs.count]->parts;
  bool any_open = false;

  for(size_t i = 0; i < earlier->subs.count; i++)
  {
    if(typeargs_satisfy_clause(search, earlier, i, args, &any_open) ==
      GUARD_REL_NO)
      return true;
  }

  *open = any_open;
  return false;
}

// Choose the type arguments from the one at `index` on. The ones before it are
// chosen.
static bool typeargs_search_from(typeargs_search_t* search, size_t index)
{
  bool last = index == search->tp_count;
  size_t count = last ? 1 : search->tries[index].count;
  bool found = false;

  for(size_t t = 0; !found && (t < count); t++)
  {
    if(typeargs_limit.checks >= TYPEARGS_CHECK_LIMIT)
    {
      // The searches before this one count too, so it can get further in
      // another check.
      subtype_note_context_stop();
      break;
    }

    typeargs_limit.checks++;

    if(!last)
      search->chosen[index] = search->tries[index].items[t];

    ast_t* args = typeargs_search_filled(search);
    bool fits = true;

    for(size_t c = 0; fits && (c < search->condition_count); c++)
    {
      // Skip a condition that already holds, and a constraint whose type
      // argument isn't chosen yet.
      if((search->held_at[c] != 0) || (!last && (c > index) &&
        (c < search->tp_count)))
        continue;

      bool open = false;

      if(typeargs_condition_holds(search, c, args, &open))
        search->held_at[c] = index + 1;
      else
        fits = open && !last;
    }

    if(fits && last)
    {
      typeargs_limit.checks++;
      found = (search->accept == NULL) ||
        search->accept(search->context, search->tps, args, search->opt);
      search->not_accepted = search->not_accepted || !found;
    } else if(fits) {
      found = typeargs_search_from(search, index + 1);
    }

    for(size_t c = 0; c < search->condition_count; c++)
    {
      if(search->held_at[c] == (index + 1))
        search->held_at[c] = 0;
    }

    ast_free_unattached(args);
  }

  if(!last)
    search->chosen[index] = NULL;

  return found;
}

// Put the type parameters that the clauses name first, and then the ones whose
// constraints name one of those. If none of the types to try for them fits, the
// others make no difference.
static void typeparams_named_first(guard_parts_t* parts, ast_vec_t* params)
{
  size_t named = 0;
  size_t in_clause = 0;

  for(int round = 0; round < 2; round++)
  {
    for(size_t i = named; i < params->count; i++)
    {
      ast_t* def = params->items[i];
      bool first = false;

      if(round == 0)
      {
        first = parts_name_root(parts, typeparam_root(def));
      } else {
        for(size_t n = 0; !first && (n < in_clause); n++)
          first = names_root(ast_childidx(def, 1),
            typeparam_root(params->items[n]));
      }

      if(!first)
        continue;

      for(size_t j = i; j > named; j--)
        params->items[j] = params->items[j - 1];

      params->items[named++] = def;
    }

    if(round == 0)
      in_clause = named;
  }
}

void guard_typeargs_limit_reset(void)
{
  // The checks that a search makes count for that search.
  if(typeargs_limit.searches == 0)
    typeargs_limit.checks = 0;
}

guard_typeargs_limit_t guard_typeargs_limit_swap(guard_typeargs_limit_t limit)
{
  guard_typeargs_limit_t old = typeargs_limit;
  typeargs_limit = limit;
  return old;
}

// Whether a clause has a `this` viewpoint. Then the types that satisfy it
// depend on the capability of the receiver.
static bool parts_name_this(guard_parts_t* parts)
{
  for(size_t i = 0; i < parts->subs.count; i++)
  {
    if(type_contains_thistype(parts->subs.items[i]) ||
      type_contains_thistype(parts->sups.items[i]))
      return true;
  }

  return false;
}

bool guard_conj_find_typeargs(guard_conj_t* conj, guard_conj_t** earlier,
  size_t earlier_count, ast_t* method_tps, guard_typeargs_fn accept,
  void* context, pass_opt_t* opt)
{
  if(conj->parts.cut_off || parts_name_this(&conj->parts))
    return false;

  if(typeargs_limit.checks >= TYPEARGS_CHECK_LIMIT)
  {
    subtype_note_context_stop();
    return false;
  }

  for(size_t i = 0; i < earlier_count; i++)
  {
    if(parts_name_this(&earlier[i]->parts))
      return false;
  }

  ast_vec_t params;
  ast_vec_init(&params);
  collect_method_typeparams(method_tps, &params);

  for(size_t i = 0; i <= earlier_count; i++)
  {
    guard_parts_t* parts = (i < earlier_count) ? &earlier[i]->parts :
      &conj->parts;

    for(size_t c = 0; c < parts->subs.count; c++)
    {
      collect_typeparams(parts->subs.items[c], &params);
      collect_typeparams(parts->sups.items[c], &params);
    }
  }

  collect_related_typeparams(&params);
  typeparams_named_first(&conj->parts, &params);

  typeargs_search_t search;
  search.parts = &conj->parts;
  search.earlier = earlier;
  search.earlier_count = earlier_count;
  search.accept = accept;
  search.context = context;
  search.tps = ast_blank(TK_TYPEPARAMS);
  search.tp_count = params.count;
  search.condition_count = params.count + conj->parts.subs.count +
    earlier_count;
  search.opt = opt;

  subtype_non_monotone_state_t saved_nm = subtype_non_monotone_begin();

  size_t tries_size = (params.count + 1) * sizeof(ast_vec_t);
  size_t chosen_size = (params.count + 1) * sizeof(ast_t*);
  size_t held_size = (search.condition_count + 1) * sizeof(size_t);
  search.tries = (ast_vec_t*)ponyint_pool_alloc_size(tries_size);
  search.chosen = (ast_t**)ponyint_pool_alloc_size(chosen_size);
  search.held_at = (size_t*)ponyint_pool_alloc_size(held_size);
  memset(search.held_at, 0, held_size);

  for(size_t i = 0; i < params.count; i++)
  {
    ast_t* def = params.items[i];

    BUILD(copy, def,
      NODE(TK_TYPEPARAM,
        ID(ast_name(ast_child(def)))
        TREE(ast_dup(ast_childidx(def, 1)))
        NONE));

    ast_setdata(copy, typeparam_root(def));
    ast_append(search.tps, copy);
    search.chosen[i] = NULL;
  }

  bool found = false;
  search.not_accepted = true;
  typeargs_limit.searches++;

  for(int more = 0; !found && search.not_accepted && (more < 2); more++)
  {
    search.not_accepted = false;

    for(size_t i = 0; i < params.count; i++)
    {
      ast_vec_init(&search.tries[i]);
      typeargs_search_add_tries(&search, params.items[i], more != 0,
        &search.tries[i]);
    }

    found = typeargs_search_from(&search, 0);

    for(size_t i = 0; i < params.count; i++)
    {
      for(size_t t = 0; t < search.tries[i].count; t++)
        ast_free_unattached(search.tries[i].items[t]);

      ast_vec_free(&search.tries[i]);
    }
  }

  typeargs_limit.searches--;
  ponyint_pool_free_size(tries_size, search.tries);
  ponyint_pool_free_size(chosen_size, search.chosen);
  ponyint_pool_free_size(held_size, search.held_at);
  ast_free_unattached(search.tps);
  ast_vec_free(&params);
  subtype_non_monotone_end(saved_nm);
  return found;
}

guard_rel_t guard_conj_unsatisfiable(guard_conj_t* conj, pass_opt_t* opt)
{
  if(conj->parts.subs.count == 0)
    return GUARD_REL_NO;

  return guard_conjunction_unsatisfiable(conj->parts.subs.items,
    conj->parts.sups.items, conj->parts.subs.count, opt);
}

bool guard_conj_never_holds(guard_conj_t* conj, pass_opt_t* opt)
{
  // The answer has to hold for each type parameter by its own constraint. A
  // recursive check uses it again for another type parameter that is declared
  // alike, and that one doesn't have the same ones beside it.
  return parts_rule_each_other_out(conj->parts.subs.items,
    conj->parts.sups.items, conj->parts.subs.count, NULL, false, opt);
}

guard_rel_t guard_conj_covered_by(guard_conj_t* conj, ast_t* guard,
  ast_t* tps, ast_t* dst_tps, pass_opt_t* opt)
{
  if((guard == NULL) || (ast_id(guard) == TK_NONE))
    return GUARD_REL_YES;

  if((tps != NULL) && (dst_tps != NULL) &&
    (ast_childcount(tps) != ast_childcount(dst_tps)))
    return GUARD_REL_NO;

  case_scope_t scope;
  case_scope_init(&scope);
  scope.method_tps = dst_tps;
  guard_rel_t res = guard_covers_parts(guard, NULL, tps, dst_tps, &conj->parts,
    &scope, opt);
  case_scope_free(&scope);
  return res;
}

guard_bounds_t* guard_conj_bounds(guard_conj_t* conj, pass_opt_t* opt)
{
  return guard_bounds_make(conj->parts.subs.items, conj->parts.sups.items,
    conj->parts.subs.count, opt);
}

void guard_conj_free(guard_conj_t* conj)
{
  guard_parts_free(&conj->parts);
  POOL_FREE(guard_conj_t, conj);
}

// Guard coverage of `later` by one earlier guard, behind a fresh non-monotone
// boundary.
static guard_rel_t guard_shadows_3val(ast_t* earlier, ast_t* earlier_owner,
  ast_t* earlier_tps, ast_t* later, ast_t* later_owner, ast_t* later_tps,
  pass_opt_t* opt)
{
  if((earlier_tps != NULL) && (later_tps != NULL) &&
    (ast_childcount(earlier_tps) != ast_childcount(later_tps)))
    return GUARD_REL_NO;

  subtype_non_monotone_state_t saved_nm = subtype_non_monotone_begin();

  guard_rel_t res = guard_covers(earlier, earlier_owner, earlier_tps,
    later, later_owner, later_tps, opt);

  subtype_non_monotone_end(saved_nm);
  return res;
}

guard_rel_t guard_set_shadows_3val(ast_t** earlier, ast_t** earlier_owners,
  ast_t** earlier_tps, size_t count, ast_t* later, ast_t* later_owner,
  ast_t* later_tps, size_t* which, bool* together, pass_opt_t* opt)
{
  size_t covers = SIZE_MAX;
  size_t undecided = SIZE_MAX;
  bool several = false;
  size_t unshown = subtype_unshown_count();

  subtype_non_monotone_state_t saved_nm = subtype_non_monotone_begin();

  bool later_or = ast_id(later) == TK_IFTYPEGUARD_OR;
  ast_t* first_alt = later_or ? ast_child(later) : later;
  guard_rel_t res = (count > 0) ? GUARD_REL_YES : GUARD_REL_NO;
  ast_t* l_alt = first_alt;
  case_scope_t scope;
  case_scope_init(&scope);

  for(; (l_alt != NULL) && (res != GUARD_REL_NO) && !subtype_work_spent();
    l_alt = later_or ? ast_sibling(l_alt) : NULL)
  {
    guard_rel_t found = GUARD_REL_NO;
    size_t alt_undecided = SIZE_MAX;

    for(size_t i = 0;
      (i < count) && (found != GUARD_REL_YES) && !subtype_work_spent(); i++)
    {
      guard_rel_t rel = guard_covers_alt(earlier[i], earlier_owners[i],
        earlier_tps[i], l_alt, later_owner, later_tps, &scope, opt);

      if(rel == GUARD_REL_YES)
      {
        if((covers != SIZE_MAX) && (covers != i))
          several = true;

        covers = i;
      }
      else if((rel == GUARD_REL_INDETERMINATE) && (alt_undecided == SIZE_MAX))
      {
        alt_undecided = i;
      }

      found = guard_rel_or(found, rel);
    }

    if((found != GUARD_REL_YES) && subtype_work_spent())
      found = GUARD_REL_INDETERMINATE;

    if((found == GUARD_REL_INDETERMINATE) && (undecided == SIZE_MAX))
      undecided = (alt_undecided != SIZE_MAX) ? alt_undecided : 0;

    res = guard_rel_and(res, found);
  }

  if((l_alt != NULL) && (res != GUARD_REL_NO) && subtype_work_spent())
  {
    res = GUARD_REL_INDETERMINATE;

    if((undecided == SIZE_MAX) && (count > 0))
      undecided = 0;
  }

  // Each alternative stopped at the first earlier guard that covers it. One
  // earlier guard can still cover them all.
  if((res == GUARD_REL_YES) && several && (together != NULL))
  {
    for(size_t i = 0; (i < count) && several && !subtype_work_spent(); i++)
    {
      guard_rel_t all = GUARD_REL_YES;
      ast_t* check_alt = first_alt;

      for(; (check_alt != NULL) && (all == GUARD_REL_YES) &&
        !subtype_work_spent();
        check_alt = later_or ? ast_sibling(check_alt) : NULL)
        all = guard_covers_alt(earlier[i], earlier_owners[i], earlier_tps[i],
          check_alt, later_owner, later_tps, &scope, opt);

      if((check_alt == NULL) && (all == GUARD_REL_YES))
      {
        covers = i;
        several = false;
      }
    }
  }

  case_scope_free(&scope);
  subtype_non_monotone_end(saved_nm);

  if(recheck_begin(res, unshown))
  {
    size_t stopped = SIZE_MAX;
    res = recheck_end(guard_set_shadows_3val(earlier, earlier_owners,
      earlier_tps, count, later, later_owner, later_tps, &stopped, NULL, opt));

    if(res == GUARD_REL_INDETERMINATE)
      undecided = stopped;
  }

  if(which != NULL)
  {
    if(res == GUARD_REL_YES)
      *which = covers;
    else if(res == GUARD_REL_INDETERMINATE)
      *which = undecided;
  }

  if(together != NULL)
    *together = (res == GUARD_REL_YES) && several;

  return res;
}

guard_rel_t guard_same_types_3val(ast_t* a, ast_t* a_owner, ast_t* a_tps,
  ast_t* b, ast_t* b_owner, ast_t* b_tps, pass_opt_t* opt)
{
  guard_rel_t ab = guard_shadows_3val(a, a_owner, a_tps, b, b_owner, b_tps,
    opt);

  if(ab == GUARD_REL_NO)
    return ab;

  return guard_rel_and(ab, guard_shadows_3val(b, b_owner, b_tps, a, a_owner,
    a_tps, opt));
}

static guard_rel_t guard_matches_clause(ast_t* ca, ast_t* a_owner,
  ast_t* orig_a_tps, ast_t* a_tps, ast_t* cb, ast_t* b_owner,
  ast_t* orig_b_tps, ast_t* b_tps, pass_opt_t* opt)
{
  pony_assert(ast_id(ca) == TK_IFTYPEGUARD);
  pony_assert(ast_id(cb) == TK_IFTYPEGUARD);

  ast_t* a_sub = ast_dup(ast_child(ca));
  ast_t* a_sup = ast_dup(ast_childidx(ca, 1));
  ast_t* b_sub = ast_dup(ast_child(cb));
  ast_t* b_sup = ast_dup(ast_childidx(cb, 1));

  guard_strip_method_narrowings(a_sub, a_owner);
  guard_strip_method_narrowings(a_sup, a_owner);
  guard_strip_method_narrowings(b_sub, b_owner);
  guard_strip_method_narrowings(b_sup, b_owner);

  if((orig_a_tps != NULL) && (a_tps != NULL) && (a_tps != orig_a_tps))
  {
    size_t n = ast_childcount(a_tps);
    rebind_method_tp_pass1(a_sub, orig_a_tps, a_tps, n);
    rebind_method_tp_pass1(a_sup, orig_a_tps, a_tps, n);
  }

  if((orig_b_tps != NULL) && (b_tps != NULL) && (b_tps != orig_b_tps))
  {
    size_t n = ast_childcount(b_tps);
    rebind_method_tp_pass1(b_sub, orig_b_tps, b_tps, n);
    rebind_method_tp_pass1(b_sup, orig_b_tps, b_tps, n);
  }

  guard_rel_t subj = guard_types_agree(a_sub, a_tps, b_sub, b_tps, opt);

  if(subj == GUARD_REL_NO)
  {
    ast_free_unattached(a_sub);
    ast_free_unattached(a_sup);
    ast_free_unattached(b_sub);
    ast_free_unattached(b_sup);
    return GUARD_REL_NO;
  }

  guard_rel_t sup = guard_types_agree(a_sup, a_tps, b_sup, b_tps, opt);

  ast_free_unattached(a_sub);
  ast_free_unattached(a_sup);
  ast_free_unattached(b_sub);
  ast_free_unattached(b_sup);
  return guard_rel_and(subj, sup);
}

static ast_t* guard_first_clause(ast_t* guard)
{
  if((ast_id(guard) == TK_IFTYPEGUARD_AND) ||
    (ast_id(guard) == TK_IFTYPEGUARD_OR))
    return ast_child(guard);

  return guard;
}

static ast_t* guard_next_clause(ast_t* guard, ast_t* cur)
{
  if((ast_id(guard) == TK_IFTYPEGUARD_AND) ||
    (ast_id(guard) == TK_IFTYPEGUARD_OR))
    return ast_sibling(cur);

  (void)cur;
  return NULL;
}

// Clause-set matching (see "Conflicting inherited method definitions require a
// local declaration" in design/PONY_LANGUAGE_DESIGN.md).
static guard_rel_t guard_matches_rec(ast_t* a, ast_t* a_owner,
  ast_t* orig_a_tps, ast_t* a_tps, ast_t* b, ast_t* b_owner,
  ast_t* orig_b_tps, ast_t* b_tps, pass_opt_t* opt)
{
  if((a == NULL) || (b == NULL))
    return GUARD_REL_NO;

  token_id aid = ast_id(a);
  token_id bid = ast_id(b);

  if((aid == TK_IFTYPEGUARD) && (bid == TK_IFTYPEGUARD))
    return guard_matches_clause(a, a_owner, orig_a_tps, a_tps, b, b_owner,
      orig_b_tps, b_tps, opt);

  bool mixed_and_or =
    ((aid == TK_IFTYPEGUARD_AND) && (bid == TK_IFTYPEGUARD_OR)) ||
    ((aid == TK_IFTYPEGUARD_OR) && (bid == TK_IFTYPEGUARD_AND));

  if(mixed_and_or)
  {
    bool any_indet = false;

    for(ast_t* ca = guard_first_clause(a); ca != NULL;
      ca = guard_next_clause(a, ca))
    {
      for(ast_t* cb = guard_first_clause(b); cb != NULL;
        cb = guard_next_clause(b, cb))
      {
        guard_rel_t r = guard_matches_clause(ca, a_owner, orig_a_tps, a_tps,
          cb, b_owner, orig_b_tps, b_tps, opt);

        if(r == GUARD_REL_NO)
          return GUARD_REL_NO;

        if(r == GUARD_REL_INDETERMINATE)
          any_indet = true;
      }
    }

    return any_indet ? GUARD_REL_INDETERMINATE : GUARD_REL_YES;
  }

  bool any_indet = false;

  for(ast_t* ca = guard_first_clause(a); ca != NULL;
    ca = guard_next_clause(a, ca))
  {
    bool matched = false;
    bool clause_indet = false;

    for(ast_t* cb = guard_first_clause(b); cb != NULL;
      cb = guard_next_clause(b, cb))
    {
      guard_rel_t r = guard_matches_clause(ca, a_owner, orig_a_tps, a_tps, cb,
        b_owner, orig_b_tps, b_tps, opt);

      if(r == GUARD_REL_YES)
      {
        matched = true;
        break;
      }

      if(r == GUARD_REL_INDETERMINATE)
        clause_indet = true;
    }

    if(!matched)
    {
      if(!clause_indet)
        return GUARD_REL_NO;

      any_indet = true;
    }
  }

  for(ast_t* cb = guard_first_clause(b); cb != NULL;
    cb = guard_next_clause(b, cb))
  {
    bool matched = false;
    bool clause_indet = false;

    for(ast_t* ca = guard_first_clause(a); ca != NULL;
      ca = guard_next_clause(a, ca))
    {
      guard_rel_t r = guard_matches_clause(ca, a_owner, orig_a_tps, a_tps, cb,
        b_owner, orig_b_tps, b_tps, opt);

      if(r == GUARD_REL_YES)
      {
        matched = true;
        break;
      }

      if(r == GUARD_REL_INDETERMINATE)
        clause_indet = true;
    }

    if(!matched)
    {
      if(!clause_indet)
        return GUARD_REL_NO;

      any_indet = true;
    }
  }

  return any_indet ? GUARD_REL_INDETERMINATE : GUARD_REL_YES;
}

guard_rel_t guard_matches_3val(ast_t* a, ast_t* a_owner, ast_t* a_tps,
  ast_t* b, ast_t* b_owner, ast_t* b_tps, pass_opt_t* opt)
{
  if((a_tps != NULL) && (b_tps != NULL) &&
    (ast_childcount(a_tps) != ast_childcount(b_tps)))
    return GUARD_REL_NO;

  subtype_temp_typeparam_enter();

  astlist_t* a_exh = NULL;
  astlist_t* b_exh = NULL;
  ast_t* a_tps_dup = guard_dup_tps_for_agree(a_tps, a_owner, &a_exh, opt);
  ast_t* b_tps_dup = guard_dup_tps_for_agree(b_tps, b_owner, &b_exh, opt);

  guard_rel_t res = guard_matches_rec(a, a_owner, a_tps,
    (a_tps_dup != NULL) ? a_tps_dup : a_tps, b, b_owner, b_tps,
    (b_tps_dup != NULL) ? b_tps_dup : b_tps, opt);

  if((res == GUARD_REL_NO) &&
    (guard_tree_mentions_any_tp(a, a_exh) ||
    guard_tree_mentions_any_tp(b, b_exh)))
    res = GUARD_REL_INDETERMINATE;

  astlist_free(a_exh);
  astlist_free(b_exh);

  if(a_tps_dup != NULL)
    ast_free_unattached(a_tps_dup);

  if(b_tps_dup != NULL)
    ast_free_unattached(b_tps_dup);

  subtype_temp_typeparam_leave();
  return res;
}

guard_rel_t guard_types_agree_3val(ast_t* a, ast_t* a_owner, ast_t* a_tps,
  ast_t* b, ast_t* b_owner, ast_t* b_tps, pass_opt_t* opt)
{
  if((a_tps != NULL) && (b_tps != NULL) &&
    (ast_childcount(a_tps) != ast_childcount(b_tps)))
    return GUARD_REL_NO;

  subtype_temp_typeparam_enter();

  ast_t* a_dup = ast_dup(a);
  ast_t* b_dup = ast_dup(b);
  guard_strip_method_narrowings(a_dup, a_owner);
  guard_strip_method_narrowings(b_dup, b_owner);

  astlist_t* a_exh = NULL;
  astlist_t* b_exh = NULL;
  ast_t* a_tps_dup = guard_dup_tps_for_agree(a_tps, a_owner, &a_exh, opt);
  ast_t* b_tps_dup = guard_dup_tps_for_agree(b_tps, b_owner, &b_exh, opt);

  if(a_tps_dup != NULL)
    rebind_method_tp_pass1(a_dup, a_tps, a_tps_dup, ast_childcount(a_tps_dup));

  if(b_tps_dup != NULL)
    rebind_method_tp_pass1(b_dup, b_tps, b_tps_dup, ast_childcount(b_tps_dup));

  guard_rel_t res = guard_types_agree(a_dup,
    (a_tps_dup != NULL) ? a_tps_dup : a_tps, b_dup,
    (b_tps_dup != NULL) ? b_tps_dup : b_tps, opt);

  if((res == GUARD_REL_NO) &&
    (guard_tree_mentions_any_tp(a_dup, a_exh) ||
    guard_tree_mentions_any_tp(b_dup, b_exh)))
    res = GUARD_REL_INDETERMINATE;

  astlist_free(a_exh);
  astlist_free(b_exh);

  if(a_tps_dup != NULL)
    ast_free_unattached(a_tps_dup);

  if(b_tps_dup != NULL)
    ast_free_unattached(b_tps_dup);

  ast_free_unattached(a_dup);
  ast_free_unattached(b_dup);
  subtype_temp_typeparam_leave();
  return res;
}

// The signature of `method` without its body, for guard_methods_agree_3val. It
// declares its own type parameters. `named` is as `a_tps` there. Sets
// `*exhausted` as guard_dup_tps_for_agree does.
static ast_t* guard_dup_signature(ast_t* method, ast_t* named,
  astlist_t** exhausted, pass_opt_t* opt)
{
  ast_t* sig = ast_from(method, ast_id(method));

  for(size_t i = 0; i < 7; i++)
    ast_append(sig, ast_dup(ast_childidx(method, i)));

  guard_strip_method_narrowings(ast_childidx(sig, 3), method);
  guard_strip_method_narrowings(ast_childidx(sig, 4), method);

  ast_t* own = ast_childidx(sig, 2);
  size_t count = ast_childcount(own);

  if(count == 0)
    return sig;

  for(size_t i = 2; i < 5; i++)
    rebind_method_tp_pass1(ast_childidx(sig, i), named, own, count);

  ast_t* tps = guard_dup_tps_for_agree(own, method, exhausted, opt);
  rebind_method_tp_pass1(ast_childidx(sig, 3), own, tps, count);
  rebind_method_tp_pass1(ast_childidx(sig, 4), own, tps, count);
  ast_replace(&own, tps);
  return sig;
}

guard_rel_t guard_methods_agree_3val(ast_t* a, ast_t* a_tps, ast_t* b,
  ast_t* b_tps, pass_opt_t* opt)
{
  subtype_temp_typeparam_enter();
  astlist_t* a_exh = NULL;
  astlist_t* b_exh = NULL;
  ast_t* a_sig = guard_dup_signature(a, a_tps, &a_exh, opt);
  ast_t* b_sig = guard_dup_signature(b, b_tps, &b_exh, opt);
  a_tps = ast_childidx(a_sig, 2);
  b_tps = ast_childidx(b_sig, 2);

  guard_shared_t shared = guard_shared_start();
  guard_agree_t with = {a_tps, b_tps, NULL, NULL, &shared, AGREE_INHERITED,
    NULL, false};
  guard_rel_t res = guard_signatures_agree(a_sig, a_tps, b_sig, b_tps, &with,
    opt);
  guard_shared_end(&shared);

  if((res == GUARD_REL_NO) && (guard_tree_mentions_any_tp(a_sig, a_exh) ||
    guard_tree_mentions_any_tp(b_sig, b_exh)))
    res = GUARD_REL_INDETERMINATE;

  astlist_free(a_exh);
  astlist_free(b_exh);
  ast_free_unattached(a_sig);
  ast_free_unattached(b_sig);
  subtype_temp_typeparam_leave();
  return res;
}

void guard_narrow_type(ast_t* type, ast_t* guard)
{
  switch(ast_id(guard))
  {
    case TK_IFTYPEGUARD:
    {
      ast_t* store = ast_childidx(guard, 2);

      if(ast_id(store) == TK_TYPEPARAMS)
        typeparam_narrow(type, store);
      break;
    }

    case TK_IFTYPEGUARD_AND:
    {
      for(ast_t* child = ast_child(guard); child != NULL;
        child = ast_sibling(child))
        guard_narrow_type(type, child);
      break;
    }

    case TK_IFTYPEGUARD_OR:
      guard_narrow_type(type, ast_child(guard));
      break;

    default:
      break;
  }
}

static spec_compat_t eqtype_compat_3val(ast_t* a, ast_t* b,
  subtype_check_t* check, pass_opt_t* opt)
{
  bool g1 = false;
  bool g2 = false;
  bool ok1 = check(a, b, &g1, opt);
  bool ok2 = check(b, a, &g2, opt);

  if((!ok1 && !g1) || (!ok2 && !g2))
    return SPEC_COMPAT_NO;

  if(!ok1 || !ok2)
    return SPEC_COMPAT_INDET;

  return SPEC_COMPAT_YES;
}

spec_compat_t guard_spec_compat_with_default(ast_t* spec,
  ast_t* default_method, bool report_errors, pass_opt_t* opt)
{
  AST_GET_CHILDREN(default_method, d_cap, d_id, d_tps, d_params, d_result,
    d_guard, d_can_error);
  AST_GET_CHILDREN(spec, s_cap, s_id, s_tps, s_params, s_result, s_guard,
    s_can_error);
  (void)d_guard;

  if((ast_id(d_can_error) != TK_QUESTION) &&
    (ast_id(s_can_error) == TK_QUESTION))
  {
    if(report_errors)
    {
      ast_error(opt->check.errors, s_can_error,
        "specialization is partial but the default is not");
      ast_error_continue(opt->check.errors, d_can_error,
        "default method is defined here");
    }

    return SPEC_COMPAT_NO;
  }

  if(ast_has_annotation(default_method, "noalloc", opt->strtab) &&
    !ast_has_annotation(spec, "noalloc", opt->strtab))
  {
    if(report_errors)
    {
      ast_error(opt->check.errors, spec,
        "specialization is not 'noalloc' but the default is");
      ast_error_continue(opt->check.errors, default_method,
        "default method is defined here");
    }

    return SPEC_COMPAT_NO;
  }

  if(ast_id(d_cap) != ast_id(s_cap))
  {
    if(report_errors)
    {
      ast_error(opt->check.errors, s_cap,
        "specialization receiver capability does not match the default");
      ast_error_continue(opt->check.errors, d_cap,
        "default receiver capability is defined here");
    }

    return SPEC_COMPAT_NO;
  }

  if(ast_id(default_method) != ast_id(spec))
  {
    if(report_errors)
    {
      ast_error(opt->check.errors, spec,
        "specialization method kind does not match the default");
      ast_error_continue(opt->check.errors, default_method,
        "default method is defined here");
    }

    return SPEC_COMPAT_NO;
  }

  if(ast_childcount(d_tps) != ast_childcount(s_tps))
  {
    if(report_errors)
    {
      ast_error(opt->check.errors, s_tps,
        "specialization has a different number of type parameters "
        "than the default");
      ast_error_continue(opt->check.errors, d_tps,
        "default type parameters are defined here");
    }

    return SPEC_COMPAT_NO;
  }

  bool any_indet = false;

  ast_t* d_tp = ast_child(d_tps);
  ast_t* s_tp = ast_child(s_tps);

  while(d_tp != NULL)
  {
    ast_t* d_c_orig = ast_childidx(d_tp, 1);
    ast_t* s_c = ast_childidx(s_tp, 1);
    ast_t* d_c = ast_dup(d_c_orig);
    guard_rebind_method_typeparams(d_c, d_tps, s_tps);

    // The type parameter that takes more than concrete type arguments where the
    // other one takes only those.
    ast_t* open = NULL;

    if(!typeparam_constructable_agrees(s_tp, d_tp, d_c, s_tps, opt))
      open = d_tp;
    else if(!typeparam_constructable_agrees(d_tp, s_tp, s_c, s_tps, opt))
      open = s_tp;

    // d_c names s_tp now if the default's type parameter is unconstrained. A
    // comparison would then use the constraint of s_tp for it.
    spec_compat_t r = SPEC_COMPAT_NO;
    bool d_unconstrained = is_own_constraint(d_c, s_tp);

    if(d_unconstrained || is_own_constraint(s_c, s_tp))
    {
      if(d_unconstrained && is_own_constraint(s_c, s_tp))
        r = SPEC_COMPAT_YES;
    } else {
      // In an inherited method, a reference to a type parameter can still have
      // the capability from the trait's own constraint. Rebinding corrects that
      // in d_c, so do the same here.
      ast_t* s_c_cmp = ast_dup(s_c);
      guard_rebind_method_typeparams(s_c_cmp, s_tps, s_tps);

      if(ast_id(s_guard) != TK_NONE)
      {
        guard_narrow_type(d_c, s_guard);
        guard_narrow_type(s_c_cmp, s_guard);
      }

      // A capability set in a constraint is the same as itself only in this
      // check. As the capability of a value, `#any` isn't a subtype of `#any`.
      r = eqtype_compat_3val(d_c, s_c_cmp, is_subtype_constraint_noting_guard,
        opt);
      ast_free_unattached(s_c_cmp);
    }

    ast_free_unattached(d_c);

    if((r != SPEC_COMPAT_NO) && (open != NULL))
    {
      if(report_errors)
      {
        ast_error(opt->check.errors, s_c,
          "type parameter %s must have a constructable constraint in both the "
          "specialization and the default, or in neither",
          ast_name(ast_child(s_tp)));
        ast_error_continue(opt->check.errors, d_c_orig,
          "default type parameter constraint is defined here");
        explain_not_constructable(open, opt);
      }

      return SPEC_COMPAT_NO;
    }

    if((r == SPEC_COMPAT_NO) || (report_errors && (r == SPEC_COMPAT_INDET)))
    {
      if(report_errors)
      {
        ast_error(opt->check.errors, s_c,
          "specialization type parameter constraint does not match "
          "the default");
        ast_error_continue(opt->check.errors, d_c_orig,
          "default type parameter constraint is defined here");
      }

      return r;
    }

    if(r == SPEC_COMPAT_INDET)
      any_indet = true;

    d_tp = ast_sibling(d_tp);
    s_tp = ast_sibling(s_tp);
  }

  if(ast_childcount(d_params) != ast_childcount(s_params))
  {
    if(report_errors)
    {
      ast_error(opt->check.errors, s_params,
        "specialization has a different number of parameters than the default");
      ast_error_continue(opt->check.errors, d_params,
        "default parameters are defined here");
    }

    return SPEC_COMPAT_NO;
  }

  // While a guard is undecided, a call that omits an argument is checked
  // against the unguarded method, and can run the specialization.
  errorframe_t info = NULL;

  if(!method_defaults_compatible(spec, default_method,
    report_errors ? &info : NULL))
  {
    if(report_errors)
    {
      errorframe_t frame = NULL;
      ast_error_frame(&frame, spec,
        "this iftype specialization of '%s' needs the same kinds of default "
        "arguments as the '%s' without a guard", ast_name(s_id),
        ast_name(d_id));
      errorframe_append(&frame, &info);
      errorframe_report(&frame, opt->check.errors);
    }

    return SPEC_COMPAT_NO;
  }

  ast_t* d_params_cmp = ast_dup(d_params);
  ast_t* d_result_cmp = ast_dup(d_result);
  guard_rebind_method_typeparams(d_params_cmp, d_tps, s_tps);
  guard_rebind_method_typeparams(d_result_cmp, d_tps, s_tps);

  // As for the constraints, a reference in an inherited method can still have
  // the capability from the trait's own constraint.
  ast_t* s_params_cmp = ast_dup(s_params);
  ast_t* s_result_cmp = ast_dup(s_result);
  guard_rebind_method_typeparams(s_params_cmp, s_tps, s_tps);
  guard_rebind_method_typeparams(s_result_cmp, s_tps, s_tps);

  if(ast_id(s_guard) != TK_NONE)
  {
    guard_narrow_type(d_params_cmp, s_guard);
    guard_narrow_type(d_result_cmp, s_guard);
    guard_narrow_type(s_params_cmp, s_guard);
    guard_narrow_type(s_result_cmp, s_guard);
  }

  ast_t* dp = ast_child(d_params_cmp);
  ast_t* dp_orig = ast_child(d_params);
  ast_t* sp = ast_child(s_params_cmp);
  ast_t* sp_orig = ast_child(s_params);

  while(dp != NULL)
  {
    ast_t* dpt = ast_childidx(dp, 1);
    ast_t* spt = ast_childidx(sp, 1);
    spec_compat_t r = eqtype_compat_3val(dpt, spt, is_subtype_noting_guard,
      opt);

    if((r == SPEC_COMPAT_NO) || (report_errors && (r == SPEC_COMPAT_INDET)))
    {
      if(report_errors)
      {
        ast_error(opt->check.errors, ast_childidx(sp_orig, 1),
          "specialization parameter type does not match the default");
        ast_error_continue(opt->check.errors, ast_childidx(dp_orig, 1),
          "default parameter type is defined here");
      }

      ast_free_unattached(d_params_cmp);
      ast_free_unattached(d_result_cmp);
      ast_free_unattached(s_params_cmp);
      ast_free_unattached(s_result_cmp);
      return r;
    }

    if(r == SPEC_COMPAT_INDET)
      any_indet = true;

    // A call whose guard is undecided matches named arguments against the
    // default's parameters and can run the specialization. A parameter of a
    // lambda type's method has a name that no call can use.
    ast_t* dp_id = ast_child(dp_orig);
    ast_t* sp_id = ast_child(sp_orig);

    if((ast_name(dp_id) != ast_name(sp_id)) &&
      !is_name_internal_test(ast_name(dp_id)))
    {
      if(report_errors)
      {
        ast_error(opt->check.errors, sp_id,
          "specialization parameter name does not match the default");
        ast_error_continue(opt->check.errors, dp_id,
          "default parameter name is defined here");
      }

      ast_free_unattached(d_params_cmp);
      ast_free_unattached(d_result_cmp);
      ast_free_unattached(s_params_cmp);
      ast_free_unattached(s_result_cmp);
      return SPEC_COMPAT_NO;
    }

    dp = ast_sibling(dp);
    dp_orig = ast_sibling(dp_orig);
    sp = ast_sibling(sp);
    sp_orig = ast_sibling(sp_orig);
  }

  bool g = false;
  bool res_ok = is_subtype_noting_guard(s_result_cmp, d_result_cmp, &g, opt);
  ast_free_unattached(d_params_cmp);
  ast_free_unattached(d_result_cmp);
  ast_free_unattached(s_params_cmp);
  ast_free_unattached(s_result_cmp);

  if(!res_ok)
  {
    spec_compat_t r = g ? SPEC_COMPAT_INDET : SPEC_COMPAT_NO;

    if(report_errors)
    {
      ast_error(opt->check.errors, s_result,
        "specialization return type is not a subtype of the default return "
        "type");
      ast_error_continue(opt->check.errors, d_result,
        "default return type is defined here");
    }

    return r;
  }

  return any_indet ? SPEC_COMPAT_INDET : SPEC_COMPAT_YES;
}

static bool isect_violates_constraint_caps(ast_t* isect, ast_t* constraint,
  pass_opt_t* opt)
{
  token_id c_caps[CAP_SPLIT_MAX];
  token_id c_ephs[CAP_SPLIT_MAX];
  int c_count = 0;

  if(!guard_possible_caps(constraint, c_caps, c_ephs, &c_count, NULL, opt) ||
    (c_count == 0))
    return false;

  conj_atom_vec_t atoms;
  ast_vec_t owned;
  conj_atom_vec_init(&atoms);
  ast_vec_init(&owned);
  collect_conjunction_atoms(isect, false, false, &atoms, &owned, NULL, NULL,
    opt);

  bool any_eph = false;
  bool any_capped_atom = false;

  for(size_t i = 0; i < atoms.count; i++)
  {
    token_id a_caps[CAP_SPLIT_MAX];
    token_id a_ephs[CAP_SPLIT_MAX];
    int a_count = 0;

    if(!guard_possible_caps(atoms.items[i].type, a_caps, a_ephs, &a_count,
      NULL, opt) || (a_count == 0))
      continue;

    any_capped_atom = true;

    for(int j = 0; !any_eph && (j < a_count); j++)
    {
      if(a_ephs[j] == TK_EPHEMERAL)
        any_eph = true;
    }
  }

  bool violates = false;

  if(any_capped_atom)
  {
    static const token_id all_caps[8] = {
      TK_ISO, TK_TRN, TK_REF, TK_VAL, TK_BOX, TK_TAG, TK_ISO, TK_TRN
    };
    static const token_id all_ephs[8] = {
      TK_NONE, TK_NONE, TK_NONE, TK_NONE, TK_NONE, TK_NONE,
      TK_EPHEMERAL, TK_EPHEMERAL
    };
    int limit = any_eph ? 8 : 6;
    capset_t c_set = capset_of_all(c_caps, c_ephs, c_count);
    bool found = false;

    for(int k = 0; !found && (k < limit); k++)
    {
      if((capset_of(all_caps[k], all_ephs[k]) & c_set) == 0)
        continue;

      bool ok_all = true;

      for(size_t i = 0; ok_all && (i < atoms.count); i++)
      {
        token_id a_caps[CAP_SPLIT_MAX];
        token_id a_ephs[CAP_SPLIT_MAX];
        int a_count = 0;

        if(!guard_possible_caps(atoms.items[i].type, a_caps, a_ephs,
          &a_count, NULL, opt) || (a_count == 0))
          continue;

        bool in_atom = false;

        for(int ai = 0; !in_atom && (ai < a_count); ai++)
        {
          in_atom = is_cap_sub_cap(all_caps[k], all_ephs[k],
            a_caps[ai], a_ephs[ai]);
        }

        if(!in_atom)
          ok_all = false;
      }

      if(ok_all)
        found = true;
    }

    violates = !found;
  }

  for(size_t i = 0; i < owned.count; i++)
    ast_free_unattached(owned.items[i]);

  conj_atom_vec_free(&atoms);
  ast_vec_free(&owned);
  return violates;
}

// What an alias stands for, in a check for an unsatisfiable intersection.
typedef struct unsat_todo_t
{
  ast_t* type;
  ast_t* constraint;
  bool in_bound;

  // The type parameters whose constraints the alias is in.
  astlist_t* roots;

  struct unsat_todo_t* next;
} unsat_todo_t;

// One check for an unsatisfiable intersection.
typedef struct unsat_check_t
{
  // The references to aliases and type parameters found so far. The first index
  // is whether the reference has to fit the constraint, and the second one is
  // whether it is in the constraint of a type parameter.
  alias_memo_t* found[2][2];

  // An alias can lead to thousands of references to itself with other type
  // arguments. They are kept here, because following each one from the one
  // before it could overflow the C stack.
  unsat_todo_t* todo;

  // The search that the intersections share.
  conj_search_t conj;
} unsat_check_t;

// Whether this is the first look at a reference to an alias or a type
// parameter. A later one can skip it: an unsatisfiable intersection in it would
// have ended the check. A type can name the same alias or type parameter twice,
// so without this, the work doubles with each level. The first look at a type
// parameter can miss an intersection if it stopped at a type parameter that was
// still being checked. A type parameter that `iftype` narrowed counts as a
// different one.
static bool first_look(ast_t* type, ast_t* constraint, bool in_bound,
  unsat_check_t* check)
{
  alias_memo_t** memo = &check->found[constraint != NULL][in_bound];
  const void* ignored;

  if(alias_memo_get(*memo, type, &ignored))
    return false;

  alias_memo_add(memo, type, NULL);
  return true;
}

// bound_has_tuple, with the aliases and type parameters that the search has
// started on in `seen`. It can skip those, because the first tuple that it
// finds in one of them ends the whole search.
static bool bound_has_tuple_rec(ast_t* type, astlist_t* roots,
  alias_memo_t** seen)
{
  if(subtype_work_spent())
    return false;

  const void* ignored;

  switch(ast_id(type))
  {
    case TK_TUPLETYPE:
      return true;

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(bound_has_tuple_rec(child, roots, seen))
          return true;
      }

      return false;

    case TK_TYPEPARAMREF:
    {
      ast_t* root = typeparam_root((ast_t*)ast_data(type));

      if((astlist_find(roots, root) != NULL) ||
        alias_memo_get(*seen, type, &ignored))
        return false;

      alias_memo_add(seen, type, NULL);
      ast_t* constraint = typeparam_constraint(type);

      if(constraint == NULL)
        return false;

      roots = astlist_push(roots, root);
      bool res = bound_has_tuple_rec(constraint, roots, seen);
      astlist_pop(roots, &root);
      return res;
    }

    case TK_TYPEALIASREF:
    {
      if(alias_memo_get(*seen, type, &ignored))
        return false;

      alias_memo_add(seen, type, NULL);
      ast_t* unfolded = typealias_unfold_nested(type);

      if(unfolded == NULL)
        return false;

      bool res = bound_has_tuple_rec(unfolded, roots, seen);
      ast_free_unattached(unfolded);
      return res;
    }

    default:
      return false;
  }
}

// Whether the bound `type` is a tuple or has one as a member of a union or an
// intersection. The search doesn't go into the type parameters in `roots`.
static bool bound_has_tuple(ast_t* type, astlist_t* roots)
{
  alias_memo_t* seen = NULL;
  bool res = bound_has_tuple_rec(type, roots, &seen);
  alias_memo_free(seen);
  return res;
}

// Whether `type` has an unsatisfiable intersection outside the aliases that it
// refers to. Adds those to `check->todo`. `in_bound` is whether `type` is the
// constraint of a type parameter or a part of it, but not of a type argument in
// it. In a union there, an unsatisfiable member doesn't count if another one can
// be satisfied: a type argument can still be that one.
static bool type_has_unsatisfiable_isect_rec(ast_t* type, ast_t* constraint,
  bool in_bound, astlist_t* roots, unsat_check_t* check, pass_opt_t* opt)
{
  if((type == NULL) || subtype_work_spent())
    return false;

  switch(ast_id(type))
  {
    case TK_ISECTTYPE:
    {
      bool indet = false;

      // No result is saved for the whole of `type`. The aliases in it are
      // checked once, and a key for it costs more than it saves.
      if(compute_conjunction_unsatisfiable(type, false, NULL, false,
        &check->conj, &indet, opt))
        return true;

      if((constraint != NULL) &&
        isect_violates_constraint_caps(type, constraint, opt))
        return true;

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(type_has_unsatisfiable_isect_rec(child, NULL, in_bound, roots, check,
          opt))
          return true;
      }

      return false;
    }

    case TK_UNIONTYPE:
    {
      bool possible = false;

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        bool indet = false;

        if(in_bound && conjunction_unsatisfiable(child, false, NULL, false,
          &check->conj, &indet, opt))
          continue;

        possible = true;

        if(type_has_unsatisfiable_isect_rec(child, constraint, in_bound, roots,
          check, opt))
          return true;
      }

      return !possible;
    }

    case TK_TUPLETYPE:
    {
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(type_has_unsatisfiable_isect_rec(child, NULL, in_bound, roots, check,
          opt))
          return true;
      }

      return false;
    }

    case TK_ARROW:
    {
      AST_GET_CHILDREN(type, left, right);
      return type_has_unsatisfiable_isect_rec(left, NULL, false, roots, check,
        opt) || type_has_unsatisfiable_isect_rec(right, NULL, false, roots,
        check, opt);
    }

    case TK_NOMINAL:
    {
      ast_t* typeargs = ast_childidx(type, 2);

      for(ast_t* arg = ast_child(typeargs); arg != NULL;
        arg = ast_sibling(arg))
      {
        if(type_has_unsatisfiable_isect_rec(arg, NULL, false, roots, check, opt))
          return true;
      }

      return false;
    }

    case TK_TYPEALIASREF:
    {
      // This also ends the check of an alias that names itself in the type
      // argument of a named type.
      if(!first_look(type, constraint, in_bound, check))
        return false;

      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return false;

      unsat_todo_t* todo = POOL_ALLOC(unsat_todo_t);
      todo->type = unfolded;
      todo->constraint = constraint;
      todo->in_bound = in_bound;
      todo->roots = NULL;

      for(astlist_t* r = roots; r != NULL; r = astlist_next(r))
        todo->roots = astlist_push(todo->roots, astlist_data(r));

      todo->next = check->todo;
      check->todo = todo;
      return false;
    }

    case TK_TYPEPARAMREF:
    {
      ast_t* def = (ast_t*)ast_data(type);
      ast_t* root = (def != NULL) ? typeparam_root(def) : NULL;

      if((root == NULL) || (astlist_find(roots, root) != NULL) ||
        !first_look(type, constraint, in_bound, check))
        return false;

      bool u_owned = false;
      ast_t* upper = extract_constraint_upper(type, &u_owned, opt);

      if((upper == NULL) || (upper == type))
        return false;

      roots = astlist_push(roots, root);

      // A type argument can turn the constraint `(A & Stringable val)` into one
      // with a tuple that no type satisfies. Then nothing can call the method,
      // but the type that has the method is still valid.
      bool res = !bound_has_tuple(upper, roots) &&
        type_has_unsatisfiable_isect_rec(upper, constraint, true, roots, check,
          opt);
      astlist_pop(roots, &root);

      if(u_owned)
        ast_free_unattached(upper);

      return res;
    }

    default:
      return false;
  }
}

bool guard_type_has_unsatisfiable_isect(ast_t* type, ast_t* constraint,
  pass_opt_t* opt)
{
  unrefuted_vec_t unrefuted;
  unrefuted_init(&unrefuted);
  refute_cycle_t outside = refute_from_outside(&unrefuted);
  unsat_check_t check;
  memset(check.found, 0, sizeof(check.found));
  check.todo = NULL;
  conj_search_init(&check.conj, REFUTE_CAP_VALUE_INHABITED, &outside);
  bool res = type_has_unsatisfiable_isect_rec(type, constraint, false, NULL,
    &check, opt);

  while(check.todo != NULL)
  {
    unsat_todo_t* todo = check.todo;
    check.todo = todo->next;

    if(!res)
      res = type_has_unsatisfiable_isect_rec(todo->type, todo->constraint,
        todo->in_bound, todo->roots, &check, opt);

    ast_free_unattached(todo->type);
    astlist_free(todo->roots);
    POOL_FREE(unsat_todo_t, todo);
  }

  for(size_t i = 0; i < 2; i++)
  {
    for(size_t j = 0; j < 2; j++)
      alias_memo_free(check.found[i][j]);
  }

  conj_search_free(&check.conj);
  unrefuted_free(&unrefuted);
  return res;
}

static bool ast_vec_has(const ast_vec_t* v, ast_t* item)
{
  for(size_t i = 0; i < v->count; i++)
  {
    if(v->items[i] == item)
      return true;
  }

  return false;
}

static bool entity_involves_iftype_spec_rec(ast_t* entity, ast_vec_t* visited);

static bool type_expr_involves_iftype_spec_rec(ast_t* type, ast_vec_t* visited)
{
  if(type == NULL)
    return false;

  switch(ast_id(type))
  {
    case TK_NOMINAL:
    {
      if(entity_involves_iftype_spec_rec((ast_t*)ast_data(type), visited))
        return true;

      ast_t* typeargs = ast_childidx(type, 2);

      for(ast_t* arg = ast_child(typeargs); arg != NULL;
        arg = ast_sibling(arg))
      {
        if(type_expr_involves_iftype_spec_rec(arg, visited))
          return true;
      }

      return false;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* def = (ast_t*)ast_data(type);

      if((def != NULL) && !ast_vec_has(visited, def))
      {
        ast_vec_push(visited, def);

        if(type_expr_involves_iftype_spec_rec(ast_childidx(def, 3), visited))
          return true;
      }

      ast_t* typeargs = ast_childidx(type, 1);

      for(ast_t* arg = ast_child(typeargs); arg != NULL;
        arg = ast_sibling(arg))
      {
        if(type_expr_involves_iftype_spec_rec(arg, visited))
          return true;
      }

      return false;
    }

    case TK_TYPEPARAMREF:
    {
      ast_t* def = (ast_t*)ast_data(type);
      ast_t* root = (def != NULL) ? typeparam_root(def) : NULL;

      if((root == NULL) || ast_vec_has(visited, root))
        return false;

      ast_vec_push(visited, root);
      return type_expr_involves_iftype_spec_rec(ast_childidx(root, 1), visited);
    }

    case TK_PROVIDES:
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    {
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(type_expr_involves_iftype_spec_rec(child, visited))
          return true;
      }

      return false;
    }

    case TK_ARROW:
    {
      AST_GET_CHILDREN(type, left, right);
      return type_expr_involves_iftype_spec_rec(left, visited) ||
        type_expr_involves_iftype_spec_rec(right, visited);
    }

    default:
      return false;
  }
}

static bool entity_involves_iftype_spec_rec(ast_t* entity, ast_vec_t* visited)
{
  if((entity == NULL) || ast_vec_has(visited, entity))
    return false;

  switch(ast_id(entity))
  {
    case TK_CLASS:
    case TK_ACTOR:
    case TK_PRIMITIVE:
    case TK_STRUCT:
    case TK_TRAIT:
    case TK_INTERFACE:
      break;

    case TK_TYPE:
      ast_vec_push(visited, entity);
      return type_expr_involves_iftype_spec_rec(ast_childidx(entity, 3),
        visited);

    default:
      return false;
  }

  ast_vec_push(visited, entity);
  ast_t* members = ast_childidx(entity, 4);

  for(ast_t* m = ast_child(members); m != NULL; m = ast_sibling(m))
  {
    if(ast_id(m) == TK_METHODGROUP)
      return true;

    if(((ast_id(m) == TK_FUN) || (ast_id(m) == TK_BE) ||
      (ast_id(m) == TK_NEW)) && (ast_id(ast_childidx(m, 5)) != TK_NONE))
      return true;
  }

  ast_t* provides = ast_childidx(entity, 3);

  for(ast_t* ref = ast_child(provides); ref != NULL; ref = ast_sibling(ref))
  {
    if((ast_id(ref) == TK_NOMINAL) &&
      entity_involves_iftype_spec_rec((ast_t*)ast_data(ref), visited))
      return true;
  }

  return false;
}

bool guard_owner_involves_iftype_spec(ast_t* owner, ast_t* orig)
{
  if(owner == NULL)
    return false;

  ast_vec_t visited;
  ast_vec_init(&visited);
  bool res = false;

  switch(ast_id(owner))
  {
    case TK_FUNTYPE:
    {
      ast_t* ref = orig;

      while((ref != NULL) && (ast_id(ref) == TK_QUALIFY))
        ref = ast_child(ref);

      if(ref != NULL)
      {
        switch(ast_id(ref))
        {
          case TK_NEWREF:
          case TK_BEREF:
          case TK_FUNREF:
          case TK_NEWAPP:
          case TK_BEAPP:
          case TK_FUNAPP:
          case TK_BECHAIN:
          case TK_FUNCHAIN:
          {
            ast_t* recv = ast_child(ref);
            res = (recv != NULL) &&
              type_expr_involves_iftype_spec_rec(ast_type(recv), &visited);
            break;
          }

          default:
            break;
        }
      }

      break;
    }

    case TK_FUN:
    case TK_BE:
    case TK_NEW:
    {
      if(ast_id(ast_childidx(owner, 5)) != TK_NONE)
      {
        res = true;
        break;
      }

      ast_t* parent = ast_parent(owner);

      if((parent != NULL) && (ast_id(parent) == TK_METHODGROUP))
      {
        res = true;
        break;
      }

      while(parent != NULL)
      {
        if(entity_involves_iftype_spec_rec(parent, &visited))
        {
          res = true;
          break;
        }

        parent = ast_parent(parent);
      }

      break;
    }

    default:
      res = entity_involves_iftype_spec_rec(owner, &visited);
      break;
  }

  ast_vec_free(&visited);
  return res;
}

static bool constraint_unsatisfiable_ex(ast_t* constraint, bool declared_only,
  size_t* min_cycle_depth, exact_capset_ctx_t* ctx, ast_t* bare_tp,
  bare_search_t* bare, bool* out_indet, bool* out_limit, pass_opt_t* opt)
{
  if((constraint == NULL) || (ast_id(constraint) == TK_NONE))
    return false;

  unrefuted_vec_t unrefuted;
  unrefuted_init(&unrefuted);
  refute_cycle_t outside = refute_from_outside(&unrefuted);

  conj_search_t search;
  conj_search_init(&search, REFUTE_CAP_CONSTRAINT, &outside);
  search.declared_only = declared_only;
  search.min_cycle_depth = min_cycle_depth;
  search.bare_tp = bare_tp;
  search.bare = bare;
  conj_search_attach_exact_ctx(&search, ctx);

  bool indet = false;
  bool unsat = conjunction_unsatisfiable(constraint, false, NULL, false,
    &search, &indet, opt);

  if(indet && (out_indet != NULL))
    *out_indet = true;

  if(indet && (out_limit != NULL) && (*search.steps > CONJ_WORK_LIMIT))
    *out_limit = true;

  conj_search_free(&search);
  unrefuted_free(&unrefuted);

  return unsat;
}

guard_rel_t guard_constraint_unsatisfiable_rel(ast_t* constraint,
  pass_opt_t* opt)
{
  bool indet = false;
  unfold_scope_begin();
  bool unsat = constraint_unsatisfiable_ex(constraint, false, NULL, NULL, NULL,
    NULL, &indet, NULL, opt);
  unfold_scope_end();

  if(unsat)
    return GUARD_REL_YES;

  return indet ? GUARD_REL_INDETERMINATE : GUARD_REL_NO;
}

bool guard_constraint_unsatisfiable_ex(ast_t* constraint, bool* out_indet,
  pass_opt_t* opt)
{
  guard_rel_t rel = guard_constraint_unsatisfiable_rel(constraint, opt);

  if((rel == GUARD_REL_INDETERMINATE) && (out_indet != NULL))
    *out_indet = true;

  return rel == GUARD_REL_YES;
}

static void collect_forward_tps_in_type(ast_t* type, ast_vec_t* worklist,
  ast_vec_t* visited)
{
  if(type == NULL)
    return;

  switch(ast_id(type))
  {
    case TK_TYPEPARAMREF:
    {
      ast_t* root = guard_capset_tp_target((ast_t*)ast_data(type));

      if((root != NULL) && !ast_vec_has(visited, root))
      {
        ast_vec_push(visited, root);
        ast_vec_push(worklist, root);
      }

      return;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* def = (ast_t*)ast_data(type);

      if((def == NULL) || (ast_id(def) != TK_TYPE))
        return;

      size_t idx = 0;

      for(ast_t* arg = ast_child(ast_childidx(type, 1)); arg != NULL;
        arg = ast_sibling(arg), idx++)
      {
        if(typealias_param_paths(def, idx) != 0)
          collect_forward_tps_in_type(arg, worklist, visited);
      }

      return;
    }

    case TK_NOMINAL:
    {
      ast_t* typeargs = ast_childidx(type, 2);

      for(ast_t* arg = ast_child(typeargs); arg != NULL;
        arg = ast_sibling(arg))
        collect_forward_tps_in_type(arg, worklist, visited);

      return;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    case TK_ARROW:
    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
    {
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
        collect_forward_tps_in_type(child, worklist, visited);

      return;
    }

    default:
      return;
  }
}

static void add_typeparams(ast_vec_t* tps, ast_t* list)
{
  if((list == NULL) || (ast_id(list) != TK_TYPEPARAMS))
    return;

  for(ast_t* tp = ast_child(list); tp != NULL; tp = ast_sibling(tp))
  {
    if(!ast_vec_has(tps, tp))
      ast_vec_push(tps, tp);
  }
}

// Adds the type parameters of the method and the type around `ast`, or of `ast`
// itself if it is one. Also adds the narrowed type parameters of the method
// guard around `ast`, and if `iftypes` is true, those of the `iftype`s around it.
static void add_scope_tps(ast_vec_t* tps, ast_t* ast, bool iftypes)
{
  ast_t* child = NULL;

  for(ast_t* p = ast; p != NULL; child = p, p = ast_parent(p))
  {
    switch(ast_id(p))
    {
      case TK_IFTYPE:
        if(iftypes && (child != NULL) && (child == ast_childidx(p, 2)))
          add_typeparams(tps, typeparam_narrowing_store(p));
        break;

      case TK_FUN:
      case TK_BE:
      case TK_NEW:
      {
        add_typeparams(tps, ast_childidx(p, 2));

        if((child == NULL) || !ast_under_method_guard(p, ast))
          break;

        ast_t* guard = ast_childidx(p, 5);

        if(ast_id(guard) == TK_IFTYPEGUARD)
        {
          add_typeparams(tps, typeparam_narrowing_store(guard));
          break;
        }

        for(ast_t* clause = ast_child(guard); clause != NULL;
          clause = ast_sibling(clause))
          add_typeparams(tps, typeparam_narrowing_store(clause));

        break;
      }

      case TK_INTERFACE:
      case TK_TRAIT:
      case TK_PRIMITIVE:
      case TK_STRUCT:
      case TK_CLASS:
      case TK_ACTOR:
        add_typeparams(tps, ast_childidx(p, 1));
        return;

      default: {}
    }
  }
}

// Whether `type` has an intersection in it, or an alias that can have one. A
// constraint without one can't be unsatisfiable by itself.
static bool may_have_isect(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_ISECTTYPE:
    case TK_TYPEALIASREF:
      return true;

    case TK_UNIONTYPE:
    case TK_TUPLETYPE:
    case TK_ARROW:
    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
    {
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(may_have_isect(child))
          return true;
      }

      return false;
    }

    default:
      return false;
  }
}

// Adds to `isect` each type that every type argument for `constraint` has to
// fit: the members of an `&`, also through aliases. Adds each union there to
// `unions`, because a type argument only has to fit one of its members.
// `seen` has the aliases that are done.
static void add_required_members(ast_t* constraint, ast_t* isect,
  ast_t* unions, alias_memo_t** seen)
{
  switch(ast_id(constraint))
  {
    case TK_ISECTTYPE:
      for(ast_t* c = ast_child(constraint); c != NULL; c = ast_sibling(c))
        add_required_members(c, isect, unions, seen);

      return;

    case TK_TYPEALIASREF:
    {
      const void* found;

      if(alias_memo_get(*seen, constraint, &found))
        return;

      alias_memo_add(seen, constraint, constraint);
      ast_t* unfolded = typealias_unfold(constraint);

      if(unfolded != NULL)
        add_required_members(unfolded, isect, unions, seen);

      ast_free_unattached(unfolded);
      return;
    }

    case TK_UNIONTYPE:
      ast_append(unions, ast_dup(constraint));
      return;

    default:
      ast_append(isect, ast_dup(constraint));
  }
}

// constraint_unsatisfiable_ex, where a check that stops at its limit isn't
// undecided.
static bool is_undecided_within_limit(ast_t* constraint, pass_opt_t* opt)
{
  bool indet = false;
  bool limit = false;
  return !constraint_unsatisfiable_ex(constraint, false, NULL, NULL, NULL,
    NULL, &indet, &limit, opt) && indet && !limit;
}

// For a constraint that is too large to check as a whole: whether ponyc can't
// decide if something can satisfy the types that it requires, or one of its
// unions (add_required_members). The order of the members makes no difference.
static bool required_members_undecided(ast_t* constraint, pass_opt_t* opt)
{
  ast_t* isect = ast_from(constraint, TK_ISECTTYPE);
  ast_t* unions = ast_from(constraint, TK_TUPLETYPE);
  ast_set_scope(isect, ast_parent(constraint));
  ast_set_scope(unions, ast_parent(constraint));
  alias_memo_t* seen = NULL;
  add_required_members(constraint, isect, unions, &seen);
  alias_memo_free(seen);
  bool undecided = (ast_childcount(isect) > 1) &&
    is_undecided_within_limit(isect, opt);

  for(ast_t* u = ast_child(unions); !undecided && (u != NULL);
    u = ast_sibling(u))
    undecided = may_have_isect(u) && is_undecided_within_limit(u, opt);

  ast_free_unattached(isect);
  ast_free_unattached(unions);
  return undecided;
}

// Whether nothing can satisfy `constraint`. If it's too large to check, it only
// counts as undecided if required_members_undecided is true. The program keeps
// the answers, because many values need the same constraint.
static guard_rel_t constraint_unsatisfiable_kept(ast_t* constraint,
  pass_opt_t* opt)
{
  unsigned known;

  if(program_constraint_answer(constraint, &known))
    return (guard_rel_t)known;

  bool indet = false;
  bool limit = false;
  guard_rel_t rel = GUARD_REL_NO;

  if(constraint_unsatisfiable_ex(constraint, false, NULL, NULL, NULL, NULL,
    &indet, &limit, opt))
    rel = GUARD_REL_YES;
  else if(limit ? required_members_undecided(constraint, opt) : indet)
    rel = GUARD_REL_INDETERMINATE;

  // A check that has no work left stops too, and that isn't an answer. During a
  // join, a check can stop only until the join is done.
  if(!subtype_work_spent() && ((rel != GUARD_REL_INDETERMINATE) ||
    !type_join_is_running()))
    program_set_constraint_answer(constraint, (unsigned)rel);

  return rel;
}

// Whether nothing can satisfy `constraint` if the type argument for `bare_tp`
// has a bare type in it. Sets `*out_indet` if it can't tell, and `*undecided`
// to `constraint` unless that was set before. If `bare_tp` is NULL, the answer
// is from constraint_unsatisfiable_kept.
static bool constraint_excludes_bare(ast_t* constraint, ast_t* bare_tp,
  bare_search_t* bare, bool* out_indet, ast_t** undecided, pass_opt_t* opt)
{
  if((constraint == NULL) || !may_have_isect(constraint))
    return false;

  bool indet = false;
  bool unsat;

  if(bare_tp == NULL)
  {
    guard_rel_t rel = constraint_unsatisfiable_kept(constraint, opt);
    unsat = rel == GUARD_REL_YES;
    indet = rel == GUARD_REL_INDETERMINATE;
  } else {
    unsat = constraint_unsatisfiable_ex(constraint, false, NULL, NULL, bare_tp,
      bare, &indet, NULL, opt);
  }

  if(unsat)
    return true;

  if(indet)
  {
    *out_indet = true;

    if(*undecided == NULL)
      *undecided = constraint;
  }

  return false;
}

// Whether a constraint of the type parameters in `tps` can be unsatisfiable.
// If not, there is no need to look for the ones that are connected.
static bool may_be_unsatisfiable(const ast_vec_t* tps)
{
  for(size_t i = 0; i < tps->count; i++)
  {
    ast_t* tp = tps->items[i];
    ast_t* constraint = ast_childidx(tp, 1);
    ast_t* declared = typeparam_declared_constraint(tp);
    capset_t capset = CAPSET_NONE;

    if(((constraint != NULL) && may_have_isect(constraint)) ||
      ((declared != NULL) && may_have_isect(declared)) ||
      (program_get_typeparam_canon(typeparam_root(unwrap_narrowed_typeparam(
        tp)), &capset) && (capset == CAPSET_NONE)))
      return true;
  }

  return false;
}

// The most types that guard_forced_typeargs looks at before it starts again
// with what it has found. An alias of an intersection can name another one
// twice, so the number of members can double with each alias.
#define FORCED_STEP_LIMIT 4096

// How deep guard_forced_typeargs goes into two types. The stack has to hold it
// when a program checks types on a scheduler thread.
#define FORCED_DEPTH_LIMIT 500

typedef struct forced_t
{
  ast_t** defs;
  size_t count;
  ast_t* params;
  ast_t* args;
  size_t nodes;
  size_t steps;
  size_t depth;
  // The types that were compared since `steps` was 0.
  type_pairs_t seen;
  // Whether to replace a type parameter only by another type parameter. That has
  // to come first. With A: K and X: (Box[K] & Box[A val]), K has to be the same
  // as A, and also the same as A val. If A val replaced K first, nothing would
  // say that A is a val.
  bool only_params;
  bool changed;
  guard_rel_t possible;
  pass_opt_t* opt;
} forced_t;

// The index in `f` of the type parameter that `type` is a plain reference to,
// or f->count.
static size_t forced_plain_ref(forced_t* f, ast_t* type)
{
  if(!is_plain_ref(type, f->opt))
    return f->count;

  ast_t* root = typeparam_root((ast_t*)ast_data(type));
  size_t i = 0;

  while((i < f->count) && (typeparam_root(f->defs[i]) != root))
    i++;

  return i;
}

ast_t* guard_forced_typearg(ast_t* def, ast_t* params, ast_t* args)
{
  int index = typeparam_root_index(params, typeparam_root(def));
  return (index >= 0) ? ast_childidx(args, index) : NULL;
}

// Count one more type. Returns whether there is work left.
static bool forced_step(forced_t* f)
{
  if(++f->steps > FORCED_STEP_LIMIT)
    f->possible = GUARD_REL_INDETERMINATE;

  return f->possible == GUARD_REL_YES;
}

// Whether `type` has a viewpoint or `this` in it. Its capability can depend on
// more than type arguments.
static bool forced_has_view(ast_t* type)
{
  if((ast_id(type) == TK_ARROW) || (ast_id(type) == TK_THISTYPE))
    return true;

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    if(forced_has_view(child))
      return true;
  }

  return false;
}

// Whether `type` is a class, an actor, a primitive or a struct. Two of these
// are only the same type if their type arguments are the same. That isn't so
// for a trait or an interface: one type can be two instantiations of it.
static bool forced_matches_args(ast_t* type)
{
  if(ast_id(type) != TK_NOMINAL)
    return false;

  switch(ast_id((ast_t*)ast_data(type)))
  {
    case TK_CLASS:
    case TK_ACTOR:
    case TK_PRIMITIVE:
    case TK_STRUCT:
      return true;

    default:
      return false;
  }
}

// Add the members of `type` to the union `out`, until there are at least two
// and more than `limit`. Returns false if one isn't a class, an actor, a
// primitive or a struct, or an intersection with one of these.
static bool add_class_choices(ast_t* type, size_t limit, ast_t* out)
{
  size_t count = ast_childcount(out);

  if((count > 1) && (count > limit))
    return true;

  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(!add_class_choices(child, limit, out))
          return false;
      }

      return true;

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);
      bool added = (unfolded != NULL) &&
        (ast_id(unfolded) != TK_TYPEALIASREF) &&
        add_class_choices(unfolded, limit, out);
      ast_free_unattached(unfolded);
      return added;
    }

    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(forced_matches_args(child))
        {
          ast_append(out, ast_dup(type));
          return true;
        }
      }

      return false;

    default:
      if(!forced_matches_args(type))
        return false;

      ast_append(out, ast_dup(type));
      return true;
  }
}

ast_t* guard_class_choices(ast_t* type, size_t limit)
{
  ast_t* out = ast_from(type, TK_UNIONTYPE);

  if(add_class_choices(type, limit, out) && (ast_childcount(out) > 1))
    return out;

  ast_free_unattached(out);
  return NULL;
}

bool guard_is_closed(ast_t* type)
{
  return !type_has_typeparamref(type) && !forced_has_view(type);
}

// Whether `type` has the type parameter `root` inside it, reached only through
// tuples and the type arguments of classes, actors, primitives and structs.
// Then the two can't be the same type. X can't be Box[X], but it can be the
// recursive type Box[(X | None)].
static bool forced_contains(ast_t* type, ast_t* root)
{
  ast_t* parts = NULL;

  if(ast_id(type) == TK_TUPLETYPE)
    parts = type;
  else if(forced_matches_args(type))
    parts = ast_childidx(type, 2);

  if(parts == NULL)
    return false;

  for(ast_t* part = ast_child(parts); part != NULL; part = ast_sibling(part))
  {
    if((ast_id(part) == TK_TYPEPARAMREF) ? names_root(part, root) :
      forced_contains(part, root))
      return true;
  }

  return false;
}

// Change `nodes`, the number of nodes that `type` is part of, to what it is
// when a type with `size` nodes replaces each reference to `root` in `type`.
static void forced_resize(ast_t* type, ast_t* root, size_t size, size_t* nodes)
{
  if((ast_id(type) == TK_TYPEPARAMREF) &&
    (typeparam_root((ast_t*)ast_data(type)) == root))
  {
    *nodes = (*nodes + size) - ast_nodecount(type);
    return;
  }

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
    forced_resize(child, root, size, nodes);
}

// f->defs[i] has to be the same as `type`. `type` names no solved type
// parameter.
static void forced_solve(forced_t* f, size_t i, ast_t* type)
{
  pass_opt_t* opt = f->opt;
  ast_t* def = f->defs[i];
  ast_t* root = typeparam_root(def);
  size_t size = ast_nodecount_bounded(type, GUARD_EXACT_LIMIT);
  size_t nodes = f->nodes + size;

  for(ast_t* arg = ast_child(f->args); arg != NULL; arg = ast_sibling(arg))
    forced_resize(arg, root, size, &nodes);

  // A type can name another type parameter twice, so the size can double with
  // each type parameter.
  if(nodes > GUARD_EXACT_LIMIT)
  {
    f->possible = GUARD_REL_INDETERMINATE;
    return;
  }

  f->nodes = nodes;

  BUILD(param, def,
    NODE(TK_TYPEPARAM,
      ID(ast_name(ast_child(def)))
      NONE
      NONE));
  ast_setdata(param, root);

  BUILD(params, def, NODE(TK_TYPEPARAMS));
  BUILD(args, def, NODE(TK_TYPEARGS));
  ast_append(params, ast_dup(param));
  ast_append(args, ast_dup(type));

  // The types that are already there can name this type parameter.
  for(ast_t* arg = ast_child(f->args); arg != NULL; arg = ast_sibling(arg))
  {
    if(names_root(arg, root))
    {
      ast_t* solved = reify(arg, params, args, opt, true);
      ast_replace(&arg, solved);
    }
  }

  ast_append(f->params, param);
  ast_append(f->args, ast_dup(type));
  ast_free_unattached(params);
  ast_free_unattached(args);
  f->changed = true;
}

static void forced_unify(forced_t* f, ast_t* a, ast_t* b);

// The types in the lists `a` and `b` have to be the same, one by one.
static void forced_unify_each(forced_t* f, ast_t* a, ast_t* b)
{
  ast_t* part_a = ast_child(a);
  ast_t* part_b = ast_child(b);

  while((part_a != NULL) && (part_b != NULL) &&
    (f->possible == GUARD_REL_YES))
  {
    forced_unify(f, part_a, part_b);
    part_a = ast_sibling(part_a);
    part_b = ast_sibling(part_b);
  }

  if((part_a == NULL) != (part_b == NULL))
    f->possible = GUARD_REL_NO;
}

// forced_unify for types that name no solved type parameter.
static void forced_unify_solved(forced_t* f, ast_t* a, ast_t* b)
{
  bool equal = false;

  // Two recursive aliases lead back to types that were compared before. An
  // alias that names another one twice leads to the same types twice.
  if(type_same_tree(a, b) || type_pairs_find(&f->seen, a, b, &equal))
    return;

  type_pairs_add(&f->seen, a, b, true);

  if((ast_id(a) == TK_TYPEALIASREF) || (ast_id(b) == TK_TYPEALIASREF))
  {
    ast_t* open_a = (ast_id(a) == TK_TYPEALIASREF) ? typealias_unfold(a) : a;
    ast_t* open_b = (ast_id(b) == TK_TYPEALIASREF) ? typealias_unfold(b) : b;

    if((open_a != NULL) && (open_b != NULL))
      forced_unify(f, open_a, open_b);

    if(open_a != a)
      ast_free_unattached(open_a);

    if(open_b != b)
      ast_free_unattached(open_b);

    return;
  }

  size_t index_a = forced_plain_ref(f, a);
  size_t index_b = forced_plain_ref(f, b);

  if((index_a < f->count) && (index_b < f->count))
  {
    if(index_a != index_b)
    {
      // A plain reference can have a `!` that changes nothing.
      ast_t* ref = typeparam_plain_ref(f->defs[index_b], f->opt);
      forced_solve(f, index_a, ref);
      ast_free_unattached(ref);
    }

    return;
  }

  if((index_a < f->count) || (index_b < f->count))
  {
    size_t index = (index_a < f->count) ? index_a : index_b;
    ast_t* type = (index_a < f->count) ? b : a;
    ast_t* root = typeparam_root(f->defs[index]);

    if(forced_contains(type, root))
      f->possible = GUARD_REL_NO;
    else if(!f->only_params && !forced_has_view(type) &&
      !names_root(type, root))
      forced_solve(f, index, type);

    return;
  }

  if((ast_id(a) == TK_TUPLETYPE) && (ast_id(b) == TK_TUPLETYPE))
  {
    forced_unify_each(f, a, b);
    return;
  }

  if(!forced_matches_args(a) || !forced_matches_args(b))
    return;

  if(ast_data(a) == ast_data(b))
    forced_unify_each(f, ast_childidx(a, 2), ast_childidx(b, 2));
  else
    f->possible = GUARD_REL_NO;
}

// `a` and `b` have to be the same type.
static void forced_unify(forced_t* f, ast_t* a, ast_t* b)
{
  if(!forced_step(f))
    return;

  if(f->depth == FORCED_DEPTH_LIMIT)
  {
    f->possible = GUARD_REL_INDETERMINATE;
    return;
  }

  f->depth++;
  ast_t* solved_a = guard_names_typeparam(a, f->params) ?
    reify(a, f->params, f->args, f->opt, true) : a;
  ast_t* solved_b = guard_names_typeparam(b, f->params) ?
    reify(b, f->params, f->args, f->opt, true) : b;
  forced_unify_solved(f, solved_a, solved_b);

  if(solved_a != a)
    ast_free_unattached(solved_a);

  if(solved_b != b)
    ast_free_unattached(solved_b);

  f->depth--;
}

// What the constraint of a type parameter says about its type argument.
typedef struct forced_members_t
{
  // References to the type parameters that it has to be the same as.
  ast_t* equal;
  // The classes, actors, primitives and structs that it has to be. It can have
  // another capability than one of these.
  ast_t* classes;
  astlist_t* seen;

  // The type parameter that this is for.
  ast_t* def;

  // The type parameter that `def` has to be the same as, or NULL.
  ast_t* same;

  // The type parameters that led to the type that the search is at.
  astlist_t* path;
} forced_members_t;

// The type parameters in `m->path` have to be the same as `m->def`. This leaves
// out the ones that are solved already, so that a long chain doesn't take all
// the steps.
static void forced_path_is_equal(forced_t* f, forced_members_t* m)
{
  for(astlist_t* p = m->path; p != NULL; p = astlist_next(p))
  {
    ast_t* def = astlist_data(p);
    ast_t* solved = guard_forced_typearg(def, f->params, f->args);
    size_t same = (solved != NULL) ? forced_plain_ref(f, solved) : f->count;

    if((same == f->count) ||
      ((f->defs[same] != m->def) && (f->defs[same] != m->same)))
      ast_append(m->equal, typeparam_plain_ref(def, f->opt));
  }
}

// Add what the constraint `type` says to `m`. A constructable type parameter
// needs a concrete type argument, and only that type satisfies it as a
// constraint (see case_typeparams_join_all). This leaves out the members of a
// union, because the type argument can be another member.
static void forced_members(forced_t* f, ast_t* type, forced_members_t* m)
{
  if(!forced_step(f))
    return;

  switch(ast_id(type))
  {
    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
        forced_members(f, child, m);
      return;

    case TK_NOMINAL:
      if(forced_matches_args(type))
        ast_append(m->classes, ast_dup(type));
      return;

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if((unfolded != NULL) && (ast_id(unfolded) != TK_TYPEALIASREF))
        forced_members(f, unfolded, m);

      ast_free_unattached(unfolded);
      return;
    }

    case TK_TYPEPARAMREF:
    {
      size_t i = forced_plain_ref(f, type);

      if(i == f->count)
        return;

      // The constraints lead back, so each type argument has to fit the other
      // ones. With D: A, E: D and B: (Box[A] & Box[E]), D has to be A.
      if((f->defs[i] == m->def) || (f->defs[i] == m->same))
      {
        forced_path_is_equal(f, m);
        return;
      }

      if(astlist_find(m->seen, f->defs[i]) != NULL)
        return;

      m->seen = astlist_push(m->seen, f->defs[i]);
      m->path = astlist_push(m->path, f->defs[i]);

      if(is_constructable(typeparam_root(f->defs[i])))
        ast_append(m->equal, typeparam_plain_ref(f->defs[i], f->opt));

      forced_members(f, ast_childidx(f->defs[i], 1), m);
      ast_t* solved = guard_forced_typearg(f->defs[i], f->params, f->args);

      // A cycle can go through a type parameter that this one has to be.
      size_t same = (solved != NULL) ? forced_plain_ref(f, solved) : f->count;

      if(same < f->count)
      {
        if((f->defs[same] == m->def) || (f->defs[same] == m->same))
          forced_path_is_equal(f, m);
        else if(astlist_find(m->seen, f->defs[same]) == NULL)
          forced_members(f, solved, m);
      }

      ast_t* popped;
      m->path = astlist_pop(m->path, &popped);
      return;
    }

    default: {}
  }
}

// Compare what the constraint of f->defs[i] says about its type argument.
static void forced_check_typeparam(forced_t* f, size_t i)
{
  pass_opt_t* opt = f->opt;
  ast_t* def = f->defs[i];
  BUILD(equal, def, NODE(TK_TYPEARGS));
  BUILD(classes, def, NODE(TK_TYPEARGS));
  ast_t* type = guard_forced_typearg(def, f->params, f->args);
  size_t same = (type != NULL) ? forced_plain_ref(f, type) : f->count;
  forced_members_t m = {equal, classes, astlist_push(NULL, def), def,
    (same < f->count) ? f->defs[same] : NULL, NULL};
  forced_members(f, ast_childidx(def, 1), &m);

  // If `def` has to be the same as another type parameter, the constraint of
  // that one counts too.
  if(m.same != NULL)
    forced_members(f, ast_childidx(m.same, 1), &m);
  else if(type != NULL)
    forced_members(f, type, &m);

  ast_t* self = typeparam_plain_ref(def, opt);

  for(ast_t* a = ast_child(equal);
    (a != NULL) && (f->possible == GUARD_REL_YES); a = ast_sibling(a))
    forced_unify(f, self, a);

  for(ast_t* a = ast_child(classes); a != NULL; a = ast_sibling(a))
  {
    for(ast_t* b = ast_sibling(a);
      (b != NULL) && (f->possible == GUARD_REL_YES); b = ast_sibling(b))
      forced_unify(f, a, b);
  }

  astlist_free(m.seen);
  ast_free_unattached(self);
  ast_free_unattached(equal);
  ast_free_unattached(classes);
}

guard_rel_t guard_forced_typeargs(ast_t** defs, size_t count, ast_t* params,
  ast_t* args, size_t* same_as, pass_opt_t* opt)
{
  forced_t f;
  memset(&f, 0, sizeof(f));
  f.defs = defs;
  f.count = count;
  f.params = params;
  f.args = args;
  f.only_params = true;
  f.possible = GUARD_REL_YES;
  f.opt = opt;
  bool done = false;

  // A round that solves nothing is the last one, or the next one has
  // `only_params` false.
  while(!done && (f.possible == GUARD_REL_YES))
  {
    f.changed = false;
    f.steps = 0;

    for(size_t i = 0; (i < count) && (f.possible == GUARD_REL_YES); i++)
      forced_check_typeparam(&f, i);

    type_pairs_free(&f.seen);
    memset(&f.seen, 0, sizeof(f.seen));

    done = !f.changed && !f.only_params;
    f.only_params = f.changed;
  }

  for(size_t i = 0; i < count; i++)
  {
    ast_t* type = guard_forced_typearg(defs[i], params, args);
    same_as[i] = (type != NULL) ? forced_plain_ref(&f, type) : count;
  }

  return f.possible;
}

// guard_component_excludes_bare, or guard_component_unsatisfiable if `bare` is
// NULL. `type` and `owner` are only for the second one.
static guard_rel_t check_component(ast_t* tp, ast_t* type, ast_t* owner,
  ast_t* pos, bare_search_t* bare, ast_t** undecided, pass_opt_t* opt)
{
  ast_t* root = typeparam_root(unwrap_narrowed_typeparam(tp));

  if(root == NULL)
    return GUARD_REL_NO;

  unfold_scope_begin();
  ast_vec_t scope;
  ast_vec_t worklist;
  ast_vec_t visited;
  ast_vec_init(&scope);
  ast_vec_init(&worklist);
  ast_vec_init(&visited);
  add_scope_tps(&scope, root, false);
  add_scope_tps(&scope, pos, true);

  if(owner != NULL)
    add_typeparams(&scope, typeparam_narrowing_store(owner));

  // The type of an expression isn't attached to the tree, so `pos` has nothing
  // around it. The frame has the code that is checked. The frames under it can be
  // for a caller's code, when a call needs the check of a default argument first.
  typecheck_frame_t* frame = opt->check.frame;

  if(frame != NULL)
  {
    add_scope_tps(&scope, frame->iftype_body, true);
    add_scope_tps(&scope, frame->method, false);
    add_scope_tps(&scope, frame->type, false);
  }

  ast_vec_push(&visited, root);
  ast_vec_push(&worklist, root);

  if(type != NULL)
    collect_forward_tps_in_type(type, &worklist, &visited);

  ast_t* bare_tp = (bare != NULL) ? root : NULL;
  bool possible = may_be_unsatisfiable(&scope);
  bool excluded = false;
  bool indet = false;

  for(size_t i = 0; possible && !excluded && (i < worklist.count); i++)
  {
    // In the class of a literal, the constraint has the method guard around the
    // literal, and typeparam_declared_constraint leaves that out.
    ast_t* cur = worklist.items[i];
    ast_t* own = ast_childidx(cur, 1);
    capset_t capset = CAPSET_NONE;
    excluded = (program_get_typeparam_canon(cur, &capset) &&
      (capset == CAPSET_NONE)) ||
      constraint_excludes_bare(own, bare_tp, bare, &indet, undecided, opt);
    collect_forward_tps_in_type(own, &worklist, &visited);

    for(size_t j = 0; !excluded && (j < scope.count); j++)
    {
      ast_t* other = scope.items[j];
      ast_t* other_root = typeparam_root(unwrap_narrowed_typeparam(other));
      ast_t* constraint = ast_childidx(other, 1);

      if(other_root == cur)
      {
        excluded = (typeparam_origin(other) != NULL) &&
          constraint_excludes_bare(constraint, bare_tp, bare, &indet, undecided,
            opt);
        collect_forward_tps_in_type(constraint, &worklist, &visited);
        continue;
      }

      if((other_root == NULL) || ast_vec_has(&visited, other_root))
        continue;

      ast_vec_t mentioned;
      ast_vec_t seen;
      ast_vec_init(&mentioned);
      ast_vec_init(&seen);
      collect_forward_tps_in_type(constraint, &mentioned, &seen);

      if(ast_vec_has(&seen, cur))
      {
        ast_vec_push(&visited, other_root);
        ast_vec_push(&worklist, other_root);
      }

      ast_vec_free(&mentioned);
      ast_vec_free(&seen);
    }
  }

  ast_vec_free(&scope);
  ast_vec_free(&worklist);
  ast_vec_free(&visited);
  unfold_scope_end();

  if(excluded)
    return GUARD_REL_YES;

  return indet ? GUARD_REL_INDETERMINATE : GUARD_REL_NO;
}

guard_rel_t guard_component_excludes_bare(ast_t* tp, ast_t* pos,
  bare_search_t* bare, ast_t** undecided, pass_opt_t* opt)
{
  return check_component(tp, NULL, NULL, pos, bare, undecided, opt);
}

guard_rel_t guard_component_unsatisfiable(ast_t* tp, ast_t* type,
  ast_t* owner, ast_t** undecided, pass_opt_t* opt)
{
  return check_component(tp, type, owner, owner, NULL, undecided, opt);
}

typeparam_domain_t guard_typeparam_domain(ast_t* tp, pass_opt_t* opt)
{
  ast_t* open = NULL;
  guard_rel_t unsat = check_component(tp, NULL, NULL, NULL, NULL, &open, opt);
  typeparam_domain_t satisfied = TYPEPARAM_ACTIVE;
  typecheck_frame_t* frame = opt->check.frame;

  if((unsat == GUARD_REL_YES) && (frame != NULL) &&
    (frame->iftype_body != NULL))
  {
    ast_t* body = frame->iftype_body;
    frame->iftype_body = NULL;
    open = NULL;
    unsat = check_component(tp, NULL, NULL, NULL, NULL, &open, opt);
    frame->iftype_body = body;
    satisfied = TYPEPARAM_DECLARED;
  }

  switch(unsat)
  {
    case GUARD_REL_YES: return TYPEPARAM_NONE;
    case GUARD_REL_NO: return satisfied;
    default: return TYPEPARAM_UNDECIDED;
  }
}

static capset_t guard_constraint_exact_capset_ctx(ast_t* tp,
  size_t* min_cycle_depth, exact_capset_ctx_t* ctx, capset_status_t* status,
  capset_t* out_exact_bits, capset_t* out_undecided_bits, bool witness_only,
  pass_opt_t* opt);

static capset_t resolve_declared_exact_capset(ast_t* root,
  size_t* min_cycle_depth, exact_capset_ctx_t* ctx, capset_status_t* status,
  pass_opt_t* opt)
{
  capset_t cached = CAPSET_NONE;
  *status = capset_status_decided();
  bool is_temp = typeparam_is_temporary(root);

  if(!is_temp && program_get_typeparam_canon(root, &cached))
  {
    *status = program_typeparam_canon_status(root);
    return cached;
  }

  size_t stack_d = exact_capset_ctx_stack_depth(ctx, root);

  if(stack_d < SIZE_MAX)
  {
    if((min_cycle_depth != NULL) && (stack_d < *min_cycle_depth))
      *min_cycle_depth = stack_d;

    ctx->stack_uses++;
    return CAPSET_ANY_STAR;
  }

  size_t memo_min = SIZE_MAX;

  if(exact_capset_ctx_get(ctx, root, &cached, status, &memo_min))
  {
    if(memo_min != SIZE_MAX)
      ctx->stack_uses++;

    if((min_cycle_depth != NULL) && (memo_min < *min_cycle_depth))
      *min_cycle_depth = memo_min;

    return cached;
  }

  if(exact_capset_ctx_over_limit(ctx))
  {
    if(min_cycle_depth != NULL)
      *min_cycle_depth = 0;

    *status = capset_status_undecided();
    return CAPSET_ANY_STAR;
  }

  size_t my_depth = (ctx != NULL) ? ctx->tp_stack.count : 0;
  size_t sub_min = SIZE_MAX;

  // Count the steps for `root` by themselves. An answer that is already known
  // takes no steps, so with one count for all, the order of the type parameters
  // could decide which of them goes over the limit.
  size_t steps = 0;
  size_t stack_uses = 0;
  bool repeated = false;

  if(ctx != NULL)
  {
    repeated = ast_vec_has(&ctx->solved, root);

    // Without this search, ponyc can't tell which capabilities `root` can have.
    // The search that needs `root` can go on, with all of them as possible.
    if(repeated && (ctx->repeated_steps > REPEATED_WORK_LIMIT))
    {
      if(min_cycle_depth != NULL)
        *min_cycle_depth = 0;

      ctx->stack_uses++;
      *status = capset_status_undecided();
      return CAPSET_ANY_STAR;
    }

    if(!repeated)
      ast_vec_push(&ctx->solved, root);

    steps = ctx->steps;
    ctx->steps = 0;
    stack_uses = ctx->stack_uses;
  }

  cached = guard_constraint_exact_capset_ctx(root, &sub_min, ctx, status,
    NULL, NULL, false, opt);
  bool over_limit = exact_capset_ctx_over_limit(ctx);

  if(ctx != NULL)
  {
    if(repeated)
      ctx->repeated_steps += ctx->steps;

    ctx->steps = steps;

    // `root` goes over the limit wherever it's needed, so this is the answer.
    if(over_limit && (ctx->stack_uses == stack_uses) && !subtype_work_spent())
    {
      over_limit = false;
      sub_min = SIZE_MAX;
    }
  }

  if(!over_limit)
  {
    if(sub_min == SIZE_MAX)
    {
      if(!is_temp && (ctx != NULL) && ctx->cache_deps)
        program_set_typeparam_canon(root, cached, *status);
      else
        exact_capset_ctx_put(ctx, root, cached, *status, SIZE_MAX, 0);
    } else if(sub_min >= my_depth) {
      // Any cycle closed at or below `root`, so `cached` does not depend on
      // ancestors above `root`.
      exact_capset_ctx_put(ctx, root, cached, *status, SIZE_MAX, 0);
    } else {
      // Depends on an ancestor above `root` (depth < `my_depth`); valid only
      // while the current ancestor prefix stays on `ctx->tp_stack`.
      exact_capset_ctx_put(ctx, root, cached, *status, sub_min, my_depth);
    }
  } else {
    sub_min = 0;

    // Keep an answer that's over the limit as one that depends on all type
    // parameters above `root`. Only the ones below the same type parameters use
    // it then, and they don't have to search for it again.
    if((ctx != NULL) && !subtype_work_spent())
      exact_capset_ctx_put(ctx, root, cached, *status, 0, my_depth);
  }

  if((sub_min < my_depth) && (min_cycle_depth != NULL) &&
    (sub_min < *min_cycle_depth))
    *min_cycle_depth = sub_min;

  return cached;
}

// Whether no type argument can satisfy the constraint of `start_tp`, or of a
// type parameter that it depends on. Sets `out_indet` if it can't tell.
static bool forward_graph_has_unsat(ast_t* start_tp, size_t* min_cycle_depth,
  exact_capset_ctx_t* ctx, conj_search_t* shared_unfiltered, bool* out_indet,
  pass_opt_t* opt)
{
  ast_vec_t worklist;
  ast_vec_t visited;
  ast_vec_init(&worklist);
  ast_vec_init(&visited);

  ast_vec_push(&visited, start_tp);
  ast_vec_push(&worklist, start_tp);

  bool found_unsat = false;
  size_t idx = 0;

  while(!found_unsat && (idx < worklist.count))
  {
    ast_t* cur = worklist.items[idx++];
    capset_t cached = CAPSET_NONE;

    if(!typeparam_is_temporary(cur) &&
      program_get_typeparam_canon(cur, &cached))
    {
      if(cached == CAPSET_NONE)
      {
        found_unsat = true;
        break;
      }

      if(program_typeparam_canon_status(cur).sat_undecided)
        *out_indet = true;

      continue;
    }

    if(cur != start_tp)
    {
      capset_status_t status;
      capset_t sub_cs = resolve_declared_exact_capset(cur, min_cycle_depth,
        ctx, &status, opt);

      if(sub_cs == CAPSET_NONE)
      {
        found_unsat = true;
        break;
      }

      if(status.sat_undecided)
        *out_indet = true;

      continue;
    }

    ast_t* decl = guard_capset_tp_constraint(cur);

    if((decl == NULL) || (ast_id(decl) == TK_NONE) ||
      is_own_constraint(decl, cur))
      continue;

    bool unsat = false;
    bool indet = false;

    if(shared_unfiltered != NULL)
    {
      unsat = conjunction_unsatisfiable(decl, false, NULL, false,
        shared_unfiltered, &indet, opt);
    } else {
      unsat = constraint_unsatisfiable_ex(decl, true, min_cycle_depth, ctx,
        NULL, NULL, &indet, NULL, opt);
    }

    if(indet)
      *out_indet = true;

    if(unsat)
    {
      found_unsat = true;
      break;
    }

    collect_forward_tps_in_type(decl, &worklist, &visited);
  }

  ast_vec_free(&worklist);
  ast_vec_free(&visited);
  return found_unsat;
}

static bool is_pure_unmodified_cycle_rec(ast_t* type,
  const alias_visit_t* tp_visit, ast_vec_t* verified_tps,
  alias_memo_t** seen_aliases, bool* saw_cycle)
{
  if(type == NULL)
    return false;

  switch(ast_id(type))
  {
    case TK_ISECTTYPE:
    {
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(!is_pure_unmodified_cycle_rec(child, tp_visit, verified_tps,
          seen_aliases, saw_cycle))
          return false;
      }

      return true;
    }

    case TK_TYPEALIASREF:
    {
      if((ast_id(ast_childidx(type, 2)) != TK_NONE) ||
        (ast_id(ast_childidx(type, 3)) != TK_NONE))
        return false;

      const void* ignored;

      if(alias_memo_get(*seen_aliases, type, &ignored))
        return true;

      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return false;

      alias_memo_add(seen_aliases, type, NULL);
      bool ok = is_pure_unmodified_cycle_rec(unfolded, tp_visit, verified_tps,
        seen_aliases, saw_cycle);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_TYPEPARAMREF:
    {
      if(!cap_series_empty(type) || (type_eph(type) != TK_NONE))
        return false;

      ast_t* root = guard_capset_tp_target((ast_t*)ast_data(type));

      if(root == NULL)
        return false;

      if(alias_visit_has(tp_visit, root))
      {
        *saw_cycle = true;
        return true;
      }

      if(ast_vec_has(verified_tps, root))
      {
        *saw_cycle = true;
        return true;
      }

      ast_t* decl = guard_capset_tp_constraint(root);

      if((decl == NULL) || (ast_id(decl) == TK_NONE) ||
        is_own_constraint(decl, root))
        return false;

      alias_visit_t next = { root, tp_visit };

      if(!is_pure_unmodified_cycle_rec(decl, &next, verified_tps, seen_aliases,
        saw_cycle))
        return false;

      ast_vec_push(verified_tps, root);
      return true;
    }

    default:
      return false;
  }
}

static bool is_pure_unmodified_cycle(ast_t* tp, ast_t* constraint)
{
  alias_memo_t* seen_aliases = NULL;
  ast_vec_t verified_tps;
  ast_vec_init(&verified_tps);
  alias_visit_t root_visit = { tp, NULL };
  bool saw_cycle = false;
  bool ok = is_pure_unmodified_cycle_rec(constraint, &root_visit,
    &verified_tps, &seen_aliases, &saw_cycle);
  ast_vec_free(&verified_tps);
  alias_memo_free(seen_aliases);
  return ok && saw_cycle;
}

static capset_t guard_constraint_exact_capset_ctx(ast_t* tp,
  size_t* min_cycle_depth, exact_capset_ctx_t* ctx, capset_status_t* status,
  capset_t* out_exact_bits, capset_t* out_undecided_bits, bool witness_only,
  pass_opt_t* opt)
{
  *status = capset_status_decided();

  if(out_exact_bits != NULL)
    *out_exact_bits = CAPSET_ANY;

  if(out_undecided_bits != NULL)
    *out_undecided_bits = CAPSET_NONE;

  if(tp == NULL)
    return CAPSET_ANY;

  tp = guard_capset_tp_target(tp);

  if(tp == NULL)
    return CAPSET_ANY;

  if((ctx != NULL) && !conj_step(&ctx->steps))
  {
    if(min_cycle_depth != NULL)
      *min_cycle_depth = 0;

    *status = capset_status_undecided();

    if(out_exact_bits != NULL)
      *out_exact_bits = CAPSET_NONE;

    if(out_undecided_bits != NULL)
      *out_undecided_bits = CAPSET_ANY_STAR;

    return CAPSET_ANY_STAR;
  }

  ast_t* constraint = guard_capset_tp_constraint(tp);

  if((constraint == NULL) || (ast_id(constraint) == TK_NONE) ||
    is_own_constraint(constraint, tp))
    return CAPSET_ANY;

  capset_t exact = CAPSET_NONE;
  bool pushed_stack = false;
  bool init_unfiltered = false;
  bool graph_indet = false;
  bool sat_undecided = false;
  capset_t undecided = CAPSET_NONE;
  unrefuted_vec_t unrefuted;
  conj_search_t unfiltered;
  refute_cycle_t outside;

  if(is_pure_unmodified_cycle(tp, constraint))
  {
    exact = CAPSET_ANY;
    goto done;
  }

  if((ast_id(constraint) == TK_NOMINAL) && !is_bare_nominal(constraint) &&
    !cap_series_ends_in_view(constraint))
  {
    ast_t* typeargs = ast_childidx(constraint, 2);
    bool unsat = false;
    bool nominal_graph_indet = false;

    if((typeargs != NULL) && (ast_id(typeargs) != TK_NONE) &&
      type_has_typeparamref(typeargs))
    {
      if(ctx != NULL)
        ast_vec_push(&ctx->tp_stack, tp);

      unsat = forward_graph_has_unsat(tp, min_cycle_depth, ctx, NULL,
        &nominal_graph_indet, opt);
      exact_capset_ctx_pop(ctx);
    }

    if(unsat)
    {
      exact = CAPSET_NONE;
      goto done;
    }

    if(exact_capset_ctx_over_limit(ctx))
    {
      if(min_cycle_depth != NULL)
        *min_cycle_depth = 0;

      *status = capset_status_undecided();
      exact = CAPSET_NONE;
      undecided = CAPSET_ANY_STAR;
      sat_undecided = true;
      goto done;
    }

    cap_member_t members[CAP_MEMBERS_MAX];
    int n = cap_members(type_cap(constraint), type_eph(constraint), members);

    if(n > 0)
    {
      for(int i = 0; i < n; i++)
        exact |= capset_of(members[i].cap, members[i].eph);

      sat_undecided = nominal_graph_indet;
      goto done;
    }
  }

  if(ctx != NULL)
  {
    ast_vec_push(&ctx->tp_stack, tp);
    pushed_stack = true;
  }

  unrefuted_init(&unrefuted);
  outside = refute_from_outside(&unrefuted);

  conj_search_init(&unfiltered, REFUTE_CAP_CONSTRAINT, &outside);
  unfiltered.declared_only = true;
  unfiltered.min_cycle_depth = min_cycle_depth;
  conj_search_attach_exact_ctx(&unfiltered, ctx);
  init_unfiltered = true;

  if(forward_graph_has_unsat(tp, min_cycle_depth, ctx, &unfiltered,
    &graph_indet, opt))
  {
    exact = CAPSET_NONE;
    goto done;
  }

  if(exact_capset_ctx_over_limit(ctx))
  {
    if(min_cycle_depth != NULL)
      *min_cycle_depth = 0;

    *status = capset_status_undecided();
    exact = CAPSET_NONE;
    undecided = CAPSET_ANY_STAR;
    sat_undecided = true;
    goto done;
  }

  if(is_plain_typeparamref(constraint))
  {
    ast_t* target_root = guard_capset_tp_target((ast_t*)ast_data(constraint));
    bool target_temp = (target_root != NULL) &&
      typeparam_is_temporary(target_root);
    capset_t cached = CAPSET_NONE;
    capset_status_t target_status = capset_status_decided();
    size_t memo_min = SIZE_MAX;
    bool known = false;

    if((target_root != NULL) && !target_temp &&
      program_get_typeparam_canon(target_root, &cached))
    {
      target_status = program_typeparam_canon_status(target_root);
      known = true;
    } else if(target_root != NULL) {
      known = exact_capset_ctx_get(ctx, target_root, &cached, &target_status,
        &memo_min);
    }

    if(known && ((out_exact_bits == NULL) ||
      capset_status_is_decided(target_status)))
    {
      if((min_cycle_depth != NULL) && (memo_min < *min_cycle_depth))
        *min_cycle_depth = memo_min;

      *status = target_status;
      exact = cached;
      goto done;
    }
  }

  sat_undecided = graph_indet;

  {
    token_id caps[CAP_SPLIT_MAX];
    token_id ephs[CAP_SPLIT_MAX];
    int count = 0;
    bool complete = guard_possible_caps_ex(constraint, caps, ephs, &count, true,
      min_cycle_depth, ctx, NULL, opt);

    if(exact_capset_ctx_over_limit(ctx))
    {
      if(min_cycle_depth != NULL)
        *min_cycle_depth = 0;

      *status = capset_status_undecided();
      exact = CAPSET_NONE;
      undecided = CAPSET_ANY_STAR;
    } else if(complete && (count == 0)) {
      exact = CAPSET_NONE;
    } else if(complete && (count == 1)) {
      exact = capset_of(caps[0], ephs[0]);
    } else {
      cap_member_t all_members[CAP_MEMBERS_MAX];
      int all_count = complete ? count :
        capset_members(CAPSET_ANY_STAR, all_members);

      for(int i = 0; i < all_count; i++)
      {
        token_id cc = complete ? caps[i] : all_members[i].cap;
        token_id ce = complete ? ephs[i] : all_members[i].eph;
        capset_t bit = capset_of(cc, ce);

        if((bit == CAPSET_NONE) || (((exact | undecided) & bit) != 0))
          continue;

        conj_search_t search;
        conj_search_init(&search, REFUTE_CAP_CONSTRAINT, &outside);
        search.cap_filter = bit;
        search.cap_filter_all_elems = false;
        search.declared_only = true;
        search.min_cycle_depth = min_cycle_depth;
        search.unfiltered = &unfiltered;
        conj_search_attach_exact_ctx(&search, ctx);

        bool indet = false;

        if(!conjunction_unsatisfiable(constraint, false, NULL, false, &search,
          &indet, opt))
        {
          if(indet)
            undecided |= bit;
          else
            exact |= bit;
        }

        conj_search_free(&search);

        if(witness_only && (exact != CAPSET_NONE))
          break;
      }
    }
  }

done:
  if(out_exact_bits != NULL)
    *out_exact_bits = exact;

  if(out_undecided_bits != NULL)
    *out_undecided_bits = undecided;

  // Without a capability that is possible, no type argument is, whatever the
  // rest of the graph allows.
  if((undecided != CAPSET_NONE) || (sat_undecided && (exact != CAPSET_NONE)))
  {
    if(min_cycle_depth != NULL)
      *min_cycle_depth = 0;

    status->open = undecided;

    if(sat_undecided || (exact == CAPSET_NONE))
      status->sat_undecided = true;

    // With two capabilities that a type argument can have, there is no single
    // one, whatever the undecided ones are. With one, no other can be the only
    // one.
    if((exact & (capset_t)(exact - 1)) == 0)
      status->maybe_only = (exact != CAPSET_NONE) ? exact : undecided;

    exact = CAPSET_ANY_STAR;
  }

  if(init_unfiltered)
  {
    conj_search_free(&unfiltered);
    unrefuted_free(&unrefuted);
  }

  if(pushed_stack)
    exact_capset_ctx_pop(ctx);

  return exact;
}

static __pony_thread_local unsigned capset_solve_depth = 0;

bool guard_in_capset_solve(void)
{
  return capset_solve_depth > 0;
}

static void guard_tp_capset_bounds_ex(ast_t* tp, bool witness_only,
  capset_t* out_certain, capset_t* out_possible, bool* out_sat_indet,
  pass_opt_t* opt)
{
  *out_certain = CAPSET_ANY;
  *out_possible = CAPSET_ANY;
  *out_sat_indet = false;

  if(tp == NULL)
    return;

  ast_t* target = guard_capset_tp_target(tp);

  if(target == NULL)
    return;

  capset_t cached = CAPSET_NONE;

  if(!typeparam_is_temporary(target) &&
    program_get_typeparam_canon(target, &cached) &&
    capset_status_is_decided(program_typeparam_canon_status(target)))
  {
    *out_certain = cached;
    *out_possible = cached;
    return;
  }

  if(capset_solve_depth > 0)
  {
    *out_certain = CAPSET_NONE;
    *out_possible = CAPSET_ANY_STAR;
    *out_sat_indet = true;
    return;
  }

  bool saved_undecided = (opt != NULL) ? opt->check.undecided_caps : false;
  unfold_scope_begin();
  exact_capset_ctx_t ctx;
  exact_capset_ctx_init(&ctx, false);
  size_t min_cycle_depth = SIZE_MAX;
  capset_status_t status = capset_status_decided();
  capset_t exact_bits = CAPSET_NONE;
  capset_t undecided_bits = CAPSET_NONE;
  capset_solve_depth++;
  guard_constraint_exact_capset_ctx(target, &min_cycle_depth, &ctx, &status,
    &exact_bits, &undecided_bits, witness_only, opt);
  capset_solve_depth--;
  exact_capset_ctx_free(&ctx);
  unfold_scope_end();

  if(opt != NULL)
    opt->check.undecided_caps = saved_undecided;

  *out_certain = exact_bits;
  *out_possible = exact_bits | undecided_bits;
  *out_sat_indet = status.sat_undecided;
}

void guard_constraint_capset_bounds(ast_t* tp, capset_t* out_certain,
  capset_t* out_possible, bool* out_sat_indet, pass_opt_t* opt)
{
  guard_tp_capset_bounds_ex(tp, false, out_certain, out_possible,
    out_sat_indet, opt);
}

guard_rel_t guard_constraint_capset_unsat(ast_t* tp, pass_opt_t* opt)
{
  if(tp != NULL)
  {
    ast_t* target = guard_capset_tp_target(tp);
    capset_t cached = CAPSET_NONE;

    if((target != NULL) && !typeparam_is_temporary(target) &&
      program_get_typeparam_canon(target, &cached))
    {
      if(program_typeparam_canon_status(target).sat_undecided)
        return GUARD_REL_INDETERMINATE;

      return (cached == CAPSET_NONE) ? GUARD_REL_YES : GUARD_REL_NO;
    }
  }

  capset_t certain = CAPSET_NONE;
  capset_t possible = CAPSET_NONE;
  bool sat_indet = false;
  guard_tp_capset_bounds_ex(tp, true, &certain, &possible, &sat_indet, opt);

  if(possible == CAPSET_NONE)
    return GUARD_REL_YES;

  if(sat_indet || (certain == CAPSET_NONE))
    return GUARD_REL_INDETERMINATE;

  return GUARD_REL_NO;
}

capset_t guard_constraint_exact_capset(ast_t* tp, pass_opt_t* opt,
  bool cache_deps, capset_status_t* status)
{
  unfold_scope_begin();
  exact_capset_ctx_t ctx;
  exact_capset_ctx_init(&ctx, cache_deps);
  size_t min_cycle_depth = SIZE_MAX;
  capset_solve_depth++;
  capset_t exact = guard_constraint_exact_capset_ctx(tp, &min_cycle_depth,
    &ctx, status, NULL, NULL, false, opt);
  capset_solve_depth--;

  if((opt != NULL) && (status->maybe_only != CAPSET_NONE))
    opt->check.undecided_caps = true;

  exact_capset_ctx_free(&ctx);
  unfold_scope_end();
  return exact;
}

static ast_t* make_temp_read_typeparam(ast_t* scope, const char* name,
  pass_opt_t* opt)
{
  // Prefer concrete `String #read` so subtype and viewpoint checks treat the
  // placeholder as an inhabited concrete `#read` type.
  ast_t* constraint = typearg_builtin("String", scope, opt);

  if((constraint != NULL) && (ast_id((ast_t*)ast_data(constraint)) != TK_CLASS))
  {
    ast_free_unattached(constraint);
    constraint = NULL;
  }

  if(constraint == NULL)
    constraint = typearg_builtin("Any", scope, opt);

  if(constraint == NULL)
    return NULL;

  ast_setid(ast_childidx(constraint, 3), TK_CAP_READ);

  BUILD(param, scope,
    NODE(TK_TYPEPARAM,
      ID(name)
      TREE(constraint)
      NONE));

  ast_setdata(param, param);
  return param;
}

void guard_this_pool_init(guard_this_pool_t* pool, ast_t* scope)
{
  pony_assert(scope != NULL);
  pool->scope = scope;
  pool->params = NULL;
  pool->temp_entered = false;
}

void guard_this_pool_destroy(guard_this_pool_t* pool)
{
  if(pool->temp_entered)
  {
    subtype_temp_typeparam_leave();
    pool->temp_entered = false;
  }

  ast_free_unattached(pool->params);
  pool->params = NULL;
}

static void ensure_pool_temp_entered(guard_this_pool_t* pool)
{
  if(!pool->temp_entered)
  {
    subtype_temp_typeparam_enter();
    pool->temp_entered = true;
  }
}

static ast_t* alloc_pool_this_param(guard_this_pool_t* pool, pass_opt_t* opt)
{
  ensure_pool_temp_entered(pool);

  if(pool->params == NULL)
    pool->params = ast_from(pool->scope, TK_TYPEPARAMS);

  size_t idx = ast_childcount(pool->params);
  char buf[32];
  snprintf(buf, sizeof(buf), "$this$%zu", idx);
  ast_t* param = make_temp_read_typeparam(pool->scope, buf, opt);

  if(param == NULL)
    return NULL;

  ast_append(pool->params, param);
  return param;
}

static bool ensure_pool_slots(guard_this_pool_t* pool, size_t count,
  pass_opt_t* opt)
{
  size_t have = (pool->params != NULL) ? ast_childcount(pool->params) : 0;

  while(have < count)
  {
    if(alloc_pool_this_param(pool, opt) == NULL)
      return false;

    have++;
  }

  return true;
}

typedef enum
{
  THIS_IDENT_PARAM,
  THIS_IDENT_OWN
} this_ident_kind_t;

typedef enum
{
  THIS_LEFT_NONE,
  THIS_LEFT_OWN,
  THIS_LEFT_PARAM
} this_left_kind_t;

typedef struct this_ident_t
{
  this_ident_kind_t kind;
  ast_t* param;
} this_ident_t;

#define THIS_IDENT_INLINE 16

typedef struct this_ident_list_t
{
  this_ident_t inline_items[THIS_IDENT_INLINE];
  this_ident_t* items;
  size_t count;
  size_t cap;
  ast_t* pool_params;
  ast_t* collapse_params;
} this_ident_list_t;

static void this_ident_list_init(this_ident_list_t* list, ast_t* pool_params,
  ast_t* collapse_params)
{
  list->items = list->inline_items;
  list->count = 0;
  list->cap = THIS_IDENT_INLINE;
  list->pool_params = pool_params;
  list->collapse_params = collapse_params;
}

static void this_ident_list_destroy(this_ident_list_t* list)
{
  if(list->items != list->inline_items)
    ponyint_pool_free_size(list->cap * sizeof(this_ident_t), list->items);
}

static void this_ident_list_add(this_ident_list_t* list,
  this_ident_kind_t kind, ast_t* param)
{
  for(size_t i = 0; i < list->count; i++)
  {
    if((list->items[i].kind == kind) && (list->items[i].param == param))
      return;
  }

  if(list->count == list->cap)
  {
    size_t new_cap = list->cap * 2;
    this_ident_t* next = (this_ident_t*)ponyint_pool_alloc_size(
      new_cap * sizeof(this_ident_t));
    memcpy(next, list->items, list->count * sizeof(this_ident_t));

    if(list->items != list->inline_items)
      ponyint_pool_free_size(list->cap * sizeof(this_ident_t), list->items);

    list->items = next;
    list->cap = new_cap;
  }

  list->items[list->count].kind = kind;
  list->items[list->count].param = param;
  list->count++;
}

static bool pool_contains_param(ast_t* pool_params, ast_t* def)
{
  if((pool_params == NULL) || (def == NULL))
    return false;

  for(ast_t* p = ast_child(pool_params); p != NULL; p = ast_sibling(p))
  {
    if(p == def)
      return true;
  }

  return false;
}

bool guard_typeargs_same(ast_t* a, ast_t* b)
{
  return (a == b) || ((a != NULL) && (b != NULL) && type_written_same(a, b));
}

bool guard_this_pool_typeargs_limited(const guard_this_pool_t* pool,
  ast_t* typeargs)
{
  if((typeargs == NULL) || (ast_id(typeargs) != TK_TYPEARGS))
    return false;

  for(ast_t* arg = ast_child(typeargs); arg != NULL; arg = ast_sibling(arg))
  {
    if((ast_id(arg) != TK_TYPEPARAMREF) ||
      ((pool != NULL) &&
        pool_contains_param(pool->params, (ast_t*)ast_data(arg))))
      return true;
  }

  return false;
}

static bool is_temp_this_param(ast_t* pool_params, ast_t* collapse_params,
  ast_t* def)
{
  return pool_contains_param(pool_params, def) ||
    pool_contains_param(collapse_params, def);
}

static this_left_kind_t plain_this_left_kind(ast_t* left, ast_t* pool_params,
  ast_t* collapse_params)
{
  if(ast_id(left) == TK_THISTYPE)
  {
    pony_assert(!ast_checkflag(left, AST_FLAG_ENCLOSING_THIS));
    return THIS_LEFT_OWN;
  }

  if((ast_id(left) == TK_TYPEPARAMREF) && is_plain_typeparamref(left) &&
    is_temp_this_param(pool_params, collapse_params, (ast_t*)ast_data(left)))
    return THIS_LEFT_PARAM;

  return THIS_LEFT_NONE;
}

static bool same_this_left(ast_t* a, ast_t* b, ast_t* pool_params,
  ast_t* collapse_params)
{
  this_left_kind_t ka = plain_this_left_kind(a, pool_params, collapse_params);
  this_left_kind_t kb = plain_this_left_kind(b, pool_params, collapse_params);

  if((ka == THIS_LEFT_NONE) || (ka != kb))
    return false;

  return (ka != THIS_LEFT_PARAM) || (ast_data(a) == ast_data(b));
}

static bool is_plain_this_arrow(ast_t* ast, ast_t* pool_params,
  ast_t* collapse_params)
{
  return (ast_id(ast) == TK_ARROW) && arrow_mods_empty(ast) &&
    (ast_arrow_view_ctx(ast) == NULL) &&
    (plain_this_left_kind(ast_child(ast), pool_params, collapse_params) !=
      THIS_LEFT_NONE);
}

typedef struct collapse_memo_t
{
  this_left_kind_t kind[3];
  ast_t* param[3];
  ast_t* u;
  ast_t* v;
  struct collapse_memo_t* next;
} collapse_memo_t;

typedef struct collapse_arrows_ctx_t
{
  guard_this_pool_t* pool;
  ast_t* collapse_params;
  collapse_memo_t* memo;
  pass_opt_t* opt;
} collapse_arrows_ctx_t;

static ast_t* alloc_collapse_param(collapse_arrows_ctx_t* ctx)
{
  ensure_pool_temp_entered(ctx->pool);

  if(ctx->collapse_params == NULL)
    ctx->collapse_params = ast_from(ctx->pool->scope, TK_TYPEPARAMS);

  size_t idx = ast_childcount(ctx->collapse_params);
  char buf[32];
  snprintf(buf, sizeof(buf), "$this_c$%zu", idx);
  ast_t* param = make_temp_read_typeparam(ctx->pool->scope, buf, ctx->opt);

  if(param == NULL)
    return NULL;

  ast_append(ctx->collapse_params, param);
  return param;
}

static bool lookup_or_alloc_collapse_pair(collapse_arrows_ctx_t* ctx,
  ast_t* l1, ast_t* l2, ast_t* l3, ast_t** out_u, ast_t** out_v)
{
  ast_t* ls[3] = {l1, l2, l3};
  this_left_kind_t ks[3];
  ast_t* ps[3];

  for(int i = 0; i < 3; i++)
  {
    ks[i] = plain_this_left_kind(ls[i], ctx->pool->params,
      ctx->collapse_params);
    ps[i] = (ks[i] == THIS_LEFT_PARAM) ? (ast_t*)ast_data(ls[i]) : NULL;
  }

  for(collapse_memo_t* m = ctx->memo; m != NULL; m = m->next)
  {
    if((m->kind[0] == ks[0]) && (m->param[0] == ps[0]) &&
      (m->kind[1] == ks[1]) && (m->param[1] == ps[1]) &&
      (m->kind[2] == ks[2]) && (m->param[2] == ps[2]))
    {
      *out_u = m->u;
      *out_v = m->v;
      return true;
    }
  }

  ast_t* u = alloc_collapse_param(ctx);
  ast_t* v = (u != NULL) ? alloc_collapse_param(ctx) : NULL;

  if(v == NULL)
    return false;

  collapse_memo_t* entry = POOL_ALLOC(collapse_memo_t);
  memcpy(entry->kind, ks, sizeof(ks));
  memcpy(entry->param, ps, sizeof(ps));
  entry->u = u;
  entry->v = v;
  entry->next = ctx->memo;
  ctx->memo = entry;

  *out_u = u;
  *out_v = v;
  return true;
}

static void collapse_nested_this_arrows(ast_t** astp,
  collapse_arrows_ctx_t* ctx);

static void collapse_nested_this_arrows_ctx(ast_t** typep, void* env)
{
  collapse_nested_this_arrows(typep, (collapse_arrows_ctx_t*)env);
}

static void collapse_nested_this_arrows(ast_t** astp,
  collapse_arrows_ctx_t* ctx)
{
  ast_t* ast = *astp;

  if(ast == NULL)
    return;

  if(ast_id(ast) == TK_ARROW)
    viewpoint_ctx_each_type(ast, collapse_nested_this_arrows_ctx, ctx);

  for(ast_t* c = ast_child(ast); c != NULL; c = ast_sibling(c))
  {
    if(ast_id(c) == TK_VIEWCTX)
      continue;

    collapse_nested_this_arrows(&c, ctx);
  }

  while(is_plain_this_arrow(*astp, ctx->pool->params, ctx->collapse_params))
  {
    AST_GET_CHILDREN(*astp, l1, mid);

    if(!is_plain_this_arrow(mid, ctx->pool->params, ctx->collapse_params))
      break;

    AST_GET_CHILDREN(mid, l2, inner);

    if(same_this_left(l1, l2, ctx->pool->params, ctx->collapse_params))
    {
      ast_replace(astp, ast_dup(mid));
      continue;
    }

    if(!is_plain_this_arrow(inner, ctx->pool->params, ctx->collapse_params))
      break;

    AST_GET_CHILDREN(inner, l3, rhs);

    // {ref, val, box} generates the 4-element monoid
    // {ref, val, box, val o box}, so any length-3 chain has the same
    // composite viewpoints as a fresh length-2 pair (conservatively dropping
    // correlation with separate occurrences of l1/l2/l3).
    ast_t* u = NULL;
    ast_t* v = NULL;

    if(!lookup_or_alloc_collapse_pair(ctx, l1, l2, l3, &u, &v))
      break;

    ast_t* u_ref = typeparam_plain_ref(u, ctx->opt);
    ast_t* v_ref = typeparam_plain_ref(v, ctx->opt);
    ast_replace(&l1, u_ref);
    ast_replace(&l2, v_ref);
    ast_replace(&inner, ast_dup(rhs));
  }
}

typedef struct mentions_this_ctx_t
{
  ast_t* pool_params;
  astlist_t** seen;
  bool found;
} mentions_this_ctx_t;

static ast_t* enclosing_owner_root(ast_t* cur);

static bool owner_mentions_this(ast_t* owner, ast_t* pool_params,
  astlist_t** seen);

static bool ast_mentions_this_or_pool(ast_t* ast, ast_t* pool_params,
  astlist_t** seen);

static void ast_mentions_this_or_pool_cb(ast_t** typep, void* env)
{
  mentions_this_ctx_t* s = (mentions_this_ctx_t*)env;

  if(!s->found && ast_mentions_this_or_pool(*typep, s->pool_params, s->seen))
    s->found = true;
}

static bool typeparam_mentions_this_or_pool(ast_t* def, ast_t* pool_params,
  astlist_t** seen)
{
  if((def == NULL) || (astlist_find(*seen, def) != NULL))
    return false;

  *seen = astlist_push(*seen, def);

  if(ast_mentions_this_or_pool(ast_childidx(def, 1), pool_params, seen))
    return true;

  ast_t* root = typeparam_root(def);

  if((root != NULL) && (root != def) &&
    typeparam_mentions_this_or_pool(root, pool_params, seen))
    return true;

  for(ast_t* cur = def; typeparam_parent(cur) != NULL;
    cur = typeparam_parent(cur))
  {
    ast_t* owner = enclosing_owner_root(cur);

    if((owner != NULL) && owner_mentions_this(owner, pool_params, seen))
      return true;
  }

  return false;
}

static bool ast_mentions_this_or_pool(ast_t* ast, ast_t* pool_params,
  astlist_t** seen)
{
  if(ast == NULL)
    return false;

  if(ast_id(ast) == TK_THISTYPE)
    return true;

  if(ast_id(ast) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(ast);

    if(pool_contains_param(pool_params, def))
      return true;

    if(typeparam_mentions_this_or_pool(def, pool_params, seen))
      return true;
  }

  if(ast_id(ast) == TK_ARROW)
  {
    mentions_this_ctx_t s = {pool_params, seen, false};
    viewpoint_ctx_each_type(ast, ast_mentions_this_or_pool_cb, &s);

    if(s.found)
      return true;
  }

  for(ast_t* c = ast_child(ast); c != NULL; c = ast_sibling(c))
  {
    if(ast_id(c) == TK_VIEWCTX)
      continue;

    if(ast_mentions_this_or_pool(c, pool_params, seen))
      return true;
  }

  return false;
}

static ast_t* enclosing_owner_root(ast_t* cur)
{
  ast_t* store = ast_parent(cur);
  ast_t* owner = (store != NULL) ? ast_parent(store) : NULL;

  if(owner == NULL)
    return NULL;

  if(ast_id(owner) == TK_IFTYPE)
    return owner;

  if(ast_id(owner) == TK_IFTYPEGUARD)
  {
    while((ast_parent(owner) != NULL) &&
      ((ast_id(ast_parent(owner)) == TK_IFTYPEGUARD_AND) ||
        (ast_id(ast_parent(owner)) == TK_IFTYPEGUARD_OR)))
      owner = ast_parent(owner);

    return owner;
  }

  return NULL;
}

static bool owner_mentions_this(ast_t* owner, ast_t* pool_params,
  astlist_t** seen)
{
  if(owner == NULL)
    return false;

  switch(ast_id(owner))
  {
    case TK_IFTYPE:
    case TK_IFTYPEGUARD:
      return ast_mentions_this_or_pool(ast_child(owner), pool_params, seen) ||
        ast_mentions_this_or_pool(ast_childidx(owner, 1), pool_params, seen);

    case TK_IFTYPEGUARD_AND:
    case TK_IFTYPEGUARD_OR:
      for(ast_t* c = ast_child(owner); c != NULL; c = ast_sibling(c))
      {
        if(owner_mentions_this(c, pool_params, seen))
          return true;
      }
      return false;

    default:
      return false;
  }
}

static bool ast_has_unisolatable_typeparam(ast_t* ast, ast_t* pool_params,
  astlist_t** seen);

static void ast_has_unisolatable_typeparam_cb(ast_t** typep, void* env)
{
  mentions_this_ctx_t* s = (mentions_this_ctx_t*)env;

  if(!s->found &&
    ast_has_unisolatable_typeparam(*typep, s->pool_params, s->seen))
    s->found = true;
}

static bool ast_has_unisolatable_typeparam(ast_t* ast, ast_t* pool_params,
  astlist_t** seen)
{
  if(ast == NULL)
    return false;

  if(ast_id(ast) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(ast);

    if((def != NULL) && !pool_contains_param(pool_params, def) &&
      typeparam_mentions_this_or_pool(def, pool_params, seen))
      return true;
  }

  if(ast_id(ast) == TK_ARROW)
  {
    mentions_this_ctx_t s = {pool_params, seen, false};
    viewpoint_ctx_each_type(ast, ast_has_unisolatable_typeparam_cb, &s);

    if(s.found)
      return true;
  }

  for(ast_t* c = ast_child(ast); c != NULL; c = ast_sibling(c))
  {
    if(ast_id(c) == TK_VIEWCTX)
      continue;

    if(ast_has_unisolatable_typeparam(c, pool_params, seen))
      return true;
  }

  return false;
}

static void collect_this_idents(ast_t* ast, this_ident_list_t* list);

static void collect_this_idents_ctx(ast_t** typep, void* env)
{
  collect_this_idents(*typep, (this_ident_list_t*)env);
}

static void collect_this_idents(ast_t* ast, this_ident_list_t* list)
{
  if(ast == NULL)
    return;

  if(ast_id(ast) == TK_THISTYPE)
  {
    pony_assert(!ast_checkflag(ast, AST_FLAG_ENCLOSING_THIS));
    this_ident_list_add(list, THIS_IDENT_OWN, NULL);
    return;
  }

  if(ast_id(ast) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(ast);

    if(is_temp_this_param(list->pool_params, list->collapse_params, def))
      this_ident_list_add(list, THIS_IDENT_PARAM, def);
  }

  if(ast_id(ast) == TK_ARROW)
    viewpoint_ctx_each_type(ast, collect_this_idents_ctx, list);

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    if(ast_id(child) == TK_VIEWCTX)
      continue;

    collect_this_idents(child, list);
  }
}

typedef struct remap_ctx_t
{
  guard_this_pool_t* pool;
  this_ident_list_t* list;
  ast_t* collapse_params;
  pass_opt_t* opt;
} remap_ctx_t;

static ast_t* canonical_pool_target(const remap_ctx_t* rctx, ast_t* def)
{
  for(size_t i = 0; i < rctx->list->count; i++)
  {
    if((rctx->list->items[i].kind == THIS_IDENT_PARAM) &&
      (rctx->list->items[i].param == def))
      return ast_childidx(rctx->pool->params, i);
  }

  return NULL;
}

static void remap_pool_refs(ast_t* ast, remap_ctx_t* rctx);

static void remap_pool_refs_ctx(ast_t** typep, void* env)
{
  remap_pool_refs(*typep, (remap_ctx_t*)env);
}

static void remap_pool_refs(ast_t* ast, remap_ctx_t* rctx)
{
  if(ast == NULL)
    return;

  if(ast_id(ast) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(ast);

    if(is_temp_this_param(rctx->pool->params, rctx->collapse_params, def))
    {
      ast_t* target = canonical_pool_target(rctx, def);

      if((target != NULL) && (target != def))
      {
        ast_setdata(ast, target);
        ast_set_name(ast_child(ast), ast_name(ast_child(target)),
          rctx->opt->strtab);
      }
    }
  }

  if(ast_id(ast) == TK_ARROW)
    viewpoint_ctx_each_type(ast, remap_pool_refs_ctx, rctx);

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    if(ast_id(child) == TK_VIEWCTX)
      continue;

    remap_pool_refs(child, rctx);
  }
}

static void isolate_apply_tree(ast_t** astp, remap_ctx_t* rctx)
{
  if((astp == NULL) || (*astp == NULL))
    return;

  remap_pool_refs(*astp, rctx);

  for(size_t i = 0; i < rctx->list->count; i++)
  {
    if(rctx->list->items[i].kind == THIS_IDENT_PARAM)
      continue;

    ast_t* target = ast_childidx(rctx->pool->params, i);
    ast_t* ref = typeparam_plain_ref(target, rctx->opt);
    *astp = viewpoint_replacethis(*astp, ref, false, rctx->opt);
    ast_free_unattached(ref);
  }
}

bool guard_this_pool_isolate(guard_this_pool_t* pool, ast_t** a, ast_t** b,
  pass_opt_t* opt)
{
  ast_t* ta = (a != NULL) ? *a : NULL;
  ast_t* tb = (b != NULL) ? *b : NULL;

  if((ta == NULL) && (tb == NULL))
    return true;

  astlist_t* seen = NULL;
  bool unisolatable = ast_has_unisolatable_typeparam(ta, pool->params, &seen) ||
    ast_has_unisolatable_typeparam(tb, pool->params, &seen);
  astlist_free(seen);

  if(unisolatable)
  {
    if(a != NULL)
    {
      ast_free_unattached(*a);
      *a = NULL;
    }

    if(b != NULL)
    {
      ast_free_unattached(*b);
      *b = NULL;
    }

    return false;
  }

  collapse_arrows_ctx_t collapse = {pool, NULL, NULL, opt};

  if(ta != NULL)
    collapse_nested_this_arrows(a, &collapse);

  if(tb != NULL)
    collapse_nested_this_arrows(b, &collapse);

  ta = (a != NULL) ? *a : NULL;
  tb = (b != NULL) ? *b : NULL;

  this_ident_list_t list;
  this_ident_list_init(&list, pool->params, collapse.collapse_params);
  collect_this_idents(ta, &list);
  collect_this_idents(tb, &list);

  bool ok = true;
  bool nested_entered = false;

  if(list.count > 0)
  {
    ensure_pool_temp_entered(pool);
    subtype_temp_typeparam_enter();
    nested_entered = true;

    if(ensure_pool_slots(pool, list.count, opt))
    {
      remap_ctx_t rctx = {pool, &list, collapse.collapse_params, opt};
      isolate_apply_tree(a, &rctx);
      isolate_apply_tree(b, &rctx);
    } else {
      if(a != NULL)
      {
        ast_free_unattached(*a);
        *a = NULL;
      }

      if(b != NULL)
      {
        ast_free_unattached(*b);
        *b = NULL;
      }

      ok = false;
    }
  }

  while(collapse.memo != NULL)
  {
    collapse_memo_t* next = collapse.memo->next;
    POOL_FREE(collapse_memo_t, collapse.memo);
    collapse.memo = next;
  }

  if(nested_entered)
    subtype_temp_typeparam_leave();

  ast_free_unattached(collapse.collapse_params);

  this_ident_list_destroy(&list);
  return ok;
}
