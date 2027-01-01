#include "typealias.h"
#include "viewpoint.h"
#include "alias.h"
#include "cap.h"
#include "guard.h"
#include "reify.h"
#include "subtype.h"
#include "typeparam.h"
#include "../ast/astbuild.h"
#include "../ast/id.h"
#include "../ast/source.h"
#include "../ast/token.h"
#include "../pass/refer.h"
#include "../pkg/program.h"
#include "../../libponyrt/ds/fun.h"
#include "../../libponyrt/ds/hash.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <stdio.h>
#include <string.h>

// Give every part of `*astp`, the body of an alias, the capability `tcap` and
// the `!` or `^` in `teph`. Other functions have to agree with this one:
// - apply_pending_capset_to_type_rec in reify.c, for a capability set that a
//   type parameter starts with, and typeparam_apply_series in typeparam.c, for
//   a capability that a type parameter records. If one of them reaches other
//   parts of a type, `A cap` and `Id[A] cap` are different types.
// - facts_of in written_type.c. If it misses a part, the compiler accepts a
//   capability that can't be there.
// - add_top_parts in this file. If it misses a part, or a capability that one
//   gets, the compiler takes two different types for the same type.
// - in_enclosing_arrow_or_alias in flatten.c. If it misses a part, the flatten
//   pass reduces a viewpoint before a capability set applies under it.
// - fold_aliases in pass.c, which relies on a single capability replacing a
//   viewpoint. If it doesn't, the fold joins two tuples that admit different
//   types.
static void apply_cap_to_type(ast_t** astp, token_id tcap, token_id teph,
  ast_t* pos, bool* dropped_arrow)
{
  pony_assert(tcap != TK_NONE);
  ast_t* type = *astp;

  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    {
      ast_t* child = ast_child(type);

      while(child != NULL)
      {
        ast_t* next = ast_sibling(child);
        apply_cap_to_type(&child, tcap, teph, pos, dropped_arrow);
        child = next;
      }

      return;
    }

    case TK_TYPEPARAMREF:
      // On a type parameter, a recorded change to #send* or #any* would lose
      // which capability the type argument has. So the type parameter starts
      // with one of those, as if it was written on it. The other sets are
      // recorded changes.
      if(is_cap_star(tcap))
      {
        type_set_pending_capset(type, tcap, teph);
        return;
      }

      // fallthrough

    case TK_NOMINAL:
      // The alias's capability is a change to the type it names. It replaces a
      // `!` or a `^` in the body too.
      type_convert(type, CAPENTRY_ALIAS, tcap, tcap, TK_NONE, type_eph(type),
        pos);

      if(!is_bare_nominal(type) || !cap_compatible_with_bare(tcap))
        type_set_eph(type, teph);

      return;

    case TK_TYPEALIASREF:
      // An alias reference never holds recorded changes. Its capability is
      // where it starts.
      type_replace_cap_eph(type, tcap, teph);
      return;

    case TK_ARROW:
    {
      // A single capability replaces what the viewpoint gives, and so does any
      // capability if the arrow only records earlier changes. A capability set
      // on a viewpoint is an error, so keep it for the check that reports it.
      if(is_cap_set(tcap) && (viewpoint_recorded_type(type) == NULL))
      {
        ast_t* right = ast_childidx(type, 1);
        apply_cap_to_type(&right, tcap, teph, pos, dropped_arrow);
        return;
      }

      if(dropped_arrow != NULL)
        *dropped_arrow = true;

      ast_free_unattached(ast_pop(type));
      ast_t* right = ast_pop(type);
      apply_cap_to_type(&right, tcap, teph, pos, dropped_arrow);
      ast_replace(astp, right);
      return;
    }

    default: {}
  }
}

// Whether a union or intersection in `type` is directly in another one of the
// same kind.
static bool has_nested_members(ast_t* type)
{
  token_id id = ast_id(type);

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    if((((id == TK_UNIONTYPE) || (id == TK_ISECTTYPE)) &&
      (ast_id(child) == id)) || has_nested_members(child))
      return true;
  }

  return false;
}

// Puts the members of each union or intersection that is directly in another
// one of the same kind into the outer one, as the flatten pass does.
static void merge_nested_members(ast_t* type)
{
  token_id id = ast_id(type);
  bool merges = (id == TK_UNIONTYPE) || (id == TK_ISECTTYPE);
  ast_t* child = ast_child(type);

  while(child != NULL)
  {
    if(!merges || (ast_id(child) != id))
    {
      merge_nested_members(child);
      child = ast_sibling(child);
      continue;
    }

    ast_t* first = ast_pop(child);
    ast_t* last = child;
    ast_t* member;

    while((member = ast_pop(child)) != NULL)
      last = ast_add_sibling(last, member);

    // `first` can hold nested members too, so go on with it.
    ast_replace(&child, first);
  }
}

// What an unfold leaves as it is.
typedef enum unfold_mode_t
{
  UNFOLD_ALL,
  UNFOLD_DEFER_ARROWS,
  UNFOLD_DEFER_ISECT_ARROWS,
  UNFOLD_KEEP_RECURSIVE
} unfold_mode_t;

static ast_t* unfold_one(ast_t* typealiasref, unfold_mode_t mode,
  typealias_precheck_t** prechecks);
static void record_isect_precheck_owned_ex(typealias_precheck_t** prechecks,
  ast_t* owned, ast_t* owned_temps, typealias_precheck_amp_t amp_kind,
  bool only_in_nominal);
static void record_isect_precheck_owned(typealias_precheck_t** prechecks,
  ast_t* owned, typealias_precheck_amp_t amp_kind);
static token_id bare_modifier(ast_t* typealiasref);
static bool modify_ref(ast_t* typealiasref, token_id mod);

// Whether `type` has type parameter number `param` of the alias of `growth` in
// it.
static bool has_param(const alias_growth_t* growth, ast_t* type, size_t param)
{
  // Reification replaces a renaming reference, so its other type arguments go
  // away.
  type = typealias_follow_renamings(type);

  if(ast_id(type) == TK_TYPEPARAMREF)
    return typealias_typeparam_index(ast_childidx(growth->def, 1), type) ==
      param;

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    if(has_param(growth, child, param))
      return true;
  }

  return false;
}

// The cycle of the type parameter that gets the type argument `arg` of `ref`.
static size_t cycle_of_arg(ast_t* ref, ast_t* arg)
{
  const alias_growth_t* target = program_alias_growth((ast_t*)ast_data(ref));
  return (target == NULL) ? 0 : target->params[ast_index(arg)].cycle;
}

// Whether the type argument `arg` for type parameter number `i` of the alias of
// `target` is that type parameter itself, in the body of the same alias. It
// doesn't get larger.
static bool is_own_param(const alias_growth_t* growth,
  const alias_growth_t* target, ast_t* arg, size_t i)
{
  arg = typealias_follow_renamings(arg);
  return (target == growth) && (ast_id(arg) == TK_TYPEPARAMREF) &&
    (typealias_typeparam_index(ast_childidx(growth->def, 1), arg) == i);
}

// Whether `type` has a reference in it that passes type parameter number
// `param` of the alias of `growth` on along its cycle.
static bool passes_on(const alias_growth_t* growth, ast_t* type, size_t param)
{
  type = typealias_follow_renamings(type);

  if(ast_id(type) == TK_TYPEALIASREF)
  {
    const alias_growth_t* target =
      program_alias_growth((ast_t*)ast_data(type));
    size_t i = 0;

    for(ast_t* arg = ast_child(ast_childidx(type, 1)); arg != NULL;
      arg = ast_sibling(arg), i++)
    {
      if((cycle_of_arg(type, arg) == growth->params[param].cycle) &&
        has_param(growth, arg, param) &&
        !is_own_param(growth, target, arg, i))
        return true;
    }
  }

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    if(passes_on(growth, child, param))
      return true;
  }

  return false;
}

// Whether the type argument `arg` of `ref`, a reference in the body of the
// alias of `growth`, is part of what gets larger each time the alias is
// unfolded. No alias uses it. That's so if it has a type parameter in it that
// grows, and
// - the type parameter that gets `arg` is on the same cycle
// - `ref` is in a type argument that goes to one on that cycle
// - or `arg` has a reference in it that goes on with that cycle.
//
// Each cycle that grows has such a type argument. Without one, an alias uses
// the larger type, and check_regular_recursion makes it an error.
static bool arg_grows(const alias_growth_t* growth, ast_t* ref, ast_t* arg)
{
  for(size_t i = 0; i < growth->count; i++)
  {
    size_t cycle = growth->params[i].cycle;

    if((cycle == 0) || !has_param(growth, arg, i))
      continue;

    if((cycle_of_arg(ref, arg) == cycle) || passes_on(growth, arg, i))
      return true;

    for(ast_t* p = ref; ast_parent(p) != NULL; p = ast_parent(p))
    {
      ast_t* args = ast_parent(p);

      if((ast_id(args) == TK_TYPEARGS) && (ast_parent(args) != NULL) &&
        (ast_id(ast_parent(args)) == TK_TYPEALIASREF) &&
        (cycle_of_arg(ast_parent(args), p) == cycle))
        return true;
    }
  }

  return false;
}

// Whether the constraint of one of the type parameters `a` and `b` names the
// other one. Then their type arguments have to fit each other.
static bool are_linked(ast_t* a, ast_t* b)
{
  return (a != b) && (type_mentions_one_typeparam(ast_childidx(a, 1), b) ||
    type_mentions_one_typeparam(ast_childidx(b, 1), a));
}

bool typealias_param_is_linked(ast_t* typeparam)
{
  for(ast_t* p = ast_child(ast_parent(typeparam)); p != NULL;
    p = ast_sibling(p))
  {
    if(are_linked(typeparam, p))
      return true;
  }

  return false;
}

typedef struct param_pair_t
{
  ast_t* a;
  ast_t* b;
} param_pair_t;

static bool same_param_of_pair(ast_t* a, ast_t* b, bool* result, void* env)
{
  param_pair_t* pair = (param_pair_t*)env;

  if((typeparam_root((ast_t*)ast_data(a)) != typeparam_root(pair->a)) ||
    (typeparam_root((ast_t*)ast_data(b)) != typeparam_root(pair->b)))
    return false;

  *result = (type_cap(a) == type_cap(b)) && (type_eph(a) == type_eph(b));
  return true;
}

// Whether each type argument for the type parameter `a` fits the constraint of
// `b`, because the two constraints are the same.
static bool same_constraint(ast_t* a, ast_t* b)
{
  param_pair_t pair = {a, b};
  type_tree_hook_t hook = {same_param_of_pair, NULL, &pair};
  return !typealias_param_is_linked(a) &&
    type_same_tree_hooked(ast_childidx(a, 1), ast_childidx(b, 1), &hook);
}

// A reference to type parameter number `i` of the alias `def`.
static ast_t* typeparam_ref(ast_t* def, size_t i, ast_t* from)
{
  ast_t* typeparam = ast_childidx(ast_childidx(def, 1), i);
  ast_t* id = ast_child(typeparam);
  BUILD(ref, from, NODE(TK_TYPEPARAMREF, TREE(id) NONE NONE));
  ast_setdata(ref, typeparam);
  return ref;
}

// The index of a type parameter of the alias of `growth` in `arg` whose own
// type argument fits the constraint of `typeparam`, or SIZE_MAX. No alias uses
// it, so its own type argument doesn't grow.
static size_t fitting_param(const alias_growth_t* growth, ast_t* arg,
  ast_t* typeparam)
{
  ast_t* p = ast_child(ast_childidx(growth->def, 1));

  for(size_t i = 0; i < growth->count; i++, p = ast_sibling(p))
  {
    if((growth->params[i].cycle != 0) &&
      (typealias_param_paths(growth->def, i) == 0) &&
      has_param(growth, arg, i) && same_constraint(p, typeparam))
      return i;
  }

  return SIZE_MAX;
}

// For `ref`, a reference to the alias of `growth` in its own body, keep the
// alias's own type argument for type parameter number `param`, and for each one
// that is linked to it. Those fit each other. Returns false, and changes
// nothing, if an alias uses one of them.
static bool keep_own_args(const alias_growth_t* growth, ast_t* ref,
  size_t param)
{
  ast_t* params = ast_childidx(growth->def, 1);
  size_t size = growth->count * sizeof(bool);
  bool* keep = (bool*)ponyint_pool_alloc_size(size);
  memset(keep, 0, size);
  keep[param] = true;
  bool ok = true;
  bool again = true;

  while(again)
  {
    again = false;

    for(size_t i = 0; i < growth->count; i++)
    {
      for(size_t j = 0; keep[i] && (j < growth->count); j++)
      {
        if(!keep[j] && are_linked(ast_childidx(params, i),
          ast_childidx(params, j)))
        {
          keep[j] = true;
          again = true;
        }
      }
    }
  }

  for(size_t i = 0; i < growth->count; i++)
    ok = ok && (!keep[i] || (growth->params[i].unused_type != NULL));

  size_t i = 0;

  for(ast_t* arg = ast_child(ast_childidx(ref, 1)); ok && (arg != NULL);
    arg = ast_sibling(arg), i++)
  {
    if(keep[i])
      ast_replace(&arg, typeparam_ref(growth->def, i, arg));
  }

  ponyint_pool_free_size(size, keep);
  return ok;
}

// Whether `type` has a reference to a recursive alias in it.
static bool has_recursive_ref(ast_t* type)
{
  if((ast_id(type) == TK_TYPEALIASREF) &&
    typealias_is_recursive((ast_t*)ast_data(type)))
    return true;

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    if(has_recursive_ref(child))
      return true;
  }

  return false;
}

// What `ref`, a reference to an alias that isn't recursive, stands for. NULL if
// it has a `!` or `^` that can't be put on that.
//
// Also NULL if it uses a type argument that has a recursive alias in it.
// Putting a capability, `!` or `^` on such an alias, or comparing it with the
// other members of a union, can unfold it. That can be the alias that is being
// unfolded now, and then this would never stop.
static ast_t* unfold_once(ast_t* ref)
{
  ast_t* def = (ast_t*)ast_data(ref);
  size_t i = 0;

  for(ast_t* arg = ast_child(ast_childidx(ref, 1)); arg != NULL;
    arg = ast_sibling(arg), i++)
  {
    if((typealias_param_paths(def, i) != 0) && has_recursive_ref(arg))
      return NULL;
  }

  token_id mod = bare_modifier(ref);
  ast_t* unfolded = unfold_one(ref, UNFOLD_DEFER_ARROWS, NULL);

  if(mod == TK_NONE)
    return unfolded;

  if(ast_id(unfolded) == TK_TYPEALIASREF)
  {
    if(modify_ref(unfolded, mod))
      return unfolded;

    ast_free_unattached(unfolded);
    return NULL;
  }

  ast_t* modified = apply_modifier(unfolded, mod, NULL);

  if(modified != unfolded)
    ast_free_unattached(unfolded);

  return modified;
}

// Replace the type arguments in `*astp`, a part of the body of the alias of
// `growth`, that no alias uses and that would get larger each time the alias is
// unfolded. Reification keeps the type arguments of a recursive alias, used or
// not. So without this, a walk that stops at a type it has seen would never
// stop.
//
// The compiler can check the new type argument again, for example in the type
// of a capture. So it should fit the constraint, and be a type that can be a
// viewpoint.
//
// This has to look at the same type arguments as record_growth in
// pass/typealias_recursion.c. If it leaves one out, that one still grows.
static void replace_growing_args(const alias_growth_t* growth, ast_t** astp)
{
  ast_t* type = typealias_follow_renamings(*astp);

  if(ast_id(type) != TK_TYPEALIASREF)
  {
    for(ast_t* child = ast_child(type); child != NULL;
      child = ast_sibling(child))
      replace_growing_args(growth, &child);

    return;
  }

  ast_t* def = (ast_t*)ast_data(type);
  const alias_growth_t* target = program_alias_growth(def);

  if((target == NULL) ||
    ast_checkflag(ast_childidx(type, 1), AST_FLAG_DEFAULT_DEFERRED))
    return;

  ast_t* params = ast_childidx(def, 1);

  for(size_t i = 0; i < target->count; i++)
  {
    const alias_param_growth_t* param = &target->params[i];
    ast_t* typeparam = ast_childidx(params, i);
    ast_t* arg = ast_childidx(ast_childidx(type, 1), i);

    if((param->unused_type == NULL) || is_own_param(growth, target, arg, i) ||
      !arg_grows(growth, type, arg))
    {
      replace_growing_args(growth, &arg);
      continue;
    }

    if(!typealias_param_is_linked(typeparam))
    {
      size_t from;
      ast_t* unused = NULL;

      if(target == growth)
        unused = typeparam_ref(def, i, arg);
      else if(param->none_fits)
        unused = ast_dup(param->unused_type);
      else if((from = fitting_param(growth, arg, typeparam)) != SIZE_MAX)
        unused = typeparam_ref(growth->def, from, arg);

      if(unused != NULL)
      {
        ast_replace(&arg, unused);
        continue;
      }
    }

    // It can be enough to replace parts of the type argument.
    replace_growing_args(growth, &arg);

    if(!arg_grows(growth, type, arg) ||
      ((target == growth) && keep_own_args(growth, type, i)))
      continue;

    // The type argument isn't in what the alias stands for.
    ast_t* unfolded = typealias_is_recursive(def) ? NULL : unfold_once(type);

    if(unfolded != NULL)
    {
      // That can be another reference that is replaced again. So the caller's
      // pointer has to follow, unless the caller has a renaming reference
      // around this one.
      ast_t** place = (type == *astp) ? astp : &type;
      ast_replace(place, unfolded);
      replace_growing_args(growth, place);
      return;
    }

    ast_replace(&arg, ast_dup(param->unused_type));
  }
}

// Whether program_alias_growth has a type parameter of `def` that grows.
static bool alias_grows(ast_t* def)
{
  const alias_growth_t* growth = program_alias_growth(def);
  return (growth != NULL) && growth->grows;
}

static __pony_thread_local bool keeping_isects;
static __pony_thread_local bool using_written_bodies;

static bool tree_mentions_temps(ast_t* tree, ast_t* temps)
{
  if((tree == NULL) || (temps == NULL))
    return false;

  if(ast_id(tree) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(tree);

    for(ast_t* tp = ast_child(temps); tp != NULL; tp = ast_sibling(tp))
    {
      if(def == tp)
        return true;
    }
  }

  for(ast_t* c = ast_child(tree); c != NULL; c = ast_sibling(c))
  {
    if(tree_mentions_temps(c, temps))
      return true;
  }

  return false;
}

static void record_alias_step_prechecks(ast_t* def, ast_t* typeparams,
  ast_t* typeargs, bool grows, typealias_precheck_t** prechecks)
{
  const alias_step_precheck_t* steps = program_alias_step_prechecks(def);

  if(steps == NULL)
    return;

  bool has_params = (ast_id(typeparams) == TK_TYPEPARAMS) &&
    (ast_id(typeargs) == TK_TYPEARGS);

  for(const alias_step_precheck_t* p = steps; p != NULL; p = p->next)
  {
    bool only_in_nominal =
      (alias_paths_without(p->paths, ALIAS_PATH_NOMINAL) == 0);
    bool enters_type = alias_paths_enter_type(p->paths);
    typealias_precheck_amp_t step_amp = enters_type ?
      TYPEALIAS_PRECHECK_TYPE : TYPEALIAS_PRECHECK_INHERIT;
    ast_t* base = ast_dup(p->type);
    ast_t* temps = NULL;

    if(p->owned_temps != NULL)
    {
      temps = guard_dup_rebound_typeparams(p->owned_temps);
      guard_rebind_method_typeparams(base, p->owned_temps, temps);
    }

    if(grows)
    {
      replace_growing_args(program_alias_growth(def), &base);

      if(temps != NULL)
        replace_growing_args(program_alias_growth(def), &temps);
    }

    ast_t* step_type;
    ast_t* step_temps = NULL;

    if(has_params)
    {
      typealias_precheck_t* nested = NULL;
      step_type = reify_defer_isect_arrows(base, typeparams, typeargs, NULL,
        false, &nested);

      if((step_type != NULL) && (temps != NULL))
      {
        step_temps = reify_defer_isect_arrows(temps, typeparams, typeargs,
          NULL, true, &nested);

        if(step_temps != NULL)
        {
          for(ast_t* tp = ast_child(step_temps); tp != NULL;
            tp = ast_sibling(tp))
            ast_setdata(tp, tp);

          guard_rebind_method_typeparams(step_temps, temps, step_temps);
          guard_rebind_method_typeparams(step_type, temps, step_temps);
        } else {
          ast_free_unattached(step_type);
          step_type = NULL;
        }
      }

      if(step_type == NULL)
      {
        ast_free_unattached(temps);
        typealias_precheck_free(nested);
        continue;
      }

      typealias_precheck_amp_t n_amp;
      bool n_nom;
      ast_t* n_temps = NULL;
      ast_t* n_type;

      while((n_type = typealias_precheck_pop(&nested, &n_amp, &n_nom,
        &n_temps)) != NULL)
      {
        if((temps != NULL) && (step_temps != NULL) &&
          (tree_mentions_temps(n_type, temps) ||
            tree_mentions_temps(n_temps, temps)))
        {
          ast_t* owned = guard_dup_rebound_typeparams(step_temps);
          guard_rebind_method_typeparams(n_type, temps, owned);

          if(n_temps != NULL)
          {
            guard_rebind_method_typeparams(n_temps, temps, owned);
            ast_t* c;

            while((c = ast_pop(owned)) != NULL)
              ast_append(n_temps, c);

            ast_free_unattached(owned);
          } else {
            n_temps = owned;
          }
        }

        if(enters_type && (n_amp == TYPEALIAS_PRECHECK_INHERIT))
          n_amp = TYPEALIAS_PRECHECK_TYPE;

        record_isect_precheck_owned_ex(prechecks, n_type, n_temps, n_amp,
          only_in_nominal || n_nom);
      }

      ast_free_unattached(temps);
    } else {
      step_type = base;
      step_temps = temps;
    }

    record_isect_precheck_owned_ex(prechecks, step_type, step_temps, step_amp,
      only_in_nominal);
  }
}

