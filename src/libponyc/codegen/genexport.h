#ifndef CODEGEN_GENEXPORT_H
#define CODEGEN_GENEXPORT_H

#include <platform.h>
#include "../pass/pass.h"
#include "../type/reify.h"

PONY_EXTERN_C_BEGIN

/** Generate C headers for all exported types in the program. */
bool genexport_header(ast_t* program, pass_opt_t* opt);

/** Return true if the module contains any types with the \c_api\ annotation. */
bool module_has_exports(ast_t* module, pass_opt_t* opt);

/** Replace characters not valid in a C identifier with underscores, in place. */
void sanitize_c_name(char* name);

/** Return the name of the C function for the method `method` of the exported
 *  type `type`, from the string table. `prefix` is what the names of the
 *  package's functions start with, or "" for the program's own package. */
const char* export_c_name(const char* prefix, const char* type,
  const char* method, pass_opt_t* opt);

/** Extract the C-facing name from a use statement (alias or path basename). */
const char* resolve_use_name(ast_t* use_node);

/** Return the type that a \c_api\ class, primitive, struct, actor or type alias
 *  names, looking through an alias of an alias. Return NULL if an alias isn't
 *  for a single named type. An alias can name a type that can't be exported,
 *  such as a trait. The caller frees the result with ast_free_unattached. */
ast_t* export_type(ast_t* node, pass_opt_t* opt);

/** Return the method to export for a member of the definition of the exported
 *  type `type`, for a receiver with the method's own capability. Return NULL if
 *  the member isn't exported. An exported method is public, non-bare,
 *  non-generic and non-partial, and each type in its signature has a C type.
 *  `type` has to outlive the result. The caller frees the result with
 *  deferred_reify_free. */
deferred_reification_t* export_method(ast_t* type, ast_t* member,
  pass_opt_t* opt);

PONY_EXTERN_C_END

#endif
