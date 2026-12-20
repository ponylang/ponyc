#ifndef CODEGEN_GENTYPE_H
#define CODEGEN_GENTYPE_H

#include <platform.h>
#include "codegen.h"

PONY_EXTERN_C_BEGIN

typedef struct compile_type_t
{
  compile_opaque_free_fn free_fn;

  // The size of an allocated object of the type, which is also its
  // descriptor's size (see alloc_size_of in gentype.c).
  size_t alloc_size;
  size_t module_index;

  LLVMTypeRef structure;
  LLVMTypeRef structure_ptr;
  LLVMTypeRef primitive;
  LLVMTypeRef use_type;
  LLVMTypeRef mem_type;

  LLVMTypeRef desc_type;
  LLVMValueRef desc;
  LLVMValueRef instance;
  LLVMValueRef trace_fn;
  LLVMValueRef final_fn;
  LLVMValueRef dispatch_fn;
  LLVMValueRef dispatch_switch;
  LLVMValueRef get_behavior_name_fn;
  LLVMValueRef get_behavior_name_switch;

  LLVMMetadataRef di_file;
  LLVMMetadataRef di_type;
  LLVMMetadataRef di_type_embed;

  // The descriptor flags of embedflags.h, set before any trace is generated.
  uint8_t embed_flags;
} compile_type_t;

bool gentypes(compile_t* c);

// The index in t's LLVM structure of t's field at index: every type but a
// struct has its descriptor first, and an actor also has a pad. A boxed tuple's
// structure is its descriptor and then the unboxed tuple (c_t->primitive), so
// for a tuple, index 0 gives the unboxed tuple.
uint32_t gentype_field_index(reach_type_t* t, uint32_t index);

// The address of an embedded field of t in object: object's address plus the
// field's offset, as in C.
LLVMValueRef gentype_embed_ptr(compile_t* c, reach_type_t* t,
  LLVMValueRef object, uint32_t index);

// For a struct that starts with an embedded field with a non-zero size, the
// type of that field, which shares the struct's address. NULL otherwise.
reach_type_t* gentype_first_embed(compile_t* c, reach_type_t* t);

PONY_EXTERN_C_END

#endif
