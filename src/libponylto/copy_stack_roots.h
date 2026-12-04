#ifndef LIBPONYLTO_COPY_STACK_ROOTS_H
#define LIBPONYLTO_COPY_STACK_ROOTS_H

#include <llvm/Analysis/CGSCCPassManager.h>
#include <llvm/Analysis/LazyCallGraph.h>
#include <llvm/IR/PassManager.h>

namespace llvm { class AllocaInst; }

namespace pony {

// Gives each finishing call a borrow of a root copy in place of a borrow of a
// stack object whose address goes nowhere else. A root copy is a copy of the
// object's stack slot, made just before the call. Changes only functions that
// codegen marks with the pony.never_recurses attribute. The comment above
// CopyStackRoots::run gives the conditions and the reasons.
class CopyStackRoots : public llvm::PassInfoMixin<CopyStackRoots>
{
public:
  llvm::PreservedAnalyses run(llvm::LazyCallGraph::SCC& scc,
    llvm::CGSCCAnalysisManager& analyses, llvm::LazyCallGraph& graph,
    llvm::CGSCCUpdateResult&);
};

// The kind of the metadata that marks a root copy.
inline constexpr char root_copy_kind[] = "pony.gc.root_copy";

// Whether `slot` is a root copy that CopyStackRoots made, and only finishing
// calls read it.
bool isTraceOnlyRootCopy(const llvm::AllocaInst* slot);

} // namespace pony

#endif
