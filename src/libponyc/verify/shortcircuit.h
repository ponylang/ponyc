#ifndef VERIFY_SHORTCIRCUIT_H
#define VERIFY_SHORTCIRCUIT_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

// Verify definite assignment, consume tracking, let and embed single
// assignment, and constructor field completeness for a method. While a field is
// consumed, also verify the code that runs, including the methods that it calls
// (consumed_field.h). Call it only on a method whose body the expr pass has
// typed.
bool verify_short_circuit_fun(pass_opt_t* opt, ast_t* ast);

// Verify definite assignment and consume tracking for a default argument, and
// the code that runs in it while a field is consumed.
// Call it only after the expr pass.
bool verify_short_circuit_param(pass_opt_t* opt, ast_t* def_arg);

PONY_EXTERN_C_END

#endif
