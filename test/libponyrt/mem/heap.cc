#include <platform.h>

#include <mem/heap.h>
#include <mem/pool.h>
#include <mem/pagemap.h>
#include <actor/actor.h>

#include <gtest/gtest.h>

#include <math.h>
#include <stdint.h>

#define CHUNK_T_SIZE 32
#define CHUNK_T_ALLOC 32
#define SMALL_CHUNK_BLOCK_SIZE 1024

TEST(Heap, Init)
{
#ifdef USE_RUNTIMESTATS
  pony_actor_t* actor = (pony_actor_t*)ponyint_pool_alloc_size(1024);
  memset(actor, 0, 1024);
#else
  pony_actor_t* actor = (pony_actor_t*)0xDEADBEEFDEADBEEF;
#endif

  heap_t heap;
  ponyint_heap_init(&heap);

  void* p = ponyint_heap_alloc(actor, &heap, 127, TRACK_NO_FINALISERS);
  ASSERT_EQ((size_t)128, heap.used);

#ifdef USE_RUNTIMESTATS
  ASSERT_EQ((size_t)1, actor->actorstats.heap_alloc_counter);
  ASSERT_EQ((size_t)1, actor->actorstats.heap_num_allocated);
  ASSERT_EQ((size_t)0, actor->actorstats.heap_free_counter);
  ASSERT_EQ((size_t)(128 + CHUNK_T_SIZE), actor->actorstats.heap_mem_used);
  ASSERT_EQ((size_t)(CHUNK_T_ALLOC + SMALL_CHUNK_BLOCK_SIZE), actor->actorstats.heap_mem_allocated);
#endif

  pony_actor_t* pagemap_actor = NULL;
  chunk_t* chunk = (chunk_t*)ponyint_pagemap_get(p, &pagemap_actor);
  ASSERT_EQ(actor, pagemap_actor);

  size_t size = ponyint_heap_size(chunk);
  ASSERT_EQ(size, (size_t)128);

  void* p2 = ponyint_heap_alloc(actor, &heap, 99, TRACK_NO_FINALISERS);
  ASSERT_NE(p, p2);
  ASSERT_EQ((size_t)256, heap.used);

#ifdef USE_RUNTIMESTATS
  ASSERT_EQ((size_t)2, actor->actorstats.heap_alloc_counter);
  ASSERT_EQ((size_t)2, actor->actorstats.heap_num_allocated);
  ASSERT_EQ((size_t)0, actor->actorstats.heap_free_counter);
  ASSERT_EQ((size_t)(256 + CHUNK_T_SIZE), actor->actorstats.heap_mem_used);
  ASSERT_EQ((size_t)(CHUNK_T_ALLOC + SMALL_CHUNK_BLOCK_SIZE), actor->actorstats.heap_mem_allocated);
#endif

  ponyint_heap_startgc(&heap
#ifdef USE_RUNTIMESTATS
  , actor);
#else
  );
#endif

  ponyint_heap_mark_plain(chunk, p);

  ponyint_heap_endgc(&heap, 0
#ifdef USE_RUNTIMESTATS
  , actor);
#else
  );
#endif

  ASSERT_EQ((size_t)128, heap.used);

#ifdef USE_RUNTIMESTATS
  ASSERT_EQ((size_t)2, actor->actorstats.heap_alloc_counter);
  ASSERT_EQ((size_t)1, actor->actorstats.heap_num_allocated);
  ASSERT_EQ((size_t)1, actor->actorstats.heap_free_counter);
  ASSERT_EQ((size_t)(128 + CHUNK_T_SIZE), actor->actorstats.heap_mem_used);
  ASSERT_EQ((size_t)(CHUNK_T_ALLOC + SMALL_CHUNK_BLOCK_SIZE), actor->actorstats.heap_mem_allocated);
#endif

  void* p3 = ponyint_heap_alloc(actor, &heap, 107, TRACK_NO_FINALISERS);
  ASSERT_EQ(p2, p3);

#ifdef USE_RUNTIMESTATS
  ASSERT_EQ((size_t)3, actor->actorstats.heap_alloc_counter);
  ASSERT_EQ((size_t)2, actor->actorstats.heap_num_allocated);
  ASSERT_EQ((size_t)1, actor->actorstats.heap_free_counter);
  ASSERT_EQ((size_t)(256 + CHUNK_T_SIZE), actor->actorstats.heap_mem_used);
  ASSERT_EQ((size_t)(CHUNK_T_ALLOC + SMALL_CHUNK_BLOCK_SIZE), actor->actorstats.heap_mem_allocated);
