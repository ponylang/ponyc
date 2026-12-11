#ifndef TYPE_ASSUME_H
#define TYPE_ASSUME_H

#include <platform.h>
#include "../ast/ast.h"

PONY_EXTERN_C_BEGIN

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
 * The set is exhaustive because PASS_TYPEALIAS_RECURSION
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
 *   keeps the pairs it proves for the rest of a top-level check
 *   (type_assume_leave_proven). Carries a divergence guard
 *   (SAME_DEF_LIMIT in subtype.c) for drifting same-def chains on
 *   recursive generic interfaces (ponylang/ponyc#1216). If a future op
 *   is found to exhibit drifting same-def recursion, add an analogous
 *   guard at its entry point using type_assume_drift_count.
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
 * Note on codegen/genname.c
 *
 * genname.c has its own thread-local cycle-protection mechanism for
 * type_append rather than using this API. Not an oversight — the two
 * solve different problems:
 *
 *   - This API tracks type pairs '(op, a, b)' by structural identity,
 *     returns a bool/sentinel to the caller on cycle, and has no
 *     depth bound.
 *
 *   - genname tracks alias defs by pointer (it only needs "have I
 *     started naming this def?"), and on cycle emits a placeholder
 *     name string mid-walk and continues. It also caps depth at a
 *     soft limit as a defensive guard against pathological non-cyclic
 *     alias chains, since codegen is producing a string and gracefully
 *     truncating is preferable to looping.
 *
 * Forcing genname through this API would pay for structural identity
 * it doesn't need, lose the depth cap, and reshape "emit placeholder
 * mid-string" into the bool/sentinel return shape. Leave it local.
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
 * predicate (TK_TYPEALIASREF or both-TK_NOMINAL operands) and only
 * pays for the stack walk and push on shapes that can actually form
 * cycles. viewpoint_type in viewpoint.c calls enter on every
 * invocation — adding a predicate is straightforward but the perf
 * win has not been measured to be material at typecheck scale.
 */
bool type_assume_enter(type_assume_op_t op, ast_t* a, ast_t* b);

/**
 * Whether a stored assumption '(stored_a, stored_b)', made under the same
 * tag, also answers the query '(query_a, query_b)' though the two differ.
 * The caller that owns the operation's rule supplies it. It's called only
 * for pairwise queries, and only when the query and the entry aren't the
 * same types.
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
 *     computation and pairs it with type_assume_leave or
 *     type_assume_leave_proven;
 *   - the index (>= 0) of a matching entry on the stack: the caller is on a
 *     cycle and returns the operation's base case without leaving;
 *   - TYPE_ASSUME_PROVEN when a proven pair matches, setting '*rests_on', if
 *     'rests_on' isn't NULL, to what that pair's proof rested on; the caller
 *     returns the base case without leaving.
 *
 * type_assume_enter is this with tag 0, no 'implies' and no 'rests_on'.
 * Same lifetime contract as type_assume_enter.
 */
int type_assume_enter_tagged(type_assume_op_t op, ast_t* a, ast_t* b,
  int tag, type_assume_implies_t implies, int* rests_on);

/**
 * What type_assume_enter_tagged returns, without pushing, when a pair proven
 * earlier in the current check answers the query (see
 * type_assume_leave_proven).
 */
#define TYPE_ASSUME_PROVEN (-2)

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
 * caller rolls back to 0 when a new top-level check starts.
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
 * definition pointers, type arguments and children, and, with 'caps', each
 * type reference's capability and ephemerality as the subtype cache
 * compares them. Without 'caps', capabilities are ignored but a type
 * parameter's recorded capability changes still count. NULL matches only
 * NULL.
 */
bool type_assume_same(ast_t* a, ast_t* b, bool caps);

/**
 * Pop the most recent assumption from op's stack. Pairs with a true
 * return from type_assume_enter or a -1 return from
 * type_assume_enter_tagged, as type_assume_leave_proven also does; calling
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
 * Count the structures on op's stack, for the pairwise query '(a, b)', that
 * have the same definitions as 'a' and 'b' but differ from them in more than
 * capabilities. Entries that differ from each other only in capabilities or
 * tag count once. 'a' and 'b' must be type references with definitions.
 *
 * Used by is_x_sub_x in subtype.c to detect "drifting same-def" recursion
 * chains. Recursive generic interfaces (ponylang/ponyc#1216) produce subtype
 * queries where each level shares the same definition pair but has
 * strictly larger type arguments, so no stored entry ever matches. Counting
 * those ancestors lets the consumer bound such chains with an empirical
 * threshold. An ancestor that differs only in capabilities isn't counted:
 * there are finitely many of those for one query, so a chain through them
 * ends.
 *
 * The walk is quadratic in the number of stack entries with the query's
 * definitions. Callers that pay this on every call should gate it on a
 * cheap predicate (the recurrence-prone shapes).
 */
size_t type_assume_drift_count(type_assume_op_t op, ast_t* a, ast_t* b);

PONY_EXTERN_C_END

#endif
