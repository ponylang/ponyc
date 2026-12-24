#include <stdarg.h>
#include <stdint.h>

typedef struct
{
  void* object;
  uint64_t first;
  uint64_t second;
} tuple_t;

typedef struct
{
  void* descriptor;
  tuple_t tuple;
} box_t;

uint64_t union_second(box_t* t)
{
  return t->tuple.second;
}

box_t* union_same(box_t* t)
{
  return t;
}

uint64_t union_variadic(int32_t count, ...)
{
  va_list args;
  va_start(args, count);
  box_t* t = va_arg(args, box_t*);
  va_end(args);
  return t->tuple.first;
}
