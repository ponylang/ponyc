#ifndef CODEGEN_GENCONTROL_H
#define CODEGEN_GENCONTROL_H

#include <platform.h>
#include "codegen.h"

PONY_EXTERN_C_BEGIN

LLVMValueRef gen_seq(compile_t* c, ast_t* ast);

// Casts `value`, the value of `branch`, to the type of the phi that it goes to.
// The cast can box the value, and the box has no static type. So the cast comes
// after everything before the phi that can collect, except gengc_exit_poll,
// which gives the box its static type.
LLVMValueRef gen_phi_cast(compile_t* c, LLVMTypeRef phi_type, ast_t* branch,
  LLVMValueRef value);

LLVMValueRef gen_if(compile_t* c, ast_t* ast);

// The branch of `ast`, a TK_IFTYPE_SET, that runs in the method instance that's
// being generated. Returns NULL if the condition has no answer. That happens only
// in code that isn't generated, because reach reports an error for the rest.
ast_t* gen_iftype_branch(compile_t* c, ast_t* ast);

LLVMValueRef gen_iftype(compile_t* c, ast_t* ast);

LLVMValueRef gen_while(compile_t* c, ast_t* ast);

LLVMValueRef gen_repeat(compile_t* c, ast_t* ast);

LLVMValueRef gen_recover(compile_t* c, ast_t* ast);

LLVMValueRef gen_break(compile_t* c, ast_t* ast);

LLVMValueRef gen_continue(compile_t* c, ast_t* ast);

LLVMValueRef gen_return(compile_t* c, ast_t* ast);

LLVMValueRef gen_try(compile_t* c, ast_t* ast);

LLVMValueRef gen_disposing_block(compile_t* c, ast_t* ast);

LLVMValueRef gen_error(compile_t* c, ast_t* ast);

void attach_branchweights_metadata(LLVMContextRef ctx, LLVMValueRef branch,
   unsigned int weights[], unsigned int count);

void handle_branch_prediction_default(LLVMContextRef ctx, LLVMValueRef branch,
  ast_t* ast, compile_t* c);

// Numbers from Clang's __builtin_expect()
#define PONY_BRANCHWEIGHT_LIKELY 2000
#define PONY_BRANCHWEIGHT_UNLIKELY 1

PONY_EXTERN_C_END

#endif
