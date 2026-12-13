#define PONY_WANT_ATOMIC_DEFS

#include "asio.h"
#include "event.h"
#ifdef ASIO_USE_KQUEUE

#include "../actor/messageq.h"
#include "../mem/pool.h"
#include "../sched/annotate.h"
#include "../sched/cpu.h"
#include "../sched/scheduler.h"
#include "../tracing/tracing.h"
#include "ponyassert.h"
#include <sys/event.h>
#include <sys/time.h>
#include <string.h>
#include <stdbool.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <errno.h>

#if defined(PLATFORM_IS_DRAGONFLY)
typedef u_short kevent_flag_t;
#else
typedef uint32_t kevent_flag_t;
#endif

#define MAX_SIGNAL 128
// The 16-subscriber cap is documented API behavior — the signals module's
// docstrings state it — and epoll.c, kqueue.c, and sock_notify.c must all use
// the same value. A backend-only change desyncs the platforms and contradicts
// the docstrings.
#define MAX_SIGNAL_SUBSCRIBERS 16

// ASIO_ERROR arg codes for signal registration failures. These values are
// a contract with packages/signals/signal_handler.pony's reason mapping.
#define SIGNAL_ERR_SUBSCRIBER_LIMIT 1
#define SIGNAL_ERR_REFUSED 2

#define ASIO_CANCEL_SIGNAL 10

// Signal registration protocol — the same shape lives in epoll.c, kqueue.c,
// and sock_notify.c. They compile platform-exclusively, so a concurrency fix
// made to one backend and not the others is invisible on every other platform;
// keep them in step. A forked child reads this table without synchronization;
// see ponyint_asio_backend_child_reset_signals.
// `registered` is a tri-state: 0 = no OS registration, -1 = a thread is
// mid-install or the ASIO thread is mid-teardown, 1 = registered.
// Subscribe (any scheduler thread) loops: wait for 1 (installing via
// CAS 0 -> -1 if first), CAS into a free subscriber slot, then RE-VERIFY the
// state is still 1 — retrying from the top if a concurrent last-subscriber
// cancel tore the registration down between the wait and the slot insert.
// Cancel (ASIO thread only) removes the slot, and only tears down after
// claiming the registration (CAS 1 -> -1) and re-scanning the slots for a
// racing insert. The slot-insert CAS, the re-verify load, the claim CAS, and
// the post-claim re-scan loads are all seq_cst: the subscriber does
// store(slot) -> load(state) while the canceler does RMW(state) -> load(slots)
// — a store-buffer shape where acquire/release alone lets both sides miss
// each other (masked on x86, real on weaker architectures). The publish of 1
// happens only after the sigaction install and the checked EVFILT_SIGNAL
// registration, so "subscribe returned" implies the signal is being detected.
// No systematic-testing yield or parking call may ever be introduced inside
// the claimed (-1) windows: the subscribe spin has no yield point and is
// deadlock-free under systematic testing only because -1 is never observable
// there.
typedef struct signal_subscribers_t {
  PONY_ATOMIC(int) registered;  // 0=no, -1=in-progress, 1=yes
  PONY_ATOMIC(asio_event_t*) subscribers[MAX_SIGNAL_SUBSCRIBERS];
  // The disposition in place before the first subscriber replaced it with
  // runtime_disposition(sig), captured by sigaction's oldact at install and
  // put back on last-subscriber teardown. Restoring this instead of SIG_DFL
  // returns a signal the runtime had configured — SIGPIPE to SIG_IGN — to
  // that configuration, rather than leaving it to terminate the process on
  // the next delivery. Written by the first subscriber before it publishes
  // registered == 1 and read by the last canceler after it claims
  // registered, so the registered protocol orders the two with no extra sync.
  // A forked child also reads it, with no sync; see
  // ponyint_asio_backend_child_reset_signals.
  struct sigaction saved_action;
} signal_subscribers_t;

struct asio_backend_t
{
  int kq;
  int wakeup[2];
  signal_subscribers_t sighandlers[MAX_SIGNAL];
  messageq_t q;
};

// Returns true if any entry in EV_RECEIPT results represents a real error.
// With EV_RECEIPT, every result has EV_ERROR in flags; the distinguishing
// factor is whether data is zero (success) or non-zero (errno).
// Ignores EPIPE on macOS — the kernel delivers events despite the error.
static bool kevent_receipt_has_error(struct kevent* results, int count)
{
  for(int i = 0; i < count; i++)
  {
    if(results[i].data != 0)
    {
#ifdef PLATFORM_IS_MACOSX
      if(results[i].data == EPIPE)
        continue;
#endif
      return true;
    }
  }

  return false;
}

