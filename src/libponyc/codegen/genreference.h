#ifndef CODEGEN_GENLITERAL_H
#define CODEGEN_GENLITERAL_H

#include <platform.h>
#include "codegen.h"

PONY_EXTERN_C_BEGIN

LLVMValueRef gen_this(compile_t* c, ast_t* ast);

LLVMValueRef gen_param(compile_t* c, ast_t* ast);

// Sets `field`, if it isn't NULL, to the field in the receiver's layout. Its
// type says how the field is stored. The type in the AST can be written with
// members of a union that the declaration no longer has, if the expression was
// checked before the field's class.
LLVMValueRef gen_fieldptr(compile_t* c, ast_t* ast, reach_field_t** field);

LLVMValueRef gen_this_fieldptr(compile_t* c, const char* name);

LLVMValueRef gen_fieldload(compile_t* c, ast_t* ast);

LLVMValueRef gen_fieldembed(compile_t* c, ast_t* ast);

LLVMValueRef gen_tupleelemptr(compile_t* c, ast_t* ast);

LLVMValueRef gen_tuple(compile_t* c, ast_t* ast);

LLVMValueRef gen_localdecl(compile_t* c, ast_t* ast);

LLVMValueRef gen_localptr(compile_t* c, ast_t* ast);

LLVMValueRef gen_localload(compile_t* c, ast_t* ast);

LLVMValueRef gen_addressof(compile_t* c, ast_t* ast);

LLVMValueRef gen_digestof(compile_t* c, ast_t* ast);

void gen_digestof_fun(compile_t* c, reach_type_t* t);

LLVMValueRef gen_int(compile_t* c, ast_t* ast);

LLVMValueRef gen_float(compile_t* c, ast_t* ast);

LLVMValueRef gen_string(compile_t* c, ast_t* ast);

LLVMValueRef gen_empty_string(compile_t* c, ast_t* type);

LLVMValueRef gen_array_const(compile_t* c, ast_t* recover);

PONY_EXTERN_C_END

#endif
