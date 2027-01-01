#ifdef __linux__
#define _GNU_SOURCE
#endif
#include <platform.h>

#include "../mem/alloc.h"

#if defined(PLATFORM_IS_LINUX) || defined(PLATFORM_IS_BSD) || defined(PLATFORM_IS_EMSCRIPTEN)
#include <sched.h>
#include <sys/time.h>
#include <sys/resource.h>
#include <sys/mman.h>
#endif

#if defined(PLATFORM_IS_MACOSX)
#include <sys/mman.h>
#include <sys/resource.h>
#endif

#if defined(PLATFORM_IS_FREEBSD) || defined(PLATFORM_IS_DRAGONFLY) || defined(PLATFORM_IS_OPENBSD)
#include <pthread_np.h>
#endif
#if defined(PLATFORM_IS_EMSCRIPTEN)
#include <emscripten/stack.h>
#endif
#if defined(PLATFORM_IS_FREEBSD)
#include <sys/cpuset.h>
typedef cpuset_t cpu_set_t;
#endif

#if defined(PLATFORM_IS_LINUX)

#include <dlfcn.h>
#include <stdio.h>
#include <sys/syscall.h>
#include <unistd.h>

struct bitmask
{
  unsigned long size;
  unsigned long *maskp;
};

static int (*_numa_available)();
static int (*_numa_num_task_cpus)();
static void (*_numa_set_localalloc)();
static int (*_numa_node_of_cpu)(int cpu);
static void* (*_numa_alloc_onnode)(size_t size, int node);

static void* (*_numa_alloc)(size_t size);
static void (*_numa_free)(void* mem, size_t size);

static struct bitmask** _numa_all_nodes_ptr;
static struct bitmask* (*_numa_allocate_cpumask)();
static void (*_numa_bitmask_free)(struct bitmask*);
static int (*_numa_node_to_cpus)(int, struct bitmask*);
static unsigned int (*_numa_bitmask_weight)(const struct bitmask *);
static int (*_numa_bitmask_isbitset)(const struct bitmask*, unsigned int);

static bool use_numa = false;

