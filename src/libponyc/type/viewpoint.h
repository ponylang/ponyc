#ifndef TYPE_VIEWPOINT_H
#define TYPE_VIEWPOINT_H

#include <platform.h>
#include "ponyassert.h"
#include "../ast/ast.h"
#include "../pass/pass.h"
#include "cap.h"

PONY_EXTERN_C_BEGIN

/**
 * Returns the l_type->r_type.
 */
ast_t* viewpoint_type(ast_t* l_type, ast_t* r_type, pass_opt_t* opt);

/**
 * A function that viewpoint_ctx_each_type calls on each type in a view
 * context. `typep` points at a copy of the pointer to the type, not at the
 * context's own pointer. To replace the type, call `ast_replace(typep, ...)`.
 * When the visitor returns, `*typep` must point at the type that is now at that
 * place in the context. Assigning to `*typep` alone doesn't change the
 * context. `is_leaf` is true for the leaf.
 */
typedef void (*viewpoint_ctx_visit_t)(ast_t** typep, bool is_leaf, void* env);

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
 * Whether two arrows adapt their sides the same way: the same stored
 * downgrade, the same whole-type `!` and `^` steps, and the same view
 * context. Two contexts are the same when neither arrow has one, or when they
 * have the same leaf and the same segments in the same order: the same gate,
 * and siblings that are both TK_VIEWFORCED or the same types in the same
 * order. An absent leaf or gate is the same only as an absent one. `same`
 * compares two types that are both present. Include this in any structural
 * comparison of arrows.
 */
bool viewpoint_arrow_same_marks(ast_t* a, ast_t* b, viewpoint_same_type_t same,
  void* env);

/**
 * Pass what viewpoint_arrow_same_marks compares to `append` and `visit_type`,
 * for hashes and cache keys. Each type in the view context goes to
 * `visit_type`, which must write a self-delimiting fingerprint sequence for
 * it. `visit_type` is never given an absent leaf or gate.
 */
void viewpoint_arrow_marks_fingerprint(ast_t* arrow, void (*append)(uint32_t),
  void (*visit_type)(ast_t*));

/**
 * How an arrow's left side adapts its right side where the left side is
 * `iso^` or `trn^`.
 */
typedef enum viewpoint_downgrade_t
{
  // As itself, `iso^` or `trn^`, at every instantiation.
  VIEWPOINT_DOWNGRADE_NEVER,

  // As `val`, at every instantiation.
  VIEWPOINT_DOWNGRADE_ALWAYS,

  // As itself at some instantiations and as `val` at others.
  VIEWPOINT_DOWNGRADE_VARIES
} viewpoint_downgrade_t;

/**
 * Returns the downgrade of `arrow`: how the `iso^` and `trn^` capabilities
 * that its left side can have adapt its right side.
 */
viewpoint_downgrade_t viewpoint_arrow_downgrade(ast_t* arrow, pass_opt_t* opt);

/**
 * Rewrites a list of `(cap, eph)` pairs that a left side can have for the
 * downgrade `downgrade`. NEVER leaves the list as it is. ALWAYS replaces each
 * `iso^` and `trn^` with `val`, and removes repeated pairs. VARIES keeps them,
 * and adds `val` when the list has an `iso^` or `trn^`. The arrays have room
 * for CAP_SPLIT_MAX pairs. Returns false if the result doesn't fit.
 */
bool viewpoint_downgrade_left_caps(viewpoint_downgrade_t downgrade,
  token_id* caps, token_id* ephs, int* count);

/**
 * viewpoint_downgrade_left_caps with the downgrade of `arrow`, for a list of
 * the capabilities that its left side can have. A list with no `iso^` or
 * `trn^` stays as it is.
 */
bool viewpoint_arrow_left_caps(ast_t* arrow, token_id* caps, token_id* ephs,
  int* count, pass_opt_t* opt);

#ifndef PONY_NDEBUG
// Whether `arrow` has AST_FLAG_ARROW_EPH_VAL. For the shadow checks only.
// TODO(#7989): remove with AST_FLAG_ARROW_EPH_VAL.
bool viewpoint_arrow_eph_val_shadow(ast_t* arrow);

// Assert that the downgrade `d` of `arrow` is VIEWPOINT_DOWNGRADE_NEVER
// exactly when `arrow` lacks AST_FLAG_ARROW_EPH_VAL.
// TODO(#7989): remove with AST_FLAG_ARROW_EPH_VAL.
#define VIEWPOINT_DOWNGRADE_SHADOW(arrow, d) \
  pony_assert(((d) != VIEWPOINT_DOWNGRADE_NEVER) == \
    viewpoint_arrow_eph_val_shadow(arrow))
#else
#define VIEWPOINT_DOWNGRADE_SHADOW(arrow, d)
#endif

