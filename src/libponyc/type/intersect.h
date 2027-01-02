#ifndef TYPE_INTERSECT_H
#define TYPE_INTERSECT_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

/**
 * Whether each argument for a parameter of type `sub` fits one of type `super`,
 * but not the other way around. A parameter gets a consumed argument, so a
 * `C iso` parameter takes fewer arguments than a `C ref` one.
 */
bool takes_fewer(ast_t* sub, ast_t* super, pass_opt_t* opt);

/**
 * Narrows `*cap` and `*eph` to the capability of a value that also has `other`
 * and `other_eph`. Returns false if there is none, and `*cap` has no meaning
 * then. Both must come from cap_aliasing. An iso^ or a trn^ counts as going
 * only with itself, although its value also fits other capabilities.
 */
bool cap_meet(token_id* cap, token_id* eph, token_id other,
  token_id other_eph);

typedef enum isect_use_t
{
  // The types that methods return.
  ISECT_OF_RESULTS,
  // The types that methods take, for an argument or a new function's parameter
  // that gets its type from them.
  ISECT_OF_PARAMS,
  // The types that eq methods take, for the operand of a match. A match only
  // checks a value against the intersection, so one of several equivalent types
  // is enough for a branch.
  ISECT_OF_EQ_PARAMS
} isect_use_t;

/**
 * What the intersection of several types gives. Where all parts of a type have
 * to have a value, a later answer counts more than an earlier one.
 */
typedef enum isect_t
{
  ISECT_TYPE,
  // The types have no intersection.
  ISECT_CONFLICT,
  // ponyc can't tell whether the types have an intersection.
  ISECT_UNDECIDED,
  // No value has all the types.
  ISECT_NO_VALUE,
  // The types have too many combinations to check.
  ISECT_TOO_MANY
} isect_t;

/**
 * Sets `*result` to the intersection of the `count` types in `types`, or to
 * NULL if there is none, and returns why. This makes a type. check_isect_types
 * (isect.h) checks one that a program has.
 *
 * This is not the same as type_join for each two of them: two types can have no
 * intersection while a third one leaves no value for the branch that they
 * conflict in. The order of the types doesn't matter. If there are almost too
 * many combinations, the names of the types can. The caller frees `*result`.
 */
isect_t type_intersect_all(pass_opt_t* opt, isect_use_t use, ast_t** types,
  size_t count, ast_t** result);

PONY_EXTERN_C_END

#endif
