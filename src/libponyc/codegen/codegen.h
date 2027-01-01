#ifndef CODEGEN_H
#define CODEGEN_H

#include <platform.h>
#include <llvm-c/Core.h>
#include <llvm-c/Target.h>
#include <llvm-c/TargetMachine.h>
#include <llvm-c/Transforms/PassBuilder.h>
#include <llvm-c/Analysis.h>
#include <stdio.h>

#include "gendebug.h"
#include "../reach/reach.h"
#include "../pass/pass.h"
#include "../ast/ast.h"
#include "../ast/printbuf.h"

PONY_EXTERN_C_BEGIN

// Missing from C API.

void LLVMSetUnsafeAlgebra(LLVMValueRef inst);
void LLVMSetNoUnsignedWrap(LLVMValueRef inst);
void LLVMSetNoSignedWrap(LLVMValueRef inst);
void LLVMSetIsExact(LLVMValueRef inst);
LLVMValueRef LLVMConstNaN(LLVMTypeRef type);
LLVMValueRef LLVMConstInf(LLVMTypeRef type, bool negative);
LLVMModuleRef LLVMParseIRFileInContext(LLVMContextRef ctx, const char* file);
// Print module as IR text to fd and close fd. Returns 0, or an errno value
// when the write or the close fails.
int LLVMPrintModuleToFd(LLVMModuleRef module, int fd);
bool LLVMHasMetadataStr(LLVMValueRef val, const char* str);
void LLVMSetMetadataStr(LLVMValueRef val, const char* str, LLVMValueRef node);
void LLVMMDNodeReplaceOperand(LLVMValueRef parent, unsigned i,
  LLVMValueRef node);

// Intrinsics.
LLVMValueRef LLVMMemcpy(LLVMModuleRef module, bool ilp32);
LLVMValueRef LLVMMemmove(LLVMModuleRef module, bool ilp32);
LLVMValueRef LLVMLifetimeStart(LLVMModuleRef module, LLVMTypeRef type);
LLVMValueRef LLVMLifetimeEnd(LLVMModuleRef module, LLVMTypeRef type);

// Instructions
LLVMValueRef LLVMBuildAlignedLoad(LLVMBuilderRef b, LLVMTypeRef t, LLVMValueRef p, uint64_t align, const char* name);
LLVMValueRef LLVMBuildAlignedStore(LLVMBuilderRef b, LLVMValueRef v, LLVMValueRef p, uint64_t align);

// The LLVM C API has no defines for memory effects attributes
// Corresponds to MemoryEffects template class in
// llvm/include/llvm/Support/ModRef.h
#define LLVM_MEMORYEFFECTS_NONE 0
#define LLVM_MEMORYEFFECTS_READ 1
#define LLVM_MEMORYEFFECTS_WRITE 2
#define LLVM_MEMORYEFFECTS_READWRITE 3

#define LLVM_MEMORYEFFECTS_ARG(x) (x)
#define LLVM_MEMORYEFFECTS_INACCESSIBLEMEM(x) ((x) << 2)
#define LLVM_MEMORYEFFECTS_OTHER(x) ((x) << 6)

