#include "ffi.h"
#include "lambda.h"
#include "control.h"
#include "reference.h"
#include "literal.h"
#include "../type/subtype.h"
#include "../type/typealias.h"
#include "../pkg/ifdef.h"
#include "../pass/expr.h"
#include "../type/alias.h"
#include "../type/guard.h"
#include "../type/lookup.h"
#include "../type/reify.h"
#include "../type/typeparam.h"
#include "../type/union_fold.h"
#include "../type/viewpoint.h"
#include "call.h"
#include "ponyassert.h"
#include <string.h>

static bool ffi_void_star_arg(ast_t* arg_type, pass_opt_t* opt)
{
  switch(ast_id(arg_type))
  {
    case TK_ARROW:
      return ffi_void_star_arg(ast_childidx(arg_type, 1), opt);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(arg_type);

      if(unfolded == NULL)
        return false;

      bool r = ffi_void_star_arg(unfolded, opt);
      ast_free_unattached(unfolded);
      return r;
    }

    case TK_TYPEPARAMREF:
    {
      ast_t* upper = typeparam_upper(arg_type, opt);

      if(upper == NULL)
        return false;

      bool r = ffi_void_star_arg(upper, opt);
      ast_free_unattached(upper);
      return r;
    }

    case TK_ISECTTYPE:
      // A value fits each member, so one that is an address is enough.
      for(ast_t* c = ast_child(arg_type); c != NULL; c = ast_sibling(c))
      {
        if(ffi_void_star_arg(c, opt))
          return true;
      }

      return false;

    default:
      return is_pointer(arg_type) || is_nullable_pointer(arg_type);
  }
}

guard_rel_t ffi_void_star_param(ast_t* param_type, ast_t* arg_type, ast_t* arg,
  pass_opt_t* opt)
{
  pony_assert(param_type != NULL);
  pony_assert(arg_type != NULL);

  if(ast_id(param_type) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(param_type);

    if(unfolded == NULL)
      return GUARD_REL_NO;

    guard_rel_t r = ffi_void_star_param(unfolded, arg_type, arg, opt);
    ast_free_unattached(unfolded);
    return r;
  }

  if(!is_pointer(param_type))
    return GUARD_REL_NO;

  ast_t* type_args = ast_childidx(param_type, 2);

  if((ast_childcount(type_args) != 1) ||
    !each_member_is(ast_child(type_args), is_none))
    return GUARD_REL_NO;

  ast_t* value = fold_as_value(arg_type, NULL, opt);
  bool pointer = ffi_void_star_arg(value, opt);

  if(value != arg_type)
    ast_free_unattached(value);

  if(pointer)
    return GUARD_REL_YES;

  // `param_type` can be a copy that isn't in the program. The definition of
  // Pointer is in the same package as USize.
  ast_t* usize = type_builtin(opt, (ast_t*)ast_data(param_type), "USize");

  if(usize == NULL)
    return GUARD_REL_NO;

  guard_rel_t result = satisfies_ignore_cap(arg_type, usize, arg, opt);
  ast_free_unattached(usize);
  return result;
}

// Whether `type` names a private type of another package, which a program can't
// write here.
static bool names_private_type(pass_opt_t* opt, ast_t* type)
{
  if((ast_id(type) == TK_NOMINAL) || (ast_id(type) == TK_TYPEALIASREF))
  {
    ast_t* def = (ast_t*)ast_data(type);

    if(!lookup_check_private_type(opt, NULL, def, ast_name(ast_child(def)),
      false))
      return true;
  }

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    if(names_private_type(opt, child))
      return true;
  }

  return false;
}

// Adds a note if the type of r in `addressof r.m` views through `this`, a local
// can have the type that the method sees, and the function pointer from that
// local fits `p_type`. Also adds it if `p_type` is a Pointer. The parameter
// then needs a bare lambda type, and one in a `use` can't name `this`.
static void addressof_this_note(pass_opt_t* opt, errorframe_t* frame,
  ast_t* arg, ast_t* a_type, ast_t* p_type)
{
  ast_t* expr = unwrap_single_seq_expr(arg);

  if(ast_id(expr) != TK_ADDRESS)
    return;

  ast_t* ref = ast_child(expr);

  if((ast_id(ref) != TK_FUNREF) && (ast_id(ref) != TK_BEREF))
    return;

  ast_t* unqualified = method_ref_unqualified(ref);
  ast_t* receiver_type = ast_type(ast_child(unqualified));

  // A local can't change a `this->` in the method's type arguments.
  if(!type_contains_thistype(receiver_type) || ((unqualified != ref) &&
    type_contains_thistype(ast_childidx(ref, 1))))
    return;

  ast_t* a_seen = viewpoint_this_as_receiver(a_type, opt);
  ast_t* r_seen = viewpoint_this_as_receiver(receiver_type, opt);
  ast_t* r_alias = alias(receiver_type, opt);

  if((is_pointer(p_type) || is_subtype(a_seen, p_type, NULL, opt)) &&
    is_subtype(r_alias, r_seen, NULL, opt))
  {
    if(!type_contains_any_this(r_seen) && !names_private_type(opt, r_seen))
      ast_error_frame(frame, arg, "the receiver is viewed through 'this': "
        "assign it to a local of type %s and take the address through the "
        "local", ast_print_type(r_seen, opt->strtab));
  }

  ast_free_unattached(r_alias);
  ast_free_unattached(r_seen);
  ast_free_unattached(a_seen);
}

