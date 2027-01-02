#ifndef TYPE_GUARD_H
#define TYPE_GUARD_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"
#include "cap.h"
#include "subtype.h"
#include "typeparam.h"

PONY_EXTERN_C_BEGIN

struct deferred_reification_t;

/**
 * Four-valued evaluation outcome for an iftype method specialization guard
 * (design/PONY_LANGUAGE_DESIGN.md).
 */
typedef enum
{
  IFTYPE_FALSE,
  IFTYPE_TRUE,
  IFTYPE_UNDECIDED,
  IFTYPE_INDETERMINATE
} iftype_eval_t;

/**
 * Three-valued guard comparison outcome for override matching and shadowing.
 */
typedef enum
{
  GUARD_REL_NO,
  GUARD_REL_YES,
  GUARD_REL_INDETERMINATE
} guard_rel_t;

/**
 * guard_rel_and combines the results of two checks that must both hold.
 * guard_rel_or combines the results of two checks of which one must hold.
 */
guard_rel_t guard_rel_and(guard_rel_t a, guard_rel_t b);
guard_rel_t guard_rel_or(guard_rel_t a, guard_rel_t b);

/**
 * The opposite answer. GUARD_REL_INDETERMINATE stays the same.
 */
guard_rel_t guard_rel_not(guard_rel_t a);

/**
 * Whether `sub` is a subtype of `super`. GUARD_REL_INDETERMINATE if the check
 * stopped before it had an answer (is_subtype_noting_guard).
 */
guard_rel_t guard_is_subtype_3val(ast_t* sub, ast_t* super, pass_opt_t* opt);

/**
 * is_subtype_exact_dontcare, with GUARD_REL_INDETERMINATE if the check stopped
 * before it had an answer.
 */
guard_rel_t guard_is_exact_subtype_3val(ast_t* sub, ast_t* super,
  pass_opt_t* opt);

/**
 * Whether `type` holds no type parameter and no `this` viewpoint once its
 * aliases are unfolded. A type argument that an alias doesn't use, and a `this`
 * viewpoint that simplifies away, don't count.
 */
bool is_type_closed(ast_t* type, pass_opt_t* opt);

/**
 * Three-valued compatibility outcome for checking whether an iftype method
 * specialization conforms to a candidate or actual methodgroup default.
 */
typedef enum
{
  SPEC_COMPAT_YES,
  SPEC_COMPAT_NO,
  SPEC_COMPAT_INDET
} spec_compat_t;

/**
 * Check whether `spec` satisfies methodgroup compatibility against
 * `default_method` (partialness, `noalloc`, receiver capability, method kind,
 * type parameter constraints, whether each type parameter is constructable,
 * kinds of default arguments, parameter types and names, and covariant return
 * type). The names aren't compared when `default_method` comes from a lambda
 * type.
 * When `report_errors` is true, emits diagnostics and returns on the first
 * mismatch or indeterminate check.
 */
spec_compat_t guard_spec_compat_with_default(ast_t* spec,
  ast_t* default_method, bool report_errors, pass_opt_t* opt);

/**
 * Return true if `type` contains an unsatisfiable intersection type (such as
 * `(T1 ref & T2 val)` or `(U8 val & String val)`), or an intersection whose
 * capability members have no common capability satisfying `constraint` when
 * `constraint` is non-NULL (such as `(T1 box & T2 ref)` for a `T1 box`
 * constraint). In a type parameter's constraint, one in a member of a union
 * doesn't count if a type can satisfy another member. Constructive refutation
 * treats these intersections as uninhabited. check_isect_types rejects one as a
 * type, but it can be a type parameter's constraint.
 */
bool guard_type_has_unsatisfiable_isect(ast_t* type, ast_t* constraint,
  pass_opt_t* opt);

/**
 * Return true if `owner` (an entity, type alias, method, or function type
 * owning a TK_TYPEPARAMS list; `orig` supplies the call or ref AST for
 * TK_FUNTYPE) involves an iftype method specialization: for an entity,
 * directly or through any provided trait or interface; for a type alias,
 * through its body; for a method or function type, on the method or its
 * receiver entity.
 */
bool guard_owner_involves_iftype_spec(ast_t* owner, ast_t* orig);

/**
 * Whether the definition `entity_def` is `target_def`, or lists it after `is`,
 * directly or through another listed type.
 */
bool entity_provides_def(ast_t* entity_def, ast_t* target_def);

/**
 * Rebind TK_TYPEPARAMREF nodes inside `ast` whose root matches `src_tps[i]`
 * to `dst_tps[i]`, updating their capabilities to match `dst_tps[i]`.
 */
void guard_rebind_method_typeparams(ast_t* ast, ast_t* src_tps,
  ast_t* dst_tps);

/**
 * Set the capability of each reference in `ast` to one of `typeparams` from
 * its constraint, after a change to the constraints.
 */
void guard_refresh_method_typeparam_caps(ast_t* ast, ast_t* typeparams);

/**
 * Duplicate a TK_TYPEPARAMS node into a new unattached copy whose internal
 * constraint references point to the copy's own TK_TYPEPARAM nodes. Caller
 * owns the returned AST.
 */
ast_t* guard_dup_rebound_typeparams(ast_t* tps);

/**
 * Point each reference in `node` to the type parameter `old_tp`, or to that
 * narrowing of one, at `new_tp`.
 */
void guard_replace_typeparam(ast_t* node, ast_t* old_tp, ast_t* new_tp);

/**
 * Point the references in `type` to each type parameter that `guard` narrows at
 * the narrowed one. For an `or` guard, that is the one of the first clause.
 */
void guard_narrow_type(ast_t* type, ast_t* guard);

