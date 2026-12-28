#include <stdio.h>
#include "process.h"

PONY_EXTERN_C_BEGIN

#ifdef PLATFORM_IS_POSIX_BASED

#include "../asio/asio.h"
#include "socket.h"
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <signal.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

#ifdef PLATFORM_IS_MACOSX
#  include <libproc.h>
#endif

#ifdef PLATFORM_IS_LINUX
#  include <linux/magic.h>
#  include <sys/syscall.h>
#  include <sys/vfs.h>
// Like SYS_pidfd_open below: older glibc headers don't map the kernel's
// __NR_close_range to SYS_close_range.
#  if !defined(SYS_close_range) && defined(__NR_close_range)
#    define SYS_close_range __NR_close_range
#  endif
#endif

PONY_API int32_t ponyint_wnohang() {
  return WNOHANG;
}

/**
 * Returns fd_limit, the bound to pass to ponyint_child_close_fds. fd_limit is
 * the soft limit on open descriptors (RLIMIT_NOFILE), capped as below. Call it
 * before fork, because getrlimit is not async-signal-safe.
 *
 * Where ponyint_child_close_fds has to close descriptors one by one, its cost
 * grows with fd_limit, and descriptors at or above fd_limit stay open. Outside
 * macOS, fd_limit is capped at 2^20, because a soft limit near 2^30 would make
 * each spawn take minutes. On macOS the function returns a finite soft limit
 * uncapped, because the kernel already bounds it by kern.maxfilesperproc, and
 * returns OPEN_MAX for an unlimited one.
 */
PONY_API int32_t ponyint_child_fd_limit()
{
#ifdef PLATFORM_IS_MACOSX
  const rlim_t cap = OPEN_MAX;
  const bool cap_finite_limits = false;
#else
  const rlim_t cap = 1 << 20;
  const bool cap_finite_limits = true;
#endif
  struct rlimit rl;

  if(getrlimit(RLIMIT_NOFILE, &rl) != 0)
    return (int32_t)cap;

  if((rl.rlim_cur == RLIM_INFINITY) || (rl.rlim_cur > INT32_MAX))
    return (int32_t)cap;

  if(cap_finite_limits && (rl.rlim_cur > cap))
    return (int32_t)cap;

  return (int32_t)rl.rlim_cur;
}

// close_listed_fds stops after this many passes over the list, so a list that
// keeps showing descriptors to close can't make it run forever.
#define CLOSE_LISTED_MAX_PASSES 64

// close() for a child between fork and execve. When asynchronous I/O is
// running, musl's close() takes locks, signals the I/O thread and waits for it.
// In a child from a raw clone3, a lock can stay locked for good and the wait
// never ends. The signal goes to the parent's thread and can end the parent.
static int child_close(int fd)
{
#ifdef PLATFORM_IS_LINUX
  return (int)syscall(SYS_close, fd);
#else
  return close(fd);
#endif
}

#ifdef PLATFORM_IS_LINUX
struct pony_linux_dirent64
{
  uint64_t d_ino;
  int64_t d_off;
  unsigned short d_reclen;
  unsigned char d_type;
  char d_name[];
};

// Closes each open descriptor from 3 up except keep, as listed in
// /proc/self/fd. After a pass over the list that closed a descriptor, it reads
// the list again from the start, in case closing during the read made it skip
// an entry. It stops after a pass that closes nothing. A descriptor whose
// close() fails with EBADF stays open and doesn't count as closed. Returns
// false if it can't read the list, if /proc isn't procfs, or if pass
// CLOSE_LISTED_MAX_PASSES still closed a descriptor.
static bool close_listed_fds(int keep)
{
  int dir_fd = open("/proc/self/fd", O_RDONLY | O_DIRECTORY | O_CLOEXEC);

  if(dir_fd < 0)
    return false;

  struct statfs fs;

  if((fstatfs(dir_fd, &fs) != 0) || (fs.f_type != PROC_SUPER_MAGIC))
  {
    child_close(dir_fd);
    return false;
  }

  uint64_t buf[256];

  for(int pass = 0; pass < CLOSE_LISTED_MAX_PASSES; pass++)
  {
    bool closed = false;

    if(lseek(dir_fd, 0, SEEK_SET) != 0)
    {
      child_close(dir_fd);
      return false;
    }

    while(true)
    {
      long n = syscall(SYS_getdents64, dir_fd, buf, sizeof(buf));

      if(n < 0)
      {
        child_close(dir_fd);
        return false;
      }

      if(n == 0)
        break;

      long offset = 0;

      while(offset < n)
      {
        struct pony_linux_dirent64* entry =
          (struct pony_linux_dirent64*)((char*)buf + offset);
        offset += entry->d_reclen;

        int fd = 0;
        const char* c = entry->d_name;

        if(*c == '\0')
          continue;

        while((*c >= '0') && (*c <= '9'))
        {
          fd = (fd * 10) + (*c - '0');
          c++;
        }

        if((*c != '\0') || (fd < 3) || (fd == keep) || (fd == dir_fd))
          continue;

        // On Linux close() releases the descriptor unless it fails with
        // EBADF.
        if((child_close(fd) == 0) || (errno != EBADF))
          closed = true;
      }
    }

    if(!closed)
    {
      child_close(dir_fd);
      return true;
    }
  }

  child_close(dir_fd);
  return false;
}
#endif

