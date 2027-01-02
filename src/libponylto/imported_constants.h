#ifndef LIBPONYLTO_IMPORTED_CONSTANTS_H
#define LIBPONYLTO_IMPORTED_CONSTANTS_H

#include <llvm/ADT/SmallVector.h>
#include <llvm/IR/PassManager.h>

namespace llvm
{
  class GlobalVariable;
}

namespace pony {

// Keeps the contents of the constants that ThinLTO imported, such as the
// descriptors of types in other packages. LLVM drops the contents when it is
// done inlining, and ResolveCheckedCalls needs them later. The pass makes a
// private copy of each constant. ImportedConstants uses and removes the copies.
// Does nothing in a module without a function that NoAllocCheck checks.
class KeepImportedConstants :
  public llvm::PassInfoMixin<KeepImportedConstants>
{
public:
  llvm::PreservedAnalyses run(llvm::Module& M, llvm::ModuleAnalysisManager&);
};

// The constructor puts back the contents that KeepImportedConstants kept. The
// destructor drops them again and removes the copies.
class ImportedConstants
{
public:
  explicit ImportedConstants(llvm::Module& M);
  ~ImportedConstants();
  ImportedConstants(const ImportedConstants&) = delete;
  ImportedConstants& operator=(const ImportedConstants&) = delete;

  // Whether KeepImportedConstants kept nothing.
  bool empty() const { return copies.empty(); }

private:
  llvm::Module& M;
  llvm::SmallVector<llvm::GlobalVariable*, 16> copies;
  llvm::SmallVector<llvm::GlobalVariable*, 16> restored;
};

} // namespace pony

#endif
