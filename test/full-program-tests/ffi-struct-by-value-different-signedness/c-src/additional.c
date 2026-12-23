#ifdef _MSC_VER
#  define EXPORT_SYMBOL __declspec(dllexport)
#else
#  define EXPORT_SYMBOL
#endif

#if (defined(__APPLE__) && defined(__aarch64__)) || \
  (defined(__x86_64__) && !defined(_WIN32))
// In Apple's arm64 calling convention, the caller extends a small integer to 32
// bits. Clang's callers also do that on x86-64 outside Windows. Reading all 32
// bits shows whether the caller did. Some other conventions leave the high bits
// undefined, so there the parameters have their real types.
typedef int extended_i8;
typedef int extended_u8;
#else
typedef signed char extended_i8;
typedef unsigned char extended_u8;
#endif

struct Whole { int value; };

EXPORT_SYMBOL int widen_with_struct_i8(struct Whole s, extended_i8 value)
{
  return s.value + value;
}

EXPORT_SYMBOL int widen_with_struct_u8(struct Whole s, extended_u8 value)
{
  return s.value + value;
}

EXPORT_SYMBOL signed char narrow_with_struct_i8(struct Whole s, int value)
{
  return (signed char)(s.value + value);
}

EXPORT_SYMBOL unsigned char narrow_with_struct_u8(struct Whole s, int value)
{
  return (unsigned char)(s.value + value);
}
