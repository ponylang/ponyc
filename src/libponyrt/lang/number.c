#include <platform.h>
#include <errno.h>
#include <math.h>
#include <stdlib.h>

PONY_EXTERN_C_BEGIN

// Reads a number from the len bytes at s. A null byte must follow them, and len
// must not be 0. Returns false if the number doesn't end at that null byte, or
// if its magnitude is too large for the type. A number too close to zero for the
// type isn't an error: the result is the closest value, which can be 0.
PONY_API bool ponyint_strtof(const char* s, size_t len, float* result)
{
  char* end;
  errno = 0;
  *result = strtof(s, &end);
  return (end == s + len) && ((errno == 0) || !isinf(*result));
}

PONY_API bool ponyint_strtod(const char* s, size_t len, double* result)
{
  char* end;
  errno = 0;
  *result = strtod(s, &end);
  return (end == s + len) && ((errno == 0) || !isinf(*result));
}

PONY_EXTERN_C_END
