#define PONY_WANT_ATOMIC_DEFS
#ifdef __linux__
#define _GNU_SOURCE
#endif
#include <platform.h>

#if defined(PLATFORM_IS_LINUX) || defined(PLATFORM_IS_BSD)
  #include <sched.h>
  #include <stdlib.h>
  #include <unistd.h>
  #include <stdio.h>
#elif defined(PLATFORM_IS_MACOSX)
  #include <unistd.h>
  #include <mach/mach.h>
#  if defined(PLATFORM_IS_ARM)
  #include <mach/mach_time.h>
#  endif
  #include <mach/thread_policy.h>
#elif defined(PLATFORM_IS_WINDOWS)
  #include <processtopologyapi.h>
#elif defined(PLATFORM_IS_EMSCRIPTEN)
  #include <emscripten.h>
  #include <emscripten/threading.h>
#endif

#include "cpu.h"
#include "../mem/pool.h"

#include <errno.h>
#include <limits.h>
#include <time.h>

#if defined(PLATFORM_IS_LINUX)
  #include <linux/futex.h>
  #include <sys/syscall.h>
#elif defined(PLATFORM_IS_FREEBSD)
  #include <sys/types.h>
  #include <sys/umtx.h>
#elif defined(PLATFORM_IS_OPENBSD)
  #include <sys/futex.h>
#elif defined(PLATFORM_IS_MACOSX)
  #include <dlfcn.h>
#endif

#if defined(PLATFORM_IS_LINUX)
static uint32_t avail_cpu_count;
static uint32_t* avail_cpu_list;
static uint32_t avail_cpu_size;
#endif

#if defined(PLATFORM_IS_MACOSX) || (defined(PLATFORM_IS_BSD) && !defined(PLATFORM_IS_OPENBSD))

#include <sys/types.h>
#include <sys/sysctl.h>

static uint32_t property(const char* key)
{
  int value = 0;
  size_t len = sizeof(int);
  int err = sysctlbyname(key, &value, &len, NULL, 0);
  return (err == 0 ? value : 0);
}
#endif

#if defined(PLATFORM_IS_OPENBSD)

static uint32_t cpus_online(void)
{
  int value = (int) sysconf(_SC_NPROCESSORS_ONLN);
  return value;
}

#endif

// Number of cores
static uint32_t hw_cpu_count;

#if defined(PLATFORM_IS_LINUX)
static bool cpu_physical(uint32_t cpu)
{
  char file[FILENAME_MAX];
  snprintf(file, FILENAME_MAX,
    "/sys/devices/system/cpu/cpu%d/topology/thread_siblings_list", cpu);

  FILE* fp = fopen(file, "r");

  if(fp != NULL)
  {
    char name[16];
    size_t len = fread(name, 1, 15, fp);
    name[len] = '\0';
    fclose(fp);

    if(cpu != (uint32_t)atoi(name))
      return false;
  }

  return true;
}

static uint32_t cpu_add_mask_to_list(uint32_t i, cpu_set_t* mask)
{
  uint32_t count = CPU_COUNT(mask);
  uint32_t index = 0;
  uint32_t found = 0;

  while(found < count)
  {
    if(CPU_ISSET(index, mask))
    {
      avail_cpu_list[i++] = index;
      found++;
    }

    index++;
  }

  return i;
}
#endif

