#ifndef TYPE_IMPLEMENTS_H
#define TYPE_IMPLEMENTS_H

#include <platform.h>
#include "../ast/ast.h"
#include "../ast/stringtab.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

typedef struct implements_t implements_t;

/**
 * Prepares checks on `program`, which has passed PASS_TRAITS or later and whose
 * string table is `strtab`. The caller frees the result with implements_end
 * while the program still exists.
 */
implements_t* implements_begin(ast_t* program, strtable_t* strtab);

void implements_end(implements_t* checks);

/**
 * implements_some_instance, for tools that have no pass_opt_t for the program.
 */
bool implements_check(implements_t* checks, ast_t* sub_def, ast_t* super_def);

/**
 * Whether the type definition `sub_def` implements the trait or interface
 * `super_def`. It does if it is `super_def`, or names it in its `is` clauses,
 * directly or through another type. It also implements an interface if some
 * instance of it is a subtype of some instance of the interface, ignoring the
 * capabilities of the two types. `Example` with `fun value(): U32` implements
 * `Get[A]` with `fun value(): A`, because it is a subtype of `Get[U32]`.
 *
 * True is always right. False can also mean that this found no type arguments
 * that work, that the check is undecided, or that it reached a work limit.
 *
 * This interns strings and adds nodes to the program, so no other thread can
 * use the program at the same time.
 */
bool implements_some_instance(ast_t* sub_def, ast_t* super_def,
  pass_opt_t* opt);

PONY_EXTERN_C_END

#endif
