#ifndef SUBTYPE_CACHE_H
#define SUBTYPE_CACHE_H

#include <platform.h>
#include <stdbool.h>
#include <stdint.h>
#include "../ast/ast.h"

PONY_EXTERN_C_BEGIN

/**
 * Intra-call memoization for is_x_sub_x.
 *
 * The exponential cost in is_x_sub_x is call count: along
 * is_eq_typeargs's bidirectional fork, the same
 * (sub, super, mode) triple is computed many times. This cache
 * collapses repeated work to a single computation per distinct triple
 * within one top-level subtype call.
 *
 * Lifetime is per top-level call. The cache is cleared when a run of a check
 * starts, and at every is_part_sub_part entry where
 * assume_stacks[SUBTYPE].len == 0 (see subtype_cache_clear), except in a
 * check with many parts (CACHE_AFTER_PARTS in subtype.c). subtype_kept_start is
 * about answers that are kept for longer.
 *
 * Hit rate on typical code is low (~1-5% measured across stdlib,
 * subtype-heavy synthetics, and mutually-recursive type alias
 * networks). That is by design: the cache exists to bound the worst
 * case, not to speed up the common case. A low hit rate means the
 * workload didn't trigger the pathological pattern; the cache is
 * still there to keep that pattern bounded if it does.
 *
 * State is per-thread; all functions in this module read and write a
 * single thread-local cache plus a thread-local accumulator
 * (subtype_min_match_idx, see below). Callers do not pass any handle.
 */

/**
 * Cache validity flag for an entry.
 *
 * CACHE_UNCONDITIONAL  — the cached result is valid for the full
 *   lifetime of the cache. Recorded when the descent that produced
 *   the result either had no cycle hits, or had cycle hits only on
 *   its own pushed assumption or descendants thereof.
 *
 * CACHE_DEPENDS_ON_TOP_LEVEL — the cached result is only valid while
 *   the depth-0 stack entry that was on the assumption stack at
 *   insert time is still on the stack. A cache that can have such an
 *   entry has to be cleared at each is_part_sub_part entry where
 *   my_depth == 0 (see the cache-clear call near the top of that
 *   function in subtype.c). That ensures any consultation happens under
 *   the same depth-0 entry that was active at insert time; the caller-side
 *   stack.len > 0 gate is documented on subtype_cache_lookup. The
 *   full soundness argument lives at the cache-clear call site.
 */
typedef enum
{
  CACHE_UNCONDITIONAL,
  CACHE_DEPENDS_ON_TOP_LEVEL
} subtype_cache_kind_t;

/**
 * Lookup result. Tag-as-enum, not sentinel-as-int, so the two valid
 * states are the only representable ones.
 */
typedef struct
{
  bool result;
  // Whether closed-query sound refutation was active when computed.
  bool sound;
  subtype_cache_kind_t kind;
} subtype_cache_value_t;

/**
 * Drop every entry in the cache and reset all heap-spilled
 * fingerprint storage. O(cache_size). Safe to call repeatedly.
 *
 * Soundness anchor for CACHE_DEPENDS_ON_TOP_LEVEL: must be called at
 * every is_part_sub_part entry where my_depth == 0, if the cache can
 * have such an entry. Without this, a conditional entry produced under
 * one depth-0 assumption could be consulted under a different depth-0
 * assumption, leading to a wrong answer.
 */
void subtype_cache_clear(void);

/**
 * Saved intra-call cache state returned by subtype_cache_swap and restored by
 * subtype_cache_restore.
 */
typedef struct subtype_cache_saved_t
{
  void* map;
  int min_match_idx;
  bool subtree_poisoned;
} subtype_cache_saved_t;

/**
 * Save the active intra-call cache and start an empty one for an isolated
 * nested subtype check, without discarding the caller's memoized entries.
 */
subtype_cache_saved_t subtype_cache_swap(void);

/**
 * Discard the isolated nested cache and restore the cache saved by
 * subtype_cache_swap.
 */
void subtype_cache_restore(subtype_cache_saved_t saved);

/**
 * Look up a cached result for (sub, super, mode).
 *
 * Returns true on hit, with the cached value written to *out. Returns
 * false on miss; *out is unmodified.
 *
 * The caller is responsible for the conditional-entry validity check:
 * a hit with kind == CACHE_DEPENDS_ON_TOP_LEVEL is only valid when
 * the SUBTYPE assumption stack is non-empty at lookup time. The
 * caller checks this explicitly because it has the assumption-stack
 * depth on hand at the call site (see is_part_sub_part).
 *
 * 'mode' is an opaque caller-defined uint8_t included in the cache
 * key so the cache module stays decoupled from subtype.c's internal
 * types.
 */
bool subtype_cache_lookup(ast_t* sub, ast_t* super, uint8_t mode,
  subtype_cache_value_t* out);

/**
 * Insert a result into the cache for (sub, super, mode), replacing any prior
 * entry except that a non-sound false insert preserves a prior sound false
 * entry of the same kind. `sound` records whether closed-query sound
 * refutation was active.
 *
 * Calling pattern:
 *
 *   - kind == CACHE_UNCONDITIONAL when the producing descent's
 *     min_match_idx was INT_MAX or >= my_depth.
 *   - kind == CACHE_DEPENDS_ON_TOP_LEVEL when the producing descent's
 *     min_match_idx was 0.
 *   - Other min_match_idx values: do not insert (the entry would
 *     depend on an intermediate assumption that has no clean
 *     invalidation rule).
 */
