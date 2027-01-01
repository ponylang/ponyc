#ifndef TYPE_VIEWPOINT_H
#define TYPE_VIEWPOINT_H

#include <platform.h>
#include "ponyassert.h"
#include "../ast/ast.h"
#include "../pass/pass.h"
#include "cap.h"
#include "guard.h"

PONY_EXTERN_C_BEGIN

/**
 * Returns the l_type->r_type.
 */
ast_t* viewpoint_type(ast_t* l_type, ast_t* r_type, pass_opt_t* opt);

/**
 * Canonical constructor for the dispatched `this` capability of calling a
 * `fun box` method on `receiver`. `kept` is true for receiver-retaining
 * operations (`.>` chains and `~` partial applications).
 *
 * Returns a bare capability (`TK_REF`, `TK_VAL`, `TK_BOX`) for concrete or
 * fixed-origin receivers, the inner origin (`TK_THISTYPE`, a
 * non-union-admitting `TK_TYPEPARAMREF`, or an inner `TK_DISPATCHTHIS` /
 * `TK_DISPATCHTHIS_KEPT`) when the dispatched capability is always identical
 * to that origin, an open `TK_DISPATCHTHIS` / `TK_DISPATCHTHIS_KEPT` node
 * otherwise, or NULL when the dispatched `this` capability is undefined (such
 * as tuples, cyclic-only type aliases, or NULL).
 */
ast_t* viewpoint_dispatch_this(ast_t* receiver, bool kept, ast_t* pos,
  pass_opt_t* opt);

/**
 * Re-evaluate and replace `*astp` (which must be a `TK_DISPATCHTHIS` or
 * `TK_DISPATCHTHIS_KEPT` node) after substitution or child reduction.
 * Reduces standalone all-`tag` concrete receivers (outside `TK_ARROW`) to
 * `TK_TAG` and, at `PASS_REACH` or later, replaces undefined or unreduced
 * closed receivers with `TK_BOX`. Returns true if `*astp` was replaced.
 */
bool viewpoint_reduce_dispatch_this(ast_t** astp, pass_opt_t* opt);

/**
 * Whether `ref` (a `TK_TYPEPARAMREF`) can be instantiated with a union type.
 * When `declared_only` is true, checks the declared type parameter definition
 * (preserving temporary definitions) rather than an `iftype`-narrowed one.
 */
bool viewpoint_typeparam_can_be_union(ast_t* ref, bool declared_only);

/**
 * A function that viewpoint_ctx_each_type calls on each type in a view
 * context. `typep` points at a copy of the pointer to the type, not at the
 * context's own pointer. To replace the type, call `ast_replace(typep, ...)`.
 * When the visitor returns, `*typep` must point at the type that is now at that
 * place in the context. Assigning to `*typep` alone doesn't change the
 * context.
 */
typedef void (*viewpoint_ctx_visit_t)(ast_t** typep, void* env);

/**
 * Call `visit` on each type that the view context of `arrow` holds (see
 * ast_arrow_view_ctx): the leaf, then each segment's gate and each of its
 * siblings, innermost segment first. An absent leaf or gate gives no call. A
 * TK_VIEWFORCED segment gives a call for its gate only. Does nothing when
 * `arrow` has no context.
 */
void viewpoint_ctx_each_type(ast_t* arrow, viewpoint_ctx_visit_t visit,
  void* env);

/**
 * A function that compares two types from the view contexts of two arrows,
 * in the caller's sense of the same type.
 */
typedef bool (*viewpoint_same_type_t)(ast_t* a, ast_t* b, void* env);

/**
 * Whether viewpoint_shorten_arrow shortens this node: it's an arrow with a view
 * through ref, val or box of such an arrow, and one view does the same.
 */
bool viewpoint_can_shorten_arrow(ast_t* type);

/**
 * Replaces the two views of an arrow, for which viewpoint_can_shorten_arrow is
 * true, with one. The caller owns the arrow.
 */
void viewpoint_shorten_arrow(ast_t* arrow);

/**
 * Whether two arrows adapt their sides the same way: the same whole-type `!`
 * and `^` steps, and the same view context. Two contexts are the same when
 * neither arrow has one, or when they have the same leaf and the same segments
 * in the same order: the same gate, and siblings that are both TK_VIEWFORCED
 * or the same types in any order. An absent leaf or gate is the same only
 * as an absent one. `same` compares two types that are both present. Include
 * this in any structural comparison of arrows.
 */
bool viewpoint_arrow_same_marks(ast_t* a, ast_t* b, viewpoint_same_type_t same,
  void* env);

/**
 * Pass what viewpoint_arrow_same_marks compares to `append` and `visit_type`,
 * for hashes and cache keys. Each type in the view context goes to
 * `visit_type`, which must write a self-delimiting fingerprint sequence for
 * it. `visit_type` is never given an absent leaf or gate.
 *
 * Siblings go in the order that the arrow lists them. Two arrows that are the
 * same except for that order give different keys, which costs a cache miss.
 */
void viewpoint_arrow_marks_fingerprint(ast_t* arrow, void (*append)(uint32_t),
  void (*visit_type)(ast_t*));

/**
 * How an arrow's left side adapts its right side where the left side is
 * `iso^` or `trn^`. Both VIEWPOINT_DOWNGRADE_EXCEPT_ISO and
 * VIEWPOINT_DOWNGRADE_VARIES satisfy viewpoint_varies; only
 * VIEWPOINT_DOWNGRADE_VARIES is split by viewpoint_every_case.
 */
typedef enum viewpoint_downgrade_t
{
  // As itself, `iso^` or `trn^`, at every instantiation.
  VIEWPOINT_DOWNGRADE_NEVER,

  // As `val`, at every instantiation.
  VIEWPOINT_DOWNGRADE_ALWAYS,

  // As itself when the right side is `iso` or `iso^` (not `iso!`), and as
  // `val` otherwise.
  VIEWPOINT_DOWNGRADE_EXCEPT_ISO,

  // As itself at some instantiations and as `val` at others, or the compiler
  // can't show that the answer is always the same.
  VIEWPOINT_DOWNGRADE_VARIES
} viewpoint_downgrade_t;

/**
 * Returns the downgrade of `arrow`: how the `iso^` and `trn^` capabilities
 * that its left side can have adapt its right side.
 */
viewpoint_downgrade_t viewpoint_arrow_downgrade(ast_t* arrow, pass_opt_t* opt);

/**
 * Returns the downgrade of `arrow` assuming its left side is `iso^` or `trn^`,
 * based only on its right side and view context.
 */
viewpoint_downgrade_t viewpoint_ephemeral_arrow_downgrade(ast_t* arrow,
  pass_opt_t* opt);

/**
 * Combines left capability pairs `(l_caps, l_ephs)` with concrete right
 * capability pairs `(r_caps, r_ephs)` (not capability sets) through `arrow`,
 * applying `arrow`'s downgrade and whole-arrow `!`/`^` steps and skipping
 * unreadable pairs. Appends distinct normalized result pairs to
 * `(caps, ephs, count)` (bounded by CAP_SPLIT_MAX). Returns false if the
 * combined pairs don't fit in CAP_SPLIT_MAX.
 */
bool viewpoint_arrow_combine_caps(ast_t* arrow,
  const token_id* l_caps, const token_id* l_ephs, int l_count,
  const token_id* r_caps, const token_id* r_ephs, int r_count,
  token_id* caps, token_id* ephs, int* count, pass_opt_t* opt);

