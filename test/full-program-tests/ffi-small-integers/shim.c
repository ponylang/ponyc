#include "export.h"
#include <stdarg.h>

struct point { double x; };

int32_t return_i8(int8_t x) { return x; }
uint32_t return_u8(uint8_t x) { return x; }
int32_t return_i16(int16_t x) { return x; }
uint32_t return_u16(uint16_t x) { return x; }
uint32_t return_bool(bool x) { return x; }
int32_t return_by_value(struct point p, int8_t x) { (void)p; return x; }

int32_t return_variadic(int32_t count, ...)
{
  va_list args;
  va_start(args, count);
  int x = va_arg(args, int);
  va_end(args);
  return x;
}

void* return_pointer(void) { return (void*)return_i8; }

int32_t call_i8(int8_t (*f)(uint32_t), uint32_t x) { return f(x); }
uint32_t call_u16(uint16_t (*f)(uint32_t), uint32_t x) { return f(x); }
uint32_t call_bool(bool (*f)(uint32_t), uint32_t x) { return f(x); }

typedef int8_t (*method_i8_fn)(void*);

int32_t call_method_i8(void* receiver, ...)
{
  va_list args;
  va_start(args, receiver);
  method_i8_fn f = va_arg(args, method_i8_fn);
  va_end(args);
  return f(receiver);
}

int32_t call_export_i8(uint32_t x) { return Cut_i8(x); }
uint32_t call_export_u16(uint32_t x) { return Cut_u16(x); }