#ifdef PLATFORM_IS_MACOSX
// Closes each open descriptor from 3 up except keep, as listed by
// proc_pidinfo. Apple doesn't document proc_pidinfo as async-signal-safe. It
// wraps the proc_info system call and doesn't allocate. Each pass lists the
// descriptors that are still open, so a list too long for the buffer shrinks
// with each pass. A descriptor whose close() fails with EBADF stays open and
// doesn't count as closed. It stops after a pass that closes nothing. Returns
// false if it can't list the descriptors, or if pass CLOSE_LISTED_MAX_PASSES
// still closed a descriptor.
static bool close_listed_fds(int keep)
{
  struct proc_fdinfo fds[512];
  pid_t pid = getpid();

  for(int pass = 0; pass < CLOSE_LISTED_MAX_PASSES; pass++)
  {
    int bytes = proc_pidinfo(pid, PROC_PIDLISTFDS, 0, fds, sizeof(fds));

    if(bytes <= 0)
      return false;

    int count = bytes / (int)PROC_PIDLISTFD_SIZE;
    bool closed = false;

    for(int i = 0; i < count; i++)
    {
      int fd = fds[i].proc_fd;

      if((fd < 3) || (fd == keep))
        continue;

      if((child_close(fd) == 0) || (errno != EBADF))
        closed = true;
    }

    if(!closed)
      return true;
  }

  return false;
}
#endif

// Closes every descriptor from 3 up except keep.
static void close_fds_except(int keep, int32_t fd_limit)
{
#if defined(PLATFORM_IS_BSD)
  (void)fd_limit;

  for(int fd = 3; fd < keep; fd++)
    child_close(fd);

  closefrom((keep >= 3) ? (keep + 1) : 3);
#else
#  if defined(PLATFORM_IS_LINUX) && defined(SYS_close_range)
  // The first descriptor above keep that needs closing.
  const int above = (keep >= 3) ? (keep + 1) : 3;
  bool closed_low = (keep <= 3) ||
    (syscall(SYS_close_range, 3U, (unsigned int)(keep - 1), 0) == 0);

  if(closed_low &&
    (syscall(SYS_close_range, (unsigned int)above, ~0U, 0) == 0))
    return;
#  endif

#  if defined(PLATFORM_IS_LINUX) || defined(PLATFORM_IS_MACOSX)
  if(close_listed_fds(keep))
    return;
#  endif

  for(int fd = 3; fd < fd_limit; fd++)
  {
    if(fd != keep)
      child_close(fd);
  }
#endif
}

// No supported platform has a signal number above this; FreeBSD's
// _SIG_MAXSIG is 128.
#define CHILD_SIGNAL_MAX 128

// sa_handler and sa_sigaction share storage, so with or without SA_SIGINFO a
// disposition of SIG_DFL or SIG_IGN reads the same through sa_handler.
static bool has_handler(const struct sigaction* action)
{
  return (action->sa_handler != SIG_DFL) && (action->sa_handler != SIG_IGN);
}

#if defined(PLATFORM_IS_LINUX) && !defined(PONY_TSAN_ENABLED)
// What the rt_sigaction system call reads and writes. After the flags, the
// architectures differ in whether there is a restorer before the mask. `rest`
// has room for both.
struct pony_kernel_sigaction
{
  void (*handler)(int);
  unsigned long flags;
  unsigned long rest[3];
};

pony_static_assert(sizeof(((struct pony_kernel_sigaction*)0)->rest) >=
  (sizeof(void*) + sizeof(uint64_t)),
  "rest must have room for a restorer and a 64-bit mask");
#endif

