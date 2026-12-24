#include <errno.h>
#define linux 1
#define paren )
#include "export.h"

int64_t call_keywords(void* names)
{
  return Names_keywords(names, 1, 2, 3);
}

int64_t call_types(void* names)
{
  return Names_types(names, 1, 2, 3, 4);
}

int64_t call_receiver(void* names)
{
  return Names_receiver(names, 1, 2);
}

double call_macros(void* names)
{
  return Names_macros(names, 1.0, 2.0, 3.0);
}