// One step of an unfold. A capability, and a `^` or `!` written with it, apply
// to every part of the alias body, and to every element if a type argument is a
// tuple. A `^` or `!` written without a capability applies to the whole
// expansion, so typealias_unfold applies it at the end of the chain.
// The result has one list of members, also if the flatten pass hasn't visited
// the body and (A & B & C) is still ((A & B) & C). A nested intersection would
// count as one member.
static ast_t* unfold_one(ast_t* typealiasref, unfold_mode_t mode,
  typealias_precheck_t** prechecks)
{
  ast_t* def = (ast_t*)ast_data(typealiasref);
  pony_assert(def != NULL);
  pony_assert(ast_id(def) == TK_TYPE);

  AST_GET_CHILDREN(typealiasref, id, typeargs, cap, eph);
  AST_GET_CHILDREN(def, alias_id, typeparams, def_cap, provides);

  ast_t* alias_body = using_written_bodies ?
    program_alias_written_body(def) : NULL;

  if(alias_body == NULL)
    alias_body = ast_child(provides);

  pony_assert(alias_body != NULL);
  bool grows = alias_grows(def);
  ast_t* body = alias_body;

  if((ast_id(cap) != TK_NONE) || grows || has_nested_members(alias_body))
  {
    body = ast_dup(alias_body);
    bool dropped_arrow = false;

    if(ast_id(cap) != TK_NONE)
      apply_cap_to_type(&body, ast_id(cap), ast_id(eph), cap, &dropped_arrow);

    if(dropped_arrow && (prechecks != NULL))
    {
      ast_t* stripped = ast_dup(typealiasref);
      ast_setid(ast_childidx(stripped, 2), TK_NONE);
      ast_setid(ast_childidx(stripped, 3), TK_NONE);
      record_isect_precheck_owned(prechecks, stripped,
        TYPEALIAS_PRECHECK_INHERIT);
    }

    if(grows)
      replace_growing_args(program_alias_growth(def), &body);

    // This comes last, because removing a viewpoint or replacing a type
    // argument can leave a union or an intersection directly in another one.
    if(has_nested_members(body))
      merge_nested_members(body);
  }

  ast_t* r_alias;

  if(mode == UNFOLD_DEFER_ISECT_ARROWS)
  {
    if(prechecks != NULL)
      record_alias_step_prechecks(def, typeparams, typeargs, grows, prechecks);

    r_alias = reify_defer_isect_arrows(body, typeparams, typeargs, NULL, true,
      prechecks);
  } else if(mode == UNFOLD_DEFER_ARROWS) {
    r_alias = reify_defer_arrows(body, typeparams, typeargs, NULL, true);
  } else {
    r_alias = reify(body, typeparams, typeargs, NULL, true);
  }

  if(body != alias_body)
    ast_free_unattached(body);

  return r_alias;
}

// The `^` or `!` that typealias_unfold applies to a reference's expansion.
static token_id bare_modifier(ast_t* typealiasref)
{
  AST_GET_CHILDREN(typealiasref, id, typeargs, cap, eph);

  if(ast_id(cap) != TK_NONE)
    return TK_NONE;

  return ast_id(eph);
}

// The alias references (links) that the unfolds in progress on this thread
// have reached, grouped by definition, each with the chain that reached it.
// typealias_unfold uses them to find a cycle in its own chain, and
// typealias_unfolding to find a reference whose unfold is in progress.
// Grouping by definition keeps both lookups proportional to the links that
// share a definition, so a long chain of distinct aliases unfolds in linear
// time.
typedef struct unfold_def_t
{
  ast_t* def;
  // Copies, because typealias_unfold frees each reference in its chain when
  // it moves to the next one.
  ast_t** links;
  size_t* chains;
  size_t count;
  size_t cap;
} unfold_def_t;

static size_t unfold_def_hash(unfold_def_t* u)
{
  return ponyint_hash_ptr(u->def);
}

static bool unfold_def_cmp(unfold_def_t* a, unfold_def_t* b)
{
  return a->def == b->def;
}

static void unfold_def_free(unfold_def_t* u)
{
  pony_assert(u->count == 0);

  if(u->cap > 0)
  {
    ponyint_pool_free_size(u->cap * sizeof(ast_t*), u->links);
    ponyint_pool_free_size(u->cap * sizeof(size_t), u->chains);
  }

  POOL_FREE(unfold_def_t, u);
}

DECLARE_HASHMAP(unfold_defs, unfold_defs_t, unfold_def_t);
DEFINE_HASHMAP(unfold_defs, unfold_defs_t, unfold_def_t, unfold_def_hash,
  unfold_def_cmp, unfold_def_free);

static __pony_thread_local unfold_defs_t unfolding;

// How many unfolds are in progress on this thread, plus the open scopes.
static __pony_thread_local size_t unfold_depth;

// How many scopes are open on this thread (unfold_scope_begin).
static __pony_thread_local size_t unfold_scopes;

typedef struct same_tree_env_t
{
  const type_tree_hook_t* hook;
  bool ignore_nominal_names;
} same_tree_env_t;

bool type_unresolved_apart(ast_t* a, ast_t* b)
{
  return (ast_data(a) == NULL) && (ast_data(b) == NULL) &&
    (ast_source(a) != ast_source(b));
}

static bool type_same_tree_impl(ast_t* a, ast_t* b,
  const type_tree_hook_t* hook, bool ignore_nominal_names);

static bool same_tree_type(ast_t* a, ast_t* b, void* env)
{
  same_tree_env_t* e = (same_tree_env_t*)env;
  return type_same_tree_impl(a, b, e->hook, e->ignore_nominal_names);
}

static bool type_same_tree_impl(ast_t* a, ast_t* b,
  const type_tree_hook_t* hook, bool ignore_nominal_names)
{
  if(ast_id(a) != ast_id(b))
    return false;

  if((ast_id(a) == TK_ID) && (ast_name(a) != ast_name(b)))
    return false;

  if(ast_checkflag(a, AST_FLAG_NOT_CONSTRUCTABLE) !=
    ast_checkflag(b, AST_FLAG_NOT_CONSTRUCTABLE))
    return false;

  if(ast_can_carry_written_as_union(ast_id(a)) &&
    (ast_checkflag(a, AST_FLAG_WRITTEN_AS_UNION) !=
      ast_checkflag(b, AST_FLAG_WRITTEN_AS_UNION)))
    return false;

  // The same name can refer to different definitions in different packages.
  switch(ast_id(a))
  {
    case TK_TYPEPARAMREF:
    {
      bool same;

      if((hook != NULL) && hook->same(a, b, &same, hook->env))
        return same;

      if((ast_data(a) != ast_data(b)) ||
        (type_starts_with_pending_capset(a) !=
          type_starts_with_pending_capset(b)))
        return false;
      break;
    }

    case TK_NOMINAL:
      if(ast_data(a) != ast_data(b))
        return false;

      if(type_unresolved_apart(a, b))
        return false;

      if(ignore_nominal_names && (ast_data(a) != NULL))
      {
        return type_same_tree_impl(ast_childidx(a, 2), ast_childidx(b, 2),
            hook, true) &&
          type_same_tree_impl(ast_childidx(a, 3), ast_childidx(b, 3),
            hook, true) &&
          type_same_tree_impl(ast_childidx(a, 4), ast_childidx(b, 4),
            hook, true);
      }
      break;

    case TK_TYPEALIASREF:
      if(ast_data(a) != ast_data(b))
        return false;

      if(type_unresolved_apart(a, b))
        return false;

      if(ast_id(a) == TK_TYPEALIASREF)
      {
        ast_t* arg_a = ast_child(ast_childidx(a, 1));
        ast_t* arg_b = ast_child(ast_childidx(b, 1));

        while((arg_a != NULL) && (arg_b != NULL))
        {
          if(ast_checkflag(arg_a, AST_FLAG_DEFAULT_TYPEARG) !=
            ast_checkflag(arg_b, AST_FLAG_DEFAULT_TYPEARG))
            return false;

          arg_a = ast_sibling(arg_a);
          arg_b = ast_sibling(arg_b);
        }
      }
      break;

    case TK_ARROW:
    {
      same_tree_env_t env = {hook, ignore_nominal_names};

      if(!viewpoint_arrow_same_marks(a, b, same_tree_type, &env))
        return false;
      break;
    }

    case TK_THISTYPE:
      if(ast_checkflag(a, AST_FLAG_ENCLOSING_THIS) !=
        ast_checkflag(b, AST_FLAG_ENCLOSING_THIS))
        return false;
      break;

    case TK_CAPENTRY:
      // A recorded capability change keeps its value in the node itself.
      if(!cap_entry_same(a, b))
        return false;
      break;

    default: {}
  }

  ast_t* ca = ast_child(a);
  ast_t* cb = ast_child(b);

  while((ca != NULL) && (cb != NULL))
  {
    if(!type_same_tree_impl(ca, cb, hook, ignore_nominal_names))
      return false;

    ca = ast_sibling(ca);
    cb = ast_sibling(cb);
  }

  return (ca == NULL) && (cb == NULL);
}

bool type_same_tree_hooked(ast_t* a, ast_t* b, const type_tree_hook_t* hook)
{
  return type_same_tree_impl(a, b, hook, false);
}

bool type_same_tree(ast_t* a, ast_t* b)
{
  return type_same_tree_impl(a, b, NULL, false);
}

bool type_same_tree_ignore_nominal_names(ast_t* a, ast_t* b)
{
  return type_same_tree_impl(a, b, NULL, true);
}

static unfold_def_t* unfolding_get(ast_t* def)
{
  if(unfold_depth == 0)
    return NULL;

  unfold_def_t key;
  key.def = def;
  size_t index = HASHMAP_UNKNOWN;
  return unfold_defs_get(&unfolding, &key, &index);
}

// Whether a link in the active unfolds (any chain if `any_chain`, else only
// `chain`) names the same definition with the same type arguments as
// `typealiasref`. If `found_chain` is non-NULL, stores the matched link's
// chain on success.
static bool unfolding_find_chain(ast_t* typealiasref, bool any_chain,
  size_t chain, size_t* found_chain)
{
  unfold_def_t* u = unfolding_get((ast_t*)ast_data(typealiasref));

  if(u == NULL)
    return false;

  ast_t* typeargs = ast_childidx(typealiasref, 1);

  for(size_t i = 0; i < u->count; i++)
  {
    if((any_chain || (u->chains[i] == chain)) &&
      type_same_tree(ast_childidx(u->links[i], 1), typeargs))
    {
      if(found_chain != NULL)
        *found_chain = u->chains[i];

      return true;
    }
  }

  return false;
}

static bool unfolding_contains(ast_t* typealiasref, size_t chain)
{
  return unfolding_find_chain(typealiasref, false, chain, NULL);
}

static unfold_def_t* unfolding_push(ast_t* typealiasref, size_t chain)
{
  ast_t* def = (ast_t*)ast_data(typealiasref);
  unfold_def_t* u = unfolding_get(def);

  if(u == NULL)
  {
    u = POOL_ALLOC(unfold_def_t);
    memset(u, 0, sizeof(unfold_def_t));
    u->def = def;
    unfold_defs_put(&unfolding, u);
  }

  if(u->count == u->cap)
  {
    size_t new_cap = (u->cap == 0) ? 4 : (u->cap * 2);
    ast_t** links = (ast_t**)ponyint_pool_alloc_size(new_cap * sizeof(ast_t*));
    size_t* chains = (size_t*)ponyint_pool_alloc_size(
      new_cap * sizeof(size_t));

    if(u->cap > 0)
    {
      memcpy(links, u->links, u->count * sizeof(ast_t*));
      memcpy(chains, u->chains, u->count * sizeof(size_t));
      ponyint_pool_free_size(u->cap * sizeof(ast_t*), u->links);
      ponyint_pool_free_size(u->cap * sizeof(size_t), u->chains);
    }

    u->links = links;
    u->chains = chains;
    u->cap = new_cap;
  }

  u->links[u->count] = ast_dup(typealiasref);
  u->chains[u->count] = chain;
  u->count++;
  return u;
}

// Mark each private type an alias unfolds to with the position of the alias
// reference: the text that named it, through the alias. The mark is the
// nominal's optional seventh child, kept from an earlier mark if there is one.
static void stamp_private_types(ast_t* type, ast_t* typealiasref)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
    {
      if(!is_name_private(ast_name(ast_childidx(type, 1))) ||
        (ast_childcount(type) >= 7))
        return;

      if(ast_childcount(type) == 5)
        ast_append(type, ast_from(typealiasref, TK_NONE));

      ast_append(type, ast_from(typealiasref, TK_NONE));
      return;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
        stamp_private_types(c, typealiasref);
      return;

    default: {}
  }
}

size_t type_tree_hash_hooked(ast_t* ast, const type_tree_hook_t* hook)
{
  size_t h = ponyint_hash_size((size_t)ast_id(ast));
  size_t flags =
    (ast_checkflag(ast, AST_FLAG_NOT_CONSTRUCTABLE) ? 1u : 0u) |
    ((ast_can_carry_written_as_union(ast_id(ast)) &&
      ast_checkflag(ast, AST_FLAG_WRITTEN_AS_UNION)) ? 2u : 0u);
  h = (h * 31) + flags;

  switch(ast_id(ast))
  {
    case TK_ID:
      h ^= ponyint_hash_ptr(ast_name(ast));
      break;

    case TK_TYPEPARAMREF:
    {
      size_t ref_hash;

      if((hook != NULL) && hook->hash(ast, &ref_hash, hook->env))
        return ref_hash;

      h ^= ponyint_hash_ptr(ast_data(ast));
      break;
    }

    case TK_NOMINAL:
    case TK_TYPEALIASREF:
      h ^= ponyint_hash_ptr(ast_data(ast));

      if(ast_id(ast) == TK_TYPEALIASREF)
      {
        for(ast_t* arg = ast_child(ast_childidx(ast, 1)); arg != NULL;
          arg = ast_sibling(arg))
          h = (h * 31) + (ast_checkflag(arg, AST_FLAG_DEFAULT_TYPEARG) ? 1u : 0u);
      }
      break;

    case TK_THISTYPE:
      if(ast_checkflag(ast, AST_FLAG_ENCLOSING_THIS))
        h ^= 1;
      break;

    case TK_CAPENTRY:
    {
      // cap_entry_same compares this value.
      lexint_t* change = ast_int(ast);
      h ^= ponyint_hash_size((size_t)(change->low ^ (change->high * 31)));
      break;
    }

    default: {}
  }

  for(ast_t* c = ast_child(ast); c != NULL; c = ast_sibling(c))
    h = (h * 31) + type_tree_hash_hooked(c, hook);

  return h;
}

size_t type_tree_hash(ast_t* ast)
{
  return type_tree_hash_hooked(ast, NULL);
}

// The unfolds that the outermost unfold or scope in progress on this thread
// has produced, keyed by reference, mode, whether the result is flat, whether
// it keeps intersections (typealias_unfold_keep_isects), whether it keeps
// aliases in tuples as references (alias_keeping_elements), and the current
// declared-constraint canonicalization suppression/generation state. An
// unfold's result stands for a type that depends only on those. A reification
// inside it compares a union member whose unfold is in progress as written, and
// that gives the same answer as comparing its unfold (same_member in reify.c).
// It also keeps such an alias as a reference with a capability or a modifier,
// and that is the same type as its unfold with them. The exception is an unfold
// that needs itself (is_being_unfolded). Only an invalid constraint can cause
// one.
typedef struct unfold_memo_entry_t
{
  ast_t* ref;
  unfold_mode_t mode;
  bool flat;
  bool isects;
  bool written;
  bool elements;
  bool canon_suppressed;
  bool in_unsat_check;
  bool in_capset_solve;
  bool can_query_guard;
  uint64_t canon_gen;
  size_t hash;
  ast_t* unfolded;

  // If `ref` names a temporary type parameter: the value of temp_depth when
  // this was recorded, and the entry before this one in temp_entries.
  size_t temp_depth;
  struct unfold_memo_entry_t* older_temp;
} unfold_memo_entry_t;

static size_t unfold_memo_hash(unfold_memo_entry_t* e)
{
  return e->hash;
}

static bool unfold_memo_cmp(unfold_memo_entry_t* a, unfold_memo_entry_t* b)
{
  return (a->hash == b->hash) && (a->mode == b->mode) &&
    (a->flat == b->flat) && (a->isects == b->isects) &&
    (a->written == b->written) && (a->elements == b->elements) &&
    (a->canon_suppressed == b->canon_suppressed) &&
    (a->in_unsat_check == b->in_unsat_check) &&
    (a->in_capset_solve == b->in_capset_solve) &&
    (a->can_query_guard == b->can_query_guard) &&
    (a->canon_gen == b->canon_gen) && type_same_tree(a->ref, b->ref);
}

static void unfold_memo_free(unfold_memo_entry_t* e)
{
  ast_free(e->ref);

  if(e->unfolded != NULL)
    ast_free_unattached(e->unfolded);

  POOL_FREE(unfold_memo_entry_t, e);
}

DECLARE_HASHMAP(unfold_memo_map, unfold_memo_map_t, unfold_memo_entry_t);
DEFINE_HASHMAP(unfold_memo_map, unfold_memo_map_t, unfold_memo_entry_t,
  unfold_memo_hash, unfold_memo_cmp, unfold_memo_free);

static __pony_thread_local unfold_memo_map_t unfold_memo;

// How many regions with temporary type parameters are open on this thread
// (unfold_temp_typeparam_enter). The count in subtype.c isn't always the same:
// subtype_isolate_begin sets that one to 0, and a scope stays open then.
static __pony_thread_local size_t temp_depth;

// The entries of unfold_memo that name a temporary type parameter, newest
// first. An entry must not outlive its region: another type parameter can get
// the same address after that, and the entry would match it. A region drops its
// entries when it ends, so the ones with the highest temp_depth come first.
static __pony_thread_local unfold_memo_entry_t* temp_entries;

static __pony_thread_local size_t unfold_count;

bool is_lambda_type_def(ast_t* def)
{
  return (def != NULL) && (ast_id(def) == TK_INTERFACE) &&
    (ast_name(ast_child(def))[0] == '$');
}

// An alias or a lambda type that find_recursive has got to.
typedef struct def_node_t
{
  ast_t* def;

  // Tarjan's algorithm: the order in which the search got here, and the lowest
  // one on the stack that this leads back to.
  size_t index;
  size_t low;
  bool on_stack;

  // Whether the body names this definition itself.
  bool names_itself;

  // The definitions that the body names and the search hasn't looked at.
  astlist_t* next;

  // The definition from which the search got here.
  struct def_node_t* from;

  struct def_node_t* below;
} def_node_t;

static size_t def_node_hash(def_node_t* node)
{
  return ponyint_hash_ptr(node->def);
}

static bool def_node_cmp(def_node_t* a, def_node_t* b)
{
  return a->def == b->def;
}

static void def_node_free(def_node_t* node)
{
  astlist_free(node->next);
  POOL_FREE(def_node_t, node);
}

DECLARE_HASHMAP(def_nodes, def_nodes_t, def_node_t);
DEFINE_HASHMAP(def_nodes, def_nodes_t, def_node_t, def_node_hash, def_node_cmp,
  def_node_free);

// Add the type aliases and lambda types that `node` names to `defs`.
static void named_defs(ast_t* node, astlist_t** defs)
{
  ast_t* def = (ast_t*)ast_data(node);

  if((ast_id(node) == TK_TYPEALIASREF) ||
    ((ast_id(node) == TK_NOMINAL) && is_lambda_type_def(def)))
    *defs = astlist_push(*defs, def);

  for(ast_t* child = ast_child(node); child != NULL; child = ast_sibling(child))
    named_defs(child, defs);
}

static def_node_t* def_node_push(def_nodes_t* nodes, def_node_t** stack,
  ast_t* def, def_node_t* from)
{
  def_node_t* node = POOL_ALLOC(def_node_t);
  node->def = def;
  node->index = def_nodes_size(nodes);
  node->low = node->index;
  node->on_stack = true;
  node->names_itself = false;
  node->next = NULL;
  node->from = from;
  node->below = *stack;
  // The body of an alias, or the members of a lambda type's interface. The
  // interface also has a copy of the type parameters around the lambda type,
  // and their constraints aren't part of an alias's body.
  named_defs(ast_childidx(def, (ast_id(def) == TK_TYPE) ? 3 : 4), &node->next);
  def_nodes_put(nodes, node);
  *stack = node;
  return node;
}

