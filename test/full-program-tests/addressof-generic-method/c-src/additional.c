#include <stdarg.h>

#ifdef _MSC_VER
#  define EXPORT_SYMBOL __declspec(dllexport)
#else
#  define EXPORT_SYMBOL
#endif

typedef int (*method_fn)(void* self, int value);
typedef double (*float_method_fn)(void* self, double value);
typedef int (*bare_fn)(int value);

EXPORT_SYMBOL int addressof_generic_call_method(void* self, int value,
  ...)
{
  va_list args;
  va_start(args, value);
  method_fn fn = va_arg(args, method_fn);
  va_end(args);
  return fn(self, value);
}

EXPORT_SYMBOL double addressof_generic_call_float_method(void* self,
  double value, ...)
{
  va_list args;
  va_start(args, value);
  float_method_fn fn = va_arg(args, float_method_fn);
  va_end(args);
  return fn(self, value);
}

EXPORT_SYMBOL int addressof_generic_call_bare(bare_fn fn, int value)
{
  return fn(value);
}
