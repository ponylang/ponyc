#ifndef PASS_SUGAR_H
#define PASS_SUGAR_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

// Report whether the given member list contains a member with the given name.
bool has_member(ast_t* members, const char* name, pass_opt_t* opt);

// Apply default receiver capability and return value, if needed, for the given
// function.
void fun_defaults(ast_t* ast, pass_opt_t* opt);

// The internal annotation on the object literal expand_location makes, and on
// the type made from it.
// Matched by `Literals.is_location` in `tools/pony-lsp/literals.pony`.
#define LOCATION_ANNOTATION "ponyint_location"

// The internal annotation on the sequence for a clause or a return value that
// isn't written. It has only a `None`, and the position of the token before it.
// Matched by `SourceText.is_added_none` in `tools/pony-lsp/source_text.pony`. If
// the string differs, the code before an `else` that is left out ends before its
// last token in pony-lsp.
#define ADDED_NONE_ANNOTATION "ponyint_added_none"

// The internal annotation on a TK_CALL desugared from an infix binary operator.
#define INFIX_BINOP_ANNOTATION "ponyint_infix_binop"

// The internal annotation on a TK_FUNREF whose infix binary operator aliases
// its receiver before evaluating the right operand.
#define INFIX_ALIASED_RECEIVER_ANNOTATION "ponyint_infix_aliased_receiver"

// The internal annotation on an infix Bool and/or TK_CALL that short-circuits
// based on unreified static types.
#define SHORT_CIRCUIT_ANNOTATION "ponyint_short_circuit"

// Create expanded location information about the given node.
// The resulting tree must be caught up with passes and freed by the caller.
ast_t* expand_location(ast_t* location, pass_opt_t* opt);

ast_result_t pass_sugar(ast_t** astp, pass_opt_t* options);

ast_result_t pass_sugar_post(ast_t** astp, pass_opt_t* options);

PONY_EXTERN_C_END

#endif
