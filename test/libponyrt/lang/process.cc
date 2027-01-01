#include <platform.h>
#include <gtest/gtest.h>

#ifdef PLATFORM_IS_POSIX_BASED

#include <asio/asio.h>
#include <lang/process.h>
#include <lang/socket.h>

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

#include <atomic>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#ifdef PLATFORM_IS_LINUX
#if !defined(__GLIBC__)
#include <aio.h>
#endif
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
static const int reaped_the_wrong_process = 20;
static const int lost_the_new_childs_status = 21;
static const int no_namespace = 22;
static const int no_proc_mount = 23;
static const int no_last_pid = 24;
static const int no_pidfd_waitid = 25;
static const int no_ptrace = 26;
static const int wrong_status = 27;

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

namespace
{
  // Exit codes for the ponyint_child_fork children.
  const int fork_ok = 0;
  const int fork_query_failed = 40;
  const int fork_wrong_state = 41;
  const int fork_handler_ran = 42;

  // Puts a signal's disposition back when the test ends, even when an
  // assertion ends it early.
  class DispositionGuard
  {
  public:
    explicit DispositionGuard(int sig) : sig_(sig)
    {
      saved_ = (sigaction(sig, NULL, &old_) == 0);
    }

    DispositionGuard(const DispositionGuard&) = delete;
    DispositionGuard& operator=(const DispositionGuard&) = delete;

    ~DispositionGuard()
    {
      if(saved_)
        sigaction(sig_, &old_, NULL);
    }

    bool saved() const { return saved_; }

  private:
    int sig_;
    bool saved_;
    struct sigaction old_;
  };

  // Puts the thread's signal mask back when the test ends.
  class MaskGuard
  {
  public:
    MaskGuard()
    {
      pthread_sigmask(SIG_SETMASK, NULL, &old_);
    }

    ~MaskGuard()
    {
      pthread_sigmask(SIG_SETMASK, &old_, NULL);
    }

  private:
    sigset_t old_;
  };

  int wait_child(pid_t pid)
  {
    int status = 0;
    EXPECT_EQ(pid, waitpid(pid, &status, 0));
    EXPECT_TRUE(WIFEXITED(status));
    return WEXITSTATUS(status);
  }

  // Waits up to ten seconds for the child. Returns false if waitpid fails or
  // the time runs out; on a timeout it kills the child first.
  bool wait_child_status(pid_t pid, int* status)
  {
    for(int i = 0; i < 10000; i++)
    {
      pid_t r = waitpid(pid, status, WNOHANG);

      if(r == pid)
        return true;

      if(r < 0)
        return false;

      usleep(1000);
    }

    kill(pid, SIGKILL);
    waitpid(pid, status, 0);
    return false;
  }

  void handle_signal(int sig)
  {
    (void)sig;
  }

  void handle_signal_info(int sig, siginfo_t* info, void* context)
  {
    (void)sig;
    (void)info;
    (void)context;
  }

  void exit_from_handler(int sig)
  {
    (void)sig;
    _exit(fork_handler_ran);
  }

  bool is_ignored(int sig)
  {
    struct sigaction current;
    return (sigaction(sig, NULL, &current) == 0) &&
      ((current.sa_flags & SA_SIGINFO) == 0) && (current.sa_handler == SIG_IGN);
  }

  bool is_default(int sig)
  {
    struct sigaction current;
    return (sigaction(sig, NULL, &current) == 0) &&
      ((current.sa_flags & SA_SIGINFO) == 0) && (current.sa_handler == SIG_DFL);
  }

  bool set_disposition(int sig, void (*handler)(int), int flags)
  {
    struct sigaction action;
    memset(&action, 0, sizeof(action));
    action.sa_handler = handler;
    action.sa_flags = flags;
    sigemptyset(&action.sa_mask);
    return sigaction(sig, &action, NULL) == 0;
  }

  int child_sigpipe(void (*expected)(int))
  {
    pid_t pid = ponyint_child_fork();
    EXPECT_GE(pid, 0);

    if(pid < 0)
      return -1;

    if(pid == 0)
    {
      bool right = (expected == SIG_IGN) ?
        is_ignored(SIGPIPE) : is_default(SIGPIPE);
      _exit(right ? fork_ok : fork_wrong_state);
    }

    return wait_child(pid);
  }
}

// The child gets the parent's signal mask back, and the parent keeps it.
TEST(ProcessChildFork, KeepsTheSignalMask)
{
  MaskGuard mask_guard;
  sigset_t block;
  sigemptyset(&block);
  sigaddset(&block, SIGUSR2);
  ASSERT_EQ(0, pthread_sigmask(SIG_BLOCK, &block, NULL));
  sigset_t unblock;
  sigemptyset(&unblock);
  sigaddset(&unblock, SIGUSR1);
  ASSERT_EQ(0, pthread_sigmask(SIG_UNBLOCK, &unblock, NULL));

  pid_t pid = ponyint_child_fork();
  ASSERT_GE(pid, 0);

  if(pid == 0)
  {
    sigset_t mask;

    if(pthread_sigmask(SIG_SETMASK, NULL, &mask) != 0)
      _exit(fork_query_failed);

    // SIGUSR2 was blocked before the fork; SIGUSR1 wasn't, and would be if
    // the child kept every signal blocked.
    bool right = (sigismember(&mask, SIGUSR2) == 1) &&
      (sigismember(&mask, SIGUSR1) == 0);
    _exit(right ? fork_ok : fork_wrong_state);
  }

  sigset_t after;
  ASSERT_EQ(0, pthread_sigmask(SIG_SETMASK, NULL, &after));
  EXPECT_EQ(1, sigismember(&after, SIGUSR2));
  EXPECT_EQ(0, sigismember(&after, SIGUSR1));
  EXPECT_EQ(fork_ok, wait_child(pid));
}

// A handler the parent installed doesn't run in the child: the child's
// disposition is SIG_DFL.
TEST(ProcessChildFork, ResetsHandlersToDefault)
{
  DispositionGuard guard(SIGUSR1);
  ASSERT_TRUE(guard.saved());
  ASSERT_TRUE(set_disposition(SIGUSR1, handle_signal, 0));

  pid_t pid = ponyint_child_fork();
  ASSERT_GE(pid, 0);

  if(pid == 0)
    _exit(is_default(SIGUSR1) ? fork_ok : fork_wrong_state);

  EXPECT_EQ(fork_ok, wait_child(pid));
}

// The same holds for a handler installed with SA_SIGINFO.
TEST(ProcessChildFork, ResetsSiginfoHandlersToDefault)
{
  DispositionGuard guard(SIGUSR1);
  ASSERT_TRUE(guard.saved());
  struct sigaction action;
  memset(&action, 0, sizeof(action));
  action.sa_sigaction = handle_signal_info;
  action.sa_flags = SA_SIGINFO;
  sigemptyset(&action.sa_mask);
  ASSERT_EQ(0, sigaction(SIGUSR1, &action, NULL));

  pid_t pid = ponyint_child_fork();
  ASSERT_GE(pid, 0);

  if(pid == 0)
    _exit(is_default(SIGUSR1) ? fork_ok : fork_wrong_state);

  EXPECT_EQ(fork_ok, wait_child(pid));
}

// Every signal number that takes a handler gets SIG_DFL in the child, up to
// the highest signal number the platform has.
TEST(ProcessChildFork, ResetsEverySignalThatTakesAHandler)
{
  // SIGPIPE gets a handler here, so the runtime's SIGPIPE reset leaves it
  // alone. Set the state ponyint_os_sockets_init saves anyway, so the test
  // doesn't depend on what other tests left there.
  DispositionGuard sigpipe_guard(SIGPIPE);
  ASSERT_TRUE(sigpipe_guard.saved());
  ASSERT_TRUE(set_disposition(SIGPIPE, SIG_DFL, 0));
  ASSERT_TRUE(ponyint_os_sockets_init());

  std::vector<std::unique_ptr<DispositionGuard>> guards;
  std::vector<int> handled;

  for(int sig = 1; sig <= 128; sig++)
  {
    if((sig == SIGKILL) || (sig == SIGSTOP))
      continue;

    struct sigaction old;

    if(sigaction(sig, NULL, &old) != 0)
      continue;

    guards.emplace_back(new DispositionGuard(sig));

    // SA_RESTART keeps waitpid from failing with EINTR when SIGCHLD arrives.
    if(set_disposition(sig, handle_signal, SA_RESTART))
      handled.push_back(sig);
  }

  pid_t pid = ponyint_child_fork();

  if(pid == 0)
  {
    // The exit code names the first signal left with a handler.
    for(int sig : handled)
    {
      if(!is_default(sig))
        _exit(sig);
    }

    _exit(fork_ok);
  }

  ASSERT_GE(pid, 0);
  // Every platform has more than 20 signals that take a handler.
  EXPECT_LT(20u, handled.size());
  EXPECT_EQ(fork_ok, wait_child(pid));
}

