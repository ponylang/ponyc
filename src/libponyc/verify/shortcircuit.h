#ifndef VERIFY_SHORTCIRCUIT_H
#define VERIFY_SHORTCIRCUIT_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

// Verify definite assignment, consume tracking, and constructor field
// completeness for any method body containing a short-circuiting Bool and/or.
bool verify_short_circuit_fun(pass_opt_t* opt, ast_t* ast);

// Verify definite assignment and consume tracking for a default parameter
// expression containing a short-circuiting Bool and/or.
bool verify_short_circuit_param(pass_opt_t* opt, ast_t* def_arg);

PONY_EXTERN_C_END

#endif
