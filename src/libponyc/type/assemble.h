#ifndef TYPE_ASSEMBLE_H
#define TYPE_ASSEMBLE_H

#include <platform.h>
#include "../ast/ast.h"
#include "cap.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

/**
 * Creates an AST node for a builtin type.
 * Validates the type.
 */
ast_t* type_builtin(pass_opt_t* opt, ast_t* from, const char* name);

/**
 * Same as above, but with typeargs.
 * Validates the type.
 */
ast_t* type_builtin_args(pass_opt_t* opt, ast_t* from, const char* name,
  ast_t* typeargs);

/**
 * For some type A, creates the nominal type Pointer[A].
 */
ast_t* type_pointer_to(pass_opt_t* opt, ast_t* to);

/**
 * Creates an AST node for a module and type.
 * Does not validate the type.
 */
ast_t* type_sugar(ast_t* from, const char* module, const char* name, pass_opt_t* opt);

/**
 * Same as above, but with typeargs.
 * Does not validate the type.
 */
ast_t* type_sugar_args(ast_t* from, const char* module, const char* name,
  ast_t* typeargs, pass_opt_t* opt);

/**
* Add a branch type to a control structure type. This takes ownership of
* `control_type`: use only the result afterwards. If `control_type` has a
* parent, it isn't freed, but a literal one is changed in place. The result is
* `control_type`, the branch's own type, or a new tree, so free it only with
* ast_free_unattached. If the branch's type is an error, that is the result.
*/
ast_t* control_type_add_branch(pass_opt_t* opt, ast_t* control_type,
  ast_t* branch);

/**
* Add `type`, the type of a value that leaves a control structure and isn't a
* literal, to the control structure's type. This takes ownership of both types,
* as type_union_owned does. The result is `control_type`, `type` itself, or a
* new tree.
*/
ast_t* control_type_add_type(pass_opt_t* opt, ast_t* control_type,
  ast_t* type);

/**
 * Whether a union or intersection that has `other` doesn't need `member`. `t`
 * is TK_UNIONTYPE or TK_ISECTTYPE. A union drops a strict subtype of another
 * member, an intersection drops a strict supertype of another member, and both
 * drop a type that is the same as another member. Two types that are subtypes
 * of each other but aren't the same both stay, because they can have different
 * parameter names and default arguments, and dropping one would make the order
 * of the members matter. That is also so for two tuples; in a union,
 * type_join_equivalent_tuples joins those. If `member` or `other` is itself a
 * `t`, or an alias for one, this is true if each of the members that
 * guard_typeexpr_members gives for `member` is dropped for one of those it
 * gives for `other`. A member is kept if dropping it for `other` would erase a
 * viewpoint origin whose declared constraints are unsatisfiable or undecided,
 * or an uninstantiated type-alias parameter (or a parameter depending on one)
 * used as a viewpoint origin.
 */
bool typeexpr_drops_member(token_id t, ast_t* member, ast_t* other,
  pass_opt_t* opt);

/**
 * Like typeexpr_drops_member, and when `indeterminate` is non-NULL,
 * initializes `*indeterminate` to false on entry and sets `*indeterminate` to
 * true if the result is false because a subtype check stopped as indeterminate.
 */
bool typeexpr_drops_member_noting_indeterminate(token_id t, ast_t* member,
  ast_t* other, bool* indeterminate, pass_opt_t* opt);

/**
 * Returns whether `ast` is a compiler-built constraint type: `ast` is marked
 * `AST_FLAG_SYNTHESIZED` and sits under a `TK_TYPEPARAM`, directly or through
 * unions and intersections.
 */
bool typeexpr_in_built_constraint(ast_t* ast);

/**
 * Splices `child`'s members into its parent when both are `TK_UNIONTYPE`, or
 * when both are `TK_ISECTTYPE` without `AST_FLAG_MODIFIED_SUBJECT` or
 * `typeexpr_in_built_constraint`. Flattens nested members of the same kind to
 * any depth under the same condition, keeping the parent node and its flags.
 * Returns the last sibling in the spliced range, or `child` if nothing
 * changed.
 */
