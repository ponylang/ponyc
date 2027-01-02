#ifndef TYPE_LOOKUP_H
#define TYPE_LOOKUP_H

#include <platform.h>
#include "reify.h"
#include "../ast/ast.h"
#include "../pass/pass.h"

PONY_EXTERN_C_BEGIN

/**
 * Lazy, stack-owned cache of the dispatched `this` capability for calling a
 * `fun box` method on `receiver`. Initialize with `dispatch_this_ref_init`
 * before a lookup or chain call and release with `dispatch_this_ref_destroy`
 * when done; `receiver` and `from` must stay alive for the lifetime of the
 * struct.
 */
typedef struct dispatch_this_ref_t
{
  ast_t* receiver; // outermost call receiver (non-owning)
  ast_t* from;     // call reference or pattern site (non-owning, may be NULL)
  token_id cap;    // TK_REF / TK_VAL / TK_BOX when concrete; TK_NONE otherwise
  ast_t* open;     // non-NULL only when open (owned by this struct)
  bool computed;
} dispatch_this_ref_t;

static inline dispatch_this_ref_t dispatch_this_ref_init(ast_t* receiver,
  ast_t* from)
{
  dispatch_this_ref_t dt = { receiver, from, TK_NONE, NULL, false };
  return dt;
}

static inline void dispatch_this_ref_destroy(dispatch_this_ref_t* dt)
{
  if(dt != NULL)
  {
    ast_free_unattached(dt->open);
    dt->open = NULL;
  }
}

// Find a member of a type by name. Reports an error when not found. Also
// returns NULL, after reporting that error, for a found method whose default
// argument doesn't type-check. Asserts if the type is a kind that cannot have
// members.
deferred_reification_t* lookup(pass_opt_t* opt, ast_t* from, ast_t* type,
  const char* name);

// Find a member of a type by name, returning NULL when the type has no
// such member or cannot have members. Reports no errors of its own, but a
// found method whose default argument doesn't type-check reports that error
// and also gives NULL.
deferred_reification_t* lookup_try(pass_opt_t* opt, ast_t* from, ast_t* type,
  const char* name, bool allow_private);

// The method or field named `name` that a call at `from` on `type` uses.
// `typeargs` is the call's method type arguments, or NULL when the call has
// none or they aren't known yet. The result is that of `lookup`, with two
// differences. `typeargs` can decide a guard on the method's own type
// parameters, so the result can be a specialization where `lookup` gives the
// default method. And a method of a member of an intersection only counts if
// the receiver can call it and it can take `typeargs`. If no member has such a
// method, they all count, so the caller still has to check the receiver and the
// type arguments. If `from` is the operand of an `addressof`, whether the
// receiver can call a method also depends on its parameter and result types
// (see addressof_may_use_method).
//
// A member's method also doesn't count if ponyc can't tell whether the receiver
// can call it, or whether it can take `typeargs`. The result then silently has
// only the types of the others. So before a call or an `addressof` uses the
// result, check with lookup_undecided_member that there is no method that the
// receiver may be able to call.
// TODO(#9558): that doesn't find one that only the type arguments leave out.
//
// Before the reach pass, a guard that takes too much work to check is
// undecided, which gives the default method. The reach pass always finds the
// method that runs.
//
// With `errors`, reports an error when it gives NULL. It also gives NULL when
// `type` leads to an intersection for which lookup_mixes_kinds holds. Without
// `errors`, it doesn't check that, because the type can come from a type
// argument of generic code, and it reports only what lookup_try reports.
deferred_reification_t* lookup_call(pass_opt_t* opt, ast_t* from, ast_t* type,
  const char* name, ast_t* typeargs, bool errors, bool allow_private);

// lookup_call without errors for `member`, which is `receiver` or one of the
// types in it, but not a union, an intersection, an alias or a type parameter,
// or a viewpoint of one. In a call, `this` has the same capability in the `fun
// box` method of each of those types, and it depends on the whole receiver. So
// this can find another specialization than a lookup on `member` alone. It also
// finds a private method of another package, and it doesn't check default
// arguments.
deferred_reification_t* lookup_call_member(pass_opt_t* opt, ast_t* from,
  ast_t* receiver, ast_t* member, const char* name, ast_t* typeargs);

