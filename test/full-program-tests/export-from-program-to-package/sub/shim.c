#include "p_program_export.h"

int64_t sub_from_c(void* adder, int64_t x)
{
  return p_program_Adder_add(adder, x);
}
