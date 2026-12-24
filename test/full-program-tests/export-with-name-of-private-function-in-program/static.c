#include <stdint.h>

static inline
int32_t Lib_static(void) { return 7; }

#include "export.h"

int32_t from_static(void) { return Lib_static(); }
