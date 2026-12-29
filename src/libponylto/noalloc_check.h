#ifndef LIBPONYLTO_NOALLOC_CHECK_H
#define LIBPONYLTO_NOALLOC_CHECK_H

#include <llvm/Analysis/CGSCCPassManager.h>
#include <llvm/Analysis/LazyCallGraph.h>
#include <llvm/IR/PassManager.h>

namespace pony {

// Keeps the calls that NoAllocCheck looks for. If LTO can see the definition of
// a C function, such as a runtime function that allocates, it can inline it
// into a \noalloc\ method, and then the check can't tell what the method did.
// This pass runs before the inliner. It keeps calls to C functions from being
// inlined, but only in the Pony code that a \noalloc\ method can reach. For an
// indirect call, that is every method whose address is taken and whose
// parameters have the same representation as the arguments of the call. If
// codegen marked the call with PONY_ATTR_NOALLOC or PONY_ATTR_RECORDED_CALL,
// NoAllocCheck must start at the method. The pass also localizes imported
// non-\noalloc\ Pony functions reachable from functions with their own check,
// keeping their bodies for NoAllocCheck. It keeps LTO from inlining a
// \noalloc\ function where nothing checks the result, if the function is from
// another module or can run a call with PONY_ATTR_RECORDED_CALL. If a local
// function with PONY_ATTR_VIRTUAL_TARGET is on the way to such a \noalloc\
// function, the pass adds a version of it where LTO can inline calls to it;
// for an imported one that can still allocate or make a recorded call, it
// detaches the body from the external symbol so LTO does not inline that body
// at virtual calls instead of calling the defining module's version. Inside
// versions, \noalloc\ functions, and the helper copies they call, it also
// marks a call noinline when no argument can hold a locally allocated object
// and the callee is a \noalloc\ function that can reach a detached imported
// target, or a versioned local target that can still allocate or make a
// recorded call, through a recorded call.
//
// With `hold`, it also makes the \noalloc\ functions of this module noinline if
// they can allocate before LTO optimizes them. ReleaseNoAllocFunctions ends
// that.
class KeepNoAllocCalls : public llvm::PassInfoMixin<KeepNoAllocCalls>
{
public:
  explicit KeepNoAllocCalls(bool hold = false) : hold(hold) {}

  llvm::PreservedAnalyses run(llvm::Module &M, llvm::ModuleAnalysisManager &);

private:
  bool hold;
};

// Lets LTO inline the functions that KeepNoAllocCalls held. It runs after
// HeapToStack, in the same CGSCC extension point, so the inliner copies what
// NoAllocCheck looks at.
class ReleaseNoAllocFunctions :
  public llvm::PassInfoMixin<ReleaseNoAllocFunctions>
{
public:
  llvm::PreservedAnalyses run(llvm::LazyCallGraph::SCC &C,
    llvm::CGSCCAnalysisManager &, llvm::LazyCallGraph &,
    llvm::CGSCCUpdateResult &);
};

// Checks the \noalloc\ functions. In a module with PONY_MD_CALL_TARGETS, it
// adds a NoAllocRecord instead of reporting errors. If KeepNoAllocCalls made
// a version of a function, it first decides which of the two virtual calls run.
class NoAllocCheck : public llvm::PassInfoMixin<NoAllocCheck>
{
public:
  llvm::PreservedAnalyses run(llvm::Module &M, llvm::ModuleAnalysisManager &);
};

} // namespace pony

#endif
