#ifndef LIBPONYLTO_HEAP_TO_STACK_H
#define LIBPONYLTO_HEAP_TO_STACK_H

#include <llvm/IR/PassManager.h>
#include <llvm/Analysis/CGSCCPassManager.h>
#include <llvm/Analysis/LazyCallGraph.h>

namespace pony {

class HeapToStack : public llvm::PassInfoMixin<HeapToStack>
{
public:
  llvm::PreservedAnalyses run(llvm::LazyCallGraph::SCC &C,
    llvm::CGSCCAnalysisManager &AM, llvm::LazyCallGraph &CG,
    llvm::CGSCCUpdateResult &UR);

private:
  bool runOnFunction(llvm::Function &f, llvm::FunctionAnalysisManager &FAM,
    llvm::LazyCallGraph &CG, llvm::CGSCCAnalysisManager &AM,
    llvm::CGSCCUpdateResult &UR);
};

} // namespace pony

#endif
