#define PONY_WANT_ATOMIC_DEFS

#include "mpmcq.h"
#include "../sched/cpu.h"
#include <ponyassert.h>

#ifdef USE_VALGRIND
#include <valgrind/helgrind.h>
#endif

void ponyint_mpmcq_init(mpmcq_t* q)
{
  atomic_store_explicit(&q->front, NULL, memory_order_relaxed);
  atomic_store_explicit(&q->back, &q->front, memory_order_relaxed);
}

void ponyint_mpmcq_destroy(mpmcq_t* q)
{
  (void)q;
}

bool ponyint_mpmcq_is_empty(mpmcq_t* q)
{
  // `back == &front` exactly when the queue is empty: a push moves `back` off
  // `&front` before it writes `front`, and a consumer sets `back` to `&front`
  // only when it removes the last element. Acquire orders a consumer's later
  // reads of the queue after the push that made it non-empty.
  return atomic_load_explicit(&q->back, memory_order_acquire) == &q->front;
}

void ponyint_mpmcq_push(mpmcq_t* q, mpmcq_link_t* link)
{
#if !defined(PONY_NDEBUG) || defined(PONY_ALWAYS_ASSERT)
  bool was_queued = atomic_exchange_explicit(&link->queued, true,
    memory_order_relaxed);
  pony_assert(!was_queued);
#endif

  atomic_store_explicit(&link->next, NULL, memory_order_relaxed);

#ifdef USE_VALGRIND
  ANNOTATE_HAPPENS_BEFORE(&q->back);
#endif

  // Release publishes `link->next` and the pusher's earlier writes to the
  // next thread that exchanges `back`. Acquire orders this push after the
  // previous push, or after the consumer that last reset `back` to `&front`.
  PONY_ATOMIC(mpmcq_link_t*)* prev = atomic_exchange_explicit(&q->back,
    &link->next, memory_order_acq_rel);

#ifdef USE_VALGRIND
  ANNOTATE_HAPPENS_AFTER(&q->back);
#endif

  // `prev` is `&q->front` or the previous last element's `next`. When it is an
  // element's `next`, that element can't be popped before this store: a
  // consumer that reads its `next` as NULL must CAS `back` from that `next` to
  // `&front`, and `back` no longer points there, so the CAS fails. Release
  // pairs with the consumer's acquire read of `front` or `next`.
#ifdef USE_VALGRIND
  ANNOTATE_HAPPENS_BEFORE(prev);
#endif
  atomic_store_explicit(prev, link, memory_order_release);
}

/** One attempt to pop.
 *
 * Returns the first element, or NULL. On NULL, *retry is false when the queue
 * was empty, and true when the attempt must be repeated: another consumer had
 * claimed the queue by exchanging `front` to NULL, a push into the empty queue
 * had not yet written `front`, or a push was still linking an element after
 * the only one.
 */
static mpmcq_link_t* mpmcq_try_pop(mpmcq_t* q, bool* retry)
{
  *retry = false;

  if(ponyint_mpmcq_is_empty(q))
    return NULL;

  *retry = true;

  // Claim the queue by exchanging `front` to NULL. Only the claim holder reads
  // `first->next`, so no consumer reads an element that is not on the queue.
  mpmcq_link_t* first = NULL;

  if(atomic_load_explicit(&q->front, memory_order_relaxed) != NULL)
    first = atomic_exchange_explicit(&q->front, NULL, memory_order_acquire);

  if(first == NULL)
    return NULL;

#ifdef USE_VALGRIND
  ANNOTATE_HAPPENS_AFTER(&q->front);
#endif

  mpmcq_link_t* next = atomic_load_explicit(&first->next,
    memory_order_acquire);

  if(next != NULL)
  {
#ifdef USE_VALGRIND
    ANNOTATE_HAPPENS_AFTER(&first->next);
    ANNOTATE_HAPPENS_BEFORE(&q->front);
#endif
    // Give up the claim, with `next` as the new front.
    atomic_store_explicit(&q->front, next, memory_order_release);
  } else {
    // `first` is the last element unless a push has already moved `back` past
    // it. Set `back` to `&front` to empty the queue.
    PONY_ATOMIC(mpmcq_link_t*)* expected = &first->next;

#ifdef USE_VALGRIND
    ANNOTATE_HAPPENS_BEFORE(&q->back);
#endif

    if(!atomic_compare_exchange_strong_explicit(&q->back, &expected,
      &q->front, memory_order_acq_rel, memory_order_relaxed))
    {
      // A push is linking an element after `first`. Give up the claim, with
      // `first` still at the front.
#ifdef USE_VALGRIND
      ANNOTATE_HAPPENS_BEFORE(&q->front);
#endif
      atomic_store_explicit(&q->front, first, memory_order_release);
      return NULL;
    }
  }

#if !defined(PONY_NDEBUG) || defined(PONY_ALWAYS_ASSERT)
  atomic_store_explicit(&first->queued, false, memory_order_relaxed);
#endif

  *retry = false;
  return first;
}

mpmcq_link_t* ponyint_mpmcq_pop(mpmcq_t* q)
{
  bool retry;

  while(true)
  {
    mpmcq_link_t* first = mpmcq_try_pop(q, &retry);

    if(!retry)
      return first;

    ponyint_cpu_relax();
  }
}
