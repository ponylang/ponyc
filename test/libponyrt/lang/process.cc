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

static const int dup_failed = 30;
static const int dup_succeeded = 31;
static const int err_pipe_below_3 = 32;
static const int std_fd_cloexec = 33;
static const int err_pipe_not_cloexec = 34;
static const int wrong_stdin = 35;
static const int wrong_stdout = 36;
static const int wrong_stderr = 37;
static const int wrong_err_pipe = 38;

// Where the child puts the far end of each pipe before it calls
// ponyint_child_dup_std_fds. The numbers must differ and be below 40.
struct DupSpec
{
  int in_far;
  int out_far;
  int err_far;
  int err_pipe;
  // Lower the descriptor limit and fill every free number below it, so a
  // descriptor can't move.
  bool at_limit = false;
  // Close in_far before the call, so dup2 fails.
  bool close_in_far = false;
  bool expect_failure = false;
};

// The near ends of the stdin, stdout, stderr and error pipes.
static const int in_near = 40;
static const int out_near = 41;
static const int err_near = 42;
static const int err_pipe_near = 43;

// Creates a pipe and puts its read end on read_at and its write end on
// write_at. Both ends get close-on-exec, as the process package's pipes do.
// The read end is also non-blocking, so a read in carries can't hang.
static bool place_pipe(int read_at, int write_at)
{
  int fds[2];

  if(pipe(fds) != 0)
    return false;

  // Move both ends out of the way first, so placing one can't close the
  // other.
  int r = fcntl(fds[0], F_DUPFD, 100);
  int w = fcntl(fds[1], F_DUPFD, 100);
  close(fds[0]);
  close(fds[1]);

  if((r < 0) || (w < 0) || (dup2(r, read_at) < 0) || (dup2(w, write_at) < 0))
    return false;

  close(r);
  close(w);

  return (fcntl(read_at, F_SETFD, FD_CLOEXEC) == 0) &&
    (fcntl(write_at, F_SETFD, FD_CLOEXEC) == 0) &&
    (fcntl(read_at, F_SETFL, O_NONBLOCK) == 0);
}

// Returns true if a byte written to from can be read from to.
static bool carries(int from, int to)
{
  char out = 'x';
  char in = 0;

  return (write(from, &out, 1) == 1) && (read(to, &in, 1) == 1) && (in == out);
}

