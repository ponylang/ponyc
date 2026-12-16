#ifndef TYPE_SAFETO_H
#define TYPE_SAFETO_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"
#include "cap.h"

PONY_EXTERN_C_BEGIN

// Checks whether `type` is safe to move into or out of `ast`. For WRITE,
// aliases `type` before checking; for EXTRACT, checks `type` directly.
bool safe_to_move(ast_t* ast, ast_t* type, direction direction,
  pass_opt_t* opt);
bool safe_to_mutate(ast_t* ast);

// Checks whether `type` is safe to move into or out of `receiver` for
// automatic recovery. Pass `alias_type = true` for call-site arguments and
// `false` for results or declared method parameter types.
bool safe_to_autorecover(ast_t* receiver, ast_t* type, direction direction,
  bool alias_type, pass_opt_t* opt);

PONY_EXTERN_C_END

#endif
