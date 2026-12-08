#ifndef sched_annotate_h
#define sched_annotate_h

/* Annotations for the race detectors at the runtime's hand-offs between
 * threads. Builds without a race detector compile them to nothing.
 *
 * Each pair records a happens-before edge from the publishing side to the
 * consuming side, on the same address. Helgrind (USE_VALGRIND) models none of
 * the runtime's lock-free synchronization, so every hand-off has a pair.
 * ThreadSanitizer (USE_THREAD_SANITIZER) models atomic operations, so it gets
 * an annotation only where it can't see the edge itself:
 *
 * - PONY_HAPPENS_BEFORE and PONY_HAPPENS_AFTER: the publisher is a release
 *   atomic operation and the consumer an acquire one. Helgrind only.
 * - PONY_HAPPENS_AFTER_FENCE: the consumer is a relaxed load followed by an
 *   acquire fence, which ThreadSanitizer doesn't model. Pair it with
 *   PONY_HAPPENS_BEFORE on a release atomic operation.
 * - PONY_HAPPENS_BEFORE_SYSCALL and PONY_HAPPENS_AFTER_SYSCALL: the publisher
 *   registers a pointer with the kernel, and the consumer is the thread that
 *   later receives the pointer from it. ThreadSanitizer doesn't model that
 *   ordering for epoll_ctl's EPOLL_CTL_MOD or for kevent.
 *
 * An annotation for ThreadSanitizer where it already sees the edge isn't
 * harmless: an acquire on an address takes the clock of every release on it,
 * including later ones, and that hides real races.
 *
 * PONY_HAPPENS_BEFORE_FORGET_ALL drops Helgrind's record for an address that
 * is about to be freed. ThreadSanitizer has no such call.
 */

#ifdef USE_VALGRIND
#  include <valgrind/helgrind.h>
#  define PONY_HELGRIND_BEFORE(addr) ANNOTATE_HAPPENS_BEFORE(addr)
#  define PONY_HELGRIND_AFTER(addr) ANNOTATE_HAPPENS_AFTER(addr)
#  define PONY_HELGRIND_FORGET_ALL(addr) \
     ANNOTATE_HAPPENS_BEFORE_FORGET_ALL(addr)
#else
#  define PONY_HELGRIND_BEFORE(addr) ((void)0)
#  define PONY_HELGRIND_AFTER(addr) ((void)0)
#  define PONY_HELGRIND_FORGET_ALL(addr) ((void)0)
#endif

#ifdef USE_THREAD_SANITIZER
#  include <sanitizer/tsan_interface.h>
#  define PONY_TSAN_BEFORE(addr) __tsan_release((void*)(addr))
#  define PONY_TSAN_AFTER(addr) __tsan_acquire((void*)(addr))
#else
#  define PONY_TSAN_BEFORE(addr) ((void)0)
#  define PONY_TSAN_AFTER(addr) ((void)0)
#endif

#define PONY_HAPPENS_BEFORE(addr) PONY_HELGRIND_BEFORE(addr)
#define PONY_HAPPENS_AFTER(addr) PONY_HELGRIND_AFTER(addr)
#define PONY_HAPPENS_AFTER_FENCE(addr) \
  do { PONY_HELGRIND_AFTER(addr); PONY_TSAN_AFTER(addr); } while(0)
#define PONY_HAPPENS_BEFORE_SYSCALL(addr) \
  do { PONY_HELGRIND_BEFORE(addr); PONY_TSAN_BEFORE(addr); } while(0)
#define PONY_HAPPENS_AFTER_SYSCALL(addr) \
  do { PONY_HELGRIND_AFTER(addr); PONY_TSAN_AFTER(addr); } while(0)
#define PONY_HAPPENS_BEFORE_FORGET_ALL(addr) PONY_HELGRIND_FORGET_ALL(addr)

#endif
