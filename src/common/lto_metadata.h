#ifndef PONY_COMMON_LTO_METADATA_H
#define PONY_COMMON_LTO_METADATA_H

// The names of the LLVM metadata kinds and the module flag that codegen sets
// and libponylto's passes read. Each name is a string literal, so C code can
// take its length with sizeof, and code that builds IR text can splice it in.

// Function metadata. Marks a function that codegen_addfun in
// src/libponyc/codegen/codegen.c creates with pony_abi set, and a wrapper that
// codegen_c_callback creates.
#define PONY_MD_ABI "pony.abi"

// Call metadata. Marks a borrow. The comment on isGcRootBorrow in
// src/libponylto/gc_calls.h says what a borrow is.
#define PONY_MD_GC_BORROW "pony.gc.borrow"

// Call metadata. The frame layout of a call that gengc_call in
// src/libponyc/codegen/gengc.c makes.
#define PONY_MD_GC_FRAME "pony.gc.frame"

// Global variable metadata. Marks the table that keep_gc_entry_pairs in
// src/libponyc/codegen/genopt.cc builds.
#define PONY_MD_GC_PAIRS "pony.gc.pairs"

// Global variable metadata. Marks the table that prepare_noalloc_check in
// src/libponyc/codegen/genopt.cc builds.
#define PONY_MD_NOALLOC_METHODS "pony.noalloc.methods"

// Global variable metadata. Marks a table that mark_virtual_call in
// src/libponyc/codegen/gencall.c builds for non-\noalloc\ targets. The first
// operand is the name that calls with PONY_ATTR_VIRTUAL_CALL have. The others
// are the names of the functions in the table, because LLVM can replace a
// function with an equal one that has another name. Several modules can have a
// table with the same name.
#define PONY_MD_VIRTUAL_TARGETS "pony.virtual.targets"

// Global variable metadata. Marks a ThinLTO-only table that mark_virtual_call
// in src/libponyc/codegen/gencall.c builds for \noalloc\ concrete targets,
// using the same operand layout as PONY_MD_VIRTUAL_TARGETS. keep_target_names
// tracks its targets and prepare_noalloc_modules erases it before writing
// bitcode.
#define PONY_MD_NOALLOC_VIRTUAL_TARGETS "pony.noalloc.virtual.targets"

// Global variable metadata. Marks the table that keep_target_names in
// src/libponyc/codegen/genopt.cc builds for prepare_noalloc_modules in
// src/libponyc/codegen/gensplit.cc. The operands are the names that codegen
// gave the functions in the table.
#define PONY_MD_TARGET_NAMES "pony.target.names"

// Named metadata of a module. prepare_noalloc_modules in
// src/libponyc/codegen/gensplit.cc adds it to each module for a ThinLTO link,
// if the program has \noalloc\ methods. If a module has it, NoAllocCheck
// records what it finds there. Each operand has the value of a
// PONY_ATTR_RECORDED_CALL, and then, for each function that such a call could
// run before LTO, its symbol and the name from PONY_MD_VIRTUAL_TARGETS. These
// are strings, so they don't keep the functions in the program. A name can be
// there twice, with the original function and with an equal one that LLVM put
// into the vtables of its module.
#define PONY_MD_CALL_TARGETS "pony.call.targets"

// Function metadata. KeepNoAllocCalls or ResolveCheckedCalls
// (src/libponylto/noalloc_check.cc) puts it on a version that it makes of a
// function with PONY_ATTR_VIRTUAL_TARGET. The operand is that function.
// InlineHeldCheckedTargets reads it to inspect versioned target bodies, and
// NoAllocCheck decides which of the two virtual calls run.
#define PONY_MD_NOALLOC_VERSION "pony.noalloc.version"

// Function metadata. KeepNoAllocCalls puts it on an internal checked copy of an
// imported function so InlineHeldCheckedTargets can inspect detached target
// bodies and ResolveCheckedCalls can redirect uninlined direct calls from
// checked code onto an exact definition for HeapToStack. The operand is the
// original function. ResolveCheckedCalls removes it.
#define PONY_MD_NOALLOC_CHECKED_COPY "pony.noalloc.checked_copy"

// Function metadata. KeepNoAllocCalls puts it on an internal unchecked snapshot
// of a local PONY_ATTR_HELD_CHECKED virtual target. The operand is that target.
// NoAllocCheck keeps the checked target only if the unchecked body allocates
// or still has a recorded call and the checked target passes with no recorded
// calls; otherwise it reverts the target back to this snapshot.
#define PONY_MD_NOALLOC_UNCHECKED "pony.noalloc.unchecked"

// Function metadata. InlineHeldCheckedTargets puts it on a function in which
// its second stage released a call (see src/libponylto/noalloc_check.h). The
// first stage uses it to analyze the function's callers as if the call were
// still held. The operand is an i32, the number of instructions that the code
// inlined from such calls, and from the calls in that code, had when it was
// inlined. LLVM can delete some of them later. Up to that many
// instructions don't count against the limit of either stage's analysis. In the
// first stage, these are non-call instructions and calls with
// PONY_ATTR_SECOND_STAGE_CALL. In the second stage, they are only non-call
// instructions.
// ResolveCheckedCalls removes the metadata.
#define PONY_MD_SECOND_STAGE "pony.second_stage"

// Call metadata. The second stage of InlineHeldCheckedTargets puts it on each
// indirect call whose target it finds, if ponyc generated the target. The stage
// makes only some of these calls direct itself. LLVM can inline a direct call,
// and the function could then become too large to be inlined into a caller that
// needs that. The operand is the target.
// ResolveCheckedCalls runs after the inliner. It makes the call direct and
// removes the metadata. The target can't be found then, because LLVM has
// already dropped the contents of imported objects.
#define PONY_MD_KNOWN_TARGET "pony.known_target"

// Call metadata. Marks a constructor call whose receiver the call site
// created.
#define PONY_MD_NEWCALL "pony.newcall"

// Global variable metadata. Marks a type's descriptor. Codegen stores the
// descriptor's address in a new object only to set the object's descriptor. If
// a store puts the address in a new object or a stack slot, nothing may store a
// different value there later. libponylto replaces a load from there with the
// address.
#define PONY_MD_DESCRIPTOR "pony.descriptor"

// Module flag. Set on a release build.
#define PONY_MODULE_FLAG_MIDBEHAVIOR_GC "pony.midbehavior.gc"

#endif