// An ignore set with SA_SIGINFO in the flags stays an ignore in the child.
TEST(ProcessChildFork, KeepsAnIgnoreSetWithSiginfo)
{
  DispositionGuard guard(SIGUSR1);
  ASSERT_TRUE(guard.saved());
  struct sigaction action;
  memset(&action, 0, sizeof(action));
  action.sa_handler = SIG_IGN;
  action.sa_flags = SA_SIGINFO;
  sigemptyset(&action.sa_mask);
  ASSERT_EQ(0, sigaction(SIGUSR1, &action, NULL));

  pid_t pid = ponyint_child_fork();
  ASSERT_GE(pid, 0);

  if(pid == 0)
  {
    struct sigaction current;

    if(sigaction(SIGUSR1, NULL, &current) != 0)
      _exit(fork_query_failed);

    _exit((current.sa_handler == SIG_IGN) ? fork_ok : fork_wrong_state);
  }

  EXPECT_EQ(fork_ok, wait_child(pid));
}

// A signal sent to the child right after the fork, while ponyint_child_fork
// may still be resetting dispositions, never runs the parent's handler: it is
// either blocked until the reset is done or arrives after it. The child dies
// from the signal every time.
TEST(ProcessChildFork, ASignalDuringTheResetTakesTheDefault)
{
  MaskGuard mask_guard;
  sigset_t unblock;
  sigemptyset(&unblock);
  sigaddset(&unblock, SIGUSR1);
  ASSERT_EQ(0, pthread_sigmask(SIG_UNBLOCK, &unblock, NULL));
  DispositionGuard guard(SIGUSR1);
  ASSERT_TRUE(guard.saved());
  ASSERT_TRUE(set_disposition(SIGUSR1, exit_from_handler, 0));

  for(int i = 0; i < 500; i++)
  {
    pid_t pid = ponyint_child_fork();
    ASSERT_GE(pid, 0);

    if(pid == 0)
    {
      for(;;)
        pause();
    }

    ASSERT_EQ(0, kill(pid, SIGUSR1));
    int status = 0;
    ASSERT_TRUE(wait_child_status(pid, &status))
      << "iteration " << i << ": the child didn't end";
    ASSERT_TRUE(WIFSIGNALED(status) && (WTERMSIG(status) == SIGUSR1))
      << "iteration " << i << ": child exited with "
      << (WIFEXITED(status) ? WEXITSTATUS(status) : -1);
  }
}

// A SIGPIPE disposition other than an ignore, set by the program after the
// runtime ignored SIGPIPE, stays in the child.
TEST(ProcessChildFork, KeepsASigpipeDefaultTheProgramSet)
{
  DispositionGuard guard(SIGPIPE);
  ASSERT_TRUE(guard.saved());

  ASSERT_TRUE(set_disposition(SIGPIPE, SIG_IGN, 0));
  ASSERT_TRUE(ponyint_os_sockets_init());
  ASSERT_TRUE(set_disposition(SIGPIPE, SIG_DFL, 0));
  EXPECT_EQ(fork_ok, child_sigpipe(SIG_DFL));
}

// An ignore with SA_SIGINFO in the flags isn't the runtime's plain ignore, so
// it stays in the child.
TEST(ProcessChildFork, KeepsASigpipeIgnoreSetWithSiginfo)
{
  DispositionGuard guard(SIGPIPE);
  ASSERT_TRUE(guard.saved());

  ASSERT_TRUE(set_disposition(SIGPIPE, SIG_DFL, 0));
  ASSERT_TRUE(ponyint_os_sockets_init());
  ASSERT_TRUE(set_disposition(SIGPIPE, SIG_IGN, SA_SIGINFO));

  struct sigaction set;
  ASSERT_EQ(0, sigaction(SIGPIPE, NULL, &set));

  if((set.sa_flags & SA_SIGINFO) == 0)
    GTEST_SKIP() << "this platform doesn't keep SA_SIGINFO on an ignore";

  pid_t pid = ponyint_child_fork();
  ASSERT_GE(pid, 0);

  if(pid == 0)
  {
    struct sigaction current;

    if(sigaction(SIGPIPE, NULL, &current) != 0)
      _exit(fork_query_failed);

    _exit((current.sa_handler == SIG_IGN) ? fork_ok : fork_wrong_state);
  }

  EXPECT_EQ(fork_ok, wait_child(pid));
}

// The child gets SIGPIPE's disposition from before the runtime ignored it,
// whichever it was.
TEST(ProcessChildFork, RestoresSigpipeFromBeforeTheRuntime)
{
  DispositionGuard guard(SIGPIPE);
  ASSERT_TRUE(guard.saved());

  ASSERT_TRUE(set_disposition(SIGPIPE, SIG_IGN, 0));
  ASSERT_TRUE(ponyint_os_sockets_init());
  EXPECT_EQ(fork_ok, child_sigpipe(SIG_IGN));

  ASSERT_TRUE(set_disposition(SIGPIPE, SIG_DFL, 0));
  ASSERT_TRUE(ponyint_os_sockets_init());
  EXPECT_EQ(fork_ok, child_sigpipe(SIG_DFL));
}

#ifdef PLATFORM_IS_LINUX
#include <poll.h>
#include <sched.h>
#include <sys/mount.h>
#include <sys/ptrace.h>

namespace
{
  // The kernel's idtype for waitid on a pidfd.
  const idtype_t p_pidfd = (idtype_t)3;

  pid_t fork_child(int (*body)())
  {
    pid_t pid = fork();

    if(pid == 0)
      _exit(body());

    return pid;
  }

  int exit_seven()
  {
    return 7;
  }

  int wait_for_a_signal()
  {
    pause();
    return 0;
  }

  int stop_under_ptrace()
  {
    if(ptrace(PTRACE_TRACEME, 0, NULL, NULL) != 0)
      return no_ptrace;

    raise(SIGSTOP);
    return 0;
  }

  // Calls ponyint_pidfd_wait until it returns nonzero. Returns 0 if the child
  // never changes state.
  int32_t reap(int32_t pidfd, pid_t pid, int32_t* wstatus)
  {
    for(int i = 0; i < 10000; i++)
    {
      int32_t r = ponyint_pidfd_wait(pidfd, pid, wstatus);

      if(r != 0)
        return r;

      usleep(1000);
    }

    return 0;
  }

  // For a test that stops early.
  void kill_and_reap(pid_t pid)
  {
    int status;
    kill(pid, SIGKILL);
    waitpid(pid, &status, 0);
  }

  // The errno from waitid on pidfd, or 0 if it succeeds. Doesn't reap.
  int pidfd_waitid_errno(int32_t pidfd)
  {
    siginfo_t info;
    memset(&info, 0, sizeof(info));

    if(waitid(p_pidfd, (id_t)pidfd, &info, WEXITED | WNOHANG | WNOWAIT) == 0)
      return 0;

    return errno;
  }

  // False if ponyint_pidfd_wait falls back to waitpid for this pidfd: on a
  // kernel before 5.4, or under a seccomp profile that rejects the call.
  bool waitid_takes_a_pidfd(int32_t pidfd)
  {
    int err = pidfd_waitid_errno(pidfd);
    return (err != EINVAL) && (err != EPERM) && (err != ENOSYS);
  }

  bool write_file(const char* path, const char* text)
  {
    int fd = open(path, O_WRONLY);

    if(fd == -1)
      return false;

    ssize_t len = (ssize_t)strlen(text);
    bool ok = write(fd, text, (size_t)len) == len;
    close(fd);
    return ok;
  }

  // Makes the next pid the kernel gives out in this pid namespace last + 1.
  bool set_last_pid(pid_t last)
  {
    char text[32];
    snprintf(text, sizeof(text), "%d", (int)last);
    return write_file("/proc/sys/kernel/ns_last_pid", text);
  }

  // Child A exits and a reap by pid collects it. B is another child that
  // exits, possibly with A's old pid. A reap through A's pidfd, given B's pid,
  // must fail with ECHILD and leave B's status for B's own reap.
  int reap_through_a_reaped_childs_pidfd(int32_t a_fd, pid_t b)
  {
    int status;
    siginfo_t info;
    memset(&info, 0, sizeof(info));

    if(waitid(P_PID, (id_t)b, &info, WEXITED | WNOWAIT) != 0)
      return setup_failed;

    int32_t wstatus = 0;

    if(ponyint_pidfd_wait(a_fd, b, &wstatus) != -1 || errno != ECHILD)
      return reaped_the_wrong_process;

    if(waitpid(b, &status, WNOHANG) != b || !WIFEXITED(status) ||
      WEXITSTATUS(status) != 7)
      return lost_the_new_childs_status;

    return ok;
  }

