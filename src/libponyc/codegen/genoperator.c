#include "genoperator.h"
#include "genbox.h"
#include "gencall.h"
#include "gendesc.h"
#include "gengc.h"
#include "genexpr.h"
#include "genmutate.h"
#include "gentagged.h"
#include "genreference.h"
#include "genname.h"
#include "gentype.h"
#include "../pass/expr.h"
#include "../pass/refer.h"
#include "../pass/sugar.h"
#include "../pkg/platformfuns.h"
#include "../reach/reach.h"
#include "../type/assemble.h"
#include "../type/subtype.h"
#include "../type/typealias.h"
#include "ponyassert.h"

// Assigns r_value to left. The result is the previous value of left if
// result_needed is true. Otherwise the caller can only compare it with NULL and
// GEN_NOVALUE.
static LLVMValueRef assign_rvalue(compile_t* c, ast_t* left, ast_t* r_type,
  LLVMValueRef r_value, bool result_needed);

static bool is_always_true(LLVMValueRef val)
{
  if(!LLVMIsAConstantInt(val))
    return false;

  return LLVMConstIntGetZExtValue(val) == 1;
}

static bool is_always_false(LLVMValueRef val)
{
  if(!LLVMIsAConstantInt(val))
    return false;

  return LLVMConstIntGetZExtValue(val) == 0;
}

bool is_fp(LLVMValueRef val)
{
  LLVMTypeRef type = LLVMTypeOf(val);

  switch(LLVMGetTypeKind(type))
  {
    case LLVMHalfTypeKind:
    case LLVMFloatTypeKind:
    case LLVMDoubleTypeKind:
      return true;

    default: {}
  }

  return false;
}

bool gen_binop_operands(compile_t* c, ast_t* call, ast_t* left, ast_t* right,
  bool left_first, LLVMValueRef* out_l, LLVMValueRef* out_r)
{
  *out_l = NULL;
  *out_r = NULL;
  LLVMValueRef l_value;
  LLVMValueRef r_value;

  if(left_first)
  {
    l_value = gen_expr(c, left);

    if((l_value == NULL) || (l_value == GEN_NOVALUE))
    {
      *out_l = l_value;
      return false;
    }

    r_value = gencall_arg(c, call, right);

    if((r_value == NULL) || (r_value == GEN_NOVALUE))
    {
      *out_l = r_value;
      return false;
    }
  }
  else
  {
    r_value = gencall_arg(c, call, right);

    if((r_value == NULL) || (r_value == GEN_NOVALUE))
    {
      *out_l = r_value;
      return false;
    }

    l_value = gen_expr(c, left);

    if((l_value == NULL) || (l_value == GEN_NOVALUE))
    {
      *out_l = l_value;
      return false;
    }
  }

  LLVMTypeRef l_llvm_type = LLVMTypeOf(l_value);

  if((LLVMGetTypeKind(l_llvm_type) != LLVMPointerTypeKind) &&
    (LLVMTypeOf(r_value) != l_llvm_type))
  {
    ast_t* left_type = deferred_reify(c->frame->reify, ast_type(left), c->opt);
    r_value = gen_assign_cast(c, l_llvm_type, r_value, left_type);
    ast_free_unattached(left_type);

    if(r_value == NULL)
      return false;
  }

  *out_l = l_value;
  *out_r = r_value;
  return true;
}

static LLVMValueRef gen_bool_operand(compile_t* c, ast_t* call, ast_t* expr,
  bool is_right, ast_t* bool_type)
{
  LLVMValueRef value = is_right ?
    gencall_arg(c, call, expr) : gen_expr(c, expr);

  if((value == NULL) || (value == GEN_NOVALUE))
    return value;

  return gen_assign_cast(c, c->i1, value, bool_type);
}

static LLVMValueRef make_binop(compile_t* c, ast_t* call, ast_t* left,
  ast_t* right, bool left_first, build_binop build_f, build_binop build_i)
{
  ast_t* mutate_ast = c->frame->mutate_ast;
  LLVMValueRef l_value;
  LLVMValueRef r_value;

  if(!gen_binop_operands(c, call, left, right, left_first, &l_value, &r_value))
    return l_value;

  LLVMValueRef result;

  if(is_fp(l_value))
    result = build_f(c->builder, l_value, r_value, "");
  else
    result = build_i(c->builder, l_value, r_value, "");

  if(c->opt->mutate && (mutate_ast != NULL))
  {
    result = mutate_cr_binop(c, mutate_ast, left, right,
      l_value, r_value, result, build_f, build_i);

    LLVMValueRef l_shadow = mutate_shadow_get(c, l_value);
    LLVMValueRef r_shadow = mutate_shadow_get(c, r_value);
    if((l_shadow != NULL) && (r_shadow != NULL))
    {
      LLVMValueRef shadow;
      if(is_fp(l_value))
        shadow = build_f(c->builder, l_shadow, r_shadow, "");
      else
        shadow = build_i(c->builder, l_shadow, r_shadow, "");
      if(LLVMIsConstant(shadow))
        mutate_shadow_set(c, result, shadow);
    }

    result = mutate_uoi_insert(c, mutate_ast, result, l_value, r_value);
  }
  else if(c->opt->mutate)
  {
    LLVMValueRef l_shadow = mutate_shadow_get(c, l_value);
    LLVMValueRef r_shadow = mutate_shadow_get(c, r_value);
    if((l_shadow != NULL) && (r_shadow != NULL))
    {
      LLVMValueRef shadow;
      if(is_fp(l_value))
        shadow = build_f(c->builder, l_shadow, r_shadow, "");
      else
        shadow = build_i(c->builder, l_shadow, r_shadow, "");
      if(LLVMIsConstant(shadow))
        mutate_shadow_set(c, result, shadow);
    }
  }

  return result;
}

LLVMValueRef make_divrem_inner(compile_t* c,
  LLVMValueRef l_value, LLVMValueRef r_value, bool sign,
  build_binop build_f, build_binop build_ui, build_binop build_si,
  bool safe, bool is_div)
{
  LLVMTypeRef r_type = LLVMTypeOf(r_value);

  if(!is_fp(r_value) && LLVMIsConstant(r_value))
  {
    LLVMValueRef neg_one = LLVMConstAllOnes(r_type);
    LLVMValueRef is_neg_one = LLVMBuildICmp(c->builder, LLVMIntEQ,
      r_value, neg_one, "");

    if(is_always_true(is_neg_one) && LLVMIsConstant(l_value) && sign)
    {
      uint64_t width = LLVMGetIntTypeWidth(r_type);
      LLVMValueRef v_min = LLVMConstInt(r_type, 0, false);
      v_min = LLVMConstNot(v_min);
      v_min = LLVMBuildShl(c->builder, v_min,
        LLVMConstInt(r_type, width - 1, false), "");
      LLVMValueRef cmp = LLVMBuildICmp(c->builder, LLVMIntEQ,
        l_value, v_min, "");
      if(is_always_true(cmp))
        return is_div ? v_min : LLVMConstInt(r_type, 0, false);
    }
  }

  if(is_fp(l_value))
    return build_f(c->builder, l_value, r_value, "");

  LLVMBasicBlockRef insert;
  LLVMBasicBlockRef nonzero_block;
  LLVMBasicBlockRef no_overflow_block;
  LLVMBasicBlockRef post_block = NULL;
  LLVMValueRef zero;
  LLVMValueRef overflow_val = NULL;

  if(safe)
  {
    insert = LLVMGetInsertBlock(c->builder);
    nonzero_block = codegen_block(c, "div_nonzero");
    if(sign)
      no_overflow_block = codegen_block(c, "div_no_overflow");
    post_block = codegen_block(c, "div_post");

    zero = LLVMConstInt(r_type, 0, false);
    LLVMValueRef cmp = LLVMBuildICmp(c->builder, LLVMIntNE, r_value, zero, "");
    LLVMBuildCondBr(c->builder, cmp, nonzero_block, post_block);

    LLVMPositionBuilderAtEnd(c->builder, nonzero_block);

    if(sign)
    {
      uint64_t width = LLVMGetIntTypeWidth(r_type);
      LLVMValueRef neg_one = LLVMConstInt(r_type, 0, false);
      neg_one = LLVMConstNot(neg_one);
      LLVMValueRef denom_good = LLVMBuildICmp(c->builder, LLVMIntNE, r_value,
        neg_one, "");
      LLVMValueRef v_min = LLVMBuildShl(c->builder, neg_one,
        LLVMConstInt(r_type, width - 1, false), "");
      LLVMValueRef numer_good = LLVMBuildICmp(c->builder, LLVMIntNE, l_value,
        v_min, "");
      LLVMValueRef no_overflow = LLVMBuildOr(c->builder, numer_good, denom_good,
        "");
      LLVMBuildCondBr(c->builder, no_overflow, no_overflow_block, post_block);

      overflow_val = is_div ? v_min : zero;

      LLVMPositionBuilderAtEnd(c->builder, no_overflow_block);
    }
  }

  LLVMValueRef result;

  if(sign)
    result = build_si(c->builder, l_value, r_value, "");
  else
    result = build_ui(c->builder, l_value, r_value, "");

  if(safe)
  {
    LLVMBuildBr(c->builder, post_block);

    LLVMPositionBuilderAtEnd(c->builder, post_block);
    LLVMValueRef phi = LLVMBuildPhi(c->builder, r_type, "");
    LLVMAddIncoming(phi, &zero, &insert, 1);
    if(sign)
    {
      LLVMAddIncoming(phi, &overflow_val, &nonzero_block, 1);
      LLVMAddIncoming(phi, &result, &no_overflow_block, 1);
    } else {
      LLVMAddIncoming(phi, &result, &nonzero_block, 1);
    }

    return phi;
  }

  return result;
}

static LLVMValueRef make_divrem(compile_t* c, ast_t* call, ast_t* left,
  ast_t* right, bool left_first,
  build_binop build_f, build_binop build_ui, build_binop build_si,
  bool safe, bool is_div)
{
  ast_t* mutate_ast = c->frame->mutate_ast;

  ast_t* type = deferred_reify(c->frame->reify, ast_type(left), c->opt);
  bool sign = is_signed(type);
  ast_free_unattached(type);

  LLVMValueRef l_value;
  LLVMValueRef r_value;

  if(!gen_binop_operands(c, call, left, right, left_first, &l_value, &r_value))
    return l_value;

  LLVMValueRef result = make_divrem_inner(c, l_value, r_value, sign,
    build_f, build_ui, build_si, safe, is_div);

  if(c->opt->mutate)
  {
    LLVMValueRef l_shadow = mutate_shadow_get(c, l_value);
    LLVMValueRef r_shadow = mutate_shadow_get(c, r_value);

    if(mutate_ast != NULL)
    {
      result = mutate_cr_divrem(c, mutate_ast, left, right,
        l_value, r_value, result, sign, safe, is_div,
        build_f, build_ui, build_si);
    }

    if((l_shadow != NULL) && (r_shadow != NULL))
    {
      LLVMValueRef shadow;
      if(is_fp(l_value))
        shadow = build_f(c->builder, l_shadow, r_shadow, "");
      else
        shadow = mutate_safe_divrem_shadow(c->builder, l_shadow, r_shadow,
          sign, is_div);
      if((shadow != NULL) && LLVMIsConstant(shadow))
        mutate_shadow_set(c, result, shadow);
    }

    if(mutate_ast != NULL)
      result = mutate_uoi_insert(c, mutate_ast, result, l_value, r_value);
  }

  return result;
}

