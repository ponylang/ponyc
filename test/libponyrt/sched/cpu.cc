#include <platform.h>
#include <gtest/gtest.h>

#include <sched/cpu.h>

#include <stdlib.h>
#include <string.h>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <set>
#include <thread>
#include <vector>

#if !defined(PLATFORM_IS_WINDOWS)
#include <pthread.h>
#include <signal.h>
#endif

/** Two identical readings mean no time elapsed, at every width.
 *
 */
TEST(CpuTickDiffTest, EqualReadingsAreZero)
{
  ASSERT_EQ(UINT64_C(0), ponyint_cpu_tick_diff_bits(100, 100, 32));
  ASSERT_EQ(UINT64_C(0), ponyint_cpu_tick_diff_bits(100, 100, 38));
  ASSERT_EQ(UINT64_C(0), ponyint_cpu_tick_diff_bits(100, 100, 64));
}

/** Without a wrap the diff is just the difference, at every width.
 *
 */
TEST(CpuTickDiffTest, NoWrapIsPlainDifference)
{
  ASSERT_EQ(UINT64_C(150), ponyint_cpu_tick_diff_bits(100, 250, 32));
  ASSERT_EQ(UINT64_C(4000), ponyint_cpu_tick_diff_bits(1000, 5000, 38));
  ASSERT_EQ(UINT64_C(4000), ponyint_cpu_tick_diff_bits(1000, 5000, 64));

  // An interval occupying bits above 32: widths 38 (the production ARM width)
  // and 64 preserve it, where width 32 would mask it to zero. This makes the
  // 38-bit case fail if the mask width ever regresses to 32.
  ASSERT_EQ(UINT64_C(0x200000000),
    ponyint_cpu_tick_diff_bits(0, UINT64_C(0x200000000), 38));
  ASSERT_EQ(UINT64_C(0x200000000),
    ponyint_cpu_tick_diff_bits(0, UINT64_C(0x200000000), 64));
}

/** When a narrow counter wraps, the later reading is numerically smaller than
 * the earlier one; the diff must still recover the true (small) elapsed value.
 */
TEST(CpuTickDiffTest, WrapRecoversTrueElapsed)
{
  // 32-bit: earlier 16 below 2^32, later 32 past the wrap -> 48 elapsed.
  ASSERT_EQ(UINT64_C(48),
    ponyint_cpu_tick_diff_bits(UINT64_C(0xFFFFFFF0), UINT64_C(0x20), 32));

  // 38-bit: earlier 10 below 2^38, later 5 past the wrap -> 15 elapsed.
  ASSERT_EQ(UINT64_C(15),
    ponyint_cpu_tick_diff_bits(UINT64_C(0x3FFFFFFFF6), UINT64_C(5), 38));
}

/** The tightest wrap: earlier at the counter's max, later at zero, is one tick.
 *
 */
TEST(CpuTickDiffTest, WrapBoundaryIsOneTick)
{
  ASSERT_EQ(UINT64_C(1),
    ponyint_cpu_tick_diff_bits(UINT64_C(0xFFFFFFFF), 0, 32));
  ASSERT_EQ(UINT64_C(1),
    ponyint_cpu_tick_diff_bits(UINT64_C(0x3FFFFFFFFF), 0, 38));
}

/** A 64-bit counter never wraps in practice, so the result is the unsigned
 * subtraction taken modulo 2^64 -- and the bits >= 64 path must not evaluate
 * the undefined `1 << 64`.
 */
TEST(CpuTickDiffTest, SixtyFourBitIsModuloSubtraction)
{
  ASSERT_EQ(UINT64_C(1000000000000),
    ponyint_cpu_tick_diff_bits(0, UINT64_C(1000000000000), 64));
  ASSERT_EQ(UINT64_C(1),
    ponyint_cpu_tick_diff_bits(UINT64_MAX, 0, 64));

  // A wrap near the top of the 64-bit range recovers the small true elapsed.
  ASSERT_EQ(UINT64_C(32), ponyint_cpu_tick_diff_bits(
    UINT64_C(0xFFFFFFFFFFFFFFF0), UINT64_C(0x10), 64));
}

