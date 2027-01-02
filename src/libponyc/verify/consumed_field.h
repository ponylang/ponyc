#ifndef VERIFY_CONSUMED_FIELD_H
#define VERIFY_CONSUMED_FIELD_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

// The rules for code that runs after a `consume` of a `var` field and before
// the assignment that encloses the `consume` writes the field again. The rules
// don't depend on the path the code is on: the caller decides whether the field
// is consumed there.

// A `var` field that a method consumes, and what is known about the methods
// that it calls while the field is consumed.
typedef struct consumed_field_t consumed_field_t;

// Why code can't run while a field is consumed.
typedef enum consumed_field_error_kind_t
{
  CONSUMED_FIELD_NO_ERROR,
  // It uses a field that can be the consumed one.
  CONSUMED_FIELD_USE,
  // It writes something that the consumed field was reached through, or gives C
  // the address of it.
  CONSUMED_FIELD_PARENT_WRITE,
  // It consumes something that the consumed field was reached through.
  CONSUMED_FIELD_PARENT_CONSUME,
  // It refers to a method of a trait or an interface, or a method group with an
  // indeterminate iftype specialization guard, so the method that runs isn't
  // known.
  CONSUMED_FIELD_UNKNOWN_METHOD,
  // It is a value that C gets and that is a bare lambda for some type
  // arguments, so the code that C can call isn't known.
  CONSUMED_FIELD_UNKNOWN_BARE_LAMBDA,
  // An iftype condition in called code is indeterminate, so the compiler can't
  // tell which branch runs.
  CONSUMED_FIELD_INDETERMINATE_IFTYPE,
  // Internal error: it refers to a method that its receiver doesn't have. The
  // check also uses this when it stops at a limit, but doesn't report it then.
  CONSUMED_FIELD_UNRESOLVED_METHOD
} consumed_field_error_kind_t;

// The kind of an error and the node that has it. The node can be in called
// code. It is:
// - a TK_FVARREF for CONSUMED_FIELD_USE
// - a TK_FVARREF or a TK_VARREF for CONSUMED_FIELD_PARENT_WRITE
// - a TK_CONSUME for CONSUMED_FIELD_PARENT_CONSUME
// - a method reference for CONSUMED_FIELD_UNKNOWN_METHOD and
//   CONSUMED_FIELD_UNRESOLVED_METHOD
// - an FFI argument, or an expression that gives one its value, for
//   CONSUMED_FIELD_UNKNOWN_BARE_LAMBDA
// - a TK_IFTYPE_SET for CONSUMED_FIELD_INDETERMINATE_IFTYPE
typedef struct consumed_field_error_t
{
  ast_t* at;
  consumed_field_error_kind_t kind;
} consumed_field_error_t;

// `field` is the TK_FVARREF that a TK_CONSUME consumes. Free the result with
// consumed_field_free.
consumed_field_t* consumed_field_new(ast_t* field);

void consumed_field_free(consumed_field_t* f);

// Returns true and sets `error` if the method that consumed the field can't use
// `fvar`, a TK_FVARREF: it has the name of the consumed field, and its object
// can have the same type, so it can be the same field.
bool consumed_field_use_error(const consumed_field_t* f, ast_t* fvar,
  consumed_field_error_t* error);

// Returns true and sets `error` if the method that consumed the field can't
// write `target`, an assignment target or the operand of an `addressof` that C
// gets: it can be the consumed field, or the local, the parameter or a `var`
// field that the consumed field was reached through.
bool consumed_field_write_error(const consumed_field_t* f, ast_t* target,
  consumed_field_error_t* error);

// Returns true and sets `error` if the method that consumed the field can't run
// `consume`, a TK_CONSUME: it can consume the same field, or `this`, the local,
// the parameter or a `var` field that the consumed field was reached through.
bool consumed_field_consume_error(const consumed_field_t* f, ast_t* consume,
  consumed_field_error_t* error);

// Returns true and sets `error` if the method that consumed the field can't
// call `method_ref`, a reference to a method with its type arguments, if any.
// Everything that a method does happens after the consume, so any use of the
// field in code that can run is an error. Code that can't run for the type
// arguments of the call doesn't count.
bool consumed_field_call_error(consumed_field_t* f, pass_opt_t* opt,
  ast_t* method_ref, consumed_field_error_t* error);

// As consumed_field_call_error, for the eq method of `pattern`, a part of a
// pattern that visit_value_patterns gives.
bool consumed_field_pattern_error(consumed_field_t* f, pass_opt_t* opt,
  ast_t* pattern, consumed_field_error_t* error);

// As consumed_field_call_error, for the default arguments that can run for
// `arg`, which stands for an argument that a call omits: a default argument
// copied into the call, or a TK_OMITTEDARG. For an intersection, one member
// with a safe default is enough.
bool consumed_field_default_arg_error(consumed_field_t* f, pass_opt_t* opt,
  ast_t* arg, consumed_field_error_t* error);

// As consumed_field_call_error, for `arg`, an argument of an FFI call or the
// last expression of one. C can call a bare lambda that it gets, including one
// from a branch of `arg`. Both branches of iftype expressions in `arg` are
// checked, matching the consuming method, while called bare-lambda bodies still
// skip dead iftype branches. A value whose type is only a bare-lambda type has
// no error: C can also get a callback only to unregister it.
bool consumed_field_ffi_arg_error(consumed_field_t* f, pass_opt_t* opt,
  ast_t* arg, consumed_field_error_t* error);

PONY_EXTERN_C_END

#endif
