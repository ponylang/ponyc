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
 * As fold_value, but equivalent tuples stay apart. Use this if more members
 * follow, because all equivalent tuples have to be joined together.
 * `undecided` can't be NULL.
 */
bool fold_value_keep_tuples(ast_t** astp, bool* undecided, pass_opt_t* opt);

/**
 * Folds several types as fold_as_value does, and remembers what it finds out
 * about the aliases in them. Each type parameter in those types has to stay
 * until value_folder_free.
 */
typedef struct value_folder_t value_folder_t;

value_folder_t* value_folder_make(pass_opt_t* opt);
ast_t* value_folder_fold(value_folder_t* folder, ast_t* type);

/** `folder` can be NULL. */
void value_folder_free(value_folder_t* folder);

/**
 * Whether `type` can stand for a tuple, or for a union or an intersection with
 * one in it. This doesn't open an alias. It goes by AST_FLAG_NO_TUPLE, so a
 * true result can be wrong. A type parameter counts as a type without a tuple.
 */
bool can_have_tuple(ast_t* type);

/**
 * Set AST_FLAG_NO_TUPLE on the definitions of type aliases that need it. `defs`
 * has the `count` aliases that don't have it yet.
 */
void mark_aliases_without_tuples(ast_t** defs, size_t count);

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
 * As fold_as_held, for a step that makes the type of a new value, such as an
 * alias or a `.>`: a union that loses a member also keeps only one of the
 * members that are the same type. So a `(C iso^ | C tag | C tag)` is a `C tag`.
 */
ast_t* fold_as_held_step(ast_t* type, pass_opt_t* opt);

/**
 * Whether `a` and `b` are the same type, also as type arguments. Two types that
 * are subtypes of each other can still be different ones, such as
 * `(U8 | Any val)` and `Any val`.
 */
guard_rel_t is_same_written_type(ast_t* a, ast_t* b, pass_opt_t* opt);

/**
 * Keep one of the members of the union `*astp` that are the same type. An alias
 * in it is replaced by its members if it shares one with the rest of the union.
 * If one member is left, `*astp` becomes that member. If the compiler can't
 * decide whether two are the same type, both stay, and `*undecided` is set
 * unless it is NULL. Use this only for a union that no source states, such as
 * one in which a conversion changed the capability of a member, or left one
 * out. Any other union keeps its members, as the source states them.
 */
void merge_same_members(ast_t** astp, bool* undecided, pass_opt_t* opt);

/**
 * Remove each member of the union `ast` for which another one is more specific
 * (guard_type_is_more_specific), and if `as_value`, each one that is a strict
 * subtype of another one. The order of the members doesn't matter. An alias for
 * a union counts as its members, and stays as it's written if all of them do.
 * At least one member stays. `undecided` can't be NULL. Sets `*undecided` if
 * the compiler can't decide whether one that stays should go, but if
 * `as_value`, not if it only can't decide which one is more specific. Use this
 * only for a union that no source states.
 */
void drop_replaced_members(ast_t* ast, bool as_value, bool* undecided,
  pass_opt_t* opt);

/**
 * If the union `*astp` has only one member left, replace it with that member,
 * with the flags for a type that is written as a union. Returns whether it did.
 */
bool union_replace_only_member(ast_t** astp);

/**
 * Keep one of the members of the intersection `*astp` that are the same type
 * after a change to its members, such as a fold. If one member is left, `*astp`
 * becomes that member. With `type B is (A & (A | C))` and so on, where the
 * union folds to `A`, the type would otherwise double in size at each level.
 */
void merge_isect_members(ast_t** astp);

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
