#ifndef EXPR_MATCH_H
#define EXPR_MATCH_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

bool expr_match(pass_opt_t* opt, ast_t* ast);
bool expr_cases(pass_opt_t* opt, ast_t* ast);
bool expr_case(pass_opt_t* opt, ast_t* ast);
bool expr_match_capture(pass_opt_t* opt, ast_t* ast);

/**
 * Returns the pattern that a pattern node stands for. A sequence with one
 * element stands for that element. A sequence with more than one element is a
 * value expression and stands for itself.
 */
ast_t* pattern_unwrap_seq(ast_t* pattern);

PONY_EXTERN_C_END

#endif
