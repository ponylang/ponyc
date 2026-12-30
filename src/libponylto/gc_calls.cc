#include "gc_calls.h"
#include "../common/runtime_names.h"
#include "../common/lto_attributes.h"
#include "../common/lto_metadata.h"

#include <cassert>
#include <optional>

#include <llvm/ADT/SetVector.h>
#include <llvm/ADT/SmallPtrSet.h>
#include <llvm/Analysis/TargetLibraryInfo.h>
#include <llvm/Analysis/ValueTracking.h>
#include <llvm/IR/AttributeMask.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/InstIterator.h>
#include <llvm/IR/IntrinsicInst.h>
#include <llvm/IR/InlineAsm.h>
#include <llvm/IR/Metadata.h>
#include <llvm/IR/Module.h>
#include <llvm/Transforms/Utils/Local.h>

using namespace llvm;

namespace pony {

bool isGcRootBorrow(const CallBase& call)
{
  if(!call.getMetadata(PONY_MD_GC_BORROW) || call.arg_size() != 1 ||
    call.hasOperandBundles() || !call.getType()->isPointerTy() ||
    call.getType() != call.getArgOperand(0)->getType())
    return false;
  auto* identity = dyn_cast<InlineAsm>(call.getCalledOperand());
  return identity != nullptr && identity->hasSideEffects() &&
    identity->getAsmString().empty() &&
    identity->getConstraintString() == "=r,0";
}

bool isGcRecord(const CallBase& call)
{
  if(!call.getAttributes().hasFnAttr(PONY_ATTR_GC_RECORD) ||
    call.arg_size() != 1 || call.hasOperandBundles() ||
    !call.getType()->isPointerTy() ||
    call.getType() != call.getArgOperand(0)->getType())
    return false;
  auto* identity = dyn_cast<InlineAsm>(call.getCalledOperand());
  return identity != nullptr && !identity->hasSideEffects() &&
    identity->getAsmString().empty() &&
    identity->getConstraintString() == "=r,0";
}

static bool is_pointer_derivation(const Instruction* inst)
{
  if(!inst->getType()->isPointerTy())
    return false;
  if(auto* call = dyn_cast<CallInst>(inst))
    return isGcRecord(*call);
  return isa<GetElementPtrInst>(inst) || isa<BitCastInst>(inst) ||
    isa<AddrSpaceCastInst>(inst) || isa<PHINode>(inst) ||
    isa<SelectInst>(inst);
}

static bool is_pointer_derivation_use(const Use& u)
{
  auto* user = dyn_cast<Instruction>(u.getUser());
  if(user == nullptr || !is_pointer_derivation(user))
    return false;
  if(auto* gep = dyn_cast<GetElementPtrInst>(user))
    return u.getOperandNo() == gep->getPointerOperandIndex();
  if(isa<SelectInst>(user))
    return u.getOperandNo() != 0;
  if(auto* call = dyn_cast<CallInst>(user))
    return call->isArgOperand(&u);
  return true;
}

template<typename Fn>
static void for_each_pointer_base(Instruction* inst, Fn&& fn)
{
  if(auto* call = dyn_cast<CallInst>(inst))
  {
    if(isGcRecord(*call))
      fn(call->getArgOperand(0));
  }
  else if(auto* gep = dyn_cast<GetElementPtrInst>(inst))
  {
    fn(gep->getPointerOperand());
  }
  else if(isa<BitCastInst>(inst) || isa<AddrSpaceCastInst>(inst))
  {
    fn(inst->getOperand(0));
  }
  else if(auto* phi = dyn_cast<PHINode>(inst))
  {
    for(Value* incoming : phi->incoming_values())
      fn(incoming);
  }
  else if(auto* sel = dyn_cast<SelectInst>(inst))
  {
    fn(sel->getTrueValue());
    fn(sel->getFalseValue());
  }
}

static void collect_constant_refs(Constant* root,
  SmallVectorImpl<WeakTrackingVH>& dead_fns,
  SmallVectorImpl<WeakTrackingVH>& dead_const_globals)
{
  SmallPtrSet<Constant*, 16> visited;
  SmallVector<Constant*, 16> work{root};
  while(!work.empty())
  {
    Constant* c = work.pop_back_val();
    if(!visited.insert(c).second)
      continue;
    if(auto* f = dyn_cast<Function>(c))
    {
      if(!f->isDeclaration() && f->hasLocalLinkage())
        dead_fns.push_back(f);
      continue;
    }
    if(auto* gv = dyn_cast<GlobalVariable>(c))
    {
      if(gv->hasLocalLinkage() && gv->isConstant() && gv->hasInitializer())
        dead_const_globals.push_back(gv);
      continue;
    }
    if(isa<ConstantAggregate>(c) || isa<ConstantExpr>(c))
    {
      for(const Use& op : c->operands())
        work.push_back(cast<Constant>(op.get()));
    }
  }
}

static bool try_erase_write_only_allocas(AllocaInst* seed,
  SmallVectorImpl<WeakTrackingVH>& value_worklist,
  SmallVectorImpl<WeakTrackingVH>& dead_fns,
  SmallVectorImpl<WeakTrackingVH>& dead_const_globals)
{
  if(seed->isSwiftError() || seed->isUsedWithInAlloca())
    return false;

  SmallVector<AllocaInst*, 4> component_allocas{seed};
  SmallPtrSet<Value*, 16> ptr_set{seed};
  SmallPtrSet<Value*, 16> backward_visited;
  SmallVector<Value*, 8> forward_work{seed};
  SmallVector<Value*, 8> backward_work;
  SmallVector<Instruction*, 8> derived;
  SmallSetVector<Instruction*, 8> leaf_writes;

  auto add_derived = [&](Instruction* inst) {
    if(ptr_set.insert(inst).second)
    {
      forward_work.push_back(inst);
      derived.push_back(inst);
    }
  };

  while(!forward_work.empty() || !backward_work.empty())
  {
    while(!forward_work.empty())
    {
      Value* ptr = forward_work.pop_back_val();
      for(const Use& u : ptr->uses())
      {
        auto* user = dyn_cast<Instruction>(u.getUser());
        if(user == nullptr)
          return false;
        if(is_pointer_derivation_use(u))
        {
          add_derived(user);
          continue;
        }
        if(auto* lt = dyn_cast<LifetimeIntrinsic>(user))
        {
          if(!lt->isArgOperand(&u) || lt->hasOperandBundles())
            return false;
          backward_work.push_back(ptr);
          leaf_writes.insert(lt);
          continue;
        }
        if(auto* si = dyn_cast<StoreInst>(user))
        {
          if(!si->isSimple())
            return false;
          if(u.getOperandNo() != si->getPointerOperandIndex() &&
            isa<UndefValue>(si->getPointerOperand()))
            return false;
          backward_work.push_back(si->getPointerOperand());
          leaf_writes.insert(si);
          continue;
        }
        if(auto* mi = dyn_cast<MemIntrinsic>(user))
        {
          // Any source use of an alloca or derived pointer fails the
          // destination check because source and destination are distinct Uses.
          if(mi->isVolatile() || mi->hasOperandBundles() ||
            &u != &mi->getRawDestUse())
            return false;
          backward_work.push_back(mi->getRawDest());
          leaf_writes.insert(mi);
          continue;
        }
        return false;
      }
    }

    while(!backward_work.empty())
    {
      Value* v = backward_work.pop_back_val();
      if(isa<UndefValue>(v) || !backward_visited.insert(v).second)
        continue;
      if(auto* a = dyn_cast<AllocaInst>(v))
      {
        if(a->isSwiftError() || a->isUsedWithInAlloca())
          return false;
        if(ptr_set.insert(a).second)
        {
          component_allocas.push_back(a);
          forward_work.push_back(a);
        }
        continue;
      }
      if(auto* inst = dyn_cast<Instruction>(v))
      {
        if(is_pointer_derivation(inst))
        {
          add_derived(inst);
          for_each_pointer_base(inst, [&](Value* base) {
            backward_work.push_back(base);
          });
          continue;
        }
      }
      return false;
    }
  }

  auto collect_operands = [&](Instruction* inst) {
    for(Value* op : inst->operands())
    {
      if(ptr_set.contains(op))
        continue;
      if(isa<Instruction>(op))
        value_worklist.push_back(op);
      else if(auto* c = dyn_cast<Constant>(op))
        collect_constant_refs(c, dead_fns, dead_const_globals);
    }
  };

  for(Instruction* write : leaf_writes)
    collect_operands(write);
  for(Instruction* inst : derived)
    collect_operands(inst);
  for(AllocaInst* alloca : component_allocas)
  {
    if(isa<Instruction>(alloca->getArraySize()))
      value_worklist.push_back(alloca->getArraySize());
  }

  for(Instruction* write : leaf_writes)
    write->eraseFromParent();
  // Drop references before erasing: `derived` is in discovery order and can
  // contain chains or cyclic PHINodes with internal uses.
  for(Instruction* inst : derived)
    inst->dropAllReferences();
  for(Instruction* inst : derived)
  {
    assert(inst->use_empty());
    inst->eraseFromParent();
  }
  for(AllocaInst* alloca : component_allocas)
  {
    assert(alloca->use_empty());
    alloca->eraseFromParent();
  }
  return true;
}

static void collect_underlying_allocas(Instruction* root,
  SmallVectorImpl<WeakTrackingVH>& alloca_worklist)
{
  SmallPtrSet<Value*, 16> visited;
  SmallVector<Value*, 8> work{root};
  while(!work.empty())
  {
    Value* v = work.pop_back_val();
    if(v == nullptr || !visited.insert(v).second)
      continue;
    if(auto* alloca = dyn_cast<AllocaInst>(v))
    {
      alloca_worklist.push_back(alloca);
      continue;
    }
    auto* inst = dyn_cast<Instruction>(v);
    if(inst != nullptr && is_pointer_derivation(inst))
      for_each_pointer_base(inst, [&](Value* base) {
        work.push_back(base);
      });
  }
}

static void seed_dead_forwarding_leaves(CallInst* record,
  SmallVectorImpl<WeakTrackingVH>& value_worklist)
{
  SmallPtrSet<Instruction*, 8> seen;
  SmallVector<Instruction*, 8> work{record};
  while(!work.empty())
  {
    Instruction* cur = work.pop_back_val();
    for(User* user : cur->users())
    {
      auto* inst = dyn_cast<Instruction>(user);
      if(inst == nullptr || !is_pointer_derivation(inst) ||
        !seen.insert(inst).second)
        continue;
      if(inst->use_empty())
        value_worklist.push_back(inst);
      else
        work.push_back(inst);
    }
  }
}

bool cleanupDeadGcFrames(Module& module, ArrayRef<WeakTrackingVH> seeds)
{
  bool changed = false;
  SmallVector<WeakTrackingVH, 16> value_worklist;
  SmallVector<WeakTrackingVH, 8> alloca_worklist;
  SmallPtrSet<const AllocaInst*, 16> rejected_allocas;
  SmallVector<WeakTrackingVH, 8> dead_fns;
  SmallVector<WeakTrackingVH, 8> dead_const_globals;

  auto* ptr = PointerType::getUnqual(module.getContext());
  auto* identity = InlineAsm::get(FunctionType::get(ptr, {ptr}, false),
    "", "=r,0", false);
  for(Use& use : identity->uses())
  {
    auto* call = dyn_cast<CallInst>(use.getUser());
    if(call == nullptr || !call->isCallee(&use) ||
      call->getModule() != &module || call->getFunction()->hasOptNone() ||
      !isGcRecord(*call))
      continue;
    value_worklist.push_back(call);
    if(!call->use_empty())
      seed_dead_forwarding_leaves(call, value_worklist);
  }
  for(const WeakTrackingVH& seed : seeds)
  {
    Value* v = seed;
    if(auto* c = dyn_cast_or_null<Constant>(v))
      collect_constant_refs(c, dead_fns, dead_const_globals);
    else if(v != nullptr)
      value_worklist.push_back(seed);
  }

  while(!value_worklist.empty() || !alloca_worklist.empty())
  {
    while(!value_worklist.empty())
    {
      Value* v = value_worklist.pop_back_val();
      auto* inst = dyn_cast_or_null<Instruction>(v);
      if(inst == nullptr || inst->getFunction()->hasOptNone())
        continue;
      if(auto* alloca = dyn_cast<AllocaInst>(inst))
      {
        alloca_worklist.push_back(alloca);
        continue;
      }
      if(!inst->use_empty())
      {
        if(is_pointer_derivation(inst))
          collect_underlying_allocas(inst, alloca_worklist);
        continue;
      }
      bool erase = false;
      if(auto* call = dyn_cast<CallInst>(inst))
        erase = isGcRecord(*call) || isGcRootBorrow(*call);
      if(!erase)
        erase = isInstructionTriviallyDead(inst);
      if(!erase)
        continue;
      for(Value* op : inst->operands())
      {
        if(isa<Instruction>(op))
          value_worklist.push_back(op);
        else if(auto* c = dyn_cast<Constant>(op))
          collect_constant_refs(c, dead_fns, dead_const_globals);
      }
      inst->eraseFromParent();
      rejected_allocas.clear();
      changed = true;
    }

    while(!alloca_worklist.empty())
    {
      Value* v = alloca_worklist.pop_back_val();
      auto* alloca = dyn_cast_or_null<AllocaInst>(v);
      if(alloca == nullptr || alloca->getFunction()->hasOptNone() ||
        rejected_allocas.contains(alloca))
        continue;
      if(try_erase_write_only_allocas(alloca, value_worklist, dead_fns,
        dead_const_globals))
      {
        rejected_allocas.clear();
        changed = true;
        break;
      }
      rejected_allocas.insert(alloca);
    }
  }

  while(!dead_const_globals.empty() || !dead_fns.empty())
  {
    while(!dead_const_globals.empty())
    {
      Value* v = dead_const_globals.pop_back_val();
      auto* gv = dyn_cast_or_null<GlobalVariable>(v);
      if(gv == nullptr)
        continue;
      gv->removeDeadConstantUsers();
      if(gv->hasLocalLinkage() && gv->isConstant() && gv->hasInitializer() &&
        !gv->hasSection() && !gv->hasComdat() && gv->use_empty() &&
        !gv->isUsedByMetadata())
      {
        collect_constant_refs(gv->getInitializer(), dead_fns,
          dead_const_globals);
        gv->eraseFromParent();
        changed = true;
      }
    }

    while(!dead_fns.empty())
    {
      Value* v = dead_fns.pop_back_val();
      auto* f = dyn_cast_or_null<Function>(v);
      if(f == nullptr)
        continue;
      f->removeDeadConstantUsers();
      bool has_blockaddress = llvm::any_of(*f, [](const BasicBlock& bb) {
        return bb.hasAddressTaken();
      });
      // Omit isUsedByMetadata() here: it returns true when orphaned
      // !pony.gc.frame metadata for a dead gc_trace_frame remains in the
      // LLVMContext. A live gc_trace_frame has an IR use in a live frame store
      // or, after LowerGcMaps, in llvm.compiler.used, so use_empty() is false.
      if(f->hasLocalLinkage() && !f->isDeclaration() && !f->hasSection() &&
        !f->hasComdat() && !has_blockaddress && f->use_empty())
      {
        for(Instruction& inst : instructions(*f))
        {
          for(Value* op : inst.operands())
          {
            if(auto* c = dyn_cast<Constant>(op))
              collect_constant_refs(c, dead_fns, dead_const_globals);
          }
        }
        f->eraseFromParent();
        changed = true;
      }
    }
  }

  return changed;
}

bool isGcFinishRoots(const Function* callee)
{
  return callee != nullptr && callee->hasFnAttribute(PONY_ATTR_GC_FINISH_ROOTS);
}

// Keep "ponyint_gc_finish" in sync with PONY_NOINLINE ponyint_gc_finish in
// src/libponyrt/gc/marklocal.c. Renaming or inlining it removes the call from
// IR, so LTO passes stop matching collection ends and beginsGcCollection calls.
bool isGcCollectionEnd(const Function* callee)
{
  return callee != nullptr &&
    (isGcFinishRoots(callee) || callee->getName() == "ponyint_gc_finish");
}

bool isGcPoll(const Function* callee)
{
  return callee != nullptr && callee->getName() == "ponyint_gc_poll";
}

// Keep the "ponyint_gc_begin_mark" name match in sync with static
// PONY_NOINLINE ponyint_gc_begin_mark in src/libponyrt/gc/marklocal.c (ThinLTO
// can promote it to ponyint_gc_begin_mark.llvm.<hash>). Changing the name or
// removing PONY_NOINLINE hides an inlined poll from can_collect, which can
// then redirect a collecting copy that collects.
static bool is_gc_begin_mark(const Function* callee)
{
  if(callee == nullptr)
    return false;
  StringRef name = callee->getName();
  return name == "ponyint_gc_begin_mark" ||
    name.starts_with("ponyint_gc_begin_mark.");
}

bool isAllocationFunction(const Function* callee)
{
  static const char* const names[] = {
    PONY_HEAP_ALLOC_NAMES,
    "pony_realloc",
    "pony_alloc_msg",
    "pony_create",
  };
  if(callee == nullptr)
    return false;
  for(const char* name : names)
  {
    if(callee->getName() == name)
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

bool beginsGcCollection(const CallBase& call)
{
  for(const User* user : call.users())
  {
    auto* end = dyn_cast<CallBase>(user);
    if(end != nullptr && isGcCollectionEnd(end->getCalledFunction()) &&
      end->arg_size() > 0 && end->getArgOperand(0) == &call)
      return true;
  }
  return false;
}

bool passesCallRule(const CallBase& call, const TargetLibraryInfo& library)
{
  const Function* callee = call.getCalledFunction();
  if(isAllocationFunction(callee))
    return false;
  if(isGcCollectionEnd(callee) || isGcRootBorrow(call) || isGcRecord(call) ||
    beginsGcCollection(call))
    return true;
  return callee != nullptr &&
    (callee->isIntrinsic() || callee->hasFnAttribute(PONY_ATTR_NOALLOC) ||
      call.onlyReadsMemory() || is_library_call(call, library));
}

// Whether an instruction in `f` that writes to `address` can write state that a
// collection depends on. A write to the function's own stack slot can't. When
// `early` is set, link-time inlining hasn't run, so a Pony function contains no
// runtime code, and its own writes can't either. Later, it can contain runtime
// code.
static bool can_write_gc_state(const Function& f, const Value* address,
  bool early)
{
  if(early && f.getMetadata(PONY_MD_ABI) != nullptr)
    return false;
  return !isa<AllocaInst>(getUnderlyingObject(address));
}

// Whether MergeFunctions (FunctionComparator::cmpTypes) compares `a` and `b`
// as equivalent.
static bool compatible_merged_type(Type* a, Type* b, const DataLayout& dl)
{
  if(a == b)
    return true;
  if(auto* pa = dyn_cast<PointerType>(a))
  {
    return pa->getAddressSpace() == 0 &&
      b->isIntegerTy(dl.getPointerSizeInBits(0));
  }
  if(auto* pb = dyn_cast<PointerType>(b))
  {
    return pb->getAddressSpace() == 0 &&
      a->isIntegerTy(dl.getPointerSizeInBits(0));
  }
  if(auto* sa = dyn_cast<StructType>(a))
  {
    auto* sb = dyn_cast<StructType>(b);
    if(sb == nullptr || sa->isOpaque() || sb->isOpaque() ||
      sa->isPacked() != sb->isPacked() ||
      sa->getNumElements() != sb->getNumElements())
      return false;
    for(unsigned i = 0; i < sa->getNumElements(); i++)
    {
      if(!compatible_merged_type(sa->getElementType(i), sb->getElementType(i),
        dl))
        return false;
    }
    return true;
  }
  if(auto* aa = dyn_cast<ArrayType>(a))
  {
    auto* ab = dyn_cast<ArrayType>(b);
    return ab != nullptr && aa->getNumElements() == ab->getNumElements() &&
      compatible_merged_type(aa->getElementType(), ab->getElementType(), dl);
  }
  if(auto* va = dyn_cast<VectorType>(a))
  {
    auto* vb = dyn_cast<VectorType>(b);
    return vb != nullptr && va->getElementCount() == vb->getElementCount() &&
      compatible_merged_type(va->getElementType(), vb->getElementType(), dl);
  }
  return false;
}

// Resolves a direct call whose call-site FunctionType differs from its
// defined callee's FunctionType because MergeFunctions rewrote the callee to
// an ABI-equivalent survivor.
static Function* merged_direct_callee(const CallBase& call,
  const DataLayout& dl)
{
  auto* callee = dyn_cast<Function>(call.getCalledOperand());
  if(callee == nullptr || callee->isDeclaration() || callee->isInterposable() ||
    callee->isIntrinsic() || call.getFunctionType()->isVarArg() ||
    callee->isVarArg() || call.arg_size() != callee->arg_size() ||
    call.getCallingConv() != callee->getCallingConv())
    return nullptr;
  if(!compatible_merged_type(call.getType(), callee->getReturnType(), dl))
    return nullptr;
  for(unsigned i = 0; i < call.arg_size(); i++)
  {
    if(!compatible_merged_type(call.getArgOperand(i)->getType(),
      callee->getArg(i)->getType(), dl))
      return nullptr;
  }
  return callee;
}

static bool can_allocate(Function* root, bool early,
  SmallPtrSetImpl<Function*>& allocation_free)
{
  if(allocation_free.contains(root))
    return false;
  const DataLayout& dl = root->getParent()->getDataLayout();
  SmallPtrSet<Function*, 32> seen;
  SmallVector<Function*, 16> work{root};
  while(!work.empty())
  {
    Function* f = work.pop_back_val();
    if(allocation_free.contains(f) || !seen.insert(f).second)
      continue;
    for(BasicBlock &bb : *f)
    {
      for(Instruction &inst : bb)
      {
        auto* call = dyn_cast<CallBase>(&inst);
        if(call == nullptr)
        {
          if(inst.mayWriteToMemory())
          {
            auto* store = dyn_cast<StoreInst>(&inst);
            if(store == nullptr ||
              can_write_gc_state(*f, store->getPointerOperand(), early))
              return true;
          }
          continue;
        }
        Function* callee = call->getCalledFunction();
        if(callee == nullptr)
        {
          callee = merged_direct_callee(*call, dl);
          if(callee == nullptr)
            return true;
          work.push_back(callee);
          continue;
        }
        // ponyint_gc_native_store and ponyint_gc_native_alias can write an
        // actor flag, so they count here. NoAllocCheck (noalloc_check.cc)
        // skips them because they don't allocate.
        if(callee->getName() == "ponyint_assert_fail" ||
          callee->getName() == "pony_ctx")
          continue;
        if(callee->isIntrinsic())
        {
          if(!call->mayWriteToMemory() || isa<LifetimeIntrinsic>(call))
            continue;
          auto* intrinsic = dyn_cast<MemIntrinsic>(call);
          if(intrinsic == nullptr ||
            can_write_gc_state(*f, intrinsic->getRawDest(), early))
            return true;
          continue;
        }
        // isInterposable() returns true for Attribute::NoIPA (set on held
        // local virtual targets until NoAllocCheck settles them, so callers do
        // not drop GC frames before a target may revert) while returning false
        // for available_externally ThinLTO imports.
        if(callee->isDeclaration() || callee->isInterposable())
          return true;
        work.push_back(callee);
      }
    }
  }
  allocation_free.insert(seen.begin(), seen.end());
  return false;
}

static bool can_collect(Function* root,
  SmallPtrSetImpl<Function*>& collection_free)
{
  if(collection_free.contains(root))
    return false;
  const DataLayout& dl = root->getParent()->getDataLayout();
  SmallPtrSet<Function*, 32> seen;
  SmallVector<Function*, 16> work{root};
  while(!work.empty())
  {
    Function* f = work.pop_back_val();
    if(collection_free.contains(f) || !seen.insert(f).second)
      continue;
    for(BasicBlock& bb : *f)
    {
      for(Instruction& inst : bb)
      {
        auto* call = dyn_cast<CallBase>(&inst);
        if(call == nullptr || isGcRecord(*call) || isGcRootBorrow(*call))
          continue;
        Function* callee = call->getCalledFunction();
        if(callee == nullptr)
          callee = merged_direct_callee(*call, dl);
        if(callee == nullptr)
          return true;
        if(isGcPoll(callee) || isGcCollectionEnd(callee) ||
          is_gc_begin_mark(callee))
          return true;
        if(callee->isIntrinsic())
          continue;
        if(callee->isInterposable())
          return true;
        if(callee->isDeclaration())
        {
          // Ordinary Pony methods, C/FFI functions, and runtime allocators
          // never start a mid-behavior collection. Cross-package collecting
          // copies carry PONY_ATTR_GC_COLLECTING on their declarations.
          if(callee->hasFnAttribute(PONY_ATTR_GC_COLLECTING) ||
            call->hasFnAttr(PONY_ATTR_GC_NEEDS_POLL) ||
            call->getMetadata(PONY_MD_GC_FRAME) != nullptr)
            return true;
          continue;
        }
        work.push_back(callee);
      }
    }
  }
  collection_free.insert(seen.begin(), seen.end());
  return false;
}

// Also looks inside struct, array and vector constants.
static bool contains_poison_or_undef(const Constant* value)
{
  if(isa<UndefValue>(value))
    return true;
  if(auto* aggregate = dyn_cast<ConstantAggregate>(value))
  {
    for(const Use& element : aggregate->operands())
      if(contains_poison_or_undef(cast<Constant>(element.get())))
        return true;
  }
  return false;
}

static bool passes_poison_or_undef(CallInst& call, unsigned i)
{
  auto* operand = dyn_cast<Constant>(call.getArgOperand(i));
  return operand != nullptr && contains_poison_or_undef(operand);
}

struct MeaninglessArgument
{
  unsigned index;
  bool poisoned;
};

struct UnusedParamTargets
{
  SmallVector<std::pair<Function*, unsigned>, 2> params;
  SmallVector<std::pair<CallBase*, unsigned>, 2> call_args;
  SmallVector<Value*, 2> metadata_values;
};

struct UnusedParamCacheEntry
{
  enum class State
  {
    Unchecked,
    Used,
    Unused
  };
  State state = State::Unchecked;
  UnusedParamTargets targets;
};

static bool has_non_strippable_abi_attr(const AttributeList& attrs,
  unsigned arg_no)
{
  return attrs.hasParamAttr(arg_no, Attribute::ByRef) ||
    attrs.hasParamAttr(arg_no, Attribute::ByVal) ||
    attrs.hasParamAttr(arg_no, Attribute::InAlloca) ||
    attrs.hasParamAttr(arg_no, Attribute::Preallocated) ||
    attrs.hasParamAttr(arg_no, Attribute::StructRet) ||
    attrs.hasParamAttr(arg_no, Attribute::SwiftError);
}

// Proves that `param` is never read, directly or through forwarding calls such
// as MergeFunctions thunks, and collects every parameter and forwarding call
// argument whose UB-implying attributes must be dropped on redirect.
static bool collect_unused_param_targets(Argument& param, const DataLayout& dl,
  UnusedParamTargets& targets)
{
  Function* root_fn = param.getParent();
  if(!root_fn->hasExactDefinition() || root_fn->isInterposable() ||
    has_non_strippable_abi_attr(root_fn->getAttributes(), param.getArgNo()))
    return false;
  if(param.use_empty())
  {
    targets.params.push_back({root_fn, param.getArgNo()});
    if(param.isUsedByMetadata())
      targets.metadata_values.push_back(&param);
    return true;
  }

  SmallPtrSet<Value*, 16> visited{&param};
  SmallVector<Value*, 8> work{&param};
  while(!work.empty())
  {
    Value* v = work.pop_back_val();
    if(auto* arg = dyn_cast<Argument>(v))
      targets.params.push_back({arg->getParent(), arg->getArgNo()});
    if(v->isUsedByMetadata())
      targets.metadata_values.push_back(v);

    for(const Use& u : v->uses())
    {
      auto* user = dyn_cast<Instruction>(u.getUser());
      if(user == nullptr)
        return false;
      if(isa<PtrToIntInst>(user) || isa<IntToPtrInst>(user) ||
        isa<BitCastInst>(user) || isa<ExtractValueInst>(user) ||
        isa<InsertValueInst>(user))
      {
        if(visited.insert(user).second)
          work.push_back(user);
        continue;
      }
      auto* call = dyn_cast<CallBase>(user);
      if(call == nullptr || !call->isArgOperand(&u) || call->isMustTailCall())
        return false;
      unsigned arg_no = call->getArgOperandNo(&u);
      Function* callee = call->getCalledFunction();
      if(callee == nullptr)
        callee = merged_direct_callee(*call, dl);
      if(callee == nullptr || !callee->hasExactDefinition() ||
        callee->isInterposable() || callee->isIntrinsic() ||
        call->getFunctionType()->isVarArg() || callee->isVarArg() ||
        call->getCallingConv() != callee->getCallingConv() ||
        arg_no >= callee->arg_size() ||
        has_non_strippable_abi_attr(call->getAttributes(), arg_no) ||
        has_non_strippable_abi_attr(callee->getAttributes(), arg_no))
        return false;
      targets.call_args.push_back({call, arg_no});
      Argument* callee_arg = callee->getArg(arg_no);
      if(visited.insert(callee_arg).second)
        work.push_back(callee_arg);
    }
  }
  return true;
}

// A call's argument for a parameter is meaningless when it is poison or undef,
// also inside an aggregate constant, or when the collecting copy doesn't use
// that parameter: once the copy doesn't use a parameter, LLVM may pass any
// value there, and dead-argument elimination passes poison. Returns
// std::nullopt when the call gives a meaningless argument to a parameter the
// ordinary method reads (directly or through a forwarding call); the call can't
// be redirected. Otherwise returns a list, possibly empty, with one entry for
// each parameter the ordinary method doesn't read whose argument is
// meaningless: the parameter's index, and whether the argument is poison or
// undef (poisoned) or a real value the copy ignores.
static std::optional<SmallVector<MeaninglessArgument, 2>>
attributes_to_drop_on_redirect(CallInst& call, Function& collecting,
  Function& ordinary, const DataLayout& dl,
  SmallVectorImpl<UnusedParamCacheEntry>& cached_unused)
{
  SmallVector<MeaninglessArgument, 2> meaningless_unused;
  for(Argument& param : ordinary.args())
  {
    unsigned i = param.getArgNo();
    bool poisoned = passes_poison_or_undef(call, i);
    if(!poisoned && !collecting.getArg(i)->use_empty())
      continue;
    UnusedParamCacheEntry& entry = cached_unused[i];
    if(entry.state == UnusedParamCacheEntry::State::Unchecked)
    {
      UnusedParamTargets targets;
      if(collect_unused_param_targets(param, dl, targets))
      {
        entry.state = UnusedParamCacheEntry::State::Unused;
        entry.targets = std::move(targets);
      }
      else
      {
        entry.state = UnusedParamCacheEntry::State::Used;
      }
    }
    if(entry.state != UnusedParamCacheEntry::State::Unused)
      return std::nullopt;
    meaningless_unused.push_back({i, poisoned});
  }
  return meaningless_unused;
}

enum class RedirectResult
{
  None,
  NonAllocating,
  Allocating
};

static RedirectResult optimize_pair(Function &collecting, Function* ordinary,
  bool early, SmallPtrSetImpl<Function*>& allocation_free,
  SmallPtrSetImpl<Function*>& collection_free,
  SmallVectorImpl<WeakTrackingVH>& dead_frame_seeds)
{
  if(ordinary->isDeclaration() || ordinary->isInterposable() ||
    ordinary->arg_size() + 1 != collecting.arg_size() ||
    (ordinary->getReturnType() != collecting.getReturnType() &&
      !collecting.getReturnType()->isVoidTy()) ||
    ordinary->getCallingConv() != collecting.getCallingConv())
    return RedirectResult::None;
  bool same_params = true;
  for(Argument &param : ordinary->args())
    same_params &= param.getType() ==
      collecting.getArg(param.getArgNo())->getType();
  if(!same_params || collecting.isDeclaration() ||
    collecting.isInterposable() ||
    !collecting.getArg(ordinary->arg_size())->getType()->isPointerTy())
    return RedirectResult::None;

  // Read the mark from the call's own attributes. CallBase::hasFnAttr also
  // reads the called function's attributes, and every recursive copy has this
  // one. Pre-scan before walking call graphs so dead, inlined, and already
  // redirected pairs return immediately across fixpoint rounds.
  SmallVector<CallInst*, 8> candidates;
  for(Use& use : collecting.uses())
  {
    auto* call = dyn_cast<CallInst>(use.getUser());
    if(call == nullptr || !call->isCallee(&use) ||
      call->getCalledFunction() != &collecting ||
      call->hasOperandBundles() || call->isMustTailCall() ||
      call->getAttributes().hasFnAttr(PONY_ATTR_GC_NEEDS_POLL))
      continue;
    candidates.push_back(call);
  }
  if(candidates.empty())
    return RedirectResult::None;

  bool ordinary_can_allocate = can_allocate(ordinary, early, allocation_free);
  if(ordinary_can_allocate && can_collect(&collecting, collection_free))
    return RedirectResult::None;

  const DataLayout& dl = ordinary->getParent()->getDataLayout();
  SmallVector<CallInst*, 8> calls;
  // strip marks each parameter the ordinary method doesn't read that some
  // redirected call gives a meaningless argument. poisoned marks each parameter
  // that some redirected call passes poison or undef for.
  SmallVector<bool, 8> strip(ordinary->arg_size(), false);
  SmallVector<bool, 8> poisoned(ordinary->arg_size(), false);
  SmallVector<UnusedParamCacheEntry, 8> cached_unused(ordinary->arg_size());
  for(CallInst* call : candidates)
  {
    auto meaningless_unused = attributes_to_drop_on_redirect(*call, collecting,
      *ordinary, dl, cached_unused);
    if(!meaningless_unused.has_value())
      continue;
    for(const MeaninglessArgument& argument : *meaningless_unused)
    {
      strip[argument.index] = true;
      if(argument.poisoned)
        poisoned[argument.index] = true;
    }
    calls.push_back(call);
  }

  static const AttributeMask ub_implying =
    AttributeFuncs::getUBImplyingAttributes();
  for(Argument& param : ordinary->args())
  {
    unsigned i = param.getArgNo();
    if(!strip[i])
      continue;
    assert(cached_unused[i].state == UnusedParamCacheEntry::State::Unused);
    // Remove the attributes that make a meaningless argument undefined
    // behavior, once, before redirecting any call, across the ordinary method
    // and any forwarding thunk chain it calls. Nothing in that chain reads the
    // parameter, so removing the attributes can't change what those functions
    // do for other callers. Point debug records that refer to a parameter in
    // poisoned at poison, as dead-argument elimination does: a redirected
    // call's argument there has no defined value. When the calls pass only
    // real values the copy ignores, leave the debug records alone, because
    // those values are still the arguments.
    for(auto [fn, idx] : cached_unused[i].targets.params)
      fn->removeParamAttrs(idx, ub_implying);
    for(auto [fwd_call, arg_no] : cached_unused[i].targets.call_args)
      fwd_call->removeParamAttrs(arg_no, ub_implying);
    if(poisoned[i])
    {
      for(Value* v : cached_unused[i].targets.metadata_values)
      {
        if(v->isUsedByMetadata())
          ValueAsMetadata::handleRAUW(v, PoisonValue::get(v->getType()));
      }
    }
  }

  for(CallInst* call : calls)
  {
    Value* parent_arg = call->getArgOperand(ordinary->arg_size());
    if(isa<Instruction>(parent_arg) || isa<Constant>(parent_arg))
      dead_frame_seeds.push_back(parent_arg);
    SmallVector<Value*, 8> args;
    for(Argument &param : ordinary->args())
      args.push_back(call->getArgOperand(param.getArgNo()));
    IRBuilder<> builder(call);
    builder.SetCurrentDebugLocation(call->getDebugLoc());
    CallInst* replacement = builder.CreateCall(ordinary, args);
    replacement->setCallingConv(ordinary->getCallingConv());
    // A collecting copy of a method that returns `None` returns nothing.
    if(!call->getType()->isVoidTy())
      call->replaceAllUsesWith(replacement);
    call->eraseFromParent();
  }
  if(calls.empty())
    return RedirectResult::None;
  return ordinary_can_allocate ? RedirectResult::Allocating :
    RedirectResult::NonAllocating;
}

PreservedAnalyses OptimizeGcCalls::run(Module &module, ModuleAnalysisManager &)
{
  bool changed = false;
  SmallVector<WeakTrackingVH, 16> dead_frame_seeds;
  if(!early && module.getModuleFlag(PONY_MODULE_FLAG_MIDBEHAVIOR_GC) != nullptr)
  {
    auto* ptr = PointerType::getUnqual(module.getContext());
    auto* identity = InlineAsm::get(FunctionType::get(ptr, {ptr}, false),
      "", "=r,0", true);
    SmallVector<CallInst*> borrows;
    for(Use& use : identity->uses())
    {
      auto* call = dyn_cast<CallInst>(use.getUser());
      if(call != nullptr && call->isCallee(&use) &&
        call->getModule() == &module && isGcRootBorrow(*call))
        borrows.push_back(call);
    }
    for(CallInst* call : borrows)
    {
      Value* operand = call->getArgOperand(0);
      if(call->use_empty() &&
        (isa<Instruction>(operand) || isa<Constant>(operand)))
        dead_frame_seeds.push_back(operand);
      call->replaceAllUsesWith(operand);
      call->eraseFromParent();
      changed = true;
    }
  }
  SmallVector<std::pair<Function*, Function*>, 32> pair_list;
  for(GlobalVariable &global : module.globals())
  {
    if(global.getMetadata(PONY_MD_GC_PAIRS) == nullptr ||
      !global.hasInitializer())
      continue;
    auto* pairs = dyn_cast<ConstantArray>(global.getInitializer());
    if(pairs == nullptr)
      continue;
    for(unsigned i = 0; i + 1 < pairs->getNumOperands(); i += 2)
    {
      auto* ordinary = dyn_cast<Function>(pairs->getOperand(i));
      auto* collecting = dyn_cast<Function>(pairs->getOperand(i + 1));
      if(ordinary != nullptr && collecting != nullptr)
        pair_list.push_back({ordinary, collecting});
    }
  }
  SmallPtrSet<Function*, 32> allocation_free;
  SmallPtrSet<Function*, 32> collection_free;
  bool round_changed;
  do
  {
    round_changed = false;
    for(auto [ordinary, collecting] : pair_list)
    {
      RedirectResult result = optimize_pair(*collecting, ordinary, early,
        allocation_free, collection_free, dead_frame_seeds);
      if(result != RedirectResult::None)
      {
        round_changed = true;
        changed = true;
        collection_free.clear();
        if(result == RedirectResult::Allocating)
          allocation_free.clear();
      }
    }
  } while(round_changed);
  changed |= cleanupDeadGcFrames(module, dead_frame_seeds);
  return changed ? PreservedAnalyses::none() : PreservedAnalyses::all();
}

} // namespace pony
