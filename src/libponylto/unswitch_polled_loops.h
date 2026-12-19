#ifndef LIBPONYLTO_UNSWITCH_POLLED_LOOPS_H
#define LIBPONYLTO_UNSWITCH_POLLED_LOOPS_H

#include <llvm/IR/PassManager.h>

namespace pony {

// The loop attribute that marks a loop that polls and passes the call rule.
// UnswitchPolledLoops adds it and removes it before it returns.
inline constexpr const char* polled_loop_tag = "pony.loop.polled";

// Runs loop unswitching and a fixed set of cleanup passes (the group) on a
// function that polls with an inlined heap test and has a loop that the pass
// tags. The unswitching runs only on a tagged loop that passes the call rule
// when the unswitching reaches it. Such a loop can get a copy without its poll,
// and the pass turns off runtime unrolling on that copy. The other loops of the
// function get no unswitching, but the cleanup passes can simplify them. When
// no tagged loop gets a copy without its poll, the pass gives the function back
// the body that it had before the pass and runs only the cleanup passes on it
// (EXPERIMENT H2, ponylang/ponyc#7129). The comment above
// UnswitchPolledLoops::run gives the call rule, the other conditions and the
// reasons.
class UnswitchPolledLoops : public llvm::PassInfoMixin<UnswitchPolledLoops>
{
public:
  UnswitchPolledLoops();
  llvm::PreservedAnalyses run(llvm::Function& F,
    llvm::FunctionAnalysisManager& analyses);

private:
  // The group, and the group without its unswitching.
  llvm::FunctionPassManager passes;
  llvm::FunctionPassManager cleanup;
};

} // namespace pony

#endif
