#ifndef PONY_COMMON_LTO_ATTRIBUTES_H
#define PONY_COMMON_LTO_ATTRIBUTES_H

// The names of the LLVM function attributes that codegen sets and libponylto's
// passes read. Each name is a string literal, so C code can take its length
// with sizeof, and code that builds IR text can splice it in.

// Marks a function that never recurses, even after inlining. The comment on
// genfun_mark_never_recurses in src/libponyc/codegen/genfun.h gives the
// condition.
#define PONY_ATTR_NEVER_RECURSES "pony.never_recurses"

// Marks a gc_finish_roots: the function that finishes a collection. The
// comment on isGcFinishRoots in src/libponylto/gc_calls.h and the comment above
// ponyint_gc_finish in src/libponyrt/gc/marklocal.c give the contract.
#define PONY_ATTR_GC_FINISH_ROOTS "pony.gc.finish_roots"

// Marks a function that NoAllocCheck checks, unless it has PONY_ATTR_NEEDS_FFI:
// one that the Pony source annotates with \noalloc\, or a method of
// DoNotOptimise. On a call, it says that NoAllocCheck can skip the call: each
// function that the call can run can't allocate, only traps, has
// PONY_ATTR_NEEDS_FFI, or has this attribute too.
#define PONY_ATTR_NOALLOC "pony.noalloc"

// Marks a method that evaluates default arguments and calls the method that
// they are for. It only selects the text of NoAllocCheck's error.
#define PONY_ATTR_FILLS_DEFAULTS "pony.fills_defaults"

// Marks a method that only a program with the FFI can run, such as the one that
// a primitive has for a ref receiver. NoAllocCheck skips it, and each call to
// it. The function also has noinline, so that its code can't get into a
// function that NoAllocCheck checks.
#define PONY_ATTR_NEEDS_FFI "pony.needs_ffi"

// Marks a collecting copy or collecting dispatch (including cross-package
// declarations). Its trailing parameter is the caller's GC frame pointer.
#define PONY_ATTR_GC_COLLECTING "pony.gc.collecting"

// Marks a non-collecting function proved allocation-free across all per-package
// modules before ThinLTO, without reaching any unredirected collecting call.
// Set on exact definitions that are local or uniquely defined across modules,
// and copied onto matching-type, non-interposable, non-noipa cross-module
// declarations. Read only on non-interposable, non-noipa declarations.
#define PONY_ATTR_GC_ALLOC_FREE "pony.gc.alloc_free"

// Marks a PONY_ATTR_GC_COLLECTING function proved unable to start a collection
// across all per-package modules before ThinLTO. Set on exact definitions that
// are local or uniquely defined across modules, and copied onto matching-type,
// non-interposable, non-noipa cross-module declarations. Read only on
// non-interposable, non-noipa declarations without call-site
// PONY_ATTR_GC_NEEDS_POLL.
#define PONY_ATTR_GC_COLLECT_FREE "pony.gc.collect_free"

// Call-site attribute. Marks a GC frame record call: the non-side-effecting
// identity inline asm that caller_frame (src/libponyc/codegen/gengc.c) wraps a
// GC frame pointer in. A call-site attribute rather than metadata because LLVM
// strips unknown metadata when SimplifyCFG hoists identical calls.
#define PONY_ATTR_GC_RECORD "pony.gc.record"

// Marks a call to a recursive collecting copy, or to a dispatch that calls at
// least one, whose caller doesn't poll after the call, because the copy or the
// dispatch does. GC call redirection (src/common/gc_call_redirect.h) must not
// send a marked call to the ordinary method, which doesn't poll.
//
// Every recursive collecting copy also carries the attribute on the function
// itself so codegen can mark calls inside a collecting dispatch without
// re-scanning for recursion.
#define PONY_ATTR_GC_NEEDS_POLL "pony.gc.needs_poll"

// Marks a call from a collecting copy to itself, to another copy in the same
// recursive cycle, or to a dispatch that can call one. In that dispatch, it
// marks the calls to recursive copies. The call has to become a loop or a jump,
// so that the recursion doesn't overflow the stack. HeapToStack leaves an object
// on the heap if a marked call gets its address, and AlignStackObjects keeps
// the others from stopping the jump.
#define PONY_ATTR_GC_JUMP "pony.gc.jump"

// Marks a \noalloc\ function that KeepNoAllocCalls made noinline until LTO has
// optimized it. The value is the name of the attribute that the function had
// instead, or empty.
#define PONY_ATTR_HELD_INLINE "pony.held_inline"

// Marks a call through a vtable that codegen didn't give PONY_ATTR_NOALLOC.
// The value is the name of the method that it calls. The tables with that name
// in their PONY_MD_VIRTUAL_TARGETS list the non-\noalloc\ functions that the
// call can run and that NoAllocCheck has to look into. A function that isn't
// in a table only traps, has PONY_ATTR_NEEDS_FFI, or has PONY_ATTR_NOALLOC.
#define PONY_ATTR_VIRTUAL_CALL "pony.virtual_call"

// Temporary call-site attribute set in multi-module ThinLTO builds on
// PONY_ATTR_NOALLOC virtual calls that can run a PONY_ATTR_NOALLOC target. The
// value is the method's full name matching a PONY_MD_NOALLOC_VIRTUAL_TARGETS
// table. prepare_noalloc_modules removes this attribute before writing bitcode.
#define PONY_ATTR_NOALLOC_VIRTUAL_CALL "pony.noalloc_virtual_call"

