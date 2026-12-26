#ifndef LIBPONYLTO_NOALLOC_CHECK_H
#define LIBPONYLTO_NOALLOC_CHECK_H

#include <llvm/IR/PassManager.h>

namespace pony {

// Keeps the calls that NoAllocCheck looks for. If LTO can see the definition of
// a C function, such as a runtime function that allocates, it can inline it
// into a \noalloc\ method, and then the check can't tell what the method did.
// This pass runs before the inliner. It keeps calls to C functions from being
// inlined, but only in the Pony code that a \noalloc\ method can reach. For an
// indirect call, that is every method whose address is taken and whose
// parameters have the same representation as the arguments of the call. If
// codegen marked the call with PONY_ATTR_NOALLOC, NoAllocCheck must start at the
// method. The pass also keeps the bodies of the functions that ThinLTO
// imported for the check, and keeps LTO from inlining a \noalloc\ function of
// another module where nothing checks the result.
class KeepNoAllocCalls : public llvm::PassInfoMixin<KeepNoAllocCalls>
{
public:
  llvm::PreservedAnalyses run(llvm::Module &M, llvm::ModuleAnalysisManager &);
};

class NoAllocCheck : public llvm::PassInfoMixin<NoAllocCheck>
{
public:
  llvm::PreservedAnalyses run(llvm::Module &M, llvm::ModuleAnalysisManager &);
};

} // namespace pony

#endif
