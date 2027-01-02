#ifndef LIBPONYLTO_FOLD_TAG_TESTS_H
#define LIBPONYLTO_FOLD_TAG_TESTS_H

#include <llvm/ADT/APInt.h>
#include <llvm/ADT/STLFunctionalExtras.h>
#include <llvm/ADT/SmallVector.h>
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
// embedded object. The address can also come from a phi, a select or a freeze
// of such addresses. Such a comparison is always false. LLVM can't fold it,
// because nothing in the IR says that the bit is never set in an address.
// Returns false for an address with too many possible origins.
bool is_tag_test_of_object(llvm::CmpInst::Predicate predicate,
  const llvm::Value* lhs, const llvm::Value* rhs, const llvm::DataLayout& DL);

// One of the values that an address can have: an address in a new object or a
// global, or a tagged number.
struct ObjectOrigin
{
  const llvm::Value* base;
  llvm::APInt offset;
  // Where the address gets this value, such as an input of a phi.
  const llvm::Use* use;
  bool is_number;
};

// Finds every value that `root`, a join, can have. A join is a phi, a select or
// a freeze. Returns false if one of them isn't known or if there are more than
// `max_origins`.
bool origins_of_join(const llvm::Instruction& root, unsigned max_origins,
  llvm::SmallVectorImpl<ObjectOrigin>& origins);

// Makes a copy of `root`, a join for which origins_of_join finds every value,
// that has poison instead of each object. Code that only runs if `root` is a
// tagged number can use the copy.
llvm::Value* numbers_of_join(llvm::Instruction& root);

// The descriptor that is stored at this offset from the address, or nullptr if
// it isn't known or if the address is a tagged number.
llvm::Constant* descriptor_of_origin(const ObjectOrigin& origin,
  const llvm::APInt& offset, const llvm::DataLayout& DL,
  llvm::function_ref<const llvm::DominatorTree&()> dominators);

// The value of this instruction, if it loads an object's descriptor or computes
// something from one and from constants, and the value is the same for every
// object that the address can belong to. Each of them has to be a constant
// global or an object that the same function makes, or an object embedded in
// one. An address can also be a tagged number. Those are ignored, because
// codegen tests the tag before it loads a descriptor. Returns nullptr if the
// value isn't known, or if it would take too many steps to find.
//
// A match compares the descriptor with that of a class, or tests a bit that the
// descriptor has for each trait. The result can be the same for objects with
// different descriptors, and then that case of the match always runs or never
// does. LLVM often can't find the descriptor itself: some of its passes don't
// take a value from a volatile store in another block, and others stop at a phi
// or at a call that could write to the object. Calls `dominators` only if it
// needs the tree.
llvm::Constant* value_from_descriptors(const llvm::Instruction& inst,
  llvm::function_ref<const llvm::DominatorTree&()> dominators);

// Transforms only functions that ponyc generated (`PONY_ATTR_GENERATED`).
// Folds each comparison for which is_tag_test_of_object is true, and removes
// the code for tagged numbers behind it. Also replaces each load, comparison
// and truncation to one bit for which value_from_descriptors finds the value,
// so that a match on the object folds. A call that depends on one of these then
// has a known target. They are left when the inliner copies a method that takes
// either an object or a number, or objects of several types, into a caller that
// passes a global or a new object.
//
// If an address is a phi, a select or a freeze, a test can have a different
// result for each object, but the same result every time it runs.
// fold_joined_tests finds that, and takes the objects out of what a conversion
// to an integer reads if only a tagged number can get to it. The pass also
// replaces a load of a pointer field of such an address, if each object is new
// and only ever has one value in the field. If one store through the same
// address sets the field, it can remove that store too. A pointer select can
// also have an arm that is an inttoptr of an integer select on the same,
// negated or inverted condition; the pass replaces that arm with an inttoptr of
// the selected integer constant or with the pointer operand of a ptrtoint.
// Whenever the pass unwraps a ptrtoint (stored as an integer in a descriptor or
// pointer field, or inside a correlated inttoptr select arm), the pointer must
// be a heap allocation, a static alloca of fixed non-zero size without lifetime
// markers, or a global of fixed non-zero size that is neither extern_weak nor
// an absolute symbol. When the pass changes a function, it also removes dead
// instructions, including dead phi cycles that still use a ptrtoint of a new
// object.
//
// A call that gets a known target can be inlined, and its function can become
// too large for LLVM to inline into a caller that needs that. A function that
// gets smaller can now be inlined, and then its caller can become too large. So
// this must run when LLVM is done inlining. In ThinLTO, that is only after the
// last CGSCC pass, where ResolveCheckedCalls runs it.
class FoldTagTests : public llvm::PassInfoMixin<FoldTagTests>
{
public:
  llvm::PreservedAnalyses run(llvm::Function &function,
    llvm::FunctionAnalysisManager &analyses);
};

} // namespace pony

#endif