LLVMValueRef make_cmp_value(compile_t* c, bool sign,
  LLVMValueRef l_value, LLVMValueRef r_value, LLVMRealPredicate cmp_f,
  LLVMIntPredicate cmp_si, LLVMIntPredicate cmp_ui, bool safe)
{
  if((l_value == NULL) || (r_value == NULL))
    return NULL;

  if(LLVMIsConstant(l_value) && LLVMIsConstant(r_value))
  {
    if(is_fp(l_value))
      return LLVMBuildFCmp(c->builder, cmp_f, l_value, r_value, "");

    if(sign)
      return LLVMBuildICmp(c->builder, cmp_si, l_value, r_value, "");

    return LLVMBuildICmp(c->builder, cmp_ui, l_value, r_value, "");
  }

  if(is_fp(l_value))
  {
    LLVMValueRef result = LLVMBuildFCmp(c->builder, cmp_f, l_value, r_value,
      "");
    if(!safe)
      LLVMSetUnsafeAlgebra(result);
    return result;
  }

  if(sign)
    return LLVMBuildICmp(c->builder, cmp_si, l_value, r_value, "");

  return LLVMBuildICmp(c->builder, cmp_ui, l_value, r_value, "");
}

static LLVMValueRef make_cmp(compile_t* c, ast_t* call, ast_t* left,
  ast_t* right, bool left_first,
  LLVMRealPredicate cmp_f, LLVMIntPredicate cmp_si, LLVMIntPredicate cmp_ui,
  bool safe)
{
  ast_t* mutate_ast = c->frame->mutate_ast;
  ast_t* type = deferred_reify(c->frame->reify, ast_type(left), c->opt);
  bool sign = is_signed(type);
  ast_free_unattached(type);

  LLVMValueRef l_value;
  LLVMValueRef r_value;

  if(!gen_binop_operands(c, call, left, right, left_first, &l_value, &r_value))
    return l_value;

  LLVMValueRef result =
    make_cmp_value(c, sign, l_value, r_value, cmp_f, cmp_si, cmp_ui, safe);

  if((result != NULL) && c->opt->mutate && (mutate_ast != NULL))
  {
    result = mutate_cr_cmp(c, mutate_ast, left, right,
      l_value, r_value, result, sign, cmp_f, cmp_si, cmp_ui, safe);
  }

  if((result != NULL) && c->opt->mutate)
  {
    LLVMValueRef l_shadow = mutate_shadow_get(c, l_value);
    LLVMValueRef r_shadow = mutate_shadow_get(c, r_value);
    if((l_shadow != NULL) && (r_shadow != NULL))
    {
      LLVMValueRef shadow =
        make_cmp_value(c, sign, l_shadow, r_shadow,
          cmp_f, cmp_si, cmp_ui, safe);
      if((shadow != NULL) && LLVMIsConstant(shadow))
        mutate_shadow_set(c, result, shadow);
    }
  }

  return result;
}

static LLVMValueRef make_short_circuit_i1(compile_t* c, ast_t* call,
  ast_t* left, ast_t* right, bool is_and)
{
  ast_t* mutate_ast = c->frame->mutate_ast;
  bool do_bor = c->opt->mutate && (mutate_ast != NULL)
    && mutate_site_enabled(c, "bor", mutate_ast);
  ast_t* bool_type = type_builtin(c->opt, left, "Bool");
  pony_assert(bool_type != NULL);

  LLVMBasicBlockRef left_block = codegen_block(c, "sc_left");
  LLVMBuildBr(c->builder, left_block);

  LLVMPositionBuilderAtEnd(c->builder, left_block);
  LLVMValueRef l_value = gen_bool_operand(c, call, left, false, bool_type);

  if((l_value == NULL) || (l_value == GEN_NOVALUE))
  {
    ast_free_unattached(bool_type);
    return l_value;
  }

  // Deciding constant: and+false or or+true. The result is determined
  // regardless of the right side, so no mutant can change it.
  if(LLVMIsAConstantInt(l_value))
  {
    if(is_and)
    {
      if(is_always_false(l_value))
      {
        ast_free_unattached(bool_type);
        return l_value;
      }
    } else {
      if(is_always_true(l_value))
      {
        ast_free_unattached(bool_type);
        return l_value;
      }
    }

    // Non-deciding constant, BOR disabled: just evaluate the right side.
    if(!do_bor)
    {
      LLVMValueRef r_value = gen_bool_operand(c, call, right, true, bool_type);
      ast_free_unattached(bool_type);
      return r_value;
    }
  }

  if(!do_bor)
  {
    // No BOR: emit the branch and phi exactly as a non-mutation build.
    LLVMBasicBlockRef left_exit_block = LLVMGetInsertBlock(c->builder);

    LLVMBasicBlockRef right_block = codegen_block(c, "sc_right");
    LLVMBasicBlockRef post_block = codegen_block(c, "sc_post");

    if(is_and)
      LLVMBuildCondBr(c->builder, l_value, right_block, post_block);
    else
      LLVMBuildCondBr(c->builder, l_value, post_block, right_block);

    LLVMPositionBuilderAtEnd(c->builder, right_block);
    LLVMValueRef r_value = gen_bool_operand(c, call, right, true, bool_type);
    ast_free_unattached(bool_type);

    if(r_value == NULL)
      return NULL;

    if(r_value == GEN_NOVALUE)
    {
      LLVMPositionBuilderAtEnd(c->builder, post_block);
      return l_value;
    }

    LLVMBasicBlockRef right_exit_block = LLVMGetInsertBlock(c->builder);
    LLVMBuildBr(c->builder, post_block);

    LLVMPositionBuilderAtEnd(c->builder, post_block);
    LLVMValueRef phi = LLVMBuildPhi(c->builder, c->i1, "");

    LLVMAddIncoming(phi, &l_value, &left_exit_block, 1);
    LLVMAddIncoming(phi, &r_value, &right_exit_block, 1);

    if(LLVMIsAConstantInt(r_value))
    {
      if(is_and)
      {
        if(is_always_false(r_value))
          return r_value;
      } else {
        if(is_always_true(r_value))
          return r_value;
      }

      return l_value;
    }

    return phi;
  }

  // BOR enabled. Generate the right side in sc_right so both operands
  // are available, then decide whether the mutant fires based on LLVM
  // constness of the result without CR.
  LLVMBasicBlockRef left_exit = LLVMGetInsertBlock(c->builder);
  LLVMBasicBlockRef sc_right = codegen_block(c, "sc_right");
  LLVMBasicBlockRef sc_post = codegen_block(c, "sc_post");

  // Don't write left_exit's terminator yet — it depends on fire.
  LLVMPositionBuilderAtEnd(c->builder, sc_right);
  LLVMValueRef r_value = gen_bool_operand(c, call, right, true, bool_type);
  ast_free_unattached(bool_type);

  if(r_value == NULL)
    return NULL;

  if(r_value == GEN_NOVALUE)
  {
    LLVMPositionBuilderAtEnd(c->builder, left_exit);

    if(LLVMIsAConstantInt(l_value) != NULL)
    {
      LLVMBuildBr(c->builder, sc_right);
      LLVMDeleteBasicBlock(sc_post);
      return GEN_NOVALUE;
    }

    if(is_and)
      LLVMBuildCondBr(c->builder, l_value, sc_right, sc_post);
    else
      LLVMBuildCondBr(c->builder, l_value, sc_post, sc_right);

    LLVMPositionBuilderAtEnd(c->builder, sc_post);
    return l_value;
  }

  LLVMBasicBlockRef right_exit = LLVMGetInsertBlock(c->builder);
  LLVMBuildBr(c->builder, sc_post);

  // Constness of operand shadows tells us whether the unmutated result
  // is a compile-time constant. A Bool that is LLVM-constant has no
  // shadow (Bool literals aren't CR targets and Pony can't type a
  // comparison of two literals), so LLVM constness is the right test.
  pony_assert(LLVMIsConstant(l_value)
    || (mutate_shadow_get(c, l_value) == NULL));
  pony_assert(LLVMIsConstant(r_value)
    || (mutate_shadow_get(c, r_value) == NULL));

  bool l_const = LLVMIsAConstantInt(l_value) != NULL;
  bool r_const = LLVMIsAConstantInt(r_value) != NULL;

  // The unmutated result is constant when:
  // - left decides (handled above, already returned)
  // - left non-deciding const + right const
  // - left non-const + right is a deciding const
  bool r_decides = false;
  if(r_const)
  {
    if(is_and)
      r_decides = is_always_false(r_value);
    else
      r_decides = is_always_true(r_value);
  }

  bool fire = !((l_const && r_const) || (!l_const && r_decides));

  // Write left_exit's terminator.
  LLVMPositionBuilderAtEnd(c->builder, left_exit);

  if(l_const && !fire)
  {
    // Non-deciding constant, not firing: fall through to the right side.
    LLVMBuildBr(c->builder, sc_right);
    LLVMPositionBuilderAtEnd(c->builder, sc_post);
    return r_value;
  }

  if(fire)
  {
    codegen_debugloc(c, mutate_ast);
    LLVMValueRef cond = mutate_sc_flip(c, mutate_ast, is_and, l_value);

    if(is_and)
      LLVMBuildCondBr(c->builder, cond, sc_right, sc_post);
    else
      LLVMBuildCondBr(c->builder, cond, sc_post, sc_right);
  } else {
    // Not firing, left non-constant: branch on l_value as main does.
    if(is_and)
      LLVMBuildCondBr(c->builder, l_value, sc_right, sc_post);
    else
      LLVMBuildCondBr(c->builder, l_value, sc_post, sc_right);
  }

  LLVMPositionBuilderAtEnd(c->builder, sc_post);
  LLVMValueRef phi = LLVMBuildPhi(c->builder, c->i1, "");

  LLVMAddIncoming(phi, &l_value, &left_exit, 1);
  LLVMAddIncoming(phi, &r_value, &right_exit, 1);

  if(fire)
    return phi;

  // Not firing: keep main's constant-right tail.
  if(LLVMIsAConstantInt(r_value))
  {
    if(is_and)
    {
      if(is_always_false(r_value))
        return r_value;
    } else {
      if(is_always_true(r_value))
        return r_value;
    }

    return l_value;
  }

  return phi;
}

static LLVMValueRef assign_local(compile_t* c, LLVMValueRef l_value,
  LLVMValueRef r_value, ast_t* l_type, ast_t* r_type, bool result_needed)
{
  reach_type_t* t = reach_type(c->reach, l_type, c->opt);
  compile_type_t* c_t = (compile_type_t*)t->c_type;
  LLVMValueRef result = GEN_NOTNEEDED;

  // An unassigned or consumed local has no previous value to load. The verify
  // pass rejects an assignment to one if the result is needed.
  if(result_needed)
  {
    result = LLVMBuildLoad2(c->builder, LLVMGetAllocatedType(l_value), l_value,
      "");
    result = gen_assign_cast(c, c_t->use_type, result, l_type);
  }

  // Cast the rvalue appropriately.
  r_value = gen_assign_cast(c, c_t->mem_type, r_value, r_type);

  if(r_value == NULL)
    return NULL;

  // Store to the local.
  LLVMBuildStore(c->builder, r_value, l_value);

  return result;
}

// Whether `ast` is the object that the current method constructs, or an object
// embedded in it. A constructor only runs on memory that the runtime just
// allocated: an object of its own, or an embed field of an object that is being
// constructed.
static bool is_object_in_construction(compile_t* c, ast_t* ast)
{
  while(ast_id(ast) == TK_EMBEDREF)
    ast = ast_child(ast);

  // A nested block has a frame of its own, without the method.
  reach_method_t* m = c->frame->function->reach_method;

  return (ast_id(ast) == TK_THIS) && (m != NULL) &&
    (ast_id(m->fun->ast) == TK_NEW);
}

