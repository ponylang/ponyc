#ifndef PONY_COMMON_NEW_OBJECT_CHECKS_H
#define PONY_COMMON_NEW_OBJECT_CHECKS_H

#include "runtime_names.h"

#include <llvm/ADT/STLExtras.h>
#include <llvm/ADT/SmallPtrSet.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/IR/InstIterator.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/Operator.h>
#include <llvm/IR/PassManager.h>

namespace pony {

// Returns inst as a call to ponyint_gc_native_store, or nullptr if it's
// something else.
inline llvm::CallInst* as_native_store_check(llvm::Instruction& inst)
{
  auto* call = llvm::dyn_cast<llvm::CallInst>(&inst);
  if(call == nullptr || call->arg_size() != 1)
    return nullptr;
  const llvm::Function* callee = call->getCalledFunction();
  if(callee == nullptr || callee->getName() != PONY_GC_NATIVE_STORE_NAME)
    return nullptr;
  return call;
}

// The value that the address comes from through inbounds GEPs alone.
inline const llvm::Value* checked_address_origin(const llvm::CallInst& check)
{
  const llvm::Value* address = check.getArgOperand(0);
  // In an unreachable block a GEP can have itself as its pointer operand.
  llvm::SmallPtrSet<const llvm::Value*, 8> visited;
  while(true)
  {
    auto* gep = llvm::dyn_cast<llvm::GEPOperator>(address);
    if(gep == nullptr || !gep->isInBounds() || !visited.insert(gep).second)
      return address;
    address = gep->getPointerOperand();
  }
}

// Removes a call to ponyint_gc_native_store when its argument comes from the
// result of a heap allocation call in the same function through inbounds GEPs
// alone. A store that writes anything through such an address writes inside
// the new object. The object is in a heap chunk, so the call would do
// nothing. Such an address can also be the address just past the end of the
// object, or null or an offset from null when the allocation had a size of 0.
// Only a copy of zero elements can use one of those, and it writes nothing,
// so it needs no check.
//
// The pass stops at anything that is not an inbounds GEP, such as a phi, a
// select, a load or an argument, because only an inbounds GEP is known to
// stay within the object. A call that the pass can't trace to one allocation
// stays.
//
// The pass sees a store only in the function that allocates the object. A
// constructor's stores through `this` have no check in the first place
// (is_object_in_construction in genoperator.c). A store in another method keeps
// its check until the inliner puts the method in that function. So the pass
// runs twice: when ponyc compiles a package, and at link time, when the methods
// of other packages have been inlined too (KeepNativeStoreChecks in
// libponylto/native_store_checks.h keeps the calls for that).
//
// HeapToStack (libponylto/heap_to_stack.cc) can move an object to the stack
// only when no such call takes an address inside it. A call that stays keeps
// its object on the heap: see canStackAlloc there and the declaration of
// ponyint_gc_native_store in codegen.c.
class RemoveNativeStoreChecksOfNewObjects :
  public llvm::PassInfoMixin<RemoveNativeStoreChecksOfNewObjects>
{
public:
  static bool is_heap_allocation(const llvm::Value* value)
  {
    static const char* const names[] = {PONY_HEAP_ALLOC_NAMES};
    auto* call = llvm::dyn_cast<llvm::CallBase>(value);
    if(call == nullptr)
      return false;
    const llvm::Function* callee = call->getCalledFunction();
    return callee != nullptr && llvm::is_contained(names, callee->getName());
  }

  llvm::PreservedAnalyses run(llvm::Function& f, llvm::FunctionAnalysisManager&)
  {
    llvm::SmallVector<llvm::CallInst*, 8> removable;
    for(llvm::Instruction& inst : llvm::instructions(f))
    {
      llvm::CallInst* check = as_native_store_check(inst);
      if(check != nullptr && is_heap_allocation(checked_address_origin(*check)))
        removable.push_back(check);
    }

    if(removable.empty())
      return llvm::PreservedAnalyses::all();

    for(llvm::CallInst* check : removable)
      check->eraseFromParent();

    llvm::PreservedAnalyses preserved;
    preserved.preserveSet<llvm::CFGAnalyses>();
    return preserved;
  }
};

} // namespace pony

#endif