/**
 * Strip type-parameter narrowings whose origin lies under `narrowing_owner`
 * (a method node: TK_FUN, TK_BE, or TK_NEW) from `ast` in place.
 */
void guard_strip_method_narrowings(ast_t* ast, ast_t* narrowing_owner);

/**
 * Evaluate an iftype guard under four-valued semantics. When `narrowing_owner`
 * is non-NULL, it must be the owning method node (TK_FUN, TK_BE, or TK_NEW);
 * guard narrowings owned by it are ignored during evaluation. An `and` guard
 * is IFTYPE_FALSE when clauses with the same left side can't hold together,
 * even when each clause can hold alone. See guard_never_holds for clauses on
 * different type parameters. A guard whose clauses split into too many parts is
 * IFTYPE_INDETERMINATE.
 */
iftype_eval_t guard_eval(ast_t* guard, ast_t* narrowing_owner,
  pass_opt_t* opt);

/**
 * Evaluate the condition of `iftype`, a TK_IFTYPE, as guard_eval evaluates a
 * clause of a guard. The narrowings that `iftype` itself makes don't count,
 * because with them conditions that can be false would hold. The narrowings of
 * the iftypes and the guard around `iftype` do count.
 */
iftype_eval_t guard_eval_iftype(ast_t* iftype, pass_opt_t* opt);

/**
 * Combine an unsubstituted iftype evaluation `pre` with a substituted
 * evaluation `post`. Returns `pre` when `pre` is IFTYPE_TRUE or IFTYPE_FALSE;
 * otherwise returns `post`, except that an IFTYPE_UNDECIDED `post` preserves
 * an IFTYPE_INDETERMINATE `pre`.
 */
iftype_eval_t guard_combine_iftype_eval(iftype_eval_t pre, iftype_eval_t post);

/**
 * Evaluate the condition of `iftype`, a TK_IFTYPE, using `reify` (which may be
 * NULL) when the unsubstituted evaluation is IFTYPE_UNDECIDED or
 * IFTYPE_INDETERMINATE. A definite IFTYPE_TRUE or IFTYPE_FALSE from the
 * reified evaluation overrides an unsubstituted IFTYPE_INDETERMINATE, while
 * IFTYPE_UNDECIDED preserves IFTYPE_INDETERMINATE.
 */
iftype_eval_t guard_eval_iftype_reified(ast_t* iftype,
  struct deferred_reification_t* reify, pass_opt_t* opt);

/**
 * Simplify the guard on `method` in place and return its four-valued
 * evaluation result.
 * - IFTYPE_TRUE: removes the guard and rewrites references to its narrowings.
 * - IFTYPE_UNDECIDED: simplifies compound guard clauses and rewrites
 *   references to dropped narrowings.
 * - IFTYPE_FALSE / IFTYPE_INDETERMINATE: leaves `method` unchanged.
 */
iftype_eval_t guard_simplify_on_method(ast_t* method, pass_opt_t* opt);

/**
 * Remove the guard on `method` in place (replacing child 5 with TK_NONE) and
 * rewrite references to its narrowing stores without re-evaluating the guard.
 */
void guard_clear_on_method(ast_t* method, pass_opt_t* opt);

/**
 * Point the references in `ast` to a type parameter as `guard` narrows it at
 * the type parameter that isn't narrowed. This is for a copy of a part of the
 * guard's method that is used without the guard. References to the narrowings
 * of iftypes in `ast` don't change.
 */
void guard_drop_narrowed_refs(ast_t* ast, ast_t* guard);

/**
 * Non-mutating guard simplification that writes the four-valued outcome to
 * `*out_eval`. When `super_method_tps` is non-NULL with the same arity as
 * `sub_method_tps`, undecided or indeterminate clauses are re-evaluated under
 * `super_method_tps`. When `narrowing_owner` is non-NULL, it must be the
 * owning method node (TK_FUN, TK_BE, or TK_NEW). When `guard` is NULL or
 * TK_NONE, sets `*out_eval` to IFTYPE_TRUE and returns NULL. Otherwise, returns
 * a newly allocated stripped and rebound guard copy when `*out_eval` is
 * IFTYPE_UNDECIDED or IFTYPE_TRUE (caller owns and frees), and returns NULL
 * for IFTYPE_FALSE or IFTYPE_INDETERMINATE.
 */
ast_t* guard_simplify_copy(ast_t* guard, ast_t* narrowing_owner,
  ast_t* sub_method_tps, ast_t* super_method_tps, iftype_eval_t* out_eval,
  pass_opt_t* opt);

/**
 * Whether two types merge into one, as members of a union do: they are the same
 * type, maybe written in different ways. An alias that isn't recursive is the
 * same as what it names, and the order of a union's members doesn't matter. A
 * recursive alias merges only with itself, unless it has a capability that it
 * can't keep (typealias_needs_open). A `!` or a `^` that makes no difference
 * for the alias doesn't count. Two interfaces with the same methods don't
 * merge. Equivalent tuples in a union count as the one tuple that they join to
 * (see type_join_equivalent_tuples). False if the comparison can't decide.
 */
bool guard_types_merge(ast_t* a, ast_t* b, pass_opt_t* opt);

