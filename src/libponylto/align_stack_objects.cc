#include "align_stack_objects.h"
#include "../common/lto_attributes.h"

#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/InstIterator.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/IntrinsicInst.h>
#include <llvm/IR/Module.h>
#include <llvm/TargetParser/Triple.h>

using namespace llvm;

namespace pony {

static bool has_jump(Function& f)
{
  return any_of(instructions(f), [](Instruction& inst) {
    auto* call = dyn_cast<CallInst>(&inst);
    return (call != nullptr) && call->isTailCall() &&
      call->getAttributes().hasFnAttr(PONY_ATTR_GC_JUMP);
  });
}

PreservedAnalyses AlignStackObjects::run(Function& f,
  FunctionAnalysisManager&)
{
  Module& module = *f.getParent();

  if(f.isDeclaration() || !module.getTargetTriple().isX86())
    return PreservedAnalyses::all();

  const DataLayout& layout = module.getDataLayout();
  MaybeAlign stack_align = layout.getStackAlignment();

  if(!stack_align)
    return PreservedAnalyses::all();

  SmallVector<AllocaInst*, 8> slots;

  for(Instruction& inst : f.getEntryBlock())
  {
    auto* slot = dyn_cast<AllocaInst>(&inst);

    if((slot != nullptr) && slot->isStaticAlloca() &&
      (slot->getAlign() > *stack_align))
      slots.push_back(slot);
  }

  if(slots.empty() || !has_jump(f))
    return PreservedAnalyses::all();

  for(AllocaInst* slot : slots)
  {
    uint64_t align = slot->getAlign().value();
    uint64_t size = slot->getAllocationSize(layout)->getFixedValue();
    uint64_t extra = align - stack_align->value();

    IRBuilder<> builder(slot);
    AllocaInst* bigger = builder.CreateAlloca(
      ArrayType::get(builder.getInt8Ty(), size + extra));
    bigger->setAlignment(*stack_align);

    // The first address with the alignment in the slot.
    Value* last = builder.CreateConstInBoundsGEP1_64(builder.getInt8Ty(),
      bigger, extra);
    Type* index = layout.getIndexType(slot->getType());
    Value* address = builder.CreateIntrinsic(Intrinsic::ptrmask,
      {slot->getType(), index},
      {last, ConstantInt::getSigned(index, -(int64_t)align)});
    address->takeName(slot);

    for(User* user : make_early_inc_range(slot->users()))
    {
      if(isa<LifetimeIntrinsic>(user))
        user->replaceUsesOfWith(slot, bigger);
    }

    slot->replaceAllUsesWith(address);
    slot->eraseFromParent();
  }

  PreservedAnalyses preserved;
  preserved.preserveSet<CFGAnalyses>();
  return preserved;
}

} // namespace pony
