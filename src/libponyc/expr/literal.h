#ifndef EXPR_LITERAL_H
#define EXPR_LITERAL_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

/// The place of an expression in a tuple: element `index` of `count`. `outer`
/// is the place of that tuple in another tuple, or NULL.
typedef struct lit_place_t
{
  size_t count;
  size_t index;
  const struct lit_place_t* outer;
} lit_place_t;

/// Types that a literal can take if the expected type gives it none, or more
/// than one, in the order to try them.
///
/// `type` is the type of the other branches of `control`, a control expression,
/// and `is_iftype` is whether that's an `iftype`. If `too_large` is true, one
/// of those types is too large to work out (control_value_too_large), and a
/// literal that gets this far has no type. `at` is the link of `control` in the
/// chain of tuples and arrays, or NULL for the head of the chain. `place` is
/// the place of the value that the chain is for, as in lit_siblings_t.
typedef struct lit_fallback_t
{
  ast_t* type;
  ast_t* control;
  bool is_iftype;
  bool too_large;
  struct lit_chain_t* at;
  const lit_place_t* place;
  const struct lit_fallback_t* next;
} lit_fallback_t;

/// For an expression in a branch of a control expression, which can be in a
/// branch of another one: the types of the other branches, from the innermost
/// control expression, and the place of the expression in the whole value.
/// `place` is NULL if the expression is the whole value. If `whole` is true, a
/// check of the expression includes the types that its typed parts have and
/// that its literals get, even if no literal needs a type from here. If
/// `any_value` is true, a check leaves out whether a literal is in the range of
/// the type it gets from here, and whether that type has the operator.
typedef struct lit_siblings_t
{
  const lit_fallback_t* fallback;
  const lit_place_t* place;
  bool whole;
  bool any_value;
} lit_siblings_t;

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

/** Gives the literals in `*astp` types where there is no expected type. A
 * literal takes one from the other values of a control expression around it.
 * Does nothing if one of the literals can't get a type that way. `*astp` can be
 * replaced. Returns false after an error.
 */
bool coerce_literals_no_target(ast_t** astp, pass_opt_t* opt);

/// Report whether coerce_literals could give `literal_expr`, which has a
/// literal type, a type from `target_type` (the expected type at `outer_stop`).
/// Narrows `target_type` for `iftype` `then` branches inside `literal_expr`.
/// When `outer_stop` is non-NULL, also narrows `target_type` for `iftype`
/// `then` branches between `literal_expr` and `outer_stop`; if `literal_expr`
/// or a literal subexpression inside it lies in an `iftype` `then` branch
/// below `outer_stop`, checks that the resulting expression type still fits
/// `target_type` after leaving those branches (returning false if
/// `literal_expr` contains an array literal, because Array is invariant).
/// If `siblings` is non-NULL, a literal that gets no type from `target_type`
/// can get one from `siblings`. That literal has to be in the range of the
/// type, and the resulting expression type has to fit `target_type`. This
/// returns false for a `literal_expr` that contains an array literal if a
/// literal needs a type from `siblings`, or if `siblings->whole` is true.
/// Doesn't check the range of a literal that gets its type from `target_type`.
/// Reports no errors and leaves the AST unchanged.
bool literal_fits_type_leaving(ast_t* literal_expr, ast_t* target_type,
  ast_t* outer_stop, const lit_siblings_t* siblings, pass_opt_t* options);

/// Returns `siblings` with the type of the other branches of `control` added
/// before its types, or unchanged if `control` has no literal branches or no
/// others, or is an `iftype` inside a tuple or an array. `at` is as in
/// lit_fallback_t. Uses `fallback` and `added` for the result, so they have to
/// live as long as it.
const lit_siblings_t* lit_siblings_add(ast_t* control,
  const lit_siblings_t* siblings, struct lit_chain_t* at,
  lit_fallback_t* fallback, lit_siblings_t* added, pass_opt_t* opt);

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
