#ifndef EXPR_FFI_H
#define EXPR_FFI_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

/**
 * Whether `param_type` is `Pointer[None]` and `arg_type` is `Pointer[A]`,
 * `NullablePointer[A]`, or `USize`. Unfolds type aliases on both types,
 * strips viewpoint arrows (`->`) on `arg_type`, and ignores capabilities.
 * Bare lambdas pass via subtyping, not this predicate.
 */
bool ffi_void_star_param(ast_t* param_type, ast_t* arg_type);

/**
 * Whether `type` is a tuple, or a union that is stored as a tuple, directly or
 * through type aliases. If a type argument makes it one, code generation finds
 * it.
 */
bool ffi_is_tuple(ast_t* type, pass_opt_t* opt);

bool expr_ffi(pass_opt_t* opt, ast_t* ast);

PONY_EXTERN_C_END

#endif
