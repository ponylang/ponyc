#include "codegen.h"
#include "genmutate.h"
#include "gengc.h"
#include "pony_version.h"
#include "genexe.h"
#include "genprim.h"
#include "genname.h"
#include "gendesc.h"
#include "gencall.h"
#include "genopt.h"
#include "../ast/printbuf.h"
#include "../../common/lto_attributes.h"
#include "../../common/lto_metadata.h"
#include "../../common/runtime_names.h"
#include "gentype.h"
#include "../pass/scope.h"
#include "../pass/timing.h"
#include "../pkg/package.h"
#include "../reach/paint.h"
#include "../type/assemble.h"
#include "../ast/error.h"
#include "../type/lookup.h"
#include "../../libponyrt/actor/actor.h"
#include "../../libponyrt/mem/heap.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"

#include <platform.h>
#include <llvm-c/DebugInfo.h>
#include <llvm-c/Linker.h>
#include <llvm-c/Support.h>
#include <stdlib.h>
#include <string.h>

#define STR(x) STR2(x)
#define STR2(x) #x

struct compile_local_t
{
  const char* name;
  LLVMValueRef alloca;
  ast_t* decl;
  bool alive;
  bool no_lifetime_markers;
};

static size_t compile_local_hash(compile_local_t* p)
{
  return ponyint_hash_ptr(p->name);
}

static bool compile_local_cmp(compile_local_t* a, compile_local_t* b)
{
  return a->name == b->name;
}

static void compile_local_free(compile_local_t* p)
{
  POOL_FREE(compile_local_t, p);
}

DEFINE_HASHMAP(compile_locals, compile_locals_t, compile_local_t,
  compile_local_hash, compile_local_cmp, compile_local_free);

struct callback_entry_t
{
  LLVMValueRef method;
  bool returns_none;
  LLVMValueRef wrapper;
};

static size_t callback_hash(callback_entry_t* entry)
{
  return ponyint_hash_ptr(entry->method);
}

static bool callback_cmp(callback_entry_t* a, callback_entry_t* b)
{
  return (a->method == b->method) && (a->returns_none == b->returns_none);
}

static void callback_free(callback_entry_t* entry)
{
  POOL_FREE(callback_entry_t, entry);
}

DEFINE_HASHMAP(callback_map, callback_map_t, callback_entry_t, callback_hash,
  callback_cmp, callback_free);

static void fatal_error(const char* reason)
{
  printf("LLVM fatal error: %s\n", reason);
}

static compile_frame_t* push_frame(compile_t* c)
{
  compile_frame_t* frame = POOL_ALLOC(compile_frame_t);
  memset(frame, 0, sizeof(compile_frame_t));
  compile_locals_init(&frame->locals, 0);

  if(c->frame != NULL)
  {
    frame->prev = c->frame;
    frame->function = c->frame->function;
  }

  c->frame = frame;
  return frame;
}

static void pop_frame(compile_t* c)
{
  compile_frame_t* frame = c->frame;
  compile_locals_destroy(&frame->locals);
  gengc_free_frame(frame);

  c->frame = frame->prev;
  POOL_FREE(compile_frame_t, frame);
}

static LLVMTargetMachineRef make_machine(pass_opt_t* opt)
{
  LLVMTargetRef target;
  char* err;

  if(LLVMGetTargetFromTriple(opt->triple, &target, &err) != 0)
  {
    errorf(opt->check.errors, NULL, "couldn't create target: %s", err);
    LLVMDisposeMessage(err);
    return NULL;
  }

  LLVMTargetMachineRef machine = codegen_machine(target, opt);

  if(machine == NULL)
  {
    errorf(opt->check.errors, NULL, "couldn't create target machine");
    return NULL;
  }

  return machine;
}

// Attributes for runtime function declarations. Most of them state what the
// runtime guarantees but clang cannot infer from the C source.
//
// LLVMLinkModules2 replaces our declarations with bitcode definitions
// whose attributes come from clang; anything clang couldn't infer is
// lost.
//
// If a runtime function reads or writes memory outside the objects that its
// pointer arguments point to, such as memory reached through a pointer that it
// loads from an argument, and other code in the module can access that
// memory, including the runtime after LTO, its memory attribute must allow
// reads and writes of LLVM's `other` location. For example, pony_alloc adds to
// the running actor's heap.used through ctx->current, and ponyint_gc_poll
// (gc/marklocal.c) reads heap.used. After LTO inlines the poll into a loop
// that calls pony_alloc, LLVM can move the read out of the loop if the
// attribute of pony_alloc leaves out the write. The actor then does not
// collect during the loop.
//
// The rule does not count the write that a failed assertion makes to stderr:
// the runtime function does not return after it, so no code in the module
// reads memory after that write.
//
// Never mark a function that can allocate as read-only. The call rule
// (passesCallRule in src/libponylto/gc_calls.h) rejects a call to an allocation
// function by its name, but it accepts a call to any other read-only function,
// and LLVM can infer that a function is read-only when it writes no memory and
// calls only read-only functions. So a loop that polls and calls a function
// that can allocate could get a copy without its poll (UnswitchPolledLoops) or
// lose its poll (RemoveCoveredPolls, RemoveIdlePolls), and then it never
// collects.
void codegen_set_runtime_attrs(compile_t* c)
{
  unsigned int ptr_size = target_is_ilp32(c->opt->triple) ? 4 : 8;

  // Function-level attributes.
  LLVM_DECLARE_ATTRIBUTEREF(nounwind_attr, nounwind, 0);
  LLVM_DECLARE_ATTRIBUTEREF(willreturn_attr, willreturn, 0);
  LLVM_DECLARE_ATTRIBUTEREF(inacc_or_arg_mem_attr, memory,
    LLVM_MEMORYEFFECTS_ARG(LLVM_MEMORYEFFECTS_READWRITE) |
    LLVM_MEMORYEFFECTS_INACCESSIBLEMEM(LLVM_MEMORYEFFECTS_READWRITE));
  LLVM_DECLARE_ATTRIBUTEREF(argmem_read_attr, memory,
    LLVM_MEMORYEFFECTS_ARG(LLVM_MEMORYEFFECTS_READ));
  LLVM_DECLARE_ATTRIBUTEREF(memory_readnone, memory, LLVM_MEMORYEFFECTS_NONE);

  // Parameter-level attributes.
  LLVM_DECLARE_ATTRIBUTEREF(readnone_attr, readnone, 0);
  LLVM_DECLARE_ATTRIBUTEREF(readonly_attr, readonly, 0);

  // Return-level attributes.
  LLVM_DECLARE_ATTRIBUTEREF(noalias_attr, noalias, 0);
  LLVM_DECLARE_ATTRIBUTEREF(deref_actor_attr, dereferenceable,
    PONY_ACTOR_PAD_SIZE + ptr_size);
  // The alignment values must match what the runtime actually provides:
  // HEAP_MIN for heap allocations, POOL_MIN for pool allocations.
  // For heap allocations this is load-bearing for HeapToStack, which
  // derives the promoted alloca's alignment from this attribute.
  LLVM_DECLARE_ATTRIBUTEREF(align_heap_attr, align, HEAP_MIN);
  LLVM_DECLARE_ATTRIBUTEREF(align_pool_attr, align, POOL_MIN);
  LLVM_DECLARE_ATTRIBUTEREF(deref_or_null_alloc_attr, dereferenceable_or_null,
    HEAP_MIN);
  LLVM_DECLARE_ATTRIBUTEREF(deref_alloc_small_attr, dereferenceable, HEAP_MIN);
  LLVM_DECLARE_ATTRIBUTEREF(deref_alloc_large_attr, dereferenceable,
    HEAP_MAX << 1);

  LLVMValueRef fn;

  fn = LLVMGetNamedFunction(c->module, "pony_ctx");
  if(fn != NULL)
  {
    LLVMAddAttributeAtIndex(fn, LLVMAttributeFunctionIndex, nounwind_attr);
    LLVMAddAttributeAtIndex(fn, LLVMAttributeFunctionIndex, willreturn_attr);
    // pony_ctx reads a thread-local that the runtime sets when a thread
    // starts, so memory(none) is not true of its body. The attribute lets LLVM
    // merge or move the pony_ctx calls in a function. Merging or moving them
    // is safe because, on a thread, the thread-local does not change between
    // the runtime setting it and ponyint_unregister_thread clearing it, and
    // Pony code runs only between those two points. That's why
    // RuntimeMemoryAttributesCoverTheRuntimeCode
    // (test/libponyc/codegen_optimisation.cc) lets pony_ctx read it.
    LLVMAddAttributeAtIndex(fn, LLVMAttributeFunctionIndex, memory_readnone);
  }

  fn = LLVMGetNamedFunction(c->module, PONY_GC_ACTOR_NAME);
  if(fn != NULL)
  {
    LLVMAddAttributeAtIndex(fn, LLVMAttributeFunctionIndex, nounwind_attr);
    LLVMAddAttributeAtIndex(fn, LLVMAttributeFunctionIndex, willreturn_attr);
    // ponyint_gc_actor reads only ctx->current through its argument and writes
    // no memory.
    LLVMAddAttributeAtIndex(fn, LLVMAttributeFunctionIndex, argmem_read_attr);
  }

  fn = LLVMGetNamedFunction(c->module, PONY_GC_HAS_STACK_NAME);
  if(fn != NULL)
  {
    LLVMAddAttributeAtIndex(fn, LLVMAttributeFunctionIndex, nounwind_attr);
    LLVMAddAttributeAtIndex(fn, LLVMAttributeFunctionIndex, willreturn_attr);
    // ponyint_gc_has_stack reads only ctx->gc_stack_limit through its argument
    // and writes no memory.
    LLVMAddAttributeAtIndex(fn, LLVMAttributeFunctionIndex, argmem_read_attr);
  }

  fn = LLVMGetNamedFunction(c->module, "pony_create");
  if(fn != NULL)
  {
    LLVMAddAttributeAtIndex(fn, LLVMAttributeFunctionIndex, nounwind_attr);
    LLVMAddAttributeAtIndex(fn, LLVMAttributeReturnIndex, noalias_attr);
    LLVMAddAttributeAtIndex(fn, LLVMAttributeReturnIndex, deref_actor_attr);
    LLVMAddAttributeAtIndex(fn, LLVMAttributeReturnIndex, align_pool_attr);
  }

  fn = LLVMGetNamedFunction(c->module, "ponyint_destroy");
  if(fn != NULL)
  {
    LLVMAddAttributeAtIndex(fn, LLVMAttributeFunctionIndex, nounwind_attr);
  }

  fn = LLVMGetNamedFunction(c->module, "pony_sendv");
  if(fn != NULL)
  {
    LLVMAddAttributeAtIndex(fn, LLVMAttributeFunctionIndex, nounwind_attr);
  }

  fn = LLVMGetNamedFunction(c->module, "pony_sendv_single");
  if(fn != NULL)
  {
    LLVMAddAttributeAtIndex(fn, LLVMAttributeFunctionIndex, nounwind_attr);
  }

  fn = LLVMGetNamedFunction(c->module, "pony_alloc");
  if(fn != NULL)
  {
    LLVMAddAttributeAtIndex(fn, LLVMAttributeFunctionIndex, nounwind_attr);
    LLVMAddAttributeAtIndex(fn, LLVMAttributeReturnIndex, noalias_attr);
    LLVMAddAttributeAtIndex(fn, LLVMAttributeReturnIndex,
      deref_or_null_alloc_attr);
    LLVMAddAttributeAtIndex(fn, LLVMAttributeReturnIndex, align_heap_attr);
  }

  fn = LLVMGetNamedFunction(c->module, "pony_alloc_small");
  if(fn != NULL)
  {
    LLVMAddAttributeAtIndex(fn, LLVMAttributeFunctionIndex, nounwind_attr);
    LLVMAddAttributeAtIndex(fn, LLVMAttributeReturnIndex, noalias_attr);
    LLVMAddAttributeAtIndex(fn, LLVMAttributeReturnIndex,
      deref_alloc_small_attr);
    LLVMAddAttributeAtIndex(fn, LLVMAttributeReturnIndex, align_heap_attr);
  }

  fn = LLVMGetNamedFunction(c->module, "pony_alloc_large");
  if(fn != NULL)
  {
    LLVMAddAttributeAtIndex(fn, LLVMAttributeFunctionIndex, nounwind_attr);
    LLVMAddAttributeAtIndex(fn, LLVMAttributeReturnIndex, noalias_attr);
    LLVMAddAttributeAtIndex(fn, LLVMAttributeReturnIndex,
      deref_alloc_large_attr);
    LLVMAddAttributeAtIndex(fn, LLVMAttributeReturnIndex, align_heap_attr);
  }

  fn = LLVMGetNamedFunction(c->module, "pony_alloc_small_shared_start");
  if(fn != NULL)
  {
    LLVMAddAttributeAtIndex(fn, LLVMAttributeFunctionIndex, nounwind_attr);
    LLVMAddAttributeAtIndex(fn, LLVMAttributeReturnIndex, noalias_attr);
    LLVMAddAttributeAtIndex(fn, LLVMAttributeReturnIndex,
      deref_alloc_small_attr);
    LLVMAddAttributeAtIndex(fn, LLVMAttributeReturnIndex, align_heap_attr);
  }

  fn = LLVMGetNamedFunction(c->module, "pony_alloc_large_shared_start");
  if(fn != NULL)
  {
    LLVMAddAttributeAtIndex(fn, LLVMAttributeFunctionIndex, nounwind_attr);
    LLVMAddAttributeAtIndex(fn, LLVMAttributeReturnIndex, noalias_attr);
    LLVMAddAttributeAtIndex(fn, LLVMAttributeReturnIndex,
      deref_alloc_large_attr);
    LLVMAddAttributeAtIndex(fn, LLVMAttributeReturnIndex, align_heap_attr);
  }

  fn = LLVMGetNamedFunction(c->module, "pony_realloc");
  if(fn != NULL)
  {
    LLVMAddAttributeAtIndex(fn, LLVMAttributeFunctionIndex, nounwind_attr);
    LLVMAddAttributeAtIndex(fn, LLVMAttributeReturnIndex, noalias_attr);
    LLVMAddAttributeAtIndex(fn, LLVMAttributeReturnIndex,
      deref_or_null_alloc_attr);
    LLVMAddAttributeAtIndex(fn, LLVMAttributeReturnIndex, align_heap_attr);
  }

  fn = LLVMGetNamedFunction(c->module, "pony_alloc_final");
  if(fn != NULL)
  {
    LLVMAddAttributeAtIndex(fn, LLVMAttributeFunctionIndex, nounwind_attr);
    LLVMAddAttributeAtIndex(fn, LLVMAttributeReturnIndex,
      deref_or_null_alloc_attr);
    LLVMAddAttributeAtIndex(fn, LLVMAttributeReturnIndex, align_heap_attr);
  }

  fn = LLVMGetNamedFunction(c->module, "pony_alloc_small_final");
  if(fn != NULL)
  {
    LLVMAddAttributeAtIndex(fn, LLVMAttributeFunctionIndex, nounwind_attr);
    LLVMAddAttributeAtIndex(fn, LLVMAttributeReturnIndex,
      deref_alloc_small_attr);
    LLVMAddAttributeAtIndex(fn, LLVMAttributeReturnIndex, align_heap_attr);
  }

  fn = LLVMGetNamedFunction(c->module, "pony_alloc_large_final");
  if(fn != NULL)
  {
    LLVMAddAttributeAtIndex(fn, LLVMAttributeFunctionIndex, nounwind_attr);
    LLVMAddAttributeAtIndex(fn, LLVMAttributeReturnIndex,
      deref_alloc_large_attr);
    LLVMAddAttributeAtIndex(fn, LLVMAttributeReturnIndex, align_heap_attr);
  }

  fn = LLVMGetNamedFunction(c->module, "pony_alloc_msg");
  if(fn != NULL)
  {
    LLVMAddAttributeAtIndex(fn, LLVMAttributeFunctionIndex, nounwind_attr);
    LLVMAddAttributeAtIndex(fn, LLVMAttributeReturnIndex, noalias_attr);
    LLVMAddAttributeAtIndex(fn, LLVMAttributeReturnIndex, align_pool_attr);
  }

  fn = LLVMGetNamedFunction(c->module, "pony_trace");
  if(fn != NULL)
  {
    LLVMAddAttributeAtIndex(fn, LLVMAttributeFunctionIndex, nounwind_attr);
    LLVMAddAttributeAtIndex(fn, 2, readnone_attr);
  }

  fn = LLVMGetNamedFunction(c->module, "pony_traceknown");
  if(fn != NULL)
  {
    LLVMAddAttributeAtIndex(fn, LLVMAttributeFunctionIndex, nounwind_attr);
    LLVMAddAttributeAtIndex(fn, 2, readonly_attr);
  }

  fn = LLVMGetNamedFunction(c->module, "pony_traceknown_routed");
  if(fn != NULL)
  {
    LLVMAddAttributeAtIndex(fn, LLVMAttributeFunctionIndex, nounwind_attr);
    LLVMAddAttributeAtIndex(fn, 2, readonly_attr);
  }

  fn = LLVMGetNamedFunction(c->module, "ponyint_trace_tuple");
  if(fn != NULL)
  {
    LLVMAddAttributeAtIndex(fn, LLVMAttributeFunctionIndex, nounwind_attr);
    LLVMAddAttributeAtIndex(fn, 2, readonly_attr);
  }

  fn = LLVMGetNamedFunction(c->module, "ponyint_trace_box");
  if(fn != NULL)
  {
    LLVMAddAttributeAtIndex(fn, LLVMAttributeFunctionIndex, nounwind_attr);
    LLVMAddAttributeAtIndex(fn, 2, readonly_attr);
  }

  fn = LLVMGetNamedFunction(c->module, "pony_traceunknown");
  if(fn != NULL)
  {
    LLVMAddAttributeAtIndex(fn, LLVMAttributeFunctionIndex, nounwind_attr);
    LLVMAddAttributeAtIndex(fn, 2, readonly_attr);
  }

  fn = LLVMGetNamedFunction(c->module, "pony_traceunknown_routed");
  if(fn != NULL)
  {
    LLVMAddAttributeAtIndex(fn, LLVMAttributeFunctionIndex, nounwind_attr);
    LLVMAddAttributeAtIndex(fn, 2, readonly_attr);
  }

  fn = LLVMGetNamedFunction(c->module, "pony_gc_send");
  if(fn != NULL)
  {
    LLVMAddAttributeAtIndex(fn, LLVMAttributeFunctionIndex, nounwind_attr);
    // pony_gc_send writes only fields of ctx, its first argument.
    LLVMAddAttributeAtIndex(fn, LLVMAttributeFunctionIndex,
      inacc_or_arg_mem_attr);
    LLVMAddAttributeAtIndex(fn, 2, readnone_attr);
  }

  fn = LLVMGetNamedFunction(c->module, "pony_gc_recv");
  if(fn != NULL)
  {
    LLVMAddAttributeAtIndex(fn, LLVMAttributeFunctionIndex, nounwind_attr);
    // pony_gc_recv writes only fields of ctx, its only argument.
    LLVMAddAttributeAtIndex(fn, LLVMAttributeFunctionIndex,
      inacc_or_arg_mem_attr);
  }

  fn = LLVMGetNamedFunction(c->module, "pony_send_done");
  if(fn != NULL)
  {
    LLVMAddAttributeAtIndex(fn, LLVMAttributeFunctionIndex, nounwind_attr);
  }

  fn = LLVMGetNamedFunction(c->module, "pony_recv_done");
  if(fn != NULL)
  {
    LLVMAddAttributeAtIndex(fn, LLVMAttributeFunctionIndex, nounwind_attr);
  }

  fn = LLVMGetNamedFunction(c->module, "pony_init");
  if(fn != NULL)
  {
    LLVMAddAttributeAtIndex(fn, LLVMAttributeFunctionIndex, nounwind_attr);
  }

  fn = LLVMGetNamedFunction(c->module, PONY_BECOME_NAME);
  if(fn != NULL)
  {
    LLVMAddAttributeAtIndex(fn, LLVMAttributeFunctionIndex, nounwind_attr);
    // ponyint_become writes only ctx->current, through its first argument.
    LLVMAddAttributeAtIndex(fn, LLVMAttributeFunctionIndex,
      inacc_or_arg_mem_attr);
  }

  fn = LLVMGetNamedFunction(c->module, "pony_start");
  if(fn != NULL)
  {
    LLVMAddAttributeAtIndex(fn, LLVMAttributeFunctionIndex, nounwind_attr);
  }

  // pony_get_exitcode has no memory attribute. It reads the exit code with an
  // acquire load, which orders the memory accesses that come after it.
  fn = LLVMGetNamedFunction(c->module, "pony_get_exitcode");
  if(fn != NULL)
  {
    LLVMAddAttributeAtIndex(fn, LLVMAttributeFunctionIndex, nounwind_attr);
  }
}

