#ifndef REIFY_H
#define REIFY_H

#include <platform.h>
#include "../ast/ast.h"
#include "../pass/pass.h"
#include "assemble.h"
#include "intersect.h"
#include "subtype.h"
#include "guard.h"
#include "typealias.h"

PONY_EXTERN_C_BEGIN

struct deferred_other_t;

/**
 * Why no type joins the types that several methods have at one position. A
 * later one counts more than an earlier one.
 */
typedef enum join_conflict_t
{
  JOIN_OK,
  // Members of a union don't agree. That only matters for some arguments.
  JOIN_CONFLICT_SOME,
  // Members of an intersection don't agree. That matters for each argument.
  JOIN_CONFLICT_EACH,
  // ponyc can't tell whether the types join. No other type makes up for this.
  JOIN_UNDECIDED,
  // The types have too many combinations. No other type makes up for this.
  JOIN_TOO_MANY
} join_conflict_t;

typedef struct deferred_reification_t
{
  ast_t* ast;
  ast_t* type_typeparams;
  ast_t* type_typeargs;
  ast_t* method_typeparams;
  ast_t* method_typeargs;
  // Set only if a type argument of the type names a type parameter of the
  // method, and otherwise NULL. The type's type parameters and then the
  // method's, and the type arguments in the same order.
  ast_t* all_typeparams;
  ast_t* all_typeargs;
  ast_t* thistype;
  // The methods of other members of a union or an intersection that the
  // signature has types from too. deferred_reify ignores them, so read the
  // signature with deferred_reify_method_def.
  struct deferred_other_t* others;
  // The signature with the types of `others`, or NULL if nothing needed it yet.
  ast_t* joined;
  // Set with `joined`, for the result and then for each parameter: why no type
  // joins those of the methods, or JOIN_OK. If there is none, `joined` has the
  // type of one of the methods.
  join_conflict_t* conflicts;
  // Set if two of the methods had types that no type joins when
  // deferred_reify_add_other added one. Another one can solve that.
  bool had_conflict;
} deferred_reification_t;

typedef struct deferred_other_t
{
  deferred_reification_t* method;
  // TK_UNIONTYPE or TK_ISECTTYPE, whichever has both members.
  token_id members_of;
  struct deferred_other_t* next;
} deferred_other_t;

/**
 * Reify the default type argument of `typeparam` (at index `pos` in
 * `typeparams`) against `typeargs_so_far`. Sibling references in the default
 * must already be TK_TYPEPARAMREF nodes. Sets `*dangling_out` (if non-NULL) to
 * NULL unless a reference to a parameter at index `>= pos` remains after
 * reification and viewpoint simplification, in which case it sets
 * `*dangling_out` to that parameter's name and returns NULL. Returns NULL if
 * `typeparam` has no default.
 */
ast_t* reify_default(ast_t* typeparam, ast_t* typeparams,
  ast_t* typeargs_so_far, size_t pos, pass_opt_t* opt,
  const char** dangling_out);

/**
 * Checks intersection types in the pre-reduction default type argument of
 * `typeparam` (at index `pos` in `typeparams`) against `typeargs_so_far`.
 * Uses `owner` (if non-NULL) for error reporting and guard reachability;
 * suppresses error reporting when `owner == NULL`. Returns false if a
 * simplified default contained an invalid intersection type before reduction.
 */
bool reify_check_default_isects(ast_t* typeparam, ast_t* typeparams,
  ast_t* typeargs_so_far, size_t pos, ast_t* owner, pass_opt_t* opt);

const char* find_dangling_default_ref(ast_t* ast, ast_t* typeparams,
  size_t pos);

bool reify_defaults(ast_t* typeparams, ast_t* typeargs, bool errors,
  pass_opt_t* opt);

// Like reify_defaults, but leaves viewpoints containing a type alias or
// intersection outside nominal type arguments unreduced so later passes can
// check viewed alias intersections.
bool reify_defaults_defer_arrows(ast_t* typeparams, ast_t* typeargs,
  bool errors, pass_opt_t* opt);

/**
 * Mark copied TK_ARROW nodes in `type` so the flatten pass skips
 * written-left-side checks on them.
 */
void reify_mark_copied_arrows(ast_t* type);

/**
 * Return true if `ast` or any descendant is a TK_TYPEARGS or TK_NONE node with
 * AST_FLAG_DEFAULT_DEFERRED set.
 */
bool reify_has_deferred_default(ast_t* ast);

