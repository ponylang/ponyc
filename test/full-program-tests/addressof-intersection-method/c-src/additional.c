#ifdef _MSC_VER
#  define EXPORT_SYMBOL __declspec(dllexport)
#else
#  define EXPORT_SYMBOL
#endif

typedef int (*method_fn)(void* self, int value);

EXPORT_SYMBOL int addressof_intersection_call(void* self, method_fn fn,
  int value)
{
  return fn(self, value);
}
