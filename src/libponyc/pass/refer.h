#ifndef PASS_REFER_H
#define PASS_REFER_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

/** The definition of the type alias that `ast` names in an expression, before
 * the refer pass resolves it: `Name` or `package.Name`. NULL if it doesn't name
 * a type alias, if the alias is private to another package, or if the compiler
 * built `ast` and it has its definition already.
 */
ast_t* refer_find_alias(ast_t* ast);

bool def_before_use(pass_opt_t* opt, ast_t* def, ast_t* use, const char* name);

/** Whether a reference to `def` that is the receiver of `method` only names
 * the type to construct, so that the call doesn't read the variable or field.
 * That holds when `def` is a local, a field or a lambda capture whose written
 * type is a class, actor, primitive, struct, trait or interface (directly or
 * through a type alias) with a constructor named `method`. It doesn't hold for
 * a type parameter, a viewpoint that doesn't simplify to one of those types,
 * or a local with no written type. The expr pass rejects a constructor call
 * on a trait or an interface. When `opt` is non-NULL, viewpoints whose origin
 * simplification was deferred past PASS_FLATTEN are re-reduced on a copy; pass
 * NULL to skip deferred-viewpoint re-reduction.
 *
 * Codegen must not read a receiver that this rule accepts, because the
 * variable or field can be unassigned or consumed: receiver_has_no_effects in
 * codegen/gencall.c skips such a receiver when it is a local, or a field of
 * `this`, a local or a parameter.
 */
bool refer_def_names_constructor(ast_t* def, ast_t* method, pass_opt_t* opt);

/** Whether `ref`, a reference to a local, is in the initialiser of that local.
 */
bool refer_in_own_initialiser(ast_t* ref);

/** Remove the parentheses around the receivers in the path to a field, such as
 * `((this).a).b`. In a tuple of paths, this changes each path. Once the scope
 * pass has recorded package names, parentheses around one stay, so that the
 * refer pass reports them as an error. `path` must not have been through the
 * refer pass.
 */
void refer_remove_path_parens(ast_t* path);

bool refer_reference(pass_opt_t* opt, ast_t** astp);
bool refer_dot(pass_opt_t* opt, ast_t* ast);
bool refer_qualify(pass_opt_t* opt, ast_t* ast);

/** When a local of a pattern or a guard counts in a `match` case body that
 * several cases share, before sugar copies the body into each of them.
 */
typedef enum shared_body_t
{
  /** If every one of these cases declares the name. If one doesn't, its copy
   * uses the outer variable.
   */
  SHARED_BODY_EVERY_CASE,

  /** If one of these cases declares the name. A caller that gives the use at
   * `site` another name before the copies are made needs this one. Every copy
   * gets that name, so a copy that uses the local would use the outer variable.
   */
  SHARED_BODY_ANY_CASE
} shared_body_t;

/** Returns whether `name`, used at `site`, may be something declared by an
 * object literal or a lambda that has `site` in it. In a field initialiser of
 * an object literal, that is a field written before the initialiser, a local
 * or lambda capture in it, or a method of an actor literal. In the body of a
 * method or a lambda, it is a parameter, a local, a field, a capture or a
 * method. A local counts wherever it could be visible once sugar and the scope
 * pass have run, except that `shared` has the rule for a shared `match` body.
 * Looks at each literal around `site`, `outermost` last, or at every one if
 * `outermost` is NULL. ast_get doesn't find these until the expr pass has
 * turned the literal into a class.
 */
bool literal_declares_at(pass_opt_t* opt, ast_t* site, ast_t* outermost,
  const char* name, shared_body_t shared);

/** Add an Info line to the last error if name would be visible at from, but a
 * field initialiser, a lambda capture value or a sub-expression that declares
 * it ended first. from is the use of name, or an object literal whose methods
 * use it; inits, if it is not NULL, is that literal's field initialisers or
 * captures. The line points at a declaration in inits if there is one;
 * otherwise at the last such declaration before from in the same method. It
 * never points into a block, a method or a lambda body that from is outside
 * of, and never at a scope that the parser makes, such as a repeat condition
 * or a default argument. Returns whether it added the line.
 */
bool refer_ended_local_info(pass_opt_t* opt, ast_t* inits, ast_t* from,
  const char* name);

/**
 * Whether a consume of a field, or of a direct earlier field or capture of an
 * object literal or lambda, inside `ast` can pair with `ast`: `ast` is an
 * assignment that the program writes. The assignments that the sugar pass
 * makes for a `for` loop's iterator or a `with` block's initialiser and those
 * that expr/lambda.c makes for an object literal's fields and captures can't.
 * Refer pairs each such consume with the nearest enclosing assignment that
 * can, and rejects the consume when it is on the left side of that assignment
 * or that assignment doesn't write the field. Passes after refer find the
 * same assignment for a consume as the nearest enclosing one that can pair.
 */
bool refer_can_pair_field_consume(pass_opt_t* opt, ast_t* ast);

ast_result_t pass_pre_refer(ast_t** astp, pass_opt_t* options);
ast_result_t pass_refer(ast_t** astp, pass_opt_t* options);

PONY_EXTERN_C_END

#endif