int ponyint_child_sigaction(int sig, const struct sigaction* action,
  struct sigaction* old)
{
  // ThreadSanitizer installs its own handlers and translates them in its
  // sigaction, so a build with it calls that. A child in such a build comes
  // from fork, which resets the C library's lock for SIGABRT.
#if defined(PLATFORM_IS_LINUX) && !defined(PONY_TSAN_ENABLED)
  // musl and some versions of glibc take a lock in sigaction, but only for
  // SIGABRT.
  if(sig == SIGABRT)
  {
    struct pony_kernel_sigaction new_action;
    struct pony_kernel_sigaction old_action;
    memset(&new_action, 0, sizeof(new_action));
    memset(&old_action, 0, sizeof(old_action));

    if(action != NULL)
    {
      new_action.handler = action->sa_handler;
      new_action.flags = (unsigned long)action->sa_flags;
    }

    // The kernel's signal set has 64 bits on every architecture Pony supports.
    if(syscall(SYS_rt_sigaction, sig, (action != NULL) ? &new_action : NULL,
      &old_action, sizeof(uint64_t)) != 0)
      return -1;

    if(old != NULL)
    {
      memset(old, 0, sizeof(*old));
      old->sa_handler = old_action.handler;
      old->sa_flags = (int)old_action.flags;
    }

    return 0;
  }
#endif

  return sigaction(sig, action, old);
}

static void child_reset_signals(const sigset_t* old)
{
  asio_backend_t* b = ponyint_asio_get_backend();

  // The backend reset goes first: for a subscribed SIGPIPE it puts back the
  // runtime's SIG_IGN, which the SIGPIPE reset then replaces.
  if(b != NULL)
    ponyint_asio_backend_child_reset_signals(b);

  ponyint_os_sockets_child_reset_sigpipe();

  for(int sig = 1; sig <= CHILD_SIGNAL_MAX; sig++)
  {
    struct sigaction current;

    if((ponyint_child_sigaction(sig, NULL, &current) == 0) &&
      has_handler(&current))
    {
      struct sigaction dfl;
      memset(&dfl, 0, sizeof(dfl));
      dfl.sa_handler = SIG_DFL;
      sigemptyset(&dfl.sa_mask);
      ponyint_child_sigaction(sig, &dfl, NULL);
    }
  }

  pthread_sigmask(SIG_SETMASK, old, NULL);
}

/**
 * Forks with every blockable signal blocked. The parent gets its mask
 * back and the child's pid, or -1. The child, with signals still blocked, puts
 * back what the runtime changed: each subscribed signal's disposition from
 * before the runtime subscribed, and SIGPIPE's from before the runtime ignored
 * it. It sets SIG_DFL for every other signal that has a handler. It then gets
 * the parent's mask back and returns 0. A signal sent to the child before then
 * stays pending until the mask comes back and then takes the restored
 * disposition; no runtime handler runs in the child. The child's part must
 * stay async-signal-safe.
 */
PONY_API int32_t ponyint_child_fork()
{
  sigset_t all;
  sigset_t old;
  sigfillset(&all);
  pthread_sigmask(SIG_SETMASK, &all, &old);

  pid_t pid = fork();

  if(pid != 0)
  {
    int err = errno;
    pthread_sigmask(SIG_SETMASK, &old, NULL);
    errno = err;
    return (int32_t)pid;
  }

  child_reset_signals(&old);
  return 0;
}

/**
 * Runs in the child between fork and execve, so it makes only system calls.
 * It puts the far ends of the stdin, stdout and stderr pipes on 0, 1 and 2,
 * without close-on-exec, and returns the number the error pipe err_pipe ends
 * up on, which is 3 or more. Returns -1 if a system call fails.
 *
 * A far end or the error pipe can already be on 0, 1 or 2 when the program
 * had closed that descriptor. Each far end has close-on-exec set, and a dup2
 * onto its own number leaves the flag set. A descriptor that sits on a number
 * the function must overwrite first moves to a free number of 3 or more. The
 * move fails if no number under the descriptor limit is free.
 */
PONY_API int32_t ponyint_child_dup_std_fds(uint32_t in_fd, uint32_t out_fd,
  uint32_t err_out_fd, uint32_t err_pipe)
{
  // fds[t] goes on t; fds[3] is the error pipe.
  int fds[4] = {(int)in_fd, (int)out_fd, (int)err_out_fd, (int)err_pipe};

  for(int target = 0; target < 3; target++)
  {
    for(int i = target + 1; i < 4; i++)
    {
      if(fds[i] == target)
      {
        int moved = fcntl(fds[i], F_DUPFD_CLOEXEC, 3);

        if(moved < 0)
          return -1;

        fds[i] = moved;
      }
    }

    if(fds[target] == target)
    {
      if(fcntl(target, F_SETFD, 0) < 0)
        return -1;
    } else {
      while(dup2(fds[target], target) < 0)
      {
        if(errno != EINTR)
          return -1;
      }
    }
  }

  return fds[3];
}