// lookup_call for `call`. A member of an intersection only counts if the call's
// arguments and the member's result allow it (see call_may_use_method).
deferred_reification_t* lookup_called(pass_opt_t* opt, ast_t* call, ast_t* from,
  ast_t* type, const char* name, ast_t* typeargs, bool errors,
  bool allow_private);

typedef enum undecided_rule_t
{
  // Nothing is recorded.
  UNDECIDED_NONE,
  // Whether a value of `type` is safe to store in the receiver.
  UNDECIDED_STORE,
  // Whether the receiver can return a `type`.
  UNDECIDED_RETURN,
  // Whether `type` is sendable. The receiver is from outside the enclosing
  // recover expression.
  UNDECIDED_SENDABLE_ARG,
  UNDECIDED_SENDABLE_RESULT,
  UNDECIDED_SENDABLE_RECEIVER
} undecided_rule_t;

// Why ponyc can't tell whether a receiver can call a method: the first thing
// that it can't tell about. The pointers are NULL with UNDECIDED_NONE.
typedef struct undecided_cause_t
{
  undecided_rule_t rule;
  // A node with the position that errors point to.
  ast_t* pos;
  ast_t* type;
  // The type of the receiver, or of the member of it that decides this.
  ast_t* r_type;
} undecided_cause_t;

void undecided_cause_free(undecided_cause_t* cause);

// A method of a member of an intersection for which ponyc can't tell whether
// the receiver of a call can call it.
typedef struct undecided_member_t
{
  // The definition of the method, with the type arguments of its type.
  ast_t* fun;
  undecided_cause_t cause;
  // Whether the receiver can call another member's method with this name.
  bool has_other;
} undecided_member_t;

// Finds a method that lookup_called, or lookup_call if `call` is NULL, leaves
// out although ponyc can't tell whether the receiver can call it. If there is
// such a method, sets `*member` to the first one, which the caller frees with
// undecided_member_free. Reports no errors.
//
// A method with the same types as another member's counts too. These don't
// count: one that definitely can't take `typeargs`, a private one of a package
// other than that of `from`, and one of a type in a union, if that union is in
// an arrow or in the constraint of a type parameter.
//
// `all_args` is as in call_may_use_method. `own_typeargs` has the type
// arguments of the call, or is NULL. They only matter for `member->has_other`.
bool lookup_undecided_member(pass_opt_t* opt, ast_t* call, ast_t* from,
  ast_t* type, const char* name, ast_t* typeargs, ast_t* own_typeargs,
  bool all_args, undecided_member_t* member);

void undecided_member_free(undecided_member_t* member);

// Like lookup_call, but doesn't check the default arguments of the method. Use
// it only when the call uses none, or when another lookup checks those that it
// uses. lookup_call leaves out the ones that the call supplies, but only when
// `from` is the call's reference to the method. With another `from`, it rejects
// a default argument that calls its own method, even if that call supplies it.
deferred_reification_t* lookup_call_skip_defaults(pass_opt_t* opt, ast_t* from,
  ast_t* type, const char* name, ast_t* typeargs, bool errors,
  bool allow_private);

// Like lookup_call, for a use of the method that isn't a call and supplies only
// the first argument, as a match does for `eq`. It checks the default arguments
// of the other parameters.
deferred_reification_t* lookup_call_first_arg(pass_opt_t* opt, ast_t* from,
  ast_t* type, const char* name, bool errors);

// Like lookup_try, but gives the method without a guard when a method has
// specializations, even if the guard of one of them holds.
deferred_reification_t* lookup_try_default(pass_opt_t* opt, ast_t* from,
  ast_t* type, const char* name, bool allow_private);

