#ifndef TYPE_ASSEMBLE_H
#define TYPE_ASSEMBLE_H

#include <platform.h>
#include "../ast/ast.h"
#include "cap.h"
#include "guard.h"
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
 * What type_join_equivalent_tuples joins tuples for.
 */
typedef enum
{
  // A type that is or can become a constraint or a type argument. Two tuples
  // are joined only if they also admit the same types as a constraint. A member
  // of a new element that is only a strict subtype of another one stays, and
  // the caller folds it.
  JOIN_EXACT,

  // The type of a parameter or a result that several signatures are combined
  // to. A member that is only a strict subtype of another one goes.
  JOIN_SIGNATURE,

  // The type of an argument for a parameter that is a tuple. As JOIN_EXACT, but
  // a recursive alias that has a tuple is opened.
  JOIN_ARGUMENT,

  // The type of a value. As JOIN_SIGNATURE, but a recursive alias that has a
  // tuple is opened, because the value is the same either way.
  JOIN_VALUE
} join_use_t;

/**
 * Sets `*result` to `type`, a union, with one tuple in place of all tuples that
 * are equivalent to each other, or to NULL if there is nothing to replace. The
 * tuple has the union of the elements at each position. There, a member goes if
 * another one is more specific (guard_type_is_more_specific). If no type can
 * have the elements at one position, such as two structs, which can't be in a
 * union, all of those tuples stay. So do tuples that are the same type. The
 * order of the members makes no difference.
 *
 * In an iftype whose condition nothing can satisfy, all types that name the
 * type parameter would be equivalent. This compares them without the condition
 * then (guard_typeparam_domain).
 *
 * Returns GUARD_REL_YES if there is a result, and GUARD_REL_NO if there isn't.
 * Returns GUARD_REL_INDETERMINATE, without a result, if ponyc can't tell
 * whether some tuples are equivalent or which element they become.
 *
 * `use` says what the joined type is for (see join_use_t).
 *
 * With `keep_aliases`, for a part of a tuple or of a type argument, this
 * doesn't open the aliases in `type`, so a tuple that an alias names isn't
 * joined. The elements of a new tuple keep their aliases too. The type of a
 * value that comes from there has them joined.
 *
 * The result is a union with the members of the unions in `type`, and without
 * `keep_aliases`, also of the aliases. A recursive alias stays, unless `use` is
 * JOIN_VALUE or JOIN_ARGUMENT and it has a tuple, or it can't keep its
 * capability (typealias_needs_open). The result can have a single member, and
 * members that others make redundant, so the caller folds it again. If the only
 * tuples to join are in one member of `type`, there is no result. The caller
 * frees the result.
 */
guard_rel_t type_join_equivalent_tuples(pass_opt_t* opt, join_use_t use,
  bool keep_aliases, ast_t* type, ast_t** result);

/**
 * `type`, a type that is complete by itself, such as an element of a tuple or
 * the type argument of a class, with the equivalent tuples in it joined, or
 * NULL if there are none. Use this before it becomes a member of a union.
 * Otherwise, its tuples would be joined together with those of the union. With
 * an alias, a join of the union can't tell that its tuples came from there.
 * Sets `undecided` if ponyc can't tell whether tuples are equivalent. The
 * caller frees the result.
 */
ast_t* type_join_own_tuples(pass_opt_t* opt, join_use_t use, ast_t* type,
  bool* undecided);

/**
 * Whether a subtype check of `sub` against `super` can depend on a join that is
 * being made now: one of them is the union that type_join_equivalent_tuples
 * joins, or an alias for it, and the other one can have a tuple. The check came
 * from the comparison of two tuples in the union, such as one of two interfaces
 * with a method that returns the union.
 */
bool type_join_decides(ast_t* sub, ast_t* super);

/**
 * Whether the union whose tuples are being joined is both `sub` and `super`,
 * perhaps in another order. type_join_decides has to hold for the two.
 */
bool type_join_is_of_both(ast_t* sub, ast_t* super);

/**
 * Whether type_join_equivalent_tuples is joining the tuples of a union now. An
 * answer that a check gives until then can be another one after the join.
 */
bool type_join_is_running(void);

