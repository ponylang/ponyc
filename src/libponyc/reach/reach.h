#ifndef REACH_H
#define REACH_H

#include "../ast/ast.h"
#include "../pass/pass.h"
#include "../type/reify.h"
#include "../../libponyrt/ds/hash.h"
#include "../../libponyrt/ds/list.h"
#include "../../libponyrt/ds/stack.h"

PONY_EXTERN_C_BEGIN

typedef struct reach_method_t reach_method_t;
typedef struct reach_method_name_t reach_method_name_t;
typedef struct reach_field_t reach_field_t;
typedef struct reach_param_t reach_param_t;
typedef struct reach_type_t reach_type_t;
typedef struct type_identities_t type_identities_t;

DECLARE_STACK(reach_method_stack, reach_method_stack_t, reach_method_t);
DECLARE_STACK(reach_literal_stack, reach_literal_stack_t, reach_type_t);
DECLARE_HASHMAP(reach_methods, reach_methods_t, reach_method_t);
DECLARE_HASHMAP(reach_mangled, reach_mangled_t, reach_method_t);
DECLARE_HASHMAP(reach_method_names, reach_method_names_t,
  reach_method_name_t);
DECLARE_HASHMAP(reach_types, reach_types_t, reach_type_t);
DECLARE_HASHMAP(reach_type_cache, reach_type_cache_t, reach_type_t);

// The reified receiver type and the method of a call in a method body. The
// type may be an interface, trait, union or intersection.
typedef struct reach_callee_t
{
  reach_type_t* type;
  reach_method_t* method;
  struct reach_callee_t* next;
} reach_callee_t;

typedef void (*compile_opaque_free_fn)(void* p);

typedef struct compile_opaque_t
{
  compile_opaque_free_fn free_fn;
} compile_opaque_t;

struct reach_method_t
{
  const char* name;
  const char* mangled_name;
  const char* full_name;

  // The mangled name without the types of tuple parameters. Methods with one
  // representation name take their parameters and return their result with the
  // same representations, except that a class's constructor returns nothing.
  const char* representation_name;

  // The receiver capability of the calls that use this method. In a `fun tag`,
  // `this` is a `tag` also if this is another capability.
  token_id cap;
  deferred_reification_t* fun;
  ast_t* typeargs;
  uint32_t vtable_index;

  // Mark as true if the compiler supplies an implementation.
  bool intrinsic;

  // Mark as true if the compiler supplies an implementation and the function
  // isn't exposed to the user at all.
  bool internal;

  // Mark as true if the method is a forwarding method.
  bool forwarding;

  // A call that omits arguments uses this method. It is one of an abstract
  // type, a concrete type's forwarding method for that, or an omitting version,
  // see `omitting`. The parameters are the ones that the call has arguments
  // for, and `present[i]` is the position in the whole method of parameter i,
  // or `present` is NULL if there are none. `m->fun` is the whole method, or
  // for a union or an intersection, that of one member. That of an omitting
  // version has only the parameters that are left. A forwarding method or a
  // collecting dispatch evaluates the default arguments of its type's own
  // method for the others, or calls an omitting version. A type has the method
  // under the whole method's name, not under `name`.
  bool omits;
  size_t* present;

  // The method evaluates one default argument of a concrete type's method. It
  // has no parameters. No vtable has it, and it doesn't read its receiver,
  // which can be null.
  bool is_default_arg;

  // For a concrete type's own method, the method that evaluates each
  // parameter's default argument, or NULL if no call needs that one. NULL if
  // no call needs any. Not used for a default argument that
  // is_passed_on_default accepts.
  reach_method_t** default_args;

  // For the method of a partial application's lambda, the versions of it that
  // calls need, linked by `next_omitting`. The version for a set of omitted
  // arguments has no parameters for them, and omits them in the call in its
  // body. It has `omits` and no `forwarding`.
  reach_method_t* omitting;
  reach_method_t* next_omitting;

  // An omitting version whose own call omits an argument that the method it
  // calls has no default argument for. The version only traps. It never runs,
  // because the program never makes the lambda: the partial application is in an
  // iftype branch that the type arguments exclude.
  bool never_runs;

