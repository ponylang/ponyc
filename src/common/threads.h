#ifndef PLATFORM_THREADS_H
#define PLATFORM_THREADS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** Multithreading support.
 *
 */
#ifdef PLATFORM_IS_POSIX_BASED
#  include <pthread.h>
#  include <signal.h>
#  define pony_thread_id_t pthread_t

typedef void* (*thread_fn) (void* arg);

#  define DECLARE_THREAD_FN(NAME) void* NAME (void* arg)
#elif defined(PLATFORM_IS_WINDOWS)
#  include <process.h>
#  define pony_thread_id_t HANDLE

typedef uint32_t(__stdcall *thread_fn) (void* arg);

#  define DECLARE_THREAD_FN(NAME) uint32_t __stdcall NAME (void* arg)
#endif

#if defined(PLATFORM_IS_VISUAL_STUDIO)
#  define __pony_thread_local __declspec(thread)
#elif defined(PLATFORM_IS_CLANG_OR_GCC)
#  define __pony_thread_local __thread
#endif

#if defined(PLATFORM_IS_LINUX)
#include <sched.h>
#endif

PONY_EXTERN_C_BEGIN

#if defined(PLATFORM_IS_LINUX)
bool ponyint_numa_init();

uint32_t ponyint_numa_cores();

uint32_t ponyint_numa_core_list(cpu_set_t* hw_cpus, cpu_set_t* ht_cpus,
  uint32_t* list);

uint32_t ponyint_numa_node_of_cpu(uint32_t cpu);
#endif

/** Sets the stack size, in bytes, of the threads that ponyint_thread_create
 * starts after this call. 0 means the default size.
 *
 * On Windows, the default is the size in the executable's header. On other
 * platforms, it is the soft limit RLIMIT_STACK if that limit is usable: finite,
 * large enough for a thread, and at most a quarter of SIZE_MAX. Otherwise it is
 * the C library's default. A usable soft limit that is larger than the size set
 * here replaces it. The size is rounded up to whole pages. Emscripten always
 * uses the C library's default.
 */
void ponyint_thread_set_stack_size(size_t size);

/** Reduces the size that ponyint_thread_set_stack_size set, so that a thread
 * can start with it and the stacks of this many threads take at most a quarter
 * of the memory that the process can map. The rest is for the program. A size
 * below 2 MB, set or reduced, becomes the default size. A larger usable soft
 * limit still replaces the reduced size. On Windows and Emscripten, the size
 * doesn't change. Call this before the threads start.
 */
void ponyint_thread_fit_stack_size(uint32_t threads);

bool ponyint_thread_create(pony_thread_id_t* thread, thread_fn start,
  uint32_t cpu, void* arg);

bool ponyint_thread_join(pony_thread_id_t thread);

void ponyint_thread_detach(pony_thread_id_t thread);

pony_thread_id_t ponyint_thread_self();

// How many bytes of its stack the calling thread hasn't used, or 0 if that
// isn't known.
size_t ponyint_thread_stack_left();

PONY_EXTERN_C_END

#endif
