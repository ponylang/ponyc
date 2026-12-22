#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct point { double x; double y; };

int64_t union_i64(int64_t x) { return x + 1; }
int32_t union_i32(int32_t x) { return x + 1; }
uint8_t union_u8(uint8_t x) { return (uint8_t)(x + 1); }
float union_f32(float x) { return x + 1; }
double union_f64(double x) { return x + 1; }
bool union_bool(bool x) { return !x; }
int64_t union_second(uint8_t a, int64_t b) { return a + b; }
int64_t union_variadic(int64_t x, ...)
{
  va_list args;
  va_start(args, x);
  int extra = va_arg(args, int);
  va_end(args);
  return x + extra;
}
double union_by_value(struct point p, double k) { return p.x + p.y + k; }
int32_t union_by_value_i32(struct point p, int32_t k)
{
  return (int32_t)(p.x + p.y) + k;
}
size_t address(void* p) { return (size_t)p; }
size_t address_variadic(void* p, ...)
{
  va_list args;
  va_start(args, p);
  int extra = va_arg(args, int);
  va_end(args);
  return (size_t)p + (size_t)extra;
}
