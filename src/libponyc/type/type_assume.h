#ifndef TYPE_ASSUME_H
#define TYPE_ASSUME_H

#include <platform.h>
#include "../ast/ast.h"

PONY_EXTERN_C_BEGIN

/**
 * The number of structures that type_assume_drifts takes for a check that
 * doesn't end. The other limits are in type_assume.c.
 */
#define TYPE_ASSUME_SAME_DEF_LIMIT 4

/**
 * Operation key for the shared assume stack.
 *
 * Each operation that needs co-inductive cycle protection gets its own key.
 * Pushing an assumption under key X is invisible to checks under any other
 * key.
 */
typedef enum
{
  TYPE_ASSUME_SUBTYPE,
  TYPE_ASSUME_VIEWPOINT,

  // Sentinel: number of real keys. Not a valid op. The per-op stack
  // array is sized by this value.
  //
  // Add a key only for an op that can re-enter on recursive type
  // structure that PASS_TYPEALIAS_RECURSION (pass/typealias_recursion.c)
  // does not already bound. The legality pass rejects every alias shape
  // whose recursive arm sits outside a TK_NOMINAL typearg, so an op
  // that only decomposes unions, intersections, tuples, arrows, and
  // typealiasref unfolds cannot reach a cycle on legal Pony — adding a
  // key for one would be defense against unreachable code. Add new
  // keys before this line.
  TYPE_ASSUME_OP_COUNT
} type_assume_op_t;

/**
 * Cycle base-case soundness survey
 *
 * Every consumer of this API picks a value to return when a cycle is
 * detected. The choice has to be consistent: if we assume the result
 * for the cycle pair is X and the recursive computation produces a
 * result consistent with X under that assumption at every recurrence
 * point, then by co-induction the actual result is X.
 *
 * The set of cycle checks is exhaustive because PASS_TYPEALIAS_RECURSION
 * (pass/typealias_recursion.c) bounds every other recursive type-
 * structural op the compiler runs: it rejects alias shapes whose
 * recursive arm doesn't thread through a TK_NOMINAL typearg, and the
 * remaining ops decompose only non-nominal structure that bottoms out
 * after one unfold. Earlier rounds wrapped twelve other ops here as
 * defense in depth; once the legality pass was strengthened those
 * wrappers became unreachable and were removed.
 *
 * - **is_x_sub_x (subtype.c)** returns 'true', or, for an assumption
 *   about a nominal type's structure alone, the query's capability
 *   comparison. Subtype is a greatest fixed point: assuming A <: B and
 *   showing all per-rule subgoals hold under that assumption gives A <: B
 *   by co-induction. That holds only for a query the assumption answers,
 *   so is_x_sub_x tags each assumption with its check's context. It also
 *   keeps the pairs it proves, and those it refutes, for the rest of a
 *   top-level check (type_assume_leave_proven, type_assume_leave_refuted).
 *   Carries a divergence guard (type_assume_drifts) for drifting
 *   same-def chains on recursive generic interfaces, and on intersections
 *   checked against an interface (ponylang/ponyc#1216). If a future op
 *   is found to exhibit drifting same-def recursion, add an analogous
 *   guard at its entry point using type_assume_drifts.
 *
 * - **viewpoint_type (viewpoint.c)** returns ast_dup(r_type).
 *   Viewpoint adaptation of a self-referent value propagates the rhs
 *   identity at the recurrence point.
 */

/**
 * Note on the shared API with only two consumers
 *
 * The shared op-keyed mechanism may look heavy for two consumers.
 * It stays shared because type_assume_same — the structural pair
 * comparator in type_assume.c, subtle equality logic
 * tuned to avoid re-entering the subtype machinery on every typearg
 * — is too critical to duplicate. Silent drift between two copies of
 * that matcher would be very hard to catch and very bad if it
 * happened.
 */

/**
 * Note on codegen/genname.c and reach/type_identity.c
 *
 * Both have their own protection against recursive aliases, because they
 * solve different problems from this API:
 *
 *   - This API tracks type pairs '(op, a, b)' by structural identity,
 *     returns a bool/sentinel to the caller on cycle, and can tell it
 *     that a chain of pairs has gone on for too long.
 *
 *   - genname.c makes a string from one type. It tracks the aliases that
 *     it's unfolding by their written names, type arguments included. On
 *     a cycle it writes a reference to the alias and continues. It also
 *     limits how many aliases a name unfolds, because nested aliases can
 *     make a name grow exponentially.
 *
 *   - type_identity.c keeps the result for each pair of types it compares,
 *     and uses it for the rest of the program. A result that rests on an
 *     assumption about another pair has to be dropped if that assumption
 *     turns out to be wrong.
 */

