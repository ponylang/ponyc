#ifndef sched_wake_h
#define sched_wake_h

#include <platform.h>
#include <pony/detail/atomics.h>
#include <stdbool.h>
#include <stdint.h>

PONY_EXTERN_C_BEGIN

/**
 * A thread's wake state. The thread sleeps on `word`, and another thread wakes
 * it by changing `word`. `sleeping` lets a waker skip the system call while
 * the thread is awake. One thread sleeps on each instance. The functions below
 * are defined in cpu.c, next to the timed sleep they fall back to.
 */
typedef struct ponyint_wake_t
{
  PONY_ATOMIC(uint32_t) word;
  PONY_ATOMIC(bool) sleeping;
  /// Platform waits made by the owner, for tests.
  PONY_ATOMIC(uint32_t) platform_waits;
} ponyint_wake_t;

/// Whether this platform's wait on a word is in use. False where waits are
/// timed sleeps: Emscripten, macOS before 14.4, or after a platform wait
/// failed.
bool ponyint_wake_supported();

/// Read the wake word. Call this before reading any condition the wait
/// guards, then pass the result to ponyint_wake_wait. A wake that lands after
/// this call ends the wait at once.
uint32_t ponyint_wake_prepare(ponyint_wake_t* w);

/// A timeout for ponyint_wake_wait that never runs out. Where no wait can be
/// ended early (ponyint_wake_supported() is false), a wait given this timeout
/// returns after a short sleep instead.
#define PONY_WAKE_FOREVER UINT64_MAX

/// Sleep for up to ns, or until ponyint_wake changes the word away from
/// `seen`. Only the thread that owns `w` may call it. Returns how long it
/// slept, in nanoseconds.
uint64_t ponyint_wake_wait(ponyint_wake_t* w, uint32_t seen, uint64_t ns);

/// Wake the thread that owns `w`, or make its next wait return at once.
void ponyint_wake(ponyint_wake_t* w);

void ponyint_wake_force_wait_error_for_test(bool force);

void ponyint_wake_force_unsupported_for_test(bool force);

bool ponyint_wake_broken_for_test();

bool ponyint_wake_sleeping_for_test(ponyint_wake_t* w);

bool ponyint_wake_platform_wait_for_test(ponyint_wake_t* w, uint32_t seen,
  uint64_t ns);

uint32_t ponyint_wake_platform_waits_for_test(ponyint_wake_t* w);

PONY_EXTERN_C_END

#endif
