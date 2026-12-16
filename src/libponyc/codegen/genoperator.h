#ifndef CODEGEN_GENOPERATOR_H
#define CODEGEN_GENOPERATOR_H

#include<platform.h>
#include "codegen.h"

PONY_EXTERN_C_BEGIN

typedef LLVMValueRef (*build_binop)(LLVMBuilderRef builder, LLVMValueRef left,
  LLVMValueRef right, const char *name);

bool is_fp(LLVMValueRef val);

LLVMValueRef make_cmp_value(compile_t* c, bool sign,
  LLVMValueRef l_value, LLVMValueRef r_value, LLVMRealPredicate cmp_f,
  LLVMIntPredicate cmp_si, LLVMIntPredicate cmp_ui, bool safe);

LLVMValueRef make_divrem_inner(compile_t* c,
  LLVMValueRef l_value, LLVMValueRef r_value, bool sign,
  build_binop build_f, build_binop build_ui, build_binop build_si,
  bool safe, bool is_div);

// Evaluates both operands of a binary operator in `left_first` order.
// Returns true when both operands produce values in *out_l and *out_r.
// Returns false on error (*out_l = NULL) or when an operand jumps away
// (*out_l = GEN_NOVALUE).
bool gen_binop_operands(compile_t* c, ast_t* call, ast_t* left, ast_t* right,
  bool left_first, LLVMValueRef* out_l, LLVMValueRef* out_r);

LLVMValueRef gen_add(compile_t* c, ast_t* call, ast_t* left, ast_t* right,
  bool safe, bool left_first);

LLVMValueRef gen_sub(compile_t* c, ast_t* call, ast_t* left, ast_t* right,
  bool safe, bool left_first);

LLVMValueRef gen_mul(compile_t* c, ast_t* call, ast_t* left, ast_t* right,
  bool safe, bool left_first);

LLVMValueRef gen_div(compile_t* c, ast_t* call, ast_t* left, ast_t* right,
  bool safe, bool left_first);

LLVMValueRef gen_rem(compile_t* c, ast_t* call, ast_t* left, ast_t* right,
  bool safe, bool left_first);

LLVMValueRef gen_neg(compile_t* c, ast_t* ast, bool safe);

LLVMValueRef gen_shl(compile_t* c, ast_t* call, ast_t* left, ast_t* right,
  bool safe, bool left_first);

LLVMValueRef gen_shr(compile_t* c, ast_t* call, ast_t* left, ast_t* right,
  bool safe, bool left_first);

LLVMValueRef gen_and_sc(compile_t* c, ast_t* call, ast_t* left, ast_t* right);

LLVMValueRef gen_or_sc(compile_t* c, ast_t* call, ast_t* left, ast_t* right);

LLVMValueRef gen_and(compile_t* c, ast_t* call, ast_t* left, ast_t* right,
  bool left_first);

LLVMValueRef gen_or(compile_t* c, ast_t* call, ast_t* left, ast_t* right,
  bool left_first);

LLVMValueRef gen_xor(compile_t* c, ast_t* call, ast_t* left, ast_t* right,
  bool left_first);

LLVMValueRef gen_not(compile_t* c, ast_t* ast);

LLVMValueRef gen_lt(compile_t* c, ast_t* call, ast_t* left, ast_t* right,
  bool safe, bool left_first);

LLVMValueRef gen_le(compile_t* c, ast_t* call, ast_t* left, ast_t* right,
  bool safe, bool left_first);

LLVMValueRef gen_ge(compile_t* c, ast_t* call, ast_t* left, ast_t* right,
  bool safe, bool left_first);

LLVMValueRef gen_gt(compile_t* c, ast_t* call, ast_t* left, ast_t* right,
  bool safe, bool left_first);

LLVMValueRef gen_eq(compile_t* c, ast_t* call, ast_t* left, ast_t* right,
  bool safe, bool left_first);

LLVMValueRef gen_eq_rvalue(compile_t* c, ast_t* left, LLVMValueRef r_value,
  bool safe);

LLVMValueRef gen_ne(compile_t* c, ast_t* call, ast_t* left, ast_t* right,
  bool safe, bool left_first);

LLVMValueRef gen_is(compile_t* c, ast_t* ast);

LLVMValueRef gen_isnt(compile_t* c, ast_t* ast);

LLVMValueRef gen_assign(compile_t* c, ast_t* ast);

LLVMValueRef gen_assign_value(compile_t* c, ast_t* left, LLVMValueRef right,
  ast_t* right_type);

PONY_EXTERN_C_END

#endif