/**
 * Like viewpoint_arrow_combine_caps, using a precomputed `downgrade`.
 */
bool viewpoint_arrow_combine_caps_downgrade(ast_t* arrow,
  viewpoint_downgrade_t downgrade,
  const token_id* l_caps, const token_id* l_ephs, int l_count,
  const token_id* r_caps, const token_id* r_ephs, int r_count,
  token_id* caps, token_id* ephs, int* count);

/**
 * If `type`, or an element, a member or the right side of an arrow in it, is an
 * arrow whose downgrade is VIEWPOINT_DOWNGRADE_VARIES or
 * VIEWPOINT_DOWNGRADE_EXCEPT_ISO, add a frame to `errorf` at `pos` that says
 * why a binding can't have that type and which written type can hold the value.
 * Does nothing for any other type.
 */
void viewpoint_binding_note(errorframe_t* errorf, ast_t* pos, ast_t* type,
  pass_opt_t* opt);

/**
 * If `type` is an arrow whose downgrade is VIEWPOINT_DOWNGRADE_VARIES or
 * VIEWPOINT_DOWNGRADE_EXCEPT_ISO, add a frame to `errorf` at `pos` that says
 * why returning `name`, a local or parameter with that type, consumes it, and
 * which written type prevents that. Does nothing for any other type.
 */
void viewpoint_returned_note(errorframe_t* errorf, ast_t* pos,
  const char* name, ast_t* type, pass_opt_t* opt);

/**
 * When the downgrade of `arrow` is VIEWPOINT_DOWNGRADE_VARIES or
 * VIEWPOINT_DOWNGRADE_EXCEPT_ISO and depends on the tuple elements around it,
 * add a frame to `errorf` at `pos` for the type of each one. An error gets
 * these frames once.
 */
void viewpoint_siblings_note(errorframe_t* errorf, ast_t* pos, ast_t* arrow,
  pass_opt_t* opt);

typedef enum viewpoint_eph_t
{
  // The arrow now records the step on the whole arrow.
  VIEWPOINT_EPH_RECORDED,

  // The step changes no capability the arrow can have, so the arrow's record
  // is unchanged, or the record changes none, so the arrow has none.
  VIEWPOINT_EPH_IDENTITY,

  // The arrow has no recorded steps: apply the step to its right side. An alias
  // or a consume gives the same result there at every instantiation. An unalias
  // there undoes a `!` that the right side has.
  VIEWPOINT_EPH_NOT_APPLICABLE
} viewpoint_eph_t;

/**
 * Whether the step `op` has to be recorded on the arrow as a whole: the arrow
 * records other steps, its left side can be iso or trn, or `op` is an alias
 * that can give another result on the right side. `(val->iso)!` is a val, and
 * `val->(iso!)` is a tag. The declared constraints say what the capabilities
 * can be, also inside an iftype that narrows a type parameter. True when they
 * aren't known.
 */
bool viewpoint_arrow_takes_whole_eph(ast_t* arrow, cap_eph_op_t op,
  pass_opt_t* opt);

/**
 * Apply `op` to an arrow the caller owns as a whole, `(L->R)!` and not
 * `L->(R!)`, and return what it did. For an arrow that already records steps,
 * the result is never VIEWPOINT_EPH_NOT_APPLICABLE.
 */
viewpoint_eph_t viewpoint_arrow_apply_eph(ast_t* arrow, cap_eph_op_t op,
  ast_t* pos, pass_opt_t* opt);

/**
 * The innermost right side of an arrow, or `type` itself when it isn't one.
 */
ast_t* viewpoint_right_end(ast_t* type);

/**
 * The innermost right side of an arrow, or NULL when it isn't a nominal type
 * or a type parameter.
 */
ast_t* viewpoint_arrow_target(ast_t* arrow);

/**
 * Changes a `(cap, eph)` pair in place and returns whether it changed it.
 */
typedef bool viewpoint_cap_map_t(token_id* cap, token_id* eph);

/**
 * A viewpoint_cap_map_t that maps `iso` and `trn` (after aliasing) to
 * non-ephemeral `ref`, leaving other capabilities unchanged. A receiver that
 * varies can be an `iso` for some type arguments and a `val` for others; those
 * join to `tag`, and with this map, to `box`.
 */
bool viewpoint_isolated_to_ref(token_id* cap, token_id* eph);

/**
 * Joins `count` `(caps[i], ephs[i])` pairs to their least upper bound
 * (`upper`) or greatest lower bound, writing the result to `*out_cap` and
 * `*out_eph`. When `map` isn't NULL, each pair is transformed first, and
 * `changed`, if not NULL, records whether any pair changed. Returns false
 * when `count == 0` or the pairs have no greatest lower bound.
 */
bool viewpoint_join_caps(const token_id* caps, const token_id* ephs, int count,
  bool upper, viewpoint_cap_map_t* map, token_id* out_cap, token_id* out_eph,
  bool* changed);

/**
 * The innermost target of `arrow`, unfolding type aliases along the arrow
 * chain. If `arrow` is a type parameter reference, that's `arrow` itself. It
 * has the least upper bound (`upper`) or the greatest lower bound of the
 * capabilities that `arrow` can have, recorded as a `kind` change at `pos`.
 * When `map` isn't NULL, each capability is changed by it first, and
 * `changed`, if not NULL, says whether any was. NULL when the capabilities
 * can't be listed, have no greatest lower bound, or the unfolded target isn't
 * a nominal type or a type parameter. The result loses the link between the
 * arrow's sides and the target's type arguments.
 */
ast_t* viewpoint_arrow_join_target(ast_t* arrow, bool upper,
  viewpoint_cap_map_t* map, capentry_kind_t kind, ast_t* pos, bool* changed,
  pass_opt_t* opt);

/**
 * The innermost target of an arrow (unfolding type aliases along the arrow
 * chain), with the least upper bound of the capabilities the arrow can have,
 * recorded as a `kind` change at `pos`. NULL when those capabilities can't be
 * listed or the unfolded target isn't a nominal type or a type parameter. The
 * result loses the link between the arrow's sides and the target's type
 * arguments.
 */
ast_t* viewpoint_arrow_lub_target(ast_t* arrow, capentry_kind_t kind,
  ast_t* pos, pass_opt_t* opt);

/**
 * When `type` is an arrow whose whole-type steps end in an alias, adds the
 * frame that says so, and returns the type of the value that was aliased, which
 * the caller frees. Otherwise, or if the error already has a frame of this
 * kind, returns NULL. Also returns NULL if `errorf` is NULL.
 */
ast_t* viewpoint_alias_value_note(errorframe_t* errorf, ast_t* type,
  pass_opt_t* opt);

/**
 * When `sub` is an arrow whose whole-type steps end in an alias, add frames
 * to `errorf` that explain the type and what would satisfy `super`: consuming
 * the value, or a written `val->R` or `box->R`. Does nothing for any other
 * type or when `errorf` is NULL.
 */
void viewpoint_alias_note(errorframe_t* errorf, ast_t* sub, ast_t* super,
  pass_opt_t* opt);

