#include "fold_joined_tests.h"
#include "fold_tag_tests.h"

#include <llvm/ADT/DenseSet.h>
#include <llvm/ADT/MapVector.h>
#include <llvm/ADT/SetVector.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/Analysis/ConstantFolding.h>
#include <llvm/Analysis/ValueTracking.h>
#include <llvm/IR/Constants.h>
#include <llvm/IR/DataLayout.h>
#include <llvm/IR/Dominators.h>
#include <llvm/IR/InstIterator.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/Module.h>
#include <llvm/Support/KnownBits.h>

using namespace llvm;

namespace pony {

// Each origin costs a walk of the code behind the join.
static constexpr unsigned MAX_ORIGINS = 16;

// How many instructions to evaluate for one join, over all of its origins. A
// phi counts once for each input.
static constexpr unsigned MAX_EVALUATED = 16384;

namespace {

// What is known about a value.
struct Fact
{
  enum Kind : uint8_t
  {
    // Nothing that computes it has run yet.
    NotRun,
    // `constant` is the value.
    Known,
    // An integer of which some bits are known.
    Bits,
    Any
  };

  Kind kind = NotRun;
  Constant* constant = nullptr;
  KnownBits bits;

  static Fact any() { Fact f; f.kind = Any; return f; }

  static Fact known(Constant* value)
  {
    if((value == nullptr) || isa<UndefValue>(value))
      return any();

    Fact f;
    f.kind = Known;
    f.constant = value;
    return f;
  }

  static Fact of_bits(const KnownBits& bits, Type* type)
  {
    if(bits.hasConflict() || bits.isUnknown())
      return any();

    if(bits.isConstant())
      return known(ConstantInt::get(type, bits.getConstant()));

    Fact f;
    f.kind = Bits;
    f.bits = bits;
    return f;
  }

  KnownBits known_bits(unsigned width) const
  {
    if(kind == Bits)
      return bits;

    if(kind == Known)
    {
      if(auto value = dyn_cast<ConstantInt>(constant))
        return KnownBits::makeConstant(value->getValue());
    }

    return KnownBits(width);
  }

  bool operator==(const Fact& that) const
  {
    return (kind == that.kind) && (constant == that.constant) &&
      ((kind != Bits) || (bits == that.bits));
  }
};

// Works out the values that the code behind a join computes, for one of the
// values that the join can have. Only the blocks that the join dominates count,
// without the join's own block when the code gets back to it: then the join has
// a new value.
class Evaluation
{
public:
  Evaluation(const Instruction& root, const ObjectOrigin& origin,
    const DominatorTree& dominators, const DataLayout& DL, unsigned& budget) :
    root(root), origin(origin), dominators(dominators), DL(DL), budget(budget)
  {}

  // Returns false if it runs out of budget.
  bool run()
  {
    const BasicBlock* start = root.getParent();
    live.insert(start);

    blocks.push_back(start);

    while(!work.empty() || !blocks.empty())
    {
      if(!blocks.empty())
      {
        visit_block(*blocks.pop_back_val());
        continue;
      }

      const Instruction* inst = work.pop_back_val();

      if(live.contains(inst->getParent()) && !visit(*inst))
        return false;
    }

    return !exhausted;
  }

  bool is_live(const BasicBlock* block) const { return live.contains(block); }

  const MapVector<const Instruction*, Fact>& results() const { return facts; }

private:
  const Instruction& root;
  const ObjectOrigin& origin;
  const DominatorTree& dominators;
  const DataLayout& DL;
  unsigned& budget;
  bool exhausted = false;

  // In the order of the evaluation, so that the result doesn't depend on
  // addresses.
  MapVector<const Instruction*, Fact> facts;
  DenseSet<const BasicBlock*> live;
  DenseSet<std::pair<const BasicBlock*, const BasicBlock*>> live_edges;
  SmallVector<const Instruction*, 64> work;
  SmallVector<const BasicBlock*, 16> blocks;

  // Whether the value is in the block of the root and doesn't come after it. A
  // phi there can have a value from an earlier iteration.
  bool is_before_root(const Instruction& inst) const
  {
    return (&inst != &root) && (inst.getParent() == root.getParent()) &&
      (isa<PHINode>(inst) || inst.comesBefore(&root));
  }

