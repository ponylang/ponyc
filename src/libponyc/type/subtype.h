#ifndef SUBTYPE_H
#define SUBTYPE_H

#include <platform.h>
#include "../ast/ast.h"
#include "../ast/error.h"
#include "../pass/pass.h"
#include "subtype_cache.h"
#include "type_assume.h"

PONY_EXTERN_C_BEGIN

/// The error note for a `Pointer` where a C function pointer is needed.
#define POINTER_NOT_BARE_NOTE \
  "a Pointer isn't a C function pointer, and a bare lambda type has no null " \
  "value"

// The recursion-divergence guard stops the first run of a check (see
// run_whole_check) once its types have grown this many times
// (type_assume_growth), or as many times as one of its generic types has type
// parameters, if that's more. The first stop in a check can be one time later
// (see growth_limit).
#define SUBTYPE_GROWTH_LIMIT 4

// A chain that ends can still take too long. Two methods that reorder ten type
// parameters can give millions of different types, and one that drops a type
// argument and doubles another gives very large ones. These limits are for
// checks inside SUBTYPE_GROWTH_LIMIT others with the same definitions and
// different types: how many of them one check can make, how many of those
// others can be in progress, how many parts the types can have, how many type
// parameters that a guard narrowed they can lead to, beyond one for each type
// parameter that they name, and how deep the check and the types together can
// be, which bounds the C stack. Most checks that end don't need many of those
// type parameters, but a guard like `A <: M` can add one at each step. A higher
// limit accepts more programs with a guard on each of many type parameters, but
// some checks that don't end then take minutes. Every check after one that the
// guard stopped counts towards the first limit too.
// After a check goes over a limit, the guard stops each pair that is inside a
// check with the same definitions. Other pairs go on until the same count gets
// to SUBTYPE_OTHER_CHECKS.
//
// The short run of a check stops at SUBTYPE_GROWTH_LIMIT others whether the
// types grow or not. In the long run, the types can grow any number of times,
// and SUBTYPE_LONG_RUN_CHECKS replaces SUBTYPE_EXTRA_CHECKS (see
// run_whole_check in subtype.c). That's enough for the 1,024 types that ten
// type parameters with two type arguments each can give. The time that a check
// without an answer takes goes up with this limit. It's also the limit for each
// pair of a finite check (see run_finite_check in subtype.c).
#define SUBTYPE_EXTRA_CHECKS 1000
#define SUBTYPE_OTHER_CHECKS 10000
#define SUBTYPE_CHAIN_LIMIT 300
#define SUBTYPE_SIZE_LIMIT 2000
#define SUBTYPE_NARROWED_LIMIT 18
#define SUBTYPE_DEPTH_LIMIT 500
#define SUBTYPE_LONG_RUN_CHECKS 3000

// A check compares two guarded methods a second time if that uses more bounds
// (see fun_overrides_under_bounds). This is how often one check can do that
// after a comparison that the guard stopped. Without a limit, a chain of
// interfaces that ends at such a stop takes twice as long for each interface.
#define SUBTYPE_SECOND_COMPARISONS 8

bool is_literal(ast_t* type, const char* name);

bool is_sub_cap_and_ephemeral(ast_t* sub, ast_t* super);

bool is_subtype(ast_t* sub, ast_t* super, errorframe_t* errorf,
  pass_opt_t* opt);

bool is_subtype_exact_dontcare(ast_t* sub, ast_t* super, pass_opt_t* opt);

/**
 * Like is_subtype_exact_dontcare, and sets *guard_stopped to true when the
 * result is false because a guard or indeterminate sub-check stopped the check
 * (see is_subtype_noting_guard). `guard_stopped` must be non-NULL.
 */
bool is_subtype_exact_dontcare_noting_guard(ast_t* sub, ast_t* super,
  bool* guard_stopped, pass_opt_t* opt);

/**
 * Whether sub is a subtype of super. Sets *guard_stopped to true when the
 * result is false because the recursion-divergence guard (ponylang/ponyc#1216),
 * a non-monotone check boundary, or an indeterminate iftype specialization
 * guard stopped part of the check, because the unions in an intersection give
 * too many choices to check, because a constraint has too many types to combine
 * their capabilities, because ponyc can't tell whether two guarded methods
 * are ever chosen for the same types, or because a closed query hit an
 * imprecise cutoff or uninhabited-constraint boundary, and to false otherwise.
 * Restores the caller's stop state on return.
 */