/**
 * When `super` is an arrow whose whole-type steps end in an alias, add a frame
 * to `errorf` that explains the type. If `L->(R!)` can take its place and `sub`
 * is a subtype of that, add another frame that gives it. Does nothing for any
 * other type, such as a tuple with such an arrow in it, when `errorf` is NULL,
 * or when the error already has a frame about the alias of a viewpoint.
 */
void viewpoint_alias_target_note(errorframe_t* errorf, ast_t* sub,
  ast_t* super, pass_opt_t* opt);

/**
 * Returns `l_type->r_type` adapted as the arrow `orig`, whose sides are being
 * replaced: with its view context, whose types the caller has replaced in the
 * same way, and with its whole-type `!` and `^` steps applied to the result.
 * The downgrade is worked out again, so an arrow whose downgrade varied can
 * reduce once its types are known. Use viewpoint_type for an arrow that
 * replaces no other.
 */
ast_t* viewpoint_rebuild_arrow(ast_t* orig, ast_t* l_type, ast_t* r_type,
  pass_opt_t* opt);

/**
 * viewpoint_rebuild_arrow with `bound` in place of the right side of `orig`.
 * To make `bound`, take the right side of `orig` and replace the type parameter
 * at its right end by an upper bound of it, or by a member of one. The
 * downgrade still depends on the type parameter. `Any ref` is one object, but a
 * type argument that fits it can be a tuple of two. For a sendable member, this
 * can give a wider type than viewpoint_view_as.
 */
ast_t* viewpoint_rebuild_with_bound(ast_t* orig, ast_t* bound,
  pass_opt_t* opt);

/**
 * Returns a new type: `right_end` seen through each viewpoint in `type`, in
 * place of the right end of `type`. For `box->this->T` and `Any ref`, that is
 * `box->this->Any ref`. If `type` isn't an arrow, returns a copy of
 * `right_end`. Returns NULL if a viewpoint gives no type.
 *
 * `right_end` can be a type that isn't the same as the right end of `type`: an
 * upper bound of a type parameter there, or a member of one. The result is then
 * the type of the values that fit `right_end`. If `right_end`, or a member of
 * it when it's a union, is sendable, those values don't downgrade. The
 * exception is a type parameter in an intersection, where the other members can
 * still downgrade it. For any other type, the downgrade depends on the type
 * parameter, as in viewpoint_rebuild_with_bound.
 */
ast_t* viewpoint_view_as(ast_t* type, ast_t* right_end, pass_opt_t* opt);

/**
 * Whether the capability of `type` depends on a downgrade that varies: `type`
 * is an arrow whose downgrade is VIEWPOINT_DOWNGRADE_VARIES or
 * VIEWPOINT_DOWNGRADE_EXCEPT_ISO, or has one in a side, an element or a member,
 * or behind an alias, at any depth.
 *
 * viewpoint_upper and viewpoint_lower give bounds of every capability such a
 * type can have. A lower bound of a type that varies can be a capability that
 * the type never has: the one of `iso` and `val` is `iso^`.
 * viewpoint_every_case splits only VIEWPOINT_DOWNGRADE_VARIES, not
 * VIEWPOINT_DOWNGRADE_EXCEPT_ISO, so a rule that uses a lower bound in place of
 * the type itself must check viewpoint_varies_in or viewpoint_one_cap_in before
 * treating viewpoint_lower_in as a single capability.
 */
bool viewpoint_varies(ast_t* type, pass_opt_t* opt);

/**
 * `arrow` with what the constraints of the types in it say now about its
 * downgrade and its `!` and `^` steps, for use where a type parameter in it no
 * longer has the constraint of an iftype. Call a left origin preserved when it
 * has unsatisfiable or undecided declared constraints or depends on an
 * uninstantiated type-alias parameter. An arrow that never downgrades no
 * longer depends on its view context. One that always downgrades drops its
 * view context unless its left origin is preserved. The view context of one
 * whose downgrade is VIEWPOINT_DOWNGRADE_VARIES or
 * VIEWPOINT_DOWNGRADE_EXCEPT_ISO keeps only the types that can still decide it.
 * Without `open`, `arrow`, or an arrow in its right side, gets `val` for its
 * left side if it varies, unless its left origin is preserved. When a left
 * origin is preserved, any arrow that always downgrades (regardless of `open`),
 * or any varying arrow without `open`, keeps its left side and forces its view
 * context to TK_VIEWFORCED; its settled downgrade becomes
 * VIEWPOINT_DOWNGRADE_ALWAYS, or remains VIEWPOINT_DOWNGRADE_EXCEPT_ISO or
 * VIEWPOINT_DOWNGRADE_VARIES when the right side can hold `iso`. An arrow in a
 * left side can still vary. Pass `open` only if the type at the right end
 * keeps its type argument.
 *
 * Sets `*changed` if an arrow in it was rebuilt (because a side changed, an
 * arrow downgraded, an arrow forced its view context to TK_VIEWFORCED, or a
 * non-recorded arrow whose right side does not lead to a recursive alias
 * normalized its left side to a bare capability). When the right side leads to
 * a recursive alias, a non-recorded arrow still normalizes its left side (or
 * strips an unmodified `ref` left side) in place without setting `*changed`.
 * The result might not be a supertype of `arrow` when `*changed` is set,
 * because an outer viewpoint or an alias doesn't keep the order of
 * capabilities: `iso^` is below `val`, but `box->iso^` is a tag and `box->val`
 * is a val. The caller owns the result, which is NULL when `arrow` can't be
 * read.
 */
ast_t* viewpoint_settle(ast_t* arrow, bool open, bool* changed,
  pass_opt_t* opt);

/**
 * One answer, NEVER or ALWAYS, for each VIEWPOINT_DOWNGRADE_VARIES arrow in one
 * or two types. Arrows that downgrade at the same instantiations get one
 * answer. No instantiation has the answers of some cases, such as ALWAYS for a
 * type by itself and NEVER for the same type as one element of a pair.
 *
 * A case leaves out VIEWPOINT_DOWNGRADE_EXCEPT_ISO arrows (whose downgrade is
 * decided per right-hand capability), arrows inside an alias, and some arrows
 * when there are many. Every iteration of a viewpoint_every_case call fixes
 * the same set of arrows. For arrows left out, the `_in` functions below cover
 * all remaining answers.
 */
typedef struct viewpoint_case_t viewpoint_case_t;

/**
 * Like viewpoint_varies, evaluated inside `vcase` (which can be NULL).
 */
bool viewpoint_varies_in(ast_t* type, const viewpoint_case_t* vcase,
  pass_opt_t* opt);

typedef bool viewpoint_case_fn(ast_t* a, ast_t* b,
  const viewpoint_case_t* vcase, void* env);

/**
 * Whether `fn` is true in every case of `a` and `b`, except a case known to
 * have no instantiation. `fn` can be called for such a case too. Together the
 * cases cover every instantiation. `b` can be NULL. A type with no
 * VIEWPOINT_DOWNGRADE_VARIES arrow has one case.
 */
bool viewpoint_every_case(ast_t* a, ast_t* b, viewpoint_case_fn* fn, void* env,
  pass_opt_t* opt);

/**
 * Like viewpoint_every_case for one type, except that `fn` isn't called for a
 * case known to have no instantiation. So `fn` can count the cases.
 */
bool viewpoint_each_possible_case(ast_t* type, viewpoint_case_fn* fn,
  void* env, pass_opt_t* opt);

