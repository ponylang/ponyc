#include "gencontrol.h"
#include "gencall.h"
#include "genexpr.h"
#include "genfun.h"
#include "gengc.h"
#include "genmutate.h"
#include "genname.h"
#include "genreference.h"
#include "../expr/control.h"
#include "../expr/ffi.h"
#include "../pass/expr.h"
#include "../type/subtype.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"

LLVMValueRef gen_seq(compile_t* c, ast_t* ast)
{
  ast_t* child = ast_child(ast);
  LLVMValueRef value = NULL;

  while(child != NULL)
  {
    if(ast_id(child) == TK_NONE)
      break;

    value = gen_expr(c, child);

    if(value == NULL)
      return NULL;

    if(value == GEN_NOVALUE)
      break;

    child = ast_sibling(child);
  }

  return value;
}

LLVMValueRef gen_if(compile_t* c, ast_t* ast)
{
  bool needed = is_result_needed(ast, c->opt);
  AST_GET_CHILDREN(ast, cond, left, right);
  bool polls_branches = gengc_polls_branches(c, ast);

  // Omit lifetime markers for condition locals because branches, short-circuit
  // operators, try blocks, and union destructuring can split their lifetimes.
  c->frame->omit_new_local_lifetimes = true;
  LLVMValueRef c_value = gen_expr(c, cond);
  c->frame->omit_new_local_lifetimes = false;

  if((c_value == NULL) || (c_value == GEN_NOVALUE))
    return c_value;

  deferred_reification_t* reify = c->frame->reify;

  // We will have no type if both branches have return statements.
  compile_type_t* phi_type = NULL;

  if(needed && !ast_checkflag(ast, AST_FLAG_JUMPS_AWAY))
  {
    ast_t* type = deferred_reify(reify, ast_type(ast), c->opt);
    phi_type = (compile_type_t*)reach_type(c->reach, type, c->opt)->c_type;
    ast_free_unattached(type);
  }

  // If the conditional is constant, generate only one branch.
  bool gen_left = true;
  bool gen_right = true;

  if(LLVMIsAConstantInt(c_value))
  {
    int value = (int)LLVMConstIntGetZExtValue(c_value);

    if(value == 0)
      gen_left = false;
    else
      gen_right = false;
  }

  LLVMBasicBlockRef then_block = codegen_block(c, "if_then");
  LLVMBasicBlockRef else_block = codegen_block(c, "if_else");
  LLVMBasicBlockRef post_block = NULL;

  // If both branches return, we have no post block.
  if(!ast_checkflag(ast, AST_FLAG_JUMPS_AWAY))
    post_block = codegen_block(c, "if_post");

  LLVMValueRef br = LLVMBuildCondBr(c->builder, c_value, then_block, else_block);

  handle_branch_prediction_default(c->context, br, ast, c);

  // Left branch.
  LLVMPositionBuilderAtEnd(c->builder, then_block);
  LLVMValueRef l_value;

  if(gen_left)
  {
    l_value = gen_expr(c, left);
  } else if(phi_type != NULL) {
    l_value = LLVMConstNull(phi_type->use_type);
  } else {
    LLVMBuildUnreachable(c->builder);
    l_value = GEN_NOVALUE;
  }

  if(l_value != GEN_NOVALUE)
  {
    if(needed)
    {
      ast_t* left_type = ast_type(left);

      // May be NULL if we're in an ifdef with a compile_error.
      if(left_type != NULL)
      {
        left_type = deferred_reify(reify, left_type, c->opt);
        l_value = gen_assign_cast(c, phi_type->use_type, l_value, left_type);
        ast_free_unattached(left_type);
      }
    }

    if(l_value == NULL)
      return NULL;

    if(polls_branches)
      gengc_exit_poll(c, l_value, left, ast_type(ast));

    then_block = LLVMGetInsertBlock(c->builder);
    LLVMBuildBr(c->builder, post_block);
  }

  // Right branch.
  LLVMMoveBasicBlockAfter(else_block, LLVMGetInsertBlock(c->builder));
  LLVMPositionBuilderAtEnd(c->builder, else_block);
  LLVMValueRef r_value;

  if(gen_right)
  {
    r_value = gen_expr(c, right);
  } else if(phi_type != NULL) {
    r_value = LLVMConstNull(phi_type->use_type);
  } else {
    LLVMBuildUnreachable(c->builder);
    r_value = GEN_NOVALUE;
  }

  // If the right side returns, we don't branch to the post block.
  if(r_value != GEN_NOVALUE)
  {
    if(needed)
    {
      ast_t* right_type = ast_type(right);

      // May be NULL if we're in an ifdef with a compile_error.
      if(right_type != NULL)
      {
        right_type = deferred_reify(reify, right_type, c->opt);
        r_value = gen_assign_cast(c, phi_type->use_type, r_value, right_type);
        ast_free_unattached(right_type);
      }
    }

    if(r_value == NULL)
      return NULL;

    if(polls_branches)
      gengc_exit_poll(c, r_value, right, ast_type(ast));

    else_block = LLVMGetInsertBlock(c->builder);
    LLVMBuildBr(c->builder, post_block);
  }

  // If both sides return, we return a sentinel value.
  if(ast_checkflag(ast, AST_FLAG_JUMPS_AWAY))
    return GEN_NOVALUE;

  // Reifying an iftype can make both branches jump away even when
  // AST_FLAG_JUMPS_AWAY is unset, leaving post_block unused.
  if((l_value == GEN_NOVALUE) && (r_value == GEN_NOVALUE))
  {
    LLVMDeleteBasicBlock(post_block);
    return GEN_NOVALUE;
  }

  // Continue in the post block.
  LLVMMoveBasicBlockAfter(post_block, LLVMGetInsertBlock(c->builder));
  LLVMPositionBuilderAtEnd(c->builder, post_block);

  if(needed)
  {
    LLVMValueRef phi = LLVMBuildPhi(c->builder, phi_type->use_type, "");

    if(l_value != GEN_NOVALUE)
      LLVMAddIncoming(phi, &l_value, &then_block, 1);

    if(r_value != GEN_NOVALUE)
      LLVMAddIncoming(phi, &r_value, &else_block, 1);

    return phi;
  }

  return GEN_NOTNEEDED;
}

