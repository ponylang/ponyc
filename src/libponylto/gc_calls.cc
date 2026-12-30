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

bool isGcCollectionEnd(const Function* callee)
{
  return callee != nullptr &&
    (isGcFinishRoots(callee) || callee->getName() == "ponyint_gc_finish");
}

bool isGcPoll(const Function* callee)
{
  return callee != nullptr && callee->getName() == "ponyint_gc_poll";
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

static bool can_allocate(Function* root, bool early,
  SmallPtrSetImpl<Function*>& allocation_free)
{
  if(allocation_free.contains(root))
    return false;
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
          return true;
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

// A call's argument for a parameter is meaningless when it is poison or undef,
// also inside an aggregate constant, or when the collecting copy doesn't use
// that parameter: once the copy doesn't use a parameter, LLVM may pass any
// value there, and dead-argument elimination passes poison. Returns
// std::nullopt when the call gives a meaningless argument to a parameter the
// ordinary method uses; the call can't be redirected. Otherwise returns a list,
// possibly empty, with one entry for each parameter the ordinary method doesn't
// use whose argument is meaningless: the parameter's index, and whether the
// argument is poison or undef (poisoned) or a real value the copy ignores.
static std::optional<SmallVector<MeaninglessArgument, 2>>
attributes_to_drop_on_redirect(CallInst& call, Function& collecting,
  Function& ordinary)
{
  SmallVector<MeaninglessArgument, 2> meaningless_unused;
  for(Argument& param : ordinary.args())
  {
    unsigned i = param.getArgNo();
    bool poisoned = passes_poison_or_undef(call, i);
    if(!poisoned && !collecting.getArg(i)->use_empty())
      continue;
    if(!param.use_empty())
      return std::nullopt;
    meaningless_unused.push_back({i, poisoned});
  }
  return meaningless_unused;
}

static bool optimize_pair(Function &collecting, Function* ordinary, bool early,
  SmallPtrSetImpl<Function*>& allocation_free,
  SmallVectorImpl<WeakTrackingVH>& dead_frame_seeds)
{
  if(ordinary->isDeclaration() || ordinary->isInterposable() ||
    ordinary->arg_size() + 1 != collecting.arg_size() ||
    (ordinary->getReturnType() != collecting.getReturnType() &&
      !collecting.getReturnType()->isVoidTy()) ||
    ordinary->getCallingConv() != collecting.getCallingConv())
    return false;
  bool same_params = true;
  for(Argument &param : ordinary->args())
    same_params &= param.getType() ==
      collecting.getArg(param.getArgNo())->getType();
  if(!same_params || collecting.isDeclaration() ||
    collecting.isInterposable() ||
    !collecting.getArg(ordinary->arg_size())->getType()->isPointerTy())
    return false;
  if(can_allocate(ordinary, early, allocation_free))
    return false;

  SmallVector<CallInst*, 8> calls;
  // strip marks each parameter the ordinary method doesn't use that some
  // redirected call gives a meaningless argument. poisoned marks each parameter
  // that some redirected call passes poison or undef for.
  SmallVector<bool, 8> strip(ordinary->arg_size(), false);
  SmallVector<bool, 8> poisoned(ordinary->arg_size(), false);
  // Read the mark from the call's own attributes. CallBase::hasFnAttr also
  // reads the called function's attributes, and every recursive copy has this
  // one.
  for(User* user : collecting.users())
  {
    auto* call = dyn_cast<CallInst>(user);
    if(call == nullptr || call->getCalledFunction() != &collecting ||
      call->hasOperandBundles() || call->isMustTailCall() ||
      call->getAttributes().hasFnAttr(PONY_ATTR_GC_NEEDS_POLL))
      continue;
    auto meaningless_unused =
      attributes_to_drop_on_redirect(*call, collecting, *ordinary);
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
    assert(param.use_empty());
    // Remove the attributes that make a meaningless argument undefined
    // behavior, once, before redirecting any call. The ordinary method doesn't
    // use the parameters in strip, so removing the attributes can't change what
    // it does for its other callers. Point debug records that refer to a
    // parameter in poisoned at poison, as dead-argument elimination does: a
    // redirected call's argument there has no defined value. When the calls
    // pass only real values the copy ignores, leave the debug records alone,
    // because those values are still the arguments.
    ordinary->removeParamAttrs(i, ub_implying);
    if(poisoned[i] && param.isUsedByMetadata())
      param.replaceAllUsesWith(PoisonValue::get(param.getType()));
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
  return !calls.empty();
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
  SmallPtrSet<Function*, 32> allocation_free;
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
        changed |= optimize_pair(*collecting, ordinary, early, allocation_free,
          dead_frame_seeds);
    }
  }
  changed |= cleanupDeadGcFrames(module, dead_frame_seeds);
  return changed ? PreservedAnalyses::none() : PreservedAnalyses::all();
}

} // namespace pony
