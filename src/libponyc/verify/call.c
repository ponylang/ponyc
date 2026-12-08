#include "call.h"
#include "../ast/id.h"
#include "../pkg/package.h"
#include "../type/lookup.h"
#include "../pass/traits.h"
#include "../expr/call.h"
#include "ponyassert.h"


// The call that a method reference `ast` is called by, with the reference's
// receiver and method name. Returns NULL when another node checks the call,
// or when the reference isn't called.
static ast_t* method_ref_call(ast_t* ast, ast_t** receiver, ast_t** method)
{
  // When a method is qualified with type arguments (e.g. `f1[U32](42)`),
  // the qualification wraps the original reference in another node of the
  // same kind. The outer node performs the check by unwrapping its receiver
  // below, so skip this inner node to avoid emitting the same error twice.
  ast_t* parent = ast_parent(ast);
  if((parent != NULL) && (ast_id(parent) == ast_id(ast)) &&
    (ast_child(parent) == ast))
    return NULL;

  *receiver = ast_child(ast);
  *method = ast_sibling(*receiver);

  // Receiver might be wrapped in another reference of the same kind if the
  // method had type parameters for qualification.
  if(ast_id(*receiver) == ast_id(ast))
  {
    *method = ast_childidx(*receiver, 1);
    *receiver = ast_child(*receiver);
  }

  // Look up the TK_CALL parent (or grandparent).
  ast_t* call = ast_parent(ast);
  if(ast_id(call) == TK_ADDRESS) // for bare method references.
    return NULL;
  if(ast_id(call) != TK_CALL)
    call = ast_parent(call);
  pony_assert(ast_id(call) == TK_CALL);
  pony_assert(ast_id(ast_childidx(call, 3)) == TK_QUESTION ||
    ast_id(ast_childidx(call, 3)) == TK_NONE ||
    ast_id(ast_childidx(call, 3)) == TK_DONTCARE);

  return call;
}

// A receiver with a hygienic id marks a sugared call. sugar_for calls
// `next()` with `?`, so a sugared call may mark a method that can't raise an
// error.
static bool is_sugared_receiver(ast_t* receiver)
{
  return (ast_child(receiver) != NULL) &&
    (ast_id(ast_child(receiver)) == TK_ID) &&
    is_name_internal_test(ast_name(ast_child(receiver)));
}

static bool check_partial_function_call(pass_opt_t* opt, ast_t* ast)
{
  pony_assert((ast_id(ast) == TK_FUNREF) || (ast_id(ast) == TK_FUNCHAIN) ||
    (ast_id(ast) == TK_NEWREF));

  ast_t* receiver;
  ast_t* method;
  ast_t* call = method_ref_call(ast, &receiver, &method);

  if(call == NULL)
    return true;

  ast_t* call_error = ast_childidx(call, 3);

  // Look up the original method definition for this method call.
  deferred_reification_t* method_def = lookup_try(opt, receiver, ast_type(receiver),
    ast_name(method), true); // allow private types

  if(method_def == NULL)
  {
    ast_error(opt->check.errors, ast,
      "internal error: the method '%s' called here does not resolve on its "
      "receiver", ast_name(method));
    return false;
  }

  ast_t* method_ast = method_def->ast;
  deferred_reify_free(method_def);

  pony_assert(ast_id(method_ast) == TK_FUN || ast_id(method_ast) == TK_BE ||
    ast_id(method_ast) == TK_NEW);

  bool sugared = is_sugared_receiver(receiver);

  // Verify that the call partiality matches that of the method.
  bool r = true;
  ast_t* method_error = ast_childidx(method_ast, 6);
  if(ast_id(method_error) == TK_QUESTION)
  {
    ast_seterror(ast);

    if(ast_id(call_error) != TK_QUESTION) {
      // sugar_for calls `has_next()` without `?`, so a partial `has_next` is
      // still an error.
      if(sugared && (ast_name(method) == stringtab(opt->strtab, "has_next")))
        ast_error(opt->check.errors, call,
          "a for loop calls has_next() without a question mark, " \
          "so has_next can't be partial");
      else
        ast_error(opt->check.errors, call_error,
          "call is not partial but the method is - " \
          "a question mark is required after this call");

      ast_error_continue(opt->check.errors, method_error,
        "method is here");
      r = false;
    }
  } else {
    if((ast_id(call_error) == TK_QUESTION) && !sugared) {
      ast_error(opt->check.errors, call_error,
        "call is partial but the method is not - " \
        "this question mark should be removed");
      ast_error_continue(opt->check.errors, method_error,
        "method is here");
      r = false;
    }
  }

  return r;
}

