#include "heap_to_stack.h"
#include "copy_stack_roots.h"
#include "gc_calls.h"
#include "../common/lto_attributes.h"
#include "../common/lto_metadata.h"
#include "../common/runtime_names.h"

#include <llvm/IR/Module.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/Dominators.h>
#include <llvm/IR/DebugInfo.h>
#include <llvm/IR/InstIterator.h>
#include <llvm/IR/InstrTypes.h>
#include <llvm/IR/IntrinsicInst.h>
#include <llvm/Analysis/ValueTracking.h>
#include <llvm/Analysis/CGSCCPassManager.h>
#include <llvm/Analysis/LazyCallGraph.h>
#include <llvm/Transforms/Utils/Cloning.h>
#include <llvm/ADT/SmallPtrSet.h>
#include <llvm/ADT/SmallSet.h>
#include <llvm/ADT/Statistic.h>
#include <llvm/Support/Debug.h>

using namespace llvm;

#define DEBUG_TYPE "pony-heap-to-stack"

STATISTIC(NumHeapAlloc, "Number of heap allocations considered");
STATISTIC(NumStackAlloc, "Number of allocations promoted to stack");

// Pony's heap allocator uses size classes starting at 2^HEAP_MINBITS bytes.
// This must match HEAP_MINBITS in libponyrt/mem/heap.h.
static constexpr unsigned HEAP_MINBITS = 5;

// The alloca's alignment must match the runtime's heap guarantee. The
// `align` attribute on pony_alloc, pony_alloc_small and
// pony_alloc_small_shared_start carries that value; it is set in
// codegen_set_runtime_attrs (codegen.c).

static void printTransform(Instruction *i, const char *s)
{
  LLVM_DEBUG({
    while(i && !i->getDebugLoc())
      i = i->getNextNode();

    if(i == nullptr)
      return;

    DebugLoc loc = i->getDebugLoc();
    DILocation *location = loc.get();
    DIScope *scope = location->getScope();
    DILocation *at = location->getInlinedAt();

    if(at != NULL)
    {
      DIScope *scope_at = at->getScope();
      dbgs() << "[" << i->getParent()->getParent()->getName()
             << "] " << scope->getFilename() << ":" << loc.getLine()
             << ":" << loc.getCol() << "@" << scope_at->getFilename()
             << ":" << at->getLine() << ":" << at->getColumn()
             << ": " << s << "\n";
    }
    else
    {
      dbgs() << "[" << i->getParent()->getParent()->getName()
             << "] " << scope->getFilename() << ":" << loc.getLine()
             << ":" << loc.getCol() << ": " << s << "\n";
    }
  });
}

