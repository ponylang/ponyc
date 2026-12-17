#ifndef EXPR_OPERATOR_H
#define EXPR_OPERATOR_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

/** Marks the synthetic `TK_ERROR` node built when `expr_as` lowers `x as T`
 * into a `match`, so later passes treat it as a conditional error point rather
 * than a user-written `error` jump.
 */
#define SYNTHETIC_AS_ERROR_ANNOTATION "ponyint_synthetic_as_error"

bool expr_identity(pass_opt_t* opt, ast_t* ast);
bool expr_assign(pass_opt_t* opt, ast_t* ast);
bool expr_as(pass_opt_t* opt, ast_t** astp);
bool expr_consume(pass_opt_t* opt, ast_t* ast);

ast_t* unwrap_tuple_seq(ast_t* expr);
void coerce_tuple_to_target(pass_opt_t* opt, ast_t* expr,
  ast_t* target_type);
void coerce_tuple_to_target_for_partial(pass_opt_t* opt, ast_t* expr,
  ast_t* target_type);

PONY_EXTERN_C_END

#endif
