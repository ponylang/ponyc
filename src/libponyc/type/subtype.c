#include "subtype.h"
#include "alias.h"
#include "assemble.h"
#include "cap.h"
#include "matchtype.h"
#include "reify.h"
#include "subtype_cache.h"
#include "type_assume.h"
#include "typealias.h"
#include "typeparam.h"
#include "viewpoint.h"
#include "../ast/astbuild.h"
#include "../expr/literal.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <limits.h>
#include <string.h>


typedef enum
{
  CHECK_CAP_SUB,
  CHECK_CAP_EQ,
  CHECK_CAP_BOUND,
  CHECK_CAP_IGNORE
} check_cap_t;


static bool is_eq_typeargs(ast_t* a, ast_t* b, errorframe_t* errorf,
  pass_opt_t* opt);
static bool is_x_sub_typeparam(ast_t* sub, ast_t* super,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt);
static bool is_x_sub_arrow(ast_t* sub, ast_t* super,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt);
static bool is_isect_sub_x(ast_t* sub, ast_t* super, check_cap_t check_cap,
  errorframe_t* errorf, pass_opt_t* opt);
static bool is_nominal_sub_x(ast_t* sub, ast_t* super, check_cap_t check_cap,
  errorframe_t* errorf, pass_opt_t* opt);
static bool is_typeparam_sub_x(ast_t* sub, ast_t* super, check_cap_t check_cap,
  errorframe_t* errorf, pass_opt_t* opt);
static bool is_x_sub_x(ast_t* sub, ast_t* super, check_cap_t check_cap,
  errorframe_t* errorf, pass_opt_t* opt);
static bool guards_equivalent(ast_t* a, ast_t* b, ast_t* spec, pass_opt_t* opt);
static bool guard_implies(ast_t* a, ast_t* b);
static ast_t* earlier_incompatible_spec(ast_t* sub_raw, ast_t* match,
  ast_t* sub_typeparams, ast_t* sub_typeargs, ast_t* super_spec,
  ast_t* r_super_spec, ast_t* super_typeparams, ast_t* super_typeargs,
  pass_opt_t* opt);
static void report_earlier_spec(errorframe_t* errorf, ast_t* sub,
  ast_t* super, ast_t* method_id, ast_t* earlier, ast_t* sub_typeparams,
  ast_t* sub_typeargs, ast_t* super_spec, ast_t* r_super_spec,
  pass_opt_t* opt);

static void struct_cant_be_x(ast_t* sub, ast_t* super, errorframe_t* errorf,
  const char* entity, pass_opt_t* opt)
{
  if(errorf == NULL)
    return;

  ast_error_frame(errorf, sub,
    "%s is not a subtype of %s: a struct can't be a subtype of %s",
    ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab), entity);
}

static void cap_not_in_constraint_frame(ast_t* sub, ast_t* super,
  errorframe_t* errorf, pass_opt_t* opt)
{
  if(errorf == NULL)
    return;

  ast_error_frame(errorf, sub,
    "%s is not in constraint %s: %s%s is not in constraint %s%s",
    ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab),
    cap_print(type_cap(sub)), cap_print(type_eph(sub)),
    cap_print(type_cap(super)), cap_print(type_eph(super)));
}

static bool is_sub_cap_and_eph(ast_t* sub, ast_t* super, check_cap_t check_cap,
  errorframe_t* errorf, pass_opt_t* opt)
{
  (void)opt;

  token_id sub_cap = type_cap(sub);
  token_id sub_eph = type_eph(sub);
  token_id super_cap = type_cap(super);
  token_id super_eph = type_eph(super);

  switch(check_cap)
  {
    case CHECK_CAP_IGNORE:
      return true;

    case CHECK_CAP_SUB:
    {
      if(is_cap_sub_cap(sub_cap, sub_eph, super_cap, super_eph))
        return true;

      if(errorf != NULL)
      {
        ast_error_frame(errorf, sub,
          "%s is not a subtype of %s: %s%s is not a subcap of %s%s",
          ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab),
          cap_print(sub_cap), cap_print(sub_eph),
          cap_print(super_cap), cap_print(super_eph));

        if(is_cap_sub_cap(sub_cap, TK_EPHEMERAL, super_cap, super_eph))
          ast_error_frame(errorf, type_cap_pos(sub),
            "this would be possible if the subcap were more ephemeral. "
            "Perhaps you meant to consume this variable");

        const char* generic = NULL;
        switch(super_cap)
        {
          case TK_CAP_READ:  generic = "ref, val, box"; break;
          case TK_CAP_SEND:  generic = "iso, val, tag"; break;
          case TK_CAP_SHARE: generic = "val, tag"; break;
          case TK_CAP_ANY:   generic = "iso, trn, ref, val, box, tag"; break;
          default: break;
        }

        if(generic != NULL)
          ast_error_frame(errorf, type_cap_pos(sub),
            "%s is a generic capability standing for {%s}; a capability is a "
            "subcap of it only if it is a subcap of every one of those",
            cap_print(super_cap), generic);
      }

      return false;
    }

    case CHECK_CAP_EQ:
    {
      if(is_cap_sub_cap_constraint(sub_cap, sub_eph, super_cap, super_eph))
        return true;

      cap_not_in_constraint_frame(sub, super, errorf, opt);
      return false;
    }

    case CHECK_CAP_BOUND:
    {
      if(is_cap_sub_cap_bound(sub_cap, sub_eph, super_cap, super_eph))
        return true;

      if(errorf != NULL)
      {
        ast_error_frame(errorf, sub,
          "%s is not a subtype of %s: %s%s is not a subcap of %s%s",
          ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab),
          cap_print(sub_cap), cap_print(sub_eph),
          cap_print(super_cap), cap_print(super_eph));

        if(is_cap_sub_cap_bound(sub_cap, TK_EPHEMERAL, super_cap, super_eph))
          ast_error_frame(errorf, type_cap_pos(sub),
            "this would be possible if the subcap were more ephemeral. "
            "Perhaps you meant to consume this variable");
      }

      return false;
    }
  }

  pony_assert(0);
  return false;
}

static bool is_eq_typeargs(ast_t* a, ast_t* b, errorframe_t* errorf,
  pass_opt_t* opt)
{
  pony_assert(ast_id(a) == TK_NOMINAL);
  pony_assert(ast_id(b) == TK_NOMINAL);

  // Check typeargs are the same.
  ast_t* a_arg = ast_child(ast_childidx(a, 2));
  ast_t* b_arg = ast_child(ast_childidx(b, 2));
  bool ret = true;

  while((a_arg != NULL) && (b_arg != NULL))
  {
    if(!is_eqtype(a_arg, b_arg, errorf, opt))
      ret = false;

    a_arg = ast_sibling(a_arg);
    b_arg = ast_sibling(b_arg);
  }

  if(!ret && errorf != NULL)
  {
    ast_error_frame(errorf, a,
      "%s has different type arguments than %s (the type arguments must be equivalent, not covariant nor contravariant)",
      ast_print_type(a, opt->strtab), ast_print_type(b, opt->strtab));
    ast_error_frame(errorf, a,
      "this might be possible if either %s or %s were an interface rather than a concrete type",
      ast_print_type(a, opt->strtab), ast_print_type(b, opt->strtab));
  }

  // Make sure we had the same number of typeargs.
  if((a_arg != NULL) || (b_arg != NULL))
  {
    if(errorf != NULL)
    {
      ast_error_frame(errorf, a,
        "%s has a different number of type arguments than %s",
        ast_print_type(a, opt->strtab), ast_print_type(b, opt->strtab));
    }

    ret = false;
  }

  return ret;
}

static bool is_reified_fun_sub_fun(ast_t* sub, ast_t* super,
  errorframe_t* errorf, pass_opt_t* opt)
{
  AST_GET_CHILDREN(sub, sub_cap, sub_id, sub_typeparams, sub_params,
    sub_result, sub_guard, sub_throws);

  AST_GET_CHILDREN(super, super_cap, super_id, super_typeparams, super_params,
    super_result, super_guard, super_throws);

  switch(ast_id(sub))
  {
    case TK_NEW:
    {
      // Covariant receiver.
      if(!is_cap_sub_cap(ast_id(sub_cap), TK_NONE, ast_id(super_cap), TK_NONE))
      {
        if(errorf != NULL)
        {
          ast_error_frame(errorf, sub,
            "%s constructor is not a subtype of %s constructor",
            ast_print_type(sub_cap, opt->strtab), ast_print_type(super_cap, opt->strtab));
        }

        return false;
      }

      // Covariant result. See the coupling note on the TK_FUN/TK_BE
      // covariant-result branch below about divergence on recursive
      // generic interfaces and the divergence guard in is_x_sub_x.
      if(!is_subtype(sub_result, super_result, errorf, opt))
      {
        if(errorf != NULL)
        {
          ast_error_frame(errorf, sub,
            "constructor result %s is not a subtype of %s",
            ast_print_type(sub_result, opt->strtab), ast_print_type(super_result, opt->strtab));
        }

        return false;
      }
      break;
    }

    case TK_FUN:
    case TK_BE:
    {
      bool sub_bare = ast_id(sub_cap) == TK_AT;
      pony_assert(sub_bare == (ast_id(super_cap) == TK_AT));

      // Contravariant receiver.
      if(!sub_bare &&
        !is_cap_sub_cap(ast_id(super_cap), TK_NONE, ast_id(sub_cap), TK_NONE))
      {
        if(errorf != NULL)
        {
          ast_error_frame(errorf, sub,
            "%s method is not a subtype of %s method",
            ast_print_type(sub_cap, opt->strtab), ast_print_type(super_cap, opt->strtab));
        }

        return false;
      }

      // Covariant result.
      // NOTE: is_reified_fun_sub_fun recurses into subtype checks at
      // four sites — the TK_NEW covariant result above, this
      // TK_FUN/TK_BE covariant result, the contravariant type parameter
      // constraints below, and the contravariant parameter types below.
      // Any of these can produce drifting same-def chains on
      // structurally-recursive generic interfaces (e.g. an interface
      // method whose return type, parameter type, or type-parameter
      // constraint references the same interface with strictly larger
      // type arguments). Termination relies on the recursion-divergence
      // guard in is_x_sub_x. If you change how any of these four
      // recursions work, revisit that guard. See ponylang/ponyc#1216.
      if(!is_subtype(sub_result, super_result, errorf, opt))
      {
        if(errorf != NULL)
        {
          ast_error_frame(errorf, sub,
            "method result %s is not a subtype of %s",
            ast_print_type(sub_result, opt->strtab), ast_print_type(super_result, opt->strtab));
        }

        return false;
      }
      break;
    }

    default: {}
  }

  // Contravariant type parameter constraints.
  ast_t* sub_typeparam = ast_child(sub_typeparams);
  ast_t* super_typeparam = ast_child(super_typeparams);

  while((sub_typeparam != NULL) && (super_typeparam != NULL))
  {
    ast_t* sub_constraint = ast_childidx(sub_typeparam, 1);
    ast_t* super_constraint = ast_childidx(super_typeparam, 1);

    // Contravariant recursion. See the coupling note on the TK_FUN/TK_BE
    // covariant-result branch above about divergence on recursive
    // generic interfaces and the divergence guard in is_x_sub_x.
    if(!is_x_sub_x(super_constraint, sub_constraint, CHECK_CAP_EQ, errorf,
      opt))
    {
      if(errorf != NULL)
      {
        ast_error_frame(errorf, sub,
          "type parameter constraint %s is not a supertype of %s",
          ast_print_type(sub_constraint, opt->strtab), ast_print_type(super_constraint, opt->strtab));
      }

      return false;
    }

    sub_typeparam = ast_sibling(sub_typeparam);
    super_typeparam = ast_sibling(super_typeparam);
  }

  // Contravariant parameters.
  ast_t* sub_param = ast_child(sub_params);
  ast_t* super_param = ast_child(super_params);

  while((sub_param != NULL) && (super_param != NULL))
  {
    // observational: must pass K^ to argument of type K
    ast_t* sub_type = consume_type(ast_childidx(sub_param, 1), TK_NONE,
      false, NULL, opt);
    ast_t* super_type = consume_type(ast_childidx(super_param, 1), TK_NONE,
      false, NULL, opt);
    if (sub_type == NULL || super_type == NULL)
    {
      // invalid function types
      ast_free_unattached(sub_type);
      ast_free_unattached(super_type);
      return false;
    }

    // Contravariant: the super type must be a subtype of the sub type.
    // See the coupling note on the TK_FUN/TK_BE covariant-result branch
    // above about divergence on recursive generic interfaces and the
    // divergence guard in is_x_sub_x.
    if(!is_x_sub_x(super_type, sub_type, CHECK_CAP_SUB, errorf, opt))
    {
      if(errorf != NULL)
      {
        ast_error_frame(errorf, sub, "parameter %s is not a supertype of %s",
          ast_print_type(sub_type, opt->strtab), ast_print_type(super_type, opt->strtab));
      }

      ast_free_unattached(sub_type);
      ast_free_unattached(super_type);
      return false;
    }
    ast_free_unattached(sub_type);
    ast_free_unattached(super_type);

    sub_param = ast_sibling(sub_param);
    super_param = ast_sibling(super_param);
  }

  // Covariant throws.
  if((ast_id(sub_throws) == TK_QUESTION) &&
    (ast_id(super_throws) != TK_QUESTION))
  {
    if(errorf != NULL)
    {
      ast_error_frame(errorf, sub,
        "a partial function is not a subtype of a total function");
    }

    return false;
  }

  // Covariant noalloc.
  if(ast_has_annotation(super, "noalloc", opt->strtab) &&
    !ast_has_annotation(sub, "noalloc", opt->strtab))
  {
    if(errorf != NULL)
    {
      ast_error_frame(errorf, sub,
        "a method that implements a 'noalloc' method must also be 'noalloc'");
    }

    return false;
  }

  return true;
}

// Reify a method with the type parameters of another method that has the same
// number of type parameters, so that the two can be compared. Returns the
// method itself when the other method has no type parameters.
static ast_t* reify_with_super_typeparams(ast_t* sub, ast_t* super,
  pass_opt_t* opt)
{
  ast_t* sub_typeparams = ast_childidx(sub, 2);
  ast_t* super_typeparams = ast_childidx(super, 2);

  if(ast_id(super_typeparams) == TK_NONE)
    return sub;

  pony_assert(ast_childcount(sub_typeparams) ==
    ast_childcount(super_typeparams));

  ast_t* typeargs = typeargs_naming_typeparams(super_typeparams);
  ast_t* r_sub = reify_method_def(sub, sub_typeparams, typeargs, opt);
  ast_free_unattached(typeargs);
  return r_sub;
}

// Two specializations' guards are equivalent when they test the same types,
// with `and` and `or` clauses in any order, once the sub specialization's
// method type parameters are replaced by the super specialization's. The two
// methods' own type parameters correspond by position, whatever they are
// named, so specializations with different numbers of type parameters are
// never equivalent.
static bool spec_guards_equivalent(ast_t* sub_spec, ast_t* super_spec,
  pass_opt_t* opt)
{
  if(ast_childcount(ast_childidx(sub_spec, 2)) !=
    ast_childcount(ast_childidx(super_spec, 2)))
    return false;

  ast_t* r_sub = reify_with_super_typeparams(sub_spec, super_spec, opt);
  bool ok = guards_equivalent(ast_childidx(r_sub, 5),
    ast_childidx(super_spec, 5), super_spec, opt);

  if(r_sub != sub_spec)
    ast_free_unattached(r_sub);

  return ok;
}

// Whether the guards' structure shows that the super specialization's guard
// holds wherever the sub specialization's guard holds, with the two methods'
// type parameters matched by position. False when they have different numbers
// of type parameters. When `branch` is 0 or more, only that branch of the sub
// specialization's `or` guard is used.
static bool spec_guard_implies(ast_t* sub_spec, ast_t* super_spec,
  int branch, pass_opt_t* opt)
{
  if(ast_childcount(ast_childidx(sub_spec, 2)) !=
    ast_childcount(ast_childidx(super_spec, 2)))
    return false;

  ast_t* r_sub = reify_with_super_typeparams(sub_spec, super_spec, opt);
  ast_t* guard = ast_childidx(r_sub, 5);

  if(branch >= 0)
    guard = ast_childidx(guard, (size_t)branch);

  bool ok = guard_implies(guard, ast_childidx(super_spec, 5));

  if(r_sub != sub_spec)
    ast_free_unattached(r_sub);

  return ok;
}

static bool is_fun_sub_fun(ast_t* sub, ast_t* super, errorframe_t* errorf,
  pass_opt_t* opt)
{
  token_id tsub = ast_id(sub);
  token_id tsuper = ast_id(super);

  switch(tsub)
  {
    case TK_NEW:
    case TK_BE:
    case TK_FUN:
      break;

    default:
      pony_assert(0);
      return false;
  }

  switch(tsuper)
  {
    case TK_NEW:
    case TK_BE:
    case TK_FUN:
      break;

    default:
      pony_assert(0);
      return false;
  }

  AST_GET_CHILDREN(sub, sub_cap, sub_id, sub_typeparams, sub_params);
  AST_GET_CHILDREN(super, super_cap, super_id, super_typeparams, super_params);

  // Must have the same name.
  if(ast_name(sub_id) != ast_name(super_id))
  {
    if(errorf != NULL)
    {
      ast_error_frame(errorf, sub,
        "method %s is not a subtype of method %s: they have different names",
        ast_name(sub_id), ast_name(super_id));
    }

    return false;
  }

  // A constructor can only be a subtype of a constructor.
  if(((tsub == TK_NEW) || (tsuper == TK_NEW)) && (tsub != tsuper))
  {
    if(errorf != NULL)
      ast_error_frame(errorf, sub,
        "only a constructor can be a subtype of a constructor");

    return false;
  }

  // Must have the same number of type parameters.
  if(ast_childcount(sub_typeparams) != ast_childcount(super_typeparams))
  {
    if(errorf != NULL)
      ast_error_frame(errorf, sub,
        "methods have a different number of type parameters");

    return false;
  }

  // Must have the same number of parameters.
  if(ast_childcount(sub_params) != ast_childcount(super_params))
  {
    if(errorf != NULL)
      ast_error_frame(errorf, sub,
        "methods have a different number of parameters");

    return false;
  }

  bool sub_bare = ast_id(sub_cap) == TK_AT;
  bool super_bare = ast_id(super_cap) == TK_AT;

  if(sub_bare != super_bare)
  {
    if(errorf != NULL)
    {
      ast_error_frame(errorf, sub,
        "method %s is not a subtype of method %s: their bareness differ",
        ast_name(sub_id), ast_name(super_id));
    }

    return false;
  }

  // `this` in these signatures can belong to the compared types' methods, or
  // to type arguments and type parameter constraints written in other types.
  // It does not belong to the method being checked, so it can be ref.
  bool saved_comparing = opt->check.comparing_methods;
  opt->check.comparing_methods = true;

  ast_t* r_sub = reify_with_super_typeparams(sub, super, opt);
  bool ok = is_reified_fun_sub_fun(r_sub, super, errorf, opt);

  opt->check.comparing_methods = saved_comparing;

  if(r_sub != sub)
    ast_free_unattached(r_sub);

  return ok;
}

// Comparing members compares the signatures and specialization guards of
// other types' methods. `this` in them can belong to the compared types, or to
// type arguments and type parameter constraints written in other types, so it
// can be ref even in a primitive.
static bool is_isect_sub_interface_members(ast_t* sub, ast_t* super,
  check_cap_t check_cap, bool* missing_method, errorframe_t* errorf,
  pass_opt_t* opt);

static bool is_nominal_sub_structural_members(ast_t* sub, ast_t* super,
  errorframe_t* errorf, pass_opt_t* opt);

