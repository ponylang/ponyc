#define PONY_WANT_ATOMIC_DEFS

#include "pool.h"
#include "alloc.h"
#include "../ds/fun.h"
#include "../sched/cpu.h"
#include "ponyassert.h"
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include <platform.h>
#include <pony/detail/atomics.h>

#ifdef POOL_USE_MEMALIGN

static void* memalign_or_abort(size_t align, size_t size)
{
  void* p;
  int code = posix_memalign(&p, align, size);

  if(code != 0)
  {
    fprintf(stderr, "out of memory: %s (tried to allocate " __zu " bytes)\n",
      strerror(code), size);
    pony_assert(0);
    abort();
  }

  return p;
}

void* ponyint_pool_alloc(size_t index)
{
  size_t size = POOL_SIZE(index);
  size_t align = size < POOL_ALIGN ? POOL_MEMALIGN_MIN_ALIGN : POOL_ALIGN;
  return memalign_or_abort(align, size);
}

void ponyint_pool_free(size_t index, void* p)
{
  (void)index;
  pony_assert(index < POOL_COUNT);

  free(p);
}

static void* pool_alloc_size(size_t size)
{
  return memalign_or_abort(POOL_ALIGN, size);
}

void* ponyint_pool_alloc_size(size_t size)
{
  size_t index = ponyint_pool_index(size);

  if(index < POOL_COUNT)
    return ponyint_pool_alloc(index);

  size = ponyint_pool_adjust_size(size);
  void* p = pool_alloc_size(size);

  return p;
}

static void pool_free_size(size_t size, void* p)
{
  free(p);
  (void)size;
}

void ponyint_pool_free_size(size_t size, void* p)
{
  size_t index = ponyint_pool_index(size);

  if(index < POOL_COUNT)
    return ponyint_pool_free(index, p);

  size = ponyint_pool_adjust_size(size);
  pool_free_size(size, p);
}

void* ponyint_pool_realloc_size(size_t old_size, size_t new_size, void* p)
{
  // Can only reuse the old pointer if the old index/adjusted size is equal to
  // the new one, not greater.

  if(p == NULL)
    return ponyint_pool_alloc_size(new_size);

  size_t old_index = ponyint_pool_index(old_size);
  size_t new_index = ponyint_pool_index(new_size);
  size_t old_adj_size = 0;

  // Computed for every path: the free at the end of the function needs it
  // whenever the old block was larger than POOL_MAX, whichever branch the
  // new size takes below.
  if(old_index >= POOL_COUNT)
    old_adj_size = ponyint_pool_adjust_size(old_size);

  void* new_p;

  if(new_index < POOL_COUNT)
  {
    if(old_index == new_index)
      return p;

    new_p = ponyint_pool_alloc(new_index);
  } else {
    size_t new_adj_size = ponyint_pool_adjust_size(new_size);

    if((old_index >= POOL_COUNT) && (old_adj_size == new_adj_size))
      return p;

    new_p = pool_alloc_size(new_adj_size);
  }

  memcpy(new_p, p, old_size < new_size ? old_size : new_size);

  if(old_index < POOL_COUNT)
    ponyint_pool_free(old_index, p);
  else
    pool_free_size(old_adj_size, p);

  return new_p;
}

void ponyint_pool_thread_cleanup()
{
}

/* The suspend-and-drain interface is arena-only: this backend has no
 * inboxes, so these are no-ops.
 */
void ponyint_pool_suspend_flush()
{
}

void ponyint_pool_return_idle()
{
}

void ponyint_pool_set_memory_profile(uint32_t rung)
{
  (void)rung;
}

void* ponyint_pool_base(void* p)
{
  (void)p;
  return NULL;
}

bool ponyint_pool_size_in_arena(size_t size)
{
  (void)size;
  return false;
}

void ponyint_pool_drain()
{
}

#endif
