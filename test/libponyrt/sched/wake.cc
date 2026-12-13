#include <platform.h>
#include <gtest/gtest.h>

#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>

#include <actor/actor.h>
#include <sched/scheduler.h>
#include <tracing/tracing.h>

#if defined(PLATFORM_IS_MACOSX)
#include <sys/sysctl.h>
#endif

#if !defined(PLATFORM_IS_WINDOWS)
#include <pthread.h>
#include <signal.h>
#include <time.h>
#endif

#if defined(PLATFORM_IS_LINUX) && defined(__has_include)
#if __has_include(<linux/seccomp.h>)
#include <cstddef>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#if defined(__x86_64__) && !defined(__ILP32__)
#define WAKE_TEST_AUDIT_ARCH AUDIT_ARCH_X86_64
#elif defined(__i386__)
#define WAKE_TEST_AUDIT_ARCH AUDIT_ARCH_I386
#elif defined(__aarch64__) && defined(__AARCH64EL__)
#define WAKE_TEST_AUDIT_ARCH AUDIT_ARCH_AARCH64
#elif defined(__arm__) && defined(__ARMEL__)
#define WAKE_TEST_AUDIT_ARCH AUDIT_ARCH_ARM
#elif defined(__riscv) && (__riscv_xlen == 64)
#define WAKE_TEST_AUDIT_ARCH AUDIT_ARCH_RISCV64
#endif
#endif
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

  uint64_t elapsed_ns(clock_type::time_point start)
  {
    return (uint64_t)std::chrono::duration_cast<std::chrono::nanoseconds>(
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

  // Initializes the runtime with tracing configured but not started, with no
  // categories enabled, writing any trace to `output`. No scheduler thread
  // runs. This thread is the pinned actor thread.
  void init_runtime(std::string& output)
  {
    char program[] = "wake-test";
    char maxthreads[] = "--ponymaxthreads";
    char two[] = "2";
    char output_option[] = "--ponytracingoutput";
    char* argv[] = {program, maxthreads, two, output_option, &output[0],
      nullptr};
    pony_init(5, argv);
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

#if defined(WAKE_TEST_AUDIT_ARCH)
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
#endif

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

  // CPU time the calling thread has used, in milliseconds.
  uint64_t thread_cpu_ms()
  {
#if defined(PLATFORM_IS_WINDOWS)
    FILETIME created;
    FILETIME exited;
    FILETIME kernel;
    FILETIME user;
    GetThreadTimes(GetCurrentThread(), &created, &exited, &kernel, &user);
    ULARGE_INTEGER k;
    k.LowPart = kernel.dwLowDateTime;
    k.HighPart = kernel.dwHighDateTime;
    ULARGE_INTEGER u;
    u.LowPart = user.dwLowDateTime;
    u.HighPart = user.dwHighDateTime;
    return (k.QuadPart + u.QuadPart) / 10000;
#else
    struct timespec ts;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
    return ((uint64_t)ts.tv_sec * 1000) + ((uint64_t)ts.tv_nsec / 1000000);
#endif
  }

#if defined(WAKE_TEST_AUDIT_ARCH)
  // Makes every futex call that the calling thread makes on `word` fail with
  // ENOSYS, as on a kernel without the call. Calls on other words, and calls
  // from threads that existed before this one installed the filter, are
  // unaffected. Returns false if the kernel refuses the filter.
  bool fail_futex_on(const void* word)
  {
    uint64_t address = (uint64_t)(uintptr_t)word;
    uint32_t arg0 = (uint32_t)offsetof(struct seccomp_data, args[0]);
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    uint32_t low = arg0;
    uint32_t high = arg0 + 4;
#else
    uint32_t low = arg0 + 4;
    uint32_t high = arg0;
#endif
#if defined(SYS_futex_time64)
    uint32_t futex_time64 = SYS_futex_time64;
#else
    uint32_t futex_time64 = SYS_futex;
#endif

    struct sock_filter filter[] = {
      BPF_STMT(BPF_LD | BPF_W | BPF_ABS,
        (uint32_t)offsetof(struct seccomp_data, arch)),
      BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, WAKE_TEST_AUDIT_ARCH, 0, 8),
      BPF_STMT(BPF_LD | BPF_W | BPF_ABS,
        (uint32_t)offsetof(struct seccomp_data, nr)),
      BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_futex, 1, 0),
      BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, futex_time64, 0, 5),
      BPF_STMT(BPF_LD | BPF_W | BPF_ABS, low),
      BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (uint32_t)address, 0, 3),
      BPF_STMT(BPF_LD | BPF_W | BPF_ABS, high),
      BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (uint32_t)(address >> 32), 0, 1),
      BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | (ENOSYS & SECCOMP_RET_DATA)),
      BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
    };
    struct sock_fprog program;
    program.len = (unsigned short)(sizeof(filter) / sizeof(filter[0]));
    program.filter = filter;

    return (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) == 0) &&
      (prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &program) == 0);
  }

  // Whether this process can install the filter. Installs it on a thread
  // that exits at once, so the calling thread stays unfiltered.
  bool can_fail_futex()
  {
    bool installed = false;
    std::thread probe([&installed] {
      uint32_t unused = 0;
      installed = fail_futex_on(&unused);
    });
    probe.join();
    return installed;
  }