/**
 * Whether two types that are subtypes of each other merge into one. Here,
 * unlike in guard_types_merge, a recursive alias is the same as what it names.
 * Viewpoints (except those whose origin has unsatisfiable or undecided
 * declared constraints, or an uninstantiated type-alias parameter or parameter
 * depending on one), and the capabilities and modifiers of type parameters,
 * don't count: where `A` is val, `this->A`, `A^` and `A` are the same. So are
 * `A` and what an iftype narrows it to. Types do not merge if merging them
 * would erase an unsatisfiable, undecided, or alias-parameter viewpoint origin
 * from either type.
 *
 * Two generic lambda types only merge if they take the same type arguments,
 * have defaults for the same ones, and let a call infer the same ones.
 * guard_types_merge doesn't compare that.
 *
 * An interface can have a type parameter that its subtyping doesn't depend on.
 * Two of its types also merge if they have the same type parameter as that type
 * argument, with different capabilities.
 *
 * Equivalent tuples in a union count as the one tuple that they join to (see
 * type_join_equivalent_tuples). A type can have them joined in one place and
 * written with aliases in another. A join of tuples in a check like this one
 * uses this function too, and gets false for two types that only merge if their
 * own tuples are joined. That join starts again when it has joined something.
 */
bool guard_equivalent_types_merge(ast_t* a, ast_t* b, pass_opt_t* opt);

/**
 * Whether the generic lambda types in an alias or in a lambda type have the
 * same constructable type parameters in `a` and `b`, two uses of it. A type
 * argument can be the constraint of one. In an `iftype A <: C` with an
 * A: Any val, the type argument C makes it constructable, and A doesn't.
 */
bool guard_same_constructable(ast_t* a, ast_t* b);

/**
 * As guard_equivalent_types_merge, but GUARD_REL_INDETERMINATE if ponyc can't
 * tell, and this doesn't check whether merging the two would erase a viewpoint
 * origin (see viewpoint_same_declared_unsat_origins). A GUARD_REL_NO also holds
 * for two types that aren't known to be subtypes of each other.
 */
guard_rel_t guard_equivalent_types_agree_3val(ast_t* a, ast_t* b,
  pass_opt_t* opt);

/**
 * Whether two types that are subtypes of each other merge into one, as in
 * guard_types_merge, except that viewpoints don't count in two parts that are
 * equivalent (unless a viewpoint's origin has unsatisfiable or undecided
 * declared constraints, or an uninstantiated type-alias parameter or parameter
 * depending on one): where `A` is val, `this->A` and `A` are the same. Types
 * do not merge if merging them would erase such a viewpoint origin from either
 * type. Two generic lambda types only merge under the same conditions as in
 * guard_equivalent_types_merge. Unlike there, a recursive alias merges only
 * with itself, and the capability of a type parameter counts. So does a `!` or
 * a `^` that changes it.
 *
 * Equivalent tuples in a union count as the one tuple that they join to, as they
 * do there.
 */
bool guard_equivalent_types_merge_as_written(ast_t* a, ast_t* b,
  pass_opt_t* opt);

/**
 * As guard_equivalent_types_merge_as_written, but GUARD_REL_INDETERMINATE if
 * the comparison can't decide.
 */
guard_rel_t guard_equivalent_types_merge_as_written_3val(ast_t* a, ast_t* b,
  pass_opt_t* opt);

/**
 * Whether `a` and `b` would merge if a type parameter in `a`, or a viewpoint
 * that names one, merged with a type in `b` that is equivalent to it, as A is
 * to F64 in an `iftype A <: F64`. Two generic lambda types also have to take
 * the same type arguments, have defaults for the same ones, and let a call
 * infer the same ones. False if `b` also has that relation to `a`, as two types
 * that merge do. So Two[A, A] is more specific than Two[A, F64], and that isn't
 * more specific than Two[F64, A]. Also false if replacing `b` with `a` would
 * erase a viewpoint origin whose declared constraints are unsatisfiable or
 * undecided, or an uninstantiated type-alias parameter (or a parameter
 * depending on one) used as a viewpoint origin.
 *
 * This is a strict partial order. The two types have the same values in the
 * iftype. Aliases count as they do in guard_types_merge. False if the
 * comparison can't decide, and then `undecided` is set unless it is NULL.
 */
bool guard_type_is_more_specific(ast_t* a, ast_t* b, bool* undecided,
  pass_opt_t* opt);

/**
 * Add each member of `type` to `members`, once. `t` is TK_UNIONTYPE or
 * TK_ISECTTYPE. If `type` isn't a `t` or an alias for one, it is the only
 * member. The members of an alias count as members of the type that has the
 * alias if guard_types_merge looks at what the alias names. The members can be
 * parts of the trees added to `owned`, so free those with ast_free_unattached
 * only when the members are no longer needed. The caller also frees both lists.
 */
void guard_typeexpr_members(ast_t* type, token_id t, astlist_t** members,
  astlist_t** owned);

/**
 * Whether two guards are the same guard, by structural agreement of their
 * types. Only for the specializations that a type inherits from the types it
 * lists after `is`; subtyping uses guard coverage. Inherits any active
 * enclosing non-monotone boundary without raising it.
 */
guard_rel_t guard_matches_3val(ast_t* a, ast_t* a_owner, ast_t* a_tps,
  ast_t* b, ast_t* b_owner, ast_t* b_tps, pass_opt_t* opt);

/**
 * Whether two types agree under normalized structural type agreement
 * (design/language/subtyping-and-recursive-types.md), without mutating `a` or
 * `b`. When `a_owner` or `b_owner` is non-NULL, it must be a method node
 * (TK_FUN, TK_BE, or TK_NEW), and guard narrowings owned by it are ignored in
 * the corresponding type. When `a_tps` and `b_tps` are non-NULL, they are
 * TK_TYPEPARAMS lists that align the two methods' type parameters by position.
 * Inherits any active enclosing non-monotone boundary without raising it.
 */
guard_rel_t guard_types_agree_3val(ast_t* a, ast_t* a_owner, ast_t* a_tps,
  ast_t* b, ast_t* b_owner, ast_t* b_tps, pass_opt_t* opt);

