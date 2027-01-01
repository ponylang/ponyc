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
 * when a type alias doesn't unfold.
 *
 * Otherwise the capabilities decide. Return ACCEPT when an object of type
 * operand_type can safely be used as a pattern_type. This is an important
 * restriction to maintain capability safety. If operand_type is "Foo box" then
 * "Foo ref" is a subtype of that, but not one that we can safely use. This
 * complication exists because capabilities cannot be recovered at runtime and
 * must be handled entirely at compile time.
 *
 * Return DENY_CAP when the capabilities don't fit, such as an operand_type of
 * "Foo box" and a pattern_type of "Foo ref", or when a viewpoint has no bound
 * and the underlying types are not proved disjoint. This is to prevent a match
 * that could be detected with runtime information but would actually violate
 * the capability guarantees. DENY_CAP doesn't prove that a value can have both
 * types. It means that the compiler found no proof that none can, and that the
 * capabilities don't fit. When DENY_CAP is returned, no matching is allowed,
 * even if some other is_matchtype() relationship exists.
 *
 * Each pass, code generation included, applies the same rule. When errorf
 * isn't NULL and neither of two types is a subtype of the other, the errors can
 * include a note that the compiler can't rule out a match, or that the check
 * stopped before it decided.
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
 * 1. An intersection operand accepts when any member accepts and no member
 *    rejects, because a value of an intersection has every member's type.
 * 2. Matching a top type against a tuple pattern, or against a type parameter
 *    that can be bound to a tuple, skips pairwise alias compatibility across
 *    tuple elements.
 * 3. Matching a tuple against a nominal pattern returns MATCHTYPE_REJECT (so
 *    is_extractable() returns MATCHTYPE_ACCEPT when operand is a union of a
 *    tuple with incompatible element capabilities and an accepting nominal
 *    member).
 * 4. Matching a viewpoint that has no upper bound, and whose right side can be
 *    an empty interface, against a tuple returns MATCHTYPE_REJECT rather than
 *    MATCHTYPE_DENY_CAP when an element rejects and no element denies.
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

// TODO(#8086): remove with the probes in gentrace.c, which use this.
/**
 * The result of is_extractable() with subtype checks instead of could_overlap.
 * Two nominal types give REJECT when neither is a subtype of the other,
 * ignoring their own capabilities, unless both are traits or interfaces that
 * aren't bare. They also give REJECT when that check stops before it decides.
 * The caller isn't told of a stop, so it must call is_extractable() too.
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
 * same object, for every capability each can have. `this`, or a type parameter
 * that can only be one concrete type, takes the same capability in both types.
 * A type parameter that can be a union doesn't. Returns false when a capability
 * can't be determined.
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

/**
 * Same as is_matchtype_with_consumed_pattern() with no error frame, for code
 * generation. A pattern there always has a type that can be consumed, so this
 * never returns MATCHTYPE_DENY_EPH. `indet` receives a pair of types whose
 * check stopped before it decided and that the result rests on, if there is
 * one, as for is_extractable(). Code generation must not generate a case from a
 * result with `indet` set, MATCHTYPE_ACCEPT included. The caller frees `indet`
 * with match_indet_clear.
 *
 * The expression pass has checked the same match for every type argument. So a
 * MATCHTYPE_DENY_CAP here means that it accepted an unsafe match by mistake, or
 * that the match is safe and this check can't show it: see report_unsafe_case
 * in genmatch.c. Code generation reports both as an error.
 */
matchtype_t is_matchtype_codegen(ast_t* operand, ast_t* pattern,
  match_indet_t* indet, pass_opt_t* opt);

/**
 * Same as is_matchtype_codegen(), without consuming `pattern` with
 * consume_binding_type().
 */
matchtype_t is_matchtype_codegen_direct(ast_t* operand, ast_t* pattern,
  match_indet_t* indet, pass_opt_t* opt);

/**
 * Returns a new type that has every value of `type`, a type parameter or a
 * viewpoint on one, whatever the type argument is. This is the bound of the
 * type parameter, seen through the viewpoint: `#any` for a type parameter
 * without a constraint. For a bound that is an intersection holding a union, it
 * is a union of the types that the bound allows. Returns NULL if `type` is
 * another type, or if the type parameter has a constraint without a bound.
 *
 * Also returns NULL for such an intersection if it allows no type, if the
 * capability of the type parameter already has a viewpoint, if there are too
 * many choices of one member from each union in it, or if the call comes from a
 * check that already goes through such choices. Sets `limited` to true if there
 * are too many. `limited` can be NULL.
 */