  // Runs as pid 1 of a new pid namespace with its own /proc. Child A exits and
  // a reap by pid collects it, which frees A's pid. Child B then takes that
  // pid and exits.
  int reuse_a_reaped_pid()
  {
    if(mount(NULL, "/", NULL, MS_REC | MS_PRIVATE, NULL) != 0 ||
      mount("proc", "/proc", "proc", 0, NULL) != 0)
      return no_proc_mount;

    if(!set_last_pid(99))
      return no_last_pid;

    pid_t a = fork_child(exit_seven);
    int32_t a_fd = ponyint_pidfd_open(a);

    if(a != 100 || a_fd < 0)
      return setup_failed;

    if(!waitid_takes_a_pidfd(a_fd))
      return no_pidfd_waitid;

    int status;

    if(waitpid(a, &status, 0) != a || !set_last_pid(99))
      return setup_failed;

    pid_t b = fork_child(exit_seven);

    if(b != a)
      return setup_failed;

    return reap_through_a_reaped_childs_pidfd(a_fd, b);
  }

  // Runs body as pid 1 of a new user and pid namespace and returns its exit
  // code.
  int in_new_pid_namespace(int (*body)())
  {
    pid_t outer = fork();

    if(outer == 0)
    {
      char map[32];
      uid_t uid = getuid();
      gid_t gid = getgid();

      if(unshare(CLONE_NEWUSER | CLONE_NEWNS | CLONE_NEWPID) != 0)
        _exit(no_namespace);

      snprintf(map, sizeof(map), "0 %d 1", (int)uid);

      if(!write_file("/proc/self/setgroups", "deny") ||
        !write_file("/proc/self/uid_map", map))
        _exit(no_namespace);

      snprintf(map, sizeof(map), "0 %d 1", (int)gid);

      if(!write_file("/proc/self/gid_map", map))
        _exit(no_namespace);

      pid_t init = fork_child(body);
      int status;

      if(init == -1 || waitpid(init, &status, 0) != init || !WIFEXITED(status))
        _exit(setup_failed);

      _exit(WEXITSTATUS(status));
    }

    int status;

    if(outer == -1 || waitpid(outer, &status, 0) != outer || !WIFEXITED(status))
      return setup_failed;

    return WEXITSTATUS(status);
  }

  // Makes waitid with the pidfd idtype fail with err in this process, as a
  // kernel before 5.4 or a seccomp profile does. Returns false if the filter
  // can't be installed.
  bool reject_pidfd_waitid(int err)
  {
#if !defined(__NR_waitid) || (__BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__)
    (void)err;
    return false;
#else
    struct sock_filter filter[] =
    {
      BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, nr)),
      BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_waitid, 0, 3),
      BPF_STMT(BPF_LD | BPF_W | BPF_ABS,
        offsetof(struct seccomp_data, args[0])),
      BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (__u32)p_pidfd, 0, 1),
      BPF_STMT(BPF_RET | BPF_K,
        SECCOMP_RET_ERRNO | ((__u32)err & SECCOMP_RET_DATA)),
      BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
    };

    struct sock_fprog prog;
    prog.len = (unsigned short)(sizeof(filter) / sizeof(filter[0]));
    prog.filter = filter;

    if(prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0)
      return false;

    return prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &prog) == 0;
#endif
  }

  // With waitid rejecting the pidfd idtype with err, the reap still collects a
  // child.
  int reap_without_pidfd_waitid(int err)
  {
    if(!reject_pidfd_waitid(err))
      return filter_failed;

    pid_t pid = fork_child(exit_seven);
    int32_t pidfd = ponyint_pidfd_open(pid);

    if(pid < 0 || pidfd < 0 || pidfd_waitid_errno(pidfd) != err)
      return setup_failed;

    int32_t wstatus = 0;

    if(reap(pidfd, pid, &wstatus) != pid || !WIFEXITED(wstatus) ||
      WEXITSTATUS(wstatus) != 7)
      return wrong_status;

    return ok;
  }
}

TEST(ProcessPidfdWait, ReapsAnExitStatus)
{
  pid_t pid = fork_child(exit_seven);
  ASSERT_GT(pid, 0);
  int32_t pidfd = ponyint_pidfd_open(pid);

  if(pidfd < 0)
  {
    kill_and_reap(pid);
    FAIL() << "pidfd_open failed: " << strerror(errno);
  }

  int32_t wstatus = 0;
  EXPECT_EQ(pid, reap(pidfd, pid, &wstatus));
  EXPECT_TRUE(WIFEXITED(wstatus));
  EXPECT_EQ(7, WEXITSTATUS(wstatus));
  close(pidfd);
}

TEST(ProcessPidfdWait, ReapsATerminatingSignal)
{
  pid_t pid = fork_child(wait_for_a_signal);
  ASSERT_GT(pid, 0);
  int32_t pidfd = ponyint_pidfd_open(pid);

  if(pidfd < 0)
  {
    kill_and_reap(pid);
    FAIL() << "pidfd_open failed: " << strerror(errno);
  }

  int32_t wstatus = 0;
  EXPECT_EQ(0, ponyint_pidfd_wait(pidfd, pid, &wstatus));
  kill(pid, SIGKILL);
  EXPECT_EQ(pid, reap(pidfd, pid, &wstatus));
  EXPECT_TRUE(WIFSIGNALED(wstatus));
  EXPECT_EQ(SIGKILL, WTERMSIG(wstatus));
  close(pidfd);
}

// A stop of a traced child reports as a stop, not an error.
TEST(ProcessPidfdWait, ReportsAStopOfATracedChild)
{
  pid_t pid = fork_child(stop_under_ptrace);
  ASSERT_GT(pid, 0);
  int32_t pidfd = ponyint_pidfd_open(pid);

  if(pidfd < 0)
  {
    kill_and_reap(pid);
    FAIL() << "pidfd_open failed: " << strerror(errno);
  }

  int32_t wstatus = 0;
  int32_t r = reap(pidfd, pid, &wstatus);

  if(r == pid && WIFEXITED(wstatus) && WEXITSTATUS(wstatus) == no_ptrace)
  {
    close(pidfd);
    GTEST_SKIP() << "this host doesn't allow ptrace";
  }

  EXPECT_EQ(pid, r);
  EXPECT_TRUE(WIFSTOPPED(wstatus));
  EXPECT_EQ(SIGSTOP, WSTOPSIG(wstatus));
  kill_and_reap(pid);
  close(pidfd);
}

// A reap through a reaped child's pidfd leaves another child alone.
TEST(ProcessPidfdWait, LeavesAnotherChildAlone)
{
  pid_t a = fork_child(exit_seven);
  ASSERT_GT(a, 0);
  int32_t a_fd = ponyint_pidfd_open(a);
  int status;

  if(a_fd < 0)
  {
    kill_and_reap(a);
    FAIL() << "pidfd_open failed: " << strerror(errno);
  }

  if(!waitid_takes_a_pidfd(a_fd))
  {
    kill_and_reap(a);
    close(a_fd);
    GTEST_SKIP() << "this kernel's waitid doesn't take a pidfd";
  }

  ASSERT_EQ(a, waitpid(a, &status, 0));
  pid_t b = fork_child(exit_seven);
  ASSERT_GT(b, 0);
  EXPECT_EQ(ok, reap_through_a_reaped_childs_pidfd(a_fd, b));
  close(a_fd);
}

TEST(ProcessPidfdWait, LeavesAProcessThatTookTheChildsPid)
{
  int code = in_new_pid_namespace(reuse_a_reaped_pid);

  switch(code)
  {
    case no_namespace:
      GTEST_SKIP() << "this host doesn't allow a new user and pid namespace";
    case no_proc_mount:
      GTEST_SKIP() << "this host doesn't allow a new /proc mount";
    case no_last_pid:
      GTEST_SKIP() << "this host doesn't allow setting the next pid";
    case no_pidfd_waitid:
      GTEST_SKIP() << "this kernel's waitid doesn't take a pidfd";
    case ok:
      break;
    case reaped_the_wrong_process:
      FAIL() << "the reap through the pidfd collected the wrong process";
    case lost_the_new_childs_status:
      FAIL() << "the other child's status was gone";
    default:
      FAIL() << "unexpected result " << code;
  }
}

