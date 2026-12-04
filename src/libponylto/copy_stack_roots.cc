#include "copy_stack_roots.h"
#include "gc_calls.h"
#include "../common/lto_attributes.h"

#include <optional>

#include <llvm/ADT/STLExtras.h>
#include <llvm/ADT/SmallPtrSet.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/IntrinsicInst.h>

using namespace llvm;

namespace pony {

// Whether `use` passes a root to a finishing call. The first argument of a
// finishing call is the collection's context, not a root. The callee identifies
// the call, because after link-time inlining the context can be a phi.
static bool passes_a_root(const Use& use)
{
  auto* call = dyn_cast<CallInst>(use.getUser());
  return call != nullptr && call->isArgOperand(&use) &&
    call->getArgOperandNo(&use) != 0 &&
    isGcFinishRoots(call->getCalledFunction());
}

// Whether `borrow` has a use, and each of its uses passes a root to a finishing
// call.
static bool only_roots_use(const CallInst& borrow)
{
  return !borrow.use_empty() && llvm::all_of(borrow.uses(), passes_a_root);
}

// Whether only finishing calls read the memory at `slot`.
static bool only_finishing_calls_read(const AllocaInst* slot)
{
  SmallVector<const Value*, 8> work{slot};
  SmallPtrSet<const Value*, 8> seen{slot};
  while(!work.empty())
  {
    const Value* address = work.pop_back_val();
    for(const Use& use : address->uses())
    {
      const User* user = use.getUser();
      if(isa<LifetimeIntrinsic>(user) || passes_a_root(use))
        continue;
      if(auto* borrow = dyn_cast<CallInst>(user))
        if(isGcRootBorrow(*borrow) && only_roots_use(*borrow))
          continue;
      if(auto* store = dyn_cast<StoreInst>(user))
      {
        if(use.getOperandNo() != store->getPointerOperandIndex())
          return false;
        continue;
      }
      if(auto* fill = dyn_cast<MemIntrinsic>(user))
      {
        if(!fill->isArgOperand(&use) || fill->getArgOperandNo(&use) != 0)
          return false;
        continue;
      }
      auto* gep = dyn_cast<GetElementPtrInst>(user);
      if((gep != nullptr && gep->hasAllConstantIndices()) || isa<PHINode>(user))
      {
        if(seen.insert(user).second)
          work.push_back(user);
        continue;
      }
      return false;
    }
  }
  return true;
}

bool isTraceOnlyRootCopy(const AllocaInst* slot)
{
  return slot->hasMetadata(root_copy_kind) && only_finishing_calls_read(slot);
}

// Whether each use of `object`, directly or through constant-index GEPs, is a
// load, a store into the object, a lifetime marker, or a borrow of the object
// that only_roots_use accepts.
static bool only_roots_take_its_address(const AllocaInst& object)
{
  SmallVector<const Value*, 8> work{&object};
  while(!work.empty())
  {
    const Value* address = work.pop_back_val();
    for(const Use& use : address->uses())
    {
      const User* user = use.getUser();
      if(isa<LoadInst>(user) || isa<LifetimeIntrinsic>(user))
        continue;
      if(auto* store = dyn_cast<StoreInst>(user))
      {
        if(use.getOperandNo() != store->getPointerOperandIndex())
          return false;
        continue;
      }
      if(auto* gep = dyn_cast<GetElementPtrInst>(user))
      {
        if(!gep->hasAllConstantIndices())
          return false;
        work.push_back(gep);
        continue;
      }
      auto* borrow = dyn_cast<CallInst>(user);
      if(address != &object || borrow == nullptr || !isGcRootBorrow(*borrow) ||
        !only_roots_use(*borrow))
        return false;
    }
  }
  return true;
}

// Whether the function of `node` calls itself.
static bool calls_itself(LazyCallGraph::Node& node)
{
  return llvm::any_of((*node).calls(), [&](LazyCallGraph::Edge& edge)
    {
      return &edge.getNode() == &node;
    });
}

// Makes the root copies in `f`, as the comment on CopyStackRoots::run
// describes. Returns whether it changed `f`.
static bool copy_roots(Function& f)
{
  // The checks all run before the first change, because the memcpy into a root
  // copy is a use of the object that only_roots_take_its_address rejects.
  SmallVector<CallInst*, 8> borrows;
  for(BasicBlock& block : f)
    for(Instruction& inst : block)
    {
      auto* call = dyn_cast<CallInst>(&inst);
      if(call == nullptr || !isGcRootBorrow(*call))
        continue;
      auto* object = dyn_cast<AllocaInst>(call->getArgOperand(0));
      if(object != nullptr && object->isStaticAlloca() &&
        !object->hasMetadata(root_copy_kind) &&
        only_roots_take_its_address(*object))
        borrows.push_back(call);
    }

  const DataLayout& layout = f.getDataLayout();
  LLVMContext& context = f.getContext();
  bool changed = false;
  for(CallInst* borrow : borrows)
  {
    auto* object = cast<AllocaInst>(borrow->getArgOperand(0));
    std::optional<TypeSize> slot_size = object->getAllocationSize(layout);
    if(!slot_size.has_value() || slot_size->isScalable())
      continue;
    uint64_t bytes = slot_size->getFixedValue();
    // An array type, not an array count: InstCombine replaces an alloca that
    // has an array count with a new alloca, without the metadata.
    Type* type = ArrayType::get(Type::getInt8Ty(context), bytes);
    // only_roots_take_its_address accepted the object, so each use of the
    // borrow passes a root to a finishing call.
    for(Use& use : llvm::make_early_inc_range(borrow->uses()))
    {
      auto* finish = cast<CallInst>(use.getUser());
      auto* copy = new AllocaInst(type, object->getAddressSpace(), nullptr,
        object->getAlign(), "gc_root_copy",
        f.getEntryBlock().getFirstInsertionPt());
      copy->setMetadata(root_copy_kind, MDNode::get(context, {}));
      IRBuilder<> builder(finish);
      builder.CreateLifetimeStart(copy);
      builder.CreateMemCpy(copy, object->getAlign(), object,
        object->getAlign(), bytes);
      auto* copy_borrow = cast<CallInst>(borrow->clone());
      copy_borrow->setArgOperand(0, copy);
      copy_borrow->insertBefore(finish->getIterator());
      use.set(copy_borrow);
      builder.SetInsertPoint(finish->getNextNode());
      builder.CreateLifetimeEnd(copy);
    }
    borrow->eraseFromParent();
    changed = true;
  }
  return changed;
}

// When a poll collects, it calls a function that traces each root it receives
// and then finishes the collection: gc_finish_roots, which finish_with_roots in
// src/libponyc/codegen/gengc.c emits. A call to gc_finish_roots is a finishing
// call. Codegen passes each pointer root to a finishing call through a borrow
// (isGcRootBorrow), so that HeapToStack doesn't count the trace as an escape of
// the object. A borrow also hides the object's address from every other pass
// until OptimizeGcCalls removes the borrows after link-time inlining. So an
// object that HeapToStack moves to the stack stays in memory, and a loop that
// uses the object loads and stores its fields.
//
// This pass gives each finishing call a borrow of a root copy in place of the
// borrow of a stack object. A root copy is a copy of the object's whole slot,
// made immediately before the call. The pass does this only for an object in a
// static slot whose every use, directly or through constant-index GEPs, is a
// load, a store into the object, a lifetime marker, or a borrow that passes the
// object only as a root to finishing calls. Then no call receives the object's
// address, and later passes can keep its fields in registers. For any other use
// the pass leaves every borrow of the object in place. A root that is not a
// slot itself, such as a phi or select of two stack objects or a pointer into
// an embedded field of a stack object, also keeps its borrow. The pass makes no
// root copy of a slot that has the root-copy metadata.
//
// A root copy is a stack slot that the function didn't need before. In a
// function in a call cycle, each level of the recursion would use that much
// more stack, so a recursion that runs without this pass could run out of stack
// with it. HeapToStack also moves objects to the stack in recursive functions,
// but a program that runs without this pass already uses that stack, and this
// pass must not make such a program crash. So the pass changes only a function
// that codegen marks with the pony.never_recurses attribute.
// genfun_mark_never_recurses in src/libponyc/codegen/genfun.c gives the reasons
// that no call cycle passes through a marked function or a function that one is
// inlined into. A function that codegen didn't mark, such as a collecting copy,
// gets no root copy and keeps its borrows, which costs only speed. The pass
// therefore makes root copies for a poll in a collecting copy only when the
// inliner puts the poll into a marked function.
//
// The pass also skips a function that LLVM's call graph shows can recurse: one
// in an SCC with more than one function, or one that calls itself. Codegen
// marks no such function, so this check guards only against a codegen change
// that would mark one. It can't replace the mark, because the call graph has no
// edge for an indirect call or for a call into another module.
//
// The root copy gets a borrow so that this pass doesn't lower the function's
// count of indirect calls. LLVM's CGSCC pass manager counts a call to inline
// asm, such as a borrow, as an indirect call. When a round of an SCC's pipeline
// leaves a function with fewer indirect calls and more direct calls, the pass
// manager runs the pipeline again (DevirtSCCRepeatedPass). This pass adds
// direct calls (the memcpy and the lifetime markers). Without the root copy's
// borrow, the ThinLTO post-link pipeline, which runs this pass inside the
// inliner's CGSCC pipeline, would run a second round that devirtualizes
// nothing. The second round can make different code, for example a larger
// frame.
//
// The trace reads the same values from the root copy as from the object. Only
// these instructions run between the memcpy into a root copy and the call: the
// root copy's borrow, and the lifetime starts, memcpys and borrows of the
// call's other root copies. They write only to the other root copies' slots. A
// borrow is an inline asm call that emits no instructions. Later passes can
// turn a memcpy into stores, which stay between the root copy's lifetime start
// and the call. The root copy holds every byte of the object, including its
// type descriptor. The runtime uses the address of an object on the stack only
// during the call (the comment above ponyint_gc_finish in
// src/libponyrt/gc/marklocal.c). A stack object that the copied object refers
// to has its address stored in the copied object, so LLVM treats that stack
// object as escaped and keeps its stores before the call.
//
// One use that keeps an object's borrows in place is a borrow stored into a
// frame record for a call to a collecting copy. The runtime reads the record
// while that call runs, so a root copy would have to stay live for the whole
// call, and it would be stale if the called function changed the object.
PreservedAnalyses CopyStackRoots::run(LazyCallGraph::SCC& scc,
  CGSCCAnalysisManager& analyses, LazyCallGraph& graph, CGSCCUpdateResult&)
{
  if(scc.size() != 1)
    return PreservedAnalyses::all();
  LazyCallGraph::Node& node = *scc.begin();
  Function& f = node.getFunction();
  if(!f.hasFnAttribute(PONY_ATTR_NEVER_RECURSES) || calls_itself(node) ||
    !copy_roots(f))
    return PreservedAnalyses::all();
  PreservedAnalyses preserved;
  preserved.preserveSet<CFGAnalyses>();
  analyses.getResult<FunctionAnalysisManagerCGSCCProxy>(scc, graph)
    .getManager().invalidate(f, preserved);

  // The new calls are to intrinsics and inline asm, which the call graph leaves
  // out, so the call graph stays as it was.
  preserved.preserveSet<AllAnalysesOn<Function>>();
  preserved.preserve<FunctionAnalysisManagerCGSCCProxy>();
  preserved.preserve<LazyCallGraphAnalysis>();
  return preserved;
}

} // namespace pony