LLVMValueRef gen_iftype(compile_t* c, ast_t* ast)
{
  bool needed = is_result_needed(ast, c->opt);
  AST_GET_CHILDREN(ast, left, right);
  AST_GET_CHILDREN(left, subtype, supertype, body);

  deferred_reification_t* reify = c->frame->reify;

  ast_t* r_sub = deferred_reify_keep_isects(reify, subtype, c->opt);
  ast_t* r_super = deferred_reify_keep_isects(reify, supertype, c->opt);

  // Reach reports an error for a condition without an answer, so none gets
  // here.
  bool stopped = false;
  bool is_sub = iftype_condition_holds(c->opt, r_sub, r_super, &stopped);
  pony_assert(is_sub || !stopped);

  ast_free_unattached(r_sub);
  ast_free_unattached(r_super);

  ast_t* branch = is_sub ? body : right;
  LLVMValueRef value = gen_expr(c, branch);

  if(value == NULL || value == GEN_NOVALUE || value == GEN_NOTNEEDED)
    return value;

  // Cast the branch value to the iftype's overall type. Without this,
  // returning a primitive (e.g. U8) from an iftype with a union result type
  // (e.g. (U8 | None)) fails in gen_box because it receives the union type
  // instead of the primitive's own type for boxing.
  if(needed && !ast_checkflag(ast, AST_FLAG_JUMPS_AWAY) &&
    !ast_checkflag(ast, AST_FLAG_IFTYPE_TAKEN_BRANCH))
  {
    ast_t* type = deferred_reify(reify, ast_type(ast), c->opt);
    reach_type_t* t = reach_type(c->reach, type, c->opt);
    compile_type_t* c_t = (compile_type_t*)t->c_type;
    ast_t* branch_type = deferred_reify(reify, ast_type(branch), c->opt);

    if(ast_checkflag(ast, AST_FLAG_FFI_BRANCHES))
    {
      ast_t* result = branch;

      while(ast_id(result) == TK_SEQ)
        result = ast_childlast(result);

      if(!gencall_ffi_arg_ok(c, result, branch_type))
      {
        ast_free_unattached(branch_type);
        ast_free_unattached(type);
        return NULL;
      }
    }

    if((LLVMGetTypeKind(LLVMTypeOf(value)) == LLVMIntegerTypeKind) &&
      (ffi_void_star_param(t->ast, branch_type, NULL, c->opt) ==
        GUARD_REL_YES))
    {
      // A USize branch of an iftype retyped to a fixed FFI Pointer[None]
      // parameter is an address, not a value to box.
      pony_assert(LLVMABISizeOfType(c->target_data, LLVMTypeOf(value)) ==
        LLVMABISizeOfType(c->target_data, c_t->use_type));
      value = LLVMBuildIntToPtr(c->builder, value, c_t->use_type, "");
    } else {
      pony_assert(!is_pointer(t->ast) ||
        (LLVMGetTypeKind(LLVMTypeOf(value)) != LLVMIntegerTypeKind));
      value = gen_assign_cast(c, c_t->use_type, value, branch_type);
    }

    ast_free_unattached(branch_type);
    ast_free_unattached(type);
  }

  return value;
}

