#define PONY_WANT_ATOMIC_DEFS

#include "heap.h"
#include "pagemap.h"
#include "../ds/fun.h"
#include "../actor/actor.h"
#include "ponyassert.h"
#include <string.h>
#include <float.h>

#include <platform.h>
#include <pony/detail/atomics.h>

#ifdef USE_ADDRESS_SANITIZER
#include <sanitizer/asan_interface.h>
#endif

// One writer at a time: the owning actor, or the thread that finalises and
// destroys the owner's heap after the owner can no longer run. Other actors
// read the memory address, the type and size-class bits, and large.size of a
// chunk that holds an object they reference. The owner sets these when it
// takes a fresh or recycled chunk, before any object in it can be sent, and
// they keep their values until the chunk is recycled. Sending an object orders
// these writes before another actor reads them, so relaxed loads and stores of
// the tag word through load_tagged and store_tagged are enough.
typedef struct chunk_t
{
  // The address of the chunk's memory, with tag bits in its low bits. This is
  // the chunk's tag word.
  // bit 0 (lowest bit) for keeping track of chunk type (1 = small; 0 = large)
  // bit 1 for keeping track of chunks to be cleared
  // bits 2 to 5: see the SMALL_CHUNK_* and LARGE_CHUNK_* bitmasks below
  PONY_ATOMIC(uintptr_t) tagged;
  union
  {
    struct
    {
      // small chunk
      // mutable
      uint32_t slots;
      uint32_t shallow;
      uint32_t finalisers;
      // For a slot with a finaliser, a set bit means its object is fully
      // constructed. For a slot without one, a set bit means its allocation's
      // start is shared (see ponyint_heap_alloc_small_shared_start).
      uint32_t traceable;
    } small;
    struct
    {
      // large chunk
      size_t size;
      bool traceable;
      uint32_t local_index;
    } large;
  };
  struct chunk_t* next;
} chunk_t;

// include it after defining `chunk_t`
#include "heap_chunk_sorting.h"

#define CHUNK_TYPE_BITMASK (uintptr_t)0x1
#define CHUNK_NEEDS_TO_BE_CLEARED_BITMASK (uintptr_t)0x2
#define SMALL_CHUNK_SIZECLASS_BITMASK (uintptr_t)0x1C
// TODO: figure out how to calculate the `2` from `SMALL_CHUNK_SIZECLASS_BITMASK` at compile time
#define SMALL_CHUNK_SIZECLASS_SHIFT (uintptr_t)2
#define LARGE_CHUNK_SLOT_BITMASK_SHIFT_AMOUNT (uintptr_t)2
#define LARGE_CHUNK_SLOT_BITMASK ((uintptr_t)0x1 << LARGE_CHUNK_SLOT_BITMASK_SHIFT_AMOUNT)
#define LARGE_CHUNK_SHALLOW_BITMASK_SHIFT_AMOUNT (uintptr_t)3
#define LARGE_CHUNK_SHALLOW_BITMASK ((uintptr_t)0x1 << LARGE_CHUNK_SHALLOW_BITMASK_SHIFT_AMOUNT)
#define LARGE_CHUNK_FINALISER_BITMASK_SHIFT_AMOUNT (uintptr_t)4
#define LARGE_CHUNK_FINALISER_BITMASK ((uintptr_t)0x1 << LARGE_CHUNK_FINALISER_BITMASK_SHIFT_AMOUNT)
// A bit of the tag word rather than large.traceable, which sweep_large
// overwrites.
#define LARGE_CHUNK_SHARED_START_BITMASK_SHIFT_AMOUNT (uintptr_t)5
#define LARGE_CHUNK_SHARED_START_BITMASK ((uintptr_t)0x1 << LARGE_CHUNK_SHARED_START_BITMASK_SHIFT_AMOUNT)
#define CHUNK_M_BITMASK ~(CHUNK_TYPE_BITMASK | CHUNK_NEEDS_TO_BE_CLEARED_BITMASK | SMALL_CHUNK_SIZECLASS_BITMASK | LARGE_CHUNK_SLOT_BITMASK | LARGE_CHUNK_SHALLOW_BITMASK | LARGE_CHUNK_FINALISER_BITMASK | LARGE_CHUNK_SHARED_START_BITMASK)

enum
{
  FORCE_NO_FINALISERS = 0,
  FORCE_ALL_FINALISERS = 0xFFFFFFFF,
};

typedef char block_t[POOL_ALIGN];
typedef void (*chunk_fn)(chunk_t* chunk, uint32_t mark);

#define SIZECLASS_SIZE(sizeclass) (HEAP_MIN << (sizeclass))
#define SIZECLASS_MASK(sizeclass) (~(SIZECLASS_SIZE(sizeclass) - 1))
#define ACTOR_REFERENCES_DELETED_THRESHOLD 100

#define EXTERNAL_PTR(p, sizeclass) \
  ((void*)((uintptr_t)p & SIZECLASS_MASK(sizeclass)))

#define FIND_SLOT(ext, base) \
  ((uint32_t)1 << ((uintptr_t)((char*)(ext) - (char*)(base)) >> HEAP_MINBITS))

static const uint32_t sizeclass_empty[HEAP_SIZECLASSES] =
{
  0xFFFFFFFF,
  0x55555555,
  0x11111111,
  0x01010101,
  0x00010001
};

static const uint32_t sizeclass_init[HEAP_SIZECLASSES] =
{
  0xFFFFFFFE,
  0x55555554,
  0x11111110,
  0x01010100,
  0x00010000
};

#ifdef USE_RUNTIMESTATS
static const uint32_t sizeclass_slot_count[HEAP_SIZECLASSES] =
{
  32, 16, 8, 4, 2
};
#endif

static const uint8_t sizeclass_table[HEAP_MAX / HEAP_MIN] =
{
  0, 1, 2, 2, 3, 3, 3, 3,
  4, 4, 4, 4, 4, 4, 4, 4
};

static size_t heap_initialgc = 1 << 14;
static double heap_nextgc_factor = 2.0;

#ifdef USE_RUNTIMESTATS
/** Get the total number of allocations on the heap.
 */
size_t ponyint_heap_alloc_counter(pony_actor_t* actor)
{
  return actor->actorstats.heap_alloc_counter;
}

/** Get the total number of heap allocations freed.
 */
size_t ponyint_heap_free_counter(pony_actor_t* actor)
{
  return actor->actorstats.heap_free_counter;
}

/** Get the total number of GC iterations run.
 */
size_t ponyint_heap_gc_counter(pony_actor_t* actor)
{
  return actor->actorstats.heap_gc_counter;
}

/** Get the memory used by the heap.
 */
size_t ponyint_heap_mem_size(pony_actor_t* actor)
{
  // include memory that is in use by the heap but not counted as part of
  // `used` like `chunk_t`. also, don't include "fake used" for purposes of
  // triggering GC.
  return actor->actorstats.heap_mem_used;
}

/** Get the memory allocated by the heap.
 */
size_t ponyint_heap_alloc_size(pony_actor_t* actor)
{
  return actor->actorstats.heap_mem_allocated;
}

/** Get the memory overhead used by the heap.
 */
size_t ponyint_heap_overhead_size(pony_actor_t* actor)
{
  return actor->actorstats.heap_mem_allocated - actor->actorstats.heap_mem_used;
}

