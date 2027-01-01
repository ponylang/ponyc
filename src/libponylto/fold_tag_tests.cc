#include "fold_tag_tests.h"
#include "../common/lto_metadata.h"
#include "../common/new_object_checks.h"
#include "../common/object_tag.h"

#include <llvm/ADT/DenseSet.h>
#include <llvm/ADT/STLExtras.h>
#include <llvm/ADT/SetVector.h>
#include <llvm/ADT/SmallPtrSet.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/Analysis/ConstantFolding.h>
#include <llvm/Analysis/ValueTracking.h>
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

// How many inputs of phis, selects and freezes to look at for the objects that
// an address can belong to. For each object, the search for its descriptor can
// visit all of the object's uses.
static constexpr unsigned MAX_CHOICES = 256;

// How many instructions to look through from a value to the load of the
// descriptor that it is computed from. A match on a trait takes six.
static constexpr unsigned MAX_DESCRIPTOR_STEPS = 8;

// HeapToStack can have moved the object to the stack.
static bool is_new_object(const Value* value)
{
  return isa<AllocaInst>(value) ||
    RemoveNativeStoreChecksOfNewObjects::is_heap_allocation(value);
}

// The values that a phi, a select or a freeze can have. Empty for other values.
static iterator_range<User::const_op_iterator> choices_of(const Value* value)
{
  if(isa<PHINode>(value) || isa<FreezeInst>(value))
    return cast<User>(value)->operands();

  if(auto select = dyn_cast<SelectInst>(value))
    return drop_begin(select->operands());

  return make_range(User::const_op_iterator(), User::const_op_iterator());
}

// Whether this value is the address of a global or of a new object, an inbounds
// offset from one, such as the address of an embedded object, or a phi, a
// select or a freeze of such addresses. It can't be a tagged number then.
static bool is_object_address(const Value* value)
{
  SmallVector<const Value*, 8> work{value};
  SmallPtrSet<const Value*, 8> seen;
  unsigned inputs = 0;

  while(!work.empty())
  {
    const Value* address = work.pop_back_val()->stripInBoundsOffsets();

    // A loop can make a phi its own input.
    if(isa<GlobalValue>(address) || is_new_object(address) ||
      !seen.insert(address).second)
      continue;

    const auto choices = choices_of(address);
    inputs += range_size(choices);

    if(choices.empty() || (inputs > MAX_CHOICES))
      return false;

    append_range(work, choices);
  }

  return true;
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

// The base of this address, and the inbounds offset of the address from it.
static std::pair<const Value*, APInt> split_address(const Value* address,
  const DataLayout& DL)
{
  APInt offset(DL.getIndexTypeSizeInBits(address->getType()), 0);
  const Value* base =
    address->stripAndAccumulateInBoundsConstantOffsets(DL, offset);
  return {base, offset};
}

// The descriptor that is stored at this offset from a new object before `use`,
// or nullptr if that isn't known.
static Constant* stored_descriptor(const Value* object, const APInt& offset,
  const Use& use, const DataLayout& DL,
  function_ref<const DominatorTree&()> dominators)
{
  SmallVector<const Value*, 8> addresses{object};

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
        (split_address(store->getPointerOperand(), DL) !=
          std::make_pair(object, offset)))
        continue;

      auto descriptor = dyn_cast<GlobalVariable>(store->getValueOperand());

      if((descriptor != nullptr) &&
        descriptor->hasMetadata(PONY_MD_DESCRIPTOR) &&
        dominators().dominates(store, use))
        return const_cast<GlobalVariable*>(descriptor);
    }
  }

  return nullptr;
}

// Finds every descriptor that `load` can read from the objects that its address
// can belong to. Returns false if that isn't known.
static bool object_descriptors(const LoadInst& load,
  function_ref<const DominatorTree&()> dominators,
  SmallSetVector<Constant*, 4>& descriptors)
{
  if(!load.isUnordered() || !load.getType()->isPointerTy())
    return false;

  const DataLayout& DL = load.getModule()->getDataLayout();
  const Use& address = load.getOperandUse(load.getPointerOperandIndex());
  const unsigned bits = DL.getIndexTypeSizeInBits(address->getType());

  // An address that the load can read from, and the offset of the descriptor
  // from that address.
  SmallVector<std::pair<const Use*, APInt>, 8> work{{&address, APInt(bits, 0)}};
  SmallDenseSet<std::pair<const Value*, int64_t>, 8> seen;
  unsigned inputs = 0;

  while(!work.empty())
  {
    auto [use, offset] = work.pop_back_val();
    const auto [base, base_offset] = split_address(use->get(), DL);
    offset += base_offset;

    if(is_new_object(base))
    {
      // If this is an input of a phi, the descriptor has to be stored before
      // the edge of that input. Before the load isn't enough: in a loop, the
      // phi can have an object from an earlier iteration.
      Constant* descriptor =
        stored_descriptor(base, offset, *use, DL, dominators);

      if((descriptor == nullptr) || (descriptor->getType() != load.getType()))
        return false;

      descriptors.insert(descriptor);
      continue;
    }

    // A string literal or a primitive.
    if(auto global = dyn_cast<GlobalVariable>(base))
    {
      Constant* descriptor = ConstantFoldLoadFromConstPtr(
        const_cast<GlobalVariable*>(global), load.getType(), offset, DL);
      auto variable = dyn_cast_or_null<GlobalVariable>(descriptor);

      if((variable == nullptr) || !variable->hasMetadata(PONY_MD_DESCRIPTOR))
        return false;

      descriptors.insert(descriptor);
      continue;
    }

    // The load can't run if the address is a tagged number, because codegen
    // tests the tag first.
    if((bits == 64) && computeKnownBits(base, DL).isNegative())
      continue;

    // A loop can make a phi its own input.
    if(!seen.insert({base, offset.getSExtValue()}).second)
      continue;

    const auto choices = choices_of(base);
    inputs += range_size(choices);

    if(choices.empty() || (inputs > MAX_CHOICES))
      return false;

    for(const Use& choice : choices)
      work.push_back({&choice, offset});
  }

  return !descriptors.empty();
}

