#include "gc_calls.h"
#include "../common/gc_call_redirect.h"
#include "../common/lto_attributes.h"
#include "../common/lto_metadata.h"

#include <llvm/ADT/SmallVector.h>
#include <llvm/Analysis/TargetLibraryInfo.h>
#include <llvm/IR/InlineAsm.h>
#include <llvm/IR/Module.h>

using namespace llvm;

namespace pony {

bool isGcRootBorrow(const CallBase& call)
{
  return gc_redirect::is_gc_root_borrow(call);
}

bool isGcRecord(const CallBase& call)
{
  return gc_redirect::is_gc_record(call);
}

bool cleanupDeadGcFrames(Module& module, ArrayRef<WeakTrackingVH> seeds)
{
  return gc_redirect::cleanup_dead_gc_frames(module, seeds);
}

bool isGcFinishRoots(const Function* callee)
{
  return gc_redirect::is_gc_finish_roots(callee);
}

bool isGcCollectionEnd(const Function* callee)
{
  return gc_redirect::is_gc_collection_end(callee);
}

bool isGcPoll(const Function* callee)
{
  return gc_redirect::is_gc_poll(callee);
}

bool isAllocationFunction(const Function* callee)
{
  return gc_redirect::is_allocation_function(callee);
}

// Whether `call` passes the C library clause of the call rule.
static bool is_library_call(const CallBase& call,
  const TargetLibraryInfo& library)
{
  LibFunc function;
  return library.getLibFunc(call, function) && library.has(function) &&
    call.getMemoryEffects().onlyAccessesInaccessibleOrArgMem();
}

bool beginsGcCollection(const CallBase& call)
{
  for(const User* user : call.users())
  {
    auto* end = dyn_cast<CallBase>(user);
    if(end != nullptr && isGcCollectionEnd(end->getCalledFunction()) &&
      end->arg_size() > 0 && end->getArgOperand(0) == &call)
      return true;
  }
  return false;
}

bool passesCallRule(const CallBase& call, const TargetLibraryInfo& library)
{
  const Function* callee = call.getCalledFunction();
  if(isAllocationFunction(callee))
    return false;
  if(isGcCollectionEnd(callee) || isGcRootBorrow(call) || isGcRecord(call) ||
    beginsGcCollection(call))
    return true;
  return callee != nullptr &&
    (callee->isIntrinsic() || callee->hasFnAttribute(PONY_ATTR_NOALLOC) ||
      call.onlyReadsMemory() || is_library_call(call, library));
}

PreservedAnalyses OptimizeGcCalls::run(Module& module, ModuleAnalysisManager&)
{
  bool changed = false;
  SmallVector<WeakTrackingVH, 16> dead_frame_seeds;
  if(!early && module.getModuleFlag(PONY_MODULE_FLAG_MIDBEHAVIOR_GC) != nullptr)
  {
    auto* ptr = PointerType::getUnqual(module.getContext());
    auto* identity = InlineAsm::get(FunctionType::get(ptr, {ptr}, false),
      "", "=r,0", true);
    SmallVector<CallInst*> borrows;
    for(Use& use : identity->uses())
    {
      auto* call = dyn_cast<CallInst>(use.getUser());
      if(call != nullptr && call->isCallee(&use) &&
        call->getModule() == &module && isGcRootBorrow(*call))
        borrows.push_back(call);
    }
    for(CallInst* call : borrows)
    {
      Value* operand = call->getArgOperand(0);
      if(call->use_empty() &&
        (isa<Instruction>(operand) || isa<Constant>(operand)))
        dead_frame_seeds.push_back(operand);
      call->replaceAllUsesWith(operand);
      call->eraseFromParent();
      changed = true;
    }
  }
  SmallVector<std::pair<Function*, Function*>, 32> pair_list;
  gc_redirect::collect_gc_pairs(module, pair_list);
  changed |= gc_redirect::optimize_gc_pairs(pair_list, early,
    [&](Module*, Value* seed) { dead_frame_seeds.push_back(seed); });
  changed |= cleanupDeadGcFrames(module, dead_frame_seeds);
  return changed ? PreservedAnalyses::none() : PreservedAnalyses::all();
}

} // namespace pony
