#ifndef REIFY_H
#define REIFY_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

typedef struct deferred_reification_t
{
  ast_t* ast;
  ast_t* type_typeparams;
  ast_t* type_typeargs;
  ast_t* method_typeparams;
  ast_t* method_typeargs;
  ast_t* thistype;
} deferred_reification_t;

ast_t* reify_default(ast_t* typeparam, ast_t* typeparams,
  ast_t* typeargs_so_far, pass_opt_t* opt);

const char* find_dangling_default_ref(ast_t* ast, ast_t* typeparams,
  size_t pos);

bool reify_defaults(ast_t* typeparams, ast_t* typeargs, bool errors,
  pass_opt_t* opt);

// Whether default type arguments supply every type parameter when no type
// arguments are written. Reports no errors.
bool defaults_supply_all_typeargs(ast_t* typeparams, pass_opt_t* opt);

/**
 * Returns `typearg` with the recorded capability changes and the `!` or `^`
 * of `ref`, a reference to the type parameter that `typearg` is the argument
 * for. May return `typearg` itself, such as when `ref` has neither or
 * aliasing leaves `typearg` as it is. The caller owns any other result.
 */
ast_t* reify_typeparamref_typearg(ast_t* ref, ast_t* typearg, pass_opt_t* opt);

ast_t* reify(ast_t* ast, ast_t* typeparams, ast_t* typeargs, pass_opt_t* opt,
  bool duplicate);

/**
 * Like reify, but leaves TK_ARROW nodes at the top level and inside unions,
 * tuples, intersections, alias type arguments, and arrow right-hand sides
 * unreduced so an enclosing viewpoint can adapt them top-down.
 */
ast_t* reify_defer_arrows(ast_t* ast, ast_t* typeparams, ast_t* typeargs,
  pass_opt_t* opt, bool duplicate);

/**
 * Whether two types are written the same: same tokens, names and
 * definitions. An ephemeral val, box or tag is the same type as the plain
 * one.
 */
bool type_written_same(ast_t* a, ast_t* b);

ast_t* reify_method_def(ast_t* ast, ast_t* typeparams, ast_t* typeargs,
  pass_opt_t* opt);

/**
 * reify_method_def, for a method that is compared with one of the type `other`.
 * If `other` mentions the method's own type parameters, the result declares
 * renamed copies of them, so that a type parameter in `other` doesn't count as
 * the method's own.
 */
ast_t* reify_method_def_apart(ast_t* ast, ast_t* typeparams, ast_t* typeargs,
  ast_t* other, pass_opt_t* opt);

/**
 * Type arguments that name each of `typeparams`, the type parameters of a
 * method, so that another method with as many type parameters can be reified
 * to be compared with it. Each argument refers to the parameter that the
 * method's signature refers to, including when reify_method_def declared a
 * renamed copy of it. The caller frees the result with ast_free_unattached.
 */
ast_t* typeargs_naming_typeparams(ast_t* typeparams);

deferred_reification_t* deferred_reify_new(ast_t* ast, ast_t* typeparams,
  ast_t* typeargs, ast_t* thistype);

void deferred_reify_add_method_typeparams(deferred_reification_t* deferred,
  ast_t* typeparams, ast_t* typeargs, pass_opt_t* opt);

/**
 * `ast` with the type arguments of `deferred` in place of its type parameters.
 * In `ast` itself, and in the members of a union, an intersection becomes its
 * first member, unless that member is a trait, an interface or an intersection,
 * directly or through an alias or a viewpoint. Code can't write such a type
 * outside a constraint: it is the narrowed type of a type parameter in an
 * inherited method, and the first member is the type argument. The caller frees
 * the result with ast_free_unattached.
 */
ast_t* deferred_reify(deferred_reification_t* deferred, ast_t* ast,
  pass_opt_t* opt);

/**
 * deferred_reify, but intersections stay as they are. Use this for the subject
 * and the supertype of an iftype condition or a method guard. A condition needs
 * the exact capability of each member, so `C val` doesn't meet
 * `(C val & I box)`, although it is a subtype of both members.
 */
