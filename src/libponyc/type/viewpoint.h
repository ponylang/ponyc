#ifndef TYPE_VIEWPOINT_H
#define TYPE_VIEWPOINT_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"
#include "cap.h"

PONY_EXTERN_C_BEGIN

/**
 * Returns the l_type->r_type.
 */
ast_t* viewpoint_type(ast_t* l_type, ast_t* r_type, pass_opt_t* opt);

/**
 * Whether two arrows adapt their sides the same way: the same
 * AST_FLAG_ARROW_EPH_VAL and the same whole-type `!` and `^` steps. Include
 * this in any structural comparison of arrows.
 */
bool viewpoint_arrow_same_marks(ast_t* a, ast_t* b);

/**
 * Pass what viewpoint_arrow_same_marks compares to `append`, for hashes and
 * cache keys.
 */
void viewpoint_arrow_marks_fingerprint(ast_t* arrow, void (*append)(uint32_t));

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
bool viewpoint_arrow_takes_whole_eph(ast_t* arrow);

/**
 * Apply `op` to an arrow the caller owns as a whole, `(L->R)!` and not
 * `L->(R!)`, and return what it did. For an arrow that already records steps,
 * the result is never VIEWPOINT_EPH_NOT_APPLICABLE.
 */
viewpoint_eph_t viewpoint_arrow_apply_eph(ast_t* arrow, cap_eph_op_t op,
  ast_t* pos);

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
  viewpoint_cap_map_t* map, capentry_kind_t kind, ast_t* pos, bool* changed);

/**
 * The innermost target of an arrow with whole-type steps, with the least upper
 * bound of the capabilities the arrow can have, recorded as a `kind` change
 * at `pos`. NULL when those capabilities can't be listed or the target isn't
 * a nominal type or a type parameter. The result loses the link between the
 * arrow's sides and the target's type arguments.
 */
ast_t* viewpoint_arrow_lub_target(ast_t* arrow, capentry_kind_t kind,
  ast_t* pos);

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

  // Also adapt an ephemeral `iso^` or `trn^` left side as `val`, as
  // AST_FLAG_ARROW_EPH_VAL does.
  VIEWPOINT_REBUILD_EPH_VAL
} viewpoint_rebuild_t;

/**
 * Returns `l_type->r_type` adapted as the arrow `orig`, whose sides are being
 * replaced: with its AST_FLAG_ARROW_EPH_VAL, and with its whole-type `!` and
 * `^` steps applied to the result. When AST_FLAG_ARROW_EPH_VAL applies, an
 * ephemeral `iso^` or `trn^` left viewpoint adapts as `val` instead of `iso^`
 * or `trn^`, and any resulting `TK_ARROW` whose left viewpoint can
 * instantiate to `iso^` or `trn^` has the flag set. Use viewpoint_type for an
 * arrow that replaces no other.
 */
ast_t* viewpoint_rebuild_arrow(ast_t* orig, ast_t* l_type, ast_t* r_type,
  viewpoint_rebuild_t mode, pass_opt_t* opt);

/**
 * Returns whether `l_type` can instantiate to an ephemeral isolated viewpoint
 * (`iso^` or `trn^`). When `is_concrete` is non-NULL and this returns true,
 * sets `*is_concrete` to true when all instantiations are known to be `iso^`
 * or `trn^`, and false otherwise.
 */
bool viewpoint_left_is_ephemeral_isolated(ast_t* l_type, bool* is_concrete);

/**
 * Returns whether `ast` propagates inner `TK_ARROW` deferral to its children:
 * unions, intersections, tuples, type alias references, and `TK_TYPEARGS`
 * owned by a `TK_TYPEALIASREF`.
 */
bool viewpoint_defers_arrow_container(ast_t* ast);

/**
 * Returns whether the left viewpoint `left` of a `TK_ARROW` can instantiate to
 * a mutable capability (`iso`, `trn`, or `ref`). When `eph_val` is true,
 * ephemeral `iso^` and `trn^` adapt as `val` and do not count as mutable.
 */
bool viewpoint_arrow_left_can_pass_mutable(ast_t* left, bool eph_val,
  pass_opt_t* opt);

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
  int* count);

/**
 * Like viewpoint_possible_caps, with `this` having the capabilities in
 * `this_cap`, a capability or capability set, in place of ref, val or box.
 */
bool viewpoint_possible_caps_this(ast_t* type, token_id this_cap,
  token_id* caps, token_id* ephs, int* count);

/**
 * Replace all instances of `this` with some type.
 */
ast_t* viewpoint_replacethis(ast_t* ast, ast_t* with, bool duplicate,
  pass_opt_t* opt);

/**
 * Returns a copy of `type` that views through the current method's receiver
 * capability wherever it views through `this`. Use it when the type moves to
 * a place where `this` means something else, such as a literal's class or a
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

/**
 * Returns a tuple of `type` with `this` replaced by `ref` (when `this` can be
 * `ref` in the current entity), `val` and `box`.
 */
ast_t* viewpoint_reifythis(ast_t* type, pass_opt_t* opt);

PONY_EXTERN_C_END

#endif