#endif

  ponyint_heap_used(&heap, 1024);
  ASSERT_EQ((size_t)1280, heap.used);

#ifdef USE_RUNTIMESTATS
  ASSERT_EQ((size_t)3, actor->actorstats.heap_alloc_counter);
  ASSERT_EQ((size_t)2, actor->actorstats.heap_num_allocated);
  ASSERT_EQ((size_t)1, actor->actorstats.heap_free_counter);
  ASSERT_EQ((size_t)(256 + CHUNK_T_SIZE), actor->actorstats.heap_mem_used);
  ASSERT_EQ((size_t)(CHUNK_T_ALLOC + SMALL_CHUNK_BLOCK_SIZE), actor->actorstats.heap_mem_allocated);
#endif

  ponyint_heap_startgc(&heap
#ifdef USE_RUNTIMESTATS
  , actor);
#else
  );
#endif

  ponyint_heap_mark_shallow(chunk, p3);
  ponyint_heap_endgc(&heap, 0
#ifdef USE_RUNTIMESTATS
  , actor);
#else
  );
#endif

  ASSERT_EQ((size_t)128, heap.used);

#ifdef USE_RUNTIMESTATS
  ASSERT_EQ((size_t)3, actor->actorstats.heap_alloc_counter);
  ASSERT_EQ((size_t)1, actor->actorstats.heap_num_allocated);
  ASSERT_EQ((size_t)2, actor->actorstats.heap_free_counter);
  ASSERT_EQ((size_t)(128 + CHUNK_T_SIZE), actor->actorstats.heap_mem_used);
  ASSERT_EQ((size_t)(CHUNK_T_ALLOC + SMALL_CHUNK_BLOCK_SIZE), actor->actorstats.heap_mem_allocated);
#endif

  void* p4 = ponyint_heap_alloc(actor, &heap, 67, TRACK_NO_FINALISERS);
  ASSERT_EQ(p, p4);

#ifdef USE_RUNTIMESTATS
  ASSERT_EQ((size_t)4, actor->actorstats.heap_alloc_counter);
  ASSERT_EQ((size_t)2, actor->actorstats.heap_num_allocated);
  ASSERT_EQ((size_t)2, actor->actorstats.heap_free_counter);
  ASSERT_EQ((size_t)(256 + CHUNK_T_SIZE), actor->actorstats.heap_mem_used);
  ASSERT_EQ((size_t)(CHUNK_T_ALLOC + SMALL_CHUNK_BLOCK_SIZE), actor->actorstats.heap_mem_allocated);
#endif

  size_t large_size = (1 << 22) - 7;
  void* p5 = ponyint_heap_alloc(actor, &heap, large_size, TRACK_NO_FINALISERS);
  chunk_t* chunk5 = (chunk_t*)ponyint_pagemap_get(p5, &pagemap_actor);
  ASSERT_EQ(actor, pagemap_actor);

#ifdef USE_RUNTIMESTATS
  ASSERT_EQ((size_t)5, actor->actorstats.heap_alloc_counter);
  ASSERT_EQ((size_t)3, actor->actorstats.heap_num_allocated);
  ASSERT_EQ((size_t)2, actor->actorstats.heap_free_counter);
  ASSERT_EQ((size_t)(256 + CHUNK_T_SIZE + 4194304 + CHUNK_T_SIZE), actor->actorstats.heap_mem_used);
  ASSERT_EQ((size_t)(CHUNK_T_ALLOC + SMALL_CHUNK_BLOCK_SIZE + 4194304 + CHUNK_T_ALLOC), actor->actorstats.heap_mem_allocated);