/**
 * Note on type/typealias.c
 *
 * typealias_unfold keeps its own thread-local index of the alias
 * references that unfolds in progress have reached, keyed by alias
 * definition. It finds a cycle in one unfold's chain, and it tells
 * same_member (reify.c) that a union member's unfold is in progress, so
 * the member is compared as written. An alias chain can have tens of
 * thousands of links, and this API scans the whole stack on each entry,
 * which made unfolding such a chain quadratic. Keying by definition makes
 * each lookup proportional to the links that share a definition.
 */

/**
 * Note on type/overlap.c
 *
 * could_overlap keeps its own stack of the relation steps in progress rather
 * than using this API, because its types hold type parameters that its
 * substitution resolves as the query goes, and its remembered results depend
 * on which steps are in progress.
 */

/**
 * Cycle-protection entry for a recursive type-structural operation.
 *
 * Use at every recursive entry point of the operation:
 *
 *     if(!type_assume_enter(op, a, b))
 *       return <co-inductive base case>;
 *     ... compute the recursive answer ...
 *     type_assume_leave(op);
 *
 * Returns false when the assumption '(a, b)' is already on the stack
 * for this operation — the caller has reached a cycle and must return
 * the operation's base case. Returning a base case that is consistent
 * at every recurrence point yields the answer by co-induction. The
 * cycle path has nothing to leave; calling type_assume_leave on the
 * false branch would underflow the stack and asserts.
 *
 * Returns true after pushing '(a, b)' onto the stack. The caller must
 * pair a true return with exactly one type_assume_leave for the same
 * op.
 *
 * 'a' is any type AST node. 'b' is either another type AST node
 * (pairwise operations) or NULL (single-argument operations). The
 * stack stores both as raw pointers; the caller MUST keep both AST
 * trees alive until the matching type_assume_leave returns. Every
 * existing consumer satisfies this automatically because the inputs
 * are caller's own arguments or local references that stay scoped
 * through the recursive call.
 *
 * Two assumptions match when type_assume_same with capabilities holds for
 * both sides, with aligned NULL slots. Semantic equivalence (is_eqtype) is
 * intentionally not used; see type_assume_same.
 *
 * Performance note. is_x_sub_x in subtype.c gates enter on a guard
 * predicate (TK_TYPEALIASREF or both-TK_NOMINAL operands, or an
 * intersection against an interface) and only pays for the stack walk and
 * push on shapes that can actually form cycles. viewpoint_type in
 * viewpoint.c calls enter on every invocation — adding a predicate is
 * straightforward but the perf win has not been measured to be material at
 * typecheck scale.
 */
bool type_assume_enter(type_assume_op_t op, ast_t* a, ast_t* b);

/**
 * Whether a stored assumption '(stored_a, stored_b)', made under the same
 * tag, also answers the query '(query_a, query_b)' though the two differ.
 * The caller that owns the operation's rule supplies it. It's called only
 * for pairwise queries, and only when the query and the entry aren't the
 * same types. It isn't called for most pairs that differ in more than
 * capabilities and type parameters, but it has to compare the types itself.
 */
typedef bool (*type_assume_implies_t)(ast_t* query_a, ast_t* query_b,
  ast_t* stored_a, ast_t* stored_b, int tag);

/**
 * Enter that takes the context of the query and reports what it matched.
 *
 * A stored entry matches only a query with the same 'tag', the context the
 * operation's answer depends on beyond its two types, such as is_x_sub_x's
 * check kind. It matches when both sides are the same type
 * (type_assume_same with capabilities), or when 'implies' is non-NULL and
 * says the stored assumption answers the query.
 *
 * Returns:
 *   - -1 after pushing '(a, b)'; the caller continues the recursive
 *     computation and pairs it with type_assume_leave,
 *     type_assume_leave_proven or type_assume_leave_refuted;
 *   - the index (>= 0) of a matching entry on the stack: the caller is on a
 *     cycle and returns the operation's base case without leaving;
 *   - TYPE_ASSUME_PROVEN when a proven pair whose proof rests on index >=
 *     'min_proven_rests_on' matches, setting '*rests_on', if 'rests_on' isn't
 *     NULL, to what that pair's proof rested on; the caller returns the base
 *     case without leaving;
 *   - TYPE_ASSUME_REFUTED when 'use_refuted' is set and a refuted pair
 *     recorded with 'refute_tag' is the same pair (no 'implies'); the caller
 *     returns the failure without leaving.
 *
 * type_assume_enter is this with tag 0, no 'implies', no refuted pairs,
 * 'min_proven_rests_on' 0 and no 'rests_on'.
 * Same lifetime contract as type_assume_enter.
 */