  // Placeholder in r_methods for a non-conflict bare method on an intersection
  // (or a union containing one). Stored only in r_methods with NULL
  // mangled_name, params, and result and false noalloc; call, value pattern and
  // `addressof` methods are created separately in r_mangled.
  bool bare_isect_anchor;

  // For a concrete type's own method, true if the method has `noalloc`. That
  // covers the handler for a `be` or an actor's `new`. False for any other
  // method. For a call through a vtable, the check when linking looks into each
  // method that it can run (mark_virtual_call in codegen/gencall.c).
  bool noalloc;

  // Cached reified bare member type trees for a `bare_isect_anchor`, keyed by
  // parameter count. NULL for all other methods.
  struct bare_member_cache_t* bare_members;

  // The next instantiation that uses the same func. The head is a concrete
  // type's `fun tag` for a tag receiver, and the others are the same method for
  // other receiver capabilities.
  reach_method_t* subordinate;

  // The head instantiation whose func this subordinate shares, or NULL. Only
  // the head's body is traced, so only the head has `default_args`, `has_loop`
  // and `gc_callees`. See reach_method_canonical.
  reach_method_t* subordinate_of;

  size_t param_count;

  // The number of parameters of the whole method. If `omits` is set, it can be
  // more than param_count.
  size_t whole_count;

  reach_param_t* params;
  reach_type_t* result;

  // The type `result` was made from, for a method of a union or an intersection
  // whose signature combines its members' methods or is that of one call or one
  // `addressof`. Also set for a method with `omits` that a call on an abstract
  // type uses. NULL for any other method. A method that forwards for such a
  // method has NULL too, until a call or an `addressof` on its own type shares
  // it. Use type_use_storage for how a value of it is stored.
  ast_t* combined_result;

  // No call can run this method. Either the methods that it combines are bare
  // and have different numbers of parameters, or have types that no method can
  // combine.
  // Or an object would need methods of this name of more than one kind (see
  // lookup_mixes_kinds).
  bool conflict;

  // Whether `conflict` is only because of parameters that have `conflict`. A
  // call that omits the arguments for those can run. It uses a method that
  // reach_call_method makes from this one.
  bool params_conflict;

  // A call to the method can raise an error.
  bool partial;

  // The parts of the body that reach traverses contain a `while` or `repeat`
  // loop.
  bool has_loop;

  // The method is a `_final`, and the parts of its body that reach traverses
  // use `this` for something other than to read a primitive field of the object
  // or of an object embedded in it. What the object refers to has to stay alive
  // until the method has run.
  bool final_needs_refs;

  // One entry per distinct receiver type and method that gencall_gc_routable
  // accepts, for: the calls in the body that aren't compiled inline, the `eq`
  // of each value pattern, even if it is compiled inline, and the methods that
  // evaluate default arguments for a call on a concrete type.
  reach_callee_t* gc_callees;

  compile_opaque_t* c_method;

  // The vtable slots of the functions that codegen_c_callback gives to C, or
  // UINT32_MAX: one for a function pointer whose type returns None, and one for
  // any other function pointer. A method that returns None and one that returns
  // an Any have the same mangled name, so one slot isn't enough.
  uint32_t c_callback_index;
  uint32_t void_callback_index;
  bool needs_c_callback;
  bool needs_void_callback;

  // An `addressof` can take the method's address from the vtable and give it to
  // C. After painting, this is true for every method with the same mangled name.
  bool address_taken;
};

struct reach_method_name_t
{
  token_id id;
  token_id cap;
  const char* name;
  reach_methods_t r_methods;
  reach_mangled_t r_mangled;
  bool internal;
};

struct reach_field_t
{
  ast_t* ast;
  reach_type_t* type;
  bool embed;
};

struct reach_param_t
{
  const char* name;
  ast_t* ast;
  reach_type_t* type;
  token_id cap;

  // In a method of a union or an intersection, whether no type is right for the
  // parameters of all of the members' methods.
  bool conflict;
};

typedef struct reach_spelling_t
{
  ast_t* ast;
  const char* written_name;
  struct reach_spelling_t* next;
} reach_spelling_t;