LLVMValueRef gen_while(compile_t* c, ast_t* ast)
{
  bool needed = is_result_needed(ast, c->opt);
  AST_GET_CHILDREN(ast, cond, body, else_clause);

  deferred_reification_t* reify = c->frame->reify;

  compile_type_t* phi_type = NULL;

  if(needed && !ast_checkflag(ast, AST_FLAG_JUMPS_AWAY))
  {
    ast_t* type = deferred_reify(reify, ast_type(ast), c->opt);
    phi_type = (compile_type_t*)reach_type(c->reach, type, c->opt)->c_type;
    ast_free_unattached(type);
  }

  LLVMBasicBlockRef init_block = codegen_block(c, "while_init");
  LLVMBasicBlockRef body_block = codegen_block(c, "while_body");
  LLVMBasicBlockRef else_block = codegen_block(c, "while_else");
  LLVMBasicBlockRef post_block = codegen_block(c, "while_post");
  LLVMBuildBr(c->builder, init_block);

  // Omit lifetime markers for condition locals because the condition can run
  // twice, loop, break, continue, or error across its scope.
  c->frame->omit_new_local_lifetimes = true;

  // Start a phi node in the post block if needed.
  LLVMValueRef phi = GEN_NOTNEEDED;
  if(!ast_checkflag(ast, AST_FLAG_JUMPS_AWAY) && needed)
  {
    LLVMPositionBuilderAtEnd(c->builder, post_block);
    phi = LLVMBuildPhi(c->builder, phi_type->use_type, "");
  }

  // Push the loop status.
  codegen_pushloop(c, init_block, post_block, else_block);

  // init
  // This jumps either to the body or the else clause. This is not evaluated
  // on each loop iteration: only on the first entry or after a continue.
  LLVMPositionBuilderAtEnd(c->builder, init_block);
  LLVMValueRef i_value = gen_expr(c, cond);

  if(i_value == NULL)
    return NULL;

  LLVMValueRef l_value = GEN_NOVALUE;
  LLVMBasicBlockRef body_from = NULL;

  if(i_value == GEN_NOVALUE)
  {
    LLVMDeleteBasicBlock(body_block);
  } else {
    LLVMValueRef br = LLVMBuildCondBr(c->builder, i_value, body_block,
      else_block);

    handle_branch_prediction_default(c->context, br, ast, c);

    // Body.
    LLVMPositionBuilderAtEnd(c->builder, body_block);
    c->frame->gc_loop_poll = gengc_poll(c, ast);
    l_value = gen_expr(c, body);
    c->frame->gc_loop_poll = false;

    if(l_value == NULL)
      return NULL;

    if(needed && (l_value != GEN_NOVALUE) && (ast_type(body) != NULL))
    {
      ast_t* body_type = deferred_reify(reify, ast_type(body), c->opt);
      l_value = gen_assign_cast(c, phi_type->use_type, l_value, body_type);
      ast_free_unattached(body_type);

      if(l_value == NULL)
        return NULL;
    }

    // If the body can't result in a value, don't generate the conditional
    // evaluation. This basic block for the body already has a terminator.
    if(l_value != GEN_NOVALUE)
    {
      // The body evaluates the condition itself, jumping either back to the
      // body or directly to the post block.
      LLVMValueRef c_value = gen_expr(c, cond);

      if(c_value == NULL)
        return NULL;

      if(c_value == GEN_NOVALUE)
      {
        l_value = GEN_NOVALUE;
      } else {
        body_from = LLVMGetInsertBlock(c->builder);
        br = LLVMBuildCondBr(c->builder, c_value, body_block, post_block);

        handle_branch_prediction_default(c->context, br, ast, c);
      }
    }
  }

  // Don't need loop status for the else block.
  codegen_poploop(c);
  c->frame->omit_new_local_lifetimes = false;

  // else
  // If the loop doesn't generate a value (doesn't execute, or continues on the
  // last iteration), the else clause generates the value.
  LLVMMoveBasicBlockAfter(else_block, LLVMGetInsertBlock(c->builder));
  LLVMPositionBuilderAtEnd(c->builder, else_block);
  LLVMValueRef r_value = gen_expr(c, else_clause);
  LLVMBasicBlockRef else_from = NULL;

  if(r_value != GEN_NOVALUE)
  {
    if(r_value == NULL)
      return NULL;

    // Unlike gen_repeat, no JUMPS_AWAY guard is needed before this cast:
    // a while only jumps away if its else does (control_flag_jumps_away), so a
    // jumps-away while always has a jumps-away else, whose value is GEN_NOVALUE
    // and is skipped by the check above. phi_type is therefore never NULL here.
    if(needed)
    {
      ast_t* else_type = deferred_reify(reify, ast_type(else_clause), c->opt);
      r_value = gen_assign_cast(c, phi_type->use_type, r_value, else_type);
      ast_free_unattached(else_type);
    }

    else_from = LLVMGetInsertBlock(c->builder);
    LLVMBuildBr(c->builder, post_block);
  }

  // post
  if(ast_checkflag(ast, AST_FLAG_JUMPS_AWAY))
  {
    // The loop produces no value and control never resumes past it, so the post
    // block is dead. A dead else clause may still branch into it, so terminate
    // it as unreachable rather than leaving it dangling, which would produce
    // invalid IR. (Same handling as gen_repeat.)
    LLVMMoveBasicBlockAfter(post_block, LLVMGetInsertBlock(c->builder));
    LLVMPositionBuilderAtEnd(c->builder, post_block);
    LLVMBuildUnreachable(c->builder);
    return GEN_NOVALUE;
  }

  if(needed)
  {
    if(l_value != GEN_NOVALUE)
      LLVMAddIncoming(phi, &l_value, &body_from, 1);

    if(r_value != GEN_NOVALUE)
      LLVMAddIncoming(phi, &r_value, &else_from, 1);
  }

  if(LLVMGetFirstUse(LLVMBasicBlockAsValue(post_block)) == NULL)
  {
    if(needed)
    {
      pony_assert(LLVMCountIncoming(phi) == 0);
      LLVMInstructionEraseFromParent(phi);
    }

    LLVMDeleteBasicBlock(post_block);
    return GEN_NOVALUE;
  }

  LLVMMoveBasicBlockAfter(post_block, LLVMGetInsertBlock(c->builder));
  LLVMPositionBuilderAtEnd(c->builder, post_block);

  if(needed)
    return phi;

  return GEN_NOTNEEDED;
}