#endif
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
  uint64_t cpu_start = thread_cpu_ms();
  uint64_t slept = ponyint_wake_wait(&w, seen, UINT64_C(200000000));
  uint64_t cpu = thread_cpu_ms() - cpu_start;
  uint64_t ns = elapsed_ns(start);
  ASSERT_GE(ns, UINT64_C(200000000));
  ASSERT_LT(ns, UINT64_C(2000000000));
  ASSERT_GE(slept, UINT64_C(200000000));

  // The wait runs inside the span this test times, but the runtime reads its
  // own clock, which can run at a slightly different rate. The slack covers
  // that difference.
  ASSERT_LE(slept, ns + UINT64_C(1000000));
  ASSERT_EQ(wake_expected(), ponyint_wake_supported());

  // A wait that returned at once would be made again and again until the
  // timeout: a spin, which uses the CPU for the whole wait.
  ASSERT_LT(cpu, UINT64_C(60));
}

TEST(WakeTest, WakeEndsAWait)
{
  if(!wake_expected())
    GTEST_SKIP() << "no wait on a word on this platform";

  ponyint_wake_t w{};
  std::atomic<bool> returned{false};
  uint64_t slept = 0;

  std::thread waiter([&w, &returned, &slept] {
    uint32_t seen = ponyint_wake_prepare(&w);
    slept = ponyint_wake_wait(&w, seen, UINT64_C(10000000000));
    returned.store(true);
  });

  // `sleeping` turns true before the waiter checks the word and enters the
  // platform wait, so give it time to get there.
  bool started = spin_until([&w] { return (bool)w.sleeping; });
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  ponyint_wake(&w);
  bool woke = spin_until([&returned] { return returned.load(); });
  waiter.join();

  ASSERT_TRUE(started) << "the waiter never started its wait";
  ASSERT_TRUE(woke) << "a wake didn't end the wait";
  ASSERT_GE(slept, UINT64_C(80000000)) << "the wait ended before the wake";
  ASSERT_LT(slept, UINT64_C(1000000000));
  ASSERT_TRUE(ponyint_wake_supported());
}

#ifdef GTEST_HAS_DEATH_TEST

TEST(WakeTest, AWakeEndsAWaitWithoutATimeout)
{
  if(!wake_expected())
    GTEST_SKIP() << "no wait on a word on this platform";

  // A death test, so a wait that never ends fails the test: the child exits
  // with the waiter still waiting.
  testing::FLAGS_gtest_death_test_style = "threadsafe";
  ASSERT_EXIT(([] {
    ponyint_wake_t w{};
    std::atomic<bool> returned{false};
    uint64_t slept = 0;
    uint64_t cpu = 0;

    std::thread waiter([&w, &returned, &slept, &cpu] {
      uint32_t seen = ponyint_wake_prepare(&w);
      uint64_t cpu_start = thread_cpu_ms();
      slept = ponyint_wake_wait(&w, seen, PONY_WAKE_FOREVER);
      cpu = thread_cpu_ms() - cpu_start;
      returned.store(true);
    });

    require(spin_until([&w] { return (bool)w.sleeping; }),
      "the waiter never started its wait");
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    ponyint_wake(&w);
    require(spin_until([&returned] { return returned.load(); }),
      "a wake didn't end a wait without a timeout");
    waiter.join();

    require(slept >= UINT64_C(150000000), "the wait ended before the wake");
    require(cpu < 60, "the wait used the CPU while it waited");
    std::_Exit(0);
  }()), testing::ExitedWithCode(0), "");
}

