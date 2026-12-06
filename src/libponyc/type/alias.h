#ifndef TYPE_ALIAS_H
#define TYPE_ALIAS_H

#include <platform.h>
#include "../ast/ast.h"
#include "../ast/frame.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

// Alias a type in expression handling.
ast_t* alias(ast_t* type, pass_opt_t* opt);

/**
 * Consume a type, optionally changing its capability to cap.
 *
 * Returns NULL if an intersection has incompatible members or if a capability
 * cannot convert to cap. When allow_ephemeral is false, returns NULL for iso^,
 * trn^, or an intersection containing iso^, trn^, #send^, or #any^. When
 * allow_ephemeral is true, preserves already-ephemeral capabilities.
 */
ast_t* consume_type(ast_t* type, token_id cap, bool allow_ephemeral,
  pass_opt_t* opt);

/**
 * Returns NULL when type can't be recovered to cap. Otherwise returns a new
 * unattached type that the caller owns, except for a function, infer, error or
 * don't-care type, for which it returns type itself.
 */
ast_t* recover_type(ast_t* type, token_id cap, pass_opt_t* opt);

ast_t* chain_type(ast_t* type, token_id fun_cap, bool recovered_call,
  pass_opt_t* opt);

bool sendable(ast_t* type, pass_opt_t* opt);

PONY_EXTERN_C_END

#endif
