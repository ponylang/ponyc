#include <stdarg.h>
#include <stdint.h>

#ifdef _MSC_VER
#  define EXPORT_SYMBOL __declspec(dllexport)
#else
#  define EXPORT_SYMBOL
#endif

// Each function calls `fn` with the signature in the type of the function
// pointer.
EXPORT_SYMBOL uint64_t addressof_signature_number(void* self, ...)
{
  va_list args;
  va_start(args, self);
  void* fn = va_arg(args, void*);
  va_end(args);
  return ((uint64_t (*)(void*))fn)(self);
}

EXPORT_SYMBOL void* addressof_signature_object(void* self, ...)
{
  va_list args;
  va_start(args, self);
  void* fn = va_arg(args, void*);
  va_end(args);
  return ((void* (*)(void*))fn)(self);
}

EXPORT_SYMBOL void* addressof_signature_bare(void* fn)
{
  return ((void* (*)(void))fn)();
}

EXPORT_SYMBOL uint64_t addressof_signature_word(uint64_t (*fn)(uint64_t),
  uint64_t n)
{
  return fn(n);
}