void ponyint_cpu_init()
{
#if defined(PLATFORM_IS_LINUX)
  cpu_set_t all_cpus;
  cpu_set_t hw_cpus;
  cpu_set_t ht_cpus;

  sched_getaffinity(0, sizeof(cpu_set_t), &all_cpus);
  CPU_ZERO(&hw_cpus);
  CPU_ZERO(&ht_cpus);

  avail_cpu_size = avail_cpu_count = CPU_COUNT(&all_cpus);
  uint32_t index = 0;
  uint32_t found = 0;

  while(found < avail_cpu_count)
  {
    if(CPU_ISSET(index, &all_cpus))
    {
      if(cpu_physical(index))
        CPU_SET(index, &hw_cpus);
      else
        CPU_SET(index, &ht_cpus);

      found++;
    }

    index++;
  }

  hw_cpu_count = CPU_COUNT(&hw_cpus);

  if(ponyint_numa_init())
  {
    uint32_t numa_count = ponyint_numa_cores();

    if(avail_cpu_count > numa_count)
      avail_cpu_size = numa_count;

    avail_cpu_list =
      (uint32_t*)ponyint_pool_alloc_size(avail_cpu_size * sizeof(uint32_t));
    avail_cpu_count =
      ponyint_numa_core_list(&hw_cpus, &ht_cpus, avail_cpu_list);
  } else {
    avail_cpu_list =
      (uint32_t*)ponyint_pool_alloc_size(avail_cpu_size * sizeof(uint32_t));

    uint32_t i = 0;
    i = cpu_add_mask_to_list(i, &hw_cpus);
    i = cpu_add_mask_to_list(i, &ht_cpus);
  }
#elif defined(PLATFORM_IS_FREEBSD)
  hw_cpu_count = property("kern.smp.cores");
  if (hw_cpu_count == 0) {
    hw_cpu_count = property("hw.ncpu");
  }
#elif defined(PLATFORM_IS_DRAGONFLY)
  hw_cpu_count = property("hw.cpu_topology_core_ids");  // # of real cores per package
  hw_cpu_count *= property("hw.cpu_topology_phys_ids"); // # of physical packages
  if (hw_cpu_count == 0) {
    hw_cpu_count = property("hw.ncpu");
  }
#elif defined(PLATFORM_IS_OPENBSD)
  hw_cpu_count = cpus_online();
#elif defined(PLATFORM_IS_BSD)
  hw_cpu_count = property("hw.ncpu");
#elif defined(PLATFORM_IS_MACOSX)
  hw_cpu_count = property("hw.physicalcpu");
#elif defined(PLATFORM_IS_EMSCRIPTEN)
  hw_cpu_count = emscripten_num_logical_cores();
#elif defined(PLATFORM_IS_WINDOWS)
  PSYSTEM_LOGICAL_PROCESSOR_INFORMATION info = NULL;
  PSYSTEM_LOGICAL_PROCESSOR_INFORMATION ptr = NULL;
  DWORD len = 0;
  DWORD offset = 0;

  while(true)
  {
    DWORD new_len = len;
    DWORD rc = GetLogicalProcessorInformation(info, &new_len);

    if(rc != FALSE)
      break;

    if(GetLastError() == ERROR_INSUFFICIENT_BUFFER)
    {
      ptr = info = (PSYSTEM_LOGICAL_PROCESSOR_INFORMATION)
        ponyint_pool_realloc_size(len, new_len, ptr);
      len = new_len;
      continue;
    } else {
      if(ptr != NULL)
        ponyint_pool_free_size(len, ptr);

      return;
    }
  }

  while((offset + sizeof(SYSTEM_LOGICAL_PROCESSOR_INFORMATION)) <= len)
  {
    switch(info->Relationship)
    {
      case RelationProcessorCore:
        hw_cpu_count++;
        break;

      default: {}
    }

    offset += sizeof(SYSTEM_LOGICAL_PROCESSOR_INFORMATION);
    info++;
  }

  if(ptr != NULL)
    ponyint_pool_free_size(len, ptr);
#endif
}

uint32_t ponyint_cpu_count()
{
  return hw_cpu_count;
}

