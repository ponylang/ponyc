#ifndef EXPR_CALL_H
#define EXPR_CALL_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"
#include "../type/reify.h"
#include "../type/guard.h"
#include "../type/lookup.h"

PONY_EXTERN_C_BEGIN

typedef struct infer_names_t infer_names_t;

// Add the defaults of a method's `typeparams` that `typeargs`, the type
// arguments that the program writes, leaves out. Each one that this adds has
// AST_FLAG_DEFAULT_TYPEARG. Reports an error and returns false when a type
// parameter that needs one has no default.
bool add_default_typeargs(pass_opt_t* opt, ast_t* typeparams, ast_t* typeargs);

// How many of a method reference's `typeargs` the program writes, or 0 when
// they are inferred. `typeargs` can be NULL.
size_t written_typeargs(ast_t* typeargs);

/**
 * Works out the type arguments of a call on a receiver with several members,
 * for each member by itself. Sets `*typeargs` to them, or to NULL if a single
 * method decides them. `written` has the type arguments that the call writes,
 * or is NULL. `positional` has the arguments to infer the type arguments from,
 * or is NULL to use the defaults. `names` and `visit_args` are as for
 * infer_typeargs. Gives `lhs` the signature of the members that take the type
 * arguments. Returns false after an error.
 */
bool find_members_typeargs(pass_opt_t* opt, ast_t* call, ast_t* lhs,
  ast_t* written, ast_t* positional, const infer_names_t* names,
  bool visit_args, ast_t** typeargs);

// Whether the receiver of `call` can still make the call if its method gets
// `typeargs`. They can give the method a result that an iso or trn receiver, or
// one from outside the enclosing recover expression, can't return.
// GUARD_REL_INDETERMINATE if ponyc can't tell whether it can return that, or
// whether it can take the arguments.
// `out_result` and `must_be_sendable` can be NULL. `*out_result` is that
// result, or NULL. The caller frees it. If ponyc can't tell,
// `*must_be_sendable` is whether the reason is the rule about receivers from
// outside the enclosing recover expression.
guard_rel_t receiver_allows_typeargs(pass_opt_t* opt, ast_t* call,
  ast_t* typeargs, ast_t** out_result, bool* must_be_sendable);

// Whether `typeargs` can be the type arguments of `method`, a reference to a
// method without type arguments. Reports an error if they can't.
bool check_method_typeargs(pass_opt_t* opt, ast_t* method, ast_t* typeargs);

bool method_check_type_params(pass_opt_t* opt, ast_t** astp);

// Whether the rules for a 'noalloc' method apply to `ast`: the method around it
// is 'noalloc', and `ast` isn't in one of these places:
// - A default argument of that method. It runs as part of a call that leaves
//   out the argument.
// - A branch that an ifdef doesn't take in this build.
// - The then branch of an iftype whose condition is IFTYPE_FALSE, or the else
//   branch of one whose condition is IFTYPE_TRUE (guard_eval_iftype).
// - A condition of a repeat that nothing reaches.
// Code in a method of an object literal belongs to that method, also if the
// literal is in such a place: a literal that is a primitive can have an _init,
// which always runs. Call this only in the expr pass, which replaces each ifdef
// by an if.
bool in_noalloc_code(pass_opt_t* opt, ast_t* ast);

// In a 'noalloc' method, checks that a match can compare a value with
// `pattern`, a part of a pattern that visit_value_patterns gives. The rule for
// the eq method is the one for a call of it.
bool check_noalloc_eq(pass_opt_t* opt, ast_t* pattern);

// Whether `ast` is a reference to a method, with or without type arguments. The
// references of partial applications, such as TK_FUNAPP, don't count.
bool is_method_ref(ast_t* ast);

// Returns ref without its type arguments. A reference to a generic method
// wraps the unqualified reference and its type arguments.
ast_t* method_ref_unqualified(ast_t* ref);

// The type arguments of `ref`, a reference to a method, or NULL when it has
// none.
ast_t* method_ref_typeargs(ast_t* ref);

// The number of arguments that C passes to the method of `address`, an
// addressof on a method, without the receiver. The method that runs can have
// more parameters, and then the call runs the default arguments of the others.
size_t addressof_param_count(ast_t* address);

// Remove the default arguments from the type of `method_ref`, a reference to a
// method. Don't use this for a call that doesn't have all its arguments yet: it
// gets the missing ones from there. A default argument can use a method with
// default arguments too. If the types kept their copies, the size of the
// program would at least double with each level of that.
void drop_default_args(ast_t* method_ref);

// The receiver of `call` when `call` is a method chain (x.>m()), or NULL.
ast_t* chain_receiver(ast_t* call);

