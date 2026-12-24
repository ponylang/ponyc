#include "export.h"
#include "p_lib_export.h"
#include "offset.h"

int64_t sum_from_c(void)
{
  return Calc_go(0) + p_lib_Calc_go(0) + OFFSET;
}
