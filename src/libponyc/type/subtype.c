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

      if(errorf != NULL)
      {
        ast_error_frame(errorf, sub,
          "%s is not in constraint %s: %s%s is not in constraint %s%s",
          ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab),
          cap_print(sub_cap), cap_print(sub_eph),
          cap_print(super_cap), cap_print(super_eph));
      }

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
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt);

static bool is_nominal_sub_structural_members(ast_t* sub, ast_t* super,
  errorframe_t* errorf, pass_opt_t* opt);

static bool is_isect_sub_interface(ast_t* sub, ast_t* super,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt)
{
  bool saved = opt->check.comparing_methods;
  opt->check.comparing_methods = true;
  bool ok = is_isect_sub_interface_members(sub, super, check_cap, errorf, opt);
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

// Expand a type by distributing tuples over unions into a union of tuples.
// Returns a TK_UNIONTYPE containing all expanded alternatives, or NULL if
// the expansion would exceed max_alternatives.
//
// For TK_UNIONTYPE: collects alternatives from all members.
// For TK_TUPLETYPE: computes the cross-product of each element's alternatives.
// For TK_TYPEALIASREF: unfolds the alias and recurses.
// For anything else: returns a 1-element union containing a copy of the type.
static ast_t* expand_type_alternatives(ast_t* type, size_t max_alternatives)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    {
      ast_t* result = ast_from(type, TK_UNIONTYPE);

      for(ast_t* child = ast_child(type);
        child != NULL;
        child = ast_sibling(child))
      {
        ast_t* child_alts = expand_type_alternatives(child, max_alternatives);

        if(child_alts == NULL)
        {
          ast_free_unattached(result);
          return NULL;
        }

        for(ast_t* alt = ast_child(child_alts);
          alt != NULL;
          alt = ast_sibling(alt))
        {
          ast_append(result, ast_dup(alt));
        }

        ast_free_unattached(child_alts);

        if(ast_childcount(result) > max_alternatives)
        {
          ast_free_unattached(result);
          return NULL;
        }
      }

      return result;
    }

    case TK_TUPLETYPE:
    {
      // Start with a single empty tuple.
      ast_t* result = ast_from(type, TK_UNIONTYPE);
      ast_append(result, ast_from(type, TK_TUPLETYPE));

      for(ast_t* child = ast_child(type);
        child != NULL;
        child = ast_sibling(child))
      {
        ast_t* child_alts = expand_type_alternatives(child, max_alternatives);

        if(child_alts == NULL)
        {
          ast_free_unattached(result);
          return NULL;
        }

        ast_t* new_result = ast_from(type, TK_UNIONTYPE);

        for(ast_t* partial = ast_child(result);
          partial != NULL;
          partial = ast_sibling(partial))
        {
          for(ast_t* alt = ast_child(child_alts);
            alt != NULL;
            alt = ast_sibling(alt))
          {
            ast_t* new_tuple = ast_dup(partial);
            ast_append(new_tuple, ast_dup(alt));
            ast_append(new_result, new_tuple);
          }
        }

        ast_free_unattached(result);
        ast_free_unattached(child_alts);
        result = new_result;

        if(ast_childcount(result) > max_alternatives)
        {
          ast_free_unattached(result);
          return NULL;
        }
      }

      return result;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
      {
        ast_t* result = ast_from(type, TK_UNIONTYPE);
        ast_append(result, ast_dup(type));
        return result;
      }

      ast_t* result = expand_type_alternatives(unfolded, max_alternatives);
      ast_free_unattached(unfolded);
      return result;
    }

    default:
    {
      ast_t* result = ast_from(type, TK_UNIONTYPE);
      ast_append(result, ast_dup(type));
      return result;
    }
  }
}

