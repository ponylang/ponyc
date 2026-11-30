#ifndef EXPR_LAMBDA_H
#define EXPR_LAMBDA_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

bool expr_lambda(pass_opt_t* opt, ast_t** astp);

bool expr_object(pass_opt_t* opt, ast_t** astp);

/** Finish the anonymous classes made while a default argument was checked,
 * once no default argument check is running (program_defer_class).
 */
bool drain_deferred_classes(pass_opt_t* opt, ast_t* ast);

PONY_EXTERN_C_END

#endif