// Whether the alias `def` leads back to itself. Definitions lead back to
// themselves if they lead to each other, or if they name themselves. The search
// finds that for each alias it gets to, and records it. So asking for every
// alias of a long chain doesn't search the chain again for each.
static bool find_recursive(ast_t* def)
{
  // Until the names in all aliases are resolved, the search can miss some.
  bool record_all = program_aliases_resolved(def);
  bool recursive = false;
  def_nodes_t nodes;
  def_nodes_init(&nodes, 8);
  def_node_t* stack = NULL;
  def_node_t* node = def_node_push(&nodes, &stack, def, NULL);

  while(node != NULL)
  {
    if(node->next != NULL)
    {
      def_node_t key;
      node->next = astlist_pop(node->next, &key.def);
      size_t index = HASHMAP_UNKNOWN;
      def_node_t* found = def_nodes_get(&nodes, &key, &index);
      bool answer;

      if(found == node)
        node->names_itself = true;
      else if((found != NULL) && found->on_stack && (found->index < node->low))
        node->low = found->index;
      // An alias with an answer doesn't lead back to one without.
      else if((found == NULL) && ((ast_id(key.def) != TK_TYPE) ||
        !program_alias_answer(key.def, ALIAS_IS_RECURSIVE, &answer)))
        node = def_node_push(&nodes, &stack, key.def, node);

      continue;
    }

    if(node->low == node->index)
    {
      bool group = (stack != node) || node->names_itself;
      def_node_t* member;

      do
      {
        member = stack;
        stack = member->below;
        member->on_stack = false;

        if(member->def == def)
          recursive = group;

        if((ast_id(member->def) == TK_TYPE) &&
          (record_all || (member->def == def)))
          program_set_alias_answer(member->def, ALIAS_IS_RECURSIVE, group);
      } while(member != node);
    }

    if((node->from != NULL) && (node->low < node->from->low))
      node->from->low = node->low;

    node = node->from;
  }

  def_nodes_destroy(&nodes);
  return recursive;
}

bool typealias_is_recursive(ast_t* def)
{
  pony_assert(ast_id(def) == TK_TYPE);
  bool recursive;

  if(program_alias_answer(def, ALIAS_IS_RECURSIVE, &recursive))
    return recursive;

  return find_recursive(def);
}

bool typealias_names_recursive(ast_t* type)
{
  if((ast_id(type) == TK_TYPEALIASREF) &&
    typealias_is_recursive((ast_t*)ast_data(type)))
    return true;

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    if(typealias_names_recursive(child))
      return true;
  }

  return false;
}

// Whether an unfold that keeps recursive aliases stops at `type`.
static bool is_recursive_ref(ast_t* type)
{
  return (ast_id(type) == TK_TYPEALIASREF) &&
    typealias_is_recursive((ast_t*)ast_data(type));
}

// Apply a `^` or `!` written without a capability to a reference that an unfold
// stops at. Returns false if the reference has a capability or a modifier
// already.
static bool modify_ref(ast_t* typealiasref, token_id modifier)
{
  if(modifier == TK_NONE)
    return true;

  AST_GET_CHILDREN(typealiasref, id, typeargs, cap, eph);

  if((ast_id(cap) != TK_NONE) || (ast_id(eph) != TK_NONE))
    return false;

  type_set_eph(typealiasref, modifier);
  return true;
}

// What is left of an `iso` or a `trn` after some `!` and `^`. A `!` makes an
// ephemeral one plain, and a plain one a `tag` or a `box`. A `^` makes a plain
// one ephemeral.
typedef enum unique_state_t
{
  UNIQUE_GONE,
  UNIQUE_PLAIN,
  UNIQUE_EPHEMERAL
} unique_state_t;

// A chain of `!` and `^`: what it makes of an `iso^` or a `trn^`, and of an
// `iso` or a `trn`. Two chains give the same type for every alias if both
// fields agree.
typedef struct modifiers_t
{
  unique_state_t of_ephemeral;
  unique_state_t of_plain;
} modifiers_t;

static modifiers_t modifiers_of(token_id modifier)
{
  switch(modifier)
  {
    case TK_ALIASED:
      return (modifiers_t){UNIQUE_PLAIN, UNIQUE_GONE};

    case TK_EPHEMERAL:
      return (modifiers_t){UNIQUE_EPHEMERAL, UNIQUE_EPHEMERAL};

    default:
      return (modifiers_t){UNIQUE_EPHEMERAL, UNIQUE_PLAIN};
  }
}

static unique_state_t modify_unique(unique_state_t state, modifiers_t with)
{
  switch(state)
  {
    case UNIQUE_EPHEMERAL: return with.of_ephemeral;
    case UNIQUE_PLAIN: return with.of_plain;
    default: return UNIQUE_GONE;
  }
}

// `first`, and then `second`.
static modifiers_t modifiers_then(modifiers_t first, modifiers_t second)
{
  return (modifiers_t){modify_unique(first.of_ephemeral, second),
    modify_unique(first.of_plain, second)};
}

// What an `iso` or a `trn` with `eph` is.
static unique_state_t unique_of(token_id eph)
{
  return modify_unique(UNIQUE_PLAIN, modifiers_of(eph));
}

// What typealias_top_parts finds.
enum
{
  // A part that can be an `iso` or a `trn`, and one that can be an `iso^` or a
  // `trn^`.
  TOP_PLAIN = 1 << 0,
  TOP_EPHEMERAL = 1 << 1,

  // The alias has to be opened to get a capability: it has an intersection, or
  // it's only a tuple or a bare type.
  TOP_NEEDS_OPEN = 1 << 2,

  // The alias is only tuples with the same number of elements in a union. With
  // a capability, they can become one tuple.
  TOP_TUPLES = 1 << 3,

  // The search couldn't look at each part, so only opening the alias gives the
  // right type.
  TOP_UNKNOWN = 1 << 4
};

// The most parts that one search looks at. Aliases that use the one below them
// twice double the number with each level.
#define TOP_PARTS_MAX (1 << 16)

// A reference whose definition is being searched. Its type arguments replace
// the type parameters in that definition.
typedef struct alias_args_t
{
  ast_t* ref;
  const struct alias_args_t* outer;
} alias_args_t;

typedef struct top_parts_t
{
  unsigned parts;
  size_t steps;

  // Outside of other tuples: how many tuples there are, and the number of
  // elements of each one.
  size_t tuples;
  size_t tuple_size;

  // Whether there is a bare type outside of tuples.
  bool bare;

  // Whether there is any other type outside of tuples, or a tuple with another
  // number of elements.
  bool other;

  // Set for the right side of a viewpoint. Its capabilities come from the whole
  // viewpoint.
  bool shape_only;

  // For each alias without a type parameter in its type arguments, a bit for
  // each case of place and modifiers that it was searched in. A repeated one
  // adds nothing.
  alias_memo_t* searched;
  pass_opt_t* opt;
} top_parts_t;

// Puts `modifier` after `*cap` and `*eph`, a single capability, and gives the
// form that the result has in a type: an `iso!` is a `tag`.
static void modify_cap(token_id* cap, token_id* eph, token_id modifier)
{
  if((*cap == TK_ISO) || (*cap == TK_TRN))
  {
    unique_state_t state = modify_unique(unique_of(*eph),
      modifiers_of(modifier));

    if(state == UNIQUE_GONE)
      *cap = (*cap == TK_ISO) ? TK_TAG : TK_BOX;

    *eph = (state == UNIQUE_EPHEMERAL) ? TK_EPHEMERAL : TK_NONE;
  } else {
    *eph = TK_NONE;
  }
}

static void add_unique(top_parts_t* top, token_id cap, token_id eph,
  modifiers_t with)
{
  if((cap != TK_ISO) && (cap != TK_TRN))
    return;

  unique_state_t state = modify_unique(unique_of(eph), with);

  if(state == UNIQUE_EPHEMERAL)
    top->parts |= TOP_EPHEMERAL;
  else if(state == UNIQUE_PLAIN)
    top->parts |= TOP_PLAIN;
}

static void add_cap(top_parts_t* top, token_id cap, token_id eph,
  modifiers_t with)
{
  cap_member_t members[CAP_MEMBERS_MAX];
  int count = cap_members(cap, eph, members);

  for(int i = 0; i < count; i++)
    add_unique(top, members[i].cap, members[i].eph, with);
}

// Replaces each type parameter of an alias in `*astp`, a viewpoint, by its type
// argument, except inside the type arguments of other types, which make no
// difference for the capabilities, and opens the aliases in it. Opening one of
// those can't need the parts of the alias that is being searched. That alias
// would refer to itself outside of type arguments, and that isn't valid. Returns
// false if there is no type argument, or if an alias can't be opened.
static bool put_alias_args(ast_t** astp, const alias_args_t* args,
  pass_opt_t* opt)
{
  ast_t* type = *astp;

  if(ast_id(type) == TK_TYPEALIASREF)
  {
    ast_t* opened = typealias_unfold(type);

    if(opened == NULL)
      return false;

    if(!put_alias_args(&opened, args, opt))
    {
      ast_free_unattached(opened);
      return false;
    }

    ast_replace(astp, opened);
    return true;
  }

  if(ast_id(type) == TK_NOMINAL)
    return true;

  if((ast_id(type) == TK_TYPEPARAMREF) &&
    is_alias_typeparam((ast_t*)ast_data(type)))
  {
    if(args == NULL)
      return false;

    ast_t* arg = ast_dup(ast_childidx(ast_childidx(args->ref, 1),
      ast_index((ast_t*)ast_data(type))));

    if(!put_alias_args(&arg, args->outer, opt))
    {
      ast_free_unattached(arg);
      return false;
    }

    ast_t* result = reify_typeparamref_typearg(type, arg, opt);

    if(result != arg)
      ast_free_unattached(arg);

    ast_replace(astp, result);
    return true;
  }

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
  {
    if(!put_alias_args(&c, args, opt))
      return false;
  }

  return true;
}

// Adds the capabilities that a value of `type` can have, a viewpoint or a type
// parameter that isn't from an alias.
static void add_possible_caps(top_parts_t* top, ast_t* type, modifiers_t with)
{
  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;

  if(!viewpoint_possible_caps(type, caps, ephs, &count, top->opt))
  {
    top->parts |= TOP_UNKNOWN;
    return;
  }

  for(int i = 0; i < count; i++)
    add_unique(top, caps[i], ephs[i], with);
}

// Sets `own` to the chain of `!` and `^` on `type`, a reference to a type
// parameter of an alias. If `type` has a capability that replaces the one of
// the type argument, sets `cap` instead. Returns false if it has other changes.
static bool typeparam_changes(ast_t* type, modifiers_t* own, cap_member_t* cap)
{
  *own = modifiers_of(TK_NONE);
  *cap = (cap_member_t){TK_NONE, TK_NONE};

  if(type_starts_with_pending_capset(type) || cap_series_has_view(type))
    return false;

  if(cap_series_empty(type))
  {
    *own = modifiers_of(type_eph(type));
    return true;
  }

  if(!cap_series_eph_only(type))
    return cap_series_last_conversion_resolved(type, &cap->cap, &cap->eph);

  token_id modifiers[CAP_MODIFIERS_MAX];
  int count = cap_series_modifiers(type, modifiers);

  for(int i = 0; i < count; i++)
    *own = modifiers_then(*own, modifiers_of(modifiers[i]));

  return count >= 0;
}

// Whether the reference `type` was searched in the same place with the same
// modifiers before. Records it if not.
static bool was_searched(top_parts_t* top, ast_t* type, modifiers_t with,
  bool in_tuple)
{
  if(type_has_typeparamref(type))
    return false;

  // The modifiers make no difference for the shape.
  unsigned index = top->shape_only ? 0 :
    (1 + ((unsigned)with.of_ephemeral * 3) + (unsigned)with.of_plain);
  uintptr_t bit = (uintptr_t)1 << ((index * 2) + (in_tuple ? 1 : 0));
  const void* found = NULL;
  alias_memo_get(top->searched, type, &found);

  if(((uintptr_t)found & bit) != 0)
    return true;

  alias_memo_add(&top->searched, type, (const void*)((uintptr_t)found | bit));
  return false;
}

// Adds the TOP_ flags for `type` to `top`. This doesn't unfold anything,
// because an unfold can put a modifier on the same alias again. `args` has the
// type arguments for the type parameters in `type`, or is NULL. `with` is the
// chain of `!` and `^` around it. If `fixed` isn't NULL, each part has that
// capability in place of its own, and `with` is for that one.
static void add_top_parts(top_parts_t* top, ast_t* type,
  const alias_args_t* args, modifiers_t with, const cap_member_t* fixed,
  bool in_tuple)
{
  if((type == NULL) || (++top->steps > TOP_PARTS_MAX))
  {
    top->parts |= TOP_UNKNOWN;
    return;
  }

  ast_t* next = NULL;
  modifiers_t own;
  cap_member_t own_cap;
  alias_args_t inner;

  switch(ast_id(type))
  {
    case TK_ISECTTYPE:
      top->parts |= TOP_NEEDS_OPEN;
      // fallthrough

    case TK_UNIONTYPE:
    case TK_TUPLETYPE:
      if((ast_id(type) == TK_TUPLETYPE) && !in_tuple)
      {
        size_t size = ast_childcount(type);
        top->other = top->other ||
          ((top->tuples > 0) && (top->tuple_size != size));
        top->tuples++;
        top->tuple_size = size;
        in_tuple = true;
      }

      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
        add_top_parts(top, c, args, with, fixed, in_tuple);

      return;

    case TK_TYPEALIASREF:
      if((fixed == NULL) && was_searched(top, type, with, in_tuple))
        return;

      own = modifiers_of(type_eph(type));
      own_cap = (cap_member_t){type_cap(type), type_eph(type)};
      inner = (alias_args_t){type, args};
      args = &inner;
      next = typealias_body((ast_t*)ast_data(type));
      break;

    case TK_TYPEPARAMREF:
      if(!is_alias_typeparam((ast_t*)ast_data(type)))
        break;

      if((args == NULL) || !typeparam_changes(type, &own, &own_cap))
      {
        top->parts |= TOP_UNKNOWN;
        return;
      }

      next = ast_childidx(ast_childidx(args->ref, 1),
        ast_index((ast_t*)ast_data(type)));
      args = args->outer;
      break;

    default: {}
  }

  if((ast_id(type) == TK_TYPEALIASREF) || (next != NULL))
  {
    // A capability further out replaces this one, and each modifier inside it.
    if(fixed == NULL)
    {
      if(own_cap.cap != TK_NONE)
        fixed = &own_cap;
      else
        with = modifiers_then(own, with);
    }

    add_top_parts(top, next, args, with, fixed, in_tuple);
    return;
  }

  if(is_bare_nominal(type))
  {
    top->bare = top->bare || !in_tuple;
    return;
  }

  if(ast_id(type) == TK_ARROW)
  {
    bool outer = top->shape_only;
    top->shape_only = true;
    add_top_parts(top, ast_childidx(type, 1), args, with, fixed, in_tuple);
    top->shape_only = outer;
  } else {
    top->other = top->other || !in_tuple;
  }

  if(top->shape_only)
    return;

  if(fixed != NULL)
  {
    add_cap(top, fixed->cap, fixed->eph, with);
    return;
  }

  if(ast_id(type) == TK_NOMINAL)
  {
    add_cap(top, type_cap(type), type_eph(type), with);
    return;
  }

  if(ast_id(type) != TK_ARROW)
  {
    add_possible_caps(top, type, with);
    return;
  }

  ast_t* view = ast_dup(type);

  if(put_alias_args(&view, args, top->opt) && (ast_id(view) == TK_ARROW))
    add_possible_caps(top, view, with);
  else
    top->parts |= TOP_UNKNOWN;

  ast_free_unattached(view);
}

// The TOP_ flags of `ref`, a reference to a recursive alias, without the
// capability and the modifier of `ref` itself.
static unsigned typealias_top_parts(ast_t* ref, pass_opt_t* opt)
{
  // Not kept if it depends on a type parameter's constraint, which can change.
  bool keep = !type_has_typeparamref(ref);
  ast_t* plain = ref;

  if((type_cap(ref) != TK_NONE) || (type_eph(ref) != TK_NONE))
  {
    plain = ast_dup(ref);
    type_replace_cap_eph(plain, TK_NONE, TK_NONE);
  }

  unsigned parts;

  if(!keep || !program_alias_parts(plain, &parts))
  {
    top_parts_t top;
    memset(&top, 0, sizeof(top_parts_t));
    top.opt = opt;
    add_top_parts(&top, plain, NULL, modifiers_of(TK_NONE), NULL, false);
    parts = top.parts;
    alias_memo_free(top.searched);

    if(!top.other && (top.bare != (top.tuples > 0)))
      parts |= (top.tuples > 1) ? TOP_TUPLES : TOP_NEEDS_OPEN;

    if(keep)
      program_set_alias_parts(plain, parts);
  }

  if(plain != ref)
    ast_free_unattached(plain);

  return parts;
}

static bool modifiers_agree(modifiers_t a, modifiers_t b, unsigned parts)
{
  if((parts & TOP_UNKNOWN) != 0)
    return false;

  return (((parts & TOP_EPHEMERAL) == 0) ||
    (a.of_ephemeral == b.of_ephemeral)) &&
    (((parts & TOP_PLAIN) == 0) || (a.of_plain == b.of_plain));
}

bool typealias_caps_agree(ast_t* a, ast_t* b, pass_opt_t* opt)
{
  token_id a_cap = type_cap(a);
  token_id a_eph = type_eph(a);
  token_id b_cap = type_cap(b);
  token_id b_eph = type_eph(b);

  if((a_cap == b_cap) && (a_eph == b_eph))
    return true;

  if((a_cap == TK_NONE) || (b_cap == TK_NONE))
    return (a_cap == b_cap) && is_recursive_ref(a) &&
      modifiers_agree(modifiers_of(a_eph), modifiers_of(b_eph),
        typealias_top_parts(a, opt));

  if(is_cap_set(a_cap) || is_cap_set(b_cap))
    return false;

  modify_cap(&a_cap, &a_eph, TK_NONE);
  modify_cap(&b_cap, &b_eph, TK_NONE);
  return (a_cap == b_cap) && (a_eph == b_eph);
}

bool typealias_keeps_cap(ast_t* typealiasref, pass_opt_t* opt)
{
  return is_recursive_ref(typealiasref) &&
    ((typealias_top_parts(typealiasref, opt) &
      (TOP_NEEDS_OPEN | TOP_TUPLES | TOP_UNKNOWN)) == 0);
}

bool typealias_needs_open(ast_t* typealiasref, pass_opt_t* opt)
{
  return (type_cap(typealiasref) != TK_NONE) &&
    ((typealias_top_parts(typealiasref, opt) & TOP_NEEDS_OPEN) != 0);
}

ast_t* typealias_modified(ast_t* typealiasref, token_id modifier,
  pass_opt_t* opt)
{
  pony_assert(is_recursive_ref(typealiasref));
  token_id cap = type_cap(typealiasref);
  token_id eph = type_eph(typealiasref);
  modifiers_t with = modifiers_of(modifier);

  if(cap == TK_NONE)
  {
    static const token_id forms[] = {TK_NONE, TK_ALIASED, TK_EPHEMERAL};
    unsigned parts = typealias_top_parts(typealiasref, opt);
    with = modifiers_then(modifiers_of(eph), with);
    size_t i = 0;

    while((i < 3) && !modifiers_agree(with, modifiers_of(forms[i]), parts))
      i++;

    if(i == 3)
      return NULL;

    eph = forms[i];
  } else {
    if(is_cap_set(cap))
      return NULL;

    modify_cap(&cap, &eph, modifier);
  }

  if((cap == type_cap(typealiasref)) && (eph == type_eph(typealiasref)))
    return typealiasref;

  ast_t* modified = ast_dup(typealiasref);
  type_replace_cap_eph(modified, cap, eph);
  return modified;
}

ast_t* typealias_defer_modifier(ast_t* typealiasref, token_id modifier)
{
  pony_assert(ast_id(typealiasref) == TK_TYPEALIASREF);

  if(typealias_unfolding(typealiasref))
  {
    // The modifier can be there already, from the type parameter's capability.
    token_id eph = type_eph(typealiasref);

    if((eph != TK_NONE) && (eph != modifier))
      return NULL;

    ast_t* modified = ast_dup(typealiasref);
    type_set_eph(modified, modifier);
    return modified;
  }

  if(program_aliases_checked((ast_t*)ast_data(typealiasref)))
    return NULL;

  ast_t* modified = ast_dup(typealiasref);

  if(!modify_ref(modified, modifier))
  {
    ast_free_unattached(modified);
    return NULL;
  }

  ast_setflag(modified, AST_FLAG_DEFERRED_MODIFIER);
  return modified;
}

static ast_t* typealias_unfold_impl(ast_t* typealiasref, unfold_mode_t mode,
  bool flat);

// Whether an alias with the definition body `body` can stand for a union or
// intersection of the kind `kind`.
static bool may_be_kind(ast_t* body, token_id kind)
{
  switch(ast_id(body))
  {
    case TK_TYPEPARAMREF:
    case TK_ARROW:
      // The type argument, or what the viewpoint gives, can be any kind of
      // type.
      return true;

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      if(ast_id(body) == kind)
        return true;

      // A union can become an intersection. With `type Twice[X] is (X | X)`
      // and an intersection `I`, `Twice[I]` is `I`. That happens only if all
      // the members become the same type, which isn't an intersection if one of
      // them is a nominal type or a tuple.
      for(ast_t* child = ast_child(body); child != NULL;
        child = ast_sibling(child))
      {
        if((ast_id(child) == TK_NOMINAL) || (ast_id(child) == TK_TUPLETYPE))
          return false;
      }

      return true;

    default:
      return false;
  }
}

static ast_t* referenced_body(ast_t* typealiasref)
{
  return typealias_body((ast_t*)ast_data(typealiasref));
}