// Forks a child that closes every descriptor, puts the pipes where spec says,
// and calls ponyint_child_dup_std_fds. Afterwards stdin, stdout and stderr
// must carry data to and from their pipes' near ends and have close-on-exec
// clear, and the returned error pipe must be 3 or more, carry data to its near
// end, and have close-on-exec set. Returns the child's exit code, or -1 if it
// didn't exit normally.
static int run_dup_child(const DupSpec& spec)
{
  pid_t pid = fork();

  if(pid < 0)
    return -1;

  if(pid == 0)
  {
    alarm(30);

    for(int fd = 0; fd < top_fd(); fd++)
      close(fd);

    if(!place_pipe(spec.in_far, in_near) ||
      !place_pipe(out_near, spec.out_far) ||
      !place_pipe(err_near, spec.err_far) ||
      !place_pipe(err_pipe_near, spec.err_pipe))
      _exit(setup_failed);

    if(spec.close_in_far)
      close(spec.in_far);

    if(spec.at_limit)
    {
      struct rlimit rl;

      if(getrlimit(RLIMIT_NOFILE, &rl) != 0)
        _exit(setup_failed);

      rl.rlim_cur = 64;

      if(setrlimit(RLIMIT_NOFILE, &rl) != 0)
        _exit(setup_failed);

      while(open("/dev/null", O_RDONLY) >= 0)
        ;
    }

    int err_pipe = ponyint_child_dup_std_fds(spec.in_far, spec.out_far,
      spec.err_far, spec.err_pipe);

    if(spec.expect_failure)
      _exit((err_pipe == -1) ? ok : dup_succeeded);

    if(err_pipe < 0)
      _exit(dup_failed);

    if(err_pipe < 3)
      _exit(err_pipe_below_3);

    for(int fd = 0; fd < 3; fd++)
    {
      if(fcntl(fd, F_GETFD) != 0)
        _exit(std_fd_cloexec);
    }

    if((fcntl(err_pipe, F_GETFD) & FD_CLOEXEC) == 0)
      _exit(err_pipe_not_cloexec);

    if(!carries(in_near, 0))
      _exit(wrong_stdin);

    if(!carries(1, out_near))
      _exit(wrong_stdout);

    if(!carries(2, err_near))
      _exit(wrong_stderr);

    if(!carries(err_pipe, err_pipe_near))
      _exit(wrong_err_pipe);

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

// A program that closed its own stdin gives the child a stdin far end that is
// already on 0, with close-on-exec set.
TEST(ProcessChildDupStdFds, StdinFarEndOnZero)
{
  DupSpec spec{0, 10, 11, 12};
  ASSERT_EQ(ok, run_dup_child(spec));
}

TEST(ProcessChildDupStdFds, AllFarEndsOnTheirOwnNumbers)
{
  DupSpec spec{0, 1, 2, 12};
  ASSERT_EQ(ok, run_dup_child(spec));
}

// The stderr far end is on 0, which the dup2 for stdin overwrites before the
// stderr far end is copied.
TEST(ProcessChildDupStdFds, FarEndsReversed)
{
  DupSpec spec{2, 1, 0, 12};
  ASSERT_EQ(ok, run_dup_child(spec));
}

TEST(ProcessChildDupStdFds, ErrorPipeOnZero)
{
  DupSpec spec{10, 11, 12, 0};
  ASSERT_EQ(ok, run_dup_child(spec));
}

TEST(ProcessChildDupStdFds, ErrorPipeOnOne)
{
  DupSpec spec{10, 11, 12, 1};
  ASSERT_EQ(ok, run_dup_child(spec));
}

TEST(ProcessChildDupStdFds, ErrorPipeOnTwo)
{
  DupSpec spec{10, 11, 12, 2};
  ASSERT_EQ(ok, run_dup_child(spec));
}

TEST(ProcessChildDupStdFds, NothingBelowThree)
{
  DupSpec spec{10, 11, 12, 13};
  ASSERT_EQ(ok, run_dup_child(spec));
}

// No descriptor has to move, so a full descriptor table doesn't matter.
TEST(ProcessChildDupStdFds, StdinFarEndOnZeroAtTheLimit)
{
  DupSpec spec{0, 10, 11, 12};
  spec.at_limit = true;
  ASSERT_EQ(ok, run_dup_child(spec));
}

// The stdin far end sits on stdout's number. After stdin is copied to 0 it
// must not move, so a full descriptor table doesn't matter here either.
TEST(ProcessChildDupStdFds, StdinFarEndOnOneAtTheLimit)
{
  DupSpec spec{1, 10, 11, 12};
  spec.at_limit = true;
  ASSERT_EQ(ok, run_dup_child(spec));
}

// The error pipe has to move off 1, and no number from 3 up is free.
TEST(ProcessChildDupStdFds, FailsWhenAMoveFindsNoFreeNumber)
{
  DupSpec spec{10, 11, 12, 1};
  spec.at_limit = true;
  spec.expect_failure = true;
  ASSERT_EQ(ok, run_dup_child(spec));
}

TEST(ProcessChildDupStdFds, FailsWhenAFarEndIsntOpen)
{
  DupSpec spec{20, 10, 11, 12};
  spec.close_in_far = true;
  spec.expect_failure = true;
  ASSERT_EQ(ok, run_dup_child(spec));
}

TEST(ProcessChildDupStdFds, FailsWhenAFarEndOnItsOwnNumberIsntOpen)
{
  DupSpec spec{0, 10, 11, 12};
  spec.close_in_far = true;
  spec.expect_failure = true;
  ASSERT_EQ(ok, run_dup_child(spec));
}

#endif

#ifdef PLATFORM_IS_WINDOWS

#include <lang/process.h>

#include <io.h>

namespace
{
  bool inheritable(uint32_t fd)
  {
    HANDLE handle = (HANDLE)_get_osfhandle(fd);
    EXPECT_NE(INVALID_HANDLE_VALUE, handle);
    DWORD flags = 0;
    EXPECT_TRUE(GetHandleInformation(handle, &flags));
    return (flags & HANDLE_FLAG_INHERIT) != 0;
  }

  // The pipes StartProcess makes for a child's stdin, stdout and stderr.
  struct ChildPipes
  {
    uint32_t near_fd[3];
    uint32_t far_fd[3];

    ChildPipes()
    {
      EXPECT_TRUE(ponyint_win_pipe_create(&near_fd[0], &far_fd[0], true));
      EXPECT_TRUE(ponyint_win_pipe_create(&near_fd[1], &far_fd[1], false));
      EXPECT_TRUE(ponyint_win_pipe_create(&near_fd[2], &far_fd[2], false));
    }

    ~ChildPipes()
    {
      for(int i = 0; i < 3; i++)
      {
        _close(near_fd[i]);
        _close(far_fd[i]);
      }
    }

    // Starts `cmd.exe /c exit 0` on the far ends and returns whether it
    // started.
    bool start_child()
    {
      char app[] = "C:\\Windows\\System32\\cmd.exe";
      char cmdline[] = "cmd.exe /c exit 0";
      uint32_t error_code = 0;
      char* error_message = nullptr;
      size_t process = ponyint_win_process_create(app, cmdline, nullptr,
        nullptr, far_fd[0], far_fd[1], far_fd[2], &error_code,
        &error_message);

      if(process == 0)
        return false;

      WaitForSingleObject((HANDLE)process, INFINITE);
      CloseHandle((HANDLE)process);
      return true;
    }
  };
}

TEST(ProcessWindowsCreate, PipeEndsStartNotInheritable)
{
  ChildPipes pipes;

  for(int i = 0; i < 3; i++)
  {
    EXPECT_FALSE(inheritable(pipes.near_fd[i])) << i;
    EXPECT_FALSE(inheritable(pipes.far_fd[i])) << i;
  }
}

// The child gets the far ends through its handle list, which takes only
// inheritable handles. Afterwards no other child can get them.
TEST(ProcessWindowsCreate, LeavesTheChildsHandlesNotInheritable)
{
  ChildPipes pipes;
  ASSERT_TRUE(pipes.start_child());

  for(int i = 0; i < 3; i++)
    EXPECT_FALSE(inheritable(pipes.far_fd[i])) << i;
}

TEST(ProcessWindowsCreate, KeepsAnInheritableHandleInheritable)
{
  ChildPipes pipes;
  ASSERT_TRUE(SetHandleInformation((HANDLE)_get_osfhandle(pipes.far_fd[1]),
    HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT));
  ASSERT_TRUE(pipes.start_child());

  EXPECT_FALSE(inheritable(pipes.far_fd[0]));
  EXPECT_TRUE(inheritable(pipes.far_fd[1]));
  EXPECT_FALSE(inheritable(pipes.far_fd[2]));
}

#endif
