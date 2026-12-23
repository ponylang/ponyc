#include <stdarg.h>
#include <stdint.h>

// Reads the values that check_arguments and check_stack_arguments have in
// common. Returns 0 if each one is right, or the position of the first one that
// is wrong.
static int32_t check_values(va_list* args)
{
  if(va_arg(*args, int) != 1) return 1; // Bool
  if(va_arg(*args, int) != 0xFF) return 2; // U8
  if(va_arg(*args, int) != -1) return 3; // I8
  if(va_arg(*args, int) != 0xFFFF) return 4; // U16
  if(va_arg(*args, int) != -1) return 5; // I16
  if(va_arg(*args, double) != 1.5) return 6; // F32
  if(va_arg(*args, uint32_t) != 0x7FFFF) return 7; // U32
  if(va_arg(*args, int64_t) != -0x7FFFF) return 8; // I64
  if(va_arg(*args, double) != 2.5) return 9; // F64
  return 0;
}

int32_t check_arguments(int32_t count, ...)
{
  va_list args;
  va_start(args, count);
  int32_t result = check_values(&args);
  va_end(args);
  return result;
}

// Has the types that come late in check_values as the first values, so they are
// in registers on platforms that have few of them for arguments.
int32_t check_first_arguments(int32_t count, ...)
{
  va_list args;
  va_start(args, count);
  int32_t result = 0;

  if(va_arg(args, double) != 1.5) result = 1; // F32
  else if(va_arg(args, int) != 0xFFFF) result = 2; // U16
  else if(va_arg(args, int) != -1) result = 3; // I16

  va_end(args);
  return result;
}

// The first `count` integers and `count` doubles fill the registers, so the
// values that check_values reads are on the stack.
int32_t check_stack_arguments(int32_t count, ...)
{
  va_list args;
  va_start(args, count);

  for(int32_t i = 0; i < count; i++)
  {
    if(va_arg(args, int) != i) return 10;
    if(va_arg(args, double) != i) return 11;
  }

  int32_t result = check_values(&args);
  va_end(args);
  return result;
}