#if defined(WAKE_TEST_AUDIT_ARCH)
TEST(WakeTest, ErrorFallsBackToSleeping)
{
  if(!wake_expected())
    GTEST_SKIP() << "no wait on a word on this platform";

  if(!can_fail_futex())
    GTEST_SKIP() << "the kernel refuses seccomp filters here";

  testing::FLAGS_gtest_death_test_style = "threadsafe";
  ASSERT_EXIT(([] {
    ponyint_wake_t w{};
    require(fail_futex_on(&w.word), "could not install the filter");
    require(ponyint_wake_supported(), "no wait on a word before the error");

    // The first wait fails and switches to timed sleeps. The second sleeps
    // from the start.
    for(int i = 0; i < 2; i++)
    {
      uint32_t seen = ponyint_wake_prepare(&w);
      auto start = clock_type::now();
      uint64_t slept = ponyint_wake_wait(&w, seen, UINT64_C(50000000));
      require(elapsed_ms(start) >= 50, "a wait returned early after an error");
      require(slept >= UINT64_C(50000000), "a wait reported a short sleep");
      require(!ponyint_wake_supported(),
        "a failed wait didn't switch to timed sleeps");
    }

    // A wait without a timeout can't sleep forever once waits are timed
    // sleeps: nothing could end it.
    require(forever_wait_returns(w),
      "a wait without a timeout slept on after the switch to timed sleeps");

    std::_Exit(0);
  }()), testing::ExitedWithCode(0), "");
}

TEST(WakeTest, AWakeReachesAWaitThatBeganBeforeAnotherThreadsError)
{
  if(!wake_expected())
    GTEST_SKIP() << "no wait on a word on this platform";

  if(!can_fail_futex())
    GTEST_SKIP() << "the kernel refuses seccomp filters here";

  testing::FLAGS_gtest_death_test_style = "threadsafe";
  ASSERT_EXIT(([] {
    ponyint_wake_t a{};
    std::atomic<bool> returned{false};

    std::thread waiter([&a, &returned] {
      uint32_t seen = ponyint_wake_prepare(&a);
      ponyint_wake_wait(&a, seen, PONY_WAKE_FOREVER);
      returned.store(true);
    });

    require(spin_until([&a] { return (bool)a.sleeping; }),
      "the waiter never started its wait");
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // Another thread's wait fails, which switches later waits to timed
    // sleeps.
    std::thread breaker([] {
      ponyint_wake_t b{};
      require(fail_futex_on(&b.word), "could not install the filter");
      ponyint_wake_wait(&b, ponyint_wake_prepare(&b), UINT64_C(1000000));
    });
    breaker.join();
    require(!ponyint_wake_supported(), "the error didn't switch to sleeps");

    ponyint_wake(&a);
    require(spin_until([&returned] { return returned.load(); }),
      "a wake didn't reach a wait that began before the error");

    std::_Exit(0);
  }()), testing::ExitedWithCode(0), "");
}
#endif

#if !defined(PLATFORM_IS_WINDOWS)
namespace
{
  std::atomic<int64_t> signal_handled_ns{0};

  int64_t monotonic_ns()
  {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ((int64_t)ts.tv_sec * 1000000000) + ts.tv_nsec;
  }

  void note_signal(int sig)
  {
    (void)sig;
    signal_handled_ns.store(monotonic_ns());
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
      bool interrupted = false;

      // A loaded machine can delay this thread past most or all of the wait.
      // An early return at a signal that late still lasts 250 ms, so the
      // attempt checks nothing. Try again then.
      for(int attempt = 0; (attempt < 20) && !interrupted; attempt++)
      {
        signal_handled_ns.store(0);

        ponyint_wake_t w{};
        int64_t started = 0;
        int64_t ended = 0;
        std::atomic<bool> signaled{false};

        // The waiter stays alive until the signal handler has run, so the
        // signal always has a thread to land on.
        std::thread waiter([&w, &started, &ended, &signaled] {
          uint32_t seen = ponyint_wake_prepare(&w);
          started = monotonic_ns();
          ponyint_wake_wait(&w, seen, UINT64_C(300000000));
          ended = monotonic_ns();

          while(!signaled.load())
            std::this_thread::yield();
        });

        // `sleeping` turns true before the waiter checks the word and enters
        // the platform wait, so give it time to get there.
        require(spin_until([&w] { return (bool)w.sleeping; }),
          "the waiter never started its wait");
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        require(pthread_kill(waiter.native_handle(), SIGUSR2) == 0,
          "could not signal the waiter");
        require(spin_until([] { return signal_handled_ns.load() != 0; }),
          "the signal handler never ran");
        signaled.store(true);
        waiter.join();

        int64_t handled = signal_handled_ns.load();

        if((handled - started) >= 250000000)
          continue;

        require(handled > started, "the signal arrived before the wait");
        require((ended - started) >= 250000000,
          "an interrupted wait returned early");
        require(ponyint_wake_supported(),
          "an interruption switched the wait to timed sleeps");
        interrupted = true;
      }

      require(interrupted, "no signal arrived during a wait");
    }

