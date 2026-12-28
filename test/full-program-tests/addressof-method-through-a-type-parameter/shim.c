#include <stdarg.h>
#include <stdint.h>

typedef uint8_t (*pointer_to_u8_fn)(void*);
typedef void* (*u8_to_pointer_fn)(uint8_t);
typedef void* (*method_u8_to_pointer_fn)(void*, uint8_t);
typedef uint64_t (*u8_to_u64_fn)(uint8_t);
typedef uint64_t (*method_u8_to_u64_fn)(void*, uint8_t);

uint8_t call_bare_pointer_to_u8(void* x, ...)
{
  va_list args;
  va_start(args, x);
  pointer_to_u8_fn fn = va_arg(args, pointer_to_u8_fn);
  va_end(args);
  return fn(x);
}

void* call_bare_u8_to_pointer(uint32_t x, ...)
{
  va_list args;
  va_start(args, x);
  u8_to_pointer_fn fn = va_arg(args, u8_to_pointer_fn);
  va_end(args);
  return fn((uint8_t)x);
}

void* call_u8_to_pointer(void* self, uint32_t x, ...)
{
  va_list args;
  va_start(args, x);
  method_u8_to_pointer_fn fn = va_arg(args, method_u8_to_pointer_fn);
  va_end(args);
  return fn(self, (uint8_t)x);
}

uint64_t call_bare_u8_to_u64(uint32_t x, ...)
{
  va_list args;
  va_start(args, x);
  u8_to_u64_fn fn = va_arg(args, u8_to_u64_fn);
  va_end(args);
  return fn((uint8_t)x);
}

uint64_t call_u8_to_u64(void* self, uint32_t x, ...)
{
  va_list args;
  va_start(args, x);
  method_u8_to_u64_fn fn = va_arg(args, method_u8_to_u64_fn);
  va_end(args);
  return fn(self, (uint8_t)x);
}
