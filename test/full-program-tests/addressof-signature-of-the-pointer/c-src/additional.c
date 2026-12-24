#include <stdint.h>

#ifdef _MSC_VER
#  define EXPORT_SYMBOL __declspec(dllexport)
#else
#  define EXPORT_SYMBOL
#endif

// Each function calls `fn` with the signature in the type of the function
// pointer.
EXPORT_SYMBOL uint64_t addressof_signature_number(void* self, void* fn)
{
  return ((uint64_t (*)(void*))fn)(self);
}

EXPORT_SYMBOL void* addressof_signature_object(void* self, void* fn)
{
  return ((void* (*)(void*))fn)(self);
}

EXPORT_SYMBOL void* addressof_signature_bare(void* fn)
{
  return ((void* (*)(void))fn)();
}
