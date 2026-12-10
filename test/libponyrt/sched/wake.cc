#include <platform.h>
#include <gtest/gtest.h>

#include <atomic>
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

#if !defined(PLATFORM_IS_WINDOWS)
#include <pthread.h>
#include <signal.h>
#endif

#if defined(PLATFORM_IS_LINUX)
#include <sched.h>
#endif

#if defined(PLATFORM_IS_WINDOWS)
#include <windows.h>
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

  // Initializes the runtime with tracing configured but not started, writing
  // any trace to `output`. No scheduler thread runs. This thread is the
  // pinned actor thread; its index is set to 0 so the tracing API applies
  // category changes here instead of sending them to scheduler 0.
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

  // Waits up to 5 seconds for `done` to return true, so a broken wait
  // fails a test instead of hanging it.
  template<typename Done>
  bool spin_until(Done done)
  {
    auto deadline = clock_type::now() + std::chrono::seconds(5);

    while(!done())
    {
      if(clock_type::now() >= deadline)
        return false;

      std::this_thread::yield();
    }

    return true;
  }

  // Whether a wait without a timeout on `w` returns within 5 seconds on
  // its own. Runs the wait on another thread so a wait that never returns
  // fails the test instead of hanging it; call it in a death test, which
  // exits with the thread still waiting.
  bool forever_wait_returns(ponyint_wake_t& w)
  {
    std::atomic<bool> returned{false};
    std::thread waiter([&w, &returned] {
      ponyint_wake_wait(&w, ponyint_wake_prepare(&w), PONY_WAKE_FOREVER);
      returned.store(true);
    });

    bool done = spin_until([&returned] { return returned.load(); });

    if(done)
      waiter.join();
    else
      waiter.detach();

    return done;
  }

  uint32_t word(ponyint_wake_t* w)
  {
    return ponyint_wake_prepare(w);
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
  uint64_t slept = ponyint_wake_wait(&w, seen, UINT64_C(10000000000));
  ASSERT_LT(elapsed_ms(start), UINT64_C(1000));
  ASSERT_LT(slept, UINT64_C(1000000000));
}

TEST(WakeTest, WaitLastsTheTimeout)
{
  ponyint_wake_t w{};
  uint32_t seen = ponyint_wake_prepare(&w);

  auto start = clock_type::now();
  uint64_t slept = ponyint_wake_wait(&w, seen, UINT64_C(50000000));
  uint64_t ms = elapsed_ms(start);
  ASSERT_GE(ms, UINT64_C(50));
  ASSERT_LT(ms, UINT64_C(1000));
  ASSERT_GE(slept, UINT64_C(50000000));
  ASSERT_LE(slept, (ms + 1) * UINT64_C(1000000));
  ASSERT_FALSE(ponyint_wake_broken_for_test());

  // A wait that returned at once without waiting would be called again and
  // again until the timeout: a spin.
  if(wake_expected())
    ASSERT_LE(ponyint_wake_platform_waits_for_test(&w), 3u);
}

TEST(WakeTest, AWakeEndsAWaitWithoutATimeout)
{
  if(!wake_expected())
    GTEST_SKIP() << "no wait on a word on this platform";

  ponyint_wake_t w{};
  uint64_t slept = 0;

  std::thread waiter([&w, &slept] {
    uint32_t seen = ponyint_wake_prepare(&w);
    slept = ponyint_wake_wait(&w, seen, PONY_WAKE_FOREVER);
  });

  ASSERT_TRUE(spin_until([&w] { return ponyint_wake_sleeping_for_test(&w); }));
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  ponyint_wake(&w);
  waiter.join();

  ASSERT_LT(slept, UINT64_C(1000000000));
  ASSERT_LE(ponyint_wake_platform_waits_for_test(&w), 3u);
  ASSERT_FALSE(ponyint_wake_broken_for_test());
}

