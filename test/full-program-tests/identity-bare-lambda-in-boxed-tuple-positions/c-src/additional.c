#include <stdint.h>

#ifdef _MSC_VER
#  define EXPORT_SYMBOL __declspec(dllexport)
#else
#  define EXPORT_SYMBOL
#endif

typedef int (*identitytest_fn)(void);

// The address of a function, for a caller that declares a data pointer.
EXPORT_SYMBOL void* identitytest_position_fn_as_pointer(identitytest_fn fn)
{
  return (void*)(uintptr_t)fn;
}
