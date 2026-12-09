#ifndef sched_wake_h
#define sched_wake_h

#include <platform.h>
#include <pony/detail/atomics.h>
#include <stdbool.h>
#include <stdint.h>

PONY_EXTERN_C_BEGIN

/**
 * A thread's wake state. The thread sleeps on `word` with a timeout, and
 * another thread wakes it by changing `word`. `sleeping` lets a waker skip the
 * system call while the thread is awake. One thread sleeps on each instance.
 */
typedef struct ponyint_wake_t
{
  PONY_ATOMIC(uint32_t) word;
  PONY_ATOMIC(bool) sleeping;
} ponyint_wake_t;

PONY_EXTERN_C_END

#endif