// Whether the alias `typealiasref` can stand for a union or intersection of the
// kind `kind`, from the definitions of the aliases it names. Unfolding it can
// still give another kind. False if the alias is recursive, or if its
// definition is a recursive alias, directly or through other aliases: a walk
// that stops when it meets the same recursive alias again has to reach the
// reference.
static bool may_unfold_to(ast_t* typealiasref, token_id kind)
{
  // The names pass unfolds an alias when it fills in a default type argument.
  // Before the names are resolved, two members with the same name can be
  // different types, and an alias can still expand to itself.
  if(!program_aliases_checked((ast_t*)ast_data(typealiasref)))
    return false;

  ast_t* body = typealiasref;

  while(ast_id(body) == TK_TYPEALIASREF)
    body = referenced_body(body);

  if(!may_be_kind(body, kind))
    return false;

  for(body = typealiasref; ast_id(body) == TK_TYPEALIASREF;
    body = referenced_body(body))
  {
    if(is_recursive_ref(body))
      return false;
  }

  return true;
}

// Unfold `ref`, a member of a union or intersection that an unfold with `mode`
// gives. Keeps a recursive alias that comes from a type argument as a
// reference. An unfold that defers viewpoints can't do that.
static ast_t* unfold_nested_member(ast_t* ref, unfold_mode_t mode)
{
  return typealias_unfold_impl(ref, (mode == UNFOLD_DEFER_ARROWS) ?
    UNFOLD_DEFER_ARROWS : UNFOLD_KEEP_RECURSIVE, false);
}

// Add the members of the union or intersection `type` to `flat`, which is the
// same kind of type. A nested type of that kind, or an alias to one, adds its
// own members instead. `seen` has the aliases whose members were added, which
// add nothing when they repeat. `added` has the members that those aliases add,
// for add_member_copy. `in_alias` is whether `type` was reached through one of
// those aliases. Only then does add_member_copy limit the copies of a member.
static void add_flat_members(ast_t* flat, ast_t** last, ast_t* type,
  bool in_alias, alias_memo_t** seen, alias_memo_t** added, unfold_mode_t mode)
{
  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    ast_t* nested = (ast_id(child) == ast_id(flat)) ? child : NULL;

    if(ast_id(child) == TK_TYPEALIASREF)
    {
      const void* ignored;

      if(alias_memo_get(*seen, child, &ignored))
        continue;

      if(may_unfold_to(child, ast_id(flat)))
        nested = unfold_nested_member(child, mode);

      if((nested != NULL) && (ast_id(nested) == ast_id(flat)))
      {
        alias_memo_add(seen, child, NULL);
      } else {
        ast_free_unattached(nested);
        nested = NULL;
      }
    }

    if(nested != NULL)
    {
      add_flat_members(flat, last, nested, in_alias || (nested != child), seen,
        added, mode);

      if(nested != child)
        ast_free_unattached(nested);

      continue;
    }

    if(!in_alias || add_member_copy(added, child, ast_id(flat), *last))
      ast_list_append(flat, last, child);
  }
}

// Whether `type` is a union or intersection with a member that flatten_aliases
// can replace.
static bool has_members_to_flatten(ast_t* type)
{
  if((ast_id(type) != TK_UNIONTYPE) && (ast_id(type) != TK_ISECTTYPE))
    return false;

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if((ast_id(child) == ast_id(type)) || (ast_id(child) == TK_TYPEALIASREF))
      return true;
  }

  return false;
}

// Whether `type` is an alias reference or has one as a member.
static bool alias_in_members(ast_t* type)
{
  if(ast_id(type) == TK_TYPEALIASREF)
    return true;

  if((ast_id(type) != TK_UNIONTYPE) && (ast_id(type) != TK_ISECTTYPE))
    return false;

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if(alias_in_members(child))
      return true;
  }

  return false;
}

static bool alias_in_typeargs(ast_t* typealiasref)
{
  for(ast_t* arg = ast_child(ast_childidx(typealiasref, 1)); arg != NULL;
    arg = ast_sibling(arg))
  {
    if(alias_in_members(arg))
      return true;
  }

  return false;
}

// An unfold makes a type flat if a walk through its aliases comes to more than
// MAX_REPEATS references, on top of MAX_VISITS_EACH for each different one. In
// a flat type the members have lost the groups that the aliases gave them.
// The method that a partial application on an intersection uses can depend on
// those (#4088), and so can a call on members with different numbers of
// parameters (#7243). So a type with few repeats stays as it is written.
#define MAX_VISITS_EACH 4
#define MAX_REPEATS 64

// The most different references that a type can have for an unfold to make it
// flat, because a flat type takes a visit to each of them. Each reference can
// have other type arguments than all the others, and their number can double
// with each level of aliases.
#define MAX_REFERENCES 1024

#define VISITS_UNKNOWN ((size_t)-1)

typedef struct alias_arg_t
{
  // As reference_hash gives it.
  size_t hash;
  // As count_visits gives it, or VISITS_UNKNOWN. The body can use the parameter
  // many times, and the argument can use parameters of the scope around it in
  // the same way. Without a record, the work multiplies with each level.
  size_t visits;
} alias_arg_t;

// What the type parameters stand for in the body of the alias that `ref` names.
typedef struct alias_scope_t
{
  ast_t* ref;
  // One for each type argument of `ref`.
  alias_arg_t* args;
  const struct alias_scope_t* outer;
} alias_scope_t;

static int scope_index(const alias_scope_t* scope, ast_t* typeparamref)
{
  if(scope == NULL)
    return -1;

  return typeparam_root_index(ast_childidx((ast_t*)ast_data(scope->ref), 1),
    typeparam_root((ast_t*)ast_data(typeparamref)));
}

static bool scope_hash(ast_t* typeparamref, size_t* hash, void* env)
{
  const alias_scope_t* scope = (const alias_scope_t*)env;
  int index = scope_index(scope, typeparamref);

  if(index < 0)
    return false;

  *hash = scope->args[index].hash;

  // A `^`, a `!` or a recorded change makes another type of the argument.
  ast_t* eph = ast_childidx(typeparamref, 2);

  if((ast_id(eph) != TK_NONE) || !cap_series_empty(typeparamref))
  {
    for(ast_t* c = ast_childidx(typeparamref, 1); c != NULL; c = ast_sibling(c))
      *hash = (*hash * 31) + type_tree_hash(c);
  }

  return true;
}

// A hash of `type` in which a reference to a type parameter of the alias counts
// as the type argument that it stands for.
static size_t reference_hash(ast_t* type, const alias_scope_t* scope)
{
  type_tree_hook_t hook = {NULL, scope_hash, (void*)scope};
  return type_tree_hash_hooked(type, &hook);
}

// A reference that a walk came to, by its hash. Two references with the same
// hash count as one. That can only change whether the type is flat.
typedef struct reached_ref_t
{
  size_t hash;
  // How many references a walk through it comes to, with the reference itself.
  size_t visits;
} reached_ref_t;

static size_t reached_ref_hash(reached_ref_t* r)
{
  return r->hash;
}

static bool reached_ref_cmp(reached_ref_t* a, reached_ref_t* b)
{
  return a->hash == b->hash;
}

static void reached_ref_free(reached_ref_t* r)
{
  POOL_FREE(reached_ref_t, r);
}

DECLARE_HASHMAP(reached_refs, reached_refs_t, reached_ref_t);
DEFINE_HASHMAP(reached_refs, reached_refs_t, reached_ref_t, reached_ref_hash,
  reached_ref_cmp, reached_ref_free);

typedef struct repeats_t
{
  reached_refs_t reached;
  // How many different references the walk came to.
  size_t count;
  // Whether there are more than MAX_REFERENCES of them.
  bool too_many;
} repeats_t;

// More visits than this don't change the answer of needs_flat.
#define MAX_VISITS ((MAX_VISITS_EACH * MAX_REFERENCES) + MAX_REPEATS + 1)

// How many references a walk through the members of `type`, and through the
// aliases in it, comes to, up to MAX_VISITS. A reference that repeats counts
// each time. This goes through it once and records the number, because the
// number of visits can double with each level of aliases. Members count as
// they are written, so with `type Both[X] is (X & X)`, `Both[A]` counts `A`
// twice. A viewpoint isn't followed: the members of the same alias differ
// after different viewpoints.
static size_t count_visits(ast_t* type, const alias_scope_t* scope,
  repeats_t* search)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      size_t visits = 0;

      for(ast_t* child = ast_child(type); (child != NULL) && !search->too_many;
        child = ast_sibling(child))
      {
        visits += count_visits(child, scope, search);

        if(visits > MAX_VISITS)
          visits = MAX_VISITS;
      }

      return visits;
    }

    case TK_TYPEPARAMREF:
    {
      int index = scope_index(scope, type);

      if(index < 0)
        return 0;

      alias_arg_t* arg = &scope->args[index];

      if(arg->visits == VISITS_UNKNOWN)
      {
        arg->visits = count_visits(
          ast_childidx(ast_childidx(scope->ref, 1), (size_t)index),
          scope->outer, search);
      }

      return arg->visits;
    }

    case TK_TYPEALIASREF:
    {
      if(ast_checkflag(ast_childidx(type, 1), AST_FLAG_DEFAULT_DEFERRED))
        return 1;

      reached_ref_t key = {reference_hash(type, scope), 0};
      size_t map_index = HASHMAP_UNKNOWN;
      reached_ref_t* known = reached_refs_get(&search->reached, &key,
        &map_index);

      if(known != NULL)
        return known->visits;

      if(search->count == MAX_REFERENCES)
      {
        search->too_many = true;
        return 0;
      }

      search->count++;
      ast_t* typeargs = ast_childidx(type, 1);
      size_t count = ast_childcount(typeargs);
      alias_scope_t inner = {type, NULL, scope};

      if(count > 0)
      {
        inner.args =
          (alias_arg_t*)ponyint_pool_alloc_size(count * sizeof(alias_arg_t));
        size_t i = 0;

        for(ast_t* arg = ast_child(typeargs); arg != NULL;
          arg = ast_sibling(arg))
        {
          inner.args[i].hash = reference_hash(arg, scope);
          inner.args[i++].visits = VISITS_UNKNOWN;
        }
      }

      size_t visits = count_visits(referenced_body(type), &inner, search) + 1;

      if(visits > MAX_VISITS)
        visits = MAX_VISITS;

      if(count > 0)
        ponyint_pool_free_size(count * sizeof(alias_arg_t), inner.args);

      reached_ref_t* r = POOL_ALLOC(reached_ref_t);
      r->hash = key.hash;
      r->visits = visits;
      reached_refs_put(&search->reached, r);
      return visits;
    }

    default:
      // The type arguments of a class and the elements of a tuple aren't
      // members.
      return 0;
  }
}

bool alias_repeats_often(size_t visits, size_t count)
{
  return visits > ((MAX_VISITS_EACH * count) + MAX_REPEATS);
}

// Whether an unfold of `typealiasref` makes a union or intersection flat.
// Without that, a walk that goes through the aliases takes twice as long with
// each level of aliases that use the level below twice.
static bool needs_flat(ast_t* typealiasref)
{
  ast_t* def = (ast_t*)ast_data(typealiasref);

  // As in may_unfold_to, leave the aliases alone in the names pass.
  if(!program_aliases_checked(def))
    return false;

  // An alias in a type argument can repeat many times. For any other reference,
  // look at the body by itself, so that the answer is the same for all of them.
  // This misses the repeats that come from equal type arguments, so a type that
  // has very many of those can stay as it is written.
  bool record = !alias_in_typeargs(typealiasref);
  bool flat;

  if(record && program_alias_answer(def, ALIAS_REPEATS_OFTEN, &flat))
    return flat;

  repeats_t search;
  reached_refs_init(&search.reached, 8);
  search.count = 0;
  search.too_many = false;
  size_t visits = count_visits(record ? typealias_body(def) : typealiasref,
    NULL, &search);
  flat = !search.too_many && alias_repeats_often(visits, search.count);
  reached_refs_destroy(&search.reached);

  if(record)
    program_set_alias_answer(def, ALIAS_REPEATS_OFTEN, flat);

  return flat;
}

static ast_t* flatten_aliases(ast_t* type, unfold_mode_t mode)
{
  pony_assert((ast_id(type) == TK_UNIONTYPE) ||
    (ast_id(type) == TK_ISECTTYPE));

  ast_t* flat = ast_from(type, ast_id(type));
  ast_t* last = NULL;
  alias_memo_t* seen = NULL;
  alias_memo_t* added = NULL;
  add_flat_members(flat, &last, type, false, &seen, &added, mode);
  alias_memo_free(seen);
  alias_memo_free(added);
  return flat;
}

size_t typealias_unfold_count(void)
{
  return unfold_count;
}

bool typealias_unfolds_flat(ast_t* typealiasref)
{
  pony_assert(ast_id(typealiasref) == TK_TYPEALIASREF);
  return needs_flat(typealiasref);
}

ast_t* typealias_flatten(ast_t* type)
{
  return has_members_to_flatten(type) ?
    flatten_aliases(type, UNFOLD_ALL) : NULL;
}

static void unfold_enter()
{
  if(unfold_depth++ == 0)
  {
    unfold_defs_init(&unfolding, 8);
    unfold_memo_map_init(&unfold_memo, 8);
  }
}

static void unfold_leave()
{
  if(--unfold_depth == 0)
  {
    unfold_defs_destroy(&unfolding);
    unfold_memo_map_destroy(&unfold_memo);
    temp_entries = NULL;
  }
}

void unfold_scope_begin()
{
  unfold_scopes++;
  unfold_enter();
}

void unfold_scope_end()
{
  unfold_leave();
  unfold_scopes--;
}

size_t unfold_scope_count()
{
  return unfold_scopes;
}

void unfold_temp_typeparam_enter()
{
  temp_depth++;
}

void unfold_temp_typeparam_leave()
{
  pony_assert(temp_depth > 0);
  temp_depth--;

  while((temp_entries != NULL) && (temp_entries->temp_depth > temp_depth))
  {
    unfold_memo_entry_t* e = temp_entries;
    temp_entries = e->older_temp;
    unfold_memo_map_remove(&unfold_memo, e);
    unfold_memo_free(e);
  }
}

// A call of unfold_alias that hasn't returned yet.
typedef struct unfold_call_t
{
  unfold_memo_entry_t* key;
  size_t chain;
  size_t min_observed_chain;
  bool hit_deferred;
  struct unfold_call_t* outer;
} unfold_call_t;

static __pony_thread_local unfold_call_t* unfold_calls;

static void unfold_observe_chain(size_t observed_chain)
{
  if((unfold_calls != NULL) &&
    (observed_chain < unfold_calls->min_observed_chain))
    unfold_calls->min_observed_chain = observed_chain;
}

static bool is_being_unfolded(unfold_memo_entry_t* key)
{
  for(unfold_call_t* c = unfold_calls; c != NULL; c = c->outer)
  {
    if((c->key->hash == key->hash) && unfold_memo_cmp(c->key, key))
    {
      unfold_observe_chain(c->chain);
      return true;
    }
  }

  return false;
}

bool type_has_errortype(ast_t* ast)
{
  if(ast == NULL)
    return false;

  if(ast_id(ast) == TK_ERRORTYPE)
    return true;

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    if(type_has_errortype(child))
      return true;
  }

  return false;
}