LLVMValueRef gen_repeat(compile_t* c, ast_t* ast)
{
  bool needed = is_result_needed(ast, c->opt);
  AST_GET_CHILDREN(ast, body, cond, else_clause);

  deferred_reification_t* reify = c->frame->reify;

  compile_type_t* phi_type = NULL;

  if(needed && !ast_checkflag(ast, AST_FLAG_JUMPS_AWAY))
  {
    ast_t* type = deferred_reify(reify, ast_type(ast), c->opt);
    phi_type = (compile_type_t*)reach_type(c->reach, type, c->opt)->c_type;
    ast_free_unattached(type);
  }

  LLVMBasicBlockRef body_block = codegen_block(c, "repeat_body");
  LLVMBasicBlockRef cond_block = codegen_block(c, "repeat_cond");
  LLVMBasicBlockRef else_block = codegen_block(c, "repeat_else");
  LLVMBasicBlockRef post_block = codegen_block(c, "repeat_post");
  LLVMBuildBr(c->builder, body_block);

  // Start a phi node in the post block if needed.
  LLVMValueRef phi = GEN_NOTNEEDED;
  if(!ast_checkflag(ast, AST_FLAG_JUMPS_AWAY) && needed)
  {
    LLVMPositionBuilderAtEnd(c->builder, post_block);
    phi = LLVMBuildPhi(c->builder, phi_type->use_type, "");
  }

  // Push the loop status.
  codegen_pushloop(c, cond_block, post_block, else_block);

  // Body.
  LLVMPositionBuilderAtEnd(c->builder, body_block);
  c->frame->gc_loop_poll = gengc_poll(c, ast);
  LLVMValueRef value = gen_expr(c, body);
  c->frame->gc_loop_poll = false;

  if(value == NULL)
    return NULL;

  if(needed && (value != GEN_NOVALUE) && (ast_type(body) != NULL))
  {
    ast_t* body_type = deferred_reify(reify, ast_type(body), c->opt);
    value = gen_assign_cast(c, phi_type->use_type, value, body_type);
    ast_free_unattached(body_type);

    if(value == NULL)
      return NULL;
  }

  LLVMBasicBlockRef body_from = NULL;

  // If the body can't result in a value, don't generate the conditional
  // evaluation. This basic block for the body already has a terminator.
  if(value != GEN_NOVALUE)
  {
    // The body evaluates the condition itself, jumping either back to the body
    // or directly to the post block.
    LLVMValueRef c_value = gen_expr(c, cond);

    if(c_value == NULL)
      return NULL;

    if(c_value == GEN_NOVALUE)
    {
      value = GEN_NOVALUE;
    } else {
      body_from = LLVMGetInsertBlock(c->builder);
      LLVMValueRef br = LLVMBuildCondBr(c->builder, c_value, post_block,
        body_block);

      handle_branch_prediction_default(c->context, br, cond, c);
    }
  }

  // cond block
  // Evaluated only from a continue, jumping either back to the body or to the
  // else block. When no reachable continue targets this loop, leave the block
  // unreachable so codegen does not cast dead condition breaks against
  // phi_type.
  LLVMMoveBasicBlockAfter(cond_block, LLVMGetInsertBlock(c->builder));
  LLVMPositionBuilderAtEnd(c->builder, cond_block);

  if(repeat_cond_reached(ast) &&
    (ast_checkflag(body, AST_FLAG_MAY_CONTINUE) ||
    ast_checkflag(cond, AST_FLAG_MAY_CONTINUE)))
  {
    LLVMValueRef i_value = gen_expr(c, cond);

    if(i_value == NULL)
      return NULL;

    if(i_value != GEN_NOVALUE)
    {
      LLVMValueRef br = LLVMBuildCondBr(c->builder, i_value, else_block,
        body_block);
      handle_branch_prediction_default(c->context, br, cond, c);
    }
  } else {
    LLVMBuildUnreachable(c->builder);
  }

  // Don't need loop status for the else block.
  codegen_poploop(c);

  // else
  // Reached from a continue whose condition ends the loop, or from a break
  // without a value.
  LLVMMoveBasicBlockAfter(else_block, LLVMGetInsertBlock(c->builder));
  LLVMPositionBuilderAtEnd(c->builder, else_block);
  LLVMValueRef else_value = gen_expr(c, else_clause);
  LLVMBasicBlockRef else_from = NULL;

  // If the else clause jumps away (e.g. `error`), it produces no value and has
  // no type to reify, so skip the cast entirely. Mirrors gen_while.
  if(else_value != GEN_NOVALUE)
  {
    if(else_value == NULL)
      return NULL;

    bool has_phi = needed && !ast_checkflag(ast, AST_FLAG_JUMPS_AWAY);

    if(has_phi && !repeat_has_else(ast))
    {
      // Nothing reaches this omitted else block, and None is not in phi_type.
      LLVMBuildUnreachable(c->builder);
      else_value = GEN_NOVALUE;
    } else {
      // A jumps-away loop produces no value: phi_type was never built and the
      // post block returns GEN_NOVALUE below, discarding whatever the else
      // clause evaluated to. So skip the cast rather than dereferencing a NULL
      // phi_type.
      if(has_phi)
      {
        ast_t* else_type = deferred_reify(reify, ast_type(else_clause),
          c->opt);
        else_value = gen_assign_cast(c, phi_type->use_type, else_value,
          else_type);
        ast_free_unattached(else_type);
      }

      else_from = LLVMGetInsertBlock(c->builder);
      LLVMBuildBr(c->builder, post_block);
    }
  }

  // post
  if(ast_checkflag(ast, AST_FLAG_JUMPS_AWAY))
  {
    // No statically reachable exit produces a value, so the post block needs an
    // explicit terminator even if an unreachable else clause branches into it.
    LLVMMoveBasicBlockAfter(post_block, LLVMGetInsertBlock(c->builder));
    LLVMPositionBuilderAtEnd(c->builder, post_block);
    LLVMBuildUnreachable(c->builder);
    return GEN_NOVALUE;
  }

  if(needed)
  {
    if(value != GEN_NOVALUE)
      LLVMAddIncoming(phi, &value, &body_from, 1);

    if(else_value != GEN_NOVALUE)
      LLVMAddIncoming(phi, &else_value, &else_from, 1);
  }

  if(LLVMGetFirstUse(LLVMBasicBlockAsValue(post_block)) == NULL)
  {
    if(needed)
    {
      pony_assert(LLVMCountIncoming(phi) == 0);
      LLVMInstructionEraseFromParent(phi);
    }

    LLVMDeleteBasicBlock(post_block);
    return GEN_NOVALUE;
  }

  LLVMMoveBasicBlockAfter(post_block, LLVMGetInsertBlock(c->builder));
  LLVMPositionBuilderAtEnd(c->builder, post_block);

  if(needed)
    return phi;

  return GEN_NOTNEEDED;
}

LLVMValueRef gen_recover(compile_t* c, ast_t* ast)
{
  ast_t* cap = ast_child(ast);
  ast_t* body = ast_childidx(ast, 1);

  ast_t* sole_child = ast_child(body);
  LLVMValueRef ret;
  if((sole_child != NULL) && (ast_sibling(sole_child) == NULL) &&
     ast_checkflag(sole_child, AST_FLAG_CONST_ARRAY) &&
     (ast_id(cap) == TK_VAL))
  {
    ret = gen_array_const(c, ast);
  }
  else
  {
    ret = gen_expr(c, body);
  }

  if(ret == GEN_NOVALUE)
    return GEN_NOVALUE;

  if(is_result_needed(ast, c->opt))
    ret = gen_expr_cast(c, ast, ret, ast_type(body));

  return ret;
}

