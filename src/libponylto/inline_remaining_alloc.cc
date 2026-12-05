#include "inline_remaining_alloc.h"

#include <llvm/ADT/SmallVector.h>
#include <llvm/IR/InstrTypes.h>
#include <llvm/IR/Module.h>
#include <llvm/Transforms/Utils/Cloning.h>

using namespace llvm;

namespace pony {

PreservedAnalyses InlineRemainingAllocPass::run(Module &M,
  ModuleAnalysisManager &)
{
  SmallVector<Function*, 3> targets;

  for(auto *name :
    {"pony_alloc", "pony_alloc_small", "pony_alloc_small_shared_start"})
  {
    if(Function *F = M.getFunction(name))
      targets.push_back(F);
  }

  if(targets.empty())
    return PreservedAnalyses::all();

  for(Function *F : targets)
  {
    F->removeFnAttr(Attribute::NoInline);
    F->addFnAttr(Attribute::AlwaysInline);
  }

  bool changed = false;

  for(Function *F : targets)
  {
    SmallVector<CallBase*, 8> calls;

    for(User *U : F->users())
    {
      if(auto *CB = dyn_cast<CallBase>(U))
      {
        if(CB->getCalledFunction() == F)
          calls.push_back(CB);
      }
    }

    for(CallBase *CB : calls)
    {
      InlineFunctionInfo IFI;
      InlineResult IR = InlineFunction(*CB, IFI);
      if(IR.isSuccess())
        changed = true;
    }
  }

  return changed ? PreservedAnalyses::none() : PreservedAnalyses::all();
}

} // namespace pony
