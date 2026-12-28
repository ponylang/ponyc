#include <stdarg.h>

typedef void (*void_fn)(void*);
typedef void* (*pointer_fn)(void*);

void call_void(void* receiver, ...)
{
  va_list args;
  va_start(args, receiver);
  void_fn f = va_arg(args, void_fn);
  va_end(args);
  f(receiver);
}

void* call_pointer(void* receiver, ...)
{
  va_list args;
  va_start(args, receiver);
  pointer_fn f = va_arg(args, pointer_fn);
  va_end(args);
  return f(receiver);
}
