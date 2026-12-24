#include <stdint.h>

#define STRING2(x) #x
#define STRING(x) STRING2(x)

// This label doesn't change the method's symbol.
int32_t Lib_same_label(void)
  __asm__(STRING(__USER_LABEL_PREFIX__) "Lib_same_label");

#include "export.h"

static int32_t private_same_label(void)
  __asm__(STRING(__USER_LABEL_PREFIX__) "Lib_same_label");
static int32_t private_same_label(void) { return 7; }

int32_t from_same_label(void)
{
  return Lib_same_label() + private_same_label();
}
