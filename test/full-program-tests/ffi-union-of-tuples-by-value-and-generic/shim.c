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

typedef struct
{
  uint64_t by;
} shift_t;

// Pony makes a new box for each call, so C can't keep the pointer to it.
static box_t box;

void save(box_t* t)
{
  box = *t;
}

box_t* saved(shift_t s)
{
  box.tuple.first += s.by;
  return &box;
}

uint64_t union_first(int32_t count, ...)
{
  va_list args;
  va_start(args, count);
  box_t* t = va_arg(args, box_t*);
  va_end(args);
  return t->tuple.first;
}