// The only operand of this instruction that isn't a constant, if the constant
// folder can evaluate the instruction once it has a value for that operand.
// Returns nullptr for other instructions.
static const Use* variable_operand(const Instruction& inst)
{
  auto load = dyn_cast<LoadInst>(&inst);

  if((load != nullptr) ? !load->isUnordered() :
    !isa<GetElementPtrInst, CastInst, BinaryOperator, ICmpInst>(inst))
    return nullptr;

  // Folding a floating-point operation can give a different result than running
  // it.
  if(inst.getType()->isFPOrFPVectorTy())
    return nullptr;

  const Use* variable = nullptr;

  for(const Use& operand : inst.operands())
  {
    if(isa<Constant>(operand))
      continue;

    if(variable != nullptr)
      return nullptr;

    variable = &operand;
  }

  return variable;
}

// The value of the instruction that `variable` is an operand of, if that
// operand has this value and all others are constants.
static Constant* fold_with_operand(const Use& variable, Constant* value,
  const DataLayout& DL)
{
  auto inst = cast<Instruction>(variable.getUser());
  Constant* folded = nullptr;

  if(isa<LoadInst>(inst))
  {
    folded = ConstantFoldLoadFromConstPtr(value, inst->getType(), DL);
  } else {
    SmallVector<Constant*, 4> operands;

    for(const Use& operand : inst->operands())
      operands.push_back((&operand == &variable) ? value :
        cast<Constant>(operand));

    auto cmp = dyn_cast<ICmpInst>(inst);
    folded = (cmp != nullptr) ?
      ConstantFoldCompareInstOperands(cmp->getPredicate(), operands[0],
        operands[1], DL) :
      ConstantFoldInstOperands(inst, operands, DL);
  }

  return ((folded != nullptr) && !isa<UndefValue>(folded)) ? folded : nullptr;
}

Constant* value_from_descriptors(const Instruction& inst,
  function_ref<const DominatorTree&()> dominators)
{
  const DataLayout& DL = inst.getModule()->getDataLayout();
  const Value* source = &inst;
  SmallVector<const Use*, MAX_DESCRIPTOR_STEPS> steps;
  SmallSetVector<Constant*, 4> descriptors;

  while(true)
  {
    auto step = dyn_cast<Instruction>(source);

    if(step == nullptr)
      return nullptr;

    auto load = dyn_cast<LoadInst>(step);
    descriptors.clear();

    if((load != nullptr) && object_descriptors(*load, dominators, descriptors))
      break;

    const Use* variable = variable_operand(*step);

    if((variable == nullptr) || (steps.size() == MAX_DESCRIPTOR_STEPS))
      return nullptr;

    steps.push_back(variable);
    source = variable->get();
  }

  Constant* result = nullptr;

  for(Constant* value : descriptors)
  {
    for(const Use* step : reverse(steps))
    {
      value = fold_with_operand(*step, value, DL);

      if(value == nullptr)
        return nullptr;
    }

    if((result != nullptr) && (value != result))
      return nullptr;

    result = value;
  }

  return result;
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
    auto cmp = dyn_cast<ICmpInst>(&inst);
    Constant* result = nullptr;

    if((cmp != nullptr) && is_tag_test_of_object(cmp->getPredicate(),
      cmp->getOperand(0), cmp->getOperand(1), DL))
      result = ConstantInt::getFalse(cmp->getType());
    // InstCombine turns a test of the lowest bit into a truncation.
    else if((cmp != nullptr) || isa<LoadInst>(inst) ||
      (isa<TruncInst>(inst) && inst.getType()->isIntegerTy(1)))
      result = value_from_descriptors(inst, dominators);

    if(result == nullptr)
      continue;

    inst.replaceAllUsesWith(result);
    inst.eraseFromParent();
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
    // InstCombine can find that a branch is always taken. Remove the other
    // edge, because its phi input can stop the next fold.
    passes.addPass(SimplifyCFGPass());
    passes.run(function, analyses);
  }

  return changed ? PreservedAnalyses::none() : PreservedAnalyses::all();
}

} // namespace pony
