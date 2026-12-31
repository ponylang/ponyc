#ifndef LIBPONYLTO_IDLE_POLLS_H
#define LIBPONYLTO_IDLE_POLLS_H

#include <llvm/Analysis/CGSCCPassManager.h>
#include <llvm/Analysis/LazyCallGraph.h>
#include <llvm/IR/PassManager.h>
#include <llvm/Passes/OptimizationLevel.h>

namespace pony {

// Marks each function in which nothing can make a collection due
// (PONY_ATTR_GC_NEVER_DUE), and removes its polls if it is a collecting copy
// whose callers don't rely on them. It has to run on a function after it has
// run on the functions that it calls. The comment above RemoveIdlePolls::run
// gives the conditions and the reasons.
class RemoveIdlePolls : public llvm::PassInfoMixin<RemoveIdlePolls>
{
public:
  llvm::PreservedAnalyses run(llvm::Function& function,
    llvm::FunctionAnalysisManager& analyses);
};

// Inlines calls to collecting copies in which nothing can make a collection due
// and whose callers don't rely on their polls, where LLVM's cost model accepts
// the call at `level`. Full LTO needs this, because its inliner has finished
// before RemoveIdlePolls runs.
class InlineIdleCopies : public llvm::PassInfoMixin<InlineIdleCopies>
{
public:
  explicit InlineIdleCopies(llvm::OptimizationLevel level) : level(level) {}
  llvm::PreservedAnalyses run(llvm::LazyCallGraph::SCC& scc,
    llvm::CGSCCAnalysisManager& analyses, llvm::LazyCallGraph& graph,
    llvm::CGSCCUpdateResult& updates);
private:
  llvm::OptimizationLevel level;
};

} // namespace pony

#endif