// The methods of the method group holding `fun->ast` that a call with method
// type arguments `typeargs` (NULL when the call has none) can run, judged
// before full instantiation, and for any `this`: in declaration order, each
// specialization whose guard is true or undecided, up to and including the
// first true one, then the default method if no guard is true. For a method
// outside a method group, the list holds only that method. The method ASTs
// stay valid after `fun` is freed. Free the list with astlist_free.
//
// `lookup_reachable_methods_ex` also reports via `*indeterminate` whether any
// guard evaluated to indeterminate. When `stop_on_indeterminate` is true,
// evaluation stops before the first indeterminate guard (omitting it and all
// later declarations, including the default method); `indeterminate` must then
// be non-NULL. When `stop_on_indeterminate` is false, indeterminate
// specializations are included as non-excluded declarations and evaluation
// continues.
astlist_t* lookup_reachable_methods(pass_opt_t* opt,
  deferred_reification_t* fun, ast_t* typeargs);

astlist_t* lookup_reachable_methods_ex(pass_opt_t* opt,
  deferred_reification_t* fun, ast_t* typeargs, bool stop_on_indeterminate,
  bool* indeterminate);

// All candidate methods in the method group holding `method` without
// evaluating specialization guards: every specialization in declaration order,
// followed by the default method unless AST_FLAG_OVERRIDDEN_DEFAULT is set.
// For a method outside a method group, returns a 1-element list holding only
// `method`. Free the list with astlist_free.
astlist_t* lookup_all_group_methods(ast_t* method);

// A type that a call runs a method on. If `view` isn't NULL, it's an arrow, and
// the type is `type` as the left side of that arrow sees it. called_on_type
// gives that type. It writes out the aliases in `type`, so the result can be
// exponentially larger than `type`.
typedef struct called_on_t
{
  ast_t* type;
  ast_t* view;
  struct called_on_t* next;
} called_on_t;

// Unattached, unless it's `on->type` itself.
ast_t* called_on_type(called_on_t* on, pass_opt_t* opt);

// A method that a lookup finds. `called_on` lists the types that a call runs it
// on: the whole receiver, and each union member around the method, with the
// capability that the member has there. A receiver that satisfies the method's
// capability as any one of them can run it, as long as the members of every
// intersection around the method have the same capability.
//
// `reify` has the type arguments of the member that has `method`. Its `this` is
// that member too. For a method from the constraint of a type parameter, `this`
// is the outermost type parameter, or an arrow or an alias to it. In both
// cases, for a `fun box` method `this` uses the receiver's dispatched
// capability (a concrete capability or an open origin from
// `viewpoint_dispatch_this`).
// `reify` has no type arguments for the method's own type parameters.
//
// A list can have a method more than once. A later entry then leaves out what
// `called_on` has in an earlier entry of the same method, and there is no later
// entry if that leaves nothing. Two of those with a different `type` or `view`
// count as different, even if called_on_type gives the same type.
typedef struct found_method_t
{
  ast_t* method;
  deferred_reification_t* reify;
  called_on_t* called_on;
  struct found_method_t* next;
} found_method_t;

// Whether the methods named `name` that `type` can have don't all have the same
// number of type parameters, or are bare functions that don't have the same
// number of parameters. Counts methods that the receiver can't call too.
bool lookup_counts_differ(ast_t* type, const char* name);

// Whether the methods named `name` that a lookup on `type` can find are all
// partial, or all not. Sets `*partial` to which. This is quicker than a lookup.
// It's false if there is no method, and if a type has a method group, because
// its methods can differ.
bool lookup_all_partial_or_none(ast_t* type, const char* name, bool* partial);

// The methods named `name`, constructors included, that a call at `from` on
// `type` can resolve to, in the order that `type` lists its members. Doesn't
// check them against the receiver's capability. `typeargs` is the call's method
// type arguments, or NULL when the call has none. Only the first `written` of
// them can rule out a method. Which members of a union or an intersection count
// is the same as for lookup_method_caps, with these exceptions:
//
// * A method accepts the type arguments when it accepts the first `written`
//   ones, with its own defaults for the rest. This holds for a bare method
//   too. When `written` is 0, methods count whatever type parameters they have.
// * A member of a union in a type parameter's constraint doesn't count when the
//   type parameter can't be that member. If it can't be any of the members,
//   they all count.
// * Each member of a union inside an intersection counts when it has the method
//   and the method accepts the type arguments, whatever the union's other
//   members have.
// * This gives an empty list when `type` is an intersection, directly or
//   through an alias, an arrow or a type parameter's constraint, and no member
//   of it accepts the type arguments.
//
// If the list would be empty, each member of a union that has the method and
// accepts the type arguments counts, whatever the others have. lookup_call can
// find a method on a union whose members don't agree on a signature.
//
// The method ASTs belong to their definitions. Free the list with
// found_method_free. Reports no errors.
found_method_t* lookup_methods(pass_opt_t* opt, ast_t* from, ast_t* type,
  const char* name, ast_t* typeargs, size_t written);

