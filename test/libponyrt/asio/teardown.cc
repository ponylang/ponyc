#include <platform.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <vector>

#if defined(PLATFORM_IS_WINDOWS)
#  include <process.h>
#  include <windows.h>
#else
#  include <fcntl.h>
#  include <sys/resource.h>
#  include <unistd.h>
#endif

#include <asio/asio.h>

#ifdef GTEST_HAS_DEATH_TEST

namespace
{
  // Ends a test's child process at once. A ThreadSanitizer report earlier in
  // the child makes the exit status non-zero, so the test fails.
  void exit_child(int status)
  {
    std::fflush(stderr);
    _exit(status);
  }

  void require(bool condition, const char* message)
  {
    if(!condition)
    {
      std::fprintf(stderr, "%s\n", message);
      exit_child(1);
    }
  }

  void init_runtime()
  {
    char program[] = "asio-teardown-test";
    char maxthreads[] = "--ponymaxthreads";
    char one[] = "1";
    char* argv[] = {program, maxthreads, one, nullptr};
    pony_init(3, argv);
  }

#if defined(PLATFORM_IS_WINDOWS)
  // How many handles this process has open.
  DWORD handle_count()
  {
    DWORD count = 0;
    require(GetProcessHandleCount(GetCurrentProcess(), &count) != 0,
      "could not count the open handles");
    return count;
  }
#else
  bool descriptor_open(int fd)
  {
    return fcntl(fd, F_GETFD) != -1;
  }

  // The descriptors below 1024 that are open now.
  std::vector<int> open_descriptors()
  {
    std::vector<int> open;

    for(int fd = 0; fd < 1024; fd++)
    {
      if(descriptor_open(fd))
        open.push_back(fd);
    }

    return open;
  }

  // The descriptor the next open() would return.
  int lowest_free_descriptor()
  {
    int fd = dup(0);
    require(fd != -1, "could not dup stdin");
    close(fd);
    return fd;
  }

  void set_descriptor_limit(rlim_t limit)
  {
    struct rlimit rl;
    require(getrlimit(RLIMIT_NOFILE, &rl) == 0, "could not read the limit");
    rl.rlim_cur = limit;
    require(setrlimit(RLIMIT_NOFILE, &rl) == 0, "could not set the limit");
  }
#endif

  class AsioTeardownTest : public testing::Test
  {
  protected:
    void SetUp() override
    {
#if defined(USE_SYSTEMATIC_TESTING)
      GTEST_SKIP() << "Systematic testing creates no ASIO backend";
#elif defined(PLATFORM_IS_EMSCRIPTEN)
      GTEST_SKIP() << "The Emscripten backend has no descriptors";
#else
      testing::FLAGS_gtest_death_test_style = "threadsafe";
#endif
    }
  };
}

// ponyint_asio_stop releases the backend after it joins the ASIO thread, so
// the ASIO thread must leave the backend's descriptors open.
TEST_F(AsioTeardownTest, TheAsioThreadLeavesTheBackendsDescriptorsOpen)
{
  ASSERT_EXIT(([] {
    init_runtime();

#if defined(PLATFORM_IS_WINDOWS)
    asio_backend_t* b = ponyint_asio_backend_init();
    require(b != nullptr, "could not create a backend");
    DWORD with_backend = handle_count();
#else
    std::vector<int> before = open_descriptors();
    asio_backend_t* b = ponyint_asio_backend_init();
    require(b != nullptr, "could not create a backend");
    std::vector<int> with_backend = open_descriptors();
    require(with_backend != before, "the backend opened no descriptors");
#endif

    pony_thread_id_t tid;
    require(ponyint_thread_create(&tid, ponyint_asio_backend_dispatch,
      (uint32_t)-1, b), "could not start the ASIO thread");

    ponyint_asio_backend_final(b);
    require(ponyint_thread_join(tid), "could not join the ASIO thread");

#if defined(PLATFORM_IS_WINDOWS)
    // The thread's own handle opened after the count and closed at the join.
    DWORD after_join = handle_count();
    require(after_join >= with_backend,
      "the ASIO thread closed a handle on its way out");
    ponyint_asio_backend_destroy(b);
    require(handle_count() < after_join,
      "destroy left the backend's handles open");
#else
    require(open_descriptors() == with_backend,
      "the ASIO thread closed a descriptor on its way out");
    ponyint_asio_backend_destroy(b);
    require(open_descriptors() == before,
      "destroy did not close exactly the backend's descriptors");
#endif

    exit_child(0);
  }()), testing::ExitedWithCode(0), "");
}