/**
 * Whether `type` is, ends in or is read through a type parameter that has no
 * type argument, because its constraint and the iftypes around it leave no
 * capability. Other functions here act as if it could have each one then.
 */
bool viewpoint_no_typearg_fits(ast_t* type);

/**
 * Like viewpoint_every_case, except returns true only when `a` and `b` have at
 * least one VIEWPOINT_DOWNGRADE_VARIES arrow to split and `fn` holds in every
 * possible case. Returns false when nothing splits or a case fails.
 */
bool viewpoint_split_cases_hold(ast_t* a, ast_t* b, viewpoint_case_fn* fn,
  void* env, pass_opt_t* opt);

/**
 * viewpoint_upper and viewpoint_lower for the instantiations in one case.
 */
ast_t* viewpoint_upper_in(ast_t* type, const viewpoint_case_t* vcase,
  pass_opt_t* opt);

ast_t* viewpoint_lower_in(ast_t* type, const viewpoint_case_t* vcase,
  pass_opt_t* opt);

/**
 * Like viewpoint_possible_caps, evaluated inside `vcase` (which can be NULL).
 * Linked type-parameter and view-context `this` correlation run only when
 * `vcase` has no split arrows; otherwise this can return a superset.
 */
bool viewpoint_possible_caps_in(ast_t* type, const viewpoint_case_t* vcase,
  token_id* caps, token_id* ephs, int* count, pass_opt_t* opt);

/**
 * Whether `type` has one capability in `vcase`, and which.
 */
bool viewpoint_one_cap_in(ast_t* type, const viewpoint_case_t* vcase,
  token_id* cap, token_id* eph, pass_opt_t* opt);

/**
 * Returns whether `l_type` can instantiate to an ephemeral isolated viewpoint
 * (`iso^` or `trn^`). When `is_concrete` is non-NULL and this returns true,
 * sets `*is_concrete` to true when all instantiations are known to be `iso^`
 * or `trn^`, and false otherwise.
 */
bool viewpoint_left_is_ephemeral_isolated(ast_t* l_type,
  bool* is_concrete, pass_opt_t* opt);

/**
 * Returns whether `type` can instantiate to a tuple type.
 */
bool type_can_be_tuple(ast_t* type, pass_opt_t* opt);

/**
 * Returns whether `ast` propagates inner `TK_ARROW` deferral to its children:
 * unions, intersections, tuples, type alias references, and `TK_TYPEARGS`
 * owned by a `TK_TYPEALIASREF`.
 */
bool viewpoint_defers_arrow_container(ast_t* ast);

/**
 * Whether the left side of `arrow` can be a viewpoint. A program can write a
 * capability other than tag, `this`, a type parameter, or an alias that stands
 * for a type parameter (provided the alias's written body contains no
 * viewpoint, even if unfolding reduces it to a type parameter). The compiler
 * can also build a tag, a class type, a viewpoint, a `TK_DISPATCHTHIS` or
 * `TK_DISPATCHTHIS_KEPT` origin, a union, or an alias for one of those. A
 * default type argument can put a union there, and then the type argument that
 * it comes from has an error. If the left side was a viewpoint that the
 * program wrote, and reducing it left a type parameter, the result is true.
 */
bool viewpoint_left_side_ok(ast_t* arrow);

/**
 * Returns whether every type parameter reference in `ast` has a capability. A
 * reference has none before the flatten pass visits it, or after that visit
 * fails because the type parameter's constraint is invalid. In a type that can
 * hold unresolved names, use `viewpoint_can_reduce_arrow`.
 */
bool viewpoint_typeparams_have_caps(ast_t* ast);

/**
 * Whether `type` leads to a recursive alias without going into the type
 * arguments of a nominal type. With `!follow_arrow_left`, follows only the
 * right side of `TK_ARROW` nodes. May only be called after the names in the
 * whole program are resolved.
 */
bool leads_to_recursive_alias(ast_t* type, bool follow_arrow_left);

/**
 * Whether reducing or modifying `type` would look into an alias too early. No
 * alias can be opened before the names in all aliases of the program are
 * resolved. One that leads to a recursive alias also has to wait until
 * PASS_TYPEALIAS_RECURSION has accepted the aliases, because it can expand
 * without end. An alias also has to wait while its own unfold is in progress.
 */
bool viewpoint_waits_for_aliases(ast_t* type);

/**
 * Returns whether `viewpoint_rebuild_arrow` can reduce `arrow`: every type
 * parameter reference in it has a capability, every type in it is resolved
 * (names_resolved), it has no alias before PASS_TYPEALIAS_RECURSION has
 * accepted the aliases of the program, and it has no alias whose own unfold is
 * in progress. Check this in a copy of a method, which
 * can hold the text of an object literal or a lambda whose class isn't made
 * yet, and in a default type argument, which the names pass fills in. The
 * flatten pass reduces a viewpoint that stays.
 */
bool viewpoint_can_reduce_arrow(ast_t* arrow);

/**
 * Like `viewpoint_can_reduce_arrow`, but with `in_typeargs` true, allows an
 * alias whose own unfold is already in progress once PASS_TYPEALIAS_RECURSION
 * has accepted the program's aliases, so `viewpoint_reduce` can normalize left
 * sides of deferred type-argument viewpoints during recursive-alias unfolding.
 */
bool viewpoint_can_reduce_arrow_in(ast_t* arrow, bool in_typeargs);

/**
 * Returns whether `type` is in a list of type arguments, directly or through
 * unions, intersections, tuples and viewpoints.
 */
bool viewpoint_in_typeargs(ast_t* type);

/**
 * The right side of `arrow`, with the whole-type steps of `arrow` applied, if
 * the viewpoint changes nothing: every capability of the left side is readable,
 * and leaves each capability of the right side as it is. For `Q: Any val`,
 * `box->Q` is `Q`. The caller owns the result.
 *
 * NULL if the viewpoint can change something, or if the constraints leave that
 * undecided. Also NULL if the right side is neither a type parameter nor a
 * viewpoint.
 *
 * A `trn^` left side makes the elements of a tuple of two or more `trn`
 * elements `val`. So this gives NULL for `T^->Q^` with `T: Boxed trn` and
 * `Q: Any trn`, which can be such a tuple.
 *
 * Use the result only to compare two types. The type of a value has to keep its
 * viewpoint.
 */
ast_t* viewpoint_drop_identity_origin(ast_t* arrow, pass_opt_t* opt);

