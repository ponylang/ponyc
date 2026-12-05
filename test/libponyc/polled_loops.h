#ifndef TEST_LIBPONYC_POLLED_LOOPS_H
#define TEST_LIBPONYC_POLLED_LOOPS_H

#include <vector>

#include "llvm_config_begin.h"
#include <llvm/Analysis/LoopInfo.h>
#include <llvm/IR/Function.h>
#include <llvm/IR/Module.h>
#include "llvm_config_end.h"

// Facts about one loop of a function.
struct PolledLoop
{
  // Whether a block whose innermost loop is this loop calls a function with
  // the finishing-call attribute.
  bool finishing_call;
  // Whether such a block calls ponyint_gc_finish.
  bool direct_finish;
  bool runtime_unroll_disabled;
  bool has_subloops;
  unsigned depth;

  // Whether the loop itself polls: it makes an ending call.
  bool polls() const { return finishing_call || direct_finish; }
};

// The facts about `loop`, one of the loops in `info`.
PolledLoop polled_loop_facts(llvm::Loop* loop, llvm::LoopInfo& info);

// The facts about each loop of `fn`, in preorder.
std::vector<PolledLoop> polled_loops_of(llvm::Function& fn);

// Whether any loop metadata in `module` holds the tag of UnswitchPolledLoops.
bool polled_loop_tag_left(llvm::Module& module);

#endif