bool is_subtype_noting_guard(ast_t* sub, ast_t* super, bool* guard_stopped,
  pass_opt_t* opt);

/**
 * Whether the definitions that `sub` and `super` name are enough to show that
 * `sub` isn't a subtype of `super`. This compares no type arguments,
 * capabilities or signatures, so it is much faster than is_subtype. False means
 * that is_subtype has to decide.
 */
bool defs_rule_out_subtype(ast_t* sub, ast_t* super);

/**
 * Like is_subtype_noting_guard, but tells the reasons apart. When the result is
 * false, `*expansive` is set to whether the recursion-divergence guard stopped
 * part of the check, and `*other` to whether anything else that
 * is_subtype_noting_guard lists did. Both can be true.
 */
bool is_subtype_noting_stops(ast_t* sub, ast_t* super, bool* expansive,
  bool* other, pass_opt_t* opt);

/**
 * Appends to list each type that the nominal type lists after `is`, directly
 * or through another listed type, reified with the nominal type's type
 * arguments. Each appended type keeps the capability written in its provides
 * list. A type the same as an entry already in list isn't appended. Does
 * nothing when type isn't nominal.
 */
void subtype_append_provided(ast_t* type, ast_t* list, pass_opt_t* opt);

bool is_subtype_constraint(ast_t* sub, ast_t* super, errorframe_t* errorf,
  pass_opt_t* opt);

typedef bool subtype_check_t(ast_t* sub, ast_t* super, bool* guard_stopped,
  pass_opt_t* opt);

/**
 * Whether `sub` definitely fails `check` against `super`. Then no type `T` can
 * be between them, with `sub` passing against `T` and `T` against `super`. Sets
 * `stopped` and gives false if a stop decides the result of the check (see
 * is_subtype_noting_guard).
 */
bool subtype_never_related(ast_t* sub, ast_t* super, subtype_check_t* check,
  bool* stopped, pass_opt_t* opt);

/**
 * Like is_subtype_noting_guard, under constraint matching.
 */
bool is_subtype_constraint_noting_guard(ast_t* sub, ast_t* super,
  bool* guard_stopped, pass_opt_t* opt);

/**
 * Like is_subtype_constraint_noting_guard. Sets the two flags apart when the
 * answer is false because a check stopped: at the limit for expansive
 * recursion, or at a non-monotone check boundary.
 */
bool is_subtype_constraint_noting_stops(ast_t* sub, ast_t* super,
  bool* expansive_stopped, bool* non_monotone_stopped, pass_opt_t* opt);

typedef struct subtype_non_monotone_state_t
{
  size_t floor;
  bool dontcare_exact;
} subtype_non_monotone_state_t;

/**
 * Record that part of the current check stopped because of earlier or enclosing
 * checks, so that the same check can have an answer elsewhere. Without this
 * call, the pair can be remembered as one without an answer.
 */
void subtype_note_context_stop(void);

/**
 * Establish a non-monotone check boundary at the current assumption stack
 * depth, saving and clearing exact don't-care matching for checks inside the
 * boundary.
 */
subtype_non_monotone_state_t subtype_non_monotone_begin(void);

/**
 * Restore the non-monotone boundary state returned by
 * subtype_non_monotone_begin.
 */
void subtype_non_monotone_end(subtype_non_monotone_state_t saved);

/**
 * Sets whether two guarded methods that don't match count as a definite no even
 * if ponyc finds no type arguments that show it. If this isn't set, a check
 * that depends on such a pair has no answer (see is_subtype_noting_guard). If
 * it is set, a check has no answer only for the other reasons listed there, and
 * a no isn't a proof. Such a no can also hide a stop in another part of the
 * check. Returns the old setting, which the caller must restore. The type
 * arguments are the proof of the no: other comments say that a proof is missing
 * if ponyc finds none.
 */
bool subtype_set_unshown_is_no(bool set);

bool subtype_unshown_is_no(void);

/**
 * Counts the checks without an answer where the reason can be a missing proof.
 * If it is the same after a check as before, subtype_set_unshown_is_no makes no
 * difference to that check.
 */
size_t subtype_unshown_count(void);

