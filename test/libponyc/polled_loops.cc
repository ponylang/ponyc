#include "polled_loops.h"

#include <set>

#include <lto_attributes.h>
#include <unswitch_polled_loops.h>

#include "llvm_config_begin.h"
#include <llvm/IR/Dominators.h>
#include <llvm/IR/InstrTypes.h>
#include <llvm/IR/Metadata.h>
#include "llvm_config_end.h"

PolledLoop polled_loop_facts(llvm::Loop* loop, llvm::LoopInfo& info)
{
  PolledLoop facts{false, false, false, !loop->getSubLoops().empty(),
    loop->getLoopDepth()};
  for(llvm::BasicBlock* block : loop->blocks())
  {
    if(info.getLoopFor(block) != loop)
      continue;
    for(llvm::Instruction& inst : *block)
    {
      auto* call = llvm::dyn_cast<llvm::CallBase>(&inst);
      if(call == nullptr || call->getCalledFunction() == nullptr)
        continue;
      llvm::Function* callee = call->getCalledFunction();
      facts.finishing_call |= callee->hasFnAttribute(PONY_ATTR_GC_FINISH_ROOTS);
      facts.direct_finish |= callee->getName() == "ponyint_gc_finish";
    }
  }
  llvm::MDNode* id = loop->getLoopID();
  facts.runtime_unroll_disabled = id != nullptr &&
    llvm::findOptionMDForLoopID(id, "llvm.loop.unroll.runtime.disable") !=
      nullptr;
  return facts;
}

std::vector<PolledLoop> polled_loops_of(llvm::Function& fn)
{
  llvm::DominatorTree dominators(fn);
  llvm::LoopInfo info(dominators);
  std::vector<PolledLoop> loops;
  for(llvm::Loop* loop : info.getLoopsInPreorder())
    loops.push_back(polled_loop_facts(loop, info));
  return loops;
}

bool polled_loop_tag_left(llvm::Module& module)
{
  std::set<const llvm::MDNode*> seen;
  std::vector<const llvm::MDNode*> work;
  for(auto& fn : module)
    for(auto& block : fn)
      for(auto& inst : block)
        if(auto* id = inst.getMetadata(llvm::LLVMContext::MD_loop))
          work.push_back(id);
  while(!work.empty())
  {
    const llvm::MDNode* node = work.back();
    work.pop_back();
    if(!seen.insert(node).second)
      continue;
    for(const llvm::MDOperand& operand : node->operands())
    {
      if(auto* text = llvm::dyn_cast_or_null<llvm::MDString>(operand.get()))
      {
        if(text->getString() == pony::polled_loop_tag)
          return true;
      }
      else if(auto* inner = llvm::dyn_cast_or_null<llvm::MDNode>(operand.get()))
        work.push_back(inner);
    }
  }
  return false;
}
