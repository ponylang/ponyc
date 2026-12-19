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

/**
 * Returns the value of a pattern: the last element of a sequence.
 */
ast_t* pattern_value(ast_t* pattern);

/**
 * Whether a case expression matches on type alone: a capture, `_`, a Bool
 * literal, a qualifying `primitive` value pattern, or a tuple of those.
 */
bool case_expr_matches_type_alone(pass_opt_t* opt, ast_t* case_expr);

/**
 * Whether a `match` has an `else` path: false exactly when the expr pass found
 * the `match` exhaustive. Call it only after the expr pass.
 */
bool match_has_else_path(ast_t* match);

PONY_EXTERN_C_END

#endif