// The field or element is stored as `t`, whose type in the AST is `stored`.
static LLVMValueRef assign_field(compile_t* c, LLVMValueRef l_value,
  LLVMValueRef r_value, ast_t* l_type, reach_type_t* t, ast_t* stored,
  ast_t* r_type, bool owner_has_finaliser, bool native_storage)
{
  reach_type_t* l_t = reach_type(c->reach, l_type, c->opt);
  pony_assert((t != NULL) && (l_t != NULL));
  compile_type_t* c_t = (compile_type_t*)t->c_type;

  LLVMValueRef result = LLVMBuildLoad2(c->builder, c_t->mem_type, l_value, "");

  // Cast the rvalue appropriately.
  r_value = gen_assign_cast(c, c_t->mem_type, r_value, r_type);

  if(r_value == NULL)
    return NULL;

  // A struct can be in memory that Pony did not allocate, such as a foreign
  // function's memory. That function can use the struct after the actor drops
  // its reference, and the collector can't see that use, so a store there
  // stops collection during behaviors. A null needs no check: it refers to
  // nothing that the collector could free.
  if(native_storage && !LLVMIsNull(r_value))
    gengc_native_store(c, c_t->mem_type, l_value);

  LLVMValueRef store = LLVMBuildStore(c->builder, r_value, l_value);

  if(owner_has_finaliser)
    LLVMSetVolatile(store, true);

  return gen_assign_cast(c, ((compile_type_t*)l_t->c_type)->use_type, result,
    stored);
}

static bool tuple_lhs_has_non_readable(ast_t* ast)
{
  switch(ast_id(ast))
  {
    case TK_SEQ:
    case TK_TUPLE:
    {
      for(ast_t* child = ast_child(ast); child != NULL;
        child = ast_sibling(child))
      {
        if(tuple_lhs_has_non_readable(child))
          return true;
      }

      return false;
    }

    case TK_DONTCARE:
    case TK_DONTCAREREF:
    case TK_LET:
    case TK_VAR:
    case TK_EMBEDREF:
      return true;

    default:
      return false;
  }
}

static LLVMValueRef assign_tuple(compile_t* c, ast_t* left, ast_t* r_type,
  LLVMValueRef r_value, LLVMTypeRef result_type)
{
  pony_assert(ast_id(r_type) == TK_TUPLETYPE);

  LLVMValueRef tuple = (result_type != NULL) ? LLVMGetUndef(result_type) :
    GEN_NOTNEEDED;
  deferred_reification_t* reify = c->frame->reify;

  // Update each target left-to-right in one pass so receivers run once and
  // repeated targets return the prior write instead of a duplicate.
  // verify/shortcircuit.c (sc_walk_assign_lhs) and verify/consumed_field.c
  // (check_callee_targets) rely on this left-to-right order; diverging breaks
  // consume and definite-assignment tracking.
  ast_t* child = ast_child(left);
  ast_t* rtype_child = ast_child(r_type);
  unsigned int i = 0;

  while(child != NULL)
  {
    ast_t* expr = NULL;

    switch(ast_id(child))
    {
      case TK_SEQ:
        // The actual tuple expression is inside a sequence node.
        expr = ast_child(child);
        break;

      case TK_LET:
      case TK_VAR:
      case TK_TUPLE:
        expr = child;
        break;

      case TK_DONTCARE:
      case TK_DONTCAREREF:
        // Ignore this element.
        break;

      default:
        pony_assert(0);
    }

    if(expr != NULL)
    {
      // Extract the tuple value.
      LLVMValueRef rvalue_child = LLVMBuildExtractValue(c->builder, r_value, i,
        "");

      // Recurse, assigning pairwise.
      LLVMValueRef old_val = assign_rvalue(c, expr, rtype_child, rvalue_child,
        result_type != NULL);

      if((old_val == NULL) || (old_val == GEN_NOVALUE))
        return old_val;

      if(result_type != NULL)
      {
        pony_assert((old_val != GEN_NOVALUE) && (old_val != GEN_NOTNEEDED));

        ast_t* child_type = deferred_reify(reify, ast_type(child), c->opt);
        LLVMTypeRef elem_type = LLVMStructGetTypeAtIndex(result_type, i);
        old_val = gen_assign_cast(c, elem_type, old_val, child_type);
        ast_free_unattached(child_type);

        if(old_val == NULL)
          return NULL;

        tuple = LLVMBuildInsertValue(c->builder, tuple, old_val, i, "");
      }
    }

    i++;
    child = ast_sibling(child);
    rtype_child = ast_sibling(rtype_child);
  }

  pony_assert(rtype_child == NULL);
  return tuple;
}

static LLVMValueRef assign_rvalue(compile_t* c, ast_t* left, ast_t* r_type,
  LLVMValueRef r_value, bool result_needed)
{
  deferred_reification_t* reify = c->frame->reify;

  switch(ast_id(left))
  {
    case TK_SEQ:
      // The actual expression is inside a sequence node.
      while(ast_id(left) == TK_SEQ)
      {
        pony_assert(ast_childcount(left) == 1);
        left = ast_child(left);
      }
      return assign_rvalue(c, left, r_type, r_value, result_needed);

    case TK_VAR:
    case TK_LET:
    {
      // Generate the locals.
      if(gen_localdecl(c, left) == NULL)
        return NULL;

      return assign_rvalue(c, ast_child(left), r_type, r_value, result_needed);
    }

    case TK_MATCH_CAPTURE:
      // The alloca has already been generated.
      return assign_rvalue(c, ast_child(left), r_type, r_value, result_needed);

    case TK_FVARREF:
    case TK_FLETREF:
    {
      // The result is the previous value of the field.
      reach_field_t* field;
      LLVMValueRef l_value = gen_fieldptr(c, left, &field);

      if((l_value == NULL) || (l_value == GEN_NOVALUE))
        return l_value;

      ast_t* p_type = deferred_reify(reify, ast_type(ast_child(left)), c->opt);
      ast_t* l_type = deferred_reify(reify, ast_type(left), c->opt);

      reach_type_t* p_t = reach_type(c->reach, p_type, c->opt);
      bool has_finaliser = (p_t != NULL) &&
        (((compile_type_t*)p_t->c_type)->final_fn != NULL);

      bool native_storage = (p_t != NULL) && (p_t->underlying == TK_STRUCT) &&
        !is_object_in_construction(c, ast_child(left));

      LLVMValueRef ret = assign_field(c, l_value, r_value, l_type,
        field->type, field->ast, r_type, has_finaliser, native_storage);

      ast_free_unattached(p_type);
      ast_free_unattached(l_type);
      return ret;
    }

    case TK_TUPLEELEMREF:
    {
      // The result is the previous value of the tuple element.
      LLVMValueRef l_value = gen_tupleelemptr(c, left);

      if((l_value == NULL) || (l_value == GEN_NOVALUE))
        return l_value;

      ast_t* p_type = deferred_reify(reify, ast_type(ast_child(left)), c->opt);
      ast_t* l_type = deferred_reify(reify, ast_type(left), c->opt);

      LLVMValueRef r = assign_field(c, l_value, r_value, l_type,
        reach_type(c->reach, l_type, c->opt), l_type, r_type, false, false);

      ast_free_unattached(p_type);
      ast_free_unattached(l_type);
      return r;
    }

    case TK_EMBEDREF:
    {
      // Do nothing. The embed field was already passed as the receiver.
      // But we can't return GEN_NOVALUE - that's reserved only for branches
      // that "jump away". So we just return the r_value we were given.
      // The type system ensures that nobody will be able to use this value.
      return r_value;
    }

    case TK_VARREF:
    {
      const char* name = ast_name(ast_child(left));
      ast_t* decl = (ast_t*)ast_data(left);

      // A start would end the previous value, which the result still needs. The
      // local can be marked as not alive here only because of a `consume` on
      // another path.
      if(result_needed)
        codegen_local_lifetime_resume(c, name, decl);
      else
        codegen_local_lifetime_start(c, name, decl);

      LLVMValueRef l_value = codegen_getlocal(c, name, decl);
      pony_assert(l_value != NULL);

      ast_t* l_type = deferred_reify(reify, ast_type(left), c->opt);

      LLVMValueRef ret = assign_local(c, l_value, r_value, l_type, r_type,
        result_needed);

      ast_free_unattached(l_type);
      return ret;
    }

    case TK_DONTCARE:
    case TK_DONTCAREREF:
    case TK_MATCH_DONTCARE:
    {
      // Do nothing.
      // But we can't return GEN_NOVALUE - that's reserved only for branches
      // that "jump away". So we just return the r_value we were given.
      // The type system ensures that nobody will be able to use this value.
      return r_value;
    }

    case TK_TUPLE:
    {
      LLVMTypeRef result_type = NULL;

      if(result_needed && !tuple_lhs_has_non_readable(left))
      {
        ast_t* left_type = deferred_reify(reify, ast_type(left), c->opt);

        if(!contains_dontcare(left_type))
        {
          reach_type_t* l_t = reach_type(c->reach, left_type, c->opt);
          pony_assert(l_t != NULL);
          compile_type_t* c_lt = (compile_type_t*)l_t->c_type;
          result_type = c_lt->primitive;
          pony_assert(result_type != NULL);
        }

        ast_free_unattached(left_type);
      }

      ast_t* unfolded_r = NULL;

      if(ast_id(r_type) == TK_TYPEALIASREF)
      {
        unfolded_r = typealias_unfold(r_type);

        if(unfolded_r != NULL)
          r_type = unfolded_r;
      }

      LLVMValueRef result;

      if(ast_id(r_type) == TK_UNIONTYPE)
      {
        reach_type_t* t = reach_type(c->reach, r_type, c->opt);
        pony_assert(t != NULL);

        LLVMValueRef r_desc = gentagged_fetch_desc_or_heap(c, r_value, t,
          "op");

        LLVMValueRef r_typeid = gendesc_typeid(c, r_desc);

        LLVMBasicBlockRef unreachable_block =
          codegen_block(c, "destructure_unreachable");
        LLVMBasicBlockRef post_block =
          codegen_block(c, "destructure_post");
        LLVMValueRef type_switch = LLVMBuildSwitch(c->builder, r_typeid,
          unreachable_block, 0);

        LLVMValueRef phi = NULL;

        if(result_type != NULL)
        {
          LLVMPositionBuilderAtEnd(c->builder, post_block);
          phi = LLVMBuildPhi(c->builder, result_type, "");
        }

        codegen_local_lifetime_state_t lifetime_state;
        codegen_local_lifetime_save(c, &lifetime_state);
        bool saved_early_term = c->frame->early_termination;
        bool first_variant = true;
        bool any_fallthrough = false;
        bool any_jumped = false;

        reach_type_t* sub;
        size_t si = HASHMAP_BEGIN;

        while((sub = reach_type_cache_next(&t->subtypes, &si)) != NULL)
        {
          if(sub->underlying != TK_TUPLETYPE)
            continue;

          if(!first_variant)
          {
            codegen_local_lifetime_restore(c, &lifetime_state);
            c->frame->early_termination = saved_early_term;
          }

          first_variant = false;

          LLVMBasicBlockRef sub_block =
            codegen_block(c, "destructure_variant");
          LLVMAddCase(type_switch,
            LLVMConstInt(c->i32, sub->type_id, false), sub_block);
          LLVMPositionBuilderAtEnd(c->builder, sub_block);

          LLVMValueRef r_unbox = gen_unbox(c, sub->ast_cap, r_value);
          LLVMValueRef sub_result = assign_tuple(c, left, sub->ast_cap,
            r_unbox, result_type);

          if(sub_result == NULL)
          {
            codegen_local_lifetime_free(&lifetime_state);

            if(unfolded_r != NULL)
              ast_free_unattached(unfolded_r);

            return NULL;
          }

          if(sub_result == GEN_NOVALUE)
          {
            any_jumped = true;
            continue;
          }

          any_fallthrough = true;

          // Capture the current block after assign_tuple because it may split
          // control flow (e.g. receiver control flow, unboxing, or nested
          // union destructuring).
          LLVMBasicBlockRef exit_block = LLVMGetInsertBlock(c->builder);
          LLVMBuildBr(c->builder, post_block);

          if(phi != NULL)
          {
            pony_assert((sub_result != GEN_NOVALUE) &&
              (sub_result != GEN_NOTNEEDED));
            LLVMAddIncoming(phi, &sub_result, &exit_block, 1);
          }
        }

        codegen_local_lifetime_free(&lifetime_state);

        if(any_fallthrough)
          c->frame->early_termination = saved_early_term;

        LLVMMoveBasicBlockAfter(unreachable_block,
          LLVMGetInsertBlock(c->builder));
        LLVMPositionBuilderAtEnd(c->builder, unreachable_block);
        LLVMBuildUnreachable(c->builder);

        if(!any_fallthrough && any_jumped)
        {
          if(phi != NULL)
            LLVMInstructionEraseFromParent(phi);

          LLVMDeleteBasicBlock(post_block);
          result = GEN_NOVALUE;
        }
        else
        {
          LLVMMoveBasicBlockAfter(post_block, unreachable_block);
          LLVMPositionBuilderAtEnd(c->builder, post_block);

          if(phi != NULL)
          {
            if(LLVMCountIncoming(phi) == 0)
            {
              LLVMInstructionEraseFromParent(phi);
              result = LLVMGetUndef(result_type);
            }
            else
            {
              result = phi;
            }
          }
          else
          {
            result = GEN_NOTNEEDED;
          }
        }
      }
      else
      {
        result = assign_tuple(c, left, r_type, r_value, result_type);
      }

      if(unfolded_r != NULL)
        ast_free_unattached(unfolded_r);

      return result;
    }

    case TK_ID:
    {
      // We have recursed here from a VAR, LET or MATCH_CAPTURE.
      const char* name = ast_name(left);
      ast_t* decl = ast_parent(left);
      codegen_local_lifetime_start(c, name, decl);
      LLVMValueRef l_value = codegen_getlocal(c, name, decl);
      pony_assert(l_value != NULL);

      ast_t* l_type = deferred_reify(reify, ast_type(ast_parent(left)), c->opt);

      LLVMValueRef ret = assign_local(c, l_value, r_value, l_type, r_type,
        result_needed);

      ast_free_unattached(l_type);
      return ret;
    }

    default: {}
  }

  pony_assert(0);
  return NULL;
}