static void init_runtime_decls(compile_t* c)
{
  LLVM_DECLARE_ATTRIBUTEREF(nounwind_attr, nounwind, 0);
  LLVM_DECLARE_ATTRIBUTEREF(readonly_attr, readonly, 0);
  LLVM_DECLARE_ATTRIBUTEREF(argmem_read_attr, memory,
    LLVM_MEMORYEFFECTS_ARG(LLVM_MEMORYEFFECTS_READ));

  LLVMTypeRef type;
  LLVMTypeRef params[5];
  LLVMValueRef value;

  // i8* pony_ctx()
  type = LLVMFunctionType(c->ptr, NULL, 0, false);
  value = LLVMAddFunction(c->module, "pony_ctx", type);

  params[0] = c->ptr;
  params[1] = c->ptr;
  params[2] = c->ptr;
  type = LLVMFunctionType(c->ptr, params, 1, false);
  LLVMAddFunction(c->module, PONY_GC_ACTOR_NAME, type);
  type = LLVMFunctionType(c->ptr, params, 3, false);
  LLVMAddFunction(c->module, "ponyint_gc_poll", type);
  type = LLVMFunctionType(c->i1, params, 1, false);
  LLVMAddFunction(c->module, "ponyint_gc_finish", type);
  LLVMAddFunction(c->module, PONY_GC_HAS_STACK_NAME, type);
  type = LLVMFunctionType(c->void_type, params, 2, false);
  LLVMAddFunction(c->module, "ponyint_gc_final_ready", type);
  LLVMAddFunction(c->module, "ponyint_gc_final_cancel", type);
  type = LLVMFunctionType(c->void_type, params, 1, false);
  // Don't mark this parameter captures(none), and don't give this function a
  // memory attribute. A struct on the stack is outside the Pony heap, so this
  // call for a store into its field would turn off collection during
  // behaviors for the actor. HeapToStack (libponylto/heap_to_stack.cc)
  // matches this call by the function's name and keeps the object on the heap
  // when the call is in the function that allocates the object or in a
  // defined callee that HeapToStack inspects directly. When the call is in a
  // callee that HeapToStack checks through LLVM's capture attribute, LLVM
  // infers that attribute from this declaration if the link doesn't merge the
  // runtime bitcode.
  LLVMAddFunction(c->module, PONY_GC_NATIVE_STORE_NAME, type);
  type = LLVMFunctionType(c->void_type, NULL, 0, false);
  LLVMAddFunction(c->module, "ponyint_gc_native_alias", type);

  // __object* pony_create(i8*, __Desc*, i1)
  params[0] = c->ptr;
  params[1] = c->ptr;
  params[2] = c->i1;
  type = LLVMFunctionType(c->ptr, params, 3, false);
  value = LLVMAddFunction(c->module, "pony_create", type);

  // void ponyint_destroy(__object*)
  params[0] = c->ptr;
  type = LLVMFunctionType(c->void_type, params, 1, false);
  value = LLVMAddFunction(c->module, "ponyint_destroy", type);

  // void pony_sendv(i8*, __object*, $message*, $message*, i1)
  params[0] = c->ptr;
  params[1] = c->ptr;
  params[2] = c->ptr;
  params[3] = c->ptr;
  params[4] = c->i1;
  type = LLVMFunctionType(c->void_type, params, 5, false);
  value = LLVMAddFunction(c->module, "pony_sendv", type);

  // void pony_sendv_single(i8*, __object*, $message*, $message*, i1)
  params[0] = c->ptr;
  params[1] = c->ptr;
  params[2] = c->ptr;
  params[3] = c->ptr;
  params[4] = c->i1;
  type = LLVMFunctionType(c->void_type, params, 5, false);
  value = LLVMAddFunction(c->module, "pony_sendv_single", type);

  // i8* pony_alloc(i8*, intptr)
  params[0] = c->ptr;
  params[1] = c->intptr;
  type = LLVMFunctionType(c->ptr, params, 2, false);
  value = LLVMAddFunction(c->module, "pony_alloc", type);

  // i8* pony_alloc_small(i8*, i32)
  params[0] = c->ptr;
  params[1] = c->i32;
  type = LLVMFunctionType(c->ptr, params, 2, false);
  value = LLVMAddFunction(c->module, "pony_alloc_small", type);

  // i8* pony_alloc_large(i8*, intptr)
  params[0] = c->ptr;
  params[1] = c->intptr;
  type = LLVMFunctionType(c->ptr, params, 2, false);
  value = LLVMAddFunction(c->module, "pony_alloc_large", type);

  // i8* pony_alloc_small_shared_start(i8*, i32)
  params[0] = c->ptr;
  params[1] = c->i32;
  type = LLVMFunctionType(c->ptr, params, 2, false);
  value = LLVMAddFunction(c->module, "pony_alloc_small_shared_start", type);

  // i8* pony_alloc_large_shared_start(i8*, intptr)
  params[0] = c->ptr;
  params[1] = c->intptr;
  type = LLVMFunctionType(c->ptr, params, 2, false);
  value = LLVMAddFunction(c->module, "pony_alloc_large_shared_start", type);

  // i8* pony_realloc(i8*, i8*, intptr, intptr)
  params[0] = c->ptr;
  params[1] = c->ptr;
  params[2] = c->intptr;
  params[3] = c->intptr;
  type = LLVMFunctionType(c->ptr, params, 4, false);
  value = LLVMAddFunction(c->module, "pony_realloc", type);

  // i8* pony_alloc_final(i8*, intptr)
  params[0] = c->ptr;
  params[1] = c->intptr;
  type = LLVMFunctionType(c->ptr, params, 2, false);
  value = LLVMAddFunction(c->module, "pony_alloc_final", type);

  // i8* pony_alloc_small_final(i8*, i32)
  params[0] = c->ptr;
  params[1] = c->i32;
  type = LLVMFunctionType(c->ptr, params, 2, false);
  value = LLVMAddFunction(c->module, "pony_alloc_small_final", type);

  // i8* pony_alloc_large_final(i8*, intptr)
  params[0] = c->ptr;
  params[1] = c->intptr;
  type = LLVMFunctionType(c->ptr, params, 2, false);
  value = LLVMAddFunction(c->module, "pony_alloc_large_final", type);

  // $message* pony_alloc_msg(i32, i32)
  params[0] = c->i32;
  params[1] = c->i32;
  type = LLVMFunctionType(c->ptr, params, 2, false);
  value = LLVMAddFunction(c->module, "pony_alloc_msg", type);

  // void pony_trace(i8*, i8*)
  params[0] = c->ptr;
  params[1] = c->ptr;
  type = LLVMFunctionType(c->void_type, params, 2, false);
  value = LLVMAddFunction(c->module, "pony_trace", type);

  // void pony_traceknown(i8*, __object*, __Desc*, i32)
  params[0] = c->ptr;
  params[1] = c->ptr;
  params[2] = c->ptr;
  params[3] = c->i32;
  type = LLVMFunctionType(c->void_type, params, 4, false);
  value = LLVMAddFunction(c->module, "pony_traceknown", type);

  // void pony_traceknown_routed(i8*, __object*, __Desc*, i32)
  value = LLVMAddFunction(c->module, "pony_traceknown_routed", type);

  // void pony_traceunknown(i8*, __object*, i32)
  params[0] = c->ptr;
  params[1] = c->ptr;
  params[2] = c->i32;
  type = LLVMFunctionType(c->void_type, params, 3, false);
  value = LLVMAddFunction(c->module, "pony_traceunknown", type);

  // void pony_traceunknown_routed(i8*, __object*, i32)
  value = LLVMAddFunction(c->module, "pony_traceunknown_routed", type);

  // void ponyint_trace_tuple(i8*, __object*, void (*)(i8*, __object*))
  params[0] = c->ptr;
  params[1] = c->ptr;
  params[2] = c->ptr;
  type = LLVMFunctionType(c->void_type, params, 3, false);
  value = LLVMAddFunction(c->module, "ponyint_trace_tuple", type);

  // i1 ponyint_trace_box(i8*, __object*, ptr)
  type = LLVMFunctionType(c->i1, params, 3, false);
  value = LLVMAddFunction(c->module, "ponyint_trace_box", type);

  // void pony_gc_send(i8*, __actor*)
  params[0] = c->ptr;
  params[1] = c->ptr;
  type = LLVMFunctionType(c->void_type, params, 2, false);
  value = LLVMAddFunction(c->module, "pony_gc_send", type);

  // void pony_gc_recv(i8*)
  params[0] = c->ptr;
  type = LLVMFunctionType(c->void_type, params, 1, false);
  value = LLVMAddFunction(c->module, "pony_gc_recv", type);

  // void pony_send_done(i8*)
  params[0] = c->ptr;
  type = LLVMFunctionType(c->void_type, params, 1, false);
  value = LLVMAddFunction(c->module, "pony_send_done", type);

  // void pony_recv_done(i8*)
  params[0] = c->ptr;
  type = LLVMFunctionType(c->void_type, params, 1, false);
  value = LLVMAddFunction(c->module, "pony_recv_done", type);

  // i32 pony_init(i32, i8**)
  params[0] = c->i32;
  params[1] = c->ptr;
  type = LLVMFunctionType(c->i32, params, 2, false);
  value = LLVMAddFunction(c->module, "pony_init", type);

  // void ponyint_become(i8*, __object*)
  params[0] = c->ptr;
  params[1] = c->ptr;
  type = LLVMFunctionType(c->void_type, params, 2, false);
  value = LLVMAddFunction(c->module, PONY_BECOME_NAME, type);

  // i1 pony_start(i32*, i8*)
  // This prototype and the call emitted in genexe.cc must match libponyrt's
  // actual pony_start signature.
  params[0] = c->ptr;
  params[1] = c->ptr;
  type = LLVMFunctionType(c->i1, params, 2, false);
  value = LLVMAddFunction(c->module, "pony_start", type);

  // i32 pony_get_exitcode()
  type = LLVMFunctionType(c->i32, NULL, 0, false);
  value = LLVMAddFunction(c->module, "pony_get_exitcode", type);

  // void pony_coverage_init(i32)
  params[0] = c->i32;
  type = LLVMFunctionType(c->void_type, params, 1, false);
  value = LLVMAddFunction(c->module, "pony_coverage_init", type);

  // void pony_coverage_write(i8*)
  params[0] = c->ptr;
  type = LLVMFunctionType(c->void_type, params, 1, false);
  value = LLVMAddFunction(c->module, "pony_coverage_write", type);

  // i32 memcmp(i8*, i8*, intptr)
  params[0] = c->ptr;
  params[1] = c->ptr;
  params[2] = c->intptr;
  type = LLVMFunctionType(c->i32, params, 3, false);
  value = LLVMAddFunction(c->module, "memcmp", type);

  LLVMAddAttributeAtIndex(value, LLVMAttributeFunctionIndex, nounwind_attr);
  LLVMAddAttributeAtIndex(value, LLVMAttributeFunctionIndex, argmem_read_attr);
  LLVMAddAttributeAtIndex(value, 1, readonly_attr);
  LLVMAddAttributeAtIndex(value, 2, readonly_attr);

  // i32 puts(i8*)
  params[0] = c->ptr;
  type = LLVMFunctionType(c->i32, params, 1, false);
  value = LLVMAddFunction(c->module, "puts", type);

  codegen_set_runtime_attrs(c);
}

