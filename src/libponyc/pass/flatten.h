#ifndef PASS_FLATTEN_H
#define PASS_FLATTEN_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"
#include "../type/isect.h"

PONY_EXTERN_C_BEGIN

ast_result_t flatten_typeparamref(pass_opt_t* opt, ast_t* ast);

/**
 * Check that the type arguments of `ref`, a TK_TYPEALIASREF, can be viewpoints
 * wherever the alias has them on the left side of one: in its body, in its
 * constraints, and in the defaults that `ref` uses. Report an error and return
 * false if one can't.
 */
bool check_alias_viewpoints(pass_opt_t* opt, ast_t* ref);

ast_result_t pre_pass_flatten(ast_t** astp, pass_opt_t* options);

ast_result_t pass_flatten(ast_t** astp, pass_opt_t* options);

/**
 * Run the deferred constraint, refused-capability, intersection, and default
 * type-argument prechecks recorded by earlier passes. Run this just before the
 * expr pass. Returns false if any check reports an error.
 */
bool flatten_check_deferred_types(pass_opt_t* opt);

/**
 * Take the types waiting for flatten_check_deferred_types, leaving none. The
 * caller owns the result and passes it to flatten_restore_deferred_types.
 */
deferred_types_t* flatten_take_deferred_types(pass_opt_t* opt);

/**
 * Put back the types that flatten_take_deferred_types took, followed by the
 * types recorded since then.
 */
void flatten_restore_deferred_types(pass_opt_t* opt, deferred_types_t* outer);

/**
 * Drop the types waiting for flatten_check_deferred_types.
 */
void flatten_discard_deferred_types(pass_opt_t* opt);

/**
 * Defer isect_check_default_precheck on a pre-reduction default type argument
 * until flatten_check_deferred_types runs after PASS_TRAITS. Takes ownership
 * of unattached `pre_reduce` and optional `owned_temps` (a TK_TYPEPARAMS
 * holding temporary type parameters referenced by `pre_reduce`, freed after
 * `pre_reduce`). `owner` is the AST node where the default was instantiated.
 * When `before_view` is true, checks only kind rules; capability compatibility
 * is checked on the enclosing capability modifier or viewpoint, which sees the
 * adapted capabilities.
 */
void flatten_defer_default_precheck(pass_opt_t* opt, ast_t* pre_reduce,
  ast_t* owned_temps, ast_t* owner, bool in_alias_constraint, bool before_view,
  isect_amp_t amp);

/**
 * Whether the type parameter `def` would be in its own constraint if `type` was
 * a part of that constraint. A type argument of a nominal type doesn't count.
 */
bool flatten_leads_to_itself(ast_t* def, ast_t* type);

/**
 * Whether `typeparam` would lead back to itself if its constraint was `type`.
 * With `B: A` and `C: B`, that's so for A if `type` is C. Unlike
 * flatten_leads_to_itself, this also finds a loop that has only plain type
 * parameters in it. A type argument of a nominal type doesn't count.
 */
bool flatten_leads_to_typeparam(ast_t* typeparam, ast_t* type);

/**
 * Re-reduce a TK_ARROW whose viewpoint spine contains `this` after
 * PASS_TRAITS, once iftype narrowings, guard-solver constraint checks, and
 * primitive `this` ranges are available.
 */
void flatten_re_reduce_arrow(pass_opt_t* opt, ast_t** astp);

/**
 * Re-reduce TK_ARROW nodes whose viewpoint spines contain `this` inside the
 * type subtree `*astp` after PASS_TRAITS.
 */
void flatten_re_reduce_arrows_in_tree(pass_opt_t* opt, ast_t** astp);

PONY_EXTERN_C_END

#endif