static LLVMValueRef make_unsafe_fadd(LLVMBuilderRef builder, LLVMValueRef left,
  LLVMValueRef right, const char *name)
{
  LLVMValueRef result = LLVMBuildFAdd(builder, left, right, name);
  if(LLVMIsAInstruction(result))
    LLVMSetUnsafeAlgebra(result);
  return result;
}

static LLVMValueRef make_unsafe_fsub(LLVMBuilderRef builder, LLVMValueRef left,
  LLVMValueRef right, const char *name)
{
  LLVMValueRef result = LLVMBuildFSub(builder, left, right, name);
  if(LLVMIsAInstruction(result))
    LLVMSetUnsafeAlgebra(result);
  return result;
}

static LLVMValueRef make_unsafe_fmul(LLVMBuilderRef builder, LLVMValueRef left,
  LLVMValueRef right, const char *name)
{
  LLVMValueRef result = LLVMBuildFMul(builder, left, right, name);
  if(LLVMIsAInstruction(result))
    LLVMSetUnsafeAlgebra(result);
  return result;
}

static LLVMValueRef make_unsafe_fdiv(LLVMBuilderRef builder, LLVMValueRef left,
  LLVMValueRef right, const char *name)
{
  LLVMValueRef result = LLVMBuildFDiv(builder, left, right, name);
  if(LLVMIsAInstruction(result))
    LLVMSetUnsafeAlgebra(result);
  return result;
}

static LLVMValueRef make_unsafe_frem(LLVMBuilderRef builder, LLVMValueRef left,
  LLVMValueRef right, const char *name)
{
  LLVMValueRef result = LLVMBuildFRem(builder, left, right, name);
  if(LLVMIsAInstruction(result))
    LLVMSetUnsafeAlgebra(result);
  return result;
}

static LLVMValueRef make_unsafe_fneg(LLVMBuilderRef builder, LLVMValueRef op,
  const char *name)
{
  LLVMValueRef result = LLVMBuildFNeg(builder, op, name);
  if(LLVMIsAInstruction(result))
    LLVMSetUnsafeAlgebra(result);
  return result;
}

static bool left_is_signed(compile_t* c, ast_t* left)
{
  ast_t* type = deferred_reify(c->frame->reify, ast_type(left), c->opt);
  bool sign = is_signed(type);
  ast_free_unattached(type);
  return sign;
}

LLVMValueRef gen_add(compile_t* c, ast_t* call, ast_t* left, ast_t* right,
  bool safe, bool left_first)
{
  if(c->opt->mutate && (c->frame->mutate_ast != NULL)
      && mutate_site_enabled(c, "aor", c->frame->mutate_ast))
  {
    if(safe)
    {
      mutate_variant_t variants[] = {
        {LLVMBuildFSub, LLVMBuildSub, "sub", NULL},
        {LLVMBuildFMul, LLVMBuildMul, "mul", NULL}
      };
      return mutate_binop(c, c->frame->mutate_ast, left, right, left_first,
        LLVMBuildFAdd, LLVMBuildAdd, "add", "aor",
        variants, sizeof(variants) / sizeof(variants[0]));
    }

    bool sign = left_is_signed(c, left);
    mutate_variant_t variants[] = {
      {make_unsafe_fsub,
        sign ? LLVMBuildNSWSub : LLVMBuildNUWSub, "sub", NULL},
      {make_unsafe_fmul,
        sign ? LLVMBuildNSWMul : LLVMBuildNUWMul, "mul", NULL}
    };
    return mutate_binop(c, c->frame->mutate_ast, left, right, left_first,
      make_unsafe_fadd, sign ? LLVMBuildNSWAdd : LLVMBuildNUWAdd,
      "add", "aor", variants, sizeof(variants) / sizeof(variants[0]));
  }

  if(safe)
    return make_binop(c, call, left, right, left_first,
      LLVMBuildFAdd, LLVMBuildAdd);

  bool sign = left_is_signed(c, left);

  return make_binop(c, call, left, right, left_first, make_unsafe_fadd,
    sign ? LLVMBuildNSWAdd : LLVMBuildNUWAdd);
}

LLVMValueRef gen_sub(compile_t* c, ast_t* call, ast_t* left, ast_t* right,
  bool safe, bool left_first)
{
  if(c->opt->mutate && (c->frame->mutate_ast != NULL)
      && mutate_site_enabled(c, "aor", c->frame->mutate_ast))
  {
    if(safe)
    {
      mutate_variant_t variants[] = {
        {LLVMBuildFAdd, LLVMBuildAdd, "add", NULL},
        {LLVMBuildFMul, LLVMBuildMul, "mul", NULL}
      };
      return mutate_binop(c, c->frame->mutate_ast, left, right, left_first,
        LLVMBuildFSub, LLVMBuildSub, "sub", "aor",
        variants, sizeof(variants) / sizeof(variants[0]));
    }

    bool sign = left_is_signed(c, left);
    mutate_variant_t variants[] = {
      {make_unsafe_fadd,
        sign ? LLVMBuildNSWAdd : LLVMBuildNUWAdd, "add", NULL},
      {make_unsafe_fmul,
        sign ? LLVMBuildNSWMul : LLVMBuildNUWMul, "mul", NULL}
    };
    return mutate_binop(c, c->frame->mutate_ast, left, right, left_first,
      make_unsafe_fsub, sign ? LLVMBuildNSWSub : LLVMBuildNUWSub,
      "sub", "aor", variants, sizeof(variants) / sizeof(variants[0]));
  }

  if(safe)
    return make_binop(c, call, left, right, left_first,
      LLVMBuildFSub, LLVMBuildSub);

  bool sign = left_is_signed(c, left);

  return make_binop(c, call, left, right, left_first, make_unsafe_fsub,
    sign ? LLVMBuildNSWSub : LLVMBuildNUWSub);
}

LLVMValueRef gen_mul(compile_t* c, ast_t* call, ast_t* left, ast_t* right,
  bool safe, bool left_first)
{
  if(c->opt->mutate && (c->frame->mutate_ast != NULL)
      && mutate_site_enabled(c, "aor", c->frame->mutate_ast))
  {
    if(safe)
    {
      mutate_variant_t variants[] = {
        {LLVMBuildFAdd, LLVMBuildAdd, "add", NULL},
        {LLVMBuildFSub, LLVMBuildSub, "sub", NULL}
      };
      return mutate_binop(c, c->frame->mutate_ast, left, right, left_first,
        LLVMBuildFMul, LLVMBuildMul, "mul", "aor",
        variants, sizeof(variants) / sizeof(variants[0]));
    }

    bool sign = left_is_signed(c, left);
    mutate_variant_t variants[] = {
      {make_unsafe_fadd,
        sign ? LLVMBuildNSWAdd : LLVMBuildNUWAdd, "add", NULL},
      {make_unsafe_fsub,
        sign ? LLVMBuildNSWSub : LLVMBuildNUWSub, "sub", NULL}
    };
    return mutate_binop(c, c->frame->mutate_ast, left, right, left_first,
      make_unsafe_fmul, sign ? LLVMBuildNSWMul : LLVMBuildNUWMul,
      "mul", "aor", variants, sizeof(variants) / sizeof(variants[0]));
  }

  if(safe)
    return make_binop(c, call, left, right, left_first,
      LLVMBuildFMul, LLVMBuildMul);

  bool sign = left_is_signed(c, left);

  return make_binop(c, call, left, right, left_first, make_unsafe_fmul,
    sign ? LLVMBuildNSWMul : LLVMBuildNUWMul);
}

static bool divrem_amr_enabled(compile_t* c, ast_t* left)
{
  if(!mutate_site_enabled(c, "amr", c->frame->mutate_ast))
    return false;

  ast_t* type = deferred_reify(c->frame->reify, ast_type(left), c->opt);
  bool integer = is_integer(type);
  ast_free_unattached(type);
  return integer;
}

LLVMValueRef gen_div(compile_t* c, ast_t* call, ast_t* left, ast_t* right,
  bool safe, bool left_first)
{
  if(c->opt->mutate && (c->frame->mutate_ast != NULL))
  {
    bool do_aor = mutate_site_enabled(c, "aor", c->frame->mutate_ast);
    bool do_amr = divrem_amr_enabled(c, left);

    if(do_aor || do_amr)
    {
      mutate_divrem_variant_t variants[2];
      size_t count = 0;

      if(do_aor)
      {
        variants[count++] = (mutate_divrem_variant_t)
          {safe ? LLVMBuildFRem : make_unsafe_frem,
            LLVMBuildURem, LLVMBuildSRem, false, -1, "rem", NULL};
      }
      if(do_amr)
      {
        variants[count++] = (mutate_divrem_variant_t)
          {NULL, LLVMBuildUDiv, LLVMBuildSDiv, true, !safe,
            safe ? "div_unsafe" : "div_wrapping", "amr"};
      }

      return mutate_divrem(c, c->frame->mutate_ast, left, right, left_first,
        safe ? LLVMBuildFDiv : make_unsafe_fdiv,
        LLVMBuildUDiv, LLVMBuildSDiv, safe, true,
        "div", "aor", variants, count);
    }
  }

  return make_divrem(c, call, left, right, left_first,
    safe ? LLVMBuildFDiv : make_unsafe_fdiv, LLVMBuildUDiv, LLVMBuildSDiv,
    safe, true);
}