uint32_t ponyint_cpu_assign(uint32_t count, scheduler_t* scheduler,
  bool pin, bool pinasio, bool pinpat, bool pin_tracing_thread, uint32_t* tracing_cpu)
{
  uint32_t asio_cpu = -1;
  uint32_t pat_cpu = -1;
  *tracing_cpu = -1;

  if(!pin)
  {
    for(uint32_t i = 0; i < count; i++)
    {
      scheduler[i].cpu = -1;
      scheduler[i].node = 0;
    }

    return asio_cpu;
  }

#if defined(PLATFORM_IS_LINUX)
  for(uint32_t i = 0; i < count; i++)
  {
    uint32_t cpu = avail_cpu_list[i % avail_cpu_count];
    scheduler[i].cpu = cpu;
    scheduler[i].node = ponyint_numa_node_of_cpu(cpu);
  }

  // If pinning asio thread to a core is requested override the default
  // asio_cpu of -1
  if(pinasio)
    asio_cpu = avail_cpu_list[count % avail_cpu_count];

  if(pinpat)
    pat_cpu = avail_cpu_list[(count + 1) % avail_cpu_count];

  if(pin_tracing_thread)
    *tracing_cpu = avail_cpu_list[(count + 2) % avail_cpu_count];

  ponyint_pool_free_size(avail_cpu_size * sizeof(uint32_t), avail_cpu_list);
  avail_cpu_list = NULL;
  avail_cpu_count = avail_cpu_size = 0;
#elif defined(PLATFORM_IS_BSD)
  // FreeBSD does not currently do thread pinning, as we can't yet determine
  // which cores are hyperthreads.

  // If pinning asio thread to a core is requested override the default
  // asio_cpu of -1
  if(pinasio)
    asio_cpu = count % hw_cpu_count;

  if(pinpat)
    pat_cpu = (count + 1) % hw_cpu_count;

  if(pin_tracing_thread)
    *tracing_cpu = (count + 2) % hw_cpu_count;

  for(uint32_t i = 0; i < count; i++)
  {
    scheduler[i].cpu = i % hw_cpu_count;
    scheduler[i].node = 0;
  }
#else
  // Affinity groups rather than processor numbers.
  for(uint32_t i = 0; i < count; i++)
  {
    scheduler[i].cpu = i;
    scheduler[i].node = 0;
  }

  // If pinning asio thread to a core is requested override the default
  // asio_cpu of -1
  if(pinasio)
    asio_cpu = count;

  if(pinpat)
    pat_cpu = (count + 1);

  if(pin_tracing_thread)
    *tracing_cpu = (count + 2);
#endif

  // set the affinity of the current thread (nain thread) which is the pinned
  // actor thread
  ponyint_cpu_affinity(pat_cpu);

  return asio_cpu;
}

void ponyint_cpu_affinity(uint32_t cpu)
{
  if(cpu == (uint32_t)-1)
    return;

#if defined(PLATFORM_IS_LINUX)
    cpu_set_t set;
    CPU_ZERO(&set);
    CPU_SET(cpu, &set);

    sched_setaffinity(0, sizeof(cpu_set_t), &set);
#elif defined(PLATFORM_IS_BSD)
  // No pinning, since we cannot yet determine hyperthreads vs physical cores.
#elif defined(PLATFORM_IS_MACOSX)
  thread_affinity_policy_data_t policy;
  policy.affinity_tag = cpu;

  thread_policy_set(mach_thread_self(), THREAD_AFFINITY_POLICY,
    (thread_policy_t)&policy, THREAD_AFFINITY_POLICY_COUNT);
#elif defined(PLATFORM_IS_WINDOWS)
  GROUP_AFFINITY affinity;
  affinity.Mask = (uint64_t)1 << (cpu >> 6);
  affinity.Group = (cpu % 64);

  SetThreadGroupAffinity(ponyint_thread_self(), &affinity, NULL);
#endif
}

/**
 * Only nanosleep if sufficient cycles have elapsed.
 */
