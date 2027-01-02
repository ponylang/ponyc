#ifndef PASS_EXPR_H
#define PASS_EXPR_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"
#include "../type/guard.h"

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
bool is_method_result(ast_t* method_body, ast_t* ast);

bool is_typecheck_error(ast_t* type);

// Returns true (and reports an error) if `ast` is a control expression that
// jumps away with no value (`error`, `return`, `break`, `continue`), which
// can't be used in a value-operand position described by `what` (e.g. "a
// condition", "an argument"). Call this BEFORE is_typecheck_error and
// coerce_literals at such positions: a jump-away expression has a NULL type,
// which both of them treat as an error even though none was raised, so bailing
// on it without this check trips the "errors must be > 0" assertion in
// expr_node.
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
 * Join equivalent tuples in each union in `*astp` (see
 * type_join_equivalent_tuples). A union in a constraint also loses the members
 * that the constraint doesn't need. Any other union keeps its members. This
 * does no other check. Returns false if ponyc can't tell whether tuples in one
 * of the unions are equivalent. Those tuples stay.
 */
bool fold_unions(ast_t** astp, pass_opt_t* opt);

/**
 * Report that fold_unions couldn't tell whether tuples in `type` are
 * equivalent, unless there is an error already. The same union can be part of
 * many types, and the error for the place where it's written is enough. Returns
 * whether this reported an error.
 */
bool report_undecided_tuples_once(pass_opt_t* opt, ast_t* pos, ast_t* type);

/**
 * Whether every value of `type` is a Bool, whatever its capability
 * (satisfies_ignore_cap). `pos` is where the program uses the value, and can't
 * be NULL.
 */
guard_rel_t is_bool_value(ast_t* type, ast_t* pos, pass_opt_t* opt);

/**
 * Whether `type`, the type of a value that `ast` uses, is a Bool as
 * is_bool_value says. Otherwise reports the error `message` at `ast` and
 * returns false, also if the compiler can't tell.
 */
bool check_bool_value(pass_opt_t* opt, ast_t* ast, ast_t* type,
  const char* message);

// Whether `call`, a TK_CALL whose receiver has its type, calls a bare function
// or a bare lambda.
bool is_bare_call(pass_opt_t* opt, ast_t* call);

// Whether `node` has finished the expr pass or is preserved from visiting.
bool expr_visit_done(ast_t* node);

ast_result_t pass_pre_expr(ast_t** astp, pass_opt_t* options);

ast_result_t pass_expr(ast_t** astp, pass_opt_t* options);

// Checks `ast`, or the types in it if it's a lambda type, for undecided
// viewpoints. Reports an error and returns false if there is one. The types in
// the interface of a lambda type are checked at the lambda type.
bool check_written_views(pass_opt_t* opt, ast_t* ast);

PONY_EXTERN_C_END

#endif