/**
 * Whether two methods, TK_FUN, TK_BE or TK_NEW, have the same signature under
 * normalized structural type agreement: the capability, the `?`, the types, and
 * what a call can infer type arguments from. `a_tps` and `b_tps` are the
 * TK_TYPEPARAMS lists that the types in `a` and `b` name as the type parameters
 * of the two methods. A recursive alias isn't the same type as what it names
 * here. This doesn't compare whether a method is a `fun`, a `be` or a `new`,
 * the names or the default arguments of the parameters, the annotations, the
 * guards, or whether the type parameters are constructable. Like
 * guard_types_agree_3val, this ignores the narrowings of the guards of the two
 * methods.
 */
guard_rel_t guard_methods_agree_3val(ast_t* a, ast_t* a_tps, ast_t* b,
  ast_t* b_tps, pass_opt_t* opt);

/**
 * Guard coverage: whether, for every type that `later` holds for, one of the
 * `count` earlier guards holds. Accounts for type parameters that must share a
 * concrete type argument and for each combination of capabilities those type
 * arguments can have. Each `or` alternative of `later` has to be covered by
 * one of the earlier guards, and it can be another one for each alternative:
 * `M <: T1` and `M <: T3` together cover `M <: T1 or M <: T3`. When the result
 * is GUARD_REL_YES, sets `which` to the index of an earlier guard that covers
 * an alternative, and `together` to whether no single earlier guard covers all
 * the alternatives. The result is GUARD_REL_INDETERMINATE when it depends on
 * something that isn't known: a subtype check stopped, a guard has too many
 * parts, the types are too large once type parameters are replaced by their
 * type arguments, or there are too many pairs of clauses to compare over all
 * the combinations of capabilities. `which` is then the index of an earlier
 * guard that couldn't be compared with an alternative that nothing covers.
 * `which` and `together` can be NULL. If all that is missing is a proof (see
 * subtype_set_unshown_is_no), the result is GUARD_REL_NO. Establishes a fresh
 * non-monotone boundary.
 */
guard_rel_t guard_set_shadows_3val(ast_t** earlier, ast_t** earlier_owners,
  ast_t** earlier_tps, size_t count, ast_t* later, ast_t* later_owner,
  ast_t* later_tps, size_t* which, bool* together, pass_opt_t* opt);

/**
 * Whether two guards hold for the same types: each covers the other. A local
 * specialization replaces an inherited one when their guards do. Accounts for
 * type parameters that must share a concrete type argument. Establishes a
 * fresh non-monotone boundary.
 */
guard_rel_t guard_same_types_3val(ast_t* a, ast_t* a_owner, ast_t* a_tps,
  ast_t* b, ast_t* b_owner, ast_t* b_tps, pass_opt_t* opt);

/**
 * The clauses of one `and` alternative of a guard, made active as bounds: for
 * each clause `L <: R` whose `L` is a plain reference to a type parameter (no
 * `^`, no `!`, no recorded capability changes), a narrowed type parameter with
 * `R` added to its constraint. Several clauses on one type parameter add up. A
 * clause whose right side names its own type parameter outside the type
 * arguments of a named type and the left side of a viewpoint, such as `Z <: Z`
 * or `Z <: (Z | None)`, adds nothing. `Z <: Y` with `Y: Z` does add a bound.
 */
typedef struct guard_bounds_t guard_bounds_t;

/**
 * Make the bounds for `count` clauses, `subs[i] <: sups[i]`. The bounds have
 * copies of the types, so the caller can free those. The narrowed type
 * parameters are not attached to the program, so call this inside
 * subtype_temp_typeparam_enter and subtype_temp_typeparam_leave, and leave
 * after the last use of a type that names them. Free the result with
 * guard_bounds_free.
 */
guard_bounds_t* guard_bounds_make(ast_t** subs, ast_t** sups, size_t count,
  pass_opt_t* opt);

/**
 * Make the bounds for one clause of an `or` guard, together with the conditions
 * of `iftypes`, a list of TK_IFTYPE nodes. Unlike in guard_bounds_make, a left
 * side can have a `!` or a `^`, and that of an iftype can be a tuple. The same
 * rule for subtype_temp_typeparam_enter and subtype_temp_typeparam_leave
 * applies.
 *
 * The bounds replace every narrowing of a type parameter, so `iftypes` has to
 * have each iftype whose narrowing a type names.
 */
guard_bounds_t* guard_clause_bounds(ast_t* clause, astlist_t* iftypes,
  pass_opt_t* opt);

/**
 * Whether no type argument can meet all of these together: the clause of an
 * `or` guard, the conditions of `iftypes`, and the declared constraint of the
 * type parameter that the clause is about. False doesn't show that one can.
 *
 * With `B: A`, this doesn't look at what a condition on `B` says about `A`.
 * guard_with_clauses_unsatisfiable does, but that can take long, and this runs
 * for each clause of a failed subtype check. Establishes a fresh non-monotone
 * boundary.
 */
bool guard_clause_never_holds(ast_t* clause, astlist_t* iftypes,
  pass_opt_t* opt);

/**
 * Whether the bounds leave out one of the clauses: its left side isn't a plain
 * reference to a type parameter, or its right side names that type parameter as
 * in `Z <: (Z | None)`.
 */
bool guard_bounds_omits_clause(guard_bounds_t* bounds);

/**
 * Change `type` in place so that it names the narrowed type parameters. `type`
 * must be a copy that the caller owns, and it must not outlive the bounds.
 */
void guard_bounds_apply(guard_bounds_t* bounds, ast_t* type);

/**
 * Change `type` in place so that it also names narrowings of the type
 * parameters whose constraints lead to a narrowed one. With `Y: X`, the clause
 * `X <: String` also makes `Y` a `String`. Without `in_typeargs`, the type
 * arguments in `type` stay as they are. The constraints of the narrowings in
 * `bounds` change too, and a type that names those has the new bounds. Returns
 * whether `type`, or a bound of a type parameter that it can name, changed.
 */