/**
 * Like reify_has_deferred_default, but does not descend into TK_IFTYPE nodes
 * or guarded method params, result, guard, or body.
 */
bool reify_has_deferred_default_outside_narrowings(ast_t* ast);

/**
 * Return true if `type` or any type alias body or lambda-type interface
 * reachable from it contains an AST_FLAG_DEFAULT_DEFERRED node.
 */
bool reify_type_hits_deferred_alias(ast_t* type);

/**
 * Return true if any alias definition in `defs[0..count-1]`, or any type alias
 * body or lambda-type interface reachable from their bodies, contains an
 * AST_FLAG_DEFAULT_DEFERRED node.
 */
bool reify_alias_defs_hit_deferred(ast_t* const* defs, size_t count);

/**
 * Like reify_defaults, for PASS_NAME_RESOLUTION. Defers a default (and
 * trailing defaults) when it depends on a deferred argument or default, has
 * recorded default prechecks, simplifies a viewpoint in the presence of an
 * alias or intersection, or names an unresolved parameter on a TK_ARROW
 * left-hand side or inside an alias type argument. When deferring, leaves only
 * the resolved leading arguments on `typeargs` (staying TK_NONE when none were
 * resolved) with AST_FLAG_DEFAULT_DEFERRED set. When `defer_alias_arrows` is
 * true, non-deferred defaults keep viewpoints with aliases or intersections
 * unreduced for later passes.
 */
bool reify_defaults_deferred(ast_t* typeparams, ast_t* typeargs, bool errors,
  bool defer_alias_arrows, pass_opt_t* opt);

// Any combination of the REIFY_DEFERRED_* flags. It isn't the enum type because
// Windows builds compile this as C++, where `|` on two enum values gives an int
// that doesn't convert back to the enum.
typedef uint32_t reify_deferred_flags_t;

enum
{
  REIFY_DEFERRED_NONE = 0,
  // Restrict alias unfolding and viewpoint reduction to non-recursive aliases
  // while alias recursion has not yet been checked.
  REIFY_DEFERRED_NONREC_ALIASES = 1 << 0,
  // Skip TK_IFTYPE nodes and guarded method params, result, guard, and body
  // (a method's own guard does not narrow its typeparams), and wait on
  // unfinished modified narrowings.
  REIFY_DEFERRED_SKIP_NARROWINGS = 1 << 1,
  // Wait on unready dependencies instead of reporting an error.
  REIFY_DEFERRED_ALLOW_WAIT = 1 << 2,
  // Stop immediately after the first deferred default resolves.
  REIFY_DEFERRED_STOP_ON_CHANGE = 1 << 3,
  // Batch independent alias-body and lambda-interface changes into one wave:
  // record each modified TK_TYPE or lambda-type TK_INTERFACE so dependent
  // resolutions wait for the next re-validated wave.
  REIFY_DEFERRED_WAVE_ALIAS_BODY = 1 << 4,
  // Suppress diagnostics and failure returns on unresolved nodes, and skip
  // outer nodes whose children remain deferred.
  REIFY_DEFERRED_NO_ERRORS = 1 << 5
};

typedef struct reify_deferred_stats_t
{
  bool changed;
  bool waited;
  bool alias_body_changed;
} reify_deferred_stats_t;

/**
 * Repeatedly resolves AST_FLAG_DEFAULT_DEFERRED nodes inside `ast` until no
 * more progress can be made, then reports errors for any remaining unresolved
 * nodes (unless REIFY_DEFERRED_NO_ERRORS is set). Returns false on a reported
 * error.
 */
bool reify_resolve_deferred_defaults_fixpoint(ast_t* ast,
  reify_deferred_flags_t flags, pass_opt_t* opt);

/**
 * Resolve AST_FLAG_DEFAULT_DEFERRED nodes across `roots[0..count-1]` in a
 * single pass according to `flags`. Populates `*stats` (if non-NULL) and
 * returns false on a reported error.
 */
bool reify_resolve_deferred_defaults_list(ast_t** roots, size_t count,
  reify_deferred_flags_t flags, reify_deferred_stats_t* stats, pass_opt_t* opt);

/**
 * Resolve a TK_TYPEALIASREF's own AST_FLAG_DEFAULT_DEFERRED defaults during
 * PASS_NAME_RESOLUTION. Sets `*can_unfold` to true when `alias_ref` is ready
 * to unfold (its own defaults are resolved with no remaining deferred
 * dependencies, invalid-constraint substitutions, or illegal aliases). Returns
 * false on a reported compile error.
 */
