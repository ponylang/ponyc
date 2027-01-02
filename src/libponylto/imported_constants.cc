#include "imported_constants.h"
#include "../common/lto_attributes.h"

#include <llvm/ADT/STLExtras.h>
#include <llvm/ADT/SmallPtrSet.h>
#include <llvm/IR/Constants.h>
#include <llvm/IR/Metadata.h>
#include <llvm/IR/Module.h>
#include <llvm/Transforms/Utils/ModuleUtils.h>

using namespace llvm;

namespace pony {

// Metadata on a copy. The operand is the constant that it is a copy of.
static const char* const COPY_OF = "pony.imported_constant";

PreservedAnalyses KeepImportedConstants::run(Module& M, ModuleAnalysisManager&)
{
  if(none_of(M, [](const Function& F) {
      return !F.isDeclaration() && (F.hasFnAttribute(PONY_ATTR_NOALLOC) ||
        F.hasFnAttribute(PONY_ATTR_VIRTUAL_TARGET)); }))
    return PreservedAnalyses::all();

  SmallVector<GlobalVariable*, 32> imported;

  for(GlobalVariable& global : M.globals())
  {
    if(global.hasAvailableExternallyLinkage() && global.isConstant() &&
      global.hasInitializer())
      imported.push_back(&global);
  }

  if(imported.empty())
    return PreservedAnalyses::all();

  SmallVector<GlobalValue*, 32> copies;

  for(GlobalVariable* global : imported)
  {
    auto copy = new GlobalVariable(M, global->getValueType(), true,
      GlobalValue::PrivateLinkage, global->getInitializer(),
      global->getName() + ".imported");
    copy->setMetadata(COPY_OF, MDNode::get(M.getContext(),
      ValueAsMetadata::get(global)));
    copies.push_back(copy);
  }

  // Nothing uses the copies, so LLVM would remove them.
  appendToCompilerUsed(M, copies);
  return PreservedAnalyses::none();
}

ImportedConstants::ImportedConstants(Module& M) : M(M)
{
  for(GlobalVariable& copy : M.globals())
  {
    MDNode* node = copy.getMetadata(COPY_OF);

    if(node == nullptr)
      continue;

    copies.push_back(&copy);

    // LLVM can have removed the constant.
    auto original = mdconst::dyn_extract_or_null<GlobalVariable>(
      node->getOperand(0));

    if((original == nullptr) || original->hasInitializer())
      continue;

    original->setInitializer(copy.getInitializer());
    original->setLinkage(GlobalValue::AvailableExternallyLinkage);
    restored.push_back(original);
  }
}

ImportedConstants::~ImportedConstants()
{
  for(GlobalVariable* original : restored)
  {
    original->setInitializer(nullptr);
    original->setLinkage(GlobalValue::ExternalLinkage);
  }

  if(copies.empty())
    return;

  const SmallPtrSet<const Constant*, 16> removed(copies.begin(), copies.end());
  removeFromUsedLists(M, [&](Constant* value) {
    return removed.contains(value->stripPointerCasts()); });

  for(GlobalVariable* copy : copies)
    copy->eraseFromParent();
}

} // namespace pony