bool guard_bounds_apply_dependent(guard_bounds_t* bounds, ast_t* type,
  bool in_typeargs);

void guard_bounds_free(guard_bounds_t* bounds);

/**
 * Whether no types can satisfy all of the `count` clauses `subs[i] <: sups[i]`
 * together. Clauses with the same left side are checked as one: `A <: U8` and
 * `A <: String` can each hold, and can't both hold. Left sides that are
 * written differently, such as `A` and `A!`, are checked apart, so the answer
 * can be GUARD_REL_NO for clauses that can't all hold. GUARD_REL_YES is
 * always right. A left side that isn't a reference to a type parameter, such
 * as `C val`, stands for every type that satisfies it as a constraint.
 * Establishes a fresh non-monotone boundary.
 */
guard_rel_t guard_conjunction_unsatisfiable(ast_t** subs, ast_t** sups,
  size_t count, pass_opt_t* opt);

typedef enum guard_property_t
{
  /// The property holds for every value of the type.
  GUARD_PROPERTY_HOLDS,
  /// The property holds for a value of the type, unless another of its types
  /// gives GUARD_PROPERTY_NEVER or a concrete type gives
  /// GUARD_PROPERTY_INDETERMINATE. Only a check gives this, not
  /// guard_check_possible_types.
  GUARD_PROPERTY_PRESUMED,
  /// The property doesn't hold for any value of the type. Only a check gives
  /// this, not guard_check_possible_types.
  GUARD_PROPERTY_NEVER,
  /// A value of the type doesn't have the property, unless another of its types
  /// says that it does.
  GUARD_PROPERTY_FAILS,
  /// A property check or branch-satisfiability check stopped without a
  /// definite answer, or expansion reached a limit.
  GUARD_PROPERTY_INDETERMINATE,
  /// The type says nothing about the property.
  GUARD_PROPERTY_UNKNOWN
} guard_property_t;

/**
 * Whether `type` is a class, an actor, a primitive or a struct by name.
 */
bool is_concrete_nominal(ast_t* type);

/**
 * A type that a value can have, for guard_check_possible_types. The types are
 * only valid during the call that gets this.
 */
typedef struct guard_possible_type_t
{
  ast_t* type;
  /// What `this` is in a method of `type`. That's the closest member of a union
  /// or an intersection around `type`, or the whole type if there is none. If
  /// `type` comes from the constraint of a type parameter, it's the same as for
  /// the outermost of those type parameters.
  ast_t* self;
} guard_possible_type_t;

/**
 * A property to check with guard_check_possible_types.
 */
typedef struct guard_possible_check_t
{
  /// Whether the property holds for every value of `type`.
  guard_property_t (*check)(const guard_possible_type_t* type, void* arg,
    pass_opt_t* opt);
  /// Called once before the result is GUARD_PROPERTY_FAILS. `type` is a type
  /// for which `check` gave that or GUARD_PROPERTY_NEVER, and that a value can
  /// have as far as the compiler can tell.
  void (*failed)(const guard_possible_type_t* type, void* arg,
    pass_opt_t* opt);
  /// Whether `check` can give something other than GUARD_PROPERTY_UNKNOWN for
  /// `type`, which is a named type.
  bool (*relevant)(ast_t* type, void* arg);
  void* arg;
} guard_possible_check_t;

/**
 * Whether a property holds for every value whose type satisfies `type`. The
 * property must hold for a value if it holds for any one type that the value
 * has, such as a guarantee about a method.
 *
 * A type that satisfies an intersection satisfies at least one member of each
 * union in it. For each combination taking one member from each union,
 * guard_check_possible_types drops the branch if the compiler can show that no
 * type satisfies two of its members together or that no type arguments fit a
 * concrete member together with the rest of the branch. Each remaining branch
 * is a surviving branch. The check compares capabilities as in a constraint.
 *
 * A branch passes without expanding remaining unions once any member gives
 * GUARD_PROPERTY_HOLDS, or once a member gives GUARD_PROPERTY_PRESUMED (with
 * no GUARD_PROPERTY_NEVER and no concrete GUARD_PROPERTY_INDETERMINATE) and
 * every remaining union contains only traits, interfaces, regular lambda
 * types, and bare capability sets after unwrapping.
 *
 * Flat unions, flat intersections, and intersections with a single union whose
 * arms stay within the nested-union and modifier expansion limits never hit
 * the branch cutoff. Multi-union intersections use an isolated per-call branch
 * limit, and the result does not depend on the written order of `&` or `|`
 * members. Returns GUARD_PROPERTY_FAILS when any surviving branch definitely
 * fails (calling `check->failed` once), GUARD_PROPERTY_UNKNOWN when no branch
 * fails and some surviving branch has no member with a verdict,
 * GUARD_PROPERTY_INDETERMINATE when an expansion limit or an indeterminate
 * check prevents a definite answer, and GUARD_PROPERTY_HOLDS otherwise.
 */
guard_property_t guard_check_possible_types(
  const guard_possible_check_t* check, ast_t* type, pass_opt_t* opt);

/**
 * Outcome of guard_find_single_concrete_type.
 */
typedef enum guard_single_t
{
  /// At least one surviving branch exists, and every surviving branch has the
  /// same single concrete named type (ignoring outer capability).
  GUARD_SINGLE_OK,
  /// No surviving branch exists, a surviving branch has no concrete named
  /// type, or two surviving branches have distinct concrete types.
  GUARD_SINGLE_NONE,
  /// Expansion reached a limit, or branch satisfiability or type-argument
  /// equivalence was indeterminate without a definite GUARD_SINGLE_NONE.
  GUARD_SINGLE_INDETERMINATE
} guard_single_t;