// The consumed_value_type of `call`, a method chain, or NULL if `call` isn't a
// method chain.
ast_t* consumed_chain_type(pass_opt_t* opt, ast_t* call);

/**
 * Returns `dest_type` normalized to a single TK_NOMINAL with a single concrete
 * capability, or a single TK_TYPEPARAMREF with a single concrete capability in
 * `{iso, trn, val}`, for constructor recovery, or NULL if `dest_type` does not
 * qualify. Unfolds type aliases, distributes viewpoints over compound
 * right-hand sides, and normalizes valid intersections and unions. Evaluates
 * type parameters under narrowed constraints when satisfiable, or under
 * declared constraints when narrowed constraints leave zero valid
 * instantiations or cannot be decided. Simplifies viewpoints when every
 * instantiation has readable origins and yields the same single concrete
 * capability and ephemerality, returning NULL when a viewpoint's declared
 * constraints are unsatisfiable or undecided. For a normalized TK_TYPEPARAMREF
 * without an explicit concrete capability, resolves a single base capability
 * in `{iso, trn, val}` and its target ephemerality (`TK_EPHEMERAL` when any
 * surviving instantiation after modifiers is `iso^` or `trn^`, else
 * `TK_NONE`) from its declared constraints or the satisfiable active
 * constraints of its connected dependency component at `pos` (see
 * typeparam_single_cap_target).
 * `pos` is the expression AST used for enclosing `iftype` and guard
 * reachability checks, or NULL when none applies. The caller frees the result
 * with ast_free_unattached.
 */
ast_t* newref_target_type(ast_t* dest_type, ast_t* pos, pass_opt_t* opt);

/**
 * Like newref_target_type, and sets `*out_indeterminate` to whether the result
 * is NULL because the target can't be decided. It's false for a nominal target
 * with an undecided viewpoint, although that gives NULL too.
 * `out_indeterminate` can be NULL.
 */
ast_t* newref_target_type_ex(ast_t* dest_type, ast_t* pos,
  bool* out_indeterminate, pass_opt_t* opt);

/**
 * Whether automatic constructor recovery makes an object with the capability
 * `src_cap` a `dest_cap`.
 */
bool cap_lifts_to_target(token_id src_cap, token_id dest_cap);

/**
 * Whether `target` can possibly normalize to a TK_TYPEPARAMREF without an
 * explicit concrete capability (and therefore produce an indeterminate
 * target-capability check).
 */
bool newref_target_may_be_indeterminate(ast_t* target);

/**
 * Whether `value` is a direct constructor call (itself or at the end of a
 * TK_SEQ chain).
 */
bool is_newref_call_value(ast_t* value);

typedef enum
{
  NEWREF_TARGET_UNCHECKED = 0,
  NEWREF_TARGET_DECIDED,
  NEWREF_TARGET_INDETERMINATE
} newref_target_state_t;

/**
 * Reusable cache for normalized constructor-recovery targets across sibling
 * expressions sharing `(dest_type, target_pos)`. Initialize to
 * `{ NEWREF_TARGET_UNCHECKED, NULL }` and release with
 * `newref_target_cache_free`.
 */
typedef struct newref_target_cache_t
{
  newref_target_state_t state;
  ast_t* resolved;
} newref_target_cache_t;

/**
 * Frees any cached resolved target stored in `cache` and resets it to
 * NEWREF_TARGET_UNCHECKED.
 */
void newref_target_cache_free(newref_target_cache_t* cache);

/**
 * The type of `value`, a direct constructor call on a concrete type or
 * constructable type parameter (itself or at the end of a TK_SEQ chain)
 * whose capability lifts to the capability of `dest_type` (normalized with
 * `newref_target_type` at `target_pos`), recovered to that target capability.
 * NULL if `value` isn't such a call or can't be recovered. If checking a
 * TK_TYPEPARAMREF target for a single concrete capability is indeterminate,
 * returns NULL, and when `report_indet` is true also reports a compile error
 * and sets `*had_error` (when non-NULL) to true. When `undecided` is non-NULL,
 * sets it to whether ponyc can't tell if the call can be recovered. If the
 * capability of the target is indeterminate, the result is NULL, even if the
 * arguments rule out every capability. If ponyc can't tell whether an argument
 * can be written into the recovered object, the result is the type that the
 * call has if every such argument can. When `undecided` is NULL, an argument
 * like that counts as one that can't be written. When `cache` is non-NULL,
 * caches the normalized target and indeterminacy outcome across calls sharing
 * `(dest_type, target_pos)`. When `out_resolved` is non-NULL, initializes
 * `*out_resolved` to NULL and, when returning non-NULL for a resolved target,
 * stores a caller-owned copy of that resolved target in `*out_resolved`. The
 * caller frees both the result and `*out_resolved` with ast_free_unattached.
 */
