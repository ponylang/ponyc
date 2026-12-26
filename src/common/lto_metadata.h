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
// src/libponyc/codegen/gencall.c builds. The first operand is the name that
// calls with PONY_ATTR_VIRTUAL_CALL have. The others are the names of the
// functions in the table, because LLVM can replace a function with an equal one
// that has another name. Several modules can have a table with the same name.
#define PONY_MD_VIRTUAL_TARGETS "pony.virtual.targets"

// Call metadata. Marks a constructor call whose receiver the call site
// created.
#define PONY_MD_NEWCALL "pony.newcall"

// Module flag. Set on a release build.
#define PONY_MODULE_FLAG_MIDBEHAVIOR_GC "pony.midbehavior.gc"

#endif