// Stores the pipe's descriptors in fds only on success.
static bool open_cloexec_pipe(int fds[2])
{
  int opened[2];

#if defined(PLATFORM_IS_MACOSX)
  // macOS has no pipe2.
  if(pipe(opened) == -1)
    return false;

  if((fcntl(opened[0], F_SETFD, FD_CLOEXEC) == -1) ||
    (fcntl(opened[1], F_SETFD, FD_CLOEXEC) == -1))
  {
    close(opened[0]);
    close(opened[1]);
    return false;
  }
#else
  if(pipe2(opened, O_CLOEXEC) != 0)
    return false;
#endif

  fds[0] = opened[0];
  fds[1] = opened[1];
  return true;
}

// The disposition the runtime installs for a subscribed signal. EVFILT_SIGNAL
// records a signal when it is sent, even one that is then ignored, so the
// runtime needs no handler. A handler would leave a sent signal pending until
// a thread runs it, which can be after the last unsubscribe has put back a
// disposition that ends the process. SIGCHLD gets SIG_DFL instead. While
// SIGCHLD is ignored, the kernel reaps an exiting child before `ProcessMonitor`
// can read its exit status, and macOS sends no SIGCHLD for that exit.
// SIGCHLD's default action ignores the signal without either effect.
static void (*runtime_disposition(int sig))(int)
{
  return (sig == SIGCHLD) ? SIG_DFL : SIG_IGN;
}

// Neither of the runtime's dispositions shows that the runtime installed it,
// so this needs `registered`. The first subscriber stores 1 after sigaction
// has written saved_action. Fork copies the dispositions and the memory at
// different times, and a first subscribe or a last teardown on another thread
// can land between the two copies. The child then finds `registered` at 0 or
// -1 with the runtime's disposition in place and keeps it. See #7464.
void ponyint_asio_backend_child_reset_signals(asio_backend_t* b)
{
  for(int sig = 1; sig < MAX_SIGNAL; sig++)
  {
    signal_subscribers_t* subs = &b->sighandlers[sig];

    if(atomic_load_explicit(&subs->registered, memory_order_relaxed) != 1)
      continue;

    struct sigaction current;

    if(sigaction(sig, NULL, &current) != 0)
      continue;

    if(((current.sa_flags & SA_SIGINFO) == 0) &&
      (current.sa_handler == runtime_disposition(sig)))
      sigaction(sig, &subs->saved_action, NULL);
  }
}

asio_backend_t* ponyint_asio_backend_init()
{
  asio_backend_t* b = POOL_ALLOC(asio_backend_t);
  memset(b, 0, sizeof(asio_backend_t));
  ponyint_messageq_init(&b->q);
  b->wakeup[0] = -1;
  b->wakeup[1] = -1;

  // Some platforms create a kqueue without close-on-exec. This runs during
  // runtime start-up, before any Pony code.
  b->kq = kqueue();

  if((b->kq == -1) || (fcntl(b->kq, F_SETFD, FD_CLOEXEC) == -1) ||
    !open_cloexec_pipe(b->wakeup))
  {
    ponyint_asio_backend_destroy(b);
    return NULL;
  }

  struct kevent new_event;
  EV_SET(&new_event, b->wakeup[0], EVFILT_READ, EV_ADD, 0, 0, NULL);

  struct timespec t = {0, 0};

  if(kevent(b->kq, &new_event, 1, NULL, 0, &t) == -1)
  {
    ponyint_asio_backend_destroy(b);
    return NULL;
  }

  return b;
}

void ponyint_asio_backend_destroy(asio_backend_t* b)
{
  if(b->kq != -1)
    close(b->kq);

  if(b->wakeup[0] != -1)
    close(b->wakeup[0]);

  if(b->wakeup[1] != -1)
    close(b->wakeup[1]);

  ponyint_messageq_destroy(&b->q, true);
  POOL_FREE(asio_backend_t, b);
}

void ponyint_asio_backend_final(asio_backend_t* b)
{
  char c = 1;
  write(b->wakeup[1], &c, 1);
}

