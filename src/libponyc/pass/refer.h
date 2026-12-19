#ifndef PASS_REFER_H
#define PASS_REFER_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

bool def_before_use(pass_opt_t* opt, ast_t* def, ast_t* use, const char* name);

/** Whether `def` executes strictly after `jump` in evaluation order (accounting
 * for jump-operand declarations, `TK_ASSIGN` right-before-left order,
 * non-infix `TK_CALL` arguments-before-receiver order, and lowered
 * `TK_POSITIONALARGS` argument order).
 */
bool refer_declared_after_jump(ast_t* def, ast_t* jump, strtable_t* strtab);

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

bool refer_reference(pass_opt_t* opt, ast_t** astp);
bool refer_dot(pass_opt_t* opt, ast_t* ast);
bool refer_qualify(pass_opt_t* opt, ast_t* ast);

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

/** Whether a consumed local or field can't be assigned again here unless the
 * same expression consumes it: in a `try` inside a loop's condition or body,
 * or in an assignment in a loop's condition or body inside a `try`. A path
 * that leaves a `try` clause there with the name consumed can reach the next
 * iteration, and the loop's consume check doesn't see a name that such a path
 * leaves undefined. TODO: remove the rule when #7295 is fixed.
 */
bool refer_try_reassign_restricted(typecheck_t* t);

/**
 * Whether `ast` is an assignment that the sugar pass made to evaluate a `for`
 * loop's iterator or a `with` block's initialiser.
 */
bool refer_is_moved_subexpr_assign(pass_opt_t* opt, ast_t* ast);

ast_result_t pass_pre_refer(ast_t** astp, pass_opt_t* options);
ast_result_t pass_refer(ast_t** astp, pass_opt_t* options);

PONY_EXTERN_C_END

#endif
