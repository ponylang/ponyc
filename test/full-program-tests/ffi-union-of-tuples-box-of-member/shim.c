#include <stdint.h>

typedef struct
{
  uint64_t by;
} shift_t;

void* same(void* x)
{
  return x;
}

void* same_by_value(shift_t s, void* x)
{
  (void)s;
  return x;
}