TEST(ProcessPidfdWait, ReapsByPidWhenWaitidRejectsAPidfd)
{
  for(int err : {EINVAL, EPERM, ENOSYS})
  {
    pid_t pid = fork();

    if(pid == 0)
      _exit(reap_without_pidfd_waitid(err));

    int status;
    ASSERT_EQ(pid, waitpid(pid, &status, 0));
    ASSERT_TRUE(WIFEXITED(status));
    int code = WEXITSTATUS(status);

    if(code == filter_failed)
      GTEST_SKIP() << "this host can't install a seccomp filter";

    EXPECT_EQ(ok, code) << strerror(err);
  }
}

TEST(ProcessPidfdWait, RejectsANegativePidfd)
{
  int32_t wstatus = 0;
  int32_t r = ponyint_pidfd_wait(-1, getpid(), &wstatus);
  int err = errno;
  EXPECT_EQ(-1, r);
  EXPECT_EQ(EBADF, err);
}

namespace
{
  const int wrong_pidfd = 50;
  const int pidfd_not_cloexec = 51;
  const int child_inherited_pidfd = 52;
  const int child_ran = 53;
  const int child_not_reaped = 54;
  const int child_was_killed = 55;
  const int wrong_errno = 56;
  const int wrong_mask = 57;
  const int pidfd_not_ready = 58;

  bool write_all(int fd, const void* data, size_t len)
  {
    const char* p = (const char*)data;

    while(len > 0)
    {
      ssize_t n = write(fd, p, len);

      if(n < 0)
      {
        if(errno == EINTR)
          continue;

        return false;
      }

      p += n;
      len -= (size_t)n;
    }

    return true;
  }

  bool read_all(int fd, void* data, size_t len)
  {
    char* p = (char*)data;

    while(len > 0)
    {
      ssize_t n = read(fd, p, len);

      if(n < 0)
      {
        if(errno == EINTR)
          continue;

        return false;
      }

      if(n == 0)
        return false;

      p += n;
      len -= (size_t)n;
    }

    return true;
  }

  bool set_test_mask()
  {
    sigset_t block;
    sigemptyset(&block);
    sigaddset(&block, SIGUSR2);

    if(pthread_sigmask(SIG_BLOCK, &block, NULL) != 0)
      return false;

    sigset_t unblock;
    sigemptyset(&unblock);
    sigaddset(&unblock, SIGUSR1);
    return pthread_sigmask(SIG_UNBLOCK, &unblock, NULL) == 0;
  }

  bool has_test_mask()
  {
    sigset_t mask;

    if(pthread_sigmask(SIG_SETMASK, NULL, &mask) != 0)
      return false;

    return (sigismember(&mask, SIGUSR2) == 1) &&
      (sigismember(&mask, SIGUSR1) == 0);
  }

  bool install_seccomp_prog(struct sock_filter* filter, size_t count)
  {
    struct sock_fprog prog;
    prog.len = (unsigned short)count;
    prog.filter = filter;

    if(prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0)
      return false;

    return prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &prog) == 0;
  }

  bool reject_syscall(int nr, int err)
  {
#if __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
    (void)nr;
    (void)err;
    return false;
#else
    struct sock_filter filter[] =
    {
      BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, nr)),
      BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (__u32)nr, 0, 1),
      BPF_STMT(BPF_RET | BPF_K,
        SECCOMP_RET_ERRNO | ((__u32)err & SECCOMP_RET_DATA)),
      BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
    };
    return install_seccomp_prog(filter, sizeof(filter) / sizeof(filter[0]));
#endif
  }

  // Rejects clone3 with err except when args[0] matches probe_addr. Coupled
  // with ponyint_clone3_supported() in src/libponyrt/lang/process.c: both must
  // use (uintptr_t)-1, or this filter rejects the probe with err instead of
  // letting it reach the kernel for EFAULT.
  bool reject_clone3_valid_args(int err)
  {
#if !defined(__NR_clone3) || (__BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__)
    (void)err;
    return false;
#else
    const uint64_t probe_addr = (uint64_t)(uintptr_t)-1;
    const __u32 probe_lo = (__u32)(probe_addr & 0xffffffffULL);
    const __u32 probe_hi = (__u32)(probe_addr >> 32);
    const __u32 ret_err = SECCOMP_RET_ERRNO | ((__u32)err & SECCOMP_RET_DATA);
    struct sock_filter filter[] =
    {
      BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, nr)),
      BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_clone3, 0, 5),
      BPF_STMT(BPF_LD | BPF_W | BPF_ABS,
        offsetof(struct seccomp_data, args[0])),
      BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, probe_lo, 0, 2),
      BPF_STMT(BPF_LD | BPF_W | BPF_ABS,
        offsetof(struct seccomp_data, args[0]) + 4),
      BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, probe_hi, 1, 0),
      BPF_STMT(BPF_RET | BPF_K, ret_err),
      BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
    };
    return install_seccomp_prog(filter, sizeof(filter) / sizeof(filter[0]));
#endif
  }

  bool reject_clone3_and_fork_syscalls()
  {
#if (!defined(__NR_clone) && !defined(__NR_fork)) || \
    (__BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__)
    return false;
#else
    const __u32 ret_eagain = SECCOMP_RET_ERRNO | (EAGAIN & SECCOMP_RET_DATA);
    std::vector<struct sock_filter> filter;
    filter.push_back(
      BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, nr)));
#ifdef __NR_clone3
    const __u32 ret_enosys = SECCOMP_RET_ERRNO | (ENOSYS & SECCOMP_RET_DATA);
    filter.push_back(
      BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_clone3, 0, 1));
    filter.push_back(BPF_STMT(BPF_RET | BPF_K, ret_enosys));
#endif
#ifdef __NR_clone
    filter.push_back(
      BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_clone, 0, 1));
    filter.push_back(BPF_STMT(BPF_RET | BPF_K, ret_eagain));
#endif
#ifdef __NR_fork
    filter.push_back(
      BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_fork, 0, 1));
    filter.push_back(BPF_STMT(BPF_RET | BPF_K, ret_eagain));
#endif
    filter.push_back(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW));
    return install_seccomp_prog(filter.data(), filter.size());
#endif
  }

#ifdef PONY_TSAN_ENABLED
  bool trap_clone3()
  {
#if !defined(__NR_clone3) || (__BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__)
    return false;
#else
    struct sock_filter filter[] =
    {
      BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, nr)),
      BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_clone3, 0, 1),
      BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_TRAP),
      BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
    };
    return install_seccomp_prog(filter, sizeof(filter) / sizeof(filter[0]));
#endif
  }
#endif

  bool reject_two_syscalls(int nr1, int err1, int nr2, int err2)
  {
#if __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
    (void)nr1;
    (void)err1;
    (void)nr2;
    (void)err2;
    return false;
#else
    struct sock_filter filter[] =
    {
      BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, nr)),
      BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (__u32)nr1, 0, 1),
      BPF_STMT(BPF_RET | BPF_K,
        SECCOMP_RET_ERRNO | ((__u32)err1 & SECCOMP_RET_DATA)),
      BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (__u32)nr2, 0, 1),
      BPF_STMT(BPF_RET | BPF_K,
        SECCOMP_RET_ERRNO | ((__u32)err2 & SECCOMP_RET_DATA)),
      BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
    };
    return install_seccomp_prog(filter, sizeof(filter) / sizeof(filter[0]));
#endif
  }

  bool reject_clone3_and_pid_is_child_waitid()
  {
#if !defined(__NR_clone3) || !defined(__NR_waitid) || \
    (__BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__)
    return false;
#else
    const __u32 child_check_opts = (__u32)(WEXITED | WNOHANG | WNOWAIT);
    struct sock_filter filter[] =
    {
      BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, nr)),
      BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_clone3, 0, 1),
      BPF_STMT(BPF_RET | BPF_K,
        SECCOMP_RET_ERRNO | ((__u32)ENOSYS & SECCOMP_RET_DATA)),
      BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_waitid, 0, 3),
      BPF_STMT(BPF_LD | BPF_W | BPF_ABS,
        offsetof(struct seccomp_data, args[3])),
      BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, child_check_opts, 0, 1),
      BPF_STMT(BPF_RET | BPF_K,
        SECCOMP_RET_ERRNO | ((__u32)ECHILD & SECCOMP_RET_DATA)),
      BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
    };
    return install_seccomp_prog(filter, sizeof(filter) / sizeof(filter[0]));
