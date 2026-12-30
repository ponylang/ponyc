#ifndef PASS_EXPR_H
#define PASS_EXPR_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

// Return the TK_WHILE or TK_REPEAT loop targeted by the TK_BREAK node `brk`,
// or NULL if no enclosing loop is in scope. Skips loop else clauses and stops
// at method, lambda parameter/body, and actor literal boundaries.
ast_t* break_target_loop(ast_t* brk);

// Return the loop that gets the value of the TK_BREAK node `brk`. This is the
// loop that it leaves, or NULL if there is none. It is also NULL if `brk`
// leaves a repeat loop from the loop's condition and nothing runs that
// condition. Final after the expr pass visits the loop's body.
ast_t* break_value_loop(ast_t* brk);

// Whether the type that's expected for `parent` is also expected for its child
// `ast`. False for the condition of an `if`, `while` or `repeat`, the operand
// of a match, the pattern and the guard of a case, the `then` of a try, the
// dispose clause of a disposing block, and each child of a call except a dot.
// For the dot, it's the type expected for the call's result. True for any other
// child, so the caller has to check first that `parent` passes a type on to it.
bool gets_expected_type(ast_t* parent, ast_t* ast);

// Whether the children of `node` can be visited in the expr pass one at a time,
// in the node's frame, before pass_pre_expr runs for `node`. False for a node
// that isn't a sequence, tuple, recover, break or control expression.
bool visits_children_first(ast_t* node);

bool is_result_needed(ast_t* ast, pass_opt_t* opt);

/**
 * Whether `ast` is a result of the method: the method body's last expression
 * or the value of a return, or a result of one of those through sequences,
 * branches, case bodies, loop bodies and else clauses, try bodies and else
 * clauses, with bodies, recover bodies and tuple elements.
 */
bool is_method_result(typecheck_t* t, ast_t* ast);

bool is_typecheck_error(ast_t* type);

// Returns true (and reports an error) if `ast` is a control expression that
// jumps away with no value (`error`, `return`, `break`, `continue`), which
// can't be used in a value-operand position described by `what` (e.g. "a
// condition", "an argument"). Call this BEFORE is_typecheck_error at such
// positions: a jump-away expression has a NULL type, which is_typecheck_error
// reports as an error even though none was raised, so bailing on it without
// this check trips the "errors must be > 0" assertion in expr_node.
// Only use this at value-operand positions. Do not call it on branch or tail
// positions (an `if`/`match` branch, a loop body, the last expression of a
// sequence) where jumping away is legal — those skip a jump-away child instead.
bool jumps_away_no_value(pass_opt_t* opt, ast_t* ast, const char* what);

// Whether `type`, from find_antecedent_type or find_antecedent_type_with_ffi,
// is a union of the types that an element of a tuple expression has in several
// tuples. The value must fit one of them, but the union isn't the type of the
// value. It can have members that no other union can, such as two structs, and
// a member can be a subtype of another one.
bool is_one_of_types(ast_t* type);

// The type that the context of `ast` expects for the value of `ast`. NULL if
// the context expects none, or if the value of `ast` doesn't go to that
// context: the value that a call is made on, a condition, a match operand, a
// case pattern or guard, and the `then` of a try. If `ast` is the dot of a
// method call, the type is the one expected for what the method returns. NULL
// for an argument of an FFI call.
//
// `context_of` is `ast`, or the part of it that needs this type because it
// doesn't have all types of its own. NULL if nothing does. A part of an
// argument of a call on a union needs a type that every member's method takes.
// This reports an error and returns NULL if there is none.
//
// For an element of a tuple expression, the result can be a union of types to
// choose from. See is_one_of_types.
//
// The returned pointer may belong to a freshly allocated tree. Pass a
// non-NULL out_owner; if *out_owner is non-NULL on return, the caller must
// free it with ast_free_unattached after it is done with the result.
ast_t* find_antecedent_type(pass_opt_t* opt, ast_t* ast, bool* is_recovered,
  ast_t* context_of, ast_t** out_owner);