/**
 * Runs in the child between fork and execve, so it makes only system calls
 * and doesn't allocate or take locks. On macOS it also calls proc_pidinfo,
 * which Apple doesn't document as async-signal-safe (see close_listed_fds). It
 * sets close-on-exec on the error pipe err_fd whether or not the caller set
 * it, and closes every other descriptor from 3 up. Where it has to close descriptors one by one, it stops
 * at fd_limit (see ponyint_child_fd_limit). The program that execve starts
 * then inherits only stdin, stdout and stderr. Returns 0, or -1 if it can't
 * set close-on-exec on err_fd.
 */
PONY_API int32_t ponyint_child_close_fds(uint32_t err_fd, int32_t fd_limit)
{
  const int keep = (int)err_fd;

  if(fcntl(keep, F_SETFD, FD_CLOEXEC) < 0)
    return -1;

  close_fds_except(keep, fd_limit);
  return 0;
}
#endif

#ifdef PLATFORM_IS_LINUX

// glibc < 2.30 does not map __NR_pidfd_open to SYS_pidfd_open in
// <bits/syscall.h>, even when the kernel headers define the __NR_ number.
#if !defined(SYS_pidfd_open) && defined(__NR_pidfd_open)
#  define SYS_pidfd_open __NR_pidfd_open
#endif

PONY_API int32_t ponyint_pidfd_open(int32_t pid) {
#ifdef SYS_pidfd_open
  return (int32_t)syscall(SYS_pidfd_open, (pid_t)pid, 0u);
#else
  (void)pid;
  errno = ENOSYS;
  return -1;
#endif
}

// True unless pid is certainly not a child of this process. It must not reap:
// _ProcessPosix.wait reaps the child later to read its exit status.
static bool pid_is_child(int32_t pid)
{
  siginfo_t info;
  memset(&info, 0, sizeof(info));
  return (waitid(P_PID, (id_t)pid, &info, WEXITED | WNOHANG | WNOWAIT) == 0) ||
    (errno != ECHILD);
}

// A pidfd for pid, or -1 with errno ESRCH if pid is not a child of this
// process. If pid is a child and pidfd_open fails, returns -1 with pidfd_open's
// errno, which can itself be ESRCH. Once the kernel has reaped a child (SIGCHLD
// ignored or SA_NOCLDWAIT), another process or thread can take its pid. The
// check runs even when pidfd_open fails, because a thread that takes the pid
// makes pidfd_open fail with EINVAL, or ENOENT on newer kernels, not ESRCH. The
// check passes for any child of this process, including one created with
// CLONE_PARENT and an orphan reparented to it as PID 1 or a child subreaper,
// and for a process it traces with ptrace. If such a process takes the freed
// pid, this returns a pidfd for that process. The pidfd is opened before the
// check, because a pidfd stays tied to the process the pid named at the open.
// In the other order, the pid could change hands between a passing check and
// the open.
PONY_API int32_t ponyint_child_pidfd_open(int32_t pid) {
  int32_t fd = ponyint_pidfd_open(pid);
  int err = errno;

  if(!pid_is_child(pid))
  {
    if(fd >= 0)
      close(fd);

    errno = ESRCH;
    return -1;
  }

  errno = err;
  return fd;
}

#if !defined(SYS_clone3) && defined(__NR_clone3)
#  define SYS_clone3 __NR_clone3
#endif

#if defined(SYS_clone3) && !defined(PONY_TSAN_ENABLED)
// Defined locally so builds against headers with __NR_clone3 but without
// CLONE_PIDFD or struct clone_args compile. Matches Linux 5.3's
// CLONE_ARGS_SIZE_VER0 (64 bytes).
#  define PONY_CLONE_PIDFD 0x00001000ULL

struct pony_clone_args
{
  uint64_t __attribute__((aligned(8))) flags;
  uint64_t __attribute__((aligned(8))) pidfd;
  uint64_t __attribute__((aligned(8))) child_tid;
  uint64_t __attribute__((aligned(8))) parent_tid;
  uint64_t __attribute__((aligned(8))) exit_signal;
  uint64_t __attribute__((aligned(8))) stack;
  uint64_t __attribute__((aligned(8))) stack_size;
  uint64_t __attribute__((aligned(8))) tls;
};

pony_static_assert(sizeof(struct pony_clone_args) == 64,
  "pony_clone_args must match Linux CLONE_ARGS_SIZE_VER0");
#endif

static void kill_and_wait(pid_t pid)
{
  kill(pid, SIGKILL);
  int wstatus = 0;

  while((waitpid(pid, &wstatus, 0) < 0) && (errno == EINTR))
  {}
}

