#ifndef PASS_FLATTEN_H
#define PASS_FLATTEN_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"
#include "../type/isect.h"

PONY_EXTERN_C_BEGIN

ast_result_t flatten_typeparamref(pass_opt_t* opt, ast_t* ast);

/**
 * Check `ref`, a TK_TYPEALIASREF that the expr pass made. This does what the
 * flatten and traits passes do for one in a written type: the type arguments
 * can be viewpoints wherever the alias has them on the left side of one, a type
 * parameter can take each capability in the alias, and the lambda types in the
 * alias are valid. Reports an error and returns false if one isn't.
 */
bool flatten_check_alias_use(pass_opt_t* opt, ast_t* ref);

ast_result_t pre_pass_flatten(ast_t** astp, pass_opt_t* options);

ast_result_t pass_flatten(ast_t** astp, pass_opt_t* options);

/**
 * Run the deferred constraint, refused-capability, intersection, and default
 * type-argument prechecks recorded by earlier passes. Run this just before the
 * expr pass. Returns false if any check reports an error.
 */
bool flatten_check_deferred_types(pass_opt_t* opt);

/**
 * Checks what flatten checks in other types, with the type arguments of `type`:
 * the left sides of viewpoints, and the constraints of type parameters. `type`
 * is a nominal type or a reference to an alias. This only checks lambda types,
 * and only if they are checked at `at` (see lambda_types_checked_here). A part
 * that depends on a type parameter of an alias is accepted, because each use of
 * the alias checks it. Reports errors at `at`.
 */
bool flatten_check_lambda_parts(pass_opt_t* opt, ast_t* type, ast_t* at);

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
 * After PASS_TRAITS, re-reduce a TK_ARROW whose viewpoint spine contains
 * `this` or an origin type parameter deferred past PASS_FLATTEN, once iftype
 * narrowings, guard-solver constraint checks, and primitive `this` ranges are
 * available.
 */
void flatten_re_reduce_arrow(pass_opt_t* opt, ast_t** astp);

/**
 * After PASS_TRAITS, re-reduce TK_ARROW nodes inside `*astp` whose viewpoint
 * spine contains `this` or an origin type parameter deferred past
 * PASS_FLATTEN.
 */
void flatten_re_reduce_arrows_in_tree(pass_opt_t* opt, ast_t** astp);

/**
 * Return true if `type` is a `TK_ARROW` whose origin is deferred past
 * PASS_FLATTEN, or a `TK_TYPEALIASREF` whose body has a cap-reachable arrow or
 * whose type arguments may contain an arrow.
 */
bool flatten_type_may_have_deferred_arrow(ast_t* type);

/**
 * After PASS_TRAITS, return an unattached copy of `type` (unfolding an outer
 * `TK_TYPEALIASREF`) without mutating `type`. If the copy is a `TK_ARROW`,
 * re-reduce deferred `TK_ARROW` nodes inside it (using the full
 * `{ref, val, box}` range for `this` when `type` is in a method signature or
 * guard, excluding method bodies and parameter defaults, or in a nested object
 * or lambda literal outside its field initializers and lambda captures). The
 * caller frees the returned AST. Returns NULL if an outer alias cannot be
 * unfolded.
 */
ast_t* flatten_re_reduce_deferred_copy(pass_opt_t* opt, ast_t* type);

/**
 * After canonicalize_declared_caps and before PASS_REFER, finish deferred
 * `embed` field type checks and append implicit `None` returns for functions
 * whose deferred return type reduces to `None`, without rewriting the written
 * type nodes so PASS_EXPR validates them first. Returns false if a deferred
 * `embed` field type check reports an error.
 */
bool flatten_finalize_deferred_arrows(ast_t* ast, pass_opt_t* opt);

PONY_EXTERN_C_END

#endif