bool reify_resolve_early_alias_defaults(ast_t* alias_ref, bool* can_unfold,
  pass_opt_t* opt);

/**
 * Resolve AST_FLAG_DEFAULT_DEFERRED defaults on `alias_ref` and best-effort
 * error-suppressed defaults inside its type arguments during
 * PASS_NAME_RESOLUTION. Before program_aliases_checked holds, also walks
 * chained and renaming aliases at the head of `alias_ref`'s body (including
 * union, intersection, and tuple bodies). Sets `*changed` (if non-NULL) if any
 * node resolved, and `*can_unfold` to true if the reference chain is clear of
 * blocking deferred defaults. Returns false on a reported compile error.
 */
bool reify_resolve_early_alias_chain(ast_t* alias_ref, bool* can_unfold,
  bool* changed, pass_opt_t* opt);

/**
 * Find a reference to an alias that find_illegal_alias reports in the
 * constraints of the type parameters that `type` leads to. Reports no error.
 * Returns NULL if there is none, or if it comes to a constraint with an
 * unresolved name first.
 */
ast_t* find_illegal_alias_in_constraints(ast_t* type, pass_opt_t* opt);

/**
 * Finalizes pending pre-reduction default type argument intersection prechecks
 * recorded inside type alias bodies and alias-owned lambda interfaces once
 * alias parameter paths are complete. Call in PASS_TYPEALIAS_RECURSION before
 * building the alias reference graph and resolving recorded steps.
 */
void reify_finalize_pending_default_prechecks(pass_opt_t* opt, ast_t* anchor);

/**
 * Freezes computed alias paths on every recorded typeparam_default_precheck_t
 * and clears its AST pointer before PASS_FLATTEN mutates alias defaults.
 */
void reify_freeze_typeparam_default_prechecks(ast_t* anchor);

// Whether default type arguments supply every type parameter when no type
// arguments are written. Reports no errors.
bool defaults_supply_all_typeargs(ast_t* typeparams, pass_opt_t* opt);

/**
 * Returns `type` with every capability replaced by the capability set `cap`
 * and ephemerality `eph` (anchored at `ref`), unfolding aliases with arrows
 * and preserving all union, intersection, and tuple members. When
 * `strip_arrows` is true (used for constraint upper bounds), also strips
 * written viewpoints so the outer viewpoint cannot narrow the capability set.
 * The caller owns the returned AST.
 */
ast_t* apply_pending_capset_to_type(ast_t* type, token_id cap, token_id eph,
  ast_t* ref, bool strip_arrows, pass_opt_t* opt);

/**
 * Returns `typearg` with the recorded capability changes and the `!` or `^`
 * of `ref`, a reference to the type parameter that `typearg` is the argument
 * for. May return `typearg` itself, such as when `ref` has neither or
 * aliasing leaves `typearg` as it is. The caller owns any other result.
 */
ast_t* reify_typeparamref_typearg(ast_t* ref, ast_t* typearg, pass_opt_t* opt);

/**
 * Whether a type that has AST_FLAG_NOT_CONSTRUCTABLE keeps it in the place of
 * `type`: in a type argument of an alias or a lambda type, and in a constraint.
 * In other places, it would make two types different that are the same.
 */
bool keeps_not_constructable(ast_t* type);

/**
 * Reifies `ast` by substituting `typeargs` for `typeparams`, clearing
 * AST_FLAG_ISECT_CHECKED on reified intersections and alias references.
 */
ast_t* reify(ast_t* ast, ast_t* typeparams, ast_t* typeargs, pass_opt_t* opt,
  bool duplicate);

/**
 * Like reify, but keeps substituted unused type arguments of TK_TYPEALIASREF
 * nodes uncanonicalized so callers that walk alias descendants can still
 * validate capabilities and viewpoints inside them.
 */
ast_t* reify_keep_unused(ast_t* ast, ast_t* typeparams, ast_t* typeargs,
  pass_opt_t* opt, bool duplicate);

/**
 * Like reify, but leaves TK_ARROW nodes at the top level and inside unions,
 * tuples, intersections, alias type arguments, and arrow right-hand sides
 * unreduced, for an enclosing viewpoint to evaluate before it adapts them.
 * Clears AST_FLAG_ISECT_CHECKED as reify does.
 */
