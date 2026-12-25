#ifndef PASS_NAMES_H
#define PASS_NAMES_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

/** The definition a nominal type names, whether or not the names pass has
 * resolved it. Reports no error, and returns NULL when no visible definition
 * has that name.
 */
ast_t* names_def(ast_t* ast);

/** Record in `type`, a nominal type whose type arguments aren't resolved, what
 * its name alone gives: its definition and, if it is written without a
 * capability, the one that the definition declares. `type` stays a nominal type
 * if it names an alias. Reports no error, not even for another package's
 * private type, whose definition it records. Changes nothing when the name
 * isn't found or isn't that of a type or an alias.
 */
void names_record_def(ast_t* type);

/** Whether each type named in `type` has its definition and the sugar pass has
 * replaced each lambda type. In a copy of a method, the text of an object
 * literal or a lambda can hold types that aren't resolved. Don't reduce a
 * viewpoint or fill in a default type argument with a type that isn't resolved.
 */
bool names_resolved(ast_t* type);

bool names_nominal(pass_opt_t* opt, ast_t* scope, ast_t** astp, bool expr);

/** Resolve a nominal type to a definition already found for it, as
 * names_nominal does once its lookup has found `def`.
 */
bool names_nominal_def(pass_opt_t* opt, ast_t** astp, ast_t* def, bool expr);

ast_result_t pre_pass_names(ast_t** astp, pass_opt_t* options);

ast_result_t pass_names(ast_t** astp, pass_opt_t* options);

PONY_EXTERN_C_END

#endif