// Marks a call through a vtable that can run a function with PONY_ATTR_NOALLOC.
// PONY_MD_VIRTUAL_TARGETS tables omit those targets; in multi-module ThinLTO
// builds, PONY_MD_NOALLOC_VIRTUAL_TARGETS tables list them for summary import.
#define PONY_ATTR_CAN_RUN_NOALLOC "pony.can_run_noalloc"

// In a ThinLTO link, a call that a \noalloc\ function could reach before LTO
// has this attribute or PONY_ATTR_NOALLOC in place of PONY_ATTR_VIRTUAL_CALL.
// The value is the same name, and PONY_MD_CALL_TARGETS lists the functions. LTO
// checks each module by itself, so NoAllocCheck can't look into them. It
// records the call, and noalloc_errors in src/libponylto/noalloc_records.h
// looks at the records after the link.
#define PONY_ATTR_RECORDED_CALL "pony.recorded_call"

// Marks a function that a call with PONY_ATTR_RECORDED_CALL could run before
// LTO. The value is the function's symbol in PONY_MD_CALL_TARGETS. NoAllocCheck
// checks the function in the module that defines it, because every other module
// only has a copy, which can lose an allocation that the function keeps.
#define PONY_ATTR_VIRTUAL_TARGET "pony.virtual_target"

// Marks a function that ponyc generated. LTO can also see the definitions of C
// functions, from the runtime or from a C library that is built for LTO.
#define PONY_ATTR_GENERATED "pony.generated"

// Marks a non-user-\noinline\ PONY_ATTR_VIRTUAL_TARGET (local or imported) on
// the way to a kept \noalloc\ call. KeepNoAllocCalls holds the target with
// noinline, noduplicate, and noipa so LTO does not inline, specialize, or run
// IPO across it at unchecked call sites. During CGSCC optimization,
// InlineHeldCheckedTargets can still inline it into local \noalloc\ functions,
// PONY_MD_NOALLOC_VERSION copies, PONY_ATTR_HELD_CHECKED targets, and
// PONY_ATTR_CHECKED_ONLY copies. The value records pre-existing alwaysinline
// ('a'), noduplicate ('d'), and noipa ('i') attributes. ResolveCheckedCalls
// removes it.
#define PONY_ATTR_HELD_CHECKED "pony.held_checked"

// Marks a local PONY_ATTR_VIRTUAL_TARGET whose PONY_ATTR_HELD_CHECKED hold was
// released by ResolveCheckedCalls while Attribute::NoIPA stays active until
// NoAllocCheck settles its PONY_MD_NOALLOC_UNCHECKED snapshot. The value is
// "noipa" if the function carried noipa before KeepNoAllocCalls, or empty.
#define PONY_ATTR_HELD_NOIPA "pony.held_noipa"

// Marks an internal function reachable only from checked code (helper copies
// for checked callers and checked copies of imported \noalloc\ or virtual
// targets). InlineHeldCheckedTargets may inline PONY_ATTR_HELD_CHECKED targets
// into it. ResolveCheckedCalls removes it.
#define PONY_ATTR_CHECKED_ONLY "pony.checked_only"

// Call-site attribute placed alongside noinline by KeepNoAllocCalls on calls
// in checked functions when no argument can hold a locally allocated object
// and the call can run a non-noinline \noalloc\ function reaching an
// allocating or recorded-call virtual target. InlineHeldCheckedTargets
// releases and inlines a marked call when it passes a local heap allocation.
// It also releases and inlines a marked call to an inlineable callee that
// forwards a parameter when inline budget, devirtualization hop limits, and
// inline history allow it, no inlined heap allocation combines with a marked
// call skipped after a recorded call (after a recorded call, marked direct
// calls still qualifying for the hold, marked recorded calls resolved to
// \noalloc\ targets, and marked PONY_ATTR_NOALLOC indirect calls are skipped),
// and every reachable recorded call, indirect call that can run a
// \noalloc\ function, and non-skipped marked call resolves to a generated
// non-PONY_ATTR_NEEDS_FFI target (an inlineable definition for non-skipped
// marked calls). InlineHeldCheckedTargets strips both attributes from a marked
// direct call when the callee no longer qualifies for the hold — user-noinline,
// PONY_ATTR_HELD_CHECKED, or a non-\noalloc\ callee outside direct
// PONY_ATTR_NOALLOC calls without PONY_ATTR_CAN_RUN_NOALLOC that is a
// PONY_ATTR_VIRTUAL_TARGET or not a \noalloc\ wrapper — or when the callee is
// inlineable and reaches no calls NoAllocCheck records or rejects and no
// indirect calls that can run a \noalloc\ function. After stripping, it
// inlines the call when non-recursive, type-matching, and within the inline
// budget and history if the callee is a defined PONY_ATTR_HELD_CHECKED target
// or a non-noinline generated definition except PONY_ATTR_NEEDS_FFI.
// ResolveCheckedCalls strips both attributes from remaining marked direct
// calls when the callee no longer qualifies for the hold or is a
// \noalloc\ function with a checked copy exposing no calls NoAllocCheck
// records or rejects, then removes any remaining
// PONY_ATTR_TARGET_REACH_NOINLINE marker.
#define PONY_ATTR_TARGET_REACH_NOINLINE "pony.target_reach_noinline"

#endif