struct reach_type_t
{
  const char* name;
  const char* mangle;
  ast_t* ast;
  ast_t* ast_cap;

  // The other types that reach found in the program and that have this reach
  // type. It doesn't find those in the second of two methods that have one
  // name, because it visits only the first.
  reach_spelling_t* spellings;

  token_id underlying;

  reach_method_names_t methods;
  reach_method_t* bare_method;

  // The concrete types whose objects this type can hold, or, for a concrete
  // type, its supertypes.
  reach_type_cache_t subtypes;

  // Whether code that reach has found uses this type directly. Reach also adds
  // types that aren't: a type argument, the type of a field or an element, a
  // member of a union or an intersection, and a type in the signature of a bare
  // lambda type. reach_use_parts also sets this for the fields and elements of
  // a used type, and for the tuples in a used union. It sets parts_used on a
  // type when it has done that.
  bool used;
  bool parts_used;

  uint32_t type_id;
  uint32_t vtable_size;
  bool can_be_boxed;

  // For a tuple that isn't within Any, the tuple type of its values that are,
  // or NULL if there are none: (U64, Bool) for ((U64 | N), Bool), where N is a
  // \nosupertype\ class. A match binds such a value to an empty interface as
  // that tuple, so it's reachable too. It's only set if an empty interface is
  // reachable.
  ast_t* within_any;
  bool is_trait;

  // Whether the program has nominal types with this reach type whose type
  // arguments the type checker treats as not equivalent. Types that differ in a
  // ^ don't share a reach type, so this is only for types that the type checker
  // can't compare. Code generation reads only
  // reach_t.any_typeargs_differ; this field saves repeating the check.
  bool typeargs_differ;

  // The next reach type that is the same type at run time, such as
  // Box[(B | A)] for Box[(A | B)]. They form a ring, and a type with no other
  // is a ring of one. Each has its own descriptor, and an object with one of
  // them is an object of all of them (type_identity.h). They have the same
  // supertypes.
  reach_type_t* next_same;
  uint16_t literal_mutation_exclusions;
  list_t* nested_literals;

  uint32_t field_count;
  reach_field_t* fields;

  compile_opaque_t* c_type;
};

// A union of tuples that is stored in place, and the names of the tuple type
// that it's stored as and of the union as it's written.
typedef struct reach_stored_tuple_t
{
  const char* tuple_name;
  const char* union_name;
  ast_t* members;
  struct reach_stored_tuple_t* next;
} reach_stored_tuple_t;

typedef struct reach_default_arg_ast_t
{
  ast_t* def_arg;
  ast_t* method;
  struct reach_default_arg_ast_t* next;
} reach_default_arg_ast_t;

typedef struct reach_omitting_ast_t
{
  ast_t* whole;
  size_t count;
  size_t* present;
  ast_t* method;
  struct reach_omitting_ast_t* next;
} reach_omitting_ast_t;

typedef struct reach_t
{
  reach_types_t types;

  //   concretes: nominal PRIMITIVE / CLASS / ACTOR + TK_TUPLETYPE
  //   traits:    nominal TRAIT / INTERFACE + TK_UNIONTYPE + TK_ISECTTYPE
  //
  // Nominal STRUCT appears in neither bucket. See reach_index_type.
  reach_type_cache_t concretes;
  reach_type_cache_t traits;

  reach_method_stack_t* method_stack;
  uint32_t object_type_count;
  uint32_t numeric_type_count;
  uint32_t tuple_type_count;
  uint32_t total_type_count;
  uint32_t trait_type_count;

  type_identities_t* identities;

  // Whether any reach type has typeargs_differ set, or the type checker doesn't
  // treat two types that are linked by next_same as equivalent.
  bool any_typeargs_differ;

  // The FFI declarations with `\by_value\` that reachable calls use, in the
  // order that reach finds them.
  list_t* by_value_ffi;

  // Set when reachability aborted because a generic instantiation exceeded one
  // of the limits in reach.c. Per-run and transient: a run that sets it fails
  // the build.
  bool limit_exceeded;

  // Set once reach_finish() completes, freezing reachable types and methods.
  bool finished;

  // Each union of tuples that is stored in place, including those that are an
  // element of another one. Two that only differ in a ^ are both in the list.
  reach_stored_tuple_t* stored_tuples;

  // Whether any reach type has within_any set.
  bool any_within_any;

  // The methods made from default arguments. Their ASTs aren't in the program,
  // and each belongs to one written default argument.
  reach_default_arg_ast_t* default_arg_asts;

  // The omitting versions of the methods of partial applications' lambdas.
  // `whole` is in the program, and `method` isn't. Both are the same for all
  // the type arguments that the program uses the lambda with.
  reach_omitting_ast_t* omitting_asts;

  // The pairs of a concrete type and an abstract type that aren't subtypes by
  // the check of their ASTs. In reach_finish they can get an edge, or an error
  // if the check has no answer.
  struct reach_pending_pair_t* pending;
  size_t pending_count;
  size_t pending_size;
} reach_t;

