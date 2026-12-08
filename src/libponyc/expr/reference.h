#ifndef EXPR_REFERENCE_H
#define EXPR_REFERENCE_H

#include <platform.h>
#include "../ast/ast.h"
#include "../ast/frame.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

bool expr_provides(pass_opt_t* opt, ast_t* ast);
bool expr_param(pass_opt_t* opt, ast_t* ast);
bool expr_field(pass_opt_t* opt, ast_t* ast);
bool expr_fieldref(pass_opt_t* opt, ast_t* ast, ast_t* find, token_id tid);
bool expr_typeref(pass_opt_t* opt, ast_t** astp);
bool expr_dontcare(pass_opt_t* opt, ast_t* ast);
bool expr_local(pass_opt_t* opt, ast_t* ast);
bool expr_localref(pass_opt_t* opt, ast_t* ast);
bool expr_paramref(pass_opt_t* opt, ast_t* ast);
bool expr_addressof(pass_opt_t* opt, ast_t* ast);
bool expr_digestof(pass_opt_t* opt, ast_t* ast);
bool expr_this(pass_opt_t* opt, ast_t* ast);
bool expr_tuple(pass_opt_t* opt, ast_t* ast);
bool expr_nominal(pass_opt_t* opt, ast_t** astp);
bool expr_fun(pass_opt_t* opt, ast_t* ast);
bool expr_compile_intrinsic(pass_opt_t* opt, ast_t* ast);

// Whether `def`, a local or parameter of type `type`, is defined outside the
// recover that encloses the current expression, and `type` isn't sendable.
bool reads_outer_non_sendable(pass_opt_t* opt, ast_t* def, ast_t* type);

// Returns `type` as a tag with no ephemeral, recording the change at `pos`.
// Frees `type` unless it is attached.
ast_t* recover_outer_tag(ast_t* type, ast_t* pos);

PONY_EXTERN_C_END

#endif
