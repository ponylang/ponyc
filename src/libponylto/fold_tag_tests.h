#ifndef LIBPONYLTO_FOLD_TAG_TESTS_H
#define LIBPONYLTO_FOLD_TAG_TESTS_H

#include <llvm/ADT/STLFunctionalExtras.h>
#include <llvm/IR/InstrTypes.h>
#include <llvm/IR/PassManager.h>

namespace llvm
{
  class Constant;
  class DataLayout;
  class DominatorTree;
  class LoadInst;
  class Value;
}

namespace pony {

// The pointer whose tag bit (common/object_tag.h) this comparison tests, or
// nullptr if it isn't a tag test. Only a 64-bit target has tagged numbers.
const llvm::Value* tag_tested_pointer(llvm::CmpInst::Predicate predicate,
  const llvm::Value* lhs, const llvm::Value* rhs, const llvm::DataLayout& DL);

// Whether this comparison tests the tag bit of the address of a global or of a
// new object, or of an inbounds offset from one, such as the address of an
// embedded object. Such a comparison is always false. LLVM can't fold it,
// because nothing in the IR says that the bit is never set in an address.
bool is_tag_test_of_object(llvm::CmpInst::Predicate predicate,
  const llvm::Value* lhs, const llvm::Value* rhs, const llvm::DataLayout& DL);

// The descriptor that `load` reads from an object that the same function makes,
// or from an object embedded in one. Returns nullptr if that isn't known. LLVM
// often can't find the descriptor itself: some of its passes don't take a value
// from a volatile store in another block, and others stop at a call that could
// write to the object. Calls `dominators` only if it needs the tree.
llvm::Constant* new_object_descriptor(const llvm::LoadInst& load,
  llvm::function_ref<const llvm::DominatorTree&()> dominators);

// Folds each comparison for which is_tag_test_of_object is true, and removes
// the code for tagged numbers behind it. Also replaces each load for which
// new_object_descriptor finds the descriptor, so that a match on the object
// folds. A call that depends on such a test or load then has a known target.
// These tests and loads are left when the inliner copies a method that takes
// either an object or a number, or objects of several types, into a caller that
// passes a global or a new object.
//
// The call can then be inlined, and the function can become too large for LLVM
// to inline into a caller that needs that. So this must run after LLVM's
// inliner.
class FoldTagTests : public llvm::PassInfoMixin<FoldTagTests>
{
public:
  llvm::PreservedAnalyses run(llvm::Function &function,
    llvm::FunctionAnalysisManager &analyses);
};

} // namespace pony

#endif
