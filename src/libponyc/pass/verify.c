#include "verify.h"
#include "refer.h"
#include "traits.h"
#include "../type/assemble.h"
#include "../type/cap.h"
#include "../type/compattype.h"
#include "../type/guard.h"
#include "../type/typealias.h"
#include "../type/typeparam.h"
#include "../verify/verify_call.h"
#include "../verify/verify_control.h"
#include "../expr/control.h"
#include "../verify/fun.h"
#include "../verify/type.h"
#include "expr.h"
#include "../ast/ast.h"
#include "ponyassert.h"
#include <string.h>


// Only a constructor can assign `field`, a `let` or `embed` field of `this`.
static bool verify_field_assigned_in_constructor(pass_opt_t* opt, ast_t* field)
{
  if(ast_id(opt->check.frame->method) == TK_NEW)
    return true;

  ast_t* id = ast_childidx(field, 1);
  ast_error(opt->check.errors, id,
    "can't assign to %s field '%s' outside a constructor",
    (ast_id(field) == TK_EMBEDREF) ? "embed" : "let", ast_name(id));
  return false;
}

static bool verify_assign_lvalue(pass_opt_t* opt, ast_t* ast)
{
  switch(ast_id(ast))
  {
    case TK_FLETREF:
    {
      AST_GET_CHILDREN(ast, left, right);

      if(ast_id(left) != TK_THIS)
      {
        ast_error(opt->check.errors, ast, "can't reassign to a let field");
        return false;
      }

      return verify_field_assigned_in_constructor(opt, ast);
    }

    case TK_EMBEDREF:
    {
      AST_GET_CHILDREN(ast, left, right);

      if(ast_id(left) != TK_THIS)
      {
        ast_error(opt->check.errors, ast, "can't assign to an embed field");
        return false;
      }

      return verify_field_assigned_in_constructor(opt, ast);
    }

    case TK_TUPLEELEMREF:
    {
      ast_error(opt->check.errors, ast,
        "can't assign to an element of a tuple");
      return false;
    }

    case TK_TUPLE:
    {
      // Verify every lvalue in the tuple.
      ast_t* child = ast_child(ast);
      bool ok = true;

      while(child != NULL)
      {
        if(!verify_assign_lvalue(opt, child))
          ok = false;

        child = ast_sibling(child);
      }

      return ok;
    }

    case TK_SEQ:
    {
      // This is used because the elements of a tuple are sequences,
      // each sequence containing a single child.
      ast_t* child = ast_child(ast);
      pony_assert(ast_sibling(child) == NULL);

      return verify_assign_lvalue(opt, child);
    }

    default: {}
  }

  return true;
}

// The value of an assignment is what its targets had before. `target` or an
// element of it can't be a declaration if that value is used.
static bool verify_no_declared_target(pass_opt_t* opt, ast_t* target)
{
  switch(ast_id(target))
  {
    case TK_SEQ:
    {
      ast_t* child = ast_child(target);
      pony_assert(ast_sibling(child) == NULL);

      return verify_no_declared_target(opt, child);
    }

    case TK_TUPLE:
    {
      bool ok = true;

      for(ast_t* child = ast_child(target); child != NULL;
        child = ast_sibling(child))
      {
        if(!verify_no_declared_target(opt, child))
          ok = false;
      }

      return ok;
    }

    case TK_VAR:
    case TK_LET:
    {
      ast_t* id = ast_child(target);
      errorframe_t frame = NULL;
      ast_error_frame(&frame, id,
        "the left side is undefined but its value is used");
      ast_error_frame(&frame, target,
        "the previous value of '%s' is used because you are trying to use the "
        "resulting value of this %s declaration", ast_name(id),
        (ast_id(target) == TK_VAR) ? "var" : "let");
      errorframe_report(&frame, opt->check.errors);
      return false;
    }

    default:
      return true;
  }
}

// Sets this node's error and send flags before any check that can fail.
// When pass_verify (pass/verify.c) only records flags, it discards a failed
// check's error and goes on, and code generation reads the flags.
static bool verify_assign(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_ASSIGN);
  ast_inheritflags(ast);
  bool ok = verify_assign_lvalue(opt, ast_child(ast));

  if(is_result_needed(ast, opt) &&
    !verify_no_declared_target(opt, ast_child(ast)))
    ok = false;

  return ok;
}

