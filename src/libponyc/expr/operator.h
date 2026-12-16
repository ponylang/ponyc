#ifndef EXPR_OPERATOR_H
#define EXPR_OPERATOR_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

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