/**
 * Returns the type that the viewpoint `arrow` gives with `left` as its left
 * side, or NULL if there is none. The caller attaches or frees the result.
 * Callers must already have reduced any inner viewpoints in `left`.
 *
 * With `in_typeargs`, the result is for a type argument. There, a viewpoint
 * does not unfold a right side that leads to a recursive alias: one that names
 * a recursive alias directly or through other aliases, unions, intersections,
 * tuples or the right side of viewpoints, but not in the type arguments of a
 * nominal type. With `type S is (None | Array[box->S])`, unfolding `box->S`
 * leads to `box->S` again, so the result would have no end.
 *
 * On that deferred path (and when unfolding either side hits a recursive-alias
 * cycle), `viewpoint_reduce` still normalizes left sides without unfolding
 * deferred right sides. A left side normalizes to a single capability when all
 * of its members resolve after aliasing to the same readable concrete
 * capability (including `iso^` and `trn^`). Those members may be bare readable
 * capabilities, nominal types, type aliases, or viewpoints that open, reduce to
 * a nominal type, or are unmodified viewpoints onto a `ref` type (`L->R ref`).
 * For an arrow that is not a recorded-steps viewpoint
 * (`viewpoint_recorded_type(arrow) == NULL`), `viewpoint_reduce` strips leading
 * unmodified viewpoints whose left side is `ref`, normalizes to `ref`, or has
 * declared capability `ref` (provided the left side has no type parameter
 * outside nominal type arguments whose declared constraints are unsatisfiable
 * or undecided, and no uninstantiated type-alias parameter or parameter
 * depending on one). It then reduces newly exposed inner viewpoints, keeping
 * recursive recorded-steps viewpoints deferred. When an outer viewpoint
 * remains, inner viewpoints on its right side get the same left-side
 * normalization and unmodified `ref` stripping.
 *
 * Only a type argument can have such a viewpoint. Code that uses one as the
 * type of a value opens the viewpoints in it with viewpoint_open_members. Code
 * that compares type arguments, or looks into them, opens them one at a time
 * with viewpoint_open. `reify` opens them when it fills in a type parameter
 * outside a type argument.
 */
ast_t* viewpoint_reduce(ast_t* arrow, ast_t* left, bool in_typeargs,
  pass_opt_t* opt);

/**
 * Like `viewpoint_reduce` with `ast_child(arrow)` as its left side, but with
 * `in_typeargs` true also resolves recursive recorded-steps viewpoints
 * (top-level or exposed by stripping `ref->`). Callers must already have
 * reduced any inner viewpoints in `ast_child(arrow)`. For a recorded-steps
 * viewpoint with `in_typeargs` true, if its steps cannot yet be applied and
 * its right side leads to a recursive or unfolding alias, returns a copy with
 * its right side reduced or normalized. Use this only for one-shot resolution
 * outside alias unfolding and reification, such as post-order flattening or
 * resolving one deferred recorded-steps arrow without recursing into its
 * replacement. Use `viewpoint_reduce` in repeated substitution passes,
 * reification, and alias unfolding so recursive recorded-steps viewpoints in
 * type arguments stay deferred.
 */
ast_t* viewpoint_reduce_resolve_steps(ast_t* arrow, bool in_typeargs,
  pass_opt_t* opt);

/**
 * Walks `*astp` through deferred-arrow containers (treating viewpoints inside
 * `TK_TYPEARGS` as type-argument viewpoints), reduces each ready viewpoint
 * with `viewpoint_reduce`, normalizes inner arrows when a viewpoint in type
 * arguments waits on an alias that cannot be opened yet, and hoists same-kind
 * union/intersection results in place.
 */
void viewpoint_reduce_deferred_arrows(ast_t** astp, bool in_typeargs,
  pass_opt_t* opt);

/**
 * Returns whether viewpoint_open can open `type`: a viewpoint whose arrow
 * chain (walking right sides) reaches an alias, union, intersection, or
 * openable arrow on a left side, or an alias, union, intersection, or tuple
 * at its right end, without first hitting a tuple left side, and in which
 * all names and the capabilities of all type parameters are known.
 */
bool viewpoint_can_open(ast_t* type);

/**
 * Returns whether the left side of the viewpoint `arrow` is the same in every
 * instantiation and for every receiver.
 */
bool viewpoint_left_is_known(ast_t* arrow);

/**
 * Returns the type that the viewpoint `type` gives, or NULL if
 * viewpoint_can_open is false for it, rebuilding fails, or rebuilding produces
 * the same tree. The caller frees the result, if it doesn't attach it. A
 * viewpoint in a type argument of the result can stay as written.
 */
ast_t* viewpoint_open(ast_t* type, pass_opt_t* opt);

/**
 * Returns `type` with each viewpoint opened that isn't in the type arguments of
 * a nominal type or an alias, or NULL if viewpoint_open can't open any. The
 * caller frees the result, if it doesn't attach it. This is for a type argument
 * that is used as the type of a value, such as an element of an array. A value
 * of `(box->S | None)` is stored and traced by what each member is.
 */
ast_t* viewpoint_open_members(ast_t* type, pass_opt_t* opt);

/**
 * Like viewpoint_open, but if `type` is an alias, returns what it names.
 */
ast_t* viewpoint_or_alias_open(ast_t* type, pass_opt_t* opt);

/**
 * Unfolds type aliases on the left and right sides of `arrow` (including
 * nested arrows) and rebuilds the viewpoint. Returns a new unattached type if
 * `arrow` changed, or NULL if `arrow` has no such alias, cannot reduce, or
 * unfolds to the same tree. The caller frees the result.
 */
ast_t* viewpoint_unfold_spine_aliases(ast_t* arrow, pass_opt_t* opt);

/**
 * Returns whether the left side of `arrow` can instantiate to a mutable
 * capability (`iso`, `trn`, or `ref`). An `iso^` or `trn^` that the arrow
 * adapts as `val` (viewpoint_arrow_downgrade) does not count.
 */
bool viewpoint_arrow_left_can_pass_mutable(ast_t* arrow, pass_opt_t* opt);

/**
 * Returns the extracting viewpoint adaptation `l_type ▷ r_type` for
 * destructive field reads when `l_type` has capability `iso`, `trn`, `iso^`,
 * `trn^`, or `ref` (including through type aliases and concrete-cap type
 * parameters), and the consumed `l_type->r_type` for other origins. Origins
 * whose declared constraints are unsatisfiable or undecided, or that name an
 * uninstantiated type-alias parameter (or a parameter depending on one), stay
 * on the left of a viewpoint instead of simplifying away: `iso`/`trn` origins
 * keep extracting capability adaptation, while `ref` origins fall back to
 * consumed `l_type->r_type`. Returns a newly allocated, unattached AST node,
 * or NULL on failure.
 */
ast_t* viewpoint_extract(ast_t* l_type, ast_t* r_type, pass_opt_t* opt);

/**
 * Returns the upper bounds of an arrow type: a type that every instantiation of
 * the arrow is a subtype of, also when a downgrade in it varies.
 */
ast_t* viewpoint_upper(ast_t* type, pass_opt_t* opt);

/**
 * Whether code can read a value of `type`, the type of a field with a viewpoint.
 * It can't if a member or an element of `type` is an arrow without an upper
 * bound, such as `tag->U64`.
 */
bool viewpoint_can_be_read(ast_t* type, pass_opt_t* opt);

/**
 * Returns the upper bound of an arrow type, as `viewpoint_upper` does; neither
 * returns another arrow type. Returns NULL if there is no upper bound. The
 * caller must free the result with ast_free_unattached.
 */
ast_t* viewpoint_full_upper(ast_t* type, pass_opt_t* opt);

/**
 * Returns the upper bound of an arrow type for a method call that can recover a
 * receiver of that type. If the arrow varies, each iso or trn that it can be
 * becomes ref first (viewpoint_isolated_to_ref). Otherwise this is
 * viewpoint_full_upper. Returns NULL if there is none. The caller must free the
 * result with ast_free_unattached.
 */
ast_t* viewpoint_receiver_upper(ast_t* arrow, pass_opt_t* opt);

