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

PONY_EXTERN_C_END

#endif
