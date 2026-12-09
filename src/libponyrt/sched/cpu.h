#ifndef sched_cpu_h
#define sched_cpu_h

#include "scheduler.h"
#include "wake.h"
#include <stdint.h>
#include <stdbool.h>
#include <platform.h>

PONY_EXTERN_C_BEGIN

void ponyint_cpu_init();

uint32_t ponyint_cpu_count();

uint32_t ponyint_cpu_assign(uint32_t count, scheduler_t* scheduler,
  bool nopin, bool pinasio, bool pinpat, bool pin_tracing_thread,
  uint32_t* tracing_cpu);

void ponyint_cpu_affinity(uint32_t cpu);

void ponyint_cpu_core_pause(uint64_t tsc, uint64_t tsc2, bool yield);

void ponyint_cpu_relax();

/// Sleep for at least ns nanoseconds; platform timer granularity can
/// stretch the actual pause well past the request.
void ponyint_cpu_sleep_ns(uint64_t ns);

uint64_t ponyint_cpu_tick();

uint64_t ponyint_cpu_tick_diff(uint64_t supposedly_earlier,
  uint64_t supposedly_later);

// Elapsed ticks between two ponyint_cpu_tick() readings for a counter that is
// `bits` wide, correct across a single wrap. Exposed (rather than file-local)
// so the wrap arithmetic can be unit-tested at widths other than the host's;
// ponyint_cpu_tick_diff() is the platform-width wrapper around it.
uint64_t ponyint_cpu_tick_diff_bits(uint64_t supposedly_earlier,
  uint64_t supposedly_later, uint32_t bits);

void ponyint_cpu_affinity_save();

void ponyint_cpu_affinity_restore();

/// Whether this platform's wait on a word is in use. False where waits are
/// timed sleeps: Emscripten, macOS before 14.4, or after a platform wait
/// failed.
bool ponyint_wake_supported();

/// Read the wake word. Call this before reading every condition the wait
/// guards, then pass the result to ponyint_wake_wait. A wake that lands after
/// this call ends the wait at once.
uint32_t ponyint_wake_prepare(ponyint_wake_t* w);

/// Sleep for up to ns, or until ponyint_wake changes the word away from
/// `seen`. Only the thread that owns `w` may call it.
void ponyint_wake_wait(ponyint_wake_t* w, uint32_t seen, uint64_t ns);

/// Wake the thread that owns `w`, or make its next wait return at once.
void ponyint_wake(ponyint_wake_t* w);

void ponyint_wake_force_wait_error_for_test(bool force);

void ponyint_wake_force_unsupported_for_test(bool force);

bool ponyint_wake_broken_for_test();

bool ponyint_wake_sleeping_for_test(ponyint_wake_t* w);

PONY_EXTERN_C_END

#endif
