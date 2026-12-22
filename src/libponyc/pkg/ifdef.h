#ifndef IFDEF_H
#define IFDEF_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

// Normalise the given ifdef condition to canonical form.
// Also used for use command guards.
// Includes replacing TK_*s with ifdef specific versions.
// Returns: true on success, false if condition can nver be true (does not
// report error for this).
bool ifdef_cond_normalise(ast_t** astp, pass_opt_t* opt);

// Evaluate the given ifdef or use guard condition for our build target.
// Returns: value of given condition.
bool ifdef_cond_eval(ast_t* ast, pass_opt_t* opt);

// The data models of the platforms that Pony supports. Values are combined into
// a set.
typedef enum
{
  DATA_MODEL_ILP32 = 1 << 0,
  DATA_MODEL_LLP64 = 1 << 1,
  DATA_MODEL_LP64 = 1 << 2,
  DATA_MODEL_ALL = DATA_MODEL_ILP32 | DATA_MODEL_LLP64 | DATA_MODEL_LP64
} data_model_t;

// The set of data models for which the given normalised condition can be true.
// Only the flags ilp32, llp64 and lp64 exclude a data model. Each use of any
// other flag is taken as one that can be true or false, also where the flag
// occurs twice.
int ifdef_data_models(ast_t* cond);

// Mark code that only the given set of data models can reach, so that
// data_models_at gives the right result after its ifdef is gone.
void data_models_mark(ast_t* ast, int models, pass_opt_t* opt);

// The set of data models that can reach the given node. It's empty if no data
// model satisfies the conditions around the node.
int data_models_at(ast_t* ast, pass_opt_t* opt);

// Find the FFI declaration for the given FFI call, if any.
// Returns: true on success, false on failure.
// On success out_decl contains the relevant declaration, or NULL if there
// isn't one.
bool ffi_get_decl(typecheck_t* t, ast_t* ast, ast_t** out_decl,
  pass_opt_t* opt);

// The condition of the `ifdef`s that the current code is in, including those
// that an object literal around it is written in. Returns NULL if there are
// none. If the ones in the literal contradict the ones around it, the result
// has only the ones in the literal. The caller frees the result with
// ast_free_unattached.
ast_t* ifdef_enclosing_cond(typecheck_t* t, pass_opt_t* opt);

// Whether the given method belongs to an object literal that is written in an
// `ifdef` for another build target. The method can still be in the program: the
// type of an `ifdef` with a literal in each branch is the union of the types of
// both. False for a literal in a default argument, because calls elsewhere can
// use that.
bool ifdef_excludes_method(ast_t* method, pass_opt_t* opt);

// Whether an FFI call with the given declaration, in the given method, is only
// for another build target: ifdef_excludes_method is true for the method, and
// the condition of the declaration is false. The C function might not exist in
// our target, or have another signature.
bool ifdef_excludes_ffi_call(ast_t* method, ast_t* decl, pass_opt_t* opt);

// Whether a parameter or the result of the given FFI declaration has the
// annotation `by_value`.
bool ffi_is_by_value(ast_t* decl, strtable_t* strtab);

PONY_EXTERN_C_END

#endif
