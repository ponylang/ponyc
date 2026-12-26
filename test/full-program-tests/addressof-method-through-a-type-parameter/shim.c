#include <stdint.h>

uint8_t call_bare_pointer_to_u8(uint8_t (*fn)(void*), void* x)
{
  return fn(x);
}

void* call_bare_u8_to_pointer(void* (*fn)(uint8_t), uint8_t x)
{
  return fn(x);
}

void* call_u8_to_pointer(void* self, void* (*fn)(void*, uint8_t), uint8_t x)
{
  return fn(self, x);
}

uint64_t call_bare_u8_to_u64(uint64_t (*fn)(uint8_t), uint8_t x)
{
  return fn(x);
}

uint64_t call_u8_to_u64(void* self, uint64_t (*fn)(void*, uint8_t), uint8_t x)
{
  return fn(self, x);
}
