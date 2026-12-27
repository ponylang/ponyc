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
 * How many alternatives this thread has made by combining those of the members
 * of an intersection or the elements of a tuple. For tests that check how much
 * work a match takes.
 */
size_t match_combined_count(void);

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
 * `pattern` is a part of a pattern whose value the match compares with the eq
 * method of that value. Returns whether to go on.
 */
typedef bool (*value_pattern_fn_t)(ast_t* pattern, void* arg);

/**
 * Calls `visit` with each part of `pattern` that is compared with eq, from left
 * to right, until one returns false. Returns whether none did. The program runs
 * these eq methods, and no other node stands for those calls.
 */
bool visit_value_patterns(ast_t* pattern, value_pattern_fn_t visit, void* arg);

/**
 * Whether a case expression matches on type alone: a capture, `_`, a Bool
 * literal, a qualifying `primitive` value pattern, or a tuple of those.
 */
bool case_expr_matches_type_alone(pass_opt_t* opt, ast_t* case_expr);

/**
 * The values of a match type, or of a pattern, that no case so far takes.
 * Capabilities don't count, as in a runtime type check.
 */
typedef struct match_left_t
{
  ast_t* match_type;

  // match_type as split_type needs it, or NULL before anything needs it.
  ast_t* whole;

  // The union of the types that the cases take, the newest first.
  ast_t* taken;

  // What the types in `taken`, from `last` to the end, leave, as a union of
  // types, or NULL before anything needs it. A tuple is split only where a case
  // takes some values of an element. The two values of Bool are separate types.
  // When no work is left, this is the whole match type, or has no members when
  // the cases together take all of it.
  ast_t* parts;
  ast_t* last;

  // The work that can still go into this match: splitting the match type and
  // the patterns, and comparing them in match_left_pattern_type's caller.
  size_t work;
} match_left_t;

/**
 * `match_type` must outlive `left`. The types that this and the other
 * match_left functions get must be reified, without type parameters or arrows.
 */
void match_left_init(match_left_t* left, ast_t* match_type);

void match_left_free(match_left_t* left);

/**
 * Removes the values that `the_case` always takes. Call it for each case that
 * can match. A case with a guard removes nothing, and neither does one whose
 * pattern doesn't match on type alone: see case_expr_matches_type_alone.
 * `expr_type` is the reified type of the case expression.
 */
void match_left_take(match_left_t* left, ast_t* the_case, ast_t* expr_type,
  pass_opt_t* opt);

/**
 * The type of the values of the match type that are left, as a union. It has no
 * members only when no value is left. It can also hold values that a case
 * takes: a trait stays whole when a case takes one class that provides it, Bool
 * stays whole when a case takes only `true`, and see `parts`. The caller frees
 * it with ast_free_unattached.
 */
ast_t* match_left_type(match_left_t* left, pass_opt_t* opt);

/**
 * The type of the values that the pattern `case_expr` can match and that no
 * case so far takes, as a union, like match_left_type. A primitive that matches
 * on type alone has its own type, with the capability with which its eq takes
 * it.
 *
 * Sets `*match_type` to the type to compare it with: what match_left_type
 * gives, without the values whose Bool isn't the pattern's literal. The
 * comparison counts as work, so both types are whole when it would be too much.
 * With `whole`, the type of the pattern is whole when any value of it is left.
 * The caller frees both types with ast_free_unattached.
 *
 * `expr_type` is the reified type of the case expression, and `pattern_type`
 * the reified type of its case. For a value pattern, the second is the type
 * that its eq method takes.
 */
ast_t* match_left_pattern_type(match_left_t* left, ast_t* case_expr,
  ast_t* expr_type, ast_t* pattern_type, bool whole, ast_t** match_type,
  pass_opt_t* opt);

/**
 * Whether a `match` has an `else` path: false exactly when the expr pass found
 * the `match` exhaustive. Call it only after the expr pass.
 */
bool match_has_else_path(ast_t* match);

/**
 * Whether `match`, a `match` without an `else` clause, is exhaustive from its
 * typed operand and unguarded type-only case patterns. Guarded cases (other
 * than bare `_`) and value patterns that do not match on type alone do not
 * count toward exhaustiveness. Returns false when the operand or any unguarded
 * case pattern has not finished the expr pass, when any case has a bare `_`
 * pattern, or when the operand or a checked pattern fails the preconditions of
 * exhaustiveness checking.
 */
bool match_is_exhaustive_query(pass_opt_t* opt, ast_t* match);

PONY_EXTERN_C_END

#endif