ast_t* recovered_newref_type_cached(ast_t* dest_type, ast_t* target_pos,
  ast_t* value, bool report_indet, bool* had_error, bool* undecided,
  newref_target_cache_t* cache, ast_t** out_resolved, pass_opt_t* opt);

/**
 * Like recovered_newref_type_cached with `target_pos == value`,
 * `report_indet == true`, and no cache.
 */
ast_t* recovered_newref_type_resolved(ast_t* dest_type, ast_t* value,
  bool* had_error, ast_t** out_resolved, pass_opt_t* opt);

/**
 * Like recovered_newref_type_resolved with `out_resolved == NULL`.
 */
ast_t* recovered_newref_type(ast_t* dest_type, ast_t* value, bool* had_error,
  pass_opt_t* opt);

/**
 * Like recovered_newref_type_cached with `report_indet == false`, no cache,
 * and `out_resolved == NULL`.
 */
ast_t* recovered_newref_type_try_at(ast_t* dest_type, ast_t* target_pos,
  ast_t* value, pass_opt_t* opt);

/**
 * Whether `recovered`, the type of `value` after a recovery, fits `target`. It
 * also does if it fits `resolved`, which is the resolved target from
 * recovered_newref_type_cached or NULL, or if the constraints of the type
 * parameters at `value` make it fit. `bare_arg` and `errorf` are as for
 * value_type_fits.
 */
bool newref_recovered_fits(ast_t* value, ast_t* recovered, ast_t* target,
  ast_t* resolved, bool bare_arg, errorframe_t* errorf, pass_opt_t* opt);

/**
 * Whether the constructor call `value` can fit `target` if the call recovers
 * the new object to some capability, for a `target` whose capability ponyc
 * can't tell. True if a check can't tell. A type parameter can turn out to have
 * only the capability that the call recovers to, whatever its constraint says.
 * If `value` is in another expression whose value it can be, `outer` is that
 * one, or else NULL. `target_pos` is as for recovered_newref_type_cached.
 */
bool newref_may_recover_to_fit(ast_t* value, ast_t* target, ast_t* outer,
  ast_t* target_pos, pass_opt_t* opt);

/**
 * Checks whether `value` is a direct constructor call whose capability can
 * lift and whose target capability check against `dest_type` at `target_pos`
 * is indeterminate. If so, reports the compile error at `value` and returns
 * true. When `cache` is non-NULL, caches the normalized target and
 * indeterminacy outcome across sibling calls sharing
 * `(dest_type, target_pos)`.
 */
bool newref_value_is_indeterminate(ast_t* dest_type, ast_t* target_pos,
  ast_t* value, newref_target_cache_t* cache, pass_opt_t* opt);

/**
 * Whether a value of type `type` can go to `target`. With `bare_arg`, `target`
 * is the type of a parameter of a bare function or bare lambda, and a
 * `Pointer[A]` also fits `Pointer[None]` when its capability does: C code
 * takes both as a `void*`. If the value doesn't fit, adds why to `errorf`,
 * which can be NULL.
 */
bool value_type_fits(ast_t* type, ast_t* target, bool bare_arg,
  errorframe_t* errorf, pass_opt_t* opt);

// Extend positional arguments and apply named arguments for a call.
bool normalise_args(pass_opt_t* opt, ast_t* params, ast_t* positional,
  ast_t* namedargs);

// Apply inferred type arguments to a call's LHS (reify and replace).
bool apply_typeargs(pass_opt_t* opt, ast_t** astp, ast_t* typeargs,
  ast_t* inferred_from);

// Type `lhs`, a reference to a method with type arguments, from the
// specialization that they select, if there is one. A lookup before the type
// arguments were known can't choose it. `call` is as in lookup_called, or NULL.
void settle_specialization(pass_opt_t* opt, ast_t* call, ast_t* lhs);

/**
 * Gives `ref`, the method of an addressof on a receiver of type `r_type`, the
 * signature of the function that the addressof makes. `method` is what the
 * lookup of `ref` found. This adds the type arguments of `ref` to it. Reports
 * an error and returns false if the types of its members can't be combined.
 */
bool settle_address(pass_opt_t* opt, ast_t* ref, ast_t* r_type,
  deferred_reification_t* method);