static void handle_queue(asio_backend_t* b)
{
  asio_msg_t* msg;

  while((msg = (asio_msg_t*)ponyint_thread_messageq_pop(&b->q)) != NULL)
  {
    if(ponyint_asio_handle_message(&msg->msg))
      continue;

    asio_event_t* ev = msg->event;

    switch(msg->flags)
    {
      case ASIO_DISPOSABLE:
        pony_asio_event_send(ev, ASIO_DISPOSABLE, 0);
        break;

      case ASIO_CANCEL_SIGNAL:
      {
        // A second queued cancel for an already-disposed event (raw-FFI
        // double-unsubscribe) must not produce a second DISPOSABLE
        // notification — the owner would destroy the event twice. This
        // thread is the only writer of ASIO_DISPOSABLE for signal events,
        // so the check catches a second cancel that arrives before the
        // owner destroys the event. A cancel that arrives after that reads
        // freed memory, and nothing here can prevent it.
        if(ponyint_asio_event_flags(ev) == ASIO_DISPOSABLE)
          break;

        uint64_t nsec = ponyint_asio_event_nsec(ev);
        if(nsec >= MAX_SIGNAL)
        {
          ponyint_asio_event_set_flags(ev, ASIO_DISPOSABLE);
          pony_asio_event_send(ev, ASIO_DISPOSABLE, 0);
          break;
        }

        int sig = (int)nsec;
        signal_subscribers_t* subs = &b->sighandlers[sig];

        // Remove ev's slot from the subscriber array.
        for(size_t i = 0; i < MAX_SIGNAL_SUBSCRIBERS; i++)
        {
          if(atomic_load_explicit(&subs->subscribers[i],
            memory_order_acquire) == ev)
          {
            // Clear every matching slot, not just the first: a raw-FFI
            // caller that subscribed the same event twice occupies two
            // slots, and leaving one behind after the event is destroyed
            // turns the next fan-out into a use-after-free.
            atomic_store_explicit(&subs->subscribers[i], NULL,
              memory_order_release);
          }
        }

        // Check whether any subscribers remain.
        bool has_subscribers = false;
        for(size_t i = 0; i < MAX_SIGNAL_SUBSCRIBERS; i++)
        {
          if(atomic_load_explicit(&subs->subscribers[i],
            memory_order_acquire) != NULL)
          {
            has_subscribers = true;
            break;
          }
        }

        if(!has_subscribers)
        {
          // Claim the registration before tearing down (see the protocol
          // comment at signal_subscribers_t). The CAS fails if nothing is
          // registered or an install is in progress — then teardown is not
          // ours to do.
          int expected = 1;
          if(atomic_compare_exchange_strong_explicit(&subs->registered,
            &expected, -1, memory_order_seq_cst, memory_order_seq_cst))
          {
            // Re-scan: a subscriber may have slot-inserted between the scan
            // above and the claim. seq_cst per the protocol comment.
            bool still_empty = true;
            for(size_t i = 0; i < MAX_SIGNAL_SUBSCRIBERS; i++)
            {
              if(atomic_load_explicit(&subs->subscribers[i],
                memory_order_seq_cst) != NULL)
              {
                still_empty = false;
                break;
              }
            }

            if(still_empty)
            {
              // Last subscriber is gone: put back the disposition that was in
              // place before the first subscriber installed
              // runtime_disposition(sig) (see saved_action), remove the kevent
              // registration. Teardown errors are benign (matching
              // unsubscribe's convention), so the EV_DELETE is unchecked.
              sigaction(sig, &subs->saved_action, NULL);

              struct kevent event;
              EV_SET(&event, sig, EVFILT_SIGNAL, EV_DELETE, 0, 0, subs);
              struct timespec t = {0, 0};
              kevent(b->kq, &event, 1, NULL, 0, &t);

              atomic_store_explicit(&subs->registered, 0,
                memory_order_seq_cst);
            } else {
              // A racing subscribe slipped in — abort the teardown.
              atomic_store_explicit(&subs->registered, 1,
                memory_order_seq_cst);
            }
          }
        }

        // Send DISPOSABLE only after the teardown above has committed.
        // SignalNotify.disposed's contract: by the time it fires, the handler
        // no longer affects delivery — for the signal's last subscriber that
        // means the saved disposition is already restored. Hoisting this send
        // above the teardown would break that contract.
        ponyint_asio_event_set_flags(ev, ASIO_DISPOSABLE);
        pony_asio_event_send(ev, ASIO_DISPOSABLE, 0);
        break;
      }

      default: {}
    }
  }
}

// Wake the ASIO thread when it may be blocking in kevent().
//
// On BSDs (not macOS), a kevent registration from another thread does not
// interrupt a blocking kevent call. The pipe write jolts it awake so the
// new filter is seen on the next loop iteration.
//
// On macOS cross-thread kevent modifications wake a blocking kevent, so the
// pipe write is unnecessary but harmless.
static void retry_loop(asio_backend_t* b)
{
  char c = 0;
  write(b->wakeup[1], &c, 1);
}

void ponyint_asio_backend_send_message(asio_backend_t* b, pony_msg_t* msg)
{
  ponyint_thread_messageq_push(&b->q, msg, msg);
  retry_loop(b);
}

