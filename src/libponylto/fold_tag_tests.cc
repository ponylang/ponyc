#include "fold_tag_tests.h"
#include "../common/lto_metadata.h"
#include "../common/new_object_checks.h"
#include "../common/object_tag.h"

#include <llvm/ADT/STLExtras.h>
#include <llvm/IR/Constants.h>
#include <llvm/IR/DataLayout.h>
#include <llvm/IR/Dominators.h>
#include <llvm/IR/InstIterator.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/Module.h>
#include <llvm/Transforms/InstCombine/InstCombine.h>
#include <llvm/Transforms/Scalar/SimplifyCFG.h>

using namespace llvm;

namespace pony {

// HeapToStack can have moved the object to the stack.
static bool is_new_object(const Value* value)
{
  return isa<AllocaInst>(value) ||
    RemoveNativeStoreChecksOfNewObjects::is_heap_allocation(value);
}

// Whether this value is the address of a global or of a new object, or an
// inbounds offset from one, such as the address of an embedded object. It can't
// be a tagged number then.
static bool is_object_address(const Value* value)
{
  value = value->stripInBoundsOffsets();
  return isa<GlobalValue>(value) || is_new_object(value);
}

const Value* tag_tested_pointer(CmpInst::Predicate predicate,
  const Value* lhs, const Value* rhs, const DataLayout& DL)
{
  static_assert(TAGGED_TAG_BIT == 63, "The tag test must be a sign test.");

  if((predicate != CmpInst::ICMP_SLT) || !isa<Constant>(rhs) ||
    !cast<Constant>(rhs)->isNullValue())
    return nullptr;

  // InstCombine turns codegen's tag test into a comparison of the pointer, or
  // of the integer if the pointer was already a constant when codegen emitted
  // it.
  if(auto expr = dyn_cast<ConstantExpr>(lhs))
  {
    if((expr->getOpcode() == Instruction::PtrToInt) &&
      expr->getType()->isIntegerTy(64))
      lhs = expr->getOperand(0);
  }

  return (lhs->getType()->isPointerTy() &&
    (DL.getPointerTypeSizeInBits(lhs->getType()) == 64)) ? lhs : nullptr;
}

bool is_tag_test_of_object(CmpInst::Predicate predicate, const Value* lhs,
  const Value* rhs, const DataLayout& DL)
{
  const Value* tested = tag_tested_pointer(predicate, lhs, rhs, DL);
  return (tested != nullptr) && is_object_address(tested);
}

Constant* new_object_descriptor(const LoadInst& load,
  function_ref<const DominatorTree&()> dominators)
{
  if(!load.isUnordered() || !load.getType()->isPointerTy())
    return nullptr;

  const DataLayout& DL = load.getModule()->getDataLayout();
  auto split = [&](const Value* address) {
    APInt offset(DL.getIndexTypeSizeInBits(address->getType()), 0);
    const Value* object =
      address->stripAndAccumulateInBoundsConstantOffsets(DL, offset);
    return std::make_pair(object, offset);
  };

  const auto location = split(load.getPointerOperand());

  if(!is_new_object(location.first))
    return nullptr;

  SmallVector<const Value*, 8> addresses{location.first};

  while(!addresses.empty())
  {
    for(const User* user : addresses.pop_back_val()->users())
    {
      // An embedded object has its own descriptor.
      if(isa<GetElementPtrInst>(user))
      {
        addresses.push_back(user);
        continue;
      }

      auto store = dyn_cast<StoreInst>(user);

      if((store == nullptr) ||
        (split(store->getPointerOperand()) != location))
        continue;

      auto descriptor = dyn_cast<GlobalVariable>(store->getValueOperand());

      if((descriptor != nullptr) &&
        descriptor->hasMetadata(PONY_MD_DESCRIPTOR) &&
        (descriptor->getType() == load.getType()) &&
        dominators().dominates(store, &load))
        return const_cast<GlobalVariable*>(descriptor);
    }
  }

  return nullptr;
}

static bool fold_tag_tests(Function& function,
  FunctionAnalysisManager& analyses)
{
  auto dominators = [&]() -> const DominatorTree& {
    return analyses.getResult<DominatorTreeAnalysis>(function);
  };
  const DataLayout& DL = function.getParent()->getDataLayout();
  bool changed = false;

  for(Instruction& inst : make_early_inc_range(instructions(function)))
  {
    if(auto load = dyn_cast<LoadInst>(&inst))
    {
      if(Constant* descriptor = new_object_descriptor(*load, dominators))
      {
        load->replaceAllUsesWith(descriptor);
        load->eraseFromParent();
        changed = true;
      }

      continue;
    }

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

  // Removing a branch can turn the operand of another test into an object's
  // address.
  while(fold_tag_tests(function, analyses))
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
