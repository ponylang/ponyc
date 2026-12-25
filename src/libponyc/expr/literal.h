#ifndef EXPR_LITERAL_H
#define EXPR_LITERAL_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

bool expr_literal(pass_opt_t* opt, ast_t* ast, const char* name);

/// Set the given AST node to have literal type
void make_literal_type(ast_t* ast);

/// Report whether the given type AST is a literal type
bool is_type_literal(ast_t* type);

/// Coerce the given AST to be of the given target type, if it is a literal.
/// @return True on success, false on error. If false is returned an error will
///   already have been reported.
bool coerce_literals(ast_t** astp, ast_t* target_type, pass_opt_t* options);

/** `ast` is a control expression with literals in it that have no type yet. If
 * its other values have a type that they all can take, gives them that type.
 * Returns false after an error.
 */
bool coerce_literals_to_siblings(ast_t* ast, pass_opt_t* opt);

/// Report whether coerce_literals could give the given AST, which has a literal
/// type, a type from the given target type. Doesn't check literal ranges.
/// Reports no errors and leaves the AST as it is.
bool literal_fits_type(ast_t* literal_expr, ast_t* target_type,
  pass_opt_t* options);

/** Whether the value of `expr` can fit the target type if its literals get
 * suitable types. The literals must not have a type yet. Unlike
 * literal_fits_type, this is also true if the target type allows several types
 * for a literal, so that coerce_literals couldn't choose one. True if this
 * isn't certain. Doesn't check literal ranges, or the parts of `expr` that have
 * a type already. Reports no errors and leaves the AST as it is.
 */
bool literal_may_fit_type(ast_t* expr, ast_t* target_type, pass_opt_t* options);

/// Handle a member access, possibly involving literals.
/// On exit all literals will have been removed from the expression or the type
/// of the expression will have been set.
bool literal_member_access(ast_t* ast, pass_opt_t* options);

/// Handle a call, possibly involving literals.
/// On exit all literals will have been removed from the expression or the type
/// of the expression will have been set.
bool literal_call(ast_t* ast, pass_opt_t* options);

/// Handle an identity comparison, possibly involving literals.
/// On exit all literals will have been removed from the expression or the type
/// of the expression will have been set.
bool literal_is(ast_t* ast, pass_opt_t* options);

/// Combine the literal branches in the given control block, if possible.
/// Should only be called once all branches have been type checked.
void literal_unify_control(ast_t* ast, pass_opt_t* options);

PONY_EXTERN_C_END

#endif