static void send_request(asio_event_t* ev, int req)
{
  // NULL means asio teardown has committed (#5564). A signal delivered
  // during shutdown can wake an actor after quiescence, and its dispose
  // lands here. The process is exiting: drop the request.
  asio_backend_t* b = ponyint_asio_get_backend();
  if(b == NULL)
    return;

  asio_msg_t* msg = (asio_msg_t*)pony_alloc_msg(
    POOL_INDEX(sizeof(asio_msg_t)), ASIO_MSG_EVENT);
  msg->event = ev;
  msg->flags = req;
  ponyint_asio_backend_send_message(b, &msg->msg);
}

PONY_API void pony_asio_event_resubscribe_read(asio_event_t* ev)
{
  if(ev == NULL)
  {
    pony_assert(0);
    return;
  }

  uint32_t ev_flags = ponyint_asio_event_flags(ev);

  if((ev_flags == ASIO_DISPOSABLE) || (ev_flags == ASIO_DESTROYED))
  {
    pony_assert(0);
    return;
  }

  asio_backend_t* b = ponyint_asio_get_backend();

  // Teardown has committed; drop the request (see send_request, #5564).
  if(b == NULL)
    return;

  struct kevent event[1];
  int i = 0;

  kevent_flag_t kqueue_flags = ev_flags & ASIO_ONESHOT ? EV_ONESHOT : EV_CLEAR;
  if((ev_flags & ASIO_READ) && !ponyint_asio_event_readable(ev))
  {
    EV_SET(&event[i], ev->fd, EVFILT_READ,
      EV_ADD | EV_RECEIPT | kqueue_flags, 0, 0, ev);
    i++;
  } else {
    return;
  }

  struct kevent results[1];
  PONY_HAPPENS_BEFORE_SYSCALL(ev);
  int rc = kevent(b->kq, event, i, results, i, NULL);

  if((rc == -1) || kevent_receipt_has_error(results, i))
    pony_asio_event_send(ev, ASIO_ERROR, 0);

#ifdef PLATFORM_IS_BSD
  retry_loop(b);
#else
  if(ev->fd == STDIN_FILENO)
    retry_loop(b);
#endif
}

PONY_API void pony_asio_event_resubscribe_write(asio_event_t* ev)
{
  if(ev == NULL)
  {
    pony_assert(0);
    return;
  }

  uint32_t ev_flags = ponyint_asio_event_flags(ev);

  if((ev_flags == ASIO_DISPOSABLE) || (ev_flags == ASIO_DESTROYED))
  {
    pony_assert(0);
    return;
  }

  asio_backend_t* b = ponyint_asio_get_backend();

  // Teardown has committed; drop the request (see send_request, #5564).
  if(b == NULL)
    return;

  struct kevent event[2];
  int i = 0;

  kevent_flag_t kqueue_flags = ev_flags & ASIO_ONESHOT ? EV_ONESHOT : EV_CLEAR;
  if((ev_flags & ASIO_WRITE) && !ponyint_asio_event_writeable(ev))
  {
    EV_SET(&event[i], ev->fd, EVFILT_WRITE,
      EV_ADD | EV_RECEIPT | kqueue_flags, 0, 0, ev);
    i++;
  } else {
    return;
  }

  struct kevent results[1];
  PONY_HAPPENS_BEFORE_SYSCALL(ev);
  int rc = kevent(b->kq, event, i, results, i, NULL);

  if((rc == -1) || kevent_receipt_has_error(results, i))
    pony_asio_event_send(ev, ASIO_ERROR, 0);

#ifdef PLATFORM_IS_BSD
  retry_loop(b);
#else
  if(ev->fd == STDIN_FILENO)
    retry_loop(b);
#endif
}

// Single function for resubscribing to both reads and writes, matching the
// cross-backend ABI declared in event.h (epoll/emscripten/sock_notify provide
// it too). kqueue re-arms each direction with its own kevent, so this just
// delegates to the per-direction re-arms; each is gated on readable/writeable.
PONY_API void pony_asio_event_resubscribe(asio_event_t* ev)
{
  pony_asio_event_resubscribe_read(ev);
  pony_asio_event_resubscribe_write(ev);
}

