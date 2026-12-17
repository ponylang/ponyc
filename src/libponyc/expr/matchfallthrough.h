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

/**
 * Returns true if `operand` and `pattern` share no runtime type, ignoring
 * top-level capabilities. Returns false for any two same-arity tuples and for
 * an empty-interface operand against a tuple pattern, because earlier elements
 * bind before later ones are checked. Returns false when non-overlap cannot be
 * proved.
 */
bool match_types_non_overlapping(ast_t* operand, ast_t* pattern,
  pass_opt_t* opt);

PONY_EXTERN_C_END

#endif
