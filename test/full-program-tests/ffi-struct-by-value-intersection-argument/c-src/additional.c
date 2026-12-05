#ifdef _MSC_VER
#  define EXPORT_SYMBOL __declspec(dllexport)
#else
#  define EXPORT_SYMBOL
#endif

struct Point { double x; double y; };

EXPORT_SYMBOL struct Point point_make(double x, double y) {
    struct Point r = {x, y};
    return r;
}
