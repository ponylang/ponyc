#include "unswitch_polled_loops.h"
#include "gc_calls.h"
#include "../common/lto_attributes.h"

#include <llvm/ADT/SmallVector.h>
#include <llvm/Analysis/LoopInfo.h>
#include <llvm/Analysis/TargetLibraryInfo.h>
#include <llvm/IR/Function.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/Metadata.h>
#include <llvm/Transforms/InstCombine/InstCombine.h>
#include <llvm/Transforms/Scalar/GVN.h>
#include <llvm/Transforms/Scalar/IndVarSimplify.h>
#include <llvm/Transforms/Scalar/LICM.h>
#include <llvm/Transforms/Scalar/LoopPassManager.h>
#include <llvm/Transforms/Scalar/SimpleLoopUnswitch.h>
#include <llvm/Transforms/Scalar/SimplifyCFG.h>
#include <llvm/Transforms/Utils/Cloning.h>
#include <llvm/Transforms/Utils/ValueMapper.h>

#include <memory>

using namespace llvm;

namespace pony {

static bool makes_ending_call(const BasicBlock& block)
{
  for(const Instruction& inst : block)
  {
    auto* call = dyn_cast<CallBase>(&inst);
    if(call != nullptr && isGcCollectionEnd(call->getCalledFunction()))
      return true;
  }
  return false;
}

// Whether `loop` itself polls: a block whose innermost loop is `loop` makes an
// ending call. A poll in a subloop belongs to the subloop.
static bool loop_polls(const Loop& loop, const LoopInfo& loops)
{
  for(BasicBlock* block : loop.blocks())
  {
    if(loops.getLoopFor(block) == &loop && makes_ending_call(*block))
      return true;
  }
  return false;
}

// Whether `call` is one of a poll's own calls.
static bool is_poll_call(const CallBase& call)
{
  if(isGcCollectionEnd(call.getCalledFunction()) || isGcRootBorrow(call))
    return true;
  for(const User* user : call.users())
  {
    auto* end = dyn_cast<CallBase>(user);
    if(end != nullptr && isGcCollectionEnd(end->getCalledFunction()) &&
      end->arg_size() > 0 && end->getArgOperand(0) == &call)
      return true;
  }
  return false;
}

// Whether `call` passes the C library clause of the call rule.
static bool is_library_call(const CallBase& call,
  const TargetLibraryInfo& library)
{
  LibFunc function;
  return library.getLibFunc(call, function) && library.has(function) &&
    call.getMemoryEffects().onlyAccessesInaccessibleOrArgMem();
}

// Whether each call in `loop`, its subloops included, passes the call rule.
static bool calls_only_non_allocating(const Loop& loop,
  const TargetLibraryInfo& library)
{
  for(BasicBlock* block : loop.blocks())
  {
    for(const Instruction& inst : *block)
    {
      auto* call = dyn_cast<CallBase>(&inst);
      if(call == nullptr)
        continue;
      const Function* callee = call->getCalledFunction();
      if(isAllocationFunction(callee))
        return false;
      if(is_poll_call(*call))
        continue;
      if(callee == nullptr ||
        !(callee->isIntrinsic() || callee->hasFnAttribute(PONY_ATTR_NOALLOC) ||
          call->onlyReadsMemory() || is_library_call(*call, library)))
        return false;
    }
  }
  return true;
}

// Whether F polls with an inlined heap test in each of its polls.
static bool polls_with_inlined_heap_test(const Function& F)
{
  // A gc_finish_roots body makes an ending call, but it isn't a poll.
  if(isGcFinishRoots(&F))
    return false;
  bool polls = false;
  for(const BasicBlock& block : F)
  {
    for(const Instruction& inst : block)
    {
      auto* call = dyn_cast<CallBase>(&inst);
      if(call == nullptr)
        continue;
      const Function* callee = call->getCalledFunction();
      if(isGcPoll(callee))
        return false;
      polls |= isGcCollectionEnd(callee);
    }
  }
  return polls;
}

// The loops that poll and pass the call rule: the loops to tag.
static SmallVector<Loop*, 4> polled_loops(const LoopInfo& loops,
  const TargetLibraryInfo& library)
{
  SmallVector<Loop*, 4> polled;
  for(Loop* loop : loops.getLoopsInPreorder())
  {
    if(loop_polls(*loop, loops) && calls_only_non_allocating(*loop, library))
      polled.push_back(loop);
  }
  return polled;
}

// Whether a block of F has its address taken. restore_body deletes F's blocks,
// and deleting a block whose address is taken replaces each blockaddress of
// the block with a placeholder constant (BasicBlock::~BasicBlock in
// llvm/lib/IR/BasicBlock.cpp). The restored body has new blocks, so those uses
// would not point to it.
static bool has_address_taken_block(const Function& F)
{
  for(const BasicBlock& block : F)
  {
    if(block.hasAddressTaken())
      return true;
  }
  return false;
}

// Whether an instruction of F has a DIAssignID. The copy that copy_body makes
// shares F's DIAssignID nodes. The group's passes find the dbg_assign records
// of an instruction through its DIAssignID, and they can change or delete those
// records. So the group could change the copy's records, and the body that
// restore_body puts back would have other debug info than F had.
//
// clang gives DIAssignIDs to a runtime that is built with -g at -O1 or above,
// unless it tunes the debug info for LLDB. When the inliner puts such a runtime
// instruction into F, the pass skips F, and F's loops get no copy.
static bool has_assignment_id(const Function& F)
{
  for(const BasicBlock& block : F)
  {
    for(const Instruction& inst : block)
    {
      if(inst.hasMetadata(LLVMContext::MD_DIAssignID))
        return true;
    }
  }
  return false;
}

// A copy of the body of F in a new function that is in no module. A function
// pass must not add a function to the module, because
// ModuleToFunctionPassAdaptor::run (llvm/lib/IR/PassManager.cpp) walks the
// module's function list while it runs the pass on each function. Until the
// copy is gone, its instructions are also users of the globals and the
// functions that F uses, F included when F calls itself. The group's passes
// don't depend on the users of a global. The verifier would report such a user
// as a reference from another module, but module verification runs after the
// pass returns, when the copy is gone. Function verification after each pass
// of the group (VerifyEach) checks the users of F, so it would report a
// self-calling F as used in another module. The pass doesn't support
// VerifyEach, and lld can't turn it on.
//
// Each instruction of the copy refers to the metadata nodes of the instruction
// that it copies, not to copies of them (RF_NoModuleLevelChanges in
// llvm/Transforms/Utils/ValueMapper.h). So the body that restore_body puts
// back has F's DISubprogram, lexical blocks and loop IDs, and no debug info is
// duplicated or left without its function. CloneFunctionInto would copy F's
// DISubprogram even with CloneFunctionChangeType::LocalChangesOnly
// (createIdentityMDPredicate in llvm/lib/Transforms/Utils/CloneFunction.cpp).
//
// The copy has no DISubprogram. So when restore_body replaces the uses of the
// copy's arguments with F's arguments, the debug records of the arguments move
// to F's arguments. If the copy had a DISubprogram other than F's,
// ValueAsMetadata::handleRAUW (llvm/lib/IR/Metadata.cpp) would drop them.
static std::unique_ptr<Function> copy_body(Function& F)
{
  std::unique_ptr<Function> copy(Function::Create(F.getFunctionType(),
    GlobalValue::PrivateLinkage, F.getAddressSpace()));
  ValueToValueMapTy map;
  for(Argument& arg : F.args())
    map[&arg] = copy->getArg(arg.getArgNo());
  for(BasicBlock& block : F)
  {
    map[&block] = CloneBasicBlock(&block, map, "", copy.get(), nullptr,
      /*MapAtoms=*/false);
  }
  for(BasicBlock& block : *copy)
  {
    for(Instruction& inst : block)
    {
      RemapInstruction(&inst, map, RF_NoModuleLevelChanges);
      RemapDbgRecordRange(nullptr, inst.getDbgRecordRange(), map,
        RF_NoModuleLevelChanges);
    }
  }
  return copy;
}

// Replaces the body of F with the body of `copy`, which copy_body made from F.
static void restore_body(Function& F, Function& copy)
{
  for(BasicBlock& block : F)
    block.dropAllReferences();
  while(!F.empty())
    F.begin()->eraseFromParent();
  F.splice(F.end(), &copy);
  for(Argument& arg : copy.args())
    arg.replaceAllUsesWith(F.getArg(arg.getArgNo()));
}

static bool has_tag(MDNode* id)
{
  return id != nullptr && findOptionMDForLoopID(id, polled_loop_tag) != nullptr;
}

namespace {

// Runs SimpleLoopUnswitch on a loop that carries the tag and passes the call
// rule, and leaves every other loop unchanged.
class UnswitchTaggedLoop : public OptionalPassInfoMixin<UnswitchTaggedLoop>
{
public:
  PreservedAnalyses run(Loop& loop, LoopAnalysisManager& analyses,
    LoopStandardAnalysisResults& results, LPMUpdater& updater)
  {
    if(!has_tag(loop.getLoopID()) ||
      !calls_only_non_allocating(loop, results.TLI))
      return PreservedAnalyses::all();
    return unswitch.run(loop, analyses, results, updater);
  }

private:
  SimpleLoopUnswitchPass unswitch{/*NonTrivial=*/true};
};

} // namespace

// A new loop ID: `id` without the tag, plus `add`. Null when nothing is left
// but the ID's reference to itself.
static MDNode* untagged(LLVMContext& context, MDNode* id,
  ArrayRef<MDNode*> add)
{
  MDNode* result = makePostTransformationMetadata(context, id,
    {polled_loop_tag}, add);
  return result->getNumOperands() > 1 ? result : nullptr;
}

// Turns off runtime unrolling on each tagged loop that no longer polls, and
// removes the tag from every loop ID in F. The group can leave a loop ID on a
// branch that is no longer a latch. Returns whether a tagged loop no longer
// polls.
static bool finish_polled_loops(Function& F, const LoopInfo& loops)
{
  LLVMContext& context = F.getContext();
  MDNode* no_runtime_unroll = MDNode::get(context,
    MDString::get(context, "llvm.loop.unroll.runtime.disable"));
  bool copied = false;
  for(Loop* loop : loops.getLoopsInPreorder())
  {
    MDNode* id = loop->getLoopID();
    if(!has_tag(id))
      continue;
    SmallVector<MDNode*, 1> add;
    if(!loop_polls(*loop, loops))
    {
      add.push_back(no_runtime_unroll);
      copied = true;
    }
    loop->setLoopID(untagged(context, id, add));
  }
  for(BasicBlock& block : F)
  {
    Instruction* branch = block.getTerminator();
    MDNode* id = branch->getMetadata(LLVMContext::MD_loop);
    if(has_tag(id))
      branch->setMetadata(LLVMContext::MD_loop, untagged(context, id, {}));
  }
  return copied;
}

// Adds the group to `passes`: the passes that run, in this order, on a function
// in which the pass tags a loop. Without `unswitch`, adds the group's cleanup
// passes only, in the same order.
static void add_group(FunctionPassManager& passes, bool unswitch)
{
  // Removes the constant branches that earlier passes leave, so that a loop
  // falls below the unswitch's cost threshold.
  passes.addPass(SimplifyCFGPass());
  // Runs SimpleLoopUnswitch on each tagged loop that passes the call rule.
  // Partial unswitching on the loop's heap test makes the copy without the
  // poll. SimpleLoopUnswitch can also unswitch the loop and its copies on other
  // loop-invariant conditions.
  if(unswitch)
    passes.addPass(createFunctionToLoopPassAdaptor(UnswitchTaggedLoop(),
      /*UseMemorySSA=*/true));
  // These two remove the constant branches and fold the selects and phis that
  // the unswitch leaves in the copy, before the loop passes below run on it.
  passes.addPass(SimplifyCFGPass());
  passes.addPass(InstCombinePass());
  // Hoists the copy's loop-invariant loads, such as an array's size and data
  // pointer.
  passes.addPass(createFunctionToLoopPassAdaptor(LICMPass(LICMOptions()),
    /*UseMemorySSA=*/true));
  // Replaces the hoisted reload of an array's size with the load that the
  // loop's guard already made. The trip count is then tied to the guard, and
  // later passes can remove the copy's bounds check.
  passes.addPass(GVNPass());
  // Rewrites the copy's exit conditions and exit values in terms of its trip
  // count. The pipeline runs IndVarSimplify again after this pass, but runs no
  // SimplifyCFG or InstCombine between that IndVarSimplify and the vectorizer.
  passes.addPass(createFunctionToLoopPassAdaptor(IndVarSimplifyPass()));
  // These two remove the constant branches that IndVarSimplify leaves and fold
  // the phis of `{ptr, i1}` and `{i64, i1}` values. The vectorizer rejects a
  // loop with either.
  passes.addPass(SimplifyCFGPass());
  passes.addPass(InstCombinePass());
}

UnswitchPolledLoops::UnswitchPolledLoops()
{
  add_group(passes, true);
  add_group(cleanup, false);
}

// A poll calls ponyint_gc_poll and, when that returns a context, makes an
// ending call. In a runtime built without its asserts or a sanitizer, the first
// branch of ponyint_gc_poll (in src/libponyrt/gc/marklocal.c) is the heap test,
// which skips the collection when the actor's heap has not grown past its next
// collection threshold. Once LLVM inlines ponyint_gc_poll, partial unswitching
// gives a loop that polls a copy that runs when the heap test holds on entry to
// the loop. SimpleLoopUnswitch makes that copy only when MemorySSA shows that
// nothing on the copy's path back to the loop header can write the memory that
// the heap test reads. So the heap test holds on every iteration of the copy,
// each poll in it would skip its collection, and LLVM deletes the poll from the
// copy. Partial unswitching accepts only a header branch whose condition is a
// compare or trunc of plain loads, so the copy exists only while the heap test
// is the first branch of ponyint_gc_poll, not combined with the other
// conditions of that `if`, and compares two plain loads.
//
// The heap test selects the loop or its copy once, on entry to the loop. A loop
// entered when a collection is due runs with its poll on every iteration, even
// after the poll collects.
//
// The pass runs only on a function that polls with an inlined heap test. A
// heap test inside a call to ponyint_gc_poll can't be unswitched on.
//
// A copy of a loop that allocates would never collect: an allocation writes the
// actor's heap.used, which the heap test reads. So only a loop in which no call
// can allocate gets a copy. The call rule rejects a call to an allocation
// function (isAllocationFunction in gc_calls.h), whatever its attributes say.
// An allocation function that LLVM inlines before the pass leaves in the loop
// a write to heap.used or a call to a runtime function that allocates. The
// write keeps SimpleLoopUnswitch from making the copy, and the call fails the
// rule. The rule accepts any other call in the loop, subloops included, only
// when it is one of these.
//
// - One of the poll's own calls: an ending call, a borrow of a root, or the
//   call whose result is the first argument of an ending call.
// - A call to an intrinsic.
// - A call to a function with the pony.noalloc attribute. NoAllocCheck fails
//   the link when such a function can allocate.
// - A direct call that only reads memory. A declaration's memory attributes
//   come from ponyc or from LLVM's knowledge of C library functions, and LLVM
//   infers the attributes of a function with a body from the calls and the
//   memory accesses in it. So this clause relies on ponyc never marking a
//   function that can allocate as read-only (codegen_set_runtime_attrs in
//   src/libponyc/codegen/codegen.c). A function that calls an allocation
//   function marked read-only could also look read-only. An indirect call
//   fails the rule whatever its attributes say, because its callee isn't
//   known. So does an inline asm call other than a borrow, such as the one
//   that DoNotOptimise emits.
// - A call to a C library function that TargetLibraryInfo knows and that is
//   available on the target, when the call accesses only its arguments' memory
//   and inaccessible memory. A C library function can allocate on a Pony heap
//   only through a call back into Pony code. A function that calls back, such
//   as qsort, can access other memory, so the clause excludes it. The pass
//   reads the memory that a call accesses from the call's memory attributes.
//   LLVM infers them for known library functions, and ponyc gives FFI
//   declarations none.
//
// Before the group runs, the pass tags each loop that polls and passes the call
// rule. When it tags no loop, the group doesn't run. In the group,
// SimpleLoopUnswitch is the only pass that copies a loop, and it runs only on a
// loop that carries the tag and passes the call rule again at that point. The
// passes before it can change a loop's calls and can drop or move its loop ID.
// So the call rule, checked where the copy is made, keeps a loop that can
// allocate from getting a copy, and the tag only selects the loops to try. A
// loop that loses its tag gets no copy, and a loop that gains a tag must still
// pass the call rule. The loops of the function that the pass doesn't tag get
// no unswitching.
//
// SimpleLoopUnswitch copies a loop's metadata into the copies it makes. So
// after the group, the pass counts a tagged loop that no longer polls as a
// copy without the poll, and it turns off runtime unrolling on that loop. On
// an entry that runs one iteration, the copy would otherwise pay for the
// trip-count test that runtime unrolling adds. The count is an approximation:
// a loop that gains the tag, or a tagged loop whose poll the cleanup passes
// remove without an unswitch, also counts. Such a loop gets no runtime
// unrolling, and it makes the pass keep the group's result. An inner loop that
// shares its latch with an outer loop also shares its loop ID, and the pass
// removes the tag from that ID at the outer loop first, so the inner loop
// doesn't count. A missed count can only cause a restore. So the approximation
// affects only performance.
//
// The pass keeps the group's result only when a tagged loop has a copy without
// its poll. Otherwise it gives F back the body that F had before the pass, and
// then runs the group's cleanup passes on that body: the group without
// UnswitchTaggedLoop, in the same order (EXPERIMENT H2, ponylang/ponyc#7129).
// The group can change a function in which no such copy forms:
// SimpleLoopUnswitch can unswitch a tagged loop on another loop-invariant
// condition. Such a change gains nothing that the copy gives, and it can make
// the function slower, because it changes register allocation and code layout.
// The cleanup passes
// change register allocation and code layout too, but they also make a loop of
// F that doesn't poll fit for the vectorizer: IndVarSimplify removes the bounds
// check of a partial Array.apply, and SimplifyCFG and InstCombine then fold the
// phi of its `{ptr, i1}` result. The decision covers the whole function. A
// function that keeps a copy also keeps the group's other changes, those to its
// other loops included. The group's passes run on all of F with analyses of all
// of F, so the pass can't undo their changes to one loop and keep their changes
// to another. So the pass runs the cleanup passes a second time, on the
// restored body, to get their result without the unswitching.
//
// A restore gives back F's body, not the whole module. Declarations that the
// group adds to the module stay, such as InstCombine's declarations of the C
// library functions that it calls in place of others. The order of the uses of
// a global that F uses can also change.
//
// The pass doesn't run on a function that it can't restore exactly: a function
// with an address-taken block, or with an instruction that has a DIAssignID.
PreservedAnalyses UnswitchPolledLoops::run(Function& F,
  FunctionAnalysisManager& analyses)
{
  if(!polls_with_inlined_heap_test(F) || has_address_taken_block(F) ||
    has_assignment_id(F))
    return PreservedAnalyses::all();
  SmallVector<Loop*, 4> tagged = polled_loops(
    analyses.getResult<LoopAnalysis>(F),
    analyses.getResult<TargetLibraryAnalysis>(F));
  if(tagged.empty())
    return PreservedAnalyses::all();
  std::unique_ptr<Function> original = copy_body(F);
  for(Loop* loop : tagged)
    loop->addStringLoopAttribute(polled_loop_tag);
  passes.run(F, analyses);
  if(finish_polled_loops(F, analyses.getResult<LoopAnalysis>(F)))
  {
    // The group's pass manager invalidates the analyses that each of its
    // passes doesn't preserve, and finishing changes only loop metadata, not
    // the CFG. So the CFG analyses that are cached now are valid.
    PreservedAnalyses result;
    result.preserveSet<CFGAnalyses>();
    return result;
  }
  // The restored body prints the same as F did before the pass, but its blocks
  // and instructions are new objects, so no analysis of F stays valid.
  // Invalidate the analyses before restore_body deletes F's blocks: a cached
  // result can read the blocks that it refers to when the analysis manager
  // invalidates it.
  analyses.invalidate(F, PreservedAnalyses::none());
  restore_body(F, *original);
  // EXPERIMENT H2 (ponylang/ponyc#7129). The restored body has no tag, and no
  // cleanup pass copies a loop.
  cleanup.run(F, analyses);
  return PreservedAnalyses::none();
}

} // namespace pony
