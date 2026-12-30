#include "remove_covered_polls.h"
#include "gc_calls.h"
#include "../common/lto_attributes.h"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <set>
#include <tuple>

#include <llvm/ADT/DenseMap.h>
#include <llvm/ADT/DepthFirstIterator.h>
#include <llvm/ADT/PostOrderIterator.h>
#include <llvm/ADT/SetVector.h>
#include <llvm/ADT/SmallPtrSet.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/Analysis/InstructionSimplify.h>
#include <llvm/Analysis/TargetLibraryInfo.h>
#include <llvm/Analysis/ValueTracking.h>
#include <llvm/IR/CFG.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/IntrinsicInst.h>
#include <llvm/IR/Module.h>
#include <llvm/IR/ValueHandle.h>
#include <llvm/Transforms/Utils/Local.h>

using namespace llvm;

namespace pony {

namespace {

// Where a heap test reads the two fields that it compares. `root` is what the
// scheduler context's address comes from: the thread-local variable that holds
// it, the function that returned it, or another value of the function.
using HeapFields = std::tuple<const Value*, int64_t, int64_t, int64_t>;

// A branch on whether heap.used is above heap.next_gc.
struct HeapTest
{
  HeapFields fields;
  const LoadInst* used;
  const LoadInst* next;
  // The actor that has the two fields.
  const Value* actor;
  // The successor that runs when a collection is due.
  unsigned due;
};

// What is known at a point of a function. The values are in order: where two
// paths meet, the lower one holds.
enum class Coverage
{
  uncovered,
  // The point is covered if the function's entry is.
  as_at_entry,
  covered
};

} // namespace

// The value that a phi always has, or `value` itself.
static const Value* look_through_phis(const Value* value)
{
  while(auto* phi = dyn_cast<PHINode>(value))
  {
    const Value* only = phi->hasConstantValue();
    if(only == nullptr || only == phi)
      break;
    value = only;
  }
  return value;
}

// What `address` is a constant offset from. Sets `offset` to that offset.
static const Value* base_and_offset(const Value* address, const DataLayout& dl,
  int64_t& offset)
{
  offset = 0;
  while(true)
  {
    APInt part(dl.getIndexTypeSizeInBits(address->getType()), 0);
    const Value* base = look_through_phis(
      address->stripAndAccumulateConstantOffsets(dl, part, true));
    offset += part.getSExtValue();
    if(base == address)
      return base;
    address = base;
  }
}

// What the scheduler context `context` comes from: HeapFields' root.
static const Value* context_root(const Value* context)
{
  if(auto* call = dyn_cast<CallBase>(context))
  {
    if(const Function* callee = call->getCalledFunction())
      return callee;
  }
  auto* load = dyn_cast<LoadInst>(context);
  if(load == nullptr)
    return context;
  const Value* address = look_through_phis(load->getPointerOperand());
  auto* thread_local_address = dyn_cast<IntrinsicInst>(address);
  if(thread_local_address != nullptr &&
    thread_local_address->getIntrinsicID() == Intrinsic::threadlocal_address)
    return thread_local_address->getArgOperand(0);
  return address;
}

// The heap test that `terminator` branches on. It compares two fields of an
// actor that is itself loaded from a field of a scheduler context. So can other
// code, so a result is a heap test only when a poll reads the same fields.
static std::optional<HeapTest> heap_test(const Instruction* terminator,
  const DataLayout& dl)
{
  auto* branch = dyn_cast<CondBrInst>(terminator);
  if(branch == nullptr)
    return std::nullopt;
  const Value* condition = branch->getCondition();
  if(auto* freeze = dyn_cast<FreezeInst>(condition))
    condition = freeze->getOperand(0);
  auto* compare = dyn_cast<ICmpInst>(condition);
  if(compare == nullptr)
    return std::nullopt;
  auto* used = dyn_cast<LoadInst>(compare->getOperand(0));
  auto* next = dyn_cast<LoadInst>(compare->getOperand(1));
  if(used == nullptr || next == nullptr)
    return std::nullopt;
  unsigned due;
  switch(compare->getPredicate())
  {
    case ICmpInst::ICMP_UGT: due = 0; break;
    case ICmpInst::ICMP_ULE: due = 1; break;
    case ICmpInst::ICMP_ULT: due = 0; std::swap(used, next); break;
    case ICmpInst::ICMP_UGE: due = 1; std::swap(used, next); break;
    default: return std::nullopt;
  }
  int64_t used_offset, next_offset, actor_offset;
  const Value* actor =
    base_and_offset(used->getPointerOperand(), dl, used_offset);
  if(actor != base_and_offset(next->getPointerOperand(), dl, next_offset))
    return std::nullopt;
  auto* current = dyn_cast<LoadInst>(actor);
  if(current == nullptr)
    return std::nullopt;
  const Value* context =
    base_and_offset(current->getPointerOperand(), dl, actor_offset);
  HeapFields fields{context_root(context), actor_offset, used_offset,
    next_offset};
  return HeapTest{fields, used, next, actor, due};
}

// Whether a call in `block` begins a poll's collection.
static bool begins_collection(const BasicBlock& block)
{
  for(const Instruction& inst : block)
  {
    auto* call = dyn_cast<CallBase>(&inst);
    if(call != nullptr && beginsGcCollection(*call))
      return true;
  }
  return false;
}

// Whether `terminator` branches on a flag of `actor`: it compares a loaded
// field, or some of its bits, with a constant.
static bool tests_a_flag(const Instruction* terminator, const Value* actor,
  const DataLayout& dl)
{
  auto* branch = dyn_cast<CondBrInst>(terminator);
  auto* compare = branch == nullptr ? nullptr :
    dyn_cast<ICmpInst>(branch->getCondition());
  if(compare == nullptr || !isa<Constant>(compare->getOperand(1)))
    return false;
  const Value* flags = compare->getOperand(0);
  if(auto* bits = dyn_cast<BinaryOperator>(flags))
  {
    if(bits->getOpcode() != Instruction::And ||
      !isa<Constant>(bits->getOperand(1)))
      return false;
    flags = bits->getOperand(0);
  }
  auto* load = dyn_cast<LoadInst>(flags);
  int64_t offset;
  return load != nullptr &&
    base_and_offset(load->getPointerOperand(), dl, offset) == actor;
}

// Whether the heap test `test` is the start of a poll and `due`, the block that
// runs when a collection is due, is the rest of it. The poll then either begins
// a collection or finds a flag of the actor that turns collections off.
static bool is_rest_of_poll(const HeapTest& test, const BasicBlock& due,
  const DataLayout& dl)
{
  if(begins_collection(due))
    return true;
  if(!tests_a_flag(due.getTerminator(), test.actor, dl))
    return false;
  for(const BasicBlock* next : successors(&due))
  {
    if(begins_collection(*next))
      return true;
  }
  return false;
}

// Whether `inst`, which isn't a call, can change a field that a heap test
// reads. Only plain stores in the runtime's C code write those fields, and
// clang gives a plain store to a size_t a TBAA tag, because
// src/libponyrt/CMakeLists.txt builds the runtime's bitcode with
// -fstrict-aliasing. ponyc gives its stores none.
static bool can_write_heap_fields(const Instruction& inst)
{
  if(!inst.mayWriteToMemory())
    return false;
  auto* store = dyn_cast<StoreInst>(&inst);
  return store == nullptr ||
    (store->getMetadata(LLVMContext::MD_tbaa) != nullptr &&
      !isa<AllocaInst>(getUnderlyingObject(store->getPointerOperand())));
}

namespace {

class Polls
{
public:
  Polls(Module& module, FunctionAnalysisManager& analyses)
    : module(module), analyses(analyses), dl(module.getDataLayout()) {}

