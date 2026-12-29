#ifndef LIBPONYLTO_HEAP_TO_STACK_H
#define LIBPONYLTO_HEAP_TO_STACK_H

#include <llvm/IR/PassManager.h>
#include <llvm/Analysis/CGSCCPassManager.h>
#include <llvm/Analysis/LazyCallGraph.h>

namespace pony {

// Runs HeapToStack promotion on a single function outside the CGSCC pass
// manager. Returns true if any allocation in `f` was promoted to the stack.
bool runHeapToStackOnFunction(llvm::Function &f,
  llvm::FunctionAnalysisManager &FAM);

class HeapToStack : public llvm::PassInfoMixin<HeapToStack>
{
public:
  llvm::PreservedAnalyses run(llvm::LazyCallGraph::SCC &C,
    llvm::CGSCCAnalysisManager &AM, llvm::LazyCallGraph &CG,
    llvm::CGSCCUpdateResult &UR);
};

} // namespace pony

#endif
