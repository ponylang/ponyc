#ifdef _MSC_VER
#  define EXPORT_SYMBOL __declspec(dllexport)
#else
#  define EXPORT_SYMBOL
#endif

#if defined(__APPLE__) && defined(__aarch64__)
// Apple's calling convention has the caller extend a small integer to 32 bits.
// Reading all 32 bits shows whether it did. Some other conventions leave the
// high bits undefined, so there the parameters have their real types.
typedef int extended_i8;
typedef int extended_i16;
#else
typedef signed char extended_i8;
typedef short extended_i16;
#endif

struct Single { float value; };
struct Pair { float a; float b; };
struct Whole { int value; };

// The doubles use all eight of arm64's floating point argument registers, so
// both structs are passed on the stack. Apple's calling convention leaves no
// padding between these two.
EXPORT_SYMBOL double structs_after_eight_doubles(double a, double b, double c,
  double d, double e, double f, double g, double h, struct Single x,
  struct Pair y)
{
  (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; (void)g; (void)h;
  return (x.value * 10000) + (y.a * 100) + y.b;
}

EXPORT_SYMBOL int struct_and_small_integers(struct Whole s, extended_i8 a,
  extended_i16 b)
{
  return s.value + (a * 10) + (b * 1000);
}