DECLARE_THREAD_FN(ponyint_asio_backend_dispatch)
{
  ponyint_cpu_affinity(ponyint_asio_get_cpu());
  ponyint_register_asio_thread();
  asio_backend_t* b = arg;
  pony_assert(b != NULL);

  struct kevent fired[MAX_EVENTS];

  // Whether held memory has been returned since the last event; see
  // ASIO_RETURN_IDLE_WAIT_MS.
  bool returned_idle = false;

  bool stopping = false;

  while(!stopping)
  {
    struct timespec bounded_wait =
      {0, ASIO_RETURN_IDLE_WAIT_MS * 1000000L};
    struct timespec* timeout = returned_idle ? NULL : &bounded_wait;

    // Deliver pending frees to their owners before blocking; this
    // thread registers no scheduler, so its own mail waits for the
    // drain below on its next wake.
    ponyint_pool_suspend_flush();

    int count = kevent(b->kq, NULL, 0, fired, MAX_EVENTS, timeout);

    // The hand-off from each registration ends when the event arrives, so
    // record it now, not when the event is handled: by then a later
    // registration may have released on the same event. Only events are
    // released on, so acquiring on a signal entry is a no-op. The wakeup
    // pipe carries no udata.
    for(int i = 0; i < count; i++)
    {
      if(fired[i].udata != NULL)
        PONY_HAPPENS_AFTER_SYSCALL(fired[i].udata);
    }

    // This thread is running again: reclaim what arrived.
    ponyint_pool_drain();

    if(count > 0)
    {
      returned_idle = false;
    } else if((count == 0) && !returned_idle) {
      // The bounded wait expired with no events: this thread has gone
      // quiet, so hand held memory back — cached foreign blocks sent
      // home, own dirty pages decommitted, the oversized stash unmapped
      // — and wait unbounded from here.
      ponyint_pool_return_idle();
      returned_idle = true;
    }

    for(int i = 0; i < count; i++)
    {
      struct kevent* ep = &fired[i];

      if((ep->ident == (uintptr_t)b->wakeup[0]) && (ep->filter == EVFILT_READ))
      {
#ifdef PLATFORM_IS_BSD
        // On BSDs, retry_loop fires for every cross-thread event
        // registration, so multiple bytes can accumulate between kevent
        // polls. Drain them all using ep->data (the byte count the kernel
        // reports for EVFILT_READ) to avoid leaving the pipe readable and
        // spinning on pipe reads instead of processing real events.
        intptr_t avail = ep->data;
        bool do_terminate = false;

        while(avail > 0 && !do_terminate)
        {
          char buf[128];
          ssize_t to_read = avail < (intptr_t)sizeof(buf)
            ? avail : (intptr_t)sizeof(buf);
          ssize_t n = read(b->wakeup[0], buf, to_read);
          if(n <= 0)
            break;
          avail -= n;
          for(ssize_t j = 0; j < n; j++)
          {
            if(buf[j] == 1)
            {
              do_terminate = true;
              break;
            }
          }
        }
#else
        char terminate;
        read(b->wakeup[0], &terminate, 1);
        bool do_terminate = (terminate == 1);
#endif

        if(do_terminate)
          stopping = true;
      } else {
        // Handle signal events before casting udata to asio_event_t*,
        // because for signals udata points to a signal_subscribers_t*.
        if(ep->filter == EVFILT_SIGNAL)
        {
          signal_subscribers_t* subs = (signal_subscribers_t*)ep->udata;
          for(size_t j = 0; j < MAX_SIGNAL_SUBSCRIBERS; j++)
          {
            asio_event_t* sub = atomic_load_explicit(
              &subs->subscribers[j], memory_order_acquire);
            if(sub != NULL)
              pony_asio_event_send(sub, ASIO_SIGNAL, (uint32_t)ep->data);
          }
          continue;
        }

        asio_event_t* ev = ep->udata;
        uint32_t ev_flags = ponyint_asio_event_flags(ev);

        switch(ep->filter)
        {
          case EVFILT_READ:
            if(ev_flags & ASIO_READ)
            {
              ponyint_asio_event_set_readable(ev, true);
              pony_asio_event_send(ev, ASIO_READ, 0);
            }
            break;

          case EVFILT_WRITE:
            if(ep->flags & EV_EOF)
            {
              if(ev_flags & (ASIO_READ | ASIO_WRITE))
              {
                ponyint_asio_event_set_readable(ev, true);
                ponyint_asio_event_set_writeable(ev, true);
                pony_asio_event_send(ev, ASIO_READ | ASIO_WRITE, 0);
              }
            } else {
              if(ev_flags & ASIO_WRITE)
              {
                ponyint_asio_event_set_writeable(ev, true);
                pony_asio_event_send(ev, ASIO_WRITE, 0);
              }
            }
            break;

          case EVFILT_TIMER:
            if(ev_flags & ASIO_TIMER)
            {
              pony_asio_event_send(ev, ASIO_TIMER, 0);
            }
            break;

          case EVFILT_PROC:
            if(ev_flags & ASIO_PROC)
            {
              // The watched process exited. Deliver it as a read so the owner
              // reaps, matching the shape of the Linux pidfd exit event.
              ponyint_asio_event_set_readable(ev, true);
              pony_asio_event_send(ev, ASIO_READ, 0);
            }
            break;

          default: {}
        }
      }
    }

    handle_queue(b);
  }

  // Put back the saved disposition for any signal still registered (an
  // undisposed wait=false handler doesn't block quiescence); the
  // dispositions this backend installs would otherwise outlive the
  // runtime (#5564).
  for(int i = 0; i < MAX_SIGNAL; i++)
  {
    if(atomic_load_explicit(&b->sighandlers[i].registered,
      memory_order_acquire) == 1)
    {
      sigaction(i, &b->sighandlers[i].saved_action, NULL);
    }
  }

  // Leave the backend, its descriptors, and its queue to ponyint_asio_stop,
  // which releases them after the join.
  ponyint_asio_finalise_tracing(&b->q);

  TRACING_THREAD_STOP();
  ponyint_unregister_thread();
  return NULL;
}

