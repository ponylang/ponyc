#ifndef LIBPONYLTO_NATIVE_STORE_CHECKS_H
#define LIBPONYLTO_NATIVE_STORE_CHECKS_H

#include <llvm/IR/PassManager.h>

namespace pony {

// Keeps some calls to ponyint_gc_native_store from being inlined, so that
// RemoveNativeStoreChecksOfNewObjects (common/new_object_checks.h) can still
// find them after LTO has inlined a method of another package. This pass runs
// before the inliner. It marks a call noinline if the address comes from an
// argument or from the result of a method. After inlining, that can be a new
// object.
//
// It leaves a call in a loop alone if the address comes from outside the loop.
// If the check gets inlined early, all of LLVM's loop passes can improve that
// loop. A kept call only gets the EarlyCSE and LICM that
// InlineNativeStoreChecks runs.
class KeepNativeStoreChecks : public llvm::PassInfoMixin<KeepNativeStoreChecks>
{
public:
  llvm::PreservedAnalyses run(llvm::Module &M, llvm::ModuleAnalysisManager &AM);
};

// Inlines the calls that KeepNativeStoreChecks marked and that are still there.
// This pass runs after the inliner has finished. LLVM has already combined
// equal loads and run LICM then. So the pass runs EarlyCSE and LICM again on a
// function where it inlined a check.
class InlineNativeStoreChecks
  : public llvm::PassInfoMixin<InlineNativeStoreChecks>
{
public:
  llvm::PreservedAnalyses run(llvm::Function &F,
    llvm::FunctionAnalysisManager &AM);
};

} // namespace pony

#endif
