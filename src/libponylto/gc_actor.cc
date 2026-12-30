#include "gc_actor.h"
#include "../common/lto_attributes.h"
#include "../common/runtime_names.h"

#include <llvm/ADT/SmallPtrSet.h>
#include <llvm/Analysis/LoopInfo.h>
#include <llvm/Analysis/TargetTransformInfo.h>
#include <llvm/IR/Constants.h>
#include <llvm/IR/DebugInfoMetadata.h>
#include <llvm/IR/Dominators.h>
#include <llvm/IR/InstIterator.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/Module.h>
#include <llvm/Transforms/Utils/Cloning.h>
#include <llvm/Transforms/Utils/ValueMapper.h>

#include <utility>

using namespace llvm;

namespace pony {

static constexpr const char* gc_actor_copy_name =
  PONY_GC_ACTOR_NAME ".gc_actor_copy";
static constexpr const char* pony_ctx_copy_name = "pony_ctx.gc_ctx_copy";

static DebugLoc synthetic_loc(const Function& F)
{
  if(F.getSubprogram() == nullptr)
    return DebugLoc();
  return DebugLoc(DILocation::get(F.getContext(), 0, 0, F.getSubprogram()));
}

static bool is_gc_actor_fn(const Function* fn, const Function* actor_fn)
{
  return fn != nullptr &&
    (fn == actor_fn || fn->hasFnAttribute(PONY_ATTR_GC_ACTOR_COPY));
}

static bool is_pony_ctx_fn(const Function* fn, const Function* ctx_fn)
{
  return fn != nullptr &&
    (fn == ctx_fn || fn->hasFnAttribute(PONY_ATTR_PONY_CTX_COPY));
}

static bool module_has_gc_actor_or_ctx_uses(const Module& M,
  const Function* actor_fn, const Function* ctx_fn)
{
  if(actor_fn != nullptr && !actor_fn->use_empty())
    return true;
  if(ctx_fn != nullptr && !ctx_fn->use_empty())
    return true;
  for(const Function& fn : M)
  {
    if((fn.hasFnAttribute(PONY_ATTR_GC_ACTOR_COPY) ||
      fn.hasFnAttribute(PONY_ATTR_PONY_CTX_COPY)) && !fn.use_empty())
      return true;
  }
  return false;
}

static Function* preserve_for_lto(Function* fn, const char* copy_name,
  const char* copy_attr, ArrayRef<CallInst*> calls)
{
  if(!fn->hasAvailableExternallyLinkage())
    return fn;

  // ThinLTO drops available_externally bodies before InlineGcActor runs.
  // Clone instead of internalizing when address-taken so pointer identity
  // stays on the public symbol.
  if(!fn->hasAddressTaken())
  {
    fn->setComdat(nullptr);
    fn->setLinkage(GlobalValue::InternalLinkage);
    return fn;
  }

  ValueToValueMapTy vmap;
  Function* copy = CloneFunction(fn, vmap);
  copy->setName(copy_name);
  copy->setComdat(nullptr);
  copy->setLinkage(GlobalValue::InternalLinkage);
  copy->addFnAttr(copy_attr);
  for(CallInst* call : calls)
    call->setCalledFunction(copy);
  return copy;
}

PreservedAnalyses KeepGcActor::run(Module &M, ModuleAnalysisManager&)
{
  Function* actor_fn = M.getFunction(PONY_GC_ACTOR_NAME);
  if(actor_fn == nullptr || actor_fn->use_empty())
    return PreservedAnalyses::all();

  bool actor_defined = !actor_fn->isDeclaration();
  Function* ctx_fn = M.getFunction("pony_ctx");
  bool hold_ctx = ctx_fn != nullptr && !ctx_fn->isDeclaration();

  SmallVector<CallInst*, 16> actor_calls;
  SmallPtrSet<Function*, 16> actor_callers;

  for(User* user : actor_fn->users())
  {
    auto* call = dyn_cast<CallInst>(user);
    if(call == nullptr || call->getCalledFunction() != actor_fn ||
      call->getFunction()->hasOptNone())
      continue;

    actor_callers.insert(call->getFunction());
    if(actor_defined)
    {
      call->setIsNoInline();
      actor_calls.push_back(call);
    }
  }

  if(actor_callers.empty())
    return PreservedAnalyses::all();

  SmallVector<CallInst*, 16> ctx_calls;
  if(hold_ctx)
  {
    for(User* user : ctx_fn->users())
    {
      auto* ctx_call = dyn_cast<CallInst>(user);
      if(ctx_call == nullptr || ctx_call->getCalledFunction() != ctx_fn ||
        ctx_call->arg_size() != 0 ||
        !actor_callers.contains(ctx_call->getFunction()))
        continue;
      ctx_call->setIsNoInline();
      ctx_calls.push_back(ctx_call);
    }
  }

  bool changed = !actor_calls.empty() || !ctx_calls.empty();

  // Keep ponyint_become uninlined (matching PONY_NOINLINE in
  // src/libponyrt/actor/actor.c) so CGSCC inlining cannot hide actor switches
  // from InlineGcActor.
  if(Function* become_fn = M.getFunction(PONY_BECOME_NAME);
    become_fn != nullptr && !become_fn->isDeclaration() &&
    !become_fn->hasFnAttribute(Attribute::NoInline))
  {
    become_fn->addFnAttr(Attribute::NoInline);
    changed = true;
  }

  if(!changed)
    return PreservedAnalyses::all();

  if(!actor_calls.empty())
  {
    Function* held_actor = preserve_for_lto(actor_fn, gc_actor_copy_name,
      PONY_ATTR_GC_ACTOR_COPY, actor_calls);
    // Stop CGSCC ArgumentPromotion from moving the ctx->current load into call
    // sites while held_actor stays uninlined. NoIPA stays on held_actor because
    // InlineGcActor is a function pass; codegen_set_runtime_attrs supplies its
    // attributes and gc_call_redirect.h skips it before checking NoIPA.
    held_actor->addFnAttr(Attribute::NoIPA);
  }

  if(!ctx_calls.empty())
    preserve_for_lto(ctx_fn, pony_ctx_copy_name, PONY_ATTR_PONY_CTX_COPY,
      ctx_calls);

  return PreservedAnalyses::none();
}

InlineGcActor::InlineGcActor(bool unswitch_hoisted_loops)
  : unswitch_hoisted_loops(unswitch_hoisted_loops),
    early_cse(/*UseMemorySSA=*/true)
{}

static BasicBlock* outer_loop_dest(Loop* L, const BasicBlock* from,
  const DominatorTree& DT, const LoopInfo& LI)
{
  while(L->getParentLoop() != nullptr)
    L = L->getParentLoop();

  BasicBlock* dest = L->getLoopPreheader();
  if(dest == nullptr)
  {
    DomTreeNode* node = DT.getNode(L->getHeader());
    if(node == nullptr || node->getIDom() == nullptr)
      return nullptr;
    dest = node->getIDom()->getBlock();
  }

  while(Loop* outer = LI.getLoopFor(dest))
  {
    if(BasicBlock* pre = outer->getLoopPreheader())
      dest = pre;
    else if(DomTreeNode* node = DT.getNode(outer->getHeader());
      node != nullptr && node->getIDom() != nullptr)
      dest = node->getIDom()->getBlock();
    else
      return nullptr;
  }

  return DT.dominates(dest, from) ? dest : nullptr;
}

static BasicBlock::iterator first_non_alloca_insertion_pt(BasicBlock* dest,
  const Function& F)
{
  BasicBlock::iterator insert_pt = dest->getFirstInsertionPt();
  if(insert_pt == dest->end())
    return insert_pt;
  if(dest == &F.getEntryBlock())
  {
    while(insert_pt != dest->end() && isa<AllocaInst>(&*insert_pt))
      ++insert_pt;
  }
  return insert_pt;
}

static bool is_dominated_outside_loop(const CallInst* call,
  ArrayRef<CallInst*> calls, const DominatorTree& DT, const LoopInfo& LI)
{
  for(CallInst* dom : calls)
  {
    if(dom != call && LI.getLoopFor(dom->getParent()) == nullptr &&
      DT.dominates(dom, call))
      return true;
  }
  return false;
}

static void hoist_call_to(CallInst* call, BasicBlock::iterator insert_pt,
  const Function& F)
{
  if(&*insert_pt != call)
    call->moveBefore(insert_pt);
  call->dropPoisonGeneratingAnnotations();
  call->dropUBImplyingAttrsAndUnknownMetadata();
  call->setDebugLoc(synthetic_loc(F));
}

static void merge_call_into(CallInst* call, CallInst* dom,
  SmallVectorImpl<CallInst*>* held_list = nullptr)
{
  Function* dom_callee = dom->getCalledFunction();
  Function* call_callee = call->getCalledFunction();
  if(dom_callee != nullptr && dom_callee->isDeclaration() &&
    call_callee != nullptr && !call_callee->isDeclaration() &&
    dom->getFunctionType() == call_callee->getFunctionType())
  {
    dom->setCalledFunction(call_callee);
    dom_callee = call_callee;
  }
  if(call->isNoInline() && dom_callee != nullptr &&
    !dom_callee->isDeclaration())
  {
    bool was_noinline = dom->isNoInline();
    dom->setIsNoInline();
    if(!was_noinline && held_list != nullptr &&
      !llvm::is_contained(*held_list, dom))
      held_list->push_back(dom);
  }
  call->replaceAllUsesWith(dom);
  call->eraseFromParent();
}

static bool merge_dominated_calls(ArrayRef<CallInst*> calls,
  const DominatorTree& DT, SmallPtrSetImpl<CallInst*>& erased,
  SmallVectorImpl<CallInst*>* held_list = nullptr)
{
  // Merge only dominated calls so sibling branches do not speculate a load.
  SmallVector<std::pair<CallInst*, CallInst*>, 8> to_merge;
  for(CallInst* call : calls)
  {
    CallInst* dom = nullptr;
    for(CallInst* candidate : calls)
    {
      if(candidate == call || !DT.dominates(candidate, call))
        continue;
      if(dom == nullptr || DT.dominates(candidate, dom))
        dom = candidate;
    }
    if(dom != nullptr)
    {
      to_merge.push_back({call, dom});
      erased.insert(call);
    }
  }

  for(auto [call, dom] : to_merge)
    merge_call_into(call, dom, held_list);

  return !to_merge.empty();
}

static bool hoist_and_merge_actor_calls(Function& F,
  SmallVectorImpl<CallInst*>& actor_calls,
  SmallVectorImpl<CallInst*>& all_ctx_calls,
  SmallVectorImpl<CallInst*>& held_ctx_calls,
  const Function* ctx_fn, FunctionAnalysisManager& AM,
  bool& removed_from_loop)
{
  DominatorTree& DT = AM.getResult<DominatorTreeAnalysis>(F);
  LoopInfo& LI = AM.getResult<LoopAnalysis>(F);

  Value* dispatch_ctx = (F.getName().ends_with("$Dispatch") &&
    F.arg_size() > 0 && F.getArg(0)->getType()->isPointerTy()) ?
    F.getArg(0) : nullptr;

  bool changed = false;

  // Canonicalize reachable pony_ctx() calls first so hoisted actor calls can
  // reuse them.
  if(!all_ctx_calls.empty())
  {
    SmallVector<CallInst*, 8> reachable_ctx;
    for(CallInst* c : all_ctx_calls)
    {
      if(DT.isReachableFromEntry(c->getParent()))
        reachable_ctx.push_back(c);
    }

    if(dispatch_ctx != nullptr)
    {
      SmallPtrSet<CallInst*, 8> erased_ctx;
      for(CallInst* c : reachable_ctx)
      {
        c->replaceAllUsesWith(dispatch_ctx);
        c->eraseFromParent();
        erased_ctx.insert(c);
        changed = true;
      }
      if(!erased_ctx.empty())
      {
        llvm::erase_if(all_ctx_calls,
          [&](CallInst* c) { return erased_ctx.contains(c); });
        llvm::erase_if(held_ctx_calls,
          [&](CallInst* c) { return erased_ctx.contains(c); });
      }
    }
    else if(!reachable_ctx.empty())
    {
      for(CallInst* c : reachable_ctx)
      {
        Loop* L = LI.getLoopFor(c->getParent());
        if(L == nullptr || is_dominated_outside_loop(c, reachable_ctx, DT, LI))
          continue;

        BasicBlock* dest = outer_loop_dest(L, c->getParent(), DT, LI);
        if(dest == nullptr)
          continue;

        BasicBlock::iterator insert_pt = first_non_alloca_insertion_pt(dest, F);
        if(insert_pt == dest->end())
          continue;
        hoist_call_to(c, insert_pt, F);
        changed = true;
      }

      SmallPtrSet<CallInst*, 8> erased_ctx;
      if(merge_dominated_calls(reachable_ctx, DT, erased_ctx, &held_ctx_calls))
      {
        changed = true;
        llvm::erase_if(all_ctx_calls,
          [&](CallInst* c) { return erased_ctx.contains(c); });
        llvm::erase_if(held_ctx_calls,
          [&](CallInst* c) { return erased_ctx.contains(c); });
      }
    }
  }

  auto as_ctx_call = [&](Value* v) -> CallInst* {
    auto* call = dyn_cast_or_null<CallInst>(v);
    if(call == nullptr || call->arg_size() != 0)
      return nullptr;
    if(is_pony_ctx_fn(call->getCalledFunction(), ctx_fn))
      return call;
    return nullptr;
  };

  auto check_thread_ctx = [&](Value* root,
    CallInst** ctx_leaf = nullptr) -> bool {
    SmallPtrSet<const Value*, 8> visited;
    SmallVector<Value*, 8> work{root};
    bool saw_leaf = false;
    while(!work.empty())
    {
      Value* v = work.pop_back_val();
      if(v == nullptr || isa<UndefValue>(v) || isa<ConstantPointerNull>(v))
        return false;
      if(!visited.insert(v).second)
        continue;
      if(v == dispatch_ctx)
      {
        saw_leaf = true;
        continue;
      }
      if(CallInst* leaf = as_ctx_call(v))
      {
        if(ctx_leaf != nullptr && *ctx_leaf == nullptr)
          *ctx_leaf = leaf;
        saw_leaf = true;
        continue;
      }
      if(auto* phi = dyn_cast<PHINode>(v))
      {
        if(phi->getNumIncomingValues() == 0)
          return false;
        for(Value* in : phi->incoming_values())
          work.push_back(in);
        continue;
      }
      if(auto* sel = dyn_cast<SelectInst>(v))
      {
        work.push_back(sel->getTrueValue());
        work.push_back(sel->getFalseValue());
        continue;
      }
      return false;
    }
    return saw_leaf;
  };

  SmallVector<CallInst*, 8> thread_calls;
  for(CallInst* call : actor_calls)
  {
    if(call->arg_size() == 1 && DT.isReachableFromEntry(call->getParent()) &&
      check_thread_ctx(call->getArgOperand(0)))
      thread_calls.push_back(call);
  }
  if(thread_calls.empty())
    return changed;

  for(CallInst* call : thread_calls)
  {
    Loop* L = LI.getLoopFor(call->getParent());
    if(L == nullptr)
      continue;

    if(is_dominated_outside_loop(call, thread_calls, DT, LI))
    {
      removed_from_loop = true;
      continue;
    }

    BasicBlock* dest = outer_loop_dest(L, call->getParent(), DT, LI);
    if(dest == nullptr)
      continue;

    BasicBlock::iterator insert_pt = dest->getFirstInsertionPt();
    if(insert_pt == dest->end())
      continue;

    Value* ctx = nullptr;
    if(dispatch_ctx != nullptr)
    {
      ctx = dispatch_ctx;
    }
    else
    {
      Value* own = call->getArgOperand(0);
      if(auto* own_inst = dyn_cast<Instruction>(own);
        own_inst != nullptr && !own_inst->isTerminator() &&
        (own_inst->getParent() == dest ||
          DT.properlyDominates(own_inst->getParent(), dest)))
      {
        ctx = own;
      }
      else
      {
        for(CallInst* c : all_ctx_calls)
        {
          if(c->getParent() == dest ||
            DT.properlyDominates(c->getParent(), dest))
          {
            ctx = c;
            break;
          }
        }
      }
    }

    if(ctx != nullptr)
    {
      if(auto* ctx_inst = dyn_cast<Instruction>(ctx);
        ctx_inst != nullptr && ctx_inst->getParent() == dest)
      {
        if(!isa<PHINode>(ctx_inst))
          insert_pt = std::next(ctx_inst->getIterator());
      }
      else
      {
        insert_pt = first_non_alloca_insertion_pt(dest, F);
      }
    }
    else
    {
      CallInst* leaf = nullptr;
      check_thread_ctx(call->getArgOperand(0), &leaf);
      if(leaf == nullptr || !DT.dominates(dest, leaf->getParent()))
        continue;
      insert_pt = first_non_alloca_insertion_pt(dest, F);
      hoist_call_to(leaf, insert_pt, F);
      ctx = leaf;
      insert_pt = std::next(leaf->getIterator());
    }

    hoist_call_to(call, insert_pt, F);
    call->setArgOperand(0, ctx);
    removed_from_loop = true;
    changed = true;
  }

  SmallPtrSet<CallInst*, 8> erased;
  if(merge_dominated_calls(thread_calls, DT, erased))
  {
    changed = true;
    llvm::erase_if(actor_calls,
      [&](CallInst* call) { return erased.contains(call); });
  }

  return changed;
}

PreservedAnalyses InlineGcActor::run(Function &F, FunctionAnalysisManager &AM)
{
  if(F.hasOptNone())
    return PreservedAnalyses::all();

  Module* M = F.getParent();
  Function* actor_fn = M->getFunction(PONY_GC_ACTOR_NAME);
  Function* ctx_fn = M->getFunction("pony_ctx");
  if(!module_has_gc_actor_or_ctx_uses(*M, actor_fn, ctx_fn))
    return PreservedAnalyses::all();

  Function* become_fn = M->getFunction(PONY_BECOME_NAME);

  SmallVector<CallInst*, 8> actor_calls;
  SmallVector<CallInst*, 8> all_ctx_calls;
  SmallVector<CallInst*, 8> held_ctx_calls;
  bool has_become = false;

  for(Instruction& inst : instructions(F))
  {
    auto* call_base = dyn_cast<CallBase>(&inst);
    if(call_base == nullptr)
      continue;
    if(become_fn != nullptr &&
      call_base->getCalledOperand()->stripPointerCasts() == become_fn)
    {
      has_become = true;
      continue;
    }
    const Function* callee = call_base->getCalledFunction();
    if(callee == nullptr)
      continue;
    auto* call = dyn_cast<CallInst>(call_base);
    if(call == nullptr)
      continue;
    if(is_gc_actor_fn(callee, actor_fn))
    {
      actor_calls.push_back(call);
    }
    else if(is_pony_ctx_fn(callee, ctx_fn) && call->arg_size() == 0)
    {
      all_ctx_calls.push_back(call);
      if(call->isNoInline())
        held_ctx_calls.push_back(call);
    }
  }

  if(actor_calls.empty() && held_ctx_calls.empty())
    return PreservedAnalyses::all();

  bool changed = false;
  bool removed_from_loop = false;
  bool can_hoist = F.hasFnAttribute(PONY_ATTR_GENERATED) &&
    !F.hasFnAttribute(PONY_ATTR_GC_TAIL_DISPATCH) &&
    F.getName() != "main" && !has_become;
  bool trivial_entry = actor_calls.size() <= 1 &&
    (actor_calls.empty() ||
      actor_calls[0]->getParent() == &F.getEntryBlock()) &&
    all_ctx_calls.size() <= 1 &&
    (all_ctx_calls.empty() ||
      all_ctx_calls[0]->getParent() == &F.getEntryBlock()) &&
    !F.getName().ends_with("$Dispatch");

  if(can_hoist && !trivial_entry)
  {
    changed |= hoist_and_merge_actor_calls(F, actor_calls, all_ctx_calls,
      held_ctx_calls, ctx_fn, AM, removed_from_loop);
  }

  TargetTransformInfo& TTI = AM.getResult<TargetIRAnalysis>(F);
  bool inlined = false;
  bool cfg_changed = false;

  auto release_and_inline = [&](SmallVectorImpl<CallInst*>& calls,
    Function* canonical_fn, bool erase_dead)
  {
    for(CallInst* call : calls)
    {
      if(!call->isNoInline())
        continue;
      if(erase_dead && call->use_empty())
      {
        call->eraseFromParent();
        changed = true;
        continue;
      }
      Function* callee = call->getCalledFunction();
      if(callee == nullptr || callee->isDeclaration())
        continue;
      call->removeFnAttr(Attribute::NoInline);
      changed = true;
      if(!TTI.areInlineCompatible(&F, callee))
      {
        if(canonical_fn != nullptr && callee != canonical_fn)
          call->setCalledFunction(canonical_fn);
        continue;
      }
      if(F.getSubprogram() != nullptr && !call->getDebugLoc())
        call->setDebugLoc(synthetic_loc(F));
      size_t blocks_before = F.size();
      bool single_block_callee = callee->size() == 1 &&
        isa<ReturnInst>(callee->getEntryBlock().getTerminator());
      InlineFunctionInfo info;
      if(InlineFunction(*call, info).isSuccess())
      {
        inlined = true;
        if(!single_block_callee || F.size() != blocks_before)
          cfg_changed = true;
      }
      else if(canonical_fn != nullptr && callee != canonical_fn)
      {
        call->setCalledFunction(canonical_fn);
      }
    }
  };

  release_and_inline(actor_calls, actor_fn, /*erase_dead=*/false);
  release_and_inline(held_ctx_calls, ctx_fn, /*erase_dead=*/true);

  if(!changed)
    return PreservedAnalyses::all();

  PreservedAnalyses PA;
  if(inlined)
  {
    if(cfg_changed)
    {
      AM.invalidate(F, PreservedAnalyses::none());
    }
    else
    {
      PreservedAnalyses inline_pa;
      inline_pa.preserveSet<CFGAnalyses>();
      AM.invalidate(F, inline_pa);
    }
    PA = early_cse.run(F, AM);
    if(PA.areAllPreserved())
      PA = PreservedAnalyses::allInSet<AllAnalysesOn<Function>>();
  }
  else
  {
    PA.preserveSet<CFGAnalyses>();
  }

  if(unswitch_hoisted_loops && removed_from_loop)
  {
    AM.invalidate(F, PA);
    PreservedAnalyses unswitch_pa = unswitch.run(F, AM);
    if(!unswitch_pa.areAllPreserved())
      PA = unswitch_pa;
  }

  return PA;
}

} // namespace pony