TEST(WakeTest, PlatformWaitReturnsAtOnceOnAStaleValue)
{
  if(!wake_expected())
    GTEST_SKIP() << "no wait on a word on this platform";

  // The word holds 0, so a wait for it to leave 1 has nothing to wait for.
  ponyint_wake_t w{};
  auto start = clock_type::now();
  ASSERT_TRUE(ponyint_wake_platform_wait_for_test(&w, 1,
    UINT64_C(10000000000)));
  ASSERT_LT(elapsed_ms(start), UINT64_C(1000));
  ASSERT_FALSE(ponyint_wake_broken_for_test());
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
  bool slept = spin_until([&w] { return ponyint_wake_sleeping_for_test(&w); });
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  ponyint_wake(&w);
  waiter.join();

  ASSERT_TRUE(slept) << "the waiter never started its wait";
  ASSERT_LT(waited_ms, UINT64_C(1000));
  ASSERT_FALSE(ponyint_wake_broken_for_test());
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

    // A wait without a timeout can't sleep forever once waits are timed
    // sleeps: nothing could end it.
    require(forever_wait_returns(w),
      "a wait without a timeout slept on after the switch to timed sleeps");

    std::_Exit(0);
  }()), testing::ExitedWithCode(0), "");
}

#if !defined(PLATFORM_IS_WINDOWS)
namespace
{
  std::atomic<bool> signal_handled{false};

  void note_signal(int sig)
  {
    (void)sig;
    signal_handled.store(true);
  }
}

TEST(WakeTest, AnInterruptedWaitWaitsOutTheRest)
{
  if(!wake_expected())
    GTEST_SKIP() << "no wait on a word on this platform";

  testing::FLAGS_gtest_death_test_style = "threadsafe";
  ASSERT_EXIT(([] {
    // Without and with SA_RESTART: platforms report the interruption with
    // different errors.
    for(int flags : {0, (int)SA_RESTART})
    {
      struct sigaction action;
      std::memset(&action, 0, sizeof(action));
      action.sa_handler = note_signal;
      action.sa_flags = flags;
      sigemptyset(&action.sa_mask);
      require(sigaction(SIGUSR2, &action, nullptr) == 0,
        "could not install the signal handler");
      signal_handled.store(false);

      ponyint_wake_t w{};
      uint64_t waited_ms = 0;

      std::thread waiter([&w, &waited_ms] {
        uint32_t seen = ponyint_wake_prepare(&w);
        auto start = clock_type::now();
        ponyint_wake_wait(&w, seen, UINT64_C(300000000));
        waited_ms = elapsed_ms(start);
      });

      bool slept = spin_until([&w] {
        return ponyint_wake_sleeping_for_test(&w);
      });
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
      require(pthread_kill(waiter.native_handle(), SIGUSR2) == 0,
        "could not signal the waiter");
      waiter.join();

      require(slept, "the waiter never started its wait");
      require(signal_handled.load(), "the signal never reached the waiter");
      require(waited_ms >= 250, "an interrupted wait returned early");
      require(!ponyint_wake_broken_for_test(),
        "an interruption switched the wait to timed sleeps");
    }

    std::_Exit(0);
  }()), testing::ExitedWithCode(0), "");
}
#endif

#if defined(PLATFORM_IS_WINDOWS)
namespace
{
  std::atomic<bool> apc_ran{false};

  void CALLBACK note_apc(ULONG_PTR arg)
  {
    (void)arg;
    apc_ran.store(true);
  }
}

TEST(WakeTest, AnApcQueuedDuringAWaitRunsWhenItEnds)
{
  ponyint_wake_t w{};
  bool ran_before_exit = false;
  apc_ran.store(false);

  std::thread waiter([&w, &ran_before_exit] {
    uint32_t seen = ponyint_wake_prepare(&w);
    ponyint_wake_wait(&w, seen, UINT64_C(200000000));
    ran_before_exit = apc_ran.load();
  });

  ASSERT_TRUE(spin_until([&w] { return ponyint_wake_sleeping_for_test(&w); }));
  ASSERT_NE(0u, QueueUserAPC(note_apc, (HANDLE)waiter.native_handle(), 0));
  waiter.join();
  ASSERT_TRUE(ran_before_exit);
}
#endif