ast_t* reify_defer_arrows(ast_t* ast, ast_t* typeparams, ast_t* typeargs,
  pass_opt_t* opt, bool duplicate);

/**
 * Like reify, but preserves AST_FLAG_ISECT_CHECKED stamps and keeps TK_ARROW
 * nodes unreduced (except inside unused alias type arguments and modified
 * type-parameter substitutions). Whenever a subtree containing an arrow, alias,
 * or intersection is about to change under a capability or modifier during
 * substitution, or is dropped as a structurally different duplicate member
 * during flattening, records a copy of it into `*prechecks` when `prechecks`
 * is non-NULL. Pop entries with typealias_precheck_pop or free them with
 * typealias_precheck_free (`*prechecks` may start as NULL).
 */
ast_t* reify_defer_isect_arrows(ast_t* ast, ast_t* typeparams, ast_t* typeargs,
  pass_opt_t* opt, bool duplicate, typealias_precheck_t** prechecks);

/**
 * Reduces reducible TK_ARROW nodes in `*astp`, including inside nominal type
 * arguments, while leaving arrows deferred under unreduced outer viewpoints
 * and in unresolved or modifying alias type arguments. `in_typeargs` is
 * whether `*astp` is, or will be, inside a list of type arguments (which keeps
 * viewpoints over recursive aliases unreduced).
 */
void reify_reduce_all_arrows(ast_t** astp, bool in_typeargs, pass_opt_t* opt);

/**
 * Whether `type` is a TK_ARROW or contains one anywhere in its subtree.
 */
bool reify_has_any_arrow(ast_t* type);

/**
 * Whether any non-recorded-step TK_ARROW reachable through viewpoint
 * right-hand sides, unions, intersections, tuples, or alias type arguments in
 * `type` has an arrow on its left-hand side.
 */
bool reify_needs_arrow_left_reduction(ast_t* type);

/**
 * Reduces arrows (as reify_reduce_all_arrows does) on the left-hand side of
 * each non-recorded-step TK_ARROW reachable through viewpoint right-hand
 * sides, unions, intersections, tuples, or alias type arguments in `type`,
 * mutating `type` in place.
 */
void reify_reduce_arrow_lefts(ast_t* type, pass_opt_t* opt);

/**
 * Whether two types are written the same: same tokens, names and
 * definitions. AST_FLAG_NOT_CONSTRUCTABLE has to be on the same types, as in
 * type_same_tree. An ephemeral val, box or tag is the same type as the plain
 * one. Until the names pass has resolved two nominal types, they are the same
 * only if they are written with the same name in the same file.
 */
bool type_written_same(ast_t* a, ast_t* b);

/**
 * Returns a copy of the method `ast`, without its body, with `typeargs` in
 * place of `typeparams`. If `typeparams` are those of the method's type, the
 * result declares no type parameter that `typeargs` mentions. It can declare
 * renamed copies of the method's own type parameters. If `typeparams` are the
 * method's own, nothing is renamed.
 */
ast_t* reify_method_def(ast_t* ast, ast_t* typeparams, ast_t* typeargs,
  pass_opt_t* opt);

/**
 * reify_method_def, but the result also declares none of the type parameters
 * that `other` mentions. `other` is the type of the method that this one is
 * compared with, or a list of references to type parameters. It can be NULL.
 */
ast_t* reify_method_def_apart(ast_t* ast, ast_t* typeparams, ast_t* typeargs,
  ast_t* other, pass_opt_t* opt);

/**
 * Type arguments that name each of `typeparams`, the type parameters of a
 * method. Each argument refers to the parameter that the method's signature
 * refers to, including when reify_method_def declared a renamed copy of it. The
 * caller frees the result with ast_free_unattached.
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
 * outside a constraint. There are two sources:
 * - The narrowed type of a type parameter in an inherited method. The first
 *   member is the type argument.
 * - A viewpoint through an intersection. The members are all the same type.
 *
 * A viewpoint through a union can put a union in each member of an
 * intersection. That becomes a union of intersections.
 *
 * An alias for one of these, or for a union with one as a member, is replaced
 * by the changed type. Other aliases stay. The caller frees the result with
 * ast_free_unattached.
 */
ast_t* deferred_reify_for_check(deferred_reification_t* deferred, ast_t* ast,
  pass_opt_t* opt);

/**
 * Whether `type`, a nominal type, is a machine word or None. Values of those
 * types are passed in another way than values of a union type: a bare function
 * with the result None returns nothing.
 */
