#define PONY_WANT_ATOMIC_DEFS

#include "event.h"
#include "asio.h"
#include "../actor/actor.h"
#include "../mem/pool.h"
#include "../sched/scheduler.h"
#include "ponyassert.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static size_t eventmap_hash(asio_event_t* ev)
{
  return ponyint_hash_ptr(ev);
}

static bool eventmap_cmp(asio_event_t* a, asio_event_t* b)
{
  return a == b;
}

DEFINE_HASHMAP(ponyint_asio_eventmap, asio_eventmap_t, asio_event_t,
  eventmap_hash, eventmap_cmp, NULL);

bool ponyint_asio_eventset_contains(asio_eventset_t* set, asio_event_t* ev)
{
  if(ev == NULL)
    return false;

  for(size_t i = 0; i < ASIO_EVENTSET_INLINE; i++)
  {
    if(set->few[i] == ev)
      return true;
  }

  if(set->more == NULL)
    return false;

  size_t index = HASHMAP_UNKNOWN;
  return ponyint_asio_eventmap_get(set->more, ev, &index) != NULL;
}

void ponyint_asio_eventset_add(asio_eventset_t* set, asio_event_t* ev)
{
  pony_assert(ev != NULL);
  pony_assert(!ponyint_asio_eventset_contains(set, ev));

  for(size_t i = 0; i < ASIO_EVENTSET_INLINE; i++)
  {
    if(set->few[i] == NULL)
    {
      set->few[i] = ev;
      return;
    }
  }

  if(set->more == NULL)
  {
    set->more = POOL_ALLOC(asio_eventmap_t);
    memset(set->more, 0, sizeof(asio_eventmap_t));
  }

  ponyint_asio_eventmap_put(set->more, ev);
}

void ponyint_asio_eventset_remove(asio_eventset_t* set, asio_event_t* ev)
{
  // Removing NULL changes nothing: it can only match a slot that is empty.
  for(size_t i = 0; i < ASIO_EVENTSET_INLINE; i++)
  {
    if(set->few[i] == ev)
    {
      set->few[i] = NULL;
      return;
    }
  }

  if(set->more == NULL)
    return;

  ponyint_asio_eventmap_remove(set->more, ev);

  // An actor that had many events for a short time does not keep the map.
  if(ponyint_asio_eventmap_size(set->more) == 0)
  {
    ponyint_asio_eventmap_destroy(set->more);
    POOL_FREE(asio_eventmap_t, set->more);
    set->more = NULL;
  }
}

size_t ponyint_asio_eventset_size(asio_eventset_t* set)
{
  size_t count = 0;

  for(size_t i = 0; i < ASIO_EVENTSET_INLINE; i++)
  {
    if(set->few[i] != NULL)
      count++;
  }

  if(set->more != NULL)
    count += ponyint_asio_eventmap_size(set->more);

  return count;
}

void ponyint_asio_eventset_destroy(asio_eventset_t* set)
{
  if(set->more != NULL)
  {
    ponyint_asio_eventmap_destroy(set->more);
    POOL_FREE(asio_eventmap_t, set->more);
  }

  memset(set, 0, sizeof(asio_eventset_t));
}

// Whether ev is in actor's set. Compares the pointer only.
static bool actor_owns(pony_actor_t* actor, asio_event_t* ev)
{
  asio_eventset_t* set = actor->asio_events;
  return (set != NULL) && ponyint_asio_eventset_contains(set, ev);
}

bool ponyint_asio_event_owned(asio_event_t* ev)
{
  if(ev == NULL)
    return false;

  pony_actor_t* current = ponyint_sched_current_actor();

  if(current == NULL)
    return false;

  return actor_owns(current, ev);
}

void ponyint_asio_event_received(pony_actor_t* actor, pony_msg_t* msg)
{
  // A message the runtime did not send can be shorter than a notification.
  // The runtime allocates every notification with this index.
  if(msg->index != POOL_INDEX(sizeof(asio_msg_t)))
    return;

  asio_msg_t* m = (asio_msg_t*)msg;

  if((m->flags != ASIO_DISPOSABLE) || !actor_owns(actor, m->event))
    return;

  if(ponyint_asio_event_disposable_msg(m->event) == msg)
    m->event->disposed = true;
}

bool ponyint_asio_event_subscribed(asio_event_t* ev)
{
  return ponyint_asio_event_owned(ev) && !ev->unsubscribed;
}

