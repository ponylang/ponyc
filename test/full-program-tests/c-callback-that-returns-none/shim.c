void call_void(void* receiver, void (*f)(void*))
{
  f(receiver);
}

void* call_pointer(void* receiver, void* (*f)(void*))
{
  return f(receiver);
}