/** The platform-width wrapper agrees with a plain difference for an ordinary
 * interval on any host.
 */
TEST(CpuTickDiffTest, PublicDiffMatchesPlainDifference)
{
  ASSERT_EQ(UINT64_C(0), ponyint_cpu_tick_diff(500, 500));
  ASSERT_EQ(UINT64_C(150), ponyint_cpu_tick_diff(100, 250));
}

// The sleep contract is a floor: at least the requested time passes.
// Platform granularity can stretch the pause far past the request, so no
// upper bound is asserted (Windows sleep granularity is ~15ms).
TEST(CpuSleepTest, SleepsAtLeastTheRequest)
{
  uint64_t before = ponyint_cpu_tick();
  ponyint_cpu_sleep_ns(20 * 1000 * 1000);
  uint64_t after = ponyint_cpu_tick();

  // ponyint_cpu_tick's unit is the platform's, so the floor for 15ms of it
  // is too. On x86 the tick is a cycle counter, at least 15M cycles in 15ms
  // even at 1GHz; on the nanosecond platforms (Apple and generic ARM) it is
  // 15M ns exactly. On arm64 Windows it is QueryPerformanceCounter, whose
  // frequency varies by machine, so 15ms is that frequency times 15/1000.
#if defined(PLATFORM_IS_ARM) && defined(PLATFORM_IS_WINDOWS)
  LARGE_INTEGER freq;
  QueryPerformanceFrequency(&freq);
  uint64_t floor_ticks = ((uint64_t)freq.QuadPart * 15) / 1000;
#else
  uint64_t floor_ticks = UINT64_C(15000000);
#endif

  ASSERT_GE(ponyint_cpu_tick_diff(before, after), floor_ticks);
}

#if !defined(PLATFORM_IS_WINDOWS)
namespace
{
std::atomic<bool> sleep_signal_handled{false};

void note_sleep_signal(int sig)
{
  (void)sig;
  sleep_signal_handled.store(true);
}

void require_sleep(bool condition, const char* message)
{
  if(!condition)
  {
    std::fprintf(stderr, "%s\n", message);
    std::_Exit(1);
  }
}
}

