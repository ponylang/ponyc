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
// call whose type arguments are inferred. It types those early if the type of
// `this_node` may depend on them, leaving parts that may take a type from the
// parameter or the left side unvisited. In code without types, every `and` and
// and `or` counts as one that can skip its right operand, and a match without
// an else clause as one where no case can match (unless its typed operand and
// unguarded case patterns already cover the operand type). So the answer can be
// true where every field has a value. flow_this_may_be_complete returns whether
// that is possible.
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

// Whether untyped code outside `scope` can change flow_this_incomplete for
// `this_node` once that code finishes the expr pass. For early visiting before
// `this_node` is typed. `scope` is the non-NULL candidate subtree to visit
// early. False outside a constructor.
bool flow_this_completeness_may_change(pass_opt_t* opt, ast_t* this_node,
  ast_t* scope);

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

// Whether untyped code outside `scope` can change flow_has_previous_value for
// `assign` once that code finishes the expr pass. For early visiting before
// `assign` is typed. `scope` is the non-NULL candidate subtree to visit early.
bool flow_previous_value_may_change(pass_opt_t* opt, ast_t* assign,
  ast_t* scope);

// Whether `ast` is an untyped expression (`and`, `or` with an unvisited
// callee, or non-exhaustive `match` without an `else` clause) whose skipping
// behavior is not yet fixed by the expr pass.
bool flow_is_untyped_skippable(pass_opt_t* opt, ast_t* ast);

// Whether any untyped skippable expression in `earlier` has a skippable part
// that can jump out or assign a direct field of `this` that may still lack a
// value at `this_node`. False outside a constructor, when `earlier` is NULL,
// or when `this_node` is unreachable or already has all fields defined.
bool flow_untyped_skippable_affects_this(pass_opt_t* opt, ast_t* earlier,
  ast_t* this_node);

// Whether any untyped skippable expression in `earlier` has a skippable part
// that can jump out or assign a target matching or prefixing a target of
// `assign`. False when `earlier` is NULL, or when `assign` declares a target,
// already has a previous value on every path, or assigns no tracked variable
// or field.
bool flow_untyped_skippable_affects_assign(pass_opt_t* opt, ast_t* earlier,
  ast_t* assign);

// Whether `ref`, a `this` or a reference to a local, a parameter or a match
// capture, can already be consumed where it is used. False where nothing can
// run the code. For the expr pass, to explain a type error. The notes on
// flow_this_incomplete hold here too, so the answer can be true where `ref`
// always has a value again.
bool flow_maybe_consumed(pass_opt_t* opt, ast_t* ref);

PONY_EXTERN_C_END

#endif
