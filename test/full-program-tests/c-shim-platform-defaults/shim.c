// ponyc has to compile this like the system's C compiler does.

#if defined(__APPLE__)
// This comes before every include, because one of them can define the macros.
#if TARGET_OS_OSX
int has_target_macros(void) { return 1; }
#else
int has_target_macros(void) { return 0; }
#endif
#endif

#include <errno.h>
#include <math.h>

int char_is_as_in_c_libraries(void)
{
#if (defined(__arm__) || defined(__aarch64__) || defined(__riscv)) && \
  !defined(__APPLE__) && !defined(_WIN32)
  return (char)-1 > 0;
#else
  return (char)-1 < 0;
#endif
}

int math_sets_errno(double x)
{
#if defined(__GLIBC__) || defined(_WIN32)
  errno = 0;
  double logarithm = log(x);
  int log_error = errno;
  errno = 0;
  // Without optimization, only this one depends on how the file is compiled.
  double root = sqrt(x);
  return (log_error == EDOM) && (errno == EDOM) && (logarithm != logarithm) &&
    (root != root);
#else
  return x < 0;
#endif
}

// clang defines __CET__ as 1 for code that only has the instructions for
// indirect branch tracking.
int branch_tracking_is_the_systems(void)
{
#if defined(__CET__)
  int cet = __CET__;
#else
  int cet = 0;
#endif

#if defined(__OpenBSD__) && defined(__x86_64__)
  return cet == 1;
#else
  return cet == 0;
#endif
}

// clang defines __SSP__ for level 1 of its stack protector, which is Apple's,
// and __SSP_STRONG__ for level 2, which is OpenBSD's.
int stack_protector_is_the_systems(void)
{
#if defined(__SSP__)
  int level = 1;
#elif defined(__SSP_STRONG__)
  int level = 2;
#else
  int level = 0;
#endif

#if defined(__APPLE__)
  return level == 1;
#elif defined(__OpenBSD__)
  return level == 2;
#else
  return level == 0;
#endif
}

#if defined(__APPLE__)
#include <dispatch/dispatch.h>

int runs_blocks(void)
{
  __block int result = 0;
  dispatch_sync(dispatch_get_global_queue(DISPATCH_QUEUE_PRIORITY_DEFAULT, 0),
    ^{ result = 1; });
  return result;
}
#endif