#endif
  }

  template<typename Fn>
  int run_fork_helper(Fn body)
  {
    pid_t pid = fork();

    if(pid < 0)
      return -1;

    if(pid == 0)
    {
      alarm(30);
      _exit(body());
    }

    int status = 0;

    while(waitpid(pid, &status, 0) < 0)
    {
      if(errno != EINTR)
        return -1;
    }

    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
  }

  int check_cloexec_and_non_inheritance()
  {
    for(int fd = 3; fd < top_fd(); fd++)
      close(fd);

    int p[2];

    if(pipe(p) != 0)
      return setup_failed;

    int32_t pidfd = 42;
    int32_t pid = ponyint_child_fork_pidfd(&pidfd);

    if(pid == 0)
    {
      close(p[1]);

      if(pidfd != -1)
        _exit(wrong_pidfd);

      int32_t parent_pidfd = -1;

      if(!read_all(p[0], &parent_pidfd, sizeof(parent_pidfd)))
        _exit(setup_failed);

      if((fcntl(parent_pidfd, F_GETFD) != -1) || (errno != EBADF))
        _exit(child_inherited_pidfd);

      _exit(ok);
    }

    close(p[0]);

    if((pid < 0) || (pidfd < 0))
    {
      close(p[1]);

      if(pid > 0)
        kill_and_reap(pid);

      if(pidfd >= 0)
        close(pidfd);

      return wrong_pidfd;
    }

    int flags = fcntl(pidfd, F_GETFD);

    if((flags < 0) || ((flags & FD_CLOEXEC) == 0))
    {
      close(p[1]);
      kill_and_reap(pid);
      close(pidfd);
      return pidfd_not_cloexec;
    }

    if(!write_all(p[1], &pidfd, sizeof(pidfd)))
    {
      close(p[1]);
      kill_and_reap(pid);
      close(pidfd);
      return setup_failed;
    }

    close(p[1]);

    int32_t wstatus = 0;
    int32_t r = reap(pidfd, pid, &wstatus);
    close(pidfd);

    if((r != pid) || !WIFEXITED(wstatus))
      return wrong_status;

    return WEXITSTATUS(wstatus);
  }

  int check_clone3_without_pidfd_open()
  {
#if !defined(__NR_pidfd_open)
    return filter_failed;
#else
    if(!reject_syscall(__NR_pidfd_open, ENOSYS))
      return filter_failed;

    if((ponyint_pidfd_open(getpid()) != -1) || (errno != ENOSYS))
      return setup_failed;

    int32_t pidfd = 42;
    int32_t pid = ponyint_child_fork_pidfd(&pidfd);

    if(pid == 0)
      _exit(7);

    if((pid < 0) || (pidfd < 0))
    {
      if(pid > 0)
        kill_and_reap(pid);

      if(pidfd >= 0)
        close(pidfd);

      return wrong_pidfd;
    }

    int32_t wstatus = 0;
    int32_t r = reap(pidfd, pid, &wstatus);
    close(pidfd);

    if((r != pid) || !WIFEXITED(wstatus) || (WEXITSTATUS(wstatus) != 7))
      return wrong_status;

    return ok;
#endif
  }

  int check_sigchld_autoreap_keeps_pidfd(bool use_nocldwait)
  {
#if !defined(__NR_pidfd_open)
    (void)use_nocldwait;
    return filter_failed;
#else
    if(!reject_syscall(__NR_pidfd_open, ENOSYS))
      return filter_failed;

    if((ponyint_pidfd_open(getpid()) != -1) || (errno != ENOSYS))
      return setup_failed;

    if(use_nocldwait)
    {
      if(!set_disposition(SIGCHLD, SIG_DFL, SA_NOCLDWAIT))
        return setup_failed;
    }
    else
    {
      if(!set_disposition(SIGCHLD, SIG_IGN, 0))
        return setup_failed;
    }

    for(int i = 0; i < 500; i++)
    {
      int32_t pidfd = 42;
      int32_t pid = ponyint_child_fork_pidfd(&pidfd);

      if(pid == 0)
        _exit(0);

      if((pid <= 0) || (pidfd < 0))
      {
        if(pidfd >= 0)
          close(pidfd);

        return wrong_pidfd;
      }

      if(i == 0)
      {
        struct pollfd pfd;
        pfd.fd = pidfd;
        pfd.events = POLLIN;
        pfd.revents = 0;
        int pr = poll(&pfd, 1, 5000);

        if((pr != 1) || ((pfd.revents & POLLIN) == 0))
        {
          close(pidfd);
          return pidfd_not_ready;
        }
      }

      close(pidfd);
    }

    return ok;
#endif
  }

  int check_pidfd_bound_on_pid_reuse()
  {
#if !defined(__NR_pidfd_open)
    return filter_failed;
#else
    if(mount(NULL, "/", NULL, MS_REC | MS_PRIVATE, NULL) != 0 ||
      mount("proc", "/proc", "proc", 0, NULL) != 0)
      return no_proc_mount;

    if(!set_last_pid(99))
      return no_last_pid;

    int32_t self_fd = ponyint_pidfd_open(getpid());

    if(self_fd < 0)
      return setup_failed;

    if(!reject_syscall(__NR_pidfd_open, ENOSYS))
    {
      close(self_fd);
      return filter_failed;
    }

    if((ponyint_pidfd_open(getpid()) != -1) || (errno != ENOSYS))
    {
      close(self_fd);
      return setup_failed;
    }

    int32_t a_fd = 42;
    int32_t a = ponyint_child_fork_pidfd(&a_fd);

    if(a == 0)
      _exit(7);

    if((a != 100) || (a_fd < 0))
    {
      if(a > 0)
        kill_and_reap(a);

      if(a_fd >= 0)
        close(a_fd);

      close(self_fd);
      return setup_failed;
    }

    if(!waitid_takes_a_pidfd(a_fd))
    {
      kill_and_reap(a);
      close(a_fd);
      close(self_fd);
      return no_pidfd_waitid;
    }

    int status = 0;

    if((waitpid(a, &status, 0) != a) || !set_last_pid(99))
    {
      close(a_fd);
      close(self_fd);
      return setup_failed;
    }

    int go[2];

    if(pipe(go) != 0)
    {
      close(a_fd);
      close(self_fd);
      return setup_failed;
    }

    pid_t b = fork();

    if(b == 0)
    {
      alarm(30);
      close(go[1]);
      char byte = 0;
      (void)read_all(go[0], &byte, 1);
      close(go[0]);
      _exit(7);
    }

    close(go[0]);

    if(b != a)
    {
      close(go[1]);

      if(b > 0)
        kill_and_reap(b);

      close(a_fd);
      close(self_fd);
      return setup_failed;
    }

    int32_t wstatus = 0;

    if((ponyint_pidfd_wait(a_fd, b, &wstatus) != -1) || (errno != ECHILD))
    {
      close(go[1]);
      kill_and_reap(b);
      close(a_fd);
      close(self_fd);
      return reaped_the_wrong_process;
    }

    int32_t sig_r = ponyint_pidfd_send_signal(a_fd, 0);
    int sig_err = errno;
    bool sig_ok = (sig_r == -1) && (sig_err == ESRCH);

    if(!sig_ok && (sig_r == -1) && (sig_err == ENOSYS))
    {
      // Accept ENOSYS only if pidfd_send_signal is unavailable or blocked on
      // this host (signaling our own process also fails with ENOSYS).
      sig_ok = (ponyint_pidfd_send_signal(self_fd, 0) == -1) &&
        (errno == ENOSYS);
    }

    close(self_fd);

    if(!sig_ok)
    {
      close(go[1]);
      kill_and_reap(b);
      close(a_fd);
      return reaped_the_wrong_process;
    }

    close(a_fd);

    char byte = 'G';
    (void)write_all(go[1], &byte, 1);
    close(go[1]);

    if((waitpid(b, &status, 0) != b) || !WIFEXITED(status) ||
      (WEXITSTATUS(status) != 7))
      return lost_the_new_childs_status;

    return ok;
#endif
  }

  int check_emfile_creates_no_child()
  {
#if !defined(__NR_pidfd_open)
    return filter_failed;
#else
    if(!reject_syscall(__NR_pidfd_open, ENOSYS))
      return filter_failed;

    if((ponyint_pidfd_open(getpid()) != -1) || (errno != ENOSYS))
      return setup_failed;

    for(int fd = 3; fd < top_fd(); fd++)
      close(fd);

    int p[2];

    if(pipe(p) != 0)
      return setup_failed;

    int fl = fcntl(p[0], F_GETFL);

    if((fl < 0) || (fcntl(p[0], F_SETFL, fl | O_NONBLOCK) != 0))
      return setup_failed;

    struct rlimit rl;

    if(getrlimit(RLIMIT_NOFILE, &rl) != 0)
      return setup_failed;

    rl.rlim_cur = 64;

    if(setrlimit(RLIMIT_NOFILE, &rl) != 0)
      return limit_unavailable;

    int devnull = open("/dev/null", O_RDONLY);

    if(devnull < 0)
      return setup_failed;

    while(dup(devnull) >= 0)
    {}

    if(errno != EMFILE)
      return setup_failed;

    int32_t pidfd = 42;
    int32_t pid = ponyint_child_fork_pidfd(&pidfd);
    int err = errno;

    if(pid == 0)
    {
      char marker = 'X';
      (void)write_all(p[1], &marker, 1);
      _exit(0);
    }

    close(p[1]);

    if(pid != -1)
    {
      if(pid > 0)
        kill_and_reap(pid);

      if(pidfd >= 0)
        close(pidfd);

      return child_ran;
    }

    if(err != EMFILE)
      return wrong_errno;

    if(pidfd != -1)
      return wrong_pidfd;

    char buf = 0;
    ssize_t n = read(p[0], &buf, 1);
    close(p[0]);

    if(n != 0)
      return child_ran;

    int status = 0;

    if((waitpid(-1, &status, WNOHANG) != -1) || (errno != ECHILD))
      return child_not_reaped;

    return ok;
#endif
  }

  int check_does_not_fall_back_on_kernel_error()
  {
    if(!set_test_mask())
      return setup_failed;

    if(!reject_clone3_valid_args(EAGAIN))
      return filter_failed;

    if(!ponyint_clone3_supported())
      return setup_failed;

    int32_t pidfd = 42;
    int32_t pid = ponyint_child_fork_pidfd(&pidfd);
    int err = errno;

    if(pid == 0)
      _exit(0);

    if(pid != -1)
    {
      if(pid > 0)
        kill_and_reap(pid);

      if(pidfd >= 0)
        close(pidfd);

      return child_ran;
    }

    if(err != EAGAIN)
      return wrong_errno;

    if(pidfd != -1)
      return wrong_pidfd;

    if(!has_test_mask())
      return wrong_mask;

    int status = 0;

    if((waitpid(-1, &status, WNOHANG) != -1) || (errno != ECHILD))
      return child_not_reaped;

    return ok;
  }

  int check_fallback_when_clone3_blocked(int err)
  {
#if !defined(__NR_clone3)
    (void)err;
    return filter_failed;
#else
    if(!set_test_mask())
      return setup_failed;

    if(!reject_syscall(__NR_clone3, err))
      return filter_failed;

    if((syscall(__NR_clone3, (void*)(uintptr_t)-1, (size_t)64) != -1) ||
      (errno != err))
      return setup_failed;

    if(ponyint_clone3_supported())
      return setup_failed;

    if(!set_disposition(SIGUSR1, handle_signal, 0))
      return setup_failed;

    int32_t pidfd = 42;
    int32_t pid = ponyint_child_fork_pidfd(&pidfd);

    if(pid == 0)
    {
      if(pidfd != -1)
        _exit(wrong_pidfd);

      if(!has_test_mask())
        _exit(wrong_mask);

      _exit(is_default(SIGUSR1) ? 7 : fork_wrong_state);
    }

    if((pid < 0) || (pidfd < 0))
    {
      if(pid > 0)
        kill_and_reap(pid);

      if(pidfd >= 0)
        close(pidfd);

      return wrong_pidfd;
    }

    if(!has_test_mask())
    {
      kill_and_reap(pid);
      close(pidfd);
      return wrong_mask;
    }

    int flags = fcntl(pidfd, F_GETFD);

    if((flags < 0) || ((flags & FD_CLOEXEC) == 0))
    {
      kill_and_reap(pid);
      close(pidfd);
      return pidfd_not_cloexec;
    }

    int32_t wstatus = 0;
    int32_t r = reap(pidfd, pid, &wstatus);
    close(pidfd);

    if((r != pid) || !WIFEXITED(wstatus) || (WEXITSTATUS(wstatus) != 7))
      return wrong_status;

    return ok;
#endif
  }

  int check_fallback_cleans_up_on_pidfd_open_failure()
  {
#if !defined(__NR_clone3) || !defined(__NR_pidfd_open)
    return filter_failed;
#else
    if(!set_test_mask())
      return setup_failed;

    // Set SIG_IGN on SIGTERM (preserved across fork) so sending SIGTERM
    // instead of SIGKILL fails to terminate the paused child.
    if(!set_disposition(SIGTERM, SIG_IGN, 0))
      return setup_failed;

    if(!reject_two_syscalls(__NR_clone3, ENOSYS, __NR_pidfd_open, EMFILE))
      return filter_failed;

    if((syscall(__NR_clone3, (void*)(uintptr_t)-1, (size_t)64) != -1) ||
      (errno != ENOSYS))
      return setup_failed;

    if((ponyint_pidfd_open(getpid()) != -1) || (errno != EMFILE))
      return setup_failed;

    int32_t pidfd = 42;
    int32_t pid = ponyint_child_fork_pidfd(&pidfd);
    int err = errno;

    if(pid == 0)
    {
      alarm(60);

      for(;;)
        pause();
    }

    if((pid != -1) || (pidfd != -1))
    {
      if(pid > 0)
        kill_and_reap(pid);

      if(pidfd >= 0)
        close(pidfd);

      return wrong_pidfd;
    }

    if(err != EMFILE)
      return wrong_errno;

    if(!has_test_mask())
      return wrong_mask;

    int status = 0;

    if((waitpid(-1, &status, WNOHANG) != -1) || (errno != ECHILD))
      return child_not_reaped;

    return ok;
#endif
  }

  int check_fallback_does_not_kill_on_esrch()
  {
    if(!set_test_mask())
      return setup_failed;

    if(!set_disposition(SIGPIPE, SIG_IGN, 0))
      return setup_failed;

    int go[2];

    if(pipe(go) != 0)
      return setup_failed;

    if(!reject_clone3_and_pid_is_child_waitid())
      return filter_failed;

#ifdef __NR_clone3
    if((syscall(__NR_clone3, (void*)(uintptr_t)-1, (size_t)64) != -1) ||
      (errno != ENOSYS))
      return setup_failed;
#endif

    int32_t pidfd = 42;
    int32_t pid = ponyint_child_fork_pidfd(&pidfd);
    int err = errno;

    if(pid == 0)
    {
      alarm(30);
      close(go[1]);
      char byte = 0;
      (void)read_all(go[0], &byte, 1);
      close(go[0]);
      _exit(7);
    }

    close(go[0]);

    if((pid != -1) || (pidfd != -1))
    {
      close(go[1]);

      if(pid > 0)
        kill_and_reap(pid);

      if(pidfd >= 0)
        close(pidfd);

      return wrong_pidfd;
    }

    if(err != ESRCH)
    {
      close(go[1]);
      return wrong_errno;
    }

    if(!has_test_mask())
    {
      close(go[1]);
      return wrong_mask;
    }

    char byte = 'G';
    (void)write_all(go[1], &byte, 1);
    close(go[1]);

    int status = 0;
    pid_t reaped = -1;

    while((reaped = waitpid(-1, &status, 0)) < 0)
    {
      if(errno != EINTR)
        return child_was_killed;
    }

    if((reaped <= 0) || !WIFEXITED(status) || (WEXITSTATUS(status) != 7))
      return child_was_killed;

    return ok;
  }

  int check_child_fork_error_restores_mask()
  {
    if(!set_test_mask())
      return setup_failed;

    if(!reject_clone3_and_fork_syscalls())
      return filter_failed;

    int32_t pid = ponyint_child_fork();
    int err = errno;

    if(pid == 0)
      _exit(0);

    if(pid != -1)
    {
      if(pid > 0)
        kill_and_reap(pid);

      return child_ran;
    }

    if(err != EAGAIN)
      return wrong_errno;

    if(!has_test_mask())
      return wrong_mask;

    return ok;
  }

  int check_fallback_fork_error_restores_mask()
  {
    if(!set_test_mask())
      return setup_failed;

    if(!reject_clone3_and_fork_syscalls())
      return filter_failed;

#ifdef __NR_clone3
    if((syscall(__NR_clone3, (void*)(uintptr_t)-1, (size_t)64) != -1) ||
      (errno != ENOSYS))
      return setup_failed;
#endif

    int32_t pidfd = 42;
    int32_t pid = ponyint_child_fork_pidfd(&pidfd);
    int err = errno;

    if(pid == 0)
      _exit(0);

    if((pid != -1) || (pidfd != -1))
    {
      if(pid > 0)
        kill_and_reap(pid);

      if(pidfd >= 0)
        close(pidfd);

      return wrong_pidfd;
    }

    if(err != EAGAIN)
      return wrong_errno;

    if(!has_test_mask())
      return wrong_mask;

    return ok;
  }

