#ifndef CODEGEN_GCROOTS_H
#define CODEGEN_GCROOTS_H

#include <platform.h>
#include <llvm-c/Core.h>
#include "../ast/ast.h"
#include "../type/reify.h"

PONY_EXTERN_C_BEGIN

// Finds which values a function still needs after each point where the
// collector can run in it. Code generation records the static types of values
// as it makes them, and gcroots_analyse computes what is live in the finished
// function.
typedef struct gcroots_t gcroots_t;

// A value or a stack slot that is live after a site, and the static type to
// trace it with. The type is valid until gcroots_free. Other sites can share it,
// so the caller must not change it, free it or add it to another tree.
typedef struct gcroots_live_t
{
  LLVMValueRef value;
  bool is_slot;
  ast_t* type;
  // The expression that gave the value this type, or NULL if it isn't known.
  ast_t* expr;
} gcroots_live_t;

gcroots_t* gcroots_new();

void gcroots_free(gcroots_t* g);

// Gives value the static type `type`, which reify reifies if it isn't NULL.
// Returns the value to use from here on. A value has only one static type. If
// something before this point can need the one that it has now, because value
// is in use or there is a site since it got its type, this returns a new name
// for it. If owns_type is true, gcroots_free frees type. expr is the expression
// that has the value, or NULL. builder is where a new name starts.
LLVMValueRef gcroots_set_type(gcroots_t* g, LLVMBuilderRef builder,
  LLVMValueRef value, ast_t* type, deferred_reification_t* reify, ast_t* expr,
  bool owns_type);

// Returns a new name for value. The new name has no static type and no uses
// yet. Returns value itself if it can't refer to an object. builder is where
// the new name starts.
LLVMValueRef gcroots_new_name(gcroots_t* g, LLVMBuilderRef builder,
  LLVMValueRef value);

// Returns the address of slot, for an `addressof`. This reads the slot where
// builder is, and not where the address is used: in between, another argument
// of the same call can consume the local and assign it again. Code that keeps
// the address can use the slot later, and the roots don't show that. So if the
// slot can hold an object, the program has to call ponyint_gc_native_alias
// first. After that call, the actor doesn't collect during its behaviors.
LLVMValueRef gcroots_take_address(gcroots_t* g, LLVMBuilderRef builder,
  LLVMValueRef slot);

// Gives each value that has several names its first one again. What
// gcroots_live returned before is out of date after that.
void gcroots_drop_names(gcroots_t* g);

bool gcroots_has_type(gcroots_t* g, LLVMValueRef value);

// slot is the alloca of a local variable or a parameter of the static type
// `type`. If owns_type is true, gcroots_free frees type.
void gcroots_add_slot(gcroots_t* g, LLVMValueRef slot, ast_t* type,
  deferred_reification_t* reify, bool owns_type);

// value is never a root. It is a pointer that doesn't refer to an object, such
// as a descriptor or the address of a slot.
void gcroots_add_not_root(gcroots_t* g, LLVMValueRef value);

// The collector can run during call. Returns the index of the site.
size_t gcroots_add_site(gcroots_t* g, LLVMValueRef call);

// The call of a site, or NULL if code generation deleted it.
LLVMValueRef gcroots_site_call(gcroots_t* g, size_t site);

// Every block of fun must have a terminator.
void gcroots_analyse(gcroots_t* g, LLVMValueRef fun);

// True if something that is or may be live after the site might refer to an
// object, but has no known static type.
bool gcroots_has_unknown(gcroots_t* g, size_t site);

size_t gcroots_live_count(gcroots_t* g, size_t site);

// If the caller replaces the uses of a value with another value, a result from
// before that is out of date. Call this again to get the new value.
gcroots_live_t gcroots_live(gcroots_t* g, pass_opt_t* opt, size_t site,
  size_t index);

// True if the call of the site, or something that can run before it, uses the
// value or a part of it. index is that of a value and not of a slot.
bool gcroots_used_before(gcroots_t* g, size_t site, size_t index);

// The address that value was loaded from, or NULL if value isn't a load. For
// the content of a local variable or a parameter, that is its slot. value can
// be a name that gcroots_set_type or gcroots_new_name made for the load.
LLVMValueRef gcroots_loaded_from(LLVMValueRef value);

// True if the value was loaded from a slot that is also live after the site,
// and nothing can change the slot between the load and the call. index is that
// of a value and not of a slot.
bool gcroots_kept_by_slot(gcroots_t* g, size_t site, size_t index);

// Moves call and what follows it in its block to a new block, and returns that
// block. The old one has no terminator then.
LLVMBasicBlockRef gcroots_split_block(LLVMValueRef call);

PONY_EXTERN_C_END

#endif