void ponyint_cpu_core_pause(uint64_t tsc, uint64_t tsc2, bool yield)
{
  uint64_t diff = ponyint_cpu_tick_diff(tsc, tsc2);

  // 10m cycles is about 3ms
  if(diff < 10000000)
    return;

  if(yield)
  {
#ifdef PLATFORM_IS_WINDOWS
    DWORD ts = 0;
#else
    struct timespec ts = {0, 0};
#endif

    // A billion cycles is roughly half a second, depending on clock speed.
    if(diff > 10000000000)
    {
      // If it has been 10 billion cycles, pause 30 ms.
#ifdef PLATFORM_IS_WINDOWS
      ts = 30;
#else
      ts.tv_nsec = 30000000;
#endif
    } else if(diff > 3000000000) {
      // If it has been 3 billion cycles, pause 10 ms.
#ifdef PLATFORM_IS_WINDOWS
      ts = 10;
#else
      ts.tv_nsec = 10000000;
#endif
    } else if(diff > 1000000000) {
      // If it has been 1 billion cycles, pause 1 ms.
#ifdef PLATFORM_IS_WINDOWS
      ts = 1;
#else
      ts.tv_nsec = 1000000;
#endif
    }
    else
    {
#ifdef PLATFORM_IS_WINDOWS
      // Windows minimum for pause is 1 millisecond which is a long time
      // compared to what we want. Instead, let's not yield. But to go a little
      // too fast then 10x too slow for waking up.
      ts = 0;
#else
      // Otherwise, pause for 100 microseconds
      ts.tv_nsec = 100000;
#endif
    }

#ifdef PLATFORM_IS_WINDOWS
    SleepEx(ts, true);
#else
    nanosleep(&ts, NULL);
#endif
  }
}

/**
 * Sleep for at least ns nanoseconds. The floor is the contract:
 * platform timer granularity (Windows especially, ~15ms) can make the
 * actual pause considerably longer than asked.
 */
void ponyint_cpu_sleep_ns(uint64_t ns)
{
#ifdef PLATFORM_IS_WINDOWS
  DWORD ms = (DWORD)(ns / 1000000);

  if(ms == 0)
    ms = 1;

  SleepEx(ms, true);
#else
  struct timespec ts;
  ts.tv_sec = (time_t)(ns / 1000000000);
  ts.tv_nsec = (long)(ns % 1000000000);
  nanosleep(&ts, NULL);
#endif
}

void ponyint_cpu_relax()
{
#if defined(PLATFORM_IS_X86) && !defined(PLATFORM_IS_VISUAL_STUDIO)
  asm volatile("pause" ::: "memory");
#endif
}

uint64_t ponyint_cpu_tick()
{
#if defined PLATFORM_IS_ARM
# if defined(__APPLE__)
  return clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
# elif defined(PLATFORM_IS_WINDOWS)
  LARGE_INTEGER PerformanceCount;
  QueryPerformanceCounter(&PerformanceCount);
  return PerformanceCount.QuadPart;
# else
#   if defined ARMV6
  // V6 is the earliest arch that has a standard cyclecount
  uint32_t pmccntr;
  uint32_t pmuseren;
  uint32_t pmcntenset;

  // Read the user mode perf monitor counter access permissions.
  asm volatile ("mrc p15, 0, %0, c9, c14, 0" : "=r" (pmuseren));

  // Allows reading perfmon counters for user mode code.
  if(pmuseren & 1)
  {
    asm volatile ("mrc p15, 0, %0, c9, c12, 1" : "=r" (pmcntenset));

    // Is it counting?
    if(pmcntenset & 0x80000000ul)
    {
      // The counter is set up to count every 64th cycle
      asm volatile ("mrc p15, 0, %0, c9, c13, 0" : "=r" (pmccntr));
      // Widen before shifting: pmccntr is 32 bits, so a bare `pmccntr << 6`
      // is 32-bit arithmetic and discards the top 6 bits, wrapping every 2^32
      // cycles. The cast keeps all 38 significant bits (32-bit counter scaled
      // by 64). This is the only ponyint_cpu_tick() path that wraps within a
      // process lifetime; PONY_CPU_TICK_BITS below and ponyint_cpu_tick_diff()
      // depend on this 38-bit width, so keep them in sync with this shift.
      return ((uint64_t)pmccntr) << 6;
    }
  }
#   endif

#   if defined(PLATFORM_IS_LINUX)
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC_RAW, &ts);
  return (ts.tv_sec * 1000000000) + ts.tv_nsec;
