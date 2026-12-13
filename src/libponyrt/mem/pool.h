#ifndef mem_pool_h
#define mem_pool_h

#include <stdbool.h>
#include <stddef.h>

#include <platform.h>

/* The arena allocator is the default on every platform. */
#if defined(USE_POOL_MEMALIGN)
#  define POOL_USE_MEMALIGN
#else
#  define POOL_USE_ARENA
#endif

/* The arena allocator's memory comes straight from mmap and carries no
 * AddressSanitizer or Valgrind instrumentation, so those builds would
 * report clean runs while checking nothing of it. The allocator's own
 * release-build checks are its memory-safety net; a quietly unprotected
 * build is worse than a rejected one.
 */
#if defined(POOL_USE_ARENA) && defined(USE_ADDRESS_SANITIZER)
#  error "address_sanitizer cannot track the arena allocator; add pool_memalign"
#endif

#if defined(POOL_USE_ARENA) && defined(USE_VALGRIND)
#  error "valgrind has no annotations for the arena allocator; add pool_memalign"
#endif

PONY_EXTERN_C_BEGIN

/* Because of the way free memory is reused as its own linked list container,
 * the minimum allocation size is 32 bytes for the arena pool implementation
 * and 16 bytes for the memalign pool implementation.
 *
 * The interface guarantees a returned pointer is non-null, aligned (POOL_MIN
 * always, POOL_ALIGN once the granted size reaches it), overlaps no live
 * allocation, and keeps its content until freed. Whether a freed pointer
 * comes back at the same address is backend behavior, not a guarantee.
 */

#if defined(POOL_USE_ARENA)
#define POOL_MIN_BITS 5
#else
#define POOL_MIN_BITS 4
#endif

#define POOL_MAX_BITS 20
#define POOL_ALIGN_BITS 10

// POOL_MIN is the minimum (and guaranteed) alignment of every pool allocation.
// codegen declares it to LLVM as the `align` return attribute of the pool
// allocators (pony_create, pony_alloc_msg; init_runtime in codegen.c), so it
// must not be lowered below a target's maximum field alignment. See #5462.
#define POOL_MIN (1 << POOL_MIN_BITS)
#define POOL_MAX (1 << POOL_MAX_BITS)
#define POOL_ALIGN (1 << POOL_ALIGN_BITS)
#define POOL_MEMALIGN_MIN_ALIGN 64
#define POOL_COUNT (POOL_MAX_BITS - POOL_MIN_BITS + 1)

__pony_spec_malloc__(void* ponyint_pool_alloc(size_t index));
void ponyint_pool_free(size_t index, void* p);

__pony_spec_malloc__(void* ponyint_pool_alloc_size(size_t size));
void ponyint_pool_free_size(size_t size, void* p);

void* ponyint_pool_realloc_size(size_t old_size, size_t new_size, void* p);

void ponyint_pool_thread_cleanup();

/* The suspend-and-drain interface. suspend_flush delivers this thread's
 * pending chained foreign frees to their owners and drains its own inbox;
 * a passive thread calls it before it sleeps. Foreign frees held in the
 * thread cache are not delivered here — they leave through return_idle or
 * thread cleanup. drain only drains this thread's own inbox, crediting
 * what other threads delivered to it. Nothing notifies an owner of a
 * delivery, so an owner reclaims foreign frees on its next drain. Only
 * the arena allocator has inboxes; the memalign backend defines these as
 * no-ops.
 */
void ponyint_pool_suspend_flush();

/* The start of the pool allocation that contains p, or NULL if p is not in
 * an allocation from an arena: memory from elsewhere, an allocation too large
 * for an arena, or an arena unit that holds no allocation. p must point into a
 * live allocation or outside the pool. With a pointer into freed pool memory
 * the call can give any answer, or fault where a released arena's memory is
 * decommitted. The memalign backend has no arenas and always returns NULL.
 */
void* ponyint_pool_base(void* p);

/* Whether ponyint_pool_alloc_size puts an allocation of this size in an arena,
 * so that ponyint_pool_base finds its start. Always false for the memalign
 * backend.
 */
bool ponyint_pool_size_in_arena(size_t size);

void ponyint_pool_drain();

/* return_idle gives up this thread's held-but-free memory: the arena backend
 * empties its per-thread cache — its own blocks to their slabs, other
 * threads' blocks home through their owners' chains, delivered at once —
 * decommits its arenas' dirty pages, budget-retained spans included, and
 * unmaps its stash of kept oversized mappings. A thread calls it at its
 * return moment, once holding the memory no longer pays; it rewarms when it
 * runs again. The memalign backend defines it as a no-op.
 */
void ponyint_pool_return_idle();

/* The memory profile trades resident footprint against throughput by setting
 * how much freed memory each thread holds for reuse and how quickly the rest
 * returns to the operating system. A dial from 1 (return freed memory
 * quickly, for the smallest footprint) to 10 (hold it for the most
 * throughput); rung 3 is the default. Selected once at startup by
 * --ponymemoryprofile. Only the arena backend acts on it.
 */
void ponyint_pool_set_memory_profile(uint32_t rung);

#if defined(POOL_USE_ARENA)
/* The arena backend's tuning values, set directly instead of through a
 * profile rung, so a benchmark can sweep values the dial does not offer. A
 * later ponyint_pool_set_memory_profile call replaces them. Set them at
 * startup, before the workload allocates: frees read them without
 * synchronization. The getters return the active values.
 */
