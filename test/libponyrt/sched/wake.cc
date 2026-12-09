#define PONY_WANT_ATOMIC_DEFS
#include <platform.h>
#include <gtest/gtest.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>

#include <actor/actor.h>
#include <actor/messageq.h>
#include <sched/cpu.h>
#include <sched/scheduler.h>
#include <tracing/tracing.h>

#if defined(PLATFORM_IS_MACOSX)
#include <sys/sysctl.h>
#endif

#if defined(PLATFORM_IS_LINUX)
#include <pthread.h>
#include <sched.h>
#endif

namespace
{
  using clock_type = std::chrono::steady_clock;

  uint64_t elapsed_ms(clock_type::time_point start)
  {
    return (uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(
      clock_type::now() - start).count();
  }

  // Whether this platform should have a working wait, so a broken platform
  // detection fails a test instead of skipping one.
  bool wake_expected()
  {
#if defined(PLATFORM_IS_LINUX) || defined(PLATFORM_IS_WINDOWS) || \
  defined(PLATFORM_IS_FREEBSD) || defined(PLATFORM_IS_OPENBSD) || \
  defined(PLATFORM_IS_DRAGONFLY)
    return true;
#elif defined(PLATFORM_IS_MACOSX)
    char version[32];
    size_t size = sizeof(version);

    if(sysctlbyname("kern.osproductversion", version, &size, NULL, 0) != 0)
      return false;

    int major = 0;
    int minor = 0;
    std::sscanf(version, "%d.%d", &major, &minor);
    return (major > 14) || ((major == 14) && (minor >= 4));
#else
    return false;
#endif
  }

  void require(bool condition, const char* message)
  {
    if(!condition)
    {
      std::fprintf(stderr, "%s\n", message);
      std::_Exit(1);
    }
  }

  std::string temp_path(const char* prefix)
  {
    auto nonce = clock_type::now().time_since_epoch().count();
    return testing::TempDir() + prefix + std::to_string(nonce) + ".json";
  }

  // Starts the runtime on this thread with tracing configured but not
  // started, writing any trace to `output`.
  void init_runtime(std::string& output, char* categories)
  {
    char program[] = "wake-test";
    char maxthreads[] = "--ponymaxthreads";
    char two[] = "2";
    char output_option[] = "--ponytracingoutput";
    char categories_option[] = "--ponytracingcategories";
    char* argv[] = {program, maxthreads, two, output_option, &output[0],
      categories_option, categories, nullptr};
    pony_init(7, argv);
    pony_ctx()->scheduler->index = 0;
  }

  uint32_t word(ponyint_wake_t* w)
  {
    return atomic_load_explicit(&w->word, memory_order_seq_cst);
  }

  char* no_behavior_name(uint32_t id)
  {
    (void)id;
    return nullptr;
  }

  pony_actor_t* make_actor(bool pinned)
  {
    static char name[] = "WakeTestActor";
    static _pony_type_t type{};
    type.size = sizeof(pony_actor_t);
    type.name = name;
    type.get_behavior_name = no_behavior_name;

    pony_ctx_t* ctx = pony_ctx();
    pony_actor_t* actor = pony_create(ctx, &type, false);

    if(pinned)
    {
      ponyint_become(ctx, actor);
      pony_actor_set_pinned();
      ponyint_become(ctx, nullptr);
    }

    return actor;
  }
}

TEST(WakeTest, SupportedWhereExpected)
{
  ASSERT_EQ(wake_expected(), ponyint_wake_supported());
}

TEST(WakeTest, WaitReturnsAtOnceWhenWordChanged)
{
  ponyint_wake_t w{};
  uint32_t seen = ponyint_wake_prepare(&w);
  ponyint_wake(&w);

  auto start = clock_type::now();
  ponyint_wake_wait(&w, seen, UINT64_C(10000000000));
  ASSERT_LT(elapsed_ms(start), UINT64_C(1000));
}

TEST(WakeTest, WaitLastsTheTimeout)
{
  ponyint_wake_t w{};
  uint32_t seen = ponyint_wake_prepare(&w);

  auto start = clock_type::now();
  ponyint_wake_wait(&w, seen, UINT64_C(50000000));
  ASSERT_GE(elapsed_ms(start), UINT64_C(50));
}

TEST(WakeTest, WakeEndsAWait)
{
  if(!wake_expected())
    GTEST_SKIP() << "no wait on a word on this platform";

  ponyint_wake_t w{};
  uint64_t waited_ms = 0;

  std::thread waiter([&w, &waited_ms] {
    uint32_t seen = ponyint_wake_prepare(&w);
    auto start = clock_type::now();
    ponyint_wake_wait(&w, seen, UINT64_C(10000000000));
    waited_ms = elapsed_ms(start);
  });

  // Wake only once the waiter is inside the platform wait, so the wait
  // ends because of the wake call and not because the word changed first.
  while(!atomic_load_explicit(&w.sleeping, memory_order_seq_cst))
    std::this_thread::yield();

  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  ponyint_wake(&w);
  waiter.join();

  ASSERT_LT(waited_ms, UINT64_C(1000));
}

#ifdef GTEST_HAS_DEATH_TEST

TEST(WakeTest, ErrorFallsBackToSleeping)
{
  testing::FLAGS_gtest_death_test_style = "threadsafe";
  ASSERT_EXIT(([] {
    ponyint_wake_force_wait_error_for_test(true);
    ponyint_wake_t w{};

    for(int i = 0; i < 2; i++)
    {
      uint32_t seen = ponyint_wake_prepare(&w);
      auto start = clock_type::now();
      ponyint_wake_wait(&w, seen, UINT64_C(50000000));
      require(elapsed_ms(start) >= 50, "a failed wait returned early");
    }

    if(wake_expected())
    {
      require(ponyint_wake_broken_for_test(),
        "a failed wait didn't switch to timed sleeps");
      require(!ponyint_wake_supported(),
        "the wait still reports support after it failed");
    }

    std::_Exit(0);
  }()), testing::ExitedWithCode(0), "");
}

TEST(WakeTest, UnsupportedWaitStillSleepsTheTimeout)
{
  testing::FLAGS_gtest_death_test_style = "threadsafe";
  ASSERT_EXIT(([] {
    ponyint_wake_force_unsupported_for_test(true);
    ponyint_wake_t w{};
    uint32_t seen = ponyint_wake_prepare(&w);
    auto start = clock_type::now();
    ponyint_wake_wait(&w, seen, UINT64_C(50000000));
    require(elapsed_ms(start) >= 50, "the fallback sleep returned early");
    std::_Exit(0);
  }()), testing::ExitedWithCode(0), "");
}

#endif

TEST(SchedWakeTest, OnlyPromptMessagesWake)
{
  const sched_msg_t all[] = {SCHED_BLOCK, SCHED_UNBLOCK, SCHED_CNF, SCHED_ACK,
    SCHED_TERMINATE, SCHED_UNMUTE_ACTOR, SCHED_NOISY_ASIO, SCHED_UNNOISY_ASIO,
    SCHED_ACTIVATE, SCHED_TRACING_ENABLE, SCHED_TRACING_DISABLE,
    SCHED_TRACING_SET, SCHED_TRACING_UPDATE};
  const uint32_t pinned = (uint32_t)PONY_PINNED_ACTOR_THREAD_INDEX;
  const uint32_t targets[] = {0, 1, pinned};

  // Outside a running runtime the pinned thread holds no muted actors, so
  // an unmute doesn't wake it here; SendsWakeTheTargetOnlyForPromptMessages
  // covers an unmute while it does.
  const bool pinned_mutes = false;

  for(sched_msg_t msg : all)
  {
    for(uint32_t to : targets)
    {
      bool expected = (msg == SCHED_ACTIVATE) || (msg == SCHED_CNF) ||
        (msg == SCHED_TERMINATE) ||
        ((msg == SCHED_UNNOISY_ASIO) && (to == 0)) ||
        ((msg == SCHED_UNMUTE_ACTOR) && (to == pinned) && pinned_mutes);

      EXPECT_EQ(expected, ponyint_sched_msg_wakes_for_test(to, msg))
        << "message " << (int)msg << " to " << (int32_t)to;
    }
  }
}

TEST(SchedWakeTest, WaitTickShortensOnlyForAPushInProgress)
{
  const uint64_t backed_off = UINT64_C(500000000);
  const uint64_t shortest = UINT64_C(10000000);
  messageq_t q;
  ponyint_messageq_init(&q);

  // A queue nothing was ever pushed to.
  ASSERT_EQ(backed_off, ponyint_sched_wait_tick_for_test(&q, backed_off));

  // A push the consumer has drained. The popped message becomes the queue's
  // stub, so the queue keeps it.
  pony_msg_t* m = pony_alloc_msg(POOL_INDEX(sizeof(pony_msg_t)), 0);
  ponyint_thread_messageq_push(&q, m, m);
  ASSERT_EQ(m, ponyint_thread_messageq_pop(&q));
  ASSERT_EQ(backed_off, ponyint_sched_wait_tick_for_test(&q, backed_off));

  // A push that has swapped the head but not yet linked its node.
  pony_msg_t half{};
  pony_msg_t* prev = atomic_exchange_explicit(&q.head, &half,
    memory_order_acq_rel);
  ASSERT_EQ(m, prev);
  ASSERT_EQ(shortest, ponyint_sched_wait_tick_for_test(&q, backed_off));

  // Finish the push and take it, which frees `m`. The queue is left with the
  // stack node as its stub and isn't torn down.
  atomic_store_explicit(&prev->next, &half, memory_order_release);
  ASSERT_EQ(&half, ponyint_thread_messageq_pop(&q));
}

#ifdef GTEST_HAS_DEATH_TEST

TEST(SchedWakeTest, SendsWakeTheTargetOnlyForPromptMessages)
{
  testing::FLAGS_gtest_death_test_style = "threadsafe";
  ASSERT_EXIT(([] {
    std::string output = temp_path("ponyc-wake-send-");
    char no_categories[] = "";
    init_runtime(output, no_categories);

    const uint32_t pinned = (uint32_t)PONY_PINNED_ACTOR_THREAD_INDEX;
    ponyint_wake_t* s0 = ponyint_sched_wake_for_test(0);
    ponyint_wake_t* p = ponyint_sched_wake_for_test(
      PONY_PINNED_ACTOR_THREAD_INDEX);

    uint32_t before = word(s0);
    ponyint_sched_send_msg_for_test(1, 0, SCHED_CNF);
    require(word(s0) != before, "a probe didn't wake scheduler 0");

    before = word(s0);
    ponyint_sched_send_msg_for_test(1, 0, SCHED_BLOCK);
    require(word(s0) == before, "a block message woke scheduler 0");

    before = word(s0);
    ponyint_sched_send_msg_for_test(0, 0, SCHED_CNF);
    require(word(s0) == before, "scheduler 0 woke itself");

    before = word(p);
    ponyint_sched_send_msg_for_test(0, pinned, SCHED_UNMUTE_ACTOR);
    require(word(p) == before,
      "an unmute woke a pinned thread that holds no muted actors");

    // Mute an actor on the pinned thread (the test thread is the pinned
    // thread after pony_init); now an unmute must wake it.
    pony_actor_t* sender = make_actor(true);
    pony_actor_t* receiver = make_actor(false);
    ponyint_sched_mute(pony_ctx(), sender, receiver);
    before = word(p);
    ponyint_sched_send_msg_for_test(0, pinned, SCHED_UNMUTE_ACTOR);
    require(word(p) != before,
      "an unmute didn't wake a pinned thread that holds muted actors");

    before = word(p);
    ponyint_sched_send_msg_for_test(0, pinned, SCHED_ACK);
    require(word(p) == before, "an ACK woke the pinned thread");

    std::_Exit(0);
  }()), testing::ExitedWithCode(0), "");
}

TEST(SchedWakeTest, ForwardingAPinnedActorWakesThePinnedThread)
{
  testing::FLAGS_gtest_death_test_style = "threadsafe";
  ASSERT_EXIT(([] {
    std::string output = temp_path("ponyc-wake-forward-");
    char no_categories[] = "";
    init_runtime(output, no_categories);

    ponyint_wake_t* p = ponyint_sched_wake_for_test(
      PONY_PINNED_ACTOR_THREAD_INDEX);

    uint32_t before = word(p);
    ponyint_sched_forward_pinned_for_test(nullptr);
    require(word(p) == before, "forwarding nothing woke the pinned thread");

    pony_actor_t* actor = make_actor(true);
    before = word(p);
    require(ponyint_sched_forward_pinned_for_test(actor) == nullptr,
      "a pinned actor wasn't forwarded");
    require(word(p) != before, "forwarding didn't wake the pinned thread");

    std::_Exit(0);
  }()), testing::ExitedWithCode(0), "");
}

TEST(SchedWakeTest, HandingOffWorkActivatesAPassiveScheduler)
{
  testing::FLAGS_gtest_death_test_style = "threadsafe";
  ASSERT_EXIT(([] {
    std::string output = temp_path("ponyc-wake-hand-off-");
    char no_categories[] = "";
    init_runtime(output, no_categories);
    ponyint_sched_set_active_count_for_test(0);

    ponyint_wake_t* s0 = ponyint_sched_wake_for_test(0);

    uint32_t before = word(s0);
    ponyint_sched_pinned_hand_off_for_test(nullptr);
    require(word(s0) == before, "handing off nothing woke scheduler 0");

    pony_actor_t* actor = make_actor(false);
    before = word(s0);
    require(ponyint_sched_pinned_hand_off_for_test(actor) == nullptr,
      "an unpinned actor wasn't handed off");
    require(word(s0) != before, "handing off work didn't wake scheduler 0");

    std::_Exit(0);
  }()), testing::ExitedWithCode(0), "");
}

TEST(TracingLazyStartTest, StartsTheThreadWhenTracingTurnsOn)
{
#ifdef USE_SYSTEMATIC_TESTING
  GTEST_SKIP() << "Systematic testing doesn't run the tracing thread";
#else
  testing::FLAGS_gtest_death_test_style = "threadsafe";
  ASSERT_EXIT(([] {
    std::string output = temp_path("ponyc-wake-lazy-");
    char no_categories[] = "";
    init_runtime(output, no_categories);

    require(ponyint_tracing_start(), "could not start tracing");
    require(!ponyint_tracing_thread_started_for_test(),
      "the tracing thread started with tracing off");

    require(pony_tracing_enable_categories(UINT64_C(1) << 0) ==
      PONY_TRACING_OK, "could not turn tracing on");
    require(ponyint_tracing_thread_started_for_test(),
      "turning tracing on didn't start the tracing thread");

    ponyint_wake_t* t = ponyint_tracing_wake_for_test();
    uint32_t before = word(t);
    ponyint_tracing_stop();
    require(word(t) != before, "stopping didn't wake the tracing thread");

    std::remove(output.c_str());
    std::_Exit(0);
  }()), testing::ExitedWithCode(0), "");
#endif
}

TEST(TracingLazyStartTest, ApplyingCategoriesBeforeStartCreatesNoThread)
{
  testing::FLAGS_gtest_death_test_style = "threadsafe";
  ASSERT_EXIT(([] {
    std::string output = temp_path("ponyc-wake-no-start-");
    char no_categories[] = "";
    init_runtime(output, no_categories);

    ponyint_tracing_master_apply(SCHED_TRACING_SET, UINT64_C(1) << 0);
    require(!ponyint_tracing_thread_started_for_test(),
      "applying categories before tracing started created a thread");

    std::_Exit(0);
  }()), testing::ExitedWithCode(0), "");
}

TEST(TracingLazyStartTest, AFailedStartLeavesTracingOffAndClosesTheLog)
{
  testing::FLAGS_gtest_death_test_style = "threadsafe";
  ASSERT_EXIT(([] {
    std::string output = temp_path("ponyc-wake-failed-start-");
    char no_categories[] = "";
    init_runtime(output, no_categories);

    require(ponyint_tracing_start(), "could not start tracing");
    ponyint_tracing_force_thread_create_failure_for_test(true);

    // The API opens the log file before it applies the categories.
    pony_tracing_enable_categories(UINT64_C(1) << 0);
    require(!ponyint_tracing_thread_started_for_test(),
      "the tracing thread started despite the forced failure");
    require(!PONYINT_TRACING_ENABLED, "tracing turned on without its thread");

    ponyint_tracing_stop();

    std::ifstream log(output);
    std::string text((std::istreambuf_iterator<char>(log)),
      std::istreambuf_iterator<char>());
    log.close();
    std::remove(output.c_str());
    require(text.find("end_trace") != std::string::npos,
      "the log wasn't finished when the thread never started");

    std::_Exit(0);
  }()), testing::ExitedWithCode(0), "");
}

#if defined(PLATFORM_IS_LINUX) && !defined(USE_SYSTEMATIC_TESTING)
TEST(TracingLazyStartTest, ALateThreadTakesTheMainThreadsAffinity)
{
  cpu_set_t main_mask;
  ASSERT_EQ(0, sched_getaffinity(0, sizeof(cpu_set_t), &main_mask));

  if(CPU_COUNT(&main_mask) < 2)
    GTEST_SKIP() << "needs at least two CPUs";

  testing::FLAGS_gtest_death_test_style = "threadsafe";
  ASSERT_EXIT(([main_mask] {
    std::string output = temp_path("ponyc-wake-affinity-");
    char no_categories[] = "";
    init_runtime(output, no_categories);

    // ponyint_tracing_start saves the main thread's affinity.
    require(ponyint_tracing_start(), "could not start tracing");

    // Pin this thread, as --ponypin pins scheduler 0, before it starts the
    // tracing thread.
    int first = 0;
    while(!CPU_ISSET(first, &main_mask))
      first++;

    cpu_set_t one;
    CPU_ZERO(&one);
    CPU_SET(first, &one);
    require(sched_setaffinity(0, sizeof(cpu_set_t), &one) == 0,
      "could not pin the test thread");

    require(pony_tracing_enable_categories(UINT64_C(1) << 0) ==
      PONY_TRACING_OK, "could not turn tracing on");

    while(!ponyint_tracing_affinity_applied_for_test())
      std::this_thread::yield();

    cpu_set_t tracing_mask;
    require(pthread_getaffinity_np(ponyint_tracing_thread_id_for_test(),
      sizeof(cpu_set_t), &tracing_mask) == 0,
      "could not read the tracing thread's affinity");
    require(CPU_EQUAL(&tracing_mask, &main_mask),
      "the tracing thread kept its creator's pin");

    ponyint_tracing_stop();
    std::remove(output.c_str());
    std::_Exit(0);
  }()), testing::ExitedWithCode(0), "");
}
#endif

#endif