#endif

// check HEAP_RECYCLE_SIZECLASSES size
// if more are needed update the switch statement in `heap_recycle_index`
pony_static_assert(HEAP_RECYCLE_SIZECLASSES <= 6, "Too many HEAP_RECYCLE_SIZECLASSES! There must be at most 6!");

static uint32_t heap_recycle_index(size_t size)
{
  switch (size)
  {
    case HEAP_RECYCLE_MIXED_SIZE:
      return HEAP_RECYCLE_MIXED;

    case HEAP_RECYCLE_MIXED_SIZE << 1:
      return 1;

    case HEAP_RECYCLE_MIXED_SIZE << 2:
      return 2;

    case HEAP_RECYCLE_MIXED_SIZE << 3:
      return 3;

    case HEAP_RECYCLE_MIXED_SIZE << 4:
      return 4;

    default:
      return 5;
  }
}

static uintptr_t load_tagged(chunk_t* chunk)
{
  return atomic_load_explicit(&chunk->tagged, memory_order_relaxed);
}

static void store_tagged(chunk_t* chunk, uintptr_t tagged)
{
  atomic_store_explicit(&chunk->tagged, tagged, memory_order_relaxed);
}

static bool tagged_is_small(uintptr_t tagged)
{
  return (tagged & CHUNK_TYPE_BITMASK) == CHUNK_TYPE_BITMASK;
}

static size_t tagged_sizeclass(uintptr_t tagged)
{
  pony_assert(tagged_is_small(tagged));
  return (tagged & SMALL_CHUNK_SIZECLASS_BITMASK) >>
    SMALL_CHUNK_SIZECLASS_SHIFT;
}

static char* tagged_m(uintptr_t tagged)
{
  return (char*)(tagged & CHUNK_M_BITMASK);
}

// Stores a new tag word, which must keep the address bits, the type bit and,
// for a small chunk, the size-class bits, because other actors read them.
// Debug builds assert this.
static void update_tagged(chunk_t* chunk, uintptr_t tagged)
{
  uintptr_t kept = CHUNK_M_BITMASK | CHUNK_TYPE_BITMASK;

  if(tagged_is_small(tagged))
    kept |= SMALL_CHUNK_SIZECLASS_BITMASK;

  pony_assert(((tagged ^ load_tagged(chunk)) & kept) == 0);
  (void)kept;
  store_tagged(chunk, tagged);
}

static bool get_chunk_is_small_chunk(chunk_t* chunk)
{
  return tagged_is_small(load_tagged(chunk));
}

static bool get_large_chunk_finaliser(chunk_t* chunk)
{
  pony_assert(!get_chunk_is_small_chunk(chunk));
  return (load_tagged(chunk) & LARGE_CHUNK_FINALISER_BITMASK) != 0;
}

static void clear_large_chunk_finaliser(chunk_t* chunk)
{
  pony_assert(!get_chunk_is_small_chunk(chunk));
  update_tagged(chunk, load_tagged(chunk) & ~LARGE_CHUNK_FINALISER_BITMASK);
}

static bool get_small_slot_shared_start(chunk_t* chunk, uint32_t slot)
{
  return (chunk->small.traceable & ~chunk->small.finalisers & slot) != 0;
}

static void set_small_slot_shared_start(chunk_t* chunk, uint32_t slot)
{
  pony_assert((chunk->small.finalisers & slot) == 0);
  chunk->small.traceable |= slot;
}

static char* get_m(chunk_t* chunk)
{
  return tagged_m(load_tagged(chunk));
}

// Replaces the whole tag word, so no bit from the chunk's earlier use remains.
// The chunk needs clearing: its marks aren't valid until a collection first
// marks or sweeps it.
static void init_small_tagged(chunk_t* chunk, char* m, uint32_t sizeclass)
{
  pony_assert(((uintptr_t)m & ~CHUNK_M_BITMASK) == 0);
  pony_assert(sizeclass < HEAP_SIZECLASSES);
  store_tagged(chunk, (uintptr_t)m | CHUNK_TYPE_BITMASK |
    (((uintptr_t)sizeclass << SMALL_CHUNK_SIZECLASS_SHIFT) &
      SMALL_CHUNK_SIZECLASS_BITMASK) |
    CHUNK_NEEDS_TO_BE_CLEARED_BITMASK);
}

// Replaces the whole tag word, so no bit from the chunk's earlier use remains.
// The chunk needs clearing: its marks aren't valid until a collection first
// marks or sweeps it.
static void init_large_tagged(chunk_t* chunk, char* m, bool finaliser,
  bool shared_start)
{
  pony_assert(((uintptr_t)m & ~CHUNK_M_BITMASK) == 0);
  store_tagged(chunk, (uintptr_t)m |
    (finaliser ? LARGE_CHUNK_FINALISER_BITMASK : 0) |
    (shared_start ? LARGE_CHUNK_SHARED_START_BITMASK : 0) |
    CHUNK_NEEDS_TO_BE_CLEARED_BITMASK);
}

static void large_pagemap(char* m, size_t size, chunk_t* chunk, pony_actor_t* actor)
{
  ponyint_pagemap_set_bulk(m, chunk, actor, size);
}

// Returns the tag word after any clearing.
static uintptr_t maybe_clear_chunk(chunk_t* chunk)
{
  uintptr_t tagged = load_tagged(chunk);

  // A collection clears a chunk when it first marks or sweeps the chunk, so
  // starting a collection does not walk every chunk.
  if((tagged & CHUNK_NEEDS_TO_BE_CLEARED_BITMASK) != 0)
  {
    if(tagged_is_small(tagged))
    {
      chunk->small.slots = sizeclass_empty[tagged_sizeclass(tagged)];
      chunk->small.shallow = sizeclass_empty[tagged_sizeclass(tagged)];
      tagged &= ~CHUNK_NEEDS_TO_BE_CLEARED_BITMASK;
    } else {
      tagged = (tagged & ~CHUNK_NEEDS_TO_BE_CLEARED_BITMASK) |
        LARGE_CHUNK_SLOT_BITMASK | LARGE_CHUNK_SHALLOW_BITMASK;
    }

    update_tagged(chunk, tagged);
  }

  return tagged;
}

PONY_EXTERN_C_BEGIN

PONY_API void ponyint_gc_final_ready(pony_ctx_t* ctx, void* p)
{
  pony_actor_t* owner = NULL;
  chunk_t* chunk = ponyint_pagemap_get(p, &owner);
  if(chunk == NULL || owner != ctx->current)
    return;

  uintptr_t tagged = load_tagged(chunk);

  if(tagged_is_small(tagged))
  {
    if(p == EXTERNAL_PTR(p, tagged_sizeclass(tagged)))
      chunk->small.traceable |= chunk->small.finalisers &
        FIND_SLOT(p, tagged_m(tagged));
  } else if(p == tagged_m(tagged) &&
    (tagged & LARGE_CHUNK_FINALISER_BITMASK) != 0) {
    chunk->large.traceable = true;
  }
}