void found_method_free(found_method_t* list);

// The most entries that lookup_method_caps gives: a method has one of six
// capabilities, or is bare.
#define FUN_CAP_MAX 7

// The receiver capabilities of the methods named `name` that a call at `from`
// can run on `type`, without duplicates. `typeargs` is the call's method type
// arguments, or NULL when the call has none. Every member of a union counts,
// but a union gives nothing when `name` can't be looked up on the whole union.
// A member of an intersection counts when it has the method and the method
// accepts `typeargs`, or when its method is bare. If that finds nothing on
// `type`, or on a union inside it, every member there that has the method
// counts. A union inside an intersection still counts only when the method that
// lookup gives for the union accepts `typeargs`. If all of this gives nothing
// for `type`, each member of a union that has the method counts, whatever the
// others have. A bare method gives TK_AT, and
// a behaviour gives TK_TAG. A field or a constructor gives nothing. The
// receiver's own capability isn't checked, so the result can include a method
// that the receiver can't call. `caps` has room for FUN_CAP_MAX entries.
// Returns the number of entries, which isn't 0 when lookup finds a function or
// a behaviour. Reports no errors. `type` can be one member of the receiver, so
// `dispatch_this` caches the dispatched `this` capability for the whole
// receiver (or NULL to compute from `type`).
int lookup_method_caps(pass_opt_t* opt, ast_t* from, ast_t* type,
  const char* name, ast_t* typeargs, dispatch_this_ref_t* dispatch_this,
  token_id* caps);

// What `this` stands for in a method that a call on `type` runs, as a new
// type that the caller owns: `TK_TAG` when `type` is concrete and all-`tag`,
// the dispatched `this` capability (`TK_REF`/`TK_VAL`/`TK_BOX`, an inner
// origin, or an open `TK_DISPATCHTHIS*`) otherwise, or a copy of `type` when
// undefined. `from` is the call's reference to the method (indicating `.` vs
// `.>` / `~`), or the pattern whose `eq` is called.
ast_t* lookup_receiver_this(ast_t* type, ast_t* from, pass_opt_t* opt);

// Finds a constructor `name` on `type` that has no `?` and accepts `typeargs`.
// If there is one, a call at `from` can't raise an error. Returns NULL if there
// is none. One member of an intersection is enough, because the object that the
// call makes fits every member. Every member of a union needs one. The iftypes
// around `from` narrow `type` and the type parameters in its constraint.
// `typeargs` is all of the call's method type arguments, or NULL when it has
// none. Reports no errors.
ast_t* lookup_total_constructor(pass_opt_t* opt, ast_t* from, ast_t* type,
  const char* name, ast_t* typeargs);

// Whether `type` has a method named `name`, private or not: every member of
// a union needs one, and one member of an intersection is enough. Unlike
// lookup_try, this doesn't need the members of a union to agree on a signature.
bool lookup_has_method(ast_t* type, const char* name);

// Whether the method named `name` of every object of `type` is bare. False if
// `type` doesn't have the method, or if lookup_mixes_kinds holds.
bool lookup_is_bare(ast_t* type, const char* name);

// Whether an object of `type` would need methods named `name` of more than one
// kind: ordinary, bare, or a constructor. No object can have two of them. In an
// intersection, it holds when no kind is common to all the members that have
// the method. In a union, it has to hold for every member.
bool lookup_mixes_kinds(ast_t* type, const char* name);