    std::_Exit(0);
  }()), testing::ExitedWithCode(0), "");
}
#endif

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
  bool ran_after_wait = false;
  apc_ran.store(false);

  // The timeout ends the wait, so the word never changes and the waiter
  // reaches the code after its platform wait.
  std::thread waiter([&w, &ran_after_wait] {
    uint32_t seen = ponyint_wake_prepare(&w);
    ponyint_wake_wait(&w, seen, UINT64_C(1000000000));
    ran_after_wait = apc_ran.load();
  });

  // `sleeping` turns true before the waiter enters the platform wait, so give
  // it time to get there. WaitOnAddress isn't alertable, so the APC can't run
  // until the wait ends.
  bool started = spin_until([&w] { return (bool)w.sleeping; });
  std::this_thread::sleep_for(std::chrono::milliseconds(50));
  bool queued = QueueUserAPC(note_apc, (HANDLE)waiter.native_handle(), 0) != 0;
  bool ran_during_wait = apc_ran.load();
  waiter.join();

  ASSERT_TRUE(started) << "the waiter never started its wait";
  ASSERT_TRUE(queued);
  ASSERT_FALSE(ran_during_wait);
  ASSERT_TRUE(ran_after_wait);
}
#endif

#ifdef GTEST_HAS_DEATH_TEST

TEST(SchedWakeTest, AnUnmuteWakesThePinnedThreadOnlyWhileItHoldsMutes)
{
  testing::FLAGS_gtest_death_test_style = "threadsafe";
  ASSERT_EXIT(([] {
    std::string output = temp_path("ponyc-wake-unmute-");
    init_runtime(output);

    // This thread is the pinned actor thread. An unmute sent from 0 comes from
    // another thread.
    pony_ctx_t* ctx = pony_ctx();
    ponyint_wake_t* p = &ctx->scheduler->wake;
    const uint32_t pinned = (uint32_t)PONY_PINNED_ACTOR_THREAD_INDEX;

    pony_actor_t* sender = make_actor(true);
    pony_actor_t* first = make_actor(false);
    pony_actor_t* second = make_actor(false);

    uint32_t before = word(p);
    ponyint_sched_start_global_unmute(0, first);
    require(word(p) == before,
      "an unmute woke a pinned thread that holds no mutes");

    // A pinned sender muted by two receivers.
    ponyint_sched_mute(ctx, sender, first);
    ponyint_sched_mute(ctx, sender, second);

    // One receiver left: the pinned thread still holds a mute.
    ponyint_sched_unmute_senders(ctx, first);
    before = word(p);
    ponyint_sched_start_global_unmute(0, first);
    require(word(p) != before,
      "an unmute didn't wake a pinned thread that still holds a mute");

    // The pinned thread's own unmute doesn't wake it.
    before = word(p);
    ponyint_sched_start_global_unmute(pinned, first);
    require(word(p) == before, "the pinned thread woke itself");

    // No receivers left.
    ponyint_sched_unmute_senders(ctx, second);
    before = word(p);
    ponyint_sched_start_global_unmute(0, second);
    require(word(p) == before,
      "an unmute woke a pinned thread whose mutes were all cleared");

    std::_Exit(0);
  }()), testing::ExitedWithCode(0), "");
}

TEST(TracingThreadTest, StoppingWakesAThreadWaitingWithoutATimeout)
{
#ifdef USE_SYSTEMATIC_TESTING
  GTEST_SKIP() << "Systematic testing doesn't run the tracing thread";
#else
  testing::FLAGS_gtest_death_test_style = "threadsafe";
  ASSERT_EXIT(([] {
    std::string output = temp_path("ponyc-wake-tracing-stop-");
    init_runtime(output);

    // Starting tracing with no categories enabled starts the tracing thread
    // with tracing off, so the thread waits without a timeout. Give it time
    // to reach that wait. If it hasn't, the stop finds it running and
    // the test passes without a wake.
    require(ponyint_tracing_start(), "could not start tracing");
    std::this_thread::sleep_for(std::chrono::milliseconds(200));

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
