#include "export.h"

#define STRING2(x) #x
#define STRING(x) STRING2(x)

// The label is the method's symbol.
static int32_t private_label(void)
  __asm__(STRING(__USER_LABEL_PREFIX__) "Lib_label");
static int32_t private_label(void) { return 7; }

int32_t from_label(void) { return Lib_label() + private_label(); }
