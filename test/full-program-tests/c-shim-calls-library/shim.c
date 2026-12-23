int widen_i8(signed char value);
int widen_u16(unsigned short value);
int widen_result_i8(signed char (*function)(int), int value);
int widen_result_u16(unsigned short (*function)(int), int value);

int shim_widen_i8(int value)
{
  return widen_i8((signed char)value);
}

int shim_widen_u16(int value)
{
  return widen_u16((unsigned short)value);
}

static signed char to_i8(int value)
{
  return (signed char)value;
}

static unsigned short to_u16(int value)
{
  return (unsigned short)value;
}

int shim_result_i8(int value)
{
  return widen_result_i8(to_i8, value);
}

int shim_result_u16(int value)
{
  return widen_result_u16(to_u16, value);
}