LLVMValueRef gen_rem(compile_t* c, ast_t* call, ast_t* left, ast_t* right,
  bool safe, bool left_first)
{
  if(c->opt->mutate && (c->frame->mutate_ast != NULL))
  {
    bool do_aor = mutate_site_enabled(c, "aor", c->frame->mutate_ast);
    bool do_amr = divrem_amr_enabled(c, left);

    if(do_aor || do_amr)
    {
      mutate_divrem_variant_t variants[2];
      size_t count = 0;

      if(do_aor)
      {
        variants[count++] = (mutate_divrem_variant_t)
          {safe ? LLVMBuildFDiv : make_unsafe_fdiv,
            LLVMBuildUDiv, LLVMBuildSDiv, true, -1, "div", NULL};
      }
      if(do_amr)
      {
        variants[count++] = (mutate_divrem_variant_t)
          {NULL, LLVMBuildURem, LLVMBuildSRem, false, !safe,
            safe ? "rem_unsafe" : "rem_wrapping", "amr"};
      }

      return mutate_divrem(c, c->frame->mutate_ast, left, right, left_first,
        safe ? LLVMBuildFRem : make_unsafe_frem,
        LLVMBuildURem, LLVMBuildSRem, safe, false,
        "rem", "aor", variants, count);
    }
  }

  return make_divrem(c, call, left, right, left_first,
    safe ? LLVMBuildFRem : make_unsafe_frem, LLVMBuildURem, LLVMBuildSRem,
    safe, false);
}

LLVMValueRef gen_neg(compile_t* c, ast_t* ast, bool safe)
{
  ast_t* mutate_ast = c->frame->mutate_ast;
  LLVMValueRef value = gen_expr(c, ast);

  if((value == NULL) || (value == GEN_NOVALUE))
    return value;

  LLVMValueRef neg_result;

  if(LLVMIsAConstantFP(value))
    neg_result = LLVMBuildFNeg(c->builder, value, "");
  else if(LLVMIsAConstantInt(value))
    neg_result = LLVMConstNeg(value);
  else if(is_fp(value))
    neg_result = (safe ? LLVMBuildFNeg : make_unsafe_fneg)(
      c->builder, value, "");
  else if(safe)
    neg_result = LLVMBuildNeg(c->builder, value, "");
  else
  {
    ast_t* type = deferred_reify(c->frame->reify, ast_type(ast), c->opt);
    bool sign = is_signed(type);
    ast_free_unattached(type);

    neg_result = LLVMBuildNeg(c->builder, value, "");
    if(sign)
      LLVMSetNoSignedWrap(neg_result);
    else
      LLVMSetNoUnsignedWrap(neg_result);
  }

  if(c->opt->mutate && (mutate_ast != NULL))
  {
    if(mutate_site_enabled(c, "uoi", mutate_ast))
    {
      mutate_unary_variant_t variants[] = {
        {NULL, NULL, "identity", NULL}
      };
      neg_result = mutate_unary(c, mutate_ast, value, neg_result,
        "neg", "uoi", variants, sizeof(variants) / sizeof(variants[0]));
    }

    neg_result = mutate_cr_unary(c, mutate_ast, ast, value, neg_result,
      safe ? LLVMBuildFNeg : make_unsafe_fneg, LLVMBuildNeg);
  }

  if(c->opt->mutate)
  {
    LLVMValueRef v_shadow = mutate_shadow_get(c, value);
    if(v_shadow != NULL)
    {
      LLVMValueRef shadow;
      if(is_fp(value))
        shadow = LLVMBuildFNeg(c->builder, v_shadow, "");
      else
        shadow = LLVMConstNeg(v_shadow);
      if(LLVMIsConstant(shadow))
        mutate_shadow_set(c, neg_result, shadow);
    }
  }

  return neg_result;
}

LLVMValueRef gen_shl(compile_t* c, ast_t* call, ast_t* left, ast_t* right,
  bool safe, bool left_first)
{
  ast_t* mutate_ast = c->frame->mutate_ast;
  ast_t* type = deferred_reify(c->frame->reify, ast_type(left), c->opt);
  bool sign = is_signed(type);
  ast_free_unattached(type);

  LLVMValueRef l_value;
  LLVMValueRef r_value;

  if(!gen_binop_operands(c, call, left, right, left_first, &l_value, &r_value))
    return l_value;

  LLVMTypeRef l_type = LLVMTypeOf(l_value);
  pony_assert(LLVMGetTypeKind(l_type) == LLVMIntegerTypeKind);
  unsigned width = LLVMGetIntTypeWidth(l_type);

  LLVMValueRef r_check = c->opt->mutate
    ? mutate_shadow_get(c, r_value) : r_value;
  if((r_check != NULL) && LLVMIsConstant(r_check))
  {
    LLVMTypeRef r_type = LLVMTypeOf(r_check);
    LLVMValueRef width_val = LLVMConstInt(r_type, width, false);
    LLVMValueRef too_wide = LLVMBuildICmp(c->builder, LLVMIntUGE,
      r_check, width_val, "");

    if(is_always_true(too_wide))
    {
      ast_error(c->opt->check.errors, right,
        "shift amount must be less than the type's width");
      return NULL;
    }
  }

  LLVMValueRef result;

  if(c->opt->mutate && (mutate_ast != NULL))
  {
    bool do_sor = mutate_site_enabled(c, "sor", mutate_ast);
    bool do_amr = mutate_site_enabled(c, "amr", mutate_ast);

    if((do_sor || do_amr)
        && ((mutate_shadow_get(c, l_value) == NULL)
            || (mutate_shadow_get(c, r_value) == NULL)))
    {
      result = mutate_shift(c, mutate_ast, l_value, r_value,
        true, sign, safe, width, do_sor, do_amr);

      result = mutate_cr_shift(c, mutate_ast, left, right,
        l_value, r_value, result, true, sign, safe, width);

      goto shl_shadow;
    }
  }

  if(LLVMIsConstant(r_value) && LLVMIsConstant(l_value))
  {
    result = LLVMBuildShl(c->builder, l_value, r_value, "");
  }
  else if(safe)
  {
    LLVMTypeRef r_type = LLVMTypeOf(r_value);
    LLVMValueRef clamp = LLVMConstInt(r_type, width - 1, false);
    LLVMValueRef cmp = LLVMBuildICmp(c->builder, LLVMIntULE, r_value, clamp,
      "");
    LLVMValueRef shift_amount =
      LLVMBuildSelect(c->builder, cmp, r_value, clamp, "");
    result = LLVMBuildShl(c->builder, l_value, shift_amount, "");
  }
  else
  {
    result = LLVMBuildShl(c->builder, l_value, r_value, "");
    if(sign)
      LLVMSetNoSignedWrap(result);
    else
      LLVMSetNoUnsignedWrap(result);
  }

  if(c->opt->mutate && (mutate_ast != NULL))
  {
    result = mutate_cr_shift(c, mutate_ast, left, right,
      l_value, r_value, result, true, sign, safe, width);
  }

shl_shadow:
  if(c->opt->mutate)
  {
    LLVMValueRef l_shadow = mutate_shadow_get(c, l_value);
    LLVMValueRef r_shadow = mutate_shadow_get(c, r_value);
    if((l_shadow != NULL) && (r_shadow != NULL))
    {
      LLVMValueRef shadow = LLVMBuildShl(c->builder, l_shadow, r_shadow, "");
      if(LLVMIsConstant(shadow))
        mutate_shadow_set(c, result, shadow);
    }
  }

  return result;
}

LLVMValueRef gen_shr(compile_t* c, ast_t* call, ast_t* left, ast_t* right,
  bool safe, bool left_first)
{
  ast_t* mutate_ast = c->frame->mutate_ast;
  ast_t* type = deferred_reify(c->frame->reify, ast_type(left), c->opt);
  bool sign = is_signed(type);
  ast_free_unattached(type);

  LLVMValueRef l_value;
  LLVMValueRef r_value;

  if(!gen_binop_operands(c, call, left, right, left_first, &l_value, &r_value))
    return l_value;

  LLVMTypeRef l_type = LLVMTypeOf(l_value);
  pony_assert(LLVMGetTypeKind(l_type) == LLVMIntegerTypeKind);
  unsigned width = LLVMGetIntTypeWidth(l_type);

  LLVMValueRef r_check = c->opt->mutate
    ? mutate_shadow_get(c, r_value) : r_value;
  if((r_check != NULL) && LLVMIsConstant(r_check))
  {
    LLVMTypeRef r_type = LLVMTypeOf(r_check);
    LLVMValueRef width_val = LLVMConstInt(r_type, width, false);
    LLVMValueRef too_wide = LLVMBuildICmp(c->builder, LLVMIntUGE,
      r_check, width_val, "");

    if(is_always_true(too_wide))
    {
      ast_error(c->opt->check.errors, right,
        "shift amount must be less than the type's width");
      return NULL;
    }
  }

  LLVMValueRef result;

  if(c->opt->mutate && (mutate_ast != NULL))
  {
    bool do_sor = mutate_site_enabled(c, "sor", mutate_ast);
    bool do_amr = mutate_site_enabled(c, "amr", mutate_ast);

    if((do_sor || do_amr)
        && ((mutate_shadow_get(c, l_value) == NULL)
            || (mutate_shadow_get(c, r_value) == NULL)))
    {
      result = mutate_shift(c, mutate_ast, l_value, r_value,
        false, sign, safe, width, do_sor, do_amr);

      result = mutate_cr_shift(c, mutate_ast, left, right,
        l_value, r_value, result, false, sign, safe, width);

      goto shr_shadow;
    }
  }

  if(LLVMIsConstant(r_value) && LLVMIsConstant(l_value))
  {
    if(sign)
      result = LLVMBuildAShr(c->builder, l_value, r_value, "");
    else
      result = LLVMBuildLShr(c->builder, l_value, r_value, "");
  }
  else if(safe)
  {
    LLVMTypeRef r_type = LLVMTypeOf(r_value);
    LLVMValueRef clamp = LLVMConstInt(r_type, width - 1, false);
    LLVMValueRef cmp = LLVMBuildICmp(c->builder, LLVMIntULE, r_value, clamp,
      "");
    LLVMValueRef shift_amount =
      LLVMBuildSelect(c->builder, cmp, r_value, clamp, "");

    if(sign)
      result = LLVMBuildAShr(c->builder, l_value, shift_amount, "");
    else
      result = LLVMBuildLShr(c->builder, l_value, shift_amount, "");
  }
  else
  {
    if(sign)
      result = LLVMBuildAShr(c->builder, l_value, r_value, "");
    else
      result = LLVMBuildLShr(c->builder, l_value, r_value, "");
    LLVMSetIsExact(result);
  }

  if(c->opt->mutate && (mutate_ast != NULL))
  {
    result = mutate_cr_shift(c, mutate_ast, left, right,
      l_value, r_value, result, false, sign, safe, width);
  }

shr_shadow:
  if(c->opt->mutate)
  {
    LLVMValueRef l_shadow = mutate_shadow_get(c, l_value);
    LLVMValueRef r_shadow = mutate_shadow_get(c, r_value);
    if((l_shadow != NULL) && (r_shadow != NULL))
    {
      LLVMValueRef shadow;
      if(sign)
        shadow = LLVMBuildAShr(c->builder, l_shadow, r_shadow, "");
      else
        shadow = LLVMBuildLShr(c->builder, l_shadow, r_shadow, "");
      if(LLVMIsConstant(shadow))
        mutate_shadow_set(c, result, shadow);
    }
  }

  return result;
}