void subtype_cache_insert(ast_t* sub, ast_t* super, uint8_t mode,
  bool result, bool sound, subtype_cache_kind_t kind);

/**
 * The answer of a top-level subtype check. When `ok` is false, `expansive`,
 * `other`, and `refutation` distinguish expansive stops, search/unshown stops,
 * and pure sound-refutation stops; if none is true, the answer is a definite
 * "no". `sound` is whether closed-query sound refutation was active when the
 * answer was computed.
 */
typedef struct
{
  bool ok;
  bool expansive;
  bool other;
  bool refutation;
  bool sound;
} subtype_kept_t;

/**
 * Keep the answers of top-level checks from subtype_kept_start until
 * subtype_kept_stop. Reach makes many of its checks more than once.
 *
 * Only the answer of a whole top-level check is kept, and only another
 * top-level check of the same two types can use it. The guard counts the steps
 * of a check, so an answer used inside another check would give that one fewer
 * steps. Whether a program compiles would then depend on the order of its
 * declarations.
 *
 * An entry has the address of each definition and type parameter that its types
 * name. So those have to stay in place, with the same methods, until
 * subtype_kept_stop, and a pair that names a temporary type parameter can't be
 * kept.
 *
 * There is one set of answers for each thread. subtype_kept_start does nothing
 * if it's already started, and subtype_kept_stop does nothing if it isn't.
 *
 * The answer of a check with fewer than `min_parts` parts isn't kept.
 */
void subtype_kept_start(size_t min_parts);

void subtype_kept_stop(void);

bool subtype_kept_active(void);

/** Whether the answer of a check that had this many parts is to be kept. */
bool subtype_kept_wants(size_t parts);

/**
 * Whether there can be an answer for two types with these definitions. False is
 * always right. This is faster than subtype_kept_get, which reads all of the
 * two types.
 */
bool subtype_kept_has_defs(ast_t* sub, ast_t* super);

/**
 * `tag` is what the answer depends on beyond the two types. Returns false if
 * there is no answer for the pair.
 */
bool subtype_kept_get(ast_t* sub, ast_t* super, int tag,
  subtype_kept_t* answer);

/**
 * Record `answer` under `(sub, super, tag)`. When a non-sound `false` entry
 * displaces an existing sound `false` entry for the same key, the existing
 * sound entry and its stop flags are preserved.
 */
void subtype_kept_add(ast_t* sub, ast_t* super, int tag,
  subtype_kept_t answer);

/**
 * Get the current value of the per-thread subtype_min_match_idx
 * accumulator.
 *
 * subtype_min_match_idx tracks the smallest assumption-stack index
 * that any cycle base case fired against during the current
 * is_part_sub_part frame's subtree. Threaded as a thread-local rather than
 * a parameter to keep is_x_sub_x_impl and its helpers
 * signature-clean; only is_part_sub_part save/restores it.
 *
 * Encoding:
 *   - INT_MAX: no cycle hits in the subtree.
 *   - 0: at least one cycle hit at the outermost stack entry.
 *   - n > 0: smallest cycle-hit index seen (used to classify the
 *     frame's result for caching).
 *
 * When the recursion-divergence guard stops a pair, is_part_sub_part signals
 * "do not cache" via a separate subtree_poisoned flag (see
 * subtype_cache_subtree_poisoned_get below) rather than overloading
 * this int domain.
 */
int subtype_cache_min_match_idx_get(void);

/**
 * Set the per-thread subtype_min_match_idx accumulator.
 *
 * Used by is_part_sub_part at frame entry (reset to INT_MAX before
 * descending) and frame exit (propagate min(saved, my_min) to the
 * caller). Used at cycle base case to record the matched index
 * (taking min with the existing value).
 */
void subtype_cache_min_match_idx_set(int v);

/**
 * Get the current value of the per-thread subtree_poisoned flag.
 *
 * subtree_poisoned tracks whether any descendant in the current
 * is_part_sub_part frame's subtree has no answer (see
 * is_subtype_noting_guard). The `false` of such a check is a
 * conservative answer ("can't decide; default false"), not a real
 * subtype refutation, so caching it could give wrong answers in
 * another stack context within the same top-level call.
 *
 * The flag covers one frame. subtype_cache_clear resets it, and a check with
 * few parts calls that each time a part starts at depth 0. So after a
 * top-level check, the flag can leave out a stop in an earlier part. To find
 * out whether the guard stopped any part of a check, see stopped_since in
 * subtype.c.
 *
 * is_part_sub_part reads this flag after its impl returns. When it is true,
 * the frame's result is not cached, and a failure isn't recorded as a
 * refuted pair, except as a pair without an answer (see REFUTED_TAG_STOPPED in
 * subtype.c). The flag is propagated upward via
 * `saved_poisoned || my_poisoned` so ancestors that pick up a
 * poisoned subtree also skip caching. Sibling frames that reset the
 * flag to false before their own subtree runs cache normally on
 * their own subtree's result.
 *
 * Cleared by subtype_cache_clear.
 */
bool subtype_cache_subtree_poisoned_get(void);

/**
 * Set the per-thread subtree_poisoned flag.
 *
 * Used by is_part_sub_part at frame entry (save the caller's value and
 * reset to false before descending) and frame exit (propagate
 * `saved_poisoned || my_poisoned` to the caller), and when the
 * recursion-divergence guard stops a pair.
 */
void subtype_cache_subtree_poisoned_set(bool v);

PONY_EXTERN_C_END

#endif