#   else
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (ts.tv_sec * 1000000000) + ts.tv_nsec;
#   endif
# endif
#elif defined PLATFORM_IS_X86
# if defined(PLATFORM_IS_CLANG_OR_GCC)
#   ifdef __clang__
  return __builtin_readcyclecounter();
#   else
  return __builtin_ia32_rdtsc();
#   endif
# elif defined(PLATFORM_IS_WINDOWS)
  return __rdtsc();
# endif
#elif defined PLATFORM_IS_EMSCRIPTEN
  return (uint64_t)(emscripten_get_now() * 1e6);
#elif defined PLATFORM_IS_RISCV
  uint64_t cycles;
  asm("rdcycle %0" : "=r"(cycles));
  return cycles;
#endif
}

// Width, in bits, of the value ponyint_cpu_tick() returns. Every path is an
// effectively non-wrapping 64-bit value (rdtsc, clock_gettime nanoseconds,
// QueryPerformanceCounter, rdcycle, emscripten) except the AArch32 hardware
// PMU path, which returns a 32-bit PMCCNTR scaled to 38 bits and wraps every
// 2^38 cycles (a couple of minutes at GHz clocks). This condition must stay
// byte-identical to the one guarding the `pmccntr` return in
// ponyint_cpu_tick(): if it drifts, diffs are masked at the wrong width.
#if defined PLATFORM_IS_ARM && !defined(__APPLE__) && \
  !defined(PLATFORM_IS_WINDOWS) && defined ARMV6
#  define PONY_CPU_TICK_BITS 38
#else
#  define PONY_CPU_TICK_BITS 64
#endif

// Elapsed ticks between two ponyint_cpu_tick() readings, correct across a
// single wrap of a `bits`-wide counter. For a 64-bit counter the unsigned
// subtraction is already correct modulo 2^64, so we return it directly (and
// avoid the undefined `1 << 64`). For a narrower counter we take the result
// modulo 2^bits, which recovers the true elapsed value as long as it is
// smaller than 2^bits. A longer interval reads as its value modulo 2^bits; see
// ponyint_cpu_tick_diff for the one place that happens and why it stays
// harmless.
uint64_t ponyint_cpu_tick_diff_bits(uint64_t supposedly_earlier,
  uint64_t supposedly_later, uint32_t bits)
{
  uint64_t raw = supposedly_later - supposedly_earlier;

  if(bits >= 64)
    return raw;

  return raw & ((UINT64_C(1) << bits) - 1);
}

// The wrapping cycle counter is the AArch32 PMU path in ponyint_cpu_tick(),
// not the `clock_gettime` fallback: the nanosecond clock is 64 bits and would
// take centuries to wrap. On an ARMV6 build either counter may be live at
// runtime (the PMU value when user-mode access is enabled, otherwise the
// nanosecond clock), so we mask at the narrower 38-bit width. Nearly every
// elapsed value the scheduler compares against a threshold is far below 2^38 in
// its unit, so the mask returns the true value. The exception is the steal
// loop, which diffs against a baseline taken on entry and can span an
// arbitrarily long idle/suspend: when that exceeds the wrap period the value
// read is the true elapsed modulo the counter width. The worst case is a single
// transient, self-correcting timing decision (a delayed suspend, never an early
// one, never a correctness error) -- still far better than the raw subtraction
// this replaces, which misfired on every wrap.
uint64_t ponyint_cpu_tick_diff(uint64_t supposedly_earlier,
  uint64_t supposedly_later)
{
  return ponyint_cpu_tick_diff_bits(supposedly_earlier, supposedly_later,
    PONY_CPU_TICK_BITS);
}

