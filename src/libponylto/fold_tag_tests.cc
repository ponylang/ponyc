#include "fold_tag_tests.h"
#include "fold_joined_tests.h"
#include "heap_to_stack.h"
#include "../common/lto_attributes.h"
#include "../common/lto_metadata.h"
#include "../common/new_object_checks.h"
#include "../common/object_tag.h"

#include <llvm/ADT/DenseMap.h>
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
#include <llvm/Transforms/Scalar/ADCE.h>
#include <llvm/Transforms/Scalar/SimplifyCFG.h>

#include <optional>

using namespace llvm;

namespace pony {

// How many inputs of phis, selects and freezes to look at for the objects that
// an address can belong to. For each object, the search for its descriptor can
// visit all of the object's uses.
static constexpr unsigned MAX_CHOICES = 256;

// How many instructions to look through from a value to the load of the
// descriptor that it is computed from. A match on a trait takes six.
static constexpr unsigned MAX_DESCRIPTOR_STEPS = 8;

// How many correlated integer selects to peel inside an inttoptr arm of a
// pointer select.
static constexpr unsigned MAX_CORRELATED_SELECT_STEPS = 16;

// How many instructions (the peeled chain, its inner condition instructions,
// and their transitive users) to visit when checking whether they are
// unobserved outside the outer select.
static constexpr unsigned MAX_UNOBSERVED_INSTRUCTIONS = 64;

// How many uses of objects to look at for the value that is stored in a field.
static constexpr unsigned MAX_OBJECT_USES = 1024;

// How many uses of objects, and how many blocks, the searches for the value of
// a field can look at in one function.
static constexpr unsigned MAX_FIELD_WORK = 1 << 18;

// How many instructions fold_joined_tests can evaluate in one function. Each
// input of a phi counts.
static constexpr unsigned MAX_JOIN_WORK = 1 << 18;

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

static bool is_descriptor(const Value* value)
{
  auto variable = dyn_cast_or_null<GlobalVariable>(value);
  return (variable != nullptr) && variable->hasMetadata(PONY_MD_DESCRIPTOR);
}

static bool has_lifetime_marker(const AllocaInst* alloca)
{
  return any_of(alloca->users(), [](const User* user) {
    auto inst = dyn_cast<Instruction>(user);
    return (inst != nullptr) && inst->isLifetimeStartOrEnd();
  });
}

// Pony code does not alias adjacent objects through integer-to-pointer casts.
// Restrict unwrapping to base objects whose non-null address cannot alias
// another object. External global declarations stay allowed because ThinLTO
// emits cross-package Pony primitives that way.
static bool has_unique_object_provenance(const Value* pointer,
  const DataLayout& DL)
{
  if(RemoveNativeStoreChecksOfNewObjects::is_heap_allocation(pointer))
    return true;

  if(auto alloca = dyn_cast<AllocaInst>(pointer))
  {
    std::optional<TypeSize> size = alloca->getAllocationSize(DL);
    return alloca->isStaticAlloca() && size.has_value() &&
      !size->isScalable() && (size->getFixedValue() > 0) &&
      !has_lifetime_marker(alloca);
  }

  if(auto global = dyn_cast<GlobalVariable>(pointer))
  {
    Type* ty = global->getValueType();

    if(!ty->isSized() || global->hasExternalWeakLinkage() ||
      global->hasMetadata(LLVMContext::MD_absolute_symbol))
      return false;

    TypeSize size = DL.getTypeAllocSize(ty);
    return !size.isScalable() && (size.getFixedValue() > 0);
  }

  return false;
}

static Value* unwrap_pointer_from_int(const Value* value, const DataLayout& DL)
{
  if((Operator::getOpcode(value) != Instruction::PtrToInt) ||
    !value->getType()->isIntegerTy())
    return nullptr;

  const Value* pointer = cast<Operator>(value)->getOperand(0);

  if(!pointer->getType()->isPointerTy())
    return nullptr;

  if(DL.getTypeSizeInBits(value->getType()) !=
    DL.getPointerTypeSizeInBits(pointer->getType()))
    return nullptr;

  if(!has_unique_object_provenance(pointer, DL))
    return nullptr;

  return const_cast<Value*>(pointer);
}

// The pointer that this instruction stores, or nullptr if it stores something
// else or a ptrtoint without unique object provenance. When LLVM splits up an
// object on the stack, it can store a pointer as an integer.
static Value* stored_pointer(const StoreInst& store)
{
  const Value* value = store.getValueOperand();

  if(Value* pointer =
    unwrap_pointer_from_int(value, store.getModule()->getDataLayout()))
    return pointer;

  return value->getType()->isPointerTy() ? const_cast<Value*>(value) : nullptr;
}

static std::pair<const Value*, bool> split_not(const Value* cond)
{
  if(auto bin = dyn_cast<BinaryOperator>(cond))
  {
    if(bin->getOpcode() == Instruction::Xor)
    {
      if(auto c = dyn_cast<ConstantInt>(bin->getOperand(1)))
      {
        if(c->isOne())
          return {bin->getOperand(0), true};
      }

      if(auto c = dyn_cast<ConstantInt>(bin->getOperand(0)))
      {
        if(c->isOne())
          return {bin->getOperand(1), true};
      }
    }
  }

  return {cond, false};
}

// Non-poison undef can evaluate to a different value at each use, so a
// condition or icmp operand that is literal undef does not correlate across
// selects. Poison propagates through the outer select, so replacing an arm
// refines the outer select's poison result.
static bool is_non_poison_undef(const Value* value)
{
  return isa<UndefValue>(value) && !isa<PoisonValue>(value);
}

enum class ConditionMatch
{
  None,
  Same,
  Inverted,
};

static ConditionMatch conditions_correlate(const Value* outer_base,
  const Value* inner_base)
{
  if(is_non_poison_undef(outer_base) || is_non_poison_undef(inner_base))
    return ConditionMatch::None;

  if(outer_base == inner_base)
    return ConditionMatch::Same;

  auto outer_cmp = dyn_cast<ICmpInst>(outer_base);
  auto inner_cmp = dyn_cast<ICmpInst>(inner_base);

  if((outer_cmp == nullptr) || (inner_cmp == nullptr))
    return ConditionMatch::None;

  const Value* outer_lhs = outer_cmp->getOperand(0);
  const Value* outer_rhs = outer_cmp->getOperand(1);
  const Value* inner_lhs = inner_cmp->getOperand(0);
  const Value* inner_rhs = inner_cmp->getOperand(1);

  if(is_non_poison_undef(outer_lhs) || is_non_poison_undef(outer_rhs))
    return ConditionMatch::None;

  CmpInst::Predicate inner_pred = inner_cmp->getPredicate();

  if((outer_lhs != inner_lhs) || (outer_rhs != inner_rhs))
  {
    if((outer_lhs != inner_rhs) || (outer_rhs != inner_lhs))
      return ConditionMatch::None;

    inner_pred = CmpInst::getSwappedPredicate(inner_pred);
  }

  const CmpInst::Predicate outer_pred = outer_cmp->getPredicate();

  if(inner_pred == outer_pred)
    return ConditionMatch::Same;

  if(inner_pred == CmpInst::getInversePredicate(outer_pred))
    return ConditionMatch::Inverted;

  return ConditionMatch::None;
}

// Whether every instruction in `roots` is dead outside `arm_use`. When true,
// replacing `arm_use` cannot expose a conflicting realization of an undef
// condition or icmp operand through another user. Allow PHINodes even though
// they are not speculatable to cover dead loop-carried cycles; always treat
// calls and loads as observable.
static bool is_unobserved_outside_select(ArrayRef<const Instruction*> roots,
  const Use& arm_use)
{
  SmallVector<const Instruction*, 8> work;
  SmallPtrSet<const Instruction*, 16> seen;

  for(const Instruction* root : roots)
  {
    if(seen.insert(root).second)
      work.push_back(root);
  }

  while(!work.empty())
  {
    const Instruction* inst = work.pop_back_val();

    for(const Use& use : inst->uses())
    {
      if(&use == &arm_use)
        continue;

      auto user_inst = dyn_cast<Instruction>(use.getUser());

      if((user_inst == nullptr) || isa<CallBase, LoadInst>(user_inst) ||
        (!isa<PHINode>(user_inst) && !isSafeToSpeculativelyExecute(user_inst)))
        return false;

      if(seen.insert(user_inst).second)
      {
        if(seen.size() > MAX_UNOBSERVED_INSTRUCTIONS)
          return false;

        work.push_back(user_inst);
      }
    }
  }

  return true;
}

static Value* resolve_correlated_inttoptr_arm(const Use& arm_use,
  const Value* outer_base, bool base_is_true, Type* ptr_ty,
  const DataLayout& DL, const SelectInst& outer_select,
  const DominatorTree& DT)
{
  auto itp = dyn_cast<IntToPtrInst>(arm_use.get());

  if(itp == nullptr)
    return nullptr;

  Value* cur = itp->getOperand(0);

  if(!cur->getType()->isIntegerTy() ||
    (DL.getTypeSizeInBits(cur->getType()) !=
      DL.getPointerTypeSizeInBits(ptr_ty)))
    return nullptr;

  bool peeled = false;
  bool uses_distinct_cmp = false;
  SmallVector<const Instruction*, 8> roots{itp};

  for(unsigned step = 0; step < MAX_CORRELATED_SELECT_STEPS; step++)
  {
    auto inner = dyn_cast<SelectInst>(cur);

    if(inner == nullptr)
      break;

    auto [inner_base, inner_neg] = split_not(inner->getCondition());
    ConditionMatch match = conditions_correlate(outer_base, inner_base);

    if(match == ConditionMatch::None)
      break;

    roots.push_back(inner);

    if(inner_neg && (inner->getCondition() != outer_select.getCondition()))
      roots.push_back(cast<Instruction>(inner->getCondition()));

    if(inner_base != outer_base)
    {
      uses_distinct_cmp = true;
      roots.push_back(cast<Instruction>(inner_base));
    }

    bool cmp_inverted = (match == ConditionMatch::Inverted);
    bool pick_true = base_is_true != (inner_neg != cmp_inverted);
    cur = pick_true ? inner->getTrueValue() : inner->getFalseValue();
    peeled = true;
  }

  if(!peeled)
    return nullptr;

  Value* replacement = nullptr;

  if(Value* pointer = unwrap_pointer_from_int(cur, DL))
  {
    if(pointer->getType() == ptr_ty)
      replacement = pointer;
  } else if(auto ci = dyn_cast<ConstantInt>(cur)) {
    replacement = ConstantExpr::getIntToPtr(ci, ptr_ty);
  }

  if(replacement == nullptr)
    return nullptr;

  if(!is_unobserved_outside_select(roots, arm_use))
  {
    if(uses_distinct_cmp)
    {
      // Distinct icmp instructions can read independent realizations of an
      // undef operand, so check the operands rather than the outer icmp result.
      auto outer_cmp = cast<ICmpInst>(outer_base);

      if(!isGuaranteedNotToBeUndef(outer_cmp->getOperand(0), nullptr,
        &outer_select, &DT) ||
        !isGuaranteedNotToBeUndef(outer_cmp->getOperand(1), nullptr,
          &outer_select, &DT))
        return nullptr;
    } else if(!isGuaranteedNotToBeUndef(outer_base, nullptr,
      &outer_select, &DT)) {
      return nullptr;
    }
  }

  return replacement;
}

// SROA can produce a pointer select with an inttoptr(select(...)) arm when it
// promotes a split pointer field across a select.
static bool simplify_correlated_inttoptr_select(SelectInst& select,
  const DataLayout& DL, function_ref<const DominatorTree&()> dominators)
{
  Type* ptr_ty = select.getType();

  if(!ptr_ty->isPointerTy() ||
    !select.getCondition()->getType()->isIntegerTy(1))
    return false;

  const Use& true_arm = select.getOperandUse(1);
  const Use& false_arm = select.getOperandUse(2);

  if(!isa<IntToPtrInst>(true_arm.get()) && !isa<IntToPtrInst>(false_arm.get()))
    return false;

  const DominatorTree& DT = dominators();

  if(!DT.isReachableFromEntry(select.getParent()))
    return false;

  auto [outer_base, outer_neg] = split_not(select.getCondition());
  Value* new_true = resolve_correlated_inttoptr_arm(true_arm, outer_base,
    !outer_neg, ptr_ty, DL, select, DT);
  Value* new_false = resolve_correlated_inttoptr_arm(false_arm, outer_base,
    outer_neg, ptr_ty, DL, select, DT);

  if((new_true == nullptr) && (new_false == nullptr))
    return false;

  if(new_true != nullptr)
    select.setTrueValue(new_true);

  if(new_false != nullptr)
    select.setFalseValue(new_false);

  if(select.getTrueValue() == select.getFalseValue())
  {
    select.replaceAllUsesWith(select.getTrueValue());
    select.eraseFromParent();
  }

  return true;
}

// The descriptor that is stored at this offset from a new object before `use`,
// or nullptr if that isn't known. `object` can also be a phi, a select or a
// freeze of new objects.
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

