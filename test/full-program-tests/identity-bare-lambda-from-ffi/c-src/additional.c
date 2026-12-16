#include <stdint.h>

#ifdef _MSC_VER
#  define EXPORT_SYMBOL __declspec(dllexport)
#else
#  define EXPORT_SYMBOL
#endif

typedef int (*identitytest_fn)(void);
typedef int (*identitytest_other_fn)(unsigned char);

static int one(void)
{
  return 1;
}

static int two(void)
{
  return 2;
}

EXPORT_SYMBOL identitytest_fn identitytest_one(void)
{
  return one;
}

EXPORT_SYMBOL identitytest_fn identitytest_two(void)
{
  return two;
}

// The address of `one`, for a caller that declares another function type.
EXPORT_SYMBOL identitytest_other_fn identitytest_one_as_other(void)
{
  return (identitytest_other_fn)(void (*)(void))one;
}

EXPORT_SYMBOL void* identitytest_one_as_pointer(void)
{
  return (void*)(uintptr_t)one;
}
