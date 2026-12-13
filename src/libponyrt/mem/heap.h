#ifndef mem_heap_h
#define mem_heap_h

#include "pool.h"
#include "../pony.h"
#include <platform.h>
#include <stdlib.h>
#include <stdbool.h>

PONY_EXTERN_C_BEGIN

#define HEAP_MINBITS 5
#define HEAP_MAXBITS (POOL_ALIGN_BITS - 1)
#define HEAP_SIZECLASSES (HEAP_MAXBITS - HEAP_MINBITS + 1)
// HEAP_MIN is the minimum guaranteed alignment and size of every heap
// allocation. Lowering it below a target's maximum field alignment can
// under-align object fields. See issue #5462.
#define HEAP_MIN (1 << HEAP_MINBITS)
#define HEAP_MAX (1 << HEAP_MAXBITS)

// The number of size classes for recycling. The last size class is for anything bigger than (HEAP_RECYCLE_MIXED_SIZE << (HEAP_RECYCLE_SIZECLASSES = 2))
#define HEAP_RECYCLE_SIZECLASSES 4
#define HEAP_RECYCLE_MIXED 0
#define HEAP_RECYCLE_MIXED_SIZE 1024
#define HEAP_RECYCLE_LARGE_OVERFLOW (HEAP_RECYCLE_SIZECLASSES - 1)

// check HEAP_RECYCLE_SIZECLASSES size
pony_static_assert(HEAP_RECYCLE_LARGE_OVERFLOW > HEAP_RECYCLE_MIXED, "Too few HEAP_RECYCLE_SIZECLASSES! There must be at least 2!");

typedef struct chunk_t chunk_t;

typedef struct heap_t
{
  chunk_t* small_free[HEAP_SIZECLASSES];
  chunk_t* small_full[HEAP_SIZECLASSES];
  chunk_t* large;
  chunk_t* recyclable[HEAP_RECYCLE_SIZECLASSES];

  size_t used;
  size_t next_gc;
} heap_t;

enum
{
  TRACK_NO_FINALISERS = 0,
  TRACK_ALL_FINALISERS = 0xFFFFFFFF,
};

uint32_t ponyint_heap_index(size_t size);

void ponyint_heap_setinitialgc(size_t size);

void ponyint_heap_setnextgcfactor(double factor);

typedef bool (*heap_final_visit_fn)(void* arg, void* p, bool traceable);
bool ponyint_heap_visit_finalisers(heap_t* heap, heap_final_visit_fn visit,
  void* arg, size_t* local_used);
PONY_API void ponyint_gc_final_ready(pony_ctx_t* ctx, void* p);

PONY_API void ponyint_gc_final_cancel(pony_ctx_t* ctx, void* p);

void ponyint_heap_init(heap_t* heap);

// Runs every pending finaliser as ponyint_heap_final does, then frees the
// heap's memory. If a finaliser may be pending, make the heap's owner current
// first.
void ponyint_heap_destroy(heap_t* heap);

// Runs every pending finaliser, including those of objects the finalisers
// allocate, as the current actor. Make the heap's owner current first, so the
// finalisers' allocations go to this heap. A chain of finalisers that always
// allocates another object with a finaliser never ends.
void ponyint_heap_final(heap_t* heap);

__pony_spec_malloc__(
  void* ponyint_heap_alloc(pony_actor_t* actor, heap_t* heap, size_t size,
    uint32_t track_finalisers_mask)
  );

__pony_spec_malloc__(
void* ponyint_heap_alloc_small(pony_actor_t* actor, heap_t* heap,
  uint32_t sizeclass, uint32_t track_finalisers_mask)
  );

__pony_spec_malloc__(
void* ponyint_heap_alloc_large(pony_actor_t* actor, heap_t* heap, size_t size,
  uint32_t track_finalisers_mask)
  );

/**
 * Allocate a struct that starts with an embedded field with a non-zero size,
 * and record that its start is shared, so an object traced at that address may
 * be only that field. ponyint_heap_mark_routed marks such an allocation only
 * for a visit of its own type. The struct must not have a finaliser.
 */
__pony_spec_malloc__(
void* ponyint_heap_alloc_small_shared_start(pony_actor_t* actor, heap_t* heap,
  uint32_t sizeclass)
  );

/// As ponyint_heap_alloc_small_shared_start, for a struct larger than HEAP_MAX.
__pony_spec_malloc__(
void* ponyint_heap_alloc_large_shared_start(pony_actor_t* actor, heap_t* heap,
  size_t size)
  );

