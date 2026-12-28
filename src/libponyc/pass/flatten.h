#ifndef PASS_FLATTEN_H
#define PASS_FLATTEN_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"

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
 * Check the constraints of the types that the flatten pass removed from the
 * tree when it reduced a viewpoint type: alias references, and the types in
 * their type arguments that don't stay in the result. The expr pass checks
 * the constraints of the types that stay in the tree. Run this just before
 * the expr pass. Returns false if a type argument is outside its constraint.
 */
bool flatten_check_deferred_types(pass_opt_t* opt);

/**
 * Take the types waiting for flatten_check_deferred_types, leaving none. The
 * caller owns the result and passes it to flatten_restore_deferred_types.
 */
ast_t* flatten_take_deferred_types(pass_opt_t* opt);

/**
 * Put back the types that flatten_take_deferred_types took, followed by the
 * types recorded since then.
 */
void flatten_restore_deferred_types(pass_opt_t* opt, ast_t* outer);

/**
 * Drop the types waiting for flatten_check_deferred_types.
 */
void flatten_discard_deferred_types(pass_opt_t* opt);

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

PONY_EXTERN_C_END

#endif