      Value* value = stored_pointer(*store);

      if(is_descriptor(value) && dominators().dominates(store, use))
        return cast<Constant>(value);
    }
  }

  return nullptr;
}

// The only store in this function that can write to the pointer field at this
// offset in a new object. Returns nullptr if there isn't exactly one, or if it
// doesn't store a pointer. Also returns nullptr if the object itself is stored
// somewhere. Sets `is_read` if something other than `load` can read the field.
static const StoreInst* only_pointer_store(const Value* object, int64_t field,
  const LoadInst& load, const DataLayout& DL, unsigned& uses, unsigned& budget,
  bool& is_read)
{
  const int64_t field_end = field + DL.getPointerSize();
  SmallVector<std::pair<const Value*, int64_t>, 8> addresses{{object, 0}};
  SmallDenseSet<std::pair<const Value*, int64_t>, 8> seen;
  const StoreInst* only_store = nullptr;

  while(!addresses.empty())
  {
    const auto [address, offset] = addresses.pop_back_val();

    if(!seen.insert({address, offset}).second)
      continue;

    for(const Use& use : address->uses())
    {
      if((++uses > MAX_OBJECT_USES) || (budget == 0))
        return nullptr;

      budget--;

      auto user = cast<Instruction>(use.getUser());

      if(isa<LoadInst>(user))
      {
        is_read |= (user != &load);
        continue;
      }

      if(isa<ICmpInst>(user) || user->isLifetimeStartOrEnd())
        continue;

      if(!choices_of(user).empty())
      {
        addresses.push_back({user, offset});
        continue;
      }

      if(auto gep = dyn_cast<GetElementPtrInst>(user))
      {
        APInt step(DL.getIndexTypeSizeInBits(gep->getType()), 0);

        if((use.getOperandNo() != 0) ||
          !gep->accumulateConstantOffset(DL, step))
          return nullptr;

        addresses.push_back({gep, offset + step.getSExtValue()});
        continue;
      }

      if(auto call = dyn_cast<CallBase>(user))
      {
        if(!call->isArgOperand(&use) ||
          !call->onlyReadsMemory(call->getArgOperandNo(&use)) ||
          !call->doesNotCapture(call->getArgOperandNo(&use)))
          return nullptr;

        is_read = true;
        continue;
      }

      auto store = dyn_cast<StoreInst>(user);

      if((store == nullptr) ||
        (use.getOperandNo() != store->getPointerOperandIndex()))
        return nullptr;

      Type* type = store->getValueOperand()->getType();
      const TypeSize size = DL.getTypeStoreSize(type);

      if(size.isScalable())
        return nullptr;

      if((offset >= field_end) ||
        ((offset + (int64_t)size.getFixedValue()) <= field))
        continue;

      if((offset != field) || (stored_pointer(*store) == nullptr) ||
        ((only_store != nullptr) && (only_store != store)))
        return nullptr;

      only_store = store;
    }
  }

  return only_store;
}

