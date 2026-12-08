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
  // element's `next`, that element can't be taken before this store: a
  // consumer that reads its `next` as NULL must CAS `back` from that `next` to
  // `&front`, and `back` no longer points there, so the CAS fails. Release
  // pairs with the consumer's acquire read of `front` or `next`.
#ifdef USE_VALGRIND
  ANNOTATE_HAPPENS_BEFORE(prev);
#endif
  atomic_store_explicit(prev, link, memory_order_release);
}

/** Claims the queue by exchanging `front` to NULL.
 *
 * Returns the first element, or NULL. On NULL, *retry is false when the queue
 * was empty, and true when the attempt must be repeated: another consumer held
 * the claim, or a push into the empty queue had not yet written `front`.
 *
 * On success *retry is left true, and the caller holds the claim until it
 * gives it back with mpmcq_release or mpmcq_take_last.
 *
 * Only the claim holder reads the `next` of elements it has not taken, so no
 * consumer reads an element that is not on the queue.
 */
static mpmcq_link_t* mpmcq_claim(mpmcq_t* q, bool* retry)
{
  *retry = false;

  if(ponyint_mpmcq_is_empty(q))
    return NULL;

  *retry = true;

  mpmcq_link_t* first = NULL;

  if(atomic_load_explicit(&q->front, memory_order_relaxed) != NULL)
    first = atomic_exchange_explicit(&q->front, NULL, memory_order_acquire);

#ifdef USE_VALGRIND
  if(first != NULL)
    ANNOTATE_HAPPENS_AFTER(&q->front);
#endif

  return first;
}

/** Gives up the claim, with `new_front` as the queue's first element. */
static void mpmcq_release(mpmcq_t* q, mpmcq_link_t* new_front)
{
#ifdef USE_VALGRIND
  ANNOTATE_HAPPENS_BEFORE(&q->front);
#endif
  atomic_store_explicit(&q->front, new_front, memory_order_release);
}

/** Takes `first`, which the caller claimed and whose `next` it read as NULL.
 *
 * `first` is the last element unless a push has already moved `back` past it.
 * Returns true after setting `back` to `&front`, which empties the queue.
 * Returns false when a push is linking an element after `first`: the claim is
 * given up with `first` still at the front, and the caller must retry.
 */
static bool mpmcq_take_last(mpmcq_t* q, mpmcq_link_t* first)
{
  PONY_ATOMIC(mpmcq_link_t*)* expected = &first->next;

#ifdef USE_VALGRIND
  ANNOTATE_HAPPENS_BEFORE(&q->back);
#endif

  if(!atomic_compare_exchange_strong_explicit(&q->back, &expected,
    &q->front, memory_order_acq_rel, memory_order_relaxed))
  {
    mpmcq_release(q, first);
    return false;
  }

  return true;
}

/** Marks a taken element as off the queue, for the push assertion. */
static void mpmcq_unmark(mpmcq_link_t* link)
{
#if !defined(PONY_NDEBUG) || defined(PONY_ALWAYS_ASSERT)
  atomic_store_explicit(&link->queued, false, memory_order_relaxed);
#else
  (void)link;
#endif
}

/** One attempt to pop.
 *
 * Returns the first element, or NULL. On NULL, *retry is false when the queue
 * was empty, and true when the attempt must be repeated: another consumer held
 * the claim, a push into the empty queue had not yet written `front`, or a
 * push was still linking an element after the only one.
 */
static mpmcq_link_t* mpmcq_try_pop(mpmcq_t* q, bool* retry)
{
  mpmcq_link_t* first = mpmcq_claim(q, retry);

  if(first == NULL)
    return NULL;

  mpmcq_link_t* next = atomic_load_explicit(&first->next,
    memory_order_acquire);

  if(next != NULL)
  {
#ifdef USE_VALGRIND
    ANNOTATE_HAPPENS_AFTER(&first->next);
#endif
    mpmcq_release(q, next);
  } else if(!mpmcq_take_last(q, first)) {
    return NULL;
  }

  mpmcq_unmark(first);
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

/** One attempt to steal half.
 *
 * Returns a chain as ponyint_mpmcq_steal_half does, or NULL with *retry set as
 * mpmcq_try_pop sets it.
 */
static mpmcq_link_t* mpmcq_try_steal_half(mpmcq_t* q, bool* retry)
{
  mpmcq_link_t* first = mpmcq_claim(q, retry);

  if(first == NULL)
    return NULL;

  mpmcq_link_t* cur = atomic_load_explicit(&first->next,
    memory_order_acquire);

  if(cur == NULL)
  {
    if(!mpmcq_take_last(q, first))
      return NULL;

    mpmcq_unmark(first);
    *retry = false;
    return first;
  }

#ifdef USE_VALGRIND
  ANNOTATE_HAPPENS_AFTER(&first->next);
#endif

  // Collect elements that have a successor. The last element's `next`, which
  // `back` points at, is NULL, so that element is never collected, and no
  // push can write the `next` of a collected element. The loads must be
  // acquire: an element pushed after the claim began is published to this
  // thread only by the release store of its predecessor's `next`.
  mpmcq_link_t* takeable[MPMCQ_STEAL_HALF_WALK];
  uint32_t t = 1;
  takeable[0] = first;

  while(t < MPMCQ_STEAL_HALF_WALK)
  {
    mpmcq_link_t* after = atomic_load_explicit(&cur->next,
      memory_order_acquire);

    if(after == NULL)
      break;

#ifdef USE_VALGRIND
    ANNOTATE_HAPPENS_AFTER(&cur->next);
#endif
    takeable[t++] = cur;
    cur = after;
  }

  // Take the first half, rounding up. The queue keeps the rest and `cur`.
  uint32_t take = (t + 1) / 2;
  mpmcq_link_t* new_front = (take < t) ? takeable[take] : cur;

  // End the chain at the last taken element. No other thread reads that
  // field: the element is off the queue once the claim is given up.
  atomic_store_explicit(&takeable[take - 1]->next, NULL, memory_order_relaxed);

  for(uint32_t i = 0; i < take; i++)
    mpmcq_unmark(takeable[i]);

  mpmcq_release(q, new_front);

  *retry = false;
  return first;
}

mpmcq_link_t* ponyint_mpmcq_steal_half(mpmcq_t* q)
{
  bool retry;

  while(true)
  {
    mpmcq_link_t* first = mpmcq_try_steal_half(q, &retry);

    if(!retry)
      return first;

    ponyint_cpu_relax();
  }
}

mpmcq_link_t* ponyint_mpmcq_chain_next(mpmcq_link_t* link)
{
  // Only the thread that took the chain calls this. That thread wrote
  // `link->next`, or read it under its claim, so a relaxed load returns it.
  return atomic_load_explicit(&link->next, memory_order_relaxed);
}