ast_t* deferred_reify_keep_isects(deferred_reification_t* deferred, ast_t* ast,
  pass_opt_t* opt);

ast_t* deferred_reify_method_def(deferred_reification_t* deferred, ast_t* ast,
  pass_opt_t* opt);

/**
 * deferred_reify_method_def, with `other` as for reify_method_def_apart.
 */
ast_t* deferred_reify_method_def_apart(deferred_reification_t* deferred,
  ast_t* ast, ast_t* other, pass_opt_t* opt);

deferred_reification_t* deferred_reify_dup(deferred_reification_t* deferred);

/**
 * A copy of `deferred` to reify another method of the same type with. Its
 * method type arguments are `typeargs`, for that method's own `typeparams`,
 * because a specialization can name its type parameters differently from the
 * default. It has none if `typeargs` is NULL or `typeparams` is TK_NONE. The
 * copy's `ast` is still the method of `deferred`, so pass the other method to
 * the reify function. The caller frees the result with deferred_reify_free.
 */
deferred_reification_t* deferred_reify_dup_for(deferred_reification_t* deferred,
  ast_t* typeparams, ast_t* typeargs, pass_opt_t* opt);

void deferred_reify_free(deferred_reification_t* deferred);

/**
 * Whether `typearg` satisfies the constraint of `typeparam`, one of
 * `typeparams`, with the constraint reified against `typeargs`. A concrete
 * capability in the constraint requires that exact capability. It checks only
 * the subtype relation, not the other rules in check_constraints. errorf may
 * be NULL.
 */
bool typearg_meets_constraint(ast_t* typeparam, ast_t* typearg,
  ast_t* typeparams, ast_t* typeargs, errorframe_t* errorf, pass_opt_t* opt);

/**
 * Whether each of `typeargs` satisfies the constraint of its type parameter, as
 * for typearg_meets_constraint. Both lists must have the same length. This
 * doesn't check that a type argument is concrete where it has to be.
 */
bool typeargs_meet_constraints(ast_t* typeparams, ast_t* typeargs,
  pass_opt_t* opt);

/**
 * Whether `typearg` is concrete, or `typeparam` doesn't need it to be. A
 * type parameter needs a concrete type argument if it is constructable
 * (is_constructable), whatever its constraint has been reified to. If it isn't
 * constructable but its constraint admits only concrete types
 * (admits_only_concrete), the type argument has to admit only those too.
 */
bool typearg_concrete_if_required(ast_t* typeparam, ast_t* typearg,
  pass_opt_t* opt);

/**
 * Report at `orig` that `typearg` fails typearg_concrete_if_required for
 * `typeparam`.
 */
void report_typearg_not_concrete(ast_t* orig, ast_t* typeparam,
  ast_t* typearg, pass_opt_t* opt);

/**
 * For a `type` that isn't concrete (is_concrete). If it is a type parameter, or
 * an alias or viewpoint that leads to one, adds to the last error what the
 * constraint would have to be and returns true. Otherwise returns false.
 */
bool explain_not_concrete(ast_t* type, pass_opt_t* opt);

bool check_constraints(ast_t* orig, ast_t* typeparams, ast_t* typeargs,
  bool report_errors, pass_opt_t* opt);

/**
 * Check a nominal type's type arguments against its definition's
 * constraints, after filling in default type arguments. Reports errors.
 * Pointer and Array accept any type argument, and NullablePointer's type
 * argument must be a struct.
 */
bool check_nominal_constraints(pass_opt_t* opt, ast_t* ast);

/**
 * Check a type alias reference's type arguments against the alias's
 * constraints, after filling in default type arguments. Reports errors.
 */
bool check_alias_ref_constraints(pass_opt_t* opt, ast_t* ast);

/**
 * How many methods have got copies of their type parameters so far because the
 * receiver's type arguments changed a constraint.
 */
size_t reify_bounded_methods(void);

PONY_EXTERN_C_END

#endif