bool is_word_or_none(ast_t* type);

/**
 * If `type` is a union whose members are all one machine word, or an alias for
 * such a union or for a machine word, that word as a `val`. The same goes for
 * None. Otherwise NULL. The members can have different capabilities. The caller
 * frees the result.
 */
ast_t* type_one_word_or_none(ast_t* type);

/**
 * Changes `*astp` to the type that says how a value of it is stored. It
 * replaces some unions: `*astp` itself, a member of a union and an element of a
 * tuple. Aliases around such a union are unfolded. Type arguments stay as they
 * are.
 *
 * A machine word and a tuple are stored in place, and a union as a pointer. The
 * type checker treats some unions as equivalent to one of their members, such
 * as (U8 | U8) and U8, and both have to be stored in the same way. So these
 * unions are replaced:
 * - One that has a type_one_word_or_none, by that word.
 * - One with a tuple that includes all other members, by a tuple. A member
 *   includes another one if that's a subtype of it, whatever the capabilities
 *   of the elements are, and whether they have a ^ or not. A ^ in a type
 *   argument counts, because it makes another type. Each element is the union
 *   of what the members have there: ((C ref, U8) | (C val, U8)) is stored as
 *   ((C ref | C val), U8). A struct and a bare type can't be in a union, so
 *   where a member has one, the element has the type from the tuple that
 *   includes the others.
 *
 * A union that stays a pointer keeps its members. If one of them is a union
 * that would be a tuple by itself, or for which that's undecided, its members
 * take its place.
 *
 * Types that the type checker treats as equivalent are stored in the same way.
 */
void type_use_storage(ast_t** astp, pass_opt_t* opt);

/**
 * Whether type_use_storage keeps `type`, a union, only because a subtype check
 * of its members stopped without an answer (see is_subtype_noting_guard). The
 * type checker can still treat the union as equivalent to a tuple, so a program
 * with such a type can't be compiled.
 */
bool type_storage_undecided(ast_t* type, pass_opt_t* opt);

/**
 * Adds to `frame` the error for `type`, a union for which
 * type_storage_undecided is true. `at` is where the error goes.
 */
void type_storage_undecided_error(errorframe_t* frame, ast_t* at, ast_t* type,
  pass_opt_t* opt);

/**
 * Whether `sub` is a subtype of `super` if the capabilities of the types and of
 * their tuple elements don't count. Capabilities in type arguments and in the
 * signature of a method still count. A ^ counts only in a type argument or a
 * constraint, for a `!` or a viewpoint, and for which iftype guard holds. Sets
 * `no_answer` to whether the result is false only because a check stopped
 * without an answer. This can't be used while another check is in progress.
 */
bool type_includes(ast_t* super, ast_t* sub, bool* no_answer, pass_opt_t* opt);

/**
 * If type_use_storage replaced a union with the tuple type `type`, that union.
 * Otherwise NULL. Its members are the tuple types as they were, without
 * aliases or unions among them. `type` owns it.
 *
 * The elements of `type` don't say which ones belong together. In
 * (((U8 | None), C ref) | (U8, C tag)), a None says that the other element is a
 * C ref. So use type_without_storage for which capability an element has.
 */
ast_t* type_stored_union(ast_t* type);

/**
 * A new union with a copy of each member of `type`. The members of an alias or
 * of another union take its place. If `type` isn't a union, it's the only
 * member. The caller frees the result.
 */
ast_t* type_union_members(ast_t* type);

/**
 * A copy of `type` with the original union for each tuple in it that
 * type_use_storage replaced a union with, or NULL if there's none. The caller
 * frees it.
 */
ast_t* type_without_storage(ast_t* type);

/**
 * A copy of `type` after type_use_storage, or NULL if that changes nothing. The
 * caller frees the result.
 */
ast_t* type_with_storage(ast_t* type, pass_opt_t* opt);

/**
 * deferred_reify_for_check, and then type_use_storage. Reach and code
 * generation use this for how a value is stored. Use deferred_reify_for_check
 * for which values a type accepts, in the type checker and in a match.
 */
ast_t* deferred_reify(deferred_reification_t* deferred, ast_t* ast,
  pass_opt_t* opt);

/**
 * deferred_reify_for_check, but intersections stay as they are. Use this for
 * the subject and the supertype of an iftype condition or a method guard. A
 * condition needs the exact capability of each member, so `C val` doesn't meet
 * `(C val & I box)`, although it is a subtype of both members.
 */