/**
 * Whether every value whose type satisfies `type` has the same single concrete
 * named type (class, actor, primitive, or struct, ignoring outer capability).
 *
 * Uses an isolated per-call branch limit for multi-union intersections and
 * gives the same result regardless of `&` or `|` member order. Drops branches
 * shown unsatisfiable and requires at least one surviving branch.
 *
 * When `targets` is non-NULL, stores a non-empty list of freshly duplicated
 * concrete nominal targets (deduplicated by structural type-argument equality)
 * on GUARD_SINGLE_OK, and NULL otherwise. Free the returned list with
 * guard_targets_free.
 */
guard_single_t guard_find_single_concrete_type(ast_t* type,
  astlist_t** targets, pass_opt_t* opt);

/**
 * Frees a target list returned by guard_find_single_concrete_type.
 */
void guard_targets_free(astlist_t* targets);

/**
 * Whether, for every alternative of `guard` (NULL or TK_NONE for no guard), the
 * alternative's clauses and the `count` clauses `subs[i] <: sups[i]` can't all
 * hold. The clauses are those of all the iftypes around a place in the method
 * or the field initializer that is being checked.
 *
 * Unlike guard_conjunction_unsatisfiable, also uses the constraints of the type
 * parameters, and what a clause on one type parameter says about another one:
 * with `X: P`, `P <: U8` and `X <: String` can't both hold. It doesn't do that
 * in an object literal or a lambda. False doesn't show that the clauses can all
 * hold. False when there are no clauses at all.
 *
 * This is about the method that is being checked. guard_conj_never_holds is for
 * two methods that are compared.
 */
bool guard_with_clauses_unsatisfiable(ast_t* guard, ast_t** subs,
  ast_t** sups, size_t count, pass_opt_t* opt);

/**
 * Whether the code at `at` never runs because no types satisfy the iftypes
 * around it, the guard of its method, and the constraints. A check of the type
 * `a` against `b` always holds there. `b` can be NULL.
 *
 * Leaves out an iftype or a clause of the guard if nothing connects it to a type
 * parameter in `a` or `b`. So false for types without type parameters.
 *
 * If `at` is in the guard, the guard doesn't count: it's evaluated to select the
 * method.
 *
 * False doesn't show that the code can run. Always false if `at` isn't in a
 * method. For code in an object literal, a lambda or a partial application, an
 * iftype around it doesn't count. The guard of the method around the literal
 * counts only as a part of the constraints of the literal's type parameters.
 */
bool guard_never_runs(ast_t* at, ast_t* a, ast_t* b, pass_opt_t* opt);

/**
 * Like guard_never_runs, and sets *out_indet to true if an indeterminate guard
 * check prevented proving unsatisfiability.
 */
bool guard_never_runs_ex(ast_t* at, ast_t* a, ast_t* b, bool* out_indet,
  pass_opt_t* opt);

/**
 * Whether no type satisfies the guard of `method`, a specialization of a type's
 * method. Always uses the constraints and what a clause says about another
 * type parameter, so it can be true for a guard that guard_eval finds
 * undecided.
 */
bool guard_never_holds(ast_t* method, pass_opt_t* opt);

/**
 * The number of alternatives of a simplified guard: the clauses of an `or`
 * guard, or one. An unguarded method (NULL or TK_NONE) has one alternative,
 * with no clauses. guard_alt returns alternative `index`, or NULL for the one
 * with no clauses.
 */
size_t guard_alt_count(ast_t* guard);
ast_t* guard_alt(ast_t* guard, size_t index);

/**
 * The clauses of one alternative of a subtype's guard and of one alternative
 * of a supertype's guard together: the types for which both specializations
 * apply. Either alternative can be NULL.
 */
typedef struct guard_conj_t guard_conj_t;

/**
 * `h_alt` is written with the type parameters `h_tps` and `g_alt` with
 * `g_tps`. The clauses are rebound to `dst_tps`, by position. A list can be
 * NULL if the alternative needs no rebinding. The guards are simplified
 * copies, with no narrowings of their own methods.
 */
guard_conj_t* guard_conj_make(ast_t* h_alt, ast_t* h_tps, ast_t* g_alt,
  ast_t* g_tps, ast_t* dst_tps, pass_opt_t* opt);

/**
 * Whether no types satisfy all the clauses. GUARD_REL_NO doesn't show that some
 * do; see guard_conj_find_typeargs. Establishes a fresh non-monotone boundary.
 */
guard_rel_t guard_conj_unsatisfiable(guard_conj_t* conj, pass_opt_t* opt);

/**
 * Whether the clauses can't all hold because of the constraints of the type
 * parameters, or because of what one clause says about a type parameter in
 * another one. guard_conj_unsatisfiable checks neither. With `Y: X`,
 * `X <: String` and `Y <: U8` can't both hold. False doesn't show that the
 * clauses can all hold. Establishes a fresh non-monotone boundary.
 */
bool guard_conj_never_holds(guard_conj_t* conj, pass_opt_t* opt);

/**
 * Whether the type arguments `args` for the type parameters `tps` show what the
 * caller of guard_conj_find_typeargs looks for.
 */
typedef bool (*guard_typeargs_fn)(void* context, ast_t* tps, ast_t* args,
  pass_opt_t* opt);

/**
 * Start a new limit on the work of guard_conj_find_typeargs, unless a search is
 * in progress.
 */
void guard_typeargs_limit_reset(void);

/**
 * Replace the state of the limit, and return the old one. For a check whose
 * searches must not count for a search in progress.
 */
