#ifndef TYPE_LOOKUP_H
#define TYPE_LOOKUP_H

#include <platform.h>
#include "reify.h"
#include "../ast/ast.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

// Find a member of a type by name. Reports an error when not found. Also
// returns NULL, after reporting that error, for a found method whose default
// argument doesn't type-check. Asserts if the type is a kind that cannot have
// members.
deferred_reification_t* lookup(pass_opt_t* opt, ast_t* from, ast_t* type,
  const char* name);

// Find a member of a type by name, returning NULL when the type has no
// such member or cannot have members. Reports no errors of its own, but a
// found method whose default argument doesn't type-check reports that error
// and also gives NULL.
deferred_reification_t* lookup_try(pass_opt_t* opt, ast_t* from, ast_t* type,
  const char* name, bool allow_private);

// The methods of the method group holding `fun->ast` that a call with method
// type arguments `typeargs` (NULL when the call has none) can run, judged
// before full instantiation: in declaration order, each specialization whose
// guard is true or undecided, up to and including the first true one, then the
// default method if no guard is true. For a method outside a method group, the
// list holds only that method. The method ASTs stay valid after `fun` is
// freed. Free the list with astlist_free.
astlist_t* lookup_reachable_methods(pass_opt_t* opt,
  deferred_reification_t* fun, ast_t* typeargs);

// Whether `type`, a nominal type or an arrow with a nominal type on the right,
// has a member named `name`. Returns false for any other kind of type. When
// `lookup` returns NULL for a type that has the member, it has already
// reported why, for example a default argument that doesn't type-check.
bool lookup_has_member(ast_t* type, const char* name);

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