// Stops the runtime from running p's finaliser. After a partial class
// constructor raises an error, _final must not run on the object or its embed
// fields, even when the constructor set every field.
PONY_API void ponyint_gc_final_cancel(pony_ctx_t* ctx, void* p)
{
  pony_actor_t* owner = NULL;
  chunk_t* chunk = ponyint_pagemap_get(p, &owner);
  if(chunk == NULL || owner != ctx->current)
    return;

  uintptr_t tagged = load_tagged(chunk);

  if(tagged_is_small(tagged))
  {
    if(p == EXTERNAL_PTR(p, tagged_sizeclass(tagged)))
    {
      uint32_t slot = FIND_SLOT(p, tagged_m(tagged));
      chunk->small.finalisers &= ~slot;
      // Without its finaliser bit, a set traceable bit would mark a shared
      // start.
      chunk->small.traceable &= ~slot;
    }
  } else if(p == tagged_m(tagged)) {
    clear_large_chunk_finaliser(chunk);
    chunk->large.traceable = false;
  }
}

PONY_EXTERN_C_END

static size_t small_chunk_used(chunk_t* chunk, size_t size)
{
  return sizeof(block_t) - (__pony_popcount(chunk->small.slots) * size);
}

static bool visit_small_finalisers(chunk_t* list, heap_final_visit_fn visit,
  void* arg, size_t size, size_t* local_used)
{
  for(chunk_t* c = list; c != NULL; c = c->next)
  {
    if(local_used != NULL)
      *local_used += small_chunk_used(c, size);
    uint32_t remaining = c->small.finalisers;
    while(remaining != 0)
    {
      uint32_t bit = __pony_ctz(remaining);
      void* p = get_m(c) + (bit << HEAP_MINBITS);
      if(!visit(arg, p, (c->small.traceable & ((uint32_t)1 << bit)) != 0))
        return false;
      remaining &= remaining - 1;
    }
  }
  return true;
}

bool ponyint_heap_visit_finalisers(heap_t* heap, heap_final_visit_fn visit,
  void* arg, size_t* local_used)
{
  if(local_used != NULL)
    *local_used = 0;
  for(size_t i = 0; i < HEAP_SIZECLASSES; i++)
  {
    size_t size = SIZECLASS_SIZE(i);
    if(!visit_small_finalisers(heap->small_free[i], visit, arg, size,
      local_used) || !visit_small_finalisers(heap->small_full[i], visit, arg,
      size, local_used))
      return false;
  }
  for(chunk_t* c = heap->large; c != NULL; c = c->next)
  {
    if(local_used != NULL)
      *local_used += c->large.size;
    if(get_large_chunk_finaliser(c) &&
      !visit(arg, get_m(c), c->large.traceable))
      return false;
  }
  return true;
}

// Returns whether it ran a finaliser.
static bool final_small(chunk_t* chunk, uint32_t force_finalisers_mask)
{
  pony_assert(get_chunk_is_small_chunk(chunk));
  // `force_finalisers_mask` is FORCE_ALL_FINALISERS to run every pending
  // finaliser in the chunk, or FORCE_NO_FINALISERS to run only those in free
  // slots.
  pony_assert(force_finalisers_mask == FORCE_NO_FINALISERS ||
    force_finalisers_mask == FORCE_ALL_FINALISERS);
  uint32_t finalisers = chunk->small.finalisers & (chunk->small.slots | force_finalisers_mask);

  // exit early before any memory writes if no finalisers to run
  if(finalisers == 0)
    return false;

  // unset all finalisers bits since we're going to run them all now
  chunk->small.finalisers = chunk->small.finalisers & ~(chunk->small.slots | force_finalisers_mask);

  // run any finalisers that need to be run
  void* p = NULL;

  uint64_t bit = 0;

  // if there's a finaliser to run for a used slot
  while(finalisers != 0)
  {
    bit = __pony_ctz(finalisers);
    p = get_m(chunk) + (bit << HEAP_MINBITS);

    // run finaliser
    pony_assert((*(pony_type_t**)p)->final != NULL);
    (*(pony_type_t**)p)->final(p);

    // clear bit just found in our local finaliser map
    finalisers &= (finalisers - 1);
  }

  return true;
}

// Returns whether it ran a finaliser.
static bool final_large(chunk_t* chunk)
{
  pony_assert(!get_chunk_is_small_chunk(chunk));

  if(!get_large_chunk_finaliser(chunk))
    return false;

  clear_large_chunk_finaliser(chunk);
  char* m = get_m(chunk);
  pony_assert((*(pony_type_t**)m)->final != NULL);
  (*(pony_type_t**)m)->final(m);
  return true;
}

// destroy_small, destroy_large and destroy_mixed free a chunk without running
// its finalisers. Callers run every finaliser first: one that ran while the
// heap is being freed could allocate into a chunk the heap has already freed.
static void destroy_small(chunk_t* chunk, uint32_t mark)
{
  pony_assert(get_chunk_is_small_chunk(chunk));
  pony_assert(chunk->small.finalisers == 0);
  (void)mark;

  char* m = get_m(chunk);
  ponyint_pagemap_set(m, NULL, NULL);
#if !defined(PONY_NDEBUG) && !defined(USE_ADDRESS_SANITIZER)
  memset(m, 0, sizeof(block_t));
#endif
  POOL_FREE(block_t, m);
  POOL_FREE(chunk_t, chunk);
}

static void destroy_large(chunk_t* chunk, uint32_t mark)
{
  pony_assert(!get_chunk_is_small_chunk(chunk));
  pony_assert(!get_large_chunk_finaliser(chunk));

  (void)mark;

  char* m = get_m(chunk);
  large_pagemap(m, chunk->large.size, NULL, NULL);

  if(m != NULL)
  {
#if !defined(PONY_NDEBUG) && !defined(USE_ADDRESS_SANITIZER)
    memset(m, 0, chunk->large.size);
#endif
    ponyint_pool_free_size(chunk->large.size, m);
  }

  POOL_FREE(chunk_t, chunk);
}

static void destroy_mixed(chunk_t* chunk, uint32_t mark)
{
  if(get_chunk_is_small_chunk(chunk))
    destroy_small(chunk, mark);
  else
    destroy_large(chunk, mark);
}

static size_t sweep_small(chunk_t* chunk, chunk_t** avail, chunk_t** full, chunk_t** to_destroy,
#ifdef USE_RUNTIMESTATS
  uint32_t empty, size_t size, size_t* mem_allocated, size_t* mem_used,
  size_t* num_allocated)
#else
  uint32_t empty, size_t size)