/**
 * Reports whether clone3 appears usable in this build and on this host.
 * Returns false when neither SYS_clone3 nor __NR_clone3 is defined, when
 * compiled under ThreadSanitizer, or when clone3 does not fail with EFAULT for
 * an invalid pointer and CLONE_ARGS_SIZE_VER0 (for example, on an older kernel
 * or under an errno-returning seccomp filter). A filter that returns EFAULT is
 * indistinguishable from the kernel rejecting the invalid pointer and makes
 * this function return true. Seccomp policies that trap (SECCOMP_RET_TRAP) or
 * kill (SECCOMP_RET_KILL) do not return an errno and are not detected as
 * unsupported here.
 */
PONY_API bool ponyint_clone3_supported()
{
#if defined(SYS_clone3) && !defined(PONY_TSAN_ENABLED)
  // Pass an address outside user space with CLONE_ARGS_SIZE_VER0 so the kernel
  // returns EFAULT before creating a process, even if page 0 is mapped.
  // Coupled with probe_addr in reject_clone3_valid_args in
  // test/libponyrt/lang/process.cc: both must use (uintptr_t)-1, or that
  // filter rejects the probe with err instead of letting it reach the kernel
  // for EFAULT.
  return (syscall(SYS_clone3, (void*)(uintptr_t)-1,
    sizeof(struct pony_clone_args)) < 0) && (errno == EFAULT);
#else
  return false;
#endif
}

/**
 * Forks with every blockable signal blocked, restores the parent's and child's
 * signal masks, resets signal dispositions in the child like
 * ponyint_child_fork, and writes a close-on-exec pidfd for the child to
 * *pidfd.
 *
 * When clone3 is used, the kernel creates the child and its pidfd atomically,
 * closing the pid-reuse window and ensuring an out-of-fd failure creates no
 * child. Raw clone3 bypasses pthread_atfork handlers, LD_PRELOAD fork
 * interceptors, glibc's child TID update, and the C library's reset of its own
 * locks and threads. So the child must make only async-signal-safe calls and
 * then execve or _exit. It must also not call a C library function that can
 * take one of the library's locks or wait for another thread. That rules out
 * sigaction for SIGABRT (use ponyint_child_sigaction) and close.
 *
 * If a non-conforming clone3 returns pid > 0 with fd < 0, this function checks
 * whether pid is still a child of this process, restores the signal mask, kills
 * and waits on the child if it was still a child (if the kernel reaps it after
 * the check, kill can reach whatever process took the pid), and returns -1 with
 * EBADF.
 *
 * Falls back to fork() + ponyint_child_pidfd_open() when neither SYS_clone3
 * nor __NR_clone3 is defined, when disabled under ThreadSanitizer (raw clone3
 * bypasses TSan's fork interceptor and can deadlock the child), when clone3
 * fails with ENOSYS, or when clone3 fails and ponyint_clone3_supported()
 * returns false. Under a seccomp policy that traps (SECCOMP_RET_TRAP) or kills
 * (SECCOMP_RET_KILL) the process, this function does not fall back. On the
 * fallback path, if ponyint_child_pidfd_open fails with ESRCH, this function
 * returns -1 without signaling the child (the child may have already run and
 * exited, or the child may still be running if pidfd_open itself returned
 * ESRCH). On any other error from ponyint_child_pidfd_open, this function
 * sends SIGKILL and blocks in waitpid before returning -1.
 *
 * Returns 0 in the child (*pidfd == -1), the child's pid (> 0) in the parent
 * (*pidfd >= 0), or -1 with errno set on failure (EINVAL if pidfd is NULL;
 * otherwise *pidfd == -1).
 */
