#include <platform.h>
#include <gtest/gtest.h>

#include <threads.h>

#if defined(PLATFORM_IS_POSIX_BASED)
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#if defined(PLATFORM_IS_LINUX)
#include <fcntl.h>
#include <pthread.h>
#include <sched.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <unistd.h>

namespace
{
  struct StackCheck
  {
    uintptr_t low;
    size_t size;
    bool guard_below;
    bool numa_bound;
    uintptr_t page;
    bool got_stack;
  };

  // Reads a /proc file with read(2) into a fixed buffer, not stdio, so reading
  // the file maps no new memory.
  ssize_t read_proc(const char* path, char* buf, size_t len)
  {
    int fd = open(path, O_RDONLY);

    if(fd < 0)
      return -1;

    size_t used = 0;
    ssize_t n;

    while((used < (len - 1)) &&
      ((n = read(fd, buf + used, len - 1 - used)) > 0))
      used += (size_t)n;

    close(fd);
    buf[used] = '\0';
    return (ssize_t)used;
  }

  char maps_buf[1 << 20];

  void* check_stack(void* arg)
  {
    StackCheck* check = (StackCheck*)arg;
    pthread_attr_t attr;
    void* addr;
    size_t size;

    if(pthread_getattr_np(pthread_self(), &attr) != 0)
      return NULL;

    check->got_stack = (pthread_attr_getstack(&attr, &addr, &size) == 0);
    pthread_attr_destroy(&attr);

    if(!check->got_stack)
      return NULL;

    check->low = (uintptr_t)addr;
    check->size = size;

    // The guard is a no-access mapping of at least one page and at most 64 KiB
    // that ends where the stack starts. The upper bound keeps a larger
    // no-access mapping, such as a malloc arena's reservation, from passing
    // for it.
    if(read_proc("/proc/self/maps", maps_buf, sizeof(maps_buf)) > 0)
    {
      for(char* line = strtok(maps_buf, "\n"); line != NULL;
        line = strtok(NULL, "\n"))
      {
        char* dash;
        uintptr_t start = strtoull(line, &dash, 16);
        char* space;
        uintptr_t end = strtoull(dash + 1, &space, 16);
#if defined(__aarch64__)
        uintptr_t min_guard = 64 * 1024;
#else
        uintptr_t min_guard = check->page;
#endif

        if((end == check->low) && ((end - start) >= min_guard) &&
          ((end - start) <= (64 * 1024)) &&
          (strncmp(space + 1, "---p", 4) == 0))
          check->guard_below = true;
      }
    }

    // A stack from numa_alloc_onnode is bound to its node; one from pthreads
    // has the default policy.
    if(read_proc("/proc/self/numa_maps", maps_buf, sizeof(maps_buf)) > 0)
    {
      for(char* line = strtok(maps_buf, "\n"); line != NULL;
        line = strtok(NULL, "\n"))
      {
        char* space;
        uintptr_t start = strtoull(line, &space, 16);

        if((start == check->low) && (strncmp(space + 1, "bind:", 5) == 0))
          check->numa_bound = true;
      }
    }

    return NULL;
  }

  // Creates a pinned thread with ponyint_thread_create and checks its stack
  // against the current RLIMIT_STACK. Returns false, with the reason in *skip,
  // when the test can't run.
  bool check_pinned_stack(const char** skip)
  {
    struct rlimit limit;

    if((getrlimit(RLIMIT_STACK, &limit) != 0) ||
      (limit.rlim_cur == RLIM_INFINITY) ||
      (limit.rlim_cur < (rlim_t)PTHREAD_STACK_MIN))
    {
      *skip = "RLIMIT_STACK is unusable, so no NUMA stack is allocated";
      return false;
    }

    if(!ponyint_numa_init())
    {
      *skip = "libnuma is not available";
      return false;
    }

    // Use a CPU this process may run on, so its node is one it may allocate
    // from.
    cpu_set_t allowed;
    uint32_t cpu = 0;

    if(sched_getaffinity(0, sizeof(allowed), &allowed) == 0)
    {
      while((cpu < CPU_SETSIZE) && !CPU_ISSET(cpu, &allowed))
        cpu++;

      if(cpu == CPU_SETSIZE)
        cpu = 0;
    }

    size_t page = (size_t)sysconf(_SC_PAGESIZE);
    StackCheck check{};
    check.page = page;
    pony_thread_id_t tid;

    if(!ponyint_thread_create(&tid, check_stack, cpu, &check))
    {
      ADD_FAILURE() << "couldn't create the thread";
      return true;
    }

    EXPECT_TRUE(ponyint_thread_join(tid));
    EXPECT_TRUE(check.got_stack) << "couldn't read the thread's stack";

    size_t rounded = ((size_t)limit.rlim_cur + page - 1) & ~(page - 1);

    EXPECT_TRUE(check.numa_bound) << "the stack isn't the NUMA allocation";
#if defined(__GLIBC__)
    EXPECT_EQ(rounded, check.size);
#else
    // musl can keep thread-local storage at the top of a stack the caller
    // supplies and report a little less.
    EXPECT_LE(check.size, rounded);
    EXPECT_GT(check.size, rounded - page);
#endif
    EXPECT_TRUE(check.guard_below) << "no guard page below the stack";
    return true;
  }
}
#endif

