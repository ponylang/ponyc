#ifndef EXPR_INFER_H
#define EXPR_INFER_H

#include <platform.h>
#include "call.h"
#include "../ast/ast.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

// How a generic call is written. infer_typeargs uses it to name the callee in
// its errors, and to show the type arguments in the same form as the call.
// method_typeargs, strict and partial_app also change what it infers.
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

  // Whether to resolve the type arguments without the loose rule for defaults
  // (see infer_typeargs).
  bool strict;

  // Whether the call is a partial application. The class that the compiler
  // makes for it only has the type parameters that it names. So the constraints
  // of the other ones can't make a type argument fit.
  bool partial_app;
} infer_names_t;

// Infer type arguments for a generic call from its positional arguments.
// typeparams: the type parameters being inferred (TK_TYPEPARAMS).
// other_typeparams: the callee's OTHER still-open type parameters, or NULL.
// params: the callee's parameter list (TK_PARAMS).
// positional: the positional arguments after normalisation (TK_POSITIONALARGS).
// namedargs: the call's named arguments node (TK_ARGORDER after normalisation
// when arguments are out of parameter order, TK_NONE, or NULL).
// error_at: where errors are reported. For the type arguments of a method, it
// must be the call (a TK_CALL with the method reference as its first child),
// because they are checked as type arguments of that method. For the type
// arguments of a type, it's the TYPEREF.
// names: how the call is written. The messages use it, and method_typeargs
// says whether the call writes the type arguments for other_typeparams.
// With strict, a default has to fit without recovering a constructor call,
// without giving a literal its type from another branch, and without checking
// the branches of a control-flow expression one by one. Only an iftype with a
// literal in it is still checked by its branches. Without strict, a default
// can also fit in those ways: that's the loose rule for defaults. The result
// with such defaults is used if the arguments are known to fit it. If a part of
// the call can't be checked yet, it's used only if the call is known not to
// accept the result without them. In both cases, the result without them is
// used instead if it's valid, the receiver of a method call rules out the one
// with them and is known to allow the other one, and the arguments aren't known
// not to fit that.
// visit_args: whether to visit arguments that the caller skipped because
// infer_needs_antecedent_type is true for them. This happens only if a type
// parameter without a default is undetermined otherwise. Such an argument can
// turn out to need no type, and then it is used for the inference. Pass true
// only while the expr pass visits the call, and only if the arguments are the
// call's own nodes, not copies.
// undecided: NULL, or set to whether this fails because ponyc can't tell what
// the type arguments are: a check has no answer and they depend on it, or there
// are too many checks without an answer.
// Returns a TK_TYPEARGS node on success. Returns NULL on failure, and then at
// least one error has been reported.
ast_t* infer_typeargs(pass_opt_t* opt, ast_t* typeparams,
  ast_t* other_typeparams, ast_t* params, ast_t* positional,
  ast_t* namedargs, ast_t* error_at, const infer_names_t* names,
  bool visit_args, bool* undecided);

// True when an argument for a parameter of this type can give one of
// `typeparams` a type argument: the type is one of them, a named type with one
// anywhere in its type arguments, or a tuple with such an element. An alias
// doesn't count, and neither does a union, an intersection or an arrow outside
// of type arguments. But a written union of equivalent tuples counts as the
// tuple that they join to, and the aliases in it count as what they name. A
// type parameter that is only in a type argument that an alias drops doesn't
// count.
bool infer_bindable_position(ast_t* type, ast_t* typeparams);

// Whether an argument for a parameter of this type can change what
// infer_typeargs finds.
bool infer_uses_arg(ast_t* type, ast_t* typeparams);

// True when type mentions any type parameter from the given list.
bool type_mentions_typeparams(ast_t* type, ast_t* typeparams);

// Return the parameter type pruned of parts that mention an open type
// parameter inside structure. Returns a borrowed pointer (the parameter type,
// one of its members, or NULL).
ast_t* antecedent_prune(ast_t* type, ast_t* typeparams);

// The next node up from `ast` that has the value of `ast` as its own value, or
// as an element of a tuple. For the value of a break, it's the loop. NULL if
// there is no such node, such as for a condition, for a call argument or for
// the right side of an assignment. Two results are different: for an element of
// an array literal, it's the sequence that holds the elements, and for the
// `TK_DOT` of a call, it's the call. When `through_array` is true, also walks
// through `TK_ARRAY` and `.values()` on an array literal.
ast_t* antecedent_parent(ast_t* ast, bool through_array);

// True when an expression in the argument takes its type from the parameter
// type, lacks explicit types, and can fail if visited before the parameter type
// is reified. Unlike is_antecedent_dependent (which marks any dependent
// expression), this returns false for arrays with an `as` type and lambdas with
// all parameters typed. It can be true for an argument that needs no type: the
// expression can be the value of a break in the condition of a repeat loop, and
// that value isn't used if the loop's body always leaves the loop.
bool infer_needs_antecedent_type(ast_t* arg);

// True when `node` contains a `let` or `var` declaration in the enclosing
// scope (not inside a sub-scope, method, lambda, or object literal).
bool infer_has_scope_decl(ast_t* node);

// Whether `ast` in a constructor (`TK_NEW`) can be visited early after an
// earlier sibling stopped. Returns true only when `ast` assigns a field of
// `this`, contains no `this` whose completeness depends on untyped code
// outside `ast`, and contains no unvisited discarded assignment whose
// flow_has_previous_value result can change when untyped code outside `ast`
// finishes the expr pass.
bool infer_should_visit_after_stop(pass_opt_t* opt, ast_t* ast);

// Visits `*value`, an argument or the right side of an assignment in a
// constructor (`TK_NEW`), in the expr pass before the parameter or the left
// side that it's for has a type. Leaves expressions that may take a type from
// there unvisited and sets `stopped`, while still visiting sibling control
// branches and later parts that satisfy infer_should_visit_after_stop. A later
// visit of `*value` does the rest. Returns false if the expr pass must stop.
bool infer_visit_before_type(pass_opt_t* opt, ast_t** value, bool* stopped);

// The internal annotation on a call argument not used for type inference that
// was deferred past an earlier skipped argument.
#define DEFERRED_INFER_ARG_ANNOTATION "ponyint_deferred_infer_arg"

// Visits unvisited arguments in `ao->arg_nodes` at indices `ao->order[0..step)`
// in a constructor (`TK_NEW`) before their parameter types are known. Leaves
// parameter-dependent expressions unvisited, and after a stop skips arguments
// that do not assign a field of `this` or whose early typing could mistype
// `this` or a discarded assignment. Updates `ao->arg_nodes` entries in place.
// Returns false on AST_FATAL.
bool infer_visit_earlier_args_before_type(pass_opt_t* opt,
  call_arg_order_t* ao, size_t step);

// Visits any unvisited earlier arguments in `ao` at written steps `[0..limit)`
// marked with DEFERRED_INFER_ARG_ANNOTATION whose untyped skippable expressions
// can affect `target` (or transitively another deferred argument being
// flushed). Updates `ao->arg_nodes` entries in place. No-op outside a
// constructor (`TK_NEW`), when `limit` is 0, or when `target` is NULL,
// TK_NONE, or already visited. Returns false on AST_FATAL.
bool infer_flush_deferred_args(pass_opt_t* opt, call_arg_order_t* ao,
  size_t limit, ast_t* target);

// Whether `ast`, a call argument or a value in one, gets no type from its
// context because another argument of the call has an error. That error is
// reported already. The call has the error type, and any error of its own is
// reported too.
bool infer_stopped_by_other_arg(ast_t* ast);

PONY_EXTERN_C_END

#endif