/**
 * Whether a check without an answer can be made again with
 * subtype_set_unshown_is_no, to find out whether all that is missing is a
 * proof. `unshown` is subtype_unshown_count from before the check. A caller
 * that uses the second result adds one to subtype_rechecks. While the methods
 * of two types are compared, only the simplification of their own guards can do
 * this, because it takes into account that such a guard may always hold.
 */
bool subtype_can_recheck(size_t unshown);

size_t subtype_rechecks(void);

/**
 * How many finite checks (see run_finite_check in subtype.c) had an answer. For
 * tests.
 */
size_t subtype_finite_answers(void);

/// The limits of a finite check (see FINITE_WORK_LIMIT and
/// FINITE_NODES_LIMIT in subtype.c).
typedef struct finite_limits_t
{
  size_t work;
  size_t nodes;
} finite_limits_t;

/**
 * Set the limits for this thread. Returns the limits from before. For tests.
 */
finite_limits_t subtype_set_finite_limits(finite_limits_t limits);

void subtype_set_rechecks(size_t count);

/**
 * Sets whether subtype_can_recheck can be true where it's called now. A
 * comparison of two types' methods decides that for itself. Returns the old
 * setting.
 */
bool subtype_allow_recheck(bool allow);

// See run_whole_check.
typedef enum
{
  CHECK_RUN_FIRST,
  CHECK_RUN_SHORT,
  CHECK_RUN_LONG
} check_run_t;

// The work of the searches of guard_conj_find_typeargs.
typedef struct
{
  // The types tried and the conditions checked since the last
  // guard_typeargs_limit_reset.
  size_t checks;

  // The searches in progress.
  size_t searches;
} guard_typeargs_limit_t;

typedef struct subtype_isolated_state_t
{
  type_assume_saved_t assume;
  subtype_cache_saved_t cache;
  size_t non_monotone_floor;
  size_t expansive_guard_stops;
  size_t non_monotone_guard_stops;
  size_t search_guard_stops;
  size_t subtype_pushes;
  size_t method_comparisons;
  size_t temp_typeparam_depth;
  size_t check_temp_depth;
  size_t run_parts;
  bool dontcare_exact;
  bool ignore_eph;
  bool unshown_is_no;
  size_t unshown_count;
  size_t recheck_depth;
  size_t rechecks;
  bool in_provides_retry;
  bool top_level_active;
  check_run_t current_run;
  bool short_checks;
  bool needs_too_much;
  size_t extra_checks;
  bool long_run_can_help;
  size_t second_comparisons;
  bool stopped_a_part;
  bool sound_refutation;
  bool refuted_has_ref_stop;
  ast_t* combined_type;
  bool combined_base_uncertain;
  bool combined_sound_uncertain;
  bool combined_imp_other;
  bool combined_imp_tp_cap;
  int combined_bounds_state;
  ast_t* sub_fits_sub;
  bool sub_fits_computed;
  bool sub_fits_inhabited;
  ast_t* no_union_bounds_sub;
  int no_union_bounds_cap;
  guard_typeargs_limit_t typeargs_limit;
  size_t work_count;
  bool counting_work;
  size_t work_end;
  struct finite_check_t* finite_check;
  bool finite_allowed;
} subtype_isolated_state_t;

/**
 * Isolate a subtype computation (such as on-demand inherited guard
 * simplification, or one pair of a finite check) from any caller's active
 * assumptions and thread-local subtype state. If the caller has a limit on its
 * work (see subtype_limit_work), or is inside subtype_lasting_begin, none of
 * the checks is a finite check.
 */
subtype_isolated_state_t subtype_isolate_begin(void);

/**
 * Restore the caller's subtype state saved by subtype_isolate_begin.
 */
void subtype_isolate_end(subtype_isolated_state_t saved);

/**
 * The same as subtype_isolate_begin, for a computation that can lead back to
 * itself, like the capabilities of a constraint. If only the assumptions of the
 * checks in progress end that cycle, only the outermost computation can use
 * this, because those assumptions would be gone each time (see
 * typeparam_cache_canon). None of its checks is a finite check, because that
 * removes the assumptions for each of its pairs. End it with
 * subtype_isolate_end.
 *
 * The program keeps the result, so this removes the assumptions and the limits
 * of the check that asked for it. It doesn't remove what keeps the compiler
 * itself from running out of stack or time: the depth of the C stack, the work
 * budget of a could_overlap call in progress, and whether viewpoint_type is
 * asking the guard solver.
 */