static ast_t* unfold_alias(ast_t* typealiasref, unfold_mode_t mode, bool flat,
  typealias_precheck_t** prechecks)
{
  pony_assert(ast_id(typealiasref) == TK_TYPEALIASREF);
  pony_assert((mode == UNFOLD_DEFER_ISECT_ARROWS) == (prechecks != NULL));

  if(ast_checkflag(ast_childidx(typealiasref, 1), AST_FLAG_DEFAULT_DEFERRED))
  {
    if(unfold_calls != NULL)
      unfold_calls->hit_deferred = true;

    return NULL;
  }

  ast_t* canon_anchor = (ast_data(typealiasref) != NULL) ?
    (ast_t*)ast_data(typealiasref) : typealiasref;
  bool check_err = program_has_type_errortype(canon_anchor);

  if(check_err && type_has_errortype(ast_childidx(typealiasref, 1)))
    return NULL;

  unfold_count++;
  flat = flat && needs_flat(typealiasref);

  bool defer_arrows = (mode == UNFOLD_DEFER_ARROWS) ||
    (mode == UNFOLD_DEFER_ISECT_ARROWS);

  // Bare `!`/`^` modifiers must apply to reduced types so arrow viewpoints are
  // resolved before aliasing or consuming. When collecting intersection
  // prechecks, record the unmodified reference first so pre-reduction arrows
  // are still checked.
  if(defer_arrows && (bare_modifier(typealiasref) != TK_NONE))
  {
    if(mode == UNFOLD_DEFER_ISECT_ARROWS)
    {
      ast_t* stripped = ast_dup(typealiasref);
      ast_setid(ast_childidx(stripped, 3), TK_NONE);
      record_isect_precheck_owned(prechecks, stripped,
        TYPEALIAS_PRECHECK_INHERIT);
      prechecks = NULL;
    }

    mode = UNFOLD_ALL;
    defer_arrows = false;
  }

  // A chain that reaches the same definition with the same type arguments
  // twice is a cycle. A nested use of the same alias, as in `Id[Id[A]]`,
  // reaches it with other type arguments.
  unfold_enter();

  unfold_memo_entry_t key;
  key.ref = typealiasref;
  key.mode = mode;
  key.flat = flat;
  key.isects = keeping_isects;
  key.written = using_written_bodies;
  key.elements = alias_keeping_elements();
  key.canon_suppressed = program_is_cap_canon_suppressed(canon_anchor);
  key.in_unsat_check = viewpoint_in_unsat_check();
  key.in_capset_solve = guard_in_capset_solve();
  key.can_query_guard = viewpoint_can_query_guard(pass_active_opt());
  key.canon_gen = program_cap_canon_gen(canon_anchor);
  key.hash = type_tree_hash(typealiasref) + ((size_t)mode * 2) + flat +
    (key.canon_suppressed ? 8 : 0) + (key.isects ? 16 : 0) +
    (key.elements ? 32 : 0) + (key.written ? 64 : 0) +
    (key.in_unsat_check ? 128 : 0) + (key.in_capset_solve ? 256 : 0) +
    (key.can_query_guard ? 512 : 0) + (size_t)(key.canon_gen * 67);

  if(mode != UNFOLD_DEFER_ISECT_ARROWS)
  {
    size_t memo_index = HASHMAP_UNKNOWN;
    unfold_memo_entry_t* known = unfold_memo_map_get(&unfold_memo, &key,
      &memo_index);

    if(known != NULL)
    {
      ast_t* r = (known->unfolded != NULL) ? ast_dup(known->unfolded) : NULL;

      unfold_leave();

      if(r != NULL)
        stamp_private_types(r, typealiasref);

      return r;
    }
  }

  // With `type Al[X] is X!`, a `!` goes on a viewpoint in `A: Al[A->B]`. That
  // needs the capability of A, so it needs this constraint of A again. There's
  // no result then. A constraint that comes down to a viewpoint is an error.
  if(is_being_unfolded(&key))
  {
    unfold_leave();
    return NULL;
  }

  size_t chain = unfold_depth;
  unfold_call_t call = {&key, chain, SIZE_MAX, false, unfold_calls};
  unfold_calls = &call;
  bool hit_deferred = false;
  bool skip_memo = false;

  // The definitions whose links this chain pushed, in order, so that the
  // links can be popped when the chain ends. Bounded by chain length.
  size_t cap = 8;
  size_t count = 0;
  unfold_def_t** pushed = (unfold_def_t**)ponyint_pool_alloc_size(
    cap * sizeof(unfold_def_t*));
  pushed[count++] = unfolding_push(typealiasref, chain);

  // The bare `^` and `!` of the chain's references, outermost first. They
  // apply to the expansion once the chain reaches a type that isn't an
  // alias, innermost first.
  size_t mod_cap = 8;
  size_t mod_count = 0;
  token_id* mods = (token_id*)ponyint_pool_alloc_size(
    mod_cap * sizeof(token_id));
  mods[mod_count++] = bare_modifier(typealiasref);

  ast_t* r_alias = unfold_one(typealiasref, mode, prechecks);

  if((r_alias != NULL) && check_err && type_has_errortype(r_alias))
  {
    skip_memo = true;
    ast_free_unattached(r_alias);
    r_alias = NULL;
  }

  // If the head is itself a TK_TYPEALIASREF (chained alias like
  // `type A is B; type B is (U64, U64)`), unfold transitively until
  // the head is a non-alias. Termination: PASS_TYPEALIAS_RECURSION
  // rejects bare alias-only cycles, and any constructive recursion
  // threads through a TK_NOMINAL typearg position whose head isn't
  // itself an alias — so the loop reaches a non-alias head in
  // finitely many steps for any input that passed legality.
  while((r_alias != NULL) && (ast_id(r_alias) == TK_TYPEALIASREF) &&
    !((mode == UNFOLD_KEEP_RECURSIVE) && is_recursive_ref(r_alias)))
  {
    if(ast_checkflag(ast_childidx(r_alias, 1), AST_FLAG_DEFAULT_DEFERRED))
    {
      hit_deferred = true;
      skip_memo = true;
      ast_free_unattached(r_alias);
      r_alias = NULL;
      break;
    }

    if(check_err && type_has_errortype(ast_childidx(r_alias, 1)))
    {
      skip_memo = true;
      ast_free_unattached(r_alias);
      r_alias = NULL;
      break;
    }

    // Have we seen this reference before on this chain? Before
    // PASS_TYPEALIAS_RECURSION completes, return NULL on a cycle; afterward, a
    // cycle means an alias-only cycle escaped PASS_TYPEALIAS_RECURSION (a
    // compiler bug).
    if(unfolding_contains(r_alias, chain))
    {
      if(program_last_pass_done(canon_anchor) < PASS_TYPEALIAS_RECURSION)
      {
        skip_memo = true;
        ast_free_unattached(r_alias);
        r_alias = NULL;
        break;
      }

      // Report the offending source position before aborting so the
      // diagnostic isn't routed through LLVM's signal handler with
      // no language-level context.
      source_t* src = ast_source(typealiasref);
      const char* file = (src != NULL && src->file != NULL) ? src->file
                                                            : "<unknown>";
      fprintf(stderr,
        "%s:%zu:%zu: compiler internal error: PASS_TYPEALIAS_RECURSION let "
        "an alias-only cycle through; typealias_unfold cannot terminate\n",
        file, ast_line(typealiasref), ast_pos(typealiasref));
      pony_assert(false);
      // Unreachable: PONY_ALWAYS_ASSERT is defined for libponyc, so
      // pony_assert(false) always aborts.
    }

    if(count == cap)
    {
      unfold_def_t** grown = (unfold_def_t**)ponyint_pool_alloc_size(
        cap * 2 * sizeof(unfold_def_t*));
      memcpy(grown, pushed, count * sizeof(unfold_def_t*));
      ponyint_pool_free_size(cap * sizeof(unfold_def_t*), pushed);
      pushed = grown;
      cap *= 2;
    }

    pushed[count++] = unfolding_push(r_alias, chain);

    if(mod_count == mod_cap)
    {
      token_id* grown = (token_id*)ponyint_pool_alloc_size(
        mod_cap * 2 * sizeof(token_id));
      memcpy(grown, mods, mod_count * sizeof(token_id));
      ponyint_pool_free_size(mod_cap * sizeof(token_id), mods);
      mods = grown;
      mod_cap *= 2;
    }

    mods[mod_count++] = bare_modifier(r_alias);

    ast_t* next = unfold_one(r_alias, mode, prechecks);
    ast_free_unattached(r_alias);
    r_alias = next;

    if((r_alias != NULL) && check_err && type_has_errortype(r_alias))
    {
      skip_memo = true;
      ast_free_unattached(r_alias);
      r_alias = NULL;
      break;
    }
  }

  if((r_alias != NULL) && (ast_id(r_alias) == TK_TYPEALIASREF))
  {
    while(mod_count > 0)
    {
      token_id mod = mods[mod_count - 1];

      ast_t* modified = ((mod == TK_NONE) ||
        viewpoint_waits_for_aliases(r_alias)) ? NULL :
        typealias_modified(r_alias, mod, pass_active_opt());

      if(modified == NULL)
      {
        if(!modify_ref(r_alias, mod))
          break;
      }
      else if(modified != r_alias)
      {
        ast_free_unattached(r_alias);
        r_alias = modified;
      }

      mod_count--;
    }

    if(mod_count > 0)
    {
      ast_free_unattached(r_alias);
      r_alias = NULL;
    }
  }

  bool retry_reduced = false;

  if(call.hit_deferred)
  {
    hit_deferred = true;
    skip_memo = true;
    ast_free_unattached(r_alias);
    r_alias = NULL;
  }

  if(defer_arrows && (r_alias != NULL))
  {
    retry_reduced = (ast_id(r_alias) == TK_ARROW) &&
      (viewpoint_recorded_type(r_alias) != NULL) &&
      viewpoint_can_reduce_arrow(r_alias);

    for(size_t i = 0; !retry_reduced && (i < mod_count); i++)
    {
      if(mods[i] != TK_NONE)
        retry_reduced = true;
    }
  }

  if(retry_reduced)
  {
    if(prechecks != NULL)
      record_isect_precheck_owned(prechecks, r_alias,
        TYPEALIAS_PRECHECK_INHERIT);
    else
      ast_free_unattached(r_alias);

    r_alias = NULL;
  } else {
    while((mod_count > 0) && (r_alias != NULL))
    {
      token_id mod = mods[--mod_count];
      ast_t* modified = apply_modifier(r_alias, mod, NULL);

      if(modified != r_alias)
      {
        ast_free_unattached(r_alias);
        r_alias = modified;
      }
    }
  }

  ponyint_pool_free_size(mod_cap * sizeof(token_id), mods);

  if(flat && (r_alias != NULL) && has_members_to_flatten(r_alias))
  {
    ast_t* nested = r_alias;
    r_alias = flatten_aliases(nested, mode);
    ast_free_unattached(nested);
  }

  if(call.hit_deferred)
  {
    hit_deferred = true;
    skip_memo = true;
    ast_free_unattached(r_alias);
    r_alias = NULL;
  }

  // Each definition's links are a stack: a nested unfold pops its own links
  // before this one does.
  while(count > 0)
  {
    unfold_def_t* u = pushed[--count];
    ast_free(u->links[--u->count]);
  }

  ponyint_pool_free_size(cap * sizeof(unfold_def_t*), pushed);

  unfold_calls = call.outer;

  if((hit_deferred || call.hit_deferred) && (unfold_calls != NULL))
    unfold_calls->hit_deferred = true;

  if(!retry_reduced && (unfold_calls != NULL) &&
    (call.min_observed_chain < unfold_calls->min_observed_chain))
    unfold_calls->min_observed_chain = call.min_observed_chain;

  // Recorded before the position stamps, which belong to this reference. With
  // no scope open, the memo ends with the outermost unfold, so that one isn't
  // recorded. Nothing would drop a result that names a temporary type parameter
  // outside its region. Skip caching if this unfold hit an outer active unfold
  // frame (`min_observed_chain < chain`), because its result can depend on
  // which outer alias was unfolding. Precheck-collecting unfolds skip the memo
  // because memo entries store only the unfolded AST, not the recorded
  // prechecks.
  bool names_temp = type_mentions_temp_typeparam(typealiasref);
  bool can_drop = !names_temp || (temp_depth > 0);

  if((mode != UNFOLD_DEFER_ISECT_ARROWS) && !retry_reduced && !skip_memo &&
    (unfold_depth > 1) && can_drop &&
    (call.min_observed_chain >= chain) &&
    (program_cap_canon_gen(canon_anchor) == key.canon_gen) &&
    (program_is_cap_canon_suppressed(canon_anchor) == key.canon_suppressed) &&
    (viewpoint_in_unsat_check() == key.in_unsat_check) &&
    (guard_in_capset_solve() == key.in_capset_solve) &&
    (viewpoint_can_query_guard(pass_active_opt()) == key.can_query_guard))
  {
    unfold_memo_entry_t* e = POOL_ALLOC(unfold_memo_entry_t);
    e->ref = ast_dup(typealiasref);
    e->mode = mode;
    e->flat = flat;
    e->isects = key.isects;
    e->written = key.written;
    e->elements = key.elements;
    e->canon_suppressed = key.canon_suppressed;
    e->in_unsat_check = key.in_unsat_check;
    e->in_capset_solve = key.in_capset_solve;
    e->can_query_guard = key.can_query_guard;
    e->canon_gen = key.canon_gen;
    e->hash = key.hash;
    e->unfolded = (r_alias != NULL) ? ast_dup(r_alias) : NULL;
    e->temp_depth = 0;
    e->older_temp = NULL;
    unfold_memo_map_put(&unfold_memo, e);

    if(names_temp)
    {
      e->temp_depth = temp_depth;
      e->older_temp = temp_entries;
      temp_entries = e;
    }
  }

  unfold_leave();

  if(retry_reduced)
    return unfold_alias(typealiasref, UNFOLD_ALL, flat, NULL);

  if(r_alias != NULL)
    stamp_private_types(r_alias, typealiasref);

  return r_alias;
}

static ast_t* typealias_unfold_impl(ast_t* typealiasref, unfold_mode_t mode,
  bool flat)
{
  ast_t* unfolded = unfold_alias(typealiasref, mode, flat, NULL);
  subtype_count_limited(unfolded);
  return unfolded;
}

ast_t* typealias_unfold(ast_t* typealiasref)
{
  return typealias_unfold_impl(typealiasref, UNFOLD_ALL, true);
}

ast_t* typealias_unfold_nested(ast_t* typealiasref)
{
  return typealias_unfold_impl(typealiasref, UNFOLD_ALL, false);
}

ast_t* typealias_unfold_keep_recursive(ast_t* typealiasref)
{
  pony_assert(!is_recursive_ref(typealiasref));
  return typealias_unfold_impl(typealiasref, UNFOLD_KEEP_RECURSIVE, true);
}

ast_t* typealias_unfold_nested_keep_recursive(ast_t* typealiasref)
{
  pony_assert(!is_recursive_ref(typealiasref));
  return typealias_unfold_impl(typealiasref, UNFOLD_KEEP_RECURSIVE, false);
}

static bool isect_scope_enter(void)
{
  // An unfold in progress can already have replaced an intersection with its
  // only member.
  pony_assert(unfold_depth == unfold_scopes);
  bool saved = keeping_isects;
  keeping_isects = true;
  return saved;
}

static void isect_scope_leave(bool saved)
{
  keeping_isects = saved;
}

ast_t* typealias_unfold_keep_isects(ast_t* typealiasref)
{
  bool saved = isect_scope_enter();
  ast_t* unfolded = typealias_unfold_nested(typealiasref);
  isect_scope_leave(saved);
  return unfolded;
}

ast_t* typealias_unfold_keep_isects_defer_arrows(ast_t* typealiasref,
  typealias_precheck_t** prechecks_out)
{
  pony_assert(prechecks_out != NULL);
  *prechecks_out = NULL;
  bool saved = isect_scope_enter();
  bool saved_written = using_written_bodies;
  using_written_bodies = true;
  ast_t* unfolded = unfold_alias(typealiasref, UNFOLD_DEFER_ISECT_ARROWS,
    false, prechecks_out);
  subtype_count_limited(unfolded);
  using_written_bodies = saved_written;
  isect_scope_leave(saved);
  return unfolded;
}

ast_t* typealias_reify_keep_isects(ast_t* ast, ast_t* typeparams,
  ast_t* typeargs, pass_opt_t* opt, typealias_precheck_t** prechecks_out)
{
  if(prechecks_out != NULL)
    *prechecks_out = NULL;

  bool saved = isect_scope_enter();
  bool saved_written = using_written_bodies;
  using_written_bodies = true;
  ast_t* reified = reify_defer_isect_arrows(ast, typeparams, typeargs, opt,
    true, prechecks_out);
  using_written_bodies = saved_written;
  isect_scope_leave(saved);
  return reified;
}

ast_t* typealias_view_keep_isects(ast_t* arrow, pass_opt_t* opt)
{
  bool saved = isect_scope_enter();
  bool saved_written = using_written_bodies;
  using_written_bodies = true;
  ast_t* copy = NULL;

  if(reify_needs_arrow_left_reduction(arrow))
  {
    copy = ast_dup(arrow);
    reify_reduce_arrow_lefts(copy, opt);
    arrow = copy;
  }

  ast_t* viewed = viewpoint_reduce(arrow, ast_child(arrow), false, opt);
  ast_free_unattached(copy);
  using_written_bodies = saved_written;
  isect_scope_leave(saved);
  return viewed;
}

void typealias_reduce_all_arrows_keep_isects(ast_t** astp, bool in_typeargs,
  pass_opt_t* opt)
{
  bool saved = isect_scope_enter();
  bool saved_written = using_written_bodies;
  using_written_bodies = true;
  reify_reduce_all_arrows(astp, in_typeargs, opt);
  using_written_bodies = saved_written;
  isect_scope_leave(saved);
}

bool typealias_keeping_isects()
{
  return keeping_isects;
}

// Takes ownership of unattached `owned` and optional `owned_temps`.
static void record_isect_precheck_owned_ex(typealias_precheck_t** prechecks,
  ast_t* owned, ast_t* owned_temps, typealias_precheck_amp_t amp_kind,
  bool only_in_nominal)
{
  pony_assert(prechecks != NULL);

  if(owned == NULL)
  {
    ast_free_unattached(owned_temps);
    return;
  }

  typealias_precheck_t* node = POOL_ALLOC(typealias_precheck_t);
  node->type = owned;
  node->owned_temps = owned_temps;
  node->amp = amp_kind;
  node->only_in_nominal = only_in_nominal;
  node->next = *prechecks;
  *prechecks = node;
}

static void record_isect_precheck_owned(typealias_precheck_t** prechecks,
  ast_t* owned, typealias_precheck_amp_t amp_kind)
{
  record_isect_precheck_owned_ex(prechecks, owned, NULL, amp_kind, false);
}

void typealias_record_isect_precheck(typealias_precheck_t** prechecks,
  ast_t* type, typealias_precheck_amp_t amp_kind)
{
  pony_assert(prechecks != NULL);

  if(type == NULL)
    return;

  record_isect_precheck_owned(prechecks, ast_dup(type), amp_kind);
}

ast_t* typealias_precheck_pop(typealias_precheck_t** prechecks,
  typealias_precheck_amp_t* amp_out, bool* only_in_nominal_out,
  ast_t** owned_temps_out)
{
  if((prechecks == NULL) || (*prechecks == NULL))
  {
    if(owned_temps_out != NULL)
      *owned_temps_out = NULL;
    return NULL;
  }

  typealias_precheck_t* node = *prechecks;
  *prechecks = node->next;

  if(amp_out != NULL)
    *amp_out = node->amp;

  if(only_in_nominal_out != NULL)
    *only_in_nominal_out = node->only_in_nominal;

  if(owned_temps_out != NULL)
    *owned_temps_out = node->owned_temps;
  else if(node->owned_temps != NULL)
    ast_free_unattached(node->owned_temps);

  ast_t* type = node->type;
  POOL_FREE(typealias_precheck_t, node);
  return type;
}

void typealias_precheck_free(typealias_precheck_t* prechecks)
{
  while(prechecks != NULL)
  {
    typealias_precheck_t* next = prechecks->next;
    ast_free_unattached(prechecks->type);

    if(prechecks->owned_temps != NULL)
      ast_free_unattached(prechecks->owned_temps);

    POOL_FREE(typealias_precheck_t, prechecks);
    prechecks = next;
  }
}

ast_t* typealias_unfold_defer_arrows(ast_t* typealiasref)
{
  return typealias_unfold_impl(typealiasref, UNFOLD_DEFER_ARROWS, true);
}

ast_t* typealias_nominal_def(ast_t* type)
{
  ast_t* unfolded = NULL;

  if(ast_id(type) == TK_TYPEALIASREF)
  {
    unfolded = typealias_unfold(type);

    if(unfolded == NULL)
      return NULL;

    type = unfolded;
  }

  ast_t* def = NULL;

  if(ast_id(type) == TK_NOMINAL)
    def = (ast_t*)ast_data(type);

  ast_free_unattached(unfolded);
  return def;
}

// Whether `type` has no capability and no `^`/`!`, written or recorded.
static bool unmodified(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_TYPEPARAMREF:
      return (ast_id(ast_childidx(type, 1)) == TK_NONE) &&
        (ast_id(ast_childidx(type, 2)) == TK_NONE) &&
        cap_series_empty(type) &&
        !ast_checkflag(ast_childidx(type, 1), AST_FLAG_WRITTEN_CAP);

    case TK_TYPEALIASREF:
      return (ast_id(ast_childidx(type, 2)) == TK_NONE) &&
        (ast_id(ast_childidx(type, 3)) == TK_NONE);

    default: {}
  }

  return false;
}

size_t typealias_typeparam_index(ast_t* typeparams, ast_t* typeparamref)
{
  ast_t* tp_def = (ast_t*)ast_data(typeparamref);
  size_t i = 0;

  for(ast_t* tp = ast_child(typeparams); tp != NULL;
    tp = ast_sibling(tp), i++)
  {
    if(tp == tp_def)
      return i;
  }

  return SIZE_MAX;
}

ast_t* typealias_body(ast_t* def)
{
  pony_assert(ast_id(def) == TK_TYPE);
  ast_t* provides = ast_childidx(def, 3);
  return (ast_id(provides) == TK_PROVIDES) ? ast_child(provides) : NULL;
}

bool type_in_constraint_position(ast_t* node)
{
  if(node == NULL)
    return false;

  ast_t* child = node;

  for(ast_t* parent = ast_parent(node); parent != NULL;
    child = parent, parent = ast_parent(parent))
  {
    switch(ast_id(parent))
    {
      case TK_ISECTTYPE:
      case TK_UNIONTYPE:
      case TK_TUPLETYPE:
      case TK_ARROW:
        break;

      case TK_PROVIDES:
      {
        ast_t* def = ast_parent(parent);
        return (def == NULL) || (ast_id(def) != TK_TYPE);
      }

      case TK_TYPEPARAM:
        return ast_childidx(parent, 1) == child;

      case TK_IFTYPE:
      case TK_IFTYPEGUARD:
      {
        ast_t* right = ast_childidx(parent, 1);
        ast_t* written = iftype_written_right(parent);
        return (child == right) || (child == written);
      }

      default:
        return false;
    }
  }

  return false;
}

bool type_is_value_isect(ast_t* node)
{
  return (node != NULL) && (ast_id(node) == TK_ISECTTYPE) &&
    !type_in_constraint_position(node);
}

bool type_in_value_isect(ast_t* node)
{
  for(ast_t* p = ast_parent(node); p != NULL; p = ast_parent(p))
  {
    switch(ast_id(p))
    {
      case TK_ISECTTYPE:
        if(type_is_value_isect(p))
          return true;
        break;

      case TK_TYPEALIASREF:
        if(typealias_contains_isect(p))
          return true;
        break;

      case TK_PRIMITIVE:
      case TK_CLASS:
      case TK_ACTOR:
      case TK_STRUCT:
      case TK_TRAIT:
      case TK_INTERFACE:
        return false;

      default: {}
    }
  }

  return false;
}

bool typealias_param_in(ast_t* type)
{
  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    ast_t* params = ast_parent(typeparam_root((ast_t*)ast_data(type)));

    if((params != NULL) && (ast_parent(params) != NULL) &&
      (ast_id(ast_parent(params)) == TK_TYPE))
      return true;
  }

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if(typealias_param_in(child))
      return true;
  }

  return false;
}

bool typealias_param_or_lifted_in(ast_t* type)
{
  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    ast_t* def = typeparam_root((ast_t*)ast_data(type));

    if(is_alias_typeparam(def))
      return true;
  }

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if(typealias_param_or_lifted_in(child))
      return true;
  }

  return false;
}

ast_t* typealias_body_under_viewpoint(ast_t* def)
{
  ast_t* body = typealias_body(def);

  while((body != NULL) && (ast_id(body) == TK_ARROW))
    body = ast_childidx(body, 1);

  return body;
}

// The definition `def`'s body refers to when the body is an unmodified alias
// reference, or NULL.
static ast_t* renaming_next(ast_t* def)
{
  ast_t* body = typealias_body(def);

  if((body == NULL) || (ast_id(body) != TK_TYPEALIASREF) || !unmodified(body))
    return NULL;

  ast_t* next = (ast_t*)ast_data(body);
  return ((next != NULL) && (ast_id(next) == TK_TYPE)) ? next : NULL;
}

// The type parameter `def` renames, or SIZE_MAX: `def` must have no step
// prechecks, and its body, once the unmodified references to renaming aliases
// in it are replaced by the type they rename, must be one of its type
// parameters, with no capability and no `^`/`!`, written or recorded. The
// alias the body refers to must already be recorded.
static size_t renames_from_body(ast_t* def)
{
  if(program_alias_step_prechecks(def) != NULL)
    return SIZE_MAX;

  ast_t* body = typealias_body(def);

  if(body == NULL)
    return SIZE_MAX;

  body = typealias_follow_renamings(body);

  if((ast_id(body) != TK_TYPEPARAMREF) || !unmodified(body))
    return SIZE_MAX;

  return typealias_typeparam_index(ast_childidx(def, 1), body);
}

void typealias_record_renames(ast_t* def)
{
  pony_assert(ast_id(def) == TK_TYPE);
  size_t index;

  if(program_alias_renames(def, &index))
    return;

  // Record the chain of bodies that are unmodified references to other
  // aliases from its end back. Each alias on the chain is recorded as not a
  // renaming until the chain resolves, so a chain that comes back to itself
  // ends. The recursion pass records renamings before it rejects such a
  // chain.
  size_t cap = 8;
  size_t count = 0;
  ast_t** chain = (ast_t**)ponyint_pool_alloc_size(cap * sizeof(ast_t*));

  for(ast_t* d = def; (d != NULL) && !program_alias_renames(d, &index);
    d = renaming_next(d))
  {
    if(count == cap)
    {
      ast_t** grown = (ast_t**)ponyint_pool_alloc_size(
        cap * 2 * sizeof(ast_t*));
      memcpy(grown, chain, count * sizeof(ast_t*));
      ponyint_pool_free_size(cap * sizeof(ast_t*), chain);
      chain = grown;
      cap *= 2;
    }

    chain[count++] = d;
    program_set_alias_renames(d, SIZE_MAX);
  }

  while(count > 0)
  {
    ast_t* d = chain[--count];
    program_set_alias_renames(d, renames_from_body(d));
  }

  ponyint_pool_free_size(cap * sizeof(ast_t*), chain);
}

size_t typealias_renamed_param(ast_t* def)
{
  size_t index;

  if((def == NULL) || (ast_id(def) != TK_TYPE) ||
    (program_alias_step_prechecks(def) != NULL) ||
    !program_alias_renames(def, &index))
    return SIZE_MAX;

  return index;
}