int type_assume_enter_tagged(type_assume_op_t op, ast_t* a, ast_t* b,
  int tag, type_assume_implies_t implies, bool use_refuted, int refute_tag,
  size_t min_proven_rests_on, int* rests_on);

/**
 * Whether an active assumption at stack index < floor matches '(a, b)',
 * regardless of the stored entry's tag. Used at non-monotone check boundaries.
 */
bool type_assume_hits_below_floor(type_assume_op_t op, ast_t* a, ast_t* b,
  size_t floor, type_assume_implies_t implies);

/**
 * Whether any active assumption at stack index < floor has the same
 * definitions as '(a, b)' with differing structure (drifting cycle crossing
 * a non-monotone boundary).
 */
bool type_assume_drift_crosses_floor(type_assume_op_t op, ast_t* a, ast_t* b,
  size_t floor);

typedef struct type_assume_saved_t
{
  void* assume_entries;
  size_t assume_len;
  size_t assume_cap;
  void* proven_entries;
  size_t proven_len;
  size_t proven_cap;
  void* refuted_entries;
  size_t refuted_len;
  size_t refuted_cap;
  size_t extra_checks;
  size_t guard_searches;
} type_assume_saved_t;

/**
 * Save and clear the assumption, proven, and refuted stacks for `op`, and
 * type_assume_drifts's counts, so an isolated top-level check can run without
 * reading the caller's assumptions.
 */
type_assume_saved_t type_assume_swap_state(type_assume_op_t op);

/**
 * Free any buffers allocated during the isolated check for `op` and restore
 * the stacks returned by type_assume_swap_state.
 */
void type_assume_restore_state(type_assume_op_t op, type_assume_saved_t saved);

/**
 * What type_assume_enter_tagged returns, without pushing, when a pair proven
 * earlier in the current check answers the query (see
 * type_assume_leave_proven).
 */
#define TYPE_ASSUME_PROVEN (-2)

/**
 * What type_assume_enter_tagged returns, without pushing, when a pair refuted
 * earlier in the current check is the query (see type_assume_leave_refuted).
 */
#define TYPE_ASSUME_REFUTED (-3)

/**
 * Pop the most recent assumption, which the caller has refuted, and keep a
 * copy of it as a refuted pair under 'refute_tag'. A check that fails while
 * it assumes the pairs in progress hold also fails without those
 * assumptions, so a refuted pair stays refuted for the rest of the top-level
 * check, whatever happens to the checks it was made in. That holds only when
 * the answer depends on nothing but the pair and 'refute_tag', which must
 * then hold all the context the answer depends on, even where the
 * assumption's tag leaves some out. A failure that is only a
 * conservative answer, such as a bound on the recursion, needs a 'refute_tag'
 * of its own, which only a caller that treats it as one looks up.
 */
void type_assume_leave_refuted(type_assume_op_t op, int refute_tag);

/**
 * Whether type_assume_leave_refuted recorded '(a, b)' under 'refute_tag'
 * earlier in the current check. This doesn't use 'implies'.
 */
bool type_assume_refuted(type_assume_op_t op, ast_t* a, ast_t* b,
  int refute_tag);

/**
 * Count a pair that a search for a guard's answer looked at (guard_refute in
 * guard.c). See type_assume_drifts.
 */
void type_assume_count_guard_search(type_assume_op_t op);

/**
 * Discard the proven and refuted pairs for op, and start type_assume_drifts's
 * counts again, when a top-level check starts or ends.
 */
void type_assume_check_reset(type_assume_op_t op);

/**
 * Pop the most recent assumption, which the caller has proven, and keep a
 * copy of it as a proven pair, with 'rests_on', the caller's record of the
 * assumptions the proof rested on (for is_x_sub_x, the shallowest stack
 * index of a check still in progress that a cycle in it reached, or INT_MAX
 * when it rests on none). Later queries that it
 * answers get TYPE_ASSUME_PROVEN from type_assume_enter_tagged instead of
 * being checked again. A pair stays proven only while every check that was
 * in progress when it was proven either is still in progress or has
 * succeeded: a caller whose check fails rolls back to the mark it took when
 * it started (type_assume_proven_mark, type_assume_proven_rollback). The
 * caller discards them with type_assume_check_reset when a top-level check
 * starts or ends.
 */
void type_assume_leave_proven(type_assume_op_t op, int rests_on);

/**
 * The number of proven pairs for op, to roll back to.
 */
size_t type_assume_proven_mark(type_assume_op_t op);

/**
 * Discard the proven pairs for op past 'mark'.
 */
