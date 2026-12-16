#ifndef asio_event_h
#define asio_event_h

#include "../pony.h"
#include <platform.h>
#include <stdbool.h>
#include <stdint.h>

PONY_EXTERN_C_BEGIN

/** Definiton of an ASIO event.
 *
 *  Used to carry user defined data for event notifications.
 */
typedef struct asio_event_t
{
  struct asio_event_t* magic;
  pony_actor_t* owner;  /* owning actor */
  uint32_t msg_id;      /* I/O handler (actor message) */
  int fd;               /* file descriptor */

  /* The owning actor's thread and the asio thread both access the atomic_*
   * fields. Use only the ponyint_asio_event_* accessors below. */
  PONY_ATOMIC(uint32_t) atomic_flags;   /* event filter flags */
  bool noisy;                           /* prevents termination? */
  /* The owner has called unsubscribe. Only the owning actor's thread reads or
   * writes this. Once set, the owner's later requests for the event do
   * nothing, so the asio thread never gets a request for an event after the
   * one that ends with ASIO_DISPOSABLE. */
  bool unsubscribed;
  PONY_ATOMIC(bool) atomic_readable;    /* is fd readable? */
  PONY_ATOMIC(bool) atomic_writeable;   /* is fd writeable? */
  PONY_ATOMIC(uint64_t) atomic_nsec;    /* nanoseconds for timers */
  /* The message that carries this event's ASIO_DISPOSABLE notification, or
   * NULL before that notification is sent. The thread that sends it stores
   * the message here, as its last access to the event, before it queues the
   * message. */
  PONY_ATOMIC(pony_msg_t*) atomic_disposable_msg;
  /* The owner has taken that message off its queue, so nothing else uses the
   * event and the owner can destroy it. Only the owning actor's thread reads
   * or writes this. The flags don't show it: on some backends the owner
   * itself sets them to ASIO_DISPOSABLE when it unsubscribes, while its
   * request is still in the asio thread's queue. */
  bool disposed;

#ifdef PLATFORM_IS_WINDOWS
  HANDLE timer;         /* timer handle */
  /* Socket teardown is deferred under the readiness backend: unsubscribe issues
   * a ProcessSocketNotifications REMOVE and sets this marker. While set, the
   * asio thread drops any in-flight readiness packet for this event, and the
   * fd + event are kept alive until the REMOVE packet is seen (which is when
   * the backend closes the fd and sends ASIO_DISPOSABLE). The marker covers
   * only in-flight packets, not re-arm: subscribe/resubscribe/unsubscribe for
   * a socket event are all issued from the owning actor's thread and so are
   * mutually ordered by the actor model -- a re-arm can never race the
   * REMOVE-issuing unsubscribe. A future change that moved re-arm off the actor
   * thread would break that and must revisit this marker. */
  PONY_ATOMIC(bool) atomic_removing;

  /* A process-exit event (ASIO_PROC) waits on the child's process handle via
   * RegisterWaitForSingleObject; proc_wait is that registration, kept so the
   * exit-source teardown can UnregisterWaitEx it. NULL until registered. */
  HANDLE proc_wait;

  /* Intrusive link for the readiness backend's list of the Windows-managed
   * events it owns between subscribe and unsubscribe: the process-exit events
   * and the peeked pipe events. NULL when the event is not on that list. */
  asio_event_t* next;
#endif
} asio_event_t;

#ifdef PONY_WANT_ATOMIC_DEFS
/* Relaxed ordering is enough for these fields. When the owning actor changes
 * one of them for the asio thread to act on, it makes the change before the
 * system call or asio request that makes the asio thread act, and that call
 * or request orders the change. The release store to atomic_disposable_msg
 * (below) orders every access before the owning actor frees the event. The
 * other accesses decide only whether one notification is sent. */
static inline uint32_t ponyint_asio_event_flags(asio_event_t* ev)
{
  return atomic_load_explicit(&ev->atomic_flags, memory_order_relaxed);
}

