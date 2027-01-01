#ifndef CODEGEN_GENCALL_H
#define CODEGEN_GENCALL_H

#include <platform.h>
#include "codegen.h"

PONY_EXTERN_C_BEGIN

void gen_send_message(compile_t* c, reach_method_t* m, LLVMValueRef args[],
  ast_t* args_ast);

/// The function pointer for `address`, the addressof expression of a method.
LLVMValueRef gen_funptr(compile_t* c, ast_t* address);

// True if gen_call compiles this call to inline instructions instead of a
// method call.
bool gencall_is_inline(pass_opt_t* opt, deferred_reification_t* reify,
  ast_t* call);

// True if call creates a primitive with a constructor that does nothing.
bool gencall_creates_primitive(pass_opt_t* opt, ast_t* call);

// The value of the default argument for parameter `index` of `m`, a method of
// the concrete type `t`. Reach has to have added the method that evaluates it.
LLVMValueRef gencall_default_arg(compile_t* c, reach_type_t* t,
  reach_method_t* m, size_t index);

// True if gen_call can route a call of method m on a receiver of type t to a
// collecting copy or a collecting dispatch. Doesn't exclude calls gen_call
// compiles inline; see gencall_is_inline.
bool gencall_gc_routable(reach_type_t* t, reach_method_t* m);

// Calls the ordinary method m on a receiver of type t, directly or through the
// vtable. method_name is the name that the call uses. args holds n values with
// the types that m takes: the receiver, then the arguments. m isn't a bare
// method. Returns what the function returns, before a check for an error.
LLVMValueRef gencall_ordinary(compile_t* c, reach_type_t* t, reach_method_t* m,
  const char* method_name, LLVMValueRef* args, unsigned n);

// True if t is a class, actor or primitive.
bool gencall_is_concrete(reach_type_t* t);

// The method of the concrete type sub that a collecting dispatch for the
// abstract method m would call directly, or NULL if there is none. Doesn't
// check whether that method gets a collecting copy. Returns the instantiation
// for m->cap rather than its head instantiation because `default_args` are
// stored per capability.
reach_method_t* gencall_gc_concrete(compile_t* c, reach_type_t* sub,
  reach_method_t* m);

// The same as gencall_gc_concrete, but NULL if that method has no collecting
// copy.
reach_method_t* gencall_gc_target(compile_t* c, reach_type_t* sub,
  reach_method_t* m);

// The function that runs the collecting copy of the abstract method m that fits
// the receiver, or the ordinary method if there is none. Returns NULL if no
// receiver has a copy. loop_polls is true if gengc_poll returned true for a
// loop around the call. Then it also returns NULL if t has too many concrete
// subtypes. tail is true if the caller doesn't poll after the call. The
// dispatch then polls after each target that isn't a recursive copy, which
// polls itself.
LLVMValueRef gencall_gc_dispatch(compile_t* c, reach_type_t* t,
  reach_method_t* m, bool loop_polls, bool tail);

// True if an actor of each reach type that is the same type as the actor type t
// handles a message for t's behavior m. method_name is m's name in the source.
bool gencall_linked_actors_handle_message(compile_t* c, reach_type_t* t,
  reach_method_t* m, const char* method_name);

LLVMValueRef gencall_arg(compile_t* c, ast_t* call, ast_t* arg);

LLVMValueRef gen_call(compile_t* c, ast_t* ast);

/** Generate a call like gen_call. When the method reached declares a result
 * type narrower than the call's own, and that result is a machine word or a
 * tuple, the value keeps the method's declared result type and *narrow is set
 * to that type, which the caller frees. Otherwise *narrow is NULL and the
 * value is what gen_call returns.
 */
LLVMValueRef gen_call_narrow(compile_t* c, ast_t* ast, ast_t** narrow);

LLVMValueRef gen_pattern_eq(compile_t* c, ast_t* pattern,
  LLVMValueRef r_value, ast_t* r_type, bool emit_ror);

LLVMValueRef gen_ffi(compile_t* c, ast_t* ast);

/**
 * Returns false and reports an error at `arg` if `type` is a tuple, or a union
 * that is stored as one. `arg` is an argument of an FFI call or the value of an
 * iftype branch in one, and `type` is its reified type. Before reification,
 * ffi_type_ok accepts a type parameter and a union for which is_type_closed is
 * false. This check finds the tuples among them.
 */
bool gencall_ffi_arg_ok(compile_t* c, ast_t* arg, ast_t* type);

/**
 * Makes `func`, a Pony function that C can call, extend its result as C expects
 * for the Pony type `type`.
 */
void gencall_extend_c_result(compile_t* c, LLVMValueRef func, ast_t* type);

/**
 * Whether two declarations of one C function can have the LLVM types `type` and
 * `other_type`. They need the same number of parameters, and types of the same
 * sizes. If they don't match, reports an error at `ast`. `other_decl` is the
 * declaration that `other_type` is from, or NULL.
 */
bool gencall_ffi_types_match(compile_t* c, ast_t* ast, LLVMTypeRef type,
  LLVMTypeRef other_type, ast_t* other_decl);

LLVMValueRef gencall_runtime(compile_t* c, const char *name,
  LLVMValueRef* args, int count, const char* ret);

LLVMValueRef gencall_create(compile_t* c, reach_type_t* t, ast_t* call);

LLVMValueRef gencall_alloc(compile_t* c, reach_type_t* t, ast_t* call);

LLVMValueRef gencall_allocstruct(compile_t* c, reach_type_t* t);

LLVMTypeRef error_flag_type(compile_t* c, LLVMTypeRef real_type);

LLVMValueRef wrap_result(compile_t* c, LLVMValueRef value,
  LLVMValueRef is_error);

LLVMValueRef unwrap_result(compile_t* c, LLVMValueRef tuple);

LLVMValueRef unwrap_error(compile_t* c, LLVMValueRef tuple);

void gencall_memcpy(compile_t* c, LLVMValueRef dst, LLVMValueRef src,
  LLVMValueRef n);

void gencall_memmove(compile_t* c, LLVMValueRef dst, LLVMValueRef src,
  LLVMValueRef n);

void gencall_lifetime_start(compile_t* c, LLVMValueRef ptr);

void gencall_lifetime_end(compile_t* c, LLVMValueRef ptr);

PONY_EXTERN_C_END

#endif