PONY_API void pony_asio_event_subscribe(asio_event_t* ev)
{
  if(ev == NULL)
  {
    pony_assert(0);
    return;
  }

  uint32_t ev_flags = ponyint_asio_event_flags(ev);

  if((ev_flags == ASIO_DISPOSABLE) || (ev_flags == ASIO_DESTROYED))
  {
    pony_assert(0);
    return;
  }

  asio_backend_t* b = ponyint_asio_get_backend();

  // Teardown has committed; drop the request (see send_request, #5564).
  if(b == NULL)
    return;

  if(ev->noisy)
  {
    uint64_t old_count = ponyint_asio_noisy_add();
    // tell scheduler threads that asio has at least one noisy actor
    // if the old_count was 0
    if (old_count == 0)
      ponyint_sched_noisy_asio(pony_scheduler_index());
  }

  if(ev_flags & ASIO_SIGNAL)
  {
    uint64_t nsec = ponyint_asio_event_nsec(ev);
    if(nsec >= MAX_SIGNAL)
    {
      // Out of range (only reachable through raw FFI — HandleableSignal caps
      // well below MAX_SIGNAL). Report it so the handler auto-disposes
      // instead of stranding, per the documented contract.
      pony_asio_event_send(ev, ASIO_ERROR, SIGNAL_ERR_REFUSED);
      return;
    }

    int sig = (int)nsec;
    signal_subscribers_t* subs = &b->sighandlers[sig];

    // Register synchronously so both the OS registration and the subscriber
    // slot are active before subscribe returns — otherwise a raise executed
    // right after subscribing could take the default disposition (process
    // death) or miss this subscriber. See the protocol comment at
    // signal_subscribers_t.
    while(true)
    {
      int state = atomic_load_explicit(&subs->registered,
        memory_order_acquire);

      if(state == 0)
      {
        int expected = 0;
        if(atomic_compare_exchange_strong_explicit(&subs->registered,
          &expected, -1, memory_order_seq_cst, memory_order_seq_cst))
        {
          // First subscriber. sigaction goes first — EVFILT_SIGNAL needs a
          // non-terminating disposition in place before registration, and
          // runtime_disposition is one that EVFILT_SIGNAL still detects. The
          // kevent registration is checked via EV_RECEIPT, and the publish
          // comes last so "subscribe returned" implies the signal is being
          // detected.
          struct sigaction new_action;
          new_action.sa_handler = runtime_disposition(sig);
          sigemptyset(&new_action.sa_mask);

          // ask to restart interrupted syscalls to match `signal` behavior
          new_action.sa_flags = SA_RESTART;

          // oldact captures the disposition we are replacing, to restore on
          // the last unsubscribe (see saved_action).
          if(sigaction(sig, &new_action, &subs->saved_action) == -1)
          {
            // The OS refused the disposition change; nothing is installed
            // yet, so just reset the state and report.
            atomic_store_explicit(&subs->registered, 0,
              memory_order_seq_cst);
            pony_asio_event_send(ev, ASIO_ERROR, SIGNAL_ERR_REFUSED);
            return;
          }

          struct kevent event;
          EV_SET(&event, sig, EVFILT_SIGNAL, EV_ADD | EV_RECEIPT | EV_CLEAR,
            0, 0, subs);
          struct kevent result;
          int rc = kevent(b->kq, &event, 1, &result, 1, NULL);

          if((rc == -1) || kevent_receipt_has_error(&result, 1))
          {
            // Undo the disposition change (put back what oldact captured
            // above) and reset the state before reporting, so a later
            // subscribe can retry cleanly.
            sigaction(sig, &subs->saved_action, NULL);
            atomic_store_explicit(&subs->registered, 0,
              memory_order_seq_cst);
            pony_asio_event_send(ev, ASIO_ERROR, SIGNAL_ERR_REFUSED);
            return;
          }

          atomic_store_explicit(&subs->registered, 1, memory_order_seq_cst);
          state = 1;
        }
      }

      if(state != 1)
      {
        // Another thread is mid-install or the ASIO thread is mid-teardown.
        // This wait is very brief — a sigaction, a kevent, and one atomic
        // store.
        ponyint_cpu_relax();
        continue;
      }

      // Insert into a free subscriber slot. seq_cst per the protocol comment.
      size_t slot = MAX_SIGNAL_SUBSCRIBERS;
      for(size_t i = 0; i < MAX_SIGNAL_SUBSCRIBERS; i++)
      {
        asio_event_t* expected = NULL;
        if(atomic_compare_exchange_strong_explicit(&subs->subscribers[i],
          &expected, ev, memory_order_seq_cst, memory_order_seq_cst))
        {
          slot = i;
          break;
        }
      }

      if(slot == MAX_SIGNAL_SUBSCRIBERS)
      {
        // All subscriber slots are taken. Report it; the stdlib disposes the
        // handler on an errored event.
        pony_asio_event_send(ev, ASIO_ERROR, SIGNAL_ERR_SUBSCRIBER_LIMIT);
        return;
      }

      // Re-verify the registration is still live; a concurrent last-cancel
      // teardown may have run between the state check and the slot insert.
      // seq_cst per the protocol comment.
      if(atomic_load_explicit(&subs->registered, memory_order_seq_cst) == 1)
        return;

      // Teardown raced us: undo the slot insert and retry from the top.
      atomic_store_explicit(&subs->subscribers[slot], NULL,
        memory_order_release);
    }
  }

  struct kevent event[4];
  int i = 0;
  int proc_index = -1;

  kevent_flag_t flags = ev_flags & ASIO_ONESHOT ? EV_ONESHOT : EV_CLEAR;
  if(ev_flags & ASIO_READ)
  {
    EV_SET(&event[i], ev->fd, EVFILT_READ,
      EV_ADD | EV_RECEIPT | flags, 0, 0, ev);
    i++;
  }

  if(ev_flags & ASIO_WRITE)
  {
    EV_SET(&event[i], ev->fd, EVFILT_WRITE,
      EV_ADD | EV_RECEIPT | flags, 0, 0, ev);
    i++;
  }

  if(ev_flags & ASIO_TIMER)
  {
    uint64_t nsec = ponyint_asio_event_nsec(ev);
#ifdef PLATFORM_IS_BSD
    EV_SET(&event[i], (uintptr_t)ev, EVFILT_TIMER,
      EV_ADD | EV_RECEIPT | EV_ONESHOT, 0, nsec / 1000000, ev);
#else
    EV_SET(&event[i], (uintptr_t)ev, EVFILT_TIMER,
      EV_ADD | EV_RECEIPT | EV_ONESHOT, NOTE_NSECONDS, nsec, ev);
#endif
    i++;
  }

  if(ev_flags & ASIO_PROC)
  {
    // Watch for the process whose pid is ev->fd to exit. One-shot: a process
    // exits once. This is how the process module detects a child's exit on
    // kqueue platforms, the counterpart to the pidfd read event on Linux.
    proc_index = i;
    EV_SET(&event[i], ev->fd, EVFILT_PROC,
      EV_ADD | EV_RECEIPT | EV_ONESHOT, NOTE_EXIT, 0, ev);
    i++;
  }

  struct kevent results[4];
  PONY_HAPPENS_BEFORE_SYSCALL(ev);
  int rc = kevent(b->kq, event, i, results, i, NULL);

  if((proc_index >= 0) && (rc > proc_index) &&
    (results[proc_index].data == ESRCH))
  {
    // ESRCH when adding the exit filter means the child is already gone: the
    // kernel reports no-such-process for a pid that has begun exiting. That is
    // the exit itself, not a failure to watch for it, so deliver it as the same
    // read the NOTE_EXIT dispatch delivers and let the owner reap. We read the
    // PROC receipt by its own change index, not results[0], so the check holds
    // wherever the PROC change sits in the list. (rc == -1 is a failure of the
    // kevent call itself and leaves results[] unwritten; rc > proc_index
    // excludes it, and it still routes to ASIO_ERROR below.)
    ponyint_asio_event_set_readable(ev, true);
    pony_asio_event_send(ev, ASIO_READ, 0);
  }
  else if((rc == -1) || kevent_receipt_has_error(results, i))
    pony_asio_event_send(ev, ASIO_ERROR, 0);

#ifdef PLATFORM_IS_BSD
  retry_loop(b);
#else
  if(ev->fd == STDIN_FILENO)
    retry_loop(b);
#endif
}