// Whether `ref`, a reference to a local, is the receiver of a constructor call,
// and only names the type to construct.
static bool names_constructed_type(ast_t* ref, pass_opt_t* opt)
{
  ast_t* parent = ast_parent(ref);
  return ((ast_id(parent) == TK_NEWREF) || (ast_id(parent) == TK_NEWBEREF)) &&
    refer_def_names_constructor((ast_t*)ast_data(ref), ast_sibling(ref), opt);
}

static bool verify_local_ref(pass_opt_t* opt, ast_t* ast)
{
  if(!refer_in_own_initialiser(ast) || names_constructed_type(ast, opt))
    return true;

  ast_error(opt->check.errors, ast,
    "can't use '%s' inside its own initialiser", ast_name(ast_child(ast)));
  return false;
}

static ast_t* concrete_nominal_def(ast_t* type, ast_t** to_free);

// Whether the call constructs a new object or actor. A primitive's
// constructor returns the one instance, so it is not creating anything.
// A Pointer or NullablePointer constructor returns an address and creates no
// object, and identity on those types compares addresses, so the comparison
// can be true.
// The entity comes from the call's type through concrete_nominal_def,
// not from the callee's receiver, which may be a value, a wrapper
// carrying type arguments, or a type reference to an alias or a type
// parameter.
static bool is_creating_object(ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_CALL);

  // Only constructor calls are relevant. Any other call's type is the
  // method's return type, which could also be a class.
  ast_t* callee = ast_child(ast);
  if((ast_id(callee) != TK_NEWREF) && (ast_id(callee) != TK_NEWBEREF))
    return false;

  ast_t* to_free;
  ast_t* def = concrete_nominal_def(ast_type(ast), &to_free);

  // When the type does not resolve to a single entity (e.g. a type
  // parameter), treat it as creating an object: the constraint does not
  // determine whether the argument is a primitive.
  bool creating = true;

  if(def != NULL)
  {
    // A type outside builtin can't have either of these names, so the name
    // alone identifies the two types.
    const char* name = ast_name(ast_child(def));
    creating = (ast_id(def) != TK_PRIMITIVE) &&
      (strcmp(name, "Pointer") != 0) &&
      (strcmp(name, "NullablePointer") != 0);
  }

  if(to_free != NULL)
    ast_free_unattached(to_free);

  return creating;
}

static bool verify_is_comparand(pass_opt_t* opt, ast_t* ast)
{
  ast_t* type;
  switch(ast_id(ast))
  {
    case TK_SEQ:
      type = ast_child(ast);
      while(type != NULL)
      {
        if(ast_sibling(type) == NULL)
          return verify_is_comparand(opt, type);
        type = ast_sibling(type);
      }
      return true;
    case TK_TUPLE:
      type = ast_child(ast);
      while(type != NULL)
      {
        if (!verify_is_comparand(opt, type))
          return false;
        type = ast_sibling(type);
      }
      return true;
    case TK_CALL:
      if(is_creating_object(ast))
      {
        ast_error(opt->check.errors, ast, "identity comparison with a new object"
        " will always be false");
        return false;
      }
      return true;
    default:
      return true;
  }
}

// If `type` resolves to a singular concrete nominal entity (TK_CLASS, TK_ACTOR,
// TK_PRIMITIVE, or TK_STRUCT), returns the entity definition pointer. Returns
// NULL for anything else (unions, intersections, tuples, type parameters,
// this-types, trait/interface nominals, or unresolvable aliases).
//
// Unwraps TK_TYPEALIASREF and TK_ARROW transitively. If an unfolded alias is
// allocated, it is written to *to_free so the caller can release it with
// ast_free_unattached after using the returned pointer.
static ast_t* concrete_nominal_def(ast_t* type, ast_t** to_free)
{
  *to_free = NULL;

  while(type != NULL)
  {
    switch(ast_id(type))
    {
      case TK_TYPEALIASREF:
      {
        ast_t* unfolded = typealias_unfold(type);
        if(unfolded == NULL)
          return NULL;
        if(*to_free != NULL)
          ast_free_unattached(*to_free);
        *to_free = unfolded;
        type = unfolded;
        continue;
      }

      case TK_ARROW:
        type = ast_childidx(type, 1);
        continue;

      case TK_NOMINAL:
      {
        ast_t* def = (ast_t*)ast_data(type);
        if(def == NULL)
          return NULL;

        switch(ast_id(def))
        {
          case TK_CLASS:
          case TK_ACTOR:
          case TK_PRIMITIVE:
          case TK_STRUCT:
            return def;

          default:
            return NULL;
        }
      }

      default:
        return NULL;
    }
  }

  return NULL;
}

