#ifndef TYPE_WRITTEN_TYPE_H
#define TYPE_WRITTEN_TYPE_H

#include <platform.h>
#include "../ast/ast.h"

PONY_EXTERN_C_BEGIN

typedef enum
{
  // A constraint has a type that can't be there.
  WRITTEN_ERROR_TUPLE,
  WRITTEN_ERROR_EPHEMERAL,
  WRITTEN_ERROR_ARROW,
  // A capability on a tuple.
  WRITTEN_ERROR_TUPLE_CAP,
  // A capability that a bare type can't have.
  WRITTEN_ERROR_BARE_CAP,
  // A capability set on a type parameter.
  WRITTEN_ERROR_SET_ON_PARAM,
  // A type argument of an alias puts a struct or a bare type in a union or an
  // intersection.
  WRITTEN_ERROR_STRUCT_MEMBER,
  WRITTEN_ERROR_BARE_MEMBER,
  // A type argument of an alias makes a struct or a bare type the type argument
  // of a class or other entity that can't have it.
  WRITTEN_ERROR_STRUCT_TYPEARG,
  WRITTEN_ERROR_BARE_TYPEARG,
  // A type argument of an alias gives NullablePointer a type argument that
  // isn't a struct.
  WRITTEN_ERROR_NOT_STRUCT_TYPEARG,
  // The type uses an alias with too many different kinds of type arguments.
  WRITTEN_ERROR_LIMIT
} written_error_kind_t;

typedef struct written_error_t
{
  written_error_kind_t kind;
  // The part of the checked type that has the error, directly or in an alias
  // that it names. If an alias has the error whatever its type arguments are,
  // this is in the definition of that alias.
  ast_t* at;
  // What breaks the rule: a constraint, a member of one, a reference with a
  // capability, a member of a union or an intersection, or a type argument. It
  // can be in the definition of an alias. For WRITTEN_ERROR_LIMIT, this and
  // `at` are the whole checked type.
  ast_t* node;
  // The capability, or TK_NONE if the error isn't about one.
  token_id cap;
  // For WRITTEN_ERROR_SET_ON_PARAM, the reference in `at` to the type parameter
  // that the capability set reaches, or NULL if `at` has no such reference.
  ast_t* param;
} written_error_t;

/** Check `type`, which the program wrote, looking through every alias that it
 * names, directly or in another alias. `constraint` is whether `type` is the
 * constraint of a type parameter. If it breaks a rule, set `*error` and return
 * false. An error in `type` itself comes before the ones in the aliases that it
 * names, and otherwise the first one in the source comes first. But
 * WRITTEN_ERROR_NOT_STRUCT_TYPEARG comes after all other errors. Checks of
 * different types can return the same error in the definition of an alias.
 *
 * A struct or a bare type where it can't be, or a NullablePointer of another
 * type than a struct, is an error here only if a type argument of an alias
 * causes it. Otherwise other checks report it where it is written.
 *
 * The names in `type` must be resolved, and the flatten pass must not have
 * changed it. Don't call this for a type that the compiler built: the rules
 * hold only for what the program wrote.
 */
bool written_type_check(ast_t* type, bool constraint, written_error_t* error);

/** Check a use of the alias `def` with the type arguments `typeargs`, a
 * TK_TYPEARGS or NULL. A type parameter without an argument has its default.
 * This checks the alias and not the arguments themselves. `at` is `typeargs`,
 * or the name of the alias if there are none. The rest is as for
 * written_type_check.
 */
bool written_alias_check(ast_t* def, ast_t* typeargs, ast_t* at,
  written_error_t* error);

/** Whether `type` is a viewpoint or has one as a member of a union, an
 * intersection or a tuple, also through an alias, with or without a capability.
 * The flatten pass can have changed `type`, but a viewpoint that it reduced
 * doesn't count. This can return false for any type after a check of a type in
 * the program needed too many entries, as for WRITTEN_ERROR_LIMIT.
 */
bool written_type_has_arrow(ast_t* type);

/** Whether `type` can be the constraint of a type parameter. This looks at its
 * members and through aliases, but not at type arguments or the signature of a
 * lambda type. The flatten pass can have changed `type`. It keeps a viewpoint
 * in a constraint, so this still finds one. This can return true for any type
 * after a check of a type in the program needed too many entries, as for
 * WRITTEN_ERROR_LIMIT.
 */
bool written_type_can_be_constraint(ast_t* type);

typedef struct written_types_t written_types_t;

/** The results of the checks in one program. */
written_types_t* written_types_create();

/** A written_types_t configured to read live AST definitions before
 * PASS_TYPEALIAS_RECURSION saves written copies.
 */
written_types_t* written_types_create_live();

void written_types_free(written_types_t* types);

/** Whether `type` is valid as a type parameter constraint based on live AST
 * definitions (used before PASS_TYPEALIAS_RECURSION saves written copies).
 * Reuses `live_types` (created by written_types_create_live) when non-NULL;
 * otherwise allocates a transient cache for the call. Returns true if the
 * check exceeds its entry limit.
 */
bool written_type_can_be_constraint_live(ast_t* type,
  written_types_t* live_types);

PONY_EXTERN_C_END

#endif