PONY_API asio_event_t* pony_asio_event_create(int fd, uint32_t flags,
  uint64_t nsec, bool noisy)
{
  if((flags == ASIO_DISPOSABLE) || (flags == ASIO_DESTROYED))
    return NULL;

#if defined(USE_SYSTEMATIC_TESTING)
  // Systematic testing runs without the ASIO thread so that execution stays
  // deterministic: the ASIO thread does external I/O, which a seeded scheduler
  // interleaving cannot control. Registering any I/O event is therefore
  // unsupported. Fail loudly rather than silently dropping the event, so a
  // program that expects I/O to work under systematic testing is told plainly
  // that it cannot.
  (void)fd;
  (void)nsec;
  (void)noisy;
  fprintf(stderr, "systematic testing: this program tried to register an I/O "
    "event (socket, stdin, process, signal, or timer), but I/O is not available "
    "under systematic testing. The ASIO thread is not run so that execution "
    "stays deterministic. Remove the I/O or build without "
    "use=systematic_testing.\n");
  pony_assert(0);
  abort();
#else

  pony_actor_t* owner = ponyint_sched_current_actor();

  if(owner == NULL)
    return NULL;

  pony_type_t* type = *(pony_type_t**)owner;
  uint32_t msg_id = type->event_notify;

  if(msg_id == (uint32_t)-1)
    return NULL;

  // An actor that is being destroyed is freed before a notification could
  // reach it. Once the asio system has stopped, nothing would ever send the
  // ASIO_DISPOSABLE that lets the owner destroy the event.
  if(ponyint_actor_pendingdestroy(owner) ||
    (ponyint_asio_get_backend() == NULL))
    return NULL;

  asio_event_t* ev = POOL_ALLOC(asio_event_t);

  ev->magic = ev;
  ev->owner = owner;
  ev->msg_id = msg_id;
  ev->fd = fd;
  ponyint_asio_event_set_flags(ev, flags);
  ev->noisy = noisy;
  ev->unsubscribed = false;
  ponyint_asio_event_set_nsec(ev, nsec);
  ponyint_asio_event_set_writeable(ev, false);
  ponyint_asio_event_set_readable(ev, false);
  ponyint_asio_event_set_disposable_msg(ev, NULL);
  ev->disposed = false;

#ifdef PLATFORM_IS_WINDOWS
  ev->timer = NULL;
  ponyint_asio_event_set_removing(ev, false);
  ev->proc_wait = NULL;
  ev->next = NULL;
#endif

  if(owner->asio_events == NULL)
  {
    asio_eventset_t* set = POOL_ALLOC(asio_eventset_t);
    memset(set, 0, sizeof(asio_eventset_t));
    owner->asio_events = set;
  }

  ponyint_asio_eventset_add(owner->asio_events, ev);

  // The event is effectively being sent to another thread, so mark it here.
  // Null destination: this is not a self-send, so nothing should be pinned.
  pony_ctx_t* ctx = pony_ctx();
  pony_gc_send(ctx, NULL);
  pony_traceknown(ctx, owner, type, PONY_TRACE_OPAQUE);
  pony_send_done(ctx);

  ponyint_asio_event_subscribe(ev);
  return ev;
#endif
}

PONY_API void pony_asio_event_destroy(asio_event_t* ev)
{
  if(!ponyint_asio_event_owned(ev))
    return;

  // The owner has not received the event's last notification, so the asio
  // thread can still use the event.
  if(!ev->disposed)
  {
    pony_assert(0);
    return;
  }

  if(ev->noisy)
  {
    uint64_t old_count = ponyint_asio_noisy_remove();
    // tell scheduler threads that asio has no noisy actors
    // if the old_count was 1
    if (old_count == 1)
      ponyint_sched_unnoisy_asio(pony_scheduler_index());

    ev->noisy = false;
  }

  ponyint_asio_event_set_flags(ev, ASIO_DESTROYED);

  // When we let go of an event, we treat it as if we had received it back from
  // the asio thread.
  pony_ctx_t* ctx = pony_ctx();
  pony_gc_recv(ctx);
  pony_traceunknown(ctx, ev->owner, PONY_TRACE_OPAQUE);
  pony_recv_done(ctx);

  ponyint_asio_eventset_remove(ev->owner->asio_events, ev);

  POOL_FREE(asio_event_t, ev);
}

PONY_API int pony_asio_event_fd(asio_event_t* ev)
{
  if(!ponyint_asio_event_owned(ev))
    return -1;

  return ev->fd;
}

PONY_API bool pony_asio_event_get_disposable(asio_event_t* ev)
{
  if(!ponyint_asio_event_owned(ev))
    return false;

  return (ponyint_asio_event_flags(ev) == ASIO_DISPOSABLE);
}

PONY_API bool pony_asio_event_get_writeable(asio_event_t* ev)
{
  if(!ponyint_asio_event_owned(ev))
    return false;

  return ponyint_asio_event_writeable(ev);
}

PONY_API void pony_asio_event_set_writeable(asio_event_t* ev, bool writeable)
{
  if(ponyint_asio_event_owned(ev))
    ponyint_asio_event_set_writeable(ev, writeable);
}

PONY_API bool pony_asio_event_get_readable(asio_event_t* ev)
{
  if(!ponyint_asio_event_owned(ev))
    return false;

  return ponyint_asio_event_readable(ev);
}

PONY_API void pony_asio_event_set_readable(asio_event_t* ev, bool readable)
{
  if(ponyint_asio_event_owned(ev))
    ponyint_asio_event_set_readable(ev, readable);
}

PONY_API uint64_t pony_asio_event_nsec(asio_event_t* ev)
{
  if(!ponyint_asio_event_owned(ev))
    return 0;

  return ponyint_asio_event_nsec(ev);
}

void ponyint_asio_event_send(asio_event_t* ev, uint32_t flags, uint32_t arg)
{
  // The caller must be a thread the runtime has registered:
  // ponyint_sendv_inject and pony_scheduler_index need a pony_ctx.
  pony_actor_t* owner = ev->owner;
  asio_msg_t* m = (asio_msg_t*)pony_alloc_msg(POOL_INDEX(sizeof(asio_msg_t)),
    ev->msg_id);
  m->event = ev;
  m->flags = flags;
  m->arg = arg;

  // Nothing below reads the event: once its owner takes this message off its
  // queue, the owner can destroy the event.
  if(flags == ASIO_DISPOSABLE)
    ponyint_asio_event_set_disposable_msg(ev, &m->msg);

  // ASIO messages technically are application messages, but they are not
  // covered by backpressure. We send the message via a mechanism that will put
  // an unscheduled actor onto the global inject queue for any actor to pick up.
  ponyint_sendv_inject(owner, &m->msg);

  // maybe activate a scheduler thread if they've all gone passive
  ponyint_sched_activate_if_all_passive(pony_scheduler_index());
}