ast_t* typeexpr_hoist_same_kind_child(ast_t* child);

/**
 * `type`, a union, with one tuple in place of equivalent ones, or NULL if there
 * is nothing to replace. The tuple has the union of the elements at each
 * position. Two tuples stay if they have different structs or different bare
 * types at one position, because those can't be in a union.
 *
 * With `exact`, for a type that is or can become a constraint or a type
 * argument, two tuples are joined only if they also admit the same types as a
 * constraint. The unions in the new elements then have the members of both, and
 * the caller folds them.
 *
 * With `keep_aliases`, for a part of a tuple or of a type argument, this
 * doesn't open the aliases in `type`, so a tuple that an alias names isn't
 * joined. The elements of a new tuple keep their aliases too. The type of a
 * value that comes from there has them joined.
 *
 * The result is a union with the members of the unions in `type`, and without
 * `keep_aliases`, also of the aliases, but a recursive alias without a tuple
 * stays. It can have a single member, members that others make redundant, and
 * tuples that can only be joined now, so the caller folds it again. If the only
 * tuples to join are in one member of `type`, the result is NULL. The caller
 * frees the result.
 */
ast_t* type_join_equivalent_tuples(pass_opt_t* opt, bool exact,
  bool keep_aliases, ast_t* type);

/**
 * Whether `type`, a union, is in an element of a tuple or in a type argument,
 * so that `keep_aliases` for type_join_equivalent_tuples has to be true.
 */
bool type_join_keeps_aliases(ast_t* type);

/**
 * Whether `a` and `b` are subtypes of each other.
 */
bool types_are_equivalent(ast_t* a, ast_t* b, pass_opt_t* opt);

/**
 * The union or the intersection, by `t`, of `a` and `b`, of which one is a
 * subtype of the other. Two equivalent tuples become one, with the union or the
 * intersection of each two elements, also inside a union. If there is no such
 * tuple, a union has both, and an intersection isn't valid. NULL if the type
 * isn't valid: a union can't have a struct or a bare type as a member, and an
 * intersection can't have a class either. Also NULL if two members are too
 * large to find out whether one is more specific.
 *
 * If one is more specific (see guard_type_is_more_specific), such as Array[A]
 * and not Array[F64] in an `iftype A <: F64`, it's that one, unless dropping
 * the other would erase a viewpoint origin whose declared constraints are
 * unsatisfiable or undecided, or an uninstantiated type-alias parameter (or a
 * parameter depending on one) used as a viewpoint origin. The caller frees the
 * result.
 *
 * With `is_param`, `a` and `b` are the types of a parameter of two methods. An
 * intersection of unions is less strict then: see intersect_unions.
 */
ast_t* type_join(pass_opt_t* opt, token_id t, bool is_param, ast_t* a,
  ast_t* b);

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
 * This is not the same as type_join for each two of them: two types can have no
 * intersection while a third one leaves no value for the branch that they
 * conflict in. It's NULL too if the types have too many branches, which doesn't
 * depend on their order. The caller frees the intersection.
 */
ast_t* type_intersect_all(pass_opt_t* opt, isect_use_t use, ast_t** types,
  size_t count);

/**
 * Build a type that is the union of these two types.
 */
ast_t* type_union(pass_opt_t* opt, ast_t* l_type, ast_t* r_type);

/**
 * Like type_union, but takes ownership of both types. It frees each one that
 * isn't the result, unless it has a parent.
 */
ast_t* type_union_owned(pass_opt_t* opt, ast_t* l_type, ast_t* r_type);

/**
 * The type of an expression whose value has either of these two types, as with
 * the branches of an `if`. If both are the same type, also as type arguments,
 * it's that type, with all of its members. Otherwise, no part of the source
 * states the union, so it has no redundant members (fold_as_value). To combine
 * more than two types, use this for each next one: the order makes no
 * difference. If the compiler can't tell which members are redundant,
 * type_union_is_undecided holds for the result. Same ownership as type_union.
 */