#endif
{
#ifdef USE_RUNTIMESTATS
  size_t num_slots_used = 0;
#endif

  size_t used = 0;
  chunk_t* next;

  while(chunk != NULL)
  {
    pony_assert(get_chunk_is_small_chunk(chunk));
    next = chunk->next;

    uintptr_t tagged = maybe_clear_chunk(chunk);

    // A deep mark comes from a readable reference to the object itself,
    // which can't exist until every field is defined, or from keeping a
    // finaliser that was already traceable. A shared start lasts while the
    // slot is in use.
    uint32_t shared = chunk->small.traceable & ~chunk->small.finalisers;
    uint32_t traceable = chunk->small.finalisers & ~chunk->small.slots;
    chunk->small.slots &= chunk->small.shallow;
    chunk->small.traceable = traceable | (shared & ~chunk->small.slots);

    update_tagged(chunk, tagged | CHUNK_NEEDS_TO_BE_CLEARED_BITMASK);

    if(chunk->small.slots == 0)
    {
#ifdef USE_RUNTIMESTATS
      *mem_allocated += POOL_ALLOC_SIZE(chunk_t);
      *mem_allocated += POOL_ALLOC_SIZE(block_t);
      *mem_used += sizeof(chunk_t);
      *mem_used += sizeof(block_t);
      num_slots_used += sizeclass_slot_count[ponyint_heap_index(size)];
#endif
      used += sizeof(block_t);
      chunk->next = *full;
      *full = chunk;
    } else if(chunk->small.slots == empty) {
      // run finalisers for freed slots
      final_small(chunk, FORCE_ALL_FINALISERS);

      // cannot destroy chunk yet since the heap has not been fully swept yet
      // and another object may still reference this chunk and access it in a finaliser
      chunk->next = *to_destroy;
      *to_destroy = chunk;
    } else {
#ifdef USE_RUNTIMESTATS
      *mem_allocated += POOL_ALLOC_SIZE(chunk_t);
      *mem_allocated += POOL_ALLOC_SIZE(block_t);
      *mem_used += sizeof(chunk_t);
      *mem_used += small_chunk_used(chunk, size);
      num_slots_used += (sizeclass_slot_count[ponyint_heap_index(size)] - __pony_popcount(chunk->small.slots));
#endif
      used += small_chunk_used(chunk, size);

      // run finalisers for freed slots
      final_small(chunk, FORCE_NO_FINALISERS);

#if defined(USE_ADDRESS_SANITIZER)
      uint32_t empty_slots = chunk->small.slots;
      void* p = NULL;
      uint64_t bit = 0;

      // if there's an empty slot to poison memory for
      while(empty_slots != 0)
      {
        bit = __pony_ctz(empty_slots);
        p = tagged_m(tagged) + (bit << HEAP_MINBITS);

        ASAN_POISON_MEMORY_REGION(p, size);

        // clear bit for the slot we just poisoned
        empty_slots &= (empty_slots - 1);
      }
#endif

      chunk->next = *avail;
      *avail = chunk;
    }

    chunk = next;
  }

#ifdef USE_RUNTIMESTATS
  *num_allocated += num_slots_used;
#endif

  return used;
}

#ifdef USE_RUNTIMESTATS
static chunk_t* sweep_large(chunk_t* chunk, chunk_t* to_destroy_sized_array[], size_t* used, size_t* mem_allocated,
  size_t* mem_used, size_t* num_allocated)
#else
static chunk_t* sweep_large(chunk_t* chunk, chunk_t* to_destroy_sized_array[], size_t* used)
#endif
{
#ifdef USE_RUNTIMESTATS
  size_t num_slots_used = 0;
#endif

  chunk_t* list = NULL;
  chunk_t* next;

  while(chunk != NULL)
  {
    pony_assert(!get_chunk_is_small_chunk(chunk));
    next = chunk->next;

    uintptr_t tagged = maybe_clear_chunk(chunk);
    bool deep = (tagged & LARGE_CHUNK_SLOT_BITMASK) == 0;
    bool keep = deep || ((tagged & LARGE_CHUNK_SHALLOW_BITMASK) == 0);

    chunk->large.traceable =
      ((tagged & LARGE_CHUNK_FINALISER_BITMASK) != 0) && deep;

    if(keep)
      tagged &= ~LARGE_CHUNK_SLOT_BITMASK;

    update_tagged(chunk, tagged | CHUNK_NEEDS_TO_BE_CLEARED_BITMASK);

    if(keep)
    {
      chunk->next = list;
      list = chunk;
#ifdef USE_RUNTIMESTATS
      *mem_allocated += POOL_ALLOC_SIZE(chunk_t);
      *mem_allocated += ponyint_pool_used_size(chunk->large.size);
      *mem_used += sizeof(chunk_t);
      *mem_used += chunk->large.size;
      num_slots_used++;
#endif
      *used += chunk->large.size;
    } else {
      // run finaliser
      final_large(chunk);

      // cannot destroy chunk yet since the heap has not been fully swept yet
      // and another object may still reference this chunk and access it in a finaliser
      uint32_t destroy_index = heap_recycle_index(chunk->large.size);
      if(destroy_index >= HEAP_RECYCLE_LARGE_OVERFLOW)
      {
        // if the chunk overflow size, put in the overflow list to be sorted
        chunk->next = to_destroy_sized_array[HEAP_RECYCLE_LARGE_OVERFLOW];
        to_destroy_sized_array[HEAP_RECYCLE_LARGE_OVERFLOW] = chunk;
      } else {
        // otherwise put it in the sized recycle lists
        chunk->next = to_destroy_sized_array[destroy_index];
        to_destroy_sized_array[destroy_index] = chunk;
      }
    }

    chunk = next;
  }

#ifdef USE_RUNTIMESTATS
  *num_allocated += num_slots_used;
#endif

  return list;
}

static void chunk_list(chunk_fn f, chunk_t* current, uint32_t mark)
{
  chunk_t* next;

  while(current != NULL)
  {
    next = current->next;
    f(current, mark);
    current = next;
  }
}

uint32_t ponyint_heap_index(size_t size)
{
  // size is in range 1..HEAP_MAX
  // change to 0..((HEAP_MAX / HEAP_MIN) - 1) and look up in table
  return sizeclass_table[(size - 1) >> HEAP_MINBITS];
}

void ponyint_heap_setinitialgc(size_t size)
{
  // A shift by the bit width of size_t or more is undefined. pony_init rejects
  // such an exponent (GC_INITIAL_LIMIT in start.c).
  pony_assert(size < (sizeof(size_t) * 8));
  heap_initialgc = (size_t)1 << size;
}

void ponyint_heap_setnextgcfactor(double factor)
{
  // NaN fails this test too.
  if(!(factor >= 1.0))
    factor = 1.0;

  // Infinity times an empty heap is NaN. The clamp keeps an empty heap's next
  // GC at the initial threshold.
  if(factor > DBL_MAX)
    factor = DBL_MAX;

  heap_nextgc_factor = factor;
}

void ponyint_heap_init(heap_t* heap)
{
  memset(heap, 0, sizeof(heap_t));
  heap->next_gc = heap_initialgc;
}

void ponyint_heap_destroy(heap_t* heap)
{
  ponyint_heap_final(heap);

  chunk_list(destroy_large, heap->large, 0);

  for(int i = 0; i < HEAP_RECYCLE_SIZECLASSES; i++)
  {
    if(HEAP_RECYCLE_MIXED == i)
      chunk_list(destroy_mixed, heap->recyclable[i], 0);
    else
      chunk_list(destroy_large, heap->recyclable[i], 0);
  }

  for(int i = 0; i < HEAP_SIZECLASSES; i++)
  {
    chunk_list(destroy_small, heap->small_free[i], 0);
    chunk_list(destroy_small, heap->small_full[i], 0);
  }
}

// Returns whether it ran any finaliser.
static bool final_small_list(chunk_t* c)
{
  bool ran = false;

  while(c != NULL)
  {
    chunk_t* next = c->next;
    ran |= final_small(c, FORCE_ALL_FINALISERS);
    c = next;
  }

  return ran;
}