// The frame that encloses `try_ast`, a try or with block: the frame before the
// one codegen_pushtry pushed for it.
static compile_frame_t* frame_outside(compile_t* c, ast_t* try_ast)
{
  for(compile_frame_t* f = c->frame; f != NULL; f = f->prev)
  {
    if(f->try_ast == try_ast)
      return f->prev;
  }

  pony_assert(0);
  return c->frame;
}

// Generate a try's then clause or a with block's dispose clause where a jump
// leaves `try_ast`. Its errors and jumps go where they would from the clause's
// own place: an error to the target outside the try, not to the try's else
// block, and a break or continue to the loop around the try, not the loop
// around the jump. Returns false after an error.
static bool gen_clause_outside(compile_t* c, ast_t* try_ast, ast_t* clause)
{
  compile_frame_t* frame = c->frame;
  compile_frame_t* outside = frame_outside(c, try_ast);
  LLVMBasicBlockRef error_target = frame->error_target;
  LLVMBasicBlockRef break_target = frame->break_target;
  LLVMBasicBlockRef break_novalue_target = frame->break_novalue_target;
  LLVMBasicBlockRef continue_target = frame->continue_target;

  frame->error_target = outside->error_target;
  frame->break_target = outside->break_target;
  frame->break_novalue_target = outside->break_novalue_target;
  frame->continue_target = outside->continue_target;
  LLVMValueRef value = gen_expr(c, clause);
  frame->error_target = error_target;
  frame->break_target = break_target;
  frame->break_novalue_target = break_novalue_target;
  frame->continue_target = continue_target;
  return value != NULL;
}

// Generate the then and dispose clauses that the jump `ast` runs on its way to
// its target. Returns false if the jump can't be generated after that. `result`
// is then the result for the jump: NULL after an error, or GEN_NOVALUE if a
// clause leaves no block to continue in, because a jump in it has taken the
// place of `ast`.
static bool gen_then_clauses(compile_t* c, ast_t* ast, LLVMValueRef* result)
{
  pony_assert(ast != NULL);

  for(ast_t* block = ast_jump_next_cleanup(ast, ast); block != NULL;
    block = ast_jump_next_cleanup(ast, block))
  {
    ast_t* clause = ast_childidx(block,
      (ast_id(block) == TK_DISPOSING_BLOCK) ? 1 : 2);

    if(!gen_clause_outside(c, block, clause))
    {
      *result = NULL;
      return false;
    }

    if(LLVMGetBasicBlockTerminator(LLVMGetInsertBlock(c->builder)) != NULL)
    {
      *result = GEN_NOVALUE;
      return false;
    }
  }

  return true;
}

LLVMValueRef gen_break(compile_t* c, ast_t* ast)
{
  ast_t* body = ast_child(ast);

  LLVMBasicBlockRef target;
  LLVMValueRef post_phi = NULL;
  LLVMValueRef value = NULL;
  bool needed = false;

  if(ast_id(body) == TK_NONE)
  {
    target = c->frame->break_novalue_target;
  } else {
    // Get the break target.
    target = c->frame->break_target;

    // Get the phi node.
    post_phi = LLVMGetFirstInstruction(target);
    needed = (post_phi != NULL) && LLVMIsAPHINode(post_phi);

    // Build the break value before the then clauses, so that a then clause
    // can't change what the value reads.
    value = gen_expr(c, body);

    if((value == NULL) || (value == GEN_NOVALUE))
      return value;

    if(needed)
    {
      // Cast it to the phi type if we need to.
      LLVMTypeRef phi_type = LLVMTypeOf(post_phi);
      ast_t* body_type = deferred_reify(c->frame->reify, ast_type(body),
        c->opt);
      value = gen_assign_cast(c, phi_type, value, body_type);
      ast_free_unattached(body_type);
    }

    if(value == NULL)
      return NULL;
  }

  LLVMValueRef result;

  if(!gen_then_clauses(c, ast, &result))
    return result;

  // Add break value to the post block phi node.
  if(needed)
  {
    LLVMBasicBlockRef insert_block = LLVMGetInsertBlock(c->builder);
    LLVMAddIncoming(post_phi, &value, &insert_block, 1);
  }

  // Jump to the break target.
  codegen_scope_lifetime_end(c);
  codegen_debugloc(c, ast);
  LLVMBuildBr(c->builder, target);
  codegen_debugloc(c, NULL);

  return GEN_NOVALUE;
}

LLVMValueRef gen_continue(compile_t* c, ast_t* ast)
{
  LLVMValueRef result;

  if(!gen_then_clauses(c, ast, &result))
    return result;

  // Jump to the continue target.
  codegen_scope_lifetime_end(c);
  codegen_debugloc(c, ast);
  LLVMBuildBr(c->builder, c->frame->continue_target);
  codegen_debugloc(c, NULL);

  return GEN_NOVALUE;
}