namespace pony {

PreservedAnalyses HeapToStack::run(LazyCallGraph::SCC &C,
  CGSCCAnalysisManager &AM, LazyCallGraph &CG, CGSCCUpdateResult &UR)
{
  auto &FAM =
    AM.getResult<FunctionAnalysisManagerCGSCCProxy>(C, CG).getManager();

  bool changed = false;

  SmallVector<Function*, 4> functions;
  for(LazyCallGraph::Node &N : C)
    functions.push_back(&N.getFunction());

  for(Function *fp : functions)
  {
    if(fp->isDeclaration())
      continue;

    if(runOnFunction(*fp, FAM, CG, AM, UR))
      changed = true;
  }

  return changed ? PreservedAnalyses::none() : PreservedAnalyses::all();
}

// True if f has a marked call to another function, and an object on the stack
// would stop LLVM from making a jump of it. LLVM turns a call that f makes to
// itself into a loop, which can use objects on the stack.
static bool has_jump(Function &f)
{
  if(!f.getParent()->getTargetTriple().isX86())
    return false;

  for(Instruction &inst : instructions(f))
  {
    auto *call = dyn_cast<CallInst>(&inst);
    if((call != nullptr) && call->isTailCall() &&
      (call->getCalledFunction() != &f) &&
      call->getAttributes().hasFnAttr(PONY_ATTR_GC_JUMP))
      return true;
  }
  return false;
}

bool HeapToStack::runOnFunction(Function &f, FunctionAnalysisManager &FAM,
  LazyCallGraph &CG, CGSCCAnalysisManager &AM, CGSCCUpdateResult &UR)
{
  if(has_jump(f))
    return false;

  bool changed = false;
  bool restart;

  do
  {
    restart = false;
    DominatorTree &dt = FAM.getResult<DominatorTreeAnalysis>(f);
    BasicBlock &entry = f.getEntryBlock();
    IRBuilder<> builder(&entry, entry.begin());

    for(auto block = f.begin(); block != f.end(); ++block)
    {
      for(auto iter = block->begin(); iter != block->end();)
      {
        Instruction *inst = &(*iter);

        if(runOnInstruction(builder, inst, dt, f))
        {
          changed = restart = true;

          FAM.invalidate(f, PreservedAnalyses::none());

          auto *FN = CG.lookup(f);
          if(FN)
          {
            auto *FC = CG.lookupSCC(*FN);
            if(FC)
            {
              updateCGAndAnalysisManagerForCGSCCPass(
                CG, *FC, *FN, AM, UR, FAM);
            }
          }

          break;
        }

        ++iter;
      }

      if(restart)
        break;
    }
  } while(restart);

  return changed;
}

bool HeapToStack::runOnInstruction(IRBuilder<> &builder, Instruction *inst,
  DominatorTree &dt, Function &f)
{
  auto call_base = dyn_cast<CallBase>(inst);
  if(!call_base)
    return false;

  CallBase &call = *call_base;
  Function *fun = call.getCalledFunction();

  if(fun == NULL)
    return false;

  bool small = false;

  // These names must match the definitions in actor.c. Those functions are
  // `used`, so LLVM keeps the size argument that is read below. They carry
  // PONY_NOINLINE so the CGSCC inliner preserves these call sites until
  // HeapToStack has run; InlineRemainingAllocPass (inline_remaining_alloc.cc)
  // strips the attribute and inlines whatever call sites remain afterward.
  if(fun->getName().compare("pony_alloc") == 0)
  {
  }
  else if((fun->getName().compare("pony_alloc_small") == 0) ||
    (fun->getName().compare("pony_alloc_small_shared_start") == 0))
  {
    // Memory on the stack has no heap chunk, so a struct that starts with an
    // embedded field and is allocated on the stack needs no shared-start bit.
    small = true;
  }
  else
  {
    return false;
  }

  Value *size = call.getArgOperand(1);
  ++NumHeapAlloc;
  ConstantInt *int_size = dyn_cast_or_null<ConstantInt>(size);

  if(int_size == NULL)
  {
    printTransform(inst, "variable size allocation");
    return false;
  }

  uint64_t alloc_size = int_size->getZExtValue();

  if(small)
  {
    int_size = ConstantInt::get(builder.getInt64Ty(),
      ((int64_t)1) << (alloc_size + HEAP_MINBITS));
  }
  else
  {
    if(alloc_size > 1024)
    {
      printTransform(inst, "large allocation");
      return false;
    }
  }

  SmallVector<CallInst*, 4> tail;
  SmallVector<Instruction*, 4> new_calls;

  if(!canStackAlloc(inst, dt, tail, new_calls))
    return false;

  for(auto iter = tail.begin(), end = tail.end(); iter != end; ++iter)
    (*iter)->setTailCall(false);

  BasicBlock::iterator begin = call.getCaller()->getEntryBlock().begin();

  // No lifetime markers. canStackAlloc lets a trace read this stack address
  // through a slot that holds the address from an earlier run of the
  // allocation. With markers around each run, that read would come after the
  // earlier object's lifetime ended, and LLVM could give the memory to another
  // slot.
  const DataLayout &DL = inst->getModule()->getDataLayout();
  AllocaInst *replace = new AllocaInst(builder.getInt8Ty(), 0, int_size,
    inst->getPointerAlignment(DL), "", begin);

  replace->setDebugLoc(inst->getDebugLoc());

  inst->replaceAllUsesWith(replace);

  auto invoke = dyn_cast<InvokeInst>(static_cast<Instruction*>(&call));
  if(invoke)
  {
    UncondBrInst::Create(invoke->getNormalDest(), invoke->getIterator());
    invoke->getUnwindDest()->removePredecessor(call.getParent());
  }

  inst->eraseFromParent();

  for(auto new_call: new_calls)
  {
    InlineFunctionInfo ifi{};

    auto new_call_base = dyn_cast<CallBase>(new_call);
    if(new_call_base)
    {
      InlineFunction(*new_call_base, ifi);
    }
  }

  printTransform(replace, "stack allocation");
  --NumHeapAlloc;
  ++NumStackAlloc;

  return true;
}

// Returns true when some CFG path that starts just after `from` reaches `to`
// without passing an instruction in `stops` or returning to `from`. The walk
// has no limit on path length.
static bool reachesAvoiding(Instruction *from, Instruction *to,
  const SmallPtrSetImpl<Instruction*> &stops)
{
  SmallVector<Instruction*, 16> work;
  SmallPtrSet<BasicBlock*, 16> visited;

  if(from->isTerminator())
  {
    for(BasicBlock *succ : successors(from->getParent()))
    {
      if(visited.insert(succ).second)
        work.push_back(&succ->front());
    }
  }
  else
  {
    work.push_back(from->getNextNode());
  }

  while(!work.empty())
  {
    Instruction *inst = work.pop_back_val();
    BasicBlock *bb = inst->getParent();
    bool stopped = false;

    for(; inst != nullptr; inst = inst->getNextNode())
    {
      if(inst == to)
        return true;

      if(stops.count(inst) || (inst == from))
      {
        stopped = true;
        break;
      }
    }

    if(stopped)
      continue;

    for(BasicBlock *succ : successors(bb))
    {
      if(visited.insert(succ).second)
        work.push_back(&succ->front());
    }
  }

  return false;
}

// Adds to `overwrites` every store into `slot` that writes at least `size`
// bytes starting at constant offset `offset`. The store can go through GEPs
// and bitcasts of `slot`.
static void collectOverwrites(AllocaInst *slot, const APInt &offset,
  TypeSize size, const DataLayout &dl,
  SmallPtrSetImpl<Instruction*> &overwrites)
{
  SmallVector<Value*, 8> ptrs;
  SmallPtrSet<Value*, 8> seen;
  ptrs.push_back(slot);
  seen.insert(slot);

  while(!ptrs.empty())
  {
    Value *ptr = ptrs.pop_back_val();

    for(User *u : ptr->users())
    {
      if(isa<GetElementPtrInst>(u) || isa<BitCastInst>(u))
      {
        if(seen.insert(u).second)
          ptrs.push_back(u);
      }
      else if(auto *si = dyn_cast<StoreInst>(u))
      {
        if(si->getPointerOperand() != ptr)
          continue;

        APInt si_offset(64, 0);
        Value *base = si->getPointerOperand()->
          stripAndAccumulateConstantOffsets(dl, si_offset, true);

        if((base == slot) && (si_offset == offset) &&
          TypeSize::isKnownGE(
            dl.getTypeStoreSize(si->getValueOperand()->getType()), size))
          overwrites.insert(si);
      }
    }
  }
}

// A comparison reads the address but doesn't let it escape. Its result stays
// the same after the move for equality with null or a global, and for an
// ordered comparison with null on a 64-bit target. An allocation is never null
// and never a global, on the stack or on the heap. An ordered comparison with
// null gives the same result for any two non-null addresses with the same top
// bit. The top bit is clear for both stack and heap addresses only on a 64-bit
// target. An ordered comparison with a global depends on where the stack and
// the heap sit relative to the globals. A comparison with another object's
// address could see a stack slot that a later loop iteration reuses.
static bool isLocationIndependentComparison(ICmpInst *cmp, Value *value)
{
  Value *other = cmp->getOperand(0) == value ?
    cmp->getOperand(1) : cmp->getOperand(0);

  if(isa<ConstantPointerNull>(other))
  {
    if(cmp->isEquality())
      return true;

    const DataLayout &dl = cmp->getModule()->getDataLayout();
    return dl.getPointerSizeInBits() == 64;
  }

  return cmp->isEquality() && isa<GlobalValue>(other);
}

bool HeapToStack::canStackAlloc(Instruction *alloc, DominatorTree &dt,
  SmallVector<CallInst*, 4> &tail, SmallVector<Instruction*, 4> &new_calls)
{
  SmallVector<Use*, 16> work;
  SmallSet<Use*, 16> visited;

  for(auto iter = alloc->use_begin(), end = alloc->use_end();
    iter != end; ++iter)
  {
    Use *use = &(*iter);
    visited.insert(use);
    work.push_back(use);
  }

  while(!work.empty())
  {
    Use *use = work.pop_back_val();
    Instruction *inst = cast<Instruction>(use->getUser());
    Value *value = use->get();

    switch(inst->getOpcode())
    {
      case Instruction::Call:
      case Instruction::Invoke:
      {
        auto ci = dyn_cast<CallInst>(inst);
        if(ci && ci->isTailCall())
        {
          tail.push_back(ci);
        }

        auto call_base = dyn_cast<CallBase>(inst);
        if(!call_base)
        {
          return false;
        }

        CallBase &call = *call_base;
        if(isGcRootBorrow(call))
          break;

        // The check before a struct field store or a Pointer store. If the
        // object moved to the stack, the check would find no heap chunk for
        // the address and would turn off collection during behaviors for the
        // actor. The object stays on the heap whatever attributes the
        // function has, so this test comes before the read-only test.
        Function *callee = call.getCalledFunction();
        if((callee != nullptr) &&
          (callee->getName() == PONY_GC_NATIVE_STORE_NAME))
        {
          printTransform(alloc, "captured allocation");
          printTransform(inst, "captured here (native store check)");
          return false;
        }

        if(call.onlyReadsMemory())
        {
          Type *type = inst->getType();

          if(type->isVoidTy() ||
            type->isFPOrFPVectorTy() ||
            type->isIntOrIntVectorTy()
            )
          {
            break;
          }
        }

        if(inst->getMetadata(PONY_MD_NEWCALL) != NULL)
          new_calls.push_back(inst);

        auto first = call.arg_begin();

        for(auto iter = first, end = call.arg_end(); iter != end; ++iter)
        {
          if(iter->get() == value)
          {
            if(!call.doesNotCapture((unsigned)(iter - first)))
            {
              printTransform(alloc, "captured allocation");
              printTransform(inst, "captured here (call arg)");
              return false;
            }
          }
        }
        break;
      }

      case Instruction::Load:
        break;

      case Instruction::ICmp:
      {
        if(!isLocationIndependentComparison(cast<ICmpInst>(inst), value))
        {
          printTransform(alloc, "captured allocation");
          printTransform(inst, "captured here (comparison)");
          return false;
        }

        break;
      }

      case Instruction::Store:
      {
        if(value == inst->getOperand(0))
        {
          Value *dest = inst->getOperand(1);
          const DataLayout &dl =
            inst->getModule()->getDataLayout();

          APInt store_offset(64, 0);
          Value *store_base =
            dest->stripAndAccumulateConstantOffsets(dl, store_offset,
              true);

          if(!isa<AllocaInst>(store_base))
          {
            printTransform(alloc, "captured allocation");
            printTransform(inst, "captured here (store to non-stack)");
            return false;
          }

          // A store into a root copy is not an escape: only finishing calls
          // read a root copy (isTraceOnlyRootCopy). It is safe while the facts
          // listed at the borrow skip below hold.
          AllocaInst *slot = cast<AllocaInst>(store_base);
          if(isTraceOnlyRootCopy(slot))
            break;

          bool store_reach_checked = false;
          bool store_reaches_alloc = false;
          SmallVector<Value*, 8> slot_ptrs;
          SmallSet<Value*, 8> slot_seen;
          slot_ptrs.push_back(slot);
          slot_seen.insert(slot);

          // `overwrites` includes this store. After any store in
          // `overwrites` runs, the bytes this store writes no longer hold an
          // address that an earlier run of this store wrote. A store in
          // `overwrites` can write an address from an earlier run of the
          // allocation. That address is a use of the allocation, and the walk
          // checks it separately.
          SmallPtrSet<Instruction*, 8> overwrites;
          collectOverwrites(slot, store_offset,
            dl.getTypeStoreSize(inst->getOperand(0)->getType()), dl,
            overwrites);

          while(!slot_ptrs.empty())
          {
            Value *ptr = slot_ptrs.pop_back_val();

            for(auto ui = ptr->user_begin(), ue = ptr->user_end();
              ui != ue; ++ui)
            {
              Instruction *user = dyn_cast<Instruction>(*ui);
              if(user == nullptr)
                continue;

              // A trace through a borrow of the slot can run between the
              // allocation and the store. The field that the store writes then
              // holds the object from the store's previous run. After the move,
              // every run of the allocation returns the same stack address, so
              // the trace reads the new object in place of that previous
              // object. This skip, the skip of a store into a root copy above,
              // and the skip of a copy into a root copy below are safe only
              // while these facts hold:
              // - only behavior handlers, a fieldless actor constructor's
              //   handler, collecting copies and collecting dispatches poll, so
              //   a non-actor constructor never polls (genfun_be and
              //   genfun_newbe in src/libponyc/codegen/genfun.c make the
              //   handlers poll, method_eligible in
              //   src/libponyc/codegen/gengc.c gives a collecting copy only to
              //   a function, and a constructor makes no call to a collecting
              //   dispatch),
              // - codegen makes a constructor's receiver after its arguments
              //   (gen_call_maybe_narrow in src/libponyc/codegen/gencall.c),
              // - within the function where HeapToStack promotes it, the alloca
              //   of a promoted allocation has no lifetime markers
              //   (runOnInstruction); the inliner adds markers only around the
              //   whole inlined body,
              // - the load checks below keep the object on the heap when a
              //   program load could read the previous object after the
              //   allocation.
              // Then each field of the object at the stack address holds a
              // valid value whenever a trace reads it: a value from the last
              // construction that finished, or one that a later constructor
              // wrote before it raised an error. Nothing still reads the
              // previous object. If one of the facts changes, a trace can read
              // uninitialized memory or the program can read a freed object.
              if(auto* call = dyn_cast<CallBase>(user))
                if(isGcRootBorrow(*call))
                  continue;

              // A memcpy of the slot into a root copy gives the trace the
              // slot's bytes, as a borrow of the slot does.
              if(auto* copy = dyn_cast<MemTransferInst>(user))
              {
                auto* dest = dyn_cast<AllocaInst>(
                  getUnderlyingObject(copy->getRawDest()));
                if(copy->getRawSource() == ptr && dest != nullptr &&
                  isTraceOnlyRootCopy(dest))
                  continue;
              }

              if(isa<GetElementPtrInst>(user) ||
                isa<BitCastInst>(user))
              {
                if(slot_seen.insert(user).second)
                  slot_ptrs.push_back(user);
              }
              else if(auto *li = dyn_cast<LoadInst>(user))
              {
                Value *load_addr = li->getPointerOperand();
                APInt load_offset(64, 0);
                Value *load_base =
                  load_addr->stripAndAccumulateConstantOffsets(
                    dl, load_offset, true);

                if(load_base == store_base &&
                  load_offset != store_offset)
                  continue;

                if(canBeReused(li, alloc, dt))
                  return false;

                // After the move, every run of the allocation uses the same
                // stack address. The load can return an address from an
                // earlier run of the allocation when two paths pass no store
                // in `overwrites`: one from this store to the allocation, and
                // one from the allocation to the load.
                if(!store_reach_checked)
                {
                  store_reaches_alloc =
                    reachesAvoiding(inst, alloc, overwrites);
                  store_reach_checked = true;
                }

                if(store_reaches_alloc &&
                  reachesAvoiding(alloc, li, overwrites))
                {
                  printTransform(alloc, "captured allocation");
                  printTransform(li, "captured here (load of earlier store)");
                  return false;
                }

                for(auto lui = li->use_begin(), lue = li->use_end();
                  lui != lue; ++lui)
                {
                  Use *load_use = &(*lui);

                  if(visited.insert(load_use).second)
                    work.push_back(load_use);
                }
              }
              else if(auto *si = dyn_cast<StoreInst>(user))
              {
                if(si->getValueOperand() == ptr)
                {
                  printTransform(alloc, "captured allocation");
                  printTransform(inst,
                    "captured here (alloca address stored)");
                  return false;
                }
              }
              else
              {
                printTransform(alloc, "captured allocation");
                printTransform(inst,
                  "captured here (alloca use in call/unknown)");
                return false;
              }
            }
          }
        }
        break;
      }

      case Instruction::BitCast:
      case Instruction::GetElementPtr:
      case Instruction::PHI:
      case Instruction::Select:
      {
        if(canBeReused(inst, alloc, dt))
          return false;

        for(auto iter = inst->use_begin(), end = inst->use_end();
          iter != end; ++iter)
        {
          Use *use = &(*iter);

          if(visited.insert(use).second)
            work.push_back(use);
        }
        break;
      }

      default:
      {
        // KeepNativeStoreChecks keeps some calls to ponyint_gc_native_store
        // until after this pass. The inliner can inline the others before it.
        // Once the body of ponyint_gc_native_store
        // (libponyrt/sched/scheduler.c) is inlined, that check leaves no call
        // with that name, and only a use of the address as an integer
        // (ptrtoint) keeps the object on the heap, because ptrtoint reaches
        // this case. That body must keep such a use: the page map lookup is the
        // one that must remain. A comparison of the address with null does not
        // keep the object on the heap. Nor does a call there that takes the
        // address, only reads memory and returns void, an integer, a bool or a
        // float: it passes the read-only test in the Call case.
        printTransform(alloc, "captured allocation");
        printTransform(inst, "captured here (unknown)");
        return false;
      }
    }
  }

  return true;
}

bool HeapToStack::canBeReused(Instruction *def, Instruction *alloc,
  DominatorTree &dt)
{
  if(def->use_empty() || !dt.dominates(def, alloc))
    return false;

  BasicBlock *def_block = def->getParent();
  BasicBlock *alloc_block = alloc->getParent();

  SmallSet<User*, 16> users;
  SmallSet<BasicBlock*, 16> user_blocks;

  for(auto iter = def->use_begin(), end = def->use_end();
    iter != end; ++iter)
  {
    Use *use = &(*iter);
    Instruction *user = cast<Instruction>(use->getUser());
    BasicBlock *user_block = user->getParent();

    if((alloc_block != user_block) && dt.dominates(alloc_block, user_block))
    {
      printTransform(alloc, "captured allocation");
      printTransform(def, "captured here (dominated reuse)");
      return true;
    }

    if(!isa<PHINode>(user))
    {
      users.insert(user);
      user_blocks.insert(user_block);
    }
  }

  typedef std::pair<BasicBlock*, Instruction*> Work;
  SmallVector<Work, 16> work;
  SmallSet<BasicBlock*, 16> visited;

  Instruction *start = alloc->getNextNode();
  work.push_back(Work(alloc_block, start));

  while(!work.empty())
  {
    Work w = work.pop_back_val();
    BasicBlock *bb = w.first;
    Instruction *inst = w.second;

    if(user_blocks.count(bb))
    {
      if((bb != def_block) && (bb != alloc_block))
      {
        printTransform(alloc, "captured allocation");
        printTransform(def,
          "captured here (block contains neither alloc nor def)");
        return true;
      }

      while(inst != nullptr)
      {
        if((inst == def) || (inst == alloc))
          break;

        if(users.count(inst))
        {
          printTransform(alloc, "captured allocation");
          printTransform(inst, "captured here (reused)");
          return true;
        }

        inst = inst->getNextNode();
      }
    }
    else if((bb == def_block) || ((bb == alloc_block) && (inst != start)))
    {
      continue;
    }

    Instruction *term = bb->getTerminator();
    unsigned count = term->getNumSuccessors();

    for(unsigned i = 0; i < count; i++)
    {
      BasicBlock *successor = term->getSuccessor(i);
      inst = &successor->front();
      bool found = false;

      while(isa<PHINode>(inst))
      {
        if(def == cast<PHINode>(inst)->getIncomingValueForBlock(bb))
        {
          printTransform(alloc, "captured allocation");
          printTransform(inst, "captured here (phi use)");
          return true;
        }

        if(def == inst)
          found = true;

        inst = inst->getNextNode();
      }

      if(!found &&
        visited.insert(successor).second &&
        dt.dominates(def_block, successor))
      {
        work.push_back(Work(successor, inst));
      }
    }
  }

  return false;
}

} // namespace pony