// Enclosing call parameter state for find_antecedent_type_with_ffi. The order
// counts: from ANTECEDENT_TARGET_UNINFERRED on, the type of the parameter isn't
// known yet, and the highest state of the type parameters is the one that
// applies.
typedef enum antecedent_call_target_t
{
  ANTECEDENT_TARGET_NONE,
  ANTECEDENT_TARGET_DECLARED,
  ANTECEDENT_TARGET_UNINFERRED,
  ANTECEDENT_TARGET_INFERS
} antecedent_call_target_t;

// Like find_antecedent_type, but for an argument of an FFI call, the type is
// the declared type of the parameter. If `call_target` is non-NULL, sets
// `*call_target` to ANTECEDENT_TARGET_INFERS when `ast` matches a call
// parameter that can give an uninferred type parameter of that call a type
// argument, ANTECEDENT_TARGET_UNINFERRED when the unpruned type of the
// parameter only mentions one, ANTECEDENT_TARGET_DECLARED when it matches
// another call parameter (including a fixed declared FFI parameter), and
// ANTECEDENT_TARGET_NONE otherwise (including variadic or undeclared FFI
// arguments). Each value but ANTECEDENT_TARGET_NONE can be set even when the
// function returns NULL (for example when pruning drops the parameter type).
ast_t* find_antecedent_type_with_ffi(pass_opt_t* opt, ast_t* ast,
  ast_t** out_owner, antecedent_call_target_t* call_target);

/**
 * Remove each member of a union in `*astp` that the union doesn't need, and
 * join equivalent tuples (see type_join_equivalent_tuples), without any other
 * check. `*astp` can be a type argument or a constraint, so this keeps the
 * members that the expr pass keeps in those.
 */
void fold_unions(ast_t** astp, pass_opt_t* opt);

/**
 * Remove the members of the unions in `*astp` that a value of the type doesn't
 * need, and join equivalent tuples (see folds_as_value). An alias that this
 * changes is replaced by its folded body. Returns whether that changed the
 * type.
 */
bool fold_value(ast_t** astp, pass_opt_t* opt);

/**
 * Whether `type` has members that a value of the type doesn't need, though a
 * constraint or a type argument does, or equivalent tuples that one tuple can
 * replace. A value of `(C ref | C box)` is a value of `C box`.
 */
bool folds_as_value(ast_t* type, pass_opt_t* opt);

/**
 * Return `type` as a value has it (see folds_as_value). Returns `type` itself
 * if that is the same, and otherwise a new tree that the caller frees.
 *
 * Use this to find out what code can do with a value. The result can lack
 * members of a type that the source states, and a type argument needs those. So
 * don't make it the type of an expression that has a stated type and whose type
 * can become a type argument.
 */
ast_t* fold_as_value(ast_t* type, pass_opt_t* opt);

/**
 * Like fold_as_value, and when `indeterminate` is non-NULL, initializes
 * `*indeterminate` to false on entry and sets `*indeterminate` to true if a
 * union could not be fully folded because a subtype check stopped as
 * indeterminate.
 */
ast_t* fold_as_value_noting_indeterminate(ast_t* type, bool* indeterminate,
  pass_opt_t* opt);

/**
 * `type` without the ephemeral members that another member makes redundant:
 * `C val` for `(C iso^ | C val)`. A field, a parameter, a local, a capture or
 * an array element has this type if its stated type is `type`, or if it gets
 * its type from a value of `type`. Call this before an alias or a viewpoint
 * changes the members. Returns `type` itself if there is nothing to remove. The
 * caller frees another result with ast_free_unattached.
 */
ast_t* fold_as_held(ast_t* type, pass_opt_t* opt);

/**
 * Whether a value of `type` is a Bool, whatever its capability is. That is also
 * true for a `(Bool | Bool box)`, a `this->Bool box` (the type of a `Bool box`
 * field in a `fun box`), an intersection with a member for which this holds,
 * or a type parameter whose constraint satisfies this (false for cyclic
 * constraints).
 */
bool is_bool_value(ast_t* type);

// Whether `call`, a TK_CALL whose receiver has its type, calls a bare function
// or a bare lambda.
bool is_bare_call(pass_opt_t* opt, ast_t* call);

// Whether `node` has finished the expr pass or is preserved from visiting.
bool expr_visit_done(ast_t* node);

ast_result_t pass_pre_expr(ast_t** astp, pass_opt_t* options);

ast_result_t pass_expr(ast_t** astp, pass_opt_t* options);

PONY_EXTERN_C_END

#endif
