#include "export.h"

int64_t call_get(void* w)
{
  return Wrapped_get(w);
}

int64_t call_get_viewed(void* w)
{
  return Viewed_get(w);
}

int64_t call_get_viewed_twice(void* w)
{
  return ViewedTwice_get(w);
}

int64_t call_first(void* p)
{
  return ViewedPair_first(p);
}