#if defined(PLATFORM_IS_LINUX)
static cpu_set_t saved_affinity;
static bool affinity_saved = false;
#endif

void ponyint_cpu_affinity_save()
{
#if defined(PLATFORM_IS_LINUX)
  affinity_saved =
    (sched_getaffinity(0, sizeof(cpu_set_t), &saved_affinity) == 0);
#endif
}

void ponyint_cpu_affinity_restore()
{
#if defined(PLATFORM_IS_LINUX)
  if(affinity_saved)
    sched_setaffinity(0, sizeof(cpu_set_t), &saved_affinity);
#endif
}

// Waiting on a word. Each platform's call sleeps only while the word still
// holds the value the caller read, so a change made before the call makes it
// return at once.

// Set when a platform wait reports an error it shouldn't, such as ENOSYS from
// futex_time64 on an older kernel. From then on every wait is a timed sleep,
// so a wait that can't block never turns the idle loops into a spin.
static PONY_ATOMIC(bool) wait_broken;

static PONY_ATOMIC(bool) force_wait_error_for_test;
static PONY_ATOMIC(bool) force_unsupported_for_test;

#if defined(PLATFORM_IS_MACOSX)
// os_sync_wait_on_address_with_timeout and os_sync_wake_by_address_all arrived
// in macOS 14.4. Looking them up at run time keeps libponyrt free of a link
// reference that an older SDK can't resolve. The constants match
// <os/os_sync_wait_on_address.h>.
typedef int (*os_sync_wait_fn)(void* addr, uint64_t value, size_t size,
  uint32_t flags, uint32_t clockid, uint64_t timeout_ns);
typedef int (*os_sync_wake_fn)(void* addr, size_t size, uint32_t flags);

#define PONY_OS_CLOCK_MACH_ABSOLUTE_TIME 32

static PONY_ATOMIC(int) os_sync_state; // 0 unknown, 1 present, 2 absent
static os_sync_wait_fn os_sync_wait;
static os_sync_wake_fn os_sync_wake;

static bool os_sync_present()
{
  int state = atomic_load_explicit(&os_sync_state, memory_order_acquire);

  if(state == 0)
  {
    os_sync_wait = (os_sync_wait_fn)dlsym(RTLD_DEFAULT,
      "os_sync_wait_on_address_with_timeout");
    os_sync_wake = (os_sync_wake_fn)dlsym(RTLD_DEFAULT,
      "os_sync_wake_by_address_all");
    state = ((os_sync_wait != NULL) && (os_sync_wake != NULL)) ? 1 : 2;
    // Racing first calls compute the same answer, so either store wins.
    atomic_store_explicit(&os_sync_state, state, memory_order_release);
  }

  return state == 1;
}
#endif

static bool platform_has_wait()
{
#if defined(PLATFORM_IS_LINUX) || defined(PLATFORM_IS_WINDOWS) || \
  defined(PLATFORM_IS_FREEBSD) || defined(PLATFORM_IS_OPENBSD) || \
  defined(PLATFORM_IS_DRAGONFLY)
  return true;
#elif defined(PLATFORM_IS_MACOSX)
  return os_sync_present();
#else
  return false;
#endif
}

bool ponyint_wake_supported()
{
  if(atomic_load_explicit(&force_unsupported_for_test, memory_order_relaxed))
    return false;

  if(atomic_load_explicit(&wait_broken, memory_order_relaxed))
    return false;

  return platform_has_wait();
}

static uint64_t wake_now_ns()
{
#if defined(PLATFORM_IS_WINDOWS)
  return (uint64_t)GetTickCount64() * 1000000;
#else
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return ((uint64_t)ts.tv_sec * 1000000000) + (uint64_t)ts.tv_nsec;
#endif
}

