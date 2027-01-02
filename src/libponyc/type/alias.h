#ifndef TYPE_ALIAS_H
#define TYPE_ALIAS_H

#include <platform.h>
#include "../ast/ast.h"
#include "../ast/frame.h"
#include "../pass/pass.h"
#include "cap.h"
#include "guard.h"
#include "typealias.h"
#include "typeparam.h"

PONY_EXTERN_C_BEGIN

// Alias a type in expression handling. Returns `type` unchanged when aliasing
// alters no component, a newly allocated tree (owned by caller) when it does,
// or NULL on type-alias unfold failure. When a union or intersection changes,
// each nested type of the same kind that also changes, written directly or
// through a type alias, is replaced by its members. If an alias replaced this
// way repeats, its members are added once. An alias that doesn't change stays,
// each time it is written. An element of a tuple that is an alias is replaced
// by the type it becomes, if it changes. When aliases repeat often
// (alias_repeats_often), an alias that is an element of a tuple or a member of
// a union, or an alias for a union in an intersection, can become a reference
// to the same alias instead, with a `^`, with a `!` or with neither, that
// unfolds to the type it becomes. A union in which this changes the capability
// of a member keeps only one of the members that are the same type
// (merge_same_members).
ast_t* alias(ast_t* type, pass_opt_t* opt);

// The type of an alias of a value of `type` in a place that holds it, such as a
// local without a written type: `C val` for `(C iso^ | C val)`, because a value
// of that type is a `C val`, and not `(C iso | C val)`. A union that loses a
// member this way also keeps only one of the members that are the same type.
// Same return ownership and NULL contract as `alias`.
ast_t* alias_held(ast_t* type, pass_opt_t* opt);

// Alias non-ephemeral components of a type while keeping ephemeral components
// ephemeral. Same return ownership, NULL contract and treatment of nested
// types as `alias`.
ast_t* alias_keep_ephemeral(ast_t* type, pass_opt_t* opt);

/**
 * Apply a `^` (TK_EPHEMERAL) or `!` (TK_ALIASED) written without a capability
 * to a whole type, as add_step does. May return `type` itself; the caller owns
 * any other result.
 */
ast_t* apply_modifier(ast_t* type, token_id eph, pass_opt_t* opt);

/**
 * Whether alias() or consume_type() is in a walk on this thread that keeps type
 * aliases in tuples, unions and intersections as references, because they
 * repeat often. The result of an unfold can depend on this.
 */
bool alias_keeping_elements();

/**
 * Returns whether to add another copy of `member`, which comes from a type
 * alias, to a union or intersection that has its aliases expanded, and counts
 * it in `added` if so. `kind` is TK_UNIONTYPE or TK_ISECTTYPE.
 * `last` is the last member it has so far, or NULL.
 *
 * An intersection gets at most two copies: is_isect_compatible checks a member
 * that repeats against itself, so whether it repeats matters, but not how
 * often. The members of a union aren't checked against each other, so a union
 * gets one. It gets a second copy only while it has a single member, so that it
 * stays a union of two. Without a limit, aliases that each use the level below
 * twice double the size of the type with each level.
 *
 * Start with `added` NULL, pass the same one for each member of the union or
 * intersection, and free it with alias_memo_free.
 */
bool add_member_copy(alias_memo_t** added, ast_t* member, token_id kind,
  ast_t* last);

/**
 * Returns true if every pair of members in `isect` has compatible capabilities
 * (including members of any nested type-aliased intersection). If the same
 * alias to an intersection is in `isect` more than once, only the first one
 * counts. When `allow_ephemeral` is false, ephemeral capabilities (`iso^`,
 * `trn^`, `#send^`, `#any^`) are incompatible with every capability, including
 * `tag`.
 */
bool is_isect_compatible(ast_t* isect, bool allow_ephemeral, pass_opt_t* opt);

/**
 * Run merge_same_members on each union in `*astp` that has a member with
 * another capability than in `before`. A conversion made `*astp` from `before`.
 */
void merge_converted_unions(ast_t* before, ast_t** astp, pass_opt_t* opt);