// Walks the heap's large and small chunk lists once and runs each chunk's
// pending finalisers. Returns whether it ran any.
static bool final_pass(heap_t* heap)
{
  bool ran = false;

  for(chunk_t* c = heap->large; c != NULL;)
  {
    chunk_t* next = c->next;
    ran |= final_large(c);
    c = next;
  }

  for(int i = 0; i < HEAP_SIZECLASSES; i++)
  {
    ran |= final_small_list(heap->small_free[i]);
    ran |= final_small_list(heap->small_full[i]);
  }

  return ran;
}

void ponyint_heap_final(heap_t* heap)
{
  // A finaliser can allocate into a list final_pass has already visited, or
  // move a chunk so final_pass skips it. A pass that runs no finaliser changes
  // no list. Running a finaliser clears its bit first, so no pass runs it
  // again.
  while(final_pass(heap)) {}
}

void* ponyint_heap_alloc(pony_actor_t* actor, heap_t* heap, size_t size,
  uint32_t track_finalisers_mask)
{
  // 1. when `track_finalisers_mask == TRACK_NO_FINALISERS` then finalisers are
  //    disabled
  // 2. when `track_finalisers_mask == TRACK_ALL_FINALISERS` then
  //    finalisers are enabled
  pony_assert(track_finalisers_mask == TRACK_NO_FINALISERS ||
    track_finalisers_mask == TRACK_ALL_FINALISERS);

  if(size == 0)
  {
    return NULL;
  } else if(size <= HEAP_MAX) {
    return ponyint_heap_alloc_small(actor, heap, ponyint_heap_index(size),
      track_finalisers_mask);
  } else {
    return ponyint_heap_alloc_large(actor, heap, size, track_finalisers_mask);
  }
}

// shared_start records the allocation as a struct that starts with an
// embedded field with a non-zero size (see ponyint_heap_mark_routed).
// heap_alloc_small and heap_alloc_large are inlined into each caller, so a
// caller that passes a constant flag gets a version without the checks that
// the constant rules out.
static PONY_FORCEINLINE void* heap_alloc_small(pony_actor_t* actor,
  heap_t* heap, uint32_t sizeclass, uint32_t track_finalisers_mask,
  bool shared_start)
{
  // 1. when `track_finalisers_mask == TRACK_NO_FINALISERS` then finalisers are
  //    disabled
  // 2. when `track_finalisers_mask == TRACK_ALL_FINALISERS` then
  //    finalisers are enabled
  pony_assert(track_finalisers_mask == TRACK_NO_FINALISERS ||
    track_finalisers_mask == TRACK_ALL_FINALISERS);

  chunk_t* chunk = heap->small_free[sizeclass];
  char* base;
  void* m;

  // If there are none in this size class, get a new one.
  if(chunk != NULL)
  {
    // Clear and use the first available slot.
    uint32_t slots = chunk->small.slots;
    uint32_t bit = __pony_ctz(slots);
    slots &= ~((uint32_t)1 << bit);

    base = get_m(chunk);
    m = base + (bit << HEAP_MINBITS);
    chunk->small.slots = slots;

    // note if a finaliser needs to run or not
    chunk->small.finalisers |= (track_finalisers_mask & ((uint32_t)1 << bit));

    if(slots == 0)
    {
      heap->small_free[sizeclass] = chunk->next;
      chunk->next = heap->small_full[sizeclass];
      heap->small_full[sizeclass] = chunk;
    }
  } else {
    chunk_t* n = NULL;
    char* block = NULL;

    // recycle a mixed chunk if available because it avoids setting the pagemap
    if (NULL != heap->recyclable[HEAP_RECYCLE_MIXED])
    {
      n = heap->recyclable[HEAP_RECYCLE_MIXED];
      heap->recyclable[HEAP_RECYCLE_MIXED] = n->next;
      block = get_m(n);
    }

    // If there are none in the recyclable list, get a new one.
    if (NULL == n)
    {
      n = (chunk_t*) POOL_ALLOC(chunk_t);
      block = (char*) POOL_ALLOC(block_t);
      ponyint_pagemap_set(block, n, actor);

#if defined(USE_ADDRESS_SANITIZER)
      ASAN_POISON_MEMORY_REGION(block, sizeof(block_t));
#endif
    }

    pony_assert(n != NULL);
    pony_assert(block != NULL);

    init_small_tagged(n, block, sizeclass);

#ifdef USE_RUNTIMESTATS
    actor->actorstats.heap_mem_used += sizeof(chunk_t);
    actor->actorstats.heap_mem_allocated += POOL_ALLOC_SIZE(chunk_t);
    actor->actorstats.heap_mem_allocated += POOL_ALLOC_SIZE(block_t);
#endif

    // note if a finaliser needs to run or not
    n->small.finalisers = (track_finalisers_mask & 1);
    n->small.traceable = 0;
    n->small.shallow = 0;

    // Clear the first bit.
    n->small.slots = sizeclass_init[sizeclass];
    n->next = NULL;

    heap->small_free[sizeclass] = n;
    chunk = n;

    // Use the first slot.
    base = block;
    m = block;
  }

#ifdef USE_RUNTIMESTATS
  actor->actorstats.heap_alloc_counter++;
  actor->actorstats.heap_num_allocated++;
  actor->actorstats.heap_mem_used += SIZECLASS_SIZE(sizeclass);
#endif

#if defined(USE_ADDRESS_SANITIZER)
  ASAN_UNPOISON_MEMORY_REGION(m, SIZECLASS_SIZE(sizeclass));
#endif

  // A struct has no finaliser, so the slot's traceable bit is free.
  if(shared_start)
    set_small_slot_shared_start(chunk, FIND_SLOT(m, base));

  heap->used += SIZECLASS_SIZE(sizeclass);
  return m;
}

void* ponyint_heap_alloc_small(pony_actor_t* actor, heap_t* heap,
  uint32_t sizeclass, uint32_t track_finalisers_mask)
{
  return heap_alloc_small(actor, heap, sizeclass, track_finalisers_mask, false);
}

void* ponyint_heap_alloc_small_shared_start(pony_actor_t* actor, heap_t* heap,
  uint32_t sizeclass)
{
  return heap_alloc_small(actor, heap, sizeclass, TRACK_NO_FINALISERS, true);
}