TEST(WakeTest, AWakeReachesAWaitThatBeganBeforeAnotherThreadsError)
{
  if(!wake_expected())
    GTEST_SKIP() << "no wait on a word on this platform";

  testing::FLAGS_gtest_death_test_style = "threadsafe";
  ASSERT_EXIT(([] {
    ponyint_wake_t a{};
    uint64_t waited_ms = 0;

    std::thread waiter([&a, &waited_ms] {
      uint32_t seen = ponyint_wake_prepare(&a);
      auto start = clock_type::now();
      ponyint_wake_wait(&a, seen, UINT64_C(10000000000));
      waited_ms = elapsed_ms(start);
    });

    require(spin_until([&a] { return ponyint_wake_sleeping_for_test(&a); }),
      "the waiter never started its wait");
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // Another thread's wait fails, which switches later waits to timed
    // sleeps.
    ponyint_wake_force_wait_error_for_test(true);
    ponyint_wake_t b{};
    ponyint_wake_wait(&b, ponyint_wake_prepare(&b), UINT64_C(1000000));
    ponyint_wake_force_wait_error_for_test(false);
    require(ponyint_wake_broken_for_test(), "the forced error didn't latch");

    ponyint_wake(&a);
    waiter.join();
    require(waited_ms < 1000,
      "a wake didn't reach a wait that began before the error");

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
    uint64_t slept = ponyint_wake_wait(&w, seen, UINT64_C(50000000));
    require(elapsed_ms(start) >= 50, "the fallback sleep returned early");
    require(slept >= UINT64_C(50000000), "the fallback reported a short sleep");

    // Without a wait that can be ended early, a wait without a timeout
    // returns after a short sleep instead.
    require(forever_wait_returns(w),
      "a wait without a timeout slept on without a wait that can end early");
    std::_Exit(0);
  }()), testing::ExitedWithCode(0), "");
}

#endif

TEST(SchedWakeTest, OnlyPromptMessagesWake)
{
  const uint32_t pinned = (uint32_t)PONY_PINNED_ACTOR_THREAD_INDEX;
  const uint32_t targets[] = {0, 1, pinned};

  // Outside a running runtime the pinned thread holds no muted actors, so
  // an unmute doesn't wake it here.
  const bool pinned_mutes = false;

  // ACTIVATE wakes only while no scheduler thread is active.
  for(uint32_t active : {0u, 1u})
  {
    ponyint_sched_set_active_count_for_test(active);

    // Covers every message id and the unused values between them.
    for(uint32_t id = 0; id < 64; id++)
    {
      sched_msg_t msg = (sched_msg_t)id;

      for(uint32_t to : targets)
      {
        bool expected = ((msg == SCHED_ACTIVATE) && (active == 0)) ||
          (msg == SCHED_CNF) || (msg == SCHED_TERMINATE) ||
          ((msg == SCHED_UNNOISY_ASIO) && (to == 0)) ||
          ((msg == SCHED_UNMUTE_ACTOR) && (to == pinned) && pinned_mutes);

        EXPECT_EQ(expected, ponyint_sched_msg_wakes_for_test(to, msg))
          << "message " << (int)msg << " to " << (int32_t)to << " with "
          << active << " active";
      }
    }
  }

  ponyint_sched_set_active_count_for_test(0);
}

TEST(SchedWakeTest, WaitTickShortensOnlyWhileTheQueueHoldsAPush)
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
  pony_msg_t* prev = ponyint_messageq_start_push_for_test(&q, &half);
  ASSERT_EQ(m, prev);
  ASSERT_EQ(shortest, ponyint_sched_wait_tick_for_test(&q, backed_off));

  // The same push once linked.
  ponyint_messageq_finish_push_for_test(prev, &half);
  ASSERT_EQ(shortest, ponyint_sched_wait_tick_for_test(&q, backed_off));

  // Take it, which frees `m`. The queue is left with the
  // stack node as its stub and isn't torn down.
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