PONY_API void pony_asio_event_setnsec(asio_event_t* ev, uint64_t nsec)
{
  if((ev == NULL) || (ev->magic != ev))
  {
    pony_assert(0);
    return;
  }

  uint32_t ev_flags = ponyint_asio_event_flags(ev);

  if((ev_flags == ASIO_DISPOSABLE) || (ev_flags == ASIO_DESTROYED))
  {
    pony_assert(0);
    return;
  }

  asio_backend_t* b = ponyint_asio_get_backend();

  // Teardown has committed; drop the request (see send_request, #5564).
  if(b == NULL)
    return;

  struct kevent event[1];
  int i = 0;

  if(ev_flags & ASIO_TIMER)
  {
    ponyint_asio_event_set_nsec(ev, nsec);

#ifdef PLATFORM_IS_BSD
    EV_SET(&event[i], (uintptr_t)ev, EVFILT_TIMER,
      EV_ADD | EV_RECEIPT | EV_ONESHOT, 0, nsec / 1000000, ev);
#else
    EV_SET(&event[i], (uintptr_t)ev, EVFILT_TIMER,
      EV_ADD | EV_RECEIPT | EV_ONESHOT, NOTE_NSECONDS, nsec, ev);
#endif
    i++;
  }

  struct kevent results[1];
  PONY_HAPPENS_BEFORE_SYSCALL(ev);
  int rc = kevent(b->kq, event, i, results, i, NULL);

  if((rc == -1) || kevent_receipt_has_error(results, i))
    pony_asio_event_send(ev, ASIO_ERROR, 0);
}