#endif

  size_t adjust_size = ponyint_pool_adjust_size(large_size);
  ASSERT_NE(chunk5, (chunk_t*)NULL);

  char* p5_end = (char*)p5 + adjust_size;
  char* p5_curr = (char*)p5;
  chunk_t* p5_chunk = NULL;

  while(p5_curr < p5_end)
  {
    p5_chunk = (chunk_t*)ponyint_pagemap_get(p5_curr, &pagemap_actor);
    p5_curr += POOL_ALIGN;
    ASSERT_EQ(chunk5, p5_chunk);
    ASSERT_EQ(actor, pagemap_actor);
  }
  // One past the chunk must not map to this chunk: set_bulk must stop at
  // the chunk's end. The entry may legitimately belong to a neighboring
  // chunk of the same heap when the allocator places chunks densely, so
  // only the chunk identity is asserted.
  p5_chunk = (chunk_t*)ponyint_pagemap_get(p5_end, &pagemap_actor);
  ASSERT_NE(chunk5, p5_chunk);

  size_t size5 = ponyint_heap_size(chunk5);
  ASSERT_EQ(adjust_size, size5);
  ASSERT_EQ(256 + adjust_size, heap.used);

  ponyint_heap_startgc(&heap
#ifdef USE_RUNTIMESTATS
  , actor);
#else
  );
#endif

  ponyint_heap_mark_shallow(chunk5, p5);
  ponyint_heap_endgc(&heap, 0
#ifdef USE_RUNTIMESTATS
  , actor);
#else
  );
#endif

  ASSERT_EQ(adjust_size, heap.used);

#ifdef USE_RUNTIMESTATS
  ASSERT_EQ((size_t)5, actor->actorstats.heap_alloc_counter);
  ASSERT_EQ((size_t)1, actor->actorstats.heap_num_allocated);
  ASSERT_EQ((size_t)4, actor->actorstats.heap_free_counter);
  ASSERT_EQ((size_t)(4194304 + CHUNK_T_SIZE), actor->actorstats.heap_mem_used);
  ASSERT_EQ((size_t)(4194304 + CHUNK_T_ALLOC), actor->actorstats.heap_mem_allocated);
#endif

  ponyint_heap_destroy(&heap);

#ifdef USE_RUNTIMESTATS
  ponyint_pool_free_size(1024, actor);
#endif
}

// The heap's next GC threshold after a collection that leaves `used` bytes in
// use, with the given next GC factor.
#define INITIAL_GC_EXPONENT 0

static size_t next_gc_after_collection(double factor, size_t used)
{
#ifdef USE_RUNTIMESTATS
  pony_actor_t* actor = (pony_actor_t*)ponyint_pool_alloc_size(1024);
  memset(actor, 0, 1024);
#endif

  ponyint_heap_setinitialgc(INITIAL_GC_EXPONENT);
  ponyint_heap_setnextgcfactor(factor);

  heap_t heap;
  ponyint_heap_init(&heap);

  ponyint_heap_startgc(&heap
#ifdef USE_RUNTIMESTATS
  , actor);
#else
  );
#endif

  ponyint_heap_used(&heap, used);

  ponyint_heap_endgc(&heap, 0
#ifdef USE_RUNTIMESTATS
  , actor);
#else
  );
#endif

  size_t next_gc = heap.next_gc;
  ponyint_heap_destroy(&heap);

  // Restore the initial values of heap_initialgc (2^14) and
  // heap_nextgc_factor (2.0) in heap.c for later tests.
  ponyint_heap_setinitialgc(14);
  ponyint_heap_setnextgcfactor(2.0);

#ifdef USE_RUNTIMESTATS
  ponyint_pool_free_size(1024, actor);
#endif

  return next_gc;
}

TEST(Heap, NextGcFactorScalesUsedMemory)
{
  ASSERT_EQ((size_t)3072, next_gc_after_collection(3.0, 1024));
}

TEST(Heap, NextGcFactorNanActsAsOne)
{
  ASSERT_EQ((size_t)1024, next_gc_after_collection(nan(""), 1024));
}

TEST(Heap, NextGcFactorBelowOneActsAsOne)
{
  ASSERT_EQ((size_t)1024, next_gc_after_collection(0.5, 1024));
}

TEST(Heap, NextGcSaturatesForInfiniteFactor)
{
  ASSERT_EQ(SIZE_MAX, next_gc_after_collection(INFINITY, 1024));
}

TEST(Heap, NextGcSaturatesWhenTheProductOverflows)
{
  ASSERT_EQ(SIZE_MAX, next_gc_after_collection(1e300, 1024));
}

TEST(Heap, NextGcForInfiniteFactorAndEmptyHeapIsTheInitialThreshold)
{
  ASSERT_EQ((size_t)1 << INITIAL_GC_EXPONENT,
    next_gc_after_collection(INFINITY, 0));
}