TEST_F(AsioTeardownTest, StoppingReleasesTheBackend)
{
  ASSERT_EXIT(([] {
#if defined(PLATFORM_IS_WINDOWS)
    init_runtime();
    DWORD with_backend = handle_count();

    require(ponyint_asio_start(), "could not start ASIO");
    require(ponyint_asio_stop(), "could not stop ASIO");

    // The ASIO thread's handle opened after the count and closed at the
    // join, so only a released backend lowers the count.
    require(handle_count() < with_backend,
      "stopping left the backend's handles open");
#else
    std::vector<int> before = open_descriptors();
    init_runtime();
    std::vector<int> after_init = open_descriptors();

    std::vector<int> opened;
    std::set_difference(after_init.begin(), after_init.end(), before.begin(),
      before.end(), std::back_inserter(opened));
    require(!opened.empty(), "starting the runtime opened no descriptors");

    require(ponyint_asio_start(), "could not start ASIO");
    require(ponyint_asio_stop(), "could not stop ASIO");

    std::vector<int> after_stop = open_descriptors();
    std::vector<int> still_open;
    std::set_intersection(opened.begin(), opened.end(), after_stop.begin(),
      after_stop.end(), std::back_inserter(still_open));
    require(still_open.empty(),
      "stopping left a descriptor from the runtime's start open");
#endif

    exit_child(0);
  }()), testing::ExitedWithCode(0), "");
}

#if !defined(PLATFORM_IS_WINDOWS)
// When a backend can't get all of its descriptors, it closes the ones it got
// and no others; destroying a backend closes all of them.
TEST_F(AsioTeardownTest, AFailedInitClosesOnlyWhatItOpened)
{
  ASSERT_EXIT(([] {
    init_runtime();

    // Init zeroes the backend before it sets its descriptors, so closing a
    // descriptor init never set would close 0. Keep 0 open so that such a
    // close changes the open set.
    int devnull = open("/dev/null", O_RDONLY);
    require(devnull != -1, "could not open /dev/null");
    if(devnull != 0)
    {
      require(dup2(devnull, 0) == 0, "could not put /dev/null on stdin");
      close(devnull);
    }

    struct rlimit original;
    require(getrlimit(RLIMIT_NOFILE, &original) == 0,
      "could not read the limit");
    int lowest = lowest_free_descriptor();
    require(lowest < 1000, "too many descriptors are open to check");
    std::vector<int> before = open_descriptors();

    // Raise the limit one descriptor at a time until init succeeds. Each
    // failure before that must leave the open set as it was. The second
    // attempt has room for one descriptor, so init opens one and then fails.
    asio_backend_t* b = nullptr;
    int failures = 0;

    for(int extra = 0; (b == nullptr) && (lowest + extra < 1000); extra++)
    {
      set_descriptor_limit((rlim_t)(lowest + extra));
      b = ponyint_asio_backend_init();
      set_descriptor_limit(original.rlim_cur);

      if(b == nullptr)
      {
        failures++;
        require(open_descriptors() == before,
          "a failed init changed the open descriptors");
      }
    }

    require(b != nullptr, "init failed with every descriptor below 1000");
    require(failures >= 2, "no failed init opened a descriptor first");

    ponyint_asio_backend_destroy(b);
    require(open_descriptors() == before,
      "destroy did not close exactly the backend's descriptors");

    exit_child(0);
  }()), testing::ExitedWithCode(0), "");
}
#endif

#endif