// Waits while *word == seen, for at most ns. Returns false on an error that
// means the platform wait can't be used; a wake, a timeout, a changed value
// or an interruption all return true.
static bool platform_wait(PONY_ATOMIC(uint32_t)* word, uint32_t seen,
  uint64_t ns)
{
  if(atomic_load_explicit(&force_wait_error_for_test, memory_order_relaxed))
    return false;

#if defined(PLATFORM_IS_LINUX)
  long r;

  if(sizeof(time_t) > sizeof(long))
  {
    // A 32-bit target with a 64-bit time_t: SYS_futex reads a timespec of
    // two longs.
#  if defined(SYS_futex_time64)
    struct timespec ts;
    ts.tv_sec = (time_t)(ns / 1000000000);
    ts.tv_nsec = (long)(ns % 1000000000);
    r = syscall(SYS_futex_time64, word, FUTEX_WAIT_PRIVATE, seen, &ts,
      NULL, 0);
#  else
    struct { long tv_sec; long tv_nsec; } kts;
    kts.tv_sec = (long)(ns / 1000000000);
    kts.tv_nsec = (long)(ns % 1000000000);
    r = syscall(SYS_futex, word, FUTEX_WAIT_PRIVATE, seen, &kts, NULL, 0);
#  endif
  } else {
    struct timespec ts;
    ts.tv_sec = (time_t)(ns / 1000000000);
    ts.tv_nsec = (long)(ns % 1000000000);
    r = syscall(SYS_futex, word, FUTEX_WAIT_PRIVATE, seen, &ts, NULL, 0);
  }

  if(r == 0)
    return true;

  return (errno == EAGAIN) || (errno == ETIMEDOUT) || (errno == EINTR);
#elif defined(PLATFORM_IS_WINDOWS)
  uint64_t ms = (ns + 999999) / 1000000;

  if(ms >= INFINITE)
    ms = INFINITE - 1;

  if(WaitOnAddress((volatile VOID*)word, &seen, sizeof(uint32_t),
    (DWORD)ms))
    return true;

  return GetLastError() == ERROR_TIMEOUT;
#elif defined(PLATFORM_IS_MACOSX)
  // A zero timeout is an error, so wait at least a nanosecond.
  if(ns == 0)
    ns = 1;

  if(os_sync_wait((void*)word, seen, sizeof(uint32_t), 0,
    PONY_OS_CLOCK_MACH_ABSOLUTE_TIME, ns) >= 0)
    return true;

  return (errno == ETIMEDOUT) || (errno == EINTR);
#elif defined(PLATFORM_IS_FREEBSD)
  struct _umtx_time t;
  t._timeout.tv_sec = (time_t)(ns / 1000000000);
  t._timeout.tv_nsec = (long)(ns % 1000000000);
  t._flags = 0;
  t._clockid = CLOCK_MONOTONIC;

  if(_umtx_op((void*)word, UMTX_OP_WAIT_UINT_PRIVATE, seen,
    (void*)(uintptr_t)sizeof(t), &t) == 0)
    return true;

  return (errno == ETIMEDOUT) || (errno == EINTR);
#elif defined(PLATFORM_IS_OPENBSD)
  struct timespec ts;
  ts.tv_sec = (time_t)(ns / 1000000000);
  ts.tv_nsec = (long)(ns % 1000000000);

  if(futex((volatile uint32_t*)word, FUTEX_WAIT | FUTEX_PRIVATE_FLAG,
    (int)seen, &ts, NULL) == 0)
    return true;

  return (errno == EAGAIN) || (errno == ETIMEDOUT) || (errno == EINTR) ||
    (errno == ECANCELED);
#elif defined(PLATFORM_IS_DRAGONFLY)
  // A zero timeout means wait forever.
  uint64_t us = ns / 1000;

  if(us == 0)
    us = 1;
  else if(us > INT_MAX)
    us = INT_MAX;

  if(umtx_sleep((volatile const int*)word, (int)seen, (int)us) == 0)
    return true;

  return (errno == EWOULDBLOCK) || (errno == EINTR) || (errno == EBUSY);
#else
  (void)word;
  (void)seen;
  (void)ns;
  return false;
#endif
}