  bool is_settled(const Instruction& inst) const
  {
    auto found = facts.find(&inst);
    return (found != facts.end()) && (found->second.kind == Fact::Any);
  }

  void visit_block(const BasicBlock& block)
  {
    const bool has_root = &block == root.getParent();

    for(const Instruction& inst : make_range(
      has_root ? root.getIterator() : block.begin(), block.end()))
    {
      if(!visit(inst))
        return;
    }
  }

  void take_edge(const BasicBlock* from, const BasicBlock* to)
  {
    if(!live_edges.insert({from, to}).second || (to == root.getParent()) ||
      !dominators.dominates(root.getParent(), to))
      return;

    if(live.insert(to).second)
    {
      blocks.push_back(to);
      return;
    }

    for(const PHINode& phi : to->phis())
      work.push_back(&phi);
  }

  bool visit(const Instruction& inst)
  {
    auto phi = dyn_cast<PHINode>(&inst);
    const unsigned cost = (phi != nullptr) ? phi->getNumIncomingValues() : 1;

    if(budget < cost)
    {
      exhausted = true;
      return false;
    }

    budget -= cost;

    // A fact only ever gets weaker.
    if(is_before_root(inst) || is_settled(inst))
      return true;

    if(inst.isTerminator())
    {
      // The result of an invoke.
      if(!inst.getType()->isVoidTy())
        facts[&inst] = Fact::any();

      visit_terminator(inst);
      return !exhausted;
    }

    Fact fact = evaluate(inst);
    Fact& old = facts[&inst];

    if(old == fact)
      return true;

    old = fact;

    for(const User* user : inst.users())
      work.push_back(cast<Instruction>(user));

    return true;
  }

  void visit_terminator(const Instruction& inst)
  {
    const BasicBlock* block = inst.getParent();
    const Value* condition = nullptr;

    if(auto br = dyn_cast<CondBrInst>(&inst))
      condition = br->getCondition();
    else if(auto sw = dyn_cast<SwitchInst>(&inst))
      condition = sw->getCondition();

    if(condition != nullptr)
    {
      Fact fact = fact_of(condition);

      if(fact.kind == Fact::NotRun)
        return;

      if(fact.kind == Fact::Known)
      {
        if(auto value = dyn_cast<ConstantInt>(fact.constant))
        {
          take_edge(block, isa<CondBrInst>(inst) ?
            inst.getSuccessor(value->isZero() ? 1 : 0) :
            cast<SwitchInst>(inst).findCaseValue(value)->getCaseSuccessor());
          return;
        }
      }
    }

    for(const BasicBlock* to : successors(block))
      take_edge(block, to);
  }

  Fact fact_of(const Value* value) const
  {
    if(auto constant = dyn_cast<Constant>(value))
      return Fact::known(const_cast<Constant*>(constant));

    if(value == &root)
    {
      auto constant = dyn_cast<Constant>(origin.base);
      return ((constant != nullptr) && origin.offset.isZero()) ?
        Fact::known(const_cast<Constant*>(constant)) : Fact::any();
    }

    auto inst = dyn_cast<Instruction>(value);

    if((inst == nullptr) ||
      !dominators.dominates(root.getParent(), inst->getParent()) ||
      is_before_root(*inst))
      return Fact::any();

    return facts.lookup(inst);
  }

  // Whether this is an address in the object that the root can be, or the
  // tagged number that it can be. Sets the offset from the root.
  bool is_at_root(const Value* address, APInt& offset) const
  {
    offset = APInt(DL.getIndexTypeSizeInBits(address->getType()), 0);
    return address->stripAndAccumulateInBoundsConstantOffsets(DL, offset) ==
      &root;
  }

  static Fact merge(const Fact& a, const Fact& b)
  {
    if((a.kind == Fact::NotRun) || (a == b))
      return b;

    return (b.kind == Fact::NotRun) ? a : Fact::any();
  }