/**
 * Returns the capability that a value of `type` has when a method is called on
 * it. For a viewpoint, that's the one of viewpoint_receiver_upper. Returns
 * TK_NONE for a viewpoint without an upper bound, and for a type without a
 * capability of its own, such as a union, an intersection or a tuple.
 */
token_id viewpoint_receiver_cap(ast_t* type, pass_opt_t* opt);

/**
 * Returns the lower bounds of an arrow type: a subtype of every instantiation
 * of the arrow, also when a downgrade in it varies.
 */
ast_t* viewpoint_lower(ast_t* type, pass_opt_t* opt);

// Maximum linked type-parameter correlation split steps per capability-listing
// call before combining arrow sides independently.
#define VIEWPOINT_POSSIBLE_CAPS_SPLIT_MAX 256

/**
 * Adds each capability a value of `type` can have, with its ephemerality,
 * to `caps` and `ephs`, skipping pairs already in them, and updates
 * `count`. The arrays have room for `CAP_SPLIT_MAX` pairs. Returns false if
 * the capabilities can't be listed, including when a viewpoint in `type`
 * can't be read through.
 *
 * `this` is val or box, plus ref when viewpoint_this_node_can_be_ref is true
 * for that TK_THISTYPE node: a this-> binds to the receiver of a box method,
 * and a call on an iso or trn receiver dispatches it as one of those. Own and
 * enclosing (AST_FLAG_ENCLOSING_THIS) `this` bindings are correlated
 * separately across an arrow's left side, right side, and view context. Linked
 * type parameters across those positions are correlated up to
 * VIEWPOINT_POSSIBLE_CAPS_SPLIT_MAX steps; beyond that limit, the sides are
 * combined independently (giving a superset).
 */
bool viewpoint_possible_caps(ast_t* type, token_id* caps, token_id* ephs,
  int* count, pass_opt_t* opt);

typedef struct decl_tp_map_t viewpoint_decl_map_t;

typedef bool (*viewpoint_typeparam_filter_t)(ast_t* ref, void* env);
typedef ast_t* (*viewpoint_declared_type_t)(ast_t* decl_type, void* env);
typedef ast_t* (*viewpoint_declared_type_ex_t)(ast_t* decl_type,
  const viewpoint_decl_map_t* map, void* env);

/**
 * Whether `ref`, a TK_TYPEPARAMREF, carries an absorbed `!` alias over a
 * `#any*` or `#send*` default capability on its bound TK_TYPEPARAM definition.
 */
bool viewpoint_typeparam_has_absorbed_star_alias(ast_t* ref);

/**
 * Rebinds `ref`, a TK_TYPEPARAMREF, to TK_TYPEPARAM `def`, updating its
 * capability when it was not explicitly written and preserving any `!`
 * absorbed into a `#any*` or `#send*` default capability.
 */
void viewpoint_rebind_typeparamref(ast_t* ref, ast_t* def);

/**
 * Returns the declared TK_TYPEPARAM definition underlying `def` (unwrapping
 * `iftype` narrowings and resolving non-temporary definitions to their root),
 * or NULL when `def` is NULL.
 */
ast_t* viewpoint_declared_typeparam_def(ast_t* def);

/**
 * Returns the original TK_TYPEPARAM definition mapped to `def` inside a
 * `viewpoint_with_declared_typeparams_ex` callback (handling both declared
 * definitions and temporary synthesized-guard unwrappings), or `def` if `def`
 * was not rewritten in `map` or mapped ambiguously from multiple distinct
 * non-synthesized definitions.
 */
ast_t* viewpoint_decl_map_orig(const viewpoint_decl_map_t* map, ast_t* def);

/**
 * Copies `type` with narrowed and guarded-object-literal type parameters
 * rebound to their declared constraints, skipping un-narrowed parameters and
 * unused type-alias arguments. When `filter` is non-NULL, rewrites only
 * parameters for which `filter(ref, filter_env)` returns true. Calls
 * `fn(decl_copy, fn_env)`, which must return NULL, `decl_copy`, or a new
 * unattached AST. `decl_copy` and any temporary type-parameter definitions it
 * references are valid only during `fn` and must not escape through `fn_env`.
 *
 * In any non-NULL returned AST, restores each rewritten parameter to its
 * original definition. When distinct narrowings (or narrowed and un-narrowed
 * references) share one declared definition, leaves non-temporary references
 * bound to that declared definition and restores temporary guarded-object
 * references to the captured object-literal parameter. A `!` or `^` modifier
 * on a reference with no recorded capability changes (`cap_series_empty`) is
 * not preserved across rebinding if it does not apply to the declared
 * capability. The caller frees a non-NULL result with ast_free_unattached.
 */
ast_t* viewpoint_with_declared_typeparams(ast_t* type,
  viewpoint_typeparam_filter_t filter, void* filter_env,
  viewpoint_declared_type_t fn, void* fn_env);

/**
 * Like viewpoint_with_declared_typeparams, passing the rewrite map to `fn` so
 * `fn` can query `viewpoint_decl_map_orig` before rewritten definitions are
 * restored.
 */
ast_t* viewpoint_with_declared_typeparams_ex(ast_t* type,
  viewpoint_typeparam_filter_t filter, void* filter_env,
  viewpoint_declared_type_ex_t fn, void* fn_env);

/**
 * Like type_can_be_tuple, but reads each type parameter in `type` with its
 * declared constraint instead of any `iftype` narrowing of it.
 */
bool type_can_be_tuple_declared(ast_t* type, pass_opt_t* opt);

/**
 * Whether `type` names a type parameter, or `this` if `with_this` is true.
 * Unlike type_has_typeparamref, this also looks in the view context of each
 * arrow in `type`.
 */
bool type_has_open_ref(ast_t* type, bool with_this);

/**
 * Whether two arrows are the same type apart from their whole-type `!` and `^`
 * steps (arrow_mods), and can be read. If so, adds the capabilities that they
 * can have without those steps, as viewpoint_written_caps does. At each
 * instantiation, both arrows have the same capability before their steps.
 */
bool viewpoint_caps_without_steps(ast_t* a, ast_t* b, token_id* caps,
  token_id* ephs, int* count, pass_opt_t* opt);

/**
 * As viewpoint_possible_caps, but a left side that a viewpoint can't be read
 * through, such as a tag, adds nothing. With A as an iso^ or a tag, these are
 * the capabilities that `A->T` has for the type arguments that allow it.
 */
bool viewpoint_readable_caps(ast_t* type, token_id* caps, token_id* ephs,
  int* count, pass_opt_t* opt);

/**
 * As viewpoint_possible_caps, except a type parameter in `type` has each
 * capability in the set written on it, `this` is always ref, val, or box,
 * and linked type parameters across arrow sides and view contexts are
 * combined independently.
 */
bool viewpoint_written_caps(ast_t* type, token_id* caps, token_id* ephs,
  int* count, pass_opt_t* opt);

/**
 * Like viewpoint_possible_caps, with `this` having the capabilities in
 * `this_cap`, a capability or capability set, in place of the default
 * capabilities for `this`. Shared `this` correlation applies for `TK_CAP_READ`
 * and concrete `this_cap`; other capability sets combine sides independently
 * (giving a superset).
 */
bool viewpoint_possible_caps_this(ast_t* type, token_id this_cap,
  token_id* caps, token_id* ephs, int* count, pass_opt_t* opt);

/**
 * Replace all instances of `this` with some type.
 */