static inline void ponyint_asio_event_set_flags(asio_event_t* ev,
  uint32_t flags)
{
  atomic_store_explicit(&ev->atomic_flags, flags, memory_order_relaxed);
}

static inline bool ponyint_asio_event_readable(asio_event_t* ev)
{
  return atomic_load_explicit(&ev->atomic_readable, memory_order_relaxed);
}

static inline void ponyint_asio_event_set_readable(asio_event_t* ev,
  bool readable)
{
  atomic_store_explicit(&ev->atomic_readable, readable, memory_order_relaxed);
}

static inline bool ponyint_asio_event_writeable(asio_event_t* ev)
{
  return atomic_load_explicit(&ev->atomic_writeable, memory_order_relaxed);
}

static inline void ponyint_asio_event_set_writeable(asio_event_t* ev,
  bool writeable)
{
  atomic_store_explicit(&ev->atomic_writeable, writeable,
    memory_order_relaxed);
}

static inline uint64_t ponyint_asio_event_nsec(asio_event_t* ev)
{
  return atomic_load_explicit(&ev->atomic_nsec, memory_order_relaxed);
}

static inline void ponyint_asio_event_set_nsec(asio_event_t* ev,
  uint64_t nsec)
{
  atomic_store_explicit(&ev->atomic_nsec, nsec, memory_order_relaxed);
}

/* The store is the sending thread's last access to the event. The owner
 * loads the message when it takes a message for its _event_notify off its
 * queue, and can free the event after a match. Release ordering orders the
 * sending thread's earlier accesses before that. */
static inline pony_msg_t* ponyint_asio_event_disposable_msg(asio_event_t* ev)
{
  return atomic_load_explicit(&ev->atomic_disposable_msg,
    memory_order_acquire);
}

static inline void ponyint_asio_event_set_disposable_msg(asio_event_t* ev,
  pony_msg_t* msg)
{
  atomic_store_explicit(&ev->atomic_disposable_msg, msg,
    memory_order_release);
}

#ifdef PLATFORM_IS_WINDOWS
static inline bool ponyint_asio_event_removing(asio_event_t* ev)
{
  return atomic_load_explicit(&ev->atomic_removing, memory_order_relaxed);
}

static inline void ponyint_asio_event_set_removing(asio_event_t* ev,
  bool removing)
{
  atomic_store_explicit(&ev->atomic_removing, removing, memory_order_relaxed);
}
#endif
#endif

/// Message that carries an event and event flags.
///
/// verify_actor_event_notify in libponyc/verify/fun.c requires an actor's
/// _event_notify to take exactly these fields after the message header. If
/// the fields change and that check does not, an actor reads a notification
/// with the wrong layout.
typedef struct asio_msg_t
{
  pony_msg_t msg;
  asio_event_t* event;
  uint32_t flags;
  uint32_t arg;
} asio_msg_t;

/** Create a new event and subscribe it.
 *
 *  The actor that makes the call owns the event. Returns NULL when:
 *  - flags is ASIO_DISPOSABLE or ASIO_DESTROYED;
 *  - no actor is running on the calling thread;
 *  - that actor has no _event_notify behaviour;
 *  - that actor is being destroyed;
 *  - the asio system has stopped.
 *
 *  A runtime built for systematic testing has no asio thread. After the
 *  check of flags, it aborts instead of returning.
 *
 *  An event is noisy, if it should prevent the runtime system from terminating
 *  based on quiescence.
 */
PONY_API asio_event_t* pony_asio_event_create(int fd, uint32_t flags,
  uint64_t nsec, bool noisy);

/** Whether ev is an event that the actor running on this thread created and
 *  has not destroyed. Compares the pointer only: it does not read *ev.
 */
bool ponyint_asio_event_owned(asio_event_t* ev);

/** Whether ev is owned (see ponyint_asio_event_owned) and its owner has not
 *  called unsubscribe for it.
 */