/**
 * Consume a type, optionally changing its capability to cap. When cap is a
 * capability, an arrow `L->R` gives `R` with that capability and no arrow.
 *
 * Returns NULL if an intersection has incompatible members or if a capability
 * cannot convert to cap. When allow_ephemeral is false, returns NULL for iso^,
 * trn^, an intersection containing iso^, trn^, #send^, or #any^, or an arrow
 * that can be iso^ or trn^. When allow_ephemeral is true, preserves
 * already-ephemeral capabilities.
 * Without allow_ephemeral, the type has to hold a value, so a member of a union
 * that fold_as_held leaves out doesn't make it NULL. A `(C iso^ | C val)` is a
 * `C val`.
 * The members of a union nested in a union become members of the outer union.
 * If the nested union is written as an alias and the same alias repeats, its
 * members are added once. If different aliases add the same member,
 * add_member_copy limits how many copies of it are added. The same applies to
 * an intersection nested in an intersection.
 * When aliases repeat often (alias_repeats_often), an alias that is an element
 * of a tuple or a member of a union, or an alias for a union in an
 * intersection, can become a reference to the same alias instead, as for
 * `alias`. The members of a nested union then stay behind that reference.
 * When cap is a capability, a union with a member that changes keeps only one
 * of the members that are the same type (merge_same_members).
 * When cap is a capability and the type is an arrow, every capability the
 * consumed arrow can have must convert to cap. When those capabilities can't
 * be listed, its upper bound must, and an arrow with no upper bound gives
 * NULL.
 * When cap is a capability, `pos` is the `consume` expression, and the
 * recorded change keeps its position. Otherwise `pos` may be NULL.
 */
ast_t* consume_type(ast_t* type, token_id cap, bool allow_ephemeral,
  ast_t* pos, pass_opt_t* opt);

/**
 * Like consume_type, and populates `refused` (when non-NULL) if consumption
 * fails because a type parameter can't take the capability. Otherwise
 * `refused->name` is NULL.
 */
ast_t* consume_type_checked(ast_t* type, token_id cap, bool allow_ephemeral,
  ast_t* pos, pass_opt_t* opt, refused_cap_t* refused);

/**
 * Consume a type as consume_type with no capability and allow_ephemeral
 * false does, and also return NULL for a type that is `iso^` or `trn^` for
 * some type arguments or receiver, or for a union, intersection or tuple with
 * such a member, such as `A^` or `(A^ | None)` for `A: #send`. Members of a
 * union that fold_as_held leaves out still don't count. Use for positions that
 * can't hold an ephemeral type.
 */
ast_t* consume_binding_type(ast_t* type, pass_opt_t* opt);

/**
 * Apply the recorded changes of `from`, for which cap_series_eph_only is true,
 * to a copy of `type`, one at a time. `type` is what `from` stands for without
 * them.
 */
ast_t* apply_eph_changes(ast_t* type, ast_t* from, pass_opt_t* opt);

/**
 * Returns true when consume_binding_type rejects `type` only because `type`,
 * or an element of it, is `iso^` or `trn^` for some type arguments or
 * receiver.
 */
bool is_binding_type_maybe_unique_only(ast_t* type, pass_opt_t* opt);

/**
 * For each type parameter in `type` that has #send* or #any* and no `!`, add a
 * note at `pos` that says to write it with one. This also looks in type aliases
 * and viewpoints. Use it when `type` can be ephemeral where that isn't allowed.
 */
void note_star_typeparam(errorframe_t* frame, ast_t* pos, ast_t* type);

/**
 * Returns NULL when type can't be recovered to cap. Otherwise returns a new
 * unattached type that the caller owns, except for a function, infer, error or
 * don't-care type, for which it returns type itself. `pos` is the expression
 * that recovers it, and the recorded change keeps its position. If `cap` is
 * TK_NONE, a union of which every value can be sent stays as it is, and any
 * other union loses its redundant members (fold_as_value) before the recovery.
 */
ast_t* recover_type(ast_t* type, token_id cap, ast_t* pos, pass_opt_t* opt);

/**
 * Like recover_type, and populates `refused` if recovery fails because a type
 * parameter can't take the capability. Otherwise `refused->name` is NULL. If it
 * fails because the compiler can't tell which members of a union are redundant,
 * `refused->undecided_union` is true.
 */
ast_t* recover_type_checked(ast_t* type, token_id cap, ast_t* pos,
  pass_opt_t* opt, refused_cap_t* refused);

