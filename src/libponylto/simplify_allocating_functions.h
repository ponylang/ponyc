#ifndef LIBPONYLTO_SIMPLIFY_ALLOCATING_FUNCTIONS_H
#define LIBPONYLTO_SIMPLIFY_ALLOCATING_FUNCTIONS_H

#include <llvm/IR/PassManager.h>

namespace pony {

// Runs InstCombine on each function that allocates, right before HeapToStack.
// Code that the inliner just copied can still have uses of an object that
// simplify away, such as a tuple that the function builds only to take it apart
// again. HeapToStack would leave the object on the heap because of them.
class SimplifyAllocatingFunctions :
  public llvm::PassInfoMixin<SimplifyAllocatingFunctions>
{
public:
  llvm::PreservedAnalyses run(llvm::Function &function,
    llvm::FunctionAnalysisManager &analyses);
};

} // namespace pony

#endif