// Sets *missing_method when no member provides one of the interface's
// methods, and every member could be looked at; then no member on its own is
// a subtype either.
static bool is_isect_sub_interface(ast_t* sub, ast_t* super,
  check_cap_t check_cap, bool* missing_method, errorframe_t* errorf,
  pass_opt_t* opt)
{
  bool saved = opt->check.comparing_methods;
  opt->check.comparing_methods = true;
  bool ok = is_isect_sub_interface_members(sub, super, check_cap,
    missing_method, errorf, opt);
  opt->check.comparing_methods = saved;
  return ok;
}

static bool is_nominal_sub_structural(ast_t* sub, ast_t* super,
  errorframe_t* errorf, pass_opt_t* opt)
{
  bool saved = opt->check.comparing_methods;
  opt->check.comparing_methods = true;
  bool ok = is_nominal_sub_structural_members(sub, super, errorf, opt);
  opt->check.comparing_methods = saved;
  return ok;
}

static bool is_x_sub_isect(ast_t* sub, ast_t* super, check_cap_t check_cap,
  errorframe_t* errorf, pass_opt_t* opt)
{
  // T1 <: T2
  // T1 <: T3
  // ---
  // T1 <: (T2 & T3)
  for(ast_t* child = ast_child(super);
    child != NULL;
    child = ast_sibling(child))
  {
    if(!is_x_sub_x(sub, child, check_cap, errorf, opt))
    {
      if(errorf != NULL)
      {
        ast_error_frame(errorf, sub,
          "%s is not a subtype of every element of %s",
          ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
      }

      return false;
    }
  }

  return true;
}

static bool is_x_sub_union(ast_t* sub, ast_t* super, check_cap_t check_cap,
  errorframe_t* errorf, pass_opt_t* opt)
{
  // T1 <: T2 or T1 <: T3
  // ---
  // T1 <: (T2 | T3)
  for(ast_t* child = ast_child(super);
    child != NULL;
    child = ast_sibling(child))
  {
    if(is_x_sub_x(sub, child, check_cap, NULL, opt))
      return true;
  }

  if(errorf != NULL)
  {
    for(ast_t* child = ast_child(super);
      child != NULL;
      child = ast_sibling(child))
    {
      is_x_sub_x(sub, child, check_cap, errorf, opt);
    }

    ast_error_frame(errorf, sub, "%s is not a subtype of any element of %s",
      ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
  }

  return false;
}

static bool is_union_sub_x(ast_t* sub, ast_t* super, check_cap_t check_cap,
  errorframe_t* errorf, pass_opt_t* opt)
{
  // T1 <: T3
  // T2 <: T3
  // ---
  // (T1 | T2) <: T3
  for(ast_t* child = ast_child(sub);
    child != NULL;
    child = ast_sibling(child))
  {
    if(!is_x_sub_x(child, super, check_cap, errorf, opt))
    {
      if(errorf != NULL)
      {
        ast_error_frame(errorf, child,
          "not every element of %s is a subtype of %s",
          ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
      }

      return false;
    }
  }

  return true;
}

static ast_t* find_method_on_def(ast_t* def, const char* name)
{
  ast_t* raw = ast_get(def, name, NULL);

  if(raw != NULL && ast_id(raw) == TK_METHODGROUP)
    raw = ast_child(raw);

  if(raw == NULL)
    return NULL;

  if(ast_id(raw) != TK_FUN && ast_id(raw) != TK_BE && ast_id(raw) != TK_NEW)
    return NULL;

  return raw;
}

// The type parameters whose upper bounds an aggregate check is following, as a
// list kept on the stack, so a cycle of constraints ends.
typedef struct isect_path_t
{
  ast_t* def;
  const struct isect_path_t* parent;
} isect_path_t;

static bool isect_path_has(const isect_path_t* path, ast_t* def)
{
  for(; path != NULL; path = path->parent)
  {
    if(path->def == def)
      return true;
  }

  return false;
}

// Whether `child` is written the same as an earlier member of its
// intersection or union. Repeating a member changes neither which methods the
// type provides nor its capability, and skipping repeats keeps a type built
// from aliases that repeat each other from being walked once per repeat.
static bool isect_repeats_sibling(ast_t* child)
{
  for(ast_t* earlier = ast_child(ast_parent(child));
    earlier != child;
    earlier = ast_sibling(earlier))
  {
    if(type_written_same(earlier, child))
      return true;
  }

  return false;
}

// Whether `type` is written the same as a member already in `members`.
static bool isect_has_member(ast_t* members, ast_t* type)
{
  for(ast_t* member = ast_child(members);
    member != NULL;
    member = ast_sibling(member))
  {
    if(type_written_same(member, type))
      return true;
  }

  return false;
}

// The type that a type parameter or an arrow is compared as, for a check of
// kind `check_cap`: its upper bound, or with CHECK_CAP_IGNORE its constraint
// or the arrow's right side. Sets *owned when the caller must free the result.
// Returns NULL when there is none.
static ast_t* upper_bound_for_check(ast_t* type, check_cap_t check_cap,
  bool* owned, pass_opt_t* opt)
{
  *owned = false;

  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    if(check_cap == CHECK_CAP_IGNORE)
      return typeparam_constraint(type);

    *owned = true;
    return typeparam_upper(type);
  }

  pony_assert(ast_id(type) == TK_ARROW);

  if(check_cap == CHECK_CAP_IGNORE)
    return ast_childidx(type, 1);

  *owned = true;
  return viewpoint_upper(type, opt);
}

// The type that an aggregate check looks through `type` to: an alias's body,
// or a type parameter's or an arrow's upper bound. Under CHECK_CAP_EQ an
// arrow's upper bound doesn't prove the arrow's capability, so an arrow gives
// nothing. Sets *def to a type parameter's definition, which the caller adds
// to the path, and sets *owned when the caller must free the result. Returns
// NULL when there is nothing to look through to, and sets *cut when that is
// because the type parameter is already on the path.
static ast_t* isect_look_through(ast_t* type, check_cap_t check_cap,
  const isect_path_t* path, bool* owned, ast_t** def, bool* cut,
  pass_opt_t* opt)
{
  *owned = false;
  *def = NULL;
  *cut = false;

  if(ast_id(type) == TK_TYPEALIASREF)
  {
    *owned = true;
    return typealias_unfold(type);
  }

  if((ast_id(type) == TK_ARROW) && (check_cap == CHECK_CAP_EQ))
    return NULL;

  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    *def = (ast_t*)ast_data(type);

    if(isect_path_has(path, *def))
    {
      *cut = true;
      return NULL;
    }
  }

  return upper_bound_for_check(type, check_cap, owned, opt);
}

// What a walk of an aggregate check found for a type that it looks through:
// whether the type provides the method being looked for, or its capability.
typedef struct isect_memo_entry_t
{
  ast_t* key;
  bool provides;
  bool found;
  bool uniform;
  token_id cap;
  token_id eph;
} isect_memo_entry_t;

// The types that one walk has looked through, and what it found. A type that
// two members reach, such as a type parameter in the constraints of two
// others, is walked once, not once for each way to reach it.
typedef struct isect_memo_t
{
  isect_memo_entry_t* entries;
  size_t count;
  size_t size;
} isect_memo_t;

static void isect_memo_init(isect_memo_t* memo)
{
  memo->entries = NULL;
  memo->count = 0;
  memo->size = 0;
}

static void isect_memo_clear(isect_memo_t* memo)
{
  for(size_t i = 0; i < memo->count; i++)
    ast_free_unattached(memo->entries[i].key);

  if(memo->entries != NULL)
    ponyint_pool_free_size(memo->size * sizeof(isect_memo_entry_t),
      memo->entries);

  isect_memo_init(memo);
}

static isect_memo_entry_t* isect_memo_find(isect_memo_t* memo, ast_t* type)
{
  for(size_t i = 0; i < memo->count; i++)
  {
    if(type_written_same(memo->entries[i].key, type))
      return &memo->entries[i];
  }

  return NULL;
}

static isect_memo_entry_t* isect_memo_add(isect_memo_t* memo, ast_t* type)
{
  if(memo->count == memo->size)
  {
    size_t size = (memo->size == 0) ? 8 : (memo->size * 2);
    memo->entries = (isect_memo_entry_t*)ponyint_pool_realloc_size(
      memo->size * sizeof(isect_memo_entry_t),
      size * sizeof(isect_memo_entry_t), memo->entries);
    memo->size = size;
  }

  isect_memo_entry_t* entry = &memo->entries[memo->count++];
  entry->key = ast_dup(type);
  entry->provides = false;
  entry->found = false;
  entry->uniform = true;
  entry->cap = TK_NONE;
  entry->eph = TK_NONE;
  return entry;
}

// Append the members of the intersection `type` to `members`, looking through
// aliases, type parameters and arrows to the intersections they stand for, so
// that the members are the same however they are grouped or named.
static void isect_flatten_members(ast_t* type, ast_t* members,
  check_cap_t check_cap, const isect_path_t* path, isect_memo_t* memo,
  bool* undecided, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(type);
        child != NULL;
        child = ast_sibling(child))
      {
        if(!isect_repeats_sibling(child))
          isect_flatten_members(child, members, check_cap, path, memo,
            undecided, opt);
      }
      return;

    case TK_TYPEALIASREF:
    case TK_TYPEPARAMREF:
    case TK_ARROW:
    {
      // A type already looked through has added its members.
      if(isect_memo_find(memo, type) != NULL)
        return;

      bool owned;
      ast_t* def;
      bool cut;
      ast_t* through = isect_look_through(type, check_cap, path, &owned,
        &def, &cut, opt);
      isect_path_t next = {def, path};

      if(through != NULL)
      {
        if(ast_id(through) == TK_ISECTTYPE)
          isect_flatten_members(through, members, check_cap, &next, memo,
            undecided, opt);
        else if(!isect_has_member(members, type))
          ast_append(members, ast_dup(type));
      } else {
        // The member is left out, but it might still be a subtype of the
        // interface on its own.
        *undecided = true;
      }

      if(owned)
        ast_free_unattached(through);

      // A visit cut short by the path is no record of the type.
      if(!cut)
        isect_memo_add(memo, type);
      return;
    }

    default:
      if(!isect_has_member(members, type))
        ast_append(members, ast_dup(type));
      return;
  }
}

// Whether a member of an intersection contributes methods and a capability to
// the aggregate structural check against an interface. A struct, a
// nosupertype type, or a type whose bareness differs from the interface's
// can't be a subtype of the interface, so it contributes neither. Returns
// false for a member that isn't a nominal type with a definition.
static bool is_isect_member_eligible(ast_t* member, bool super_bare,
  pass_opt_t* opt)
{
  if(ast_id(member) != TK_NOMINAL)
    return false;

  ast_t* def = (ast_t*)ast_data(member);
  if(def == NULL)
    return false;

  pass_id def_pass = (pass_id)ast_checkflag(def, AST_FLAG_PASS_MASK);
  pony_assert(def_pass >= PASS_TRAITS);
  (void)def_pass;

  if(ast_id(def) == TK_STRUCT)
    return false;

  if(ast_has_annotation(def, "nosupertype", opt->strtab))
    return false;

  return is_bare(member, opt) == super_bare;
}

// The capability of a type, for the aggregate check. `found` is set when the
// type has an eligible nominal type in it. `uniform` is set when every value
// of the type has `cap` and `eph`.
typedef struct isect_cap_t
{
  bool found;
  bool uniform;
  token_id cap;
  token_id eph;
} isect_cap_t;

// Whether two capabilities are the same: written the same, or each a subcap
// of the other, as ref and ref^ are.
static bool isect_same_cap(token_id cap, token_id eph, token_id other_cap,
  token_id other_eph)
{
  // A generic capability isn't a subcap of itself.
  return ((cap == other_cap) && (eph == other_eph)) ||
    (is_cap_sub_cap(cap, eph, other_cap, other_eph) &&
      is_cap_sub_cap(other_cap, other_eph, cap, eph));
}

// The capability of the member whose capability is the same as, or a subcap
// of, every other capability in `caps` and `ephs`. Returns false if there is
// none, or if two members qualify with different capabilities.
static bool isect_lowest_cap(token_id* caps, token_id* ephs, size_t count,
  token_id* cap, token_id* eph)
{
  bool any = false;

  for(size_t i = 0; i < count; i++)
  {
    bool lowest = true;

    for(size_t j = 0; lowest && (j < count); j++)
    {
      if(j != i)
        lowest = isect_same_cap(caps[i], ephs[i], caps[j], ephs[j]) ||
          is_cap_sub_cap(caps[i], ephs[i], caps[j], ephs[j]);
    }

    if(!lowest)
      continue;

    if(any && !isect_same_cap(caps[i], ephs[i], *cap, *eph))
      return false;

    any = true;
    *cap = caps[i];
    *eph = ephs[i];
  }

  return any;
}

static isect_cap_t isect_member_cap(ast_t* type, check_cap_t check_cap,
  bool super_bare, const isect_path_t* path, isect_memo_t* memo,
  pass_opt_t* opt)
{
  isect_cap_t result = {false, false, TK_NONE, TK_NONE};

  switch(ast_id(type))
  {
    case TK_NOMINAL:
      if(is_isect_member_eligible(type, super_bare, opt))
      {
        result.found = true;
        result.uniform = true;
        result.cap = type_cap(type);
        result.eph = type_eph(type);
      }
      return result;

    case TK_ISECTTYPE:
    {
      // A value has every member's type, so its capability is the lowest of
      // the members' that are uniform. A member that isn't uniform leaves the
      // others to decide.
      size_t count = ast_childcount(type);
      token_id* caps = (token_id*)ponyint_pool_alloc_size(
        count * sizeof(token_id));
      token_id* ephs = (token_id*)ponyint_pool_alloc_size(
        count * sizeof(token_id));
      size_t cap_count = 0;

      for(ast_t* child = ast_child(type);
        child != NULL;
        child = ast_sibling(child))
      {
        if(isect_repeats_sibling(child))
          continue;

        isect_cap_t c = isect_member_cap(child, check_cap, super_bare, path,
          memo, opt);
        result.found |= c.found;

        if(c.found && c.uniform)
        {
          caps[cap_count] = c.cap;
          ephs[cap_count] = c.eph;
          cap_count++;
        }
      }

      result.uniform = isect_lowest_cap(caps, ephs, cap_count, &result.cap,
        &result.eph);
      ponyint_pool_free_size(count * sizeof(token_id), caps);
      ponyint_pool_free_size(count * sizeof(token_id), ephs);
      return result;
    }

    case TK_UNIONTYPE:
    {
      // A value can have any member's type, so every member must have the
      // same capability.
      result.uniform = true;
      bool first = true;

      for(ast_t* child = ast_child(type);
        child != NULL;
        child = ast_sibling(child))
      {
        if(isect_repeats_sibling(child))
          continue;

        isect_cap_t c = isect_member_cap(child, check_cap, super_bare, path,
          memo, opt);
        result.found |= c.found;

        if(!c.found || !c.uniform)
        {
          result.uniform = false;
        } else if(first) {
          result.cap = c.cap;
          result.eph = c.eph;
        } else if(!isect_same_cap(c.cap, c.eph, result.cap, result.eph)) {
          result.uniform = false;
        }

        first = false;
      }

      return result;
    }

    case TK_TYPEALIASREF:
    case TK_TYPEPARAMREF:
    case TK_ARROW:
    {
      isect_memo_entry_t* entry = isect_memo_find(memo, type);

      if(entry == NULL)
      {
        bool owned;
        ast_t* def;
        bool cut;
        ast_t* through = isect_look_through(type, check_cap, path, &owned,
          &def, &cut, opt);
        isect_path_t next = {def, path};

        if(through != NULL)
          result = isect_member_cap(through, check_cap, super_bare, &next,
            memo, opt);

        if(owned)
          ast_free_unattached(through);

        // A visit cut short by the path is no record of the type.
        if(!cut)
        {
          entry = isect_memo_add(memo, type);
          entry->found = result.found;
          entry->uniform = result.uniform;
          entry->cap = result.cap;
          entry->eph = result.eph;
        }

        return result;
      }

      result.found = entry->found;
      result.uniform = entry->uniform;
      result.cap = entry->cap;
      result.eph = entry->eph;
      return result;
    }

    default:
      return result;
  }
}

// Whether a capability passes a check of kind `check_cap` against the
// interface's capability.
static bool isect_cap_passes(token_id cap, token_id eph, token_id super_cap,
  token_id super_eph, check_cap_t check_cap)
{
  switch(check_cap)
  {
    case CHECK_CAP_SUB:
      return is_cap_sub_cap(cap, eph, super_cap, super_eph);

    case CHECK_CAP_EQ:
      return is_cap_sub_cap_constraint(cap, eph, super_cap, super_eph);

    case CHECK_CAP_BOUND:
      return is_cap_sub_cap_bound(cap, eph, super_cap, super_eph);

    case CHECK_CAP_IGNORE:
      return true;
  }

  return false;
}

// The intersection's capability is that of the member whose capability is
// the same as, or a subcap of, every other member's in `caps` and `ephs`. If
// there is none, the members' capabilities differ, which an intersection type
// doesn't allow. The result doesn't depend on the order of the members.
static bool isect_caps_pass(token_id* caps, token_id* ephs, size_t count,
  token_id super_cap, token_id super_eph, check_cap_t check_cap)
{
  token_id cap;
  token_id eph;
  return isect_lowest_cap(caps, ephs, count, &cap, &eph) &&
    isect_cap_passes(cap, eph, super_cap, super_eph, check_cap);
}

// Whether `member` provides every specialization in `super_default`'s method
// group of an interface.
static bool isect_member_provides_specs(ast_t* member, ast_t* super_default,
  ast_t* super_typeparams, ast_t* super_typeargs, pass_opt_t* opt)
{
  ast_t* super_member_id = ast_childidx(super_default, 1);
  ast_t* child_def = (ast_t*)ast_data(member);
  ast_t* sub_raw = ast_get(child_def, ast_name(super_member_id), NULL);

  if((sub_raw == NULL) || (ast_id(sub_raw) != TK_METHODGROUP))
    return false;

  bool ret = true;
  ast_t* sub_typeargs = ast_childidx(member, 2);
  ast_t* sub_typeparams = ast_childidx(child_def, 1);

  for(ast_t* super_spec = ast_sibling(super_default);
    ret && (super_spec != NULL);
    super_spec = ast_sibling(super_spec))
  {
    ast_t* r_super_spec = reify_method_def(super_spec,
      super_typeparams, super_typeargs, opt);
    pony_assert(r_super_spec != NULL);

    ast_t* sub_spec = ast_sibling(ast_child(sub_raw));
    bool spec_found = false;
    while(sub_spec != NULL)
    {
      ast_t* r_sub_spec = reify_method_def(sub_spec,
        sub_typeparams, sub_typeargs, opt);
      pony_assert(r_sub_spec != NULL);

      if(is_fun_sub_fun(r_sub_spec, r_super_spec, NULL, opt) &&
        spec_guards_equivalent(r_sub_spec, r_super_spec, opt))
        spec_found = true;

      ast_free_unattached(r_sub_spec);
      if(spec_found)
        break;
      sub_spec = ast_sibling(sub_spec);
    }

    // An earlier specialization that the call would select instead must be
    // compatible too.
    ret = spec_found && (earlier_incompatible_spec(sub_raw, sub_spec,
      sub_typeparams, sub_typeargs, super_spec, r_super_spec,
      super_typeparams, super_typeargs, opt) == NULL);

    ast_free_unattached(r_super_spec);
  }

  return ret;
}

// An interface method that the aggregate check looks for.
typedef struct isect_method_t
{
  ast_t* super_default;
  ast_t* r_super_member;
  ast_t* super_typeparams;
  ast_t* super_typeargs;
  bool has_specs;
  bool super_bare;
  check_cap_t check_cap;

  // Set when the check can't look through a type, such as an arrow in a
  // constraint check, so a failure doesn't show that no member on its own
  // provides the method.
  bool undecided;
} isect_method_t;

