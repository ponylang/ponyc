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

// An error message and the node it is for.
typedef struct consumed_field_error_t
{
  ast_t* at;
  const char* message;
} consumed_field_error_t;

// `field` is the TK_FVARREF that a TK_CONSUME consumes. Free the result with
// consumed_field_free.
consumed_field_t* consumed_field_new(ast_t* field);

void consumed_field_free(consumed_field_t* f);

// Why the method that consumed the field can't use `fvar`, a TK_FVARREF: it has
// the name of the consumed field, and its object can have the same type, so it
// can be the same field. NULL if it can use it.
const char* consumed_field_use_error(const consumed_field_t* f, ast_t* fvar);

// Why the method that consumed the field can't write the assignment target
// `target`: it can be the consumed field, or the local, the parameter or a
// `var` field that the consumed field was reached through. NULL if it can.
const char* consumed_field_write_error(const consumed_field_t* f,
  ast_t* target);

// Returns true and sets `error` if the method that consumed the field can't run
// `consume`, a TK_CONSUME: it can consume the same field, or `this`, the local,
// the parameter or a `var` field that the consumed field was reached through.
bool consumed_field_consume_error(const consumed_field_t* f, ast_t* consume,
  consumed_field_error_t* error);

// Returns true and sets `error` if the method that consumed the field can't
// call `method_ref`, a reference to a method with its type arguments, if any.
// Everything that a method does happens after the consume, so the order of the
// code in it doesn't matter.
bool consumed_field_call_error(consumed_field_t* f, pass_opt_t* opt,
  ast_t* method_ref, consumed_field_error_t* error);

// As consumed_field_call_error, for `arg`, a default argument copied into a
// call that has no argument for the parameter. Codegen evaluates the copy, but
// the language runs the default of the receiver's own method
// (ponylang/ponyc#7243). So both have to be safe. For an intersection, one
// member with a safe default is enough.
bool consumed_field_default_arg_error(consumed_field_t* f, pass_opt_t* opt,
  ast_t* arg, consumed_field_error_t* error);

PONY_EXTERN_C_END

#endif
