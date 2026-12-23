#ifndef PASS_REFER_H
#define PASS_REFER_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

bool def_before_use(pass_opt_t* opt, ast_t* def, ast_t* use, const char* name);

/** Whether a reference to `def` that is the receiver of `method` only names
 * the type to construct, so that the call doesn't read the variable or field.
 * That holds when `def` is a local, a field or a lambda capture whose written
 * type is a class, actor, primitive, struct, trait or interface (directly or
 * through a type alias) with a constructor named `method`. It doesn't hold for
 * a type parameter, a viewpoint that doesn't simplify to one of those types,
 * or a local with no written type. The expr pass rejects a constructor call
 * on a trait or an interface.
 *
 * Codegen must not read a receiver that this rule accepts, because the
 * variable or field can be unassigned or consumed: receiver_has_no_effects in
 * codegen/gencall.c skips such a receiver when it is a local, or a field of
 * `this`, a local or a parameter.
 */
bool refer_def_names_constructor(ast_t* def, ast_t* method);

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

/** Returns whether `name`, used at `site`, may be something declared by an
 * object literal that has `site` in a field initialiser: a field written before
 * that initialiser, a local or lambda capture in it, or a method of an actor
 * literal. A local counts wherever it could be visible once sugar and the scope
 * pass have run. Looks at each literal around `site`, `outermost` last, or at
 * every one if `outermost` is NULL. ast_get doesn't find a literal's fields and
 * methods, or the locals in an actor literal's field initialisers, until the
 * expr pass has turned the literal into a class.
 */
bool literal_declares_at(ast_t* site, ast_t* outermost, const char* name);

/** Give dst a scope that holds the statuses recorded on src. dst must not
 * have a scope yet. The scope only records statuses: a lookup from inside dst
 * finds the status there and the definition in an enclosing scope.
 */
void refer_copy_statuses(ast_t* dst, ast_t* src);

/** Give dst a scope that holds the statuses recorded on src for name,
 * this.<name>, and this. dst must not have a scope yet. If src records no
 * status for a name, a lookup from inside dst finds the status in the
 * enclosing scopes.
 */
void refer_copy_capture_status(pass_opt_t* opt, ast_t* dst, ast_t* src,
  const char* name);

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
