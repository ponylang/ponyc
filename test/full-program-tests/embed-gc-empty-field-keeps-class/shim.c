#include <stddef.h>
#include <stdint.h>

/* Reads the 32-bit value that ends `back` bytes before p, the way C code
   reads a holder's field through a pointer to the holder's trailing member.
   There is one function for each Pony type the tests pass as p. */

uint32_t peek_u32_before_z(const char* p, size_t back)
{
  return *(const uint32_t*)(p - back);
}

uint32_t peek_u32_before_b(const char* p, size_t back)
{
  return *(const uint32_t*)(p - back);
}
