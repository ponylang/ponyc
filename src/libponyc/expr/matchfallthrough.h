#ifndef EXPR_MATCHFALLTHROUGH_H
#define EXPR_MATCHFALLTHROUGH_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

/**
 * Checks that no case of `match` binds an ephemeral operand, or passes it to
 * eq(), with a capability that can't alias what an earlier case exposed before
 * falling through. Reports and returns false on a conflict.
 */
bool check_match_fallthrough(pass_opt_t* opt, ast_t* match);

PONY_EXTERN_C_END

#endif
