#ifndef TYPE_TYPEALIAS_H
#define TYPE_TYPEALIAS_H

#include <platform.h>
#include "../ast/ast.h"

PONY_EXTERN_C_BEGIN

/**
 * Unfold a TK_TYPEALIASREF until its head is no longer an alias.
 * Applies the cap and ephemeral modifiers to the alias definition, reifies
 * it with the stored type arguments, and follows chained aliases (e.g.,
 * `type A is B; type B is (U64, U64)`) so the returned head is always
 * a concrete type node (TK_NOMINAL, TK_UNIONTYPE, TK_TUPLETYPE, etc.)
 * — never another TK_TYPEALIASREF.
 *
 * Termination: PASS_TYPEALIAS_RECURSION rejects bare alias-only cycles,
 * and constructive recursion threads through a TK_NOMINAL typearg
 * position whose head isn't an alias, so the loop reaches a non-alias
 * head in finite steps for any input that passed legality. As a
 * defense against a legality-pass bug that lets an alias-only cycle
 * through, the implementation tracks the alias references it has reached
 * (definition and type arguments) and aborts
 * with a source-positioned compiler-internal-error if a cycle is
 * detected. May only be called after PASS_TYPEALIAS_RECURSION has run.
 *
 * Returns a newly allocated AST node, or NULL if reification fails.
 * Caller must free a non-NULL result with ast_free_unattached.
 */
ast_t* typealias_unfold(ast_t* typealiasref);

/**
 * The name of a type parameter that a capability on this type would apply to,
 * or NULL if there is none. A capability on a type applies to the type itself,
 * to each member of a union or intersection, to the right side of an arrow,
 * and to the same positions of a type alias once unfolded. It doesn't apply to
 * a nominal type's type arguments or to a tuple's elements. The returned name
 * is interned, so it stays valid after `type` is freed. May only be called
 * after PASS_TYPEALIAS_RECURSION has run.
 */
const char* typealias_cap_typeparam_name(ast_t* type);

PONY_EXTERN_C_END

#endif
