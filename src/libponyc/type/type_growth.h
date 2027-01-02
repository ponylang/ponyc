#ifndef TYPE_TYPE_GROWTH_H
#define TYPE_TYPE_GROWTH_H

#include <platform.h>
#include "../ast/ast.h"

PONY_EXTERN_C_BEGIN

typedef enum
{
  /// There's a finite number of types, and the check can't get to a method with
  /// an iftype guard. The number can be exponential in the number of type
  /// parameters.
  TYPE_GROWTH_FINITE,

  /// There's a finite number of types, and the check might get to a method with
  /// an iftype guard.
  TYPE_GROWTH_FINITE_GUARDED,

  /// The types might grow forever, as they do for `fun grow(): Grow[Wrap[A]]`
  /// in `class Grow[A]`.
  TYPE_GROWTH_FOREVER
} type_growth_t;

/**
 * How the types that a subtype check of `sub` and `super` goes through grow.
 *
 * This doesn't run the check, so it can return TYPE_GROWTH_FINITE_GUARDED if
 * the check never gets to the guard, and TYPE_GROWTH_FOREVER if it never gets
 * to the method that makes the types grow. The answer doesn't depend on the
 * order of the methods.
 *
 * `fun f(): C[(A | U8)]` in `class C[A]` doesn't make the types grow forever,
 * because a union drops a member that it has already. But a union that is
 * written through a type alias, `iso->A` and `trn->A` count as growth, so the
 * result can be TYPE_GROWTH_FOREVER for types that stop growing.
 *
 * The answer is the same whether or not the definitions have the methods that
 * they inherit yet.
 */
type_growth_t types_growth(ast_t* sub, ast_t* super);

PONY_EXTERN_C_END

#endif
