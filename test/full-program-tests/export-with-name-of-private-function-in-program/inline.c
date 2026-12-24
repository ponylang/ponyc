#include <stdint.h>

// This definition is only for inlining, so it isn't in the object file.
extern inline __attribute__((gnu_inline))
int32_t Lib_inline(void) { return 7; }

#include "export.h"

int32_t from_inline(void) { return Lib_inline(); }