/**
 * Whether the union that type_join_equivalent_tuples joins now is a part of
 * `type`. This doesn't look into a recursive alias, which is the same type as
 * itself, whatever its tuples become.
 */
bool type_has_running_join(ast_t* type);

/**
 * The tuples that an argument of type `type`, a union, gives to a parameter
 * that is a tuple with `elements` elements. `*result` is a union of them, which
 * the caller frees: the one that they join to, or all of them if they can't be
 * joined.
 *
 * Returns GUARD_REL_NO, without a result, unless each member is a tuple with
 * that many elements and all of them are equivalent (see
 * type_join_equivalent_tuples). If all of them are the same type, the union is
 * only another way to write a tuple twice, and that gives nothing either.
 * Returns GUARD_REL_INDETERMINATE if ponyc can't tell.
 */
guard_rel_t type_tuples_for_param(pass_opt_t* opt, ast_t* type, size_t elements,
  ast_t** result);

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
 * large to find out whether one is more specific, or if ponyc can't tell
 * whether two tuples in a union are equivalent.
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
 * type_join for a union of several types. Combine the types one by one with
 * type_join_gather, which keeps equivalent tuples apart and sets
 * AST_FLAG_GATHERED_UNION on a union that it makes. Then type_join_complete
 * joins all of those together, so that the order makes no difference. If all of
 * the types are the same, or one is more specific than the others, the result
 * is that type. It has no flag, and it stays as it is. type_join_complete takes
 * ownership of `type`, which can be NULL. If ponyc can't tell which tuples are
 * equivalent, it sets `*undecided`, and the result is `type`.
 */
ast_t* type_join_gather(pass_opt_t* opt, ast_t* a, ast_t* b);
ast_t* type_join_complete(pass_opt_t* opt, ast_t* type, bool* undecided);

/**
 * Adds `type`, or what it names if it's an alias, to `members`. `t` is
 * TK_UNIONTYPE or TK_ISECTTYPE. If the type is a `t`, adds its members instead,
 * also nested ones. `owned` gets the unfolded aliases, which the caller frees
 * when it's done with `members`. This ends for a recursive alias, because that
 * has itself only in type arguments.
 */
void type_unfold_members(token_id t, ast_t* type, astlist_t** members,
  astlist_t** owned);

/**
 * Adds the types of the union `type`, or `type` itself, to `members`, which can
 * be NULL at the start. Opens aliases, so that a tuple counts as one member.
 * `owned` gets the unfolded aliases, which the caller frees when it's done with
 * `members`.
 */
void type_split_members(ast_t* type, astlist_t** members, astlist_t** owned);

/**
 * What type_append_members needs to know, and reports, when it joins types that
 * have to become one valid type.
 */
typedef struct join_t
{
  // The types are those of parameters.
  bool is_param;

  // No type joins two parts of the types, or ponyc can't tell whether one is
  // more specific or a subtype of the other.
  bool conflict;
} join_t;

/**
 * Adds `append` to `ast`, a union if `is_union` and an intersection if not. If
 * `append` is of the same kind, or an alias for a type with a tuple, adds each
 * of its members. With `join`, a recursive alias stays. A member goes if
 * another one makes it redundant. Equivalent tuples in an intersection are
 * joined into one if they can be. In a union, they stay until
 * type_join_added_tuples joins them, because more can follow. `append` doesn't
 * change.
 *
 * With a `join`, a member also goes if another one is more specific
 * (guard_type_is_more_specific). This sets `join->conflict` if it can't decide
 * whether a member goes, or if two equivalent tuples in an intersection can't
 * be joined. The caller has to check it. `join` can be NULL.
 */
void type_append_members(pass_opt_t* opt, ast_t* ast, ast_t* append,
  bool is_union, join_t* join);

/**
 * Join the equivalent tuples in the union `ast`, in place, after
 * type_append_members added its members. Without this, they stay apart. Returns
 * what type_join_equivalent_tuples does. `join` is as in type_append_members.
 */
guard_rel_t type_join_added_tuples(pass_opt_t* opt, ast_t* ast, join_t* join);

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
 * more types, use this for each next one. Call type_union_complete for the
 * result after the last type, also if there are only two. The order of the
 * types makes no difference then. If the compiler can't tell which members are
 * redundant, type_union_is_undecided holds for the result. Same ownership as
 * type_union.
 */
