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
// the code. For the expr pass, before or while it types `this_node`.
//
// The expr pass can type `this_node` before code that runs earlier: an argument
// of a call or of a partial application whose receiver holds `this_node`, the
// value of an assignment whose left side holds it, and an earlier argument of a
// call whose type arguments are inferred. It types the first two of these early
// if the type of `this_node` may depend on them (this_may_become_complete), up
// to a part that may take a type from the parameter or the left side. In code
// without types,
// every `and` and `or` counts as one that can skip its right operand, and a
// match without an else clause as one where no case can match. So the answer
// can be true where every field has a value. flow_this_may_be_complete returns
// whether that is possible.
//
// In a constructor with another error, such as a statement that leaves a field
// consumed, the answer can differ from what verify_short_circuit_fun finds.
bool flow_this_incomplete(pass_opt_t* opt, ast_t* this_node);

// Whether every field of the type being checked can turn out to have a value
// where `this_node` is used, once the code that runs earlier has types. Where
// that code has none yet, every `and` and `or` counts as one that runs its
// right operand, and a match without an else clause as one where some case
// matches. So the answer can be true where some field may have no value, and
// verify_short_circuit_fun must check the use (assume_complete_this). If all of
// that code has types, this is the opposite of flow_this_incomplete.
bool flow_this_may_be_complete(pass_opt_t* opt, ast_t* this_node);

// Whether every target of `assign` has a value on each way to it, so that the
// assignment has the old value as its own. A `let`, a `var` and `_` have none.
// Where nothing can run the code, every other target counts as having one. For
// the expr pass, once both sides of `assign` have a type.
//
// The expr pass can type `assign` before code that runs earlier, as it can a
// `this` (flow_this_incomplete). In that code, every `and` and `or` counts as
// one that runs its right operand, and a match without an else clause as one
// where some case matches. So the answer can be true where a target may have no
// value. In a method with another error, the answer can be wrong either way.
bool flow_has_previous_value(pass_opt_t* opt, ast_t* assign);

// Whether `ref`, a `this` or a reference to a local, a parameter or a match
// capture, can already be consumed where it is used. False where nothing can
// run the code. For the expr pass, to explain a type error. The notes on
// flow_this_incomplete hold here too, so the answer can be true where `ref`
// always has a value again.
bool flow_maybe_consumed(pass_opt_t* opt, ast_t* ref);

PONY_EXTERN_C_END

#endif
