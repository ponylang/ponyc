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
  MATCHTYPE_DENY_NODESC
} matchtype_t;

/**
 * Determine if we can match on operand_type and extract a pattern_type.
 *
 * Return ACCEPT if there exists a type which is all of:
 * 1. A subtype of operand_type.
 * 2. A type that an object of type operand_type can be safely used as. This is
 *    an important restriction to maintain capability safety. If operand_type
 *    is "Foo box" then "Foo ref" is a subtype of that, but not one that we can
 *    safely use.
 *    This complication exists because capabilities cannot be recovered at
 *    runtime and must be handled entirely at compile time.
 * 3. A subtype of pattern_type.
 *
 * Return DENY_CAP if no such type can exist, but one could if capabilities were
 * ignored. For example an operand_type of "Foo box" and a pattern_type of
 * "Foo ref". This is to prevent a match that could be detected with runtime
 * information but would actually violate the capability guarantees.
 * When DENY_CAP is returned, no matching is allowed, even if some other
 * is_matchtype() relationship exists.
 *
 * Return DENY_NODESC if no such type can exist, due to either type lacking
 * a type descriptor, like a struct.
 *
 * Return REJECT if no such type can exist.
 */
matchtype_t is_matchtype(ast_t* operand, ast_t* pattern, errorframe_t* errorf,
  pass_opt_t* opt);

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
 * Other results have the same meaning as for is_matchtype(). Reports no errors.
 */
matchtype_t is_extractable(ast_t* operand, ast_t* pattern, pass_opt_t* opt);

/**
 * Whether two distinct references with types `a` and `b` can refer to the
 * same object, for every capability each can have. A type parameter or `this`
 * that appears in both types takes the same capability in each. Returns false
 * when a capability can't be determined.
 */
bool is_alias_compat_type(ast_t* a, ast_t* b, pass_opt_t* opt);

/**
 * Same as is_matchtype(), but first consumes the pattern type with
 * consume_binding_type(), and returns MATCHTYPE_REJECT if that returns NULL.
 * If the pattern type is rejected only because it, or an element of it, is
 * `iso^` or `trn^` for some type arguments or receiver, and errorf isn't NULL,
 * adds a note that says why.
 */
matchtype_t is_matchtype_with_consumed_pattern(ast_t* operand, ast_t* pattern, errorframe_t* errorf,
  pass_opt_t* opt);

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