static void init_runtime(compile_t* c)
{
  c->str_builtin = stringtab(c->opt->strtab, "$0");
  c->str_Bool = stringtab(c->opt->strtab, "Bool");
  c->str_I8 = stringtab(c->opt->strtab, "I8");
  c->str_I16 = stringtab(c->opt->strtab, "I16");
  c->str_I32 = stringtab(c->opt->strtab, "I32");
  c->str_I64 = stringtab(c->opt->strtab, "I64");
  c->str_I128 = stringtab(c->opt->strtab, "I128");
  c->str_ILong = stringtab(c->opt->strtab, "ILong");
  c->str_ISize = stringtab(c->opt->strtab, "ISize");
  c->str_U8 = stringtab(c->opt->strtab, "U8");
  c->str_U16 = stringtab(c->opt->strtab, "U16");
  c->str_U32 = stringtab(c->opt->strtab, "U32");
  c->str_U64 = stringtab(c->opt->strtab, "U64");
  c->str_U128 = stringtab(c->opt->strtab, "U128");
  c->str_ULong = stringtab(c->opt->strtab, "ULong");
  c->str_USize = stringtab(c->opt->strtab, "USize");
  c->str_F32 = stringtab(c->opt->strtab, "F32");
  c->str_F64 = stringtab(c->opt->strtab, "F64");
  c->str_Pointer = stringtab(c->opt->strtab, "Pointer");
  c->str_NullablePointer = stringtab(c->opt->strtab, "NullablePointer");
  c->str_DoNotOptimise = stringtab(c->opt->strtab, "DoNotOptimise");
  c->str_Array = stringtab(c->opt->strtab, "Array");
  c->str_String = stringtab(c->opt->strtab, "String");
  c->str_Platform = stringtab(c->opt->strtab, "Platform");
  c->str_Main = stringtab(c->opt->strtab, "Main");
  c->str_Env = stringtab(c->opt->strtab, "Env");

  c->str_eq = stringtab(c->opt->strtab, "eq");

  c->str_this = stringtab(c->opt->strtab, "this");
  c->str_create = stringtab(c->opt->strtab, "create");
  c->str__create = stringtab(c->opt->strtab, "_create");
  c->str__init = stringtab(c->opt->strtab, "_init");
  c->str__final = stringtab(c->opt->strtab, "_final");
  c->str__event_notify = stringtab(c->opt->strtab, "_event_notify");

  LLVMTypeRef params[5];

  c->void_type = LLVMVoidTypeInContext(c->context);
  c->i1 = LLVMInt1TypeInContext(c->context);
  c->i8 = LLVMInt8TypeInContext(c->context);
  c->i16 = LLVMInt16TypeInContext(c->context);
  c->i32 = LLVMInt32TypeInContext(c->context);
  c->i64 = LLVMInt64TypeInContext(c->context);
  c->i128 = LLVMIntTypeInContext(c->context, 128);
  c->f32 = LLVMFloatTypeInContext(c->context);
  c->f64 = LLVMDoubleTypeInContext(c->context);
  c->intptr = LLVMIntPtrTypeInContext(c->context, c->target_data);

  // In LLVM IR, all pointers have the same type (there is no element type).
  c->ptr = LLVMPointerType(c->i8, 0);

  // forward declare object
  c->object_type = LLVMStructCreateNamed(c->context, "__object");

  // padding required in an actor between the descriptor and fields
  c->actor_pad = LLVMArrayType(c->i8, PONY_ACTOR_PAD_SIZE);

  // message
  params[0] = c->i32; // size
  params[1] = c->i32; // id
  c->msg_type = LLVMStructCreateNamed(c->context, "__message");
  LLVMStructSetBody(c->msg_type, params, 2, false);

  // trace
  // void (*)(i8*, __object*)
  params[0] = c->ptr;
  params[1] = c->ptr;
  c->trace_fn = LLVMFunctionType(c->void_type, params, 2, false);

  // get_behavior_name
  params[0] = c->i32;
  c->get_behavior_name_fn = LLVMFunctionType(c->ptr, params, 1, false);

  // dispatch
  // void (*)(i8*, __object*, $message*)
  params[0] = c->ptr;
  params[1] = c->ptr;
  params[2] = c->ptr;
  c->dispatch_fn = LLVMFunctionType(c->void_type, params, 3, false);

  // void (*)(__object*)
  params[0] = c->ptr;
  c->final_fn = LLVMFunctionType(c->void_type, params, 1, false);

  // descriptor, opaque version
  // We need this in order to build our own structure.
  const char* desc_name = genname_descriptor(NULL, c->opt->strtab);
  c->descriptor_type = LLVMStructCreateNamed(c->context, desc_name);

  // field descriptor
  // Also needed to build a descriptor structure.
  params[0] = c->i32;
  params[1] = c->ptr;
  c->field_descriptor = LLVMStructTypeInContext(c->context, params, 2, false);

  // descriptor, filled in
  gendesc_basetype(c, c->descriptor_type);

  // define object
  params[0] = c->ptr;
  LLVMStructSetBody(c->object_type, params, 1, false);

  init_runtime_decls(c);
}

