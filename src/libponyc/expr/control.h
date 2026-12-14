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
 * Whether `type`, the type that the control-flow expression `control` forms
 * from its branches, is a valid type for its value. A union or intersection
 * with a struct or bare member is not, except one of bare types alone.
 * Returns true when the program doesn't use the value. Reports an error at
 * `control` if `report_errors` is set.
 */
bool control_type_members_ok(pass_opt_t* opt, ast_t* control, ast_t* type,
  bool report_errors);

/**
 * Whether `value` is an iftype, possibly in parentheses, whose branches each
 * fit `target`, a declared type, when the then branch is checked with the
 * condition's narrowings in `target` and the else branch without them. The
 * iftype's own type is written without its narrowings, so it can fail to fit
 * where each branch fits: `iftype A <: U8 then a else b end`
 * fits `A`, but its type `(U8 | A)` doesn't. On success, sets the type of the
 * iftype and of each sequence around it to `target`, so the taken branch's
 * value is converted to `target`, and discards `errorf`. If `value` is an
 * iftype that doesn't fit, replaces `errorf` with why its first failing
 * branch doesn't, and a nested iftype in a branch checked before that one
 * keeps `target` as its type. `errorf` can be NULL.
 */
bool iftype_retype_to_fit(pass_opt_t* opt, ast_t* value, ast_t* target,
  errorframe_t* errorf);

/**
 * `type`, the type of `value` in the then branch of the iftype `owner`,
 * written for use outside the branch (typeparam_write_outside). `result` is
 * the expression outside the branch that takes the value, such as the iftype,
 * a loop, or another control structure. When no type outside the branch
 * describes the value and the result is used, returns NULL, and reports an
 * error if `report` is set. An unused result can't carry the value anywhere,
 * so then the type is written with each narrowing as its parent.
 */
ast_t* iftype_write_branch_type(pass_opt_t* opt, ast_t* type,
  ast_t* owner, ast_t* value, ast_t* result, bool report);

/**
 * `type`, the type of `value` at `from`, written for use outside each iftype
 * whose then branch holds `from`, below `stop`, innermost first, as
 * iftype_write_branch_type writes it. NULL if one of them returns NULL.
 */
ast_t* iftype_write_leaving(pass_opt_t* opt, ast_t* type, ast_t* from,
  ast_t* stop, ast_t* value, ast_t* result, bool report);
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
