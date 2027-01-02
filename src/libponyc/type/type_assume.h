#ifndef TYPE_ASSUME_H
#define TYPE_ASSUME_H

#include <platform.h>
#include <stdint.h>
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
 * The set of cycle checks is exhaustive because PASS_TYPEALIAS_RECURSION
 * (pass/typealias_recursion.c) bounds every other recursive type-
 * structural op the compiler runs: it rejects alias shapes whose
 * recursive arm doesn't thread through a TK_NOMINAL typearg, and the
 * remaining ops decompose only non-nominal structure that bottoms out
 * after one unfold. Earlier rounds wrapped twelve other ops here as
 * defense in depth; once the legality pass was strengthened those
 * wrappers became unreachable and were removed.
 *
 * - **is_part_sub_part (subtype.c)** returns 'true', or, for an assumption
 *   about a nominal type's structure alone, the query's capability
 *   comparison. Subtype is a greatest fixed point: assuming A <: B and
 *   showing all per-rule subgoals hold under that assumption gives A <: B
 *   by co-induction. That holds only for a query the assumption answers,
 *   so is_part_sub_part tags each assumption with its check's context. It also
 *   keeps the pairs it proves, and those it refutes, for the rest of a
 *   top-level check (type_assume_leave_proven, type_assume_leave_refuted).
 *   Carries a divergence guard (SUBTYPE_GROWTH_LIMIT in subtype.h) for chains
 *   whose types keep growing on recursive generic interfaces, and on
 *   intersections checked against an interface (ponylang/ponyc#1216). If a
 *   future op is found to exhibit such chains, add an analogous guard at its
 *   entry point using type_assume_growth.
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
 *     returns a bool/sentinel to the caller on cycle, and has no
 *     depth bound.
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
 * trees alive and unchanged until the matching type_assume_leave returns. An
 * entry keeps hashes of both, so a change to a tree can make a lookup miss it.
 *
 * Two assumptions match when type_assume_same with capabilities holds for
 * both sides, with aligned NULL slots. Semantic equivalence (is_eqtype) is
 * intentionally not used; see type_assume_same.
 *
 * Performance note. is_part_sub_part in subtype.c gates enter on a guard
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
 * same types. It can rely only on the tag being the same, so it has to compare
 * everything else that its answer depends on. It can accept an entry only if
 * the query differs from it in nothing but the capabilities of the two types
 * themselves and which type parameters of the same method they name. A lookup
 * can skip an entry that differs in another way.
 */
typedef bool (*type_assume_implies_t)(ast_t* query_a, ast_t* query_b,
  ast_t* stored_a, ast_t* stored_b, int tag);

/**
 * Enter that takes the context of the query and reports what it matched.
 *
 * A stored entry matches only a query with the same 'tag', the context the
 * operation's answer depends on beyond its two types, such as the check kind
 * of is_part_sub_part. It matches when both sides are the same type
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
 * regardless of the stored entry's tag.
 */
bool type_assume_hits_below_floor(type_assume_op_t op, ast_t* a, ast_t* b,
  size_t floor, type_assume_implies_t implies);

/**
 * Whether any active assumption at stack index < floor has the same
 * definitions as '(a, b)' with differing structure (a chain that crosses a
 * non-monotone boundary).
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
} type_assume_saved_t;

/**
 * Save and clear the assumption, proven, and refuted stacks for `op` so an
 * isolated top-level check can run without reading the caller's assumptions.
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
 * As type_assume_leave_refuted, but the pair stays the most recent assumption.
 */
void type_assume_note_refuted(type_assume_op_t op, int refute_tag);

/**
 * Leave the most recent assumption out of what type_assume_growth counts for
 * later pairs. This is for a pair that isn't a step of its own, such as the
 * pair before it, written in another way.
 */
void type_assume_dont_count(type_assume_op_t op);

/**
 * Whether type_assume_leave_refuted or type_assume_note_refuted recorded
 * '(a, b)' under 'refute_tag' earlier in the current check. This doesn't use
 * 'implies'.
 */
bool type_assume_refuted(type_assume_op_t op, ast_t* a, ast_t* b,
  int refute_tag);

/**
 * Discard the proven and refuted pairs for op, when a top-level check starts
 * or ends.
 */
void type_assume_check_reset(type_assume_op_t op);

/**
 * Pop the most recent assumption, which the caller has proven, and keep a
 * copy of it as a proven pair, with 'rests_on', the caller's record of the
 * assumptions the proof rested on (for is_part_sub_part, the shallowest stack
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
 * type reference's capability, ephemerality, and constructability flags
 * (AST_FLAG_NOT_CONSTRUCTABLE, AST_FLAG_WRITTEN_AS_UNION on type nodes, and
 * AST_FLAG_DEFAULT_TYPEARG on TK_TYPEALIASREF type arguments) as the subtype
 * cache compares them. Without 'caps', capabilities and constructability flags
 * are ignored but a type parameter's recorded capability changes still count.
 * NULL matches only NULL.
 */
bool type_assume_same(ast_t* a, ast_t* b, bool caps);

/**
 * The number of nodes in 'type' that type_assume_same compares with 'caps'.
 * Each recorded capability change counts as a node.
 */
size_t type_assume_size(ast_t* type);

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
 * A hash of a type with its capabilities. It is the same for two types that
 * type_assume_same finds the same with 'caps'.
 */
uint64_t type_assume_hash_caps(ast_t* type);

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
 * the next push would land). Used by is_part_sub_part to decide whether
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
 * The pair at index `idx` on op's assumption stack (0 is the outermost check
 * in progress, up to type_assume_depth(op) - 1). False if `idx` is out of
 * range.
 */