static PONY_FORCEINLINE void* heap_alloc_large(pony_actor_t* actor,
  heap_t* heap, size_t size, uint32_t track_finalisers_mask, bool shared_start)
{
  // 1. when `track_finalisers_mask == TRACK_NO_FINALISERS` then finalisers are
  //    disabled
  // 2. when `track_finalisers_mask == TRACK_ALL_FINALISERS` then
  //    finalisers are enabled
  pony_assert(track_finalisers_mask == TRACK_NO_FINALISERS ||
    track_finalisers_mask == TRACK_ALL_FINALISERS);

  size = ponyint_pool_adjust_size(size);

  chunk_t* chunk = NULL;

  uint32_t recycle_index = heap_recycle_index(size);
  if(recycle_index >= HEAP_RECYCLE_LARGE_OVERFLOW)
  {
    // recycle a large chunk if available because it avoids setting the pagemap
    if (NULL != heap->recyclable[HEAP_RECYCLE_LARGE_OVERFLOW])
    {
      pony_assert(size > HEAP_RECYCLE_MIXED_SIZE);
      chunk_t* recycle = heap->recyclable[HEAP_RECYCLE_LARGE_OVERFLOW];
      chunk_t* prev = NULL;

      // short circuit as soon as we see a chunk that is too big because this list is sorted by size
      while (NULL != recycle && recycle->large.size <= size)
      {
        // we only recycle if the size is exactly what is required
        if (recycle->large.size == size)
        {
          if (NULL == prev)
            heap->recyclable[HEAP_RECYCLE_LARGE_OVERFLOW] = recycle->next;
          else
            prev->next = recycle->next;

          chunk = recycle;
          chunk->next = NULL;
          break;
        } else {
          prev = recycle;
          recycle = recycle->next;
        }
      }
    }
  } else {
    pony_assert(recycle_index < HEAP_RECYCLE_LARGE_OVERFLOW);
    pony_assert((HEAP_RECYCLE_MIXED != recycle_index && size > HEAP_RECYCLE_MIXED_SIZE) || (HEAP_RECYCLE_MIXED == recycle_index && HEAP_RECYCLE_MIXED_SIZE == size));
    // recycle a chunk from a sized list if available because it avoids setting the pagemap
    if (NULL != heap->recyclable[recycle_index])
    {
      chunk = heap->recyclable[recycle_index];
      heap->recyclable[recycle_index] = chunk->next;

      chunk->large.size = size;
      chunk->next = NULL;
    }
  }

  char* m;

  // If there is no suitable one in the recyclable list, get a new one.
  if (NULL == chunk)
  {
    chunk = (chunk_t*) POOL_ALLOC(chunk_t);
    chunk->large.size = size;
    m = (char*) ponyint_pool_alloc_size(size);
    large_pagemap(m, size, chunk, actor);

#if defined(USE_ADDRESS_SANITIZER)
    ASAN_POISON_MEMORY_REGION(m, size);
#endif
  } else {
    m = get_m(chunk);
  }

  pony_assert(chunk != NULL);
  pony_assert(m != NULL);
  pony_assert(chunk->large.size == size);

#ifdef USE_RUNTIMESTATS
  actor->actorstats.heap_mem_used += sizeof(chunk_t);
  actor->actorstats.heap_mem_used += chunk->large.size;
  actor->actorstats.heap_mem_allocated += POOL_ALLOC_SIZE(chunk_t);
  actor->actorstats.heap_mem_allocated += ponyint_pool_used_size(size);
  actor->actorstats.heap_alloc_counter++;
  actor->actorstats.heap_num_allocated++;
#endif
  init_large_tagged(chunk, m, (track_finalisers_mask & 1) != 0, shared_start);
  chunk->large.traceable = false;
  chunk->large.local_index = 0;

  chunk->next = heap->large;
  heap->large = chunk;
  heap->used += chunk->large.size;

#if defined(USE_ADDRESS_SANITIZER)
  ASAN_UNPOISON_MEMORY_REGION(m, chunk->large.size);
#endif

  return m;
}

void* ponyint_heap_alloc_large(pony_actor_t* actor, heap_t* heap, size_t size,
  uint32_t track_finalisers_mask)
{
  return heap_alloc_large(actor, heap, size, track_finalisers_mask, false);
}

void* ponyint_heap_alloc_large_shared_start(pony_actor_t* actor, heap_t* heap,
  size_t size)
{
  return heap_alloc_large(actor, heap, size, TRACK_NO_FINALISERS, true);
}

void* ponyint_heap_realloc(pony_actor_t* actor, heap_t* heap, void* p,
  size_t size, size_t copy)
{
  if(p == NULL)
    return ponyint_heap_alloc(actor, heap, size, TRACK_NO_FINALISERS);

#ifdef USE_RUNTIMESTATS
  actor->actorstats.heap_realloc_counter++;
#endif

  chunk_t* chunk = ponyint_pagemap_get_chunk(p);

  // We can't realloc memory that wasn't pony_alloc'ed since we can't know how
  // much to copy from the previous location.
  pony_assert(chunk != NULL);

  // The chunk can belong to another actor, so read only what the comment on
  // chunk_t lists for other actors.
  uintptr_t tagged = load_tagged(chunk);
  size_t oldsize;

  if(tagged_is_small(tagged))
  {
    size_t chunk_size = tagged_sizeclass(tagged);
    // Previous allocation was a ponyint_heap_alloc_small.
    void* ext = EXTERNAL_PTR(p, chunk_size);

    oldsize = SIZECLASS_SIZE(chunk_size) - ((uintptr_t)p - (uintptr_t)ext);
  } else {
    // Previous allocation was a ponyint_heap_alloc_large.

    oldsize = chunk->large.size - ((uintptr_t)p - (uintptr_t)tagged_m(tagged));
  }

  pony_assert(copy <= size);
  // Determine how much memory to copy.
  if(copy > size)
    copy = size;

  if(oldsize > copy)
    oldsize = copy;

  // Get new memory and copy from the old memory.
  void* q = ponyint_heap_alloc(actor, heap, size, TRACK_NO_FINALISERS);
  memcpy(q, p, oldsize);
  return q;
}

void ponyint_heap_used(heap_t* heap, size_t size)
{
  heap->used += size;
}

void ponyint_heap_startgc(heap_t* heap
#ifdef USE_RUNTIMESTATS
  , pony_actor_t* actor)
#else
  )
#endif
{
  heap->used = 0;
#ifdef USE_RUNTIMESTATS
  actor->actorstats.heap_mem_allocated = 0;
  actor->actorstats.heap_mem_used = 0;
#endif
}

uint32_t ponyint_heap_base_slot(chunk_t* chunk, void* p)
{
  uintptr_t tagged = load_tagged(chunk);

  if(!tagged_is_small(tagged))
    return p == tagged_m(tagged) ? 1 : 0;
  if(p != EXTERNAL_PTR(p, tagged_sizeclass(tagged)))
    return 0;
  return FIND_SLOT(p, tagged_m(tagged));
}

uint32_t* ponyint_heap_local_index(chunk_t* chunk)
{
  uintptr_t tagged = load_tagged(chunk);

  if(!tagged_is_small(tagged))
    return &chunk->large.local_index;
  // A pending clear discards the shallow marks, so this word can hold an index.
  return (tagged & CHUNK_NEEDS_TO_BE_CLEARED_BITMASK) != 0 ?
    &chunk->small.shallow : NULL;
}

void ponyint_heap_mark_slots(chunk_t* chunk, uint32_t slots, bool shallow)
{
  uintptr_t tagged = maybe_clear_chunk(chunk);
  if(tagged_is_small(tagged))
  {
    if(shallow)
      chunk->small.shallow &= ~slots;
    else
      chunk->small.slots &= ~slots;
  } else if(shallow) {
    update_tagged(chunk, tagged & ~LARGE_CHUNK_SHALLOW_BITMASK);
  } else {
    update_tagged(chunk, tagged & ~LARGE_CHUNK_SLOT_BITMASK);
  }
}