bool ffi_type_ok(errorframe_t* frame, ast_t* at, ast_t* type,
  const char* tuple_error, pass_opt_t* opt)
{
  bool is_tuple = false;

  switch(ast_id(type))
  {
    case TK_TUPLETYPE:
      is_tuple = true;
      break;

    case TK_ARROW:
    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = viewpoint_or_alias_open(type, opt);

      if(unfolded == NULL)
        return true;

      bool r = ffi_type_ok(frame, at, unfolded, tuple_error, opt);
      ast_free_unattached(unfolded);
      return r;
    }

    case TK_UNIONTYPE:
    {
      if(!is_type_closed(type, opt))
        return true;

      if(type_storage_undecided(type, opt))
      {
        type_storage_undecided_error(frame, at, type, opt);
        return false;
      }

      ast_t* stored = type_with_storage(type, opt);
      is_tuple = (stored != NULL) && (ast_id(stored) == TK_TUPLETYPE);
      ast_free_unattached(stored);
      break;
    }

    default: {}
  }

  if(is_tuple)
    ast_error_frame(frame, at, "%s", tuple_error);

  return !is_tuple;
}

static bool report_ffi_type_ok(pass_opt_t* opt, ast_t* at, ast_t* type,
  const char* tuple_error)
{
  errorframe_t frame = NULL;

  if(ffi_type_ok(&frame, at, type, tuple_error, opt))
    return true;

  errorframe_report(&frame, opt->check.errors);
  return false;
}