PONY_API int32_t ponyint_child_fork_pidfd(int32_t* pidfd)
{
  if(pidfd == NULL)
  {
    errno = EINVAL;
    return -1;
  }

  *pidfd = -1;

  sigset_t all;
  sigset_t old;
  sigfillset(&all);
  pthread_sigmask(SIG_SETMASK, &all, &old);

#if defined(SYS_clone3) && !defined(PONY_TSAN_ENABLED)
  int fd = -1;
  struct pony_clone_args args;
  memset(&args, 0, sizeof(args));
  args.flags = PONY_CLONE_PIDFD;
  args.pidfd = (uint64_t)(uintptr_t)&fd;
  args.exit_signal = SIGCHLD;

  long r = syscall(SYS_clone3, &args, sizeof(args));

  if(r == 0)
  {
    child_reset_signals(&old);
    return 0;
  }

  if(r > 0)
  {
    pid_t pid = (pid_t)r;

    if(fd < 0)
    {
      bool is_child = pid_is_child((int32_t)pid);
      pthread_sigmask(SIG_SETMASK, &old, NULL);

      if(is_child)
        kill_and_wait(pid);

      errno = EBADF;
      return -1;
    }

    pthread_sigmask(SIG_SETMASK, &old, NULL);
    *pidfd = (int32_t)fd;
    return (int32_t)pid;
  }

  int err = errno;

  if((err != ENOSYS) && ponyint_clone3_supported())
  {
    pthread_sigmask(SIG_SETMASK, &old, NULL);
    errno = err;
    return -1;
  }
#endif

  pid_t pid = fork();

  if(pid == 0)
  {
    child_reset_signals(&old);
    return 0;
  }

  if(pid < 0)
  {
    int fork_err = errno;
    pthread_sigmask(SIG_SETMASK, &old, NULL);
    errno = fork_err;
    return -1;
  }

  int32_t opened = ponyint_child_pidfd_open((int32_t)pid);
  int open_err = errno;
  pthread_sigmask(SIG_SETMASK, &old, NULL);

  if(opened < 0)
  {
    // ESRCH means the pid is no longer our child, or pidfd_open itself
    // returned ESRCH for a live child (see ponyint_child_pidfd_open).
    // Otherwise send SIGKILL because a child can ignore SIGTERM and waitpid
    // blocks. If the kernel reaps the child after ponyint_child_pidfd_open
    // returns, kill can reach whatever process took the pid.
    if(open_err != ESRCH)
      kill_and_wait(pid);

    errno = open_err;
    return -1;
  }

  *pidfd = opened;
  return (int32_t)pid;
}

// The kernel's idtype for waitid on a pidfd. Older C library headers don't
// name it.
#define PONY_P_PIDFD ((idtype_t)3)

// Waits without blocking for a state change of the child that pidfd refers to.
// Returns its pid and stores a waitpid-style status in wstatus, returns 0 if it
// hasn't changed state, or returns -1 with errno set. A wait through the pidfd
// never collects another process that has taken the child's pid. Kernels
// before 5.4 reject the pidfd idtype with EINVAL, and a seccomp profile can
// reject it with EPERM or ENOSYS, errors waitid doesn't return otherwise. In
// those cases this falls back to waitpid on pid, which can collect such a
// process.
PONY_API int32_t ponyint_pidfd_wait(int32_t pidfd, int32_t pid,
  int32_t* wstatus)
{
  // The kernel also returns EINVAL for a negative pidfd. Report that as a bad
  // descriptor so it can't take the fallback.
  if(pidfd < 0)
  {
    errno = EBADF;
    return -1;
  }

  siginfo_t info;
  memset(&info, 0, sizeof(info));

  if(waitid(PONY_P_PIDFD, (id_t)pidfd, &info, WEXITED | WNOHANG) != 0)
  {
    if((errno == EINVAL) || (errno == EPERM) || (errno == ENOSYS))
      return (int32_t)waitpid((pid_t)pid, (int*)wstatus, WNOHANG);

    return -1;
  }

  if(info.si_pid == 0)
    return 0;

  switch(info.si_code)
  {
    case CLD_EXITED:
      *wstatus = (info.si_status & 0xff) << 8;
      break;

    case CLD_KILLED:
      *wstatus = info.si_status & 0x7f;
      break;

    case CLD_DUMPED:
      *wstatus = (info.si_status & 0x7f) | 0x80;
      break;

    // Without WSTOPPED, waitid still reports these for a child this process
    // traces.
    case CLD_STOPPED:
    case CLD_TRAPPED:
      *wstatus = ((info.si_status & 0xffff) << 8) | 0x7f;
      break;

    default:
      errno = EINVAL;
      return -1;
  }

  return (int32_t)info.si_pid;
}

#if !defined(SYS_pidfd_send_signal) && defined(__NR_pidfd_send_signal)
#  define SYS_pidfd_send_signal __NR_pidfd_send_signal
#endif

// Sends sig through pidfd. Fails with ENOSYS when pidfd_send_signal is
// unavailable or blocked, for example by a seccomp profile that rejects it with
// EPERM or another errno. A returned EPERM means the target refuses the signal.
PONY_API int32_t ponyint_pidfd_send_signal(int32_t pidfd, uint32_t sig) {
#ifdef SYS_pidfd_send_signal
  if(syscall(SYS_pidfd_send_signal, pidfd, (int)sig, NULL, 0u) == 0)
    return 0;

  int err = errno;

  // A seccomp filter rejects the call before the kernel looks at the fd, so
  // the same call with no valid fd fails with EBADF only if the syscall runs.
  if((syscall(SYS_pidfd_send_signal, -1, (int)sig, NULL, 0u) < 0) &&
    (errno != EBADF))
    err = ENOSYS;

  errno = err;
  return -1;
#else
  (void)pidfd;
  (void)sig;
  errno = ENOSYS;
  return -1;
#endif
}
#endif

