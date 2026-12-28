#ifndef TYPE_ISECT_H
#define TYPE_ISECT_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

/**
 * Checks the intersection types that `ast`, a TK_ISECTTYPE or a
 * TK_TYPEALIASREF in the tree, puts in the program: every member must be a
 * trait or an interface, and all of them must have the same capability and
 * ephemerality. Reports an error and returns false for one that breaks a
 * rule. An `&` in a provides list or a constraint is not an intersection
 * type, so it passes. An `&` in a type alias's definition passes too, also one
 * in the signature of a lambda type there, because the check covers each use of
 * the alias.
 */
bool check_isect_types(pass_opt_t* opt, ast_t* ast);

/**
 * Checks the intersection types in the expansion of `ref`, an alias reference
 * that a viewpoint was applied to. A viewpoint can turn `(C & C)` into `C`, so
 * the tree no longer shows that a class was a member. Outside nominal types,
 * this checks only what kind of type each member is, because the viewpoint
 * changes the capabilities there.
 *
 * Inside nominal types, a viewpoint can be a type parameter of an alias. Then
 * this leaves the capabilities to the uses of the alias, unless `ref` is from
 * the constraint of an alias's type parameter (`in_alias_constraint`).
 */
bool check_viewed_alias_isects(pass_opt_t* opt, ast_t* ref,
  bool in_alias_constraint);

/**
 * Checks the intersection types in the signature of `type`, a nominal type in a
 * provides list, if it is a lambda type from an alias. The flatten pass puts
 * the expansion of an alias in the list, so there is no alias reference to
 * check. Reports an error at the type that provides it.
 */
bool check_provided_lambda_isects(pass_opt_t* opt, ast_t* type);

/**
 * Whether every intersection type in `type`, the type of a value, follows the
 * rules that check_isect_types checks. Also true if an alias for a lambda type
 * makes `type` too complex to check. Reports nothing.
 */
bool isect_types_valid(ast_t* type, pass_opt_t* opt);

/**
 * The same as isect_types_valid, but the type arguments of nominal types, and
 * the signatures of lambda types, can have any intersection.
 */
bool isect_types_valid_outside_typeargs(ast_t* type, pass_opt_t* opt);

PONY_EXTERN_C_END

#endif