// Whether `type` provides `method`: a nominal type with a compatible method
// and every specialization, an intersection with a member that provides it,
// or a union whose members all provide it. An alias, a type parameter or an
// arrow provides it if the type it stands for does.
static bool isect_type_provides(ast_t* type, isect_method_t* method,
  const isect_path_t* path, isect_memo_t* memo, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
    {
      if(!is_isect_member_eligible(type, method->super_bare, opt))
        return false;

      ast_t* def = (ast_t*)ast_data(type);
      ast_t* name = ast_childidx(method->super_default, 1);
      ast_t* sub_default = find_method_on_def(def, ast_name(name));

      if(sub_default == NULL)
        return false;

      ast_t* r_sub_member = reify_method_def(sub_default,
        ast_childidx(def, 1), ast_childidx(type, 2), opt);
      pony_assert(r_sub_member != NULL);

      bool ok = is_fun_sub_fun(r_sub_member, method->r_super_member, NULL,
        opt);
      ast_free_unattached(r_sub_member);

      return ok && (!method->has_specs || isect_member_provides_specs(type,
        method->super_default, method->super_typeparams,
        method->super_typeargs, opt));
    }

    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(type);
        child != NULL;
        child = ast_sibling(child))
      {
        if(!isect_repeats_sibling(child) &&
          isect_type_provides(child, method, path, memo, opt))
          return true;
      }
      return false;

    case TK_UNIONTYPE:
      for(ast_t* child = ast_child(type);
        child != NULL;
        child = ast_sibling(child))
      {
        if(!isect_repeats_sibling(child) &&
          !isect_type_provides(child, method, path, memo, opt))
          return false;
      }
      return true;

    case TK_TYPEALIASREF:
    case TK_TYPEPARAMREF:
    case TK_ARROW:
    {
      isect_memo_entry_t* entry = isect_memo_find(memo, type);

      if(entry != NULL)
        return entry->provides;

      bool owned;
      ast_t* def;
      bool cut;
      ast_t* through = isect_look_through(type, method->check_cap, path,
        &owned, &def, &cut, opt);
      isect_path_t next = {def, path};
      if(through == NULL)
        method->undecided = true;

      bool ok = (through != NULL) &&
        isect_type_provides(through, method, &next, memo, opt);

      if(owned)
        ast_free_unattached(through);

      // A visit cut short by the path is no record of the type.
      if(!cut)
        isect_memo_add(memo, type)->provides = ok;

      return ok;
    }

    default:
      return false;
  }
}

// Whether the intersection `sub` is a subtype of the interface `super`
// because its members provide the interface's methods between them, looking
// through aliases, type parameters, arrows and unions.
static bool is_isect_sub_interface_members(ast_t* sub, ast_t* super,
  check_cap_t check_cap, bool* missing_method, errorframe_t* errorf,
  pass_opt_t* opt)
{
  *missing_method = false;

  ast_t* super_def = (ast_t*)ast_data(super);
  pony_assert(ast_id(super_def) == TK_INTERFACE);

  pass_id super_pass = (pass_id)ast_checkflag(super_def, AST_FLAG_PASS_MASK);
  pony_assert(super_pass >= PASS_TRAITS);
  (void)super_pass;

  bool super_bare = is_bare(super, opt);

  isect_memo_t memo;
  isect_memo_init(&memo);
  ast_t* members = ast_from(sub, TK_ISECTTYPE);
  bool flatten_undecided = false;
  isect_flatten_members(sub, members, check_cap, NULL, &memo,
    &flatten_undecided, opt);
  isect_memo_clear(&memo);
  size_t count = ast_childcount(members);

  // `caps` and `ephs` hold the capability of each member whose eligible
  // nominal types all have the same one. The fallback below reuses them for
  // the written nominal members.
  size_t written = ast_childcount(sub);
  size_t caps_size = ((count > written) ? count : written) * sizeof(token_id);
  token_id* caps = (token_id*)ponyint_pool_alloc_size(caps_size);
  token_id* ephs = (token_id*)ponyint_pool_alloc_size(caps_size);
  size_t cap_count = 0;
  bool any_eligible = false;

  for(ast_t* member = ast_child(members);
    member != NULL;
    member = ast_sibling(member))
  {
    isect_cap_t c = isect_member_cap(member, check_cap, super_bare, NULL,
      &memo, opt);
    any_eligible |= c.found;

    if(c.found && c.uniform)
    {
      caps[cap_count] = c.cap;
      ephs[cap_count] = c.eph;
      cap_count++;
    }
  }

  isect_memo_clear(&memo);

  // With no eligible type in any member, an interface with no methods would
  // match, and there would be no capability to compare.
  bool ret = any_eligible;
  ast_t* providers = members;
  ast_t* nominals = NULL;
  ast_t* others = NULL;

  if(ret && (check_cap != CHECK_CAP_IGNORE))
  {
    token_id super_tcap = type_cap(super);
    token_id super_teph = type_eph(super);
    ret = isect_caps_pass(caps, ephs, cap_count, super_tcap, super_teph,
      check_cap);

    // A member that looks through to a type with another capability stops
    // the members' capabilities from agreeing. The written nominal members
    // alone are a supertype, so they can still provide the methods and the
    // capability.
    if(!ret)
    {
      nominals = ast_from(sub, TK_ISECTTYPE);
      size_t nominal_count = 0;

      for(ast_t* child = ast_child(sub);
        child != NULL;
        child = ast_sibling(child))
      {
        if(is_isect_member_eligible(child, super_bare, opt))
        {
          ast_append(nominals, ast_dup(child));
          caps[nominal_count] = type_cap(child);
          ephs[nominal_count] = type_eph(child);
          nominal_count++;
        }
      }

      ret = isect_caps_pass(caps, ephs, nominal_count, super_tcap,
        super_teph, check_cap);
      providers = nominals;

      // The members the nominal members leave out.
      others = ast_from(sub, TK_ISECTTYPE);

      for(ast_t* member = ast_child(members);
        member != NULL;
        member = ast_sibling(member))
      {
        if(!isect_has_member(nominals, member))
          ast_append(others, ast_dup(member));
      }
    }
  }

  ponyint_pool_free_size(caps_size, caps);
  ponyint_pool_free_size(caps_size, ephs);

  if(!ret)
  {
    if(errorf != NULL)
    {
      ast_error_frame(errorf, sub,
        "%s is not a subtype of %s: the intersection's effective capability "
        "is not a subcap of the interface's capability",
        ast_print_type(sub, opt->strtab),
        ast_print_type(super, opt->strtab));
    }

    ast_free_unattached(others);
    ast_free_unattached(nominals);
    ast_free_unattached(members);
    return false;
  }

  ast_t* super_members = ast_childidx(super_def, 4);

  isect_method_t method;
  method.super_typeparams = ast_childidx(super_def, 1);
  method.super_typeargs = ast_childidx(super, 2);
  method.super_bare = super_bare;
  method.check_cap = check_cap;

  for(ast_t* super_member = ast_child(super_members);
    ret && (super_member != NULL);
    super_member = ast_sibling(super_member))
  {
    ast_t* super_default = super_member;
    method.has_specs = false;

    if(ast_id(super_default) == TK_METHODGROUP)
    {
      super_default = ast_child(super_default);
      method.has_specs = ast_sibling(super_default) != NULL;
    }

    method.super_default = super_default;
    method.r_super_member = reify_method_def(super_default,
      method.super_typeparams, method.super_typeargs, opt);
    pony_assert(method.r_super_member != NULL);

    method.undecided = false;
    ret = isect_type_provides(providers, &method, NULL, &memo, opt);
    isect_memo_clear(&memo);

    if(!ret)
    {
      // When the providers are the nominal members alone, the other members
      // can still provide the method.
      bool missing = (providers == members) ||
        (ast_child(others) == NULL);

      if(!missing)
      {
        missing = !isect_type_provides(others, &method, NULL, &memo, opt);
        isect_memo_clear(&memo);
      }

      if(missing && !flatten_undecided && !method.undecided)
        *missing_method = true;
    }

    ast_free_unattached(method.r_super_member);

    if(!ret && (errorf != NULL))
    {
      ast_error_frame(errorf, sub,
        "no element of %s provides method '%s' required by %s",
        ast_print_type(sub, opt->strtab),
        ast_name(ast_childidx(super_default, 1)),
        ast_print_type(super, opt->strtab));
    }
  }

  ast_free_unattached(others);
  ast_free_unattached(nominals);
  ast_free_unattached(members);
  return ret;
}

static bool is_isect_sub_isect(ast_t* sub, ast_t* super, check_cap_t check_cap,
  errorframe_t* errorf, pass_opt_t* opt)
{
  // (T1 & T2) <: T3
  // (T1 & T2) <: T4
  // ---
  // (T1 & T2) <: (T3 & T4)
  // Each check goes through is_x_sub_x, so a check against an interface is
  // assumed while it runs, and a recursive check of it closes.
  ast_t* super_child = ast_child(super);

  while(super_child != NULL)
  {
    if(!is_x_sub_x(sub, super_child, check_cap, errorf, opt))
      return false;

    super_child = ast_sibling(super_child);
  }

  return true;
}