size_t typealias_ref_renames(ast_t* typealiasref)
{
  pony_assert(ast_id(typealiasref) == TK_TYPEALIASREF);

  // A capability or `^`/`!` on the reference changes the type it stands for,
  // so only an unmodified reference renames.
  if(!unmodified(typealiasref))
    return SIZE_MAX;

  size_t k = typealias_renamed_param((ast_t*)ast_data(typealiasref));

  if(k != SIZE_MAX)
  {
    ast_t* typeargs = ast_childidx(typealiasref, 1);

    if(ast_checkflag(typeargs, AST_FLAG_DEFAULT_DEFERRED) &&
      (k >= ast_childcount(typeargs)))
      return SIZE_MAX;
  }

  return k;
}

ast_t* typealias_follow_renamings(ast_t* type)
{
  while(ast_id(type) == TK_TYPEALIASREF)
  {
    ast_t* def = (ast_t*)ast_data(type);

    // A modified reference never renames. Checking first keeps a chain of
    // modified references from recording each alias on it in turn.
    if((def == NULL) || (ast_id(def) != TK_TYPE) || !unmodified(type))
      break;

    typealias_record_renames(def);
    size_t k = typealias_ref_renames(type);

    if(k == SIZE_MAX)
      break;

    type = ast_childidx(ast_childidx(type, 1), k);
  }

  return type;
}

ast_t* typealias_unrename(ast_t* typealiasref)
{
  size_t k = typealias_ref_renames(typealiasref);

  if(k == SIZE_MAX)
    return NULL;

  // An unmodified renaming reference stands for its type argument, as is.
  return ast_dup(ast_childidx(ast_childidx(typealiasref, 1), k));
}

typedef struct alias_memo_entry_t
{
  ast_t* type;
  size_t hash;
  const void* result;
} alias_memo_entry_t;

static size_t memo_entry_hash(alias_memo_entry_t* e)
{
  return e->hash;
}

static bool memo_entry_cmp(alias_memo_entry_t* a, alias_memo_entry_t* b)
{
  return (a->hash == b->hash) && type_same_tree(a->type, b->type);
}

static void memo_entry_free(alias_memo_entry_t* e)
{
  ast_free(e->type);
  POOL_FREE(alias_memo_entry_t, e);
}

DECLARE_HASHMAP(alias_memo_map, alias_memo_map_t, alias_memo_entry_t);
DEFINE_HASHMAP(alias_memo_map, alias_memo_map_t, alias_memo_entry_t,
  memo_entry_hash, memo_entry_cmp, memo_entry_free);

struct alias_memo_t
{
  alias_memo_map_t map;
};

alias_memo_t* alias_memo_create()
{
  alias_memo_t* memo = POOL_ALLOC(alias_memo_t);
  alias_memo_map_init(&memo->map, 8);
  return memo;
}

bool alias_memo_get(alias_memo_t* memo, ast_t* type, const void** result)
{
  if(memo == NULL)
    return false;

  alias_memo_entry_t key;
  key.type = type;
  key.hash = type_tree_hash(type);
  size_t index = HASHMAP_UNKNOWN;
  alias_memo_entry_t* e = alias_memo_map_get(&memo->map, &key, &index);

  if(e == NULL)
    return false;

  *result = e->result;
  return true;
}

void alias_memo_put(alias_memo_t* memo, ast_t* type, const void* result)
{
  alias_memo_entry_t* e = POOL_ALLOC(alias_memo_entry_t);
  e->type = ast_dup(type);
  e->hash = type_tree_hash(type);
  e->result = result;
  e = alias_memo_map_put(&memo->map, e);

  if(e != NULL)
    memo_entry_free(e);
}

void alias_memo_add(alias_memo_t** memo, ast_t* type, const void* result)
{
  if(*memo == NULL)
    *memo = alias_memo_create();

  alias_memo_put(*memo, type, result);
}

void alias_memo_free(alias_memo_t* memo)
{
  if(memo == NULL)
    return;

  alias_memo_map_destroy(&memo->map);
  POOL_FREE(alias_memo_t, memo);
}

bool typealias_unfolding(ast_t* typealiasref)
{
  pony_assert(ast_id(typealiasref) == TK_TYPEALIASREF);
  size_t chain = 0;

  if(!unfolding_find_chain(typealiasref, true, 0, &chain))
    return false;

  unfold_observe_chain(chain);
  return true;
}

bool typealias_unfolding_any(void)
{
  return unfold_calls != NULL;
}

bool typealias_def_unfolding(ast_t* def)
{
  if(unfold_calls == NULL)
    return false;

  unfold_def_t* u = unfolding_get(def);

  if((u == NULL) || (u->count == 0))
    return false;

  unfold_observe_chain(u->chains[0]);
  return true;
}

pony_static_assert(sizeof(alias_paths_t) == sizeof(uint16_t),
  "program.h stores alias_paths_t as uint16_t");

alias_paths_t alias_paths_compose(alias_paths_t outer, alias_paths_t inner)
{
  alias_paths_t r = 0;

  for(int o = 0; o < ALIAS_PATH_KINDS; o++)
  {
    if((outer & (1U << o)) == 0)
      continue;

    for(int i = 0; i < ALIAS_PATH_KINDS; i++)
    {
      if((inner & (1U << i)) != 0)
        r |= (alias_paths_t)(1U << (o | i));
    }
  }

  return r;
}

alias_paths_t alias_paths_cross(alias_paths_t paths, int constructor)
{
  return alias_paths_compose(paths, (alias_paths_t)(1U << constructor));
}

alias_paths_t alias_paths_without(alias_paths_t paths, int avoid)
{
  alias_paths_t r = 0;

  for(int k = 0; k < ALIAS_PATH_KINDS; k++)
  {
    if((k & avoid) == 0)
      r |= (alias_paths_t)(paths & (1U << k));
  }

  return r;
}

alias_paths_t alias_paths_with(alias_paths_t paths, int need)
{
  alias_paths_t r = 0;

  for(int k = 0; k < ALIAS_PATH_KINDS; k++)
  {
    if((k & need) == need)
      r |= (alias_paths_t)(paths & (1U << k));
  }

  return r;
}

bool alias_paths_enter_type(alias_paths_t paths)
{
  return alias_paths_without(paths,
    ALIAS_PATH_NOMINAL | ALIAS_PATH_ARROW_LEFT) != paths;
}

bool typealias_is_type_node(ast_t* ast)
{
  switch(ast_id(ast))
  {
    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    case TK_TYPEALIASREF:
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    case TK_ARROW:
    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
      return true;

    default:
      return false;
  }
}

bool typealias_in_synthesized_type(ast_t* node)
{
  for(ast_t* p = node; (p != NULL) &&
    (typealias_is_type_node(p) || (ast_id(p) == TK_TYPEARGS) ||
      ((p == node) && (ast_id(p) == TK_NONE) && (ast_parent(p) != NULL) &&
        typealias_is_type_node(ast_parent(p))));
    p = ast_parent(p))
  {
    if(ast_checkflag(p, AST_FLAG_SYNTHESIZED))
      return true;
  }

  return false;
}

ast_t* typealias_enclosing_entity(ast_t* node)
{
  for(ast_t* p = node; p != NULL; p = ast_parent(p))
  {
    switch(ast_id(p))
    {
      case TK_ACTOR:
      case TK_CLASS:
      case TK_STRUCT:
      case TK_PRIMITIVE:
      case TK_TRAIT:
      case TK_INTERFACE:
        return p;

      default: {}
    }
  }

  return NULL;
}

bool typealias_in_alias_constraint(ast_t* type)
{
  ast_t* child = type;

  for(ast_t* p = ast_parent(type); p != NULL; child = p, p = ast_parent(p))
  {
    if(ast_id(p) == TK_TYPEPARAM)
    {
      ast_t* tps = ast_parent(p);
      return (child == ast_childidx(p, 1)) && (tps != NULL) &&
        (ast_parent(tps) != NULL) && (ast_id(ast_parent(tps)) == TK_TYPE);
    }
  }

  return false;
}

static ast_t* typeargs_alias_def(ast_t* typeargs, bool* ref_modified)
{
  if(ref_modified != NULL)
    *ref_modified = false;

  ast_t* owner = ast_parent(typeargs);

  if(owner == NULL)
    return NULL;

  ast_t* def = NULL;

  if(ast_id(owner) == TK_TYPEALIASREF)
  {
    def = (ast_t*)ast_data(owner);

    if(ref_modified != NULL)
    {
      *ref_modified = (ast_id(ast_childidx(owner, 2)) != TK_NONE) ||
        (ast_id(ast_childidx(owner, 3)) != TK_NONE);
    }
  } else if(ast_id(owner) == TK_TYPEREF) {
    def = (ast_t*)ast_data(owner);
  } else if(ast_id(owner) == TK_QUALIFY) {
    ast_t* target = ast_child(owner);

    if((ast_id(target) == TK_REFERENCE) && (ast_data(target) != NULL))
      def = (ast_t*)ast_data(target);
    else
      def = refer_find_alias(target);
  }

  return ((def != NULL) && (ast_id(def) == TK_TYPE)) ? def : NULL;
}

bool typealias_typearg_paths(ast_t* typeargs, ast_t* arg,
  alias_paths_t* paths_out, bool* ref_modified)
{
  bool modified = false;
  ast_t* def = typeargs_alias_def(typeargs, &modified);

  if(def != NULL)
  {
    ast_t* typeparams = ast_childidx(def, 1);
    size_t idx = ast_index(arg);

    if((ast_id(typeparams) == TK_TYPEPARAMS) &&
      (idx < ast_childcount(typeparams)))
    {
      *paths_out = typealias_param_paths(def, idx);

      if(ref_modified != NULL)
        *ref_modified = modified;

      return true;
    }
  }

  if(ref_modified != NULL)
    *ref_modified = false;

  return false;
}

typealias_arrow_defer_t typealias_typearg_arrow_defer(alias_paths_t paths,
  bool ref_modified)
{
  alias_paths_t non_left = alias_paths_without(paths, ALIAS_PATH_ARROW_LEFT);
  alias_paths_t non_nom = alias_paths_without(non_left, ALIAS_PATH_NOMINAL);
  bool body_modified = alias_paths_with(paths, ALIAS_PATH_MODIFIED) != 0;

  if(body_modified || ((non_nom != 0) && ref_modified))
    return TYPEALIAS_ARROW_DEFER;

  if(non_nom == 0)
    return TYPEALIAS_ARROW_RESET;

  return TYPEALIAS_ARROW_PASS_THROUGH;
}

// An alias definition whose paths are being computed, with the paths found so
// far for its type parameters and the definitions whose bodies refer to it.
typedef struct paths_node_t
{
  ast_t* def;
  alias_paths_t* paths;
  size_t count;
  struct paths_node_t** users;
  size_t user_count;
  size_t user_cap;
  bool queued;
} paths_node_t;

static size_t paths_node_hash(paths_node_t* n)
{
  return ponyint_hash_ptr(n->def);
}

static bool paths_node_cmp(paths_node_t* a, paths_node_t* b)
{
  return a->def == b->def;
}

static void paths_node_free(paths_node_t* n)
{
  if(n->user_cap > 0)
    ponyint_pool_free_size(n->user_cap * sizeof(paths_node_t*), n->users);

  POOL_FREE(paths_node_t, n);
}

DECLARE_HASHMAP(paths_nodes, paths_nodes_t, paths_node_t);
DEFINE_HASHMAP(paths_nodes, paths_nodes_t, paths_node_t, paths_node_hash,
  paths_node_cmp, paths_node_free);

// A stack of nodes, for the collection walk and for the nodes left to walk.
typedef struct paths_stack_t
{
  paths_node_t** nodes;
  size_t count;
  size_t cap;
} paths_stack_t;

static void stack_push(paths_stack_t* s, paths_node_t* n)
{
  if(s->count == s->cap)
  {
    size_t new_cap = (s->cap == 0) ? 16 : (s->cap * 2);
    paths_node_t** grown = (paths_node_t**)ponyint_pool_alloc_size(
      new_cap * sizeof(paths_node_t*));

    if(s->cap > 0)
    {
      memcpy(grown, s->nodes, s->count * sizeof(paths_node_t*));
      ponyint_pool_free_size(s->cap * sizeof(paths_node_t*), s->nodes);
    }

    s->nodes = grown;
    s->cap = new_cap;
  }

  s->nodes[s->count++] = n;
}

static void stack_free(paths_stack_t* s)
{
  if(s->cap > 0)
    ponyint_pool_free_size(s->cap * sizeof(paths_node_t*), s->nodes);
}

static void add_user(paths_node_t* n, paths_node_t* user)
{
  if(n->user_count == n->user_cap)
  {
    size_t new_cap = (n->user_cap == 0) ? 4 : (n->user_cap * 2);
    paths_node_t** grown = (paths_node_t**)ponyint_pool_alloc_size(
      new_cap * sizeof(paths_node_t*));

    if(n->user_cap > 0)
    {
      memcpy(grown, n->users, n->user_count * sizeof(paths_node_t*));
      ponyint_pool_free_size(n->user_cap * sizeof(paths_node_t*), n->users);
    }

    n->users = grown;
    n->user_cap = new_cap;
  }

  n->users[n->user_count++] = user;
}

static paths_node_t* node_get(paths_nodes_t* nodes, ast_t* def)
{
  paths_node_t key;
  key.def = def;
  size_t index = HASHMAP_UNKNOWN;
  return paths_nodes_get(nodes, &key, &index);
}

// The definition of an alias reference whose paths the program doesn't
// record yet, or NULL. An alias without type parameters has no paths.
static ast_t* unrecorded_def(ast_t* type)
{
  ast_t* def = (ast_t*)ast_data(type);

  if((def == NULL) || (ast_id(def) != TK_TYPE) ||
    (ast_id(ast_childidx(def, 1)) != TK_TYPEPARAMS) ||
    (program_alias_param_paths(def) != NULL))
    return NULL;

  return def;
}

static paths_node_t* node_add(paths_nodes_t* nodes, paths_stack_t* pending,
  ast_t* def)
{
  paths_node_t* n = POOL_ALLOC(paths_node_t);
  memset(n, 0, sizeof(paths_node_t));
  n->def = def;
  n->count = ast_childcount(ast_childidx(def, 1));
  n->paths = (alias_paths_t*)ponyint_pool_alloc_size(
    n->count * sizeof(alias_paths_t));
  memset(n->paths, 0, n->count * sizeof(alias_paths_t));
  paths_nodes_put(nodes, n);
  stack_push(pending, n);
  return n;
}

// Record `user` as a user of every unrecorded alias that `type` refers to,
// adding a node for each new one to `pending`.
static void collect_refs(paths_nodes_t* nodes, paths_stack_t* pending,
  paths_node_t* user, ast_t* type)
{
  if(ast_id(type) == TK_TYPEALIASREF)
  {
    ast_t* def = unrecorded_def(type);

    if(def != NULL)
    {
      paths_node_t* n = node_get(nodes, def);

      if(n == NULL)
        n = node_add(nodes, pending, def);

      add_user(n, user);
    }
  }

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
    collect_refs(nodes, pending, user, c);
}

static alias_paths_t paths_of(paths_nodes_t* nodes, ast_t* def, size_t index)
{
  paths_node_t* n = node_get(nodes, def);

  if(n != NULL)
    return n->paths[index];

  const uint16_t* known = program_alias_param_paths(def);

  if(known != NULL)
    return known[index];

  // An alias without type parameters, or a reference that name resolution
  // didn't bind to an alias.
  return 0;
}

// Add to `paths`, for each of `typeparams`, the paths in `at` on which it
// occurs in `type`. Returns whether `paths` changed.
static bool walk_paths(paths_nodes_t* nodes, ast_t* type, alias_paths_t at,
  ast_t* typeparams, alias_paths_t* paths)
{
  if((type == NULL) || (at == 0))
    return false;

  switch(ast_id(type))
  {
    case TK_TYPEPARAMREF:
    {
      size_t i = typealias_typeparam_index(typeparams, type);

      if(i == SIZE_MAX)
        return false;

      bool ref_mod = !cap_series_empty(type) || (type_eph(type) != TK_NONE) ||
        ast_checkflag(ast_childidx(type, 1), AST_FLAG_WRITTEN_CAP);
      alias_paths_t hit = ref_mod ?
        alias_paths_cross(at, ALIAS_PATH_MODIFIED) : at;
      alias_paths_t before = paths[i];
      paths[i] |= hit;
      return paths[i] != before;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* def = (ast_t*)ast_data(type);
      bool ref_mod = (ast_id(ast_childidx(type, 2)) != TK_NONE) ||
        (ast_id(ast_childidx(type, 3)) != TK_NONE);
      alias_paths_t next_at = ref_mod ?
        alias_paths_cross(at, ALIAS_PATH_MODIFIED) : at;
      bool changed = false;
      size_t j = 0;

      for(ast_t* arg = ast_child(ast_childidx(type, 1)); arg != NULL;
        arg = ast_sibling(arg), j++)
      {
        alias_paths_t through = alias_paths_compose(next_at,
          paths_of(nodes, def, j));
        changed |= walk_paths(nodes, arg, through, typeparams, paths);
      }

      return changed;
    }

    case TK_NOMINAL:
      return walk_paths(nodes, ast_childidx(type, 2),
        alias_paths_cross(at, ALIAS_PATH_NOMINAL), typeparams, paths);

    case TK_TUPLETYPE:
      at = alias_paths_cross(at, ALIAS_PATH_TUPLE);
      break;

    case TK_ARROW:
    {
      bool l = walk_paths(nodes, ast_child(type),
        alias_paths_cross(at, ALIAS_PATH_ARROW_LEFT), typeparams, paths);
      bool r = walk_paths(nodes, ast_childidx(type, 1),
        alias_paths_cross(at, ALIAS_PATH_MODIFIED), typeparams, paths);
      return l || r;
    }

    default: {}
  }

  bool changed = false;

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
    changed |= walk_paths(nodes, c, at, typeparams, paths);

  return changed;
}

alias_paths_t typealias_param_paths(ast_t* def, size_t index)
{
  pony_assert(ast_id(def) == TK_TYPE);
  const uint16_t* known = program_alias_param_paths(def);

  if(known != NULL)
    return known[index];

  // The aliases with type parameters that this one reaches and whose paths
  // the program doesn't record yet. A recorded alias reaches only recorded
  // aliases, so its paths are final. The walks below only add paths, and
  // there are finitely many, so walking each body again whenever the paths
  // of an alias it refers to change ends with the least paths that every
  // body supports.
  paths_nodes_t nodes;
  paths_nodes_init(&nodes, 8);
  paths_stack_t pending = {NULL, 0, 0};
  paths_stack_t all = {NULL, 0, 0};
  node_add(&nodes, &pending, def);

  while(pending.count > 0)
  {
    paths_node_t* n = pending.nodes[--pending.count];
    stack_push(&all, n);
    ast_t* body = typealias_body(n->def);

    if(body != NULL)
      collect_refs(&nodes, &pending, n, body);

    for(const alias_step_precheck_t* p = program_alias_step_prechecks(n->def);
      p != NULL; p = p->next)
    {
      collect_refs(&nodes, &pending, n, p->type);

      if(p->owned_temps != NULL)
        collect_refs(&nodes, &pending, n, p->owned_temps);
    }
  }

  // Walk each body once, the aliases found last first, so that most paths
  // are known when a body is walked. Then walk again the users of each alias
  // whose paths change.
  for(size_t i = 0; i < all.count; i++)
  {
    all.nodes[i]->queued = true;
    stack_push(&pending, all.nodes[i]);
  }

  while(pending.count > 0)
  {
    paths_node_t* n = pending.nodes[--pending.count];
    n->queued = false;
    bool node_changed = walk_paths(&nodes, typealias_body(n->def), 1,
      ast_childidx(n->def, 1), n->paths);

    for(const alias_step_precheck_t* p = program_alias_step_prechecks(n->def);
      p != NULL; p = p->next)
    {
      node_changed |= walk_paths(&nodes, p->type, p->paths,
        ast_childidx(n->def, 1), n->paths);

      if(p->owned_temps != NULL)
        node_changed |= walk_paths(&nodes, p->owned_temps, p->paths,
          ast_childidx(n->def, 1), n->paths);
    }

    if(node_changed)
    {
      for(size_t i = 0; i < n->user_count; i++)
      {
        paths_node_t* user = n->users[i];

        if(!user->queued)
        {
          user->queued = true;
          stack_push(&pending, user);
        }
      }
    }
  }

  alias_paths_t r = node_get(&nodes, def)->paths[index];

  for(size_t i = 0; i < all.count; i++)
    program_set_alias_param_paths(all.nodes[i]->def, all.nodes[i]->paths,
      all.nodes[i]->count);

  stack_free(&pending);
  stack_free(&all);
  paths_nodes_destroy(&nodes);
  return r;
}

bool typealias_has_alias_typeparam(ast_t* def)
{
  if((def == NULL) || (ast_id(def) != TK_INTERFACE))
    return false;

  ast_t* tps = ast_childidx(def, 1);

  for(ast_t* tp = ast_child(tps); tp != NULL; tp = ast_sibling(tp))
  {
    if(ast_checkflag(tp, AST_FLAG_ALIAS_TYPEPARAM))
      return true;
  }

  return false;
}

bool is_generic_lambda_type_def(ast_t* def)
{
  return is_lambda_type_def(def) &&
    (ast_id(ast_childidx(def, 1)) == TK_TYPEPARAMS);
}

