#include <stddef.h>
#include <stdint.h>

typedef struct { uint32_t a; void* b; } pair_t;
typedef struct { void* t; uint8_t n; } object_and_number_t;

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

uint8_t call_get(object_and_number_t (*f)(void*), void* receiver)
{
  return f(receiver).n;
}
