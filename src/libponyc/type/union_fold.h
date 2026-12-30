#ifndef TYPE_UNION_FOLD_H
#define TYPE_UNION_FOLD_H

#include <platform.h>
#include "guard.h"
#include "../ast/ast.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

/**
 * Which members of a union count where code uses a value of it.
 *
 * A union that the source states keeps all of its members: a type argument
 * needs them, because `Box[(C ref | C box)]` and `Box[C box]` are different
 * types. But a value of `(C ref | C box)` is a value of `C box`. The functions
 * here leave out the members that a use of the value doesn't need. They look at
 * the unions in a type, in its members and elements, and in what its aliases
 * and viewpoints stand for, but not in type arguments or in the signatures of
 * lambda types.
 *
 * An alias that a function changes nothing in stays an alias. All aliases in
 * one union are compared together, so a member of one alias can make a member
 * of another one redundant.
 *
 * A subtype check can end without an answer. If the result depends on such a
 * check, a function sets `*undecided`, and leaves the members that it can't
 * decide on in the type. `undecided` can be NULL. The caller then can't tell
 * whether the result has such members.
 *
 * These compare types, so they need the traits pass.
 */

/**
 * Leave out each member of a union in `*astp` that is a strict subtype of
 * another one, keep one of the members that are the same type, and join
 * equivalent tuples (type_join_equivalent_tuples). Returns whether that changed
 * the type.
 */
bool fold_value(ast_t** astp, bool* undecided, pass_opt_t* opt);

/**
 * Set AST_FLAG_NEVER_RELATED, AST_FLAG_RELATED_MEMBERS and
 * AST_FLAG_UNDECIDED_MEMBERS on the definitions of type aliases that need them.
 * `defs` has the `count` aliases that don't have their flags yet. Their bodies
 * have to be final. Until this has run, the other functions here take a
 * reference to an alias as one in which nothing is redundant, unless the alias
 * has type parameters or the reference has a capability, a `!` or a `^`.
 */
void mark_related_aliases(ast_t** defs, size_t count, pass_opt_t* opt);

/**
 * Whether no type with the definition `def` is a subtype of one with the
 * definition `other`, because that is concrete and another definition. Most
 * pairs in a large union of classes are like that, and this is cheaper than the
 * subtype check. A NULL definition is unknown.
 */
bool defs_are_unrelated(ast_t* def, ast_t* other);

/**
 * Return `type` as fold_value changes it. Returns `type` itself if that is the
 * same, and otherwise a new tree that the caller frees with
 * ast_free_unattached.
 *
 * Use this to find out what code can do with a value. The result can lack
 * members of a type that the source states, and a type argument needs those. So
 * don't make it the type of an expression that has a stated type and whose type
 * can become a type argument.
 */
ast_t* fold_as_value(ast_t* type, bool* undecided, pass_opt_t* opt);

/**
 * `type` without each member that is always ephemeral and is a strict subtype
 * of another one: `C val` for `(C iso^ | C val)`. A field, a parameter, a
 * local, a capture or an array element has this type if its stated type is
 * `type`, or if it gets its type from a value of `type`. This also joins
 * equivalent tuples. Call it before an alias or a viewpoint changes the members
 * (see also alias_held in alias.h). The result is as for fold_as_value.
 *
 * A member that is ephemeral for only some type arguments stays, as `A` does in
 * `(A | C tag)` for `A: C #any*`: for another type argument, the union needs
 * it.
 */
ast_t* fold_as_held(ast_t* type, bool* undecided, pass_opt_t* opt);

/**
 * `type`, an expected type, without each member that is a strict subtype of
 * another one with the same base structure: `Array[U8] box` for
 * `(Array[U8] val | Array[U8] box)`. Two types have the same base structure if
 * only a capability, a `!`, a `^` or a viewpoint makes them different. A member
 * with another structure stays, however wide the others are, because it can be
 * the one that says what an array literal or a lambda is: `Array[U8] val` in
 * `(Array[U8] val | Any val)`. The result is as for fold_as_value.
 */
ast_t* fold_as_expected(ast_t* type, bool* undecided, pass_opt_t* opt);

/**
 * Whether `type` has an arrow with a tuple, a union or an intersection written
 * directly on its right side. The definition of an alias can, and so can a type
 * argument that leads to a recursive alias (viewpoint_reduce). Any other type
 * has an arrow to each member instead. The subtype check can't compare such an
 * arrow.
 */
bool has_viewpoint_of_members(ast_t* type);

/**
 * Answers a question about one type for value_all_hold. `type` isn't a union,
 * an intersection, a tuple or an alias, or a viewpoint for which viewpoint_open
 * gives another type. `env` is what the caller gave to value_all_hold.
 */
typedef guard_rel_t value_test_t(ast_t* type, void* env, pass_opt_t* opt);

/**
 * Whether `test` holds for every part of a value of `type`: for each element of
 * a tuple, each member of an intersection, and each member of a union that
 * fold_value would keep. An undecided subtype check makes no difference if each
 * answer to it gives the same result. So this can have an answer where
 * fold_as_value can't decide which members to keep.
 */
guard_rel_t value_all_hold(ast_t* type, value_test_t* test, void* env,
  pass_opt_t* opt);

PONY_EXTERN_C_END

#endif
