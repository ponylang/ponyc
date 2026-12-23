#ifndef LIBPONYLTO_GC_CALLS_H
#define LIBPONYLTO_GC_CALLS_H

#include <llvm/IR/PassManager.h>

namespace llvm { class CallBase; class Function; }

namespace pony {

// Whether `call` is a borrow: the empty inline asm call that codegen passes a
// root's address through (borrow_root in src/libponyc/codegen/gengc.c). A
// borrow returns its argument and hides the address from other passes.
bool isGcRootBorrow(const llvm::CallBase& call);

// Whether `callee` is a gc_finish_roots, which a poll with roots calls to
// finish a collection. A call to a gc_finish_roots is a finishing call. A
// finishing call's first argument is the collection's context, and its other
// arguments are roots. A gc_finish_roots reads its roots only during the call.
bool isGcFinishRoots(const llvm::Function* callee);

// Whether a call to `callee` is an ending call: a call that ends a poll's
// collection. A poll with roots ends it with a finishing call, and a poll
// without roots calls ponyint_gc_finish directly (finish_with_roots in
// src/libponyc/codegen/gengc.c). A poll makes its ending call only when
// ponyint_gc_poll returns a context.
bool isGcCollectionEnd(const llvm::Function* callee);

// Whether `callee` is ponyint_gc_poll, the runtime function that a poll calls
// first. It returns a context when the poll collects.
bool isGcPoll(const llvm::Function* callee);

// Whether `callee` is a runtime function that allocates: an object on the
// actor's heap, a message or an actor.
bool isAllocationFunction(const llvm::Function* callee);

// A collecting copy takes its ordinary method's parameters plus a trailing
// pointer to its parent's frame (built by genfun_gc_target in
// src/libponyc/codegen/genfun.c). It returns what the ordinary method returns,
// or nothing if that's `None`. Both passes below rely on this layout.
class OptimizeGcCalls
  : public llvm::PassInfoMixin<OptimizeGcCalls>
{
public:
  explicit OptimizeGcCalls(bool before_inlining = false)
    : early(before_inlining) {}
  llvm::PreservedAnalyses run(llvm::Module &M, llvm::ModuleAnalysisManager &);
private:
  bool early;
};

class LowerGcMaps : public llvm::PassInfoMixin<LowerGcMaps>
{
public:
  llvm::PreservedAnalyses run(llvm::Module &M, llvm::ModuleAnalysisManager &);
};

} // namespace pony

#endif
