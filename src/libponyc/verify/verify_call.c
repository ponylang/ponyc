#include "verify_call.h"
#include "../ast/id.h"
#include "../expr/call.h"
#include "../pass/sugar.h"
#include "../pkg/ifdef.h"
#include "../pkg/package.h"
#include "../type/lookup.h"
#include "../type/subtype.h"
#include "ponyassert.h"
#include <string.h>


ast_t* method_ref_call(ast_t* ast, ast_t** receiver, ast_t** method)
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

// Reports the `?` of a call to a method that can't raise an error.
static void unneeded_question_mark(pass_opt_t* opt, ast_t* call,
  ast_t* call_error, ast_t* method)
{
  // Without its `?`, an operator calls another method.
  if(ast_has_annotation(call, INFIX_BINOP_ANNOTATION, opt->strtab))
  {
    ast_error(opt->check.errors, call_error,
      "call is partial but the method is not - call '%s' by its name, without "
      "a question mark", ast_name(method));
    return;
  }

  ast_error(opt->check.errors, call_error,
    "call is partial but the method is not - this question mark should be "
    "removed");
}

static bool check_partial_function_call(pass_opt_t* opt, ast_t* ast)
{
  pony_assert((ast_id(ast) == TK_FUNREF) || (ast_id(ast) == TK_FUNCHAIN) ||
    (ast_id(ast) == TK_NEWREF) || (ast_id(ast) == TK_NEWBEREF));

  ast_t* receiver;
  ast_t* method;
  ast_t* call = method_ref_call(ast, &receiver, &method);

  if(call == NULL)
    return true;

  ast_t* call_error = ast_childidx(call, 3);

  // The calls in a copied default argument or a provided method's body were
  // checked where they are written, so the ones that can raise an error have a
  // `?`. Looking the method up again can give another answer, because an iftype
  // in a default argument doesn't narrow the type arguments that the copy has.
  if(opt->verify_flags_only)
  {
    if(ast_id(call_error) == TK_QUESTION)
      ast_seterror(ast);

    return true;
  }

  ast_t* recv_type = ast_type(receiver);
  bool partial;

  // The lookup below joins the signatures of the receiver's members, which
  // takes long for a type like Int.
  if((ast_id(ast) != TK_NEWBEREF) && (ast_id(recv_type) != TK_NOMINAL) &&
    lookup_all_partial_or_none(recv_type, ast_name(method), &partial) &&
    (partial == (ast_id(call_error) == TK_QUESTION)))
  {
    if(partial)
      ast_seterror(ast);

    return true;
  }

  // Look up the original method definition for this method call.
  ast_t* effective_recv_type = method_ref_effective_receiver_type(ast,
    recv_type, opt);
  ast_t* typeargs = method_ref_typeargs(ast);
  deferred_reification_t* method_def = lookup_called(opt, call,
    method_ref_unqualified(ast), effective_recv_type, ast_name(method),
    typeargs, false, true);

  // The members of a type parameter's constraint can disagree on whether the
  // constructor can raise an error.
  ast_t* total = NULL;

  if(ast_id(ast) == TK_NEWBEREF)
    total = lookup_total_constructor(opt, receiver, effective_recv_type,
      ast_name(method), typeargs);

  if(effective_recv_type != recv_type)
    ast_free_unattached(effective_recv_type);

  if(method_def == NULL)
  {
    ast_error(opt->check.errors, ast,
      "internal error: the method '%s' called here does not resolve on its "
      "receiver", ast_name(method));
    return false;
  }

  ast_t* method_ast = method_def->ast;
  ast_t* method_error = deferred_reify_can_error(method_def);
  deferred_reify_free(method_def);

  pony_assert(ast_id(method_ast) == TK_FUN || ast_id(method_ast) == TK_BE ||
    ast_id(method_ast) == TK_NEW);

  if(total != NULL)
    method_error = ast_childidx(total, 6);

  bool sugared = is_sugared_receiver(receiver);

  // Verify that the call partiality matches that of the method.
  bool r = true;
  bool can_error = (ast_id(ast) == TK_NEWBEREF) ?
    (total == NULL) : (ast_id(method_error) == TK_QUESTION);

  if(can_error)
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
      unneeded_question_mark(opt, call, call_error, method);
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

  // It isn't certain that a call or an addressof sends. In a body that a type
  // gets from a trait, the type can implement the behaviour with a function. The
  // check of _final (pass/finalisers.c) finds out which method it is for.
  ast_inheritflags(ast);
  ast_setmightsend(ast);

  // A constructor called on a type parameter can be a class's, which can raise
  // an error.
  if(ast_id(ast) == TK_NEWBEREF)
    return check_partial_function_call(opt, ast);

  // A behaviour can't be partial, because the caller doesn't wait for it to
  // finish.
  ast_t* receiver;
  ast_t* method;
  ast_t* call = method_ref_call(ast, &receiver, &method);

  if(call == NULL)
    return true;

  ast_t* call_error = ast_childidx(call, 3);

  if((ast_id(call_error) == TK_QUESTION) && !is_sugared_receiver(receiver))
  {
    unneeded_question_mark(opt, call, call_error, method);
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

  // C can call a bare lambda that it gets. The check of _final
  // (pass/finalisers.c) finds out if there is one.
  ast_setmightsend(ast);

  if(!module_allow_ffi(&opt->check))
  {
    ast_error(opt->check.errors, ast, "this module isn't allowed to do C FFI");
    return false;
  }

  return true;
}

bool verify_shift_count(pass_opt_t* opt, ast_t* call)
{
  pony_assert(ast_id(call) == TK_CALL);
  AST_GET_CHILDREN(call, method_ref, positional);

  if((ast_id(method_ref) != TK_FUNREF) && (ast_id(method_ref) != TK_FUNCHAIN))
    return true;

  AST_GET_CHILDREN(method_ref, receiver, method);

  if(ast_id(method) != TK_ID)
    return true;

  const char* name = ast_name(method);

  if((strcmp(name, "shl") != 0) && (strcmp(name, "shr") != 0) &&
    (strcmp(name, "shl_unsafe") != 0) && (strcmp(name, "shr_unsafe") != 0))
    return true;

  // A field with a box type that is read through `this` has a viewpoint, which
  // doesn't matter for the width.
  ast_t* type = ast_type(receiver);

  while((type != NULL) && (ast_id(type) == TK_ARROW))
    type = ast_childidx(type, 1);

  if((type == NULL) || !is_integer(type))
    return true;

  // A literal in parentheses is in one more sequence.
  ast_t* count = ast_child(positional);

  while((count != NULL) && (ast_id(count) == TK_SEQ) &&
    (ast_childcount(count) == 1))
    count = ast_child(count);

  if((count == NULL) || (ast_id(count) != TK_INT))
    return true;

  // Most counts are less than the width on every platform.
  uint32_t width = integer_min_width(type, 0);

  if(lexint_cmp64(ast_int(count), width) < 0)
    return true;

  int models = data_models_at(call, opt);
  width = integer_min_width(type, models);

  if(lexint_cmp64(ast_int(count), width) < 0)
    return true;

  ast_error(opt->check.errors, count, "shift amount must be less than the type's width");

  uint32_t max_width = integer_min_width(type, DATA_MODEL_LP64);

  if((width < max_width) && (lexint_cmp64(ast_int(count), max_width) < 0))
  {
    // The name without a capability or the name of an alias.
    const char* names[] = {"ISize", "USize", "ILong", "ULong"};
    const char* type_name = NULL;

    for(size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
    {
      if(is_literal(type, names[i]))
        type_name = names[i];
    }

    pony_assert(type_name != NULL);
    bool only_lp64 = integer_min_width(type, DATA_MODEL_LLP64) < max_width;

    ast_error_continue(opt->check.errors, call,
      "%s has only %u bits on some platforms; use %s, or put a shift by %u or "
      "more in 'ifdef %s'", type_name, width,
      is_signed(type) ? "I64" : "U64", width,
      only_lp64 ? "lp64" : "not ilp32");
  }

  return false;
}
