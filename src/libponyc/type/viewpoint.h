#ifndef TYPE_VIEWPOINT_H
#define TYPE_VIEWPOINT_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

/**
 * Returns the l_type->r_type.
 */
ast_t* viewpoint_type(ast_t* l_type, ast_t* r_type, pass_opt_t* opt);

/**
 * Returns `l_type->r_type`. When `eph_val` is true, an ephemeral `iso^` or
 * `trn^` left viewpoint adapts as `val` instead of `iso^` or `trn^`, and any
 * resulting `TK_ARROW` whose left viewpoint can instantiate to `iso^` or
 * `trn^` has `AST_FLAG_ARROW_EPH_VAL` set.
 */
ast_t* viewpoint_type_arrow(ast_t* l_type, ast_t* r_type, bool eph_val,
  pass_opt_t* opt);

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