  Fact evaluate(const Instruction& inst) const
  {
    Type* type = inst.getType();

    if(&inst == &root)
      return fact_of(&root);

    if(!type->isIntegerTy() && !type->isPointerTy())
      return Fact::any();

    if(auto phi = dyn_cast<PHINode>(&inst))
    {
      Fact result;

      for(unsigned i = 0, e = phi->getNumIncomingValues(); i < e; i++)
      {
        if(live_edges.contains({phi->getIncomingBlock(i), phi->getParent()}))
          result = merge(result, fact_of(phi->getIncomingValue(i)));
      }

      return result;
    }

    if(auto select = dyn_cast<SelectInst>(&inst))
    {
      Fact condition = fact_of(select->getCondition());

      if(condition.kind == Fact::NotRun)
        return condition;

      if(condition.kind == Fact::Known)
      {
        if(auto value = dyn_cast<ConstantInt>(condition.constant))
          return fact_of(value->isZero() ? select->getFalseValue() :
            select->getTrueValue());
      }

      return merge(fact_of(select->getTrueValue()),
        fact_of(select->getFalseValue()));
    }

    APInt offset;

    if(auto cmp = dyn_cast<ICmpInst>(&inst))
    {
      const Value* tested = tag_tested_pointer(cmp->getPredicate(),
        cmp->getOperand(0), cmp->getOperand(1), DL);

      if((tested != nullptr) && is_at_root(tested, offset))
        return Fact::known(ConstantInt::getBool(type, origin.is_number));
    }

    auto load = dyn_cast<LoadInst>(&inst);

    if(load != nullptr)
    {
      if(!load->isUnordered())
        return Fact::any();

      if(is_at_root(load->getPointerOperand(), offset))
      {
        Constant* descriptor = origin.is_number ? nullptr :
          descriptor_of_origin(origin, offset, DL,
            [&]() -> const DominatorTree& { return dominators; });
        return ((descriptor != nullptr) && (descriptor->getType() == type)) ?
          Fact::known(descriptor) : Fact::any();
      }
    }

    if(isa<PtrToIntInst>(inst) && origin.is_number &&
      is_at_root(inst.getOperand(0), offset) && offset.isZero() &&
      type->isIntegerTy(64))
      return Fact::of_bits(computeKnownBits(origin.base, DL), type);

    if((load == nullptr) && !isa<GetElementPtrInst, CastInst, BinaryOperator,
      ICmpInst>(inst))
      return Fact::any();

    SmallVector<Fact, 4> operands;
    SmallVector<Constant*, 4> constants;

    for(const Use& operand : inst.operands())
    {
      operands.push_back(fact_of(operand.get()));

      if(operands.back().kind == Fact::NotRun)
        return Fact();

      if(operands.back().kind == Fact::Known)
        constants.push_back(operands.back().constant);
    }

    if(constants.size() == operands.size())
    {
      Constant* folded = nullptr;

      if(load != nullptr)
        folded = ConstantFoldLoadFromConstPtr(constants[0], type, DL);
      else if(auto cmp = dyn_cast<ICmpInst>(&inst))
        folded = ConstantFoldCompareInstOperands(cmp->getPredicate(),
          constants[0], constants[1], DL);
      else
        folded = ConstantFoldInstOperands(const_cast<Instruction*>(&inst),
          constants, DL);

      return Fact::known(folded);
    }

    return evaluate_bits(inst, operands);
  }