LLVMValueRef gen_return(compile_t* c, ast_t* ast)
{
  ast_t* expr = ast_child(ast);
  LLVMValueRef value = gen_expr(c, expr);

  if((value == NULL) || (value == GEN_NOVALUE))
    return value;

  LLVMValueRef result;

  if(!gen_then_clauses(c, ast, &result))
    return result;

  LLVMTypeRef f_type = LLVMGlobalGetValueType(codegen_fun(c));
  LLVMTypeRef r_type = LLVMGetReturnType(f_type);

  codegen_debugloc(c, ast);

  if(c->frame->is_partial)
  {
    if(r_type == c->i1)
    {
      // Partial class constructor: return false (no error).
      codegen_scope_lifetime_end(c);
      genfun_build_ret(c, LLVMConstInt(c->i1, 0, false));
    }
    else
    {
      // Partial value-returning: cast to unwrapped type, wrap with false.
      LLVMTypeRef unwrapped = LLVMStructGetTypeAtIndex(r_type, 0);
      ast_t* type = deferred_reify(c->frame->reify, ast_type(expr), c->opt);
      LLVMValueRef ret = gen_assign_cast(c, unwrapped, value, type);
      ast_free_unattached(type);
      gengc_exit_poll(c, ret, expr, NULL);
      codegen_scope_lifetime_end(c);
      ret = wrap_result(c, ret, LLVMConstInt(c->i1, 0, false));
      genfun_build_ret(c, ret);
    }
  }
  else if(LLVMGetTypeKind(r_type) != LLVMVoidTypeKind)
  {
    ast_t* type = deferred_reify(c->frame->reify, ast_type(expr), c->opt);
    LLVMValueRef ret = gen_assign_cast(c, r_type, value, type);

    if(c->opt->mutate)
    {
      AST_GET_CHILDREN(c->frame->reify->ast,
        r_cap, r_id, r_typeparams, r_params, r_result_node);
      ast_t* r_result = deferred_reify(c->frame->reify, r_result_node,
        c->opt);
      ret = mutate_rvr(c, ast, ret, r_result, type);
      ast_free_unattached(r_result);
    }

    ast_free_unattached(type);

    gengc_exit_poll(c, ret, expr, NULL);
    codegen_scope_lifetime_end(c);
    genfun_build_ret(c, ret);
  } else {
    gengc_exit_poll(c, value, expr, NULL);
    codegen_scope_lifetime_end(c);
    genfun_build_ret_void(c);
  }

  codegen_debugloc(c, NULL);
  return GEN_NOVALUE;
}

// Continue after the try `ast` with the values that its body and its else
// clause give it. `body_from` and `else_from` are the blocks that they come from.
static LLVMValueRef finish_try(compile_t* c, ast_t* ast,
  compile_type_t* phi_type, LLVMBasicBlockRef post_block,
  LLVMValueRef body_value, LLVMBasicBlockRef body_from,
  LLVMValueRef else_value, LLVMBasicBlockRef else_from)
{
  // If the try jumps away, we return a sentinel value.
  if(ast_checkflag(ast, AST_FLAG_JUMPS_AWAY))
    return GEN_NOVALUE;

  if((body_value == GEN_NOVALUE) && (else_value == GEN_NOVALUE))
  {
    LLVMDeleteBasicBlock(post_block);
    return GEN_NOVALUE;
  }

  // Continue in the post block.
  LLVMMoveBasicBlockAfter(post_block, LLVMGetInsertBlock(c->builder));
  LLVMPositionBuilderAtEnd(c->builder, post_block);

  if(is_result_needed(ast, c->opt))
  {
    LLVMValueRef phi = LLVMBuildPhi(c->builder, phi_type->use_type, "");

    if(body_value != GEN_NOVALUE)
      LLVMAddIncoming(phi, &body_value, &body_from, 1);

    if(else_value != GEN_NOVALUE)
      LLVMAddIncoming(phi, &else_value, &else_from, 1);

    return phi;
  }

  return GEN_NOTNEEDED;
}

// Cast `value`, the value of `branch`, to the type of the phi that it goes to.
static LLVMValueRef cast_to_phi(compile_t* c, compile_type_t* phi_type,
  ast_t* branch, LLVMValueRef value)
{
  // After an error, `branch` can have no type: with a return in it, for example.
  if(value == NULL)
    return NULL;

  ast_t* type = deferred_reify(c->frame->reify, ast_type(branch), c->opt);
  value = gen_assign_cast(c, phi_type->use_type, value, type);
  ast_free_unattached(type);
  return value;
}

LLVMValueRef gen_try(compile_t* c, ast_t* ast)
{
  bool needed = is_result_needed(ast, c->opt);
  AST_GET_CHILDREN(ast, body, else_clause, then_clause);
  bool polls_branches = gengc_polls_branches(c, ast);

  deferred_reification_t* reify = c->frame->reify;

  compile_type_t* phi_type = NULL;

  // We will have no type if both branches have return statements.
  if(needed && !ast_checkflag(ast, AST_FLAG_JUMPS_AWAY))
  {
    ast_t* type = deferred_reify(reify, ast_type(ast), c->opt);
    phi_type = (compile_type_t*)reach_type(c->reach, type, c->opt)->c_type;
    ast_free_unattached(type);
  }

  LLVMBasicBlockRef block = LLVMGetInsertBlock(c->builder);
  LLVMBasicBlockRef else_block = codegen_block(c, "try_else");
  LLVMBasicBlockRef post_block = NULL;

  if(!ast_checkflag(ast, AST_FLAG_JUMPS_AWAY))
    post_block = codegen_block(c, "try_post");

  codegen_pushtry(c, else_block, ast);

  // Body block.
  LLVMPositionBuilderAtEnd(c->builder, block);
  LLVMValueRef body_value = gen_expr(c, body);

  if(body_value != GEN_NOVALUE)
  {
    if(needed)
      body_value = cast_to_phi(c, phi_type, body, body_value);

    if(body_value == NULL)
    {
      codegen_poptry(c);
      return NULL;
    }
  }

  // Pop before the then clause, so an error in it goes to the enclosing try.
  codegen_poptry(c);

  if(body_value != GEN_NOVALUE)
  {
    LLVMValueRef then_value = gen_expr(c, then_clause);

    if(then_value == NULL)
      return NULL;

    if(then_value == GEN_NOVALUE)
    {
      body_value = GEN_NOVALUE;
    } else {
      if(polls_branches)
        gengc_exit_poll(c, body_value, body, ast_type(ast));

      block = LLVMGetInsertBlock(c->builder);
      LLVMBuildBr(c->builder, post_block);
    }
  }

  // Nothing reaches the implicit else of a `try ... then` whose body has no
  // error point. Its None isn't in the type of the try.
  if(!try_has_else(ast))
  {
    LLVMMoveBasicBlockAfter(else_block, LLVMGetInsertBlock(c->builder));
    LLVMPositionBuilderAtEnd(c->builder, else_block);
    LLVMBuildUnreachable(c->builder);
    return finish_try(c, ast, phi_type, post_block, body_value, block,
      GEN_NOVALUE, NULL);
  }

  // Else block. Error-flag branches land here directly. An error in the else
  // clause runs the then clause and then leaves the try. The else clause gets
  // a frame for this try even when it can't error, so a jump in it finds the
  // error target outside the try.
  LLVMBasicBlockRef else_error_block = NULL;
  LLVMMoveBasicBlockAfter(else_block, LLVMGetInsertBlock(c->builder));
  LLVMPositionBuilderAtEnd(c->builder, else_block);

  if(ast_canerror(else_clause))
    else_error_block = codegen_block(c, "try_else_error");

  codegen_pushtry(c,
    (else_error_block != NULL) ? else_error_block : c->frame->error_target,
    ast);

  LLVMValueRef else_value = gen_expr(c, else_clause);

  if(else_value != GEN_NOVALUE)
  {
    if(needed)
      else_value = cast_to_phi(c, phi_type, else_clause, else_value);

    if(else_value == NULL)
    {
      codegen_poptry(c);
      return NULL;
    }
  }

  codegen_poptry(c);

  if(else_value != GEN_NOVALUE)
  {
    LLVMValueRef then_value = gen_expr(c, then_clause);

    if(then_value == NULL)
      return NULL;

    if(then_value == GEN_NOVALUE)
    {
      else_value = GEN_NOVALUE;
    } else {
      if(polls_branches)
        gengc_exit_poll(c, else_value, else_clause, ast_type(ast));

      else_block = LLVMGetInsertBlock(c->builder);
      LLVMBuildBr(c->builder, post_block);
    }
  }

  if(else_error_block != NULL)
  {
    LLVMMoveBasicBlockAfter(else_error_block, LLVMGetInsertBlock(c->builder));
    LLVMPositionBuilderAtEnd(c->builder, else_error_block);
    LLVMValueRef then_value = gen_expr(c, then_clause);

    if(then_value == NULL)
      return NULL;

    if(then_value != GEN_NOVALUE)
    {
      // Ending lifetimes on this path must not stop the path after the try
      // from ending them.
      bool early_termination = c->frame->early_termination;
      gen_error(c, ast);
      c->frame->early_termination = early_termination;
    }
  }

  return finish_try(c, ast, phi_type, post_block, body_value, block, else_value,
    else_block);
}