// Find the accessible method definition referenced by a constructor-path LHS
// (Type, Type.m, Type~m, or qualified forms). Sets *out_def to the owning
// concrete type definition. Returns NULL when lhs is not such a reference.
ast_t* constructor_path_member(pass_opt_t* opt, ast_t* lhs, ast_t** out_def);

// Pre-order hook for TK_CALL: infer type arguments before child visiting.
ast_result_t expr_pre_call(pass_opt_t* opt, ast_t** astp);

// Whether `node` is a partial-application TK_CALL.
bool call_is_partial_app(pass_opt_t* opt, ast_t* node);

// Pre-visits a partial-application TK_CALL and its arguments in evaluation
// order without lowering the partial application to a lambda yet. Does nothing
// if `*node` was already pre-visited. Returns false if the expr pass must stop
// (AST_FATAL).
bool call_pre_visit_partial_app(pass_opt_t* opt, ast_t** node);

// Normalised positional arguments (and parameter nodes when `params` is
// non-NULL) indexed by `order[step]` in written evaluation order
// (`TK_ARGORDER` when reordered, else positional order). Initialise with
// call_arg_order_init and free with call_arg_order_free.
typedef struct call_arg_order_t
{
  size_t count;
  size_t order_count;
  ast_t** param_nodes;
  ast_t** arg_nodes;
  size_t* order;
} call_arg_order_t;

void call_arg_order_init(call_arg_order_t* out, ast_t* params,
  ast_t* positional, ast_t* namedargs);

void call_arg_order_free(call_arg_order_t* order);

// Checks that the receiver of method reference `ref` can call the method with
// any values of its parameter types, using the result. `ast` is where errors
// point. Also stores what `this` is in the method, for code generation.
bool check_method_ref_receiver(pass_opt_t* opt, ast_t* ast, ast_t* ref);

// Whether the value pattern `pattern` could call `eq` if its type was `type`,
// which is its own type or the one that it has if it's consumed. `cap` is the
// receiver capability of the `eq` that the lookup on its own type gave. Each
// member of a union only needs the capability of its own `eq`. Unlike a call, a
// match doesn't recover the receiver.
bool pattern_receiver_accepted(pass_opt_t* opt, ast_t* pattern, ast_t* type,
  token_id cap);

// Adds the frames that say why pattern_receiver_accepted is false.
void pattern_receiver_frames(pass_opt_t* opt, errorframe_t* frame,
  ast_t* pattern, ast_t* type, token_id cap);

// Check that `type` is concrete, so that a bare method can be found from it
// with no value. `type` is the type of `receiver`, or what that type is outside
// an enclosing iftype. If it isn't concrete, report `msg` at `ast`, and why.
bool check_bare_receiver(pass_opt_t* opt, ast_t* ast, ast_t* receiver,
  ast_t* type, const char* msg);

// Report whether `receiver` of an infix binary operator or a `.>` call can stay
// unaliased: a local, parameter, or `this` (excluding lowered object-literal
// fields) that `positional` does not consume, reassign, or pass to `addressof`.
// `positional` is NULL if it runs before the receiver is read.
bool receiver_stays_unaliased(pass_opt_t* opt, ast_t* receiver,
  ast_t* positional);

// The type that the method of `lhs` is looked up in if its receiver has type
// `type`: what the receiver is where the method runs (an alias, for a partial
// application and some infix operators), without the members of a union that a
// value doesn't need. Use it for each lookup of the method that a call runs.
// Returns `type`, a new type that the caller owns, or NULL if an alias of the
// receiver has no type. Pass the type of the receiver, not an earlier result:
// an alias of an alias can be another type.
ast_t* called_receiver_type(pass_opt_t* opt, ast_t* lhs, ast_t* type);

// called_receiver_type for a partial application of `method`, a method
// definition, before there is a method reference.
ast_t* partial_receiver_type(pass_opt_t* opt, ast_t* method, ast_t* type);

// The type of the receiver of `method_ref`, with the alias that some infix
// operators take. It can still have redundant members. To look up the method,
// use called_receiver_type. Aliases `receiver_type` with `alias_keep_ephemeral`
// when `method_ref` carries `INFIX_ALIASED_RECEIVER_ANNOTATION`. Returns
// `receiver_type` unchanged when no aliasing applies, a newly allocated tree
// (owned by caller) when it does, or NULL only during PASS_EXPR on an invalid
// type alias (non-NULL after PASS_EXPR succeeds).
ast_t* method_ref_effective_receiver_type(ast_t* method_ref,
  ast_t* receiver_type, pass_opt_t* opt);

// Whether `name` is the method of an `and` or an `or`. Bool's can skip the
// right operand of an infix call. Other types' methods can't.
bool can_short_circuit(const char* name);

