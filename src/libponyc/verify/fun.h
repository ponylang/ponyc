#ifndef VERIFY_FUN_H
#define VERIFY_FUN_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

bool verify_fun(pass_opt_t* opt, ast_t* ast);

/**
 * Check that the parameters of the lambda types in `type`, a nominal type or a
 * reference to an alias, can have their types, if they are checked there (see
 * lambda_types_checked_here). Reports an error at `type`.
 */
bool verify_lambda_type_params(pass_opt_t* opt, ast_t* type);

// A parameter's default argument can't raise an error.
bool verify_param(pass_opt_t* opt, ast_t* ast);

// Reject a field or local whose type can be ephemeral.
bool verify_field(pass_opt_t* opt, ast_t* ast);
bool verify_local(pass_opt_t* opt, ast_t* ast);

/** The checks of a method that depend on the type holding it: Main's
 * constructor and runtime options, a primitive's _init, and a _final.
 */
bool verify_special_methods(pass_opt_t* opt, ast_t* ast);
bool verify_methodgroup(pass_opt_t* opt, ast_t* ast);

PONY_EXTERN_C_END

#endif