/// Allocate a new set of reachable types.
reach_t* reach_new();

/// Free a set of reachable types.
void reach_free(reach_t* r);

/** Determine code reachability for a method in a type.
 *
 * The type should be a nominal, including any typeargs. The supplied method
 * typeargs can be NULL if there are none.
 */
void reach(reach_t* r, ast_t* type, const char* name, ast_t* typeargs,
  pass_opt_t* opt);

/**
 * The type that a value pattern tests the operand for: the parameter of the eq
 * method that the pattern was checked with. The eq method that runs can take
 * more types. If the pattern's type is a type parameter, it's the eq of the
 * type argument. If the pattern is `this` in an inherited body, it's the eq of
 * the inheriting type. A runtime type test ignores capabilities, and the type
 * checker compared the operand's capabilities only with this parameter. The
 * caller frees it.
 *
 * Use type_use_storage for how a value of it is stored.
 */
ast_t* reach_pattern_eq_type(deferred_reification_t* reify, ast_t* pattern,
  pass_opt_t* opt);

/**
 * The type that `m->result` was made from, with its capability. The caller
 * frees it.
 *
 * Use type_use_storage for how a value of it is stored.
 */
ast_t* reach_declared_result(reach_method_t* m, pass_opt_t* opt);

reach_type_t* reach_type(reach_t* r, ast_t* type, pass_opt_t* opt);

/** Returns whether a type is larger, or nested more deeply, than reach accepts.
 * A program that uses such a type can't be compiled. It usually comes from a
 * generic method that calls itself with type arguments that keep growing.
 */
bool reach_type_over_limit(ast_t* type);

/**
 * Whether the type arguments of a method are over one of these limits, the size
 * of all of them together or the depth of one.
 */
bool reach_typeargs_over_limit(ast_t* typeargs);

/** Returns whether the nominal types a and b are the same nominal type: they
 * have the same reach type, or reach types that are linked by next_same, such
 * as S[(A | B)] and S[(B | A)], or S[String iso!] and S[String tag]. If the
 * program has no reach type for one of them, they have the same definition and
 * equivalent type arguments.
 *
 * One reach type can stand for several types that have one name. Then it's
 * enough if one of them is the same type.
 */
bool reach_same_nominal(reach_t* r, ast_t* a, ast_t* b, pass_opt_t* opt);

/** As reach_same_nominal, but also true if it isn't known: the
 * recursion-divergence guard can stop the comparison of the type arguments. Use
 * this where a wrong false is worse than a wrong true.
 */
bool reach_may_be_same_nominal(reach_t* r, ast_t* a, ast_t* b,
  pass_opt_t* opt);

/** Returns the next reach type, from the position i, that is the same nominal
 * type as the nominal type `type` (reach_same_nominal), or NULL. Start with i
 * as HASHMAP_BEGIN.
 */
reach_type_t* reach_next_same_nominal(reach_t* r, ast_t* type, size_t* i,
  pass_opt_t* opt);

/// Two nominal types for which it isn't known if they are the same type.
typedef struct reach_undecided_t
{
  bool set;
  ast_t* a;
  ast_t* b;
} reach_undecided_t;