static void isect_no_element_error(ast_t* sub, ast_t* super,
  errorframe_t* errorf, pass_opt_t* opt)
{
  if(errorf != NULL)
  {
    ast_error_frame(errorf, sub, "no element of %s is a subtype of %s",
      ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
  }
}

static bool is_isect_sub_x(ast_t* sub, ast_t* super, check_cap_t check_cap,
  errorframe_t* errorf, pass_opt_t* opt)
{
  switch(ast_id(super))
  {
    case TK_ISECTTYPE:
      // (T1 & T2) <: (T3 & T4)
      return is_isect_sub_isect(sub, super, check_cap, errorf, opt);

    case TK_NOMINAL:
    {
      ast_t* super_def = (ast_t*)ast_data(super);

      if(super_def == NULL)
        return false;

      // (T1 & T2) <: I k
      // Try the aggregate structural check first; fall through on failure
      // to the per-member check, unless the members together lack one of
      // I's methods, when none of them alone has them all.
      if(ast_id(super_def) == TK_INTERFACE)
      {
        bool missing_method;

        if(is_isect_sub_interface(sub, super, check_cap, &missing_method,
          NULL, opt))
          return true;

        if(missing_method)
        {
          isect_no_element_error(sub, super, errorf, opt);
          return false;
        }
      }
      break;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(super);
      if(unfolded == NULL)
        return false;
      bool ok = is_x_sub_x(sub, unfolded, check_cap, errorf, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_UNIONTYPE:
      // (T1 & T2) <: T3
      // ---
      // (T1 & T2) <: (T3 | T4)
      // No element of the intersection needs to be a subtype of the union.
      // The per-element rule below still applies: an element that is itself
      // a union can be a subtype of the whole union without being a subtype
      // of any one of its members.
      if(is_x_sub_union(sub, super, check_cap, NULL, opt))
        return true;
      break;

    default: {}
  }

  // T1 <: T3 or T2 <: T3
  // ---
  // (T1 & T2) <: T3
  for(ast_t* child = ast_child(sub);
    child != NULL;
    child = ast_sibling(child))
  {
    if(is_x_sub_x(child, super, check_cap, NULL, opt))
      return true;
  }

  isect_no_element_error(sub, super, errorf, opt);
  return false;
}

static bool is_tuple_sub_tuple(ast_t* sub, ast_t* super, check_cap_t check_cap,
  errorframe_t* errorf, pass_opt_t* opt)
{
  // T1 <: T3
  // T2 <: T4
  // ---
  // (T1, T2) <: (T3, T4)
  if(ast_childcount(sub) != ast_childcount(super))
  {
    if(errorf != NULL)
    {
      ast_error_frame(errorf, sub,
        "%s is not a subtype of %s: they have a different number of elements",
        ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
    }

    return false;
  }

  ast_t* sub_child = ast_child(sub);
  ast_t* super_child = ast_child(super);
  bool ret = true;

  while(sub_child != NULL)
  {
    if(!is_x_sub_x(sub_child, super_child, check_cap, errorf, opt))
      ret = false;

    sub_child = ast_sibling(sub_child);
    super_child = ast_sibling(super_child);
  }

  if(!ret && errorf != NULL)
  {
    ast_error_frame(errorf, sub, "%s is not a pairwise subtype of %s",
      ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
  }

  return ret;
}

static bool is_single_sub_tuple(ast_t* sub, ast_t* super, check_cap_t check_cap,
  errorframe_t* errorf, pass_opt_t* opt)
{
  (void)check_cap;
  (void)opt;

  if(errorf != NULL)
  {
    ast_error_frame(errorf, sub,
      "%s is not a subtype of %s: the supertype is a tuple",
      ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
  }

  return false;
}

static bool is_tuple_sub_nominal(ast_t* sub, ast_t* super,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt)
{
  if(contains_dontcare(sub))
    return false;

  if(is_top_type(super, true, opt))
  {
    // A tuple has no capability of its own. It is a subtype of an empty
    // interface, or satisfies an empty-interface constraint, only when every
    // element does, with the interface's capability and ephemerality.
    for(ast_t* child = ast_child(sub); child != NULL;
      child = ast_sibling(child))
    {
      if(!is_x_sub_x(child, super, check_cap, NULL, opt))
      {
        if(errorf != NULL)
        {
          ast_error_frame(errorf, sub,
            "%s is not a subtype of %s: the element %s is not a subtype of %s",
            ast_print_type(sub, opt->strtab),
            ast_print_type(super, opt->strtab),
            ast_print_type(child, opt->strtab),
            ast_print_type(super, opt->strtab));
          is_x_sub_x(child, super, check_cap, errorf, opt);
        }

        return false;
      }
    }

    return true;
  }

  if(errorf != NULL)
  {
    ast_t* super_def = (ast_t*)ast_data(super);

    ast_error_frame(errorf, sub,
      "%s is not a subtype of %s: the subtype is a tuple",
      ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
    ast_error_frame(errorf, super_def, "this might be possible if the supertype"
      " were an empty interface, such as the Any type.");
  }

  return false;
}

static bool is_tuple_sub_x(ast_t* sub, ast_t* super, check_cap_t check_cap,
  errorframe_t* errorf, pass_opt_t* opt)
{
  switch(ast_id(super))
  {
    case TK_UNIONTYPE:
      return is_x_sub_union(sub, super, check_cap, errorf, opt);

    case TK_ISECTTYPE:
      return is_x_sub_isect(sub, super, check_cap, errorf, opt);

    case TK_TUPLETYPE:
      return is_tuple_sub_tuple(sub, super, check_cap, errorf, opt);

    case TK_NOMINAL:
      return is_tuple_sub_nominal(sub, super, check_cap, errorf, opt);

    case TK_TYPEPARAMREF:
      return is_x_sub_typeparam(sub, super, check_cap, errorf, opt);

    case TK_ARROW:
      return is_x_sub_arrow(sub, super, check_cap, errorf, opt);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(super);
      if(unfolded == NULL)
        return false;
      bool ok = is_x_sub_x(sub, unfolded, check_cap, errorf, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_FUNTYPE:
    case TK_INFERTYPE:
    case TK_ERRORTYPE:
      return false;

    default: {}
  }

  pony_assert(0);
  return false;
}

static bool is_nominal_sub_entity(ast_t* sub, ast_t* super,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt)
{
  // N = C
  // k <: k'
  // ---
  // N k <: C k'
  ast_t* sub_def = (ast_t*)ast_data(sub);
  ast_t* super_def = (ast_t*)ast_data(super);
  bool ret = true;

  if(is_bare(sub, opt) && is_pointer(super))
  {
    ast_t* super_typeargs = ast_childidx(super, 2);
    ast_t* super_typearg = ast_child(super_typeargs);

    // A bare type is a subtype of Pointer[None].
    if(is_none(super_typearg))
      return true;
  }

  if(sub_def != super_def)
  {
    if(errorf != NULL)
    {
      ast_error_frame(errorf, sub, "%s is not a subtype of %s",
        ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
    }

    return false;
  }

  if(!is_eq_typeargs(sub, super, errorf, opt))
    ret = false;

  if(!is_sub_cap_and_eph(sub, super, check_cap, errorf, opt))
    ret = false;

  return ret;
}

// The position of the type parameter `ref` refers to in `spec`'s type
// parameter list, or -1 if `ref` is not a reference to one of them or to a
// guard's narrowing of one.
static int spec_typeparam_index(ast_t* ref, ast_t* spec)
{
  if(ast_id(ref) != TK_TYPEPARAMREF)
    return -1;

  return typeparam_root_index(ast_childidx(spec, 2),
    typeparam_root((ast_t*)ast_data(ref)));
}

// Whether the types two guards test are equivalent. `spec` is the
// specialization whose type parameters both guards are written in terms of.
// A reference to one of its type parameters, or to a guard's narrowing of
// one, is equivalent only to a reference to the same one. Any other type
// parameter, such as one of the enclosing type's or one of the method whose
// body contains the subtype check, is compared with is_eqtype.
static bool guard_subjects_equivalent(ast_t* a, ast_t* b, ast_t* spec,
  pass_opt_t* opt)
{
  int a_index = spec_typeparam_index(a, spec);
  int b_index = spec_typeparam_index(b, spec);

  if((a_index >= 0) || (b_index >= 0))
    return (a_index == b_index) && is_eqtype(a, b, NULL, opt);

  if((ast_id(a) == TK_TUPLETYPE) && (ast_id(b) == TK_TUPLETYPE))
  {
    if(ast_childcount(a) != ast_childcount(b))
      return false;

    ast_t* a_child = ast_child(a);
    ast_t* b_child = ast_child(b);
    while(a_child != NULL)
    {
      if(!guard_subjects_equivalent(a_child, b_child, spec, opt))
        return false;
      a_child = ast_sibling(a_child);
      b_child = ast_sibling(b_child);
    }
    return true;
  }

  return is_eqtype(a, b, NULL, opt);
}

static bool guards_equivalent(ast_t* a, ast_t* b, ast_t* spec, pass_opt_t* opt)
{
  if(ast_id(a) != ast_id(b))
    return false;

  switch(ast_id(a))
  {
    case TK_IFTYPEGUARD:
    {
      ast_t* a_sub = ast_child(a);
      ast_t* a_super = ast_sibling(a_sub);
      ast_t* b_sub = ast_child(b);
      ast_t* b_super = ast_sibling(b_sub);
      return guard_subjects_equivalent(a_sub, b_sub, spec, opt) &&
        is_eqtype(a_super, b_super, NULL, opt);
    }

    case TK_IFTYPEGUARD_AND:
    case TK_IFTYPEGUARD_OR:
    {
      // The clauses of an `and` or an `or` can be written in any order. Taking
      // the first unused matching clause is correct only because clause
      // comparison is an equivalence relation.
      size_t count = ast_childcount(a);
      if(count != ast_childcount(b))
        return false;

      bool* used = (bool*)ponyint_pool_alloc_size(count * sizeof(bool));
      memset(used, 0, count * sizeof(bool));
      bool ok = true;

      for(ast_t* a_child = ast_child(a); ok && (a_child != NULL);
        a_child = ast_sibling(a_child))
      {
        bool found = false;
        size_t i = 0;
        for(ast_t* b_child = ast_child(b); b_child != NULL;
          b_child = ast_sibling(b_child), i++)
        {
          if(!used[i] && guards_equivalent(a_child, b_child, spec, opt))
          {
            used[i] = true;
            found = true;
            break;
          }
        }

        ok = found;
      }

      ponyint_pool_free_size(count * sizeof(bool), used);
      return ok;
    }

    default:
      return false;
  }
}

// A pair of types being compared through a type alias, so a recursive alias
// doesn't unfold forever.
typedef struct guard_alias_pair_t
{
  ast_t* a;
  ast_t* b;
  struct guard_alias_pair_t* outer;
} guard_alias_pair_t;

static bool same_guard_type_in(guard_alias_pair_t* pairs, ast_t* a, ast_t* b);

// Whether `a` and `b` have the same number of members and each member of `a` is
// the same type as a different member of `b`.
static bool same_guard_members(guard_alias_pair_t* pairs, ast_t* a, ast_t* b)
{
  size_t count = ast_childcount(a);
  if(count != ast_childcount(b))
    return false;

  bool* used = (bool*)ponyint_pool_alloc_size(count * sizeof(bool));
  memset(used, 0, count * sizeof(bool));
  bool ok = true;

  for(ast_t* a_child = ast_child(a); ok && (a_child != NULL);
    a_child = ast_sibling(a_child))
  {
    ok = false;
    size_t i = 0;

    for(ast_t* b_child = ast_child(b); b_child != NULL;
      b_child = ast_sibling(b_child), i++)
    {
      if(!used[i] && same_guard_type_in(pairs, a_child, b_child))
      {
        used[i] = true;
        ok = true;
        break;
      }
    }
  }

  ponyint_pool_free_size(count * sizeof(bool), used);
  return ok;
}

// Compare two types, at least one of them a type alias, by what each alias
// names. Unfolding an alias whose type arguments name a type parameter can
// lose the type parameter's capability, and the same pair of definitions met
// again can carry different type arguments, so both count as different.
static bool same_guard_alias(guard_alias_pair_t* pairs, ast_t* a, ast_t* b)
{
  bool a_alias = ast_id(a) == TK_TYPEALIASREF;
  bool b_alias = ast_id(b) == TK_TYPEALIASREF;

  if((a_alias && type_mentions_typeparam(a)) ||
    (b_alias && type_mentions_typeparam(b)))
    return false;

  ast_t* def_a = a_alias ? (ast_t*)ast_data(a) : a;
  ast_t* def_b = b_alias ? (ast_t*)ast_data(b) : b;

  for(guard_alias_pair_t* p = pairs; p != NULL; p = p->outer)
  {
    if((p->a == def_a) && (p->b == def_b))
      return false;
  }

  guard_alias_pair_t pair = {def_a, def_b, pairs};
  ast_t* a_type = a_alias ? typealias_unfold(a) : a;
  ast_t* b_type = b_alias ? typealias_unfold(b) : b;
  bool same = (a_type != NULL) && (b_type != NULL) &&
    same_guard_type_in(&pair, a_type, b_type);

  if((a_type != a) && (a_type != NULL))
    ast_free_unattached(a_type);

  if((b_type != b) && (b_type != NULL))
    ast_free_unattached(b_type);

  return same;
}

// Whether two guard types are written as the same type. A type alias whose
// type arguments name no type parameter matches what it names, each type
// parameter matches only itself, and union and intersection members can be in
// any order.
static bool same_guard_type_in(guard_alias_pair_t* pairs, ast_t* a, ast_t* b)
{
  bool a_alias = ast_id(a) == TK_TYPEALIASREF;
  bool b_alias = ast_id(b) == TK_TYPEALIASREF;

  if((a_alias || b_alias) &&
    !(a_alias && b_alias && (ast_data(a) == ast_data(b))))
    return same_guard_alias(pairs, a, b);

  if(ast_id(a) != ast_id(b))
    return false;

  switch(ast_id(a))
  {
    case TK_TYPEPARAMREF:
      return (typeparam_root((ast_t*)ast_data(a)) ==
          typeparam_root((ast_t*)ast_data(b))) &&
        (ast_id(ast_childidx(a, 1)) == ast_id(ast_childidx(b, 1))) &&
        (ast_id(ast_childidx(a, 2)) == ast_id(ast_childidx(b, 2))) &&
        cap_series_equal(a, b);

    case TK_NOMINAL:
      if((ast_data(a) != ast_data(b)) ||
        (ast_id(ast_childidx(a, 3)) != ast_id(ast_childidx(b, 3))) ||
        (ast_id(ast_childidx(a, 4)) != ast_id(ast_childidx(b, 4))) ||
        !cap_series_equal(a, b))
        return false;

      return same_guard_type_in(pairs, ast_childidx(a, 2),
        ast_childidx(b, 2));

    case TK_TYPEALIASREF:
      if((ast_id(ast_childidx(a, 2)) != ast_id(ast_childidx(b, 2))) ||
        (ast_id(ast_childidx(a, 3)) != ast_id(ast_childidx(b, 3))) ||
        !cap_series_equal(a, b))
        return false;

      return same_guard_type_in(pairs, ast_childidx(a, 1),
        ast_childidx(b, 1));

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      return same_guard_members(pairs, a, b);

    case TK_ARROW:
      if(ast_checkflag(a, AST_FLAG_ARROW_EPH_VAL) !=
        ast_checkflag(b, AST_FLAG_ARROW_EPH_VAL))
        return false;
      // fall-through
    case TK_TUPLETYPE:
    case TK_TYPEARGS:
    {
      ast_t* a_child = ast_child(a);
      ast_t* b_child = ast_child(b);

      while((a_child != NULL) && (b_child != NULL))
      {
        if(!same_guard_type_in(pairs, a_child, b_child))
          return false;

        a_child = ast_sibling(a_child);
        b_child = ast_sibling(b_child);
      }

      return (a_child == NULL) && (b_child == NULL);
    }

    // Absent type arguments, `this`, and capabilities, such as the left side of
    // an arrow.
    case TK_NONE:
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
      return true;

    default:
      return false;
  }
}

static bool same_guard_type(ast_t* a, ast_t* b)
{
  return same_guard_type_in(NULL, a, b);
}

// Whether a single guard's test of `sub` against `super` implies the single
// test `b`. A tuple test is a test of each element, so it implies `b` when one
// element's test does.
static bool test_implies(ast_t* sub, ast_t* super, ast_t* b)
{
  if((ast_id(sub) == TK_TUPLETYPE) && (ast_id(super) == TK_TUPLETYPE) &&
    (ast_childcount(sub) == ast_childcount(super)))
  {
    ast_t* super_child = ast_child(super);
    for(ast_t* sub_child = ast_child(sub); sub_child != NULL;
      sub_child = ast_sibling(sub_child))
    {
      if(test_implies(sub_child, super_child, b))
        return true;

      super_child = ast_sibling(super_child);
    }
  }

  // Only identical tests count. A subtype or equality check between guard
  // types can give a different result from the guard test at dispatch:
  // through capabilities, a type parameter's bounds, an interface's own
  // specializations, or an assumption that an enclosing subtype check makes.
  AST_GET_CHILDREN(b, b_sub, b_super);
  return same_guard_type(sub, b_sub) && same_guard_type(super, b_super);
}

// Whether guard `a` holds only where guard `b` holds. Both are written in terms
// of the same type parameters. A guard is one test, or an `and` or an `or` of
// single tests; the caller splits an `or` in `a`. False when it can't be shown
// from the guards' structure.
static bool guard_implies(ast_t* a, ast_t* b)
{
  pony_assert(ast_id(a) != TK_IFTYPEGUARD_OR);

  switch(ast_id(b))
  {
    case TK_IFTYPEGUARD_AND:
      for(ast_t* child = ast_child(b); child != NULL;
        child = ast_sibling(child))
      {
        if(!guard_implies(a, child))
          return false;
      }
      return true;

    case TK_IFTYPEGUARD_OR:
      for(ast_t* child = ast_child(b); child != NULL;
        child = ast_sibling(child))
      {
        if(guard_implies(a, child))
          return true;
      }
      return false;

    default: {}
  }

  if(ast_id(a) == TK_IFTYPEGUARD_AND)
  {
    for(ast_t* child = ast_child(a); child != NULL; child = ast_sibling(child))
    {
      if(guard_implies(child, b))
        return true;
    }

    return false;
  }

  // A type parameter in either guard can refer to a copy that a super
  // specialization's guard narrowed. Comparing through that copy would assume
  // that guard holds, which is what this function must show.
  ast_t* a_copy = ast_dup(a);
  ast_t* b_copy = ast_dup(b);
  typeparam_strip_guard_narrowings(a_copy);
  typeparam_strip_guard_narrowings(b_copy);

  AST_GET_CHILDREN(a_copy, a_sub, a_super);
  bool ok = test_implies(a_sub, a_super, b_copy);

  ast_free_unattached(a_copy);
  ast_free_unattached(b_copy);
  return ok;
}

// Whether the guards' structure shows that, wherever `r_earlier`'s guard
// holds, the guard of some super specialization before `super_spec` holds
// too. Each branch of an `or` guard can imply the guard of a different super
// specialization.
static bool covered_by_earlier_super(ast_t* r_earlier, ast_t* super_spec,
  ast_t* super_typeparams, ast_t* super_typeargs, pass_opt_t* opt)
{
  ast_t* guard = ast_childidx(r_earlier, 5);
  bool is_or = ast_id(guard) == TK_IFTYPEGUARD_OR;
  int branches = is_or ? (int)ast_childcount(guard) : 1;

  for(int branch = 0; branch < branches; branch++)
  {
    bool covered = false;

    for(ast_t* super_earlier = ast_sibling(ast_child(ast_parent(super_spec)));
      !covered && (super_earlier != super_spec);
      super_earlier = ast_sibling(super_earlier))
    {
      ast_t* r_super_earlier = reify_method_def(super_earlier,
        super_typeparams, super_typeargs, opt);
      pony_assert(r_super_earlier != NULL);
      covered = spec_guard_implies(r_earlier, r_super_earlier,
        is_or ? branch : -1, opt);
      ast_free_unattached(r_super_earlier);
    }

    if(!covered)
      return false;
  }

  return true;
}

// A call runs the first specialization whose guard holds. So a sub
// specialization before `match` can run where the super selects `super_spec`,
// unless the super selects one of its own earlier specializations wherever the
// sub specialization's guard holds. Returns the first sub specialization that
// isn't shown to be covered and whose signature doesn't satisfy
// `r_super_spec`'s, or NULL.
static ast_t* earlier_incompatible_spec(ast_t* sub_raw, ast_t* match,
  ast_t* sub_typeparams, ast_t* sub_typeargs, ast_t* super_spec,
  ast_t* r_super_spec, ast_t* super_typeparams, ast_t* super_typeargs,
  pass_opt_t* opt)
{
  for(ast_t* earlier = ast_sibling(ast_child(sub_raw)); earlier != match;
    earlier = ast_sibling(earlier))
  {
    ast_t* r_earlier = reify_method_def(earlier, sub_typeparams, sub_typeargs,
      opt);
    pony_assert(r_earlier != NULL);

    bool safe = is_fun_sub_fun(r_earlier, r_super_spec, NULL, opt) ||
      covered_by_earlier_super(r_earlier, super_spec, super_typeparams,
        super_typeargs, opt);

    ast_free_unattached(r_earlier);

    if(!safe)
      return earlier;
  }

  return NULL;
}

static void report_earlier_spec(errorframe_t* errorf, ast_t* sub,
  ast_t* super, ast_t* method_id, ast_t* earlier, ast_t* sub_typeparams,
  ast_t* sub_typeargs, ast_t* super_spec, ast_t* r_super_spec,
  pass_opt_t* opt)
{
  if(errorf == NULL)
    return;

  ast_error_frame(errorf, sub,
    "%s is not a subtype of %s: an earlier specialization of '%s' has an "
    "incompatible signature and might run in place of the specialization "
    "that %s selects",
    ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab),
    ast_name(method_id), ast_print_type(super, opt->strtab));

  ast_error_frame(errorf, ast_childidx(earlier, 5),
    "this specialization comes before the one that matches the specialization "
    "below, and ponyc can't show that %s selects one of its own earlier "
    "specializations wherever this specialization's guard holds",
    ast_print_type(super, opt->strtab));
  ast_error_frame(errorf, super_spec, "%s selects this specialization",
    ast_print_type(super, opt->strtab));

  ast_t* r_earlier = reify_method_def(earlier, sub_typeparams, sub_typeargs,
    opt);
  pony_assert(r_earlier != NULL);
  errorframe_t frame = NULL;
  is_fun_sub_fun(r_earlier, r_super_spec, &frame, opt);
  errorframe_append(errorf, &frame);
  ast_free_unattached(r_earlier);
}

// Explain why none of the sub method's specializations matches `super_spec`.
// Reports a specialization with an equivalent guard but an incompatible
// signature, followed by why the signatures differ. Otherwise reports that no
// specialization has the guard, followed by any specialization with a
// different number of type parameters, whose guard can't be compared.
static void report_missing_specialization(ast_t* sub_raw, ast_t* super_spec,
  ast_t* r_super_spec, ast_t* sub_typeparams, ast_t* sub_typeargs,
  errorframe_t* errorf, pass_opt_t* opt)
{
  size_t super_count = ast_childcount(ast_childidx(super_spec, 2));

  for(ast_t* sub_spec = ast_sibling(ast_child(sub_raw)); sub_spec != NULL;
    sub_spec = ast_sibling(sub_spec))
  {
    if(ast_childcount(ast_childidx(sub_spec, 2)) != super_count)
      continue;

    ast_t* r_sub_spec = reify_method_def(sub_spec, sub_typeparams,
      sub_typeargs, opt);
    pony_assert(r_sub_spec != NULL);

    if(spec_guards_equivalent(r_sub_spec, r_super_spec, opt))
    {
      ast_error_frame(errorf, ast_childidx(sub_spec, 5),
        "this specialization has the required guard but an incompatible "
        "signature");
      is_fun_sub_fun(r_sub_spec, r_super_spec, errorf, opt);
      ast_free_unattached(r_sub_spec);
      return;
    }

    ast_free_unattached(r_sub_spec);
  }

  ast_error_frame(errorf, ast_childidx(super_spec, 5),
    "no specialization has this guard");

  for(ast_t* sub_spec = ast_sibling(ast_child(sub_raw)); sub_spec != NULL;
    sub_spec = ast_sibling(sub_spec))
  {
    if(ast_childcount(ast_childidx(sub_spec, 2)) != super_count)
      ast_error_frame(errorf, ast_childidx(sub_spec, 5),
        "this specialization has a different number of type parameters, so "
        "its guard was not compared");
  }
}

// How many comparisons of one type's methods with another's are in
// progress; see is_nominal_sub_structural_members.
static __pony_thread_local size_t method_comparisons = 0;

static bool is_nominal_sub_structural_members(ast_t* sub, ast_t* super,
  errorframe_t* errorf, pass_opt_t* opt)
{
  // implements(N, I)
  // k <: k'
  // ---
  // N k <: I k
  ast_t* sub_def = (ast_t*)ast_data(sub);
  ast_t* super_def = (ast_t*)ast_data(super);

  // We could be reporting false negatives if the traits pass hasn't processed
  // our defs yet.
  pass_id sub_pass = (pass_id)ast_checkflag(sub_def, AST_FLAG_PASS_MASK);
  pass_id super_pass = (pass_id)ast_checkflag(super_def, AST_FLAG_PASS_MASK);
  pony_assert((sub_pass >= PASS_TRAITS) && (super_pass >= PASS_TRAITS));
  (void)sub_pass; (void)super_pass;

  if(ast_has_annotation(sub_def, "nosupertype", opt->strtab))
  {
    if(errorf != NULL)
    {
      ast_error_frame(errorf, sub,
        "%s is not a subtype of %s: it is marked 'nosupertype'",
        ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
    }

    return false;
  }

  if(is_bare(sub, opt) != is_bare(super, opt))
  {
    if(errorf != NULL)
    {
      ast_error_frame(errorf, sub,
        "%s is not a subtype of %s: their bareness differ",
        ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
    }

    return false;
  }

  bool ret = true;

  ast_t* sub_typeargs = ast_childidx(sub, 2);
  ast_t* sub_typeparams = ast_childidx(sub_def, 1);

  ast_t* super_typeargs = ast_childidx(super, 2);
  ast_t* super_typeparams = ast_childidx(super_def, 1);

  ast_t* super_members = ast_childidx(super_def, 4);
  ast_t* super_member = ast_child(super_members);

  // After a method fails, only a check that reports errors and isn't inside
  // another type's comparison of methods goes on to the other methods, to
  // report them all. Going on inside a chain of checks would check every
  // method at every level of the chain.
  bool report_all = (errorf != NULL) && (method_comparisons == 0);
  method_comparisons++;

  while((super_member != NULL) && (ret || report_all))
  {
    ast_t* super_default = super_member;
    ast_t* super_group = NULL;
    if(ast_id(super_default) == TK_METHODGROUP)
    {
      super_group = super_default;
      super_default = ast_child(super_default);
    }

    ast_t* super_member_id = ast_childidx(super_default, 1);
    ast_t* sub_raw = ast_get(sub_def, ast_name(super_member_id), NULL);

    ast_t* sub_default = sub_raw;
    if(sub_default != NULL && ast_id(sub_default) == TK_METHODGROUP)
      sub_default = ast_child(sub_default);

    // If we don't provide a method, we aren't a subtype.
    if((sub_default == NULL) || (ast_id(sub_default) != TK_FUN &&
      ast_id(sub_default) != TK_BE && ast_id(sub_default) != TK_NEW))
    {
      if(errorf != NULL)
      {
        ast_error_frame(errorf, sub,
          "%s is not a subtype of %s: it has no method '%s'",
          ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab),
          ast_name(super_member_id));
      }

      ret = false;
      super_member = ast_sibling(super_member);
      continue;
    }

    // Reify the default on the subtype.
    ast_t* r_sub_member = reify_method_def(sub_default, sub_typeparams,
      sub_typeargs, opt);
    pony_assert(r_sub_member != NULL);

    // Reify the default on the supertype.
    ast_t* r_super_member = reify_method_def(super_default, super_typeparams,
      super_typeargs, opt);
    pony_assert(r_super_member != NULL);

    // Check the reified default methods.
    bool ok = is_fun_sub_fun(r_sub_member, r_super_member, errorf, opt);
    ast_free_unattached(r_sub_member);
    ast_free_unattached(r_super_member);

    if(!ok)
    {
      ret = false;

      if(errorf != NULL)
      {
        ast_error_frame(errorf, sub_default,
          "%s is not a subtype of %s: "
          "method '%s' has an incompatible signature",
          ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab),
          ast_name(super_member_id));
      }
    }

    // If the super has specializations, check them against the sub.
    if((super_group != NULL) && (ast_sibling(super_default) != NULL))
    {
      if((sub_raw == NULL) || (ast_id(sub_raw) != TK_METHODGROUP))
      {
        if(errorf != NULL)
        {
          ast_error_frame(errorf, sub,
            "%s is not a subtype of %s: method '%s' requires "
            "specializations",
            ast_print_type(sub, opt->strtab),
            ast_print_type(super, opt->strtab),
            ast_name(super_member_id));
        }
        ret = false;
      }
      else
      {
        ast_t* super_spec = ast_sibling(super_default);
        while(super_spec != NULL)
        {
          ast_t* r_super_spec = reify_method_def(super_spec,
            super_typeparams, super_typeargs, opt);
          pony_assert(r_super_spec != NULL);

          ast_t* sub_spec = ast_sibling(ast_child(sub_raw));
          bool found = false;
          while(sub_spec != NULL)
          {
            ast_t* r_sub_spec = reify_method_def(sub_spec,
              sub_typeparams, sub_typeargs, opt);
            pony_assert(r_sub_spec != NULL);

            found = is_fun_sub_fun(r_sub_spec, r_super_spec, NULL, opt) &&
              spec_guards_equivalent(r_sub_spec, r_super_spec, opt);

            ast_free_unattached(r_sub_spec);
            if(found)
              break;
            sub_spec = ast_sibling(sub_spec);
          }

          ast_t* earlier = found ? earlier_incompatible_spec(sub_raw,
            sub_spec, sub_typeparams, sub_typeargs, super_spec, r_super_spec,
            super_typeparams, super_typeargs, opt) : NULL;

          if(earlier != NULL)
          {
            report_earlier_spec(errorf, sub, super, super_member_id, earlier,
              sub_typeparams, sub_typeargs, super_spec, r_super_spec, opt);
            ret = false;
          }

          if(!found)
          {
            if(errorf != NULL)
            {
              ast_error_frame(errorf, sub,
                "%s is not a subtype of %s: method '%s' is missing a "
                "required specialization",
                ast_print_type(sub, opt->strtab),
                ast_print_type(super, opt->strtab),
                ast_name(super_member_id));
              report_missing_specialization(sub_raw, super_spec,
                r_super_spec, sub_typeparams, sub_typeargs, errorf, opt);
            }
            ret = false;
          }

          ast_free_unattached(r_super_spec);
          super_spec = ast_sibling(super_spec);
        }
      }
    }

    super_member = ast_sibling(super_member);
  }

  method_comparisons--;
  return ret;
}

static bool is_nominal_sub_interface(ast_t* sub, ast_t* super,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt)
{
  bool ret = true;

  // A struct has no descriptor, so can't be a subtype of an interface.
  ast_t* sub_def = (ast_t*)ast_data(sub);

  if(ast_id(sub_def) == TK_STRUCT)
  {
    struct_cant_be_x(sub, super, errorf, "an interface", opt);
    ret = false;
  }

  if(!is_sub_cap_and_eph(sub, super, check_cap, errorf, opt))
    ret = false;

  if(!is_nominal_sub_structural(sub, super, errorf, opt))
    ret = false;

  return ret;
}

static bool nominal_provides_trait(ast_t* type, ast_t* trait,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt)
{
  pony_assert(!is_bare(trait, opt));
  if(is_bare(type, opt))
  {
    if(errorf != NULL)
    {
      ast_error_frame(errorf, type,
        "%s is not a subtype of %s: their bareness differ",
        ast_print_type(type, opt->strtab), ast_print_type(trait, opt->strtab));
    }

    return false;
  }

  // Get our typeparams and typeargs.
  ast_t* def = (ast_t*)ast_data(type);
  AST_GET_CHILDREN(def, id, typeparams, defcap, traits);
  ast_t* typeargs = ast_childidx(type, 2);

  // Get cap and eph of the trait.
  token_id tcap = type_cap(trait);
  token_id teph = type_eph(trait);

  // Check traits, depth first.
  ast_t* child = ast_child(traits);

  while(child != NULL)
  {
    // Reify the child with our typeargs.
    ast_t* r_child = reify(child, typeparams, typeargs, opt, true);
    pony_assert(r_child != NULL);

    // Use the cap and ephemerality of the trait.
    ast_t* rr_child = set_start_cap_and_ephemeral(r_child, tcap, teph);
    bool is_sub = is_x_sub_x(rr_child, trait, check_cap, NULL, opt);
    ast_free_unattached(rr_child);

    if(r_child != child)
      ast_free_unattached(r_child);

    if(is_sub)
      return true;

    child = ast_sibling(child);
  }

  if(errorf != NULL)
  {
    ast_error_frame(errorf, type, "%s does not implement trait %s",
      ast_print_type(type, opt->strtab), ast_print_type(trait, opt->strtab));
  }

  return false;
}

static bool is_entity_sub_trait(ast_t* sub, ast_t* super,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt)
{
  // implements(C, R)
  // k <: k'
  // ---
  // C k <: R k'
  if(!nominal_provides_trait(sub, super, check_cap, errorf, opt))
    return false;

  if(!is_sub_cap_and_eph(sub, super, check_cap, errorf, opt))
    return false;

  return true;
}

static bool is_struct_sub_trait(ast_t* sub, ast_t* super, errorframe_t* errorf, pass_opt_t* opt)
{
  struct_cant_be_x(sub, super, errorf, "a trait", opt);
  return false;
}

static bool is_trait_sub_trait(ast_t* sub, ast_t* super, check_cap_t check_cap,
  errorframe_t* errorf, pass_opt_t* opt)
{
  // R = R' or implements(R, R')
  // k <: k'
  // ---
  // R k <: R' k'
  ast_t* sub_def = (ast_t*)ast_data(sub);
  ast_t* super_def = (ast_t*)ast_data(super);
  bool ret = true;

  if(sub_def == super_def)
  {
    if(!is_eq_typeargs(sub, super, errorf, opt))
      ret = false;
  }
  else if(!nominal_provides_trait(sub, super, check_cap, errorf, opt))
  {
    ret = false;
  }

  if(!is_sub_cap_and_eph(sub, super, check_cap, errorf, opt))
    ret = false;

  return ret;
}

static bool is_interface_sub_trait(ast_t* sub, ast_t* super,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt)
{
  (void)check_cap;

  if(errorf != NULL)
  {
    ast_error_frame(errorf, sub,
      "%s is not a subtype of %s: an interface can't be a subtype of a trait",
      ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
  }

  return false;
}

static bool is_nominal_sub_trait(ast_t* sub, ast_t* super,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt)
{
  // N k <: I k'
  ast_t* sub_def = (ast_t*)ast_data(sub);

  // A struct has no descriptor, so can't be a subtype of a trait.
  switch(ast_id(sub_def))
  {
    case TK_PRIMITIVE:
    case TK_CLASS:
    case TK_ACTOR:
      return is_entity_sub_trait(sub, super, check_cap, errorf, opt);

    case TK_STRUCT:
      return is_struct_sub_trait(sub, super, errorf, opt);

    case TK_TRAIT:
      return is_trait_sub_trait(sub, super, check_cap, errorf, opt);

    case TK_INTERFACE:
      return is_interface_sub_trait(sub, super, check_cap, errorf, opt);

    default: {}
  }

  pony_assert(0);
  return false;
}

static bool is_nominal_sub_nominal(ast_t* sub, ast_t* super,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt)
{
  // N k <: N' k'. Cycle protection lives at is_x_sub_x's entry — the
  // outer wrapper catches every pair, including this one, before the
  // dispatch reaches here.
  ast_t* super_def = (ast_t*)ast_data(super);

  switch(ast_id(super_def))
  {
    case TK_PRIMITIVE:
    case TK_STRUCT:
    case TK_CLASS:
    case TK_ACTOR:
      return is_nominal_sub_entity(sub, super, check_cap, errorf, opt);

    case TK_INTERFACE:
      return is_nominal_sub_interface(sub, super, check_cap, errorf, opt);

    case TK_TRAIT:
      return is_nominal_sub_trait(sub, super, check_cap, errorf, opt);

    default:
      pony_assert(0);
      return false;
  }
}

// Returns whether sub is in the constraint for each instance in r_super, a
// tuple of super's instances, one for each capability a type parameter or
// `this` in super can have. Comparing sub with a single bound that holds a
// capability set would count the set as met by any one of its members. r_sub
// holds sub's instances, split the same way, or is NULL to compare sub itself
// with each instance. When by_cap is true, the error names the failing
// instance by its capability; otherwise it prints the whole instance. The
// caller frees r_super and r_sub.
static bool is_x_sub_each_instance(ast_t* sub, ast_t* super, ast_t* r_sub,
  ast_t* r_super, bool by_cap, errorframe_t* errorf, pass_opt_t* opt)
{
  bool ok = true;
  ast_t* one_sub = (r_sub != NULL) ? ast_child(r_sub) : sub;

  for(ast_t* one = ast_child(r_super); ok && (one != NULL);
    one = ast_sibling(one))
  {
    ok = is_x_sub_x(one_sub, one, CHECK_CAP_EQ, NULL, opt);

    if(!ok && (errorf != NULL))
    {
      is_x_sub_x(one_sub, one, CHECK_CAP_EQ, errorf, opt);

      if(by_cap)
      {
        ast_error_frame(errorf, sub,
          "%s is not in constraint %s: when the type argument is %s",
          ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab),
          cap_print(type_start_cap(one)));
      } else {
        ast_error_frame(errorf, sub,
          "%s is not in constraint %s: the viewpoint can be %s",
          ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab),
          ast_print_type(one, opt->strtab));
      }
    }

    if(r_sub != NULL)
      one_sub = ast_sibling(one_sub);
  }

  return ok;
}

static bool is_x_sub_typeparam(ast_t* sub, ast_t* super,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt)
{
  // If we want to ignore the cap, we can use the constraint of the type param.
  if(check_cap == CHECK_CAP_IGNORE)
  {
    ast_t* constraint = typeparam_constraint(super);

    if(constraint == NULL)
    {
      if(errorf != NULL)
      {
        ast_error_frame(errorf, sub,
          "%s is not a subtype of %s: the type parameter has no constraint",
          ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
      }

      return false;
    }

    return is_x_sub_x(sub, constraint, CHECK_CAP_IGNORE, errorf, opt);
  }

  // N k <: lowerbound(A k')
  // ---
  // N k <: A k'
  //
  // Under a constraint check, when k' is a set:
  // forall k'' in k' . N k <: lowerbound(A k'')
  // ---
  // N k <: A k'
  ast_t* super_lower = typeparam_lower(super);

  if(super_lower == NULL)
  {
    if(errorf != NULL)
    {
      ast_error_frame(errorf, sub,
        "%s is not a subtype of %s: the type parameter has no lower bounds",
        ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
    }

    return false;
  }

  // super is a type parameter Z whose capability is a set. Z's one type
  // argument can have any capability in the set, so sub must be in the
  // constraint for each: an A ref isn't in constraint Z with Z: A #any,
  // because Z's type argument can be A iso. A conversion in Z's recorded
  // changes gives every instance the same capability, so the lower bound as a
  // whole is enough. A sub that fails the lower bound as a whole is rejected
  // with that failure, without naming a capability.
  //
  // This rejects some valid programs. Z's set can hold capabilities that no
  // type argument can have: with Z: A #read, iftype Z <: (A ref | A tag)
  // still gives Z #read. And in C[Y, Z] with Y: Z, sub is Z's bound A #any,
  // which fails each of Y's instances.
  if((check_cap == CHECK_CAP_EQ) && is_cap_set(type_start_cap(super)) &&
    !cap_series_has_conversion(super) &&
    is_x_sub_x(sub, super_lower, check_cap, NULL, opt))
  {
    ast_free_unattached(super_lower);
    ast_t* r_super = viewpoint_reifytypeparam(super, super, opt);
    bool ok = is_x_sub_each_instance(sub, super, NULL, r_super, true, errorf,
      opt);
    ast_free_unattached(r_super);
    return ok;
  }

  bool ok = is_x_sub_x(sub, super_lower, check_cap, errorf, opt);
  ast_free_unattached(super_lower);
  return ok;
}

// An arrow is one type for each capability its type parameters or `this` can
// have: with L #read, L->String ref is String ref, String val or String box.
// Under a constraint check, the subtype must be in the constraint for each of
// those. The split replaces the same type parameter in the subtype too, so a
// subtype that mentions it keeps its relation to the arrow. Sets `split` to
// false, and checks nothing, when the arrow has nothing to split.
static bool is_x_sub_each_arrow_instance(ast_t* sub, ast_t* super,
  errorframe_t* errorf, pass_opt_t* opt, bool* split)
{
  ast_t* r_super = NULL;
  ast_t* r_sub = NULL;
  *split = viewpoint_reifyarrow_with(super, sub, &r_super, &r_sub, opt);

  if(!*split)
    return false;

  bool ok = is_x_sub_each_instance(sub, super, r_sub, r_super, false, errorf,
    opt);
  ast_free_unattached(r_super);
  ast_free_unattached(r_sub);
  return ok;
}

static void arrow_eph_val_error_note(errorframe_t* errorf, ast_t* pos,
  const char* label)
{
  if(errorf != NULL)
  {
    ast_error_frame(errorf, pos,
      "%s adapts ephemeral iso^/trn^ viewpoints as val-> because the type "
      "came from a tuple, intersection, or type parameter that can hold "
      "multiple potentially non-sendable elements", label);
  }
}

static void arrow_pair_eph_val_error_note(errorframe_t* errorf, ast_t* sub,
  ast_t* super)
{
  bool sub_flag = ast_checkflag(sub, AST_FLAG_ARROW_EPH_VAL);

  if(sub_flag != ast_checkflag(super, AST_FLAG_ARROW_EPH_VAL))
    arrow_eph_val_error_note(errorf, sub,
      sub_flag ? "the subtype" : "the supertype");
}

static bool is_x_sub_arrow(ast_t* sub, ast_t* super,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt)
{
  // If we want to ignore the cap, we can ignore the left side of the arrow.
  if(check_cap == CHECK_CAP_IGNORE)
    return is_x_sub_x(sub, ast_childidx(super, 1), CHECK_CAP_IGNORE,
      errorf, opt);

  // If checking for subtype while ignoring the cap fails, then there's no way
  // that it will succeed as a subtype when taking the cap into account.
  // Failing fast can avoid expensive ast_dup operations in viewpoint functions.
  if(!is_x_sub_x(sub, ast_childidx(super, 1), CHECK_CAP_IGNORE, errorf,
    opt))
    return false;

  if(check_cap == CHECK_CAP_EQ)
  {
    bool split;
    bool ok = is_x_sub_each_arrow_instance(sub, super, errorf, opt, &split);

    if(split)
    {
      if(!ok && ast_checkflag(super, AST_FLAG_ARROW_EPH_VAL))
        arrow_eph_val_error_note(errorf, sub, "the supertype");

      return ok;
    }
  }

  // N k <: lowerbound(T1->T2)
  // ---
  // N k <: T1->T2
  ast_t* super_lower = viewpoint_lower(super, opt);

  if(super_lower == NULL)
  {
    if(errorf != NULL)
    {
      ast_error_frame(errorf, sub,
        "%s is not a subtype of %s: the supertype has no lower bounds",
        ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
    }

    return false;
  }

  bool ok = is_x_sub_x(sub, super_lower, check_cap, errorf, opt);
  ast_free_unattached(super_lower);

  if(!ok && ast_checkflag(super, AST_FLAG_ARROW_EPH_VAL))
    arrow_eph_val_error_note(errorf, sub, "the supertype");

  return ok;
}

static bool is_nominal_sub_x(ast_t* sub, ast_t* super, check_cap_t check_cap,
  errorframe_t* errorf, pass_opt_t* opt)
{
  // N k <: T
  switch(ast_id(super))
  {
    case TK_UNIONTYPE:
    {
      ast_t* def = (ast_t*)ast_data(sub);

      if(ast_id(def) == TK_STRUCT)
      {
        struct_cant_be_x(sub, super, errorf, "a union type", opt);
        return false;
      }

      if(is_bare(sub, opt))
      {
        if(errorf != NULL)
          ast_error_frame(errorf, sub, "a bare type cannot be in a union type");

        return false;
      }

      return is_x_sub_union(sub, super, check_cap, errorf, opt);
    }

    case TK_ISECTTYPE:
    {
      ast_t* def = (ast_t*)ast_data(sub);

      if(ast_id(def) == TK_STRUCT)
      {
        struct_cant_be_x(sub, super, errorf, "an intersection type", opt);
        return false;
      }

      if(is_bare(sub, opt))
      {
        if(errorf != NULL)
        {
          ast_error_frame(errorf, sub, "a bare type cannot be in an "
            "intersection type");
        }

        return false;
      }

      return is_x_sub_isect(sub, super, check_cap, errorf, opt);
    }

    case TK_TUPLETYPE:
      return is_single_sub_tuple(sub, super, check_cap, errorf, opt);

    case TK_NOMINAL:
      return is_nominal_sub_nominal(sub, super, check_cap, errorf, opt);

    case TK_TYPEPARAMREF:
      return is_x_sub_typeparam(sub, super, check_cap, errorf, opt);

    case TK_ARROW:
      return is_x_sub_arrow(sub, super, check_cap, errorf, opt);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(super);
      if(unfolded == NULL)
        return false;
      bool ok = is_x_sub_x(sub, unfolded, check_cap, errorf, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_FUNTYPE:
    case TK_INFERTYPE:
    case TK_ERRORTYPE:
      return false;

    default: {}
  }

  pony_assert(0);
  return false;
}

// Sub and super have the same capability before each side's `!` or `^`: they
// refer to one type parameter, or each constraint from sub's to super's is the
// next one as written. An iftype narrows a type parameter's capability set,
// and a case split gives one capability of it. When every
// capability the sub can have is one the super can have, and `cmp` holds
// between the two with each side's ephemerality, the sub fits the super.
// Otherwise sets *fail_k, if it isn't NULL, to the first capability that
// doesn't fit, or to TK_NONE when the sub has no capability to compare, and
// sets *fail_missing, if it isn't NULL, to whether that capability is missing
// from the super's capabilities.
static bool same_typeparam_caps_fit(ast_t* sub, ast_t* super,
  cap_compare_t* cmp, token_id* fail_k, bool* fail_missing)
{
  token_id sub_caps[6];
  token_id super_caps[6];
  int sub_count = cap_set_members(type_cap(sub), sub_caps);
  int super_count = cap_set_members(type_cap(super), super_caps);

  if(fail_k != NULL)
    *fail_k = TK_NONE;

  if(fail_missing != NULL)
    *fail_missing = false;

  if(sub_count == 0)
    return false;

  for(int i = 0; i < sub_count; i++)
  {
    bool found = false;

    for(int j = 0; !found && (j < super_count); j++)
      found = (sub_caps[i] == super_caps[j]);

    if(!found || !cmp(sub_caps[i], type_eph(sub), sub_caps[i], type_eph(super)))
    {
      if(fail_k != NULL)
        *fail_k = sub_caps[i];

      if(fail_missing != NULL)
        *fail_missing = !found;

      return false;
    }
  }

  return true;
}

// Sub and super are as for same_typeparam_caps_fit. With
// recorded changes on either side, for each capability the type argument can
// have, replay both sides' changes from it and compare the results.
static bool is_same_typeparam_sub_cap(ast_t* sub, ast_t* super,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt)
{
  if(cap_series_empty(sub) && cap_series_empty(super))
  {
    if((check_cap == CHECK_CAP_BOUND) &&
      same_typeparam_caps_fit(sub, super, is_cap_sub_cap_bound, NULL, NULL))
      return true;

    token_id k;
    bool missing;

    // Comparing the two capability sets on their own would put X! in
    // constraint X, as #alias is in #any, but iso! isn't in constraint iso.
    if(check_cap == CHECK_CAP_EQ)
    {
      if(same_typeparam_caps_fit(sub, super, is_cap_sub_cap_constraint, &k,
        &missing))
        return true;

      if(k != TK_NONE)
      {
        if(errorf == NULL)
          return false;

        if(missing)
          cap_not_in_constraint_frame(sub, super, errorf, opt);
        else
          ast_error_frame(errorf, sub,
            "%s is not in constraint %s: when the type argument is %s, %s%s "
            "is not in constraint %s%s",
            ast_print_type(sub, opt->strtab),
            ast_print_type(super, opt->strtab), cap_print(k), cap_print(k),
            cap_print(type_eph(sub)), cap_print(k),
            cap_print(type_eph(super)));

        return false;
      }
    }

    return is_sub_cap_and_eph(sub, super, check_cap, errorf, opt);
  }

  if(check_cap == CHECK_CAP_IGNORE)
    return true;

  cap_compare_t* cmp;

  switch(check_cap)
  {
    case CHECK_CAP_EQ: cmp = is_cap_sub_cap_constraint; break;
    case CHECK_CAP_BOUND: cmp = is_cap_sub_cap_bound; break;
    default: cmp = is_cap_sub_cap; break;
  }

  cap_series_failure_t fail;

  if(cap_series_compare(sub, super, cmp, false, &fail))
    return true;

  if(errorf != NULL)
  {
    // With no capability in both starts, no type argument reaches here.
    if(fail.k == TK_NONE)
      ast_error_frame(errorf, sub,
        "%s is not a subtype of %s: no type argument has both capabilities",
        ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
    else
      ast_error_frame(errorf, sub,
        "%s is not a subtype of %s: when the type argument is %s, %s%s is "
        "not a subcap of %s%s",
        ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab),
        cap_print(fail.k), cap_print(fail.sub_cap), cap_print(fail.sub_eph),
        cap_print(fail.super_cap), cap_print(fail.super_eph));
  }

  return false;
}

// Whether sub's type parameter is super's, or is bounded by it through a chain
// of constraints. When it is and `unchanged` isn't NULL, sets *unchanged to
// whether each constraint in the chain is the next type parameter as written,
// with no `!`, `^` or recorded changes. When *unchanged is true, sub's type
// argument has super's capability. With Y: X!, Y's type argument has X's
// capability aliased, which differs when X can be iso or trn. A recorded
// change in a constraint also sets *unchanged to false.
static bool typeparam_bounded_by(ast_t* sub, ast_t* super, bool* unchanged)
{
  // Dig through defs if there are multiple layers of directly-bound
  // type params (created through the collect_type_params function).
  ast_t* sub_def = typeparam_root((ast_t*)ast_data(sub));
  ast_t* super_def = typeparam_root((ast_t*)ast_data(super));

  if(unchanged != NULL)
    *unchanged = true;

  if(sub_def == super_def)
    return true;

  // Walk sub's constraint chain to see if super appears in it. When a type
  // parameter Y is constrained by another type parameter X (class A[X, Y: X]),
  // Y <: X holds by the constraint declaration. Unconstrained parameters are
  // represented internally as self-constrained (X: X), so the walk terminates
  // on a cycle without false positives.
  ast_t* walk = sub_def;
  astlist_t* visited = astlist_push(NULL, walk);
  bool found = false;

  while(true)
  {
    ast_t* constraint = ast_childidx(walk, 1);

    if(ast_id(constraint) != TK_TYPEPARAMREF)
      break;

    if((unchanged != NULL) && ((type_eph(constraint) != TK_NONE) ||
      !cap_series_empty(constraint)))
      *unchanged = false;

    ast_t* constraint_def = typeparam_root((ast_t*)ast_data(constraint));

    if(constraint_def == super_def)
    {
      found = true;
      break;
    }

    if(astlist_find(visited, constraint_def))
      break;

    visited = astlist_push(visited, constraint_def);
    walk = constraint_def;
  }

  astlist_free(visited);
  return found;
}

// Returns sub's constraint, a reference to the next type parameter in the
// chain, with sub's recorded changes and `!` or `^` applied. The result is an
// upper bound of sub that still names that type parameter. The caller frees
// the result.
static ast_t* typeparam_ref_as_constraint(ast_t* sub, pass_opt_t* opt)
{
  ast_t* def = typeparam_root((ast_t*)ast_data(sub));
  ast_t* constraint = ast_childidx(def, 1);
  pony_assert(ast_id(constraint) == TK_TYPEPARAMREF);

  ast_t* r_type = reify_typeparamref_typearg(sub, constraint, opt);
  return (r_type == constraint) ? ast_dup(constraint) : r_type;
}

static bool is_typeparam_sub_typeparam(ast_t* sub, ast_t* super,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt)
{
  bool unchanged;

  if(typeparam_bounded_by(sub, super, &unchanged))
  {
    if(!unchanged && (check_cap != CHECK_CAP_IGNORE))
    {
      // A constraint in the chain changes the capability, such as the ! in
      // Y: X!, so compare one step along the chain. sub's chain to super is
      // then one constraint shorter, so the recursion ends.
      ast_t* r_sub = typeparam_ref_as_constraint(sub, opt);
      bool ok = is_x_sub_x(r_sub, super, check_cap, errorf, opt);

      if(!ok && (errorf != NULL))
      {
        ast_t* def = typeparam_root((ast_t*)ast_data(sub));
        ast_error_frame(errorf, sub,
          "%s is not a subtype of %s: %s's constraint is %s",
          ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab),
          ast_name(ast_child(def)),
          ast_print_type(ast_childidx(def, 1), opt->strtab));
      }

      ast_free_unattached(r_sub);
      return ok;
    }

    // k <: k'
    // ---
    // A k <: A k'

    // Both have the same capability before their `!` or `^`, so the bound
    // check replaces the subcap check.
    if(check_cap == CHECK_CAP_SUB)
      check_cap = CHECK_CAP_BOUND;

    return is_same_typeparam_sub_cap(sub, super, check_cap, errorf, opt);
  }

  if(errorf != NULL)
  {
    ast_error_frame(errorf, sub,
      "%s is not a subtype of %s: they are different type parameters",
      ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
  }

  return false;
}

static bool is_typeparam_sub_arrow(ast_t* sub, ast_t* super,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt)
{
  // If we want to ignore the cap, we can ignore the left side of the arrow.
  if(check_cap == CHECK_CAP_IGNORE)
    return is_typeparam_sub_x(sub, ast_childidx(super, 1), CHECK_CAP_IGNORE,
      errorf, opt);

  // If checking for subtype while ignoring the cap fails, then there's no way
  // that it will succeed as a subtype when taking the cap into account.
  // Failing fast can avoid expensive ast_dup operations in viewpoint functions.
  if(!is_typeparam_sub_x(sub, ast_childidx(super, 1), CHECK_CAP_IGNORE, errorf,
    opt))
    return false;

  // forall k' in k . A k' <: lowerbound(T1->T2 {A k |-> A k'})
  // ---
  // A k <: T1->T2
  ast_t* r_sub = viewpoint_reifytypeparam(sub, sub, opt);
  ast_t* r_super = viewpoint_reifytypeparam(super, sub, opt);

  if((r_sub != NULL) && (r_super != NULL))
  {
    bool ok = is_x_sub_x(r_sub, r_super, check_cap, errorf, opt);
    ast_free_unattached(r_sub);
    ast_free_unattached(r_super);

    if(!ok && ast_checkflag(super, AST_FLAG_ARROW_EPH_VAL))
      arrow_eph_val_error_note(errorf, sub, "the supertype");

    return ok;
  }

  ast_free_unattached(r_sub);
  ast_free_unattached(r_super);

  if(check_cap == CHECK_CAP_EQ)
  {
    bool split;
    bool ok = is_x_sub_each_arrow_instance(sub, super, errorf, opt, &split);

    if(split)
    {
      if(!ok && ast_checkflag(super, AST_FLAG_ARROW_EPH_VAL))
        arrow_eph_val_error_note(errorf, sub, "the supertype");

      return ok;
    }
  }

  // If there is only a single instantiation, calculate the lower bounds.
  //
  // A k <: lowerbound(T1->T2)
  // ---
  // A k <: T1->T2
  ast_t* super_lower = viewpoint_lower(super, opt);

  if(super_lower == NULL)
  {
    if(errorf != NULL)
    {
      ast_error_frame(errorf, sub,
        "%s is not a subtype of %s: the supertype has no lower bounds",
        ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
    }

    return false;
  }

  bool ok = is_x_sub_x(sub, super_lower, check_cap, errorf, opt);
  ast_free_unattached(super_lower);

  if(!ok && ast_checkflag(super, AST_FLAG_ARROW_EPH_VAL))
    arrow_eph_val_error_note(errorf, sub, "the supertype");

  return ok;
}

static bool is_typeparam_base_sub_x(ast_t* sub, ast_t* super,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt)
{
  switch(ast_id(super))
  {
    case TK_UNIONTYPE:
      return is_x_sub_union(sub, super, check_cap, errorf, opt);

    case TK_ISECTTYPE:
      return is_x_sub_isect(sub, super, check_cap, errorf, opt);

    case TK_TUPLETYPE:
    case TK_NOMINAL:
      return false;

    case TK_TYPEPARAMREF:
      return is_typeparam_sub_typeparam(sub, super, check_cap, errorf, opt);

    case TK_ARROW:
      return is_typeparam_sub_arrow(sub, super, check_cap, errorf, opt);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(super);
      if(unfolded == NULL)
        return false;
      bool ok = is_x_sub_x(sub, unfolded, check_cap, errorf, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_FUNTYPE:
    case TK_INFERTYPE:
    case TK_ERRORTYPE:
      return false;

    default: {}
  }

  pony_assert(0);
  return false;
}

static bool is_typeparam_sub_x(ast_t* sub, ast_t* super, check_cap_t check_cap,
  errorframe_t* errorf, pass_opt_t* opt)
{
  if(is_typeparam_base_sub_x(sub, super, check_cap, NULL, opt))
    return true;

  // When super is sub's type parameter or bounds it, report the error from
  // comparing the two type parameters. The upper bound's error names the
  // constraint, not the type parameter the code uses, and a chain that ends in
  // an unconstrained type parameter has no upper bound.
  bool direct = (check_cap != CHECK_CAP_IGNORE) &&
    (ast_id(super) == TK_TYPEPARAMREF) &&
    typeparam_bounded_by(sub, super, NULL);

  // upperbound(A k) <: T
  // ---
  // A k <: T
  bool owned;
  ast_t* sub_upper = upper_bound_for_check(sub, check_cap, &owned, opt);
  bool ok = false;

  if(sub_upper != NULL)
  {
    ok = is_x_sub_x(sub_upper, super, check_cap, direct ? NULL : errorf, opt);

    if(owned)
      ast_free_unattached(sub_upper);
  } else if(!direct && (errorf != NULL)) {
    ast_error_frame(errorf, sub,
      "%s is not a subtype of %s: the subtype has no constraint",
      ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
  }

  if(!ok && direct && (errorf != NULL))
    is_typeparam_sub_typeparam(sub, super, check_cap, errorf, opt);

  return ok;
}

// Whether every capability an arrow can have is in a constraint's
// capability. The arrow's upper bound can pass when one of those doesn't,
// and the left side varies even when the right side's capability is
// concrete: K->String trn with K #read is String trn, String val or
// String box.
static bool arrow_caps_meet_constraint(ast_t* arrow, token_id super_cap,
  token_id super_eph)
{
  if(super_cap == TK_CAP_ANY)
    return true;

  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;

  if(!viewpoint_possible_caps(arrow, caps, ephs, &count))
    return false;

  for(int i = 0; i < count; i++)
  {
    if(!is_cap_sub_cap_constraint(caps[i], ephs[i], super_cap, super_eph))
      return false;
  }

  return true;
}

static bool is_arrow_sub_nominal(ast_t* sub, ast_t* super,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt)
{
  // If checking for subtype while ignoring the cap fails, then there's no way
  // that it will succeed as a subtype when taking the cap into account.
  // Failing fast can avoid expensive ast_dup operations in viewpoint functions.
  if((check_cap != CHECK_CAP_IGNORE) &&
    !is_x_sub_x(ast_childidx(sub, 1), super, CHECK_CAP_IGNORE, errorf, opt))
    return false;

  // upperbound(T1->T2) <: N k
  // ---
  // T1->T2 <: N k
  bool owned;
  ast_t* sub_upper = upper_bound_for_check(sub, check_cap, &owned, opt);

  if(sub_upper == NULL)
  {
    if(errorf != NULL)
    {
      ast_error_frame(errorf, sub,
        "%s is not a subtype of %s: the subtype has no upper bounds",
        ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
    }

    return false;
  }

  bool ok = is_x_sub_x(sub_upper, super, check_cap, errorf, opt);

  if(owned)
    ast_free_unattached(sub_upper);

  if(ok && (check_cap == CHECK_CAP_EQ) &&
    !arrow_caps_meet_constraint(sub, type_cap(super), type_eph(super)))
  {
    ok = false;

    if(errorf != NULL)
    {
      ast_error_frame(errorf, sub,
        "%s is not a subtype of %s: for some type argument the viewpoint "
        "gives a capability the constraint doesn't allow",
        ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
    }
  }

  if(!ok && ast_checkflag(sub, AST_FLAG_ARROW_EPH_VAL))
    arrow_eph_val_error_note(errorf, sub, "the subtype");

  return ok;
}

static bool is_arrow_sub_typeparam(ast_t* sub, ast_t* super,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt)
{
  // If we want to ignore the cap, we can ignore the left side of the arrow.
  if(check_cap == CHECK_CAP_IGNORE)
    return is_x_sub_x(ast_childidx(sub, 1), super, CHECK_CAP_IGNORE, errorf,
      opt);

  // If checking for subtype while ignoring the cap fails, then there's no way
  // that it will succeed as a subtype when taking the cap into account.
  // Failing fast can avoid expensive ast_dup operations in viewpoint functions.
  if(!is_x_sub_x(ast_childidx(sub, 1), super, CHECK_CAP_IGNORE, errorf, opt))
    return false;

  // forall k' in k . T1->T2 {A k |-> A k'} <: A k'
  // ---
  // T1->T2 <: A k
  ast_t* r_sub = viewpoint_reifytypeparam(sub, super, opt);
  ast_t* r_super = viewpoint_reifytypeparam(super, super, opt);

  if((r_sub != NULL) && (r_super != NULL))
  {
    bool ok = is_x_sub_x(r_sub, r_super, check_cap, errorf, opt);
    ast_free_unattached(r_sub);
    ast_free_unattached(r_super);

    if(!ok && ast_checkflag(sub, AST_FLAG_ARROW_EPH_VAL))
      arrow_eph_val_error_note(errorf, sub, "the subtype");

    return ok;
  }

  ast_free_unattached(r_sub);
  ast_free_unattached(r_super);

  // If there is only a single instantiation, treat as a nominal type.
  return is_arrow_sub_nominal(sub, super, check_cap, errorf, opt);
}

static bool is_arrow_sub_arrow(ast_t* sub, ast_t* super, check_cap_t check_cap,
  errorframe_t* errorf, pass_opt_t* opt)
{
  // If we want to ignore the cap, we can ignore the left side of both arrows.
  if(check_cap == CHECK_CAP_IGNORE)
    return is_x_sub_x(ast_childidx(sub, 1), ast_childidx(super, 1),
      CHECK_CAP_IGNORE, errorf, opt);

  // If checking for subtype while ignoring the cap fails, then there's no way
  // that it will succeed as a subtype when taking the cap into account.
  // Failing fast can avoid expensive ast_dup operations in viewpoint functions.
  if(!is_x_sub_x(ast_childidx(sub, 1), ast_childidx(super, 1), CHECK_CAP_IGNORE,
    errorf, opt))
    return false;

  // S = this | A {#read, #send, #share, #any}
  // K = N k | A {iso, trn, ref, val, box, tag} | K->K | (empty)
  // L = S | K
  // T = N k | A k | L->T
  //
  // forall K' in S . K->S->T1 {S |-> K'} <: T2 {S |-> K'}
  // ---
  // K->S->T1 <: T2
  ast_t* r_sub;
  ast_t* r_super;

  if(viewpoint_reifypair(sub, super, &r_sub, &r_super, opt))
  {
    bool ok = is_x_sub_x(r_sub, r_super, check_cap, errorf, opt);
    ast_free_unattached(r_sub);
    ast_free_unattached(r_super);

    if(!ok)
      arrow_pair_eph_val_error_note(errorf, sub, super);

    return ok;
  }

  if(check_cap == CHECK_CAP_EQ)
  {
    bool split;
    bool ok = is_x_sub_each_arrow_instance(sub, super, errorf, opt, &split);

    if(split)
    {
      if(!ok)
        arrow_pair_eph_val_error_note(errorf, sub, super);

      return ok;
    }
  }

  // No elements need reification.
  //
  // upperbound(T1->T2) <: lowerbound(T3->T4)
  // ---
  // T1->T2 <: T3->T4
  ast_t* sub_upper = viewpoint_upper(sub, opt);
  ast_t* super_lower = viewpoint_lower(super, opt);
  bool ok = true;

  if(sub_upper == NULL)
  {
    if(errorf != NULL)
    {
      ast_error_frame(errorf, sub,
        "%s is not a subtype of %s: the subtype has no upper bounds",
        ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
    }

    ok = false;
  }

  if(super_lower == NULL)
  {
    if(errorf != NULL)
    {
      ast_error_frame(errorf, sub,
        "%s is not a subtype of %s: the supertype has no lower bounds",
        ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
    }

    ok = false;
  }

  if(ok)
    ok = is_x_sub_x(sub_upper, super_lower, check_cap, errorf, opt);

  if(!ok)
    arrow_pair_eph_val_error_note(errorf, sub, super);

  ast_free_unattached(sub_upper);
  ast_free_unattached(super_lower);
  return ok;
}

static bool is_arrow_sub_x(ast_t* sub, ast_t* super, check_cap_t check_cap,
  errorframe_t* errorf, pass_opt_t* opt)
{
  switch(ast_id(super))
  {
    case TK_UNIONTYPE:
    {
      if(is_x_sub_union(sub, super, check_cap, NULL, opt))
        return true;

      // val->T with T: (A iso | B val) gives (A val | B val), a subtype of
      // the union but of no single member, so compare the upper bound whole.
      // An upper bound proves no exact capability, so a constraint check
      // skips this.
      if((check_cap != CHECK_CAP_IGNORE) && (check_cap != CHECK_CAP_EQ) &&
        (ast_id(ast_childidx(sub, 1)) != TK_NOMINAL))
      {
        ast_t* sub_upper = viewpoint_upper(sub, opt);

        if(sub_upper != NULL)
        {
          bool ok = is_x_sub_x(sub_upper, super, check_cap, NULL, opt);
          ast_free_unattached(sub_upper);

          if(ok)
            return true;
        }
      }

      if(errorf == NULL)
        return false;

      return is_x_sub_union(sub, super, check_cap, errorf, opt);
    }

    case TK_ISECTTYPE:
      return is_x_sub_isect(sub, super, check_cap, errorf, opt);

    case TK_TUPLETYPE:
      return is_single_sub_tuple(sub, super, check_cap, errorf, opt);

    case TK_NOMINAL:
      return is_arrow_sub_nominal(sub, super, check_cap, errorf, opt);

    case TK_TYPEPARAMREF:
      return is_arrow_sub_typeparam(sub, super, check_cap, errorf, opt);

    case TK_ARROW:
      return is_arrow_sub_arrow(sub, super, check_cap, errorf, opt);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(super);
      if(unfolded == NULL)
        return false;
      bool ok = is_x_sub_x(sub, unfolded, check_cap, errorf, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_FUNTYPE:
    case TK_INFERTYPE:
    case TK_ERRORTYPE:
      return false;

    default: {}
  }

  pony_assert(0);
  return false;
}

static bool is_x_sub_x_impl(ast_t* sub, ast_t* super, check_cap_t check_cap,
  errorframe_t* errorf, pass_opt_t* opt);

static __pony_thread_local bool dontcare_exact = false;

// How many checks is_x_sub_x has pushed onto the subtype assumption stack.
static __pony_thread_local size_t subtype_pushes = 0;

// How many times the recursion-divergence guard has stopped a check. It only
// grows, so a change across a check shows that the guard stopped some part of
// it. The subtree_poisoned flag can't show that: subtype_cache_clear resets
// it when a part of a top-level check, such as a member of a union, starts at
// depth 0.
static __pony_thread_local size_t guard_stops = 0;

// The recursion-divergence guard stops a check when the assumption stack
// holds this many checks with its definitions that differ from it, in either
// order, in more than capabilities; see is_x_sub_x.
#define SAME_DEF_LIMIT 4

// The bits of is_x_sub_x's cache mode: the check kind, whether `this` can be
// ref, and whether is_subtype_exact_dontcare is running. The cache mode is
// also the tag of each subtype assumption, apart from the structure
// assumptions below.
#define CACHE_MODE_CHECK_CAP 0x3f
#define CACHE_MODE_THIS_CAN_BE_REF 0x40
#define CACHE_MODE_DONTCARE_EXACT 0x80

// The tag of an assumption about a nominal type's structure alone, with no
// capabilities; see is_capless_assumption.
#define ASSUME_TAG_CAPLESS 0x100

// Whether the subtype check of two nominal types is a capability comparison
// together with a check of the structure that ignores both capabilities and
// the check kind: against an interface (is_nominal_sub_interface) or an
// entity (is_nominal_sub_entity). A trait is checked by what the subtype
// provides at the trait's capability, so it isn't.
static bool is_capless_assumption(ast_t* sub, ast_t* super, pass_opt_t* opt)
{
  if((ast_id(sub) != TK_NOMINAL) || (ast_id(super) != TK_NOMINAL))
    return false;

  // A bare type is a subtype of Pointer[None] whatever the capabilities.
  if(is_bare(sub, opt) && is_pointer(super))
    return false;

  switch(ast_id((ast_t*)ast_data(super)))
  {
    case TK_INTERFACE:
    case TK_PRIMITIVE:
    case TK_STRUCT:
    case TK_CLASS:
    case TK_ACTOR:
      return true;

    default:
      return false;
  }
}

// Whether a structure assumption stored_sub <: stored_super answers the
// query query_sub <: query_super, which has the same tag: the two have the
// same definitions and exactly the same type arguments, whatever their
// top-level capabilities (see is_capless_assumption).
static bool assumption_implies(ast_t* query_sub, ast_t* query_super,
  ast_t* stored_sub, ast_t* stored_super, int tag)
{
  return ((tag & ASSUME_TAG_CAPLESS) != 0) &&
    (ast_id(query_sub) == TK_NOMINAL) &&
    (ast_id(stored_sub) == TK_NOMINAL) &&
    (ast_id(query_super) == TK_NOMINAL) &&
    (ast_id(stored_super) == TK_NOMINAL) &&
    (ast_data(query_sub) == ast_data(stored_sub)) &&
    (ast_data(query_super) == ast_data(stored_super)) &&
    type_assume_same(ast_childidx(query_sub, 2),
      ast_childidx(stored_sub, 2), true) &&
    type_assume_same(ast_childidx(query_super, 2),
      ast_childidx(stored_super, 2), true);
}

void subtype_append_provided(ast_t* type, ast_t* list, pass_opt_t* opt)
{
  if(ast_id(type) != TK_NOMINAL)
    return;

  ast_t* def = (ast_t*)ast_data(type);
  AST_GET_CHILDREN(def, id, typeparams, defcap, provides);
  ast_t* typeargs = ast_childidx(type, 2);

  for(ast_t* child = ast_child(provides); child != NULL;
    child = ast_sibling(child))
  {
    ast_t* provided = reify(child, typeparams, typeargs, opt, true);

    // The flatten pass expands each provides list into nominal types.
    pony_assert(ast_id(provided) == TK_NOMINAL);
    bool seen = false;

    for(ast_t* p = ast_child(list); (p != NULL) && !seen; p = ast_sibling(p))
      seen = type_assume_same(provided, p, true);

    if(seen)
    {
      ast_free_unattached(provided);
    } else {
      ast_append(list, provided);
      subtype_append_provided(provided, list, opt);
    }
  }
}

// Whether a check through a provides list (is_sub_through_provides) is in
// progress. A check inside one doesn't start another: each failed attempt is
// poisoned, so nothing caches it, and nested attempts would multiply.
static __pony_thread_local bool in_provides_retry = false;

// Whether a check of sub against super that the recursion-divergence guard
// stopped can still hold through the types sub lists after `is`. A struct
// isn't a subtype of the types it lists, so sub can't be a struct. An
// interface isn't a subtype of a trait it lists, so super must be an
// interface.
static bool provides_retry_applies(ast_t* sub, ast_t* super, pass_opt_t* opt)
{
  if(in_provides_retry || (ast_id(sub) != TK_NOMINAL) ||
    (ast_id(super) != TK_NOMINAL) ||
    (ast_id((ast_t*)ast_data(super)) != TK_INTERFACE) || is_bare(sub, opt))
    return false;

  ast_t* def = (ast_t*)ast_data(sub);

  switch(ast_id(def))
  {
    case TK_CLASS:
    case TK_ACTOR:
    case TK_PRIMITIVE:
    case TK_TRAIT:
    case TK_INTERFACE:
      return ast_childcount(ast_childidx(def, 3)) > 0;

    default: {}
  }

  return false;
}

// Whether sub is a subtype of super through the types sub lists after `is`,
// directly or through another listed type, alone or together. expr_provides
// (expr/reference.c) checks that sub's definition is a subtype of each listed
// type, for any type arguments that meet its constraints, so a proof here
// holds for every instantiation.
static bool is_sub_through_provides(ast_t* sub, ast_t* super,
  check_cap_t check_cap, pass_opt_t* opt)
{
  ast_t* provided = ast_from(sub, TK_ISECTTYPE);
  subtype_append_provided(sub, provided, opt);
  token_id cap = type_cap(sub);
  token_id eph = type_eph(sub);
  bool ok = false;
  in_provides_retry = true;

  for(ast_t* p = ast_child(provided); (p != NULL) && !ok; p = ast_sibling(p))
  {
    ast_t* r_p = set_start_cap_and_ephemeral(p, cap, eph);
    ok = is_x_sub_x(r_p, super, check_cap, NULL, opt);
    ast_free_unattached(r_p);
  }

  if(!ok && (ast_childcount(provided) > 1))
  {
    ast_t* all = ast_from(sub, TK_ISECTTYPE);

    for(ast_t* p = ast_child(provided); p != NULL; p = ast_sibling(p))
      ast_append(all, set_start_cap_and_ephemeral(p, cap, eph));

    ok = is_x_sub_x(all, super, check_cap, NULL, opt);
    ast_free_unattached(all);
  }

  in_provides_retry = false;
  ast_free_unattached(provided);
  return ok;
}

static bool is_x_sub_x(ast_t* sub, ast_t* super, check_cap_t check_cap,
  errorframe_t* errorf, pass_opt_t* opt)
{
  pony_assert(sub != NULL);

  if(super == NULL)
    return false;

  if((ast_id(sub) == TK_NOMINAL) && (ast_data(sub) == NULL))
    return false;

  if((ast_id(super) == TK_NOMINAL) && (ast_data(super) == NULL))
    return false;

  size_t my_depth = type_assume_depth(TYPE_ASSUME_SUBTYPE);

  // Top-level boundary: drop any cache state from a prior user-level
  // subtype call. Two reasons combine here.
  //
  // 1. Soundness anchor for CACHE_DEPENDS_ON_TOP_LEVEL entries.
  //    Such an entry can only be consulted while the same depth-0
  //    entry that was on the stack at insert time is still on the
  //    stack. Soundness rests on two facts:
  //
  //      a. Conditional entries are only consulted when stack.len
  //         > 0 (gated at the call site below; see also
  //         subtype_cache_lookup's docstring).
  //      b. Every is_x_sub_x entry at my_depth == 0 clears the
  //         cache before any lookup. After the depth-0 frame that
  //         owns a conditional entry pops (stack returns to
  //         empty), the next user-level subtype call must enter at
  //         my_depth == 0 and clears.
  //
  //    Together these guarantee a conditional entry is only ever
  //    consulted under the same depth-0 entry that was active at
  //    insert time. The cross-sibling case — an unguarded outer
  //    pair where is_union_sub_x dispatches to is_x_sub_x per child
  //    and the outer pair did not push an assumption frame, so
  //    each child re-enters at my_depth == 0 — gets a fresh cache
  //    per sibling: the clear wipes the whole map, so even
  //    CACHE_UNCONDITIONAL entries from a prior sibling don't carry
  //    over. No inter-sibling reuse, no contamination.
  //
  // 2. Prevents fingerprint pointer reuse. The fingerprint mixes
  //    ast_data into the structural identity. Across user-level
  //    calls, a freed AST's address can be re-used by a freshly-
  //    allocated AST with a different def. Without the clear, a
  //    stale entry could collide with a same-address-but-different-
  //    def query in a later call.
  //
  // Cost is O(cache_size) — free entries, destroy and re-create the
  // hashmap (see subtype_cache_clear for the exact mechanics). Cache
  // size is bounded by one top-level call's working set, and the
  // clear runs at most once per user-level subtype call. No
  // explicit "exit" hook is needed: stale entries can linger if a
  // thread does no further is_x_sub_x calls, but they cause no
  // correctness issue, and any heap-spilled fingerprint storage is
  // reclaimed at the next clear.
  if(my_depth == 0)
  {
    subtype_cache_clear();
    type_assume_check_reset(TYPE_ASSUME_SUBTYPE);
  }

  pony_assert((uint8_t)check_cap <= CACHE_MODE_CHECK_CAP);
  // Where `this` can't be ref, a `this->` type has fewer cases, so a cached
  // result depends on whether `this` can be ref. The cast on the whole
  // expression keeps gcc 10's -Wconversion from reporting the int that |
  // produces.
  uint8_t cache_mode =
    (uint8_t)((uint8_t)check_cap |
      (dontcare_exact ? CACHE_MODE_DONTCARE_EXACT : 0) |
      (viewpoint_this_can_be_ref(opt) ? CACHE_MODE_THIS_CAN_BE_REF : 0));

  // Skip the cache when the caller is collecting diagnostics. Two
  // reasons gate this together:
  //   (1) Correctness: a cache hit would short-circuit the recursion
  //       and skip the side-effect of emitting error frames. Callers
  //       passing errorf need the frames, not just the bool answer.
  //   (2) Perf: the errorf-bearing path dominates the typechecker
  //       workload but is absent from the reach pass that drives the
  //       SCC compile-time DoS the cache exists to fix. Bypassing
  //       costs nothing on the path the cache is meant to help.
  //
  // Also skip the cache at shallow recursion depths. The cache's
  // fingerprinting walks the AST and hashes it on every lookup and
  // insert; normal subtype checks are shallow (depth < 4) and almost
  // never hit the cache, so the fingerprint cost dominates. Depth 8
  // is above normal check depth and well below the SCC pathological
  // range.
  const bool cache_lookup_allowed = (errorf == NULL) && (my_depth >= 8);
  if(cache_lookup_allowed)
  {
    subtype_cache_value_t hit;
    if(subtype_cache_lookup(sub, super, cache_mode, &hit) &&
      (hit.kind == CACHE_UNCONDITIONAL || my_depth > 0))
    {
      // Propagate the cached entry's dependence so the caller's
      // classification reflects it. CACHE_DEPENDS_ON_TOP_LEVEL means
      // the producing descent fired a cycle hit at stack index 0;
      // surface that as a cycle-hit-at-0 in the accumulator.
      if(hit.kind == CACHE_DEPENDS_ON_TOP_LEVEL)
      {
        if(subtype_cache_min_match_idx_get() > 0)
          subtype_cache_min_match_idx_set(0);
      }
      return hit.result;
    }
  }

  // Co-inductive cycle protection at recurrence-prone pairs. Cycles
  // form at:
  //   - TK_NOMINAL pairs (recursive interface back-references and
  //     parameterized types with recursive aliases as type arguments)
  //   - pairs where at least one side is a TK_TYPEALIASREF (recursive
  //     alias unfolds, e.g., None <: A where A is (A | None) recurses
  //     to None <: A through the union dispatch).
  //   - an intersection against an interface, which compares the
  //     interface's methods with its members' (is_isect_sub_interface),
  //     so a method's types can need the same check again.
  // Other compound shapes (union/tuple/arrow, and an intersection against
  // anything else) decompose to per-child is_x_sub_x calls in the impl, so
  // any cycle they could form must pass through one of the shapes above;
  // gating only on those catches the cycles without paying the wrapper cost
  // on every structural decomposition. Pushing on every pair would
  // incorrectly treat ordinary structural subtype recursion that happens to
  // revisit the same shape as a cycle.
  bool isect_iface = (ast_id(sub) == TK_ISECTTYPE) &&
    (ast_id(super) == TK_NOMINAL) &&
    (ast_id((ast_t*)ast_data(super)) == TK_INTERFACE);

  bool guard = (ast_id(sub) == TK_TYPEALIASREF)
    || (ast_id(super) == TK_TYPEALIASREF)
    || ((ast_id(sub) == TK_NOMINAL) && (ast_id(super) == TK_NOMINAL))
    || isect_iface;

  bool entered = false;
  if(guard)
  {
    // A nominal type is a subtype of an interface or an entity when its
    // capability is a subcap and, apart from capabilities, its structure
    // matches. The structure part doesn't depend on either capability or on
    // the check kind, so the assumption is the structure part alone, and a
    // cycle on it still compares the query's capabilities. Assuming the
    // structure once, not once for each capability and check kind, keeps a
    // recursive interface's check from trying every order of them.
    bool structural = is_capless_assumption(sub, super, opt);
    int tag = structural ?
      (ASSUME_TAG_CAPLESS | (cache_mode &
        (CACHE_MODE_THIS_CAN_BE_REF | CACHE_MODE_DONTCARE_EXACT))) :
      cache_mode;

    // A call that reports errors doesn't use refuted pairs, so it runs the
    // check again and reports what fails.
    int rests_on = INT_MAX;
    int matched = type_assume_enter_tagged(TYPE_ASSUME_SUBTYPE, sub, super,
      tag, assumption_implies, errorf == NULL, cache_mode, &rests_on);

    if(matched == TYPE_ASSUME_REFUTED)
      return false;

    if((matched >= 0) || (matched == TYPE_ASSUME_PROVEN))
    {
      // Cycle base case, or a pair proven earlier. Record the stack index
      // the answer rests on as a cycle hit so the caller's classification
      // can see how shallow it reaches.
      if(matched >= 0)
        rests_on = matched;

      if(rests_on < subtype_cache_min_match_idx_get())
        subtype_cache_min_match_idx_set(rests_on);

      if(structural)
        return is_sub_cap_and_eph(sub, super, check_cap, errorf, opt);

      return true;
    }

    // Recursion-divergence guard for drifting same-def chains
    // (ponylang/ponyc#1216). Recursive generic interfaces such as
    //
    //     interface Iter[A]
    //       fun enum[B](): Iter[(B, A)] => this
    //
    // produce subtype queries where every level shares the same def
    // pair (Iter, Iter) but has strictly larger typeargs at each step
    // (Iter[A] <: Iter[(B, A)], then Iter[(B', A)] <: Iter[(B', (B, A))],
    // ...). Drifting typeargs never match earlier entries, so cycle
    // detection cannot end the chain. Without a divergence bound the
    // recursion grows without limit.
    //
    // When the new query is a (NOMINAL, NOMINAL) pair, or an intersection
    // against an interface, that matched no assumption, and the stack holds
    // SAME_DEF_LIMIT checks with the same definitions that differ from it, in
    // either order, in more than capabilities, bail with `false` rather than
    // check it (type_assume_drift_count). All intersections against one
    // interface count as having the same definitions: type arguments
    // substituted into an intersection's members can change which definitions
    // it refers to at every step. Ancestors that differ from the query only in
    // capabilities, or are the query reversed, as checking an invariant type
    // argument makes them, are finitely many and aren't counted.
    //
    // Chains with the same definitions can also be finite but long, such as
    // ones through a rotation of the type arguments, and each union
    // alternative on the way tries the chain again, so the limit keeps their
    // time and their C stack in bounds.
    //
    // Returning true when the type arguments differ would be unsound, so
    // the guard's answer is `false`, unless the drifting type is a subtype
    // through the types it lists after `is` (is_sub_through_provides). The
    // values checked at the stopped pair are instances of that drifting type,
    // which reach places the same way. The guard doesn't try that route for
    // a check above it: there the values can be other types that reach can't
    // place (ponylang/ponyc#7653). The guard's `false` is marked as poisoned,
    // so nothing caches it or records it as refuted, and counted in
    // guard_stops.
    //
    // The four call sites in is_reified_fun_sub_fun (covariant result
    // for TK_NEW and TK_FUN/TK_BE, contravariant type-parameter
    // constraints, contravariant parameter types) are the recursions
    // that drive this divergence on recursive generic interfaces; if
    // those change, revisit this guard.
    //
    // SAME_DEF_LIMIT is 4: a rotation through four orders of type
    // arguments closes under it, and a higher limit multiplies the time a
    // chain takes through union alternatives and the C stack it takes.
    if(((ast_id(sub) == TK_NOMINAL) && (ast_id(super) == TK_NOMINAL)) ||
      isect_iface)
    {
      if(type_assume_drift_count(TYPE_ASSUME_SUBTYPE, sub, super) >=
        SAME_DEF_LIMIT)
      {
        type_assume_leave(TYPE_ASSUME_SUBTYPE);

        if(provides_retry_applies(sub, super, opt) &&
          is_sub_through_provides(sub, super, check_cap, opt))
          return true;

        if(errorf != NULL)
        {
          ast_error_frame(errorf, sub,
            "%s is not a subtype of %s: the check is nested inside at least "
            "%zu checks with the same definitions and different type "
            "arguments or members, so the recursion-divergence guard stopped "
            "the recursion (ponylang/ponyc#1216).",
            ast_print_type(sub, opt->strtab),
            ast_print_type(super, opt->strtab), (size_t)SAME_DEF_LIMIT);
        }

        subtype_cache_subtree_poisoned_set(true);
        guard_stops++;
        return false;
      }
    }

    entered = true;
    subtype_pushes++;
  }

  size_t pushes_before = subtype_pushes;

  // Save the caller's accumulator state and run the impl with a fresh
  // baseline. The accumulator state the impl finishes with is this
  // frame's own (my_min, my_poisoned), used below for classification.
  int saved_min = subtype_cache_min_match_idx_get();
  bool saved_poisoned = subtype_cache_subtree_poisoned_get();
  subtype_cache_min_match_idx_set(INT_MAX);
  subtype_cache_subtree_poisoned_set(false);

  size_t proven_mark = type_assume_proven_mark(TYPE_ASSUME_SUBTYPE);
  bool result = is_x_sub_x_impl(sub, super, check_cap, errorf, opt);

  int my_min = subtype_cache_min_match_idx_get();
  bool my_poisoned = subtype_cache_subtree_poisoned_get();

  // A pair this check proved stays proven for the rest of the top-level
  // check, recording the shallowest assumption its proof rested on. If this
  // check fails, the pairs proven inside it may have rested on an assumption
  // that failed, so they're discarded. A top-level check's pairs are all
  // discarded when it ends, so it doesn't record its own. A check that made
  // no check of its own on the assumption stack is as quick to make again as
  // to look up, so it isn't recorded either, and nothing proven rests on it.
  if(entered)
  {
    if((my_depth == 0) || (subtype_pushes == pushes_before))
    {
      type_assume_leave(TYPE_ASSUME_SUBTYPE);
    } else if(result) {
      // The pairs proven inside this check that rested on it, or on checks
      // inside it, now rest on what this check rests on.
      int rests_on = (my_min >= (int)my_depth) ? INT_MAX : my_min;
      type_assume_proven_settle(TYPE_ASSUME_SUBTYPE, proven_mark,
        (int)my_depth, rests_on);
      type_assume_leave_proven(TYPE_ASSUME_SUBTYPE, rests_on);
    } else if(!my_poisoned) {
      // It failed while assuming the checks in progress hold, so it fails
      // without them too: it stays refuted for the rest of the top-level
      // check. The answer depends on the pair and the whole cache mode,
      // check kind included even for a structure assumption, whose
      // capability comparison uses it. A poisoned failure is a conservative
      // answer, not a refutation.
      type_assume_leave_refuted(TYPE_ASSUME_SUBTYPE, cache_mode);
    } else {
      type_assume_leave(TYPE_ASSUME_SUBTYPE);
    }
  }

  if(!result)
    type_assume_proven_rollback(TYPE_ASSUME_SUBTYPE, proven_mark);

  // Categorize and cache. Errorf-bearing calls skip insertion (same
  // reason as the lookup bypass above). Poisoned subtrees skip
  // insertion (the divergence-guard bail is conservative, not a real
  // subtype refutation). Shallow depths skip insertion (same reason
  // as the lookup bypass). A result that rests on a check still in
  // progress, at any stack index below this frame's, isn't cached: that
  // check can still fail, and the entry would outlive it. min_match_idx
  // records only the shallowest index, so a result that rests on the
  // top-level check can rest on an intermediate one too. The pairs proven
  // so far (type_assume_leave_proven) give the reuse within one top-level
  // check, and they are rolled back when a check they rest on fails.
  if((errorf == NULL) && !my_poisoned && (my_depth >= 8) &&
    ((my_min == INT_MAX) || (my_min >= (int)my_depth)))
  {
    subtype_cache_insert(sub, super, cache_mode, result,
      CACHE_UNCONDITIONAL);
  }

  // A top-level check's proven and refuted pairs aren't needed after it.
  if(my_depth == 0)
    type_assume_check_reset(TYPE_ASSUME_SUBTYPE);

  // Propagate to caller: take the min of caller's saved and my own,
  // and OR the poison flags so any ancestor that picks up our
  // poisoned subtree also skips caching.
  int new_min = (saved_min < my_min) ? saved_min : my_min;
  subtype_cache_min_match_idx_set(new_min);
  subtype_cache_subtree_poisoned_set(saved_poisoned || my_poisoned);

  return result;
}

static bool is_x_sub_x_impl(ast_t* sub, ast_t* super, check_cap_t check_cap,
  errorframe_t* errorf, pass_opt_t* opt)
{
  if(ast_id(super) == TK_DONTCARETYPE)
  {
    if(!dontcare_exact || (ast_id(sub) == TK_DONTCARETYPE))
      return true;

    if((ast_id(sub) != TK_UNIONTYPE) && (ast_id(sub) != TK_ISECTTYPE))
      return false;
  }

  // Bool singleton types: only the identical singleton matches as super.
  if(ast_id(super) == TK_BOOL_TRUE || ast_id(super) == TK_BOOL_FALSE)
    return ast_id(sub) == ast_id(super);

  switch(ast_id(sub))
  {
    case TK_UNIONTYPE:
      return is_union_sub_x(sub, super, check_cap, errorf, opt);

    case TK_ISECTTYPE:
      return is_isect_sub_x(sub, super, check_cap, errorf, opt);

    case TK_TUPLETYPE:
      return is_tuple_sub_x(sub, super, check_cap, errorf, opt);

    case TK_NOMINAL:
      return is_nominal_sub_x(sub, super, check_cap, errorf, opt);

    case TK_TYPEPARAMREF:
      return is_typeparam_sub_x(sub, super, check_cap, errorf, opt);

    case TK_ARROW:
      return is_arrow_sub_x(sub, super, check_cap, errorf, opt);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(sub);
      if(unfolded == NULL)
        return false;
      bool ok = is_x_sub_x(unfolded, super, check_cap, errorf, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_FUNTYPE:
    case TK_INFERTYPE:
    case TK_ERRORTYPE:
      return false;

    case TK_BOOL_TRUE:
    case TK_BOOL_FALSE:
    {
      if(ast_id(sub) == ast_id(super))
        return true;
      if(is_bool(super))
        return true;
      if(ast_id(super) == TK_UNIONTYPE)
        return is_x_sub_union(sub, super, check_cap, errorf, opt);
      if(ast_id(super) == TK_ISECTTYPE)
        return is_x_sub_isect(sub, super, check_cap, errorf, opt);

      ast_t* bool_def = (ast_t*)ast_data(sub);
      if(bool_def == NULL)
        return false;

      ast_t* bool_type = type_for_class(opt, bool_def, sub, TK_VAL, TK_NONE,
        true);
      bool ok = is_x_sub_x(bool_type, super, check_cap, errorf, opt);
      ast_free_unattached(bool_type);
      return ok;
    }

    case TK_DONTCARETYPE:
    {
      if(ast_id(super) == TK_UNIONTYPE)
        return is_x_sub_union(sub, super, check_cap, errorf, opt);
      if(ast_id(super) == TK_ISECTTYPE)
        return is_x_sub_isect(sub, super, check_cap, errorf, opt);
      return false;
    }

    default: {}
  }

  pony_assert(0);
  return false;
}

bool is_subtype(ast_t* sub, ast_t* super, errorframe_t* errorf,
  pass_opt_t* opt)
{
  return is_x_sub_x(sub, super, CHECK_CAP_SUB, errorf, opt);
}

static bool is_x_sub_x_noting_guard(ast_t* sub, ast_t* super,
  check_cap_t check_cap, bool* guard_stopped, pass_opt_t* opt)
{
  size_t stops = guard_stops;
  bool ok = is_x_sub_x(sub, super, check_cap, NULL, opt);
  *guard_stopped = !ok && (guard_stops != stops);
  return ok;
}

bool is_subtype_noting_guard(ast_t* sub, ast_t* super, bool* guard_stopped,
  pass_opt_t* opt)
{
  return is_x_sub_x_noting_guard(sub, super, CHECK_CAP_SUB, guard_stopped,
    opt);
}

bool is_subtype_ignore_cap_noting_guard(ast_t* sub, ast_t* super,
  bool* guard_stopped, pass_opt_t* opt)
{
  return is_x_sub_x_noting_guard(sub, super, CHECK_CAP_IGNORE, guard_stopped,
    opt);
}

bool is_subtype_exact_dontcare(ast_t* sub, ast_t* super, pass_opt_t* opt)
{
  bool saved = dontcare_exact;
  dontcare_exact = true;
  bool result = is_x_sub_x(sub, super, CHECK_CAP_SUB, NULL, opt);
  dontcare_exact = saved;
  return result;
}

bool is_subtype_constraint(ast_t* sub, ast_t* super, errorframe_t* errorf,
  pass_opt_t* opt)
{
  return is_x_sub_x(sub, super, CHECK_CAP_EQ, errorf, opt);
}

bool is_subtype_ignore_cap(ast_t* sub, ast_t* super, errorframe_t* errorf,
  pass_opt_t* opt)
{
  return is_x_sub_x(sub, super, CHECK_CAP_IGNORE, errorf, opt);
}

bool is_subtype_fun(ast_t* sub, ast_t* super, errorframe_t* errorf,
  pass_opt_t* opt)
{
  return is_fun_sub_fun(sub, super, errorf, opt);
}

bool is_eqtype(ast_t* a, ast_t* b, errorframe_t* errorf, pass_opt_t* opt)
{
  return is_subtype(a, b, errorf, opt) && is_subtype(b, a, errorf, opt);
}

bool is_sub_provides(ast_t* type, ast_t* provides, errorframe_t* errorf,
  pass_opt_t* opt)
{
  pony_assert(ast_id(type) == TK_NOMINAL);
  return is_nominal_sub_structural(type, provides, errorf, opt);
}

bool is_literal(ast_t* type, const char* name)
{
  if(type == NULL)
    return false;

  if(ast_id(type) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(type);

    if(unfolded == NULL)
      return false;

    bool r = is_literal(unfolded, name);
    ast_free_unattached(unfolded);
    return r;
  }

  if(ast_id(type) != TK_NOMINAL)
    return false;

  // Don't have to check the module, since literals are all builtins.
  return !strcmp(ast_name(ast_childidx(type, 1)), name);
}

bool is_pointer(ast_t* type)
{
  return is_literal(type, "Pointer");
}

bool is_nullable_pointer(ast_t* type)
{
  return is_literal(type, "NullablePointer");
}

bool is_none(ast_t* type)
{
  return is_literal(type, "None");
}

bool is_env(ast_t* type)
{
  return is_literal(type, "Env");
}

bool is_runtime_options(ast_t* type)
{
  return is_literal(type, "RuntimeOptions");
}

bool is_bool(ast_t* type)
{
  return is_literal(type, "Bool");
}

bool is_float(ast_t* type)
{
  return is_literal(type, "F32") || is_literal(type, "F64");
}

bool is_integer(ast_t* type)
{
  return
    is_literal(type, "I8") ||
    is_literal(type, "I16") ||
    is_literal(type, "I32") ||
    is_literal(type, "I64") ||
    is_literal(type, "I128") ||
    is_literal(type, "ILong") ||
    is_literal(type, "ISize") ||
    is_literal(type, "U8") ||
    is_literal(type, "U16") ||
    is_literal(type, "U32") ||
    is_literal(type, "U64") ||
    is_literal(type, "U128") ||
    is_literal(type, "ULong") ||
    is_literal(type, "USize");
}

bool is_machine_word(ast_t* type)
{
  return is_bool(type) || is_integer(type) || is_float(type);
}

bool is_signed(ast_t* type)
{
  return
    is_literal(type, "I8") ||
    is_literal(type, "I16") ||
    is_literal(type, "I32") ||
    is_literal(type, "I64") ||
    is_literal(type, "I128") ||
    is_literal(type, "ILong") ||
    is_literal(type, "ISize");
}

bool is_constructable(ast_t* type)
{
  if(type == NULL)
    return false;

  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_TUPLETYPE:
      return false;

    case TK_ISECTTYPE:
    {
      ast_t* child = ast_child(type);

      while(child != NULL)
      {
        if(is_constructable(child))
          return true;

        child = ast_sibling(child);
      }

      return false;
    }

    case TK_NOMINAL:
    {
      ast_t* def = (ast_t*)ast_data(type);

      if(def == NULL)
        return false;

      switch(ast_id(def))
      {
        case TK_INTERFACE:
        case TK_TRAIT:
        {
          ast_t* members = ast_childidx(def, 4);
          ast_t* member = ast_child(members);

          while(member != NULL)
          {
            if(ast_id(member) == TK_NEW)
              return true;

            if(ast_id(member) == TK_METHODGROUP)
            {
              if(ast_id(ast_child(member)) == TK_NEW)
                return true;
            }

            member = ast_sibling(member);
          }

          return false;
        }

        case TK_PRIMITIVE:
        case TK_STRUCT:
        case TK_CLASS:
        case TK_ACTOR:
          return true;

        default: {}
      }
      break;
    }

    case TK_TYPEPARAMREF:
      return is_constructable(typeparam_constraint(type));

    case TK_ARROW:
      return is_constructable(ast_childidx(type, 1));

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);
      if(unfolded == NULL)
        return false;
      bool ok = is_constructable(unfolded);
      ast_free_unattached(unfolded);
      return ok;
    }

    default: {}
  }

  pony_assert(0);
  return false;
}

bool is_concrete(ast_t* type)
{
  if(type == NULL)
    return false;

  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_TUPLETYPE:
      return false;

    case TK_ISECTTYPE:
    {
      ast_t* child = ast_child(type);

      while(child != NULL)
      {
        if(is_concrete(child))
          return true;

        child = ast_sibling(child);
      }

      return false;
    }

    case TK_NOMINAL:
    {
      ast_t* def = (ast_t*)ast_data(type);

      if(def == NULL)
        return false;

      switch(ast_id(def))
      {
        case TK_INTERFACE:
        case TK_TRAIT:
          return false;

        case TK_PRIMITIVE:
        case TK_STRUCT:
        case TK_CLASS:
        case TK_ACTOR:
          return true;

        default: {}
      }
      break;
    }

    case TK_TYPEPARAMREF:
      return is_constructable(typeparam_constraint(type));

    case TK_ARROW:
      return is_concrete(ast_childidx(type, 1));

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);
      if(unfolded == NULL)
        return false;
      bool ok = is_concrete(unfolded);
      ast_free_unattached(unfolded);
      return ok;
    }

    default: {}
  }

  pony_assert(0);
  return false;
}

bool is_known(ast_t* type)
{
  if(type == NULL)
    return false;

  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_TUPLETYPE:
      return false;

    case TK_ISECTTYPE:
    {
      ast_t* child = ast_child(type);

      while(child != NULL)
      {
        if(is_known(child))
          return true;

        child = ast_sibling(child);
      }

      return false;
    }

    case TK_NOMINAL:
    {
      ast_t* def = (ast_t*)ast_data(type);

      if(def == NULL)
        return false;

      switch(ast_id(def))
      {
        case TK_INTERFACE:
        case TK_TRAIT:
          return false;

        case TK_PRIMITIVE:
        case TK_STRUCT:
        case TK_CLASS:
        case TK_ACTOR:
          return true;

        default: {}
      }
      break;
    }

    case TK_ARROW:
      return is_known(ast_childidx(type, 1));

    case TK_TYPEPARAMREF:
      return is_known(typeparam_constraint(type));

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);
      if(unfolded == NULL)
        return false;
      bool ok = is_known(unfolded);
      ast_free_unattached(unfolded);
      return ok;
    }

    default: {}
  }

  pony_assert(0);
  return false;
}

bool is_bare(ast_t* type, pass_opt_t* opt)
{
  // opt must be non-NULL: the TK_NOMINAL case interns "ponyint_bare" into
  // opt->strtab. Lookup paths that deliberately pass opt == NULL to skip
  // access-control checks must pass from == NULL instead (see genmatch.c), which
  // keeps the checks off without starving the subtype machinery of a table.
  pony_assert(opt != NULL);

  if(type == NULL)
    return false;

  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    {
      ast_t* child = ast_child(type);
      while(child != NULL)
      {
        if(is_bare(child, opt))
          return true;

        child = ast_sibling(child);
      }

      return false;
    }

    case TK_NOMINAL:
    {
      ast_t* def = (ast_t*)ast_data(type);
      if(def == NULL)
        return false;
      return ast_has_annotation(def, "ponyint_bare", opt->strtab);
    }

    case TK_ARROW:
      return is_bare(ast_childidx(type, 1), opt);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);
      if(unfolded == NULL)
        return false;
      bool ok = is_bare(unfolded, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_TYPEPARAMREF:
    case TK_FUNTYPE:
    case TK_INFERTYPE:
    case TK_ERRORTYPE:
    case TK_DONTCARETYPE:
      return false;

    default : {}
  }

  pony_assert(0);
  return false;
}

union_member_t type_union_member(ast_t* type, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
    {
      ast_t* def = (ast_t*)ast_data(type);

      if(def == NULL)
        return UNION_MEMBER_OK;

      if(ast_id(def) == TK_STRUCT)
        return UNION_MEMBER_STRUCT;

      if(is_bare(type, opt))
        return UNION_MEMBER_BARE;

      return UNION_MEMBER_OK;
    }

    case TK_ARROW:
      return type_union_member(ast_childidx(type, 1), opt);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return UNION_MEMBER_OK;

      union_member_t kind = type_union_member(unfolded, opt);
      ast_free_unattached(unfolded);
      return kind;
    }

    default: {}
  }

  return UNION_MEMBER_OK;
}

ast_t* typeexpr_forbidden_member(ast_t* type, pass_opt_t* opt,
  union_member_t* kind, bool* other)
{
  pony_assert((ast_id(type) == TK_UNIONTYPE) ||
    (ast_id(type) == TK_ISECTTYPE));
  ast_t* found = NULL;
  *kind = UNION_MEMBER_OK;

  if(other != NULL)
    *other = false;

  for(ast_t* m = ast_child(type); m != NULL; m = ast_sibling(m))
  {
    ast_t* m_found;
    union_member_t m_kind;
    bool m_other = false;

    if((ast_id(m) == TK_UNIONTYPE) || (ast_id(m) == TK_ISECTTYPE))
    {
      m_found = typeexpr_forbidden_member(m, opt, &m_kind, &m_other);
    } else {
      m_kind = type_union_member(m, opt);
      m_found = (m_kind != UNION_MEMBER_OK) ? m : NULL;
      m_other = (m_found == NULL);
    }

    if((m_found != NULL) && ((found == NULL) ||
      ((*kind != UNION_MEMBER_STRUCT) && (m_kind == UNION_MEMBER_STRUCT))))
    {
      found = m_found;
      *kind = m_kind;
    }

    if((other != NULL) && m_other)
      *other = true;
  }

  return found;
}

const char* union_member_desc(union_member_t kind)
{
  pony_assert(kind != UNION_MEMBER_OK);
  return (kind == UNION_MEMBER_STRUCT) ? "a struct" : "a bare type";
}

const char* typeexpr_desc(ast_t* type)
{
  pony_assert((ast_id(type) == TK_UNIONTYPE) ||
    (ast_id(type) == TK_ISECTTYPE));
  return (ast_id(type) == TK_UNIONTYPE) ? "a union type" :
    "an intersection type";
}

typedef struct entity_visit_t
{
  ast_t* def;
  const struct entity_visit_t* prev;
} entity_visit_t;

static bool entity_has_members(ast_t* def, const entity_visit_t* visited);

static bool provides_has_members(ast_t* type, const entity_visit_t* visited)
{
  switch(ast_id(type))
  {
    case TK_PROVIDES:
    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(provides_has_members(child, visited))
          return true;
      }
      return false;

    case TK_NOMINAL:
      return entity_has_members((ast_t*)ast_data(type), visited);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return false;

      bool has = provides_has_members(unfolded, visited);
      ast_free_unattached(unfolded);
      return has;
    }

    default:
      return false;
  }
}

// Before PASS_TRAITS copies inherited members into child 4, walk provides
// (child 3) so is_top_type returns the same result in PASS_FLATTEN and
// PASS_EXPR.
static bool entity_has_members(ast_t* def, const entity_visit_t* visited)
{
  if((def == NULL) ||
    ((ast_id(def) != TK_INTERFACE) && (ast_id(def) != TK_TRAIT)))
    return false;

  for(const entity_visit_t* v = visited; v != NULL; v = v->prev)
  {
    if(v->def == def)
      return false;
  }

  ast_t* members = ast_childidx(def, 4);

  if(ast_childcount(members) != 0)
    return true;

  ast_t* provides = ast_childidx(def, 3);

  if(ast_id(provides) == TK_NONE)
    return false;

  entity_visit_t next = { def, visited };
  return provides_has_members(provides, &next);
}

bool is_top_type(ast_t* type, bool ignore_cap, pass_opt_t* opt)
{
  if(type == NULL)
    return false;

  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      ast_t* child = ast_child(type);

      while(child != NULL)
      {
        if(!is_top_type(child, ignore_cap, opt))
          return false;

        child = ast_sibling(child);
      }

      return true;
    }

    case TK_NOMINAL:
    {
      if(!ignore_cap && (type_cap(type) != TK_TAG))
        return false;

      // An empty interface is a top type.
      ast_t* def = (ast_t*)ast_data(type);

      if(def == NULL)
        return false;

      if(ast_id(def) != TK_INTERFACE)
        return false;

      return !entity_has_members(def, NULL);
    }

    case TK_ARROW:
    {
      if(ignore_cap)
        return is_top_type(ast_childidx(type, 1), true, opt);

      ast_t* type_lower = viewpoint_lower(type, opt);

      if(type_lower == NULL)
        return false;

      bool r = is_top_type(type_lower, false, opt);

      ast_free_unattached(type_lower);
      return r;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);
      if(unfolded == NULL)
        return false;
      bool ok = is_top_type(unfolded, ignore_cap, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_TUPLETYPE:
    case TK_TYPEPARAMREF:
    case TK_FUNTYPE:
    case TK_INFERTYPE:
    case TK_ERRORTYPE:
    case TK_DONTCARETYPE:
      return false;

    default : {}
  }

  pony_assert(0);
  return false;
}

bool is_entity(ast_t* type, token_id entity)
{
  if(type == NULL)
    return false;

  switch(ast_id(type))
  {
    case TK_TUPLETYPE:
      return false;

    case TK_UNIONTYPE:
    {
      ast_t* child = ast_child(type);

      while(child != NULL)
      {
        if(!is_entity(child, entity))
          return false;

        child = ast_sibling(child);
      }

      return true;
    }

    case TK_ISECTTYPE:
    {
      ast_t* child = ast_child(type);

      while(child != NULL)
      {
        if(is_entity(child, entity))
          return true;

        child = ast_sibling(child);
      }

      return false;
    }

    case TK_NOMINAL:
    {
      ast_t* def = (ast_t*)ast_data(type);
      if(def == NULL)
        return false;
      return ast_id(def) == entity;
    }

    case TK_ARROW:
      return is_entity(ast_childidx(type, 1), entity);

    case TK_TYPEPARAMREF:
      return is_entity(typeparam_constraint(type), entity);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);
      if(unfolded == NULL)
        return false;
      bool ok = is_entity(unfolded, entity);
      ast_free_unattached(unfolded);
      return ok;
    }

    default: {}
  }

  pony_assert(0);
  return false;
}

bool contains_dontcare(ast_t* ast)
{
  switch(ast_id(ast))
  {
    case TK_DONTCARETYPE:
      return true;

    case TK_TUPLETYPE:
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      ast_t* child = ast_child(ast);

      while(child != NULL)
      {
        if(contains_dontcare(child))
          return true;

        child = ast_sibling(child);
      }

      return false;
    }

    default: {}
  }

  return false;
}