ast_t* viewpoint_replacethis(ast_t* ast, ast_t* with, bool duplicate,
  pass_opt_t* opt);

/**
 * Split `type` over the possible capabilities of `dispatch_this`
 * (`TK_DISPATCHTHIS` / `TK_DISPATCHTHIS_KEPT`), replacing every structurally
 * equal occurrence of `dispatch_this` in `type` with each capability. Returns
 * a TK_TUPLETYPE of the resulting branches, or NULL if possible capabilities
 * cannot be listed. Free the returned tuple with
 * `viewpoint_reify_free(tuple, NULL)`.
 */
ast_t* viewpoint_reifydispatch(ast_t* type, ast_t* dispatch_this,
  pass_opt_t* opt);

/**
 * Like viewpoint_replacethis, replacing only TK_THISTYPE nodes whose
 * AST_FLAG_ENCLOSING_THIS flag matches `is_enclosing`.
 */
ast_t* viewpoint_replacethis_binding(ast_t* ast, ast_t* with, bool is_enclosing,
  bool duplicate, pass_opt_t* opt);

/**
 * Returns a copy of `type` that views through the current method's receiver
 * capability wherever it views through `this`. Use it when the type moves to
 * a place where `this` means something else and can't be kept apart, such as a
 * bare function's parameter.
 */
ast_t* viewpoint_this_as_receiver(ast_t* type, pass_opt_t* opt);

/**
 * Returns whether an unmarked `this` can be ref at this point in the type
 * check. It is false inside a primitive's own method (not one inherited from a
 * trait) unless opt->check.comparing_methods or opt->check.in_isect_norm is
 * true. Use viewpoint_this_binding_can_be_ref or
 * viewpoint_this_node_can_be_ref when AST_FLAG_ENCLOSING_THIS may be present,
 * or viewpoint_contains_restricted_this to check a type for any restricted
 * `this` (including AST_FLAG_THIS_NEVER_REF type parameters). The answer
 * changes within one subtype check, so a cache of results that depend on it
 * must include it in its key.
 */
bool viewpoint_this_can_be_ref(pass_opt_t* opt);

/**
 * Returns whether `entity` declares a type parameter carrying
 * `AST_FLAG_THIS_NEVER_REF`.
 */
bool viewpoint_entity_has_this_never_ref(ast_t* entity);

/**
 * Returns whether the selected `this` binding (`is_enclosing` for
 * AST_FLAG_ENCLOSING_THIS, false for an unmarked TK_THISTYPE) can be ref.
 */
bool viewpoint_this_binding_can_be_ref(bool is_enclosing, pass_opt_t* opt);

/**
 * Like viewpoint_this_binding_can_be_ref, selecting the binding from `node`.
 */
bool viewpoint_this_node_can_be_ref(ast_t* node, pass_opt_t* opt);

/**
 * Whether the active entity can contain a `this` binding restricted to
 * `{val, box}` (a TK_PRIMITIVE's own method or an entity with a TK_TYPEPARAM
 * carrying AST_FLAG_THIS_NEVER_REF, while in_isect_norm is false).
 */
bool viewpoint_entity_has_restricted_this(pass_opt_t* opt);

/**
 * Whether the current type-checking scope can newly simplify an existing
 * `this->` viewpoint (a restricted-`this` entity, an active `iftype` body, or
 * a guarded method specialization).
 */
bool viewpoint_may_simplify_in_scope(pass_opt_t* opt);

/**
 * Whether `type` contains any `this` binding currently restricted to
 * `{val, box}` (a TK_THISTYPE where viewpoint_this_node_can_be_ref is false,
 * or a TK_TYPEPARAMREF whose definition has AST_FLAG_THIS_NEVER_REF while
 * in_isect_norm is false).
 */
bool viewpoint_contains_restricted_this(ast_t* type, pass_opt_t* opt);

/**
 * Whether `type` contains a TK_THISTYPE or a propagated enclosing-`this`
 * type parameter (ast_is_enclosing_this) on its viewpoint spine (outside
 * TK_NOMINAL type arguments), including arrow view contexts and unfolded
 * type aliases.
 */
bool viewpoint_spine_contains_any_this(ast_t* type);

/**
 * Re-simplify any reducible `this->` viewpoints inside `type` under the
 * current active `this` capability range, without mutating `type`.
 * Intersections and intersection-containing type-alias arguments are
 * simplified under `{ref, val, box}`. Returns `type` itself when nothing
 * simplifies, or a newly allocated simplified AST that the caller owns.
 */
ast_t* viewpoint_simplify_in_type(ast_t* type, pass_opt_t* opt);

/**
 * Report an error at `pos` and return true if the compiler can't decide whether
 * a viewpoint through `this` in `type` simplifies. `type` can be a TK_FUNTYPE.
 * This covers its parameters, its result and the constraints of its type
 * parameters, but not their defaults. Reports at most one error.
 */
bool viewpoint_report_undecided(pass_opt_t* opt, ast_t* pos, ast_t* type);

/** Mark each `this` viewpoint in `type` as the `this` of the method around a
 * literal.
 */
void mark_enclosing_this(ast_t* type);

/** Remove the marks of mark_enclosing_this from `type`. */
void clear_enclosing_this(ast_t* type);

/**
 * Returns a tuple of `type` reified with each capability that `typeparamref`
 * can have, given its constraint and each enclosing iftype. If those rule out
 * every capability, uses each one in the set. The tuple can have one element.
 * Returns NULL if `typeparamref` doesn't start from a capability set, or if the
 * instantiations can't all be found. Free the returned tuple with
 * `viewpoint_reify_free(tuple, NULL)`.
 */
ast_t* viewpoint_reifytypeparam(ast_t* type, ast_t* typeparamref,
  pass_opt_t* opt);

/**
 * Splits `a` and `b` together into a tuple of each, with an element for each
 * capability that the type argument for `typeparamref` can have. This can limit
 * what another type parameter in `a` or `b` is: with `X: C #any` and `Y: X`, an
 * X that is a ref means that Y is a ref. Such a type parameter is set too, with
 * an element for each possible combination.
 *
 * `sub` is the one of `a` and `b` that has to be a subtype of the other one, or
 * NULL if neither has to be. With `X: Any #any` and `Y: X`, the type argument
 * for X can be a union, and the one for Y only a part of it. The capability of
 * a value of type X then says nothing about Y. So the two are set together only
 * if `sub` ends in Y and the other type ends in X.
 *
 * `b` and `r_b` can be NULL. Returns false if there is nothing to split, or if
 * the instantiations can't all be found. Free `*r_a` and `*r_b` with
 * `viewpoint_reify_free(*r_a, *r_b)`.
 */
bool viewpoint_reifytypeparam_pair(ast_t* a, ast_t* b, ast_t* typeparamref,
  ast_t* sub, ast_t** r_a, ast_t** r_b, pass_opt_t* opt);

/**
 * Free one or both tuples returned by `viewpoint_reify*`, releasing any
 * temporary witness type-parameter definitions attached to them. Free the two
 * tuples from a pair-splitting function together in one call, because the
 * second can use witness definitions that the first owns.
 */
void viewpoint_reify_free(ast_t* r_a, ast_t* r_b);

/**
 * Whether the type parameter that `bound` refers to is the one that `ref`
 * refers to, or a constraint makes it an upper bound of that one: X bounds Y
 * for Y: X! and for Y: (X & T). Any capability on the two references has no
 * effect.
 */
