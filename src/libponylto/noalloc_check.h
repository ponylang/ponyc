#ifndef LIBPONYLTO_NOALLOC_CHECK_H
#define LIBPONYLTO_NOALLOC_CHECK_H

#include <llvm/Analysis/CGSCCPassManager.h>
#include <llvm/Analysis/LazyCallGraph.h>
#include <llvm/IR/PassManager.h>
#include <memory>

namespace pony {

// Keeps the calls that NoAllocCheck looks for. If LTO can see the definition of
// a C function, such as a runtime function that allocates, it can inline it
// into a \noalloc\ method, and then the check can't tell what the method did.
// This pass runs before the inliner. It keeps calls to C functions from being
// inlined, but only in the Pony code that a \noalloc\ method can reach. For an
// indirect call, that is every method whose address is taken and whose
// parameters have the same representation as the arguments of the call. If
// codegen marked the call with PONY_ATTR_NOALLOC or PONY_ATTR_RECORDED_CALL,
// NoAllocCheck must start at the method (or the method is a generated wrapper
// whose direct calls are all to PONY_ATTR_NOALLOC functions). The pass also
// localizes imported non-\noalloc\ Pony functions reachable from functions with
// their own check, keeping their bodies for NoAllocCheck while keeping bare
// method address uses on the original symbol and cloning an internal copy for
// direct and uninlined checked calls. It keeps LTO from inlining a
// \noalloc\ function where nothing checks the result, if it is from another
// module or can run a call with PONY_ATTR_RECORDED_CALL. Inside checked
// functions, it also marks with noinline and PONY_ATTR_TARGET_REACH_NOINLINE
// any call that has no local-allocation argument and can run a non-noinline
// \noalloc\ function reaching an allocating or recorded-call virtual target.
//
// For virtual targets on the way to those kept \noalloc\ calls, the pass
// isolates unchecked callers from checked callers: non-user-noinline targets
// are held with PONY_ATTR_HELD_CHECKED for InlineHeldCheckedTargets while
// unchecked callers use internal copies, and user-noinline targets get
// PONY_MD_NOALLOC_VERSION (local) or detached bodies with
// PONY_MD_NOALLOC_CHECKED_COPY clones (imported). When allocating code is
// reachable, inspectable imported \noalloc\ functions with pointer-containing
// parameters also get PONY_MD_NOALLOC_CHECKED_COPY clones for exact-definition
// HeapToStack analysis. See src/libponylto/README.md for the ThinLTO lifecycle
// details.
//
// With `hold`, it also makes the \noalloc\ functions of this module noinline if
// they can allocate before LTO optimizes them. ReleaseNoAllocFunctions ends
// that.
class KeepNoAllocCalls : public llvm::PassInfoMixin<KeepNoAllocCalls>
{
public:
  explicit KeepNoAllocCalls(bool hold = false) : hold(hold) {}

