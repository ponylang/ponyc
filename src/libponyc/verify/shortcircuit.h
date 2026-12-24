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

// In a constructor, whether some field of the type being checked can have no
// value where `this_node` is used. `this_node` is a `this` in the method being
// checked. False if that method isn't a constructor, and where nothing can run
// the code. For the expr pass, while it types `this_node`.
//
// The expr pass can type `this_node` before code that runs earlier: the
// arguments of a call or of a partial application whose receiver holds
// `this_node`, the value of an assignment whose left side holds it, and an
// earlier argument of a call whose type arguments are inferred. In that code,
// every `and` and `or` counts as one that can skip its right operand, and a
// match without an else clause as one where no case can match. So the answer
// can be true where every field has a value.
//
// In a constructor with another error, such as a statement that leaves a field
// consumed, the answer can differ from what verify_short_circuit_fun finds.
bool flow_this_incomplete(pass_opt_t* opt, ast_t* this_node);

PONY_EXTERN_C_END

#endif