// Whether `typeargs`, all the method type arguments of a call, meet the
// constraints and constructability requirements of `method`. True when
// `typeargs` is NULL. `receiver` is what `this` stands for in a constraint:
// one member of a union or an intersection, or the type parameter whose
// constraint has the method. `dispatch_this` caches the dispatched `this`
// capability for the whole receiver.
bool lookup_typeargs_fit(pass_opt_t* opt, ast_t* from, ast_t* receiver,
  dispatch_this_ref_t* dispatch_this, deferred_reification_t* method,
  ast_t* typeargs);

// How a call can get an argument that it omits.
typedef enum
{
  OMITTED_NONE,   // it can't: a default argument is missing
  OMITTED_CALLEE, // the method that runs evaluates its default argument
  OMITTED_LOC,    // `__loc`, the location of the call
  OMITTED_ABSENT, // no method that can run has the parameter
  // It can't: some methods have `__loc`, and others have another default.
  OMITTED_MIXED,      // two members of an intersection
  OMITTED_MIXED_UNION // only members of a union
} omitted_default_t;

// How a call of `name` on `type` at `from` can get the argument that it omits
// for the parameter at `index`. Every member of a union needs a default
// argument there, or no such parameter. In a method group, each method that the
// call can run needs one, all of the same kind. A guard that takes too much work
// to check doesn't rule out a method. In an intersection, one member is
// enough, because an object satisfies all of them. `typeargs` is all the method
// type arguments of the call, or NULL. A member of an intersection doesn't
// count if the receiver or `typeargs` can't be used with its method. If that is
// true for every member, they all count. This assumes that the arguments allow
// receiver recovery. The order of the members doesn't matter. With
// OMITTED_NONE, sets `*missing` to a parameter without a default argument, or
// to NULL if there is none. `dispatch_this` caches the dispatched `this`
// capability for the whole receiver. Reports no errors.
omitted_default_t lookup_omitted_default(pass_opt_t* opt, ast_t* from,
  ast_t* type, dispatch_this_ref_t* dispatch_this, const char* name,
  ast_t* typeargs, size_t index, ast_t** missing);

// Whether `type`, a nominal type or an arrow with a nominal type on the right,
// has a member named `name`. Returns false for any other kind of type. When
// `lookup` returns NULL for a type that has the member, it has already
// reported why, for example a default argument that doesn't type-check.
bool lookup_has_member(ast_t* type, const char* name);

// Check whether a type name for `def` is accessible from the current module.
// Returns false and, when `errors` is true, reports an error at `from` if
// `name` is private and `def` is defined in another module.
bool lookup_check_private_type(pass_opt_t* opt, ast_t* from, ast_t* def,
  const char* name, bool errors);

// Check whether a method name on `def` is accessible from the current module.
// Returns false and, when `errors` is true, reports an error at `from` if
// `name` is private and `def` is defined in another module.
bool lookup_check_private_method(pass_opt_t* opt, ast_t* from, ast_t* def,
  const char* name, bool errors);

// Look up a member (field or method) named `name` on type definition `def`.
// Unwraps a `TK_METHODGROUP` to its default method. Returns NULL when `def`
// has no such member.
ast_t* lookup_member_def(ast_t* def, const char* name);

// Whether a method with capability `cap` can be called on an iso or trn
// receiver as if it were ref.
bool cap_can_recover(token_id cap);

// The types to compare to tell whether a method with capability `cap` can be
// called on a receiver of type `r_type`: it can when `*a_type` is a subtype of
// `*t_type`. When `can_recover` holds, a ref or box method may treat an iso or
// trn receiver as ref. `call` and `lhs` are where the capability changes are
// recorded. The caller frees `*t_type`, and frees `*a_type` when it isn't
// `r_type`.
void receiver_check_types(pass_opt_t* opt, ast_t* call, ast_t* lhs,
  ast_t* r_type, token_id cap, bool can_recover, ast_t** a_type,
  ast_t** t_type);

// Whether a call to `method` checks the capability of its receiver.
bool method_checks_receiver(ast_t* method);

// Whether a method with capability `cap` can be called on a receiver of type
// `r_type`. The other arguments are those of receiver_check_types.
bool receiver_type_may_call(pass_opt_t* opt, ast_t* call, ast_t* lhs,
  ast_t* r_type, token_id cap, bool can_recover);

PONY_EXTERN_C_END

#endif