/** As reach_next_same_nominal, but also returns the reach types for which it
 * isn't known if they are the same nominal type as `type`
 * (reach_may_be_same_nominal). For such a type, `undecided` is set and has the
 * two types that the comparison stopped on. They can differ from `type` and
 * from the returned type's ast, because one reach type can stand for several
 * types.
 */
reach_type_t* reach_next_may_be_same_nominal(reach_t* r, ast_t* type,
  size_t* i, reach_undecided_t* undecided, pass_opt_t* opt);

/** Returns whether a and b are the same type at run time: one reach type, or
 * two that are linked by next_same.
 */
bool reach_same_type(reach_type_t* a, reach_type_t* b);

/// Returns whether reach recorded `concrete` as a subtype of `abstract`.
bool reach_has_subtype(reach_type_t* abstract, reach_type_t* concrete);

/// Returns true only when `sub` is definitely not a subtype of `super`,
/// ignoring top-level capability and returning false whenever a subtype check
/// stops or hits a guard.
bool reach_subtype_never_related(ast_t* sub, ast_t* super, pass_opt_t* opt);

/** The reach type whose instance a primitive has. Reach types that are the same
 * type share one instance, so `is` is true for them.
 */
reach_type_t* reach_instance_type(reach_type_t* t);

reach_type_t* reach_type_name(reach_t* r, const char* name, pass_opt_t* opt);

/**
 * The method `name` of `type`, a concrete type, for a receiver with the
 * capability `cap`: the `iftype` specialization that the type arguments select,
 * or the default method if they select none. Returns NULL if `type` has no
 * method with that name. `type` has to outlive the result. The caller frees the
 * result with deferred_reify_free.
 */
deferred_reification_t* reach_selected_method(ast_t* type, token_id cap,
  const char* name, pass_opt_t* opt);

/**
 * Returns the reach method in `t`'s `r_methods` for `cap`, `name`, and
 * `typeargs`, or NULL if absent. For a non-conflict bare method (returned
 * entry has `cap == TK_AT`) on an intersection or a union containing one, the
 * returned entry is a `bare_isect_anchor` placeholder (`mangled_name`,
 * `params`, and `result` are NULL); callers must resolve it with
 * `reach_bare_call_method`, `reach_pattern_eq_method` or `reach_funptr_method`
 * before reading signature or codegen fields.
 */
reach_method_t* reach_method(reach_type_t* t, token_id cap,
  const char* name, ast_t* typeargs, pass_opt_t* opt);

/**
 * The method that the function pointer made by `address`, a TK_ADDRESS node,
 * points at. `m` is the method that a call reaches. C code calls the pointer
 * with the signature in its type. `m` can have another signature (because the
 * type arguments and dispatched capability select another method, or `m`
 * combines the signatures of intersection members), or `m->bare_isect_anchor`
 * can be true (an anchor in `r_methods` with no signature of its own). In both
 * cases, returns a method in `r_mangled` whose mangled name has the pointer's
 * signature, which reach adds the first time.
 *
 * A None result and an object result have the same mangled name, but C gets no
 * value for None. Use `returns_none`, which is whether the pointer's result is
 * None, and not the result type of the returned method.
 */
reach_method_t* reach_funptr_method(reach_t* r, reach_type_t* t,
  reach_method_t* m, deferred_reification_t* reify, ast_t* address,
  bool* returns_none, pass_opt_t* opt);

/**
 * The method that `call`, a TK_CALL node, uses, where `m` is the method that
 * the call reaches. When `m->bare_isect_anchor` is true, returns a method in
 * `r_mangled` (adding it the first time) whose parameters narrow symmetrically
 * across the eligible bare members of `t->ast` when doing so changes storage
 * representation (keeping the call's checked type otherwise), and whose result
 * keeps the narrowed type. Otherwise returns `m`.
 */
reach_method_t* reach_bare_call_method(reach_t* r, reach_type_t* t,
  reach_method_t* m, deferred_reification_t* reify, ast_t* call,
  pass_opt_t* opt);