  Fact evaluate_bits(const Instruction& inst, ArrayRef<Fact> operands) const
  {
    Type* type = inst.getType();
    const unsigned opcode = inst.getOpcode();

    if(!type->isIntegerTy() || ((opcode != Instruction::And) &&
      (opcode != Instruction::Or) && (opcode != Instruction::LShr)))
      return Fact::any();

    const unsigned width = type->getIntegerBitWidth();
    const KnownBits lhs = operands[0].known_bits(width);
    const KnownBits rhs = operands[1].known_bits(width);

    // LLVM can combine two conditions. The result can be known even if only one
    // of them is.
    if(opcode == Instruction::And)
      return Fact::of_bits(lhs & rhs, type);

    if(opcode == Instruction::Or)
      return Fact::of_bits(lhs | rhs, type);

    // The type of a tagged number is in its high bits.
    return Fact::of_bits(KnownBits::lshr(lhs, rhs), type);
  }
};

} // anonymous namespace

// Whether the code could test what this value is: its tag bit or its
// descriptor.
static bool is_tested(const Instruction& root, const DataLayout& DL)
{
  SmallVector<const Value*, 8> addresses{&root};

  while(!addresses.empty())
  {
    for(const User* user : addresses.pop_back_val()->users())
    {
      if(auto load = dyn_cast<LoadInst>(user))
      {
        if(load->getType()->isPointerTy())
          return true;
      }
      else if(auto cmp = dyn_cast<ICmpInst>(user))
      {
        if(tag_tested_pointer(cmp->getPredicate(), cmp->getOperand(0),
          cmp->getOperand(1), DL) != nullptr)
          return true;
      }
      else if(isa<GetElementPtrInst>(user))
      {
        addresses.push_back(user);
      }
    }
  }

  return false;
}

static bool fold_tests_of(Instruction& root,
  function_ref<const DominatorTree&()> get_dominators, const DataLayout& DL,
  unsigned& budget)
{
  SmallVector<ObjectOrigin, 8> origins;

  if((budget == 0) || !is_tested(root, DL) ||
    !origins_of_join(root, MAX_ORIGINS, origins))
    return false;

  const DominatorTree& dominators = get_dominators();

  if(!dominators.isReachableFromEntry(root.getParent()))
    return false;

  // The value of each instruction, or nullptr if it isn't known or differs
  // between origins.
  MapVector<const Instruction*, Constant*> agreed;
  unsigned left = std::min(budget, MAX_EVALUATED);
  const unsigned start = left;
  bool complete = true;

  // The conversions of the root to an integer. A match only does that to read a
  // tagged number.
  SmallSetVector<Instruction*, 4> number_reads;
  bool has_object = false;

  for(User* user : root.users())
  {
    if(isa<PtrToIntInst>(user))
      number_reads.insert(cast<Instruction>(user));
  }

  for(const ObjectOrigin& origin : origins)
  {
    Evaluation evaluation(root, origin, dominators, DL, left);
    complete = evaluation.run();

    if(!complete)
      break;

    if(!origin.is_number)
    {
      has_object = true;
      number_reads.remove_if([&](const Instruction* read) {
        return evaluation.is_live(read->getParent()); });
    }

    for(const auto& [inst, fact] : evaluation.results())
    {
      if((inst == &root) || (fact.kind == Fact::NotRun) ||
        !evaluation.is_live(inst->getParent()))
        continue;

      Constant* value = (fact.kind == Fact::Known) ? fact.constant : nullptr;
      auto [found, is_new] = agreed.insert({inst, value});

      if(!is_new && (found->second != value))
        found->second = nullptr;
    }
  }

  budget -= start - left;

  if(!complete)
    return false;

  bool changed = false;

  for(auto [key, value] : agreed)
  {
    auto inst = const_cast<Instruction*>(key);

    if((value == nullptr) || inst->use_empty())
      continue;

    // HeapToStack needs the tag test in front of a conversion of another join
    // that can be one of these objects. It is replaced when that join is the
    // root, because its conversions are changed then too.
    if(auto cmp = dyn_cast<ICmpInst>(inst))
    {
      const Value* tested = tag_tested_pointer(cmp->getPredicate(),
        cmp->getOperand(0), cmp->getOperand(1), DL);

      if((tested != nullptr) && (tested->stripInBoundsOffsets() != &root))
        continue;
    }

    inst->replaceAllUsesWith(value);
    changed = true;
  }

  // HeapToStack only ignores a conversion of an object's address if a tag test
  // guards it. That test can be one of those that were just replaced, or
  // LLVM can combine it with another one. So take the objects out of what the
  // conversion reads.
  number_reads.remove_if([](const Instruction* read) {
    return read->use_empty(); });

  if(has_object && !number_reads.empty())
  {
    Value* numbers = numbers_of_join(root);

    for(Instruction* read : number_reads)
      read->setOperand(0, numbers);

    changed = true;
  }

  return changed;
}

bool fold_joined_tests(Function& function,
  function_ref<const DominatorTree&()> dominators, unsigned& budget)
{
  const DataLayout& DL = function.getParent()->getDataLayout();
  bool changed = false;

  for(Instruction& inst : instructions(function))
  {
    if(inst.getType()->isPointerTy() &&
      isa<PHINode, SelectInst, FreezeInst>(inst))
      changed |= fold_tests_of(inst, dominators, DL, budget);
  }

  return changed;
}

} // namespace pony
