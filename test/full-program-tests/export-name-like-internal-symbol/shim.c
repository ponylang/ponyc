#include "export.h"
#include "p_lib_export.h"

int64_t call_mul(int64_t x, int64_t y) { return Math_val_add_www(x, y); }

int64_t call_scale(int64_t x) { return Math_inc_ww(x); }

int64_t call_count(void* counter) { return Counter_box_count_w(counter); }

int64_t call_lib_mul(int64_t x, int64_t y)
{
  return p_lib_Math_val_add_www(x, y);
}

int64_t call_lib_bare(int64_t x)
{
  return p_lib_Bare_go(x) + p_lib_GenericBare_u8_val(x) + 1;
}
