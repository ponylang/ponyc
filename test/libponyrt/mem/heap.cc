#include <platform.h>

#include <mem/heap.h>
#include <mem/pool.h>
#include <mem/pagemap.h>
#include <actor/actor.h>
#include <sched/scheduler.h>

#include "../gc/test_type.h"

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

namespace
{
// Objects whose finalisers allocate more objects with finalisers, in a size
// class (or in the large list) that a finalisation pass has already visited.
pony_actor_t* chain_actor;
heap_t* chain_heap;
size_t chain_runs[4];

// ponyint_heap_alloc is declared as an allocator, so the compiler assumes no
// other pointer reaches the memory it returns. Unless the pointer escapes, an
// optimised build drops the store of the type pointer, and final_pass then
// reads whatever the slot held.
void* volatile chain_last;

void chain_alloc(pony_type_t* type, size_t size)
{
  void* p = ponyint_heap_alloc(chain_actor, chain_heap, size,
    TRACK_ALL_FINALISERS);
  *(pony_type_t**)p = type;
  chain_last = p;
}

void final_last(void*) { chain_runs[3]++; }
_pony_type_t type_last = [] {
  _pony_type_t t{};
  t.final = final_last;
  return t;
}();

void final_third(void*)
{
  chain_runs[2]++;
  chain_alloc(&type_last, sizeclass_size(0));
}
_pony_type_t type_third = [] {
  _pony_type_t t{};
  t.final = final_third;
  return t;
}();

void final_second(void*)
{
  chain_runs[1]++;
  chain_alloc(&type_third, sizeclass_size(1));
}
_pony_type_t type_second = [] {
  _pony_type_t t{};
  t.final = final_second;
  return t;
}();

void final_large_to_small(void*)
{
  chain_runs[1]++;
  chain_alloc(&type_last, sizeclass_size(0));
}
_pony_type_t type_large_to_small = [] {
  _pony_type_t t{};
  t.final = final_large_to_small;
  return t;
}();

void final_small_to_large(void*)
{
  chain_runs[0]++;
  chain_alloc(&type_large_to_small, HEAP_MAX * 2);
}
_pony_type_t type_small_to_large = [] {
  _pony_type_t t{};
  t.final = final_small_to_large;
  return t;
}();

void final_first(void*)
{
  chain_runs[0]++;
  chain_alloc(&type_second, sizeclass_size(2));
}
_pony_type_t type_first = [] {
  _pony_type_t t{};
  t.final = final_first;
  return t;
}();

struct ChainHeap
{
  ReuseHeap h;

  ChainHeap()
  {
    chain_actor = h.actor;
    chain_heap = &h.heap;
    memset(chain_runs, 0, sizeof(chain_runs));

    // A live object in each small size class the chain allocates into. If a
    // finaliser runs after the heap frees one of those size classes, its
    // allocation goes into a freed chunk, not a new one.
    for(size_t sc = 0; sc < 3; sc++)
      h.alloc(sizeclass_size(sc));
  }
};
}

// Each finaliser in a chain of four allocates the next object in a smaller
// size class. One ponyint_heap_final runs all four.
TEST(Heap, FinalRunsFinalisersThatFinalisersAllocate)
{
  ChainHeap c;
  chain_alloc(&type_first, sizeclass_size(3));

  ponyint_heap_final(&c.h.heap);
  EXPECT_EQ((size_t)1, chain_runs[0]);
  EXPECT_EQ((size_t)1, chain_runs[1]);
  EXPECT_EQ((size_t)1, chain_runs[2]);
  EXPECT_EQ((size_t)1, chain_runs[3]);
  EXPECT_EQ((size_t)0, c.h.finalisers());
}