#define LLVM_DECLARE_ATTRIBUTEREF(decl, name, val) \
  LLVMAttributeRef decl; \
  { \
    unsigned decl##_id = \
      LLVMGetEnumAttributeKindForName(#name, sizeof(#name) - 1); \
    pony_assert(decl##_id != 0);\
    decl = LLVMCreateEnumAttribute(c->context, decl##_id, val); \
  }

#define GEN_NOVALUE ((LLVMValueRef)1)

#define GEN_NOTNEEDED ((LLVMValueRef)2)

typedef struct mutant_record_t
{
  int32_t id;
  int32_t coverage_counter;
  ast_t* owner;
  bool shared;
  const char* file;
  size_t line;
  size_t column;
  size_t end_column;
  const char* category;
  const char* original;
  const char* replacement;
  const char* type_name;
} mutant_record_t;

typedef struct mutate_state_t
{
  mutant_record_t* mutants;
  size_t mutant_count;
  size_t mutant_alloc;
  int32_t next_id;
  int32_t next_coverage_id;
} mutate_state_t;

typedef struct genned_string_t genned_string_t;
DECLARE_HASHMAP(genned_strings, genned_strings_t, genned_string_t);

typedef struct compile_local_t compile_local_t;
DECLARE_HASHMAP(compile_locals, compile_locals_t, compile_local_t);

typedef struct ffi_decl_t ffi_decl_t;
DECLARE_HASHMAP(ffi_decls, ffi_decls_t, ffi_decl_t);

typedef struct shadow_entry_t shadow_entry_t;
DECLARE_HASHMAP(shadow_map, shadow_map_t, shadow_entry_t);

typedef struct callback_entry_t callback_entry_t;
DECLARE_HASHMAP(callback_map, callback_map_t, callback_entry_t);

typedef struct holder_trace_t holder_trace_t;
DECLARE_HASHMAP(holder_traces, holder_traces_t, holder_trace_t);

typedef struct gc_helper_t gc_helper_t;
DECLARE_HASHMAP(gc_helpers, gc_helpers_t, gc_helper_t);

typedef struct per_module_state_t
{
  LLVMModuleRef module;
  LLVMDIBuilderRef di;
  LLVMMetadataRef di_unit;
  genned_strings_t strings;
  ffi_decls_t ffi_decls;
  const char* module_symbol;
  ast_t* pony_module;
} per_module_state_t;

typedef struct compile_frame_t
{
  LLVMValueRef fun;
  LLVMValueRef ctx;

  LLVMBasicBlockRef break_target;
  LLVMBasicBlockRef break_novalue_target;
  LLVMBasicBlockRef continue_target;
  LLVMBasicBlockRef error_target;
  // For a frame pushed by codegen_pushtry, the try or with block whose clause
  // it covers; NULL otherwise.
  ast_t* try_ast;

  compile_locals_t locals;
  // When this frame's scope ends, the lifetimes of its locals do not end.
  bool keeps_local_storage;
  // Locals bound in this scope while true get no lifetime intrinsics.
  bool omit_new_local_lifetimes;
  LLVMMetadataRef di_file;
  LLVMMetadataRef di_scope;
  struct compile_frame_t* function;
  LLVMValueRef gc_actor;
  LLVMValueRef gc_parent;
  // Facts about the method's AST that gengc.c uses. NULL until it is needed.
  struct gc_method_facts_t* gc_facts;
  // The static types of the function's values, and the places where the
  // collector can run. NULL if the function can't collect, and in a collecting
  // dispatch, which gives its polls their roots itself.
  struct gcroots_t* gc_roots;
  struct gc_site_t* gc_sites;
  // The code being generated runs after a `consume` of a field and before the
  // assignment that stores the field's next value. Until then, the field holds
  // an object that another actor may own. The verify pass rejects an error, a
  // `return`, a `break` or a `continue` that leaves the assignment before that
  // store.
  bool gc_field_consumed;
  // The method whose body this function frame generates, if any.
  reach_method_t* reach_method;
  // This is the frame of a loop for which gengc_poll returned true. Only set
  // while the body is generated.
  bool gc_loop_poll;
  // This is a collecting copy of a recursive method.
  bool gc_recursive_copy;
  // The last collecting call after which this copy needs neither its own frame
  // nor a poll. gc_tail_result is its result. gc_tail_dispatch is true if it
  // goes to a collecting dispatch.
  ast_t* gc_tail_call;
  LLVMValueRef gc_tail_result;
  bool gc_tail_dispatch;
  bool is_function;
  // True for lexical scope frames; false for loop and try frames, which do not
  // hold locals.
  bool is_scope;
  bool early_termination;
  bool bare_function;
  bool is_partial;
  uint16_t literal_mutation_exclusions;
  deferred_reification_t* reify;
  ast_t* mutate_ast;

  struct compile_frame_t* prev;
} compile_frame_t;

typedef enum
{
  REPORT_CASE,
  REPORT_TRACE,
  REPORT_STRUCT
} report_kind_t;

// An error that code generation has found and not reported yet. See
// codegen_hold_report. The strings are interned.
typedef struct held_report_t
{
  report_kind_t kind;

  // The match type of a case, the type to trace, or a struct.
  const char* type;

  // For a case, the type of its pattern. For a struct, the struct that it is
  // compared with. Otherwise NULL.
  const char* other_type;

  // For a case, the reified method that holds it. Otherwise NULL.
  const char* method;

  errorframe_t frame;
} held_report_t;

typedef struct compile_t
{
  pass_opt_t* opt;
  struct compile_method_t* gc_pending;
  reach_t* reach;
  genned_strings_t strings;
  ffi_decls_t ffi_decls;
  const char* filename;

  const char* str_builtin;
  const char* str_Bool;
  const char* str_I8;
  const char* str_I16;
  const char* str_I32;
  const char* str_I64;
  const char* str_I128;
  const char* str_ILong;
  const char* str_ISize;
  const char* str_U8;
  const char* str_U16;
  const char* str_U32;
  const char* str_U64;
  const char* str_U128;
  const char* str_ULong;
  const char* str_USize;
  const char* str_F32;
  const char* str_F64;
  const char* str_Pointer;
  const char* str_NullablePointer;
  const char* str_DoNotOptimise;
  const char* str_Array;
  const char* str_String;
  const char* str_Platform;
  const char* str_Main;
  const char* str_Env;

  const char* str_eq;

  const char* str_this;
  const char* str_create;
  const char* str__create;
  const char* str__init;
  const char* str__final;
  const char* str__event_notify;

  uint32_t trait_bitmap_size;

  LLVMCallConv callconv;
  LLVMLinkage linkage;
  LLVMContextRef context;
  LLVMTargetMachineRef machine;
  LLVMTargetDataRef target_data;
  LLVMModuleRef module;
  LLVMBuilderRef builder;
  LLVMDIBuilderRef di;
  LLVMMetadataRef di_unit;
  LLVMValueRef none_instance;
  LLVMValueRef primitives_init;
  LLVMValueRef primitives_final;
  LLVMValueRef numeric_sizes;

  LLVMTypeRef void_type;
  LLVMTypeRef i1;
  LLVMTypeRef i8;
  LLVMTypeRef i16;
  LLVMTypeRef i32;
  LLVMTypeRef i64;
  LLVMTypeRef i128;
  LLVMTypeRef f32;
  LLVMTypeRef f64;
  LLVMTypeRef intptr;

  LLVMTypeRef ptr;
  LLVMTypeRef descriptor_type;
  LLVMTypeRef field_descriptor;
  LLVMTypeRef object_type;
  LLVMTypeRef msg_type;
  LLVMTypeRef actor_pad;
  LLVMTypeRef trace_fn;
  LLVMTypeRef dispatch_fn;
  LLVMTypeRef get_behavior_name_fn;
  LLVMTypeRef final_fn;

  compile_frame_t* frame;

  per_module_state_t* per_module_states;
  size_t per_module_count;
  size_t current_module_index;

  // The number of constant objects codegen_place_in_constant_section has
  // renamed, used to give each a name unique across every module of the
  // program.
  size_t constant_object_count;

  bool runtime_bitcode_merged;

  // True if codegen attached PONY_ATTR_NOALLOC to a non-intrinsic Pony method
  // (excluding leaf intrinsics such as DoNotOptimise that make no Pony or
  // virtual calls).
  bool has_noalloc;

  // The search path directory whose libponyrt.bc ponyc merged, or NULL. It is
  // not NULL exactly when runtime_bitcode_merged is true.
  const char* merged_runtime_dir;

  // The program lib paths, in link order, which every link searches for
  // libraries and ponyc searches for the Pony runtime and crt objects.
  const char** lib_paths;
  size_t lib_path_count;

  mutate_state_t mutate;
  LLVMValueRef mutant_selector;
  LLVMValueRef mutate_enabled;
  LLVMValueRef coverage_counters;
  shadow_map_t shadow_map;
  bool x86_32;
  callback_map_t c_callbacks;

  // The trace function of each holder type whose trace tests the value's
  // run-time type, found by type and listed in request order.
  holder_traces_t holder_traces;
  holder_trace_t* holder_trace_first;
  holder_trace_t* holder_trace_last;

  // Generated mid-behavior GC helpers (gc_trace_frame and gc_finish_roots),
  // cached per module.
  gc_helpers_t gc_helpers;

  // The bodies of the generated trace functions exist, and no generated trace
  // function can be added.
  bool holder_traces_done;

  // The type that gentrace is generating a trace for with the fallback, as the
  // holder has it, or NULL (see takes_fallback in gentrace.c).
  ast_t* traced_type;

  // The errors that codegen_report_held will report.
  held_report_t* held_reports;
  size_t held_report_count;
  size_t held_report_alloc;

  // Indexed by trace mode (PONY_TRACE_MUTABLE, PONY_TRACE_IMMUTABLE,
  // PONY_TRACE_OPAQUE): the functions that trace any value with that mode
  // (TraceTag and TraceTagRouted for opaque), TupleWalk over a box, which the
  // runtime calls and which sites also pass as ponyint_trace_box's key, and
  // TupleWalkFields over a tuple's fields. Each is NULL until first needed;
  // gentrace_holder_bodies emits the bodies.
  LLVMValueRef trace_as_fn[3];
  LLVMValueRef trace_as_routed_fn[3];
  LLVMValueRef tuple_walk_fn[3];
  LLVMValueRef tuple_walk_fields_fn[3];

  // Indexed by trace mode: the functions that a send calls to trace an
  // argument whose holder is traced as an unknown val or mutable (TraceTop).
  // Unlike TraceAs, which walks a box through ponyint_trace_tuple, they call
  // TupleWalkFields after ponyint_trace_box returns true.
  LLVMValueRef trace_top_fn[3];
  LLVMValueRef trace_top_routed_fn[3];

  // The functions that test whether a tuple's elements match a tuple type,
  // one for each tuple type the box branch tests. gentrace_holder_bodies emits
  // their bodies and frees the list.
  struct tuple_matcher_t* tuple_matchers;
  size_t tuple_matcher_count;

  // The pairs of types for which bare_types_related in gentrace.c is
  // BARE_UNDECIDED. gentrace_holder_bodies frees the list.
  struct undecided_bare_t* undecided_bare;

  // Whether the type that genmatch.c matches has a bare type in it. If not, no
  // element of a tuple can be a bare value.
  bool match_bare;
} compile_t;

// Gives the runtime functions in c->module the attributes that the runtime
// guarantees but clang can't infer from its C source.
void codegen_set_runtime_attrs(compile_t* c);

// Merges the first libponyrt.bc on the search path that matches the target
// and records its directory in merged_runtime_dir. Returns true with nothing
// merged when no libponyrt.bc is for the target's architecture and OS, or
// when each libponyrt.bc for the target's architecture and OS is a near miss
// (see runtime_match_t) and static_runtime_serves_target is true. Returns
// false after reporting one error when each is a near miss and
// static_runtime_serves_target is false, or when the merge fails.
bool codegen_merge_runtime_bitcode(compile_t* c);

bool codegen_llvm_init();

void codegen_llvm_shutdown();

bool codegen_pass_init(pass_opt_t* opt);

void codegen_pass_cleanup(pass_opt_t* opt);

LLVMTargetMachineRef codegen_machine(LLVMTargetRef target, pass_opt_t* opt);

bool codegen_cpu_is_valid(const char* triple, const char* cpu);

char* codegen_filter_host_features(const char* triple, const char* features);

bool codegen(ast_t* program, pass_opt_t* opt);

bool codegen_gen_test(compile_t* c, ast_t* program, pass_opt_t* opt,
  pass_id last_pass);

// Frees the IR builder and the LLVM context. Call after
// codegen_dispose_modules, once nothing will use the builder, the context, or
// anything created in it.
void codegen_dispose_context(compile_t* c);

void codegen_cleanup(compile_t* c);

/**
 * Holds the error in `frame`, which it takes, until codegen_report_held. Code
 * generation goes through hash tables, so it finds errors in an order that can
 * differ between two hosts.
 *
 * Code generation can meet one place in the source more than once: in each
 * reification of a method, and in the copy of an inherited method that each
 * type has. So a case is reported once for each pair of reified match type and
 * pattern type, a trace once for each type to trace, and a struct once for each
 * struct that it is compared with. Of the errors for one of these, the one that
 * codegen_report_held would report first stays.
 *
 * If the order of the two types in an error has no meaning, the caller puts
 * them in order with codegen_order_types before it makes the frame. Then the
 * text doesn't depend on which type came first, and a pair of structs is
 * reported once.
 *
 * `other_type` and `method` can be NULL. See held_report_t.
 */
void codegen_hold_report(compile_t* c, report_kind_t kind, ast_t* type,
  ast_t* other_type, const char* method, errorframe_t* frame);

/**
 * Puts two types in the order that codegen_report_held uses for names of types.
 */
void codegen_order_types(compile_t* c, ast_t** a, ast_t** b);

/**
 * Whether code generation has found an error, held or reported.
 */
bool codegen_has_errors(compile_t* c);

/**
 * Reports the held errors, in the order of their places in the source and then
 * of their types and methods.
 */
void codegen_report_held(compile_t* c);

void codegen_dispose_modules(compile_t* c);

// Gives every defined function the target CPU and features, and the sanitizer
// attributes of the runtime bitcode, so that LLVM can inline the merged
// runtime into Pony code.
void codegen_stamp_target_attrs(compile_t* c);

// Places a global the compiler emits as a constant object in the target's
// constant section (see target_constant_section). A private or internal global
// becomes a hidden global with a unique name: ThinLTO won't import a function
// that refers to a local global with a section.
void codegen_place_in_constant_section(compile_t* c, LLVMValueRef global);

// Places a type descriptor, which has external linkage, in the target's
// descriptor section (see target_descriptor_section).
void codegen_place_in_descriptor_section(compile_t* c, LLVMValueRef global);

void codegen_switch_module(compile_t* c, size_t index);

size_t codegen_create_per_module_state(compile_t* c, const char* mod_sym,
  ast_t* module);

void codegen_init_modules(compile_t* c, ast_t* program);

size_t codegen_module_index_for_module(compile_t* c, ast_t* module);

LLVMValueRef codegen_resolve_function(compile_t* c, LLVMValueRef fn);

LLVMValueRef codegen_resolve_global(compile_t* c, LLVMValueRef global);

LLVMValueRef codegen_addfun(compile_t* c, const char* name, LLVMTypeRef type,
  bool pony_abi);

void codegen_use_c_abi(compile_t* c, LLVMValueRef fun);

// Returns the function that C must call to call the Pony method `fun`: a wrapper
// where the two conventions can differ or, if `returns_none` is true, where
// `fun` returns the None instance and C expects no result. Otherwise it returns
// `fun` itself. Set the extension of `fun`'s result first.
LLVMValueRef codegen_c_callback(compile_t* c, LLVMValueRef fun,
  bool returns_none);

/**
 * Tell the link-time \noalloc\ check to check `fun`. Does not set
 * `c->has_noalloc`; callers marking non-intrinsic methods that can make Pony
 * or virtual calls must also set `c->has_noalloc = true`.
 */
void codegen_mark_noalloc_fun(compile_t* c, LLVMValueRef fun);

/**
 * Tell the link-time \noalloc\ check to skip `call`: each function that it can
 * run can't allocate, only traps, has PONY_ATTR_NEEDS_FFI, or gets its own
 * check. The check can't see that for a call through a vtable.
 */
void codegen_mark_noalloc_call(compile_t* c, LLVMValueRef call);

void codegen_startfun(compile_t* c, LLVMValueRef fun, LLVMMetadataRef file,
  LLVMMetadataRef scope, deferred_reification_t* reify, bool bare);

void codegen_finishfun(compile_t* c);

void codegen_pushscope(compile_t* c, ast_t* ast);

/** Push a scope whose debug info names the file that ast was written in,
 * which can differ from the file of the function being generated.
 */
void codegen_pushscope_in_source(compile_t* c, ast_t* ast);

void codegen_popscope(compile_t* c);

/** Mark the visible local named name that decl declared as alive and emit a
 * lifetime start intrinsic if it was not already alive, unless it was
 * registered with omit_new_local_lifetimes set on its scope frame. Matches
 * decl with the same rules as codegen_getlocal.
 */
void codegen_local_lifetime_start(compile_t* c, const char* name, ast_t* decl);

/** Mark the visible local named name that decl declared as alive without
 * emitting a lifetime start intrinsic, which would end the value it holds.
 * Matches decl with the same rules as codegen_getlocal.
 */
void codegen_local_lifetime_resume(compile_t* c, const char* name,
  ast_t* decl);

/** Mark the visible local named name that decl declared as no longer alive and
 * emit a lifetime end intrinsic if it was alive. Matches decl with the same
 * rules as codegen_getlocal.
 */
void codegen_local_lifetime_end(compile_t* c, const char* name, ast_t* decl);

void codegen_scope_lifetime_end(compile_t* c);

typedef struct codegen_local_lifetime_state_t
{
  compile_local_t** alive;
  size_t count;
} codegen_local_lifetime_state_t;

/** Save and restore local lifetime flags across mutually exclusive branches
 * where codegen emits the same AST. codegen_local_lifetime_restore marks locals
 * declared after save as not alive. Do not pop any frame active at save until
 * after the final restore. Call codegen_local_lifetime_free on every exit path
 * after save.
 */
void codegen_local_lifetime_save(compile_t* c,
  codegen_local_lifetime_state_t* state);

void codegen_local_lifetime_restore(compile_t* c,
  const codegen_local_lifetime_state_t* state);

void codegen_local_lifetime_free(codegen_local_lifetime_state_t* state);

LLVMMetadataRef codegen_difile(compile_t* c);

/** The debug info file for source. If source has no file name, as when it is
 * read from a string, the file has an empty name.
 */
LLVMMetadataRef codegen_difile_of(compile_t* c, source_t* source);

LLVMMetadataRef codegen_discope(compile_t* c);

void codegen_pushloop(compile_t* c, LLVMBasicBlockRef continue_target,
  LLVMBasicBlockRef break_target, LLVMBasicBlockRef break_novalue_target);

void codegen_poploop(compile_t* c);

void codegen_pushtry(compile_t* c, LLVMBasicBlockRef error_target,
  ast_t* try_ast);

void codegen_poptry(compile_t* c);

void codegen_debugloc(compile_t* c, ast_t* ast);

/** The alloca for the visible local named name that decl declared, or NULL if
 * there is none. A same-named local from another declaration, such as the
 * caller's local when decl is in a default argument, does not match. A NULL
 * decl finds a parameter or the receiver.
 */
LLVMValueRef codegen_getlocal(compile_t* c, const char* name, ast_t* decl);

/** Record alloca as the local named name in the nearest enclosing scope frame
 * (walking past loop and try frames). decl is the declaration that made it, or
 * NULL for a parameter or the receiver. When the target scope frame has
 * omit_new_local_lifetimes set, codegen emits no lifetime intrinsics for this
 * local.
 */
void codegen_setlocal(compile_t* c, const char* name, LLVMValueRef alloca,
  ast_t* decl);

LLVMValueRef codegen_ctx(compile_t* c);

void codegen_setctx(compile_t* c, LLVMValueRef ctx);

LLVMValueRef codegen_fun(compile_t* c);

LLVMBasicBlockRef codegen_block(compile_t* c, const char* name);

// Ends the current block with a trap.
void codegen_trap(compile_t* c);

LLVMValueRef codegen_call(compile_t* c, LLVMTypeRef fun_type, LLVMValueRef fun,
  LLVMValueRef* args, size_t count, bool pony_abi);

LLVMValueRef codegen_string(compile_t* c, const char* str, size_t len);

const char* suffix_filename(compile_t* c, const char* dir, const char* prefix,
  const char* file, const char* extension);

PONY_EXTERN_C_END

#endif
