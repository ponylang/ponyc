#include <stdarg.h>

#ifdef _MSC_VER
#  define EXPORT_SYMBOL __declspec(dllexport)
#else
#  define EXPORT_SYMBOL
#endif

typedef int (*codegentest_ccallback_fn)(void* self, int value);

EXPORT_SYMBOL int codegentest_ccallback(void* self, int value, ...)
{
  va_list args;
  va_start(args, value);
  codegentest_ccallback_fn cb = va_arg(args, codegentest_ccallback_fn);
  va_end(args);
  return cb(self, value);
}

EXPORT_SYMBOL int codegentest_ccallback_fixed(void* self,
  codegentest_ccallback_fn cb, int value)
{
  return cb(self, value);
}
