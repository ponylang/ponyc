#include <atomic>
#include <stddef.h>

#ifdef _MSC_VER
#  define EXPORT_SYMBOL __declspec(dllexport)
#else
#  define EXPORT_SYMBOL
#endif

extern "C"
{

static std::atomic<size_t> a_count{0};
static std::atomic<size_t> x_count{0};
static std::atomic<size_t> y_count{0};
static std::atomic<size_t> z_count{0};

EXPORT_SYMBOL extern void finaliser_alloc_count_a()
{
  a_count++;
}

EXPORT_SYMBOL extern void finaliser_alloc_count_x()
{
  x_count++;
}

EXPORT_SYMBOL extern void finaliser_alloc_count_y()
{
  y_count++;
}

EXPORT_SYMBOL extern void finaliser_alloc_count_z()
{
  z_count++;
}

EXPORT_SYMBOL extern bool finaliser_alloc_all_reaped(size_t expected)
{
  return a_count == expected;
}

EXPORT_SYMBOL extern bool finaliser_alloc_all_ran(size_t expected)
{
  return (x_count == expected) && (y_count == expected) &&
    (z_count == expected);
}

}
