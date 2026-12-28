#ifndef lang_process_h
#define lang_process_h

#include <platform.h>

PONY_EXTERN_C_BEGIN

#ifdef PLATFORM_IS_WINDOWS

PONY_API uint32_t ponyint_win_pipe_create(uint32_t* near_fd, uint32_t* far_fd,
    bool outgoing);

PONY_API size_t ponyint_win_process_create(char* appname, char* cmdline,
    char* envp, char* wdir, uint32_t stdin_fd, uint32_t stdout_fd,
    uint32_t stderr_fd, uint32_t* error_code, char** error_msg);

PONY_API int32_t ponyint_win_process_wait(size_t hProcess, int32_t* exit_code_ptr);

PONY_API int32_t ponyint_win_process_kill(size_t hProcess);

#elif defined(PLATFORM_IS_POSIX_BASED)

PONY_API int32_t ponyint_wnohang();
PONY_API int32_t ponyint_child_fork();

struct sigaction;

/**
 * sigaction() for a child between fork and execve. On Linux, except under
 * ThreadSanitizer, a call for SIGABRT doesn't take the C library's lock, which
 * can stay locked for good in a child from a raw clone3. For SIGABRT, *old has
 * only the handler and the flags, and the mask in *action is ignored. A handler
 * set for SIGABRT must not run: replace it with SIG_DFL or SIG_IGN before
 * SIGABRT is unblocked.
 */
int ponyint_child_sigaction(int sig, const struct sigaction* action,
  struct sigaction* old);

PONY_API int32_t ponyint_child_fd_limit();

PONY_API int32_t ponyint_child_close_fds(uint32_t err_fd, int32_t fd_limit);

PONY_API int32_t ponyint_child_dup_std_fds(uint32_t in_fd, uint32_t out_fd,
  uint32_t err_out_fd, uint32_t err_pipe);

#ifdef PLATFORM_IS_LINUX

#if defined(USE_THREAD_SANITIZER) || defined(__SANITIZE_THREAD__)
#  define PONY_TSAN_ENABLED 1
#elif defined(__has_feature)
#  if __has_feature(thread_sanitizer)
#    define PONY_TSAN_ENABLED 1
#  endif
#endif

PONY_API bool ponyint_clone3_supported();

PONY_API int32_t ponyint_child_fork_pidfd(int32_t* pidfd);

PONY_API int32_t ponyint_pidfd_open(int32_t pid);

PONY_API int32_t ponyint_child_pidfd_open(int32_t pid);

PONY_API int32_t ponyint_pidfd_send_signal(int32_t pidfd, uint32_t sig);

PONY_API int32_t ponyint_pidfd_wait(int32_t pidfd, int32_t pid,
  int32_t* wstatus);

#endif

#endif

PONY_EXTERN_C_END

#endif
