#ifndef LIBPONYLTO_HEAP_TO_STACK_H
#define LIBPONYLTO_HEAP_TO_STACK_H

#include <llvm/ADT/STLFunctionalExtras.h>
#include <llvm/ADT/SmallPtrSet.h>
#include <llvm/IR/PassManager.h>
#include <llvm/Analysis/CGSCCPassManager.h>
#include <llvm/Analysis/LazyCallGraph.h>

namespace pony {

// Runs HeapToStack promotion on a single function outside the CGSCC pass
// manager. Returns true if any allocation in `f` was promoted to the stack.
bool runHeapToStackOnFunction(llvm::Function &f,
  llvm::FunctionAnalysisManager &FAM);

// Whether HeapToStack leaves an object on the heap because this call has the
// address of the object in this argument, at path if the argument is an
// aggregate. The address must be the start of the object. callee is the
// function that the call runs, or nullptr if that isn't known. resolve_body
// returns the function to inspect for each callee, or nullptr. If that function
// is nullptr or has no exact definition, the callee counts as one that keeps
// the object, unless LLVM's attributes show that the call doesn't capture the
// argument. This doesn't cover the calls that HeapToStack handles separately:
// GC intrinsics, native store checks, and calls that have to be a jump.
bool callCapturesArg(const llvm::CallBase &call, const llvm::Function *callee,
  unsigned arg_i, llvm::ArrayRef<unsigned> path,
  llvm::function_ref<const llvm::Function*(const llvm::Function*)>
    resolve_body);

// Whether some path that starts just after `from` reaches `to` without passing
// an instruction in `stops` or returning to `from`. The walk has no limit on
// path length.
bool reachesAvoiding(const llvm::Instruction *from,
  const llvm::Instruction *to,
  const llvm::SmallPtrSetImpl<llvm::Instruction*> &stops);

// Adds HeapToStack and the passes that have to run right before it.
void addHeapToStackPasses(llvm::CGSCCPassManager &PM);

class HeapToStack : public llvm::PassInfoMixin<HeapToStack>
{
public:
  llvm::PreservedAnalyses run(llvm::LazyCallGraph::SCC &C,
    llvm::CGSCCAnalysisManager &AM, llvm::LazyCallGraph &CG,
    llvm::CGSCCUpdateResult &UR);
};

} // namespace pony

#endif
