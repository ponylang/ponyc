#include "copy_stack_roots.h"
#include "gc_calls.h"
#include "heap_to_stack.h"
#include "inline_remaining_alloc.h"
#include "noalloc_check.h"
#include "ponylto_plugin.h"

#include <llvm/Analysis/CGSCCPassManager.h>
#include <llvm/IR/Module.h>
#include <llvm/IR/PassManager.h>
#include <llvm/Passes/PassBuilder.h>
#include <llvm/Plugins/PassPlugin.h>

using namespace llvm;

namespace pony {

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