// may_be_start_field is whether the object visited at p may be the field
// embedded at the start of a struct, rather than the allocation's own type.
// Inlined into each caller, so a caller that passes a constant gets a version
// without the checks that the constant rules out.
static PONY_FORCEINLINE heap_mark_t heap_mark_visit(chunk_t* chunk, void* p,
  bool may_be_start_field)
{
  uintptr_t tagged = maybe_clear_chunk(chunk);

  if(tagged_is_small(tagged))
  {
    void* ext = EXTERNAL_PTR(p, tagged_sizeclass(tagged));
    uint32_t slot = FIND_SLOT(ext, tagged_m(tagged));

    // A clear bit is in-use, a set bit is available.
    bool marked = (chunk->small.slots & slot) == 0;

    if(p != ext)
    {
      if(marked)
        return HEAP_MARK_COVERED;

      bool first = (chunk->small.shallow & slot) != 0;
      chunk->small.shallow &= ~slot;
      return first ? HEAP_MARK_INTERIOR_FIRST : HEAP_MARK_INTERIOR;
    }

    if(marked)
      return HEAP_MARK_MARKED;

    if(may_be_start_field && get_small_slot_shared_start(chunk, slot))
    {
      bool first = (chunk->small.shallow & slot) != 0;
      chunk->small.shallow &= ~slot;
      return first ? HEAP_MARK_SHARED_START_FIRST : HEAP_MARK_SHARED_START;
    }

    chunk->small.slots &= ~slot;
    return HEAP_MARK_NEW;
  }

  bool marked = (tagged & LARGE_CHUNK_SLOT_BITMASK) == 0;
  bool first = (tagged & LARGE_CHUNK_SHALLOW_BITMASK) != 0;

  if(p != tagged_m(tagged))
  {
    if(marked)
      return HEAP_MARK_COVERED;

    update_tagged(chunk, tagged & ~LARGE_CHUNK_SHALLOW_BITMASK);
    return first ? HEAP_MARK_INTERIOR_FIRST : HEAP_MARK_INTERIOR;
  }

  if(marked)
    return HEAP_MARK_MARKED;

  if(may_be_start_field && (tagged & LARGE_CHUNK_SHARED_START_BITMASK) != 0)
  {
    update_tagged(chunk, tagged & ~LARGE_CHUNK_SHALLOW_BITMASK);
    return first ? HEAP_MARK_SHARED_START_FIRST : HEAP_MARK_SHARED_START;
  }

  update_tagged(chunk, tagged & ~LARGE_CHUNK_SLOT_BITMASK);
  return HEAP_MARK_NEW;
}

// When the runtime's bitcode is linked into a program and optimised with it,
// these can be inlined into the GC's mark path, where they run once per visit.
#if defined(__clang__)
__attribute__((always_inline))
#endif
heap_mark_t ponyint_heap_mark_routed(chunk_t* chunk, void* p,
  bool may_be_start_field)
{
  return heap_mark_visit(chunk, p, may_be_start_field);
}

#if defined(__clang__)
__attribute__((always_inline))
#endif
heap_mark_t ponyint_heap_mark_plain(chunk_t* chunk, void* p)
{
  return heap_mark_visit(chunk, p, false);
}

void ponyint_heap_mark_shallow(chunk_t* chunk, void* p)
{
  uintptr_t tagged = maybe_clear_chunk(chunk);

  if(tagged_is_small(tagged))
  {
    // Calculate the external pointer.
    void* ext = EXTERNAL_PTR(p, tagged_sizeclass(tagged));

    // Shift to account for smallest allocation size.
    uint32_t slot = FIND_SLOT(ext, tagged_m(tagged));

    // A clear bit is in-use, a set bit is available.
    chunk->small.shallow &= ~slot;
  } else {
    update_tagged(chunk, tagged & ~LARGE_CHUNK_SHALLOW_BITMASK);
  }
}

#ifdef USE_RUNTIMESTATS
static void recycle_finaliser_stats(pony_actor_t* actor, size_t used,
  size_t allocated, size_t objects)
{
  actor->actorstats.heap_mem_used -= sizeof(chunk_t) + used;
  actor->actorstats.heap_mem_allocated -= POOL_ALLOC_SIZE(chunk_t) + allocated;
  actor->actorstats.heap_num_allocated -= objects;
  actor->actorstats.heap_free_counter += objects;
}
#endif

bool ponyint_heap_endgc(heap_t* heap, uint64_t num_actor_references_deleted
#ifdef USE_RUNTIMESTATS
  , pony_actor_t* actor)
#else
  )