LLVMValueRef gen_and_sc(compile_t* c, ast_t* call, ast_t* left, ast_t* right)
{
  return make_short_circuit_i1(c, call, left, right, true);
}

LLVMValueRef gen_or_sc(compile_t* c, ast_t* call, ast_t* left, ast_t* right)
{
  return make_short_circuit_i1(c, call, left, right, false);
}

LLVMValueRef gen_and(compile_t* c, ast_t* call, ast_t* left, ast_t* right,
  bool left_first)
{
  if(c->opt->mutate && (c->frame->mutate_ast != NULL)
      && mutate_site_enabled(c, "bor", c->frame->mutate_ast))
  {
    mutate_variant_t variants[] = {
      {LLVMBuildOr, LLVMBuildOr, "or", NULL},
      {LLVMBuildXor, LLVMBuildXor, "xor", NULL}
    };
    return mutate_binop(c, c->frame->mutate_ast, left, right, left_first,
      LLVMBuildAnd, LLVMBuildAnd, "and", "bor",
      variants, sizeof(variants) / sizeof(variants[0]));
  }

  ast_t* mutate_ast = c->frame->mutate_ast;
  LLVMValueRef l_value;
  LLVMValueRef r_value;

  if(!gen_binop_operands(c, call, left, right, left_first, &l_value, &r_value))
    return l_value;

  LLVMValueRef result = LLVMBuildAnd(c->builder, l_value, r_value, "");

  if(c->opt->mutate)
  {
    LLVMValueRef l_shadow = mutate_shadow_get(c, l_value);
    LLVMValueRef r_shadow = mutate_shadow_get(c, r_value);

    if(mutate_ast != NULL)
    {
      result = mutate_cr_binop(c, mutate_ast, left, right,
        l_value, r_value, result, LLVMBuildAnd, LLVMBuildAnd);
    }

    if((l_shadow != NULL) && (r_shadow != NULL))
    {
      LLVMValueRef shadow = LLVMBuildAnd(c->builder, l_shadow, r_shadow, "");
      if(LLVMIsConstant(shadow))
        mutate_shadow_set(c, result, shadow);
    }

    if(mutate_ast != NULL)
      result = mutate_uoi_insert(c, mutate_ast, result, l_value, r_value);
  }

  return result;
}

LLVMValueRef gen_or(compile_t* c, ast_t* call, ast_t* left, ast_t* right,
  bool left_first)
{
  if(c->opt->mutate && (c->frame->mutate_ast != NULL)
      && mutate_site_enabled(c, "bor", c->frame->mutate_ast))
  {
    mutate_variant_t variants[] = {
      {LLVMBuildAnd, LLVMBuildAnd, "and", NULL},
      {LLVMBuildXor, LLVMBuildXor, "xor", NULL}
    };
    return mutate_binop(c, c->frame->mutate_ast, left, right, left_first,
      LLVMBuildOr, LLVMBuildOr, "or", "bor",
      variants, sizeof(variants) / sizeof(variants[0]));
  }

  ast_t* mutate_ast = c->frame->mutate_ast;
  LLVMValueRef l_value;
  LLVMValueRef r_value;

  if(!gen_binop_operands(c, call, left, right, left_first, &l_value, &r_value))
    return l_value;

  LLVMValueRef result = LLVMBuildOr(c->builder, l_value, r_value, "");

  if(c->opt->mutate)
  {
    LLVMValueRef l_shadow = mutate_shadow_get(c, l_value);
    LLVMValueRef r_shadow = mutate_shadow_get(c, r_value);

    if(mutate_ast != NULL)
    {
      result = mutate_cr_binop(c, mutate_ast, left, right,
        l_value, r_value, result, LLVMBuildOr, LLVMBuildOr);
    }

    if((l_shadow != NULL) && (r_shadow != NULL))
    {
      LLVMValueRef shadow = LLVMBuildOr(c->builder, l_shadow, r_shadow, "");
      if(LLVMIsConstant(shadow))
        mutate_shadow_set(c, result, shadow);
    }

    if(mutate_ast != NULL)
      result = mutate_uoi_insert(c, mutate_ast, result, l_value, r_value);
  }

  return result;
}

LLVMValueRef gen_xor(compile_t* c, ast_t* call, ast_t* left, ast_t* right,
  bool left_first)
{
  ast_t* mutate_ast = c->frame->mutate_ast;
  bool do_bor = c->opt->mutate && (mutate_ast != NULL)
    && mutate_site_enabled(c, "bor", mutate_ast);

  // Infix Bool xor needs its own path when BOR is enabled: the replacement
  // operators (and, or) are short-circuit, so the right side must be
  // generated in a separate block that the branch can skip. This unreified
  // static Bool check must match maybe_tag_short_circuit in expr/call.c; if
  // they diverge, BOR emits short-circuiting replacement mutants for a generic
  // xor whose replacement and/or does not short-circuit.
  if(do_bor && ast_has_annotation(call, INFIX_BINOP_ANNOTATION, c->opt->strtab))
  {
    ast_t* bool_type = type_builtin(c->opt, left, "Bool");
    bool is_static_bool = (bool_type != NULL) &&
      is_subtype_ignore_cap(ast_type(left), bool_type, NULL, c->opt);

    if(is_static_bool && mutate_subtree_has_definition(right, c->opt->strtab))
    {
      // Clear do_bor instead of falling through to non-short-circuiting BOR.
      do_bor = false;
    } else if(is_static_bool) {
      LLVMValueRef l_value = gen_bool_operand(c, call, left, false, bool_type);

      if((l_value == NULL) || (l_value == GEN_NOVALUE))
      {
        ast_free_unattached(bool_type);
        return l_value;
      }

      LLVMBasicBlockRef left_exit = LLVMGetInsertBlock(c->builder);
      LLVMBasicBlockRef xor_right = codegen_block(c, "xor_right");
      LLVMBasicBlockRef xor_post = codegen_block(c, "xor_post");

      LLVMPositionBuilderAtEnd(c->builder, xor_right);
      LLVMValueRef r_value = gen_bool_operand(c, call, right, true, bool_type);
      ast_free_unattached(bool_type);

      if(r_value == NULL)
        return NULL;

      if(r_value == GEN_NOVALUE)
      {
        LLVMPositionBuilderAtEnd(c->builder, left_exit);
        LLVMBuildBr(c->builder, xor_right);
        LLVMDeleteBasicBlock(xor_post);
        return GEN_NOVALUE;
      }

      LLVMBasicBlockRef right_exit = LLVMGetInsertBlock(c->builder);

      bool l_has_shadow = LLVMIsConstant(l_value)
        || (mutate_shadow_get(c, l_value) != NULL);
      bool r_has_shadow = LLVMIsConstant(r_value)
        || (mutate_shadow_get(c, r_value) != NULL);
      bool fire = !(l_has_shadow && r_has_shadow);

      if(!fire)
      {
        // Both operands constant/shadowed: no mutant. Fall through to
        // the right side unconditionally, compute xor, register shadow.
        LLVMPositionBuilderAtEnd(c->builder, left_exit);
        LLVMBuildBr(c->builder, xor_right);
        LLVMPositionBuilderAtEnd(c->builder, right_exit);
        LLVMBuildBr(c->builder, xor_post);
        LLVMPositionBuilderAtEnd(c->builder, xor_post);

        LLVMValueRef result;
        if(LLVMIsConstant(l_value) && LLVMIsConstant(r_value))
          result = LLVMConstXor(l_value, r_value);
        else
          result = LLVMBuildXor(c->builder, l_value, r_value, "");

        LLVMValueRef l_shadow = mutate_shadow_get(c, l_value);
        LLVMValueRef r_shadow = mutate_shadow_get(c, r_value);
        if((l_shadow != NULL) && (r_shadow != NULL))
        {
          LLVMValueRef shadow =
            LLVMBuildXor(c->builder, l_shadow, r_shadow, "");
          if(LLVMIsConstant(shadow))
            mutate_shadow_set(c, result, shadow);
        }

        return result;
      }

      LLVMPositionBuilderAtEnd(c->builder, left_exit);
      codegen_debugloc(c, mutate_ast);
      int32_t and_id, or_id;
      mutate_sc_xor_record(c, mutate_ast, &and_id, &or_id);

      LLVMValueRef selector = codegen_resolve_global(c, c->mutant_selector);
      LLVMValueRef sel = LLVMBuildLoad2(c->builder, c->i32,
        selector, "mut.sel");

      LLVMValueRef is_and = LLVMBuildICmp(c->builder, LLVMIntEQ,
        sel, LLVMConstInt(c->i32, and_id, false), "");
      LLVMValueRef is_or = LLVMBuildICmp(c->builder, LLVMIntEQ,
        sel, LLVMConstInt(c->i32, or_id, false), "");

      // enter = (is_and AND l) OR (is_or AND NOT l) OR NOT (is_and OR is_or)
      LLVMValueRef and_enter = LLVMBuildAnd(c->builder, is_and, l_value, "");
      LLVMValueRef not_l = LLVMBuildNot(c->builder, l_value, "");
      LLVMValueRef or_enter = LLVMBuildAnd(c->builder, is_or, not_l, "");
      LLVMValueRef either = LLVMBuildOr(c->builder, is_and, is_or, "");
      LLVMValueRef neither = LLVMBuildNot(c->builder, either, "");
      LLVMValueRef enter = LLVMBuildOr(c->builder,
        LLVMBuildOr(c->builder, and_enter, or_enter, ""), neither, "");

      LLVMBuildCondBr(c->builder, enter, xor_right, xor_post);

      // In xor_right after the right side:
      // res = select (is_and OR is_or), r, xor(l, r)
      LLVMPositionBuilderAtEnd(c->builder, right_exit);
      LLVMValueRef xor_val =
        LLVMBuildXor(c->builder, l_value, r_value, "");
      LLVMValueRef res = LLVMBuildSelect(c->builder, either, r_value,
        xor_val, "");
      LLVMBuildBr(c->builder, xor_post);

      LLVMPositionBuilderAtEnd(c->builder, xor_post);
      LLVMValueRef phi = LLVMBuildPhi(c->builder, c->i1, "");
      LLVMAddIncoming(phi, &l_value, &left_exit, 1);
      LLVMAddIncoming(phi, &res, &right_exit, 1);

      return phi;
    }

    ast_free_unattached(bool_type);
  }

  // Integer xor, non-short-circuiting Bool xor, or Bool xor without BOR.
  if(do_bor)
  {
    mutate_variant_t variants[] = {
      {LLVMBuildAnd, LLVMBuildAnd, "and", NULL},
      {LLVMBuildOr, LLVMBuildOr, "or", NULL}
    };
    return mutate_binop(c, mutate_ast, left, right, left_first,
      LLVMBuildXor, LLVMBuildXor, "xor", "bor",
      variants, sizeof(variants) / sizeof(variants[0]));
  }

  LLVMValueRef l_value;
  LLVMValueRef r_value;

  if(!gen_binop_operands(c, call, left, right, left_first, &l_value, &r_value))
    return l_value;

  LLVMValueRef result;

  if(LLVMIsConstant(l_value) && LLVMIsConstant(r_value))
    result = LLVMConstXor(l_value, r_value);
  else
    result = LLVMBuildXor(c->builder, l_value, r_value, "");

  if(c->opt->mutate)
  {
    LLVMValueRef l_shadow = mutate_shadow_get(c, l_value);
    LLVMValueRef r_shadow = mutate_shadow_get(c, r_value);

    if(mutate_ast != NULL)
    {
      result = mutate_cr_binop(c, mutate_ast, left, right,
        l_value, r_value, result, LLVMBuildXor, LLVMBuildXor);
    }

    if((l_shadow != NULL) && (r_shadow != NULL))
    {
      LLVMValueRef shadow = LLVMBuildXor(c->builder, l_shadow, r_shadow, "");
      if(LLVMIsConstant(shadow))
        mutate_shadow_set(c, result, shadow);
    }

    if(mutate_ast != NULL)
      result = mutate_uoi_insert(c, mutate_ast, result, l_value, r_value);
  }

  return result;
}