ast_t* type_union_gather(pass_opt_t* opt, ast_t* l_type, ast_t* r_type);

/**
 * `type`, the union of all types that type_union_gather combined, with the
 * equivalent tuples in it joined. Takes ownership of `type` unless it has a
 * parent. The result is `type` itself if it has no AST_FLAG_GATHERED_UNION, so
 * if it is one of the types that were combined. `type` can be NULL.
 */
ast_t* type_union_complete(pass_opt_t* opt, ast_t* type);

/**
 * Whether type_union_gather or type_union_complete made `type`, and couldn't
 * tell which members are redundant. An array literal or a local with such a
 * type is an error. A control structure with one is an error if its value is
 * used.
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
 * The tuple that each value of `type` is, if `type` is a tuple, or a type
 * parameter, an alias or a viewpoint that can only stand for a tuple. In the
 * then branch of an `iftype A <: (U8, U8)`, that's `(U8, U8)` for an A. It's a
 * union if it can be one of several tuples. An element with a capability set
 * gets the least capability that covers the set: a `C #read` is a `C box`.
 *
 * NULL if a value of `type` can be something else, or if the condition has too
 * many combinations of types. The caller frees it with ast_free_unattached.
 */
ast_t* type_tuple_bound(pass_opt_t* opt, ast_t* type);

/**
 * `bound`, an upper bound of the type parameter at the right end of the
 * viewpoint `view`, seen through `view`. Each element of a tuple in it is seen
 * on its own, so it can have a more exact type than from
 * viewpoint_rebuild_with_bound. NULL if it can't be seen through `view`. The
 * caller frees it.
 */
ast_t* type_view_tuples(pass_opt_t* opt, ast_t* view, ast_t* bound);

/**
 * The tuples that a value of `type` can be, for the same kinds of `type` as
 * type_tuple_bound: a TK_UNIONTYPE that can have only one member. This is what
 * the type of a value has to fit, and not what can be read from `type`. So an
 * element keeps its capability set, and no tuple is left out because it fits
 * another one. NULL if a value can be something else than a tuple with `count`
 * elements. The caller frees it with ast_free_unattached.
 */
ast_t* type_tuple_alts(pass_opt_t* opt, ast_t* type, size_t count);

/**
 * The most combinations of types that one condition can have, together with the
 * constraint. An `&` of two unions has one for each pair of members.
 */
#define CONDITION_COMBINATIONS_MAX 128
#define CONDITION_TOO_MANY \
  "the condition and the constraints of the type parameters have more than " \
  LIMIT_TEXT(CONDITION_COMBINATIONS_MAX) " combinations of types"

/**
 * The most combinations that a condition and the elements of the tuples in it
 * can have all together. Each level of tuples in tuples can multiply them.
 */
#define CONDITION_WORK_MAX 4096
#define CONDITION_TOO_MUCH_WORK \
  "the condition and the constraints of the type parameters have more than " \
  LIMIT_TEXT(CONDITION_WORK_MAX) " combinations of types, with those of the " \
  "elements of tuples"

/**
 * The most constraints of type parameters that take part in the combinations.
 */
#define CONSTRAINT_LOOKUPS_MAX 128

// The value of the macro `limit` as a string literal.
#define LIMIT_TEXT(limit) LIMIT_TEXT_OF(limit)
#define LIMIT_TEXT_OF(value) #value

/**
 * What type_condition_alts does with a type parameter or a viewpoint.
 */
typedef enum
{
  // It stands for its upper bound.
  COND_PARAMS_BOUND,

  // It stays as it is, also in an `&` with a tuple: `B & (U8, U8)`. Its
  // constraint counts for the elements too. With `B: Any val`, the C in
  // `B & (C #any, U8)` is a C val. An element of a tuple is as for
  // COND_PARAMS_STAY.
  COND_PARAMS_KEEP,

  // As COND_PARAMS_KEEP, without its constraint.
  COND_PARAMS_STAY,

  // It stays as it is, but not in an `&` with a tuple. That is only the tuple.
  COND_PARAMS_DROP,

  // It stands for its constraint, which keeps its capability sets. One with a
  // `!` or a `^`, and one in an element of a tuple, is as for COND_PARAMS_DROP.
  COND_PARAMS_CONSTRAINT
} cond_params_t;

