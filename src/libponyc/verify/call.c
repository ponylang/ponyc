#include "call.h"
#include "../ast/id.h"
#include "../pkg/package.h"
#include "../type/lookup.h"
#include "ponyassert.h"


static bool check_partial_function_call(pass_opt_t* opt, ast_t* ast)
{
  pony_assert((ast_id(ast) == TK_FUNREF) || (ast_id(ast) == TK_FUNCHAIN) ||
    (ast_id(ast) == TK_NEWREF));

  // When a method is qualified with type arguments (e.g. `f1[U32](42)`),
  // the qualification wraps the original funref/newref in another node of
  // the same kind. The outer node performs the partiality check by
  // unwrapping its receiver below, so skip this inner node to avoid
  // emitting the same error twice.
  ast_t* parent = ast_parent(ast);
  if((parent != NULL) && (ast_id(parent) == ast_id(ast)) &&
    (ast_child(parent) == ast))
    return true;

  AST_GET_CHILDREN(ast, receiver, method);

  // Receiver might be wrapped in another funref/newref
  // if the method had type parameters for qualification.
  if(ast_id(receiver) == ast_id(ast))
    AST_GET_CHILDREN_NO_DECL(receiver, receiver, method);

  // Look up the TK_CALL parent (or grandparent).
  ast_t* call = ast_parent(ast);
  if(ast_id(call) == TK_ADDRESS) // for bare method references.
    return true;
  if(ast_id(call) != TK_CALL)
    call = ast_parent(call);
  pony_assert(ast_id(call) == TK_CALL);
  ast_t* call_error = ast_childidx(call, 3);
  pony_assert(ast_id(call_error) == TK_QUESTION ||
    ast_id(call_error) == TK_NONE || ast_id(call_error) == TK_DONTCARE);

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

  // A receiver with a hygienic id marks a sugared call. sugar_for calls
  // `next()` with `?`, so a sugared call may mark a method that can't raise
  // an error. sugar_for calls `has_next()` without `?`, so a partial
  // `has_next` is still an error.
  bool sugared = (ast_child(receiver) != NULL) &&
    (ast_id(ast_child(receiver)) == TK_ID) &&
    is_name_internal_test(ast_name(ast_child(receiver)));

  // Verify that the call partiality matches that of the method.
  bool r = true;
  ast_t* method_error = ast_childidx(method_ast, 6);
  if(ast_id(method_error) == TK_QUESTION)
  {
    ast_seterror(ast);

    if(ast_id(call_error) != TK_QUESTION) {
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
  (void)opt;
  pony_assert((ast_id(ast) == TK_BEREF) || (ast_id(ast) == TK_BECHAIN) ||
    (ast_id(ast) == TK_NEWBEREF));

  ast_inheritflags(ast);
  ast_setsend(ast);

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
