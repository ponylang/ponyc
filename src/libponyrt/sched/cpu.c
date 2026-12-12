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
#include <string.h>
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

#if defined(PLATFORM_IS_LINUX) || defined(PLATFORM_IS_WINDOWS)
// The processors ponyint_cpu_assign hands out, physical cores first, then
// their hyperthreads.
static uint32_t avail_cpu_count;
static uint32_t* avail_cpu_list;
static uint32_t avail_cpu_size;

static void free_avail_cpu_list()
{
  if(avail_cpu_list != NULL)
    ponyint_pool_free_size(avail_cpu_size * sizeof(uint32_t), avail_cpu_list);

  avail_cpu_list = NULL;
  avail_cpu_count = avail_cpu_size = 0;
}
#endif

uint32_t ponyint_cpu_order_cores(const cpu_core_mask_t* cores, uint32_t count,
  uint32_t* list)
{
  uint32_t n = 0;

  for(uint32_t i = 0; i < count; i++)
  {
    if(cores[i].mask != 0)
      list[n++] = (cores[i].group * 64) + (__pony_ffsll(cores[i].mask) - 1);
  }

  for(uint32_t i = 0; i < count; i++)
  {
    uint64_t rest = cores[i].mask & (cores[i].mask - 1);

    while(rest != 0)
    {
      list[n++] = (cores[i].group * 64) + (__pony_ffsll(rest) - 1);
      rest &= rest - 1;
    }
  }

  return n;
}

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
bool ponyint_cpu_first_sibling(const char* siblings, uint32_t cpu,
  const cpu_set_t* affinity)
{
  // The list is in ascending order, so only the entries before `cpu` matter.
  const char* p = siblings;

  while((*p >= '0') && (*p <= '9'))
  {
    char* end;
    unsigned long first = strtoul(p, &end, 10);
    unsigned long last = first;

    if(*end == '-')
    {
      p = end + 1;

      if((*p < '0') || (*p > '9'))
        break;

      last = strtoul(p, &end, 10);
    }

    for(unsigned long s = first; (s <= last) && (s < cpu); s++)
    {
      if(CPU_ISSET(s, affinity))
        return false;
    }

    if((last >= cpu) || (*end != ','))
      break;

    p = end + 1;
  }

  return true;
}

