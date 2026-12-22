#ifndef CODEGEN_GENEXPR_H
#define CODEGEN_GENEXPR_H

#include <platform.h>
#include "codegen.h"

PONY_EXTERN_C_BEGIN

LLVMValueRef gen_expr(compile_t* c, ast_t* ast);

/**
 * Returns r_value cast to l_type.
 *
 * This will box primitives when necessary.
 */
LLVMValueRef gen_assign_cast(compile_t* c, LLVMTypeRef l_type,
  LLVMValueRef r_value, ast_t* type);

/**
 * Casts `value` from the type `from` to the type of the expression `ast`. Pass
 * `from` unreified. Reach must have the type of `ast`.
 *
 * The two types can differ in their capabilities. A tuple then has a different
 * LLVM type.
 */
LLVMValueRef gen_expr_cast(compile_t* c, ast_t* ast, LLVMValueRef value,
  ast_t* from);

/**
 * Returns whether gen_assign_cast can convert a value of type from to a value
 * of type to. Reach has to be complete, and the types need their code
 * generation data.
 */
bool can_assign_cast(reach_type_t* from, reach_type_t* to);

/**
 * Returns the boxed tuple r_value as a value of the tuple type `t`. r_value can
 * hold any reached tuple that is a subtype of `t`, ignoring capabilities.
 */
LLVMValueRef gen_unbox_tuple(compile_t* c, reach_type_t* t,
  LLVMValueRef r_value);

PONY_EXTERN_C_END

#endif
