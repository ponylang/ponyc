#ifndef CODEGEN_GENSPLIT_H
#define CODEGEN_GENSPLIT_H

#include <platform.h>
#include "codegen.h"

PONY_EXTERN_C_BEGIN

bool split_and_emit_bitcode(compile_t* c, const char*** out_files,
  size_t* out_count);

void cleanup_bc_files(const char** files, size_t count);

// Names every unnamed global value with local linkage in the module of the
// index-th Pony module, keeping its linkage. ThinLTO's renameModuleForThinLTO
// crashes on an unnamed one, and AddressSanitizer's instrumentation of the
// runtime bitcode adds unnamed private aliases.
void gensplit_name_local_values(LLVMModuleRef module, size_t index);

// Prepares per-package modules before release ThinLTO bitcode emission.
// Across all modules, redirects calls from collecting copies to their ordinary
// methods when the ordinary method cannot allocate or the collecting copy
// cannot start a collection, and cleans up dead GC frames. Also adds
// PONY_ATTR_GC_ALLOC_FREE and PONY_ATTR_GC_COLLECT_FREE to eligible
// definitions and cross-module declarations (see src/common/lto_attributes.h).
void gensplit_prepare_gc_modules(LLVMModuleRef* modules, size_t count);

PONY_EXTERN_C_END

#endif