bool viewpoint_typeparam_bounds(ast_t* bound, ast_t* ref);

/**
 * Reifies the first `this`, `TK_DISPATCHTHIS*`, or generic type parameter in
 * an arrow type into a tuple of types. Returns NULL if no element in the arrow
 * needs reification. Free the returned tuple with
 * `viewpoint_reify_free(tuple, NULL)`.
 */
ast_t* viewpoint_reifyarrow(ast_t* type, pass_opt_t* opt);

/**
 * Like viewpoint_reifyarrow on `arrow`, and reifies `other`, which can be any
 * type, with the same split, so that each element of `r_other` goes with the
 * element of `r_arrow` at the same position. Returns false if `arrow` has
 * nothing to reify. `sub` is as for viewpoint_reifytypeparam_pair. Free
 * `*r_arrow` and `*r_other` with `viewpoint_reify_free(*r_arrow, *r_other)`.
 */
bool viewpoint_reifyarrow_with(ast_t* arrow, ast_t* other, ast_t* sub,
  ast_t** r_arrow, ast_t** r_other, pass_opt_t* opt);

/**
 * Reifies `a` and `b` in lockstep using the first `this`, `TK_DISPATCHTHIS*`,
 * or capability-set type parameter on a left side of `arrow` (leaving a final
 * right-side type parameter intact). Returns false if `arrow` has nothing to
 * reify. Free `*r_a` and `*r_b` with `viewpoint_reify_free(*r_a, *r_b)`.
 */
bool viewpoint_reifyarrow_left_pair(ast_t* arrow, ast_t* a, ast_t* b,
  ast_t** r_a, ast_t** r_b, pass_opt_t* opt);

/**
 * Reifies a pair of arrow types into tuples by scanning `a` for the first
 * `this`, `TK_DISPATCHTHIS*`, or generic type parameter and applying that
 * expansion to both `a` and `b`. Returns true if r_a and r_b are set to new
 * reified tuples, or false if `a` has no reifiable elements. `sub` is as for
 * viewpoint_reifytypeparam_pair. Free `*r_a` and `*r_b` with
 * `viewpoint_reify_free(*r_a, *r_b)`.
 */
bool viewpoint_reifypair(ast_t* a, ast_t* b, ast_t* sub, ast_t** r_a,
  ast_t** r_b, pass_opt_t* opt);

// Check whether a type AST contains any TK_THISTYPE node.
bool type_contains_thistype(ast_t* ast);

// As type_contains_thistype, but also for the `this` of an enclosing method
// (ast_is_enclosing_this).
bool type_contains_any_this(ast_t* ast);

/**
 * Returns a tuple of `type` with `this` replaced by `ref` (when `this` can be
 * `ref` in the current entity), `val` and `box`. Free the returned tuple with
 * `viewpoint_reify_free(tuple, NULL)`.
 */
ast_t* viewpoint_reifythis(ast_t* type, pass_opt_t* opt);

/**
 * Whether any viewpoint in `type` depends on a type parameter whose declared
 * constraints are unsatisfiable or undecided. When `saw_indet` is non-NULL,
 * initializes `*saw_indet` to false on entry, sets `*saw_indet` to true for
 * undecided parameters without counting them as a match, and still returns
 * true for definitely unsatisfiable parameters. When `check_nominal_typeargs`
 * is false, skips viewpoints inside nominal type arguments and lambda
 * interface signatures.
 */
bool viewpoint_type_has_declared_unsat_ex(ast_t* type,
  bool check_nominal_typeargs, bool* saw_indet, pass_opt_t* opt);

/**
 * Like viewpoint_type_has_declared_unsat_ex with `saw_indet == NULL`.
 */
bool viewpoint_type_has_declared_unsat(ast_t* type,
  bool check_nominal_typeargs, pass_opt_t* opt);

/**
 * Whether the left origin of `arrow` contains a type parameter (outside
 * nominal type arguments and lambda interface signatures) whose declared
 * constraints are unsatisfiable or undecided, or an uninstantiated type-alias
 * parameter (or a parameter depending on one).
 */
bool viewpoint_arrow_origin_has_declared_unsat(ast_t* arrow, pass_opt_t* opt);

/**
 * Whether replacing `before_type` with `after_type` drops any tracked
 * viewpoint origin: a type parameter with unsatisfiable or undecided declared
 * constraints, or an uninstantiated type-alias parameter (or a parameter
 * depending on one). Viewpoint positions are arrow sides, view contexts, and
 * capability chains ending in a view; the search includes viewpoints inside
 * nominal type arguments and lambda interface signatures. Returns true if any
 * tracked origin in a viewpoint in `before_type` is absent from viewpoints in
 * `after_type`, or appears in a viewpoint outside nominal type arguments and
 * lambda interface signatures in `before_type` and does not appear outside
 * them in `after_type`. Tracked origins that are method type parameters of a
 * parameterized lambda interface, or recursion-limit, alias-unfold, or
 * lambda-reification failures that can hide a tracked origin, are treated
 * conservatively as erased unless the two types have the same AST tree.
 */
bool viewpoint_erases_declared_unsat_origin(ast_t* before_type,
  ast_t* after_type, pass_opt_t* opt);

/**
 * Symmetric check of viewpoint_erases_declared_unsat_origin: whether `a` and
 * `b` carry the same tracked viewpoint origins both overall and outside nominal
 * type arguments and lambda interface signatures. GUARD_REL_INDETERMINATE for
 * what that function treats conservatively as erased: non-identical trees with
 * method type parameters of parameterized lambdas or incomplete alias or lambda
 * walks.
 */
guard_rel_t viewpoint_same_declared_unsat_origins(ast_t* a, ast_t* b,
  pass_opt_t* opt);

/**
 * Whether viewpoint simplification can query the guard solver under `opt` (the
 * program and active entity have passed PASS_TRAITS and traits visit is not
 * running).
 */
bool viewpoint_can_query_guard(pass_opt_t* opt);

/**
 * Whether a viewpoint unsatisfiability guard query is currently active on this
 * thread.
 */
bool viewpoint_in_unsat_check(void);

/**
 * Whether any origin along the arrow spine of `arrow` contains a type
 * parameter whose declared satisfiability check is deferred past PASS_FLATTEN.
 */
bool viewpoint_arrow_origin_deferred_in_flatten(ast_t* arrow);

/**
 * Active temporary type parameters created while resolving an omitted default
 * type argument in reify_default_with_temps. While registered on this thread,
 * viewpoint simplification treats these placeholders as satisfiable origins so
 * viewpoint-simplified defaults can drop them before constraint checking.
 */
typedef struct viewpoint_default_temps_t
{
  ast_t* const* temps;
  size_t pos;
  size_t count;
  struct viewpoint_default_temps_t* prev;
} viewpoint_default_temps_t;

/**
 * Register `frame` (covering `temps[pos..count)`) on this thread until
 * viewpoint_default_temps_pop is called.
 */
void viewpoint_default_temps_push(viewpoint_default_temps_t* frame,
  ast_t* const* temps, size_t pos, size_t count);

/**
 * Restore the thread's active default-resolution temporary list before `frame`.
 */
void viewpoint_default_temps_pop(viewpoint_default_temps_t* frame);

PONY_EXTERN_C_END

#endif
