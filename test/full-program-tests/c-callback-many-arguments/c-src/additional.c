#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>

#ifdef _MSC_VER
#  define EXPORT_SYMBOL __declspec(dllexport)
#else
#  define EXPORT_SYMBOL
#endif

typedef int64_t (*ints_fn)(void*, int64_t, int64_t, int64_t, int64_t, int64_t,
  int64_t, int64_t, int64_t, int64_t, int64_t, int64_t, int64_t);

typedef int8_t (*small_fn)(void*, int64_t, int64_t, int64_t, int64_t, int64_t,
  int64_t, int64_t, int8_t, uint8_t, int16_t, bool);

typedef double (*floats_fn)(void*, double, double, double, double, double,
  double, double, double, double, double, float);

typedef int64_t (*mixed_fn)(void*, int64_t, double, int64_t, double, int64_t,
  double, int64_t, double, int64_t, double, int64_t, double, int64_t, double,
  int64_t, double, int64_t, double, int64_t);

EXPORT_SYMBOL int64_t codegentest_many_ints(void* self, ...)
{
  va_list args;
  va_start(args, self);
  ints_fn cb = va_arg(args, ints_fn);
  va_end(args);
  return cb(self, 1, 2, 3, 4, 5, 6, 7, 10, 3, 6, 4, 3);
}

EXPORT_SYMBOL int64_t codegentest_many_small(void* self, ...)
{
  va_list args;
  va_start(args, self);
  small_fn cb = va_arg(args, small_fn);
  va_end(args);
  return cb(self, 1, 2, 3, 4, 5, 6, 7, -3, 200, -300, true);
}

EXPORT_SYMBOL int64_t codegentest_many_floats(void* self, ...)
{
  va_list args;
  va_start(args, self);
  floats_fn cb = va_arg(args, floats_fn);
  va_end(args);
  return (int64_t)cb(self, 1, 2, 3, 4, 5, 6, 7, 8, 10, 3, 2);
}

EXPORT_SYMBOL int64_t codegentest_many_mixed(void* self, ...)
{
  va_list args;
  va_start(args, self);
  mixed_fn cb = va_arg(args, mixed_fn);
  va_end(args);
  return cb(self, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 10, 8, 3, 1, 3);
}
