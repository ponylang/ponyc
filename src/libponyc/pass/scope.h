#ifndef PASS_SCOPE_H
#define PASS_SCOPE_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

/**
 * Marks the seq with its own scope wrapped around a lambda's capture value
 * (in PASS_SCOPE), a non-actor object literal's field initialiser (via
 * scope_object_field_inits in PASS_REFER), or an actor literal's consuming
 * capture (CONSUMING_CAPTURE_ANNOTATION in expr/lambda.h).
 */
#define FIELD_INIT_ANNOTATION "ponyint_field_init"

/**
 * Marks the seq of a for loop's iterator or a with block's initialiser. The
 * sugar pass moves that seq into an assignment, where its place no longer
 * shows that it is a sub-expression.
 */
#define MOVED_SUBEXPR_ANNOTATION "ponyint_moved_subexpr"

/**
 * Marks the seq of a with block's initialiser. The expr pass rejects one that
 * loses capability when aliased, and names it in the error for one without a
 * value.
 */
#define WITH_INITIALISER_ANNOTATION "ponyint_with_initialiser"

/**
 * Marks a seq that the scope pass gave its own scope because it is a
 * sub-expression that declares a local.
 */
#define SUBEXPR_SCOPE_ANNOTATION "ponyint_subexpr_scope"

/**
 * Marks the FIELD_INIT_ANNOTATION seq when that seq is around a lambda's
 * capture value.
 */
#define CAPTURE_VALUE_ANNOTATION "ponyint_capture_value"

/**
 * Inserts entries in scopes: type names, type parameters, field names, method
 * names, parameters and local variables. The import pass adds the names from
 * modules that are used without an alias, and the names pass adds the narrowed
 * type parameters of iftype conditions and guards.
 */
ast_result_t pass_scope(ast_t** astp, pass_opt_t* options);

/**
 * Make the narrowed type parameters of `ast`, if it is an iftype condition or a
 * method with a guard, and put them in scope. The subjects must be type
 * parameters or tuples of them, with their type aliases expanded. Call this
 * before the names that can be a narrowing are resolved. Returns AST_FATAL
 * after reporting an error for a subject or guard that isn't valid.
 */
ast_result_t scope_narrowings(pass_opt_t* opt, ast_t* ast);

/**
 * Whether ast is a sub-expression sequence that isn't the left side of an
 * assignment. A local declared in it is only visible in it. The names of a
 * `for`, a `with` or a `match` case can be a tuple, and those locals are
 * visible in the body, although this is true for the tuple's elements. Before
 * sugar, this is false for the iterator of a `for`, an initialiser of a `with`
 * and the value of an update like `x(i) = value`.
 */
bool scope_ends_locals(pass_opt_t* opt, ast_t* ast);

/**
 * Whether ast is the scope that the scope pass makes for a sub-expression, a
 * field initialiser or a capture value. The names of the locals declared in
 * such a scope end with it. False for a scope that the parser makes, such as
 * a default argument or a repeat condition.
 */
bool scope_is_subexpr_scope(pass_opt_t* opt, ast_t* ast);

/**
 * Scope the field initialisers of a non-actor object literal and check for
 * name clashes against its declared members. Call at or after PASS_REFER,
 * once provides types are resolved and `ast` is known not to be an actor.
 */
bool scope_object_field_inits(pass_opt_t* opt, ast_t* ast);

/**
* Import a module, either with a qualifying name or by merging it into the
* current scope.
*/
bool use_module(ast_t* ast, const char* path, ast_t* name,
  pass_opt_t* options);

PONY_EXTERN_C_END

#endif
