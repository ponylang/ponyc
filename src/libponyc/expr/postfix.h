#ifndef EXPR_POSTFIX_H
#define EXPR_POSTFIX_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"
#include "../type/reify.h"

PONY_EXTERN_C_BEGIN

bool expr_qualify(pass_opt_t* opt, ast_t** astp);
bool expr_dot(pass_opt_t* opt, ast_t** astp);

// Type checks `dot`, the `T.create` that the compiler adds where the source
// uses T as a value, as in `T`, `T(...)` or `T.f()`. Reports an error if create
// isn't a constructor.
bool expr_implicit_create(pass_opt_t* opt, ast_t** dot);
bool expr_tilde(pass_opt_t* opt, ast_t** astp);
bool expr_chain(pass_opt_t* opt, ast_t** astp);

/**
 * Changes `params`, the parameters of the joined signature, in place. If no
 * type joins those that the methods of `method` take for a parameter, and
 * `args` has no argument for it, it gets the type that a value needs. `args`
 * has a TK_NONE for a parameter without an argument, and is NULL if there are
 * no arguments. Stops at the first parameter that has no such type and returns
 * it, with the reason in `*conflict`, or returns NULL.
 */
ast_t* give_needed_types(pass_opt_t* opt, deferred_reification_t* method,
  ast_t* params, ast_t* args, join_conflict_t* conflict);

/**
 * Why types don't combine, for the end of an error that names them.
 */
const char* why_not_combined(join_conflict_t conflict);

// Whether each type that `ast`, a reference to `method` on `type`, needs from
// the signature of `method` exists. The members of a union or an intersection
// can return or take types that no type joins. Without `settled`, `method` can
// have types from members that turn out not to count for the call that `ast` is
// in, or lack the type arguments of an addressof. Then this only checks what
// the arguments need to get their types.
// call_context_param checks an argument that takes its type from a union's
// methods.
bool check_joined_types(pass_opt_t* opt, ast_t* ast, ast_t* type,
  deferred_reification_t* method, bool settled);

/**
 * Reports that `arg`, an argument that takes its type from the parameter at
 * `index` of `method`, can't get one, because the methods of the members of
 * `type` take types that don't combine. `conflict` says why. `id` has the name
 * of the method.
 */
void report_no_context_type(pass_opt_t* opt, ast_t* id, ast_t* arg,
  ast_t* type, deferred_reification_t* method, size_t index,
  join_conflict_t conflict);

// Adds what each of the methods that `method` is joined from takes for the
// parameter at `index`.
void add_joined_param_info(pass_opt_t* opt, errorframe_t* frame,
  deferred_reification_t* method, size_t index);

// Whether a match can use the `eq` methods of `type`, a union or an
// intersection, that `method` is joined from. Reports an error in these cases:
// - No type joins their results, and a value can have an `eq` that doesn't
//   return a Bool.
// - ponyc can't tell whether their results join, or the results have too many
//   combinations to check.
// - None of their parameter types says what a value needs.
// If the results or the parameter types have no joined type, this puts the one
// that the match uses in `r_method`. `pattern` is the pattern that has the
// type.
bool check_joined_eq(pass_opt_t* opt, ast_t* pattern, ast_t* type,
  deferred_reification_t* method, ast_t* r_method);

// The type that a constructor with the capability `cap` gives when `ast` calls
// it on `type`, if `type` is a type parameter, or an alias or viewpoint that
// leads to one. Returns NULL for any other type, where the result is the
// constructor's own result type. If a type parameter in the result can't take
// its capability (type_report_refused_cap), reports an error at `ast`, sets
// `*bare_error` to true when non-NULL, and returns NULL. The caller owns the
// returned type.
ast_t* typeparam_constructor_result(pass_opt_t* opt, ast_t* type, token_id cap,
  ast_t* ast, bool* bare_error);

PONY_EXTERN_C_END

#endif