bool type_assume_at(type_assume_op_t op, size_t idx, ast_t** a, ast_t** b);

/**
 * Whether the outermost subtype check in progress names `typeparam`, a type
 * parameter's typeparam_root, also through the constraint of another one. Then
 * `typeparam` is in scope where that check was made, and stands for one type
 * during the whole check. The others are from the methods that the check
 * compares, and a copy of one can stand for another type.
 */
bool type_assume_in_scope(ast_t* typeparam);

/**
 * How many times the types of the newest pair on op's stack have grown.
 *
 * This is the length of the longest run of earlier pairs, with the same
 * definitions as the newest one, where each pair has all of the parts of the
 * one before it and is larger than every earlier pair. All type parameters
 * count as the same part. A program has finitely many definitions, so apart
 * from the names of type parameters, it has finitely many types of each size.
 * If the types of a chain have no largest size, the chain has a run of any
 * length. If they do, a chain can still go on when each step introduces new
 * type parameters. This doesn't count that, so the caller needs a limit.
 *
 * Type arguments that only change places give no run. The levels of a recursive
 * type alias don't give one either, because the types also have to be larger
 * than the bodies of the aliases that the first pair names. So a chain of those
 * can go on until a pair repeats.
 *
 * The result builds on what earlier calls stored for the pairs below. So call
 * this once for each pair that stays on the stack, or type_assume_dont_count
 * for a pair that must not count.
 *
 * `*different` is set to the number of earlier pairs with the same definitions
 * that differ from the newest one in more than capabilities and the order of
 * the pair.
 *
 * The bounds of a type parameter that a method copy introduced, or that a guard
 * narrowed, count as parts of a type that names it.
 *
 * `*size` is set to the number of parts of the newest pair's types, and
 * `*nesting` to how many parts are inside each other at most. Both are 0 if
 * `*different` is 0.
 *
 * The newest pair's second type must be a type reference with a definition, and
 * the first one either that or an intersection. All intersections count as
 * having the same definitions.
 */
size_t type_assume_growth(type_assume_op_t op, size_t* different,
  size_t* size, size_t* nesting);

/**
 * How many type parameters narrowed by a guard `a` and `b` name, or lead to
 * through the bounds of others, beyond one for each type parameter that they
 * name.
 */
size_t type_assume_extra_narrowed(ast_t* a, ast_t* b);

PONY_EXTERN_C_END

#endif
