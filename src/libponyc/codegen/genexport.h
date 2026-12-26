#ifndef CODEGEN_GENEXPORT_H
#define CODEGEN_GENEXPORT_H

#include <platform.h>
#include "../pass/pass.h"
#include "../type/reify.h"

PONY_EXTERN_C_BEGIN

/** A method that C code can call. */
typedef struct c_export_t
{
  /// The name of the \c_api\ declaration, which can be a type alias.
  const char* type_name;
  const char* method_name;

  /// The type that the \c_api\ declaration is for, never an alias.
  ast_t* type;

  /// The member of the type's definition that the method comes from.
  ast_t* member;

  /// The capability that the method is selected and compiled for. It's the
  /// method's own, but val for a box method of a primitive.
  token_id cap;

  /// Whether the C function returns void, because the method returns None.
  bool returns_none;

  /// The method, for a receiver with that capability.
  deferred_reification_t* fun;
} c_export_t;

/** `method`, and what it points to, are only valid during the call. */
typedef void (*c_export_fn)(const c_export_t* method, void* arg,
  pass_opt_t* opt);

/** Call `fn` for each method that the \c_api\ declarations of a package export.
 * That's each `fun` that is public, non-bare, non-generic and non-partial,
 * isn't a compile_intrinsic, and has a C type for each type in its signature. A
 * primitive's method also has to be val, box or tag, and an actor's has to be
 * ref, box or tag. I128 and U128 count as having a C type for every target, but
 * genexport_header reports an error where not every C compiler has a type that
 * matches.
 */
void genexport_each(ast_t* module, c_export_fn fn, void* arg, pass_opt_t* opt);

/** Whether the C function for `method` has the same types as one for `fun`,
 * the method for another reification of the exported type. False if C can't
 * call `fun`.
 */
bool genexport_same_c_function(const c_export_t* method,
  deferred_reification_t* fun, pass_opt_t* opt);

/** Write the C headers for the \c_api\ types of a program.
 *
 * A package with C files gets a directory of headers. export.h is for its own
 * exports, and there's a p_<name>_export.h for each name by which it uses a
 * package with exports. The program's own exports also get a header in the
 * output directory, for C code that ponyc doesn't compile.
 *
 * Reports an error and returns false if a declaration can't be exported, if the
 * compiler can't decide how a type in the signature of one of its methods is
 * stored (type_storage_undecided), if an export has the same name as a C
 * function that the program declares, if names in the headers of one package
 * clash, or if a header can't be written. In the first three cases it writes no
 * headers, and headers from an earlier compile stay.
 */
bool genexport_header(ast_t* program, pass_opt_t* opt);

PONY_EXTERN_C_END

#endif