#ifdef PONY_TSAN_ENABLED
  int check_bypasses_clone3_under_tsan()
  {
    if(!set_disposition(SIGSYS, SIG_DFL, 0))
      return setup_failed;

    if(!trap_clone3())
      return filter_failed;

    if(ponyint_clone3_supported())
      return setup_failed;

    int32_t pidfd = 42;
    int32_t pid = ponyint_child_fork_pidfd(&pidfd);

    if(pid == 0)
      _exit(7);

    if((pid < 0) || (pidfd < 0))
    {
      if(pid > 0)
        kill_and_reap(pid);

      if(pidfd >= 0)
        close(pidfd);

      return wrong_pidfd;
    }

    int32_t wstatus = 0;
    int32_t r = reap(pidfd, pid, &wstatus);
    close(pidfd);

    // The child has the filter too. ThreadSanitizer can start a thread in a
    // forked child, and the C library can use clone3 for that, so SIGSYS can
    // kill the child before it exits. If the fork itself used clone3, SIGSYS
    // kills this process instead.
    bool exited = WIFEXITED(wstatus) && (WEXITSTATUS(wstatus) == 7);
    bool trapped = WIFSIGNALED(wstatus) && (WTERMSIG(wstatus) == SIGSYS);

    if((r != pid) || (!exited && !trapped))
      return wrong_status;

    return ok;
  }
