#ifndef VERIFY_CALL_H
#define VERIFY_CALL_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

// The call that a method reference `ast` is called by, with the reference's
// receiver and method name. Returns NULL when another node checks the call,
// or when the reference isn't called.
ast_t* method_ref_call(ast_t* ast, ast_t** receiver, ast_t** method);

bool verify_function_call(pass_opt_t* opt, ast_t* ast);
bool verify_behaviour_call(pass_opt_t* opt, ast_t* ast);
bool verify_ffi_call(pass_opt_t* opt, ast_t* ast);

/** Check that a call doesn't shift a value of a concrete integer type by an
 * integer literal that isn't less than the type's width. For a platform-sized
 * type, that is its smallest width on the data models that can reach the call.
 */
bool verify_shift_count(pass_opt_t* opt, ast_t* call);

PONY_EXTERN_C_END

#endif