/**
 * Recovers a constructable TK_TYPEPARAMREF constructor result `type` to `cap`
 * (`TK_ISO`, `TK_TRN`, or `TK_VAL`), applying `cap^` for `iso`/`trn` and `val`
 * for `val` with declared-constraint canonicalization and capability-refusal
 * checks. Returns a new unattached type that the caller owns, or NULL if `cap`
 * is refused.
 */
ast_t* recover_typeparam_ctor(ast_t* type, token_id cap, ast_t* pos,
  pass_opt_t* opt);

/**
 * What a `.>` call can't do to its receiver.
 *
 * `unique` is true when a call to a ref or box method leaves no alias outside
 * the isolation boundary of an iso^ or trn^ receiver: each argument is safe to
 * write into every member of the receiver type.
 *
 * `iso` and `trn` are true when the method can't move a receiver that is an iso
 * or a trn out of where the call read it, because that is a variable of the
 * caller, or because each argument is safe to write into an iso or a trn.
 */
typedef struct chain_keep_t
{
  bool unique;
  bool iso;
  bool trn;
} chain_keep_t;

/**
 * The type of a receiver after a `.>` call, as a new unattached type that the
 * caller owns: a copy of `type` when the chain keeps it, an alias of `type`
 * when the method can move the receiver, or `type` with one capability for all
 * of its members and each arrow replaced by its target. Call chain_type once
 * for each member of a union, unless the union is nested in an intersection.
 * `fun_caps` holds the `fun_count` capabilities from lookup_method_caps, none
 * of them TK_AT. `pos` is the `.>` call, and the recorded change keeps its
 * position. A trn^ stays a trn^ after a `fun box`. That is safe only because
 * lookup.c makes `this` a box, not a ref, for a `.>` on a trn^ (see
 * cap_box_this in type/cap.h). With a ref, the method could keep a ref of what
 * is in the object, and the trn^ can then become a val. With one capability for
 * all members, a union that changes keeps only one of the members that are the
 * same type.
 */
ast_t* chain_type(ast_t* type, const token_id* fun_caps, int fun_count,
  chain_keep_t keep, ast_t* pos, pass_opt_t* opt);

/**
 * Whether each member and element of `type` can be sent to another actor. This
 * works in any pass.
 */
bool is_type_sendable(ast_t* type, pass_opt_t* opt);

/**
 * Whether every value of `type` can be sent to another actor. A value of
 * `(C ref | C tag)` is a `C tag`, so it can. This compares types, so it needs
 * the traits pass. False if ponyc can't decide.
 */
bool sendable(ast_t* type, pass_opt_t* opt);

/**
 * As sendable, but GUARD_REL_INDETERMINATE if the answer depends on a subtype
 * check that ponyc can't decide.
 */
guard_rel_t sendable_3val(ast_t* type, pass_opt_t* opt);

/**
 * Apply the step `op` to `type`, which the caller owns, as alias or
 * consume_type does. Where consume_type gives NULL, such as for an intersection
 * of an iso and a ref, this changes each member. An alias that can't be
 * unfolded stays as it is. Returns the result, which may be `type`. This frees
 * `type` if it isn't the result.
 */
ast_t* add_step(ast_t* type, cap_eph_op_t op, pass_opt_t* opt);

/**
 * `type` with the `count` steps in `ops`, as a new type that the caller owns.
 */
ast_t* add_steps(ast_t* type, const cap_eph_op_t* ops, size_t count,
  pass_opt_t* opt);

/**
 * If the compiler made `arrow` as `ref->T` to record steps on T, T without the
 * steps, which `arrow` owns. Otherwise NULL. The rules about written viewpoints
 * don't apply to a recorded one. Once PASS_TYPEALIAS_RECURSION has accepted the
 * aliases, opening an alias applies the steps, except in the type arguments of
 * a reference that leads to a recursive alias. typealias_unfold_defer_arrows
 * can also leave them in a member of a union or a tuple.
 */
ast_t* viewpoint_recorded_type(ast_t* arrow);

/**
 * If `arrow` is a compiler-recorded `ref->T` with steps
 * (`viewpoint_recorded_type(arrow) != NULL`), returns T with those steps as a
 * new type that the caller owns. `ref->T` is the same type as T, and the names
 * pass uses it to record a step on an alias that it can't look into yet.
 * Returns NULL for any other viewpoint (including a non-recorded `ref->T` with
 * whole-type steps) or while the alias still cannot be opened.
 */