// Whether the field that `store` writes in this new object has the stored value
// whenever something reads it through `join`, which has the object as an input.
// The function must not have another store to the field.
static bool is_stored_before_join(const StoreInst& store, const Value* object,
  const Use& join, const DataLayout& DL,
  function_ref<const DominatorTree&()> dominators, unsigned& budget)
{
  // The store must be to the object itself. A store through a phi only writes
  // to one of the phi's objects.
  if((split_address(store.getPointerOperand(), DL).first != object) ||
    !dominators().dominates(&store, join))
    return false;

  // In a loop, the store can run again after the join. That is fine if it then
  // writes to a new object, but not if it changes the object that the join has.
  const unsigned blocks = store.getFunction()->size();

  if(budget < blocks)
    return false;

  budget -= blocks;

  SmallPtrSet<Instruction*, 1> allocation;
  allocation.insert(const_cast<Instruction*>(cast<Instruction>(object)));

  return !reachesAvoiding(cast<Instruction>(join.getUser()), &store,
    allocation);
}

// A string literal or a primitive is a global.
static bool is_object_base(const Value* base)
{
  return is_new_object(base) || isa<GlobalVariable>(base);
}

// A base and an offset from it.
using Address = std::pair<Value*, int64_t>;

static Address resolve(const Use& use, int64_t offset, const DataLayout& DL)
{
  auto [base, step] = split_address(use.get(), DL);
  return {const_cast<Value*>(base), offset + step.getSExtValue()};
}