static bool init_module(compile_t* c, ast_t* program, pass_opt_t* opt)
{
  c->opt = opt;

  // Get the first module and the builtin module.
  ast_t* module = ast_child(program);
  ast_t* builtin = ast_sibling(module);

  // If we have only one module, we are compiling builtin itself.
  if(builtin == NULL)
    builtin = module;

  // The name of the first module is the name of the program.
  c->filename = module_filename(module);

  // LLVM context and machine settings.
  c->x86_32 = target_is_x86(opt->triple) && target_is_ilp32(opt->triple);
  if(target_is_ilp32(opt->triple))
    c->callconv = LLVMCCallConv;
  else
    c->callconv = LLVMFastCallConv;

  // All symbols get external linkage so that LTO's internalization pass
  // can determine final visibility.
  c->linkage = LLVMExternalLinkage;

  c->machine = make_machine(opt);

  if(c->machine == NULL)
    return false;

  c->context = LLVMContextCreate();

  // Create a module.
  c->module = LLVMModuleCreateWithNameInContext(c->filename, c->context);

  // Set the target triple.
  LLVMSetTarget(c->module, opt->triple);

  // Set the data layout.
  c->target_data = LLVMCreateTargetDataLayout(c->machine);
  char* layout = LLVMCopyStringRepOfTargetData(c->target_data);
  LLVMSetDataLayout(c->module, layout);
  LLVMDisposeMessage(layout);

  // IR builder.
  c->builder = LLVMCreateBuilderInContext(c->context);
  c->di = LLVMNewDIBuilder(c->module);

  const char* filename = module_filename(module);
  const char* dirname = module_path(module);
  const char* version = "ponyc-" PONY_VERSION;
  LLVMMetadataRef fileRef = LLVMDIBuilderCreateFile(c->di, filename,
    strlen(filename), dirname, strlen(dirname));
  c->di_unit = LLVMDIBuilderCreateCompileUnit(c->di,
    LLVMDWARFSourceLanguageC_plus_plus, fileRef,
    version, strlen(version), opt->release,
    opt->all_args ? opt->all_args : "",
    opt->all_args ? strlen(opt->all_args) : 0,
    0, "", 0, LLVMDWARFEmissionFull, 0,
    false, false, "", 0, "", 0);

  // Empty frame stack.
  c->frame = NULL;

  c->reach = reach_new();

  // This gets a real value once the instance of None has been generated.
  c->none_instance = NULL;

  return true;
}

bool codegen_merge_runtime_bitcode(compile_t* c)
{
  char path[FILENAME_MAX];
  LLVMModuleRef runtime = NULL;
  bool target_is_musl = target_libc_is_musl(c->opt);
  errors_t* errors = c->opt->check.errors;

  strlist_t* near_misses = NULL;
  const char* runtime_dir = NULL;
  c->merged_runtime_dir = NULL;
  c->runtime_bitcode_merged = false;

  // LLVMLinkModules2 links modules built for different targets with at most a
  // warning and keeps only one triple, so a runtime built for another target
  // would be compiled for the wrong target.
  for(strlist_t* p = c->opt->module_search_paths;
    (p != NULL) && (runtime == NULL); p = strlist_next(p))
  {
    path_cat(strlist_data(p), "libponyrt.bc", path);
    LLVMModuleRef candidate = LLVMParseIRFileInContext(c->context, path);

    if(candidate == NULL)
      continue;

    const char* candidate_triple = LLVMGetTarget(candidate);

    runtime_match_t match = target_runtime_match(candidate_triple,
      c->opt->triple, c->opt->cpu, target_is_musl);

    if(match == RUNTIME_MATCH)
    {
      runtime = candidate;
      runtime_dir = strlist_data(p);
      continue;
    }

    if(match == RUNTIME_MISMATCH)
    {
      if(c->opt->verbosity >= VERBOSITY_INFO)
        fprintf(stderr, "Skipping %s: built for %s, not %s\n", path,
          candidate_triple, c->opt->triple);
    } else {
      const char* reason = runtime_match_reason(match);
      printbuf_t* line = printbuf_new();
      printbuf(line, "%s (built for %s: %s)", path, candidate_triple, reason);
      near_misses = strlist_append(near_misses,
        stringtab(c->opt->strtab, line->m));
      printbuf_free(line);

      if(c->opt->verbosity >= VERBOSITY_INFO)
        fprintf(stderr, "Skipping %s: built for %s (%s)\n", path,
          candidate_triple, reason);
    }

    LLVMDisposeModule(candidate);
  }

  // Each near-miss runtime is compiled for another C library or ABI, or a
  // newer ARM architecture version, than the program, so the link fails or
  // the program doesn't run correctly.
  strlist_t* static_refused = NULL;

  if((runtime == NULL) && (near_misses != NULL) &&
    !static_runtime_serves_target(c, &static_refused))
  {
    printbuf_t* heading = printbuf_new();
    printbuf(heading,
      "no Pony runtime for %s: ponyc can't use any libponyrt.bc it found for "
      "this architecture and OS, or any static runtime. Build a Pony runtime "
      "for this target%s, and add its directory with --path or PONYPATH.",
      runtime_target_label(c),
      target_is_bsd(c->opt->triple) ? "" : ", with its crt objects");

    for(strlist_t* p = static_refused; p != NULL; p = strlist_next(p))
      near_misses = strlist_append(near_misses, strlist_data(p));

    strlist_free(static_refused);
    runtime_dirs_error(errors, heading->m, near_misses);
    printbuf_free(heading);
    strlist_free(near_misses);
    return false;
  }

  strlist_free(near_misses);

  if(runtime == NULL)
  {
    c->runtime_bitcode_merged = false;
    return true;
  }

  if(c->opt->verbosity >= VERBOSITY_MINIMAL)
    fprintf(stderr, "Merging runtime\n");

  // target_runtime_match matched the runtime to this target, so compile it
  // for the program's triple. LLVM's own triple comparison differs: it
  // warns on accepted pairs such as macosx13.0.0 and darwin22.0.0, which name
  // the same macOS.
  LLVMSetTarget(runtime, c->opt->triple);

  // runtime is freed by the function.
  if(LLVMLinkModules2(c->module, runtime))
  {
    errorf(errors, NULL, "libponyrt.bc contains errors");
    return false;
  }

  codegen_set_runtime_attrs(c);

  c->runtime_bitcode_merged = true;
  c->merged_runtime_dir = runtime_dir;
  return true;
}

#ifndef NDEBUG
// Process the llvm-args option and pass to LLVMParseCommandLineOptions
static void process_llvm_args(pass_opt_t* opt) {
  if(!opt->llvm_args) return;

  // Copy args to a mutable buffer
  // The buffer is allocated to fit the full arguments
  #ifdef __GNUC__
  #pragma GCC diagnostic push
  #pragma GCC diagnostic ignored "-Wstringop-overflow"
  #endif

  size_t raw_opt_str_size = strlen(opt->llvm_args) + 1;
  char* buffer = (char*)malloc(sizeof(char) * raw_opt_str_size);
  strncpy(buffer, opt->llvm_args, raw_opt_str_size);

  #ifdef __GNUC__
  #pragma GCC diagnostic pop
  #endif

  // Create a two-dimension array as argv
  size_t argv_buf_size = 4;
  const char** argv_buffer
    = (const char**)malloc(sizeof(const char*) * argv_buf_size);

  size_t token_counter = 0;
  // Put argv[0] first
  argv_buffer[token_counter++] = opt->argv0;
  // Tokenize the string
  char* token = strtok(buffer, ",");
  while(token) {
    if(++token_counter > argv_buf_size) {
      // Double the size
      argv_buf_size <<= 1;
      argv_buffer = (const char**)realloc(argv_buffer,
                                          sizeof(const char*) * argv_buf_size);
    }
    argv_buffer[token_counter - 1] = (const char*)token;
    token = strtok(NULL, ",");
  }

  LLVMParseCommandLineOptions((int)token_counter,
                              (const char* const*)argv_buffer,
                              NULL);

  free(argv_buffer);
  free(buffer);
}
#endif

bool codegen_llvm_init()
{
  LLVMLoadLibraryPermanently(NULL);
  LLVMInitializeNativeTarget();
  LLVMInitializeAllTargets();
  LLVMInitializeAllTargetMCs();
  LLVMInitializeAllTargetInfos();
  LLVMInitializeAllAsmPrinters();
  LLVMInitializeAllAsmParsers();
  LLVMEnablePrettyStackTrace();
  LLVMInstallFatalErrorHandler(fatal_error);

  return true;
}

void codegen_llvm_shutdown()
{
  LLVMResetFatalErrorHandler();
  LLVMShutdown();
}

// Appends a feature entry such as "+sse2" to opt->features. LLVM applies
// feature entries in order, so the appended entry overrides any earlier entry
// for the same feature.
static void append_feature(pass_opt_t* opt, const char* entry)
{
  size_t len = strlen(opt->features);
  size_t elen = strlen(entry);
  size_t sep = (len == 0) ? 0 : 1;
  char* extended = (char*)malloc(len + sep + elen + 1);
  memcpy(extended, opt->features, len);
  if(sep == 1)
    extended[len] = ',';
  memcpy(extended + len + sep, entry, elen + 1);
  LLVMDisposeMessage(opt->features);
  opt->features = LLVMCreateMessage(extended);
  free(extended);
}

// LLVM aborts while loading a module whose target-features attribute has an
// empty entry or an entry that doesn't start with '+' or '-'. An empty string
// is valid and means no features.
static bool features_are_valid(pass_opt_t* opt, const char* features)
{
  if(features[0] == '\0')
    return true;

  const char* entry = features;

  while(true)
  {
    const char* end = strchr(entry, ',');
    size_t len = (end == NULL) ? strlen(entry) : (size_t)(end - entry);

    if(len == 0)
    {
      errorf(opt->check.errors, NULL,
        "invalid --features value \"%s\": empty feature entry", features);
      return false;
    }

    if((entry[0] != '+') && (entry[0] != '-'))
    {
      errorf(opt->check.errors, NULL,
        "invalid --features value \"%s\": feature \"%.*s\" must start "
        "with '+' or '-'", features, (int)len, entry);
      return false;
    }

    if(end == NULL)
      return true;

    entry = end + 1;
  }
}

// An empty CPU selects the target's default CPU. A triple with no registered
// target is reported when the target machine is created; checking the CPU
// against it here would report the CPU instead of the triple.
static bool cpu_is_valid(pass_opt_t* opt)
{
  if(opt->cpu[0] == '\0')
    return true;

  LLVMTargetRef target;
  char* err;

  if(LLVMGetTargetFromTriple(opt->triple, &target, &err) != 0)
  {
    LLVMDisposeMessage(err);
    return true;
  }

  if(codegen_cpu_is_valid(opt->triple, opt->cpu))
    return true;

  errorf(opt->check.errors, NULL,
    "invalid --cpu value \"%s\": not a recognized processor for target %s",
    opt->cpu, opt->triple);
  return false;
}

bool codegen_pass_init(pass_opt_t* opt)
{
#ifndef NDEBUG
  process_llvm_args(opt);
#endif

  char *triple;

  // Default triple, cpu and features.
  if(opt->triple != NULL)
  {
    // The user provided a target triple; treat it as authoritative for libc
    // detection (see target_libc_is_musl). A defaulted triple (else branch)
    // leaves user_triple false via pass_opt_init's zeroing.
    opt->user_triple = true;
    triple = LLVMCreateMessage(opt->triple);
  } else {
#if defined(PLATFORM_IS_MACOSX) && defined(PLATFORM_IS_ARM)
    triple = LLVMCreateMessage("arm64-apple-macosx"
      STR(PONY_OSX_PLATFORM));
#elif defined(PLATFORM_IS_MACOSX) && !defined(PLATFORM_IS_ARM)
    triple = LLVMCreateMessage("x86_64-apple-macosx"
      STR(PONY_OSX_PLATFORM));
#else
    triple = LLVMGetDefaultTargetTriple();
#endif
  }

  // llvm::Triple reads the parts of a triple string by position. A short
  // form such as x86_64-linux-musl has its OS where the vendor goes, so
  // normalize the triple before anything reads its parts.
  char* normalized = LLVMNormalizeTargetTriple(triple);
  LLVMDisposeMessage(triple);
  triple = normalized;

  bool user_features = opt->features != NULL;
  bool user_cpu = opt->cpu != NULL;

  if(user_features)
  {
    opt->features = LLVMCreateMessage(opt->features);
  } else {
    if((opt->cpu == NULL) && (opt->triple == NULL))
    {
      char* host_features = LLVMGetHostCPUFeatures();
      opt->features = codegen_filter_host_features(triple, host_features);
      LLVMDisposeMessage(host_features);
    } else
      opt->features = LLVMCreateMessage("");
  }

  opt->triple = triple;

  if(opt->abi != NULL)
    opt->abi = LLVMCreateMessage(opt->abi);

  if(opt->cpu != NULL)
    opt->cpu = LLVMCreateMessage(opt->cpu);
  else if(is_cross_compiling(opt))
    // No --cpu on a cross build: default to the target's generic CPU (the empty
    // string), not the host's. is_cross_compiling is true whenever the target
    // arch, OS, OR environment differs from the host, and generic is right for
    // all three. For an arch-cross target a host CPU name (e.g. x86's "znver3")
    // is outright invalid: LLVM's target machine prints a warning and falls
    // back to generic, but the clang gencshim drives to compile C shims
    // rejects it ("unknown target CPU"). For a same-arch OS/env-cross target
    // (e.g. x86_64-linux-musl on a glibc host) the host CPU would be valid,
    // but generic is still the right default -- features are already "" for
    // any explicit --triple (see above), so this keeps CPU and features
    // consistent for explicit-triple builds. An empty string lets each tool
    // pick the target baseline; a literal like "generic" can't (riscv rejects
    // it, wanting "generic-rv64").
    opt->cpu = LLVMCreateMessage("");
  else
  {
    opt->cpu = LLVMGetHostCPUName();

    // Under QEMU -cpu host, the emulated CPUID can map to a name that is valid
    // only for a narrower target (e.g. "athlon-xp" on x86-64). Building for
    // that CPU stops with an LLVM fatal error, and gencshim's embedded clang
    // rejects the name.
    if(!codegen_cpu_is_valid(opt->triple, opt->cpu))
    {
      LLVMDisposeMessage(opt->cpu);
      opt->cpu = LLVMCreateMessage("");
    }
  }

  // triple, cpu, features and abi are LLVM-owned copies by this point, so a
  // false return leaves them safe for codegen_pass_cleanup to free. The
  // features are checked before ponyc appends its own entries, so an error
  // shows the user's string.
  bool valid = true;

  if(user_features && !features_are_valid(opt, opt->features))
    valid = false;

  if(user_cpu && !cpu_is_valid(opt))
    valid = false;

  if(!valid)
    return false;

  // The --features help text in options/options.c lists the features this
  // block keeps enabled on x86-64. If this list changes, that text becomes
  // wrong.
  if(target_is_x86(opt->triple) && !target_is_ilp32(opt->triple))
  {
    // The x86-64 ABI uses SSE registers for floating-point returns. SSE2
    // also enables SSE; both are needed for F32 and F64 returns.
    append_feature(opt, "+sse2");

    // A 64-bit target needs both 64-bit instructions and 64-bit mode.
    append_feature(opt, "+64bit");
    append_feature(opt, "+64bit-mode");
  }

  // On 32-bit x86, LLVM lowers floating-point arithmetic to x87 when SSE2 is
  // absent. x87 holds intermediates in 80-bit extended-precision registers
  // without rounding to double or single precision between operations, so
  // results can differ from IEEE 754.
  if(target_is_x86(opt->triple) && target_is_ilp32(opt->triple))
    append_feature(opt, "+sse2");

  return true;
}