// Whether `cpu` is the lowest of its hyperthread siblings in `affinity`. A
// CPU whose sibling list can't be read counts as a core of its own.
static bool cpu_physical(uint32_t cpu, const cpu_set_t* affinity)
{
  char file[FILENAME_MAX];
  snprintf(file, FILENAME_MAX,
    "/sys/devices/system/cpu/cpu%u/topology/thread_siblings_list", cpu);

  FILE* fp = fopen(file, "re");

  if(fp == NULL)
    return true;

  char buf[4096];
  size_t len = fread(buf, 1, sizeof(buf) - 1, fp);
  bool whole = feof(fp) != 0;
  fclose(fp);
  buf[len] = '\0';

  // A list longer than the buffer is cut off, possibly inside a number, so
  // only a whole list is used.
  if(!whole)
    return true;

  return ponyint_cpu_first_sibling(buf, cpu, affinity);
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
#if defined(PLATFORM_IS_LINUX) || defined(PLATFORM_IS_WINDOWS)
  free_avail_cpu_list();
#endif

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
      if(cpu_physical(index, &all_cpus))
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
  hw_cpu_count = 0;

  GROUP_AFFINITY self;
  memset(&self, 0, sizeof(self));
  GetThreadGroupAffinity(GetCurrentThread(), &self);

  // GetProcessAffinityMask reports the affinity within one group: the calling
  // thread's primary group on Windows 11, the process's only group before
  // that. Before Windows 11 it reports zero masks when the process's threads
  // span groups. This runs before the runtime moves any thread, so the calling
  // thread's group is its primary group.
  DWORD_PTR process_mask = 0;
  DWORD_PTR system_mask = 0;
  GetProcessAffinityMask(GetCurrentProcess(), &process_mask, &system_mask);

  char* buf = NULL;
  DWORD len = 0;
  DWORD used = 0;

  while(true)
  {
    DWORD new_len = len;

    if(GetLogicalProcessorInformationEx(RelationProcessorCore,
      (PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX)buf, &new_len))
    {
      used = new_len;
      break;
    }

    if(GetLastError() != ERROR_INSUFFICIENT_BUFFER)
    {
      if(buf != NULL)
        ponyint_pool_free_size(len, buf);

      hw_cpu_count = GetActiveProcessorCount(self.Group);
      return;
    }

    buf = (char*)ponyint_pool_realloc_size(len, new_len, buf);
    len = new_len;
  }

  uint32_t cores = 0;

  for(DWORD offset = 0; offset < used;)
  {
    PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX info =
      (PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX)(buf + offset);

    if(info->Size == 0)
      break;

    cores++;
    offset += info->Size;
  }

  size_t cores_size = cores * sizeof(cpu_core_mask_t);
  cpu_core_mask_t* core_masks = NULL;
  uint32_t processors = 0;
  uint32_t i = 0;

  if(cores > 0)
    core_masks = (cpu_core_mask_t*)ponyint_pool_alloc_size(cores_size);

  // The calling thread's group comes first, so the default number of
  // schedulers, which is its core count, is placed in that group.
  for(int pass = 0; pass < 2; pass++)
  {
    for(DWORD offset = 0; (offset < used) && (i < cores);)
    {
      PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX info =
        (PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX)(buf + offset);
      GROUP_AFFINITY* core = &info->Processor.GroupMask[0];
      bool own_group = (core->Group == self.Group);
      offset += info->Size;

      if(own_group != (pass == 0))
        continue;

      uint64_t mask = core->Mask;

      if(own_group)
      {
        hw_cpu_count++;

        if(process_mask != 0)
          mask &= process_mask;
      }

      core_masks[i].group = core->Group;
      core_masks[i].mask = mask;
      processors += __pony_popcount((uint32_t)mask) +
        __pony_popcount((uint32_t)(mask >> 32));
      i++;
    }
  }

  ponyint_pool_free_size(len, buf);

  if(processors > 0)
  {
    avail_cpu_size = processors;
    avail_cpu_list =
      (uint32_t*)ponyint_pool_alloc_size(avail_cpu_size * sizeof(uint32_t));
    avail_cpu_count = ponyint_cpu_order_cores(core_masks, i, avail_cpu_list);
  }

  if(core_masks != NULL)
    ponyint_pool_free_size(cores_size, core_masks);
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

#if defined(PLATFORM_IS_LINUX) || defined(PLATFORM_IS_WINDOWS)
  if(avail_cpu_count == 0)
    pin = false;
#endif

  if(!pin)
  {
    for(uint32_t i = 0; i < count; i++)
    {
      scheduler[i].cpu = -1;
      scheduler[i].node = 0;
    }

#if defined(PLATFORM_IS_LINUX) || defined(PLATFORM_IS_WINDOWS)
    free_avail_cpu_list();
#endif
    return asio_cpu;
  }

#if defined(PLATFORM_IS_LINUX) || defined(PLATFORM_IS_WINDOWS)
  for(uint32_t i = 0; i < count; i++)
  {
    uint32_t cpu = avail_cpu_list[i % avail_cpu_count];
    scheduler[i].cpu = cpu;
#if defined(PLATFORM_IS_LINUX)
    scheduler[i].node = ponyint_numa_node_of_cpu(cpu);
#else
    scheduler[i].node = 0;
#endif
  }

  // If pinning asio thread to a core is requested override the default
  // asio_cpu of -1
  if(pinasio)
    asio_cpu = avail_cpu_list[count % avail_cpu_count];

  if(pinpat)
    pat_cpu = avail_cpu_list[(count + 1) % avail_cpu_count];

  if(pin_tracing_thread)
    *tracing_cpu = avail_cpu_list[(count + 2) % avail_cpu_count];

  free_avail_cpu_list();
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
  // macOS affinity tags rather than processor numbers.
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
  // Processor numbers are `group * 64 + number`; see ponyint_cpu_order_cores.
  GROUP_AFFINITY affinity;
  memset(&affinity, 0, sizeof(affinity));
  affinity.Group = (WORD)(cpu >> 6);
  affinity.Mask = (KAFFINITY)1 << (cpu & 63);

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
static uint64_t wake_now_ns();

void ponyint_cpu_sleep_ns(uint64_t ns)
{
#ifdef PLATFORM_IS_WINDOWS
  DWORD ms = (DWORD)(ns / 1000000);

  if(ms == 0)
    ms = 1;

  SleepEx(ms, true);
#else
  // A caught signal ends a nanosleep early, and the time left that it reports
  // can be less than the time actually left, so sleep until the monotonic
  // clock is ns past the start.
  uint64_t start = wake_now_ns();
  uint64_t left = ns;

  while(true)
  {
    struct timespec ts;
    ts.tv_sec = (time_t)(left / 1000000000);
    ts.tv_nsec = (long)(left % 1000000000);

    if((nanosleep(&ts, NULL) != 0) && (errno != EINTR))
      return;

    uint64_t elapsed = wake_now_ns() - start;

    if(elapsed >= ns)
      return;

    left = ns - elapsed;
  }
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

pony_static_assert(PONY_CPU_TICK_BITS >= PONY_CPU_TICK_BITS_MIN,
  "PONY_CPU_TICK_BITS_MIN must not exceed any platform's tick width");

// Elapsed ticks between two ponyint_cpu_tick() readings, correct across a
// single wrap of a `bits`-wide counter. For a 64-bit counter the unsigned
// subtraction is already correct modulo 2^64, so we return it directly (and
// avoid the undefined `1 << 64`). For a narrower counter we take the result
// modulo 2^bits, which recovers the true elapsed value as long as it is
// smaller than 2^bits. A longer interval reads as its value modulo 2^bits; see
// ponyint_cpu_tick_diff for when that happens and why it stays harmless.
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
// its unit, so the mask returns the true value. A caller that diffs against a
// baseline older than the wrap period reads the true elapsed modulo the
// counter width. That value is smaller than the true one, so a threshold
// check against it passes late, never early, and a check against the next
// baseline is correct.
uint64_t ponyint_cpu_tick_diff(uint64_t supposedly_earlier,
  uint64_t supposedly_later)
{
  return ponyint_cpu_tick_diff_bits(supposedly_earlier, supposedly_later,
    PONY_CPU_TICK_BITS);
}

// Set when a platform wait reports an error other than a wake, a timeout, a
// changed value or an interruption, such as ENOSYS from futex_time64 on an
// older kernel. From then on every wait is a timed sleep,
// so a wait that can't block never turns the idle loops into a spin.
static PONY_ATOMIC(bool) wait_broken;

static PONY_ATOMIC(bool) force_wait_error_for_test;
static PONY_ATOMIC(bool) force_unsupported_for_test;

#if defined(PLATFORM_IS_MACOSX)
// os_sync_wait_on_address_with_timeout and os_sync_wake_by_address_all arrived
// in macOS 14.4. Looking them up at run time keeps libponyrt free of a link
// reference that an older SDK can't resolve. PONY_OS_CLOCK_MACH_ABSOLUTE_TIME
// matches the SDK's OS_CLOCK_MACH_ABSOLUTE_TIME, and the 0 flags are the
// SDK's _NONE flag values.
typedef int (*os_sync_wait_fn)(void* addr, uint64_t value, size_t size,
  uint32_t flags, uint32_t clockid, uint64_t timeout_ns);
typedef int (*os_sync_wake_fn)(void* addr, size_t size, uint32_t flags);

#define PONY_OS_CLOCK_MACH_ABSOLUTE_TIME 32

#define OS_SYNC_UNKNOWN 0
#define OS_SYNC_PRESENT 1
#define OS_SYNC_ABSENT 2
#define OS_SYNC_LOOKING 3
static PONY_ATOMIC(int) os_sync_state;
static os_sync_wait_fn os_sync_wait;
static os_sync_wake_fn os_sync_wake;

static bool os_sync_present()
{
  int state = atomic_load_explicit(&os_sync_state, memory_order_acquire);

  // Only the thread that moves the state from UNKNOWN to LOOKING writes the
  // pointers; the release store of the result publishes them. A thread that
  // finds the lookup in progress treats the wait as absent this once, which
  // costs it a timed sleep.
  if((state == OS_SYNC_UNKNOWN) &&
    atomic_compare_exchange_strong_explicit(&os_sync_state, &state,
      OS_SYNC_LOOKING, memory_order_acquire, memory_order_acquire))
  {
    os_sync_wait = (os_sync_wait_fn)dlsym(RTLD_DEFAULT,
      "os_sync_wait_on_address_with_timeout");
    os_sync_wake = (os_sync_wake_fn)dlsym(RTLD_DEFAULT,
      "os_sync_wake_by_address_all");
    state = ((os_sync_wait != NULL) && (os_sync_wake != NULL)) ?
      OS_SYNC_PRESENT : OS_SYNC_ABSENT;
    atomic_store_explicit(&os_sync_state, state, memory_order_release);
  }

  return state == OS_SYNC_PRESENT;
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
  // GetTickCount64 moves in 10 to 16 ms steps, too coarse for the 10 ms
  // tick. The counter frequency is fixed at boot, so racing first calls
  // store the same value.
  static PONY_ATOMIC(uint64_t) frequency;
  uint64_t f = atomic_load_explicit(&frequency, memory_order_relaxed);

  if(f == 0)
  {
    LARGE_INTEGER li;
    QueryPerformanceFrequency(&li);
    f = (uint64_t)li.QuadPart;
    atomic_store_explicit(&frequency, f, memory_order_relaxed);
  }

  LARGE_INTEGER counter;
  QueryPerformanceCounter(&counter);
  uint64_t c = (uint64_t)counter.QuadPart;

  // Split the conversion so c * 1e9 can't overflow.
  return ((c / f) * 1000000000) + (((c % f) * 1000000000) / f);
#else
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return ((uint64_t)ts.tv_sec * 1000000000) + (uint64_t)ts.tv_nsec;
#endif
}

// Waits while *word == seen, for at most ns, so a change made before the
// call makes it return at once. Returns false on an error that means the
// platform wait can't be used; a wake, a timeout, a changed value or an
// interruption all return true.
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
    r = syscall(SYS_futex_time64, word, FUTEX_WAIT_PRIVATE, seen, &ts, NULL, 0);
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

  if(WaitOnAddress((volatile VOID*)word, &seen, sizeof(uint32_t), (DWORD)ms))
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
  // Errors are ignored: macOS reports ENOENT when nobody waits.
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

// Sleeps until the monotonic clock reaches deadline. A sleep can still end
// early on Windows, where SleepEx counts whole milliseconds and an alertable
// sleep ends on an APC, so it sleeps again for whatever is left.
static void sleep_until(uint64_t deadline)
{
  while(true)
  {
    uint64_t now = wake_now_ns();

    if(now >= deadline)
      return;

    ponyint_cpu_sleep_ns(deadline - now);
  }
}

// The longest single platform wait. A longer wait is a series of these.
#define PLATFORM_WAIT_MAX_NS UINT64_C(3600000000000)

// A timed sleep can't be ended by ponyint_wake, so a wait that falls back to
// one sleeps at most this long when it was asked to wait without a timeout.
#define FALLBACK_SLEEP_MAX_NS UINT64_C(10000000)

static uint64_t fallback_deadline(uint64_t ns, uint64_t deadline)
{
  if(ns != PONY_WAKE_FOREVER)
    return deadline;

  return wake_now_ns() + FALLBACK_SLEEP_MAX_NS;
}

uint64_t ponyint_wake_wait(ponyint_wake_t* w, uint32_t seen, uint64_t ns)
{
  uint64_t start = wake_now_ns();
  uint64_t deadline = (ns > (UINT64_MAX - start)) ? UINT64_MAX : (start + ns);
  atomic_store_explicit(&w->sleeping, true, memory_order_seq_cst);

  // Re-read after setting `sleeping`: if a waker changed the word but read
  // `sleeping` as false and skipped the system call, this read sees the
  // change and skips the wait.
  if(atomic_load_explicit(&w->word, memory_order_seq_cst) == seen)
  {
    if(!ponyint_wake_supported())
    {
      sleep_until(fallback_deadline(ns, deadline));
    } else {
      uint64_t remaining = ns;

      while(true)
      {
        // Only the owner writes the count, so a load and a store suffice.
        atomic_store_explicit(&w->platform_waits,
          atomic_load_explicit(&w->platform_waits, memory_order_relaxed) + 1,
          memory_order_relaxed);

        if(remaining > PLATFORM_WAIT_MAX_NS)
          remaining = PLATFORM_WAIT_MAX_NS;

        if(!platform_wait(&w->word, seen, remaining))
        {
          atomic_store_explicit(&wait_broken, true, memory_order_relaxed);
          sleep_until(fallback_deadline(ns, deadline));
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

#if defined(PLATFORM_IS_WINDOWS)
      // WaitOnAddress isn't alertable. Run the APCs that arrived during the
      // wait, such as completion routines that FFI code queued to this
      // thread.
      SleepEx(0, TRUE);
#endif
    }
  }

  atomic_store_explicit(&w->sleeping, false, memory_order_relaxed);
  return wake_now_ns() - start;
}

void ponyint_wake(ponyint_wake_t* w)
{
  atomic_fetch_add_explicit(&w->word, 1, memory_order_seq_cst);

  // Make the call even after a wait error switched waits to timed sleeps: a
  // thread that entered its platform wait before the switch still needs it.
  if(atomic_load_explicit(&w->sleeping, memory_order_seq_cst) &&
    platform_has_wait())
    platform_wake(&w->word);
}

/// Test seam: makes every platform wait report an error while `force` is
/// true.
void ponyint_wake_force_wait_error_for_test(bool force)
{
  atomic_store_explicit(&force_wait_error_for_test, force,
    memory_order_relaxed);
}

/// Test seam: reports the platform wait as unsupported while `force` is true.
void ponyint_wake_force_unsupported_for_test(bool force)
{
  atomic_store_explicit(&force_unsupported_for_test, force,
    memory_order_relaxed);
}

/// Test seam: whether the owner of `w` is inside ponyint_wake_wait.
bool ponyint_wake_sleeping_for_test(ponyint_wake_t* w)
{
  return atomic_load_explicit(&w->sleeping, memory_order_seq_cst);
}

/// Test seam: whether a failed platform wait switched waits to timed sleeps.
bool ponyint_wake_broken_for_test()
{
  return atomic_load_explicit(&wait_broken, memory_order_relaxed);
}

/// Test seam: one call of the platform wait on `w`.
bool ponyint_wake_platform_wait_for_test(ponyint_wake_t* w, uint32_t seen,
  uint64_t ns)
{
  return platform_wait(&w->word, seen, ns);
}

/// Test seam: how many platform waits the owner of `w` has made.
uint32_t ponyint_wake_platform_waits_for_test(ponyint_wake_t* w)
{
  return atomic_load_explicit(&w->platform_waits, memory_order_relaxed);
}
