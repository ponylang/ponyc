#include <stddef.h>
#include <stdint.h>

/* Reads the 64-bit value that ends `back` bytes before p, the way C code
   reads a holder's field through a pointer to the holder's trailing member.
   There is one function for each Pony type the tests pass as p. */

uint64_t peek_u64_before_z(const char* p, size_t back)
{
  return *(const uint64_t*)(p - back);
}
