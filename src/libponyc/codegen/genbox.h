#ifndef CODEGEN_GENBOX_H
#define CODEGEN_GENBOX_H

#include <platform.h>
#include "codegen.h"

PONY_EXTERN_C_BEGIN

/**
 * If the value is not a pointer, box it as the specified type. Otherwise return
 * the value.
 */
LLVMValueRef gen_box(compile_t* c, ast_t* type, LLVMValueRef value);

/**
 * If the value is a pointer, unbox it as the specified type. Otherwise return
 * the value. A value of an intersection that holds a machine word is unboxed as
 * that machine word.
 */
LLVMValueRef gen_unbox(compile_t* c, ast_t* type, LLVMValueRef object);

/**
 * If the type is an intersection that holds a machine word, return the reach
 * type of that machine word. Otherwise return NULL. Every value of such an
 * intersection type is that machine word, boxed.
 */
reach_type_t* gen_boxed_machine_word(compile_t* c, ast_t* type);

/**
 * Return true if a pointer of this type points to an object of one known
 * concrete type, and never to a box.
 */
bool gen_is_known_object(compile_t* c, ast_t* type);

/**
 * Given the value of an expression, unbox it if the expression's type is an
 * intersection that holds a machine word. Otherwise return the value. Use this
 * where the code needs a machine word value and makes no assignment cast.
 */
LLVMValueRef gen_unbox_machine_word(compile_t* c, ast_t* ast,
  LLVMValueRef value);

/**
 * Generate the expression and unbox it as gen_unbox_machine_word does. The
 * right operand of an inlined builtin operator is generated this way.
 */
LLVMValueRef gen_expr_unboxed(compile_t* c, ast_t* ast);

PONY_EXTERN_C_END

#endif