void* ponyint_heap_realloc(pony_actor_t* actor, heap_t* heap, void* p,
  size_t size, size_t copy);

/**
 * Adds to the used memory figure kept by the heap. This allows objects
 * received in messages to count towards the GC heuristic.
 */
void ponyint_heap_used(heap_t* heap, size_t size);

void ponyint_heap_startgc(heap_t* heap
#ifdef USE_RUNTIMESTATS
  , pony_actor_t* actor);
#else
  );
#endif

typedef enum
{
  // p starts its allocation, which this call marked.
  HEAP_MARK_NEW,
  // p starts its allocation, which was already marked.
  HEAP_MARK_MARKED,
  // p starts an unmarked allocation whose start is shared, and the object
  // traced there may be only the field at the start. The allocation's shallow
  // mark, which keeps it, was already set.
  HEAP_MARK_SHARED_START,
  // p starts an unmarked allocation whose start is shared, and the object
  // traced there may be only the field at the start. This call set the
  // allocation's shallow mark, which keeps it.
  HEAP_MARK_SHARED_START_FIRST,
  // p is inside an unmarked allocation whose shallow mark, which keeps it, was
  // already set, by an earlier visit or an opaque one.
  HEAP_MARK_INTERIOR,
  // p is inside an unmarked allocation, and this call set the allocation's
  // shallow mark, which keeps it.
  HEAP_MARK_INTERIOR_FIRST,
  // p is inside its allocation, which is already marked.
  HEAP_MARK_COVERED
} heap_mark_t;

/**
 * Mark the allocation that p is in, if p starts it, and report what was found,
 * for an object whose type can share an address with an object of another
 * type. A pointer inside the allocation keeps it with a shallow mark.
 * may_be_start_field is true when the object traced at p may be the field
 * embedded at the start of a struct; at a shared start, the allocation then
 * isn't marked. False means the object at p is of the allocation's own type, so
 * a visit to the allocation's start marks it.
 */
heap_mark_t ponyint_heap_mark_routed(chunk_t* chunk, void* p,
  bool may_be_start_field);

/**
 * The same as ponyint_heap_mark_routed with may_be_start_field false. It treats
 * the object at p as of the allocation's own type, so a visit to the start
 * marks the allocation, whether or not its start is shared. Never returns
 * HEAP_MARK_SHARED_START or HEAP_MARK_SHARED_START_FIRST.
 */
heap_mark_t ponyint_heap_mark_plain(chunk_t* chunk, void* p);

uint32_t ponyint_heap_base_slot(chunk_t* chunk, void* p);
uint32_t* ponyint_heap_local_index(chunk_t* chunk);
void ponyint_heap_mark_slots(chunk_t* chunk, uint32_t slots, bool shallow);

/**
 * Sets the shallow mark of the allocation that holds p, without marking the
 * allocation. For the rest of the current mark: a visit to the allocation's
 * start, before the allocation is marked, marks it and returns HEAP_MARK_NEW,
 * except ponyint_heap_mark_routed() with may_be_start_field true at a shared
 * start, which returns HEAP_MARK_SHARED_START and leaves it unmarked; a visit
 * inside the allocation, before it is marked, returns HEAP_MARK_INTERIOR; and
 * no visit returns a _FIRST result.
 */
void ponyint_heap_mark_shallow(chunk_t* chunk, void* p);

bool ponyint_heap_endgc(heap_t* heap, uint64_t num_actor_references_deleted
#ifdef USE_RUNTIMESTATS
  , pony_actor_t* actor);
#else
  );
#endif

size_t ponyint_heap_size(chunk_t* chunk);

#ifdef USE_RUNTIMESTATS
/** Get the total number of allocations on the heap.
 */
size_t ponyint_heap_alloc_counter(pony_actor_t* actor);

/** Get the total number of heap allocations freed.
 */
size_t ponyint_heap_free_counter(pony_actor_t* actor);

/** Get the total number of GC iterations run.
 */
size_t ponyint_heap_gc_counter(pony_actor_t* actor);

/** Get the memory used by the heap.
 */
size_t ponyint_heap_mem_size(pony_actor_t* actor);

/** Get the memory overhead used by the heap.
 */
size_t ponyint_heap_overhead_size(pony_actor_t* actor);

/** Get the memory allocated by the heap.
 */
size_t ponyint_heap_alloc_size(pony_actor_t* actor);
#endif

PONY_EXTERN_C_END

#endif