ast_t* deferred_reify_keep_isects(deferred_reification_t* deferred, ast_t* ast,
  pass_opt_t* opt);

/**
 * reify_method_def for `deferred`. The result declares no type parameter that
 * the type arguments or the `thistype` of `deferred` mention.
 */
ast_t* deferred_reify_method_def(deferred_reification_t* deferred, ast_t* ast,
  pass_opt_t* opt);

/**
 * deferred_reify_method_def, with `other` as for reify_method_def_apart.
 */
ast_t* deferred_reify_method_def_apart(deferred_reification_t* deferred,
  ast_t* ast, ast_t* other, pass_opt_t* opt);

/**
 * Join the types in the signature of `other` to the signature that
 * deferred_reify_method_def gives for `deferred`, when they differ.
 * `members_of` is TK_UNIONTYPE if the two methods are of members of a union,
 * and TK_ISECTTYPE if they are of members of an intersection. The two methods
 * have to have the same number of type parameters. If they have different
 * numbers of parameters, `deferred` is the one with fewer for a union, and the
 * one with more for an intersection.
 * `signature` and `other_signature` are those of the two methods, and this
 * updates `signature`. Takes ownership of `other`.
 *
 * Returns true if `deferred` is now what `other` was, because the other methods
 * in it added nothing to that.
 */
bool deferred_reify_add_other(deferred_reification_t* deferred,
  ast_t* signature, deferred_reification_t* other, ast_t* other_signature,
  token_id members_of, pass_opt_t* opt);

/**
 * Whether `a` and `b` are the same method of the same type. This ignores the
 * methods that they have types from.
 */
bool deferred_reify_is_same_method(deferred_reification_t* a,
  deferred_reification_t* b);

/**
 * deferred_reify_method_def_apart for the method itself, without the types of
 * `others`. `other` can be NULL.
 */
ast_t* deferred_reify_own_def(deferred_reification_t* deferred, ast_t* other,
  pass_opt_t* opt);

/**
 * The node that says whether a call of `deferred` can raise an error:
 * TK_QUESTION if it can. A call on a union can if any member's method can. A
 * call on an intersection can if every member's method can.
 */
ast_t* deferred_reify_can_error(deferred_reification_t* deferred);

/** Type arguments that refer to copies of the type parameters `typeparams`,
 * with the constraints that these have now, for a comparison of two guards. The
 * program keeps the copies, so a type can name them for longer than
 * `typeparams` exists. Returns NULL if `typeparams` declares none, or if their
 * method isn't part of the program.
 */
ast_t* guard_typeparam_copies(ast_t* typeparams);

/**
 * Why no type joins what the methods of `deferred` return, or JOIN_OK.
 */
join_conflict_t deferred_reify_result_conflict(deferred_reification_t* deferred,
  pass_opt_t* opt);

/**
 * Whether `deferred` has methods of several members of an intersection. The
 * arguments of a call can rule out some of those, but none of a union.
 */
bool deferred_reify_joins_isect(deferred_reification_t* deferred);

/**
 * The type that a value needs for the parameter at `index` of `deferred`. On a
 * union, the value has to fit the parameter of every member's method. On an
 * intersection, one of them is enough. `use` says what the value is for:
 *
 * - ISECT_OF_PARAMS: an argument that gets its type from this, or a parameter
 *   of a partial application's lambda or an addressof's function. The one in
 *   the joined signature can be another type, because an argument with a type
 *   of its own is checked against what the members take.
 * - ISECT_OF_EQ_PARAMS: the operand of a match. If no type joins the parameter
 *   types, this is one of them, or an intersection of them that treats
 *   equivalent types as one. So use it only to check a value.
 *
 * NULL if there is no such type, or if the joined method doesn't have the
 * parameter. Then `*conflict` says why, and if not, it's JOIN_OK. The caller
 * frees the type.
 */
ast_t* deferred_reify_needed_param(deferred_reification_t* deferred,
  size_t index, isect_use_t use, join_conflict_t* conflict, pass_opt_t* opt);

typedef bool (*param_fits_fn)(ast_t* p_type, void* env);

/**
 * Whether a value fits for the parameter at `index` of each method that a value
 * of the receiver can have. `fits` says whether it fits the type that one
 * method takes. The methods of a union all have to take it. A value of an
 * intersection has one method that follows all members, so it's enough if one
 * of them takes it. The type of the joined signature can be narrower than that.
 */