subtype_isolated_state_t subtype_lasting_begin(void);

/**
 * Enter/leave a scope in which temporary unattached TK_TYPEPARAM copies may
 * appear in subtype queries and alias unfolds. The tables of a subtype check
 * don't keep answers for them, and leaving drops the unfolds that name them
 * (unfold_scope_begin in typealias.h). Enter before a type names a copy. After
 * a copy is freed, another type parameter can get its address, so leave before
 * anything makes a new one.
 */
void subtype_temp_typeparam_enter(void);
void subtype_temp_typeparam_leave(void);

/**
 * Add to `*named` the roots of type parameters that `type` names or reaches
 * through their constraints, excluding plain type-parameter references in
 * bound positions (such as `Y` in `[X: Y]` or `[X: (Y & S)]`). `bound` is
 * whether `type` is a bound. `*seen` records definitions whose constraints
 * this walk already checked.
 */
void subtype_find_named(ast_t* type, bool bound, astlist_t** named,
  astlist_t** seen);

/**
 * Whether `type` names a type parameter that typeparam_is_temporary is true
 * for.
 */
bool type_mentions_temp_typeparam(ast_t* type);

bool is_subtype_ignore_cap(ast_t* sub, ast_t* super, errorframe_t* errorf,
  pass_opt_t* opt);

/**
 * Like is_subtype_noting_guard, ignoring capabilities.
 */
bool is_subtype_ignore_cap_noting_guard(ast_t* sub, ast_t* super,
  bool* guard_stopped, pass_opt_t* opt);

/**
 * Like is_subtype_ignore_cap_noting_guard, but comparing two capabilities
 * ignores each ^, also in what an alias stands for and in the signatures of
 * methods. A ^ still makes a difference in a type argument or a constraint, to
 * a `!` or a viewpoint, and to which iftype guard holds. This can't be used
 * while another check is in progress.
 */
bool is_subtype_ignore_cap_and_eph_noting_guard(ast_t* sub, ast_t* super,
  bool* guard_stopped, pass_opt_t* opt);

bool is_subtype_fun(ast_t* sub, ast_t* super, errorframe_t* errorf,
  pass_opt_t* opt);

/**
 * Like is_subtype_fun, but `sub` can need a concrete type argument where
 * `super` doesn't, and their default arguments don't matter. For a caller that
 * checks the type arguments and the omitted arguments of a call separately.
 */
bool is_subtype_fun_for_call(ast_t* sub, ast_t* super,
  errorframe_t* errorf, pass_opt_t* opt);

/**
 * A count of the work the subtype checks have done on this thread: one for
 * each check, one for each check in progress or pair already proven that the
 * check compares itself with, and one for each node of each type or method
 * that subtype.c builds by reification, by unfolding an alias, or as a bound of
 * a type parameter. Under a limit, it also has what subtype_count_limited adds,
 * and in a finite check what subtype_count_finite adds. The count grows only
 * while counting is on: after subtype_count_work, under subtype_limit_work, or
 * in a finite check. So the difference between two reads is the work done
 * between them while it was on. subtype_isolate_end restores the count. A
 * change to what is counted can change the type of a call whose guards need
 * about LOOKUP_WORK_LIMIT (lookup.c) of work. ponylang/ponyc#8130 tracks
 * charging the count to the work budget of type/overlap.c.
 */
size_t subtype_work_count(void);

// What subtype_limit_work replaces.
typedef struct subtype_work_limit_t
{
  size_t end;
  bool counting;
  bool finite_allowed;
} subtype_work_limit_t;

/**
 * Until subtype_unlimit_work, the checks on this thread can do about `work`
 * units of the work that subtype_work_count counts, or less inside of another
 * limit. After that, each check stops, and what it gives means nothing. So
 * don't use anything that a check gave under a limit if subtype_unlimit_work
 * returns true. A check with a limit can have no answer where the same check
 * without one has, even if the work doesn't run out. Until
 * subtype_unlimit_work, counting is on and no check is a finite check.
 *
 * The limit doesn't stop checks between subtype_isolate_begin and
 * subtype_isolate_end, and their work doesn't count. The program can keep what
 * they find out. If that work counted, only the first check that needs the
 * result would pay for it, so the answer of a check could depend on which
 * checks came before it.
 */
