#ifndef PASS_TYPEALIAS_RECURSION_H
#define PASS_TYPEALIAS_RECURSION_H

#include <platform.h>
#include "../ast/ast.h"
#include "pass.h"

PONY_EXTERN_C_BEGIN

/**
 * Whole-program legality check for recursive type aliases.
 *
 * Walks the alias-reference graph across all modules, computes its
 * strongly-connected components, and rejects every recursive group
 * that doesn't meet four conditions. Each condition applies to the
 * group's bodies as if every alias outside the group were expanded, so
 * factoring part of an alias through a helper alias doesn't change
 * whether it is valid, except as condition 4 says. A helper's type
 * argument is in the expansion only where the helper uses that type
 * parameter (typealias_param_paths).
 *
 * 1. Every cycle must pass through a type argument of a class, actor,
 *    primitive, struct, trait or interface (a constructive edge). A
 *    cycle made only of references at the top of a body, in unions,
 *    intersections or tuple elements has no finite layout, and one
 *    through a viewpoint never reaches a finite type either.
 *
 * 2. Some union must have a member that depends on the group and a
 *    member that doesn't: the base case. A group member's own type
 *    parameters count as written. A helper's type parameter depends on
 *    the group when the argument passed for it does.
 *
 * 3. The type arguments that the group passes to its own members must
 *    not grow around a cycle: every argument that feeds back into the
 *    type parameter it came from is that type parameter, possibly with
 *    a capability or `^`/`!`, or an unmodified reference to a renaming
 *    alias of it, such as `Id[X]`. Otherwise the alias stands for
 *    infinitely many types.
 *
 * 4. No cycle may pass through an intersection type, or through a type
 *    argument of one of its members. In `(A & T val)`, the members of `A`
 *    decide which type that is, and `A` contains it. The rule also covers
 *    `(Seq[A] val & ReadSeq[A] val)`, whose members are the same whatever
 *    `A` is. An intersection that combines constraints for a lambda type's
 *    own type parameter doesn't count. One inside a type argument there does,
 *    and so does one in the definition of a recursive alias. One in a
 *    helper's type argument counts even if the helper doesn't use that type
 *    parameter.
 *
 * Tuple elements do not count as constructive even though a tuple is
 * a value constructor. Pony tuples are inline value types: a tuple's
 * layout inlines each element, so a tuple element that recurses back
 * to its containing alias would require the alias's layout to inline
 * itself transitively, which has no finite size. Nominal classes
 * break the recursion at the heap pointer (the class's own layout is
 * fixed; recursive typeargs live behind the pointer), which is why
 * recursion through a class's typearg is sound and recursion through
 * a tuple element is not.
 *
 * Type parameter constraints and defaults aren't part of an alias's
 * body. The left side of `->` only contributes a capability, so a union
 * there is never a base case.
 *
 * Examples:
 *
 *   LEGAL — recursion through a nominal typearg with a union base case:
 *     type JsonValue is (String | F64 | Bool | None | JsonArray)
 *     type JsonArray is Array[JsonValue]
 *
 *   LEGAL — mutual recursion through nominal typeargs:
 *     type B is Array[C]
 *     type C is (Array[B] | None)
 *
 *   ILLEGAL — bare self-reference inside a union (no constructor):
 *     type A is (A | None)
 *
 *   ILLEGAL — mutual cycle through union members only:
 *     type X is (Y | String)
 *     type Y is (X | U32)
 *
 *   ILLEGAL — recursion through a tuple element (tuples inline their
 *   elements, so this has no finite layout):
 *     type IntList is (None | (U32, IntList))
 *
 *   ILLEGAL — constructive edge but no base case:
 *     type A is Array[A]
 *
 *   ILLEGAL — the type argument grows at each level:
 *     type L[X] is (None | X | Array[L[Array[X]]])
 *
 *   ILLEGAL — a cycle through an intersection:
 *     type A is (None | Array[(A & T val)])
 *
 * Errors are reported via ast_error / ast_error_frame. Returns AST_OK
 * if legal, AST_FATAL otherwise — no later pass can run safely on an
 * AST containing an illegal recursive alias.
 *
 * Invoked once at the program level after PASS_NAME_RESOLUTION (so
 * every TK_TYPEALIASREF has its definition pointer set) and before
 * PASS_FLATTEN.
 *
 * Multi-module programs are handled implicitly: collect_aliases
 * walks every file in every module, and node_for_def keys by the
 * TK_TYPE def pointer, which is unique per definition regardless of
 * module, so a group can span modules.
 *
 * The pass also records which aliases are renamings
 * (typealias_record_renames), and which type parameters would get larger
 * type arguments each time an alias is unfolded (program_set_alias_growth).
 *
 * For sub-AST catch-up calls where '*astp' is not TK_PROGRAM, returns
 * AST_OK without analysis: aliases live at the module level and are
 * checked for the program as a whole.
 */
ast_result_t pass_typealias_recursion(ast_t** astp, pass_opt_t* opt);

/**
 * Find a reference in `type` to an alias that this pass is going to reject, or
 * to one that refers to such an alias, before the pass runs. Unfolding such a
 * reference might never end. Reports no error. Returns NULL if there is none.
 * It never finds an alias that only breaks condition 4.
 *
 * If the name resolution pass hasn't finished with all of the aliases, this
 * only finds an alias that contains itself without a class's type argument in
 * between.
 */
ast_t* find_illegal_alias(pass_opt_t* opt, ast_t* type);

PONY_EXTERN_C_END

#endif