// Copies each of these joins next to the original, as a join of values of this
// type. `values` has the value for each input that isn't one of the joins. Adds
// the copies to it.
static void rebuild_joins(ArrayRef<Address> joins, Type* type,
  const DataLayout& DL, SmallDenseMap<Address, Value*, 8>& values)
{
  for(const Address& join : joins)
  {
    auto inst = cast<Instruction>(join.first);

    if(auto phi = dyn_cast<PHINode>(inst))
      values[join] = PHINode::Create(type,
        phi->getNumIncomingValues(), "", phi->getIterator());
    else
      values[join] = inst->clone();
  }

  for(const Address& join : joins)
  {
    auto inst = cast<Instruction>(join.first);
    auto value = cast<Instruction>(values[join]);

    if(auto phi = dyn_cast<PHINode>(inst))
    {
      for(unsigned i = 0, e = phi->getNumIncomingValues(); i < e; i++)
        cast<PHINode>(value)->addIncoming(
          values[resolve(phi->getOperandUse(i), join.second, DL)],
          phi->getIncomingBlock(i));
    } else {
      for(const Use& choice : choices_of(inst))
        value->setOperand(choice.getOperandNo(),
          values[resolve(choice, join.second, DL)]);

      value->insertBefore(inst->getIterator());
    }
  }
}

