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

typedef enum isect_use_t
{
  // The types that methods return.
  ISECT_OF_RESULTS,
  // The types that methods take, for an argument that gets its type from them.
  ISECT_OF_PARAMS,
  // The types that eq methods take, for the operand of a match. A match only
  // checks a value against the intersection, so one of several equivalent types
  // is enough for a branch.
  ISECT_OF_EQ_PARAMS
} isect_use_t;

/**
 * The intersection of the `count` types in `types`, or NULL if it isn't valid.
 * This makes a type. check_isect_types (isect.h) checks one that a program has.
 * This is not the same as type_join for each two of them: two types can have no
 * intersection while a third one leaves no value for the branch that they
 * conflict in. It's NULL too if the types have too many branches, which doesn't
 * depend on their order. The caller frees the intersection.
 */
ast_t* type_intersect_all(pass_opt_t* opt, isect_use_t use, ast_t** types,
  size_t count);

PONY_EXTERN_C_END

#endif