ast_t* type_union_unstated(pass_opt_t* opt, ast_t* l_type, ast_t* r_type);

/**
 * Whether type_union_unstated made `type`, and couldn't tell which members are
 * redundant. An array literal or a local with such a type is an error. A
 * control structure with one is an error if its value is used.
 */
bool type_union_is_undecided(ast_t* type);

/**
 * Report the error for `type` if type_union_is_undecided holds for it. `what`
 * is what has the type, as in "type of this local". `fix` says how to change
 * the program.
 */
void report_undecided_union(pass_opt_t* opt, ast_t* pos, const char* what,
  const char* fix, ast_t* type);

/**
 * Build a type that is the intersection of these two types.
 */
ast_t* type_isect(pass_opt_t* opt, ast_t* l_type, ast_t* r_type);

/**
 * Whether a tuple pattern with `arity` elements can destructure `type` in an
 * assignment: once type aliases are expanded and nested unions flattened,
 * `type` is a tuple with that many elements, or a union of such tuples.
 * Returns TK_TUPLETYPE if it can. Otherwise returns the kind of type that
 * can't be destructured, such as TK_UNIONTYPE or TK_ISECTTYPE, or TK_NONE for
 * a tuple with another number of elements.
 */
token_id type_destructure_check(ast_t* type, size_t arity);

/**
 * The type of element `index` of a type that type_destructure_check accepts:
 * the union of that element across the tuples. The caller frees it.
 */
ast_t* type_destructure_elem(pass_opt_t* opt, ast_t* type, size_t index);

/**
 * Build a type to describe a class/actor.
 */
ast_t* type_for_class(pass_opt_t* opt, ast_t* def, ast_t* ast,
  token_id cap, token_id ephemeral, bool expr);

/**
 * Build a type to describe the current class/actor.
 */
ast_t* type_for_this(pass_opt_t* opt, ast_t* ast, token_id cap,
  token_id ephemeral);

/**
 * Build a type to describe the signature of `method`, which can be a reified
 * copy. `source` is the method that the copy is of. The type's parameters have
 * it as the ast_data of their default arguments. They have the method and not
 * its parameter, because attaching a provided method replaces the method's
 * parameters after the expr pass (attach_body in pass/traits.c).
 */
ast_t* type_for_fun(ast_t* method, ast_t* source);

/**
 * Return a copy of a type whose capability is changed to `cap` and whose
 * ephemerality is `ephemeral`. Use this for a change to a value's capability:
 * the change is recorded as an entry of `kind`, positioned at `pos`, the
 * expression that makes it. `kind` is CAPENTRY_RECOVER_OUTER,
 * CAPENTRY_LOOKUP_RECEIVER, or CAPENTRY_NEED for the type a check requires,
 * such as a method's receiver type. Only CAPENTRY_NEED applies to a type alias
 * reference, where `cap` replaces the start capability. A capability of
 * TK_NONE leaves the capability as it is.
 */
ast_t* convert_cap_and_ephemeral(ast_t* type, token_id cap,
  token_id ephemeral, capentry_kind_t kind, ast_t* pos);

/**
 * Return a copy of a type that starts from `cap`, with ephemerality
 * `ephemeral`. Use this when the result states where a type starts rather
 * than a change to a value, such as a type built from a definition. A
 * nominal type must have no recorded changes. A type parameter reference
 * keeps its changes, which are replayed from the new start. For a type
 * argument that is no particular value, such as the replacement in a case
 * split, also discard the changes with type_clear_changes.
 */
ast_t* set_start_cap_and_ephemeral(ast_t* type, token_id cap,
  token_id ephemeral);

/**
 * Return a copy of a type whose capability is `cap`, with its recorded
 * changes discarded, and whose ephemerality is `ephemeral`. Call this only once
 * type checking is complete.
 */
ast_t* replace_cap_and_ephemeral(ast_t* type, token_id cap,
  token_id ephemeral);

PONY_EXTERN_C_END

#endif