Value* numbers_of_join(Instruction& root)
{
  const DataLayout& DL = root.getModule()->getDataLayout();
  SmallDenseMap<Address, Value*, 8> values;
  SmallVector<Address, 8> joins{{&root, 0}};
  values[joins[0]] = nullptr;

  for(unsigned i = 0; i < joins.size(); i++)
  {
    const Address join = joins[i];

    for(const Use& choice : choices_of(join.first))
    {
      const Address input = resolve(choice, join.second, DL);

      if(is_object_base(input.first))
        values[input] = PoisonValue::get(root.getType());
      else if(computeKnownBits(input.first, DL).isNegative())
        values[input] = input.first;
      else if(values.insert({input, nullptr}).second)
        joins.push_back(input);
    }
  }

  rebuild_joins(joins, root.getType(), DL, values);
  return values[joins[0]];
}

// Replaces a load of a pointer field, if the address is a phi, a select or a
// freeze of new objects, and the function stores one value in the field of each
// object, before the object gets there and not again after that. The value is
// then a phi, a select or a freeze of the stored values. If LLVM turned the
// stores into one store through the same phi, select or freeze, the value is
// what that stores. LLVM doesn't replace the load itself if there is a call in
// between that could write to the objects.
static bool forward_joined_field(LoadInst& load, const DataLayout& DL,
  function_ref<const DominatorTree&()> dominators, unsigned& budget)
{
  if(!load.isUnordered() || !load.getType()->isPointerTy())
    return false;

  const Address root = resolve(
    load.getOperandUse(load.getPointerOperandIndex()), 0, DL);

  if(choices_of(root.first).empty())
    return false;

  // The value of the field at each address. First find the stored values, so
  // that nothing has changed if one of them isn't known.
  SmallDenseMap<Address, Value*, 8> values;
  SmallVector<Address, 8> joins{root};
  values[root] = nullptr;
  const StoreInst* joined_store = nullptr;
  bool is_read = false;
  unsigned inputs = 0;
  unsigned uses = 0;

  for(unsigned i = 0; i < joins.size(); i++)
  {
    const Address join = joins[i];

    for(const Use& choice : choices_of(join.first))
    {
      const Address input = resolve(choice, join.second, DL);

      if(++inputs > MAX_CHOICES)
        return false;

      if(is_new_object(input.first))
      {
        const StoreInst* store = only_pointer_store(input.first, input.second,
          load, DL, uses, budget, is_read);

        if(store == nullptr)
          return false;

        Value* value = stored_pointer(*store);

        // Loads of descriptors are folded separately.
        if((value->getType() != load.getType()) || is_descriptor(value))
          return false;

        // If this store dominates the load, then each time the address changes,
        // the store runs before the load. It then writes to the object that the
        // load reads.
        if(resolve(store->getOperandUse(store->getPointerOperandIndex()), 0,
          DL) == root)
        {
          if(!dominators().dominates(store, &load))
            return false;

          // The collector can read the field of an object on the heap.
          is_read |= !isa<AllocaInst>(input.first);
          joined_store = store;
          continue;
        }

        // Each use needs its own check of when the store runs.
        if(!is_stored_before_join(*store, input.first, choice, DL, dominators,
          budget))
          return false;

        values[input] = value;
        continue;
      }

      if(choices_of(input.first).empty())
        return false;

      if(values.insert({input, nullptr}).second)
        joins.push_back(input);
    }
  }

  // A store through the address can write to each of the objects, so it is the
  // only store for all of them.
  if(joined_store != nullptr)
  {
    load.replaceAllUsesWith(stored_pointer(*joined_store));
  } else {
    rebuild_joins(joins, load.getType(), DL, values);
    load.replaceAllUsesWith(values[root]);
  }

  load.eraseFromParent();

  // HeapToStack can't move an object that is stored through a phi, a select or
  // a freeze.
  if((joined_store != nullptr) && !is_read && !joined_store->isVolatile())
    const_cast<StoreInst*>(joined_store)->eraseFromParent();
  return true;
}