typedef enum viewpoint_eph_t
{
  // The arrow now records the step on the whole arrow.
  VIEWPOINT_EPH_RECORDED,

  // The step changes no capability the arrow can have, so the arrow's record
  // is unchanged, or the record changes none, so the arrow has none.
  VIEWPOINT_EPH_IDENTITY,

  // The arrow has no recorded steps, and its left side can't be `iso` or
  // `trn`. The same step on the right side gives the same result at every
  // instantiation, or a more conservative one: apply it there.
  VIEWPOINT_EPH_NOT_APPLICABLE
} viewpoint_eph_t;

/**
 * Whether a step on the arrow as a whole can give a less conservative result
 * than the same step on its right side, or must be recorded with the arrow's
 * other steps: the arrow records steps, or its left side can be iso or trn.
 */
bool viewpoint_arrow_takes_whole_eph(ast_t* arrow, pass_opt_t* opt);

/**
 * Apply `op` to an arrow the caller owns as a whole, `(L->R)!` and not
 * `L->(R!)`, and return what it did. For an arrow that already records steps,
 * the result is never VIEWPOINT_EPH_NOT_APPLICABLE.
 */
viewpoint_eph_t viewpoint_arrow_apply_eph(ast_t* arrow, cap_eph_op_t op,
  ast_t* pos, pass_opt_t* opt);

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
 * The innermost target of an arrow, with the least upper bound (`upper`) or
 * the greatest lower bound of the capabilities the arrow can have, recorded
 * as a `kind` change at `pos`. When `map` isn't NULL, each capability is
 * changed by it first, and `changed`, if not NULL, says whether any was.
 * NULL when the capabilities can't be listed, have no greatest lower bound,
 * or the target isn't a nominal type or a type parameter. The result loses
 * the link between the arrow's sides and the target's type arguments.
 */
ast_t* viewpoint_arrow_join_target(ast_t* arrow, bool upper,
  viewpoint_cap_map_t* map, capentry_kind_t kind, ast_t* pos, bool* changed,
  pass_opt_t* opt);

/**
 * The innermost target of an arrow with whole-type steps, with the least upper
 * bound of the capabilities the arrow can have, recorded as a `kind` change
 * at `pos`. NULL when those capabilities can't be listed or the target isn't
 * a nominal type or a type parameter. The result loses the link between the
 * arrow's sides and the target's type arguments.
 */
ast_t* viewpoint_arrow_lub_target(ast_t* arrow, capentry_kind_t kind,
  ast_t* pos, pass_opt_t* opt);

/**
 * When `sub` is an arrow whose whole-type steps end in an alias, add frames
 * to `errorf` that explain the type and what would satisfy `super`: consuming
 * the value, or a written `val->R` or `box->R`. Does nothing for any other
 * type or when `errorf` is NULL.
 */
void viewpoint_alias_note(errorframe_t* errorf, ast_t* sub, ast_t* super,
  pass_opt_t* opt);

typedef enum viewpoint_rebuild_t
{
  // Adapt as `orig` does.
  VIEWPOINT_REBUILD_KEEP,

  // Also adapt an ephemeral `iso^` or `trn^` left side as `val`, as an arrow
  // whose downgrade is VIEWPOINT_DOWNGRADE_ALWAYS does.
  VIEWPOINT_REBUILD_EPH_VAL
} viewpoint_rebuild_t;

/**
 * Returns `l_type->r_type` adapted as the arrow `orig`, whose sides are being
 * replaced: with its downgrade, and with its whole-type `!` and `^` steps
 * applied to the result. When its downgrade is not VIEWPOINT_DOWNGRADE_NEVER,
 * an ephemeral `iso^` or `trn^` left viewpoint adapts as `val` instead of
 * `iso^` or `trn^`, and any resulting `TK_ARROW` whose left viewpoint can
 * instantiate to `iso^` or `trn^` has the downgrade
 * VIEWPOINT_DOWNGRADE_ALWAYS. When the result is one arrow without a view
 * context, it gets a copy of the view context of `orig`. Use viewpoint_type
 * for an arrow that replaces no other.
 */
ast_t* viewpoint_rebuild_arrow(ast_t* orig, ast_t* l_type, ast_t* r_type,
  viewpoint_rebuild_t mode, pass_opt_t* opt);

/**
 * Returns whether `l_type` can instantiate to an ephemeral isolated viewpoint
 * (`iso^` or `trn^`). When `is_concrete` is non-NULL and this returns true,
 * sets `*is_concrete` to true when all instantiations are known to be `iso^`
 * or `trn^`, and false otherwise.
 */
bool viewpoint_left_is_ephemeral_isolated(ast_t* l_type,
  bool* is_concrete, pass_opt_t* opt);