static bool declared_ffi(pass_opt_t* opt, ast_t* call, ast_t* decl)
{
  pony_assert(call != NULL);
  pony_assert(decl != NULL);
  pony_assert(ast_id(decl) == TK_FFIDECL);

  AST_GET_CHILDREN(call, call_name, call_ret_typeargs, args, named_args, call_error);
  AST_GET_CHILDREN(decl, decl_name, decl_ret_typeargs, params, named_params,
    decl_error);

  static const char* const arg_tuple_error =
    "cannot pass tuples as FFI arguments";
  static const char* const ret_tuple_error =
    "an FFI function cannot return a tuple";

  // Check args vs params
  ast_t* param = ast_child(params);
  ast_t* arg = ast_child(args);

  while((arg != NULL) && (param != NULL) && ast_id(param) != TK_ELLIPSIS)
  {
    ast_t* p_type = ast_childidx(param, 1);

    if(!coerce_literals(&arg, p_type, opt))
      return false;

    if(jumps_away_no_value(opt, arg, "an argument"))
      return false;

    ast_t* arg_type = ast_type(arg);

    if(is_typecheck_error(arg_type))
      return false;

    if(!report_ffi_type_ok(opt, arg, arg_type, arg_tuple_error) ||
      !report_ffi_type_ok(opt, arg, p_type, arg_tuple_error))
      return false;

    // As for any other call, a value that nothing else refers to, such as a new
    // object, can go to a parameter with a weaker capability.
    ast_t* target = consume_type(p_type, TK_NONE, false, NULL, opt);
    ast_t* a_type = arg_type;
    bool consumed_target = (target != NULL);

    // An FFI declaration can have a type that can't be consumed, such as a
    // union with an `iso^` in it.
    if(target == NULL)
    {
      target = p_type;
      a_type = alias(arg_type, opt);
    }

    // If a branch of an iftype got its type from the parameter, the argument
    // has no type of its own to check. Check each branch instead.
    bool no_own_type = iftype_used_declared_target(arg);
    errorframe_t info = NULL;
    guard_rel_t address = no_own_type ? GUARD_REL_NO :
      ffi_void_star_param(p_type, a_type, arg, opt);
    bool fits = !no_own_type && ((address == GUARD_REL_YES) ||
      is_subtype(a_type, target, &info, opt));

    bool a_type_is_args = (a_type == arg_type);

    if(!fits && assume_complete_this(opt, arg))
    {
      errorframe_discard(&info);

      // assume_complete_this freed the old type of `arg`.
      if(!a_type_is_args)
        ast_free_unattached(a_type);

      a_type = ast_type(arg);
      fits = is_subtype(a_type, target, &info, opt);
    }

    if(!fits && consumed_target)
    {
      fits = control_retype_to_fit(opt, arg, target, CONTROL_FIT_FFI, &info);

      if(fits)
        a_type = ast_type(arg);
    }

    if(!fits && !no_own_type)
      fits = value_fits_by_constraints(opt, arg, a_type, target, &info);

    if(!fits)
    {
      errorframe_t frame = NULL;
      ast_error_frame(&frame, arg, "argument not assignable to parameter");

      // At least a part of this type is the parameter's, not the argument's.
      if(!no_own_type)
        ast_error_frame(&frame, arg, "argument type is %s",
                        ast_print_type(a_type, opt->strtab));

      ast_error_frame(&frame, param, "parameter type requires %s",
                      ast_print_type(target, opt->strtab));

      if(address == GUARD_REL_INDETERMINATE)
        add_undecided_value_note(opt, &frame, arg, a_type, "USize");

      final_tag_note(opt, &frame, arg);
      addressof_this_note(opt, &frame, arg, a_type, target);

      // The check of an iftype adds the note to its branches.
      ast_t* consumed = (iftype_of_value(arg) == NULL) ?
        consumed_value_type(opt, arg, NULL) : NULL;
      ast_t* passed = ((consumed != NULL) && !consumed_target) ?
        alias(consumed, opt) : consumed;

      if((passed != NULL) && value_fits_type(opt, arg, passed, target, NULL))
        ast_error_frame(&info, arg, EPHEMERAL_CAP_HINT);

      if(passed != consumed)
        ast_free_unattached(passed);

      ast_free_unattached(consumed);
      add_maybe_consumed_notes(opt, &frame, &info, arg);
      errorframe_append(&frame, &info);
      value_ref_change_note(opt, &frame, arg, a_type, target);
      errorframe_report(&frame, opt->check.errors);
    }

    ast_free_unattached(target);
    ast_free_unattached(a_type);

    if(!fits)
      return false;

    arg = ast_sibling(arg);
    param = ast_sibling(param);
  }

  if(arg != NULL && param == NULL)
  {
    ast_error(opt->check.errors, arg, "too many arguments");
    return false;
  }

  if(param != NULL && ast_id(param) != TK_ELLIPSIS)
  {
    ast_error(opt->check.errors, named_args, "too few arguments");
    return false;
  }

  for(; arg != NULL; arg = ast_sibling(arg))
  {
    if(jumps_away_no_value(opt, arg, "an argument"))
      return false;

    if(!coerce_literals_no_target(&arg, opt))
      return false;

    ast_t* a_type = ast_type(arg);

    if((a_type != NULL) && is_type_literal(a_type))
    {
      literal_report_no_type(arg,
        "Cannot pass number literals as unchecked FFI arguments", opt);
      return false;
    }

    if((a_type != NULL) &&
      !report_ffi_type_ok(opt, arg, a_type, arg_tuple_error))
      return false;
  }

  // Check return types
  ast_t* call_ret_type = ast_child(call_ret_typeargs);
  ast_t* decl_ret_type = ast_child(decl_ret_typeargs);

  const char* f_name = ast_name(decl_name) + 1;
  bool intrinsic = !strncmp(f_name, "llvm.", 5) ||
    !strncmp(f_name, "internal.", 9);

  if(!intrinsic &&
    !report_ffi_type_ok(opt, decl_ret_type, decl_ret_type, ret_tuple_error))
    return false;

  // The return type at the call site might be different from declaration
  if(!intrinsic && (call_ret_type != NULL) &&
    !report_ffi_type_ok(opt, call_ret_type, call_ret_type, ret_tuple_error))
    return false;

  // Return types at the call site completely override any types
  // found at the declaration
  ast_t* ret_type;
  if(call_ret_type != NULL)
    ret_type = call_ret_type;
  else
    ret_type = decl_ret_type;

  // Store the declaration so that codegen can generate a non-variadic
  // signature for the FFI call.
  ast_setdata(call, decl);
  ast_settype(call, ret_type);
  return true;
}

static bool check_noalloc_ffi(pass_opt_t* opt, ast_t* ast)
{
  if(!in_noalloc_code(opt, ast))
    return true;

  ast_error(opt->check.errors, ast,
    "a 'noalloc' method cannot contain an FFI call");
  return false;
}

bool expr_ffi(pass_opt_t* opt, ast_t* ast)
{
  AST_GET_CHILDREN(ast, name, return_typeargs, args, namedargs, question);
  pony_assert(name != NULL);

  if(!check_noalloc_ffi(opt, ast))
    return false;

  ast_t* decl;
  if(!ffi_get_decl(&opt->check, ast, &decl, opt))
    return false;

  if(decl == NULL)
  {
    ast_error(opt->check.errors, ast_child(ast),
      "An FFI call needs a declaration");
    return false;
  }

  return declared_ffi(opt, ast, decl);
}