TEST(SchedWakeTest, AnUnmuteWakesThePinnedThreadOnlyWhileItHoldsMutes)
{
  testing::FLAGS_gtest_death_test_style = "threadsafe";
  ASSERT_EXIT(([] {
    std::string output = temp_path("ponyc-wake-unmute-");
    char no_categories[] = "";
    init_runtime(output, no_categories);

    const uint32_t pinned = (uint32_t)PONY_PINNED_ACTOR_THREAD_INDEX;
    ponyint_wake_t* s0 = ponyint_sched_wake_for_test(0);
    ponyint_wake_t* s1 = ponyint_sched_wake_for_test(1);
    ponyint_wake_t* p = ponyint_sched_wake_for_test(
      PONY_PINNED_ACTOR_THREAD_INDEX);

    // A pinned sender muted by two receivers.
    pony_ctx_t* ctx = pony_ctx();
    pony_actor_t* sender = make_actor(true);
    pony_actor_t* first = make_actor(false);
    pony_actor_t* second = make_actor(false);
    ponyint_sched_mute(ctx, sender, first);
    ponyint_sched_mute(ctx, sender, second);

    uint32_t before0 = word(s0);
    uint32_t before1 = word(s1);
    ponyint_sched_send_msg_for_test(pinned, 0, SCHED_UNMUTE_ACTOR);
    ponyint_sched_send_msg_for_test(pinned, 1, SCHED_UNMUTE_ACTOR);
    require((word(s0) == before0) && (word(s1) == before1),
      "an unmute woke a scheduler thread");

    // One receiver left: the pinned thread still holds a mute.
    ponyint_sched_unmute_senders(ctx, first);
    uint32_t before = word(p);
    ponyint_sched_send_msg_for_test(0, pinned, SCHED_UNMUTE_ACTOR);
    require(word(p) != before,
      "an unmute didn't wake a pinned thread that still holds a mute");

    // The pinned thread's own unmute doesn't wake it.
    before = word(p);
    ponyint_sched_send_msg_for_test(pinned, pinned, SCHED_UNMUTE_ACTOR);
    require(word(p) == before, "the pinned thread woke itself");

    // No receivers left.
    ponyint_sched_unmute_senders(ctx, second);
    before = word(p);
    ponyint_sched_send_msg_for_test(0, pinned, SCHED_UNMUTE_ACTOR);
    require(word(p) == before,
      "an unmute woke a pinned thread whose mutes were all cleared");

    std::_Exit(0);
  }()), testing::ExitedWithCode(0), "");
}

TEST(SchedWakeTest, AQuiescenceRoundWakesSchedulersOnlyAfterThePinnedThread)
{
  testing::FLAGS_gtest_death_test_style = "threadsafe";
  ASSERT_EXIT(([] {
    std::string output = temp_path("ponyc-wake-cnf-");
    char no_categories[] = "";
    init_runtime(output, no_categories);

    const uint32_t pinned = (uint32_t)PONY_PINNED_ACTOR_THREAD_INDEX;
    ponyint_wake_t* s1 = ponyint_sched_wake_for_test(1);
    ponyint_wake_t* p = ponyint_sched_wake_for_test(
      PONY_PINNED_ACTOR_THREAD_INDEX);

    // Both scheduler threads block, which starts a round. BLOCK carries the
    // sender's index.
    ponyint_sched_send_msg_arg_for_test(1, 0, SCHED_BLOCK, 1);
    ponyint_sched_send_msg_arg_for_test(0, 0, SCHED_BLOCK, 0);
    uint32_t before_s1 = word(s1);
    uint32_t before_p = word(p);
    ponyint_sched_read_msgs_for_test(0);
    require(word(p) != before_p, "the round didn't ask the pinned thread");
    require(word(s1) == before_s1,
      "the round woke a scheduler thread before the pinned thread answered");

    // The pinned thread answers.
    before_s1 = word(s1);
    ponyint_sched_send_msg_for_test(pinned, 0, SCHED_ACK);
    ponyint_sched_read_msgs_for_test(0);
    require(word(s1) == before_s1,
      "an ACK with an old token woke a scheduler thread");

    // Scheduler 0 reads the pinned thread's ACK and sends CNF to both
    // scheduler threads; it reads its own CNF and ACK in the same pass. A
    // round that kept sending CNF would never finish that pass, so the read
    // runs on another thread with a time limit.
    int32_t token = ponyint_sched_ack_token_for_test();
    ponyint_sched_send_msg_arg_for_test(pinned, 0, SCHED_ACK,
      (uint64_t)token);
    std::atomic<bool> read{false};
    std::thread reader([&read] {
      ponyint_sched_read_msgs_for_test(0);
      read.store(true);
    });
    require(spin_until([&read] { return read.load(); }),
      "scheduler 0 kept sending the round's CNF");
    reader.join();
    require(word(s1) != before_s1,
      "the pinned thread's ACK didn't ask the scheduler threads");
    require(ponyint_sched_ack_count_for_test() == 1,
      "the round doesn't wait for exactly scheduler 1's ACK");

    // Scheduler 1's ACK completes the round without asking it again.
    before_s1 = word(s1);
    ponyint_sched_send_msg_arg_for_test(1, 0, SCHED_ACK, (uint64_t)token);
    ponyint_sched_read_msgs_for_test(0);
    require(word(s1) == before_s1,
      "a scheduler thread's ACK sent the round's CNF again");
    require(ponyint_sched_ack_count_for_test() == 0,
      "the round didn't complete with every ACK");

    std::_Exit(0);
  }()), testing::ExitedWithCode(0), "");
}

