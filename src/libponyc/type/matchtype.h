#ifndef MATCHTYPE_H
#define MATCHTYPE_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

/// See comment for is_matchtype() for a description of these values
typedef enum
{
  MATCHTYPE_ACCEPT,
  MATCHTYPE_REJECT,
  MATCHTYPE_DENY_CAP,
  // Only from is_matchtype_with_consumed_pattern() and the functions that say
  // they do the same.
  MATCHTYPE_DENY_EPH
} matchtype_t;

/**
 * Determine if we can match on operand_type and extract a pattern_type.
 *
 * Return REJECT when the compiler proves that no value can have both types, or
 * when a type alias doesn't unfold or a pattern viewpoint has no upper bound.
 *
 * Otherwise the capabilities decide. Return ACCEPT when an object of type
 * operand_type can safely be used as a pattern_type. This is an important
 * restriction to maintain capability safety. If operand_type is "Foo box" then
 * "Foo ref" is a subtype of that, but not one that we can safely use. This
 * complication exists because capabilities cannot be recovered at runtime and
 * must be handled entirely at compile time.
 *
 * Return DENY_CAP when the capabilities don't fit. For example an operand_type
 * of "Foo box" and a pattern_type of "Foo ref". This is to prevent a match that
 * could be detected with runtime information but would actually violate the
 * capability guarantees. DENY_CAP doesn't prove that a value can have both
 * types. It means that the compiler found no proof that none can, and that the
 * capabilities don't fit. When DENY_CAP is returned, no matching is allowed,
 * even if some other is_matchtype() relationship exists.
 *
 * TODO(#8005): DENY_CAP also comes from a pair of types that the capabilities
 * allow and that only a `^` in a type argument keeps apart, such as G[C iso]
 * and G[C iso^]. A runtime check can't tell these types apart. A pattern
 * without type arguments that isn't an interface is the exception when it
 * provides the operand: then the capabilities alone decide.
 *
 * Each pass, code generation included, applies the same rule. When errorf
 * isn't NULL and a denial rests on a pair that the subtype checks don't
 * relate, a note says that the compiler can't rule out a match, or that the
 * check stopped before it decided.
 */
matchtype_t is_matchtype(ast_t* operand, ast_t* pattern, errorframe_t* errorf,
  pass_opt_t* opt);

/**
 * A pair of types whose check stopped before it decided: an operand type and a
 * pattern type that a match compared, or two types that the subtype
 * check compared to find whether one member of a union pattern covers another.
 * When `set` is false, the other fields are NULL. The record owns copies of
 * the types; match_indet_clear frees them.
 */
typedef struct match_indet_t
{
  bool set;
  ast_t* operand;
  ast_t* pattern;
} match_indet_t;

/**
 * Frees the types that `indet` holds and marks it unset.
 */
void match_indet_clear(match_indet_t* indet);

/**
 * Returns MATCHTYPE_ACCEPT when code can get a value of pattern out of a value
 * of operand, either directly or after assigning the value to one member of an
 * intersection in operand. Compared with is_matchtype():
 * 1. An intersection operand accepts when any member accepts, because a value
 *    of an intersection has every member's type.
 * 2. Matching a top type against a tuple pattern skips pairwise alias
 *    compatibility across tuple elements, and returns MATCHTYPE_REJECT rather
 *    than MATCHTYPE_DENY_CAP when the top type's capability can be tag, an
 *    element rejects, and no element denies (so is_extractable() returns
 *    MATCHTYPE_ACCEPT when operand is a union of that top type and an
 *    accepting tuple member).
 * 3. Matching a tuple against a nominal pattern returns MATCHTYPE_REJECT (so
 *    is_extractable() returns MATCHTYPE_ACCEPT when operand is a union of a
 *    tuple with incompatible element capabilities and an accepting nominal
 *    member).
 * 4. TODO(#8005): two types that only a `^` in a type argument keeps apart
 *    accept. Code can hold a value by either type, so a trace must find it.
 * Except in 2, 3 and 4, results have the same meaning as for is_matchtype().
 * Reports no errors.
 *
 * When `indet` isn't NULL, it receives a pair of types whose check stopped
 * before it decided and that the result rests on, if there is one. Whether
 * there is one doesn't depend on the order of the members of a union or an
 * intersection. The caller frees it with match_indet_clear.
 */
matchtype_t is_extractable(ast_t* operand, ast_t* pattern,
  match_indet_t* indet, pass_opt_t* opt);

// TODO(#8616): remove with the subtype checks that exist only for a match.
/**
 * The result of is_extractable() with the subtype checks alone, without
 * could_overlap: two nominal types that the subtype checks don't relate give
 * REJECT.
 */
matchtype_t is_extractable_subtype_only(ast_t* operand, ast_t* pattern,
  pass_opt_t* opt);

/**
 * Starts a scope in which the functions of this file keep each result of a
 * match against a union pattern, and reuse it for an equal operand and pattern.
 * Use it around many matches of the same types. Inside the scope, nothing may
 * change that a match reads, apart from its operand and pattern.
 *
 * Returns the value to pass to matchtype_drop_results(), which ends the scope.
 * It is NULL when a scope is already in progress, and that scope then goes on.
 * `at` is any node.
 */
ast_t* matchtype_keep_results(ast_t* at);

void matchtype_drop_results(ast_t* root);