bool deferred_reify_param_fits(deferred_reification_t* deferred, size_t index,
  param_fits_fn fits, void* env, pass_opt_t* opt);

/**
 * Why no type joins those that the methods of `deferred` take for the parameter
 * at `index`, or JOIN_OK.
 */
join_conflict_t deferred_reify_param_conflict(deferred_reification_t* deferred,
  size_t index, pass_opt_t* opt);

/**
 * Forget the signature that deferred_reify_method_def keeps, after a change of
 * what `this` or a type parameter stands for.
 */
void deferred_reify_changed(deferred_reification_t* deferred);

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
 * Like typearg_meets_constraint, without error frames. Sets `*guard_stopped` as
 * is_subtype_constraint_noting_guard does.
 */
bool typearg_meets_constraint_noting_guard(ast_t* typeparam, ast_t* typearg,
  ast_t* typeparams, ast_t* typeargs, bool* guard_stopped, pass_opt_t* opt);

/**
 * Whether `typeparam` allows each iso^ and trn^ that `typearg` can be. Its
 * constraint doesn't always say so (see typearg_meets_constraint).
 */
bool typeparam_allows_ephemerals(ast_t* typeparam, ast_t* typearg,
  pass_opt_t* opt);

/**
 * Whether each of `typeargs` satisfies the constraint of its type parameter, as
 * for typearg_meets_constraint. Both lists must have the same length. This
 * doesn't check that a type argument is concrete where it has to be.
 */
bool typeargs_meet_constraints(ast_t* typeparams, ast_t* typeargs,
  pass_opt_t* opt);

/**
 * Whether `type` is a union, or an alias for one, in which every member is the
 * same concrete type. A constructable type parameter can take it.
 */
bool is_union_of_one_concrete(ast_t* type, pass_opt_t* opt);

/**
 * The union that `type` is, for comparing it with another one: if this gives
 * the same union for both, both or neither are one concrete type. If all
 * members have the same capability, it doesn't matter which one that is. So
 * each is a tag then. The caller frees the result.
 */
ast_t* one_concrete_members(ast_t* type, pass_opt_t* opt);

/**
 * Whether `typearg` is concrete, or `typeparam` doesn't need it to be. A
 * type parameter needs a concrete type argument if it is constructable
 * (is_constructable), whatever its constraint has been reified to. A union in
 * which every member is the same concrete type also counts then. If it isn't
 * constructable but its constraint admits only concrete types
 * (admits_only_concrete), the type argument has to admit only those too.
 * GUARD_REL_INDETERMINATE if `typeparam` is constructable and ponyc can't tell
 * whether the members of a union are the same type. That answer is the same for
 * every constructable type parameter.
 */
guard_rel_t typearg_concrete_if_required_3val(ast_t* typeparam, ast_t* typearg,
  pass_opt_t* opt);

/**
 * For a `type` that isn't concrete (is_concrete). If it is a type parameter, or
 * an alias or viewpoint that leads to one, adds to the last error what the
 * constraint would have to be and returns true. Otherwise returns false.
 */
bool explain_not_concrete(ast_t* type, pass_opt_t* opt);

typedef enum
{
  TYPEARG_OK,
  TYPEARG_BARE,
  TYPEARG_STRUCT,
  TYPEARG_OUTSIDE_CONSTRAINT,

  // ponyc can't tell whether it's inside the constraint. If typearg_fault
  // returns this or TYPEARG_OUTSIDE_CONSTRAINT, that doesn't say whether the
  // type argument is concrete.
  TYPEARG_UNDECIDED,

  TYPEARG_NOT_CONCRETE,

  // It's inside the constraint, but ponyc can't tell whether it's concrete
  // where it has to be.
  TYPEARG_CONCRETE_UNDECIDED
} typearg_fault_t;

/**
 * Whether the type argument for `typeparam` can be a type of `kind`: a struct
 * or a bare type. This doesn't check the constraint of `typeparam`. It's true
 * for each type parameter of an alias, but what the alias expands to can still
 * have such a type where it can't be. A tuple that has one in it only has to
 * meet the constraint.
 */
bool typeparam_takes(ast_t* typeparam, union_member_t kind);

/**
 * Why `typearg` can't be the type argument for `typeparam`, one of
 * `typeparams`, with the others in `typeargs`. This doesn't look for
 * intersections that no type satisfies; see guard_type_has_unsatisfiable_isect.
 * errorf may be NULL.
 */