// Sets this node's error and send flags before any check that can fail.
// When pass_verify (pass/verify.c) only records flags, it discards a failed
// check's error and goes on, and code generation reads the flags.
bool verify_function_call(pass_opt_t* opt, ast_t* ast)
{
  pony_assert((ast_id(ast) == TK_FUNREF) || (ast_id(ast) == TK_FUNCHAIN) ||
    (ast_id(ast) == TK_NEWREF));

  ast_inheritflags(ast);
  ast_setmightsend(ast);

  if(!check_partial_function_call(opt, ast))
    return false;

  return true;
}

// Sets this node's error and send flags before any check that can fail.
// When pass_verify (pass/verify.c) only records flags, it discards a failed
// check's error and goes on, and code generation reads the flags.
bool verify_behaviour_call(pass_opt_t* opt, ast_t* ast)
{
  pony_assert((ast_id(ast) == TK_BEREF) || (ast_id(ast) == TK_BECHAIN) ||
    (ast_id(ast) == TK_NEWBEREF));

  ast_inheritflags(ast);
  ast_setsend(ast);

  // A behaviour or actor constructor can't be partial, because the caller
  // doesn't wait for it to finish.
  ast_t* receiver;
  ast_t* method;
  ast_t* call = method_ref_call(ast, &receiver, &method);

  if(call == NULL)
    return true;

  ast_t* call_error = ast_childidx(call, 3);

  if((ast_id(call_error) == TK_QUESTION) && !is_sugared_receiver(receiver))
  {
    ast_error(opt->check.errors, call_error,
      "call is partial but the method is not - " \
      "this question mark should be removed");
    return false;
  }

  return true;
}

// Sets this node's error and send flags before any check that can fail.
// When pass_verify (pass/verify.c) only records flags, it discards a failed
// check's error and goes on, and code generation reads the flags.
bool verify_ffi_call(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_FFICALL);
  ast_inheritflags(ast);

  if(!module_allow_ffi(&opt->check))
  {
    ast_error(opt->check.errors, ast, "this module isn't allowed to do C FFI");
    return false;
  }

  return true;
}

// Whether an error raised at `ast` reaches a try's else or then clause. An
// error in a try's body or else clause does; one in a then clause leaves that
// try, so the walk goes on outward.
static bool error_reaches_try_clause(ast_t* ast)
{
  ast_t* last = ast;

  for(ast_t* node = ast_parent(ast); node != NULL; node = ast_parent(node))
  {
    switch(ast_id(node))
    {
      case TK_TRY:
      case TK_TRY_NO_CHECK:
        if(ast_index(last) != 2)
          return true;
        break;

      case TK_FUN:
      case TK_BE:
      case TK_NEW:
        return false;

      default: {}
    }

    last = node;
  }

  return false;
}

bool verify_call_defaults(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_CALL);
  AST_GET_CHILDREN(ast, lhs, positional, namedargs, question);

  // A call marked with `?` is an error point, which refer accounts for.
  if((ast_id(question) == TK_QUESTION) || !error_reaches_try_clause(ast))
    return true;

  ast_t* type = ast_type(lhs);

  if((type == NULL) || (ast_id(type) != TK_FUNTYPE))
    return true;

  // Refer runs before default arguments are copied into calls, so it can't
  // see an error a default argument raises. A try's else or then clause
  // would then miss that error's path.
  ast_t* param = ast_child(ast_childidx(type, 2));
  ast_t* arg = ast_child(positional);

  while((param != NULL) && (arg != NULL))
  {
    if(ast_has_annotation(arg, COPIED_DEFAULT_ANNOTATION, opt->strtab) &&
      ast_canerror(arg))
    {
      const char* name = ast_name(ast_child(param));
      ast_t* receiver = ast_child(method_ref_unqualified(lhs));

      if(is_sugared_receiver(receiver))
        ast_error(opt->check.errors, ast,
          "a for loop calls this method without passing '%s', and its "
          "default argument can raise an error inside this try, which no "
          "'?' marks", name);
      else
        ast_error(opt->check.errors, ast,
          "the default argument for '%s' can raise an error inside this "
          "try, and no '?' marks it; pass '%s' explicitly", name, name);

      return false;
    }

    param = ast_sibling(param);
    arg = ast_sibling(arg);
  }

  return true;
}