LLVMValueRef gen_not(compile_t* c, ast_t* ast)
{
  ast_t* mutate_ast = c->frame->mutate_ast;
  LLVMValueRef value = gen_expr(c, ast);

  if((value == NULL) || (value == GEN_NOVALUE))
    return value;

  ast_t* type = deferred_reify(c->frame->reify, ast_type(ast), c->opt);
  bool bool_type = is_bool(type);
  ast_free_unattached(type);

  LLVMValueRef not_result;

  if(c->opt->mutate && (mutate_ast != NULL)
      && mutate_site_enabled(c, "uoi", mutate_ast))
  {
    if(bool_type)
    {
      if(LLVMIsAConstantInt(value))
        not_result = is_always_true(value)
          ? LLVMConstInt(c->i1, 0, false)
          : LLVMConstInt(c->i1, 1, false);
      else
        not_result = LLVMBuildICmp(c->builder, LLVMIntEQ, value,
          LLVMConstInt(c->i1, 0, false), "");
    }
    else
    {
      if(LLVMIsAConstantInt(value))
        not_result = LLVMConstNot(value);
      else
        not_result = LLVMBuildNot(c->builder, value, "");
    }

    mutate_unary_variant_t variants[] = {
      {NULL, NULL, "identity", NULL}
    };
    not_result = mutate_unary(c, mutate_ast, value, not_result,
      "not", "uoi",
      variants, sizeof(variants) / sizeof(variants[0]));

    if(!bool_type)
    {
      not_result = mutate_cr_unary(c, mutate_ast, ast, value, not_result,
        NULL, LLVMBuildNot);
    }

    goto not_shadow;
  }

  if(bool_type)
  {
    if(LLVMIsAConstantInt(value))
    {
      not_result = is_always_true(value)
        ? LLVMConstInt(c->i1, 0, false)
        : LLVMConstInt(c->i1, 1, false);
    }
    else
    {
      not_result = LLVMBuildICmp(c->builder, LLVMIntEQ, value,
        LLVMConstInt(c->i1, 0, false), "");
    }
  }
  else if(LLVMIsAConstantInt(value))
  {
    not_result = LLVMConstNot(value);
  }
  else
  {
    not_result = LLVMBuildNot(c->builder, value, "");
  }

  if(!bool_type && c->opt->mutate && (mutate_ast != NULL))
  {
    not_result = mutate_cr_unary(c, mutate_ast, ast, value, not_result,
      NULL, LLVMBuildNot);
  }

not_shadow:
  if(c->opt->mutate)
  {
    LLVMValueRef v_shadow = mutate_shadow_get(c, value);
    if(v_shadow != NULL)
    {
      LLVMValueRef shadow;
      if(bool_type)
      {
        shadow = is_always_true(v_shadow)
          ? LLVMConstInt(c->i1, 0, false)
          : LLVMConstInt(c->i1, 1, false);
      }
      else
        shadow = LLVMConstNot(v_shadow);
      if(LLVMIsConstant(shadow))
        mutate_shadow_set(c, not_result, shadow);
    }
  }

  return not_result;
}

LLVMValueRef gen_eq(compile_t* c, ast_t* call, ast_t* left, ast_t* right,
  bool safe, bool left_first)
{
  ast_t* mutate_ast = c->frame->mutate_ast;

  if(c->opt->mutate && (mutate_ast != NULL)
      && mutate_site_enabled(c, "ror", mutate_ast))
  {
    ast_t* type = deferred_reify(c->frame->reify, ast_type(left), c->opt);
    bool sign = is_signed(type);
    bool is_bool_eq = is_bool(type);
    ast_free_unattached(type);

    LLVMValueRef l_value;
    LLVMValueRef r_value;

    if(!gen_binop_operands(c, call, left, right, left_first,
      &l_value, &r_value))
      return l_value;

    mutate_cmp_variant_t bool_variants[] = {
      {LLVMRealONE, LLVMIntNE, LLVMIntNE, "ne"}
    };
    mutate_cmp_variant_t all_variants[] = {
      {LLVMRealONE, LLVMIntNE, LLVMIntNE, "ne"},
      {LLVMRealOLT, LLVMIntSLT, LLVMIntULT, "lt"},
      {LLVMRealOLE, LLVMIntSLE, LLVMIntULE, "le"},
      {LLVMRealOGE, LLVMIntSGE, LLVMIntUGE, "ge"},
      {LLVMRealOGT, LLVMIntSGT, LLVMIntUGT, "gt"}
    };
    mutate_cmp_variant_t* variants = is_bool_eq ? bool_variants : all_variants;
    size_t count = is_bool_eq ? 1 : 5;
    LLVMValueRef result = mutate_cmp_values(c, mutate_ast, l_value, r_value,
      sign, LLVMRealOEQ, LLVMIntEQ, LLVMIntEQ,
      "eq", "ror", safe, variants, count);

    result = mutate_cr_cmp(c, mutate_ast, left, right,
      l_value, r_value, result, sign,
      LLVMRealOEQ, LLVMIntEQ, LLVMIntEQ, safe);

    LLVMValueRef l_shadow = mutate_shadow_get(c, l_value);
    LLVMValueRef r_shadow = mutate_shadow_get(c, r_value);
    if((l_shadow != NULL) && (r_shadow != NULL))
    {
      LLVMValueRef shadow = make_cmp_value(c, sign, l_shadow, r_shadow,
        LLVMRealOEQ, LLVMIntEQ, LLVMIntEQ, safe);
      if((shadow != NULL) && LLVMIsConstant(shadow))
        mutate_shadow_set(c, result, shadow);
    }

    return result;
  }

  return make_cmp(c, call, left, right, left_first,
    LLVMRealOEQ, LLVMIntEQ, LLVMIntEQ, safe);
}

LLVMValueRef gen_eq_rvalue(compile_t* c, ast_t* left, LLVMValueRef r_value,
  bool safe)
{
  ast_t* mutate_ast = c->frame->mutate_ast;
  ast_t* type = deferred_reify(c->frame->reify, ast_type(left), c->opt);
  bool sign = is_signed(type);
  bool is_bool_eq = is_bool(type);
  ast_free_unattached(type);
  LLVMValueRef l_value = gen_expr(c, left);

  if((l_value == NULL) || (l_value == GEN_NOVALUE))
    return l_value;

  if(c->opt->mutate && (mutate_ast != NULL)
      && mutate_site_enabled(c, "ror", mutate_ast))
  {
    mutate_cmp_variant_t bool_variants[] = {
      {LLVMRealONE, LLVMIntNE, LLVMIntNE, "ne"}
    };
    mutate_cmp_variant_t all_variants[] = {
      {LLVMRealONE, LLVMIntNE, LLVMIntNE, "ne"},
      {LLVMRealOLT, LLVMIntSLT, LLVMIntULT, "lt"},
      {LLVMRealOLE, LLVMIntSLE, LLVMIntULE, "le"},
      {LLVMRealOGE, LLVMIntSGE, LLVMIntUGE, "ge"},
      {LLVMRealOGT, LLVMIntSGT, LLVMIntUGT, "gt"}
    };
    mutate_cmp_variant_t* variants = is_bool_eq ? bool_variants : all_variants;
    size_t count = is_bool_eq ? 1 : 5;
    LLVMValueRef result = mutate_cmp_values(c, mutate_ast, l_value, r_value,
      sign, LLVMRealOEQ, LLVMIntEQ, LLVMIntEQ,
      "eq", "ror", safe, variants, count);

    result = mutate_cr_cmp(c, mutate_ast, left, NULL,
      l_value, r_value, result, sign,
      LLVMRealOEQ, LLVMIntEQ, LLVMIntEQ, safe);

    LLVMValueRef l_shadow = mutate_shadow_get(c, l_value);
    LLVMValueRef r_shadow = mutate_shadow_get(c, r_value);
    if((l_shadow != NULL) && (r_shadow != NULL))
    {
      LLVMValueRef shadow = make_cmp_value(c, sign, l_shadow, r_shadow,
        LLVMRealOEQ, LLVMIntEQ, LLVMIntEQ, safe);
      if((shadow != NULL) && LLVMIsConstant(shadow))
        mutate_shadow_set(c, result, shadow);
    }

    return result;
  }

  LLVMValueRef result = make_cmp_value(c, sign, l_value, r_value,
    LLVMRealOEQ, LLVMIntEQ, LLVMIntEQ, safe);

  if((result != NULL) && c->opt->mutate && (mutate_ast != NULL))
  {
    result = mutate_cr_cmp(c, mutate_ast, left, NULL,
      l_value, r_value, result, sign,
      LLVMRealOEQ, LLVMIntEQ, LLVMIntEQ, safe);
  }

  if((result != NULL) && c->opt->mutate)
  {
    LLVMValueRef l_shadow = mutate_shadow_get(c, l_value);
    LLVMValueRef r_shadow = mutate_shadow_get(c, r_value);
    if((l_shadow != NULL) && (r_shadow != NULL))
    {
      LLVMValueRef shadow = make_cmp_value(c, sign, l_shadow, r_shadow,
        LLVMRealOEQ, LLVMIntEQ, LLVMIntEQ, safe);
      if((shadow != NULL) && LLVMIsConstant(shadow))
        mutate_shadow_set(c, result, shadow);
    }
  }

  return result;
}

LLVMValueRef gen_ne(compile_t* c, ast_t* call, ast_t* left, ast_t* right,
  bool safe, bool left_first)
{
  ast_t* mutate_ast = c->frame->mutate_ast;

  if(c->opt->mutate && (mutate_ast != NULL)
      && mutate_site_enabled(c, "ror", mutate_ast))
  {
    ast_t* type = deferred_reify(c->frame->reify, ast_type(left), c->opt);
    bool sign = is_signed(type);
    bool is_bool_ne = is_bool(type);
    ast_free_unattached(type);

    LLVMValueRef l_value;
    LLVMValueRef r_value;

    if(!gen_binop_operands(c, call, left, right, left_first,
      &l_value, &r_value))
      return l_value;

    mutate_cmp_variant_t bool_variants[] = {
      {LLVMRealOEQ, LLVMIntEQ, LLVMIntEQ, "eq"}
    };
    mutate_cmp_variant_t all_variants[] = {
      {LLVMRealOEQ, LLVMIntEQ, LLVMIntEQ, "eq"},
      {LLVMRealOLT, LLVMIntSLT, LLVMIntULT, "lt"},
      {LLVMRealOLE, LLVMIntSLE, LLVMIntULE, "le"},
      {LLVMRealOGE, LLVMIntSGE, LLVMIntUGE, "ge"},
      {LLVMRealOGT, LLVMIntSGT, LLVMIntUGT, "gt"}
    };
    mutate_cmp_variant_t* variants = is_bool_ne ? bool_variants : all_variants;
    size_t count = is_bool_ne ? 1 : 5;
    LLVMValueRef result = mutate_cmp_values(c, mutate_ast, l_value, r_value,
      sign, LLVMRealONE, LLVMIntNE, LLVMIntNE,
      "ne", "ror", safe, variants, count);

    result = mutate_cr_cmp(c, mutate_ast, left, right,
      l_value, r_value, result, sign,
      LLVMRealONE, LLVMIntNE, LLVMIntNE, safe);

    LLVMValueRef l_shadow = mutate_shadow_get(c, l_value);
    LLVMValueRef r_shadow = mutate_shadow_get(c, r_value);
    if((l_shadow != NULL) && (r_shadow != NULL))
    {
      LLVMValueRef shadow = make_cmp_value(c, sign, l_shadow, r_shadow,
        LLVMRealONE, LLVMIntNE, LLVMIntNE, safe);
      if((shadow != NULL) && LLVMIsConstant(shadow))
        mutate_shadow_set(c, result, shadow);
    }

    return result;
  }

  return make_cmp(c, call, left, right, left_first,
    LLVMRealONE, LLVMIntNE, LLVMIntNE, safe);
}