subtype_work_limit_t subtype_limit_work(size_t work);

/**
 * The limit now, for subtype_unlimit_work. A check can set a limit itself, when
 * it gets to a pair that depends on a join of tuples (type_join_decides). Then
 * the check can only find a definite no, or have no answer, and a definite no
 * isn't worth much time. So a join needs this around each comparison.
 */
subtype_work_limit_t subtype_work_limit(void);

/**
 * `outer` is what subtype_limit_work gave. Returns whether the work ran out.
 */
bool subtype_unlimit_work(subtype_work_limit_t outer);

/**
 * Adds one to the work, and the nodes of `tree` if it isn't NULL, if there is a
 * limit. Without a limit it does nothing. For work outside of subtype.c.
 */
void subtype_count_limited(ast_t* tree);

/**
 * Adds one to the work if a finite check is in progress. Otherwise it does
 * nothing, because a limit from subtype_limit_work can be a lot lower, and the
 * type of a call can depend on whether a check gets to it. For work outside of
 * subtype.c.
 */
void subtype_count_finite(void);

/**
 * Whether the work ran out under the limit of subtype_limit_work or of a finite
 * check in progress, so the rest of a computation under that limit is of no
 * use.
 */
bool subtype_work_spent(void);

/**
 * Turns the count that subtype_work_count gives on or off for this thread.
 * It starts off, so that a check without a limit doesn't pay for the count. For
 * tests.
 */
void subtype_count_work(bool on);

/**
 * Whether method `sub` passes these checks for a subtype of method `super`:
 * the same name, a constructor only against a constructor, the same number
 * of type parameters, method_arity_compatible when `check_arity` is true, and
 * the same bareness. Other checks that don't look at types, such
 * as partiality and `\noalloc\`, aren't among them. Adds a frame to `errorf`
 * for the first check that fails.
 */
bool method_shape_compatible(ast_t* sub, ast_t* super, bool check_arity,
  errorframe_t* errorf);

/**
 * Whether the capability of the method `sub` lets it be used in place of the
 * method `super`, for two methods whose shapes match (see
 * method_shape_compatible). For a constructor, this is the capability of the
 * object that it makes.
 */
bool method_receiver_compatible(ast_t* sub, ast_t* super);

/**
 * Whether `sub` can run for a call that has an argument for each parameter of
 * `super`. If neither is bare, `sub` can have more parameters. The call omits
 * the arguments for those, so each one needs a default argument other than
 * `__loc`. Adds a frame to `errorf` for the first check that fails.
 */
bool method_arity_compatible(ast_t* sub, ast_t* super, errorframe_t* errorf);

/** How a call gets the argument for a parameter that it omits. */
typedef enum
{
  // It can't omit the argument.
  DEFAULT_NONE,
  // The method that runs evaluates its own default argument.
  DEFAULT_CALLEE,
  // The caller passes its own location (`= __loc`).
  DEFAULT_LOC
} default_kind_t;

default_kind_t param_default_kind(ast_t* param);

/**
 * Whether a call that is checked against `super` can omit the arguments that
 * `super` allows it to when `sub` runs. Each parameter for which `super` has a
 * default argument needs one of the same kind in `sub`. Looks only at the
 * parameters that both have. Adds a frame to `errorf` for the first one that
 * fails.
 */
bool method_defaults_compatible(ast_t* sub, ast_t* super, errorframe_t* errorf);

bool is_eqtype(ast_t* a, ast_t* b, errorframe_t* errorf, pass_opt_t* opt);

/** Whether two types are equivalent as type arguments. Each has to fit the
 * other with the same capabilities, so `(C val | C box)` and `C box` aren't
 * equivalent here, though is_eqtype says they are.
 */
bool is_eqtype_exact(ast_t* a, ast_t* b, errorframe_t* errorf, pass_opt_t* opt);

/** The same as is_eqtype, but a check stops once it's inside
 * SUBTYPE_GROWTH_LIMIT others with the same definitions, whether the types grow
 * or not. For a caller that treats a stop as "no" and doesn't lose anything by
 * it.
 */
bool is_eqtype_short(ast_t* a, ast_t* b, pass_opt_t* opt);

