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

// Marks a function that the Pony source annotates with \noalloc\. On a call, it
// says that no function the call can reach allocates.
#define PONY_ATTR_NOALLOC "pony.noalloc"

// Marks a function that ponyc generated. LTO can also see the definitions of C
// functions, from the runtime or from a C library that is built for LTO.
#define PONY_ATTR_GENERATED "pony.generated"

#endif