#if SIZE_MAX > UINT32_MAX
TEST(Heap, NextGcSaturatesAtExactlyTwoToThe64)
{
  // 1024 * 2^54 is 2^64, one more than SIZE_MAX.
  ASSERT_EQ(SIZE_MAX, next_gc_after_collection(ldexp(1.0, 54), 1024));
}
#endif

namespace
{
struct ReuseHeap
{
  pony_actor_t* actor;
  heap_t heap;

  ReuseHeap()
  {
#ifdef USE_RUNTIMESTATS
    actor = (pony_actor_t*)ponyint_pool_alloc_size(1024);
    memset(actor, 0, 1024);
#else
    actor = (pony_actor_t*)0xDEADBEEFDEADBEEF;
#endif
    ponyint_heap_init(&heap);
  }

  ~ReuseHeap()
  {
    ponyint_heap_destroy(&heap);
#ifdef USE_RUNTIMESTATS
    ponyint_pool_free_size(1024, actor);
#endif
  }

  void* alloc(size_t size)
  {
    return ponyint_heap_alloc(actor, &heap, size, TRACK_NO_FINALISERS);
  }

  void start_gc()
  {
    ponyint_heap_startgc(&heap
#ifdef USE_RUNTIMESTATS
      , actor
#endif
      );
  }

  void end_gc()
  {
    ponyint_heap_endgc(&heap, 0
#ifdef USE_RUNTIMESTATS
      , actor
#endif
      );
  }

  // A collection that marks nothing, so every allocation is freed.
  void collect()
  {
    start_gc();
    end_gc();
  }

  size_t finalisers()
  {
    size_t count = 0;
    ponyint_heap_visit_finalisers(&heap,
      [](void* arg, void*, bool) { (*(size_t*)arg)++; return true; },
      &count, NULL);
    return count;
  }
};

size_t sizeclass_size(size_t sizeclass)
{
  return (size_t)HEAP_MIN << sizeclass;
}
}

// A chunk that held a large allocation and is reused for a small size class
// reports that size class's size. Small allocation gives out the lowest free
// slot, which it finds from the tag word's address, so the second slot
// directly follows the first.
TEST(Heap, LargeChunkReusedAsSmallHasTheSmallSizeAndAddress)
{
  for(size_t sc = 0; sc < HEAP_SIZECLASSES; sc++)
  {
    SCOPED_TRACE(sc);
    ReuseHeap h;
    void* p = h.alloc(HEAP_RECYCLE_MIXED_SIZE);
    ASSERT_EQ((size_t)HEAP_RECYCLE_MIXED_SIZE,
      ponyint_heap_size(ponyint_pagemap_get_chunk(p)));
    h.collect();

    void* q = h.alloc(sizeclass_size(sc));
    ASSERT_EQ(p, q);
    EXPECT_EQ(sizeclass_size(sc),
      ponyint_heap_size(ponyint_pagemap_get_chunk(q)));
    EXPECT_EQ(static_cast<void*>((char*)q + sizeclass_size(sc)),
      h.alloc(sizeclass_size(sc)));
  }
}

// A chunk that held a small allocation of any size class and is reused for a
// large allocation is a fresh large chunk: it reports the large size, has no
// finaliser, and its first mark is a new mark.
TEST(Heap, SmallChunkReusedAsLargeIsAFreshLargeChunk)
{
  for(size_t sc = 0; sc < HEAP_SIZECLASSES; sc++)
  {
    SCOPED_TRACE(sc);
    ReuseHeap h;
    void* p = h.alloc(sizeclass_size(sc));
    ASSERT_EQ(sizeclass_size(sc),
      ponyint_heap_size(ponyint_pagemap_get_chunk(p)));
    h.collect();

    void* q = h.alloc(HEAP_RECYCLE_MIXED_SIZE);
    ASSERT_EQ(p, q);
    chunk_t* chunk = ponyint_pagemap_get_chunk(q);
    EXPECT_EQ((size_t)HEAP_RECYCLE_MIXED_SIZE, ponyint_heap_size(chunk));
    EXPECT_EQ((size_t)0, h.finalisers());

    h.start_gc();
    EXPECT_EQ(HEAP_MARK_NEW, ponyint_heap_mark_plain(chunk, q));
    h.end_gc();
  }
}
