#ifndef LIBPONYLTO_INLINE_REMAINING_ALLOC_H
#define LIBPONYLTO_INLINE_REMAINING_ALLOC_H

#include <llvm/IR/PassManager.h>

namespace pony {

// After HeapToStack has run, strips noinline from pony_alloc, pony_alloc_small
// and pony_alloc_small_shared_start and inlines the remaining call sites. These
// functions carry noinline (actor.c) so HeapToStack can match them by name at
// call sites.
class InlineRemainingAllocPass
  : public llvm::PassInfoMixin<InlineRemainingAllocPass>
{
public:
  llvm::PreservedAnalyses run(llvm::Module &M, llvm::ModuleAnalysisManager &);
};

} // namespace pony

#endif
