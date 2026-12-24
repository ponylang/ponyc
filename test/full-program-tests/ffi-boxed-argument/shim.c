#include <stdint.h>
#include <stdarg.h>

struct point { double x; double y; };

void* boxed_any(void* p) { return p; }
void* boxed_or_none(void* p) { return p; }
int64_t boxed_union(int64_t p) { return p; }
void* boxed_trait(void* p) { return p; }
void* boxed_variadic(void* p, ...) { return p; }
void* boxed_extra(int n, ...)
{
  va_list args;
  va_start(args, n);
  void* extra = va_arg(args, void*);
  va_end(args);
  return extra;
}
void* boxed_by_value(struct point s, void* p) { (void)s; return p; }