/**
 * Returns whether `ast` propagates inner `TK_ARROW` deferral to its children:
 * unions, intersections, tuples, type alias references, and `TK_TYPEARGS`
 * owned by a `TK_TYPEALIASREF`.
 */
bool viewpoint_defers_arrow_container(ast_t* ast);

/**
 * Whether the left side of `arrow` can be a viewpoint. A program can write a
 * capability other than tag, `this`, a type parameter, or an alias that stands
 * for a type parameter. The compiler can also build a tag, a class type, a
 * viewpoint, a union, or an alias for one of the last three. A default type
 * argument can put a union there, and then the type argument that it comes from
 * has an error. If the left side was a viewpoint that the program wrote, and
 * reducing it left a type parameter, the result is true.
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
 * Whether reducing or modifying `type` would look into an alias too early. No
 * alias can be opened before the names in all aliases of the program are
 * resolved. One that leads to a recursive alias also has to wait until
 * PASS_TYPEALIAS_RECURSION has accepted the aliases, because it can expand
 * without end.
 */
bool viewpoint_waits_for_aliases(ast_t* type);

/**
 * Returns whether `viewpoint_rebuild_arrow` can reduce `arrow`: every type
 * parameter reference in it has a capability, every type in it is resolved
 * (names_resolved), and it has no alias before PASS_TYPEALIAS_RECURSION has
 * accepted the aliases of the program. Check this in a copy of a method, which
 * can hold the text of an object literal or a lambda whose class isn't made
 * yet, and in a default type argument, which the names pass fills in. The
 * flatten pass reduces a viewpoint that stays.
 */
bool viewpoint_can_reduce_arrow(ast_t* arrow);

/**
 * Returns whether `type` is in a list of type arguments, directly or through
 * unions, intersections, tuples and viewpoints.
 */
bool viewpoint_in_typeargs(ast_t* type);

/**
 * Returns the type that the viewpoint `arrow` gives with `left` as its left
 * side, or NULL if there is none. The caller attaches or frees the result.
 *
 * With `in_typeargs`, the result is for a type argument. There, a viewpoint
 * stays as written if its right side leads to a recursive alias: names one,
 * directly or through other aliases, unions, intersections, tuples or
 * viewpoints, but not in the type arguments of a nominal type. With
 * `type S is (None | Array[box->S])`, reducing the `box->S` leads to the same
 * `box->S` again, so the result would have no end.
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
 * Returns whether viewpoint_open can open `type`: a viewpoint with an alias, a
 * union, an intersection or a tuple on its right side, in which all names and
 * the capabilities of all type parameters are known.
 */
bool viewpoint_can_open(ast_t* type);

/**
 * Returns whether the left side of the viewpoint `arrow` is the same in every
 * instantiation and for every receiver.
 */
bool viewpoint_left_is_known(ast_t* arrow);

/**
 * Returns the type that the viewpoint `type` gives, or NULL if
 * viewpoint_can_open is false for it. The caller frees the result, if it
 * doesn't attach it. A viewpoint in a type argument of the result can stay as
 * written.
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
 * Returns whether the left side of `arrow` can instantiate to a mutable
 * capability (`iso`, `trn`, or `ref`). An `iso^` or `trn^` that the arrow
 * adapts as `val` (viewpoint_arrow_downgrade) does not count.
 */
bool viewpoint_arrow_left_can_pass_mutable(ast_t* arrow, pass_opt_t* opt);

/**
 * Returns the extracting viewpoint adaptation `l_type ▷ r_type` for
 * destructive field reads when `l_type` has capability `iso`, `trn`, `iso^`,
 * `trn^`, or `ref` (including through type aliases and concrete-cap type
 * parameters), and the consumed `l_type->r_type` for other origins. Returns a
 * newly allocated, unattached AST node, or NULL on failure.
 */
ast_t* viewpoint_extract(ast_t* l_type, ast_t* r_type, pass_opt_t* opt);

/**
 * Returns the upper bounds of an arrow type.
 */
ast_t* viewpoint_upper(ast_t* type, pass_opt_t* opt);

/**
 * Returns the upper bound of an arrow type, as viewpoint_upper does, but never
 * another arrow type: an alias on either side can make viewpoint_upper return
 * one. Returns NULL if there is no upper bound. The caller must free the result
 * with ast_free_unattached.
 */
ast_t* viewpoint_full_upper(ast_t* type, pass_opt_t* opt);

/**
 * Returns the capability that a value of `type` has when a method is called on
 * it. For a viewpoint, that's the capability of its upper bound. Returns TK_NONE
 * for a viewpoint without an upper bound, and for a type without a capability
 * of its own, such as a union, an intersection or a tuple.
 */
token_id viewpoint_receiver_cap(ast_t* type, pass_opt_t* opt);

/**
 * Returns the lower bounds of an arrow type.
 */
