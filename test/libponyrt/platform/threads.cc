#include <platform.h>
#include <gtest/gtest.h>

#include <threads.h>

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