/**
 * Whether two distinct references with types `a` and `b` can refer to the
 * same object, for every capability each can have. A type parameter or `this`
 * that appears in both types takes the same capability in each. Returns false
 * when a capability can't be determined.
 */
bool is_alias_compat_type(ast_t* a, ast_t* b, pass_opt_t* opt);

/**
 * Same as is_matchtype(), but first consumes the pattern type with
 * consume_binding_type(), and returns MATCHTYPE_DENY_EPH if that returns NULL:
 * a pattern can't have the type. That says nothing about whether a value can
 * have both types.
 * If the pattern type is rejected only because it, or an element of it, is
 * `iso^` or `trn^` for some type arguments or receiver, and errorf isn't NULL,
 * adds a note that says why.
 */
matchtype_t is_matchtype_with_consumed_pattern(ast_t* operand, ast_t* pattern, errorframe_t* errorf,
  pass_opt_t* opt);

// TODO(#8005): remove with the denial that it explains.
/**
 * For a match that is_matchtype_with_consumed_pattern() denies with
 * MATCHTYPE_DENY_CAP: whether the rule about a `^` in a type argument is the
 * only reason. That includes a check of the `^` that stopped before it decided.
 */
bool matchtype_denied_by_eph(ast_t* operand, ast_t* pattern, pass_opt_t* opt);

/**
 * Same as is_matchtype_with_consumed_pattern() with no error frame, for code
 * generation. A pattern type that can't be consumed gives MATCHTYPE_REJECT
 * instead when no value can have both types. `indet` receives a pair of types
 * whose check stopped before it decided and that the result rests on, if there
 * is one, as for is_extractable(). Code generation must not generate a case
 * from a result with `indet` set, MATCHTYPE_ACCEPT included. The caller frees
 * `indet` with match_indet_clear.
 */
matchtype_t is_matchtype_codegen(ast_t* operand, ast_t* pattern,
  match_indet_t* indet, pass_opt_t* opt);

/**
 * Same as is_matchtype_codegen(), but MATCHTYPE_ACCEPT means that the pattern
 * can safely take some value of `operand`, even when it can't safely take
 * others. For example, `C ref` accepts (C ref | C val). For a tuple,
 * MATCHTYPE_ACCEPT can be wrong: each pair of elements is checked alone, so the
 * pattern may take no value. When is_matchtype_codegen() denies a case that
 * this function accepts, a case generated as never matching can miss a value.
 *
 * MATCHTYPE_DENY_EPH means that a pattern can't have the type, and says nothing
 * about the values. Any other result means that no value can match, or only
 * values that the pattern can't safely take. With `indet` set, the caller must
 * not rely on the result, whatever it is.
 */
matchtype_t is_matchtype_some_value(ast_t* operand, ast_t* pattern,
  match_indet_t* indet, pass_opt_t* opt);

// TODO(#8616): remove with the subtype checks that exist only for a match.
/**
 * The result of is_matchtype() with the subtype checks alone, without
 * could_overlap: two nominal types that the subtype checks don't relate give
 * REJECT. Reports no errors.
 */
matchtype_t is_matchtype_subtype_only(ast_t* operand, ast_t* pattern,
  pass_opt_t* opt);

// What a check that stopped before it decided was for. The advice in its error
// depends on this.
typedef enum
{
  STOPPED_MATCH,       // A pattern that is an error if the types can match.
  STOPPED_CASE,        // A case to generate, whatever the answer is.
  STOPPED_FALLTHROUGH, // A fall-through that is an error if they can match.
  STOPPED_COMPARE      // A trace or a test to generate, whatever the answer is.
} stopped_check_t;

/**
 * Adds to `frame`, at `at`, why the check of the types `a` and `b` can stop
 * before it decides, and how to change the program so that it compiles. `a` and
 * `b` can be NULL.
 */
void matchtype_note_stopped(errorframe_t* frame, ast_t* at,
  stopped_check_t check, ast_t* a, ast_t* b, pass_opt_t* opt);

/**
 * Adds to `frame`, at `at`, the two types of `indet`, which is set, each in a
 * frame of its own.
 */
void matchtype_note_indet(errorframe_t* frame, ast_t* at,
  match_indet_t* indet, pass_opt_t* opt);

#ifndef PONY_NDEBUG
// TODO(#8616): remove the log with the subtype checks that it compares.
/**
 * Whether the environment variable PONY_OVERLAP_LOG is set. When it is, the
 * match checks print a line to stderr for each pair of types on which
 * could_overlap and the subtype checks disagree.
 */
bool matchtype_log_enabled(void);

/**
 * Prints a line for a pair of types on which could_overlap and the subtype
 * checks disagree: the check (`site`), the kind of disagreement, the check's
 * result (`outcome`), whether the check runs where an `iftype` narrows a type
 * parameter, the position of `pattern`, and both types.
 */
void matchtype_log_overlap(const char* site, const char* kind,
  const char* outcome, ast_t* operand, ast_t* pattern, pass_opt_t* opt);
#endif

/**
 * Returns the number of union-pattern matches that this thread has computed
 * without reusing an earlier result. A debug build also computes a reused
 * result again to check it. Those computations are not counted, but results
 * they record can be reused later, so a debug count can be lower than a
 * release count.
 */
size_t matchtype_union_match_count(void);

PONY_EXTERN_C_END

#endif