/**
 * The eq method that a match calls for the value pattern `pattern`, whose
 * reified type has the reach type `t` and dispatches with `cap`. If the method
 * is a `bare_isect_anchor`, returns a method in `r_mangled` with the parameter
 * type that the pattern was checked with, which reach adds the first time.
 */
reach_method_t* reach_pattern_eq_method(reach_t* r, reach_type_t* t,
  token_id cap, deferred_reification_t* reify, ast_t* pattern,
  pass_opt_t* opt);

reach_method_name_t* reach_method_name(reach_type_t* t,
  const char* name);

/** The receiver, method name and reified types of a method reference, such as
 * a TK_FUNREF or TK_NEWREF, with or without type arguments. `receiver` belongs
 * to the reference's AST. Free the types with reach_method_ref_free.
 */
typedef struct reach_method_ref_t
{
  ast_t* receiver;
  const char* name;

  // The reified type to look the method up on.
  ast_t* receiver_type;

  // The capability to dispatch with: that of `this` in the type check. It can
  // differ from the capability of `receiver_type`.
  token_id this_cap;

  // The reified method type arguments, or NULL if the reference has none.
  ast_t* typeargs;
} reach_method_ref_t;

/**
 * The method that a call with the arguments `positional` uses. `m` is the one
 * that a call with all the arguments uses, and isn't a bare_isect_anchor.
 * `positional` is NULL for the call of eq in a value pattern, which has one
 * argument. A call omits the arguments that are a TK_OMITTEDARG and the ones
 * after its last argument.
 *
 * The result is another method than `m` only if the call omits an argument, an
 * object can run the call (see `conflict` and `params_conflict`), and `t` is
 * abstract or `m` passes the omitted arguments on. Reach adds that method, and
 * code generation finds it again.
 *
 * If `t` is concrete and `m` doesn't pass the omitted arguments on, the result
 * is `m`, and reach adds the methods that evaluate its omitted default
 * arguments. So reach has to call this for every call.
 */
reach_method_t* reach_call_method(reach_t* r, reach_type_t* t,
  reach_method_t* m, ast_t* positional, pass_opt_t* opt);

/**
 * The method that runs for `m` on a concrete type whose own method is `own`, or
 * NULL if none can. That is `own` if `m` has all the arguments. If `m` omits
 * some, `own` has to have each parameter that `m` has, and a default argument
 * other than `__loc` for each other one. The result is then its omitting
 * version for them, or `own` if reach added the methods that evaluate those
 * default arguments. It is NULL if reach added neither, if `own` is NULL or a
 * bare_isect_anchor, or if `m` omits arguments and an ifdef excludes `own` from
 * this build. If `own` is a subordinate, its head takes its place.
 */
reach_method_t* reach_runs_for(reach_method_t* own, reach_method_t* m,
  pass_opt_t* opt);

/**
 * The index in the parameters of `target`, which reach_runs_for gave for `m`,
 * of the parameter at `index` of `m`.
 */
size_t reach_target_index(reach_method_t* m, reach_method_t* target,
  size_t index);

/**
 * The reverse of reach_target_index: the index in the parameters of `m` of the
 * parameter at `index` of `target`. REACH_OMITTED if `m` doesn't have it.
 */
size_t reach_source_index(reach_method_t* m, reach_method_t* target,
  size_t index);

/**
 * Whether `target`, which reach_runs_for gave for `m`, has a parameter that `m`
 * doesn't have. What calls `target` for `m` evaluates a default argument then.
 */
bool reach_fills_defaults(reach_method_t* m, reach_method_t* target);

/**
 * Whether `m` only traps: an ifdef excludes it from this build, or it has
 * `never_runs`. There can still be a call of it, in code that never runs.
 */
bool reach_never_runs(reach_method_t* m, pass_opt_t* opt);

/**
 * The instantiation whose compiled body `m` runs. For a subordinate
 * instantiation of a `fun tag`, this is the head instantiation; for every
 * other method, this is `m` itself. Returns NULL if `m` is NULL.
 */
reach_method_t* reach_method_canonical(reach_method_t* m);

#define REACH_OMITTED ((size_t)-1)