/** A pinned thread's stack is the NUMA allocation, has the RLIMIT_STACK size
 * rounded up to whole pages, and has a guard below it.
 */
TEST(Threads, PinnedNumaStackHasGuardPage)
{
#if !defined(PLATFORM_IS_LINUX)
  GTEST_SKIP() << "NUMA stacks are only allocated on Linux";
#else
  const char* skip = NULL;

  if(!check_pinned_stack(&skip))
    GTEST_SKIP() << skip;
#endif
}

/** A stack size that isn't a whole number of pages is rounded up.
 */
TEST(Threads, PinnedNumaStackSizeIsRoundedUpToPages)
{
#if !defined(PLATFORM_IS_LINUX)
  GTEST_SKIP() << "NUMA stacks are only allocated on Linux";
#else
  struct rlimit saved;
  ASSERT_EQ(0, getrlimit(RLIMIT_STACK, &saved));

  // One byte less than the usable limit rounded down to pages keeps the stack
  // big enough for the runtime's thread-local storage, and isn't a whole
  // number of pages.
  rlim_t page = (rlim_t)sysconf(_SC_PAGESIZE);
  rlim_t aligned = (saved.rlim_cur == RLIM_INFINITY) ? 0 :
    (saved.rlim_cur & ~(page - 1));

  if(aligned <= ((rlim_t)PTHREAD_STACK_MIN + page))
    GTEST_SKIP() << "RLIMIT_STACK is unusable, so no NUMA stack is allocated";

  struct rlimit odd = saved;
  odd.rlim_cur = aligned - 1;

  ASSERT_EQ(0, setrlimit(RLIMIT_STACK, &odd));
  const char* skip = NULL;
  bool ran = check_pinned_stack(&skip);
  EXPECT_EQ(0, setrlimit(RLIMIT_STACK, &saved));

  if(!ran)
    GTEST_SKIP() << skip;
#endif
}

#if defined(PLATFORM_IS_LINUX) || defined(PLATFORM_IS_MACOSX) || \
  defined(PLATFORM_IS_WINDOWS)
namespace
{
  const size_t mb = 1024 * 1024;
  const size_t requested = 64 * mb;

  DECLARE_THREAD_FN(read_stack_size)
  {
    size_t* size = (size_t*)arg;

#if defined(PLATFORM_IS_WINDOWS)
    ULONG_PTR low;
    ULONG_PTR high;
    GetCurrentThreadStackLimits(&low, &high);
    *size = (size_t)(high - low);
#elif defined(PLATFORM_IS_MACOSX)
    *size = pthread_get_stacksize_np(pthread_self());
#else
    pthread_attr_t attr;
    void* addr;

    if(pthread_getattr_np(pthread_self(), &attr) == 0)
    {
      pthread_attr_getstack(&attr, &addr, size);
      pthread_attr_destroy(&attr);
    }
#endif

    return 0;
  }

  // The size of a new thread's stack in megabytes, rounded to the nearest one,
  // because the C library can count a guard page or its own data in the size.
  size_t new_stack_mb()
  {
    size_t size = 0;
    pony_thread_id_t tid;

    if(!ponyint_thread_create(&tid, read_stack_size, (uint32_t)-1, &size) ||
      !ponyint_thread_join(tid))
      return 0;

    return (size + (mb / 2)) / mb;
  }
}

class ThreadStackSize : public testing::Test
{
  protected:
#if defined(PLATFORM_IS_POSIX_BASED)
    struct rlimit saved;

    void SetUp() override
    {
      ASSERT_EQ(0, getrlimit(RLIMIT_STACK, &saved));

      // glibc keeps the stacks of threads that have ended, up to 40 MB, and can
      // give a new thread one that's larger than its size. A thread with a
      // stack larger than that empties the cache when it ends.
      ponyint_thread_set_stack_size(requested);
      ASSERT_EQ(requested / mb, new_stack_mb());
      ponyint_thread_set_stack_size(0);

      set_soft_limit(2 * mb);
    }

    void TearDown() override
    {
      ponyint_thread_set_stack_size(0);
      EXPECT_EQ(0, setrlimit(RLIMIT_STACK, &saved));
    }

    void set_soft_limit(rlim_t size)
    {
      struct rlimit limit = saved;
      limit.rlim_cur = size;
      ASSERT_EQ(0, setrlimit(RLIMIT_STACK, &limit));
    }
#else
    void TearDown() override
    {
      ponyint_thread_set_stack_size(0);
    }
#endif
};

TEST_F(ThreadStackSize, NewThreadGetsRequestedSize)
{
  ponyint_thread_set_stack_size(requested);
  EXPECT_EQ(requested / mb, new_stack_mb());
}

TEST_F(ThreadStackSize, SizeThatFitsIsKept)
{
  ponyint_thread_set_stack_size(requested);
  ponyint_thread_fit_stack_size(2);
  EXPECT_EQ(requested / mb, new_stack_mb());
}

