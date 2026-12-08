#ifndef PASS_REFER_H
#define PASS_REFER_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

bool def_before_use(pass_opt_t* opt, ast_t* def, ast_t* use, const char* name);
bool refer_reference(pass_opt_t* opt, ast_t** astp);
bool refer_dot(pass_opt_t* opt, ast_t* ast);
bool refer_qualify(pass_opt_t* opt, ast_t* ast);

/** Propagate SYM_DEFINED status entries for outer names (including enclosing
 * `this.<field>` entries) from a FIELD_INIT_ANNOTATION or
 * LITERAL_FIELDS_ANNOTATION sequence into its parent scope when the parent
 * scope holds SYM_UNDEFINED for them.
 */
void refer_propagate_field_init_defined(pass_opt_t* opt, ast_t* ast);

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

/** Add an Info line to the last error if an earlier field initialiser or
 * lambda capture value declares name: that local is visible only there. Look
 * first in inits, if it is not NULL, then in the code before from: the use of
 * name, or an object literal whose methods use it. Returns whether it added
 * the line.
 */
bool refer_field_init_local_info(pass_opt_t* opt, ast_t* inits, ast_t* from,
  const char* name);

/** Whether a consumed local or field can't be assigned again here unless the
 * same expression consumes it: in a `try` inside a loop's condition or body,
 * or in an assignment in a loop's condition or body inside a `try`. A path
 * that leaves a `try` clause there with the name consumed can reach the next
 * iteration, and the loop's consume check doesn't see a name that such a path
 * leaves undefined. TODO: remove the rule when #7295 is fixed.
 */
bool refer_try_reassign_restricted(typecheck_t* t);

ast_result_t pass_pre_refer(ast_t** astp, pass_opt_t* options);
ast_result_t pass_refer(ast_t** astp, pass_opt_t* options);

PONY_EXTERN_C_END

#endif