// Identity comparison between two distinct concrete entity types can never be
// true: a value of class C is never the same object as a value of class D, and
// likewise for any pair drawn from {class, actor, primitive, struct}. Reject
// such comparisons at compile time.
//
// Scope is deliberately narrow:
//  - Only fires when both operand types reduce to a single TK_NOMINAL bound
//    to a concrete entity definition.
//  - Distinct reifications of the same generic class (Array[U64] vs
//    Array[U32]) share a root entity definition pointer and are NOT flagged.
//  - Unions, intersections, tuples, type parameters, and trait/interface
//    operands are skipped to avoid "action at a distance" — a future code
//    change to a structural type set could legitimately make today's
//    comparison meaningful.
static bool verify_not_disjoint_concrete(pass_opt_t* opt, ast_t* ast,
  ast_t* left, ast_t* right)
{
  ast_t* l_type = ast_type(left);
  ast_t* r_type = ast_type(right);

  pony_assert(l_type != NULL);
  pony_assert(r_type != NULL);

  // Defensive early-return in release builds where pony_assert elides.
  if((l_type == NULL) || (r_type == NULL))
    return true;

  ast_t* l_free = NULL;
  ast_t* r_free = NULL;
  ast_t* l_def = concrete_nominal_def(l_type, &l_free);
  ast_t* r_def = concrete_nominal_def(r_type, &r_free);

  bool ok = true;

  if((l_def != NULL) && (r_def != NULL) && (l_def != r_def))
  {
    ast_error(opt->check.errors, ast,
      "identity comparison between disjoint concrete types %s and %s will"
      " always be false",
      ast_print_type(l_type, opt->strtab), ast_print_type(r_type, opt->strtab));
    ok = false;
  }

  if(l_free != NULL)
    ast_free_unattached(l_free);
  if(r_free != NULL)
    ast_free_unattached(r_free);

  return ok;
}

// Sets this node's error and send flags before any check that can fail.
// When pass_verify (pass/verify.c) only records flags, it discards a failed
// check's error and goes on, and code generation reads the flags.
static bool verify_is(pass_opt_t* opt, ast_t* ast)
{
  pony_assert((ast_id(ast) == TK_IS) || (ast_id(ast) == TK_ISNT));
  AST_GET_CHILDREN(ast, left, right);
  ast_inheritflags(ast);

  // verify_is_comparand uses && short-circuit: if `right` triggers the
  // "identity comparison with a new object" error, `left` is not checked,
  // and verify_not_disjoint_concrete below is not reached. This avoids
  // double-reporting on a single expression. Do not split or reorder these
  // calls without preserving that property.
  if(!(verify_is_comparand(opt, right) && verify_is_comparand(opt, left)))
    return false;

  return verify_not_disjoint_concrete(opt, ast, left, right);
}

// Visit `astp` to record on each expression whether it can raise an error or
// send a message, reporting nothing: its errors belong to the code it was
// checked as, where it is written.
static void verify_recording_flags(ast_t** astp, pass_opt_t* options)
{
  errors_t* errors = options->check.errors;
  bool flags_only = options->verify_flags_only;
  options->check.errors = errors_alloc();
  options->verify_flags_only = true;
  ast_visit(astp, pass_pre_verify, pass_verify, options, PASS_VERIFY);
  options->verify_flags_only = flags_only;
  errors_free(options->check.errors);
  options->check.errors = errors;
}