void codegen_pass_cleanup(pass_opt_t* opt)
{
  LLVMDisposeMessage(opt->triple);
  LLVMDisposeMessage(opt->cpu);
  LLVMDisposeMessage(opt->features);
  if(opt->abi != NULL)
  {
    LLVMDisposeMessage(opt->abi);
    opt->abi = NULL;
  }
  opt->triple = NULL;
  opt->cpu = NULL;
  opt->features = NULL;
}

bool codegen(ast_t* program, pass_opt_t* opt)
{
  if(opt->verbosity >= VERBOSITY_MINIMAL)
    fprintf(stderr, "Generating\n");

  pony_mkdir(opt->output);

  compile_t c;
  memset(&c, 0, sizeof(compile_t));

  genned_strings_init(&c.strings, 64);
  ffi_decls_init(&c.ffi_decls, 64);

  if(!init_module(&c, program, opt))
    return false;

  init_runtime(&c);
  codegen_init_modules(&c, program);
  genprim_reachable_init(&c, program);

  bool ok = genexe(&c, program);

  codegen_cleanup(&c);
  return ok;
}

bool codegen_gen_test(compile_t* c, ast_t* program, pass_opt_t* opt,
  pass_id last_pass)
{
  if(last_pass < PASS_REACH)
  {
    memset(c, 0, sizeof(compile_t));

    genned_strings_init(&c->strings, 64);
    ffi_decls_init(&c->ffi_decls, 64);

    if(!init_module(c, program, opt))
      return false;

    init_runtime(c);
    codegen_init_modules(c, program);
    genprim_reachable_init(c, program);

    const char* main_actor = c->str_Main;
    const char* env_class = c->str_Env;

    ast_t* module = ast_child(program);
    ast_t* main_def = ast_get(module, main_actor);

    if(main_def == NULL)
      return false;

    ast_t* main_ast = type_builtin(opt, main_def, main_actor);
    ast_t* env_ast = type_builtin(opt, main_def, env_class);

    deferred_reification_t* main_create = lookup(opt, main_ast, main_ast,
      c->str_create);

    if(main_create == NULL)
    {
      ast_free(main_ast);
      ast_free(env_ast);
      return false;
    }

    reach(c->reach, main_ast, c->str_create, NULL, opt);
    reach(c->reach, env_ast, c->str__create, NULL, opt);

    ast_free(main_ast);
    ast_free(env_ast);
    deferred_reify_free(main_create);
    reach_finish(c->reach, program, opt);
  }

  // Bail before painting/codegen if reachability hit a limit or emitted
  // errors (e.g. a method lookup failed on a union type).
  if(reach_limit_exceeded(c->reach) ||
    errors_get_count(opt->check.errors) > 0)
    return false;

  if(opt->limit == PASS_REACH)
    return true;

  if(last_pass < PASS_PAINT)
  {
    pass_timers_start(opt->timers, PASS_TIMERS_PROGRAM_MOD, pass_name(PASS_PAINT));
    paint(&c->reach->types);
    pass_timers_stop(opt->timers, PASS_TIMERS_PROGRAM_MOD, pass_name(PASS_PAINT));
  }

  if(opt->limit == PASS_PAINT)
    return true;

  if(!gen_by_value_thunks(c))
    return false;

  if(opt->mutate)
  {
    mutate_init(&c->mutate);
    shadow_map_init(&c->shadow_map, 0);
    c->mutant_selector = mutate_declare_selector(c);
    c->mutate_enabled = mutate_declare_enabled(c);
    c->coverage_counters = mutate_declare_coverage(c);
  }

  if(!gentypes(c))
    return false;

  return true;
}

void codegen_dispose_modules(compile_t* c)
{
  gc_helpers_destroy(&c->gc_helpers);

  if(c->per_module_count > 0)
  {
    per_module_state_t* cur = &c->per_module_states[c->current_module_index];
    cur->module = c->module;
    cur->di = c->di;
    cur->di_unit = c->di_unit;
    cur->strings = c->strings;
    cur->ffi_decls = c->ffi_decls;

    for(size_t i = 0; i < c->per_module_count; i++)
    {
      per_module_state_t* s = &c->per_module_states[i];
      LLVMDIBuilderDestroy(s->di);
      LLVMDisposeModule(s->module);
      genned_strings_destroy(&s->strings);
      ffi_decls_destroy(&s->ffi_decls);
    }

    ponyint_pool_free_size(
      c->per_module_count * sizeof(per_module_state_t),
      c->per_module_states);

    c->per_module_count = 0;
    c->per_module_states = NULL;
  }
  else if(c->module != NULL)
  {
    LLVMDIBuilderDestroy(c->di);
    LLVMDisposeModule(c->module);
    genned_strings_destroy(&c->strings);
    ffi_decls_destroy(&c->ffi_decls);
  }

  c->module = NULL;
  c->di = NULL;
}

void codegen_dispose_context(compile_t* c)
{
  // The context owns its modules; disposing it with modules left would leave
  // codegen_cleanup disposing them a second time.
  pony_assert((c->module == NULL) && (c->per_module_count == 0));

  LLVMDisposeBuilder(c->builder);
  c->builder = NULL;
  LLVMContextDispose(c->context);
  c->context = NULL;
}

void codegen_cleanup(compile_t* c)
{
  while(c->frame != NULL)
    pop_frame(c);

  if(c->per_module_count > 0)
  {
    // Save active state back before cleanup.
    per_module_state_t* cur = &c->per_module_states[c->current_module_index];
    cur->module = c->module;
    cur->di = c->di;
    cur->di_unit = c->di_unit;
    cur->strings = c->strings;
    cur->ffi_decls = c->ffi_decls;

    for(size_t i = 0; i < c->per_module_count; i++)
    {
      per_module_state_t* s = &c->per_module_states[i];
      LLVMDIBuilderDestroy(s->di);
      LLVMDisposeModule(s->module);
      genned_strings_destroy(&s->strings);
      ffi_decls_destroy(&s->ffi_decls);
    }

    ponyint_pool_free_size(
      c->per_module_count * sizeof(per_module_state_t),
      c->per_module_states);
  }
  else if(c->module != NULL)
  {
    LLVMDIBuilderDestroy(c->di);
    LLVMDisposeModule(c->module);
    genned_strings_destroy(&c->strings);
    ffi_decls_destroy(&c->ffi_decls);
  }

  LLVMDisposeBuilder(c->builder);
  LLVMContextDispose(c->context);
  LLVMDisposeTargetData(c->target_data);
  LLVMDisposeTargetMachine(c->machine);
  reach_free(c->reach);

  if(c->lib_paths != NULL)
    ponyint_pool_free_size(c->lib_path_count * sizeof(const char*),
      (void*)c->lib_paths);

  mutate_cleanup(&c->mutate);
  shadow_map_destroy(&c->shadow_map);
  callback_map_destroy(&c->c_callbacks);

  gc_helpers_destroy(&c->gc_helpers);
  holder_traces_destroy(&c->holder_traces);
  pony_assert(c->held_report_alloc == 0);
}

// Appends the load index of the package and the capability of each type in
// `type`. The printed form of a type doesn't have its package, or the type
// argument for an enclosing `this`, which can differ only in its capability.
static void append_unprinted(printbuf_t* buf, ast_t* type)
{
  if((ast_id(type) == TK_NOMINAL) || (ast_id(type) == TK_TYPEALIASREF))
  {
    ast_t* module = ast_nearest((ast_t*)ast_data(type), TK_MODULE);
    printbuf(buf, " " __zu, module_load_index(module));

    if(ast_id(type) == TK_NOMINAL)
      printbuf(buf, "%s", cap_print(type_cap(type)));
  }

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
    append_unprinted(buf, child);
}

// A name that only one type has, which starts with the type's printed form.
static const char* unique_type_name(compile_t* c, ast_t* type)
{
  if(type == NULL)
    return NULL;

  printbuf_t* buf = printbuf_new();
  printbuf(buf, "%s", ast_print_type(type, c->opt->strtab));
  append_unprinted(buf, type);
  const char* name = stringtab(c->opt->strtab, buf->m);
  printbuf_free(buf);
  return name;
}

static int compare_strings(const char* a, const char* b)
{
  return strcmp((a != NULL) ? a : "", (b != NULL) ? b : "");
}

static int compare_places(const errorframe_t a, const errorframe_t b)
{
  int r = compare_strings(a->file, b->file);

  if(r != 0)
    return r;

  if(a->line != b->line)
    return (a->line < b->line) ? -1 : 1;

  if(a->pos != b->pos)
    return (a->pos < b->pos) ? -1 : 1;

  return 0;
}

static int compare_reports(const void* a_ptr, const void* b_ptr)
{
  const held_report_t* a = (const held_report_t*)a_ptr;
  const held_report_t* b = (const held_report_t*)b_ptr;
  int r = compare_places(a->frame, b->frame);

  if(r == 0)
    r = (int)a->kind - (int)b->kind;

  if(r == 0)
    r = compare_strings(a->type, b->type);

  if(r == 0)
    r = compare_strings(a->other_type, b->other_type);

  if(r == 0)
    r = compare_strings(a->method, b->method);

  // The rest of the error, such as the types on which a check stopped.
  errorframe_t a_info = a->frame;
  errorframe_t b_info = b->frame;

  while((r == 0) && (a_info != NULL) && (b_info != NULL))
  {
    r = compare_strings(a_info->msg, b_info->msg);

    if(r == 0)
      r = compare_places(a_info, b_info);

    a_info = a_info->frame;
    b_info = b_info->frame;
  }

  // The shorter one comes first.
  if(r == 0)
    r = (a_info != NULL) - (b_info != NULL);

  return r;
}

void codegen_order_types(compile_t* c, ast_t** a, ast_t** b)
{
  if(strcmp(unique_type_name(c, *a), unique_type_name(c, *b)) > 0)
  {
    ast_t* first = *b;
    *b = *a;
    *a = first;
  }
}

void codegen_hold_report(compile_t* c, report_kind_t kind, ast_t* type,
  ast_t* other_type, const char* method, errorframe_t* frame)
{
  held_report_t report = {kind, unique_type_name(c, type),
    unique_type_name(c, other_type), method, *frame};
  *frame = NULL;

  for(size_t i = 0; i < c->held_report_count; i++)
  {
    held_report_t* held = &c->held_reports[i];

    if((held->kind != kind) || (held->type != report.type) ||
      (held->other_type != report.other_type) || ((kind == REPORT_CASE) &&
      (compare_places(held->frame, report.frame) != 0)))
      continue;

    if(compare_reports(&report, held) < 0)
    {
      held_report_t first = report;
      report = *held;
      *held = first;
    }

    errorframe_discard(&report.frame);
    return;
  }

  if(c->held_report_count == c->held_report_alloc)
  {
    size_t alloc = (c->held_report_alloc == 0) ? 4 :
      (c->held_report_alloc * 2);
    c->held_reports = (held_report_t*)ponyint_pool_realloc_size(
      c->held_report_alloc * sizeof(held_report_t),
      alloc * sizeof(held_report_t), c->held_reports);
    c->held_report_alloc = alloc;
  }

  c->held_reports[c->held_report_count++] = report;
}