LLVMValueRef gen_disposing_block_can_error(compile_t* c, ast_t* ast)
{
  bool needed = is_result_needed(ast, c->opt);
  AST_GET_CHILDREN(ast, body, dispose_clause);

  deferred_reification_t* reify = c->frame->reify;

  compile_type_t* phi_type = NULL;

  // We will have no type if our body has a return statement
  if(needed && !ast_checkflag(ast, AST_FLAG_JUMPS_AWAY))
  {
    ast_t* type = deferred_reify(reify, ast_type(ast), c->opt);
    phi_type = (compile_type_t*)reach_type(c->reach, type, c->opt)->c_type;
    ast_free_unattached(type);
  }

  LLVMBasicBlockRef block = LLVMGetInsertBlock(c->builder);
  LLVMBasicBlockRef else_block = NULL;
  LLVMBasicBlockRef post_block = NULL;

  else_block = codegen_block(c, "disposing_block_else");

  if(!ast_checkflag(ast, AST_FLAG_JUMPS_AWAY))
    post_block = codegen_block(c, "disposing_block_post");

  codegen_pushtry(c, else_block, ast);

  // Body block.
  LLVMPositionBuilderAtEnd(c->builder, block);
  LLVMValueRef body_value = gen_expr(c, body);

  if(body_value != GEN_NOVALUE)
  {
    if(needed)
      body_value = cast_to_phi(c, phi_type, body, body_value);

    if(body_value == NULL)
    {
      codegen_poptry(c);
      return NULL;
    }
  }

  // Pop before the dispose clause, so an error in it doesn't run it again.
  codegen_poptry(c);

  if(body_value != GEN_NOVALUE)
  {
    LLVMValueRef disp_value = gen_expr(c, dispose_clause);

    if(disp_value == NULL)
      return NULL;

    if(disp_value == GEN_NOVALUE)
    {
      body_value = GEN_NOVALUE;
    } else {
      block = LLVMGetInsertBlock(c->builder);
      LLVMBuildBr(c->builder, post_block);
    }
  }

  // Else block. Error-flag branches land here directly.
  // Run the dispose clause and re-raise the error.
  LLVMMoveBasicBlockAfter(else_block, LLVMGetInsertBlock(c->builder));
  LLVMPositionBuilderAtEnd(c->builder, else_block);

  LLVMValueRef else_disp = gen_expr(c, dispose_clause);

  if(else_disp == NULL)
    return NULL;

  if(else_disp != GEN_NOVALUE)
  {
    // Ending lifetimes on this path must not stop the path after the block from
    // ending them.
    bool early_termination = c->frame->early_termination;
    gen_error(c, ast);
    c->frame->early_termination = early_termination;
  }

  // If we jump away, we return a sentinel value.
  if(ast_checkflag(ast, AST_FLAG_JUMPS_AWAY))
    return GEN_NOVALUE;

  if(body_value == GEN_NOVALUE)
  {
    LLVMDeleteBasicBlock(post_block);
    return GEN_NOVALUE;
  }

  LLVMMoveBasicBlockAfter(post_block, LLVMGetInsertBlock(c->builder));
  LLVMPositionBuilderAtEnd(c->builder, post_block);

  if(needed)
  {
    LLVMValueRef phi = LLVMBuildPhi(c->builder, phi_type->use_type, "");
    LLVMAddIncoming(phi, &body_value, &block, 1);
    return phi;
  }

  return GEN_NOTNEEDED;
}