#ifdef PLATFORM_IS_WINDOWS

#include <fcntl.h>

#include "../mem/pool.h"
#include <pony.h>
#include <string.h>



/**
 * Create an anonymous pipe for communicating with another (most likely child)
 * process. Create and return C FDs for the handles and return those via the
 * uint32 ptrs provided. The outgoing flag determines whether the pipe handles
 * will be oriented for outgoing (near=write) or incoming (near=read).
 * Return true if OK, false if not.
 *
 * This MS Doc is the most generally useful reference on working with
 * child processes and pipes:
 *   https://docs.microsoft.com/en-us/windows/desktop/procthread/creating-a-child-process-with-redirected-input-and-output
 *
 * Also useful is that anonymous pipes (for child processes in/out/err) are
 * just named pipes with special names, and can use the same functions:
 *   https://msdn.microsoft.com/en-us/library/windows/desktop/aa365787(v=vs.85).aspx
 */
PONY_API uint32_t ponyint_win_pipe_create(uint32_t* near_fd, uint32_t* far_fd, bool outgoing) {
    HANDLE read_hnd;
    HANDLE write_hnd;
    // A stated buffer size. A write to a PIPE_NOWAIT pipe writes all of the
    // request or none of it, so a write larger than the buffer writes nothing
    // (unless a reader is blocked in a read to hand it to, which a peeking
    // reader is not). _Pipe.write caps each write to this size through
    // _WindowsPipeLen.write, so a write that would not fit becomes writes that
    // do. The 65536 there and here must match.
    //
    // With no security attributes, neither end is inheritable.
    if (!CreatePipe(&read_hnd, &write_hnd, NULL, 65536)) {
        return false;
    }

    DWORD mode = PIPE_READMODE_BYTE | PIPE_NOWAIT;
    if (outgoing) {
        SetNamedPipeHandleState(write_hnd, &mode, NULL, NULL);
        *near_fd = _open_osfhandle((intptr_t)write_hnd, _O_NOINHERIT);
        *far_fd = _open_osfhandle((intptr_t)read_hnd, _O_NOINHERIT);
    } else {
        SetNamedPipeHandleState(read_hnd, &mode, NULL, NULL);
        *near_fd = _open_osfhandle((intptr_t)read_hnd, _O_NOINHERIT);
        *far_fd = _open_osfhandle((intptr_t)write_hnd, _O_NOINHERIT);
    }
    return true;
}

// Makes each handle inheritable and saves its earlier flags in `saved`.
// Returns false if any of them can't be made inheritable.
static bool make_inheritable(HANDLE handles[3], DWORD saved[3])
{
    bool all = true;

    for (int i = 0; i < 3; i++) {
        saved[i] = 0;

        if (!GetHandleInformation(handles[i], &saved[i]) ||
            !SetHandleInformation(handles[i], HANDLE_FLAG_INHERIT,
              HANDLE_FLAG_INHERIT))
            all = false;
    }

    return all;
}

static void restore_inheritance(HANDLE handles[3], DWORD saved[3])
{
    for (int i = 0; i < 3; i++)
        SetHandleInformation(handles[i], HANDLE_FLAG_INHERIT,
          saved[i] & HANDLE_FLAG_INHERIT);
}

/**
 * Create a Windows child process given an app name, a command line, and
 * environment variable list, and the three std file FDs.
 * Return the Windows Handle of the new process, which always fits in a size_t.
 * On failure, return 0, set *error_code to the Windows error, and set
 * *error_message to a pony_alloc'd, null-terminated description, or leave it
 * unchanged if Windows has none.
 */