bool codegen_has_errors(compile_t* c)
{
  return (c->held_report_count > 0) ||
    (errors_get_count(c->opt->check.errors) > 0);
}

void codegen_report_held(compile_t* c)
{
  if(c->held_report_alloc == 0)
    return;

  qsort(c->held_reports, c->held_report_count, sizeof(held_report_t),
    compare_reports);

  for(size_t i = 0; i < c->held_report_count; i++)
    errorframe_report_distinct(&c->held_reports[i].frame,
      c->opt->check.errors);

  ponyint_pool_free_size(c->held_report_alloc * sizeof(held_report_t),
    c->held_reports);
  c->held_reports = NULL;
  c->held_report_count = 0;
  c->held_report_alloc = 0;
}

void codegen_switch_module(compile_t* c, size_t index)
{
  pony_assert(index < c->per_module_count);

  if(index == c->current_module_index)
    return;

  per_module_state_t* old = &c->per_module_states[c->current_module_index];
  old->module = c->module;
  old->di = c->di;
  old->di_unit = c->di_unit;
  old->strings = c->strings;
  old->ffi_decls = c->ffi_decls;

  per_module_state_t* next = &c->per_module_states[index];
  c->module = next->module;
  c->di = next->di;
  c->di_unit = next->di_unit;
  c->strings = next->strings;
  c->ffi_decls = next->ffi_decls;

  c->current_module_index = index;
}

size_t codegen_create_per_module_state(compile_t* c, const char* mod_sym,
  ast_t* module)
{
  size_t index = c->per_module_count;
  c->per_module_count++;
  c->per_module_states = (per_module_state_t*)ponyint_pool_realloc_size(
    (index == 0) ? 0 : index * sizeof(per_module_state_t),
    c->per_module_count * sizeof(per_module_state_t),
    c->per_module_states);

  per_module_state_t* state = &c->per_module_states[index];
  memset(state, 0, sizeof(per_module_state_t));

  state->module_symbol = mod_sym;
  state->pony_module = module;

  char llvm_module_name[256];
  snprintf(llvm_module_name, sizeof(llvm_module_name), "%s.%s",
    c->filename, (mod_sym != NULL) ? mod_sym : module_filename(module));
  state->module = LLVMModuleCreateWithNameInContext(llvm_module_name,
    c->context);

  char* layout = LLVMCopyStringRepOfTargetData(c->target_data);
  LLVMSetTarget(state->module, c->opt->triple);
  LLVMSetDataLayout(state->module, layout);
  LLVMDisposeMessage(layout);

  state->di = LLVMNewDIBuilder(state->module);

  const char* filename = module_filename(module);
  const char* dirname = module_path(module);
  const char* version = "ponyc-" PONY_VERSION;
  LLVMMetadataRef fileRef = LLVMDIBuilderCreateFile(state->di, filename,
    strlen(filename), dirname, strlen(dirname));
  state->di_unit = LLVMDIBuilderCreateCompileUnit(state->di,
    LLVMDWARFSourceLanguageC_plus_plus, fileRef,
    version, strlen(version), c->opt->release,
    c->opt->all_args ? c->opt->all_args : "",
    c->opt->all_args ? strlen(c->opt->all_args) : 0,
    0, "", 0, LLVMDWARFEmissionFull, 0,
    false, false, "", 0, "", 0);

  genned_strings_init(&state->strings, 64);
  ffi_decls_init(&state->ffi_decls, 64);

  return index;
}

void codegen_init_modules(compile_t* c, ast_t* program)
{
  c->per_module_count = 0;
  c->per_module_states = NULL;
  c->current_module_index = 0;

  ast_t* main_module = ast_child(program);

  // Element 0: adopt the main LLVM module already created by init_module.
  size_t main_idx = c->per_module_count;
  c->per_module_count = 1;
  c->per_module_states = (per_module_state_t*)ponyint_pool_alloc_size(
    sizeof(per_module_state_t));
  memset(&c->per_module_states[main_idx], 0, sizeof(per_module_state_t));

  per_module_state_t* ms = &c->per_module_states[main_idx];
  ms->module_symbol = module_symbol(main_module);
  ms->pony_module = main_module;
  ms->module = c->module;
  ms->di = c->di;
  ms->di_unit = c->di_unit;
  ms->strings = c->strings;
  ms->ffi_decls = c->ffi_decls;

  // Create LLVM modules for remaining Pony modules.
  ast_t* module = ast_sibling(main_module);

  while(module != NULL)
  {
    if(ast_id(module) == TK_MODULE)
    {
      bool found = false;

      for(size_t i = 0; i < c->per_module_count; i++)
      {
        if(c->per_module_states[i].pony_module == module)
        {
          found = true;
          break;
        }
      }

      if(!found)
      {
        const char* mod_sym = module_symbol(module);
        size_t idx = codegen_create_per_module_state(c, mod_sym,
          module);
        codegen_switch_module(c, idx);
        init_runtime_decls(c);
      }
    }

    module = ast_sibling(module);
  }

  // Switch back to the main module.
  codegen_switch_module(c, 0);
}

size_t codegen_module_index_for_module(compile_t* c, ast_t* module)
{
  for(size_t i = 0; i < c->per_module_count; i++)
  {
    if(c->per_module_states[i].pony_module == module)
      return i;
  }

  pony_assert(0);
  return 0;
}

static void copy_function_attributes(LLVMValueRef src, LLVMValueRef dst)
{
  unsigned param_count = LLVMCountParams(src);

  for(unsigned idx = 0; idx <= param_count + 1; idx++)
  {
    LLVMAttributeIndex ai;

    if(idx == 0)
      ai = LLVMAttributeFunctionIndex;
    else if(idx == 1)
      ai = LLVMAttributeReturnIndex;
    else
      ai = idx - 1;

    unsigned count = LLVMGetAttributeCountAtIndex(src, ai);

    if(count == 0)
      continue;

    LLVMAttributeRef stack_attrs[16];
    LLVMAttributeRef* attrs = (count <= 16) ? stack_attrs :
      (LLVMAttributeRef*)malloc(count * sizeof(LLVMAttributeRef));
    LLVMGetAttributesAtIndex(src, ai, attrs);

    for(unsigned i = 0; i < count; i++)
      LLVMAddAttributeAtIndex(dst, ai, attrs[i]);

    if(attrs != stack_attrs)
      free(attrs);
  }
}

LLVMValueRef codegen_resolve_function(compile_t* c, LLVMValueRef fn)
{
  if(c->per_module_count == 0)
    return fn;

  LLVMModuleRef fn_module = LLVMGetGlobalParent(fn);

  if(fn_module == c->module)
    return fn;

  const char* name = LLVMGetValueName(fn);
  LLVMValueRef resolved = LLVMGetNamedFunction(c->module, name);

  if(resolved != NULL)
    return resolved;

  LLVMTypeRef fn_type = LLVMGlobalGetValueType(fn);
  resolved = LLVMAddFunction(c->module, name, fn_type);
  LLVMSetLinkage(resolved, LLVMExternalLinkage);
  LLVMSetVisibility(resolved, LLVMGetVisibility(fn));
  copy_function_attributes(fn, resolved);
  return resolved;
}

LLVMValueRef codegen_resolve_global(compile_t* c, LLVMValueRef global)
{
  if(c->per_module_count == 0)
    return global;

  LLVMModuleRef g_module = LLVMGetGlobalParent(global);

  if(g_module == c->module)
    return global;

  const char* name = LLVMGetValueName(global);
  LLVMValueRef resolved = LLVMGetNamedGlobal(c->module, name);

  if(resolved != NULL)
    return resolved;

  LLVMTypeRef g_type = LLVMGlobalGetValueType(global);
  resolved = LLVMAddGlobal(c->module, g_type, name);
  LLVMSetLinkage(resolved, LLVMExternalLinkage);
  return resolved;
}

// Whether `key` is "no-builtins" or "no-builtin-<name>".
static bool is_no_builtin_attr(const char* key, unsigned length)
{
  static const char all[] = "no-builtins";
  static const char one[] = "no-builtin-";

  if((length == sizeof(all) - 1) && (memcmp(key, all, length) == 0))
    return true;

  return (length > sizeof(one) - 1) &&
    (memcmp(key, one, sizeof(one) - 1) == 0);
}

static void remove_no_builtin_attrs(LLVMValueRef fn)
{
  unsigned count = LLVMGetAttributeCountAtIndex(fn,
    LLVMAttributeFunctionIndex);

  if(count == 0)
    return;

  size_t size = count * sizeof(LLVMAttributeRef);
  LLVMAttributeRef* attrs = (LLVMAttributeRef*)ponyint_pool_alloc_size(size);
  LLVMGetAttributesAtIndex(fn, LLVMAttributeFunctionIndex, attrs);

  for(unsigned i = 0; i < count; i++)
  {
    if(!LLVMIsStringAttribute(attrs[i]))
      continue;

    unsigned length;
    const char* key = LLVMGetStringAttributeKind(attrs[i], &length);

    if(is_no_builtin_attr(key, length))
      LLVMRemoveStringAttributeAtIndex(fn, LLVMAttributeFunctionIndex, key,
        length);
  }

  ponyint_pool_free_size(size, attrs);
}

static void stamp_module_target_attrs(compile_t* c, LLVMModuleRef module)
{
  const char* cpu = c->opt->cpu;
  const char* features = c->opt->features;

  LLVMAttributeRef cpu_attr = LLVMCreateStringAttribute(
    c->context, "target-cpu", 10, cpu, (unsigned)strlen(cpu));
  LLVMAttributeRef feat_attr = LLVMCreateStringAttribute(
    c->context, "target-features", 15, features, (unsigned)strlen(features));

  LLVMValueRef fn = LLVMGetFirstFunction(module);

  while(fn != NULL)
  {
    if(!LLVMIsDeclaration(fn))
    {
      LLVMAddAttributeAtIndex(fn, LLVMAttributeFunctionIndex, cpu_attr);
      LLVMAddAttributeAtIndex(fn, LLVMAttributeFunctionIndex, feat_attr);
      remove_no_builtin_attrs(fn);
    }

    fn = LLVMGetNextFunction(fn);
  }

  if(c->opt->abi != NULL &&
    LLVMGetModuleFlag(module, "target-abi", 10) == NULL)
  {
    LLVMMetadataRef abi_md = LLVMMDStringInContext2(
      c->context, c->opt->abi, strlen(c->opt->abi));
    LLVMAddModuleFlag(module, LLVMModuleFlagBehaviorError,
      "target-abi", 10, abi_md);
  }

  if(target_enforces_branch_tracking(c->opt->triple))
    add_branch_tracking_flag(module);
}

void codegen_place_in_constant_section(compile_t* c, LLVMValueRef global)
{
  const char* section = target_constant_section(c->opt->triple);

  if(section == NULL)
    return;

  LLVMSetSection(global, section);

  LLVMLinkage linkage = LLVMGetLinkage(global);

  if((linkage == LLVMPrivateLinkage) || (linkage == LLVMInternalLinkage))
  {
    char name[64];
    snprintf(name, sizeof(name), "ponyc.const.%zu", c->constant_object_count++);
    LLVMSetValueName2(global, name, strlen(name));
    LLVMSetLinkage(global, LLVMExternalLinkage);
    LLVMSetVisibility(global, LLVMHiddenVisibility);
  }
}

void codegen_place_in_descriptor_section(compile_t* c, LLVMValueRef global)
{
  const char* section = target_descriptor_section(c->opt->triple);

  if(section == NULL)
    return;

  pony_assert(LLVMGetLinkage(global) == LLVMExternalLinkage);
  LLVMSetSection(global, section);
}

// The function attributes of the sanitizers that a ponyc build can instrument
// the runtime bitcode with. LLVM inlines a function only into a caller with
// the same ones.
static const char* const sanitize_attrs[] =
{
  "sanitize_address",
  "sanitize_thread",
};

#define SANITIZE_ATTR_COUNT (sizeof(sanitize_attrs) / sizeof(sanitize_attrs[0]))

