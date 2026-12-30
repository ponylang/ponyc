#ifndef CODEGEN_GENFUN_H
#define CODEGEN_GENFUN_H

#include <platform.h>
#include "codegen.h"
#include "gentype.h"

PONY_EXTERN_C_BEGIN

// Where a method is in the search for the recursive cycles that determine
// which methods get a collecting copy.
typedef enum
{
  GC_UNVISITED,
  GC_ON_STACK,
  GC_RESOLVED
} gc_search_state_t;

typedef enum
{
  VIRTUAL_CALL_UNCHECKED = 0,
  // NoAllocCheck has nothing to look into for this call.
  VIRTUAL_CALL_NOALLOC,
  // NoAllocCheck looks into the functions that the call can run.
  VIRTUAL_CALL_LISTED
} virtual_call_kind_t;

typedef struct compile_method_t
{
  compile_opaque_free_fn free_fn;

  LLVMTypeRef func_type;
  LLVMTypeRef msg_type;
  LLVMValueRef func;
  LLVMValueRef func_handler;
  LLVMValueRef gc_func;
  struct compile_method_t* gc_next;
  reach_type_t* gc_owner;
  reach_method_t* gc_method;
  reach_method_t* forward_target;
  // The first method of this one's cycle that the search found. It's the same
  // for two methods only if they can call each other, directly or not.
  struct compile_method_t* gc_cycle;
  LLVMMetadataRef di_method;
  LLVMMetadataRef di_file;

  virtual_call_kind_t virtual_call_kind;
  // Whether a call through the vtable can run a \noalloc\ function. Set
  // together with virtual_call_kind.
  bool can_run_noalloc;
  gc_search_state_t gc_state;
  uint32_t gc_index;
  uint32_t gc_lowlink;

  bool is_partial;
  // True when func only traps.
  bool traps_only;
  bool gc_base_checked;
  bool gc_base_eligible;
  bool gc_self_call;
  // Set during the search: a call from this method reaches a method outside
  // its strongly connected component that gets a collecting copy.
  bool gc_calls_copy;
  // Valid once gc_state is GC_RESOLVED.
  bool gc_copy;
  bool gc_recursive;
} compile_method_t;

// The collecting copy for m, or for its head instantiation if m is a
// subordinate.
LLVMValueRef genfun_gc_target(compile_t* c, reach_type_t* t, reach_method_t* m);

// True if m returns `None`. Its collecting copy then returns nothing, so that a
// call at its end can be a jump: a call whose result isn't used, followed by a
// return of `None`, can't be one. The caller of the copy uses `None` instead.
bool genfun_gc_returns_nothing(reach_method_t* m);
bool genfun_gc_bodies(compile_t* c);

void genfun_param_attrs(compile_t* c, reach_type_t* t, reach_method_t* m,
  LLVMValueRef fun);

// Marks `fun` with the pony.never_recurses attribute. Call it only for a
// function that, with every function it can be inlined into, is in no call
// cycle.
void genfun_mark_never_recurses(compile_t* c, LLVMValueRef fun);

void genfun_allocate_compile_methods(compile_t* c, reach_type_t* t);

bool genfun_method_sigs(compile_t* c, reach_type_t* t);

bool genfun_method_bodies(compile_t* c, reach_type_t* t);

void genfun_primitive_calls(compile_t* c);

bool genfun_last_inst_is_terminator(compile_t* c);

LLVMValueRef
genfun_build_ret(compile_t* c, LLVMValueRef v);

LLVMValueRef
genfun_build_ret_void(compile_t* c);

PONY_EXTERN_C_END

#endif