/**
 * What a type argument that meets `type`, a condition or a constraint, can be:
 * a union of types that are neither unions nor aliases, in which each `&` is
 * combined. For `((C ref, U8) | None) & (Any #any, Any val)`, that's only the
 * tuple `(C ref, U8)`. If two parts can't be combined into one type, it has the
 * one that says more, so it can allow more than `type`, and never less. The
 * union has no members if nothing meets `type`. The caller frees it with
 * ast_free_unattached.
 *
 * NULL if `type` is over CONDITION_COMBINATIONS_MAX, also in an element of a
 * tuple, over CONDITION_WORK_MAX, or over CONSTRAINT_LOOKUPS_MAX. Then `*limit`
 * (if `limit` isn't NULL) is the text for an error message. This doesn't depend
 * on the order of the types in an `&` or a union. It can depend on the order of
 * the elements of a tuple.
 */
ast_t* type_condition_alts(pass_opt_t* opt, ast_t* type, cond_params_t params,
  const char** limit);

/**
 * As typeparam_constraint_has_cap, for a condition that can have tuples in it:
 * each element of a tuple has to allow a capability. The first element of
 * `(C ref, U8) & (C val, U8)` doesn't. Also true if `type` is over a limit.
 * The flatten pass can use this, because it doesn't compare types.
 */
bool type_condition_has_cap(pass_opt_t* opt, ast_t* type);

/**
 * Whether an element of a value of `type` can't be read without a match.
 * That's so if `type` is or has an iso^ or a trn^ viewpoint on a type
 * parameter whose condition has more than one tuple, and one of these holds:
 * the downgrade to a val depends on the type argument, or the element has a
 * capability set in one of the tuples. It's never so if the viewpoint always
 * downgrades (viewpoint_always_downgrades). Equivalent tuples count as one if
 * they can be joined, and so do tuples that are the same type. A type
 * parameter that is an element stays as it is, whatever its constraint is.
 *
 * `path` has `depth` indexes: the element, the element in that one, and so on.
 */
bool type_elem_needs_match(pass_opt_t* opt, ast_t* type, const size_t* path,
  size_t depth);

/**
 * Whether type_elem_needs_match is true for one of the elements of `type`. This
 * doesn't look at the tuples in an element.
 */
bool type_any_elem_needs_match(pass_opt_t* opt, ast_t* type);

/**
 * Adds to the error that was reported last why an element of a value of `type`
 * needs a match, and what to write instead.
 */
void explain_elem_needs_match(pass_opt_t* opt, ast_t* pos, ast_t* type);

/**
 * Adds to the error that was reported last why `v._1` has no single tuple to
 * read from for a `v` of type `type`, if a condition or a constraint with a
 * tuple is the reason.
 */
void explain_no_tuple(pass_opt_t* opt, ast_t* pos, ast_t* type);

/**
 * Whether `type` has a capability set without a type in it, outside of type
 * arguments.
 */
bool has_bare_cap_set(ast_t* type);

/**
 * Whether `elem`, an element from type_tuple_bound, is a type that a value can
 * have. With a condition like `A <: (#read, U8)`, the first element isn't.
 * Reports an error at `pos` if it returns false.
 */
bool has_element_type(pass_opt_t* opt, ast_t* pos, ast_t* elem);

/**
 * Whether a tuple pattern with `arity` elements can destructure `type` in an
 * assignment: once type aliases are expanded and nested unions flattened,
 * `type` is a tuple with that many elements, or a union of such tuples. A type
 * parameter or a viewpoint counts as the tuples from type_tuple_bound.
 * Returns TK_TUPLETYPE if it can. Otherwise returns the kind of type that
 * can't be destructured, such as TK_UNIONTYPE or TK_ISECTTYPE, or TK_NONE for
 * a tuple with another number of elements.
 */
token_id type_destructure_check(pass_opt_t* opt, ast_t* type, size_t arity);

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
 * such as a method's receiver type, or for the computed bound of a whole
 * viewpoint. Only CAPENTRY_NEED applies to a type alias reference, where `cap`
 * replaces the start capability. A capability of TK_NONE leaves the capability
 * as it is.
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
