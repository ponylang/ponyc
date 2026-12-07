#ifndef EXPR_CONTROL_H
#define EXPR_CONTROL_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

bool is_trailing_none_ref(ast_t* ast);
bool expr_seq(pass_opt_t* opt, ast_t* ast);
bool expr_if(pass_opt_t* opt, ast_t* ast);
bool expr_iftype(pass_opt_t* opt, ast_t* ast);

/**
 * Whether `value` is an iftype, possibly in parentheses, whose branches each
 * fit `target`, a declared type, when each is checked where its condition
 * holds. The iftype's own type is written without its narrowings, so it can
 * fail to fit where each branch fits: `iftype A <: U8 then a else 7 end`
 * fits `A`, but its type `(U8 | A)` doesn't. On success, sets the type of the
 * iftype and of each sequence around it to `target`, so the taken branch's
 * value is converted to `target`.
 */
bool iftype_value_fits(pass_opt_t* opt, ast_t* value, ast_t* target);
bool expr_while(pass_opt_t* opt, ast_t* ast);
bool expr_repeat(pass_opt_t* opt, ast_t* ast);
bool expr_try(pass_opt_t* opt, ast_t* ast);
bool expr_disposing_block(pass_opt_t* opt, ast_t* ast);
bool expr_recover(pass_opt_t* opt, ast_t* ast);
bool expr_break(pass_opt_t* opt, ast_t* ast);
bool expr_return(pass_opt_t* opt, ast_t* ast);
bool expr_error(pass_opt_t* opt, ast_t* ast);
bool expr_compile_error(pass_opt_t* opt, ast_t* ast);
bool expr_location(pass_opt_t* opt, ast_t* ast);

/** Whether an iftype condition with no type parameters left in it holds, so
 * that its then branch runs.
 */
bool iftype_condition_holds(pass_opt_t* opt, ast_t* sub, ast_t* super);

/** For an iftype set whose condition names no type parameter, the branch
 * that runs, by iftype_condition_holds. NULL when the condition names a type
 * parameter.
 */
ast_t* iftype_decided_branch(pass_opt_t* opt, ast_t* iftype_set);

PONY_EXTERN_C_END

#endif