/**
 * Like is_eqtype_exact, but `*guard_stopped` is set as in
 * is_subtype_noting_guard.
 */
bool is_eqtype_exact_noting_guard(ast_t* a, ast_t* b, bool* guard_stopped,
  pass_opt_t* opt);

bool is_sub_provides(ast_t* type, ast_t* provides, errorframe_t* errorf,
  pass_opt_t* opt);

/**
 * The name of the empty interface in builtin that a capability set without a
 * type is stored as. packages/builtin/_capability_set.pony defines it.
 */
#define BARE_CAP_SET_NAME "_CapabilitySet"

/**
 * Whether a type is a capability set without a type, such as the `#send` in
 * `[A: #send]`. It has subtype rules of its own.
 */
bool is_bare_cap_set(ast_t* type);

bool is_pointer(ast_t* type);

bool is_nullable_pointer(ast_t* type);

bool is_none(ast_t* type);

bool is_env(ast_t* type);

/**
 * Whether `is_type` holds for `type`, or for each member of it if it's a union:
 * a `(None | None)` is stored as a `None`. Aliases are opened.
 */
bool each_member_is(ast_t* type, bool (*is_type)(ast_t* type));

/**
 * The primitive that `type` is written as: a concrete primitive, or a union of
 * the same one with different capabilities. Looks through aliases and
 * viewpoints. `G[A]` and `G[B]` are the same if `A` and `B` are equivalent.
 *
 * Returns a copy of the first member, which the caller frees with
 * ast_free_unattached. Returns NULL for any other type, and for a type
 * parameter whatever its constraint is.
 */
ast_t* one_primitive(ast_t* type, pass_opt_t* opt);

bool is_runtime_options(ast_t* type);

bool is_bool(ast_t* type);

bool is_float(ast_t* type);

bool is_integer(ast_t* type);

bool is_machine_word(ast_t* type);

bool is_signed(ast_t* type);

/** The smallest number of bits that an integer type has on the platforms with
 * one of the given data models (a set of data_model_t). For an empty set, a
 * platform-sized type has 32 bits. The type must be one that is_integer
 * accepts.
 */
uint32_t integer_min_width(ast_t* type, int data_models);

// Whether a constructor can be called on `typeparam`, a TK_TYPEPARAM: its
// constraint is one concrete type, an interface or trait with a constructor, a
// constructable type parameter, or an intersection with such a member. A union
// isn't constructable, even a redundant one, and neither is a viewpoint. This
// is about the constraint that it was declared with
// (typeparam_written_constraint), so neither a narrowing nor an enclosing
// type's arguments change the answer.
bool is_constructable(ast_t* typeparam);

// Like is_constructable, substituting `typeargs` for any
// AST_FLAG_ALIAS_TYPEPARAM entries in `typeparams`.
bool is_constructable_with_typeargs(ast_t* typeparam, ast_t* typeparams,
  ast_t* typeargs);

// Whether `typeparam`, a type parameter of the method of `lambda_type`, is
// constructable there. If the lambda type is written in a type alias, the type
// arguments of the alias count: with `type L[X: Any val] is {[Z: X](Z)}`, Z is
// constructable in L[C] for a class C. The type arguments of a type or a method
// around the lambda type don't, as in is_constructable.
bool is_constructable_in(ast_t* typeparam, ast_t* lambda_type, pass_opt_t* opt);

// Whether a type parameter with the constraint `type` would be constructable.
// `type` needs its AST_FLAG_WRITTEN_AS_UNION and AST_FLAG_NOT_CONSTRUCTABLE, if
// it has them: a type with one of them isn't constructable.
bool is_constructable_constraint(ast_t* type);

// If `type`, the type before the dot in `T.f`, is written as a union or is an
// alias that stands for one, that union as it is written. The union can also be
// a type argument of the alias. A union of one type with itself counts too,
// also if a type argument makes the members the same and an unfold gives only
// that type. NULL if there is none.
ast_t* receiver_written_union(ast_t* type);

// Whether is_constructable_constraint(type) is true if `typeparam`, a type
// parameter that `type` can name, is constructable, and false if it isn't.
bool constructable_depends_on(ast_t* type, ast_t* typeparam);

