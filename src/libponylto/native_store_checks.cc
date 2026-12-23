#include "native_store_checks.h"
#include "../common/lto_attributes.h"
#include "../common/new_object_checks.h"

#include <llvm/Analysis/LoopInfo.h>
#include <llvm/IR/Module.h>
#include <llvm/Transforms/Scalar/EarlyCSE.h>
#include <llvm/Transforms/Scalar/LICM.h>
#include <llvm/Transforms/Scalar/LoopPassManager.h>
#include <llvm/Transforms/Utils/Cloning.h>

using namespace llvm;

namespace pony {

// Whether the check is in a loop, and its address comes from outside the loop.
static bool origin_is_outside_loop(CallInst& check, FunctionAnalysisManager& AM)
{
  auto& loops = AM.getResult<LoopAnalysis>(*check.getFunction());
  Loop* loop = loops.getLoopFor(check.getParent());
  auto* origin = dyn_cast<Instruction>(checked_address_origin(check));
  return loop != nullptr && (origin == nullptr || !loop->contains(origin));
}

// Whether inlining can show that the address of the check is in a new object:
// inlining the function into a caller, or inlining the method that returned the
// object.
static bool can_become_new_object(const CallInst& check)
{
  const Value* origin = checked_address_origin(check);
  if(isa<Argument>(origin))
    return true;
  auto* call = dyn_cast<CallBase>(origin);
  const Function* callee = call == nullptr ? nullptr :
    call->getCalledFunction();
  return callee != nullptr && !callee->isDeclaration() &&
    callee->hasFnAttribute(PONY_ATTR_GENERATED);
}

PreservedAnalyses KeepNativeStoreChecks::run(Module &M,
  ModuleAnalysisManager &AM)
{
  Function* check = M.getFunction(PONY_GC_NATIVE_STORE_NAME);

  // Without the runtime's bitcode, no call can be inlined.
  if(check == nullptr || check->isDeclaration())
    return PreservedAnalyses::all();

  auto& functions =
    AM.getResult<FunctionAnalysisManagerModuleProxy>(M).getManager();
  bool changed = false;

  for(User* user : check->users())
  {
    auto* inst = dyn_cast<Instruction>(user);
    CallInst* call = inst == nullptr ? nullptr : as_native_store_check(*inst);

    if(call != nullptr && can_become_new_object(*call) &&
      !origin_is_outside_loop(*call, functions))
    {
      call->setIsNoInline();
      changed = true;
    }
  }

  // ThinLTO drops the bodies of imported functions before
  // InlineNativeStoreChecks runs. A local function keeps its body.
  if(changed && check->hasAvailableExternallyLinkage())
    check->setLinkage(GlobalValue::InternalLinkage);

  return changed ? PreservedAnalyses::none() : PreservedAnalyses::all();
}

PreservedAnalyses InlineNativeStoreChecks::run(Function &F,
  FunctionAnalysisManager &AM)
{
  SmallVector<CallInst*, 8> calls;

  for(Instruction& inst : instructions(F))
  {
    CallInst* call = as_native_store_check(inst);
    if(call != nullptr && call->isNoInline() &&
      !call->getCalledFunction()->isDeclaration())
      calls.push_back(call);
  }

  if(calls.empty())
    return PreservedAnalyses::all();

  for(CallInst* call : calls)
  {
    call->removeFnAttr(Attribute::NoInline);
    InlineFunctionInfo info;
    InlineFunction(*call, info);
  }

  AM.invalidate(F, PreservedAnalyses::none());
  LoopPassManager loops;
  loops.addPass(LICMPass(LICMOptions()));
  FunctionPassManager passes;
  passes.addPass(EarlyCSEPass(/*UseMemorySSA=*/true));
  passes.addPass(createFunctionToLoopPassAdaptor(std::move(loops),
    /*UseMemorySSA=*/true));
  passes.run(F, AM);

  return PreservedAnalyses::none();
}

} // namespace pony