// Sets found[i] if a function in the module has sanitize_attrs[i].
static void find_sanitize_attrs(LLVMModuleRef module, bool* found)
{
  for(size_t i = 0; i < SANITIZE_ATTR_COUNT; i++)
  {
    unsigned kind = LLVMGetEnumAttributeKindForName(sanitize_attrs[i],
      strlen(sanitize_attrs[i]));

    for(LLVMValueRef fn = LLVMGetFirstFunction(module);
      (fn != NULL) && !found[i]; fn = LLVMGetNextFunction(fn))
    {
      if(LLVMGetEnumAttributeAtIndex(fn, LLVMAttributeFunctionIndex, kind)
        != NULL)
        found[i] = true;
    }
  }
}

// The attributes add no instrumentation, because ponyc runs no sanitizer pass:
// clang already instrumented the runtime. They do make LLVM's optimiser more
// careful, for example about speculative loads, so Pony code in a sanitizer
// build gives up some optimisations.
static void stamp_module_sanitize_attrs(compile_t* c, LLVMModuleRef module,
  const bool* found)
{
  for(size_t i = 0; i < SANITIZE_ATTR_COUNT; i++)
  {
    if(!found[i])
      continue;

    unsigned kind = LLVMGetEnumAttributeKindForName(sanitize_attrs[i],
      strlen(sanitize_attrs[i]));
    LLVMAttributeRef attr = LLVMCreateEnumAttribute(c->context, kind, 0);

    for(LLVMValueRef fn = LLVMGetFirstFunction(module); fn != NULL;
      fn = LLVMGetNextFunction(fn))
    {
      if(!LLVMIsDeclaration(fn))
        LLVMAddAttributeAtIndex(fn, LLVMAttributeFunctionIndex, attr);
    }
  }
}

// LLVM doesn't inline a function into a caller that lacks some of its
// target-features or sanitizer attributes or, unless the function is
// always_inline, some of its "no-builtins" or "no-builtin-<name>" attributes.
// So every defined function, the merged runtime's included, gets the
// program's target-cpu and target-features and the runtime's sanitizer
// attributes, and loses those no-builtin attributes. OpenBSD's clang adds
// no-builtin-malloc, no-builtin-free and the like to every function it
// compiles. Calls keep their call-site nobuiltin attribute, which stops most
// library-call rewrites but not dead store elimination's fold of a malloc and
// a zeroing memset into calloc. Runtime code must not rely on no-builtin
// attributes.
void codegen_stamp_target_attrs(compile_t* c)
{
  bool found[SANITIZE_ATTR_COUNT] = {false};

  if(c->per_module_count > 0)
  {
    for(size_t i = 0; i < c->per_module_count; i++)
      find_sanitize_attrs(c->per_module_states[i].module, found);

    for(size_t i = 0; i < c->per_module_count; i++)
    {
      stamp_module_target_attrs(c, c->per_module_states[i].module);
      stamp_module_sanitize_attrs(c, c->per_module_states[i].module, found);
    }
  }
  else
  {
    find_sanitize_attrs(c->module, found);
    stamp_module_target_attrs(c, c->module);
    stamp_module_sanitize_attrs(c, c->module, found);
  }
}

static LLVMAttributeRef x86_32_float_return_attr(compile_t* c, LLVMTypeRef type)
{
  if(!c->x86_32)
    return NULL;

  LLVMTypeRef result = LLVMGetReturnType(type);

  // A partial method wraps the float with an i1 error flag.
  if((LLVMGetTypeKind(result) == LLVMStructTypeKind) &&
    LLVMIsLiteralStruct(result) && (LLVMCountStructElementTypes(result) == 2) &&
    (LLVMStructGetTypeAtIndex(result, 1) == c->i1))
  {
    result = LLVMStructGetTypeAtIndex(result, 0);
  }

  if((result != c->f32) && (result != c->f64))
    return NULL;

  // Loading a signaling NaN into x87 quiets it. Return it in an SSE register.
  LLVM_DECLARE_ATTRIBUTEREF(inreg, inreg, 0);
  return inreg;
}

LLVMValueRef codegen_addfun(compile_t* c, const char* name, LLVMTypeRef type,
  bool pony_abi)
{
  // Add the function and set the calling convention and the linkage type.
  LLVMValueRef fun = LLVMAddFunction(c->module, name, type);
  LLVMSetFunctionCallConv(fun, c->callconv);
  LLVMSetLinkage(fun, c->linkage);
  LLVMSetUnnamedAddr(fun, true);

  if(pony_abi)
  {
    LLVMAttributeRef ret = x86_32_float_return_attr(c, type);
    if(ret != NULL)
      LLVMAddAttributeAtIndex(fun, LLVMAttributeReturnIndex, ret);

    LLVMValueRef md = LLVMMDNodeInContext(c->context, NULL, 0);
    LLVMSetMetadataStr(fun, PONY_MD_ABI, md);
  }

  return fun;
}

void codegen_use_c_abi(compile_t* c, LLVMValueRef fun)
{
  LLVMSetFunctionCallConv(fun, LLVMCCallConv);
  if(c->x86_32)
  {
    unsigned inreg = LLVMGetEnumAttributeKindForName("inreg", 5);
    LLVMRemoveEnumAttributeAtIndex(fun, LLVMAttributeReturnIndex, inreg);
  }
}

void codegen_mark_noalloc_fun(compile_t* c, LLVMValueRef fun)
{
  // A function attribute rather than metadata: MergeFunctions compares
  // attributes but ignores metadata, so a \noalloc\ function never merges
  // with an unannotated one.
  LLVMAttributeRef attr = LLVMCreateStringAttribute(c->context,
    PONY_ATTR_NOALLOC, sizeof(PONY_ATTR_NOALLOC) - 1, "", 0);
  LLVMAddAttributeAtIndex(fun, LLVMAttributeFunctionIndex, attr);
}

void codegen_mark_noalloc_call(compile_t* c, LLVMValueRef call)
{
  LLVMAttributeRef attr = LLVMCreateStringAttribute(c->context,
    PONY_ATTR_NOALLOC, sizeof(PONY_ATTR_NOALLOC) - 1, "", 0);
  LLVMAddCallSiteAttribute(call, LLVMAttributeFunctionIndex, attr);
}

LLVMValueRef codegen_c_callback(compile_t* c, LLVMValueRef fun,
  bool returns_none)
{
  LLVMAttributeRef ret = NULL;

  if(c->x86_32)
  {
    unsigned inreg = LLVMGetEnumAttributeKindForName("inreg", 5);
    ret = LLVMGetEnumAttributeAtIndex(fun, LLVMAttributeReturnIndex, inreg);
  }

  // A constructor's or a finaliser's function returns void already.
  LLVMTypeRef type = LLVMGlobalGetValueType(fun);
  bool drops_none = returns_none &&
    (LLVMGetReturnType(type) != c->void_type);

  // On RISC-V, fastcc has more argument registers than C, and it chooses float
  // registers by the CPU's features, where C goes by the ABI. reachable_fun in
  // reach.c gives a trait's methods a slot for the wrapper in the same cases.
  // Without the slot, C gets the method itself.
  bool riscv_fast = (LLVMGetFunctionCallConv(fun) == LLVMFastCallConv) &&
    target_is_riscv(c->opt->triple);

  if((ret == NULL) && !riscv_fast && !drops_none)
    return codegen_resolve_function(c, fun);

  callback_entry_t key = { .method = fun, .returns_none = drops_none };
  size_t index = HASHMAP_UNKNOWN;
  callback_entry_t* callback = callback_map_get(&c->c_callbacks, &key, &index);
  if(callback != NULL)
    return codegen_resolve_function(c, callback->wrapper);

  LLVMModuleRef module = LLVMGetGlobalParent(fun);
  const char* name = genname_program_fn(LLVMGetValueName(fun),
    drops_none ? ".c_void_callback" : ".c_callback", c->opt->strtab);
  unsigned count = LLVMCountParams(fun);
  size_t size = count * sizeof(LLVMValueRef);
  LLVMTypeRef wrapper_type = type;

  if(drops_none)
  {
    size_t params_size = count * sizeof(LLVMTypeRef);
    LLVMTypeRef* params = (LLVMTypeRef*)ponyint_pool_alloc_size(params_size);
    LLVMGetParamTypes(type, params);
    wrapper_type = LLVMFunctionType(c->void_type, params, count, false);
    ponyint_pool_free_size(params_size, params);
  }

  LLVMValueRef wrapper = LLVMAddFunction(module, name, wrapper_type);
  LLVMSetVisibility(wrapper, LLVMHiddenVisibility);
  LLVMValueRef md = LLVMMDNodeInContext(c->context, NULL, 0);
  LLVMSetMetadataStr(wrapper, PONY_MD_ABI, md);

  // Keep the active Pony function's insertion point and frame intact.
  LLVMBuilderRef builder = LLVMCreateBuilderInContext(c->context);
  LLVMBasicBlockRef entry = LLVMAppendBasicBlockInContext(c->context, wrapper,
    "entry");
  LLVMPositionBuilderAtEnd(builder, entry);
  LLVMValueRef* args = (LLVMValueRef*)ponyint_pool_alloc_size(size);
  LLVMGetParams(wrapper, args);
  LLVMValueRef result = LLVMBuildCall2(builder, type, fun, args, count, "");
  LLVMSetInstructionCallConv(result, LLVMGetFunctionCallConv(fun));
  LLVMSetTailCall(result, true);

  if(ret != NULL)
    LLVMAddCallSiteAttribute(result, LLVMAttributeReturnIndex, ret);

  // C relies on the extension of the wrapper's result. The call needs it too to
  // be a tail call.
  static const char* const c_extensions[] = { "zeroext", "signext", NULL };

  for(const char* const* name = c_extensions; *name != NULL; name++)
  {
    LLVMAttributeRef extension = LLVMGetEnumAttributeAtIndex(fun,
      LLVMAttributeReturnIndex,
      LLVMGetEnumAttributeKindForName(*name, strlen(*name)));

    if(extension != NULL)
    {
      LLVMAddAttributeAtIndex(wrapper, LLVMAttributeReturnIndex, extension);
      LLVMAddCallSiteAttribute(result, LLVMAttributeReturnIndex, extension);
    }
  }

  if(LLVMGetReturnType(wrapper_type) == c->void_type)
    LLVMBuildRetVoid(builder);
  else
    LLVMBuildRet(builder, result);

  ponyint_pool_free_size(size, args);
  LLVMDisposeBuilder(builder);

  callback = POOL_ALLOC(callback_entry_t);
  callback->method = fun;
  callback->returns_none = drops_none;
  callback->wrapper = wrapper;
  callback_map_putindex(&c->c_callbacks, callback, index);

  return codegen_resolve_function(c, wrapper);
}

void codegen_startfun(compile_t* c, LLVMValueRef fun, LLVMMetadataRef file,
  LLVMMetadataRef scope, deferred_reification_t* reify, bool bare)
{
  if(c->per_module_count > 0)
  {
    pony_assert(LLVMGetGlobalParent(fun) == c->module);
  }

  if(c->opt->mutate && c->frame == NULL)
    mutate_shadow_clear(c);

  compile_frame_t* frame = push_frame(c);

  frame->fun = fun;
  frame->is_function = true;
  frame->is_scope = true;
  frame->function = frame;
  frame->reify = reify;
  if(c->opt->mutate && (reify != NULL) &&
    ast_checkflag(reify->ast, AST_FLAG_OBJECT_LITERAL))
  {
    reach_type_t* t = reach_type(c->reach, reify->thistype, c->opt);
    pony_assert(t != NULL);
    frame->literal_mutation_exclusions = t->literal_mutation_exclusions;
  }
  frame->bare_function = bare;
  frame->di_file = file;
  frame->di_scope = scope;

  if(LLVMCountBasicBlocks(fun) == 0)
  {
    LLVMBasicBlockRef block = codegen_block(c, "entry");
    LLVMPositionBuilderAtEnd(c->builder, block);
  }

  LLVMSetCurrentDebugLocation2(c->builder, NULL);
}

void codegen_finishfun(compile_t* c)
{
  gengc_finish(c);
  pop_frame(c);
}

static void push_scope(compile_t* c, ast_t* ast, LLVMMetadataRef file)
{
  compile_frame_t* frame = push_frame(c);

  frame->fun = frame->prev->fun;
  frame->is_scope = true;
  frame->reify = frame->prev->reify;
  frame->bare_function = frame->prev->bare_function;
  frame->is_partial = frame->prev->is_partial;
  frame->literal_mutation_exclusions = frame->prev->literal_mutation_exclusions;
  frame->break_target = frame->prev->break_target;
  frame->break_novalue_target = frame->prev->break_novalue_target;
  frame->continue_target = frame->prev->continue_target;
  frame->error_target = frame->prev->error_target;
  frame->di_file = file;

  // `@f(var e: U32 = 0; addressof e)` passes a pointer to `e` to a call that
  // runs after the argument's scope ends.
  frame->keeps_local_storage = scope_is_subexpr_scope(c->opt, ast);

  if(frame->prev->di_scope != NULL)
  {
    frame->di_scope = LLVMDIBuilderCreateLexicalBlock(c->di,
      frame->prev->di_scope, frame->di_file,
      (unsigned)ast_line(ast), (unsigned)ast_pos(ast));
  }
}

