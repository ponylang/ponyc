#ifndef asio_asio_h
#define asio_asio_h

#include "../pony.h"
#include "../actor/messageq.h"
#include <platform.h>
#include <stdbool.h>

#if defined(PLATFORM_IS_LINUX)
#  define ASIO_USE_EPOLL
#  define PONY_ASIO_SCHEDULER_INDEX PONY_EPOLL_SCHEDULER_INDEX
#elif defined(PLATFORM_IS_MACOSX) || defined(PLATFORM_IS_BSD)
#  define ASIO_USE_KQUEUE
#  define PONY_ASIO_SCHEDULER_INDEX PONY_KQUEUE_SCHEDULER_INDEX
#elif defined(PLATFORM_IS_WINDOWS)
#  define ASIO_USE_SOCK_NOTIFY
#  define PONY_ASIO_SCHEDULER_INDEX PONY_SOCK_NOTIFY_SCHEDULER_INDEX
#elif defined(PLATFORM_IS_EMSCRIPTEN)
#  define ASIO_USE_EMSCRIPTEN
#  define PONY_ASIO_SCHEDULER_INDEX PONY_EPOLL_SCHEDULER_INDEX
#else
#  error PLATFORM NOT SUPPORTED!
#endif

#define MAX_EVENTS 64

/// The backend thread returns held memory once it has gone quiet: until it
/// has, it waits with this timeout, and a wait that expires with no events
/// is the signal to return. After returning it waits unbounded, so an idle
/// thread wakes for nothing; any event arms the bounded wait again. A busy
/// thread never returns — its waits produce events before they expire — and
/// keeps its warm cache.
#define ASIO_RETURN_IDLE_WAIT_MS 500

PONY_EXTERN_C_BEGIN

typedef enum asio_msg_id_t
{
  ASIO_MSG_EVENT = 0,
  ASIO_MSG_TRACING_UPDATE
} asio_msg_id_t;

enum
{
  ASIO_DISPOSABLE = 0,
  ASIO_READ  = 1 << 0,
  ASIO_WRITE = 1 << 1,
  ASIO_TIMER = 1 << 2,
  ASIO_SIGNAL = 1 << 3,
  ASIO_ERROR = 1 << 4,
  ASIO_PROC = 1 << 5,
  ASIO_PIPE = 1 << 6,
  ASIO_ONESHOT = 1 << 8,
  ASIO_DESTROYED = (uint32_t)-1
};

/** Opaque definition of a backend.
 *
 * An ASIO backend is wrapper type for I/O notification mechanisms available on
 * a specific platform (e.g. I/O Completion-Ports, kqueue, epoll, select, poll,
 * ...).
 */
typedef struct asio_backend_t asio_backend_t;

/** Opaque definition of an ASIO base.
 *
 * A base is a representation of the running instance of some I/O notification
 * mechanism.
 */
typedef struct asio_base_t asio_base_t;

/** Initializes an ASIO backend.
 *
 */
asio_backend_t* ponyint_asio_backend_init();

/// Call this when the scheduler is initialised.
void ponyint_asio_init(uint32_t cpu);

/// Call this when the scheduler runs its threads.
bool ponyint_asio_start();

/** Returns the underlying mechanism for I/O event notification of the running
 * ASIO base.
 *
 * The concrete mechanism is platform specific:
 *   Linux: epoll
 *   MacOSX/BSD: kqueue
 *   Windows: I/O completion ports - to be implemented.
 *
 * Returns the running backend, or NULL if none is running. Under systematic
 * testing the ASIO thread is not run and the backend is never created, so this
 * returns NULL (see ponyint_asio_start).
 */
asio_backend_t* ponyint_asio_get_backend();

#if defined(PLATFORM_IS_POSIX_BASED)
/**
 * Runs in a child forked from the multithreaded runtime, before execve, so it
 * must stay async-signal-safe. The caller blocks every blockable signal. For
 * each subscribed signal whose disposition is still the runtime's own, puts
 * back the disposition the signal had before the runtime subscribed.
 */
void ponyint_asio_backend_child_reset_signals(asio_backend_t* b);
#endif

void ponyint_asio_send_tracing_update(uint64_t categories);
void ponyint_asio_backend_send_message(asio_backend_t* backend, pony_msg_t* msg);
bool ponyint_asio_handle_message(pony_msg_t* msg);
void ponyint_asio_finalise_tracing(messageq_t* q);

/** Returns the cpu assigned for the ASIO thread.
 *
 */
uint32_t ponyint_asio_get_cpu();

/** Attempts to stop an asynchronous event mechanism.
 *
 * Stopping an event mechanism is only possible if there are no pending "noisy"
 * subscriptions.
 *
 * Subscribers need to release their interest in an I/O resource before we can
 * shut down.
 */
bool ponyint_asio_stop();

/** Checks if it is safe to stop the asynchronous event mechanism.
 *
 * Stopping an event mechanism is only possible if there are no pending "noisy"
 * subscriptions.
 */
bool ponyint_asio_stoppable();

/** Add a noisy event subscription.
 */
uint64_t ponyint_asio_noisy_add();

/** Remove a noisy event subscription.
 */
uint64_t ponyint_asio_noisy_remove();

/** Destroys an ASIO backend.
 *
 * I/O resource descriptors are not closed upon destruction of a backend.
 *
 * Destroying a backend causes the dispatch loop to be exited, such that the
 * ASIO thread can terminate.
 */
void ponyint_asio_backend_final(asio_backend_t* backend);

/** Entry point for the ASIO thread.
 *
 * Errors are not handled within this function but are delegated to the actor
 * that has subscribed for an event.
 *
 * The return code of the ASIO thread is not of interest. Therefore, the ASIO
 * thread is detached an does not need to be joined.
 */
DECLARE_THREAD_FN(ponyint_asio_backend_dispatch);


/* The stdin contract every backend implements.
 *
 * While a stdin event is subscribed, the backend sends it ASIO_READ whenever
 * stdin can be read. Stdin that has ended can be read: the read returns zero
 * bytes. A zero-length read is the only report that stdin has ended, and the
 * Stdin actor unsubscribes on it.
 *
 * An event subscribed after stdin has already ended is sent ASIO_READ too.
 *
 * If a backend stops sending ASIO_READ to a subscribed stdin event, the event
 * stays subscribed. The event is noisy, so the program never quiesces and
 * never exits.
 */

#ifdef ASIO_USE_SOCK_NOTIFY

// Resume waiting on stdin after a read.
// Should only be called from stdfd.c.
void ponyint_sock_notify_resume_stdin();

#endif

#ifdef USE_RUNTIMESTATS
/** Get the static memory used by the asio subsystem.
 */
size_t ponyint_asio_static_mem_size();

/** Get the static memory allocated by the asio subsystem.
 */
size_t ponyint_asio_static_alloc_size();
#endif

PONY_EXTERN_C_END

#endif
