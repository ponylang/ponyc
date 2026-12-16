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
 */
bool viewpoint_possible_caps(ast_t* type, token_id* caps, token_id* ephs,
  int* count);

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
