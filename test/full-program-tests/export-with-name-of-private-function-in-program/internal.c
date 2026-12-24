#include <stdint.h>

__attribute__((internal_linkage))
int32_t Lib_internal(void) { return 7; }

#include "export.h"

int32_t from_internal(void) { return Lib_internal(); }
