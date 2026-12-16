#ifdef _MSC_VER
#  define EXPORT_SYMBOL __declspec(dllexport)
#else
#  define EXPORT_SYMBOL
#endif

typedef int (*identitytest_fn)(void);

static int one(void)
{
  return 1;
}

EXPORT_SYMBOL identitytest_fn identitytest_bare_for_tuple(void)
{
  return one;
}
