#ifndef LIBPONYLTO_FOLD_JOINED_TESTS_H
#define LIBPONYLTO_FOLD_JOINED_TESTS_H

#include <llvm/ADT/STLFunctionalExtras.h>

namespace llvm
{
  class DominatorTree;
  class Function;
}

namespace pony {

// A phi, a select or a freeze can be one of several objects or tagged numbers.
// For each of these in turn, follows the code behind it as if that were its
// value, and only looks at the blocks that this code then reaches. Replaces
// each value that is the same constant every time the code gets to it.
//
// For example, %o is an object with trait T or an object of class C, and a
// match tests for the trait first. The test for C only runs for the second
// object, so it is always true. No single test shows that: for the first
// object, it would be false.
//
// Also changes a conversion of the phi, select or freeze to an integer. If only
// a tagged number can get to it, it then reads a copy without the objects, so
// HeapToStack doesn't need a tag test that guards it.
//
// Skips a phi, a select or a freeze with more than 16 inputs, counting those of
// any others that it has as an input. Subtracts the number of instructions that
// it evaluates from `budget`, with each input of a phi, and stops folding when
// that is used up. Calls `dominators` only if it needs the tree. Returns
// whether it changed the function.
bool fold_joined_tests(llvm::Function& function,
  llvm::function_ref<const llvm::DominatorTree&()> dominators,
  unsigned& budget);

} // namespace pony

#endif
