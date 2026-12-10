#define PONY_WANT_ATOMIC_DEFS

#include "messageq.h"
#include "../mem/pool.h"
#include "ponyassert.h"
#include <string.h>

#include "../sched/annotate.h"

#ifndef PONY_NDEBUG

static size_t messageq_size_debug(messageq_t* q)
{
  pony_msg_t* tail = q->tail;
  size_t count = 0;

  while(atomic_load_explicit(&tail->next, memory_order_relaxed) != NULL)
  {
    count++;
    tail = atomic_load_explicit(&tail->next, memory_order_relaxed);
  }

  return count;
}

#endif

// The first half of a push: makes `last` the head. Returns the old head with
// its empty bit; until messageq_push_link runs, a consumer sees the queue end
// at the old head.
static inline pony_msg_t* messageq_push_swap(messageq_t* q, pony_msg_t* last)
{
  atomic_store_explicit(&last->next, NULL, memory_order_relaxed);

  // acq_rel on the exchange:
  //  - release: orders the store to last->next above before the exchange, and
  //    before any thread that later acquires q->head.
  //  - acquire: establishes happens-before with the previous owner's
  //    ponyint_messageq_markempty release-CAS on q->head (or with an earlier
  //    push's release on q->head), so any later consumer of this actor sees
  //    the previous owner's writes to q->tail without relying on C11 release-
  //    sequence extension through read-modify-writes.
  return atomic_exchange_explicit(&q->head, last, memory_order_acq_rel);
}

// The second half of a push: links the old head to `first`, which makes the
// pushed messages reachable from the tail.
static inline void messageq_push_link(pony_msg_t* prev, pony_msg_t* first)
{
  PONY_HAPPENS_BEFORE(&prev->next);
  // Release so ponyint_actor_messageq_pop's acquire load of tail->next
  // synchronises with the stores above.
  atomic_store_explicit(&prev->next, first, memory_order_release);
}

static inline pony_msg_t* untagged(pony_msg_t* head)
{
  return (pony_msg_t*)((uintptr_t)head & ~(uintptr_t)1);
}

static bool messageq_push(messageq_t* q, pony_msg_t* first, pony_msg_t* last)
{
  pony_msg_t* prev = messageq_push_swap(q, last);
  messageq_push_link(untagged(prev), first);
  return ((uintptr_t)prev & 1) != 0;
}

static bool messageq_push_single(messageq_t* q,
  pony_msg_t* first, pony_msg_t* last)
{
  // The caller promises a single producer, but a plain store on q->head would
  // not extend a prior release sequence on it, which would break the
  // happens-before chain from the previous owner's markempty to the next
  // consumer. So this takes the same acq_rel exchange as any push.
  return messageq_push(q, first, last);
}

void ponyint_messageq_init(messageq_t* q)
{
  pony_msg_t* stub = POOL_ALLOC(pony_msg_t);
  stub->index = POOL_INDEX(sizeof(pony_msg_t));
  atomic_store_explicit(&stub->next, NULL, memory_order_relaxed);

  atomic_store_explicit(&q->head, (pony_msg_t*)((uintptr_t)stub | 1),
    memory_order_relaxed);
  q->tail = stub;

#ifndef PONY_NDEBUG
  messageq_size_debug(q);
#endif
}

void ponyint_messageq_destroy(messageq_t* q, bool maybe_non_empty)
{
  pony_msg_t* tail = q->tail;

  // If maybe_non_empty is set to true, we take it to mean that the caller
  // doesn't care if the queue is non-empty (i.e. a memory leak), such as
  // when the ASIO thread is destroying its queue at program termination.
  // That is, the queue may sometimes be non-empty in those cases, but the
  // otherwise memory leak is not a problem because the program is terminating.
  (void)maybe_non_empty;
  pony_assert(maybe_non_empty || (
    (((uintptr_t)atomic_load_explicit(&q->head, memory_order_acquire) &
    ~(uintptr_t)1)) == (uintptr_t)tail));

  PONY_HAPPENS_BEFORE_FORGET_ALL(tail);

  ponyint_pool_free(tail->index, tail);
  atomic_store_explicit(&q->head, NULL, memory_order_relaxed);
  q->tail = NULL;
}

bool ponyint_actor_messageq_push(messageq_t* q, pony_msg_t* first,
  pony_msg_t* last)
{
  return messageq_push(q, first, last);
}

bool ponyint_thread_messageq_push(messageq_t* q, pony_msg_t* first,
  pony_msg_t* last)
{
  return messageq_push(q, first, last);
}

bool ponyint_actor_messageq_push_single(messageq_t* q,
  pony_msg_t* first, pony_msg_t* last)
{
  return messageq_push_single(q, first, last);
}

bool ponyint_thread_messageq_push_single(messageq_t* q,
  pony_msg_t* first, pony_msg_t* last)
{
  return messageq_push_single(q, first, last);
}

pony_msg_t* ponyint_actor_messageq_pop(messageq_t* q)
{
  pony_msg_t* tail = q->tail;
  pony_msg_t* next = atomic_load_explicit(&tail->next, memory_order_acquire);

  if(next != NULL)
  {
    q->tail = next;
    atomic_thread_fence(memory_order_acquire);
    PONY_HAPPENS_AFTER(&tail->next);
    PONY_HAPPENS_BEFORE_FORGET_ALL(tail);
    ponyint_pool_free(tail->index, tail);
  }

  return next;
}

pony_msg_t* ponyint_thread_messageq_pop(messageq_t* q)
{
  pony_msg_t* tail = q->tail;
  pony_msg_t* next = atomic_load_explicit(&tail->next, memory_order_relaxed);

  if(next != NULL)
  {
    q->tail = next;
    atomic_thread_fence(memory_order_acquire);
    PONY_HAPPENS_AFTER_FENCE(&tail->next);
    PONY_HAPPENS_BEFORE_FORGET_ALL(tail);
    ponyint_pool_free(tail->index, tail);
  }

  return next;
}

bool ponyint_messageq_markempty(messageq_t* q)
{
  pony_msg_t* tail = q->tail;
  pony_msg_t* head = atomic_load_explicit(&q->head, memory_order_acquire);

  if(((uintptr_t)head & 1) != 0)
    return true;

  if(head != tail)
    return false;

  head = (pony_msg_t*)((uintptr_t)head | 1);

  PONY_HAPPENS_BEFORE(&q->head);
  return atomic_compare_exchange_strong_explicit(&q->head, &tail, head,
    memory_order_acq_rel, memory_order_acquire);
}

bool ponyint_messageq_isempty(messageq_t* q)
{
  pony_msg_t* tail = q->tail;
  pony_msg_t* head = atomic_load_explicit(&q->head, memory_order_acquire);

  if(((uintptr_t)head & 1) != 0)
    return true;

  return head == tail;
}

pony_msg_t* ponyint_messageq_start_push_for_test(messageq_t* q, pony_msg_t* m)
{
  return untagged(messageq_push_swap(q, m));
}

void ponyint_messageq_finish_push_for_test(pony_msg_t* prev, pony_msg_t* m)
{
  messageq_push_link(prev, m);
}
