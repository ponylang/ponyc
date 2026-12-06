#ifndef TYPE_LOOKUP_H
#define TYPE_LOOKUP_H

#include <platform.h>
#include "reify.h"
#include "../ast/ast.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

// Find a member of a type by name. Reports an error when not found.
// Asserts if the type is a kind that cannot have members.
deferred_reification_t* lookup(pass_opt_t* opt, ast_t* from, ast_t* type,
  const char* name);

// Find a member of a type by name, returning NULL when the type has no
// such member or cannot have members. Reports no errors.
deferred_reification_t* lookup_try(pass_opt_t* opt, ast_t* from, ast_t* type,
  const char* name, bool allow_private);

// Check whether a type name for `def` is accessible from the current module.
// Returns false and, when `errors` is true, reports an error at `from` if
// `name` is private and `def` is defined in another module.
bool lookup_check_private_type(pass_opt_t* opt, ast_t* from, ast_t* def,
  const char* name, bool errors);

// Check whether a method name on `def` is accessible from the current module.
// Returns false and, when `errors` is true, reports an error at `from` if
// `name` is private and `def` is defined in another module.
bool lookup_check_private_method(pass_opt_t* opt, ast_t* from, ast_t* def,
  const char* name, bool errors);

// Look up a member (field or method) named `name` on type definition `def`.
// Unwraps a `TK_METHODGROUP` to its default method. Returns NULL when `def`
// has no such member.
ast_t* lookup_member_def(ast_t* def, const char* name);

PONY_EXTERN_C_END

#endif
