#include "simplify_allocating_functions.h"
#include "../common/new_object_checks.h"

#include <llvm/ADT/STLExtras.h>
#include <llvm/IR/InstIterator.h>
#include <llvm/Transforms/InstCombine/InstCombine.h>

using namespace llvm;

namespace pony {

PreservedAnalyses SimplifyAllocatingFunctions::run(Function& function,
  FunctionAnalysisManager& analyses)
{
  auto allocates = [](const Instruction& inst)
    { return RemoveNativeStoreChecksOfNewObjects::is_heap_allocation(&inst); };

  if(none_of(instructions(function), allocates))
    return PreservedAnalyses::all();

  // One iteration can show that a branch is dead without removing the uses in
  // it. LLVM's own passes would only do that after HeapToStack.
  return InstCombinePass(InstCombineOptions().setMaxIterations(4))
    .run(function, analyses);
}

} // namespace pony