PONY_API void pony_asio_event_unsubscribe(asio_event_t* ev)
{
  if((ev == NULL) || (ev->magic != ev))
  {
    pony_assert(0);
    return;
  }

  uint32_t ev_flags = ponyint_asio_event_flags(ev);

  if((ev_flags == ASIO_DISPOSABLE) || (ev_flags == ASIO_DESTROYED))
  {
    pony_assert(0);
    return;
  }

  asio_backend_t* b = ponyint_asio_get_backend();

  // Teardown has committed; drop the request (see send_request, #5564).
  if(b == NULL)
    return;

  if(ev_flags & ASIO_SIGNAL)
  {
    // Signal unregistration is serialized through the ASIO thread.
    // The kevent cleanup and sigaction restore are handled in
    // ASIO_CANCEL_SIGNAL.
    send_request(ev, ASIO_CANCEL_SIGNAL);
    return;
  }

  struct kevent event[4];
  int i = 0;

  if(ev_flags & ASIO_READ)
  {
    EV_SET(&event[i], ev->fd, EVFILT_READ, EV_DELETE | EV_RECEIPT, 0, 0, ev);
    i++;
  }

  if(ev_flags & ASIO_WRITE)
  {
    EV_SET(&event[i], ev->fd, EVFILT_WRITE, EV_DELETE | EV_RECEIPT, 0, 0, ev);
    i++;
  }

  if(ev_flags & ASIO_TIMER)
  {
    EV_SET(&event[i], (uintptr_t)ev, EVFILT_TIMER,
      EV_DELETE | EV_RECEIPT, 0, 0, ev);
    i++;
  }

  if(ev_flags & ASIO_PROC)
  {
    // A one-shot EVFILT_PROC is auto-removed once it fires; the EV_DELETE then
    // returns ENOENT, which EV_RECEIPT captures and we ignore, same as the
    // other delete paths here.
    EV_SET(&event[i], ev->fd, EVFILT_PROC, EV_DELETE | EV_RECEIPT, 0, 0, ev);
    i++;
  }

  // EV_RECEIPT ensures all EV_DELETE entries are processed regardless of
  // individual failures. We don't send ASIO_ERROR here — the actor is
  // tearing down, and ENOENT/EBADF on EV_DELETE is expected and benign.
  struct kevent results[4];
  kevent(b->kq, event, i, results, i, NULL);

  ponyint_asio_event_set_flags(ev, ASIO_DISPOSABLE);

  asio_msg_t* msg = (asio_msg_t*)pony_alloc_msg(
    POOL_INDEX(sizeof(asio_msg_t)), ASIO_MSG_EVENT);
  msg->event = ev;
  msg->flags = ASIO_DISPOSABLE;
  ponyint_asio_backend_send_message(b, &msg->msg);
}

#endif
