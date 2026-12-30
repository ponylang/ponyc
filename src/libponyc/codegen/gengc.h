#ifndef CODEGEN_GENGC_H
#define CODEGEN_GENGC_H

#include "codegen.h"

PONY_EXTERN_C_BEGIN

void gengc_free_liveness(struct gc_liveness_t* liveness);
bool gengc_contains_pointer(LLVMTypeRef type);

// Emits the check that goes before a store of a value of the given type to
// dest, where dest is a field of a struct or memory that a Pointer refers to.
// Such memory can be memory that Pony did not allocate. The check turns off
// collection during behaviors for the running actor when it is. Emits nothing
// when the type holds no pointer.
void gengc_native_store(compile_t* c, LLVMTypeRef type, LLVMValueRef dest);

bool gengc_noncapturing_ffi(compile_t* c, const char* name);
bool gengc_borrowed_address(compile_t* c, ast_t* expr);
void gengc_pointer_result(compile_t* c, ast_t* expr, LLVMValueRef value);

// True if m (or its head instantiation, if m is a subordinate) gets a
// collecting copy: it is a `fun` that may allocate and isn't excluded from
// collecting copies, and it has a loop, is recursive, or calls a method that
// gets a collecting copy.
bool gengc_method_has_copy(compile_t* c, reach_type_t* t, reach_method_t* m);

// True if m (or its head instantiation, if m is a subordinate) is in a cycle
// of recorded calls between methods that get collecting copies. Valid once
// gengc_method_has_copy has returned true for m.
bool gengc_method_recursive(reach_method_t* m);

// True if the current method's reach data records a call to (t, m).
bool gengc_call_recorded(compile_t* c, reach_type_t* t, reach_method_t* m);

// Polls at the top of a `while` or `repeat` body. Returns false, and emits
// nothing, if the current function doesn't collect or the roots there can't be
// traced.
bool gengc_poll(compile_t* c, ast_t* loop);

// Starts generating the body of m's collecting copy. If m is recursive, polls
// before the first statement of body; if the roots there can't be traced, no
// call in body runs a collecting copy.
void gengc_start_copy(compile_t* c, reach_method_t* m, ast_t* body);

// Polls before a recursive collecting copy returns value, so that the garbage
// it made after its last poll can be collected while the recursion unwinds.
// value is the value of expr, has the type `type` (the method's declared
// result type when type is NULL), and isn't wrapped for a partial function. If
// the value of expr isn't needed, value can be anything, and isn't a root. If
// expr is a branch and the method always returns `this` or the same parameter,
// that's a root too. May emit nothing.
void gengc_exit_poll(compile_t* c, LLVMValueRef value, ast_t* expr,
  ast_t* type);

// Polls in a collecting dispatch for m, after a call that doesn't poll before
// it returns value. parent is the dispatch's last parameter. Emits nothing if
// value can't be traced. m isn't partial.
void gengc_dispatch_poll(compile_t* c, LLVMValueRef parent, LLVMValueRef value,
  reach_method_t* m);

// Polls before a recursive collecting copy returns an error. Emits nothing in
// other functions.
void gengc_error_exit_poll(compile_t* c);

// True if construct should poll at the end of each branch: it is an `if`,
// `match` or `try` in a recursive collecting copy, and nothing after it needs
// the copy's frame before the copy returns.
bool gengc_polls_branches(compile_t* c, ast_t* construct);

LLVMValueRef gengc_call(compile_t* c, ast_t* site, reach_type_t* t,
  reach_method_t* m, LLVMValueRef* args, unsigned n);

PONY_EXTERN_C_END

#endif