// A small object's finaliser allocates a large one, whose finaliser allocates
// a small one, so the chain goes from the small classes to the large list and
// back.
TEST(Heap, FinalRunsALargeFinaliserThatASmallFinaliserAllocates)
{
  ChainHeap c;
  chain_alloc(&type_small_to_large, sizeclass_size(3));

  ponyint_heap_final(&c.h.heap);
  EXPECT_EQ((size_t)1, chain_runs[0]);
  EXPECT_EQ((size_t)1, chain_runs[1]);
  EXPECT_EQ((size_t)1, chain_runs[3]);
  EXPECT_EQ((size_t)0, c.h.finalisers());
}

// Destroying a heap runs its pending finalisers, and the finalisers of the
// objects they allocate, before it frees any chunk.
TEST(Heap, DestroyRunsFinalisersThatFinalisersAllocate)
{
  ChainHeap c;
  chain_alloc(&type_first, sizeclass_size(3));

  ponyint_heap_destroy(&c.h.heap);
  EXPECT_EQ((size_t)1, chain_runs[0]);
  EXPECT_EQ((size_t)1, chain_runs[1]);
  EXPECT_EQ((size_t)1, chain_runs[2]);
  EXPECT_EQ((size_t)1, chain_runs[3]);

  // The fixture destroys the heap again.
  ponyint_heap_init(&c.h.heap);
}

namespace
{
// A chain of objects in which each object's finaliser allocates the next one.
// Each object holds its index in the chain after its type pointer.
struct Link
{
  pony_type_t* type;
  size_t index;
};

const size_t LINK_LARGE = SIZE_MAX;
size_t link_kinds[3];
size_t link_count;
size_t link_runs[3];
bool link_fills_its_chunk;
size_t link_chunks_filled;

void final_link(void* p);
_pony_type_t type_link = [] {
  _pony_type_t t{};
  t.final = final_link;
  return t;
}();

Link* alloc_link(size_t index)
{
  size_t kind = link_kinds[index];
  size_t size = (kind == LINK_LARGE) ? HEAP_MAX * 2 : sizeclass_size(kind);
  Link* link = (Link*)ponyint_heap_alloc(chain_actor, chain_heap, size,
    TRACK_ALL_FINALISERS);
  link->type = &type_link;
  link->index = index;
  chain_last = link;
  return link;
}

void final_link(void* p)
{
  size_t index = ((Link*)p)->index;
  link_runs[index]++;

  if((index + 1) >= link_count)
    return;

  Link* next = alloc_link(index + 1);

  // Fill the chunk that holds the next link, so the chunk moves to the full
  // list while the next link's finaliser is pending.
  if(link_fills_its_chunk)
  {
    chunk_t* chunk = ponyint_pagemap_get_chunk(next);
    void* q;

    do
    {
      q = ponyint_heap_alloc(chain_actor, chain_heap,
        sizeclass_size(link_kinds[index + 1]), TRACK_NO_FINALISERS);
    } while(ponyint_pagemap_get_chunk(q) == chunk);

    if(chain_heap->small_free[link_kinds[index + 1]] != chunk)
      link_chunks_filled++;
  }
}

// Runs the chain in link_kinds through ponyint_heap_final, or through
// ponyint_heap_destroy, and checks that each link's finaliser ran once.
void run_chain(size_t count, bool destroy)
{
  ChainHeap c;
  link_count = count;
  link_chunks_filled = 0;
  memset(link_runs, 0, sizeof(link_runs));
  alloc_link(0);

  if(destroy)
  {
    ponyint_heap_destroy(&c.h.heap);
    // The fixture destroys the heap again.
    ponyint_heap_init(&c.h.heap);
  } else {
    ponyint_heap_final(&c.h.heap);
    EXPECT_EQ((size_t)0, c.h.finalisers());
  }

  for(size_t i = 0; i < count; i++)
    EXPECT_EQ((size_t)1, link_runs[i]) << "link " << i;
}
}