bool typealias_ref_needs_cap_unfold(ast_t* ref)
{
  if((ref == NULL) || (ast_id(ref) != TK_TYPEALIASREF))
    return false;

  ast_t* def = (ast_t*)ast_data(ref);

  if((def == NULL) || (ast_id(def) != TK_TYPE))
    return false;

  return typealias_has_body_cap(def) || typealias_body_has_arrow(def) ||
    ((ast_id(ast_childidx(ref, 2)) != TK_NONE) &&
      type_has_typeparamref(ast_childidx(ref, 1)));
}

typedef struct cap_walk_def_t
{
  ast_t* def;
} cap_walk_def_t;

static size_t cap_walk_def_hash(cap_walk_def_t* e)
{
  return ponyint_hash_ptr(e->def);
}

static bool cap_walk_def_cmp(cap_walk_def_t* a, cap_walk_def_t* b)
{
  return a->def == b->def;
}

static void cap_walk_def_free(cap_walk_def_t* e)
{
  POOL_FREE(cap_walk_def_t, e);
}

DECLARE_HASHMAP(cap_walk_def_map, cap_walk_def_map_t, cap_walk_def_t);
DEFINE_HASHMAP(cap_walk_def_map, cap_walk_def_map_t, cap_walk_def_t,
  cap_walk_def_hash, cap_walk_def_cmp, cap_walk_def_free);

typedef struct cap_walk_item_t
{
  ast_t* node;
  size_t owner_idx;
} cap_walk_item_t;

typedef struct cap_walk_alias_t
{
  ast_t* def;
  size_t parent_idx;
} cap_walk_alias_t;

static void cap_walk_push_item(cap_walk_item_t** vec, size_t* count,
  size_t* cap, ast_t* node, size_t owner_idx)
{
  if(node == NULL)
    return;

  if(*count == *cap)
  {
    size_t new_cap = (*cap == 0) ? 16 : (*cap * 2);
    cap_walk_item_t* grown = (cap_walk_item_t*)ponyint_pool_alloc_size(
      new_cap * sizeof(cap_walk_item_t));

    if(*count > 0)
      memcpy(grown, *vec, *count * sizeof(cap_walk_item_t));

    if(*vec != NULL)
      ponyint_pool_free_size(*cap * sizeof(cap_walk_item_t), *vec);

    *vec = grown;
    *cap = new_cap;
  }

  (*vec)[*count].node = node;
  (*vec)[*count].owner_idx = owner_idx;
  (*count)++;
}

static size_t cap_walk_push_alias(cap_walk_alias_t** vec, size_t* count,
  size_t* cap, ast_t* def, size_t parent_idx)
{
  if(*count == *cap)
  {
    size_t new_cap = (*cap == 0) ? 16 : (*cap * 2);
    cap_walk_alias_t* grown = (cap_walk_alias_t*)ponyint_pool_alloc_size(
      new_cap * sizeof(cap_walk_alias_t));

    if(*count > 0)
      memcpy(grown, *vec, *count * sizeof(cap_walk_alias_t));

    if(*vec != NULL)
      ponyint_pool_free_size(*cap * sizeof(cap_walk_alias_t), *vec);

    *vec = grown;
    *cap = new_cap;
  }

  size_t idx = (*count)++;
  (*vec)[idx].def = def;
  (*vec)[idx].parent_idx = parent_idx;
  return idx;
}

static bool cap_walk_mark_visited(cap_walk_def_map_t* map, ast_t* def)
{
  cap_walk_def_t key = {def};
  size_t idx = HASHMAP_UNKNOWN;

  if(cap_walk_def_map_get(map, &key, &idx) != NULL)
    return false;

  cap_walk_def_t* entry = POOL_ALLOC(cap_walk_def_t);
  entry->def = def;
  cap_walk_def_map_putindex(map, entry, idx);
  return true;
}

static void push_alias_def_parts(ast_t* alias_def, size_t owner_idx,
  bool include_tparams, cap_walk_item_t** work, size_t* work_count,
  size_t* work_cap)
{
  ast_t* body = typealias_body(alias_def);

  if(body != NULL)
    cap_walk_push_item(work, work_count, work_cap, body, owner_idx);

  if(!include_tparams)
    return;

  ast_t* tps = ast_childidx(alias_def, 1);

  for(ast_t* tp = ast_child(tps); tp != NULL; tp = ast_sibling(tp))
  {
    cap_walk_push_item(work, work_count, work_cap, ast_childidx(tp, 1),
      owner_idx);
    cap_walk_push_item(work, work_count, work_cap, ast_childidx(tp, 2),
      owner_idx);
  }

  for(alias_viewpoint_t* v = program_alias_viewpoints(alias_def);
    v != NULL; v = v->next)
  {
    if(v->def == alias_def)
      cap_walk_push_item(work, work_count, work_cap, v->arrow, owner_idx);
  }
}

static void push_alias_lambda_members(ast_t* inner_def, size_t owner_idx,
  bool include_viewpoints, cap_walk_item_t** work, size_t* work_count,
  size_t* work_cap)
{
  ast_t* members = ast_childidx(inner_def, 4);

  for(ast_t* m = ast_child(members); m != NULL; m = ast_sibling(m))
  {
    if((ast_id(m) != TK_FUN) && (ast_id(m) != TK_BE) &&
      (ast_id(m) != TK_NEW))
      continue;

    ast_t* m_tps = ast_childidx(m, 2);

    for(ast_t* tp = ast_child(m_tps); tp != NULL; tp = ast_sibling(tp))
    {
      cap_walk_push_item(work, work_count, work_cap, ast_childidx(tp, 1),
        owner_idx);
      cap_walk_push_item(work, work_count, work_cap, ast_childidx(tp, 2),
        owner_idx);
    }

    ast_t* m_params = ast_childidx(m, 3);

    for(ast_t* p = ast_child(m_params); p != NULL; p = ast_sibling(p))
      cap_walk_push_item(work, work_count, work_cap, ast_childidx(p, 1),
        owner_idx);

    cap_walk_push_item(work, work_count, work_cap, ast_childidx(m, 4),
      owner_idx);

    if(include_viewpoints)
    {
      for(alias_viewpoint_t* v = program_alias_viewpoints(m);
        v != NULL; v = v->next)
      {
        if(v->def == m)
          cap_walk_push_item(work, work_count, work_cap, v->arrow, owner_idx);
      }
    }
  }
}

// Whether there's a reference to a type parameter in `type`.
static bool names_typeparam(ast_t* type)
{
  if(ast_id(type) == TK_TYPEPARAMREF)
    return true;

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if(names_typeparam(child))
      return true;
  }

  return false;
}

// Whether `type` or a type in it is a viewpoint.
static bool has_viewpoint(ast_t* type)
{
  if(ast_id(type) == TK_ARROW)
    return true;

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if(has_viewpoint(child))
      return true;
  }

  return false;
}

// Whether `def` is the interface of a lambda type that some type arguments make
// invalid, even if they fit the constraints: it has a viewpoint, a parameter
// that can be ephemeral, or a constraint that can have no capability. This
// doesn't look into the aliases and the other lambda types in it. It can be
// true for one that no type arguments make invalid.
static bool lambda_type_is_open(ast_t* def, pass_opt_t* opt)
{
  if(!is_generic_lambda_type_def(def))
    return false;

  for(ast_t* m = ast_child(ast_childidx(def, 4)); m != NULL;
    m = ast_sibling(m))
  {
    AST_GET_CHILDREN(m, cap, id, typeparams, params, result);

    for(ast_t* tp = ast_child(typeparams); tp != NULL; tp = ast_sibling(tp))
    {
      ast_t* constraint = ast_childidx(tp, 1);

      if(!typeparam_constraint_has_cap(constraint) ||
        (((ast_id(constraint) == TK_ISECTTYPE) ||
          (ast_id(constraint) == TK_TYPEALIASREF)) &&
          names_typeparam(constraint)))
        return true;
    }

    for(ast_t* p = ast_child(params); p != NULL; p = ast_sibling(p))
    {
      ast_t* type = consume_binding_type(ast_childidx(p, 1), opt);

      if(type == NULL)
        return true;

      ast_free_unattached(type);
    }

    if(has_viewpoint(typeparams) || has_viewpoint(params) ||
      has_viewpoint(result))
      return true;
  }

  return false;
}

// `opt` can be NULL, except for ALIAS_HAS_OPEN_LAMBDA.
static bool typealias_graph_has(ast_t* def, alias_question_t question,
  pass_opt_t* opt)
{
  if((def == NULL) || (ast_id(def) != TK_TYPE))
    return false;

  bool cached = false;

  if(program_alias_answer(def, question, &cached))
    return cached;

  bool check_cap = (question == ALIAS_HAS_BODY_CAP);
  bool check_arrow = (question == ALIAS_HAS_ARROW) ||
    (question == ALIAS_HAS_CAP_REACHABLE_ARROW);
  bool check_isect = (question == ALIAS_HAS_ISECT);
  bool check_lambda = (question == ALIAS_HAS_LAMBDA);
  bool check_open = (question == ALIAS_HAS_OPEN_LAMBDA);
  bool walk_nested = (question == ALIAS_HAS_BODY_CAP) ||
    (question == ALIAS_HAS_ARROW) || (question == ALIAS_HAS_ISECT) ||
    check_lambda || check_open;

  cap_walk_def_map_t visited;
  cap_walk_def_map_init(&visited, 16);

  cap_walk_item_t* work = NULL;
  size_t work_count = 0;
  size_t work_cap = 0;

  cap_walk_alias_t* visited_aliases = NULL;
  size_t va_count = 0;
  size_t va_cap = 0;

  cap_walk_mark_visited(&visited, def);
  size_t root_idx = cap_walk_push_alias(&visited_aliases, &va_count, &va_cap,
    def, SIZE_MAX);
  push_alias_def_parts(def, root_idx, check_cap || check_open, &work,
    &work_count, &work_cap);

  size_t found_owner = SIZE_MAX;

  while((found_owner == SIZE_MAX) && (work_count > 0))
  {
    cap_walk_item_t item = work[--work_count];
    ast_t* type = item.node;
    size_t owner = item.owner_idx;

    if(type == NULL)
      continue;

    switch(ast_id(type))
    {
      case TK_ARROW:
        if(check_arrow)
        {
          found_owner = owner;
        } else {
          for(ast_t* child = ast_child(type); child != NULL;
            child = ast_sibling(child))
            cap_walk_push_item(&work, &work_count, &work_cap, child, owner);
        }
        break;

      case TK_TYPEPARAMREF:
        if(check_cap &&
          (type_starts_with_pending_capset(type) || !cap_series_empty(type)))
          found_owner = owner;
        break;

      case TK_TYPEALIASREF:
      {
        if(check_cap && (ast_id(ast_childidx(type, 2)) != TK_NONE))
        {
          found_owner = owner;
          break;
        }

        ast_t* inner_def = (ast_t*)ast_data(type);
        ast_t* typeargs = ast_childidx(type, 1);

        if(walk_nested)
        {
          for(ast_t* arg = ast_child(typeargs); arg != NULL;
            arg = ast_sibling(arg))
            cap_walk_push_item(&work, &work_count, &work_cap, arg, owner);
        } else {
          const int blocking = ALIAS_PATH_NOMINAL | ALIAS_PATH_ARROW_LEFT;
          size_t idx = 0;

          for(ast_t* arg = ast_child(typeargs); arg != NULL;
            arg = ast_sibling(arg), idx++)
          {
            if((inner_def == NULL) || (ast_id(inner_def) != TK_TYPE) ||
              (alias_paths_without(typealias_param_paths(inner_def, idx),
                blocking) != 0))
              cap_walk_push_item(&work, &work_count, &work_cap, arg, owner);
          }
        }

        if((inner_def != NULL) && (ast_id(inner_def) == TK_TYPE))
        {
          bool inner_cached = false;

          if(program_alias_answer(inner_def, question, &inner_cached))
          {
            if(inner_cached)
              found_owner = owner;
          } else if(cap_walk_mark_visited(&visited, inner_def)) {
            size_t child_idx = cap_walk_push_alias(&visited_aliases, &va_count,
              &va_cap, inner_def, owner);
            push_alias_def_parts(inner_def, child_idx,
              check_cap || check_open, &work, &work_count, &work_cap);
          }
        }
        break;
      }

      case TK_NOMINAL:
      {
        if(walk_nested)
        {
          ast_t* inner_def = (ast_t*)ast_data(type);

          if((check_lambda && is_lambda_type_def(inner_def)) ||
            (check_open && lambda_type_is_open(inner_def, opt)))
          {
            found_owner = owner;
            break;
          }

          ast_t* typeargs = ast_childidx(type, 2);

          for(ast_t* arg = ast_child(typeargs); arg != NULL;
            arg = ast_sibling(arg))
            cap_walk_push_item(&work, &work_count, &work_cap, arg, owner);

          if((is_generic_lambda_type_def(inner_def) ||
            (check_arrow && is_lambda_type_def(inner_def))) &&
            cap_walk_mark_visited(&visited, inner_def))
            push_alias_lambda_members(inner_def, owner, check_cap, &work,
              &work_count, &work_cap);
        }
        break;
      }

      case TK_ISECTTYPE:
        if(check_isect && type_is_value_isect(type))
        {
          found_owner = owner;
          break;
        }

        for(ast_t* child = ast_child(type); child != NULL;
          child = ast_sibling(child))
          cap_walk_push_item(&work, &work_count, &work_cap, child, owner);
        break;

      case TK_UNIONTYPE:
      case TK_TUPLETYPE:
        for(ast_t* child = ast_child(type); child != NULL;
          child = ast_sibling(child))
          cap_walk_push_item(&work, &work_count, &work_cap, child, owner);
        break;

      default:
        break;
    }
  }

  bool found = found_owner != SIZE_MAX;

  if(found)
  {
    for(size_t p = found_owner; p != SIZE_MAX;
      p = visited_aliases[p].parent_idx)
      program_set_alias_answer(visited_aliases[p].def, question, true);
  } else {
    for(size_t i = 0; i < va_count; i++)
      program_set_alias_answer(visited_aliases[i].def, question, false);
  }

  if(work != NULL)
    ponyint_pool_free_size(work_cap * sizeof(cap_walk_item_t), work);

  if(visited_aliases != NULL)
    ponyint_pool_free_size(va_cap * sizeof(cap_walk_alias_t), visited_aliases);

  cap_walk_def_map_destroy(&visited);
  return found;
}

bool typealias_has_body_cap(ast_t* def)
{
  return typealias_graph_has(def, ALIAS_HAS_BODY_CAP, NULL);
}

bool typealias_body_has_arrow(ast_t* def)
{
  return typealias_graph_has(def, ALIAS_HAS_ARROW, NULL);
}

bool typealias_body_has_cap_reachable_arrow(ast_t* def)
{
  return typealias_graph_has(def, ALIAS_HAS_CAP_REACHABLE_ARROW, NULL);
}

bool typealias_body_has_lambda(ast_t* def)
{
  return typealias_graph_has(def, ALIAS_HAS_LAMBDA, NULL);
}

bool typealias_has_open_lambda(ast_t* def, pass_opt_t* opt)
{
  return typealias_graph_has(def, ALIAS_HAS_OPEN_LAMBDA, opt);
}

// Whether `type`, the constraint of an alias's type parameter, has a lambda
// type that lambda_type_is_open accepts, or an alias with one.
static bool has_open_lambda(ast_t* type, pass_opt_t* opt)
{
  if(((ast_id(type) == TK_NOMINAL) &&
    lambda_type_is_open((ast_t*)ast_data(type), opt)) ||
    ((ast_id(type) == TK_TYPEALIASREF) &&
    typealias_has_open_lambda((ast_t*)ast_data(type), opt)))
    return true;

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if(has_open_lambda(child, opt))
      return true;
  }

  return false;
}

bool typealias_contains_isect(ast_t* ref)
{
  if((ref == NULL) || (ast_id(ref) != TK_TYPEALIASREF))
    return false;

  return typealias_graph_has((ast_t*)ast_data(ref), ALIAS_HAS_ISECT,
    NULL);
}

static bool type_has_direct_typealiasref(ast_t* node)
{
  if(node == NULL)
    return false;

  switch(ast_id(node))
  {
    case TK_TYPEALIASREF:
      return true;

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    case TK_ARROW:
      for(ast_t* child = ast_child(node); child != NULL;
        child = ast_sibling(child))
      {
        if(type_has_direct_typealiasref(child))
          return true;
      }
      return false;

    default:
      return false;
  }
}

static size_t seen_defs_count(astlist_t* seen_defs, ast_t* def)
{
  size_t count = 0;

  for(astlist_t* p = seen_defs; p != NULL; p = astlist_next(p))
  {
    if(astlist_data(p) == def)
      count++;
  }

  return count;
}

// The most types that walk_alias_descendants visits before it reports an error.
enum { WALK_ALIAS_WORK_LIMIT = 16384 };

// The references to aliases that a walk has visited. They can name type
// parameters of `copies`, so those live until the walk ends.
typedef struct walk_refs_t
{
  alias_memo_t* memo;
  astlist_t* copies;
} walk_refs_t;

static bool walk_alias_descendants_rec(ast_t* type, pass_opt_t* opt,
  alias_descendant_fn fn, void* ctx, astlist_t* seen_defs,
  walk_refs_t* seen_alias_refs, size_t* steps, bool* over_limit);

static bool walk_body_arrows(ast_t* body, ast_t* def_tps, ast_t* typeargs,
  ast_t* m_tps, ast_t* r_tps, pass_opt_t* opt, alias_descendant_fn fn,
  void* ctx, astlist_t* seen_defs, walk_refs_t* seen_alias_refs,
  size_t* steps, bool* over_limit);

// Walk arrows in an alias's body or in the signature of a lambda type's
// interface (including inside TK_NOMINAL type arguments), reifying each arrow's
// left and right sides before reduction, and the type arguments that an alias
// drops, so that what's dropped or changed is checked at use sites.
static bool walk_body_alias_typeargs(ast_t* alias_ref, ast_t* def_tps,
  ast_t* typeargs, ast_t* m_tps, ast_t* r_tps, pass_opt_t* opt,
  alias_descendant_fn fn, void* ctx, astlist_t* seen_defs,
  walk_refs_t* seen_alias_refs, size_t* steps, bool* over_limit)
{
  // Reifying a reference to a renaming alias gives one of its type arguments,
  // and unfolding an alias gives only the ones that it uses. The others are
  // gone, and still have to be valid.
  ast_t* alias_def = (ast_t*)ast_data(alias_ref);
  size_t kept = typealias_ref_renames(alias_ref);
  size_t index = 0;

  for(ast_t* arg = ast_child(ast_childidx(alias_ref, 1)); arg != NULL;
    arg = ast_sibling(arg), index++)
  {
    if((kept != SIZE_MAX) ? (index != kept) :
      (typealias_param_paths(alias_def, index) == 0))
    {
      ast_t* r_arg = (ast_id(def_tps) == TK_TYPEPARAMS) ?
        reify_keep_unused(arg, def_tps, typeargs, opt, true) : ast_dup(arg);

      if(r_arg != NULL)
      {
        if((m_tps != NULL) && (r_tps != NULL))
          guard_rebind_method_typeparams(r_arg, m_tps, r_tps);

        // Keep it a type argument. Some checks are only for a whole type.
        ast_t* ref = ast_dup(alias_ref);
        ast_t* ref_arg = ast_childidx(ast_childidx(ref, 1), index);
        ast_replace(&ref_arg, r_arg);
        bool ok = walk_alias_descendants_rec(ref_arg, opt, fn, ctx, seen_defs,
          seen_alias_refs, steps, over_limit);
        ast_free_unattached(ref);

        if(!ok)
          return false;
      }
    }

    if(!walk_body_arrows(arg, def_tps, typeargs, m_tps, r_tps, opt, fn, ctx,
      seen_defs, seen_alias_refs, steps, over_limit))
      return false;
  }

  return true;
}

static bool walk_body_arrow_operand(ast_t* side, ast_t* def_tps,
  ast_t* typeargs, ast_t* m_tps, ast_t* r_tps, pass_opt_t* opt,
  alias_descendant_fn fn, void* ctx, astlist_t* seen_defs,
  walk_refs_t* seen_alias_refs, size_t* steps, bool* over_limit)
{
  if(side == NULL)
    return true;

  switch(ast_id(side))
  {
    case TK_ARROW:
      return walk_body_arrows(side, def_tps, typeargs, m_tps, r_tps, opt, fn,
        ctx, seen_defs, seen_alias_refs, steps, over_limit);

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* child = ast_child(side); child != NULL;
        child = ast_sibling(child))
      {
        if(!walk_body_arrow_operand(child, def_tps, typeargs, m_tps, r_tps, opt,
          fn, ctx, seen_defs, seen_alias_refs, steps, over_limit))
          return false;
      }
      return true;

    default:
    {
      bool ok = true;
      ast_t* r_side = (ast_id(def_tps) == TK_TYPEPARAMS) ?
        reify_defer_arrows(side, def_tps, typeargs, opt, true) :
        ast_dup(side);

      if(r_side != NULL)
      {
        if((m_tps != NULL) && (r_tps != NULL))
          guard_rebind_method_typeparams(r_side, m_tps, r_tps);

        ok = walk_alias_descendants_rec(r_side, opt, fn, ctx, seen_defs,
          seen_alias_refs, steps, over_limit);
        ast_free_unattached(r_side);
      }

      if(ok && (ast_id(side) == TK_NOMINAL))
        ok = walk_body_arrows(side, def_tps, typeargs, m_tps, r_tps, opt, fn,
          ctx, seen_defs, seen_alias_refs, steps, over_limit);
      else if(ok && (ast_id(side) == TK_TYPEALIASREF))
        ok = walk_body_alias_typeargs(side, def_tps, typeargs, m_tps, r_tps,
          opt, fn, ctx, seen_defs, seen_alias_refs, steps, over_limit);

      return ok;
    }
  }
}

