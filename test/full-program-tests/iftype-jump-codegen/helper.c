#include <stdint.h>

typedef struct
{
  int32_t a;
  int32_t b;
} pair_t;

pair_t iftype_jump_make_pair(int32_t x)
{
  pair_t p = { x, x + 1 };
  return p;
}
