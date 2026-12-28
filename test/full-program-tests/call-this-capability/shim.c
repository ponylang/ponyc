#include <stdarg.h>
#include <stdint.h>

typedef int32_t (*compare_fn)(void*, void*);

int32_t call_compare(void* self, void* h, ...)
{
  va_list args;
  va_start(args, h);
  compare_fn compare = va_arg(args, compare_fn);
  va_end(args);
  return compare(self, h);
}