#define LOAD_SYMBOL(sym) \
{ \
  typedef typeof(_##sym) f; \
  _##sym = (f)dlsym(lib, #sym); \
  err += (_##sym == NULL); \
}

bool ponyint_numa_init()
{
  void* lib = dlopen("libnuma.so.1", RTLD_LAZY);
  int err = 0;

  if(lib == NULL)
    return false;

  LOAD_SYMBOL(numa_available);
  LOAD_SYMBOL(numa_num_task_cpus);
  LOAD_SYMBOL(numa_set_localalloc);
  LOAD_SYMBOL(numa_node_of_cpu);
  LOAD_SYMBOL(numa_alloc_onnode);

  LOAD_SYMBOL(numa_alloc);
  LOAD_SYMBOL(numa_free);

  LOAD_SYMBOL(numa_all_nodes_ptr);
  LOAD_SYMBOL(numa_allocate_cpumask);
  LOAD_SYMBOL(numa_bitmask_free);
  LOAD_SYMBOL(numa_node_to_cpus);
  LOAD_SYMBOL(numa_bitmask_weight);
  LOAD_SYMBOL(numa_bitmask_isbitset);

  if(err != 0)
    return false;

  if(_numa_available() == -1)
    return false;

  use_numa = true;
  _numa_set_localalloc();
  return true;
}

uint32_t ponyint_numa_cores()
{
  if(use_numa)
    return _numa_num_task_cpus();

  return 0;
}

static uint32_t numa_core_list(cpu_set_t* mask, uint32_t index, uint32_t* list)
{
  uint32_t nodes = _numa_bitmask_weight(*_numa_all_nodes_ptr);
  struct bitmask* cpu = _numa_allocate_cpumask();
  uint32_t node_count = 0;

  for(uint32_t i = 0; node_count < nodes; i++)
  {
    if(!_numa_bitmask_isbitset(*_numa_all_nodes_ptr, i))
      continue;

    node_count++;
    _numa_node_to_cpus(i, cpu);

    uint32_t cpus = _numa_bitmask_weight(cpu);
    uint32_t cpu_count = 0;

    for(uint32_t j = 0; cpu_count < cpus; j++)
    {
      if(!_numa_bitmask_isbitset(cpu, j))
        continue;

      cpu_count++;

      if(CPU_ISSET(j, mask))
        list[index++] = j;
    }
  }

  _numa_bitmask_free(cpu);
  return index;
}

uint32_t ponyint_numa_core_list(cpu_set_t* hw_cpus, cpu_set_t* ht_cpus,
  uint32_t* list)
{
  if(!use_numa)
    return 0;

  // Create an ordered list of cpus. Physical CPUs grouped by NUMA node come
  // first, followed by hyperthreaded CPUs grouped by NUMA node.
  uint32_t index = 0;

  index = numa_core_list(hw_cpus, index, list);
  index = numa_core_list(ht_cpus, index, list);

  return index;
}

uint32_t ponyint_numa_node_of_cpu(uint32_t cpu)
{
  if(use_numa)
    return _numa_node_of_cpu(cpu);

  return 0;
}

#endif

#if defined(PLATFORM_IS_LINUX)
// Allocates a stack of stack_size bytes, a whole number of pages, on the NUMA
// node of cpu, with an inaccessible guard of at least guard_size bytes below
// it. pthreads adds no guard to a stack the caller supplies, so without one a
// thread that overflows its stack writes into whatever is mapped below it,
// which can be another thread's stack. Stacks grow down on every Linux target
// ponyc supports, so the guard is at the lowest address. Returns the start of
// the whole allocation, or NULL. On success, *stack is the start of the usable
// stack and *alloc_size is the size to pass to numa_free.
static void* numa_stack_alloc(uint32_t cpu, size_t stack_size,
  size_t guard_size, void** stack, size_t* alloc_size)
{
  size_t page = ponyint_page_size();

  if((stack_size > (SIZE_MAX / 2)) || (guard_size > (SIZE_MAX / 4)))
    return NULL;

  size_t guard = (guard_size + page - 1) & ~(page - 1);

  if(guard < page)
    guard = page;

#if defined(__aarch64__)
  // glibc's minimum guard on aarch64, which GCC's stack clash protection
  // assumes. glibc applies it when it allocates the stack, so the default
  // attribute may not report it.
  if(guard < (64 * 1024))
    guard = 64 * 1024;
#endif

  size_t total = stack_size + guard;
  void* base = _numa_alloc_onnode(total, _numa_node_of_cpu(cpu));

  if(base == NULL)
    return NULL;

  if(mprotect(base, guard, PROT_NONE) != 0)
  {
    _numa_free(base, total);
    return NULL;
  }

  *stack = (char*)base + guard;
  *alloc_size = total;
  return base;
}
#endif

// 0 for the default size.
static size_t configured_stack_size = 0;

void ponyint_thread_set_stack_size(size_t size)
{
  configured_stack_size = size;
}

#if defined(PLATFORM_IS_POSIX_BASED) && !defined(PLATFORM_IS_EMSCRIPTEN)
#if !defined(MAP_NORESERVE)
#define MAP_NORESERVE 0
#endif

// Whether the process can map this much memory. A limit on the address space or
// on data, a 32-bit address space and strict overcommit can each prevent it.
// Without MAP_NORESERVE in flags, Linux by default also refuses a mapping that's
// larger than RAM and swap together.
static bool can_map(size_t size, int flags)
{
  void* p = mmap(NULL, size, PROT_READ | PROT_WRITE,
    MAP_PRIVATE | MAP_ANON | flags, -1, 0);

  if(p == MAP_FAILED)
    return false;

  munmap(p, size);
  return true;
}
#endif

void ponyint_thread_fit_stack_size(uint32_t threads)
{
#if defined(PLATFORM_IS_POSIX_BASED) && !defined(PLATFORM_IS_EMSCRIPTEN)
  // A smaller size could be less than the C library's default.
  const size_t min_size = 2 * 1024 * 1024;
  size_t size = configured_stack_size;
  size_t count = threads;

  // The C library maps a thread's stack without MAP_NORESERVE.
  while((size >= min_size) &&
    ((count > (SIZE_MAX / 4 / size)) || !can_map(size, 0) ||
      !can_map(4 * count * size, MAP_NORESERVE)))
    size /= 2;

  configured_stack_size = (size >= min_size) ? size : 0;
#else
  (void)threads;
  (void)configured_stack_size;
#endif
}

#if defined(PLATFORM_IS_POSIX_BASED) && !defined(PLATFORM_IS_EMSCRIPTEN)
// The size of a new thread's stack, or 0 for the C library's default. It's a
// whole number of pages, because macOS refuses some other sizes. A limit above
// SIZE_MAX / 4 isn't usable, because musl refuses sizes more than
// PTHREAD_STACK_MIN above that.
static size_t thread_stack_size()
{
  size_t page_mask = ponyint_page_size() - 1;
  size_t size = configured_stack_size;
  struct rlimit limit;
  bool usable = (getrlimit(RLIMIT_STACK, &limit) == 0) &&
    (limit.rlim_cur != RLIM_INFINITY) &&
    (limit.rlim_cur >= (rlim_t)PTHREAD_STACK_MIN) &&
    ((uint64_t)limit.rlim_cur <= (SIZE_MAX / 4));

  // The C library's default can differ from RLIMIT_STACK, e.g., on macOS, so a
  // usable limit applies unless the configured size is larger.
  if(usable && ((size_t)limit.rlim_cur > size))
    size = (size_t)limit.rlim_cur;

  return (size + page_mask) & ~page_mask;
}
#endif

bool ponyint_thread_create(pony_thread_id_t* thread, thread_fn start,
  uint32_t cpu, void* arg)
{
  bool ret = true;
  (void)cpu;

#if defined(PLATFORM_IS_WINDOWS)
  // With a size of 0, the thread gets the size in the executable's header.
  uintptr_t p = _beginthreadex(NULL, (unsigned)configured_stack_size, start,
    arg, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);

  if(!p)
    return false;

  *thread = (HANDLE)p;
#elif defined(PLATFORM_IS_EMSCRIPTEN)
  if(pthread_create(thread, NULL, start, arg))
    ret = false;
#else
  bool setstack_called = false;
#if defined(PLATFORM_IS_LINUX)
  void* numa_base = NULL;
  size_t numa_alloc_size = 0;
#endif
  size_t stack_size = thread_stack_size();
  pthread_attr_t attr;
  pthread_attr_t* attr_p = &attr;
  pthread_attr_init(attr_p);

  if(stack_size != 0)
  {
#if defined(PLATFORM_IS_LINUX)
    if(cpu != (uint32_t)-1 && use_numa)
    {
      void* stack;
      // Use the guard size pthreads would give a stack it allocates.
      size_t guard_size = 0;
      pthread_attr_getguardsize(&attr, &guard_size);
      numa_base = numa_stack_alloc(cpu, stack_size, guard_size, &stack,
        &numa_alloc_size);

      if(numa_base != NULL)
      {
        if(pthread_attr_setstack(&attr, stack, stack_size) == 0)
        {
          setstack_called = true;
        } else {
          _numa_free(numa_base, numa_alloc_size);
          numa_base = NULL;
        }
      }
    }
#endif
    if(!setstack_called && (pthread_attr_setstacksize(&attr, stack_size) != 0))
    {
      pthread_attr_destroy(&attr);
      return false;
    }
  } else {
    attr_p = NULL;
  }

  if(pthread_create(thread, attr_p, start, arg))
  {
    ret = false;
#if defined(PLATFORM_IS_LINUX)
    if(numa_base != NULL)
      _numa_free(numa_base, numa_alloc_size);
#endif
  }
  pthread_attr_destroy(&attr);
#endif
  return ret;
}

bool ponyint_thread_join(pony_thread_id_t thread)
{
#ifdef PLATFORM_IS_WINDOWS
  // Wait for the thread, but stay in an "alertable" state so that APCs can run.
  // Things like socket I/O depend on being able to run APCs on our thread.
  // If we wake due to an APC (instead of the thread), wait some more.
  while (WaitForSingleObjectEx(thread, INFINITE, true) == WAIT_IO_COMPLETION);
  CloseHandle(thread);
#else
  if(pthread_join(thread, NULL))
    return false;
#endif

  return true;
}

void ponyint_thread_detach(pony_thread_id_t thread)
{
#ifndef PLATFORM_IS_WINDOWS
  pthread_detach(thread);
#endif
}

pony_thread_id_t ponyint_thread_self()
{
#ifdef PLATFORM_IS_WINDOWS
  return GetCurrentThread();
#else
  return pthread_self();
#endif
}

// The lowest address in the calling thread's stack, or 0 if that isn't known.
static uintptr_t lowest_stack_address()
{
#if defined(PLATFORM_IS_WINDOWS)
  ULONG_PTR low;
  ULONG_PTR high;
  GetCurrentThreadStackLimits(&low, &high);
  return (uintptr_t)low;
#elif defined(PLATFORM_IS_MACOSX)
  pthread_t self = pthread_self();
  return (uintptr_t)pthread_get_stackaddr_np(self) -
    pthread_get_stacksize_np(self);
#elif defined(PLATFORM_IS_EMSCRIPTEN)
  return emscripten_stack_get_end();
#elif defined(PLATFORM_IS_OPENBSD)
  // ss_sp is the highest address.
  stack_t stack;
  if(pthread_stackseg_np(pthread_self(), &stack) != 0)
    return 0;
  return (uintptr_t)stack.ss_sp - stack.ss_size;
#else
  pthread_attr_t attr;
#  if defined(PLATFORM_IS_LINUX)
  if(pthread_getattr_np(pthread_self(), &attr) != 0)
    return 0;
  bool known = true;
#  else
  if(pthread_attr_init(&attr) != 0)
    return 0;
  bool known = pthread_attr_get_np(pthread_self(), &attr) == 0;
#  endif
  void* low;
  size_t size;
  known = known && (pthread_attr_getstack(&attr, &low, &size) == 0);
  pthread_attr_destroy(&attr);
#  if defined(PLATFORM_IS_LINUX) && !defined(__GLIBC__)
  // For the main thread, musl gives the size that the stack has grown to so
  // far.
  struct rlimit limit;
  if(known && (syscall(SYS_gettid) == getpid()) &&
    (getrlimit(RLIMIT_STACK, &limit) == 0) &&
    (limit.rlim_cur != RLIM_INFINITY) && (limit.rlim_cur > size) &&
    (limit.rlim_cur < (uintptr_t)low + size))
    low = (void*)((uintptr_t)low + size - (uintptr_t)limit.rlim_cur);
#  endif
  return known ? (uintptr_t)low : 0;
#endif
}

size_t ponyint_thread_stack_left()
{
  uintptr_t low = lowest_stack_address();
  uintptr_t here = (uintptr_t)PONY_FRAME_ADDRESS();
  return ((low != 0) && (low < here)) ? (size_t)(here - low) : 0;
}

#ifdef PLATFORM_IS_ARM32
uint32_t __pony_popcount(uint32_t x) {
  return (uint32_t)__builtin_popcount(x);
}

uint32_t __pony_ffs(uint32_t x) {
  return (uint32_t)__builtin_ffs((int)x);
}

uint32_t __pony_ffsll(uint64_t x) {
  return (uint32_t)__builtin_ffsll((long long int)x);
}

uint32_t __pony_ctz(uint32_t x) {
  return (uint32_t)__builtin_ctz(x);
}

uint32_t __pony_clz(uint32_t x) {
  return (uint32_t)__builtin_clz(x);
}

uint32_t __pony_clzll(uint64_t x) {
  return (uint32_t)__builtin_clzll(x);
}
#endif
