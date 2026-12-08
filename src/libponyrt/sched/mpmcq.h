#ifndef sched_mpmcq_h
#define sched_mpmcq_h

#include <stdint.h>
#include <stdbool.h>
#ifndef __cplusplus
#  include <stdalign.h>
#endif
#include <platform.h>
#include <pony/detail/atomics.h>

PONY_EXTERN_C_BEGIN

typedef struct mpmcq_link_t mpmcq_link_t;

/** The link an element embeds to go on an mpmcq_t.
 *
 * An element is on at most one queue at a time, and stays there from its push
 * until its pop. Pushing an element that is already queued corrupts the queue:
 * elements behind it are lost. Builds with assertions on fail an assertion on
 * such a push.
 */
struct mpmcq_link_t
{
  PONY_ATOMIC(mpmcq_link_t*) next;
  // Used only when assertions are on. The field exists in every build so that
  // a struct embedding the link has one layout across translation units that
  // differ in whether assertions are on. ponyc sizes actors with
  // PONY_ACTOR_PAD_SIZE (actor/actor.h), which is computed from that layout.
  PONY_ATOMIC(bool) queued;
};

/** An intrusive multiple-producer, multiple-consumer FIFO queue.
 *
 * `back` points at the link pointer that the next push writes: `front` when
 * the queue is empty, otherwise the last element's `next`.
 *
 * A queue must not move after ponyint_mpmcq_init, because `back` can point
 * into it.
 */
typedef struct mpmcq_t
{
  // Separate cache lines reduce contention: pushes mostly write `back`, and
  // pops mostly write `front`.
  alignas(64) PONY_ATOMIC(PONY_ATOMIC(mpmcq_link_t*)*) back;
  alignas(64) PONY_ATOMIC(mpmcq_link_t*) front;
} mpmcq_t;

void ponyint_mpmcq_init(mpmcq_t* q);

/** The queue owns no memory. Elements still on it are not changed. */
void ponyint_mpmcq_destroy(mpmcq_t* q);

void ponyint_mpmcq_push(mpmcq_t* q, mpmcq_link_t* link);

/** Removes and returns the first element, or returns NULL if the queue was
 * empty at some point during the call.
 *
 * While another consumer is popping, or a push is still linking an element,
 * the call spins.
 */
mpmcq_link_t* ponyint_mpmcq_pop(mpmcq_t* q);

/** Returns whether the queue was empty when the call read it. Another thread
 * can push right after, so only a caller that knows no push can be in
 * progress can rely on the answer.
 */
bool ponyint_mpmcq_is_empty(mpmcq_t* q);

PONY_EXTERN_C_END

#endif
