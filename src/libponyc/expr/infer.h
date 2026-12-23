#ifndef EXPR_INFER_H
#define EXPR_INFER_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"
#include "../type/reify.h"

PONY_EXTERN_C_BEGIN

// How a generic call is written. infer_typeargs uses it to name the callee in
// its errors, and to show the type arguments in the same form as the call.
typedef struct infer_names_t
{
  // The method whose parameters the arguments are matched against.
  const char* method;

  // The package written before the owner, or NULL.
  const char* package;

  // The name that the inferred type parameters belong to: the type, when a
  // constructor call infers the type's type arguments, and otherwise the
  // method.
  const char* owner;

  // "." or "~" before the method in the hint, or NULL when the hint shows no
  // method: when owner is the method, or for a constructor call written as
  // `Foo(...)`.
  const char* separator;

  // Whether the call writes type arguments for a method that has its own type
  // parameters.
  bool method_typeargs;
} infer_names_t;

// Infer type arguments for a generic call from its positional arguments.
// typeparams: the type parameters being inferred (TK_TYPEPARAMS).
// other_typeparams: the callee's OTHER still-open type parameters, or NULL.
// params: the callee's parameter list (TK_PARAMS).
// positional: the positional arguments after normalisation (TK_POSITIONALARGS).
// error_at: the node that anchors error messages (the call or TYPEREF).
// names: how the call is written. The messages use it, and method_typeargs
// says whether the call writes the type arguments for other_typeparams.
// Returns a TK_TYPEARGS node on success. Returns NULL on failure, and then at
// least one error has been reported.
ast_t* infer_typeargs(pass_opt_t* opt, ast_t* typeparams,
  ast_t* other_typeparams, ast_t* params, ast_t* positional,
  ast_t* error_at, const infer_names_t* names);

// Whether `typeargs`, inferred for the method `from`, are the only ones that
// the same call can get from inference for the method `to`, when each argument
// is at the same position in both. If so, and if `to` rejects them, inference
// can't make the call work with `to`. False when that isn't certain.
bool infer_gives_same(pass_opt_t* opt, ast_t* typeargs,
  deferred_reification_t* from, deferred_reification_t* to);

// True when a parameter at this position is bindable: the type mentions at
// least one type parameter from the given list in a direct or nested position.
bool infer_bindable_position(ast_t* type, ast_t* typeparams);

// True when type mentions any type parameter from the given list.
bool type_mentions_typeparams(ast_t* type, ast_t* typeparams);

// Return the parameter type pruned of parts that mention an open type
// parameter inside structure. Returns a borrowed pointer (the parameter type,
// one of its members, or NULL).
ast_t* antecedent_prune(ast_t* type, ast_t* typeparams);

// True when the argument subtree contains a dependent expression that lacks
// explicit types and will fail if visited before the parameter type is
// reified. Unlike is_antecedent_dependent (which marks any dependent
// expression), this returns false for arrays with an `as` type and lambdas
// with all parameters typed.
bool infer_needs_antecedent_type(ast_t* arg);

PONY_EXTERN_C_END

#endif