// Every chain of two or three links, each in one of the first five small size
// classes or the large list, runs each link's finaliser once, both when the
// heap's finalisers are run and when the heap is destroyed. A chunk in size
// class 4 holds two objects, so some of these chains leave a pending link in a
// full chunk.
TEST(Heap, EveryShortFinaliserChainRunsEachLinkOnce)
{
  const size_t kinds[] = {0, 1, 2, 3, 4, LINK_LARGE};
  const size_t kind_count = sizeof(kinds) / sizeof(kinds[0]);
  link_fills_its_chunk = false;

  for(size_t count = 2; count <= 3; count++)
  {
    size_t chains = 1;
    for(size_t i = 0; i < count; i++)
      chains *= kind_count;

    for(size_t chain = 0; chain < chains; chain++)
    {
      size_t rest = chain;
      for(size_t i = 0; i < count; i++)
      {
        link_kinds[i] = kinds[rest % kind_count];
        rest /= kind_count;
      }

      for(bool destroy : {false, true})
      {
        SCOPED_TRACE(testing::Message() << "chain " << chain << " of "
          << count << " links, destroy " << destroy);
        run_chain(count, destroy);
      }
    }
  }
}

// Each link's finaliser allocates the next link, in the same size class, and
// then fills the next link's chunk, so the chunk moves to the full list while
// the next link's finaliser is pending.
TEST(Heap, FinaliserChainThatFillsItsChunkRunsEachLinkOnce)
{
  link_fills_its_chunk = true;
  for(size_t i = 0; i < 3; i++)
    link_kinds[i] = 0;

  for(bool destroy : {false, true})
  {
    SCOPED_TRACE(testing::Message() << "destroy " << destroy);
    run_chain(3, destroy);
    EXPECT_EQ((size_t)2, link_chunks_filled);
  }

  link_fills_its_chunk = false;
}

namespace
{
pony_actor_t* final_saw_current;
pony_actor_t* final_alloc_owner;

// Records the current actor, and the owner of an object it allocates the way
// compiled code does.
void final_records_current(void*)
{
  pony_ctx_t* ctx = pony_ctx();
  final_saw_current = ctx->current;

  void* q = pony_alloc_small_final(ctx, 0);
  *(pony_type_t**)q = &type_last;
  chain_last = q;
  ponyint_pagemap_get(q, &final_alloc_owner);
}
_pony_type_t type_records_current = [] {
  _pony_type_t t{};
  t.final = final_records_current;
  return t;
}();

void dispatch_nothing(pony_ctx_t* ctx, pony_actor_t* self, pony_msg_t* msg)
{
  (void)ctx;
  (void)self;
  (void)msg;
}
_pony_type_t destroyed_actor_type =
  test_type((uint32_t)sizeof(pony_actor_t), nullptr, dispatch_nothing, 0);
}

// Destroying an actor while another actor is current runs the destroyed
// actor's pending finalisers as the destroyed actor, so their allocations go to
// its heap. The other actor is current again afterwards.
TEST(Heap, ActorDestroyRunsPendingFinalisersAsTheActor)
{
  ponyint_register_thread();
  pony_ctx_t* ctx = pony_ctx();
  memset(chain_runs, 0, sizeof(chain_runs));
  final_saw_current = NULL;
  final_alloc_owner = NULL;

  pony_actor_t* other = pony_create(ctx, &destroyed_actor_type, true);
  pony_actor_t* actor = pony_create(ctx, &destroyed_actor_type, true);
  void* p = ponyint_heap_alloc(actor, &actor->heap, sizeclass_size(1),
    TRACK_ALL_FINALISERS);
  *(pony_type_t**)p = &type_records_current;
  chain_last = p;

  ctx->current = other;
  ponyint_destroy(actor);
  EXPECT_EQ(actor, final_saw_current);
  EXPECT_EQ(actor, final_alloc_owner);
  EXPECT_EQ((size_t)1, chain_runs[3]);
  EXPECT_EQ(other, ctx->current);

  ctx->current = NULL;
  ponyint_destroy(other);
  ponyint_unregister_thread();
}