/**
 * The index in the parameters of `m` of the parameter at `index` of the whole
 * method. REACH_OMITTED if `m` doesn't have it. The whole method can have more
 * parameters than an `m` without `omits`.
 */
size_t reach_present_index(reach_method_t* m, size_t index);

reach_method_ref_t reach_method_ref(deferred_reification_t* reify,
  ast_t* method_ref, pass_opt_t* opt);

void reach_method_ref_free(reach_method_ref_t* ref);

/**
 * The capability to dispatch with for the eq method of `pattern`, a value in
 * the pattern of a case.
 */
token_id reach_pattern_eq_cap(deferred_reification_t* reify, ast_t* pattern,
  pass_opt_t* opt);

uint32_t reach_vtable_index(reach_type_t* t, const char* name, pass_opt_t* opt);

/** Return true if a method is partial.
 *
 * Partiality changes a method's ABI: a partial method returns `{T, i1}` (value
 * plus error flag), a non-partial one returns `T`. The vtable slot a method
 * lands in (make_mangled_name) and that slot's LLVM return type
 * (make_signature in codegen/genfun.c) must agree on this, so both call
 * here rather than each testing it separately. A bare method (cap TK_AT) is
 * never partial: it has the C calling convention, which has no error flag.
 * Requires m->fun to be set (internal methods have none and are never
 * partial).
 */
bool reach_method_is_partial(reach_method_t* m);

/** Return whether a method with the capability `cap` can have a receiver of the
 * type that `def` defines.
 *
 * Without the FFI, a reference to a primitive is never iso, trn or ref, and a
 * reference to an actor is never iso, trn or val.
 */
bool reach_can_have_receiver(ast_t* def, token_id cap);

/** Return whether only a program that uses the FFI can run method m of type t.
 *
 * t can have such a method because a call on the receiver has to compile.
 */
bool reach_method_needs_ffi(reach_type_t* t, reach_method_t* m);

/** Return the method in type t that has the same mangled name as m, or NULL.
 *
 * m is a method called `name` of a supertype of t. The result is the method
 * that a call to m runs when the receiver is a t: t's own method, or a
 * forwarding method.
 */
reach_method_t* reach_method_for_slot(reach_type_t* t, const char* name,
  reach_method_t* m);

/** Return true if a and b take their parameters with the same representations.
 *
 * Different types can have the same representation. Any two classes do, and so
 * do types that differ only in their capabilities, such as (B iso, A iso) and
 * (B val, A val).
 */
bool reach_params_same_representation(reach_method_t* a, reach_method_t* b);

/** Return true if a method is bare and its result is None.
 *
 * Such a method has the ABI of a C `void` function: a call to it gives no
 * value, and the caller supplies None. Every other bare method returns a value.
 * Any decision that depends on that difference must use this function or read
 * the method's LLVM return type. Requires m->result to be set.
 */
bool reach_method_is_bare_void(reach_method_t* m);

/** Return true if reachability analysis aborted because a generic instantiation
 * exceeded the maximum type depth or size.
 *
 * The reach() worklist cannot signal failure through its void return, so the
 * codegen drivers must call this after reach_finish() and fail the build when
 * it returns true. They must do so before the painting/codegen stages, which
 * would touch the partially-built (stub) types reach left behind.
 */
bool reach_limit_exceeded(reach_t* r);

/** Adds the subtype relations that reach() could not prove directly, and
 * reaches the methods they need. Call it once, after the last call to reach()
 * and before reach_limit_exceeded() and painting.
 *
 * If the program uses two types whose check has no answer, it reports an error
 * for one such pair. reach_limit_exceeded() doesn't cover that, so check the
 * number of errors too. The error is at a place in the folder of `program`, if
 * one of the two types has one there.
 */
void reach_finish(reach_t* r, ast_t* program, pass_opt_t* opt);

/** Sets `used` for the types of the fields of each used type, for the elements
 * of each used tuple, and for the tuples in each used union. It doesn't set
 * `used` for the type of an array's elements. Call it after the last call to
 * reach().
 */
void reach_use_parts(reach_t* r, pass_opt_t* opt);

void reach_dump(reach_t* r);

PONY_EXTERN_C_END

#endif
