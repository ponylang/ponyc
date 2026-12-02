#include "copy_stack_roots.h"
#include "gc_calls.h"
#include "heap_to_stack.h"
#include "noalloc_check.h"
#include "ponylto_plugin.h"

#include <llvm/Analysis/CGSCCPassManager.h>
#include <llvm/IR/Module.h>
#include <llvm/IR/PassManager.h>
#include <llvm/Passes/PassBuilder.h>
#include <llvm/Plugins/PassPlugin.h>
#include <llvm/Transforms/Utils/Cloning.h>
#include <llvm/ADT/SmallVector.h>

using namespace llvm;

namespace pony {

// After HeapToStack has run, strip noinline from pony_alloc, pony_alloc_small
// and pony_alloc_small_shared_start and inline the remaining call sites. These
// functions carry noinline (actor.c) so HeapToStack can match them by name at
// call sites.
class InlineRemainingAllocPass
  : public PassInfoMixin<InlineRemainingAllocPass>
{
public:
  PreservedAnalyses run(Module &M, ModuleAnalysisManager &)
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
};

// The passes that run last in both LTO modes. lld's full-LTO pipeline doesn't
// call optimizer-last callbacks and its ThinLTO pipeline doesn't call
// full-LTO-last callbacks, so the callbacks for both extension points add this
// sequence. NoAllocCheck matches allocation calls by name, so it runs before
// InlineRemainingAllocPass inlines them.
static void add_late_passes(ModulePassManager &PM, bool lower_gc_maps)
{
  PM.addPass(OptimizeGcCalls());
  PM.addPass(NoAllocCheck());
  PM.addPass(InlineRemainingAllocPass());
  if(lower_gc_maps)
    PM.addPass(LowerGcMaps());
}

} // namespace pony

::llvm::PassPluginLibraryInfo getPonyLTOPluginInfo()
{
  return {
    LLVM_PLUGIN_API_VERSION,
    "PonyLTO",
    LLVM_VERSION_STRING,
    [](PassBuilder &PB)
    {
      PB.registerFullLinkTimeOptimizationEarlyEPCallback(
        [](ModulePassManager &PM, OptimizationLevel Level)
        {
          if(Level != OptimizationLevel::O0)
            PM.addPass(pony::OptimizeGcCalls(true));
        });
      PB.registerPipelineEarlySimplificationEPCallback(
        [](ModulePassManager &PM, OptimizationLevel Level,
          ThinOrFullLTOPhase phase)
        {
          if(Level != OptimizationLevel::O0 &&
            phase == ThinOrFullLTOPhase::ThinLTOPostLink)
            PM.addPass(pony::OptimizeGcCalls(true));
        });

      PB.registerCGSCCOptimizerLateEPCallback(
        [](CGSCCPassManager &PM, OptimizationLevel Level)
        {
          if(Level != OptimizationLevel::O0)
          {
            PM.addPass(pony::HeapToStack());
            PM.addPass(pony::CopyStackRoots());
          }
        });

      PB.registerFullLinkTimeOptimizationLastEPCallback(
        [](ModulePassManager &PM, OptimizationLevel Level)
        {
          if(Level != OptimizationLevel::O0)
            pony::add_late_passes(PM, true);
        });

      PB.registerOptimizerLastEPCallback(
        [](ModulePassManager &PM, OptimizationLevel Level,
           ThinOrFullLTOPhase phase)
        {
          if(Level != OptimizationLevel::O0)
            pony::add_late_passes(PM,
              phase == ThinOrFullLTOPhase::ThinLTOPostLink);
        });
    }
  };
}