guard_typeargs_limit_t guard_typeargs_limit_swap(guard_typeargs_limit_t limit);

/**
 * Look for type arguments that satisfy the constraints and all the clauses of
 * `conj`, and that fail each of the `earlier` conjunctions for sure. `accept`
 * also has to accept them, unless it's NULL. `method_tps` are the type
 * parameters of the method that the clauses are written with, or NULL. The
 * clauses can also name type parameters of the types around it.
 *
 * True means that a program can have such type arguments. False means that the
 * search found none, and there can still be some. A type argument can be the
 * type parameter itself if the clauses don't name it, so `accept` can only rely
 * on types that name no type parameter. Establishes a fresh non-monotone
 * boundary.
 */
bool guard_conj_find_typeargs(guard_conj_t* conj, guard_conj_t** earlier,
  size_t earlier_count, ast_t* method_tps, guard_typeargs_fn accept,
  void* context, pass_opt_t* opt);

/**
 * Whether `guard`, written with `tps`, holds for every type that satisfies the
 * clauses. Type parameters that must have the same type argument count as one.
 * Establishes no boundary.
 */
guard_rel_t guard_conj_covered_by(guard_conj_t* conj, ast_t* guard,
  ast_t* tps, ast_t* dst_tps, pass_opt_t* opt);

/**
 * The clauses as bounds. Free the result with guard_bounds_free before the
 * conjunction.
 */
guard_bounds_t* guard_conj_bounds(guard_conj_t* conj, pass_opt_t* opt);

void guard_conj_free(guard_conj_t* conj);

/**
 * Return true if no concrete type can satisfy `constraint`. Sets *out_indet to
 * true, if it isn't NULL, if an indeterminate check prevented deciding
 * satisfiability.
 */
bool guard_constraint_unsatisfiable_ex(ast_t* constraint, bool* out_indet,
  pass_opt_t* opt);

/**
 * Whether the constraints keep bare types out of the type argument for `tp`, or
 * nothing can satisfy them. The constraints are those of `tp` and of
 * every type parameter that is connected to it: the constraint of one mentions
 * the other, directly or through more type parameters.
 *
 * Looks at the type parameters of the methods and types around `tp`, `pos` and
 * the code that is checked. The guards of these methods count as constraints,
 * and so do the conditions of the `iftype`s around `pos` and that code. `bare`
 * has the results so far for the other type parameters, and this can add to it.
 * GUARD_REL_INDETERMINATE if none of them is known to do that, and the check of
 * one stopped before deciding. `*undecided` is then that constraint, unless it
 * was set before.
 */
guard_rel_t guard_component_excludes_bare(ast_t* tp, ast_t* pos,
  bare_search_t* bare, ast_t** undecided, pass_opt_t* opt);

/**
 * Whether nothing can satisfy the constraints around the iftype `owner` that
 * are connected to `tp`, or to a type parameter in `type`, together with the
 * condition of `owner`. So no value can leave its branch then. `undecided` is
 * as for guard_component_excludes_bare.
 */
guard_rel_t guard_component_unsatisfiable(ast_t* tp, ast_t* type,
  ast_t* owner, ast_t** undecided, pass_opt_t* opt);

// Which constraints of a type parameter count when two types that name it are
// compared. See guard_typeparam_domain.
typedef enum
{
  // Its constraints and the conditions of the iftypes around the code.
  TYPEPARAM_ACTIVE,

  // Only its constraints, because nothing can satisfy the conditions too.
  TYPEPARAM_DECLARED,

  // None, because nothing can satisfy its constraints. Then two types that name
  // it are only equivalent if they're the same type.
  TYPEPARAM_NONE,

  // ponyc can't tell which of the above it is.
  TYPEPARAM_UNDECIDED
} typeparam_domain_t;

/**
 * Which constraints count for the type parameter `tp` in the code that is
 * checked. If nothing could satisfy the ones that count, every two types that
 * name it would be equivalent. This looks at all type parameters that are
 * connected to `tp`, as guard_component_unsatisfiable does.
 */
typeparam_domain_t guard_typeparam_domain(ast_t* tp, pass_opt_t* opt);

/**
 * Find the type parameters that have to be the same as another type. There are
 * three reasons for that:
 * - The type arguments of a class, an actor, a primitive or a struct have to
 *   match exactly. With `B: (Box[D] & Box[C val])`, D has to be C val. The
 *   other type can name type parameters: with `B: (Box[D] & Box[K])`, D has to
 *   be the same as K.
 * - Only the type argument of a constructable type parameter satisfies it as a
 *   constraint. With `E: C #read, D: E`, D has to be the same as E.
 * - The constraints of two type parameters lead to each other, after this
 *   replaces the ones that have to be the same. With `D: A, E: D,
 *   B: (Box[A] & Box[E])`, D has to be the same as A.
 *
 * `defs` are `count` type parameters, with the constraints to use. For each one
 * that this solves, adds the type parameter to the TK_TYPEPARAMS `params` and
 * its type to the TK_TYPEARGS `args`. The types name no solved type parameter.
 * If the type is another type parameter, sets `same_as[i]` to its index in
 * `defs`, and sets it to `count` if not. `same_as` has room for `count`.
 *
 * Returns GUARD_REL_NO if this shows that no type arguments satisfy the
 * constraints, as with `B: (Box[D] & Box[Box[D]])`. Returns
 * GUARD_REL_INDETERMINATE if this takes too much work. In both cases, don't use
 * what this filled in.
 *
 * GUARD_REL_YES doesn't show that type arguments exist. This doesn't compare
 * capabilities, as in `(Box[C val] & Box[C ref])`, and doesn't check that a
 * type satisfies the constraint of its type parameter. A type parameter that
 * isn't added can still have only one possible type argument.
 */
