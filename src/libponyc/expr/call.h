#ifndef EXPR_CALL_H
#define EXPR_CALL_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

bool method_check_type_params(pass_opt_t* opt, ast_t** astp);

// Returns ref without its type arguments. A reference to a generic method
// wraps the unqualified reference and its type arguments.
ast_t* method_ref_unqualified(ast_t* ref);

// The receiver of `call` when `call` is a method chain (x.>m()), or NULL.
ast_t* chain_receiver(ast_t* call);

bool check_auto_recover_newref(ast_t* dest_type, ast_t* ast,
  pass_opt_t* opt);

// Extend positional arguments and apply named arguments for a call.
bool normalise_args(pass_opt_t* opt, ast_t* params, ast_t* positional,
  ast_t* namedargs);

// Apply inferred type arguments to a call's LHS (reify and replace).
bool apply_typeargs(pass_opt_t* opt, ast_t** astp, ast_t* typeargs,
  ast_t* inferred_from);

// Find the accessible method definition referenced by a constructor-path LHS
// (Type, Type.m, Type~m, or qualified forms). Sets *out_def to the owning
// concrete type definition. Returns NULL when lhs is not such a reference.
ast_t* constructor_path_member(pass_opt_t* opt, ast_t* lhs, ast_t** out_def);

// Pre-order hook for TK_CALL: infer type arguments before child visiting.
ast_result_t expr_pre_call(pass_opt_t* opt, ast_t** astp);

// Checks that the receiver of method reference `ref` can call the method with
// any values of its parameter types, using the result. `ast` is where errors
// point.
bool check_method_ref_receiver(pass_opt_t* opt, ast_t* ast, ast_t* ref);

// Report whether `receiver` of an infix binary operator can stay unaliased:
// a local, parameter, or `this` (excluding lowered object-literal fields)
// that `positional` does not consume, reassign, or pass to `addressof`.
bool infix_receiver_stays_unaliased(pass_opt_t* opt, ast_t* receiver,
  ast_t* positional);

// Return the receiver type used for method lookup and dispatch on `method_ref`.
// Aliases `receiver_type` with `alias_keep_ephemeral` when `method_ref` carries
// `INFIX_ALIASED_RECEIVER_ANNOTATION`. Returns `receiver_type` unchanged when
// no aliasing applies, a newly allocated tree (owned by caller) when it does,
// or NULL only during PASS_EXPR on an invalid type alias (non-NULL after
// PASS_EXPR succeeds).
ast_t* method_ref_effective_receiver_type(ast_t* method_ref,
  ast_t* receiver_type, pass_opt_t* opt);

// Unwrap enclosing single-child TK_SEQ parentheses around `ast`.
ast_t* unwrap_single_seq_expr(ast_t* ast);

bool expr_call(pass_opt_t* opt, ast_t** astp);

/**
 * Whether `def_arg` is a partial application's copy of a method's default
 * argument, rather than a default argument written in the source.
 */
bool is_partial_application_default(ast_t* def_arg);

PONY_EXTERN_C_END

#endif