void codegen_pushscope(compile_t* c, ast_t* ast)
{
  push_scope(c, ast, c->frame->di_file);
}

void codegen_pushscope_in_source(compile_t* c, ast_t* ast)
{
  LLVMMetadataRef file = c->frame->di_file;

  if(c->frame->di_scope != NULL)
    file = codegen_difile_of(c, ast_source(ast));

  push_scope(c, ast, file);
}

void codegen_popscope(compile_t* c)
{
  pop_frame(c);
}

static compile_local_t* find_local(compile_t* c, const char* name, ast_t* decl)
{
  compile_frame_t* frame = c->frame;

  compile_local_t k;
  k.name = name;
  size_t index = HASHMAP_UNKNOWN;

  while(frame != NULL)
  {
    compile_local_t* p = compile_locals_get(&frame->locals, &k, &index);

    if((p != NULL) && (p->decl == decl))
      return p;

    if(frame->is_function)
      return NULL;

    frame = frame->prev;
  }

  return NULL;
}

void codegen_local_lifetime_start(compile_t* c, const char* name, ast_t* decl)
{
  compile_local_t* p = find_local(c, name, decl);

  if((p != NULL) && !p->alive && !p->no_lifetime_markers)
  {
    gencall_lifetime_start(c, p->alloca);
    p->alive = true;
  }
}

void codegen_local_lifetime_resume(compile_t* c, const char* name,
  ast_t* decl)
{
  compile_local_t* p = find_local(c, name, decl);

  if((p != NULL) && !p->no_lifetime_markers)
    p->alive = true;
}

void codegen_local_lifetime_end(compile_t* c, const char* name, ast_t* decl)
{
  compile_local_t* p = find_local(c, name, decl);

  if((p != NULL) && p->alive)
  {
    gencall_lifetime_end(c, p->alloca);
    p->alive = false;
  }
}

void codegen_scope_lifetime_end(compile_t* c)
{
  // Inspect only c->frame, without walking is_scope, so a jump inside a loop
  // or try frame does not end an enclosing scope's locals early.
  if(c->frame->keeps_local_storage)
    return;

  if(!c->frame->early_termination)
  {
    compile_frame_t* frame = c->frame;
    size_t i = HASHMAP_BEGIN;
    compile_local_t* p;

    while ((p = compile_locals_next(&frame->locals, &i)) != NULL)
    {
      if(p->alive)
        gencall_lifetime_end(c, p->alloca);
    }
    c->frame->early_termination = true;
  }
}

void codegen_local_lifetime_save(compile_t* c,
  codegen_local_lifetime_state_t* state)
{
  state->alive = NULL;
  state->count = 0;

  size_t count = 0;
  compile_frame_t* frame = c->frame;

  while(frame != NULL)
  {
    size_t i = HASHMAP_BEGIN;
    compile_local_t* p;

    while((p = compile_locals_next(&frame->locals, &i)) != NULL)
    {
      if(p->alive)
        count++;
    }

    if(frame->is_function)
      break;

    frame = frame->prev;
  }

  if(count == 0)
    return;

  state->alive = (compile_local_t**)ponyint_pool_alloc_size(
    count * sizeof(compile_local_t*));
  state->count = count;

  size_t idx = 0;
  frame = c->frame;

  while(frame != NULL)
  {
    size_t i = HASHMAP_BEGIN;
    compile_local_t* p;

    while((p = compile_locals_next(&frame->locals, &i)) != NULL)
    {
      if(p->alive)
        state->alive[idx++] = p;
    }

    if(frame->is_function)
      break;

    frame = frame->prev;
  }

  pony_assert(idx == count);
}

void codegen_local_lifetime_restore(compile_t* c,
  const codegen_local_lifetime_state_t* state)
{
  compile_frame_t* frame = c->frame;

  while(frame != NULL)
  {
    size_t i = HASHMAP_BEGIN;
    compile_local_t* p;

    while((p = compile_locals_next(&frame->locals, &i)) != NULL)
      p->alive = false;

    if(frame->is_function)
      break;

    frame = frame->prev;
  }

  for(size_t i = 0; i < state->count; i++)
    state->alive[i]->alive = true;
}

void codegen_local_lifetime_free(codegen_local_lifetime_state_t* state)
{
  if(state->alive != NULL)
  {
    ponyint_pool_free_size(state->count * sizeof(compile_local_t*),
      state->alive);
    state->alive = NULL;
    state->count = 0;
  }
}

LLVMMetadataRef codegen_difile(compile_t* c)
{
  return c->frame->di_file;
}

LLVMMetadataRef codegen_difile_of(compile_t* c, source_t* source)
{
  const char* file = source->file;
  if(file == NULL)
    file = "";

  return LLVMDIBuilderCreateFile(c->di, file, strlen(file), "", 0);
}

LLVMMetadataRef codegen_discope(compile_t* c)
{
  return c->frame->di_scope;
}

void codegen_pushloop(compile_t* c, LLVMBasicBlockRef continue_target,
  LLVMBasicBlockRef break_target, LLVMBasicBlockRef break_novalue_target)
{
  compile_frame_t* frame = push_frame(c);

  frame->fun = frame->prev->fun;
  frame->reify = frame->prev->reify;
  frame->bare_function = frame->prev->bare_function;
  frame->is_partial = frame->prev->is_partial;
  frame->literal_mutation_exclusions = frame->prev->literal_mutation_exclusions;
  frame->break_target = break_target;
  frame->break_novalue_target = break_novalue_target;
  frame->continue_target = continue_target;
  frame->error_target = frame->prev->error_target;
  frame->di_file = frame->prev->di_file;
  frame->di_scope = frame->prev->di_scope;
}

void codegen_poploop(compile_t* c)
{
  pop_frame(c);
}

void codegen_pushtry(compile_t* c, LLVMBasicBlockRef error_target,
  ast_t* try_ast)
{
  compile_frame_t* frame = push_frame(c);

  frame->fun = frame->prev->fun;
  frame->reify = frame->prev->reify;
  frame->bare_function = frame->prev->bare_function;
  frame->is_partial = frame->prev->is_partial;
  frame->literal_mutation_exclusions = frame->prev->literal_mutation_exclusions;
  frame->break_target = frame->prev->break_target;
  frame->break_novalue_target = frame->prev->break_novalue_target;
  frame->continue_target = frame->prev->continue_target;
  frame->error_target = error_target;
  frame->try_ast = try_ast;
  frame->di_file = frame->prev->di_file;
  frame->di_scope = frame->prev->di_scope;
}

void codegen_poptry(compile_t* c)
{
  pop_frame(c);
}

void codegen_debugloc(compile_t* c, ast_t* ast)
{
  if(ast != NULL && c->frame->di_scope != NULL)
  {
    LLVMMetadataRef loc = LLVMDIBuilderCreateDebugLocation(c->context,
      (unsigned)ast_line(ast), (unsigned)ast_pos(ast), c->frame->di_scope,
      NULL);
    LLVMSetCurrentDebugLocation2(c->builder, loc);
  } else {
    LLVMSetCurrentDebugLocation2(c->builder, NULL);
  }
}

LLVMValueRef codegen_getlocal(compile_t* c, const char* name, ast_t* decl)
{
  compile_local_t* p = find_local(c, name, decl);

  if(p == NULL)
    return NULL;

  return p->alloca;
}

void codegen_setlocal(compile_t* c, const char* name, LLVMValueRef alloca,
  ast_t* decl)
{
  compile_frame_t* frame = c->frame;

  while((frame != NULL) && !frame->is_scope)
    frame = frame->prev;

  pony_assert(frame != NULL);

  compile_local_t k;
  k.name = name;
  size_t index = HASHMAP_UNKNOWN;
  pony_assert(compile_locals_get(&frame->locals, &k, &index) == NULL);

  compile_local_t* p = POOL_ALLOC(compile_local_t);
  p->name = name;
  p->alloca = alloca;
  p->decl = decl;
  p->alive = false;
  p->no_lifetime_markers = frame->omit_new_local_lifetimes;

  compile_locals_put(&frame->locals, p);
}

LLVMValueRef codegen_ctx(compile_t* c)
{
  compile_frame_t* frame = c->frame;

  while(!frame->is_function)
    frame = frame->prev;

  if(frame->ctx == NULL)
  {
    LLVMBasicBlockRef this_block = LLVMGetInsertBlock(c->builder);
    LLVMBasicBlockRef entry_block = LLVMGetEntryBasicBlock(frame->fun);
    LLVMValueRef inst = LLVMGetFirstInstruction(entry_block);

    if(inst != NULL)
      LLVMPositionBuilderBefore(c->builder, inst);
    else
      LLVMPositionBuilderAtEnd(c->builder, entry_block);

    frame->ctx = gencall_runtime(c, "pony_ctx", NULL, 0, "");
    LLVMPositionBuilderAtEnd(c->builder, this_block);
  }

  return frame->ctx;
}

void codegen_setctx(compile_t* c, LLVMValueRef ctx)
{
  compile_frame_t* frame = c->frame;

  while(!frame->is_function)
    frame = frame->prev;

  frame->ctx = ctx;
}

LLVMValueRef codegen_fun(compile_t* c)
{
  return c->frame->fun;
}

LLVMBasicBlockRef codegen_block(compile_t* c, const char* name)
{
  return LLVMAppendBasicBlockInContext(c->context, c->frame->fun, name);
}

void codegen_trap(compile_t* c)
{
  unsigned trap_id = LLVMLookupIntrinsicID("llvm.trap", 9);
  LLVMValueRef trap = LLVMGetIntrinsicDeclaration(c->module, trap_id, NULL,
    0);
  LLVMBuildCall2(c->builder, LLVMIntrinsicGetType(c->context, trap_id, NULL,
    0), trap, NULL, 0, "");
  LLVMBuildUnreachable(c->builder);
}

LLVMValueRef codegen_call(compile_t* c, LLVMTypeRef fun_type, LLVMValueRef fun,
  LLVMValueRef* args, size_t count, bool pony_abi)
{
  LLVMValueRef result = LLVMBuildCall2(c->builder, fun_type, fun, args,
    (int)count, "");

  if(pony_abi)
  {
    LLVMSetInstructionCallConv(result, c->callconv);
    LLVMAttributeRef ret = x86_32_float_return_attr(c, fun_type);
    if(ret != NULL)
      LLVMAddCallSiteAttribute(result, LLVMAttributeReturnIndex, ret);
  }

  return result;
}

LLVMValueRef codegen_string(compile_t* c, const char* str, size_t len)
{
  LLVMValueRef str_val = LLVMConstStringInContext(c->context, str, (int)len,
    false);
  LLVMTypeRef str_ty = LLVMTypeOf(str_val);
  LLVMValueRef g_str = LLVMAddGlobal(c->module, str_ty, "");
  LLVMSetLinkage(g_str, LLVMPrivateLinkage);
  LLVMSetInitializer(g_str, str_val);
  LLVMSetGlobalConstant(g_str, true);
  LLVMSetUnnamedAddr(g_str, true);

  LLVMValueRef args[2];
  args[0] = LLVMConstInt(c->i32, 0, false);
  args[1] = LLVMConstInt(c->i32, 0, false);
  return LLVMConstInBoundsGEP2(str_ty, g_str, args, 2);
}

const char* suffix_filename(compile_t* c, const char* dir, const char* prefix,
  const char* file, const char* extension)
{
  // Copy to a string with space for a suffix.
  size_t len = strlen(dir) + strlen(prefix) + strlen(file) + strlen(extension)
    + 4;
  char* filename = (char*)ponyint_pool_alloc_size(len);

  // Start with no suffix.
#ifdef PLATFORM_IS_WINDOWS
  snprintf(filename, len, "%s\\%s%s%s", dir, prefix, file, extension);
#else
  snprintf(filename, len, "%s/%s%s%s", dir, prefix, file, extension);
#endif

  int suffix = 0;

  while(suffix < 100)
  {
    // Overwrite files but not directories.
    struct stat s;
    int err = stat(filename, &s);

    if((err == -1) || !S_ISDIR(s.st_mode))
      break;

#ifdef PLATFORM_IS_WINDOWS
    snprintf(filename, len, "%s\\%s%s%d%s", dir, prefix, file, ++suffix,
      extension);
#else
    snprintf(filename, len, "%s/%s%s%d%s", dir, prefix, file, ++suffix,
      extension);
#endif
  }

  if(suffix >= 100)
  {
    errorf(c->opt->check.errors, NULL, "couldn't pick an unused file name");
    ponyint_pool_free_size(len, filename);
    return NULL;
  }

  return stringtab_consume(c->opt->strtab, filename, len);
}
