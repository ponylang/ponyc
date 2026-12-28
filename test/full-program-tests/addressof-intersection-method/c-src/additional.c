#include <stdarg.h>

#ifdef _MSC_VER
#  define EXPORT_SYMBOL __declspec(dllexport)
#else
#  define EXPORT_SYMBOL
#endif

typedef int (*method_fn)(void* self, void* value);

EXPORT_SYMBOL int addressof_intersection_call(void* self, void* value,
  ...)
{
  va_list args;
  va_start(args, value);
  method_fn fn = va_arg(args, method_fn);
  va_end(args);
  return fn(self, value);
}