ast_t* viewpoint_lower(ast_t* type, pass_opt_t* opt);

/**
 * Adds each capability a value of `type` can have, with its ephemerality,
 * to `caps` and `ephs`, skipping pairs already in them, and updates
 * `count`. The arrays have room for `CAP_SPLIT_MAX` pairs. Returns false if
 * the capabilities can't be listed, including when a viewpoint in `type`
 * can't be read through.
 *
 * `this` is ref, val or box: a this-> binds to the receiver of a box method,
 * and a call on an iso or trn receiver dispatches it as one of those.
 */
bool viewpoint_possible_caps(ast_t* type, token_id* caps, token_id* ephs,
  int* count, pass_opt_t* opt);

/**
 * As viewpoint_possible_caps, but a left side that a viewpoint can't be read
 * through, such as a tag, adds nothing. With A as an iso^ or a tag, these are
 * the capabilities that `A->T` has for the type arguments that allow it.
 */
bool viewpoint_readable_caps(ast_t* type, token_id* caps, token_id* ephs,
  int* count, pass_opt_t* opt);

/**
 * As viewpoint_possible_caps, but a type parameter in `type` has only the
 * capabilities that typeparamref_possible_caps gives.
 */
bool viewpoint_narrowed_caps(ast_t* type, token_id* caps, token_id* ephs,
  int* count, pass_opt_t* opt);

/**
 * Like viewpoint_possible_caps, with `this` having the capabilities in
 * `this_cap`, a capability or capability set, in place of ref, val or box.
 */
bool viewpoint_possible_caps_this(ast_t* type, token_id this_cap,
  token_id* caps, token_id* ephs, int* count, pass_opt_t* opt);

/**
 * Replace all instances of `this` with some type.
 */
ast_t* viewpoint_replacethis(ast_t* ast, ast_t* with, bool duplicate,
  pass_opt_t* opt);

/**
 * Returns a copy of `type` that views through the current method's receiver
 * capability wherever it views through `this`. Use it when the type moves to
 * a place where `this` means something else and can't be kept apart, such as a
 * bare function's parameter.
 */
ast_t* viewpoint_this_as_receiver(ast_t* type, pass_opt_t* opt);

/**
 * Returns whether `this` can be ref at this point in the type check. It can't
 * in a primitive's method, except while subtyping compares the members of two
 * types. The answer changes within one subtype check, so a cache of
 * results that depend on it must include it in its key.
 */
bool viewpoint_this_can_be_ref(pass_opt_t* opt);

/** Mark each `this` viewpoint in `type`, which goes into the text of a literal,
 * as the `this` of the method around the literal.
 */
void mark_enclosing_this(ast_t* type);

/**
 * Returns a tuple of type reified with every possible instantiation of
 * typeparamref. If there is only one possible instantiation, this returns
 * NULL.
 */
ast_t* viewpoint_reifytypeparam(ast_t* type, ast_t* typeparamref,
  pass_opt_t* opt);

/**
 * Reifies the first `this` or generic type parameter in an arrow type into a
 * tuple of types. Returns NULL if no element in the arrow needs reification.
 * The caller is responsible for freeing the returned tuple.
 */
ast_t* viewpoint_reifyarrow(ast_t* type, pass_opt_t* opt);

/**
 * Like viewpoint_reifyarrow on `arrow`, and reifies `other`, which can be any
 * type, with the same split, so that each element of `r_other` goes with the
 * element of `r_arrow` at the same position. Returns false if `arrow` has
 * nothing to reify. The caller is responsible for freeing *r_arrow and
 * *r_other.
 */
bool viewpoint_reifyarrow_with(ast_t* arrow, ast_t* other, ast_t** r_arrow,
  ast_t** r_other, pass_opt_t* opt);

/**
 * Reifies a pair of arrow types into tuples by scanning `a` for the first
 * `this` or generic type parameter and applying that expansion to both `a` and
 * `b`. Returns true if r_a and r_b are set to new reified tuples, or false if
 * `a` has no reifiable elements. The caller is responsible for freeing *r_a
 * and *r_b.
 */
bool viewpoint_reifypair(ast_t* a, ast_t* b, ast_t** r_a, ast_t** r_b,
  pass_opt_t* opt);

// Check whether a type AST contains any TK_THISTYPE node.
bool type_contains_thistype(ast_t* ast);

// As type_contains_thistype, but also for the `this` of an enclosing method
// (ast_is_enclosing_this).
bool type_contains_any_this(ast_t* ast);

/**
 * Returns a tuple of `type` with `this` replaced by `ref` (when `this` can be
 * `ref` in the current entity), `val` and `box`.
 */
ast_t* viewpoint_reifythis(ast_t* type, pass_opt_t* opt);

PONY_EXTERN_C_END

#endif
