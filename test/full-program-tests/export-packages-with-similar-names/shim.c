#include "p_util_export.h"
#include "p_again_export.h"
#include "p_dash_export.h"
#include "p_name_x_export.h"

int64_t sum_from_c(void)
{
  // A function has to work as a pointer too.
  int64_t (*volatile again)(int64_t) = p_again_Calc_go;

  return p_util_Calc_go(0) + again(0) +
    p_dash_Dash_go(0) + p_name_x_Underscore_go(0) +
    p_name_x_Underscore_long_name_long_name_long_name_long_name_long_name_long_name_long_name_long_name_long_name_long_name_long_name_long_name_long_name_long_name_long_name_long_name_long_name_long_name_long_name_long_name_long_name_long_name_long_name_long_name_long_name_long_name_long_name_long_name_long_name_long_name_end(0);
}
