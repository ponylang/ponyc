#ifndef LIBPONYLTO_REMOVE_COVERED_POLLS_H
#define LIBPONYLTO_REMOVE_COVERED_POLLS_H

#include <llvm/IR/PassManager.h>

namespace pony {

// Removes a poll when every path to it has polled since the last thing that
// can allocate or request a collection. The comment above
// RemoveCoveredPolls::run gives the rule and the reasons.
class RemoveCoveredPolls : public llvm::PassInfoMixin<RemoveCoveredPolls>
{
public:
  llvm::PreservedAnalyses run(llvm::Module& module,
    llvm::ModuleAnalysisManager& analyses);
};

} // namespace pony

#endif
