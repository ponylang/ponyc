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

/// Report whether the given expression AST is a side-effect-free untyped
/// numeric literal expression (integer/float literals, parenthesized single
/// expressions, tuples of them, or wrapping literal-propagating operators over
/// them) before expression typing.
bool is_pure_numeric_literal_expr(ast_t* ast);

/// Coerce the given AST to be of the given target type, if it is a literal.
/// @return True on success, false on error. If false is returned an error will
///   already have been reported.
bool coerce_literals(ast_t** astp, ast_t* target_type, pass_opt_t* options);

/** `ast` is a control expression with literals in it that have no type yet. If
 * its other values have a type that they all can take, gives them that type.
 * Returns false after an error.
 */
bool coerce_literals_to_siblings(ast_t* ast, pass_opt_t* opt);

/// Report whether coerce_literals could give `literal_expr`, which has a
/// literal type, a type from `target_type` (the expected type at `outer_stop`).
/// Narrows `target_type` for `iftype` `then` branches inside `literal_expr`.
/// When `outer_stop` is non-NULL, also narrows `target_type` for `iftype`
/// `then` branches between `literal_expr` and `outer_stop`; if `literal_expr`
/// or a literal subexpression inside it lies in an `iftype` `then` branch
/// below `outer_stop`, checks that the resulting expression type still fits
/// `target_type` after leaving those branches (returning false if
/// `literal_expr` contains an array literal, because Array is invariant).
/// Doesn't check literal ranges, reports no errors, and leaves the AST
/// unchanged.
bool literal_fits_type_leaving(ast_t* literal_expr, ast_t* target_type,
  ast_t* outer_stop, pass_opt_t* options);

/// Report whether literal_unify_control can unify all literal branches in
/// `ast` with its non-literal sibling types, including range, operator,
/// control-type member, recover, and iftype-leaving checks (returning false on
/// array literals), without modifying the AST or reporting errors.
bool literal_can_unify_siblings(ast_t* ast, pass_opt_t* opt);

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
/// @return False after an error. The control block then has the error type.
///   True otherwise, even if the literals still have no type. A later check
///   then gives them one or reports an error.
bool literal_unify_control(ast_t* ast, pass_opt_t* options);

PONY_EXTERN_C_END

#endif