TEST(SchedWakeTest, ARoundAsksEveryoneAtOnceWhereWaitsCantEndEarly)
{
  testing::FLAGS_gtest_death_test_style = "threadsafe";
  ASSERT_EXIT(([] {
    std::string output = temp_path("ponyc-wake-cnf-all-");
    char no_categories[] = "";
    init_runtime(output, no_categories);
    ponyint_wake_force_unsupported_for_test(true);

    // CNF can't end anyone's sleep here, so asking the pinned thread first
    // would only add its tick to the round.
    ponyint_wake_t* s1 = ponyint_sched_wake_for_test(1);
    uint32_t before_s1 = word(s1);
    ponyint_sched_send_msg_arg_for_test(1, 0, SCHED_BLOCK, 1);
    ponyint_sched_send_msg_arg_for_test(0, 0, SCHED_BLOCK, 0);
    ponyint_sched_read_msgs_for_test(0);
    require(word(s1) != before_s1,
      "the round didn't send CNF to the scheduler threads at once");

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

    pony_actor_t* unpinned = make_actor(false);
    require(ponyint_sched_forward_pinned_for_test(unpinned) == unpinned,
      "an unpinned actor was forwarded");
    require(word(p) == before,
      "an unpinned actor woke the pinned thread");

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

    pony_actor_t* pinned = make_actor(true);
    require(ponyint_sched_pinned_hand_off_for_test(pinned) == pinned,
      "a pinned actor was handed off");
    require(word(s0) == before, "keeping a pinned actor woke scheduler 0");

    pony_actor_t* actor = make_actor(false);
    before = word(s0);
    require(ponyint_sched_pinned_hand_off_for_test(actor) == nullptr,
      "an unpinned actor wasn't handed off");
    require(word(s0) != before, "handing off work didn't wake scheduler 0");

    std::_Exit(0);
  }()), testing::ExitedWithCode(0), "");
}

namespace
{
  // Runs pause(seen) on another thread, wakes w once that thread sleeps,
  // and returns how long the pause lasted.
  template<typename Pause>
  uint64_t woken_pause_ms(ponyint_wake_t* w, Pause pause)
  {
    uint32_t seen = ponyint_wake_prepare(w);
    auto start = clock_type::now();
    std::thread sleeper([&] { pause(seen); });

    bool slept = spin_until([w] { return ponyint_wake_sleeping_for_test(w); });

    // Still asleep well past the shortest tick, so the pause is a long one
    // and only the wake can end it.
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    bool still = ponyint_wake_sleeping_for_test(w);

    ponyint_wake(w);
    sleeper.join();
    require(slept, "the pause never started its wait");
    require(still, "the pause ended before the wake");
    return elapsed_ms(start);
  }
}

TEST(SchedWakeTest, AWakeEndsAnIdleSchedulerPause)
{
#ifdef USE_SYSTEMATIC_TESTING
  GTEST_SKIP() << "Systematic testing yields instead of pausing";
#else
  if(!wake_expected())
    GTEST_SKIP() << "this platform has no wait to end early";

  testing::FLAGS_gtest_death_test_style = "threadsafe";
  ASSERT_EXIT(([] {
    std::string output = temp_path("ponyc-wake-sched-pause-");
    char no_categories[] = "";
    init_runtime(output, no_categories);

    for(int32_t index : {1, (int32_t)PONY_PINNED_ACTOR_THREAD_INDEX})
    {
      uint64_t ms = woken_pause_ms(ponyint_sched_wake_for_test(index),
        [index](uint32_t seen) {
          ponyint_sched_tick_pause_for_test(index, seen,
            UINT64_C(10000000000));
        });
      require(ms < 1000, "a wake didn't end a scheduler thread's pause");
    }

    std::_Exit(0);
  }()), testing::ExitedWithCode(0), "");
#endif
}

