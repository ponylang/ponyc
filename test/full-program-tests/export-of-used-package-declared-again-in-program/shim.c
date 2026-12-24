#include "export.h"
#include "p_lib_export.h"

int32_t Own_f(void);
int32_t p_lib_Calc_go(void);

int32_t from_c(void) { return Own_f() + p_lib_Calc_go(); }