LLVMValueRef gen_lt(compile_t* c, ast_t* call, ast_t* left, ast_t* right,
  bool safe, bool left_first)
{
  ast_t* mutate_ast = c->frame->mutate_ast;

  if(c->opt->mutate && (mutate_ast != NULL)
      && mutate_site_enabled(c, "ror", mutate_ast))
  {
    ast_t* type = deferred_reify(c->frame->reify, ast_type(left), c->opt);
    bool sign = is_signed(type);
    ast_free_unattached(type);

    LLVMValueRef l_value;
    LLVMValueRef r_value;

    if(!gen_binop_operands(c, call, left, right, left_first,
      &l_value, &r_value))
      return l_value;

    mutate_cmp_variant_t variants[] = {
      {LLVMRealOLE, LLVMIntSLE, LLVMIntULE, "le"},
      {LLVMRealOGT, LLVMIntSGT, LLVMIntUGT, "gt"},
      {LLVMRealOGE, LLVMIntSGE, LLVMIntUGE, "ge"},
      {LLVMRealOEQ, LLVMIntEQ, LLVMIntEQ, "eq"},
      {LLVMRealONE, LLVMIntNE, LLVMIntNE, "ne"}
    };
    LLVMValueRef result = mutate_cmp_values(c, mutate_ast, l_value, r_value,
      sign, LLVMRealOLT, LLVMIntSLT, LLVMIntULT,
      "lt", "ror", safe,
      variants, sizeof(variants) / sizeof(variants[0]));

    result = mutate_cr_cmp(c, mutate_ast, left, right,
      l_value, r_value, result, sign,
      LLVMRealOLT, LLVMIntSLT, LLVMIntULT, safe);

    LLVMValueRef l_shadow = mutate_shadow_get(c, l_value);
    LLVMValueRef r_shadow = mutate_shadow_get(c, r_value);
    if((l_shadow != NULL) && (r_shadow != NULL))
    {
      LLVMValueRef shadow = make_cmp_value(c, sign, l_shadow, r_shadow,
        LLVMRealOLT, LLVMIntSLT, LLVMIntULT, safe);
      if((shadow != NULL) && LLVMIsConstant(shadow))
        mutate_shadow_set(c, result, shadow);
    }

    return result;
  }

  return make_cmp(c, call, left, right, left_first,
    LLVMRealOLT, LLVMIntSLT, LLVMIntULT, safe);
}

LLVMValueRef gen_le(compile_t* c, ast_t* call, ast_t* left, ast_t* right,
  bool safe, bool left_first)
{
  ast_t* mutate_ast = c->frame->mutate_ast;

  if(c->opt->mutate && (mutate_ast != NULL)
      && mutate_site_enabled(c, "ror", mutate_ast))
  {
    ast_t* type = deferred_reify(c->frame->reify, ast_type(left), c->opt);
    bool sign = is_signed(type);
    ast_free_unattached(type);

    LLVMValueRef l_value;
    LLVMValueRef r_value;

    if(!gen_binop_operands(c, call, left, right, left_first,
      &l_value, &r_value))
      return l_value;

    mutate_cmp_variant_t variants[] = {
      {LLVMRealOLT, LLVMIntSLT, LLVMIntULT, "lt"},
      {LLVMRealOGT, LLVMIntSGT, LLVMIntUGT, "gt"},
      {LLVMRealOGE, LLVMIntSGE, LLVMIntUGE, "ge"},
      {LLVMRealOEQ, LLVMIntEQ, LLVMIntEQ, "eq"},
      {LLVMRealONE, LLVMIntNE, LLVMIntNE, "ne"}
    };
    LLVMValueRef result = mutate_cmp_values(c, mutate_ast, l_value, r_value,
      sign, LLVMRealOLE, LLVMIntSLE, LLVMIntULE,
      "le", "ror", safe,
      variants, sizeof(variants) / sizeof(variants[0]));

    result = mutate_cr_cmp(c, mutate_ast, left, right,
      l_value, r_value, result, sign,
      LLVMRealOLE, LLVMIntSLE, LLVMIntULE, safe);

    LLVMValueRef l_shadow = mutate_shadow_get(c, l_value);
    LLVMValueRef r_shadow = mutate_shadow_get(c, r_value);
    if((l_shadow != NULL) && (r_shadow != NULL))
    {
      LLVMValueRef shadow = make_cmp_value(c, sign, l_shadow, r_shadow,
        LLVMRealOLE, LLVMIntSLE, LLVMIntULE, safe);
      if((shadow != NULL) && LLVMIsConstant(shadow))
        mutate_shadow_set(c, result, shadow);
    }

    return result;
  }

  return make_cmp(c, call, left, right, left_first,
    LLVMRealOLE, LLVMIntSLE, LLVMIntULE, safe);
}

LLVMValueRef gen_ge(compile_t* c, ast_t* call, ast_t* left, ast_t* right,
  bool safe, bool left_first)
{
  ast_t* mutate_ast = c->frame->mutate_ast;

  if(c->opt->mutate && (mutate_ast != NULL)
      && mutate_site_enabled(c, "ror", mutate_ast))
  {
    ast_t* type = deferred_reify(c->frame->reify, ast_type(left), c->opt);
    bool sign = is_signed(type);
    ast_free_unattached(type);

    LLVMValueRef l_value;
    LLVMValueRef r_value;

    if(!gen_binop_operands(c, call, left, right, left_first,
      &l_value, &r_value))
      return l_value;

    mutate_cmp_variant_t variants[] = {
      {LLVMRealOGT, LLVMIntSGT, LLVMIntUGT, "gt"},
      {LLVMRealOLT, LLVMIntSLT, LLVMIntULT, "lt"},
      {LLVMRealOLE, LLVMIntSLE, LLVMIntULE, "le"},
      {LLVMRealOEQ, LLVMIntEQ, LLVMIntEQ, "eq"},
      {LLVMRealONE, LLVMIntNE, LLVMIntNE, "ne"}
    };
    LLVMValueRef result = mutate_cmp_values(c, mutate_ast, l_value, r_value,
      sign, LLVMRealOGE, LLVMIntSGE, LLVMIntUGE,
      "ge", "ror", safe,
      variants, sizeof(variants) / sizeof(variants[0]));

    result = mutate_cr_cmp(c, mutate_ast, left, right,
      l_value, r_value, result, sign,
      LLVMRealOGE, LLVMIntSGE, LLVMIntUGE, safe);

    LLVMValueRef l_shadow = mutate_shadow_get(c, l_value);
    LLVMValueRef r_shadow = mutate_shadow_get(c, r_value);
    if((l_shadow != NULL) && (r_shadow != NULL))
    {
      LLVMValueRef shadow = make_cmp_value(c, sign, l_shadow, r_shadow,
        LLVMRealOGE, LLVMIntSGE, LLVMIntUGE, safe);
      if((shadow != NULL) && LLVMIsConstant(shadow))
        mutate_shadow_set(c, result, shadow);
    }

    return result;
  }

  return make_cmp(c, call, left, right, left_first,
    LLVMRealOGE, LLVMIntSGE, LLVMIntUGE, safe);
}

LLVMValueRef gen_gt(compile_t* c, ast_t* call, ast_t* left, ast_t* right,
  bool safe, bool left_first)
{
  ast_t* mutate_ast = c->frame->mutate_ast;

  if(c->opt->mutate && (mutate_ast != NULL)
      && mutate_site_enabled(c, "ror", mutate_ast))
  {
    ast_t* type = deferred_reify(c->frame->reify, ast_type(left), c->opt);
    bool sign = is_signed(type);
    ast_free_unattached(type);

    LLVMValueRef l_value;
    LLVMValueRef r_value;

    if(!gen_binop_operands(c, call, left, right, left_first,
      &l_value, &r_value))
      return l_value;

    mutate_cmp_variant_t variants[] = {
      {LLVMRealOGE, LLVMIntSGE, LLVMIntUGE, "ge"},
      {LLVMRealOLT, LLVMIntSLT, LLVMIntULT, "lt"},
      {LLVMRealOLE, LLVMIntSLE, LLVMIntULE, "le"},
      {LLVMRealOEQ, LLVMIntEQ, LLVMIntEQ, "eq"},
      {LLVMRealONE, LLVMIntNE, LLVMIntNE, "ne"}
    };
    LLVMValueRef result = mutate_cmp_values(c, mutate_ast, l_value, r_value,
      sign, LLVMRealOGT, LLVMIntSGT, LLVMIntUGT,
      "gt", "ror", safe,
      variants, sizeof(variants) / sizeof(variants[0]));

    result = mutate_cr_cmp(c, mutate_ast, left, right,
      l_value, r_value, result, sign,
      LLVMRealOGT, LLVMIntSGT, LLVMIntUGT, safe);

    LLVMValueRef l_shadow = mutate_shadow_get(c, l_value);
    LLVMValueRef r_shadow = mutate_shadow_get(c, r_value);
    if((l_shadow != NULL) && (r_shadow != NULL))
    {
      LLVMValueRef shadow = make_cmp_value(c, sign, l_shadow, r_shadow,
        LLVMRealOGT, LLVMIntSGT, LLVMIntUGT, safe);
      if((shadow != NULL) && LLVMIsConstant(shadow))
        mutate_shadow_set(c, result, shadow);
    }

    return result;
  }

  return make_cmp(c, call, left, right, left_first,
    LLVMRealOGT, LLVMIntSGT, LLVMIntUGT, safe);
}

static LLVMValueRef assign_expr(compile_t* c, ast_t* ast)
{
  // Must generate the right hand side before the left hand side.
  AST_GET_CHILDREN(ast, left, right);
  LLVMValueRef r_value = gen_expr(c, right);

  if((r_value == NULL) || (r_value == GEN_NOVALUE))
    return r_value;

  codegen_debugloc(c, ast);
  ast_t* type = deferred_reify(c->frame->reify, ast_type(right), c->opt);
  bool result_needed = is_result_needed(ast, c->opt);
  LLVMValueRef result = assign_rvalue(c, left, type, r_value, result_needed);
  ast_free_unattached(type);

  // The result is the old value, which can have other capabilities than the
  // target.
  if(result_needed)
    result = gen_expr_cast(c, ast, result, ast_type(left));

  codegen_debugloc(c, NULL);
  return result;
}

LLVMValueRef gen_assign(compile_t* c, ast_t* ast)
{
  compile_frame_t* f = c->frame->function;
  bool field_consumed = f->gc_field_consumed;
  LLVMValueRef result = assign_expr(c, ast);

  // An assignment that can't pair with the consume of a field leaves the field
  // consumed.
  if(refer_can_pair_field_consume(c->opt, ast))
    f->gc_field_consumed = field_consumed;
  return result;
}

LLVMValueRef gen_assign_value(compile_t* c, ast_t* left, LLVMValueRef right,
  ast_t* right_type)
{
  // This is from pattern matching.
  // Must generate the right hand side before the left hand side.
  if(right == NULL)
    return NULL;

  return assign_rvalue(c, left, right_type, right, false);
}
