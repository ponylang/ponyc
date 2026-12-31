#ifndef EXPR_FFI_H
#define EXPR_FFI_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"
#include "../type/guard.h"

PONY_EXTERN_C_BEGIN

/**
 * Whether `param_type` is `Pointer[None]` and `arg_type` is `Pointer[A]`,
 * `NullablePointer[A]`, or `USize`, or a type parameter whose constraint or
 * narrowing makes it one of those. Unfolds type aliases on both types, strips
 * viewpoint arrows (`->`) on `arg_type`, and ignores capabilities, so a union
 * of `USize`s with different capabilities is a `USize`. `arg` is the argument.
 * If no type arguments fit `arg_type` at `arg`, the answer is yes
 * (satisfies_ignore_cap). `arg` can be NULL only if the types are reified.
 */
guard_rel_t ffi_void_star_param(ast_t* param_type, ast_t* arg_type, ast_t* arg,
  pass_opt_t* opt);

/**
 * Checks `type` where an FFI call can't have a tuple. Returns false and adds an
 * error at `at` to `frame` if `type` is:
 * - a tuple, or a union that is stored as one. The error is `tuple_error`.
 * - a union for which type_storage_undecided is true. The error is the one from
 *   type_storage_undecided_error.
 *
 * Returns true for a type parameter, and for a union for which is_type_closed
 * is false. After reification, reach reports an undecided union, and code
 * generation reports a tuple.
 */
bool ffi_type_ok(errorframe_t* frame, ast_t* at, ast_t* type,
  const char* tuple_error, pass_opt_t* opt);

bool expr_ffi(pass_opt_t* opt, ast_t* ast);

PONY_EXTERN_C_END

#endif