  llvm::PreservedAnalyses run(llvm::Module &M, llvm::ModuleAnalysisManager &);

private:
  bool hold;
};

// Inlines PONY_ATTR_HELD_CHECKED virtual targets into local
// \noalloc\ functions, PONY_MD_NOALLOC_VERSION copies, PONY_ATTR_HELD_CHECKED
// targets, and PONY_ATTR_CHECKED_ONLY copies during CGSCC optimization (before
// HeapToStack, and before EliminateAvailableExternallyPass drops imported
// bodies and descriptor globals). Also releases and inlines
// PONY_ATTR_TARGET_REACH_NOINLINE calls that pass a local heap allocation, or
// that forward a parameter when reachable targets in the callee resolve. Strips
// PONY_ATTR_TARGET_REACH_NOINLINE and call-site noinline from marked direct
// calls whose callee no longer qualifies for the hold or reaches no calls
// NoAllocCheck records or rejects and no indirect calls that can run a
// \noalloc\ function, and inlines those stripped calls when the callee is
// inlineable under the rules in PONY_ATTR_TARGET_REACH_NOINLINE
// (lto_attributes.h).
//
// The rules above are the first stage. The second stage is a separate run of
// the pass right after HeapToStack. It only changes user-noinline functions,
// because LLVM may stop inlining any other function if it grows. There it
// applies the rules above, and it also evaluates comparisons, branches and
// arithmetic on constants, and loads of the descriptors of new objects and
// constant globals. If an address can belong to several objects, it evaluates a
// test of their descriptors if the result is the same for all of them:
// - It releases and inlines a marked call that forwards a parameter, if the
//   reachable targets in the callee then resolve. It keeps the hold if that
//   could add a new object that HeapToStack has to leave on the heap. It leaves
//   any marked call alone if the first stage can go past the held call when it
//   analyzes a caller, unless the call can keep a new object on the heap.
// - It makes an indirect call direct if its target is then known. It does this
//   only for calls in code inlined from a call that this stage released, and
//   for calls that can be the reason that HeapToStack left a new object on the
//   heap.
// - From the same two groups, it inlines calls to PONY_ATTR_HELD_CHECKED
//   targets and calls that it stripped. It also inlines any other direct call
//   from these groups if that makes an indirect call in the callee direct,
//   unless the call or the callee is noinline.
// If it changes a user-noinline function, it runs HeapToStack again on the SCC.
// Like the first run, that can also change the other functions in the SCC.
//
// When the first stage analyzes a caller of a function in which the second
// stage released a call, it treats that call as still held. The analysis stops
// at the function, because it normally can't go past such a call. But if it
// followed a recorded call to reach the function, it skips held calls, and so
// it skips the code inlined from the released call.
// Otherwise the first stage could release fewer calls in the caller, or more,
// which can make the caller too large for LLVM to inline.
class InlineHeldCheckedTargets :
  public llvm::PassInfoMixin<InlineHeldCheckedTargets>
{
public:
  enum class Stage
  {
    First,
    Second
  };

  explicit InlineHeldCheckedTargets(Stage stage);
  ~InlineHeldCheckedTargets();
  InlineHeldCheckedTargets(InlineHeldCheckedTargets&&) noexcept;
  InlineHeldCheckedTargets& operator=(InlineHeldCheckedTargets&&) noexcept;

  llvm::PreservedAnalyses run(llvm::LazyCallGraph::SCC &C,
    llvm::CGSCCAnalysisManager &AM, llvm::LazyCallGraph &CG,
    llvm::CGSCCUpdateResult &UR);

private:
  class CheckedCopyLookup;
  Stage stage;
  std::unique_ptr<CheckedCopyLookup> copy_lookup;
};

// Puts back the constants that KeepImportedConstants kept and runs
// FoldTagTests, which has to wait until LLVM is done inlining. Then runs
// HeapToStack again on each function that ponyc generated, because FoldTagTests
// or an LLVM pass can have removed what kept an object. Strips remaining
// PONY_ATTR_TARGET_REACH_NOINLINE and call-site noinline attributes from marked
// direct calls under the rules in PONY_ATTR_TARGET_REACH_NOINLINE
// (lto_attributes.h). Redirects uninlined direct calls in checked code onto
// exact internal copies (PONY_MD_NOALLOC_CHECKED_COPY or
// PONY_MD_NOALLOC_VERSION), skipping \noalloc\ copies that expose calls
// NoAllocCheck records or rejects. If it redirected a call or left unredirected
// direct calls to inspectable imported \noalloc\ functions (non-interposable,
// non-noipa, non-PONY_ATTR_NEEDS_FFI Pony functions), runs HeapToStack once
// more, inspecting their PONY_MD_NOALLOC_CHECKED_COPY copies without
// redirecting calls onto them. Then removes temporary ThinLTO checked-copy
// attributes and metadata.
class ResolveCheckedCalls : public llvm::PassInfoMixin<ResolveCheckedCalls>
{
public:
  llvm::PreservedAnalyses run(llvm::Module &M,
    llvm::ModuleAnalysisManager &MAM);
};

// Lets LTO inline the functions that KeepNoAllocCalls held. It runs after
// HeapToStack, in the same CGSCC extension point, so the inliner copies what
// NoAllocCheck looks at.
class ReleaseNoAllocFunctions :
  public llvm::PassInfoMixin<ReleaseNoAllocFunctions>
{
public:
  llvm::PreservedAnalyses run(llvm::LazyCallGraph::SCC &C,
    llvm::CGSCCAnalysisManager &, llvm::LazyCallGraph &,
    llvm::CGSCCUpdateResult &);
};

// Checks the \noalloc\ functions. In a module with PONY_MD_CALL_TARGETS, it
// adds a NoAllocRecord instead of reporting errors. It first settles any local
// targets with PONY_MD_NOALLOC_UNCHECKED snapshots and any
// PONY_MD_NOALLOC_VERSION versions that KeepNoAllocCalls or ResolveCheckedCalls
// created.
class NoAllocCheck : public llvm::PassInfoMixin<NoAllocCheck>
{
public:
  llvm::PreservedAnalyses run(llvm::Module &M, llvm::ModuleAnalysisManager &);
};

} // namespace pony

#endif