PONY_API size_t ponyint_win_process_create(
    char* appname,
    char* cmdline,
    char* envp,
    char* wdir,
    uint32_t stdin_fd,
    uint32_t stdout_fd,
    uint32_t stderr_fd,
    uint32_t* error_code,
    char** error_message)
{
    STARTUPINFOEXA si;
    ZeroMemory(&si, sizeof(si));
    si.StartupInfo.cb = sizeof(si);
    si.StartupInfo.dwFlags |= STARTF_USESTDHANDLES;
    si.StartupInfo.hStdInput = (HANDLE) _get_osfhandle(stdin_fd);
    si.StartupInfo.hStdOutput = (HANDLE) _get_osfhandle(stdout_fd);
    si.StartupInfo.hStdError = (HANDLE) _get_osfhandle(stderr_fd);

    // The child inherits only these three handles. Without
    // PROC_THREAD_ATTRIBUTE_HANDLE_LIST, it inherits every inheritable handle
    // the program has open. The list takes only inheritable handles, so the
    // three are inheritable only around CreateProcessA.
    HANDLE inherit[3] = {
        si.StartupInfo.hStdInput,
        si.StartupInfo.hStdOutput,
        si.StartupInfo.hStdError
    };

    SIZE_T attr_size = 0;
    InitializeProcThreadAttributeList(NULL, 1, 0, &attr_size);
    const SIZE_T attr_alloc_size = attr_size;
    si.lpAttributeList =
        (LPPROC_THREAD_ATTRIBUTE_LIST)ponyint_pool_alloc_size(attr_alloc_size);

    BOOL success =
        InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &attr_size);
    bool initialized = success;

    DWORD saved[3];
    bool made_inheritable = false;

    if (success) {
        success = make_inheritable(inherit, saved);
        made_inheritable = true;
    }

    if (success) {
        success = UpdateProcThreadAttribute(si.lpAttributeList, 0,
            PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherit, sizeof(inherit), NULL,
            NULL);
    }

    PROCESS_INFORMATION pi;
    ZeroMemory(&pi, sizeof(pi));

    if (success) {
        success = CreateProcessA(
            appname,
            cmdline,     // command line
            NULL,        // process security attributes
            NULL,        // primary thread security attributes
            TRUE,        // inherit the handles in the attribute list
            EXTENDED_STARTUPINFO_PRESENT, // creation flags
            envp,        // environment to use
            wdir,        // current directory of the process
            &si.StartupInfo, // STARTUPINFOEXA pointer
            &pi);        // receives PROCESS_INFORMATION
    }

    DWORD last_error = success ? 0 : GetLastError();

    if (made_inheritable)
        restore_inheritance(inherit, saved);

    if (initialized)
        DeleteProcThreadAttributeList(si.lpAttributeList);

    ponyint_pool_free_size(attr_alloc_size, si.lpAttributeList);

    if (success) {
        // Close the thread handle now as we don't need access to it
        CloseHandle(pi.hThread);
        *error_code = 0;
        return (size_t) pi.hProcess;
    } else {
        *error_code = last_error;

        // FormatMessageA allocates with LocalAlloc.
        char* message = NULL;
        DWORD len = FormatMessageA(FORMAT_MESSAGE_ALLOCATE_BUFFER
            | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
            NULL, *error_code, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
            (LPSTR)&message, 0, NULL);

        if (len > 0 && message != NULL) {
            char* copy = (char*)pony_alloc(pony_ctx(), (size_t)len + 1);
            memcpy(copy, message, (size_t)len);
            copy[len] = '\0';
            *error_message = copy;
        }

        if (message != NULL)
            LocalFree(message);

        return 0;  // Null handle return on non-success.
    }
}

/**
 * Report a Windows child's exit status without blocking. Does not close the
 * process handle: the asio backend registers a wait on that handle for the
 * exit event, and the handle is closed once, later, when that wait is
 * unregistered (see the process module's exit-source teardown). Closing it
 * here while the wait is registered is undefined behavior.
 *
 * WaitForSingleObject with a zero timeout is the non-blocking poll:
 * WAIT_OBJECT_0 means the child has exited, so a real exit code of 259 is not
 * confused with the STILL_ACTIVE that GetExitCodeProcess returns for a running
 * process; WAIT_TIMEOUT means it is still running.
 *
 * Return values:
 *   0: exited; read the exit code from exit_code_ptr.
 *   1: still running.
 *  -1: error waiting or reading the exit code. A fixed sentinel, never a raw
 *      Windows error code, so an error can never collide with the 1 that means
 *      still-running.
 */
PONY_API int32_t ponyint_win_process_wait(size_t hProcess, int32_t* exit_code_ptr)
{
    switch (WaitForSingleObject((HANDLE)hProcess, 0))
    {
        case WAIT_OBJECT_0: // process exited
            if (GetExitCodeProcess((HANDLE)hProcess, (DWORD*)exit_code_ptr) == 0)
                return -1;
            return 0;
        case WAIT_TIMEOUT: // process is still running
            return 1;
        default: // WAIT_ABANDONED (shouldn't happen to a process), WAIT_FAILED
            return -1;
    }
}

/**
 * Terminate a Windows process. Return 0 if OK, otherwise the Windows error
 * code.
 */
PONY_API int32_t ponyint_win_process_kill(size_t hProcess)
{
    if (TerminateProcess((HANDLE) hProcess, 0)) {
        return 0;
    } else {
        return GetLastError();
    }
}
#endif // PLATFORM_IS_WINDOWS

PONY_EXTERN_C_END