TEST(SchedWakeTest, APauseWithAMessageQueuedEndsWithinTheShortestTick)
{
#ifdef USE_SYSTEMATIC_TESTING
  GTEST_SKIP() << "Systematic testing yields instead of pausing";
#else
  testing::FLAGS_gtest_death_test_style = "threadsafe";
  ASSERT_EXIT(([] {
    std::string output = temp_path("ponyc-wake-queued-");
    char no_categories[] = "";
    init_runtime(output, no_categories);

    // A message that doesn't wake its target sits in the queue, so the pause
    // is the shortest tick instead of the one asked for.
    for(int32_t index : {1, (int32_t)PONY_PINNED_ACTOR_THREAD_INDEX})
    {
      ponyint_sched_send_msg_for_test(0, (uint32_t)index, SCHED_ACK);
      ponyint_wake_t* w = ponyint_sched_wake_for_test(index);
      uint32_t seen = word(w);
      auto start = clock_type::now();
      ponyint_sched_tick_pause_for_test(index, seen, UINT64_C(10000000000));
      require(elapsed_ms(start) < 1000,
        "a pause with a message queued waited the whole tick");
    }

    std::_Exit(0);
  }()), testing::ExitedWithCode(0), "");
#endif
}

TEST(SchedWakeTest, AWakeEndsATracingThreadTickWhileTracingIsOn)
{
  if(!wake_expected())
    GTEST_SKIP() << "this platform has no wait to end early";

  testing::FLAGS_gtest_death_test_style = "threadsafe";
  ASSERT_EXIT(([] {
    std::string output = temp_path("ponyc-wake-tracing-pause-");
    char no_categories[] = "";
    init_runtime(output, no_categories);

    // Tracing on, with no tracing thread running: the pause below is the
    // timed tick, not the wait without a timeout.
    require(pony_tracing_enable_categories(UINT64_C(1) << 0) ==
      PONY_TRACING_OK, "could not turn tracing on");
    require(PONYINT_TRACING_ENABLED, "tracing didn't turn on");

    uint64_t ms = woken_pause_ms(ponyint_tracing_wake_for_test(),
      [](uint32_t seen) {
        ponyint_tracing_thread_pause_for_test(seen, UINT64_C(10000000000));
      });
    require(ms < 1000, "a wake didn't end the tracing thread's pause");

    std::remove(output.c_str());
    std::_Exit(0);
  }()), testing::ExitedWithCode(0), "");
}

TEST(TracingThreadTest, WaitsWithoutATimeoutWhileTracingIsOff)
{
#ifdef USE_SYSTEMATIC_TESTING
  GTEST_SKIP() << "Systematic testing doesn't run the tracing thread";
#else
  if(!wake_expected())
    GTEST_SKIP() << "this platform has no wait to end early";

  testing::FLAGS_gtest_death_test_style = "threadsafe";
  ASSERT_EXIT(([] {
    std::string output = temp_path("ponyc-wake-tracing-off-");
    char no_categories[] = "";
    init_runtime(output, no_categories);

    require(ponyint_tracing_start(), "could not start tracing");
    require(ponyint_tracing_thread_started_for_test(),
      "the tracing thread didn't start");

    ponyint_wake_t* t = ponyint_tracing_wake_for_test();
    require(spin_until([t] { return ponyint_wake_sleeping_for_test(t); }),
      "the tracing thread never waited");

    // A ticking thread would look at its queue again within 640 ms, and a
    // wait that returned at once would make platform wait after platform
    // wait inside one visit.
    uint64_t visits = ponyint_tracing_visits_for_test();
    uint32_t waits = ponyint_wake_platform_waits_for_test(t);
    std::this_thread::sleep_for(std::chrono::milliseconds(1500));
    require(ponyint_tracing_visits_for_test() == visits,
      "the tracing thread woke while tracing was off");
    require(ponyint_wake_platform_waits_for_test(t) - waits <= 2,
      "the tracing thread's wait returned again and again");

    // Turning a category on wakes it.
    require(pony_tracing_enable_categories(UINT64_C(1) << 0) ==
      PONY_TRACING_OK, "could not turn tracing on");
    require(spin_until([visits] {
      return ponyint_tracing_visits_for_test() != visits;
    }), "turning tracing on didn't wake the tracing thread");

    ponyint_tracing_stop();
    std::remove(output.c_str());
    std::_Exit(0);
  }()), testing::ExitedWithCode(0), "");
#endif
}

