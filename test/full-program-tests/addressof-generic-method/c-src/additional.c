#ifdef _MSC_VER
#  define EXPORT_SYMBOL __declspec(dllexport)
#else
#  define EXPORT_SYMBOL
#endif

typedef int (*method_fn)(void* self, int value);
typedef double (*float_method_fn)(void* self, double value);
typedef int (*bare_fn)(int value);

EXPORT_SYMBOL int addressof_generic_call_method(void* self, method_fn fn,
  int value)
{
  return fn(self, value);
}

EXPORT_SYMBOL double addressof_generic_call_float_method(void* self,
  float_method_fn fn, double value)
{
  return fn(self, value);
}

EXPORT_SYMBOL int addressof_generic_call_bare(bare_fn fn, int value)
{
  return fn(value);
}