ast_t* viewpoint_only_steps(ast_t* arrow, pass_opt_t* opt);

/**
 * Whether any type parameter referenced in `type` definitely has zero valid
 * type-argument instantiations under its constraints, narrowings, connected
 * entity and method sibling parameters, and (when `pos != NULL`) enclosing
 * `iftype` and guard conditions at `pos`. Unused type-alias arguments are
 * skipped.
 *
 * Returns GUARD_REL_YES when a referenced type parameter definitely has zero
 * valid instantiations. Returns GUARD_REL_INDETERMINATE when `opt == NULL`,
 * or when no parameter is proven unsatisfiable and either satisfiability or
 * the exact capability set cannot be decided for a parameter's declared or
 * narrowed constraints, or `opt->check.undecided_caps` is raised during alias
 * unfolding or guard checks. Returns GUARD_REL_NO otherwise. Preserves
 * `opt->check.undecided_caps`.
 */
guard_rel_t type_has_unsatisfiable_typeparam(ast_t* type, ast_t* pos,
  pass_opt_t* opt);

/**
 * Whether every value of `type` is a `super`, whatever its capability. A type
 * parameter counts for what its constraints allow at `pos`. If no type
 * arguments fit it there, the answer is yes, because there is no value. `super`
 * has no type parameters. A literal without a type of its own isn't one.
 *
 * With `B: (Box[A] & Box[Bool])` and a class `Box`, `A` has to be `Bool`. With
 * a trait or an interface it doesn't, because a type can be both. If a union in
 * a constraint leaves a choice, every value has to be a `super` in each case.
 * typeparam_single_cap_target lists what the search for those cases doesn't
 * find. Then the answer isn't yes. It's GUARD_REL_INDETERMINATE if there are
 * too many cases. A union in the constraint of a type parameter that `type`
 * names leaves a choice only if the type argument has to be concrete.
 * A member that no type can fit still counts if an `iftype` around `pos`
 * narrows a connected type parameter. fits_by_constraints looks at the
 * constraints in the same way, also for the type parameters that its target
 * names.
 *
 * `pos` can be NULL only if `type` has no type parameters.
 */
guard_rel_t satisfies_ignore_cap(ast_t* type, ast_t* super, ast_t* pos,
  pass_opt_t* opt);

/**
 * Whether a value of `type` fits `target` at `pos` because of what the
 * constraints of the type parameters in them say together. is_subtype looks at
 * each type parameter on its own, so call this after it says no. `pos` can't be
 * NULL.
 *
 * With `B: (Box[A] & Box[U8])` and a class `Box`, `A` has to be `U8`, so an `A`
 * fits a `U8`. With `B: (Box[A] & (Box[U8] | Box[U16]))`, it fits a
 * `(U8 | U16)`. If no type arguments satisfy the constraints at `pos`, the
 * answer is yes, because there is no value.
 *
 * If the answer is no because of what the constraints say together, replaces
 * the frames in `errorf` by the ones for the types in the first case in which
 * the value doesn't fit. `errorf` can be NULL. GUARD_REL_INDETERMINATE if the
 * compiler can't decide, or if there are too many cases.
 *
 * The answer isn't yes in some cases where the value fits:
 * - The ones in satisfies_ignore_cap.
 * - A type argument in `type` or `target` fits only because of a bound.
 * - A type parameter that names another one in its constraint has to be a type
 *   that the value is only a part of. With `X: A` and `B: (Box[X] & Box[(U8 |
 *   U16)])`, a `(U8 | U16)` fits `A`, and a `U8` does too, but this doesn't
 *   find that.
 * - `type` is the type of a constructor call that would only fit after an
 *   automatic recovery, and the constraint of the type parameter in `target`
 *   doesn't name the class.
 */
guard_rel_t fits_by_constraints(ast_t* type, ast_t* target, ast_t* pos,
  errorframe_t* errorf, pass_opt_t* opt);

