#ifndef LIBPONYLTO_HEAP_TO_STACK_H
#define LIBPONYLTO_HEAP_TO_STACK_H

#include <llvm/ADT/STLFunctionalExtras.h>
#include <llvm/ADT/SmallPtrSet.h>
#include <llvm/IR/PassManager.h>
#include <llvm/Analysis/CGSCCPassManager.h>
#include <llvm/Analysis/LazyCallGraph.h>

namespace pony {

// Callbacks that map callees to exact-definition bodies during capture checks.
// `resolve_body` maps a callee (or nullptr) to the body to inspect (or
// nullptr); when `resolve_body` is null, the callee is used as-is.
// When `is_unredirected_body` is non-null and returns true for non-null
// `(orig, body)`, capture checks inspect `body` and resolve transitive callees
// inside `body` through `resolve_unredirected_body` (or as-is when
// `resolve_unredirected_body` is null) instead of `resolve_body`.
struct CaptureBodyResolver
{
  llvm::function_ref<const llvm::Function*(const llvm::Function*)>
    resolve_body = nullptr;
  llvm::function_ref<bool(const llvm::Function*, const llvm::Function*)>
    is_unredirected_body = nullptr;
  llvm::function_ref<const llvm::Function*(const llvm::Function*)>
    resolve_unredirected_body = nullptr;
};

// Runs HeapToStack promotion on a single function outside the CGSCC pass
// manager. Returns true if any allocation in `f` was promoted to the stack.
// When `resolve_body` is non-null, capture checks use it as
// `CaptureBodyResolver::resolve_body` in `callCapturesArg`, and
// `PONY_ATTR_NEWCALL` calls are inlined only when
// `resolve_body(callee) == callee`.
bool runHeapToStackOnFunction(llvm::Function &f,
  llvm::FunctionAnalysisManager &FAM,
  llvm::function_ref<const llvm::Function*(const llvm::Function*)>
    resolve_body = nullptr);

// Whether HeapToStack leaves an object on the heap because this call has the
// address of the object in this argument, at path if the argument is an
// aggregate. The address must be the start of the object. callee is the
// function that the call runs, or nullptr if that isn't known. `resolver`
// supplies the body-resolution callbacks; if a resolved function is nullptr or
// has no exact definition, the callee counts as one that keeps the object,
// unless LLVM's attributes show that the call doesn't capture the argument.
// This doesn't cover the calls that HeapToStack handles separately: GC
// intrinsics, native store checks, and calls that have to be a jump.
bool callCapturesArg(const llvm::CallBase &call, const llvm::Function *callee,
  unsigned arg_i, llvm::ArrayRef<unsigned> path,
  const CaptureBodyResolver &resolver);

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
