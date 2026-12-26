#ifdef _MSC_VER
#  define EXPORT_SYMBOL __declspec(dllexport)
#else
#  define EXPORT_SYMBOL
#endif

typedef void (*codegentest_grow_fn)(void* p);

static void take_grow(void* p)
{
  (void)p;
}

EXPORT_SYMBOL codegentest_grow_fn codegentest_get_grow_fn(void)
{
  return take_grow;
}