bool ponyint_asio_event_subscribed(asio_event_t* ev);

/** Records that actor has received an event's ASIO_DISPOSABLE notification,
 *  when msg is that notification. The actor's thread calls this for each
 *  message for the actor's _event_notify that it takes off the actor's queue.
 *  A message with the same contents that the runtime did not send, such as
 *  one the actor sent to itself, changes nothing.
 */
void ponyint_asio_event_received(pony_actor_t* actor, pony_msg_t* msg);

/* The functions below that take an event from Pony code use it only when the
 * calling actor owns it (ponyint_asio_event_owned). For any other pointer,
 * NULL included, each one does nothing. One that returns a value returns the
 * value its comment gives.
 */

/** Deallocates an event after its owner has received the event's
 *  ASIO_DISPOSABLE notification. Before that, a debug runtime asserts and a
 *  release runtime does nothing.
 */
PONY_API void pony_asio_event_destroy(asio_event_t* ev);

/// The event's file descriptor. -1 for an event that is not owned.
PONY_API int pony_asio_event_fd(asio_event_t* ev);

/// The event's timer value. 0 for an event that is not owned.
PONY_API uint64_t pony_asio_event_nsec(asio_event_t* ev);

/// Sends a notification for an event to its owner. Does not check who owns
/// the event. A caller on the owner's thread must make that check first.
void ponyint_asio_event_send(asio_event_t* ev, uint32_t flags, uint32_t arg);

/** Subscribes a newly created event. An event is subscribed once, when it is
 *  created. Each I/O mechanism implements this, setnsec and unsubscribe:
 *  epoll.c, kqueue.c, ...
 */
void ponyint_asio_event_subscribe(asio_event_t* ev);

/** Update an event.
 *
 * Used for timers. Does nothing once the owner has unsubscribed the event.
 */
PONY_API void pony_asio_event_setnsec(asio_event_t* ev, uint64_t nsec);

/** Unsubscribe an event.
 *
 *  A notification that is already on its way to the owner can still arrive.
 *  The last notification for the event has the flags ASIO_DISPOSABLE. The
 *  owner destroys the event when it gets that one. A second unsubscribe of
 *  the same event does nothing.
 */
PONY_API void pony_asio_event_unsubscribe(asio_event_t* ev);

/** Rearm a one-shot socket event. On epoll and Windows, does nothing for an
 *  event that is not one-shot. On every backend, does nothing once the owner
 *  has unsubscribed the event.
 *
 *  Implemented by each platform's I/O backend. The single `resubscribe` plus
 *  the two direction-specific variants form the cross-backend ABI the stdlib
 *  FFI-uses (`packages/net`). Declared here so they get C linkage on every
 *  platform -- without this, a backend compiled as C++ (the Windows build)
 *  would emit C++-mangled names that the FFI references can't resolve.
 */
PONY_API void pony_asio_event_resubscribe(asio_event_t* ev);
PONY_API void pony_asio_event_resubscribe_read(asio_event_t* ev);
PONY_API void pony_asio_event_resubscribe_write(asio_event_t* ev);

/** Get whether the event's flags are ASIO_DISPOSABLE. False for an event that
 *  is not owned.
 */
PONY_API bool pony_asio_event_get_disposable(asio_event_t* ev);

/** Get whether FD is writeable or not. False for an event that is not owned.
 */
PONY_API bool pony_asio_event_get_writeable(asio_event_t* ev);

/** Set whether FD is writeable or not. Does nothing for an event that is not
 *  owned.
 */
PONY_API void pony_asio_event_set_writeable(asio_event_t* ev, bool writeable);

/** Get whether FD is readable or not. False for an event that is not owned.
 */
PONY_API bool pony_asio_event_get_readable(asio_event_t* ev);

/** Set whether FD is readable or not. Does nothing for an event that is not
 *  owned.
 */
PONY_API void pony_asio_event_set_readable(asio_event_t* ev, bool readable);

PONY_EXTERN_C_END

#endif
