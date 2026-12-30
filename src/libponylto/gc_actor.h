#ifndef LIBPONYLTO_GC_ACTOR_H
#define LIBPONYLTO_GC_ACTOR_H

#include "unswitch_polled_loops.h"

#include <llvm/IR/PassManager.h>
#include <llvm/Transforms/Scalar/EarlyCSE.h>

namespace pony {

// Marks ponyint_gc_actor calls (and calls to a defined pony_ctx in functions
// that call it) noinline until CGSCC inlining and TailCallElim finish, so
// InlineGcActor can hoist and merge ponyint_gc_actor calls outside loops
// before inlining them.
class KeepGcActor : public llvm::PassInfoMixin<KeepGcActor>
{
public:
  llvm::PreservedAnalyses run(llvm::Module &M, llvm::ModuleAnalysisManager &AM);
};

// Hoists loop-contained ponyint_gc_actor calls outside loops and merges
// dominated calls in each generated Pony function (other than main,
// pony.gc.tail_dispatch helpers, and functions calling ponyint_become), then
// inlines the ponyint_gc_actor and pony_ctx calls that KeepGcActor held.
// When unswitch_hoisted_loops is true (ThinLTO), runs UnswitchPolledLoops
// when hoisting or merging removes a ponyint_gc_actor call from a loop.
class InlineGcActor : public llvm::PassInfoMixin<InlineGcActor>
{
  bool unswitch_hoisted_loops;
  llvm::EarlyCSEPass early_cse;
  UnswitchPolledLoops unswitch;

public:
  explicit InlineGcActor(bool unswitch_hoisted_loops = false);

  llvm::PreservedAnalyses run(llvm::Function &F,
    llvm::FunctionAnalysisManager &AM);
};

} // namespace pony

#endif