#endif
}

TEST(ProcessChildForkPidfd, CreatesChildAndCloexecPidfd)
{
  ASSERT_EQ(ok, run_fork_helper(check_cloexec_and_non_inheritance));
}

TEST(ProcessChildForkPidfd, UsesClone3WithoutPidfdOpen)
{
  if(!ponyint_clone3_supported())
    GTEST_SKIP() << "clone3 is unavailable, blocked, or disabled in this build";

  int code = run_fork_helper(check_clone3_without_pidfd_open);

  if(code == filter_failed)
    GTEST_SKIP() << "this host can't install a seccomp filter";

  ASSERT_EQ(ok, code);
}

TEST(ProcessChildForkPidfd, KeepsPidfdWhenSigchldAutoReaps)
{
  if(!ponyint_clone3_supported())
    GTEST_SKIP() << "clone3 is unavailable, blocked, or disabled in this build";

  for(bool use_nocldwait : {false, true})
  {
    int code = run_fork_helper([use_nocldwait]()
    {
      return check_sigchld_autoreap_keeps_pidfd(use_nocldwait);
    });

    if(code == filter_failed)
      GTEST_SKIP() << "this host can't install a seccomp filter";

    EXPECT_EQ(ok, code) << (use_nocldwait ? "SA_NOCLDWAIT" : "SIG_IGN");
  }
}

TEST(ProcessChildForkPidfd, ResetsSignalsAndKeepsMask)
{
  MaskGuard mask_guard;
  ASSERT_TRUE(set_test_mask());

  DispositionGuard usr1_guard(SIGUSR1);
  DispositionGuard usr2_guard(SIGUSR2);
  ASSERT_TRUE(usr1_guard.saved());
  ASSERT_TRUE(usr2_guard.saved());
  ASSERT_TRUE(set_disposition(SIGUSR1, handle_signal, 0));
  ASSERT_TRUE(set_disposition(SIGUSR2, SIG_IGN, 0));

  int32_t pidfd = 42;
  int32_t pid = ponyint_child_fork_pidfd(&pidfd);

  if(pid == 0)
  {
    if(!has_test_mask())
      _exit(fork_wrong_state);

    if(!is_default(SIGUSR1))
      _exit(fork_wrong_state);

    _exit(is_ignored(SIGUSR2) ? fork_ok : fork_wrong_state);
  }

  ASSERT_GT(pid, 0);
  EXPECT_TRUE(has_test_mask());

  if(pidfd < 0)
  {
    kill_and_reap(pid);
    FAIL() << "ponyint_child_fork_pidfd returned pid > 0 with pidfd < 0";
  }

  close(pidfd);
  EXPECT_EQ(fork_ok, wait_child(pid));

  ASSERT_TRUE(set_disposition(SIGUSR1, exit_from_handler, 0));

  for(int i = 0; i < 500; i++)
  {
    pidfd = 42;
    pid = ponyint_child_fork_pidfd(&pidfd);

    if(pid == 0)
    {
      for(;;)
        pause();
    }

    int32_t saved_fd = pidfd;

    if(saved_fd >= 0)
      close(saved_fd);

    ASSERT_GT(pid, 0) << "iteration " << i;
    EXPECT_TRUE(has_test_mask()) << "iteration " << i;

    if(saved_fd < 0)
    {
      kill_and_reap(pid);
      FAIL() << "iteration " << i << ": pidfd < 0";
    }

    ASSERT_EQ(0, kill(pid, SIGUSR1));
    int status = 0;
    ASSERT_TRUE(wait_child_status(pid, &status))
      << "iteration " << i << ": the child didn't end";
    ASSERT_TRUE(WIFSIGNALED(status) && (WTERMSIG(status) == SIGUSR1))
      << "iteration " << i << ": child exited with "
      << (WIFEXITED(status) ? WEXITSTATUS(status) : -1);
  }
}

namespace
{
  // Creates children while another thread takes the C library's lock for
  // SIGABRT again and again. SIGABRT has a handler, so the child reads and sets
  // its action. Returns "", or what went wrong with a child.
  std::string fork_while_sigabrt_is_locked()
  {
    DispositionGuard guard(SIGABRT);

    if(!guard.saved() || !set_disposition(SIGABRT, handle_signal, 0))
      return "couldn't set a SIGABRT handler";

    std::atomic<bool> stop{false};
    std::thread locker([&stop] {
      while(!stop.load())
      {
        struct sigaction current;
        sigaction(SIGABRT, NULL, &current);
      }
    });

    std::string problem;

    for(int i = 0; (i < 500) && problem.empty(); i++)
    {
      int32_t pidfd = -1;
      int32_t pid = ponyint_child_fork_pidfd(&pidfd);
      int err = errno;

      if(pid == 0)
        _exit(fork_ok);

      if(pidfd >= 0)
        close(pidfd);

      int status = 0;

      if(pid < 0)
        problem = std::string("couldn't create a child: ") + strerror(err);
      else if(!wait_child_status(pid, &status))
        problem = "a child didn't end";
      else if(!WIFEXITED(status) || (WEXITSTATUS(status) != fork_ok))
        problem = "a child ended with wait status " + std::to_string(status);
    }

    stop.store(true);
    locker.join();
    return problem;
  }
}

// musl and some versions of glibc take a lock in sigaction for SIGABRT. The
// child must not wait for that lock, because the thread that held it doesn't
// exist in the child.
TEST(ProcessChildForkPidfd, ChildDoesNotWaitForTheSigabrtLock)
{
  if(!ponyint_clone3_supported())
    GTEST_SKIP() << "without clone3, the C library's fork resets the lock";

  EXPECT_EQ("", fork_while_sigabrt_is_locked());
}

#if defined(GTEST_HAS_DEATH_TEST) && !defined(USE_SYSTEMATIC_TESTING)
// With an ASIO backend, the child also reads the action of every signal, to
// find the ones that the runtime subscribed to.
TEST(ProcessChildForkPidfd, ChildOfTheRuntimeDoesNotWaitForTheSigabrtLock)
{
  if(!ponyint_clone3_supported())
    GTEST_SKIP() << "without clone3, the C library's fork resets the lock";

  testing::FLAGS_gtest_death_test_style = "threadsafe";

  ASSERT_EXIT(([] {
    ponyint_asio_init((uint32_t)-1);
    std::string problem = (ponyint_asio_get_backend() == NULL) ?
      "couldn't create a backend" : fork_while_sigabrt_is_locked();
    fprintf(stderr, "%s\n", problem.c_str());
    fflush(stderr);
    _exit(problem.empty() ? 0 : 1);
  }()), testing::ExitedWithCode(0), "");
}
#endif

