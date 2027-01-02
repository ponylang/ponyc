#include "align_stack_objects.h"
#include "copy_stack_roots.h"
#include "fold_tag_tests.h"
#include "gc_actor.h"
#include "gc_calls.h"
#include "heap_to_stack.h"
#include "idle_polls.h"
#include "imported_constants.h"
#include "inline_remaining_alloc.h"
#include "native_store_checks.h"
#include "noalloc_check.h"
#include "ponylto_plugin.h"
#include "remove_covered_polls.h"
#include "unswitch_polled_loops.h"

#include <llvm/Analysis/CGSCCPassManager.h>
#include <llvm/IR/Module.h>
#include <llvm/IR/PassManager.h>
#include <llvm/Passes/PassBuilder.h>
#include <llvm/Plugins/PassPlugin.h>

#include <memory>

using namespace llvm;

namespace pony {

// The passes that run last in both LTO modes. lld's full-LTO pipeline doesn't
// call optimizer-last callbacks and its ThinLTO pipeline doesn't call
// full-LTO-last callbacks, so the callbacks for both extension points add this
// sequence. RemoveCoveredPolls must run after OptimizeGcCalls: see the comment
// above RemoveCoveredPolls::run. NoAllocCheck matches allocation calls by name,
// so it runs before InlineRemainingAllocPass inlines them.
static void add_late_passes(ModulePassManager &PM, bool lower_gc_maps)
{
  PM.addPass(OptimizeGcCalls());
  PM.addPass(RemoveCoveredPolls());
  PM.addPass(NoAllocCheck());
  PM.addPass(InlineRemainingAllocPass());
  if(lower_gc_maps)
    PM.addPass(LowerGcMaps());
  PM.addPass(createModuleToFunctionPassAdaptor(AlignStackObjects()));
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
      // The CGSCC-optimizer-late and vectorizer-start callbacks don't receive
      // the LTO phase, and the ThinLTO and per-module pipelines also call them.
      // Only the full-LTO pipeline calls the full-LTO early callbacks, and it
      // calls them before both callbacks. So this flag is set when this
      // PassBuilder builds a full-LTO pipeline, and nothing clears it. lld
      // makes a new PassBuilder for each pipeline it builds, so the flag can't
      // reach another pipeline.
      auto full_lto = std::make_shared<bool>(false);
      PB.registerFullLinkTimeOptimizationEarlyEPCallback(
        [full_lto](ModulePassManager &PM, OptimizationLevel Level)
        {
          *full_lto = true;
          if(Level != OptimizationLevel::O0)
          {
            PM.addPass(pony::KeepNoAllocCalls());
            // Full LTO at O1 skips the vectorizer-start passes
            // (InlineNativeStoreChecks and InlineGcActor). ThinLTO has the
            // same condition below, so that both modes do the same.
            if(Level != OptimizationLevel::O1)
            {
              PM.addPass(pony::KeepNativeStoreChecks());
              PM.addPass(pony::KeepGcActor());
            }
            PM.addPass(pony::OptimizeGcCalls(true));
          }
        });
      // The full-LTO pipeline doesn't unswitch loops. ThinLTO's post-link
      // pipeline already unswitches loops, except when KeepGcActor held a
      // loop-contained ponyint_gc_actor call past CGSCC; InlineGcActor runs
      // UnswitchPolledLoops on those functions in ThinLTO. ThinLTO's own
      // unswitching doesn't apply the call rule. It relies on the rule above
      // codegen_set_runtime_attrs (src/libponyc/codegen/codegen.c): the memory
      // attribute of an allocation function must allow its write to the actor's
      // heap. The full-LTO pipeline calls no vectorizer-start callback at O0 or
      // O1, so this adds UnswitchPolledLoops only at O2 and above.
      PB.registerVectorizerStartEPCallback(
        [full_lto](FunctionPassManager &PM, OptimizationLevel Level)
        {
          // Both post-link pipelines call this after the inliner has finished.
          PM.addPass(pony::InlineNativeStoreChecks());
          if(Level != OptimizationLevel::O0 && Level != OptimizationLevel::O1)
            PM.addPass(pony::InlineGcActor(!*full_lto));
          if(*full_lto)
            PM.addPass(pony::UnswitchPolledLoops());
        });
      PB.registerPipelineEarlySimplificationEPCallback(
        [](ModulePassManager &PM, OptimizationLevel Level,
          ThinOrFullLTOPhase phase)
        {
          if(Level != OptimizationLevel::O0 &&
            phase == ThinOrFullLTOPhase::ThinLTOPostLink)
          {
            PM.addPass(pony::KeepNoAllocCalls(true));
            PM.addPass(pony::KeepImportedConstants());
            if(Level != OptimizationLevel::O1)
            {
              PM.addPass(pony::KeepNativeStoreChecks());
              PM.addPass(pony::KeepGcActor());
            }
            PM.addPass(pony::OptimizeGcCalls(true));
          }
        });

      PB.registerCGSCCOptimizerLateEPCallback(
        [full_lto](CGSCCPassManager &PM, OptimizationLevel Level)
        {
          if(Level != OptimizationLevel::O0)
          {
            // RemoveDeadGcFrames erases what is left of the records of the
            // calls that the inliner or InlineIdleCopies inlined.
            // RemoveIdlePolls comes after the HeapToStack runs in this
            // extension point: before them, an object that moves to the stack
            // is still an allocation. In ThinLTO, ResolveCheckedCalls can move
            // more objects later. The polls that are only there for those stay.
            if(*full_lto)
              PM.addPass(pony::InlineIdleCopies(Level));
            else
              PM.addPass(pony::InlineHeldCheckedTargets(
                pony::InlineHeldCheckedTargets::Stage::First));
            PM.addPass(createCGSCCToFunctionPassAdaptor(
              pony::RemoveDeadGcFrames()));
            // In ThinLTO, LLVM still inlines after this point, so
            // ResolveCheckedCalls runs FoldTagTests.
            if(*full_lto)
              PM.addPass(createCGSCCToFunctionPassAdaptor(
                pony::FoldTagTests()));
            pony::addHeapToStackPasses(PM);
            if(!*full_lto)
              PM.addPass(pony::InlineHeldCheckedTargets(
                pony::InlineHeldCheckedTargets::Stage::Second));
            PM.addPass(pony::CopyStackRoots());
            PM.addPass(createCGSCCToFunctionPassAdaptor(
              pony::RemoveIdlePolls()));
            PM.addPass(pony::ReleaseNoAllocFunctions());
          }
        });

      PB.registerOptimizerEarlyEPCallback(
        [](ModulePassManager &PM, OptimizationLevel Level,
          ThinOrFullLTOPhase phase)
        {
          if(Level != OptimizationLevel::O0 &&
            phase == ThinOrFullLTOPhase::ThinLTOPostLink)
            PM.addPass(pony::ResolveCheckedCalls());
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