ast_result_t pass_pre_verify(ast_t** astp, pass_opt_t* options)
{
  if(ast_id(*astp) == TK_ARGORDER)
    return AST_IGNORE;

  // A provided method was checked in the trait it is written in. Only
  // the checks that depend on the type providing it report here, and their
  // errors note the method's provider. They don't fail this visit: ast_passes
  // stops after verify when the error count has grown.
  if(is_provided_method(*astp, options))
  {
    hold_provided_errors(options);
    verify_special_methods(options, *astp);
    release_provided_errors(options->check.frame->type, *astp, options);

    // Verify also records on each expression of the body whether it can
    // raise an error or send a message, which the finaliser pass and code
    // generation read. Record that for this copy, and report nothing: its
    // errors are the trait's, reported where the body is written.
    ast_t* body = ast_childidx(*astp, 7);
    verify_recording_flags(&body, options);

    // The same goes for its default arguments, which run with this type.
    for(ast_t* p = ast_child(ast_childidx(*astp, 3)); p != NULL;
      p = ast_sibling(p))
    {
      ast_t* def_arg = ast_childidx(p, 2);

      if(ast_id(def_arg) != TK_NONE)
        verify_recording_flags(&def_arg, options);
    }

    return AST_IGNORE;
  }

  // A default argument copied into a call was verified where it is written.
  // Errors found with the call's types are not errors of the default.
  if(!options->verify_flags_only && (ast_id(*astp) == TK_SEQ) &&
    ast_has_annotation(*astp, COPIED_DEFAULT_ANNOTATION, options->strtab))
  {
    verify_recording_flags(astp, options);
    return AST_IGNORE;
  }

  // In a provided body or a copied default, type arguments can decide which
  // branch of an iftype runs. Then the flags record only what that branch can
  // do.
  if(options->verify_flags_only && (ast_id(*astp) == TK_IFTYPE_SET))
  {
    AST_GET_CHILDREN(*astp, left_control, right);
    iftype_eval_t eval = guard_eval_iftype(left_control, options);

    if((eval == IFTYPE_TRUE) || (eval == IFTYPE_FALSE))
    {
      ast_t* visited = (eval == IFTYPE_TRUE) ? left_control : right;
      ast_visit(&visited, pass_pre_verify, pass_verify, options, PASS_VERIFY);
      ast_inheritflags(*astp);
      return AST_IGNORE;
    }
  }

  return AST_OK;
}

ast_result_t pass_verify(ast_t** astp, pass_opt_t* options)
{
  ast_t* ast = *astp;
  bool r = true;

#ifndef PONY_NDEBUG
  // A copy that verify only records flags for, such as a default argument
  // copied into a call, is checked where it is written.
  if(!options->verify_flags_only)
    typeparam_check_narrowings_in_scope(ast, options);
#endif

  // Each case records whether the node can raise an error or send a message
  // before any check that can fail: verify_assign, verify_is, verify_try and
  // the verify_*_call functions say so where they set the flags. When verify
  // only records flags (verify_flags_only), a failed check's error is
  // discarded and the walk goes on, and the flags must still be there.

  switch(ast_id(ast))
  {
    case TK_STRUCT:       r = verify_struct(options, ast); break;
    case TK_ASSIGN:       r = verify_assign(options, ast); break;
    case TK_VARREF:
    case TK_LETREF:       r = verify_local_ref(options, ast); break;
    case TK_INTERFACE:    r = verify_interface(options, ast); break;
    case TK_FUN:
    case TK_NEW:
    case TK_BE:           r = verify_fun(options, ast); break;
    case TK_METHODGROUP:  r = verify_methodgroup(options, ast); break;
    case TK_FUNREF:
    case TK_FUNCHAIN:
    case TK_NEWREF:       r = verify_function_call(options, ast); break;
    case TK_BEREF:
    case TK_BECHAIN:
    case TK_NEWBEREF:     r = verify_behaviour_call(options, ast); break;
    case TK_FFICALL:      r = verify_ffi_call(options, ast); break;
    case TK_CALL:
                          ast_inheritflags(ast);
                          r = verify_shift_count(options, ast);
                          break;
    case TK_PARAM:        r = verify_param(options, ast); break;
    case TK_FVAR:
    case TK_FLET:
    case TK_EMBED:        r = verify_field(options, ast); break;
    case TK_VAR:
    case TK_LET:          r = verify_local(options, ast); break;
    case TK_NOMINAL:
    case TK_TYPEALIASREF: r = verify_lambda_type_params(options, ast); break;
    case TK_TRY:
    case TK_TRY_NO_CHECK: r = verify_try(options, ast); break;
    case TK_DISPOSING_BLOCK:
                          r = verify_disposing_block(ast); break;
    case TK_REPEAT:       verify_repeat(ast); break;
    case TK_CASE:         verify_case(options, ast); break;
    case TK_IFTYPE_SET:
                          ast_inheritflags(ast);
                          // Mark might-send so pass_finalisers still inspects
                          // indeterminate iftypes whose branches do not send.
                          ast_setmightsend(ast);
                          break;
    case TK_ERROR:        ast_seterror(ast); break;
    case TK_IS:
    case TK_ISNT:         r = verify_is(options, ast); break;

    default:              ast_inheritflags(ast); break;
  }

  if(!r)
  {
    pony_assert(errors_get_count(options->check.errors) > 0);
    return AST_ERROR;
  }

  return AST_OK;
}
