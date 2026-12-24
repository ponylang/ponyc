#include "p_mylib_export.h"

int64_t add_from_c(void* adder, int64_t x)
{
  return p_mylib_Adder_add(adder, x);
}
