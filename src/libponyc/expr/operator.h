#ifndef EXPR_OPERATOR_H
#define EXPR_OPERATOR_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

/** Marks the synthetic `TK_ERROR` node built when `expr_as` lowers `x as T`
 * into a `match`, so later passes treat it as a conditional error point rather
 * than a user-written `error` jump. Keep in sync with `_is_as_error` in
 * `tools/lib/ponylang/pony_compiler/pony_compiler/ast.pony`.
 */
#define SYNTHETIC_AS_ERROR_ANNOTATION "ponyint_synthetic_as_error"

/** Marks the synthetic `TK_MATCH` node built when `expr_as` lowers `x as T`
 * into a `match`, so expression checking and code generation check the target
 * type directly instead of calling `consume_binding_type()`, and capture
 * soundness requires an ephemeral operand only for types that can be `iso^`
 * or `trn^`. Keep in sync with `_is_as_match` in
 * `tools/libponyc/pony_compiler/pony_compiler/ast.pony`.
 */
#define SYNTHETIC_AS_MATCH_ANNOTATION "ponyint_synthetic_as_match"

/** Marks each synthetic `TK_CONSUME` node in the case body built by `expr_as`,
 * so `expr_consume` copies the captured leaf type's capability, `^`, and `!`
 * unchanged.
 */
#define SYNTHETIC_AS_MOVE_ANNOTATION "ponyint_synthetic_as_move"

bool expr_identity(pass_opt_t* opt, ast_t* ast);
bool expr_assign(pass_opt_t* opt, ast_t* ast);

// Runs before the visit of a TK_ASSIGN's children. Types the right side, which
// runs first, if the type of a `this` in the left side may depend on it.
ast_result_t expr_pre_assign(pass_opt_t* opt, ast_t* ast);
bool expr_as(pass_opt_t* opt, ast_t** astp);
bool expr_consume(pass_opt_t* opt, ast_t* ast);

/**
 * The declared type of the target `left` of an assignment. The value must fit
 * the consumed form of this type. For a field, it isn't viewpoint-adapted. NULL
 * if `left` or an element of it has no type. The caller frees the result with
 * ast_free_unattached.
 */
ast_t* assign_target_type(ast_t* left);

ast_t* unwrap_tuple_seq(ast_t* expr);
void coerce_tuple_to_target(pass_opt_t* opt, ast_t* expr,
  ast_t* target_type);

/**
 * Widen the bound argument `expr` of a partial application, if it is a tuple
 * literal, to `target_type`. `fits_box` is whether a box apply method can pass
 * this argument as it is. An element isn't widened if that would change
 * `fits_box` or make a sendable argument not sendable, or if an alias of the
 * wider type doesn't fit that type.
 */
void coerce_tuple_to_target_for_partial(pass_opt_t* opt, ast_t* expr,
  ast_t* target_type, bool fits_box);

PONY_EXTERN_C_END

#endif
