#ifndef CODEGEN_GENGC_H
#define CODEGEN_GENGC_H

#include "codegen.h"

PONY_EXTERN_C_BEGIN

void gengc_free_frame(compile_frame_t* frame);
bool gengc_contains_pointer(LLVMTypeRef type);

// Lets the function being generated for the method m of t collect, unless m is
// \noalloc\. The function is a collecting copy, or the handler of a behavior or
// of an actor's constructor. Its parameters must have their slots already.
void gengc_start_function(compile_t* c, reach_type_t* t, reach_method_t* m);

// Lets the collecting dispatch being generated collect. parent is its last
// parameter. Call this before generating the first arm.
void gengc_start_dispatch(compile_t* c, LLVMValueRef parent);

// Finds the roots of every poll and collecting call in the function that has
// just been generated, and gives them to the collector. A call whose roots
// aren't known becomes an ordinary call, and such a poll goes away.
void gengc_finish(compile_t* c);

// gengc_value, gengc_reified_value, gengc_new_value, gengc_owned_value,
// gengc_owned_receiver, gengc_not_root and gengc_local record what gengc_finish
// uses. They record nothing in a function that doesn't collect.

// value is the value of expr. It can be NULL or one of the GEN_ constants.
// Returns what the code after expr has to use as its value.
LLVMValueRef gengc_value(compile_t* c, LLVMValueRef value, ast_t* expr);

// Like gengc_value, for a value that has the reified type `type`. The caller
// keeps type.
LLVMValueRef gengc_reified_value(compile_t* c, LLVMValueRef value, ast_t* type);

// Like gengc_reified_value, but gives the type to a new name for value. Code
// that uses value under its old name keeps the type that value has there.
LLVMValueRef gengc_new_value(compile_t* c, LLVMValueRef value, ast_t* type);

// Like gengc_new_value, for an argument that a call passes to a parameter of
// the type `type`, or the result of a call to a method that returns `type`. The
// new name gets the type that a `consume` of a variable of that type gives. It
// tells the collector that the actor still owns each iso in value. If there is
// no such type, the new name has no type, and nothing collects while it is in
// use.
LLVMValueRef gengc_owned_value(compile_t* c, LLVMValueRef value, ast_t* type);

// The same for the receiver of a call to m, a method of t.
LLVMValueRef gengc_owned_receiver(compile_t* c, LLVMValueRef value,
  reach_type_t* t, reach_method_t* m);

// Returns what the code after a chained call has to use as the value of its
// receiver. Call this after generating the arguments and before generating the
// call, because the receiver is still in use when the call collects.
LLVMValueRef gengc_chain_result(compile_t* c, LLVMValueRef receiver);

// Returns the address of slot, the slot of a local variable, for an
// `addressof`. Call this where the `addressof` runs. gcroots_take_address
// (gcroots.h) says what has to come before it.
LLVMValueRef gengc_take_address(compile_t* c, LLVMValueRef slot);

// value is never a root. It is a pointer that code generation made and that
// isn't an object, such as a descriptor.
void gengc_not_root(compile_t* c, LLVMValueRef value);

// slot is the alloca of the local variable that decl declares.
void gengc_local(compile_t* c, ast_t* decl, LLVMValueRef slot);

// The value of a parameter or `this`, which is the LLVM parameter at index. In
// a function that collects, each call gives a different LLVM value if the type
// contains a pointer, because a read before a `consume` and the `consume`
// itself have different types.
LLVMValueRef gengc_param(compile_t* c, const char* name, unsigned index);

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
// collecting copy: it is a `fun` that isn't excluded from collecting copies,
// and it has a loop, is recursive, or has a call that reaches a method with a
// collecting copy. That can be the method that evaluates a default argument.
bool gengc_method_has_copy(compile_t* c, reach_type_t* t, reach_method_t* m);

// True if m (or its head instantiation, if m is a subordinate) is in a cycle
// of recorded calls between methods that get collecting copies. Valid once
// gengc_method_has_copy has returned true for m.
bool gengc_method_recursive(reach_method_t* m);

// The method whose collecting copy a collecting dispatch for m calls for the
// concrete type sub. That is what gencall_gc_concrete returns. NULL if the
// dispatch has to call an ordinary method, because there is no copy, or because
// calling the copy could keep the calls to the copies of other types from being
// jumps.
reach_method_t* gengc_arm_copy(compile_t* c, reach_type_t* sub,
  reach_method_t* m);

// True if the current method's reach data records a call to (t, m).
bool gengc_call_recorded(compile_t* c, reach_type_t* t, reach_method_t* m);

// Polls at the top of a `while` or `repeat` body. Returns false, and emits
// nothing, if the current function doesn't collect, or if a field is consumed
// and not yet assigned again. After it returns true, gengc_finish can still
// remove the poll.
bool gengc_poll(compile_t* c);

// Starts generating the body of m's collecting copy. If m is recursive, polls
// before the first statement.
void gengc_start_copy(compile_t* c, reach_method_t* m);

// Polls before a recursive collecting copy returns value, so that the garbage
// it made after its last poll can be collected while the recursion unwinds.
// value is the value of expr, has the type `type` (the method's declared
// result type when type is NULL), and isn't wrapped for a partial function. If
// the value of expr isn't needed, value can be anything. May emit nothing.
// Returns what the code after this has to use as the value.
LLVMValueRef gengc_exit_poll(compile_t* c, LLVMValueRef value, ast_t* expr,
  ast_t* type);

// Polls in a collecting dispatch for m, after a call that doesn't poll before
// it returns value. gengc_start_dispatch has to have run. m isn't partial.
// gengc_finish removes the poll if value can't be traced. Returns what the code
// after this has to use as the value.
LLVMValueRef gengc_dispatch_poll(compile_t* c, LLVMValueRef value,
  reach_method_t* m);

// Polls before a recursive collecting copy returns an error. Emits nothing in
// other functions.
void gengc_error_exit_poll(compile_t* c);

// True if construct should poll at the end of each branch: it is an `if`,
// `match` or `try` in a recursive collecting copy, and nothing after it needs
// the copy's frame before the copy returns.
bool gengc_polls_branches(compile_t* c, ast_t* construct);

// Makes a collecting call, to the collecting copy of m or to a collecting
// dispatch. Returns NULL if the caller has to make an ordinary call. In a
// recursion, it can also make an ordinary call, which runs in place of the
// collecting one when too little of the stack is left. site is the call's AST
// node, or NULL for a call that isn't one in the source: the `eq` of a value
// pattern, or a default argument. The other arguments are those of
// gencall_ordinary. gengc_finish makes the call ordinary if it can't find the
// roots.
LLVMValueRef gengc_call(compile_t* c, ast_t* site, reach_type_t* t,
  reach_method_t* m, const char* method_name, LLVMValueRef* args, unsigned n);

PONY_EXTERN_C_END

#endif