// Unwrap enclosing single-child TK_SEQ parentheses around `ast`.
ast_t* unwrap_single_seq_expr(ast_t* ast);

bool expr_call(pass_opt_t* opt, ast_t** astp);

/**
 * Whether `def_arg`, a parameter's default argument or TK_NONE, is one that
 * passes the omitted argument on. The parameter is one of a partial
 * application's lambda. A call that omits the argument makes the lambda's own
 * call omit it too. `AST._is_omitted_argument` in
 * `tools/lib/ponylang/pony_compiler/pony_compiler/ast.pony` tests for the same
 * nodes. If the two differ, `AST.visit` gives a tool nodes without source text.
 */
bool is_passed_on_default(ast_t* def_arg);

/**
 * The argument that the call in `method`, the method of a partial application's
 * lambda, gets from the lambda's parameter `param`.
 */
ast_t* passed_on_arg(ast_t* method, ast_t* param);

/**
 * A version of `method`, the method of a partial application's lambda, that has
 * only the `count` parameters at the positions `present`, in ascending order.
 * Each other parameter has a default argument that is_passed_on_default
 * accepts, and the call in the body omits the argument for it. The version
 * isn't one of the type's members. They are its scope, and ast_parent gives
 * NULL for it. The caller frees it.
 */
ast_t* omitting_method_ast(ast_t* method, size_t count, const size_t* present);

/**
 * Whether `call` can run `fun`, the definition of a member's method, on a
 * receiver of type `r_type`. The receiver may have to recover for that, and an
 * enclosing recover expression can forbid the call. Without `all_args`, an
 * argument that takes its type from the parameter doesn't rule out a method.
 * `typeargs` has the method type arguments that are known, or is NULL. A result
 * that needs others doesn't rule one out either, and neither does a parameter
 * that a partial application has no argument for. Returns
 * GUARD_REL_INDETERMINATE if ponyc can't tell. `*cause` is then why, unless it
 * already has a cause. This can also set `*cause` and return GUARD_REL_NO. The
 * caller frees it with undecided_cause_free. `cause` can be NULL.
 */
guard_rel_t call_may_use_method(pass_opt_t* opt, ast_t* call, ast_t* r_type,
  ast_t* fun, ast_t* typeargs, bool all_args, undecided_cause_t* cause);

/**
 * Checks that ponyc can tell, for each member of an intersection in the type of
 * the receiver, whether the receiver can call its method. Reports an error if
 * ponyc can't tell. The lookups of `user`, a call or an `addressof` of the
 * method `lhs`, leave out such a member. `typeargs` and `all_args` are as in
 * call_may_use_method. With `typeargs`, a method that definitely can't take
 * them doesn't count.
 */
bool check_members_decided(pass_opt_t* opt, ast_t* user, ast_t* lhs,
  ast_t* typeargs, bool all_args);

// Adds a frame to an error: the receiver, of type `r_type`, has to recover, and
// ponyc can't tell whether it can if the call returns `result`.
void undecided_result_frame(errorframe_t* frame, ast_t* pos, ast_t* r_type,
  ast_t* result, pass_opt_t* opt);

// Like undecided_result_frame, for a receiver from outside a recover
// expression.
void undecided_sendable_result_frame(errorframe_t* frame, ast_t* pos,
  ast_t* result, pass_opt_t* opt);

/**
 * call_may_use_method for an `addressof`, where `from` is the reference to the
 * method. C can pass any values of the parameter types and gets the result, so
 * a receiver can recover only if all of them are safe.
 */
guard_rel_t addressof_may_use_method(pass_opt_t* opt, ast_t* from,
  ast_t* r_type, ast_t* fun, ast_t* typeargs, undecided_cause_t* cause);

/**
 * Whether the arguments of a call on a receiver of type `type` can rule out the
 * method of a member of `type` (see call_may_use_method).
 */
bool args_can_drop_members(pass_opt_t* opt, ast_t* type);

/**
 * Sets `*p_type` to the type that `arg`, an argument of `call` for `param`,
 * gets if it takes its type from the parameter. `param` is a parameter in the
 * call's signature. The type can be another one than there if the call can run
 * the methods of several members of a union. Reports an error and returns false
 * if the methods have no such type.
 *
 * `*p_type` is NULL if the one in the signature counts: if all members take the
 * same type, if the type depends on type arguments that aren't inferred yet, or
 * if the members have no such type but arguments can still rule some of them
 * out. The caller frees it.
 */
bool call_context_param(pass_opt_t* opt, ast_t* call, ast_t* param, ast_t* arg,
  ast_t** p_type);

PONY_EXTERN_C_END

#endif
