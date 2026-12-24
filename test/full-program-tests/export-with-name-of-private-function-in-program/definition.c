// These definitions aren't private to this file. If ponyc didn't report the
// other files, the linker would report these.
#include "export.h"

int32_t Lib_definition(void) { return 7; }

inline int32_t Lib_c99(void) { return 7; }
