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

bool is_subtype_constraint(ast_t* sub, ast_t* super, errorframe_t* errorf,
  pass_opt_t* opt);

bool is_subtype_ignore_cap(ast_t* sub, ast_t* super, errorframe_t* errorf,
  pass_opt_t* opt);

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

bool is_top_type(ast_t* type, bool ignore_cap, pass_opt_t* opt);

bool is_entity(ast_t* type, token_id entity);

bool contains_dontcare(ast_t* ast);

PONY_EXTERN_C_END

#endif