ast_t* matchtype_bound(ast_t* type, bool* limited, pass_opt_t* opt);

// The result of a check of one member of a union pattern.
typedef enum
{
  MEMBER_PASS,
  MEMBER_FAIL,
  MEMBER_INDET // The check stopped before it decided.
} member_check_t;

/**
 * Checks `operand` against `member`, a member of a union pattern or a type in
 * the bound of such a member. `arg` is the argument given to
 * matchtype_check_members().
 */
typedef member_check_t (*member_check_fn)(ast_t* operand, ast_t* member,
  void* arg, pass_opt_t* opt);

/**
 * Puts Bool in place of each of its two values, TK_BOOL_TRUE and TK_BOOL_FALSE,
 * in `type`.
 */
void matchtype_restore_bool(ast_t* type);

/**
 * Returns false only if the compiler can show that no value has the type
 * `type`, such as (A & Tr) for a class A that isn't a Tr. The alternatives of a
 * type parameter can be like that. `type` can have the two values of Bool as
 * separate types.
 */
bool matchtype_may_have_values(ast_t* type, pass_opt_t* opt);

typedef enum
{
  TAKES_NONE,
  TAKES_SOME, // Maybe some. The check can't rule out none or all of them.
  TAKES_ALL
} takes_t;

/**
 * How many of the values of the type `tuple` the type `member` matches.
 * `member` isn't a union or an alias of one. Either type can have the two
 * values of Bool as separate types. An element without values doesn't rule out
 * `member`, but another element still can.
 */
takes_t matchtype_takes(ast_t* tuple, ast_t* member, pass_opt_t* opt);

/**
 * Whether the caller of matchtype_leaf_to_split can split `leaf`. `arg` is the
 * argument given to that function. The search ends at the first leaf for which
 * this returns true.
 */
typedef bool (*can_split_fn)(ast_t* leaf, void* arg, pass_opt_t* opt);

/**
 * Finds the part of `tuple` to split next in a check against the union
 * `pattern`. A leaf is an element of `tuple`, or of a tuple in it, that isn't a
 * tuple itself. Returns the first leaf that `can_split` accepts and whose split
 * can change the result, or NULL if there is none. If `can_split` is NULL, only
 * a union can be split. The leaf is a node in `tuple`, so the caller can
 * replace it there.
 *
 * A split can't change the result if every member of `pattern` that can match
 * the tuple is a tuple that has all values of the leaf in the same place: then
 * each type that the leaf can be fits there too.
 *
 * This changes `tuple`: it replaces an alias by the type that it stands for. So
 * pass a copy. `pattern` can have aliases.
 */
ast_t* matchtype_leaf_to_split(ast_t* tuple, ast_t* pattern,
  can_split_fn can_split, void* arg, pass_opt_t* opt);

/**
 * Checks `operand`, which isn't a union or an alias of one, against each member
 * of the union `pattern` with `check`. A member that doesn't pass doesn't count
 * if another member covers it. Member A covers member B when A passes,
 * `operand` matches A, and the compiler can show that A matches every value of
 * `operand` that B can match. The compiler can't always show that when A is an
 * intersection or a tuple, or has a type parameter. A type parameter, or a
 * viewpoint on one, also passes if two things hold. Each type in its bound
 * passes or is covered, and no tuple that the compiler checks for the bound is
 * unsafe to take out of `operand`. is_matchtype() applies this rule to a member
 * that denies, and A must then also cover B for each type argument for which B
 * is denied.
 *
 * A tuple is checked as it is. If one with unions in its elements doesn't pass,
 * the caller can check the tuple again with a union replaced by each of its
 * members.
 *
 * If `failed` isn't NULL and the result is MEMBER_FAIL, sets `failed` to a
 * member of the pattern that doesn't pass and isn't covered.
 *
 * The caller writes out the aliases of unions in the pattern (see
 * typealias_flatten()), so that their members can cover others and be covered.
 */
member_check_t matchtype_check_members(ast_t* operand, ast_t* pattern,
  member_check_fn check, void* arg, ast_t** failed, pass_opt_t* opt);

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