// Finds everything that `address` can be. `use` is where the address is used.
// It can be nullptr if the address is a phi, a select or a freeze. Returns
// false if one of the values isn't known, or if there are too many values or
// inputs.
static bool find_origins(const Value* address, const Use* use,
  unsigned max_origins, const DataLayout& DL,
  SmallVectorImpl<ObjectOrigin>& origins)
{
  const unsigned bits = DL.getIndexTypeSizeInBits(address->getType());
  SmallVector<std::tuple<const Value*, const Use*, APInt>, 8> work{
    {address, use, APInt(bits, 0)}};
  SmallDenseSet<std::pair<const Value*, int64_t>, 8> seen;
  unsigned inputs = 0;

  while(!work.empty())
  {
    auto [value, value_use, offset] = work.pop_back_val();
    const auto [base, base_offset] = split_address(value, DL);
    offset += base_offset;

    const bool is_object = is_object_base(base);

    if(is_object || ((bits == 64) && computeKnownBits(base, DL).isNegative()))
    {
      if(origins.size() == max_origins)
        return false;

      origins.push_back({base, offset, value_use, !is_object});
      continue;
    }

    // A loop can make a phi its own input.
    if(!seen.insert({base, offset.getSExtValue()}).second)
      continue;

    const auto choices = choices_of(base);
    inputs += range_size(choices);

    if(choices.empty() || (inputs > MAX_CHOICES))
      return false;

    for(const Use& choice : choices)
      work.push_back({choice.get(), &choice, offset});
  }

  return true;
}

Constant* descriptor_of_origin(const ObjectOrigin& origin, const APInt& offset,
  const DataLayout& DL, function_ref<const DominatorTree&()> dominators)
{
  if(origin.is_number)
    return nullptr;

  const APInt total = origin.offset + offset;

  // If this is an input of a phi, the descriptor has to be stored before the
  // edge of that input. Before the load isn't enough: in a loop, the phi can
  // have an object from an earlier iteration.
  if(is_new_object(origin.base))
    return stored_descriptor(origin.base, total, *origin.use, DL, dominators);

  Constant* descriptor = ConstantFoldLoadFromConstPtr(
    const_cast<GlobalVariable*>(cast<GlobalVariable>(origin.base)),
    origin.base->getType(), total, DL);
  return is_descriptor(descriptor) ? descriptor : nullptr;
}