  bool run();

private:
  struct Result
  {
    // The coverage at every return.
    Coverage at_return = Coverage::covered;
    // The calls to ponyint_gc_poll and the branches of heap tests that are
    // covered even when the function's entry isn't.
    SmallVector<Instruction*, 4> covered_polls;
  };

  Module& module;
  FunctionAnalysisManager& analyses;
  const DataLayout& dl;
  // The fields that the polls' own heap tests read.
  std::set<HeapFields> known;
  // The coverage at the return of each function with an exact definition.
  DenseMap<const Function*, Coverage> summaries;
  SmallVector<WeakTrackingVH, 8> dead_frame_seeds;

  bool find_polls();
  Coverage after(const Instruction& inst, Coverage state,
    const TargetLibraryInfo& library) const;
  bool is_current(const HeapTest& test, const Instruction& branch,
    const TargetLibraryInfo& library) const;
  Result walk(Function& f) const;
  bool remove(Function& f, ArrayRef<Instruction*> polls);
};

} // namespace

// Fills `known`. Returns whether the module polls.
bool Polls::find_polls()
{
  bool found = false;
  for(const Function& f : module)
  {
    if(f.isDeclaration())
      continue;
    // Blocks that can't run can have phis that refer to each other in a circle.
    for(const BasicBlock* reached : depth_first(&f.getEntryBlock()))
    {
      const BasicBlock& block = *reached;
      for(const Instruction& inst : block)
      {
        auto* call = dyn_cast<CallBase>(&inst);
        found |= call != nullptr && isGcPoll(call->getCalledFunction());
      }
      auto test = heap_test(block.getTerminator(), dl);
      if(test && is_rest_of_poll(*test,
        *block.getTerminator()->getSuccessor(test->due), dl))
      {
        known.insert(test->fields);
        found = true;
      }
    }
  }
  return found;
}

// The coverage after `inst` when the coverage before it is `state`.
Coverage Polls::after(const Instruction& inst, Coverage state,
  const TargetLibraryInfo& library) const
{
  auto* call = dyn_cast<CallBase>(&inst);
  if(call == nullptr)
    return can_write_heap_fields(inst) ? Coverage::uncovered : state;
  const Function* callee = call->getCalledFunction();
  if(isGcPoll(callee) || isGcCollectionEnd(callee) || beginsGcCollection(*call))
    return Coverage::covered;
  if(isAllocationFunction(callee))
    return Coverage::uncovered;
  // A pony.noalloc function can call pony_triggergc, which sets heap.next_gc to
  // request a collection. So only its body says whether it keeps the cover.
  bool keeps = passesCallRule(*call, library) && (call->onlyReadsMemory() ||
    callee == nullptr || !callee->hasFnAttribute(PONY_ATTR_NOALLOC));
  Coverage result = keeps ? state : Coverage::uncovered;
  auto summary = summaries.find(callee);
  if(summary != summaries.end())
  {
    result = std::max(result, summary->second == Coverage::as_at_entry ?
      state : summary->second);
  }
  return result;
}

// Whether the values that `test` loaded are still the fields' values at
// `branch`, as far as the block of `branch` shows.
bool Polls::is_current(const HeapTest& test, const Instruction& branch,
  const TargetLibraryInfo& library) const
{
  if(test.used->getParent() != branch.getParent() ||
    test.next->getParent() != branch.getParent())
    return false;
  const Instruction* first = test.used->comesBefore(test.next) ? test.used :
    test.next;
  for(const Instruction* inst = first; inst != &branch;
    inst = inst->getNextNode())
  {
    if(after(*inst, Coverage::covered, library) != Coverage::covered)
      return false;
  }
  return true;
}

// Finds the coverage of each point of `f` with the current summaries.
Polls::Result Polls::walk(Function& f) const
{
  auto& library = analyses.getResult<TargetLibraryAnalysis>(f);
  ReversePostOrderTraversal<Function*> order(&f);
  // The coverage at the start of each block. A block starts as covered, and
  // each pass over the function can only take coverage away.
  DenseMap<const BasicBlock*, Coverage> at_start;
  for(BasicBlock* block : order)
    at_start[block] = Coverage::covered;
  at_start[&f.getEntryBlock()] = Coverage::as_at_entry;

  auto visit = [&](BasicBlock& block, auto&& edge, auto&& poll)
  {
    Coverage state = at_start.lookup(&block);
    for(Instruction& inst : block)
    {
      if(inst.isTerminator() && !isa<CallBase>(&inst))
        break;
      auto* call = dyn_cast<CallInst>(&inst);
      if(call != nullptr && isGcPoll(call->getCalledFunction()))
        poll(inst, state);
      state = after(inst, state, library);
    }
    Instruction* terminator = block.getTerminator();
    auto test = heap_test(terminator, dl);
    if(test && known.count(test->fields) != 0)
    {
      poll(*terminator, state);
      bool current = is_current(*test, *terminator, library);
      BasicBlock* due = terminator->getSuccessor(test->due);
      edge(*terminator->getSuccessor(1 - test->due),
        current ? Coverage::covered : state);
      edge(*due, current && is_rest_of_poll(*test, *due, dl) ?
        Coverage::covered : state);
      return state;
    }
    for(BasicBlock* next : successors(&block))
      edge(*next, isa<CallBase>(terminator) ? Coverage::uncovered : state);
    return state;
  };

  bool changed = true;
  while(changed)
  {
    changed = false;
    for(BasicBlock* block : order)
    {
      visit(*block, [&](BasicBlock& next, Coverage state)
      {
        Coverage& start = at_start[&next];
        if(state < start)
        {
          start = state;
          changed = true;
        }
      }, [](Instruction&, Coverage){});
    }
  }

  Result result;
  for(BasicBlock* block : order)
  {
    Coverage at_end = visit(*block, [](BasicBlock&, Coverage){},
      [&](Instruction& poll, Coverage state)
      {
        if(state == Coverage::covered)
          result.covered_polls.push_back(&poll);
      });
    if(isa<ReturnInst>(block->getTerminator()))
      result.at_return = std::min(result.at_return, at_end);
  }
  return result;
}

// Removes the polls that walk found: a call returns null, which is what
// ponyint_gc_poll returns when it doesn't collect, and a branch goes where it
// goes when no collection is due.
bool Polls::remove(Function& f, ArrayRef<Instruction*> polls)
{
  if(polls.empty())
    return false;
  LLVMContext& context = module.getContext();
  SmallVector<Instruction*, 4> calls;
  SmallVector<WeakTrackingVH, 8> pending_seeds;
  for(Instruction* poll : polls)
  {
    if(auto* branch = dyn_cast<CondBrInst>(poll))
    {
      Value* condition = branch->getCondition();
      branch->setCondition(
        ConstantInt::getBool(context, heap_test(branch, dl)->due != 0));
      RecursivelyDeleteTriviallyDeadInstructions(condition);
    }
    else
    {
      calls.push_back(poll);
    }
  }
  for(Instruction* call : calls)
  {
    auto* cb = cast<CallBase>(call);
    if(cb->arg_size() >= 2)
    {
      Value* frame = cb->getArgOperand(1);
      if(isa<Instruction>(frame) || isa<Constant>(frame))
        pending_seeds.push_back(frame);
    }
    if(cb->arg_size() >= 3)
    {
      Value* actor = cb->getArgOperand(2);
      if(isa<Instruction>(actor) || isa<Constant>(actor))
        pending_seeds.push_back(actor);
    }
    replaceAndRecursivelySimplify(call,
      ConstantPointerNull::get(cast<PointerType>(call->getType())));
    call->eraseFromParent();
  }
  for(BasicBlock& block : f)
  {
    // Snapshot successor PHI inputs before ConstantFoldTerminator strips
    // pruned predecessor edges from those PHIs.
    SmallPtrSet<BasicBlock*, 4> seen_succs;
    SmallVector<std::pair<BasicBlock*, SmallVector<WeakTrackingVH, 4>>, 4>
      phi_inputs;
    for(BasicBlock* succ : successors(&block))
    {
      if(!seen_succs.insert(succ).second || succ->phis().empty())
        continue;
      SmallVector<WeakTrackingVH, 4> vals;
      for(PHINode& phi : succ->phis())
        vals.push_back(phi.getIncomingValueForBlock(&block));
      phi_inputs.emplace_back(succ, std::move(vals));
    }
    if(ConstantFoldTerminator(&block, true))
    {
      SmallPtrSet<BasicBlock*, 4> remaining(
        succ_begin(&block), succ_end(&block));
      for(auto& [succ, vals] : phi_inputs)
      {
        if(remaining.contains(succ))
          continue;
        for(const WeakTrackingVH& vh : vals)
        {
          Value* v = vh;
          if(isa_and_nonnull<Instruction>(v) || isa_and_nonnull<Constant>(v))
            pending_seeds.push_back(v);
        }
      }
    }
  }
  // Collect dead-frame seeds from removed polls, pruned PHI edges, and
  // unreachable blocks before removeUnreachableBlocks deletes those blocks.
  SmallPtrSet<BasicBlock*, 16> reachable;
  for(BasicBlock* bb : depth_first(&f.getEntryBlock()))
    reachable.insert(bb);
  SmallPtrSet<Value*, 32> seeded;
  auto seed_value = [&](Value* v) {
    if(v == nullptr || !seeded.insert(v).second)
      return;
    if(auto* op_inst = dyn_cast<Instruction>(v))
    {
      if(reachable.contains(op_inst->getParent()))
        dead_frame_seeds.push_back(op_inst);
    }
    else if(auto* c = dyn_cast<Constant>(v))
    {
      dead_frame_seeds.push_back(c);
    }
  };
  for(const WeakTrackingVH& seed : pending_seeds)
    seed_value(seed);
  for(BasicBlock& bb : f)
  {
    if(reachable.contains(&bb))
      continue;
    for(Instruction& inst : bb)
    {
      for(Value* op : inst.operands())
        seed_value(op);
    }
    for(BasicBlock* succ : successors(&bb))
    {
      if(!reachable.contains(succ))
        continue;
      for(PHINode& phi : succ->phis())
        seed_value(phi.getIncomingValueForBlock(&bb));
    }
  }
  removeUnreachableBlocks(f);
  return true;
}

bool Polls::run()
{
  if(!find_polls())
    return false;
  // Start with each summary as covered and take away what the function's body
  // doesn't support. A recursive call then relies on a summary that isn't final
  // yet. That's right, because the innermost call of the recursion returns
  // first, and it relies on no other.
  SetVector<Function*> work;
  for(Function& f : module)
  {
    if(!f.isDeclaration() && f.hasExactDefinition())
    {
      summaries[&f] = Coverage::covered;
      work.insert(&f);
    }
  }
  while(!work.empty())
  {
    Function* f = work.pop_back_val();
    Coverage at_return = walk(*f).at_return;
    if(at_return >= summaries[f])
      continue;
    summaries[f] = at_return;
    for(User* user : f->users())
    {
      auto* call = dyn_cast<CallBase>(user);
      if(call == nullptr || call->getCalledFunction() != f)
        continue;
      auto caller = summaries.find(call->getFunction());
      if(caller != summaries.end() && caller->second != Coverage::uncovered)
        work.insert(call->getFunction());
    }
  }

  bool changed = false;
  for(Function& f : module)
  {
    if(!f.isDeclaration() && !f.hasOptNone())
      changed |= remove(f, walk(f).covered_polls);
  }
  if(changed)
    pony::cleanupDeadGcFrames(module, dead_frame_seeds);
  return changed;
}

// A poll collects when the actor's heap.used is above heap.next_gc. After a
// poll, heap.used is normally at or below next_gc: the poll either found that,
// or it collected and set next_gc from what is left. It stays that way until
// something allocates or writes one of the two fields. So a poll that every
// path reaches after another poll, with nothing like that in between, has
// nothing to do. The point before such a poll is covered, and the pass removes
// the poll. It does the same for a heap test that UnswitchPolledLoops put in
// front of a loop, and then the loop's copy without a poll is what runs.
//
// These cover the points after them:
//
// - A call to ponyint_gc_poll, or the heap test of a poll that the inliner put
//   in its place. Both ways out of the test are covered.
// - A heap test in front of a loop, on the way where no collection is due.
// - A call to a function that polls on every path and has nothing after its
//   last poll that uncovers, such as a collecting copy with an exit poll. The
//   pass finds these for the whole module before it removes anything.
//
// These uncover them:
//
// - A call to an allocation function.
// - A call to a function whose body uncovers.
// - A call to any other function whose body the pass can't use, if the call
//   fails the call rule (passesCallRule in gc_calls.h). Also if the function is
//   pony.noalloc and the call can write memory: it can request a collection.
// - A write that can change heap.used or heap.next_gc.
// - The end of a block that ends with a call, such as an invoke. ponyc makes
//   none.
//
// A function's entry is uncovered, so the first poll after an allocation always
// stays, whichever function it is in.
//
// A poll can leave next_gc below heap.used, because collections can be turned
// off and a collection can be refused. The next poll would then try again, and
// it can be one that this pass removed. The try moves to the next poll that
// isn't covered. That is safe, because a poll only offers a chance to collect.
//
// The pass runs after the inliner and UnswitchPolledLoops, because they make
// the inlined polls and the heap tests in front of loops. It must run after the
// last OptimizeGcCalls. That pass can send a call to a collecting copy to the
// ordinary method, which doesn't poll. A poll that this pass removed because of
// that call would then have nothing in its place, and a loop that allocates
// could run without a poll.
PreservedAnalyses RemoveCoveredPolls::run(Module& module,
  ModuleAnalysisManager& analyses)
{
  auto& functions =
    analyses.getResult<FunctionAnalysisManagerModuleProxy>(module).getManager();
  return Polls(module, functions).run() ? PreservedAnalyses::none() :
    PreservedAnalyses::all();
}

} // namespace pony
