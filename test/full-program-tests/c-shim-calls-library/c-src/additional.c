#ifdef _MSC_VER
#  define EXPORT_SYMBOL __declspec(dllexport)
#else
#  define EXPORT_SYMBOL
#endif

#if defined(__APPLE__) && defined(__aarch64__)
// Apple's calling convention has the caller extend a small argument to 32 bits,
// and the called function extend a small result. Reading all 32 bits shows
// whether they did. Some other conventions leave the high bits undefined, so
// there the values have their real types.
typedef int extended_i8;
typedef int extended_u16;
#else
typedef signed char extended_i8;
typedef unsigned short extended_u16;
#endif

EXPORT_SYMBOL int widen_i8(extended_i8 value)
{
  return value;
}

EXPORT_SYMBOL int widen_u16(extended_u16 value)
{
  return value;
}

EXPORT_SYMBOL int widen_result_i8(extended_i8 (*function)(int), int value)
{
  return function(value);
}

EXPORT_SYMBOL int widen_result_u16(extended_u16 (*function)(int), int value)
{
  return function(value);
}