// ponyint_child_sigaction and the C library's sigaction read and set the same
// action for SIGABRT.
TEST(ProcessChildSigaction, AgreesWithSigactionForSigabrt)
{
  DispositionGuard guard(SIGABRT);
  ASSERT_TRUE(guard.saved());

  struct sigaction info;
  memset(&info, 0, sizeof(info));
  info.sa_sigaction = handle_signal_info;
  info.sa_flags = SA_SIGINFO;
  sigemptyset(&info.sa_mask);
  ASSERT_EQ(0, sigaction(SIGABRT, &info, NULL));

  struct sigaction current;
  ASSERT_EQ(0, ponyint_child_sigaction(SIGABRT, NULL, &current));
  EXPECT_TRUE(current.sa_sigaction == handle_signal_info);
  EXPECT_NE(0, current.sa_flags & SA_SIGINFO);

  void (*handlers[])(int) = {SIG_DFL, SIG_IGN, handle_signal};

  for(void (*handler)(int) : handlers)
  {
    ASSERT_TRUE(set_disposition(SIGABRT, handler, 0));
    ASSERT_EQ(0, ponyint_child_sigaction(SIGABRT, NULL, &current));
    EXPECT_TRUE(current.sa_handler == handler);
    EXPECT_EQ(0, current.sa_flags & SA_SIGINFO);
  }

  for(void (*handler)(int) : {SIG_DFL, SIG_IGN})
  {
    ASSERT_TRUE(set_disposition(SIGABRT, handle_signal, 0));
    struct sigaction action;
    memset(&action, 0, sizeof(action));
    action.sa_handler = handler;
    ASSERT_EQ(0, ponyint_child_sigaction(SIGABRT, &action, &current));
    EXPECT_TRUE(current.sa_handler == handle_signal);
    EXPECT_TRUE((handler == SIG_IGN) ? is_ignored(SIGABRT) :
      is_default(SIGABRT));
  }
}

// An ignored SIGABRT stays ignored in the child.
TEST(ProcessChildForkPidfd, KeepsAnIgnoredSigabrt)
{
  DispositionGuard guard(SIGABRT);
  ASSERT_TRUE(guard.saved());
  ASSERT_TRUE(set_disposition(SIGABRT, SIG_IGN, 0));

  int32_t pidfd = -1;
  int32_t pid = ponyint_child_fork_pidfd(&pidfd);

  if(pid == 0)
  {
    struct sigaction current;
    bool right = (ponyint_child_sigaction(SIGABRT, NULL, &current) == 0) &&
      (current.sa_handler == SIG_IGN);
    _exit(right ? fork_ok : fork_wrong_state);
  }

  ASSERT_GT(pid, 0);
  close(pidfd);
  EXPECT_EQ(fork_ok, wait_child(pid));
}

#if !defined(__GLIBC__) && defined(SYS_close_range)
namespace
{
  // Starts an asynchronous read and creates a child that closes its descriptors
  // one by one. With `list`, the child finds them in /proc/self/fd.
  int check_close_with_asynchronous_io(bool list)
  {
    int fds[2];
    int err_fds[2];

    if((pipe(fds) != 0) || (pipe(err_fds) != 0))
      return setup_failed;

    char byte = 0;
    struct aiocb request;
    memset(&request, 0, sizeof(request));
    request.aio_fildes = fds[0];
    request.aio_buf = &byte;
    request.aio_nbytes = 1;

    if(aio_read(&request) != 0)
      return setup_failed;

    int32_t pidfd = -1;
    int32_t pid = ponyint_child_fork_pidfd(&pidfd);

    if(pid == 0)
    {
      bool filtered = list ? reject_syscall(SYS_close_range, ENOSYS) :
        reject_two_syscalls(SYS_close_range, ENOSYS, SYS_getdents64, ENOSYS);

      if(!filtered)
        _exit(filter_failed);

      int32_t closed = ponyint_child_close_fds((uint32_t)err_fds[1], 64);
      _exit((closed == 0) ? ok : close_fds_failed);
    }

    if(pid < 0)
      return setup_failed;

    int status = 0;

    if(!wait_child_status(pid, &status))
      return wrong_status;

    return WIFEXITED(status) ? WEXITSTATUS(status) : wrong_status;
  }
}

// In musl, close() signals the thread that does asynchronous I/O on the
// descriptor and waits for it. That thread doesn't exist in the child, and the
// signal reaches the parent. So the child must not call it.
TEST(ProcessChildForkPidfd, ClosesADescriptorWithAsynchronousIo)
{
  if(!ponyint_clone3_supported())
    GTEST_SKIP() << "without clone3, the C library's fork resets its I/O state";

  for(bool list : {true, false})
  {
    int code = run_fork_helper([list]() {
      return check_close_with_asynchronous_io(list);
    });

    if(code == filter_failed)
      GTEST_SKIP() << "this host can't install a seccomp filter";

    EXPECT_EQ(ok, code) << (list ? "with a list" : "without a list");
  }
}
#endif

TEST(ProcessChildForkPidfd, PidfdStaysBoundToOriginalChildOnPidReuse)
{
  if(!ponyint_clone3_supported())
    GTEST_SKIP() << "clone3 is unavailable, blocked, or disabled in this build";

  int code = in_new_pid_namespace(check_pidfd_bound_on_pid_reuse);

  switch(code)
  {
    case no_namespace:
      GTEST_SKIP() << "this host doesn't allow a new user and pid namespace";
    case no_proc_mount:
      GTEST_SKIP() << "this host doesn't allow a new /proc mount";
    case no_last_pid:
      GTEST_SKIP() << "this host doesn't allow setting the next pid";
    case no_pidfd_waitid:
      GTEST_SKIP() << "this kernel's waitid doesn't take a pidfd";
    case filter_failed:
      GTEST_SKIP() << "this host can't install a seccomp filter";
    case ok:
      break;
    case reaped_the_wrong_process:
      FAIL() << "ponyint_pidfd_wait or ponyint_pidfd_send_signal accepted the "
        "process that reused the pid";
    case lost_the_new_childs_status:
      FAIL() << "the new child did not keep its exit status";
    default:
      FAIL() << "unexpected result " << code;
  }
}

TEST(ProcessChildForkPidfd, EmfileCreatesNoChild)
{
  if(!ponyint_clone3_supported())
    GTEST_SKIP() << "clone3 is unavailable, blocked, or disabled in this build";

  int code = run_fork_helper(check_emfile_creates_no_child);

  if(code == filter_failed)
    GTEST_SKIP() << "this host can't install a seccomp filter";

  if(code == limit_unavailable)
    GTEST_SKIP() << "this host can't lower RLIMIT_NOFILE to 64";

  ASSERT_EQ(ok, code);
}

TEST(ProcessChildForkPidfd, DoesNotFallBackOnKernelError)
{
  if(!ponyint_clone3_supported())
    GTEST_SKIP() << "clone3 is unavailable, blocked, or disabled in this build";

  int code = run_fork_helper(check_does_not_fall_back_on_kernel_error);

  if(code == filter_failed)
    GTEST_SKIP() << "this host can't install a seccomp filter";

  ASSERT_EQ(ok, code);
}

TEST(ProcessChildForkPidfd, FallsBackWhenClone3Blocked)
{
  for(int err : {ENOSYS, EPERM, EACCES, EINVAL})
  {
    int code = run_fork_helper([err]()
    {
      return check_fallback_when_clone3_blocked(err);
    });

    if(code == filter_failed)
      GTEST_SKIP() << "this host can't install a seccomp filter";

    EXPECT_EQ(ok, code) << strerror(err);
  }
}

TEST(ProcessChildForkPidfd, FallbackCleansUpChildOnPidfdOpenFailure)
{
  int code = run_fork_helper(check_fallback_cleans_up_on_pidfd_open_failure);

  if(code == filter_failed)
    GTEST_SKIP() << "this host can't install a seccomp filter";

  ASSERT_EQ(ok, code);
}

TEST(ProcessChildForkPidfd, FallbackDoesNotKillOnEsrch)
{
  int code = run_fork_helper(check_fallback_does_not_kill_on_esrch);

  if(code == filter_failed)
    GTEST_SKIP() << "this host can't install a seccomp filter";

  ASSERT_EQ(ok, code);
}

TEST(ProcessChildFork, ForkErrorPreservesErrnoAndMask)
{
  int code = run_fork_helper(check_child_fork_error_restores_mask);

  if(code == filter_failed)
    GTEST_SKIP() << "this host can't install a seccomp filter";

  ASSERT_EQ(ok, code);
}

TEST(ProcessChildForkPidfd, FallbackForkErrorRestoresMask)
{
  int code = run_fork_helper(check_fallback_fork_error_restores_mask);

  if(code == filter_failed)
    GTEST_SKIP() << "this host can't install a seccomp filter";

  ASSERT_EQ(ok, code);
}

#ifdef PONY_TSAN_ENABLED
TEST(ProcessChildForkPidfd, BypassesClone3UnderThreadSanitizer)
{
  int code = run_fork_helper(check_bypasses_clone3_under_tsan);

  if(code == filter_failed)
    GTEST_SKIP() << "this host can't install a seccomp filter";

  ASSERT_EQ(ok, code);
}
#endif

TEST(ProcessChildForkPidfd, RejectsNullPidfd)
{
  int32_t r = ponyint_child_fork_pidfd(NULL);
  int err = errno;
  EXPECT_EQ(-1, r);
  EXPECT_EQ(EINVAL, err);
}
#endif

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
