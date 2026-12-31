#ifndef LIBPONYLTO_FOLD_TAG_TESTS_H
#define LIBPONYLTO_FOLD_TAG_TESTS_H

#include <llvm/IR/InstrTypes.h>
#include <llvm/IR/PassManager.h>

namespace llvm
{
  class DataLayout;
  class Value;
}

namespace pony {

// Whether this comparison tests the tag bit (common/object_tag.h) of the
// address of a global or of a new object on a 64-bit target. Such a comparison
// is always false. LLVM can't fold it, because nothing in the IR says that the
// bit is never set in an address.
bool is_tag_test_of_object(llvm::CmpInst::Predicate predicate,
  const llvm::Value* lhs, const llvm::Value* rhs, const llvm::DataLayout& DL);

// Folds each such test and removes the code for tagged numbers behind it. A
// call that depends on the test then has a known target. Such a test is left
// when the inliner copies a method that takes either an object or a number into
// a caller that passes a global or a new object.
//
// The call can then be inlined, and the function can become too large for LLVM
// to inline into a caller that needs that. So this must run after the inliner.
class FoldTagTests : public llvm::PassInfoMixin<FoldTagTests>
{
public:
  llvm::PreservedAnalyses run(llvm::Function &function,
    llvm::FunctionAnalysisManager &analyses);
};

} // namespace pony

#endif
