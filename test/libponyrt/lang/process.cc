#include <platform.h>
#include <gtest/gtest.h>

#ifdef PLATFORM_IS_POSIX_BASED

#include <lang/process.h>

#include <errno.h>
#include <fcntl.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

#include <vector>

#ifdef PLATFORM_IS_LINUX
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <stddef.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#endif

// Child exit codes.
static const int ok = 0;
static const int setup_failed = 10;
static const int close_fds_failed = 11;
static const int fd_left_open = 12;
static const int std_fd_closed = 13;
static const int err_fd_closed = 14;
static const int err_fd_not_cloexec = 15;
static const int filter_failed = 16;
static const int limit_unavailable = 17;
static const int wrong_fd_limit = 18;
static const int closed_too_much = 19;

struct ChildSpec
{
  // Make close_range fail with ENOSYS in the child.
  bool block_close_range = false;
  // Make getdents64 fail with ENOSYS in the child.
  bool block_getdents = false;
  // If not -1, make close() of this descriptor fail with EBADF in the child,
  // as valgrind does for its own descriptors. That descriptor stays open.
  int refuse_close = -1;
  // The error pipe's number.
  int err_fd = 20;
  // Descriptors to open at these numbers. All must be closed afterwards.
  std::vector<int> fds;
  // Also open this many descriptors at the lowest free numbers.
  int extra_fds = 0;
  // If not zero, raise the soft descriptor limit to at least this first.
  rlim_t soft_limit = 0;
  int32_t fd_limit = 64;
};

#ifdef PLATFORM_IS_LINUX
// Installs a seccomp filter in this process for the system calls that spec
// names. Returns false if the filter can't be installed.
static bool install_filter(const ChildSpec& spec)
{
  if(!spec.block_close_range && !spec.block_getdents &&
    (spec.refuse_close == -1))
    return true;

#if !defined(__NR_close_range) || (__BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__)
  return false;
#else
  const __u32 ret_enosys = SECCOMP_RET_ERRNO | (ENOSYS & SECCOMP_RET_DATA);
  const __u32 ret_ebadf = SECCOMP_RET_ERRNO | (EBADF & SECCOMP_RET_DATA);
  std::vector<struct sock_filter> filter;

  filter.push_back(
    BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, nr)));

  if(spec.block_close_range)
  {
    filter.push_back(
      BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_close_range, 0, 1));
    filter.push_back(BPF_STMT(BPF_RET | BPF_K, ret_enosys));
  }

  if(spec.block_getdents)
  {
    filter.push_back(
      BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_getdents64, 0, 1));
    filter.push_back(BPF_STMT(BPF_RET | BPF_K, ret_enosys));
  }

  // This check loads the first argument, so it has to come last.
  if(spec.refuse_close != -1)
  {
    filter.push_back(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_close, 0, 3));
    filter.push_back(BPF_STMT(BPF_LD | BPF_W | BPF_ABS,
      offsetof(struct seccomp_data, args[0])));
    filter.push_back(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K,
      (__u32)spec.refuse_close, 0, 1));
    filter.push_back(BPF_STMT(BPF_RET | BPF_K, ret_ebadf));
  }

  filter.push_back(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW));

  struct sock_fprog prog;
  prog.len = (unsigned short)filter.size();
  prog.filter = filter.data();

  if(prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0)
    return false;

  return prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &prog) == 0;
#endif
}
#endif

// Returns the number to stop at when the child checks or clears descriptors.
static int top_fd()
{
  struct rlimit rl;
  int top = 1 << 16;

  if((getrlimit(RLIMIT_NOFILE, &rl) == 0) && (rl.rlim_cur != RLIM_INFINITY) &&
    (rl.rlim_cur < (rlim_t)top))
    top = (int)rl.rlim_cur;

  return top;
}

