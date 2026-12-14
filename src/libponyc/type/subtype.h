#ifndef SUBTYPE_H
#define SUBTYPE_H

#include <platform.h>
#include "../ast/ast.h"
#include "../ast/error.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

bool is_literal(ast_t* type, const char* name);

bool is_sub_cap_and_ephemeral(ast_t* sub, ast_t* super);

bool is_subtype(ast_t* sub, ast_t* super, errorframe_t* errorf,
  pass_opt_t* opt);

bool is_subtype_exact_dontcare(ast_t* sub, ast_t* super, pass_opt_t* opt);

/**
 * Whether sub is a subtype of super. Sets *guard_stopped to true when the
 * result is false and the recursion-divergence guard (ponylang/ponyc#1216)
 * stopped some part of the check, and to false otherwise. When it is true,
 * sub can still be a subtype of super.
 */
bool is_subtype_noting_guard(ast_t* sub, ast_t* super, bool* guard_stopped,
  pass_opt_t* opt);

/**
 * Appends to list each type that the nominal type lists after `is`, directly
 * or through another listed type, reified with the nominal type's type
 * arguments. Each appended type keeps the capability written in its provides
 * list. A type the same as an entry already in list isn't appended. Does
 * nothing when type isn't nominal.
 */
void subtype_append_provided(ast_t* type, ast_t* list, pass_opt_t* opt);

bool is_subtype_constraint(ast_t* sub, ast_t* super, errorframe_t* errorf,
  pass_opt_t* opt);

bool is_subtype_ignore_cap(ast_t* sub, ast_t* super, errorframe_t* errorf,
  pass_opt_t* opt);

/**
 * Like is_subtype_noting_guard, ignoring capabilities.
 */
bool is_subtype_ignore_cap_noting_guard(ast_t* sub, ast_t* super,
  bool* guard_stopped, pass_opt_t* opt);

bool is_subtype_fun(ast_t* sub, ast_t* super, errorframe_t* errorf,
  pass_opt_t* opt);

bool is_eqtype(ast_t* a, ast_t* b, errorframe_t* errorf, pass_opt_t* opt);

bool is_sub_provides(ast_t* type, ast_t* provides, errorframe_t* errorf,
  pass_opt_t* opt);

bool is_pointer(ast_t* type);

bool is_nullable_pointer(ast_t* type);

bool is_none(ast_t* type);

bool is_env(ast_t* type);

bool is_runtime_options(ast_t* type);

bool is_bool(ast_t* type);

bool is_float(ast_t* type);

bool is_integer(ast_t* type);

bool is_machine_word(ast_t* type);

bool is_signed(ast_t* type);

bool is_constructable(ast_t* type);

bool is_concrete(ast_t* type);

bool is_known(ast_t* type);

bool is_bare(ast_t* type, pass_opt_t* opt);

/**
 * What a type is as a member of a union or intersection type: allowed, a
 * struct, or a bare type. A struct and a bare type are not allowed, because
 * their values have no object header that identifies their type at runtime.
 */
typedef enum union_member_t
{
  UNION_MEMBER_OK,
  UNION_MEMBER_STRUCT,
  UNION_MEMBER_BARE
} union_member_t;

/**
 * What `type` is as a member of a union or intersection type. A struct or a
 * bare type is found directly, through a type alias, or on the right side of
 * `->`. Returns UNION_MEMBER_OK for a union, an intersection, or an alias to
 * one: that type is checked where it is written.
 */
union_member_t type_union_member(ast_t* type, pass_opt_t* opt);

/**
 * Returns a struct member of the union or intersection `type`, searching
 * nested unions and intersections; if there is none, a bare member; if there
 * is none, NULL. Sets `kind` to what the returned member is, and `other`, if
 * not NULL, to whether some member is neither a struct nor a bare type.
 */
ast_t* typeexpr_forbidden_member(ast_t* type, pass_opt_t* opt,
  union_member_t* kind, bool* other);

/**
 * "a struct" or "a bare type", for an error about a member of that kind.
 */
const char* union_member_desc(union_member_t kind);

/**
 * "a union type" or "an intersection type", for an error about the union or
 * intersection `type`.
 */
const char* typeexpr_desc(ast_t* type);

bool is_top_type(ast_t* type, bool ignore_cap, pass_opt_t* opt);

bool is_entity(ast_t* type, token_id entity);

bool contains_dontcare(ast_t* ast);

PONY_EXTERN_C_END

#endif
