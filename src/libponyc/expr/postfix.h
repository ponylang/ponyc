#ifndef EXPR_POSTFIX_H
#define EXPR_POSTFIX_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

bool expr_qualify(pass_opt_t* opt, ast_t** astp);
bool expr_dot(pass_opt_t* opt, ast_t** astp);

// Type checks `dot`, the `T.create` that the compiler adds where the source
// uses T as a value, as in `T`, `T(...)` or `T.f()`. Reports an error if create
// isn't a constructor.
bool expr_implicit_create(pass_opt_t* opt, ast_t** dot);
bool expr_tilde(pass_opt_t* opt, ast_t** astp);
bool expr_chain(pass_opt_t* opt, ast_t** astp);

PONY_EXTERN_C_END

#endif
