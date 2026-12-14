#ifndef VERIFY_FUN_H
#define VERIFY_FUN_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

// A specialization in a concrete type needs a default in its method group.
bool verify_specialization_has_default(pass_opt_t* opt, ast_t* ast);

bool verify_fun(pass_opt_t* opt, ast_t* ast);

// A parameter's default argument can't raise an error.
bool verify_param(pass_opt_t* opt, ast_t* ast);

/** The checks of a method that depend on the type holding it: Main's
 * constructor and runtime options, a primitive's _init, and a _final.
 */
bool verify_special_methods(pass_opt_t* opt, ast_t* ast);
bool verify_methodgroup(pass_opt_t* opt, ast_t* ast);
bool verify_fields_are_defined_in_constructor(pass_opt_t* opt, ast_t* ast);

PONY_EXTERN_C_END

#endif
