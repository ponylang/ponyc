#ifndef PASS_SCOPE_H
#define PASS_SCOPE_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

/**
 * Marks the seq with its own scope that the scope pass wraps around a field
 * initialiser of a non-actor object literal, or a lambda's capture value. The
 * refer pass also puts it on the seq of an actor literal's consuming capture
 * (CONSUMING_CAPTURE_ANNOTATION in expr/lambda.h).
 */
#define FIELD_INIT_ANNOTATION "ponyint_field_init"

/**
 * Marks the seq of a for loop's iterator or a with block's initialiser. The
 * sugar pass moves that seq into an assignment, where its place no longer
 * shows that it is a sub-expression.
 */
#define MOVED_SUBEXPR_ANNOTATION "ponyint_moved_subexpr"

/**
 * Marks a seq that the scope pass gave its own scope because it is a
 * sub-expression that declares a local.
 */
#define SUBEXPR_SCOPE_ANNOTATION "ponyint_subexpr_scope"

/**
 * Marks the seq that the sugar pass wraps around a field initialiser of a
 * class, actor or struct when it moves the initialiser into each constructor.
 * The initialiser is not nested in the constructor: its locals are checked
 * against the type's names, not the constructor's. The scope pass makes the
 * seq a scope when the initialiser declares a local outside any nested scope.
 */
#define TYPE_FIELD_INIT_ANNOTATION "ponyint_type_field_init"

/**
 * Marks the FIELD_INIT_ANNOTATION seq when that seq is around a lambda's
 * capture value.
 */
#define CAPTURE_VALUE_ANNOTATION "ponyint_capture_value"

/**
 * Inserts entries in scopes. When this is complete, all scopes are fully
 * populated, including module imports, type names, type parameters in types,
 * field names, method names, type parameters in methods, parameters in methods,
 * and local variables.
 */
ast_result_t pass_scope(ast_t** astp, pass_opt_t* options);

/**
 * Whether ast is the scope that the scope pass makes for a sub-expression, a
 * field initialiser or a capture value. The names of the locals declared in
 * such a scope end with it. False for a scope that the parser makes, such as
 * a default argument or a repeat condition.
 */
bool scope_is_subexpr_scope(pass_opt_t* opt, ast_t* ast);

/**
 * Whether ast is the scope of a sub-expression, or of a field initialiser of a
 * named type or an actor object literal. Such a scope ends the names of its
 * locals. It doesn't end the effects of its code on other variables: their
 * statuses carry to the enclosing scope. False for the scope of a non-actor
 * object literal's field initialiser or a capture value, whose statuses the
 * refer pass carries out with the literal.
 */
bool scope_ends_names_only(pass_opt_t* opt, ast_t* ast);

/**
 * Build the narrowed type parameters of an iftype in the text of an object
 * literal or lambda, where that text is written. The scope pass runs on that
 * text again when the literal is expanded and keeps what this builds.
 */
bool scope_written_iftype(pass_opt_t* opt, ast_t* ast);

/**
* Import a module, either with a qualifying name or by merging it into the
* current scope.
*/
bool use_module(ast_t* ast, const char* path, ast_t* name,
  pass_opt_t* options);

PONY_EXTERN_C_END

#endif