// Add to the last error what the constraint of `typeparam`, a TK_TYPEPARAM that
// isn't constructable, would have to be.
void explain_not_constructable(ast_t* typeparam, pass_opt_t* opt);

// Whether `type` is concrete: a class, an actor, a primitive or a struct, or a
// type parameter that is constructable. A union isn't, even one of a single
// class, but typearg_concrete_if_required_3val accepts that one. This is also
// whether `type` can be T in `T.f(...)`, `T~f()` and `addressof T.f`, or the
// type of r in `r~f()`, for a bare method f.
bool is_concrete(ast_t* type);

// Whether the constraint `type` leaves only concrete types, as a class does.
// False if it can't tell. A method that needs a concrete type argument can
// implement one that has such a constraint, and then
// typearg_concrete_if_required_3val rejects a type argument that fits the
// constraint but isn't concrete, such as a type parameter with the constraint
// ((C & I1) | (C & I2)), for a class C that is neither an I1 nor an I2. A type
// parameter in `type` counts by its own declaration, not by what the call
// passes for it.
bool admits_only_concrete(ast_t* type, pass_opt_t* opt);

// Whether a method with the type parameter `needs` can take every type argument
// that another method takes for `gives`, as far as concrete types go. False if
// `needs` requires a concrete type argument (because it is constructable or
// its constraint admits only a concrete type), `gives` isn't constructable,
// and `gives_constraint` can admit a type that isn't concrete.
// `gives_constraint` is the constraint of `gives` where the methods are
// compared. `siblings` are the type parameters that it can refer to, with the
// constraints to use for them. This checks one direction. If both have to
// agree, call it again with the two swapped.
bool typeparam_constructable_agrees(ast_t* needs, ast_t* gives,
  ast_t* gives_constraint, ast_t* siblings, pass_opt_t* opt);

/**
 * Whether `a` and `b` are nominal types of two different concrete definitions.
 */
bool is_distinct_concrete_nominal(ast_t* a, ast_t* b);

/**
 * Whether a part of the intersection `type` is a union, or an alias for one. A
 * constraint can have one, and an intersection type can't.
 */
bool isect_has_union_part(ast_t* type);

bool is_known(ast_t* type);

/**
 * The class, actor, primitive or struct that every value of `type` is an
 * instance of. is_known(type) has to be true. The caller frees the result. An
 * intersection can hold a concrete type and also traits that have the same
 * method with another body, so looking a method up on the intersection can
 * find one that never runs.
 */
ast_t* concrete_type(ast_t* type);

/**
 * Whether `type` is a bare type, or has one as a member of a union or an
 * intersection or as an element of a tuple. Type arguments don't count. See
 * is_directly_bare.
 */
bool is_bare(ast_t* type, pass_opt_t* opt);

/**
 * Whether a value of `type` is itself a bare value, which has no object header
 * that identifies its type at runtime. A bare type is found directly, through a
 * type alias, or on the right side of `->`. A tuple with a bare type as an
 * element isn't one.
 */
bool is_directly_bare(ast_t* type, pass_opt_t* opt);

/**
 * Whether `element`, an element of a tuple, is a bare type that is in `type`, a
 * capability set without a type. Such a set is the bound of a type parameter
 * that has no type in its constraint. A tuple with a bare type in it can be the
 * type argument, but a bare type by itself can be one only for some builtin
 * types. So could_overlap gives OVERLAP_NO for the bare type and the set, and
 * is_matchtype rejects the bare type as a pattern for the set. A check of a
 * tuple against the set has to skip such an element. The element is a val
 * whatever capability the set has, because each bare type is a val.
 */
bool is_bare_element_in_cap_set(ast_t* element, ast_t* type, pass_opt_t* opt);

// The name of the method of the bare lambda with the type `type`. NULL if
// `type` isn't bare, or if it's only a bare lambda type, which doesn't say
// which lambda it is. The method can have another name than `apply`, such as in
// `@{foo() => None}`.
const char* bare_lambda_method(ast_t* type, pass_opt_t* opt);

// On the interface that the sugar pass makes for a lambda type in the body of a
// type alias, or in a default type argument of one. The intersection types in
// it are checked where the alias is used (see check_isect_types).
#define ALIAS_LAMBDA_ANNOTATION "ponyint_alias_lambda"

// Whether `def`, which can be NULL, has ALIAS_LAMBDA_ANNOTATION.
bool is_alias_lambda_type(ast_t* def, pass_opt_t* opt);