// Forks a child that first closes every descriptor from 3 up to top_fd(),
// raises its soft limit if spec asks, opens the descriptors in spec, installs
// the seccomp filter that spec asks for, then calls
// ponyint_child_close_fds(spec.err_fd, spec.fd_limit). Afterwards the child
// must have stdin, stdout, stderr and err_fd open, err_fd with close-on-exec
// set, and every other descriptor from 3 up closed, except spec.refuse_close.
// Returns the child's exit code, or -1 if it didn't exit normally, for
// example because the alarm killed a child that hung.
static int run_child(const ChildSpec& spec)
{
  pid_t pid = fork();

  if(pid < 0)
    return -1;

  if(pid == 0)
  {
    alarm(30);

    for(int fd = 3; fd < top_fd(); fd++)
      close(fd);

    if(spec.soft_limit != 0)
    {
      struct rlimit rl;

      if(getrlimit(RLIMIT_NOFILE, &rl) != 0)
        _exit(setup_failed);

      if(rl.rlim_cur < spec.soft_limit)
      {
        rl.rlim_cur = spec.soft_limit;

        if(setrlimit(RLIMIT_NOFILE, &rl) != 0)
          _exit(limit_unavailable);
      }
    }

    int null_fd = open("/dev/null", O_RDONLY);

    if((null_fd < 0) || (dup2(null_fd, spec.err_fd) < 0))
      _exit(setup_failed);

    std::vector<int> opened = spec.fds;

    if(spec.refuse_close != -1)
      opened.push_back(spec.refuse_close);

    for(int fd : opened)
    {
      if(dup2(null_fd, fd) < 0)
        _exit(setup_failed);
    }

    for(int i = 0; i < spec.extra_fds; i++)
    {
      if(dup(null_fd) < 0)
        _exit(setup_failed);
    }

#ifdef PLATFORM_IS_LINUX
    if(!install_filter(spec))
      _exit(filter_failed);
#else
    if(spec.block_close_range || spec.block_getdents ||
      (spec.refuse_close != -1))
      _exit(filter_failed);
#endif

    if(ponyint_child_close_fds((uint32_t)spec.err_fd, spec.fd_limit) != 0)
      _exit(close_fds_failed);

    for(int fd = 0; fd < 3; fd++)
    {
      if(fcntl(fd, F_GETFD) == -1)
        _exit(std_fd_closed);
    }

    int flags = fcntl(spec.err_fd, F_GETFD);

    if(flags == -1)
      _exit(err_fd_closed);

    if((flags & FD_CLOEXEC) == 0)
      _exit(err_fd_not_cloexec);

    int top = top_fd();

    for(int fd : opened)
    {
      if(fd >= top)
        top = fd + 1;
    }

    for(int fd = 3; fd < top; fd++)
    {
      if((fd != spec.err_fd) && (fd != spec.refuse_close) &&
        (fcntl(fd, F_GETFD) != -1))
        _exit(fd_left_open);
    }

    _exit(ok);
  }

  int status = 0;

  while(waitpid(pid, &status, 0) < 0)
  {
    if(errno != EINTR)
      return -1;
  }

  return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

// Runs spec. Skips the test if the child couldn't install its seccomp filter
// or raise its soft limit.
#define EXPECT_CHILD_OK(spec) \
  do \
  { \
    int code = run_child(spec); \
    if(code == filter_failed) \
      GTEST_SKIP() << "this host can't install a seccomp filter"; \
    if(code == limit_unavailable) \
      GTEST_SKIP() << "this host's hard descriptor limit is too low"; \
    ASSERT_EQ(ok, code); \
  } while(0)

// Descriptors right next to the error pipe, at 3, and above fd_limit.
TEST(ProcessChildCloseFds, ClosesAllButErrorPipe)
{
  ChildSpec spec;
  spec.fds = {3, 19, 21, 40, 200};
  EXPECT_CHILD_OK(spec);
}

// More open descriptors than the 512-entry proc_pidinfo buffer in
// close_listed_fds (process.c) holds on macOS. fd_limit stays at 64, so if
// the listing gave up early, the loop fallback would leave 64 and up open.
TEST(ProcessChildCloseFds, ClosesManyDescriptors)
{
  ChildSpec spec;
  spec.fds = {3, 19, 21};
  spec.extra_fds = 1100;
  spec.soft_limit = 2048;
  EXPECT_CHILD_OK(spec);
}

// The error pipe isn't open, so the function can't set close-on-exec on it and
// must fail before it closes anything.
TEST(ProcessChildCloseFds, FailsWithoutErrorPipe)
{
  pid_t pid = fork();
  ASSERT_GE(pid, 0);

  if(pid == 0)
  {
    int null_fd = open("/dev/null", O_RDONLY);

    if((null_fd < 0) || (dup2(null_fd, 21) < 0))
      _exit(setup_failed);

    close(1000);

    if(ponyint_child_close_fds(1000, 64) != -1)
      _exit(close_fds_failed);

    _exit((fcntl(21, F_GETFD) != -1) ? ok : closed_too_much);
  }

  int status = 0;
  ASSERT_EQ(pid, waitpid(pid, &status, 0));
  ASSERT_TRUE(WIFEXITED(status));
  ASSERT_EQ(ok, WEXITSTATUS(status));
}

TEST(ProcessChildCloseFds, FdLimitIsTheSoftLimit)
{
  pid_t pid = fork();
  ASSERT_GE(pid, 0);

  if(pid == 0)
  {
    struct rlimit rl;

    if(getrlimit(RLIMIT_NOFILE, &rl) != 0)
      _exit(setup_failed);

    rl.rlim_cur = 100;

    if(setrlimit(RLIMIT_NOFILE, &rl) != 0)
      _exit(setup_failed);

    _exit((ponyint_child_fd_limit() == 100) ? ok : wrong_fd_limit);
  }

  int status = 0;
  ASSERT_EQ(pid, waitpid(pid, &status, 0));
  ASSERT_TRUE(WIFEXITED(status));
  ASSERT_EQ(ok, WEXITSTATUS(status));
}

#ifdef PLATFORM_IS_LINUX
// close_range fails, so the child closes the descriptors that /proc/self/fd
// lists. That listing has no upper bound, so a descriptor above fd_limit is
// closed too.
TEST(ProcessChildCloseFds, ListsProcSelfFdWithoutCloseRange)
{
  ChildSpec spec;
  spec.block_close_range = true;
  spec.fds = {3, 19, 21, 1000};
  spec.soft_limit = 2048;
  EXPECT_CHILD_OK(spec);
}

// As above, with more descriptors than one getdents64 call returns into the
// 2048-byte buffer in close_listed_fds (process.c).
TEST(ProcessChildCloseFds, ListsManyDescriptorsWithoutCloseRange)
{
  ChildSpec spec;
  spec.block_close_range = true;
  spec.fds = {3, 19, 21};
  spec.extra_fds = 1100;
  spec.soft_limit = 2048;
  EXPECT_CHILD_OK(spec);
}

// The /proc/self/fd directory gets descriptor 5, low in the list, and the
// other descriptors are at 1000 and up, so the listing needs more than one
// getdents64 call into the 2048-byte buffer in close_listed_fds (process.c). If the listing closed its own directory, the reads after
// that would fail, and the loop fallback would leave 1000 and up open.
TEST(ProcessChildCloseFds, ListingKeepsItsOwnDirectoryOpen)
{
  ChildSpec spec;
  spec.block_close_range = true;
  spec.err_fd = 3;
  spec.fds = {4};

  for(int fd = 1000; fd < 1200; fd++)
    spec.fds.push_back(fd);

  spec.soft_limit = 2048;
  EXPECT_CHILD_OK(spec);
}

// close() of one listed descriptor fails with EBADF and leaves it open, as
// valgrind does for its own descriptors. The listing must still end.
TEST(ProcessChildCloseFds, ListingEndsWhenCloseFails)
{
  ChildSpec spec;
  spec.block_close_range = true;
  spec.refuse_close = 30;
  spec.fds = {3, 19, 21, 1000};
  spec.soft_limit = 2048;
  EXPECT_CHILD_OK(spec);
}

// close_range and the /proc/self/fd listing both fail, so the child closes
// descriptors one by one below fd_limit.
TEST(ProcessChildCloseFds, LoopsWithoutCloseRangeOrListing)
{
  ChildSpec spec;
  spec.block_close_range = true;
  spec.block_getdents = true;
  spec.fds = {3, 19, 21, 40};
  EXPECT_CHILD_OK(spec);
}
#endif

#endif