#if defined(PLATFORM_IS_POSIX_BASED)
TEST_F(ThreadStackSize, SoftLimitIsTheDefault)
{
  EXPECT_EQ((size_t)2, new_stack_mb());
}

TEST_F(ThreadStackSize, SoftLimitIsRoundedUpToPages)
{
  set_soft_limit((2 * mb) - 2048);
  EXPECT_EQ((size_t)2, new_stack_mb());
}

TEST_F(ThreadStackSize, LargerSoftLimitIsKept)
{
  ponyint_thread_set_stack_size(mb);
  EXPECT_EQ((size_t)2, new_stack_mb());
}

TEST_F(ThreadStackSize, RequestedSizeReplacesUnlimited)
{
  if(saved.rlim_max != RLIM_INFINITY)
    GTEST_SKIP() << "the hard stack limit isn't unlimited";

  set_soft_limit(RLIM_INFINITY);
  ponyint_thread_set_stack_size(requested);
  EXPECT_EQ(requested / mb, new_stack_mb());
}

TEST_F(ThreadStackSize, RequestedSizeReplacesTooLargeSoftLimit)
{
  if(saved.rlim_max != RLIM_INFINITY)
    GTEST_SKIP() << "the hard stack limit isn't unlimited";

  set_soft_limit(SIZE_MAX / 2);
  ponyint_thread_set_stack_size(requested);
  EXPECT_EQ(requested / mb, new_stack_mb());
}

// musl refuses this size in pthread_attr_setstacksize. Other C libraries can
// accept it there and refuse it in pthread_create.
TEST_F(ThreadStackSize, ThreadIsNotCreatedWithARefusedSize)
{
  size_t size = 0;
  pony_thread_id_t tid;

  ponyint_thread_set_stack_size(SIZE_MAX - mb + 1);
  bool created = ponyint_thread_create(&tid, read_stack_size, (uint32_t)-1,
    &size);
  EXPECT_FALSE(created);

  if(created)
    ponyint_thread_join(tid);
}

TEST_F(ThreadStackSize, DefaultIsUsedWhenNoSizeFits)
{
  ponyint_thread_set_stack_size(requested);
  ponyint_thread_fit_stack_size(UINT32_MAX);
  EXPECT_EQ((size_t)2, new_stack_mb());
}
#endif

#if defined(PLATFORM_IS_LINUX)
// The memory that counts against RLIMIT_DATA, or 0 if it can't be read. It
// includes what earlier tests in this process mapped.
static size_t data_size()
{
  char buf[8192];
  size_t kb = 0;

  if(read_proc("/proc/self/status", buf, sizeof(buf)) <= 0)
    return 0;

  const char* line = strstr(buf, "\nVmData:");

  if((line == NULL) || (sscanf(line, "\nVmData: %zu kB", &kb) != 1))
    return 0;

  return kb * 1024;
}

// A size fits when the child can map four times what the stacks of all threads
// take. The child can map only three times what they take at the requested
// size, so the size has to be halved once.
TEST_F(ThreadStackSize, SizeIsHalvedUntilItFits)
{
  const int no_limit = 255;
  pid_t pid = fork();
  ASSERT_NE(-1, pid);

  if(pid == 0)
  {
    const uint32_t threads = 4;
    struct rlimit data;
    size_t used = data_size();

    if((used == 0) || (getrlimit(RLIMIT_DATA, &data) != 0))
      _exit(no_limit);

    struct rlimit low = data;
    low.rlim_cur = used + (3 * threads * requested);

    if(setrlimit(RLIMIT_DATA, &low) != 0)
      _exit(no_limit);

    ponyint_thread_set_stack_size(requested);
    ponyint_thread_fit_stack_size(threads);

    if(setrlimit(RLIMIT_DATA, &data) != 0)
      _exit(no_limit);

    _exit((int)new_stack_mb());
  }

  int status = 0;
  ASSERT_EQ(pid, waitpid(pid, &status, 0));
  ASSERT_TRUE(WIFEXITED(status));

  if(WEXITSTATUS(status) == no_limit)
    GTEST_SKIP() << "can't change the data limit";

  size_t size = WEXITSTATUS(status);
  ASSERT_NE((size_t)0, size) << "couldn't start a thread";
  EXPECT_EQ(requested / mb / 2, size);
}

// A sanitizer writes to its own memory for the whole stack of a new thread, and
// the stack in this test can be as large as the computer's memory. With
// vm.overcommit_memory set to 1, Linux starts the thread with any size.
#if (SIZE_MAX > UINT32_MAX) && !defined(USE_ADDRESS_SANITIZER) && \
  !defined(USE_THREAD_SANITIZER)
TEST_F(ThreadStackSize, ThreadStartsWhenSizeIsMoreThanTheMemory)
{
  ponyint_thread_set_stack_size((size_t)1 << 43);
  ponyint_thread_fit_stack_size(1);
  EXPECT_LT((size_t)2, new_stack_mb());
}
#endif
#endif
#endif