bool origins_of_join(const Instruction& root, unsigned max_origins,
  SmallVectorImpl<ObjectOrigin>& origins)
{
  const DataLayout& DL = root.getModule()->getDataLayout();

  // An offset from a tagged number is poison.
  return find_origins(&root, nullptr, max_origins, DL, origins) &&
    none_of(origins, [](const ObjectOrigin& origin) {
      return origin.is_number && !origin.offset.isZero(); });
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
  SmallVector<ObjectOrigin, 4> origins;

  if(!find_origins(address.get(), &address, MAX_CHOICES, DL, origins))
    return false;

  // LLVM can turn a store in each branch of an `if` into one store behind it.
  const auto [base, offset] = split_address(address.get(), DL);

  if(!choices_of(base).empty())
  {
    Constant* descriptor = stored_descriptor(base, offset, address, DL,
      dominators);

    if((descriptor != nullptr) && (descriptor->getType() == load.getType()))
    {
      descriptors.insert(descriptor);
      return true;
    }
  }

  const APInt start(DL.getIndexTypeSizeInBits(address->getType()), 0);

  for(const ObjectOrigin& origin : origins)
  {
    // The load can't run if the address is a tagged number, because codegen
    // tests the tag first.
    if(origin.is_number)
      continue;

    Constant* descriptor = descriptor_of_origin(origin, start, DL, dominators);

    if((descriptor == nullptr) || (descriptor->getType() != load.getType()))
      return false;

    descriptors.insert(descriptor);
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
  FunctionAnalysisManager& analyses, unsigned& field_budget,
  unsigned& join_budget)
{
  auto dominators = [&]() -> const DominatorTree& {
    return analyses.getResult<DominatorTreeAnalysis>(function);
  };
  const DataLayout& DL = function.getParent()->getDataLayout();
  bool changed = false;

  for(Instruction& inst : make_early_inc_range(instructions(function)))
  {
    auto load = dyn_cast<LoadInst>(&inst);

    if((load != nullptr) &&
      forward_joined_field(*load, DL, dominators, field_budget))
    {
      changed = true;
      continue;
    }

    if(auto select = dyn_cast<SelectInst>(&inst))
    {
      if(simplify_correlated_inttoptr_select(*select, DL, dominators))
      {
        changed = true;
        continue;
      }
    }

    auto cmp = dyn_cast<ICmpInst>(&inst);
    Constant* result = nullptr;

    if((cmp != nullptr) && is_tag_test_of_object(cmp->getPredicate(),
      cmp->getOperand(0), cmp->getOperand(1), DL))
      result = ConstantInt::getFalse(cmp->getType());
    // InstCombine turns a test of the lowest bit into a truncation.
    else if((cmp != nullptr) || (load != nullptr) ||
      (isa<TruncInst>(inst) && inst.getType()->isIntegerTy(1)))
      result = value_from_descriptors(inst, dominators);

    if(result == nullptr)
      continue;

    inst.replaceAllUsesWith(result);
    inst.eraseFromParent();
    changed = true;
  }

  return fold_joined_tests(function, dominators, join_budget) || changed;
}

PreservedAnalyses FoldTagTests::run(Function& function,
  FunctionAnalysisManager& analyses)
{
  if(!function.hasFnAttribute(PONY_ATTR_GENERATED))
    return PreservedAnalyses::all();

  unsigned field_budget = MAX_FIELD_WORK;
  unsigned join_budget = MAX_JOIN_WORK;
  bool changed = false;

  // Removing a branch can turn the operand of another test into an object's
  // address.
  while(fold_tag_tests(function, analyses, field_budget, join_budget))
  {
    changed = true;
    analyses.invalidate(function, PreservedAnalyses::none());

    FunctionPassManager passes;
    passes.addPass(SimplifyCFGPass());
    passes.addPass(InstCombinePass());
    // InstCombine can find that a branch is always taken. Remove the other
    // edge, because its phi input can stop the next fold.
    passes.addPass(SimplifyCFGPass());
    // Removing a branch or simplifying a correlated select can leave a dead
    // phi cycle that still uses a ptrtoint of a new object.
    passes.addPass(ADCEPass());
    passes.run(function, analyses);
  }

  return changed ? PreservedAnalyses::none() : PreservedAnalyses::all();
}

} // namespace pony