// A caught signal doesn't cut the sleep short. The signal is SIGUSR2, which
// must stay on the pass lists in .ci-scripts/test-debugger.sh; it's caught
// only in the death test's child.
TEST(CpuSleepTest, AnInterruptedSleepSleepsOutTheRest)
{
  testing::FLAGS_gtest_death_test_style = "threadsafe";
  ASSERT_EXIT(([] {
    struct sigaction action;
    memset(&action, 0, sizeof(action));
    action.sa_handler = note_sleep_signal;
    action.sa_flags = SA_RESTART;
    sigemptyset(&action.sa_mask);
    require_sleep(sigaction(SIGUSR2, &action, nullptr) == 0,
      "could not install the signal handler");

    std::atomic<bool> done{false};
    uint64_t slept_ms = 0;

    std::thread sleeper([&done, &slept_ms] {
      auto start = std::chrono::steady_clock::now();
      ponyint_cpu_sleep_ns(UINT64_C(200000000));
      slept_ms = (uint64_t)std::chrono::duration_cast<
        std::chrono::milliseconds>(std::chrono::steady_clock::now() - start)
        .count();
      done.store(true);
    });

    while(!done.load())
    {
      pthread_kill(sleeper.native_handle(), SIGUSR2);
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    sleeper.join();

    require_sleep(sleep_signal_handled.load(),
      "the signal never reached the sleeper");
    require_sleep(slept_ms >= 200, "an interrupted sleep returned early");
    std::_Exit(0);
  }()), testing::ExitedWithCode(0), "");
}
#endif

namespace
{
uint32_t bits_set(uint64_t mask)
{
  uint32_t n = 0;

  for(; mask != 0; mask &= mask - 1)
    n++;

  return n;
}

// Orders `cores` and checks that exactly one list entry per processor was
// written.
std::vector<uint32_t> order(const std::vector<cpu_core_mask_t>& cores)
{
  uint32_t total = 0;

  for(const cpu_core_mask_t& core : cores)
    total += bits_set(core.mask);

  std::vector<uint32_t> list(total + 1, UINT32_MAX);
  uint32_t n = ponyint_cpu_order_cores(cores.data(), (uint32_t)cores.size(),
    list.data());

  EXPECT_EQ(total, n);
  EXPECT_EQ(UINT32_MAX, list[total]);
  list.resize(n);
  return list;
}
}

TEST(CpuOrderCoresTest, CoresFirstThenSiblings)
{
  EXPECT_EQ((std::vector<uint32_t>{0, 2, 4, 6, 1, 3, 5, 7}),
    order({{0, 0x3}, {0, 0xC}, {0, 0x30}, {0, 0xC0}}));
}

TEST(CpuOrderCoresTest, NoHyperthreadsKeepsProcessorOrder)
{
  EXPECT_EQ((std::vector<uint32_t>{0, 1, 2}),
    order({{0, 0x1}, {0, 0x2}, {0, 0x4}}));
}

TEST(CpuOrderCoresTest, LowestSiblingFirstWhenSiblingsArentAdjacent)
{
  EXPECT_EQ((std::vector<uint32_t>{0, 4}), order({{0, 0x11}}));
}

TEST(CpuOrderCoresTest, SkipsCoresWithNoProcessors)
{
  EXPECT_EQ((std::vector<uint32_t>{0, 2, 1, 3}),
    order({{0, 0x3}, {0, 0x0}, {0, 0xC}}));
}

// Two groups, each with 24 cores of two processors.
TEST(CpuOrderCoresTest, SecondGroupIsNumberedFrom64)
{
  std::vector<cpu_core_mask_t> cores;
  std::vector<uint32_t> expected;

  for(uint16_t group = 0; group < 2; group++)
  {
    for(uint32_t core = 0; core < 24; core++)
    {
      cores.push_back({group, (uint64_t)0x3 << (core * 2)});
      expected.push_back((group * 64) + (core * 2));
    }
  }

  for(uint16_t group = 0; group < 2; group++)
  {
    for(uint32_t core = 0; core < 24; core++)
      expected.push_back((group * 64) + (core * 2) + 1);
  }

  EXPECT_EQ(expected, order(cores));
}

TEST(CpuOrderCoresTest, HighProcessorNumbers)
{
  EXPECT_EQ((std::vector<uint32_t>{62, 64, 63, 127}),
    order({{0, 0xC000000000000000}, {1, 0x8000000000000001}}));
}

#if defined(PLATFORM_IS_WINDOWS)
namespace
{
// Pins a new thread to `cpu` and returns that thread's group affinity, so the
// test thread's own affinity never changes.
GROUP_AFFINITY affinity_after_pinning(uint32_t cpu)
{
  GROUP_AFFINITY affinity;
  memset(&affinity, 0, sizeof(affinity));

  std::thread t([&] {
    ponyint_cpu_affinity(cpu);
    GetThreadGroupAffinity(GetCurrentThread(), &affinity);
  });

  t.join();
  return affinity;
}

// The cores this process can pin to, as ponyint_cpu_init filters them, and
// in `own_group_cores` the number of cores in the calling thread's group.
std::vector<cpu_core_mask_t> usable_cores(uint32_t* own_group_cores = NULL)
{
  GROUP_AFFINITY self;
  memset(&self, 0, sizeof(self));
  GetThreadGroupAffinity(GetCurrentThread(), &self);

  DWORD_PTR process_mask = 0;
  DWORD_PTR system_mask = 0;
  GetProcessAffinityMask(GetCurrentProcess(), &process_mask, &system_mask);

  DWORD len = 0;
  GetLogicalProcessorInformationEx(RelationProcessorCore, NULL, &len);
  std::vector<char> buf(len);
  std::vector<cpu_core_mask_t> cores;

  if(!GetLogicalProcessorInformationEx(RelationProcessorCore,
    (PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX)buf.data(), &len))
    return cores;

  for(DWORD offset = 0; offset < len;)
  {
    PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX info =
      (PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX)(buf.data() + offset);
    GROUP_AFFINITY* core = &info->Processor.GroupMask[0];
    uint64_t mask = core->Mask;

    if(core->Group == self.Group)
    {
      if(own_group_cores != NULL)
        (*own_group_cores)++;

      if(process_mask != 0)
        mask &= process_mask;
    }

    if(mask != 0)
      cores.push_back({core->Group, mask});

    offset += info->Size;
  }

  return cores;
}

// The index of the core in `cores` that holds processor `cpu`, or
// `cores.size()` if none does.
size_t core_of(const std::vector<cpu_core_mask_t>& cores, uint32_t cpu)
{
  for(size_t c = 0; c < cores.size(); c++)
  {
    if((cores[c].group == (cpu >> 6)) && ((cores[c].mask >> (cpu & 63)) & 1))
      return c;
  }

  return cores.size();
}
}

TEST(CpuAffinityTest, PinsToAProcessorInTheFirstGroup)
{
  GROUP_AFFINITY self;
  memset(&self, 0, sizeof(self));
  GetThreadGroupAffinity(GetCurrentThread(), &self);

  DWORD_PTR process_mask = 0;
  DWORD_PTR system_mask = 0;
  GetProcessAffinityMask(GetCurrentProcess(), &process_mask, &system_mask);

  if((self.Group != 0) || (GetActiveProcessorCount(0) < 2) ||
    ((process_mask & 0x2) == 0))
    GTEST_SKIP() << "needs processor 1 of group 0";

  GROUP_AFFINITY affinity = affinity_after_pinning(1);
  EXPECT_EQ(0, affinity.Group);
  EXPECT_EQ((KAFFINITY)0x2, affinity.Mask);
}

TEST(CpuAffinityTest, PinsToAProcessorInTheSecondGroup)
{
  uint64_t group_1 = 0;

  for(const cpu_core_mask_t& core : usable_cores())
  {
    if(core.group == 1)
      group_1 |= core.mask;
  }

  if(group_1 == 0)
    GTEST_SKIP() << "needs a usable processor in a second processor group";

  uint32_t bit = 0;

  while(((group_1 >> bit) & 1) == 0)
    bit++;

  GROUP_AFFINITY affinity = affinity_after_pinning(64 + bit);
  EXPECT_EQ(1, affinity.Group);
  EXPECT_EQ((KAFFINITY)1 << bit, affinity.Mask);
}

// With the process restricted to some of its group's cores, every processor
// handed out is one of those cores', including when the schedulers outnumber
// the cores and wrap around.
TEST(CpuAssignTest, PinsOnlyToProcessorsTheProcessMayUse)
{
  DWORD_PTR process_mask = 0;
  DWORD_PTR system_mask = 0;
  GetProcessAffinityMask(GetCurrentProcess(), &process_mask, &system_mask);

  std::vector<cpu_core_mask_t> cores = usable_cores();

  if((GetActiveProcessorGroupCount() > 1) || (process_mask == 0) ||
    (cores.size() < 2))
    GTEST_SKIP() << "needs one processor group and at least two cores";

  // Keep every core but the last.
  DWORD_PTR restricted = process_mask & ~(DWORD_PTR)cores.back().mask;
  ASSERT_TRUE(SetProcessAffinityMask(GetCurrentProcess(), restricted));

  ponyint_cpu_init();
  uint32_t n = (uint32_t)cores.size() + 1;
  scheduler_t* scheds = (scheduler_t*)calloc(n, sizeof(scheduler_t));
  uint32_t tracing_cpu;
  ponyint_cpu_assign(n, scheds, true, false, false, false, &tracing_cpu);

  for(uint32_t i = 0; i < n; i++)
  {
    uint32_t cpu = scheds[i].cpu;
    EXPECT_EQ(0u, cpu >> 6) << "processor " << cpu;
    EXPECT_TRUE((restricted >> (cpu & 63)) & 1) << "processor " << cpu;
  }

  free(scheds);
  SetProcessAffinityMask(GetCurrentProcess(), process_mask);
  ponyint_cpu_init();
}
#endif

#if defined(PLATFORM_IS_LINUX) || defined(PLATFORM_IS_WINDOWS)
// Pinned schedulers, up to the number of usable cores, each get a different
// processor, and on Windows a different core. The asio and tracing threads
// get processors from the same list. Initializing twice gives the same core
// count.
TEST(CpuAssignTest, PinnedSchedulersGetDistinctCores)
{
  ponyint_cpu_init();
  uint32_t cores = ponyint_cpu_count();
  ponyint_cpu_init();
  ASSERT_EQ(cores, ponyint_cpu_count());

#if defined(PLATFORM_IS_WINDOWS)
  uint32_t own_group_cores = 0;
  std::vector<cpu_core_mask_t> usable = usable_cores(&own_group_cores);
  EXPECT_EQ(own_group_cores, cores);
  uint32_t n = (uint32_t)usable.size();
#else
  uint32_t n = cores;
#endif
  ASSERT_GT(n, 0u);

  scheduler_t* scheds = (scheduler_t*)calloc(n, sizeof(scheduler_t));
  uint32_t tracing_cpu;
  uint32_t asio_cpu =
    ponyint_cpu_assign(n, scheds, true, true, false, true, &tracing_cpu);
  EXPECT_NE((uint32_t)-1, asio_cpu);
  EXPECT_NE((uint32_t)-1, tracing_cpu);

  std::set<uint32_t> processors;
#if defined(PLATFORM_IS_WINDOWS)
  std::set<size_t> used_cores;
#endif

  for(uint32_t i = 0; i < n; i++)
  {
    uint32_t cpu = scheds[i].cpu;
    EXPECT_TRUE(processors.insert(cpu).second) << "processor " << cpu;

#if defined(PLATFORM_IS_WINDOWS)
    size_t found = core_of(usable, cpu);
    ASSERT_LT(found, usable.size()) << "processor " << cpu;
    EXPECT_TRUE(used_cores.insert(found).second) << "processor " << cpu;
#endif
  }

#if defined(PLATFORM_IS_WINDOWS)
  EXPECT_LT(core_of(usable, asio_cpu), usable.size());
  EXPECT_LT(core_of(usable, tracing_cpu), usable.size());
#endif

  free(scheds);
}
#endif

#if defined(PLATFORM_IS_LINUX)
namespace
{
bool first_sibling(const char* siblings, uint32_t cpu,
  std::initializer_list<int> in_affinity)
{
  cpu_set_t affinity;
  CPU_ZERO(&affinity);

  for(int c : in_affinity)
    CPU_SET(c, &affinity);

  return ponyint_cpu_first_sibling(siblings, cpu, &affinity);
}
}

TEST(CpuFirstSiblingTest, SecondSiblingAloneIsACore)
{
  EXPECT_TRUE(first_sibling("0,4", 4, {4}));
  EXPECT_FALSE(first_sibling("0,4", 4, {0, 4}));
  EXPECT_TRUE(first_sibling("0,4", 0, {0, 4}));
}

TEST(CpuFirstSiblingTest, ReadsTheKernelsTrailingNewline)
{
  EXPECT_TRUE(first_sibling("0,4\n", 4, {4}));
  EXPECT_FALSE(first_sibling("0,4\n", 4, {0, 4}));
}

TEST(CpuFirstSiblingTest, Ranges)
{
  EXPECT_TRUE(first_sibling("0-3\n", 2, {2, 3}));
  EXPECT_FALSE(first_sibling("0-3\n", 3, {2, 3}));
  EXPECT_FALSE(first_sibling("0-1,8-9\n", 8, {1, 8}));
  EXPECT_TRUE(first_sibling("0-1,8-9\n", 9, {9}));
}

TEST(CpuFirstSiblingTest, MultiDigitCpus)
{
  EXPECT_TRUE(first_sibling("12,140\n", 140, {140}));
  EXPECT_FALSE(first_sibling("12,140\n", 140, {12, 140}));
}

TEST(CpuFirstSiblingTest, NoSiblings)
{
  EXPECT_TRUE(first_sibling("4\n", 4, {4}));
}

TEST(CpuFirstSiblingTest, EmptyOrUnparseableTextIsACore)
{
  EXPECT_TRUE(first_sibling("", 4, {0, 4}));
  EXPECT_TRUE(first_sibling("abc", 4, {0, 4}));
}

// A sibling of a different core being in the affinity doesn't matter.
TEST(CpuFirstSiblingTest, OnlyThisCoresSiblingsMatter)
{
  EXPECT_TRUE(first_sibling("1,5\n", 5, {0, 5}));
}

TEST(CpuFirstSiblingTest, LowerSiblingBeforeBadTextCounts)
{
  EXPECT_FALSE(first_sibling("0,4x", 4, {0, 4}));
  EXPECT_TRUE(first_sibling("0,4x", 4, {4}));
}

namespace
{
// Restores the test thread's CPU affinity, and the runtime's CPU state built
// from it, when it goes out of scope.
struct AffinityGuard
{
  cpu_set_t original;

  AffinityGuard() { sched_getaffinity(0, sizeof(original), &original); }

  ~AffinityGuard()
  {
    sched_setaffinity(0, sizeof(original), &original);
    ponyint_cpu_init();
  }
};
}

// A thread restricted to one CPU whose lower siblings it can't use still
// counts that CPU as a core.
TEST(CpuFirstSiblingTest, RestrictedToASecondSiblingCountsOneCore)
{
  // libnuma reads the affinity once, when ponyint_cpu_init first loads it,
  // and later processor lists are sized from that count. Loaded under a
  // one-CPU affinity, it would make the list too small once the full affinity
  // is restored.
  ponyint_cpu_init();

  cpu_set_t original;
  ASSERT_EQ(0, sched_getaffinity(0, sizeof(original), &original));

  // A CPU in the affinity that has a lower sibling in the affinity.
  int target = -1;

  for(int c = 0; (c < CPU_SETSIZE) && (target < 0); c++)
  {
    if(!CPU_ISSET(c, &original))
      continue;

    char file[FILENAME_MAX];
    snprintf(file, FILENAME_MAX,
      "/sys/devices/system/cpu/cpu%d/topology/thread_siblings_list", c);
    FILE* fp = fopen(file, "re");

    if(fp == NULL)
      continue;

    char buf[4096] = {0};
    size_t len = fread(buf, 1, sizeof(buf) - 1, fp);
    fclose(fp);
    buf[len] = '\0';

    if(!ponyint_cpu_first_sibling(buf, (uint32_t)c, &original))
      target = c;
  }

  if(target < 0)
    GTEST_SKIP() << "no CPU in the affinity has a lower hyperthread sibling";

  uint32_t cores;

  {
    AffinityGuard guard;
    cpu_set_t only;
    CPU_ZERO(&only);
    CPU_SET(target, &only);

    if(sched_setaffinity(0, sizeof(only), &only) != 0)
      GTEST_SKIP() << "can't restrict the thread to CPU " << target;

    ponyint_cpu_init();
    cores = ponyint_cpu_count();
  }

  EXPECT_EQ(1u, cores) << "restricted to CPU " << target;
}
#endif
