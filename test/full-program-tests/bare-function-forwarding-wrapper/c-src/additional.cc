#include <stdint.h>

#ifdef _MSC_VER
#  define EXPORT_SYMBOL __declspec(dllexport)
#else
#  define EXPORT_SYMBOL
#endif

extern "C"
{

typedef uint64_t (*sum_fn)(uint8_t x, uint16_t y);
typedef void* (*object_fn)(void);
typedef void (*void_fn)(uint8_t x, uint16_t y);

static uint64_t noted = 0;

EXPORT_SYMBOL extern uint64_t forwarding_wrapper_sum(sum_fn cb, uint8_t x,
  uint16_t y)
{
  return cb(x, y);
}

EXPORT_SYMBOL extern void* forwarding_wrapper_object(object_fn cb)
{
  return cb();
}

EXPORT_SYMBOL extern void forwarding_wrapper_void(void_fn cb, uint8_t x,
  uint16_t y)
{
  cb(x, y);
}

EXPORT_SYMBOL extern void forwarding_wrapper_note(uint64_t x)
{
  noted = x;
}

EXPORT_SYMBOL extern uint64_t forwarding_wrapper_noted(void)
{
  uint64_t x = noted;
  noted = 0;
  return x;
}

}