typearg_fault_t typearg_fault(ast_t* typeparam, ast_t* typearg,
  ast_t* typeparams, ast_t* typeargs, errorframe_t* errorf, pass_opt_t* opt);

/**
 * Why `typeargs` can't be the type arguments for `typeparams`: the first fault
 * that isn't a missing answer. If ponyc can't tell whether a type argument is
 * inside its constraint, but it isn't concrete where it has to be, that's
 * TYPEARG_NOT_CONCRETE. If only answers are missing, the result is
 * TYPEARG_UNDECIDED, also for TYPEARG_CONCRETE_UNDECIDED. With another fault,
 * the type arguments aren't valid, whatever the missing answer is. This
 * doesn't look for the unsatisfiable intersection that
 * check_constraints rejects. Both lists must have the same length.
 */
typearg_fault_t typeargs_fault(ast_t* typeparams, ast_t* typeargs,
  pass_opt_t* opt);

/**
 * Whether `typeargs` can be the type arguments for `typeparams`.
 *
 * With `report_errors`, the first type argument that isn't valid is reported.
 * A type argument outside its constraint is accepted if `orig` never runs (see
 * guard_never_runs).
 *
 * Without `report_errors`, that isn't accepted.
 *
 * If `orig` isn't NULL, a type argument is also accepted if the constraints of
 * the type parameters around `orig` make it fit (typearg_fits_by_constraints).
 */
bool check_constraints(ast_t* orig, ast_t* typeparams, ast_t* typeargs,
  bool report_errors, pass_opt_t* opt);

/**
 * check_constraints for type arguments at `pos`, without reporting an error.
 * Method lookup uses this at the position of the call, so that it accepts the
 * same type arguments as the check of the call. But code that never runs
 * doesn't change which method it finds. `pos` can be NULL.
 */
bool typeargs_fit_at(ast_t* pos, ast_t* typeparams, ast_t* typeargs,
  pass_opt_t* opt);

/**
 * Returns NULL if `typearg` can be the type argument of Pointer at `pos`. If it
 * can't, because a part of it can be an iso^ or a trn^, returns the ones that
 * the part can be, as text for an error. Code that never runs accepts any type
 * (see guard_never_runs).
 *
 * If `typearg` is the type of a field, `origin` is the type of the object that
 * the program starts from to read it. Otherwise, it's NULL. A type parameter in
 * `origin` can be the reason that the code never runs, even if `typearg`
 * doesn't name it.
 */
const char* pointer_disallowed_caps(ast_t* typearg, ast_t* origin, ast_t* pos,
  pass_opt_t* opt);

/**
 * Check a nominal type's type arguments against its definition's
 * constraints, after filling in default type arguments. Reports errors.
 * Pointer and Array accept any type argument that can't be an iso^ or a trn^.
 * NullablePointer's type argument must be a struct, or a type parameter of an
 * alias.
 *
 * This also checks the types in a lambda type. It does nothing in the interface
 * of one (see is_generic_lambda_type_def).
 */
bool check_nominal_constraints(pass_opt_t* opt, ast_t* ast);

/**
 * Whether the types in the nominal type `type` are checked at `type`, because
 * it's a lambda type with type parameters. False for what the compiler wrote or
 * copied, except in the class of a literal: a capture can only use what the
 * literal's own type parameters say. A type in a lambda type is checked with
 * the lambda type, one in an inherited method is checked in the trait, and what
 * an alias stands for is checked at the reference to the alias.
 */
bool lambda_type_checked_here(ast_t* type, pass_opt_t* opt);

/**
 * The same for the lambda types in `type`, which is a nominal type or a
 * reference to an alias.
 */
bool lambda_types_checked_here(ast_t* type, pass_opt_t* opt);

/**
 * Check a type alias reference's type arguments against the alias's
 * constraints, after filling in default type arguments. Reports errors. Does
 * nothing in the interface of a lambda type (see is_generic_lambda_type_def).
 */
bool check_alias_ref_constraints(pass_opt_t* opt, ast_t* ast);

/**
 * Refresh default start capabilities on narrowed TK_TYPEPARAMREF nodes inside
 * a reified AST whose copied narrowing constraints changed under substitution.
 * Preserves explicit written capabilities, pending capability sets, and
 * capability series beyond ephemeral-only (`!` / `^`) modifiers.
 */
void reify_refresh_narrowed_typeparam_caps(ast_t* ast);

PONY_EXTERN_C_END

#endif