void type_assume_proven_rollback(type_assume_op_t op, size_t mark);

/**
 * For a check at stack index 'depth' that has succeeded, with proven pairs
 * from 'mark' on proven inside it: a pair that rested on that check or on a
 * check inside it now rests on 'rests_on', what the check itself rested on,
 * since those checks are no longer on the stack.
 */
void type_assume_proven_settle(type_assume_op_t op, size_t mark, int depth,
  int rests_on);

/**
 * Whether 'a' and 'b' are the same type, compared structurally: node kinds,
 * definition pointers, type arguments and children (a union's or an
 * intersection's members in any order), and, with 'caps', each
 * type reference's capability and ephemerality as the subtype cache
 * compares them. Without 'caps', capabilities are ignored but a type
 * parameter's recorded capability changes still count. NULL matches only
 * NULL.
 */
bool type_assume_same(ast_t* a, ast_t* b, bool caps);

typedef uint64_t (type_assume_hash_ref_t)(ast_t* ref, void* arg);

/**
 * A hash of a type without its capabilities. It is the same for two types that
 * type_assume_same finds the same, with or without 'caps'. 'hash_ref' gives the
 * hash of a type parameter reference. If it is NULL, that is the type parameter
 * that the reference names.
 */
uint64_t type_assume_hash(ast_t* type, type_assume_hash_ref_t* hash_ref,
  void* arg);

/**
 * Pop the most recent assumption from op's stack. Pairs with a true
 * return from type_assume_enter or a -1 return from
 * type_assume_enter_tagged, as type_assume_leave_proven and
 * type_assume_leave_refuted also do; calling
 * on a cycle-hit path underflows the per-op stack and asserts. The op kind
 * passed here must match the op the caller passed to enter.
 */
void type_assume_leave(type_assume_op_t op);

/**
 * Current depth of op's assumption stack on the calling thread.
 *
 * Returns the number of pushed assumptions for op (the index where
 * the next push would land). Used by is_x_sub_x to decide whether
 * it is at the top-level boundary (depth == 0) and to classify
 * cycle-hit indices relative to its own pushed entry.
 */
size_t type_assume_depth(type_assume_op_t op);

/**
 * The pair that op's outermost check in progress is about. False if there is no
 * check in progress.
 */
bool type_assume_outermost(type_assume_op_t op, ast_t** a, ast_t** b);

/**
 * Whether the outermost subtype check in progress names `typeparam`, a type
 * parameter's typeparam_root, also through the constraint of another one. Then
 * `typeparam` is in scope where that check was made, and stands for one type
 * during the whole check. The others are from the methods that the check
 * compares, and a copy of one can stand for another type.
 */
bool type_assume_in_scope(ast_t* typeparam);

/**
 * Whether to stop at the pairwise query '(a, b)' because op's stack holds too
 * many structures that have the same definitions as 'a' and 'b' but differ
 * from both '(a, b)' and '(b, a)' in more than capabilities. Entries that
 * differ from each other only in capabilities, tag, the order of the pair, or
 * the order of a union's or an intersection's members, count once. 'b' must be
 * a type reference with a definition, and 'a' either one or an intersection;
 * all intersections count as having the same definitions.
 *
 * TYPE_ASSUME_SAME_DEF_LIMIT of them are too many. Structures that differ only
 * in which copies of the same type parameters they name count as one for that.
 * The check of a recursive method makes a copy at each step, and such a chain
 * can end on its own, so it can go further: up to a fixed number of structures,
 * and until the top-level check has made a fixed number of checks past the
 * limit, or its guard searches have looked at a fixed number of pairs. So the
 * answer depends on the checks before it. A type parameter that the outermost
 * check names (type_assume_in_scope) is not the same as a copy of it.
 *
 * `larger` is for the second check of is_x_sub_x (subtype.c). It has higher
 * limits, and it stops at a type that gets much larger than the first one
 * instead of at TYPE_ASSUME_SAME_DEF_LIMIT. Guard searches don't count there.
 *
 * Recursive generic interfaces (ponylang/ponyc#1216) produce subtype
 * queries where each level shares the same definition pair but has
 * strictly larger type arguments, so no stored entry ever matches. An ancestor
 * that differs only in capabilities, or is the query reversed, isn't counted:
 * there are finitely many of those for one query, so a chain through them ends.
 *
 * The walk is quadratic in the number of stack entries with the query's
 * definitions. Callers that pay this on every call should gate it on a
 * cheap predicate (the recurrence-prone shapes).
 */
bool type_assume_drifts(type_assume_op_t op, ast_t* a, ast_t* b, bool larger);

PONY_EXTERN_C_END

#endif