static void platform_wake(PONY_ATOMIC(uint32_t)* word)
{
  // Errors are ignored: macOS reports ENOENT when nobody waits, and a missed
  // wake costs at most the caller's timeout.
#if defined(PLATFORM_IS_LINUX)
  syscall(SYS_futex, word, FUTEX_WAKE_PRIVATE, INT_MAX, NULL, NULL, 0);
#elif defined(PLATFORM_IS_WINDOWS)
  WakeByAddressAll((PVOID)word);
#elif defined(PLATFORM_IS_MACOSX)
  if(os_sync_present())
    os_sync_wake((void*)word, sizeof(uint32_t), 0);
#elif defined(PLATFORM_IS_FREEBSD)
  _umtx_op((void*)word, UMTX_OP_WAKE_PRIVATE, INT_MAX, NULL, NULL);
#elif defined(PLATFORM_IS_OPENBSD)
  futex((volatile uint32_t*)word, FUTEX_WAKE | FUTEX_PRIVATE_FLAG, INT_MAX,
    NULL, NULL);
#elif defined(PLATFORM_IS_DRAGONFLY)
  umtx_wakeup((volatile const int*)word, 0);
#else
  (void)word;
#endif
}

uint32_t ponyint_wake_prepare(ponyint_wake_t* w)
{
  return atomic_load_explicit(&w->word, memory_order_seq_cst);
}

void ponyint_wake_wait(ponyint_wake_t* w, uint32_t seen, uint64_t ns)
{
  atomic_store_explicit(&w->sleeping, true, memory_order_seq_cst);

  // Re-read after publishing `sleeping`: a waker that bumped the word before
  // it could see `sleeping` is caught here, whatever the platform's own
  // compare guarantees.
  if(atomic_load_explicit(&w->word, memory_order_seq_cst) == seen)
  {
    if(!ponyint_wake_supported())
    {
      ponyint_cpu_sleep_ns(ns);
    } else {
      uint64_t deadline = wake_now_ns() + ns;
      uint64_t remaining = ns;

      while(true)
      {
        if(!platform_wait(&w->word, seen, remaining))
        {
          atomic_store_explicit(&wait_broken, true, memory_order_relaxed);
          ponyint_cpu_sleep_ns(remaining);
          break;
        }

        if(atomic_load_explicit(&w->word, memory_order_acquire) != seen)
          break;

        // A spurious return or an interruption: wait out the rest.
        uint64_t now = wake_now_ns();

        if(now >= deadline)
          break;

        remaining = deadline - now;
      }
    }
  }

  atomic_store_explicit(&w->sleeping, false, memory_order_relaxed);
}

void ponyint_wake(ponyint_wake_t* w)
{
  atomic_fetch_add_explicit(&w->word, 1, memory_order_seq_cst);

  if(atomic_load_explicit(&w->sleeping, memory_order_seq_cst) &&
    ponyint_wake_supported())
    platform_wake(&w->word);
}

void ponyint_wake_force_wait_error_for_test(bool force)
{
  atomic_store_explicit(&force_wait_error_for_test, force,
    memory_order_relaxed);
}

void ponyint_wake_force_unsupported_for_test(bool force)
{
  atomic_store_explicit(&force_unsupported_for_test, force,
    memory_order_relaxed);
}

bool ponyint_wake_sleeping_for_test(ponyint_wake_t* w)
{
  return atomic_load_explicit(&w->sleeping, memory_order_seq_cst);
}

bool ponyint_wake_broken_for_test()
{
  return atomic_load_explicit(&wait_broken, memory_order_relaxed);
}
