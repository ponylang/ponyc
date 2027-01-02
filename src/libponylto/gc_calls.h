#ifndef LIBPONYLTO_GC_CALLS_H
#define LIBPONYLTO_GC_CALLS_H

#include <llvm/ADT/ArrayRef.h>
#include <llvm/IR/PassManager.h>
#include <llvm/IR/ValueHandle.h>

namespace llvm {
class CallBase;
class Function;
class Module;
class TargetLibraryInfo;
}

namespace pony {

// Whether `call` is a borrow: the empty inline asm call that codegen passes a
// root's address through (borrow_root in src/libponyc/codegen/gengc.c), marked
// with PONY_ATTR_GC_BORROW. A borrow returns its argument and hides the address
// from other passes.
bool isGcRootBorrow(const llvm::CallBase& call);

// Whether `call` is a GC frame record call: the non-side-effecting identity
// inline asm that add_frame_record (src/libponyc/codegen/gengc.c) wraps a GC
// frame pointer in, marked with PONY_ATTR_GC_RECORD.
bool isGcRecord(const llvm::CallBase& call);

// Erases dead GC frame records and related dead IR in `module`, starting from
// GC frame record calls (isGcRecord) and `seeds` (instructions or constants).
// Erases write-only allocas that do not escape, unused root borrows
// (isGcRootBorrow), trivially dead instructions, and unreferenced local
// constant globals or local functions reached from `seeds` or from erased
// instructions. Leaves optnone function bodies unchanged. Returns whether
// `module` changed.
bool cleanupDeadGcFrames(llvm::Module& module,
  llvm::ArrayRef<llvm::WeakTrackingVH> seeds = {});

// Whether `callee` is a gc_finish_roots, which a poll with roots calls to
// finish a collection. A call to a gc_finish_roots is a finishing call. A
// finishing call's first argument is the collection's context, and its other
// arguments are roots. A gc_finish_roots reads its roots only during the call.
bool isGcFinishRoots(const llvm::Function* callee);

// Whether a call to `callee` is an ending call: a call that ends a poll's
// collection. A poll with roots ends it with a finishing call, and a poll
// without roots calls ponyint_gc_finish directly (finish_with_roots in
// src/libponyc/codegen/gengc.c). A poll makes its ending call only when
// ponyint_gc_poll returns a context.
bool isGcCollectionEnd(const llvm::Function* callee);

// Whether `callee` is ponyint_gc_poll, the runtime function that a poll calls
// first. It returns a context when the poll collects.
bool isGcPoll(const llvm::Function* callee);

// Whether `callee` is a runtime function that allocates: an object on the
// actor's heap, a message or an actor.
bool isAllocationFunction(const llvm::Function* callee);

// Whether `callee` is ponyint_gc_begin_mark. A poll calls it directly once the
// inliner has replaced ponyint_gc_poll with its body.
bool isGcBeginMark(const llvm::Function* callee);

// Whether a call to `callee` can begin a poll's collection. The call returns
// the collection's context, or null when the poll doesn't collect.
bool beginsGcCollection(const llvm::Function* callee);

// Whether `call` passes the call rule, so it can't allocate from the actor's
// heap. The rule rejects a call to an allocation function (isAllocationFunction
// above), whatever its attributes say. It accepts any other call only when it
// is one of these.
//
// - One of a poll's or GC frame's own calls: an ending call, a borrow of a
//   root, a GC frame record call (isGcRecord), or the call that begins the
//   collection.
// - A call to an intrinsic.
// - A call to a function with the pony.noalloc attribute. The \noalloc\ check
//   fails the link when such a function can allocate. The function can still
//   change heap.next_gc: it can call pony_triggergc.
// - A direct call that only reads memory. A declaration's memory attributes
//   come from ponyc or from LLVM's knowledge of C library functions, and LLVM
//   infers the attributes of a function with a body from the calls and the
//   memory accesses in it. So this clause relies on ponyc never marking a
//   function that can allocate as read-only (codegen_set_runtime_attrs in
//   src/libponyc/codegen/codegen.c). A function that calls an allocation
//   function marked read-only could also look read-only. An indirect call
//   fails the rule whatever its attributes say, because its callee isn't
//   known. So does an inline asm call other than a borrow or a GC frame record
//   call, such as the one that DoNotOptimise emits.
// - A call to a C library function that TargetLibraryInfo knows and that is
//   available on the target, when the call accesses only its arguments' memory,
//   inaccessible memory and errno. A C library function can allocate on a Pony
//   heap only through a call back into Pony code. A function that calls back,
//   such as qsort, can access other memory, so the clause excludes it. The
//   memory that a call accesses comes from the call's memory attributes. LLVM
//   infers them for known library functions, and ponyc gives FFI declarations
//   none.
bool passesCallRule(const llvm::CallBase& call,
  const llvm::TargetLibraryInfo& library);

// Whether `inst` can make a collection due, as far as `inst` itself shows: it
// can raise heap.used or lower heap.next_gc. A poll collects only when
// heap.used is above heap.next_gc. A poll's own calls don't count: they can
// lower heap.next_gc, but only to a value computed from what the collection
// left. The body of a function that `inst` calls can show more.
//
// A store counts if it has a TBAA tag and doesn't write to a stack slot. Only
// plain stores in the runtime's C code write the two fields. clang gives a
// plain store to a size_t a TBAA tag, because src/libponyrt/CMakeLists.txt
// builds the runtime's bitcode with -fstrict-aliasing. ponyc gives its stores
// none. Any other instruction that writes memory and isn't a call counts too.
//
// A call counts if it fails the call rule. A call to a pony.noalloc function
// also counts if it can write memory: the function can call pony_triggergc,
// which sets heap.next_gc to request a collection. A call never counts if its
// callee has PONY_ATTR_GC_NEVER_DUE, or if ponyc proved the callee
// allocation-free in another package (PONY_ATTR_GC_ALLOC_FREE).
bool canMakeCollectionDue(const llvm::Instruction& inst,
  const llvm::TargetLibraryInfo& library);

// A collecting copy takes its ordinary method's parameters plus a trailing
// pointer to its parent's frame (built by genfun_gc_target in
// src/libponyc/codegen/genfun.c). It returns what the ordinary method returns,
// or nothing if that's `None`. OptimizeGcCalls and LowerGcMaps rely on this
// layout.
class OptimizeGcCalls
  : public llvm::PassInfoMixin<OptimizeGcCalls>
{
public:
  explicit OptimizeGcCalls(bool before_inlining = false)
    : early(before_inlining) {}
  llvm::PreservedAnalyses run(llvm::Module &M, llvm::ModuleAnalysisManager &);
private:
  bool early;
};

// Erases dead GC frame records and what only they use, in one function. A
// record is dead once the call that it was for is inlined, but LLVM can't erase
// its inline asm. The stores and the root borrows that stay with it keep LLVM's
// loop passes from improving a loop around the call. The last OptimizeGcCalls
// erases dead records in the whole module (cleanupDeadGcFrames), after those
// passes.
class RemoveDeadGcFrames : public llvm::PassInfoMixin<RemoveDeadGcFrames>
{
public:
  llvm::PreservedAnalyses run(llvm::Function& function,
    llvm::FunctionAnalysisManager& analyses);
};

class LowerGcMaps : public llvm::PassInfoMixin<LowerGcMaps>
{
public:
  llvm::PreservedAnalyses run(llvm::Module &M, llvm::ModuleAnalysisManager &);
};

} // namespace pony

#endif