guard_rel_t guard_forced_typeargs(ast_t** defs, size_t count, ast_t* params,
  ast_t* args, size_t* same_as, pass_opt_t* opt);

/**
 * The members of `type`, if it is a union and each member is a class, an actor,
 * a primitive or a struct, or an intersection with one of these. A concrete
 * type argument only fits such a union if it fits one of the members. This
 * opens a union inside the union, and an alias of one. Returns a new union that
 * the caller frees, or NULL for another type. If there are more than `limit`
 * members, this stops early, and the result has some of them, but still more
 * than `limit`.
 */
ast_t* guard_class_choices(ast_t* type, size_t limit);

/**
 * Whether `type` has no type parameter, viewpoint or `this` in it.
 */
bool guard_is_closed(ast_t* type);

/**
 * The type in `args` for the type parameter `def`, or NULL if `def` isn't in
 * `params`. `params` and `args` are from guard_forced_typeargs.
 */
ast_t* guard_forced_typearg(ast_t* def, ast_t* params, ast_t* args);

/**
 * Compute the satisfiable capset_t bitmask for a declared TK_TYPEPARAM `tp`
 * over its forward declared-constraint graph (0 = unsatisfiable, 1 bit =
 * single capability, >1 bits = multiple). When `cache_deps` is true, also
 * caches cycle-free transitive dependencies in `program_set_typeparam_canon`.
 *
 * `*status` says what the compiler could decide. When that isn't
 * everything, the result has every capability that a type argument could have,
 * and maybe others.
 */
capset_t guard_constraint_exact_capset(ast_t* tp, pass_opt_t* opt,
  bool cache_deps, capset_status_t* status);

/**
 * Returns GUARD_REL_YES if `constraint`
 * is provably unsatisfiable, GUARD_REL_NO if not, or GUARD_REL_INDETERMINATE
 * if the check stopped before deciding.
 */
guard_rel_t guard_constraint_unsatisfiable_rel(ast_t* constraint,
  pass_opt_t* opt);

/**
 * Like guard_never_runs, returning GUARD_REL_YES if the enclosing guard and
 * iftype clauses for `a` (and `b`) never hold, GUARD_REL_NO if they may hold,
 * or GUARD_REL_INDETERMINATE if the check stopped before deciding.
 */
guard_rel_t guard_never_runs_rel(ast_t* at, ast_t* a, ast_t* b,
  pass_opt_t* opt);

/**
 * Computes lower and upper bounds on the satisfiable capabilities of `tp` over
 * its forward constraint graph, preserving `opt->check.undecided_caps`.
 * `*out_certain` receives capabilities proven satisfiable, `*out_possible`
 * receives proven or undecided capabilities, and `*out_sat_indet` is true when
 * satisfiability of `tp` itself could not be decided.
 */
void guard_constraint_capset_bounds(ast_t* tp, capset_t* out_certain,
  capset_t* out_possible, bool* out_sat_indet, pass_opt_t* opt);

/**
 * Whether `tp` has zero satisfiable capabilities over its forward constraint
 * graph. Returns GUARD_REL_YES if no capability is satisfiable, GUARD_REL_NO
 * if at least one capability is proven satisfiable and `tp` itself is
 * satisfiable, or GUARD_REL_INDETERMINATE otherwise. Preserves
 * `opt->check.undecided_caps`.
 */
guard_rel_t guard_constraint_capset_unsat(ast_t* tp, pass_opt_t* opt);

/**
 * Whether a constraint-capset solve is currently active on this thread.
 */
bool guard_in_capset_solve(void);

/**
 * Owns temporary type parameters created by `guard_this_pool_isolate` so open
 * `this` viewpoints from distinct call frames do not collide while recursive
 * calls reuse the same canonical parameters. Fields are internal; destroy only
 * after freeing every AST isolated with this pool.
 */
typedef struct guard_this_pool_t
{
  ast_t* scope;
  ast_t* params;
  bool temp_entered;
} guard_this_pool_t;

/**
 * Initialize `pool`. `scope` must be a non-NULL attached AST node in scope for
 * builtin type lookup.
 */
void guard_this_pool_init(guard_this_pool_t* pool, ast_t* scope);

/**
 * Release all temporary type parameters owned by `pool` and leave its
 * temporary-typeparam region if entered. Call only after freeing every AST
 * isolated with `pool`.
 */
void guard_this_pool_destroy(guard_this_pool_t* pool);

/**
 * Return true if `a` and `b` are both NULL or have identical written types.
 */
bool guard_typeargs_same(ast_t* a, ast_t* b);

/**
 * Return true if `typeargs` contains any non-type-parameter argument or any
 * temporary `this` placeholder owned by `pool`, meaning the call instance
 * counts toward substitution limits.
 */
bool guard_this_pool_typeargs_limited(const guard_this_pool_t* pool,
  ast_t* typeargs);

/**
 * Replace open TK_THISTYPE nodes in `*a` and `*b` with temporary `#read` type
 * parameters from `pool`, collapsing redundant `#read` `this` arrows and
 * canonicalizing pool parameters in left-to-right order of first occurrence.
 * Returns false if any reachable non-pool TK_TYPEPARAMREF has a constraint or
 * narrowing owner that transitively mentions TK_THISTYPE or a `pool`
 * parameter, or if pool allocation fails; on false, frees and nulls `*a` and
 * `*b` (when non-NULL), and callers must check conservatively without
 * substitution. Either `a`, `b`, or their pointees may be NULL.
 */
bool guard_this_pool_isolate(guard_this_pool_t* pool, ast_t** a, ast_t** b,
  pass_opt_t* opt);

PONY_EXTERN_C_END

#endif
