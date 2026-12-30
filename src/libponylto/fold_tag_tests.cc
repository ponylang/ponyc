#include "fold_tag_tests.h"
#include "../common/new_object_checks.h"
#include "../common/object_tag.h"

#include <llvm/ADT/STLExtras.h>
#include <llvm/IR/Constants.h>
#include <llvm/IR/DataLayout.h>
#include <llvm/IR/InstIterator.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/Module.h>
#include <llvm/Transforms/InstCombine/InstCombine.h>
#include <llvm/Transforms/Scalar/SimplifyCFG.h>

using namespace llvm;

namespace pony {

// Whether this value is the address of a global or of a new object, and so
// can't be a tagged number. HeapToStack can have moved the object to the stack.
static bool is_object_address(const Value* value)
{
  return isa<GlobalValue>(value) || isa<AllocaInst>(value) ||
    RemoveNativeStoreChecksOfNewObjects::is_heap_allocation(value);
}

bool is_tag_test_of_object(CmpInst::Predicate predicate, const Value* lhs,
  const Value* rhs, const DataLayout& DL)
{
  static_assert(TAGGED_TAG_BIT == 63, "The tag test must be a sign test.");

  if((predicate != CmpInst::ICMP_SLT) || !isa<Constant>(rhs) ||
    !cast<Constant>(rhs)->isNullValue())
    return false;

  // InstCombine turns codegen's tag test into a comparison of the pointer, or
  // of the integer if the pointer was already a constant when codegen emitted
  // it.
  if(auto expr = dyn_cast<ConstantExpr>(lhs))
  {
    if((expr->getOpcode() == Instruction::PtrToInt) &&
      expr->getType()->isIntegerTy(64))
      lhs = expr->getOperand(0);
  }

  return is_object_address(lhs) &&
    (DL.getPointerTypeSizeInBits(lhs->getType()) == 64);
}

static bool fold_tag_tests(Function& function)
{
  const DataLayout& DL = function.getParent()->getDataLayout();
  bool changed = false;

  for(Instruction& inst : make_early_inc_range(instructions(function)))
  {
    auto cmp = dyn_cast<ICmpInst>(&inst);

    if(cmp == nullptr)
      continue;

    if(!is_tag_test_of_object(cmp->getPredicate(), cmp->getOperand(0),
      cmp->getOperand(1), DL))
      continue;

    cmp->replaceAllUsesWith(ConstantInt::getFalse(cmp->getType()));
    cmp->eraseFromParent();
    changed = true;
  }

  return changed;
}

PreservedAnalyses FoldTagTests::run(Function& function,
  FunctionAnalysisManager& analyses)
{
  bool changed = false;

  // Removing a branch can turn the operand of another tag test into an
  // object's address.
  while(fold_tag_tests(function))
  {
    changed = true;
    analyses.invalidate(function, PreservedAnalyses::none());

    FunctionPassManager passes;
    passes.addPass(SimplifyCFGPass());
    passes.addPass(InstCombinePass());
    passes.run(function, analyses);
  }

  return changed ? PreservedAnalyses::none() : PreservedAnalyses::all();
}

} // namespace pony