static bool walk_body_arrows(ast_t* body, ast_t* def_tps, ast_t* typeargs,
  ast_t* m_tps, ast_t* r_tps, pass_opt_t* opt, alias_descendant_fn fn,
  void* ctx, astlist_t* seen_defs, walk_refs_t* seen_alias_refs,
  size_t* steps, bool* over_limit)
{
  if(body == NULL)
    return true;

  if(++(*steps) > WALK_ALIAS_WORK_LIMIT)
  {
    *over_limit = true;
    return false;
  }

  switch(ast_id(body))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* child = ast_child(body); child != NULL;
        child = ast_sibling(child))
      {
        if(!walk_body_arrows(child, def_tps, typeargs, m_tps, r_tps, opt, fn,
          ctx, seen_defs, seen_alias_refs, steps, over_limit))
          return false;
      }
      return true;

    case TK_NOMINAL:
      for(ast_t* arg = ast_child(ast_childidx(body, 2)); arg != NULL;
        arg = ast_sibling(arg))
      {
        if(!walk_body_arrows(arg, def_tps, typeargs, m_tps, r_tps, opt, fn, ctx,
          seen_defs, seen_alias_refs, steps, over_limit))
          return false;
      }
      return true;

    case TK_ARROW:
    {
      AST_GET_CHILDREN(body, left, right);

      if(ast_arrow_has_unbuilt_left(body))
      {
        ast_t* r_arrow = (ast_id(def_tps) == TK_TYPEPARAMS) ?
          reify_defer_arrows(body, def_tps, typeargs, opt, true) :
          ast_dup(body);

        if(r_arrow == NULL)
          return true;

        if((m_tps != NULL) && (r_tps != NULL))
          guard_rebind_method_typeparams(r_arrow, m_tps, r_tps);

        bool ok = (ast_id(r_arrow) != TK_ARROW) ||
          fn(r_arrow, ALIAS_PART_VIEWPOINT, opt, ctx);
        ast_free_unattached(r_arrow);

        if(!ok)
          return false;
      }

      if(!walk_body_arrow_operand(left, def_tps, typeargs, m_tps, r_tps, opt,
        fn, ctx, seen_defs, seen_alias_refs, steps, over_limit))
        return false;

      return walk_body_arrow_operand(right, def_tps, typeargs, m_tps, r_tps,
        opt, fn, ctx, seen_defs, seen_alias_refs, steps, over_limit);
    }

    case TK_TYPEALIASREF:
    {
      if(!walk_body_alias_typeargs(body, def_tps, typeargs, m_tps, r_tps, opt,
        fn, ctx, seen_defs, seen_alias_refs, steps, over_limit))
        return false;

      ast_t* inner_def = (ast_t*)ast_data(body);

      if(!typealias_body_has_arrow(inner_def))
        return true;

      ast_t* r_ref = (ast_id(def_tps) == TK_TYPEPARAMS) ?
        reify_defer_arrows(body, def_tps, typeargs, opt, true) : ast_dup(body);

      if(r_ref == NULL)
        return true;

      if((m_tps != NULL) && (r_tps != NULL))
        guard_rebind_method_typeparams(r_ref, m_tps, r_tps);

      bool ok = walk_alias_descendants_rec(r_ref, opt, fn, ctx, seen_defs,
        seen_alias_refs, steps, over_limit);
      ast_free_unattached(r_ref);
      return ok;
    }

    default:
      return true;
  }
}

// Walk the type arguments in `type`, a part of the body of the alias of
// `growth`, that replace_growing_args takes out. No unfold shows them.
// `seen_defs` has a NULL in it while the walk is in one of them. An alias in
// there doesn't get this walk, because its type arguments can be larger each
// time.
static bool walk_growing_args(const alias_growth_t* growth, ast_t* type,
  ast_t* def_tps, ast_t* typeargs, pass_opt_t* opt, alias_descendant_fn fn,
  void* ctx, astlist_t* seen_defs, walk_refs_t* seen_alias_refs,
  size_t* steps, bool* over_limit)
{
  if(ast_id(type) == TK_TYPEALIASREF)
  {
    for(ast_t* arg = ast_child(ast_childidx(type, 1)); arg != NULL;
      arg = ast_sibling(arg))
    {
      if(!arg_grows(growth, type, arg))
      {
        if(!walk_growing_args(growth, arg, def_tps, typeargs, opt, fn, ctx,
          seen_defs, seen_alias_refs, steps, over_limit))
          return false;

        continue;
      }

      ast_t* r_arg = reify(arg, def_tps, typeargs, opt, true);

      if(r_arg == NULL)
        continue;

      bool ok = walk_alias_descendants_rec(r_arg, opt, fn, ctx, seen_defs,
        seen_alias_refs, steps, over_limit);
      ast_free_unattached(r_arg);

      if(!ok)
        return false;
    }

    return true;
  }

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if(!walk_growing_args(growth, child, def_tps, typeargs, opt, fn, ctx,
      seen_defs, seen_alias_refs, steps, over_limit))
      return false;
  }

  return true;
}

static bool walk_alias_descendants_rec(ast_t* type, pass_opt_t* opt,
  alias_descendant_fn fn, void* ctx, astlist_t* seen_defs,
  walk_refs_t* seen_alias_refs, size_t* steps, bool* over_limit)
{
  if(type == NULL)
    return true;

  if(++(*steps) > WALK_ALIAS_WORK_LIMIT)
  {
    *over_limit = true;
    return false;
  }

  if(ast_id(type) == TK_TYPEALIASREF)
  {
    const void* ignored;

    if(alias_memo_get(seen_alias_refs->memo, type, &ignored))
      return true;

    alias_memo_add(&seen_alias_refs->memo, type, NULL);
  }

  if(!fn(type, ALIAS_PART_TYPE, opt, ctx))
    return false;

  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    {
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(!walk_alias_descendants_rec(child, opt, fn, ctx, seen_defs,
          seen_alias_refs, steps, over_limit))
          return false;
      }

      return true;
    }

    case TK_ARROW:
    {
      AST_GET_CHILDREN(type, left, right);

      if(!walk_alias_descendants_rec(left, opt, fn, ctx, seen_defs,
        seen_alias_refs, steps, over_limit))
        return false;

      return walk_alias_descendants_rec(right, opt, fn, ctx, seen_defs,
        seen_alias_refs, steps, over_limit);
    }

    case TK_NOMINAL:
    {
      ast_t* typeargs = ast_childidx(type, 2);

      for(ast_t* arg = ast_child(typeargs); arg != NULL;
        arg = ast_sibling(arg))
      {
        if(!walk_alias_descendants_rec(arg, opt, fn, ctx, seen_defs,
          seen_alias_refs, steps, over_limit))
          return false;
      }

      ast_t* def = (ast_t*)ast_data(type);

      if(is_generic_lambda_type_def(def))
      {
        ast_t* def_tps = ast_childidx(def, 1);

        if(seen_defs_count(seen_defs, def) > ast_childcount(def_tps))
          return true;

        // The capability of a lambda type doesn't change the types in it.
        // Without this, each viewpoint around a lambda type doubles the work.
        ast_t* key = ast_dup(type);
        ast_t* cap = ast_childidx(key, 3);
        ast_replace(&cap, ast_from(cap, TK_NONE));
        ast_t* eph = ast_childidx(key, 4);
        ast_replace(&eph, ast_from(eph, TK_NONE));
        const void* ignored;
        bool seen = alias_memo_get(seen_alias_refs->memo, key, &ignored);

        if(!seen)
          alias_memo_add(&seen_alias_refs->memo, key, NULL);

        ast_free_unattached(key);

        if(seen)
          return true;

        astlist_t* next_defs = astlist_push(seen_defs, def);
        ast_t* members = ast_childidx(def, 4);
        bool ok = true;

        for(ast_t* m = ast_child(members); ok && (m != NULL);
          m = ast_sibling(m))
        {
          if((ast_id(m) != TK_FUN) && (ast_id(m) != TK_BE) &&
            (ast_id(m) != TK_NEW))
            continue;

          ast_t* m_tps = ast_childidx(m, 2);
          ast_t* r_tps = NULL;

          if(ast_id(m_tps) == TK_TYPEPARAMS)
          {
            r_tps = reify_keep_unused(m_tps, def_tps, typeargs, opt, true);

            if(r_tps != NULL)
            {
              seen_alias_refs->copies = astlist_push(seen_alias_refs->copies,
                r_tps);

              for(ast_t* rtp = ast_child(r_tps); rtp != NULL;
                rtp = ast_sibling(rtp))
                ast_setdata(rtp, rtp);

              guard_rebind_method_typeparams(r_tps, m_tps, r_tps);

              for(ast_t* rtp = ast_child(r_tps); ok && (rtp != NULL);
                rtp = ast_sibling(rtp))
              {
                ast_t* constraint = ast_childidx(rtp, 1);
                ok = fn(constraint, ALIAS_PART_CONSTRAINT, opt, ctx) &&
                  walk_alias_descendants_rec(constraint, opt, fn, ctx,
                    next_defs, seen_alias_refs, steps, over_limit) &&
                  walk_alias_descendants_rec(ast_childidx(rtp, 2), opt, fn, ctx,
                    next_defs, seen_alias_refs, steps, over_limit);
              }

              for(ast_t* tp = ast_child(m_tps); ok && (tp != NULL);
                tp = ast_sibling(tp))
              {
                ok = walk_body_arrows(ast_childidx(tp, 1), def_tps, typeargs,
                  m_tps, r_tps, opt, fn, ctx, next_defs, seen_alias_refs, steps,
                  over_limit) &&
                  walk_body_arrows(ast_childidx(tp, 2), def_tps, typeargs,
                    m_tps, r_tps, opt, fn, ctx, next_defs, seen_alias_refs,
                    steps, over_limit);
              }
            }
          }

          if(ok)
          {
            ast_t* m_params = ast_childidx(m, 3);
            ast_t* r_params = reify_keep_unused(m_params, def_tps, typeargs,
              opt, true);

            if(r_params != NULL)
            {
              if(r_tps != NULL)
                guard_rebind_method_typeparams(r_params, m_tps, r_tps);

              for(ast_t* p = ast_child(r_params); ok && (p != NULL);
                p = ast_sibling(p))
                ok = fn(p, ALIAS_PART_PARAM, opt, ctx) &&
                  walk_alias_descendants_rec(ast_childidx(p, 1), opt, fn, ctx,
                    next_defs, seen_alias_refs, steps, over_limit);

              ast_free_unattached(r_params);
            }

            for(ast_t* p = ast_child(m_params); ok && (p != NULL);
              p = ast_sibling(p))
              ok = walk_body_arrows(ast_childidx(p, 1), def_tps, typeargs,
                m_tps, r_tps, opt, fn, ctx, next_defs, seen_alias_refs, steps,
                over_limit);
          }

          if(ok)
          {
            ast_t* m_ret = ast_childidx(m, 4);
            ast_t* r_ret = reify_keep_unused(m_ret, def_tps, typeargs, opt,
              true);

            if(r_ret != NULL)
            {
              if(r_tps != NULL)
                guard_rebind_method_typeparams(r_ret, m_tps, r_tps);

              ok = walk_alias_descendants_rec(r_ret, opt, fn, ctx, next_defs,
                seen_alias_refs, steps, over_limit);
              ast_free_unattached(r_ret);
            }

            if(ok)
              ok = walk_body_arrows(m_ret, def_tps, typeargs, m_tps, r_tps, opt,
                fn, ctx, next_defs, seen_alias_refs, steps, over_limit);
          }

          for(covered_member_t* c = program_covered_members(m);
            ok && (c != NULL); c = c->next)
          {
            if(c->method != m)
              continue;

            ast_t* r_member = reify_keep_unused(c->type, def_tps, typeargs, opt,
              true);

            if(r_member != NULL)
            {
              if(r_tps != NULL)
                guard_rebind_method_typeparams(r_member, m_tps, r_tps);

              ok = walk_alias_descendants_rec(r_member, opt, fn, ctx, next_defs,
                seen_alias_refs, steps, over_limit);
              ast_free_unattached(r_member);
            }

            ok = ok && walk_body_arrows(c->type, def_tps, typeargs, m_tps,
              r_tps, opt, fn, ctx, next_defs, seen_alias_refs, steps,
              over_limit);
          }

          if(ok)
          {
            for(alias_viewpoint_t* v = program_alias_viewpoints(m);
              ok && (v != NULL); v = v->next)
            {
              if(v->def == m)
              {
                ok = walk_body_arrows(v->arrow, def_tps, typeargs, m_tps, r_tps,
                  opt, fn, ctx, next_defs, seen_alias_refs, steps, over_limit);
              }
            }
          }
        }

        ast_t* popped = NULL;
        astlist_pop(next_defs, &popped);
        return ok;
      }

      return true;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* def = (ast_t*)ast_data(type);
      ast_t* typeargs = ast_childidx(type, 1);

      for(ast_t* arg = ast_child(typeargs); arg != NULL;
        arg = ast_sibling(arg))
      {
        if(!walk_alias_descendants_rec(arg, opt, fn, ctx, seen_defs,
          seen_alias_refs, steps, over_limit))
          return false;
      }

      bool ok = true;
      bool has_outer_cap = (ast_id(ast_childidx(type, 2)) != TK_NONE);
      bool body_has_cap = typealias_has_body_cap(def);
      bool body_has_arrow = typealias_body_has_arrow(def);

      if(!has_outer_cap && !body_has_cap && !body_has_arrow &&
        !typealias_has_open_lambda(def, opt))
        return true;

      ast_t* def_tps = ((def != NULL) && (ast_id(def) == TK_TYPE)) ?
        ast_childidx(def, 1) : NULL;
      size_t max_reentries = ((def_tps != NULL) &&
        (ast_id(def_tps) == TK_TYPEPARAMS)) ? ast_childcount(def_tps) : 0;
      bool can_enter = (def == NULL) ||
        (seen_defs_count(seen_defs, def) <= max_reentries);

      if(ok && can_enter && (def != NULL) && (ast_id(def) == TK_TYPE))
      {
        astlist_t* next_defs = astlist_push(seen_defs, def);
        ast_t* body = typealias_body(def);
        bool grows = (body != NULL) && alias_grows(def);

        if(grows)
        {
          const alias_growth_t* growth = program_alias_growth(def);

          if(seen_defs_count(seen_defs, NULL) == 0)
          {
            astlist_t* growing_defs = astlist_push(next_defs, NULL);
            ok = walk_growing_args(growth, body, def_tps, typeargs, opt, fn,
              ctx, growing_defs, seen_alias_refs, steps, over_limit);
            ast_t* popped = NULL;
            astlist_pop(growing_defs, &popped);
          }

          body = ast_dup(body);
          replace_growing_args(growth, &body);
        }

        // Walk the unannotated body first so inner capability rules are
        // checked before the outer capability overwrites them.
        if(ok && body_has_cap && has_outer_cap)
        {
          ast_t* stripped = ast_dup(type);
          ast_setid(ast_childidx(stripped, 2), TK_NONE);
          ast_setid(ast_childidx(stripped, 3), TK_NONE);
          const void* ignored = NULL;

          if(!alias_memo_get(seen_alias_refs->memo, stripped, &ignored))
          {
            alias_memo_add(&seen_alias_refs->memo, stripped, NULL);

            if((body != NULL) && type_has_direct_typealiasref(body))
            {
              ast_t* step = (ast_id(def_tps) == TK_TYPEPARAMS) ?
                reify(body, def_tps, typeargs, opt, true) : ast_dup(body);

              if(step != NULL)
              {
                ok = walk_alias_descendants_rec(step, opt, fn, ctx, next_defs,
                  seen_alias_refs, steps, over_limit);
                ast_free_unattached(step);
              }
            }

            if(ok)
            {
              ast_t* unfolded_stripped = typealias_unfold_nested(stripped);

              if(unfolded_stripped != NULL)
              {
                ok = walk_alias_descendants_rec(unfolded_stripped, opt, fn, ctx,
                  next_defs, seen_alias_refs, steps, over_limit);
                ast_free_unattached(unfolded_stripped);
              }
            }
          }

          ast_free_unattached(stripped);
        } else if(ok && body_has_cap && !has_outer_cap) {
          // Single-step reify an alias whose body contains capabilities and a
          // direct inner type alias reference (such as `type WrapVal[X] is
          // ToIso[X] val`) so nested annotated aliases are checked before
          // unfolding collapses them.
          if((body != NULL) && type_has_direct_typealiasref(body))
          {
            ast_t* step = (ast_id(def_tps) == TK_TYPEPARAMS) ?
              reify(body, def_tps, typeargs, opt, true) : ast_dup(body);

            if(step != NULL)
            {
              ok = walk_alias_descendants_rec(step, opt, fn, ctx, next_defs,
                seen_alias_refs, steps, over_limit);
              ast_free_unattached(step);
            }
          }
        }

        if(ok)
        {
          ast_t* unfolded = typealias_unfold_nested(type);

          if(unfolded != NULL)
          {
            ok = walk_alias_descendants_rec(unfolded, opt, fn, ctx, next_defs,
              seen_alias_refs, steps, over_limit);
            ast_free_unattached(unfolded);
          }
        }

        if(ok && (body != NULL))
        {
          ok = walk_body_arrows(body, def_tps, typeargs, NULL, NULL, opt, fn,
            ctx, next_defs, seen_alias_refs, steps, over_limit);
        }

        if(ok)
        {
          for(alias_viewpoint_t* v = program_alias_viewpoints(def);
            ok && (v != NULL); v = v->next)
          {
            if((v->def == def) && ((v->default_of == SIZE_MAX) ||
              ((ast_id(typeargs) == TK_TYPEARGS) &&
                ast_checkflag(ast_childidx(typeargs, v->default_of),
                  AST_FLAG_DEFAULT_TYPEARG))))
            {
              ok = walk_body_arrows(v->arrow, def_tps, typeargs, NULL, NULL,
                opt, fn, ctx, next_defs, seen_alias_refs, steps, over_limit);
            }
          }
        }

        if(grows)
          ast_free_unattached(body);

        // The lambda types in the constraints of the alias's type parameters.
        for(ast_t* tp = ast_child(def_tps); ok && (tp != NULL);
          tp = ast_sibling(tp))
        {
          ast_t* constraint = ast_childidx(tp, 1);

          if(!has_open_lambda(constraint, opt))
            continue;

          ast_t* r_constraint = reify_keep_unused(constraint, def_tps, typeargs,
            opt, true);

          if(r_constraint != NULL)
          {
            ok = walk_alias_descendants_rec(r_constraint, opt, fn, ctx,
              next_defs, seen_alias_refs, steps, over_limit);
            ast_free_unattached(r_constraint);
          }

          ok = ok && walk_body_arrows(constraint, def_tps, typeargs, NULL, NULL,
            opt, fn, ctx, next_defs, seen_alias_refs, steps, over_limit);
        }

        ast_t* popped = NULL;
        astlist_pop(next_defs, &popped);
      }

      return ok;
    }

    default:
      return true;
  }
}

bool walk_alias_descendants(ast_t* type, ast_t* pos, pass_opt_t* opt,
  alias_descendant_fn fn, void* ctx)
{
  walk_refs_t seen_aliases = {NULL, NULL};
  size_t steps = 0;
  bool over_limit = false;
  unfold_scope_begin();
  subtype_temp_typeparam_enter();
  bool ok = walk_alias_descendants_rec(type, opt, fn, ctx,
    NULL, &seen_aliases, &steps, &over_limit);
  subtype_temp_typeparam_leave();
  unfold_scope_end();
  alias_memo_free(seen_aliases.memo);

  while(seen_aliases.copies != NULL)
  {
    ast_t* copy = NULL;
    seen_aliases.copies = astlist_pop(seen_aliases.copies, &copy);
    ast_free_unattached(copy);
  }

  if(over_limit && (opt != NULL) && (pos != NULL))
  {
    ast_error(opt->check.errors, pos, "this type is too complex to check");
  }

  return ok;
}

bool typeexpr_in_built_type(ast_t* type)
{
  for(ast_t* p = type; (p != NULL) &&
    (typealias_is_type_node(p) || (ast_id(p) == TK_TYPEARGS));
    p = ast_parent(p))
  {
    if(ast_checkflag(p, AST_FLAG_SYNTHESIZED | AST_FLAG_BUILT_TYPE))
      return true;
  }

  return false;
}

// Whether `type` names a type parameter of an alias, or one with a constraint
// that does. With `cap_only`, one with an explicit capability doesn't count.
// `seen` has the type parameters that the search has been to.
static bool param_decides(ast_t* type, bool cap_only, astlist_t** seen)
{
  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(type);

    if(cap_only && (type_starts_with_pending_capset(type) ||
      cap_series_has_conversion(type)))
      return false;

    if(is_alias_typeparam(typeparam_root(def)))
      return true;

    if(astlist_find(*seen, def) != NULL)
      return false;

    *seen = astlist_push(*seen, def);
    return param_decides(ast_childidx(def, 1), cap_only, seen);
  }

  // The type arguments of a nominal type don't change its capability.
  if(cap_only && (ast_id(type) == TK_NOMINAL))
    return false;

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if(param_decides(child, cap_only, seen))
      return true;
  }

  return false;
}

bool typealias_param_decides(ast_t* type, bool cap_only)
{
  astlist_t* seen = NULL;
  bool r = param_decides(type, cap_only, &seen);
  astlist_free(seen);
  return r;
}
