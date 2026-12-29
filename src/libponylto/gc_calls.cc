#include "gc_calls.h"
#include "../common/runtime_names.h"
#include "../common/lto_attributes.h"
#include "../common/lto_metadata.h"

#include <cassert>
#include <optional>

#include <llvm/ADT/SmallPtrSet.h>
#include <llvm/Analysis/TargetLibraryInfo.h>
#include <llvm/Analysis/ValueTracking.h>
#include <llvm/IR/AttributeMask.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/IntrinsicInst.h>
#include <llvm/IR/InlineAsm.h>
#include <llvm/IR/Module.h>

using namespace llvm;

namespace pony {

bool isGcRootBorrow(const CallBase& call)
{
  if(!call.getMetadata(PONY_MD_GC_BORROW) || call.arg_size() != 1 ||
    !call.getType()->isPointerTy() ||
    call.getType() != call.getArgOperand(0)->getType())
    return false;
  auto* identity = dyn_cast<InlineAsm>(call.getCalledOperand());
  return identity != nullptr && identity->hasSideEffects() &&
    identity->getAsmString().empty() &&
    identity->getConstraintString() == "=r,0";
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
  if(isGcCollectionEnd(callee) || isGcRootBorrow(call) ||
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
  SmallPtrSetImpl<Function*>& allocation_free)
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
      call->replaceAllUsesWith(call->getArgOperand(0));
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
        changed |= optimize_pair(*collecting, ordinary, early, allocation_free);
    }
  }
  return changed ? PreservedAnalyses::none() : PreservedAnalyses::all();
}

} // namespace pony
