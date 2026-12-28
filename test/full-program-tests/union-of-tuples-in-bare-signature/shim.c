#include <stddef.h>
#include <stdarg.h>
#include <stdint.h>

typedef struct { uint32_t a; void* b; } pair_t;

// Pony returns this tuple in two registers. C on 32-bit x86 Linux and 32-bit
// ARM returns a struct like it in memory, but a uint64_t in those registers.
#if UINTPTR_MAX == UINT32_MAX
typedef uint64_t object_and_number_t;
#define NUMBER(x) ((uint8_t)((x) >> 32))
#else
typedef struct { void* t; uint8_t n; } object_and_number_t;
#define NUMBER(x) ((x).n)
#endif

uint32_t callit(uint32_t (*f)(pair_t))
{
  pair_t x = {9, NULL};
  return f(x);
}

static uint32_t first(pair_t x)
{
  return x.a;
}

void* getf(void)
{
  return (void*)first;
}

typedef object_and_number_t (*get_fn)(void*);

uint8_t call_get(void* receiver, ...)
{
  va_list args;
  va_start(args, receiver);
  get_fn f = va_arg(args, get_fn);
  va_end(args);
  return NUMBER(f(receiver));
}