LLVMValueRef gen_disposing_block_cant_error(compile_t* c, ast_t* ast)
{
  bool needed = is_result_needed(ast, c->opt);
  AST_GET_CHILDREN(ast, body, dispose_clause);

  deferred_reification_t* reify = c->frame->reify;

  compile_type_t* phi_type = NULL;

  // We will have no type if our body has a return statement
  if(needed && !ast_checkflag(ast, AST_FLAG_JUMPS_AWAY))
  {
    ast_t* type = deferred_reify(reify, ast_type(ast), c->opt);
    phi_type = (compile_type_t*)reach_type(c->reach, type, c->opt)->c_type;
    ast_free_unattached(type);
  }

  LLVMBasicBlockRef block = LLVMGetInsertBlock(c->builder);
  LLVMBasicBlockRef post_block = NULL;

  if(!ast_checkflag(ast, AST_FLAG_JUMPS_AWAY))
    post_block = codegen_block(c, "disposing_block_post");

  // A frame for this block, so a jump in the body finds the error target
  // outside it.
  codegen_pushtry(c, c->frame->error_target, ast);

  // Body block.
  LLVMPositionBuilderAtEnd(c->builder, block);
  LLVMValueRef body_value = gen_expr(c, body);

  if(body_value != GEN_NOVALUE)
  {
    if(needed)
      body_value = cast_to_phi(c, phi_type, body, body_value);

    if(body_value == NULL)
    {
      codegen_poptry(c);
      return NULL;
    }
  }

  codegen_poptry(c);

  if(body_value != GEN_NOVALUE)
  {
    LLVMValueRef disp_value = gen_expr(c, dispose_clause);

    if(disp_value == NULL)
      return NULL;

    if(disp_value == GEN_NOVALUE)
    {
      body_value = GEN_NOVALUE;
    } else {
      block = LLVMGetInsertBlock(c->builder);
      LLVMBuildBr(c->builder, post_block);
    }
  }

  // If we jump away, we return a sentinel value.
  if(ast_checkflag(ast, AST_FLAG_JUMPS_AWAY))
    return GEN_NOVALUE;

  if(body_value == GEN_NOVALUE)
  {
    LLVMDeleteBasicBlock(post_block);
    return GEN_NOVALUE;
  }

  LLVMMoveBasicBlockAfter(post_block, LLVMGetInsertBlock(c->builder));
  LLVMPositionBuilderAtEnd(c->builder, post_block);

  if(needed)
  {
    LLVMValueRef phi = LLVMBuildPhi(c->builder, phi_type->use_type, "");
    LLVMAddIncoming(phi, &body_value, &block, 1);
    return phi;
  }

  return GEN_NOTNEEDED;
}

LLVMValueRef gen_disposing_block(compile_t* c, ast_t* ast)
{
  if(ast_canerror(ast))
    return gen_disposing_block_can_error(c, ast);
  else
    return gen_disposing_block_cant_error(c, ast);
}

// Raise an error: branch to the error target, or leave the function. The
// target runs the then and dispose clauses that the error leaves.
LLVMValueRef gen_error(compile_t* c, ast_t* ast)
{
  codegen_scope_lifetime_end(c);
  codegen_debugloc(c, ast);

  if(c->frame->error_target != NULL)
  {
    // Inside a try block: branch to the error handler.
    LLVMBuildBr(c->builder, c->frame->error_target);
  }
  else
  {
    pony_assert(c->frame->is_partial);
    gengc_error_exit_poll(c);

    // Propagate error: return error tuple. The enclosing function is partial,
    // so its return type is {T, i1} or i1.
    LLVMTypeRef f_type = LLVMGlobalGetValueType(codegen_fun(c));
    LLVMTypeRef r_type = LLVMGetReturnType(f_type);

    if(r_type == c->i1)
    {
      genfun_build_ret(c, LLVMConstInt(c->i1, 1, false));
    }
    else
    {
      LLVMValueRef undef_val =
        LLVMGetUndef(LLVMStructGetTypeAtIndex(r_type, 0));
      LLVMValueRef ret = wrap_result(c, undef_val,
        LLVMConstInt(c->i1, 1, false));
      genfun_build_ret(c, ret);
    }
  }

  codegen_debugloc(c, NULL);

  return GEN_NOVALUE;
}

void attach_branchweights_metadata(LLVMContextRef ctx, LLVMValueRef branch,
   unsigned int weights[], unsigned int count)
{
  size_t alloc_index = ponyint_pool_index((count + 1) * sizeof(LLVMValueRef));

  LLVMValueRef* params = (LLVMValueRef*)ponyint_pool_alloc(alloc_index);

  const char str[] = "branch_weights";
  params[0] = LLVMMDStringInContext(ctx, str, sizeof(str) - 1);

  for(size_t i = 0; i < count; i++)
    params[i+1] = LLVMConstInt(LLVMInt32TypeInContext(ctx), weights[i], false);

  LLVMValueRef metadata = LLVMMDNodeInContext(ctx, params, count + 1);
  const char id[] = "prof";
  LLVMSetMetadata(branch,
    LLVMGetMDKindIDInContext(ctx, id, sizeof(id) - 1), metadata);

  ponyint_pool_free(alloc_index, params);
}

void handle_branch_prediction_default(LLVMContextRef ctx, LLVMValueRef branch,
  ast_t* ast, compile_t* c)
{
  if(ast_has_annotation(ast, "likely", c->opt->strtab))
  {
    unsigned int weights[] =
      {PONY_BRANCHWEIGHT_LIKELY, PONY_BRANCHWEIGHT_UNLIKELY};
    attach_branchweights_metadata(ctx, branch, weights, 2);
  } else if(ast_has_annotation(ast, "unlikely", c->opt->strtab)) {
    unsigned int weights[] =
      {PONY_BRANCHWEIGHT_UNLIKELY, PONY_BRANCHWEIGHT_LIKELY};
    attach_branchweights_metadata(ctx, branch, weights, 2);
  }
}