/**
 * Whether `typearg` can be the type argument for `typeparam` at `pos` because
 * of what the constraints of the type parameters in `typearg` and `constraint`
 * say together. `constraint` is the one of `typeparam`, with the type arguments
 * in it. Call this after typearg_fault finds a fault. `pos` can't be NULL.
 *
 * With `D: (Box[A] & Box[C ref])` and a class `Box`, a `C ref` is in the
 * constraint `A`. This looks at the constraints like fits_by_constraints, with
 * two differences. The condition of an `iftype` around `pos` can also rule out
 * a member of a union in a constraint. If no type arguments satisfy the
 * constraints, the answer is no.
 */
guard_rel_t typearg_fits_by_constraints(ast_t* typeparam, ast_t* typearg,
  ast_t* constraint, ast_t* pos, pass_opt_t* opt);

/**
 * The type that `type` is at `pos` for all type arguments, because of what the
 * constraints of the type parameters in it say together. With
 * `B: (Box[D] & Box[C val])` and a class `Box`, `D->C ref` is a `val->C ref`.
 * The result has no type parameters, and the caller frees it.
 *
 * Returns NULL if this doesn't find one type: there are more, there are no type
 * arguments, or ponyc can't tell. Also returns NULL if `type` names a type
 * parameter that isn't connected to the first one in it.
 */
ast_t* type_in_each_case(ast_t* type, ast_t* pos, pass_opt_t* opt);

/**
 * Adds to `frame` that satisfies_ignore_cap can't tell whether every value of
 * `type` is a `super`, which is a name for the message.
 */
void add_undecided_value_note(pass_opt_t* opt, errorframe_t* frame, ast_t* ast,
  ast_t* type, const char* super);

/**
 * Determines whether a TK_TYPEPARAMREF target `ref` (with no explicit concrete
 * capability and not ending in a viewpoint) has a single base concrete
 * capability in `{TK_ISO, TK_TRN, TK_VAL}` across all valid instantiations
 * (after `ref`'s `!`/`^` modifiers and across tuple elements). Checks
 * forward-only declared constraints and `ref`'s active constraints within
 * `orig_def`'s connected dependency component at `pos` (including constraints
 * on connected siblings that directly or transitively reference `orig_def`
 * when `orig_def` is constructable). Then checks the constraints of the
 * component together, so that the constraint of one type parameter can rule out
 * a member of a union in the constraint of another one.
 *
 * `orig_def` is the active TK_TYPEPARAM definition for `ref`. `comp_unsat`
 * points to an optional precomputed unsatisfiability result for `orig_def` at
 * `pos`, or is NULL when not precomputed.
 *
 * Returns GUARD_REL_YES if one of these checks finds a single capability,
 * GUARD_REL_NO if they rule one out, and GUARD_REL_INDETERMINATE if that isn't
 * known, or if the third one has too many or too large cases to look at. If it
 * finds that the constraints together have no type arguments, only the declared
 * constraints that `orig_def` leads to count. With GUARD_REL_YES, writes the
 * base capability to `*out_cap` and the target ephemerality (`TK_EPHEMERAL` if
 * any surviving instantiation after modifiers is `iso^` or `trn^`, else
 * `TK_NONE`) to `*out_eph`, if they aren't NULL. Preserves
 * `opt->check.undecided_caps`.
 *
 * In some cases, `ref` has a single capability, or there are no type arguments,
 * and this doesn't find it:
 * - It depends on a type argument of a trait or an interface, or on a member of
 *   a union that is a type argument, as in `Box[(A | None)]`.
 * - It depends on a union with a member that isn't a class, an actor, a
 *   primitive or a struct, or an intersection with one of these. A member that
 *   no type can fit doesn't count.
 * - It depends on a union in the constraint of a type parameter that doesn't
 *   need a concrete type argument and that a constraint names.
 * - A type that a type parameter has to be has `this->` in it.
 * - Two type parameters are the same, and the constraint of one names the other
 *   with a capability or a `!`, as in `D: K val`.
 */
guard_rel_t typeparam_single_cap_target(ast_t* ref, ast_t* orig_def,
  ast_t* pos, const guard_rel_t* comp_unsat, token_id* out_cap,
  token_id* out_eph, pass_opt_t* opt);

/**
 * Returns a new type for the capability set `cap` without a type, such as the
 * `#send` in `[A: #send]`. Returns NULL if the program has no builtin package.
 * `from` is a node in the program.
 */
ast_t* type_bare_cap_set(ast_t* from, token_id cap, pass_opt_t* opt);

PONY_EXTERN_C_END

#endif
