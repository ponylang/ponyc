#ifndef LIBPONYLTO_ALIGN_STACK_OBJECTS_H
#define LIBPONYLTO_ALIGN_STACK_OBJECTS_H

#include <llvm/IR/PassManager.h>

namespace pony {

// Lets LLVM make jumps of the calls with PONY_ATTR_GC_JUMP on x86. An object
// that HeapToStack moved to the stack can need more alignment than the stack
// has. LLVM then aligns the whole stack frame, and it makes no jump out of such
// a function. In a function with a marked call, this pass gives the object a
// bigger stack slot with the alignment that the stack has, and aligns the
// address in it.
//
// The alignment hides the slot from LLVM's other passes, so this runs after
// them.
class AlignStackObjects : public llvm::PassInfoMixin<AlignStackObjects>
{
public:
  llvm::PreservedAnalyses run(llvm::Function &f,
    llvm::FunctionAnalysisManager &);
};

} // namespace pony

#endif