// If type is a tuple containing union elements, expand it into an equivalent
// union of tuples. Returns the expanded union, or NULL if no expansion is
// needed. Sets *exceeded to true when the expansion exceeds the cap.
static ast_t* expand_tuple_unions(ast_t* type, bool* exceeded)
{
  *exceeded = false;

  if(ast_id(type) != TK_TUPLETYPE)
    return NULL;

  ast_t* expanded = expand_type_alternatives(type, 256);

  if(expanded == NULL)
  {
    *exceeded = true;
    return NULL;
  }

  if(ast_childcount(expanded) <= 1)
  {
    ast_free_unattached(expanded);
    return NULL;
  }

  return expanded;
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

  // A tuple of unions may be a subtype of a union of tuples without being a
  // subtype of any one element. Expand the tuple into a union of tuples
  // (cross-product) and check if every alternative is covered.
  if(ast_id(sub) == TK_TUPLETYPE)
  {
    bool exceeded = false;
    ast_t* expanded = expand_tuple_unions(sub, &exceeded);

    if(exceeded)
    {
      if(errorf != NULL)
      {
        ast_error(opt->check.errors, sub,
          "tuple-of-unions subtype check exceeded the 256-alternative limit; "
          "restructure your types to reduce the number of alternatives");
      }
      return false;
    }

    if(expanded != NULL)
    {
      bool all_match = true;

      for(ast_t* alt = ast_child(expanded);
        alt != NULL;
        alt = ast_sibling(alt))
      {
        if(!is_x_sub_x(alt, super, check_cap, NULL, opt))
        {
          all_match = false;
          break;
        }
      }

      ast_free_unattached(expanded);

      if(all_match)
        return true;
    }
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

// is_isect_sub_interface can re-enter itself through is_fun_sub_fun when
// method parameter or return types contain intersections against interfaces.
// Reification creates fresh AST nodes at each level, so pointer-identity
// cycle detection can't catch the recursion. Bail out conservatively.
static __pony_thread_local size_t isect_iface_depth = 0;
#define ISECT_IFACE_DEPTH_LIMIT 4

void subtype_reset_isect_depth(void)
{
  isect_iface_depth = 0;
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

static bool is_isect_sub_interface_members(ast_t* sub, ast_t* super,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt)
{
  if(isect_iface_depth >= ISECT_IFACE_DEPTH_LIMIT)
    return false;

  ast_t* super_def = (ast_t*)ast_data(super);
  pony_assert(ast_id(super_def) == TK_INTERFACE);

  pass_id super_pass = (pass_id)ast_checkflag(super_def, AST_FLAG_PASS_MASK);
  pony_assert(super_pass >= PASS_TRAITS);
  (void)super_pass;

  bool super_bare = is_bare(super, opt);

  bool any_eligible = false;
  for(ast_t* child = ast_child(sub);
    child != NULL;
    child = ast_sibling(child))
  {
    if(is_isect_member_eligible(child, super_bare, opt))
    {
      any_eligible = true;
      break;
    }
  }

  // With no eligible member, an interface with no methods would match, and
  // the capability check below would have no capability to compare.
  if(!any_eligible)
    return false;

  ast_t* super_typeargs = ast_childidx(super, 2);
  ast_t* super_typeparams = ast_childidx(super_def, 1);
  ast_t* super_members = ast_childidx(super_def, 4);
  ast_t* super_member = ast_child(super_members);

  bool ret = true;
  isect_iface_depth++;

  while(super_member != NULL)
  {
    ast_t* super_default = super_member;
    ast_t* super_group = NULL;
    if(ast_id(super_default) == TK_METHODGROUP)
    {
      super_group = super_default;
      super_default = ast_child(super_default);
    }

    ast_t* super_member_id = ast_childidx(super_default, 1);

    ast_t* r_super_member = reify_method_def(super_default, super_typeparams,
      super_typeargs, opt);
    pony_assert(r_super_member != NULL);

    // Search across all members of the intersection for a compatible method.
    bool found = false;
    ast_t* found_child = NULL;

    for(ast_t* child = ast_child(sub);
      child != NULL;
      child = ast_sibling(child))
    {
      if(!is_isect_member_eligible(child, super_bare, opt))
        continue;

      ast_t* child_def = (ast_t*)ast_data(child);
      ast_t* sub_default = find_method_on_def(child_def,
        ast_name(super_member_id));

      if(sub_default == NULL)
        continue;

      ast_t* sub_typeargs = ast_childidx(child, 2);
      ast_t* sub_typeparams = ast_childidx(child_def, 1);

      ast_t* r_sub_member = reify_method_def(sub_default, sub_typeparams,
        sub_typeargs, opt);
      pony_assert(r_sub_member != NULL);

      bool ok = is_fun_sub_fun(r_sub_member, r_super_member, NULL, opt);
      ast_free_unattached(r_sub_member);

      if(ok)
      {
        found = true;
        found_child = child;
        break;
      }
    }

    ast_free_unattached(r_super_member);

    if(!found)
    {
      if(errorf != NULL)
      {
        ast_error_frame(errorf, sub,
          "no element of %s provides method '%s' required by %s",
          ast_print_type(sub, opt->strtab),
          ast_name(super_member_id),
          ast_print_type(super, opt->strtab));
      }

      ret = false;
      super_member = ast_sibling(super_member);
      continue;
    }

    // If the super has specializations, check them against the member that
    // provided the default method.
    if((super_group != NULL) && (ast_sibling(super_default) != NULL) &&
      (found_child != NULL))
    {
      ast_t* child_def = (ast_t*)ast_data(found_child);
      ast_t* sub_raw = ast_get(child_def, ast_name(super_member_id), NULL);

      if((sub_raw == NULL) || (ast_id(sub_raw) != TK_METHODGROUP))
      {
        if(errorf != NULL)
        {
          ast_error_frame(errorf, sub,
            "no element of %s provides specializations for method '%s' "
            "required by %s",
            ast_print_type(sub, opt->strtab),
            ast_name(super_member_id),
            ast_print_type(super, opt->strtab));
        }
        ret = false;
      }
      else
      {
        ast_t* sub_typeargs = ast_childidx(found_child, 2);
        ast_t* sub_typeparams = ast_childidx(child_def, 1);

        ast_t* super_spec = ast_sibling(super_default);
        while(super_spec != NULL)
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

          ast_t* earlier = spec_found ? earlier_incompatible_spec(sub_raw,
            sub_spec, sub_typeparams, sub_typeargs, super_spec, r_super_spec,
            super_typeparams, super_typeargs, opt) : NULL;

          if(earlier != NULL)
          {
            report_earlier_spec(errorf, sub, super, super_member_id, earlier,
              sub_typeparams, sub_typeargs, super_spec, r_super_spec, opt);
            ret = false;
          }

          if(!spec_found)
          {
            if(errorf != NULL)
            {
              ast_error_frame(errorf, sub,
                "no element of %s provides a required specialization for "
                "method '%s' of %s",
                ast_print_type(sub, opt->strtab),
                ast_name(super_member_id),
                ast_print_type(super, opt->strtab));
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

  if(!ret)
  {
    isect_iface_depth--;
    return false;
  }

  // The intersection's effective cap, taken from its eligible members, must be
  // a subcap of the interface's cap.
  if(check_cap != CHECK_CAP_IGNORE)
  {
    token_id super_tcap = type_cap(super);
    token_id super_teph = type_eph(super);

    token_id isect_cap = TK_NONE;
    token_id isect_eph = TK_NONE;
    bool first = true;

    for(ast_t* child = ast_child(sub);
      child != NULL;
      child = ast_sibling(child))
    {
      if(!is_isect_member_eligible(child, super_bare, opt))
        continue;

      token_id tcap = type_cap(child);
      token_id teph = type_eph(child);

      if(first)
      {
        isect_cap = tcap;
        isect_eph = teph;
        first = false;
      }
      else if(is_cap_sub_cap(tcap, teph, isect_cap, isect_eph))
      {
        isect_cap = tcap;
        isect_eph = teph;
      }
    }

    pony_assert(!first);

    bool cap_ok = false;
    switch(check_cap)
    {
      case CHECK_CAP_SUB:
        cap_ok = is_cap_sub_cap(isect_cap, isect_eph, super_tcap, super_teph);
        break;

      case CHECK_CAP_EQ:
        cap_ok = is_cap_sub_cap_constraint(isect_cap, isect_eph, super_tcap,
          super_teph);
        break;

      case CHECK_CAP_BOUND:
        cap_ok = is_cap_sub_cap_bound(isect_cap, isect_eph, super_tcap,
          super_teph);
        break;

      case CHECK_CAP_IGNORE:
        cap_ok = true;
        break;
    }

    if(!cap_ok)
    {
      if(errorf != NULL)
      {
        ast_error_frame(errorf, sub,
          "%s is not a subtype of %s: the intersection's effective capability "
          "is not a subcap of the interface's capability",
          ast_print_type(sub, opt->strtab),
          ast_print_type(super, opt->strtab));
      }
      isect_iface_depth--;
      return false;
    }
  }

  isect_iface_depth--;
  return true;
}

static bool is_isect_sub_isect(ast_t* sub, ast_t* super, check_cap_t check_cap,
  errorframe_t* errorf, pass_opt_t* opt)
{
  // (T1 & T2) <: T3
  // (T1 & T2) <: T4
  // ---
  // (T1 & T2) <: (T3 & T4)
  ast_t* super_child = ast_child(super);

  while(super_child != NULL)
  {
    if(!is_isect_sub_x(sub, super_child, check_cap, errorf, opt))
      return false;

    super_child = ast_sibling(super_child);
  }

  return true;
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
      // to the per-member check, which also covers non-nominal members.
      if(ast_id(super_def) == TK_INTERFACE)
      {
        if(is_isect_sub_interface(sub, super, check_cap, NULL, opt))
          return true;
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

  if(errorf != NULL)
  {
    ast_error_frame(errorf, sub, "no element of %s is a subtype of %s",
      ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
  }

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
    // The tuple's capability is checked below, so ignore each element's
    // capability.
    for(ast_t* child = ast_child(sub); child != NULL;
      child = ast_sibling(child))
    {
      if(!is_x_sub_x(child, super, CHECK_CAP_IGNORE, NULL, opt))
      {
        if(errorf != NULL)
        {
          ast_error_frame(errorf, sub,
            "%s is not a subtype of %s: the element %s is not a subtype of %s",
            ast_print_type(sub, opt->strtab),
            ast_print_type(super, opt->strtab),
            ast_print_type(child, opt->strtab),
            ast_print_type(super, opt->strtab));
          is_x_sub_x(child, super, CHECK_CAP_IGNORE, errorf, opt);
        }

        return false;
      }
    }

    if(check_cap != CHECK_CAP_IGNORE)
    {
      token_id sub_cap;
      token_id sub_eph;
      tuple_cap_and_eph(sub, &sub_cap, &sub_eph, opt);

      token_id super_cap_id = type_cap(super);
      token_id super_eph_id = type_eph(super);

      bool cap_ok;
      switch(check_cap)
      {
        case CHECK_CAP_EQ:
          cap_ok = is_cap_sub_cap_constraint(sub_cap, sub_eph,
            super_cap_id, super_eph_id);
          break;

        case CHECK_CAP_BOUND:
          cap_ok = is_cap_sub_cap_bound(sub_cap, sub_eph,
            super_cap_id, super_eph_id);
          break;

        default:
          cap_ok = is_cap_sub_cap(sub_cap, sub_eph,
            super_cap_id, super_eph_id);
          break;
      }

      if(!cap_ok)
      {
        if(errorf != NULL)
        {
          ast_error_frame(errorf, sub,
            "%s is not a subtype of %s: tuple cap %s%s is not a subcap of"
            " %s%s",
            ast_print_type(sub, opt->strtab),
            ast_print_type(super, opt->strtab),
            token_id_desc(sub_cap),
            sub_eph == TK_EPHEMERAL ? "^" : "",
            token_id_desc(super_cap_id),
            super_eph_id == TK_EPHEMERAL ? "^" : "");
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

    case TK_TUPLETYPE:
    case TK_ARROW:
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

  while(super_member != NULL)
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

  bool ok = is_x_sub_x(sub, super_lower, check_cap, errorf, opt);
  ast_free_unattached(super_lower);
  return ok;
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

// Two references to the same type parameter hold the same type argument, so
// they have the same capability. An iftype narrows a type parameter's
// capability set, and a case split gives one capability of it. When every
// capability the sub can have is one the super can have, with ephemerality
// that fits for that capability, the sub is a subtype.
static bool same_typeparam_caps_fit(ast_t* sub, ast_t* super)
{
  token_id sub_caps[6];
  token_id super_caps[6];
  int sub_count = cap_set_members(type_cap(sub), sub_caps);
  int super_count = cap_set_members(type_cap(super), super_caps);

  if(sub_count == 0)
    return false;

  for(int i = 0; i < sub_count; i++)
  {
    bool found = false;

    for(int j = 0; !found && (j < super_count); j++)
      found = (sub_caps[i] == super_caps[j]);

    if(!found || !is_cap_sub_cap_bound(sub_caps[i], type_eph(sub),
      sub_caps[i], type_eph(super)))
      return false;
  }

  return true;
}

// Both references stand for the same type argument. Without recorded
// changes on either side, a narrower capability set fits first, and
// otherwise the plain capability check for a shared type argument applies.
// With changes, for each capability the type argument can have, replay both
// sides' changes from it and compare the results.
static bool is_same_typeparam_sub_cap(ast_t* sub, ast_t* super,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt)
{
  if(cap_series_empty(sub) && cap_series_empty(super))
  {
    if((check_cap == CHECK_CAP_BOUND) && same_typeparam_caps_fit(sub, super))
      return true;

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

  if(cap_series_compare(sub, super, cmp, TK_NONE, &fail))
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
// of constraints.
static bool typeparam_bounded_by(ast_t* sub, ast_t* super)
{
  // Dig through defs if there are multiple layers of directly-bound
  // type params (created through the collect_type_params function).
  ast_t* sub_def = typeparam_root((ast_t*)ast_data(sub));
  ast_t* super_def = typeparam_root((ast_t*)ast_data(super));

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

static bool is_typeparam_sub_typeparam(ast_t* sub, ast_t* super,
  check_cap_t check_cap, errorframe_t* errorf, pass_opt_t* opt)
{
  // k <: k'
  // ---
  // A k <: A k'

  // We know the bounds on the rcap is the same, so we have different
  // subtyping rules here.
  if(check_cap == CHECK_CAP_SUB)
    check_cap = CHECK_CAP_BOUND;

  if(typeparam_bounded_by(sub, super))
    return is_same_typeparam_sub_cap(sub, super, check_cap, errorf, opt);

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
    return ok;
  }

  ast_free_unattached(r_sub);
  ast_free_unattached(r_super);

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

  // If we want to ignore the cap, we can use the constraint of the type param.
  if(check_cap == CHECK_CAP_IGNORE)
  {
    ast_t* constraint = typeparam_constraint(sub);

    if(constraint == NULL)
    {
      if(errorf != NULL)
      {
        ast_error_frame(errorf, sub,
          "%s is not a subtype of %s: the subtype has no constraint",
          ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
      }

      return false;
    }

    return is_x_sub_x(constraint, super, CHECK_CAP_IGNORE, errorf, opt);
  }

  // upperbound(A k) <: T
  // ---
  // A k <: T
  ast_t* sub_upper = typeparam_upper(sub);

  if(sub_upper == NULL)
  {
    if(errorf != NULL)
    {
      ast_error_frame(errorf, sub,
        "%s is not a subtype of %s: the subtype has no constraint",
        ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab));
    }

    return false;
  }

  // When super is sub's type parameter or bounds it, the direct comparison
  // holds the rule that failed, so report it. The upper bound's error names
  // the constraint, not the type parameter the code uses.
  bool direct = (ast_id(super) == TK_TYPEPARAMREF) &&
    typeparam_bounded_by(sub, super);

  bool ok = is_x_sub_x(sub_upper, super, check_cap, direct ? NULL : errorf,
    opt);
  ast_free_unattached(sub_upper);

  if(!ok && direct && (errorf != NULL))
    is_typeparam_sub_typeparam(sub, super, check_cap, errorf, opt);

  return ok;
}

// The capabilities a value of `type` can have, each with its ephemerality,
// added to `caps` and `ephs`, which have room for `CAP_PAIRS_MAX`. Returns
// false if they can't be listed.
// Six capabilities, each with no ephemerality, ^ or !.
#define CAP_PAIRS_MAX 18

static bool add_cap_pair(token_id cap, token_id eph, token_id* caps,
  token_id* ephs, int* count)
{
  for(int i = 0; i < *count; i++)
  {
    if((caps[i] == cap) && (ephs[i] == eph))
      return true;
  }

  if(*count == CAP_PAIRS_MAX)
    return false;

  caps[*count] = cap;
  ephs[*count] = eph;
  (*count)++;
  return true;
}

static bool possible_caps(ast_t* type, token_id* caps, token_id* ephs,
  int* count)
{
  token_id members[6];

  switch(ast_id(type))
  {
    case TK_ISO:
    case TK_TRN:
    case TK_REF:
    case TK_VAL:
    case TK_BOX:
    case TK_TAG:
      return add_cap_pair(ast_id(type), TK_NONE, caps, ephs, count);

    case TK_THISTYPE:
    {
      // viewpoint_lower takes a receiver to be any of these.
      int n = cap_set_members(TK_CAP_READ, members);

      for(int i = 0; i < n; i++)
      {
        if(!add_cap_pair(members[i], TK_NONE, caps, ephs, count))
          return false;
      }

      return true;
    }

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    {
      int n = cap_set_members(type_cap(type), members);

      for(int i = 0; i < n; i++)
      {
        if(!add_cap_pair(members[i], type_eph(type), caps, ephs, count))
          return false;
      }

      return true;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(!possible_caps(child, caps, ephs, count))
          return false;
      }

      return true;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return false;

      bool ok = possible_caps(unfolded, caps, ephs, count);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_ARROW:
    {
      AST_GET_CHILDREN(type, left, right);
      token_id l_caps[CAP_PAIRS_MAX];
      token_id l_ephs[CAP_PAIRS_MAX];
      token_id r_caps[CAP_PAIRS_MAX];
      token_id r_ephs[CAP_PAIRS_MAX];
      int l_count = 0;
      int r_count = 0;

      if(!possible_caps(left, l_caps, l_ephs, &l_count) ||
        !possible_caps(right, r_caps, r_ephs, &r_count))
        return false;

      for(int i = 0; i < l_count; i++)
      {
        for(int j = 0; j < r_count; j++)
        {
          token_id cap = r_caps[j];
          token_id eph = r_ephs[j];

          if(!cap_view_upper(l_caps[i], l_ephs[i], &cap, &eph) ||
            !add_cap_pair(cap, eph, caps, ephs, count))
            return false;
        }
      }

      return true;
    }

    default: {}
  }

  return false;
}

// Whether every capability an arrow can have meets a constraint's
// capability, as check_constraints in reify.c checks a concrete type
// argument: within the constraint, or a subcap of it. Passing the arrow's
// upper bound doesn't show that each capability it can have passes.
static bool arrow_caps_meet_constraint(ast_t* arrow, token_id super_cap,
  token_id super_eph)
{
  if((super_cap == TK_CAP_ANY) ||
    !type_cap_depends_on_typeparam(ast_childidx(arrow, 1)))
    return true;

  token_id caps[CAP_PAIRS_MAX];
  token_id ephs[CAP_PAIRS_MAX];
  int count = 0;

  if(!possible_caps(arrow, caps, ephs, &count))
    return false;

  for(int i = 0; i < count; i++)
  {
    if(!is_cap_sub_cap_constraint(caps[i], ephs[i], super_cap, super_eph) &&
      !is_cap_sub_cap(caps[i], ephs[i], super_cap, super_eph))
      return false;
  }

  return true;
}

static bool is_arrow_sub_nominal(ast_t* sub, ast_t* super,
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

  // upperbound(T1->T2) <: N k
  // ---
  // T1->T2 <: N k
  ast_t* sub_upper = viewpoint_upper(sub, opt);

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
    return ok;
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
    subtype_cache_clear();

  pony_assert((uint8_t)check_cap < 0x40);
  // Where `this` can't be ref, a `this->` type has fewer cases, so a cached
  // result depends on whether `this` can be ref. The cast on the whole
  // expression keeps gcc 10's -Wconversion from reporting the int that |
  // produces.
  uint8_t cache_mode =
    (uint8_t)((uint8_t)check_cap | (dontcare_exact ? 0x80 : 0) |
      (viewpoint_this_can_be_ref(opt) ? 0x40 : 0));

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
  // Compound shapes (union/isect/tuple/arrow) decompose to per-child
  // is_x_sub_x calls in the impl, so any cycle they could form must
  // pass through one of the leaf shapes above; gating only on those
  // catches the cycles without paying the wrapper cost on every
  // structural decomposition. Pushing on every pair would incorrectly
  // treat ordinary structural subtype recursion that happens to
  // revisit the same shape as a cycle.
  bool guard = (ast_id(sub) == TK_TYPEALIASREF)
    || (ast_id(super) == TK_TYPEALIASREF)
    || ((ast_id(sub) == TK_NOMINAL) && (ast_id(super) == TK_NOMINAL));

  bool entered = false;
  if(guard)
  {
    // Recursion-divergence guard for drifting same-def chains
    // (ponylang/ponyc#1216). Recursive generic interfaces such as
    //
    //     interface Iter[A]
    //       fun enum[B](): Iter[(B, A)] => this
    //
    // produce subtype queries where every level shares the same def
    // pair (Iter, Iter) but has strictly larger typeargs at each step
    // (Iter[A] <: Iter[(B, A)], then Iter[(B', A)] <: Iter[(B', (B, A))],
    // ...). is_assumption_match is purely structural, so drifting
    // typeargs never match earlier entries; the structural cycle
    // detection below cannot terminate the chain. Without a divergence
    // bound the recursion grows without limit.
    //
    // When the new query is a (NOMINAL, NOMINAL) pair and the SUBTYPE
    // assume stack already holds SAME_DEF_LIMIT entries with the same
    // (sub_def, super_def), bail with `false` rather than push another
    // frame. Bailing with `false` is the conservative answer: a
    // convergent proof would have closed structurally by this depth;
    // the alternative (returning true coinductively when typeargs
    // differ) is unsound.
    //
    // The four call sites in is_reified_fun_sub_fun (covariant result
    // for TK_NEW and TK_FUN/TK_BE, contravariant type-parameter
    // constraints, contravariant parameter types) are the recursions
    // that drive this divergence on recursive generic interfaces; if
    // those change, revisit this guard.
    //
    // SAME_DEF_LIMIT was inherited from upstream's empirical floor in
    // 0483f9d99: K=2 was refuted by pony_test shapes that need more
    // than one drifting round to converge; K=4 leaves headroom.
    // Lowering K requires re-validating against pony_test
    // (packages/pony_test/) and any other stdlib shape that exercises
    // drifting same-def recursion. Raising K is always safe.
    if((ast_id(sub) == TK_NOMINAL) && (ast_id(super) == TK_NOMINAL))
    {
      const size_t SAME_DEF_LIMIT = 4;
      size_t same_def = type_assume_same_def_count(TYPE_ASSUME_SUBTYPE,
        ast_data(sub), ast_data(super));
      if(same_def >= SAME_DEF_LIMIT)
      {
        if(errorf != NULL)
        {
          ast_error_frame(errorf, sub,
            "%s is not a subtype of %s: recursion through generic "
            "typeargs that grow at each level. The "
            "recursion-divergence guard aborted after %zu same-def "
            "frames (ponylang/ponyc#1216).",
            ast_print_type(sub, opt->strtab), ast_print_type(super, opt->strtab), SAME_DEF_LIMIT);
        }

        // Mark the subtree as poisoned so neither this frame nor any
        // ancestor caches the bailed result. The bailed `false` is a
        // conservative answer; caching it could give wrong answers in
        // another stack context within the same top-level call.
        subtype_cache_subtree_poisoned_set(true);
        return false;
      }
    }

    int matched = type_assume_enter_indexed(TYPE_ASSUME_SUBTYPE, sub, super);
    if(matched >= 0)
    {
      // Cycle base case. Record the matched stack index as a cycle
      // hit so the caller's classification can see how shallow this
      // cycle reaches.
      if(matched < subtype_cache_min_match_idx_get())
        subtype_cache_min_match_idx_set(matched);
      return true;
    }
    entered = true;
  }

  // Save the caller's accumulator state and run the impl with a fresh
  // baseline. The accumulator state the impl finishes with is this
  // frame's own (my_min, my_poisoned), used below for classification.
  int saved_min = subtype_cache_min_match_idx_get();
  bool saved_poisoned = subtype_cache_subtree_poisoned_get();
  subtype_cache_min_match_idx_set(INT_MAX);
  subtype_cache_subtree_poisoned_set(false);

  bool result = is_x_sub_x_impl(sub, super, check_cap, errorf, opt);

  if(entered)
    type_assume_leave(TYPE_ASSUME_SUBTYPE);

  int my_min = subtype_cache_min_match_idx_get();
  bool my_poisoned = subtype_cache_subtree_poisoned_get();

  // Categorize and cache. Errorf-bearing calls skip insertion (same
  // reason as the lookup bypass above). Poisoned subtrees skip
  // insertion (the divergence-guard bail is conservative, not a real
  // subtype refutation). Shallow depths skip insertion (same reason
  // as the lookup bypass). Intermediate min_match_idx (in the open
  // range (0, my_depth)) is intentionally not cached: the entry would
  // depend on an intermediate assumption with no clean invalidation
  // hook. SCC reach-pass workloads collapse entirely to
  // {INT_MAX, 0, >= my_depth}; the intermediate case matters only for
  // nested-top-level scenarios and is parked.
  if((errorf == NULL) && !my_poisoned && (my_depth >= 8))
  {
    if((my_min == INT_MAX) || (my_min >= (int)my_depth))
    {
      subtype_cache_insert(sub, super, cache_mode, result,
        CACHE_UNCONDITIONAL);
    }
    else if(my_min == 0)
    {
      subtype_cache_insert(sub, super, cache_mode, result,
        CACHE_DEPENDS_ON_TOP_LEVEL);
    }
  }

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
      return false;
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

      ast_t* members = ast_childidx(def, 4);

      if(ast_childcount(members) != 0)
        return false;

      return true;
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
