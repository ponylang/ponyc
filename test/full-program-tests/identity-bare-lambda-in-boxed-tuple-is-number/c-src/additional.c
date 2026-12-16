#include <stddef.h>

#ifdef _MSC_VER
#  define EXPORT_SYMBOL __declspec(dllexport)
#else
#  define EXPORT_SYMBOL
#endif

typedef int (*identitytest_fn)(void);

EXPORT_SYMBOL identitytest_fn identitytest_null_fn(void)
{
  return NULL;
}
