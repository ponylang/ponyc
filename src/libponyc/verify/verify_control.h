#ifndef VERIFY_CONTROL_H
#define VERIFY_CONTROL_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

bool verify_try(pass_opt_t* opt, ast_t* ast);

/** Record the error and send flags of a repeat loop, without those of a
 * condition or an implicit else that nothing runs.
 */
void verify_repeat(ast_t* ast);
bool verify_disposing_block(ast_t* ast);

/** Record the error and send flags of a case. The eq method of a pattern might
 * send a message.
 */
void verify_case(pass_opt_t* opt, ast_t* ast);

PONY_EXTERN_C_END

#endif