#endif
{
  // A finaliser can request another collection during this sweep.
  size_t previous_threshold = heap->next_gc;
  if(previous_threshold == 0)
    heap->next_gc = heap_initialgc;

  size_t used = 0;
#ifdef USE_RUNTIMESTATS
  size_t mem_allocated = 0;
  size_t mem_used = 0;
  size_t num_allocated = 0;
  size_t before_finalisers = actor->actorstats.heap_num_allocated;
#endif

  // make a copy of all the heap list pointers into a temporary heap
  size_t amount_to_copy_clear = offsetof(heap_t, recyclable);
  heap_t theap = {};
  heap_t* temp_heap = &theap;
  memcpy(temp_heap, heap, amount_to_copy_clear);

  // set all the heap list pointers to NULL in the real heap to ensure that
  // any new allocations by finalisers during the GC process don't reuse memory
  // freed during the GC process
  memset(heap, 0, amount_to_copy_clear);

  // sweep all the chunks in the temporary heap while accumulating chunks to recycle
  // NOTE: the real heap will get new chunks allocated and added to it during this process
  //       if a finaliser allocates memory... we have to make sure that finalisers don't
  //       reuse memory being freed or we'll end up with a use-after-free bug due to
  //       potential cross objects references in finalisers after memory has been reused.
  for(int i = 0; i < HEAP_SIZECLASSES; i++)
  {
    chunk_t* list1 = temp_heap->small_free[i];
    chunk_t* list2 = temp_heap->small_full[i];

    temp_heap->small_free[i] = NULL;
    temp_heap->small_full[i] = NULL;

    chunk_t** avail = &temp_heap->small_free[i];
    chunk_t** full = &temp_heap->small_full[i];

    size_t size = SIZECLASS_SIZE(i);
    uint32_t empty = sizeclass_empty[i];

#ifdef USE_RUNTIMESTATS
    used += sweep_small(list1, avail, full, &temp_heap->recyclable[HEAP_RECYCLE_MIXED], empty, size,
      &mem_allocated, &mem_used, &num_allocated);
    used += sweep_small(list2, avail, full, &temp_heap->recyclable[HEAP_RECYCLE_MIXED], empty, size,
      &mem_allocated, &mem_used, &num_allocated);
#else
    used += sweep_small(list1, avail, full, &temp_heap->recyclable[HEAP_RECYCLE_MIXED], empty, size);
    used += sweep_small(list2, avail, full, &temp_heap->recyclable[HEAP_RECYCLE_MIXED], empty, size);
#endif
  }

#ifdef USE_RUNTIMESTATS
  temp_heap->large = sweep_large(temp_heap->large, temp_heap->recyclable, &used, &mem_allocated, &mem_used,
    &num_allocated);
#else
  temp_heap->large = sweep_large(temp_heap->large, temp_heap->recyclable, &used);
#endif

  // we need to combine the temporary heap lists with the real heap lists
  // because the real heap might not be empty due to allocations in finalisers
  // any new chunks with no finalisers to run can be destroyed immediately
  // the new allocations will get GC'd in the next GC cycle even though they
  // are definitely not reachable by the actor anymore
  for(int i = 0; i < HEAP_SIZECLASSES; i++)
  {
    // iterate to the end of the real heap list and append the temporary heap list
    // because the real heap list is likely to be smaller than the temporary heap list
    // and remove any chunks that have no finalisers to run immediately
    chunk_t** sc_temp = &heap->small_free[i];
    while (*sc_temp != NULL)
    {
      if ((*sc_temp)->small.finalisers == 0)
      {
        chunk_t* temp = *sc_temp;
        size_t bytes = small_chunk_used(temp, SIZECLASS_SIZE(i));
        heap->used -= bytes;
#ifdef USE_RUNTIMESTATS
        recycle_finaliser_stats(actor, bytes, POOL_ALLOC_SIZE(block_t),
          bytes / SIZECLASS_SIZE(i));
#endif
        *sc_temp = temp->next;
        temp->next = temp_heap->recyclable[HEAP_RECYCLE_MIXED];
        temp_heap->recyclable[HEAP_RECYCLE_MIXED] = temp;
      } else {
        sc_temp = &(*sc_temp)->next;
      }
    }
    *sc_temp = temp_heap->small_free[i];

    // iterate to the end of the real heap list and append the temporary heap list
    // because the real heap list is likely to be smaller than the temporary heap list
    // and remove any chunks that have no finalisers to run immediately
    sc_temp = &heap->small_full[i];
    while (*sc_temp != NULL)
    {
      if ((*sc_temp)->small.finalisers == 0)
      {
        chunk_t* temp = *sc_temp;
        heap->used -= sizeof(block_t);
#ifdef USE_RUNTIMESTATS
        recycle_finaliser_stats(actor, sizeof(block_t),
          POOL_ALLOC_SIZE(block_t), sizeclass_slot_count[i]);
#endif
        *sc_temp = temp->next;
        temp->next = temp_heap->recyclable[HEAP_RECYCLE_MIXED];
        temp_heap->recyclable[HEAP_RECYCLE_MIXED] = temp;
      } else {
        sc_temp = &(*sc_temp)->next;
      }
    }
    *sc_temp = temp_heap->small_full[i];
  }

  // iterate to the end of the real heap list and append the temporary heap list
  // because the real heap list is likely to be smaller than the temporary heap list
  // and remove any chunks that have no finalisers to run immediately
  chunk_t** lc_temp = &heap->large;
  while (*lc_temp != NULL)
  {
    if (!get_large_chunk_finaliser(*lc_temp))
    {
      chunk_t* temp = *lc_temp;
      heap->used -= temp->large.size;
#ifdef USE_RUNTIMESTATS
      recycle_finaliser_stats(actor, temp->large.size,
        ponyint_pool_used_size(temp->large.size), 1);
#endif
      *lc_temp = temp->next;

      uint32_t recycle_index = heap_recycle_index(temp->large.size);
      if(recycle_index >= HEAP_RECYCLE_LARGE_OVERFLOW)
      {
        // if the chunk overflow size, put in the overflow list to be sorted
        temp->next = temp_heap->recyclable[HEAP_RECYCLE_LARGE_OVERFLOW];
        temp_heap->recyclable[HEAP_RECYCLE_LARGE_OVERFLOW] = temp;
      } else {
        // otherwise put it in the sized recycle lists
        temp->next = temp_heap->recyclable[recycle_index];
        temp_heap->recyclable[recycle_index] = temp;
      }
    } else {
      lc_temp = &(*lc_temp)->next;
    }
  }
  *lc_temp = temp_heap->large;

  // destroy all the chunks that didn't get re-used since the last GC run so
  // that other actors can re-use the memory from the pool
  for(int i = 0; i < HEAP_RECYCLE_SIZECLASSES; i++)
  {
    if(HEAP_RECYCLE_MIXED == i)
      chunk_list(destroy_mixed, heap->recyclable[i], 0);
    else
      chunk_list(destroy_large, heap->recyclable[i], 0);
  }

  // save any chunks that can be recycled from this GC run
  // sort large chunks by the size of the chunks
  for(int i = 0; i < HEAP_RECYCLE_SIZECLASSES; i++)
  {
    if(HEAP_RECYCLE_LARGE_OVERFLOW == i)
      heap->recyclable[i] = sort_large_chunk_list_by_size(temp_heap->recyclable[i]);
    else
      heap->recyclable[i] = temp_heap->recyclable[i];
  }

#if defined(USE_ADDRESS_SANITIZER)
  for(int i = 0; i < HEAP_RECYCLE_SIZECLASSES; i++)
  {
    chunk_t* sc = heap->recyclable[i];
    while (sc != NULL)
    {
      if(get_chunk_is_small_chunk(sc))
      {
        ASAN_POISON_MEMORY_REGION(get_m(sc), sizeof(block_t));
      } else {
        ASAN_POISON_MEMORY_REGION(get_m(sc), sc->large.size);
      }
      sc = sc->next;
    }
  }
#endif

  // Foreign object sizes will have been added to heap->used already. Here we
  // add local object sizes as well and set the next gc point for when memory
  // usage has increased.
  heap->used += used;
#ifdef USE_RUNTIMESTATS
  actor->actorstats.heap_mem_allocated += mem_allocated;
  actor->actorstats.heap_mem_used += mem_used;
  size_t freed = before_finalisers - num_allocated;
  actor->actorstats.heap_free_counter += freed;
  actor->actorstats.heap_num_allocated -= freed;
  actor->actorstats.heap_gc_counter++;
#endif

  if(heap->next_gc == 0)
    return false;

  // On 64-bit targets (double)SIZE_MAX rounds up to 2^64, so only a strict
  // comparison guards the conversion.
  double scaled = (double)heap->used * heap_nextgc_factor;
  size_t next_gc = (scaled < (double)SIZE_MAX) ? (size_t)scaled : SIZE_MAX;

  if(next_gc < heap_initialgc)
    next_gc = heap_initialgc;

  // don't grow heap next gc size if we deleted more than
  // ACTOR_REFERENCES_DELETED_THRESHOLD actor references in this GC cycle
  // this effectively causes GC to run more frequently for this actor if
  // it tends to have a lot of references to other actors that are
  // frequently created and destroyed
  bool held = false;

  if((num_actor_references_deleted > ACTOR_REFERENCES_DELETED_THRESHOLD)
    && (next_gc > previous_threshold))
  {
    next_gc = previous_threshold;
    held = true;
  }

  heap->next_gc = next_gc;

  return held;
}

size_t ponyint_heap_size(chunk_t* chunk)
{
  // The chunk can belong to another actor, so read only what the comment on
  // chunk_t lists for other actors.
  uintptr_t tagged = load_tagged(chunk);

  if(tagged_is_small(tagged))
    return SIZECLASS_SIZE(tagged_sizeclass(tagged));

  return chunk->large.size;
}

// C99 requires inline symbols to be present in a compilation unit for un-
// optimized code

uint32_t __pony_clz(uint32_t x);
uint32_t __pony_clzzu(size_t x);
uint32_t __pony_ffszu(size_t x);
uint32_t __pony_ctz(uint32_t x);
uint32_t __pony_ffs(uint32_t x);
uint32_t __pony_ffsll(uint64_t x);
uint32_t __pony_clzll(uint64_t x);
uint32_t __pony_popcount(uint32_t x);
