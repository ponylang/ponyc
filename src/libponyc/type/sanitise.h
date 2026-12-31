#ifndef SANITISE_H
#define SANITISE_H

#include <platform.h>
#include "../ast/ast.h"

typedef struct pass_opt_t pass_opt_t;

PONY_EXTERN_C_BEGIN

/** Point the type parameter references in `ast` whose parameter was collected
 * into `params` (see collect_type_params) at the collected parameter.
 */
void remap_collected_typeparams(ast_t* ast, ast_t* params);

/** Make each collected parameter its own type parameter, no longer bound to
 * the one it was made from. Call this once every reference that should name
 * a collected parameter has been pointed at it.
 */
void own_collected_typeparams(ast_t* params);


/** The type parameters that are in scope at a node: first those of the
 * enclosing entity, then those of the enclosing method. In a parameter type of
 * a lambda, the lambda's own come last. The other parts of a lambda that can
 * name its type parameters are only processed after it is an object literal,
 * where they are type parameters of a method.
 */
typedef struct typeparam_scope_t
{
  // The enclosing entity and method, or NULL.
  ast_t* entity;
  ast_t* method;

  astlist_t* params;

  // How many of `params` belong to the entity, and how many to the method.
  size_t entity_count;
  size_t method_count;
} typeparam_scope_t;

void typeparam_scope_init(typeparam_scope_t* scope, ast_t* ast);

void typeparam_scope_free(typeparam_scope_t* scope);

/** Collect all type parameters that are in scope at the given node, for use in
 * an internally created anonymous type.
 *
 * We want the programmer to be able to use in scope type parameters in object
 * literals and associated constructs. However, the corresponding anonymous
 * type is inherently in a different context, so the type parameters are no
 * longer valid.
 *
 * To fix this we automatically add type parameters to the anonymous type
 * corresponding to all type parameters in scope at the object literal
 * definition. The literal's class later drops the ones it doesn't mention
 * and that no type parameter declared in it shadows.
 *
 * In this process we produce both the type parameters to add to the anonymous
 * type and the type arguments to use on the create() call. The parameters are
 * rooted at a TK_TYPEPARAMS node and the arguments at a TK_TYPEARGS node. If
 * there are no type parameters in scope, then both produced nodes will be
 * TK_NONEs, which keeps our AST consistent. Both have the order of `params` in
 * typeparam_scope_t. Each collected parameter's data points at the parameter it
 * was made from until own_collected_typeparams is called on them. A parameter
 * made from a copy, such as an inherited method's or another literal's, records
 * the constraint that the original was declared with
 * (typeparam_record_written).
 */
void collect_type_params(ast_t* ast, ast_t** out_params, ast_t** out_args, pass_opt_t* opt);

/** Whether `ast` or any node inside it declares a type parameter whose name
 * is `name` or differs from it only by case. The narrowed type parameters an
 * iftype keeps don't count. Returns false if `ast` is NULL.
 */
bool declares_typeparam_named(ast_t* ast, const char* name, pass_opt_t* opt);

/** Produce a copy of the given type that is safe to use in an internally
 * created AST that will be run through passes again: the copy is recorded as
 * past the syntax pass, so the passes after it run on it where it is placed.
 * Type parameter and type alias references keep the definitions they refer to;
 * an anonymous type that receives the copy points the type parameter references
 * at its own parameters. The capability of a type parameter reference is worked
 * out again from the parameter's constraint. Its `!` or `^` is kept, because
 * the copy has to mean what the original means: a copy of `X!` without the `!`
 * would have X's capability, not the alias of that capability.
 *
 * The rules for written types (written_type.h) aren't checked on the copy, so
 * check the original where the program wrote it.
 */
ast_t* sanitise_type(ast_t* type, pass_opt_t* opt);


PONY_EXTERN_C_END

#endif