void ponyint_pool_arena_set_cache_floor(size_t floor);
void ponyint_pool_arena_set_cache_budget(size_t budget);
void ponyint_pool_arena_set_decommit_span(size_t span);
void ponyint_pool_arena_set_dirty_threshold(size_t threshold);
void ponyint_pool_arena_set_large_retain(size_t bytes);
size_t ponyint_pool_arena_cache_floor(void);
size_t ponyint_pool_arena_cache_budget(void);
size_t ponyint_pool_arena_decommit_span(void);
size_t ponyint_pool_arena_dirty_threshold(void);
size_t ponyint_pool_arena_large_retain(void);
#endif

size_t ponyint_pool_index(size_t size);

size_t ponyint_pool_used_size(size_t size);

size_t ponyint_pool_adjust_size(size_t size);

#if defined(POOL_USE_ARENA)
#define POOL_INDEX(SIZE) \
  __pony_choose_expr(SIZE <= (1 << (POOL_MIN_BITS + 0)), 0, \
  __pony_choose_expr(SIZE <= (1 << (POOL_MIN_BITS + 1)), 1, \
  __pony_choose_expr(SIZE <= (1 << (POOL_MIN_BITS + 2)), 2, \
  __pony_choose_expr(SIZE <= (1 << (POOL_MIN_BITS + 3)), 3, \
  __pony_choose_expr(SIZE <= (1 << (POOL_MIN_BITS + 4)), 4, \
  __pony_choose_expr(SIZE <= (1 << (POOL_MIN_BITS + 5)), 5, \
  __pony_choose_expr(SIZE <= (1 << (POOL_MIN_BITS + 6)), 6, \
  __pony_choose_expr(SIZE <= (1 << (POOL_MIN_BITS + 7)), 7, \
  __pony_choose_expr(SIZE <= (1 << (POOL_MIN_BITS + 8)), 8, \
  __pony_choose_expr(SIZE <= (1 << (POOL_MIN_BITS + 9)), 9, \
  __pony_choose_expr(SIZE <= (1 << (POOL_MIN_BITS + 10)), 10, \
  __pony_choose_expr(SIZE <= (1 << (POOL_MIN_BITS + 11)), 11, \
  __pony_choose_expr(SIZE <= (1 << (POOL_MIN_BITS + 12)), 12, \
  __pony_choose_expr(SIZE <= (1 << (POOL_MIN_BITS + 13)), 13, \
  __pony_choose_expr(SIZE <= (1 << (POOL_MIN_BITS + 14)), 14, \
  __pony_choose_expr(SIZE <= (1 << (POOL_MIN_BITS + 15)), 15, \
    EXPR_NONE \
    ))))))))))))))))
#else
#define POOL_INDEX(SIZE) \
  __pony_choose_expr(SIZE <= (1 << (POOL_MIN_BITS + 0)), 0, \
  __pony_choose_expr(SIZE <= (1 << (POOL_MIN_BITS + 1)), 1, \
  __pony_choose_expr(SIZE <= (1 << (POOL_MIN_BITS + 2)), 2, \
  __pony_choose_expr(SIZE <= (1 << (POOL_MIN_BITS + 3)), 3, \
  __pony_choose_expr(SIZE <= (1 << (POOL_MIN_BITS + 4)), 4, \
  __pony_choose_expr(SIZE <= (1 << (POOL_MIN_BITS + 5)), 5, \
  __pony_choose_expr(SIZE <= (1 << (POOL_MIN_BITS + 6)), 6, \
  __pony_choose_expr(SIZE <= (1 << (POOL_MIN_BITS + 7)), 7, \
  __pony_choose_expr(SIZE <= (1 << (POOL_MIN_BITS + 8)), 8, \
  __pony_choose_expr(SIZE <= (1 << (POOL_MIN_BITS + 9)), 9, \
  __pony_choose_expr(SIZE <= (1 << (POOL_MIN_BITS + 10)), 10, \
  __pony_choose_expr(SIZE <= (1 << (POOL_MIN_BITS + 11)), 11, \
  __pony_choose_expr(SIZE <= (1 << (POOL_MIN_BITS + 12)), 12, \
  __pony_choose_expr(SIZE <= (1 << (POOL_MIN_BITS + 13)), 13, \
  __pony_choose_expr(SIZE <= (1 << (POOL_MIN_BITS + 14)), 14, \
  __pony_choose_expr(SIZE <= (1 << (POOL_MIN_BITS + 15)), 15, \
  __pony_choose_expr(SIZE <= (1 << (POOL_MIN_BITS + 16)), 16, \
    EXPR_NONE \
    )))))))))))))))))
#endif

#define POOL_ALLOC(TYPE) \
  (TYPE*) ponyint_pool_alloc(POOL_INDEX(sizeof(TYPE)))

#define POOL_FREE(TYPE, VALUE) \
  ponyint_pool_free(POOL_INDEX(sizeof(TYPE)), VALUE)

#define POOL_SIZE(INDEX) \
  ((size_t)1 << (POOL_MIN_BITS + INDEX))

#ifdef USE_RUNTIMESTATS
#define POOL_ALLOC_SIZE(TYPE) \
  POOL_SIZE(POOL_INDEX(sizeof(TYPE)))
#endif

PONY_EXTERN_C_END

#endif