TEST(TracingThreadTest, AMessageSentWhileTracingIsOffWakesTheThread)
{
#ifdef USE_SYSTEMATIC_TESTING
  GTEST_SKIP() << "Systematic testing doesn't run the tracing thread";
#else
  if(!wake_expected())
    GTEST_SKIP() << "this platform has no wait to end early";

  testing::FLAGS_gtest_death_test_style = "threadsafe";
  ASSERT_EXIT(([] {
    std::string output = temp_path("ponyc-wake-tracing-late-");
    char no_categories[] = "";
    init_runtime(output, no_categories);

    require(ponyint_tracing_start(), "could not start tracing");
    ponyint_wake_t* t = ponyint_tracing_wake_for_test();
    require(spin_until([t] { return ponyint_wake_sleeping_for_test(t); }),
      "the tracing thread never waited");

    // A message that arrives just after tracing turned off.
    uint64_t visits = ponyint_tracing_visits_for_test();
    ponyint_tracing_send_message_for_test();
    require(spin_until([visits] {
      return ponyint_tracing_visits_for_test() != visits;
    }), "a message sent while tracing was off didn't wake the thread");

    ponyint_tracing_stop();
    std::remove(output.c_str());
    std::_Exit(0);
  }()), testing::ExitedWithCode(0), "");
#endif
}

TEST(TracingThreadTest, TicksWhereWaitsCantBeEndedEarly)
{
#ifdef USE_SYSTEMATIC_TESTING
  GTEST_SKIP() << "Systematic testing doesn't run the tracing thread";
#else
  testing::FLAGS_gtest_death_test_style = "threadsafe";
  ASSERT_EXIT(([] {
    std::string output = temp_path("ponyc-wake-tracing-tick-");
    char no_categories[] = "";
    init_runtime(output, no_categories);
    ponyint_wake_force_unsupported_for_test(true);

    require(ponyint_tracing_start(), "could not start tracing");

    // The tick backs off to 640 ms: a few visits in 1.5 s. The short sleep
    // that ends a wait without a timeout here would give about 150.
    uint64_t visits = ponyint_tracing_visits_for_test();
    std::this_thread::sleep_for(std::chrono::milliseconds(1500));
    require(ponyint_tracing_visits_for_test() - visits < 20,
      "the tracing thread polled instead of ticking");

    std::atomic<bool> stopped{false};
    std::thread stopper([&stopped] {
      ponyint_tracing_stop();
      stopped.store(true);
    });
    require(spin_until([&stopped] { return stopped.load(); }),
      "the tracing thread didn't stop");
    stopper.join();

    std::remove(output.c_str());
    std::_Exit(0);
  }()), testing::ExitedWithCode(0), "");
#endif
}

TEST(TracingThreadTest, StoppingWakesAThreadWaitingWithoutATimeout)
{
#ifdef USE_SYSTEMATIC_TESTING
  GTEST_SKIP() << "Systematic testing doesn't run the tracing thread";
#else
  testing::FLAGS_gtest_death_test_style = "threadsafe";
  ASSERT_EXIT(([] {
    std::string output = temp_path("ponyc-wake-tracing-stop-");
    char no_categories[] = "";
    init_runtime(output, no_categories);

    require(ponyint_tracing_start(), "could not start tracing");
    ponyint_wake_t* t = ponyint_tracing_wake_for_test();
    require(spin_until([t] { return ponyint_wake_sleeping_for_test(t); }),
      "the tracing thread never waited");

    // ponyint_tracing_stop joins the thread, so a stop that doesn't wake it
    // never returns. Fail instead of hanging.
    std::atomic<bool> stopped{false};
    std::thread stopper([&stopped] {
      ponyint_tracing_stop();
      stopped.store(true);
    });

    require(spin_until([&stopped] { return stopped.load(); }),
      "stopping didn't end the tracing thread's wait");
    stopper.join();

    std::remove(output.c_str());
    std::_Exit(0);
  }()), testing::ExitedWithCode(0), "");
#endif
}

#endif