// On the interface that the sugar pass makes for the type of `addressof r.m`.
#define ADDRESSOF_TYPE_ANNOTATION "ponyint_addressof_type"

// Whether `def`, which can be NULL, is the interface for the type of
// `addressof r.m`. Its signature comes from the types of r and m, which are
// already checked. In the interface, a type parameter can have another
// constraint, and a type can have a form that a program can't write. So the
// checks that depend on either are skipped in it: type argument constraints,
// viewpoints, intersection members, capabilities on aliases, and ephemeral
// parameter types.
bool is_addressof_type(ast_t* def, pass_opt_t* opt);

/**
 * Returns true if the type is an intersection, or a union with one in it, once
 * type aliases are expanded.
 */
bool has_isect(ast_t* type);

/**
 * What a type is as a member of a union or intersection type: allowed, a
 * struct, or a bare type. A struct and a bare type are not allowed, because
 * their values have no object header that identifies their type at runtime. For
 * the same reason most type parameters can't take them, see typeparam_takes.
 */
typedef enum union_member_t
{
  UNION_MEMBER_OK,
  UNION_MEMBER_STRUCT,
  UNION_MEMBER_BARE
} union_member_t;

/**
 * What `type` is as a member of a union or intersection type. A struct or a
 * bare type is found directly, through a type alias, or on the right side of
 * `->`. Returns UNION_MEMBER_OK for a union, an intersection, or an alias to
 * one: that type is checked where it is written.
 */
union_member_t type_union_member(ast_t* type, pass_opt_t* opt);

/**
 * Returns a struct member of the union or intersection `type`, searching
 * nested unions and intersections; if there is none, a bare member; if there
 * is none, NULL. Sets `kind` to what the returned member is, and `other`, if
 * not NULL, to whether some member is neither a struct nor a bare type.
 */
ast_t* typeexpr_forbidden_member(ast_t* type, pass_opt_t* opt,
  union_member_t* kind, bool* other);

/**
 * "a struct" or "a bare type", for an error about a type of that kind.
 */
const char* union_member_desc(union_member_t kind);

/**
 * "a union type" or "an intersection type", for an error about the union or
 * intersection `type`.
 */
const char* typeexpr_desc(ast_t* type);

/**
 * Whether some type arguments fit the type parameters of `method`, whatever the
 * type arguments of its type are. False if that depends on more than this looks
 * at: a constraint that isn't a single non-struct, non-bare nominal type (or
 * bare capability set) with a capability. If nothing fits, nothing can call the
 * method, and each method with its shape can take its place.
 */
bool method_always_fits(ast_t* method);

/**
 * Whether `type` is a top type (an empty interface, or a union/intersection of
 * top types). `opt` may be NULL when `ignore_cap` is true.
 */
bool is_top_type(ast_t* type, bool ignore_cap, pass_opt_t* opt);

/**
 * Whether `member`, a method or a method group of a trait or an interface, is
 * a method group or a method with no guard. is_top_type gives false for an
 * interface that has such a member.
 */
bool is_group_or_unguarded_method(ast_t* member);

bool is_entity(ast_t* type, token_id entity);

bool contains_dontcare(ast_t* ast);

typedef struct
{
  bool can_accept_ref;
  bool can_accept_iso_eph;
} class_antecedent_caps_t;

/**
 * Returns whether an instance of `class_def` with capability `ref` or `iso^`
 * can fit `type` for some choice of `class_def`'s type arguments.
 */
class_antecedent_caps_t classify_class_antecedent_caps(pass_opt_t* opt,
  ast_t* class_def, ast_t* type);

/**
 * The method `name` of the nominal `type` that has no iftype, with the type
 * arguments of `type` filled in. If these make the iftype of a specialization
 * hold, that's the specialization, because it replaces the other method. NULL
 * if there is no such method. While the iftype can still hold for some type
 * arguments and not for others, it's the method without an iftype. If a check
 * of an iftype stopped before it decided, sets `*unresolved`, and the result
 * can be the wrong one. `name` has to be an interned string. The caller frees
 * the result.
 */
ast_t* effective_method(ast_t* type, const char* name, bool* unresolved,
  pass_opt_t* opt);

PONY_EXTERN_C_END

#endif
