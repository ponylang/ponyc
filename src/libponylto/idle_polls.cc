#include "idle_polls.h"
#include "gc_calls.h"
#include "../common/lto_attributes.h"

#include <llvm/ADT/STLExtras.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/Analysis/AliasAnalysis.h>
#include <llvm/Analysis/AssumptionCache.h>
#include <llvm/Analysis/BlockFrequencyInfo.h>
#include <llvm/Analysis/InlineCost.h>
#include <llvm/Analysis/ProfileSummaryInfo.h>
#include <llvm/Analysis/TargetLibraryInfo.h>
#include <llvm/Analysis/TargetTransformInfo.h>
#include <llvm/IR/Constants.h>
#include <llvm/IR/InstIterator.h>
#include <llvm/IR/Instructions.h>
#include <llvm/Transforms/InstCombine/InstCombine.h>
#include <llvm/Transforms/Scalar/SROA.h>
#include <llvm/Transforms/Scalar/SimplifyCFG.h>
#include <llvm/Transforms/Utils/Cloning.h>

using namespace llvm;

namespace pony {

// Whether `f` is a collecting copy or dispatch whose callers don't rely on its
// polls. A caller that ends with a call to a recursive copy or to a tail
// dispatch leaves out its own poll after the call (gengc_exit_poll in
// src/libponyc/codegen/gengc.c).
static bool can_lose_polls(const Function& f)
{
  return f.hasFnAttribute(PONY_ATTR_GC_COLLECTING) &&
    !f.hasFnAttribute(PONY_ATTR_GC_NEEDS_POLL) &&
    !f.hasFnAttribute(PONY_ATTR_GC_TAIL_DISPATCH);
}

// Removes the polls of `f`. The call that begins a collection returns null when
// the poll doesn't collect. With null in its place, the rest of the poll is
// dead code.
static bool remove_polls(Function& f, FunctionAnalysisManager& analyses)
{
  SmallVector<Instruction*, 4> polls;
  for(Instruction& inst : instructions(f))
  {
    auto* call = dyn_cast<CallInst>(&inst);
    if(call != nullptr && beginsGcCollection(call->getCalledFunction()))
      polls.push_back(call);
  }
  if(polls.empty())
    return false;
  for(Instruction* poll : polls)
  {
    poll->replaceAllUsesWith(Constant::getNullValue(poll->getType()));
    poll->eraseFromParent();
  }
  analyses.invalidate(f, PreservedAnalyses::none());
  // What is left of a poll counts in the inline cost. After SimplifyCFG has
  // removed the branches of an inlined poll, its heap test is dead. The last
  // InstCombine erases that. SROA is here because HeapToStack leaves an object
  // in a stack slot, with all its loads and stores.
  FunctionPassManager cleanup;
  cleanup.addPass(InstCombinePass());
  cleanup.addPass(SimplifyCFGPass());
  cleanup.addPass(SROAPass(SROAOptions::ModifyCFG));
  cleanup.addPass(InstCombinePass());
  cleanup.run(f, analyses);
  return true;
}

// A poll collects when heap.used is above heap.next_gc. When nothing in a
// collecting copy can raise heap.used or lower heap.next_gc, a poll in it can
// only run a collection that was due before the call. That collection then
// waits for the caller's next poll, or for the end of the behavior. The copy
// adds nothing to the garbage that waits. A loop around the call has a poll of
// its own, so garbage that the loop makes doesn't wait for the end of the
// behavior. gengc_call (src/libponyc/codegen/gengc.c) asserts that.
//
// The last OptimizeGcCalls can send a call to such a copy to the ordinary
// method, which doesn't poll. But no inliner processes the call after that. The
// polls can make a small copy too big to inline, so they have to go before the
// inliner gets to the callers. HeapToStack has to run first: until then, a
// `for` loop's iterator is an allocation.
//
// The pass reads the marks of the functions that `function` calls, so it has to
// run on those first. The walk over the call graph that plugin.cc adds it to
// does that. A function in a recursive cycle gets no mark, unless its calls
// into the cycle go to functions that only read memory or that ponyc proved
// allocation-free in another package.
//
// The program can use another version of an inexact definition, one that is
// optimized differently and still allocates. So a function with an inexact
// definition gets no mark, but this version of it can still lose its polls.
PreservedAnalyses RemoveIdlePolls::run(Function& function,
  FunctionAnalysisManager& analyses)
{
  auto& library = analyses.getResult<TargetLibraryAnalysis>(function);
  if(any_of(instructions(function), [&](const Instruction& inst)
    { return canMakeCollectionDue(inst, library); }))
    return PreservedAnalyses::all();
  if(function.hasExactDefinition())
    function.addFnAttr(PONY_ATTR_GC_NEVER_DUE);
  return can_lose_polls(function) && remove_polls(function, analyses) ?
    PreservedAnalyses::none() : PreservedAnalyses::all();
}

// Whether `inst` calls a copy in which nothing can make a collection due, and
// that doesn't have to keep its polls.
static bool calls_idle_copy(const Instruction& inst)
{
  auto* call = dyn_cast<CallBase>(&inst);
  const Function* callee = call == nullptr ? nullptr :
    call->getCalledFunction();
  return callee != nullptr && callee->hasFnAttribute(PONY_ATTR_GC_NEVER_DUE) &&
    can_lose_polls(*callee);
}

// Inlines the calls in `f` that calls_idle_copy accepts, where LLVM's cost
// model accepts them too.
static bool inline_idle_copies(Function& f, const InlineParams& params,
  FunctionAnalysisManager& analyses, ProfileSummaryInfo* profile)
{
  SmallVector<CallBase*, 4> calls;
  for(Instruction& inst : instructions(f))
  {
    if(calls_idle_copy(inst))
      calls.push_back(cast<CallBase>(&inst));
  }

  auto assumptions = [&](Function& g) -> AssumptionCache&
    { return analyses.getResult<AssumptionAnalysis>(g); };
  auto library = [&](Function& g) -> const TargetLibraryInfo&
    { return analyses.getResult<TargetLibraryAnalysis>(g); };
  auto frequencies = [&](Function& g) -> BlockFrequencyInfo&
    { return analyses.getResult<BlockFrequencyAnalysis>(g); };
  bool changed = false;
  for(size_t i = 0; i < calls.size(); i++)
  {
    CallBase* call = calls[i];
    Function& callee = *call->getCalledFunction();
    if(!getInlineCost(*call, params,
      analyses.getResult<TargetIRAnalysis>(callee), assumptions, library,
      frequencies, profile))
      continue;
    InlineFunctionInfo info(assumptions, profile, &frequencies(f),
      &frequencies(callee));
    if(!InlineFunction(*call, info, /*MergeAttributes=*/true,
      &analyses.getResult<AAManager>(f)).isSuccess())
      continue;
    changed = true;
    // A callee that was too big to inline into the copy can be worth inlining
    // here, for example if the call is now in a loop.
    for(CallBase* inlined : info.InlinedCallSites)
    {
      if(calls_idle_copy(*inlined))
        calls.push_back(inlined);
    }
  }
  return changed;
}

// The walk over the call graph has already visited the callees, so they have
// their marks. can_lose_polls excludes recursive copies, so inlining can't go
// on forever.
//
// Inlining moves the copy's stack objects into the caller. If the caller is
// recursive, each level of the recursion then uses more stack. The pass accepts
// that where LLVM's cost model does, as LLVM's inliner does.
PreservedAnalyses InlineIdleCopies::run(LazyCallGraph::SCC& scc,
  CGSCCAnalysisManager& analyses, LazyCallGraph& graph,
  CGSCCUpdateResult& updates)
{
  auto& functions = analyses.getResult<FunctionAnalysisManagerCGSCCProxy>(scc,
    graph).getManager();
  auto* profile = analyses.getResult<ModuleAnalysisManagerCGSCCProxy>(scc,
    graph).getCachedResult<ProfileSummaryAnalysis>(
      *scc.begin()->getFunction().getParent());
  InlineParams params = getInlineParamsFromOptLevel(
    static_cast<unsigned>(level));
  bool changed = false;
  LazyCallGraph::SCC* current = &scc;
  for(LazyCallGraph::Node* node : to_vector<4>(make_pointer_range(scc)))
  {
    if(graph.lookupSCC(*node) != current ||
      !inline_idle_copies(node->getFunction(), params, functions, profile))
      continue;
    changed = true;
    current = &updateCGAndAnalysisManagerForCGSCCPass(graph, *current, *node,
      analyses, updates, functions);
    functions.invalidate(node->getFunction(), PreservedAnalyses::none());
  }
  if(!changed)
    return PreservedAnalyses::all();
  PreservedAnalyses preserved = PreservedAnalyses::none();
  preserved.preserve<FunctionAnalysisManagerCGSCCProxy>();
  return preserved;
}

} // namespace pony
