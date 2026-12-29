#ifndef TYPE_TYPE_GROWTH_H
#define TYPE_TYPE_GROWTH_H

#include <platform.h>
#include "../ast/ast.h"

PONY_EXTERN_C_BEGIN

/**
 * Whether the types that a subtype check of `sub` and `super` goes through
 * might grow forever, as they do for `fun grow(): Grow[Wrap[A]]` in
 * `class Grow[A]`. If it returns false, there's a finite number of them, but
 * that number can be exponential in the number of type parameters.
 *
 * This doesn't run the check, so it can return true for types that stop
 * growing. The check may never get to the method that makes them grow, or the
 * definition may only seem to do so: `fun f(): C[(A | U8)]` in `class C[A]`
 * counts as growing, but no union gets larger than `(A | U8)`. The answer
 * doesn't depend on the order of the methods.
 *
 * The answer is the same whether or not the definitions have the methods that
 * they inherit yet.
 */
bool types_might_grow_forever(ast_t* sub, ast_t* super);

PONY_EXTERN_C_END

#endif
