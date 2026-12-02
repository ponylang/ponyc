#ifndef TEST_LIBPONYRT_GC_TEST_TYPE_H
#define TEST_LIBPONYRT_GC_TEST_TYPE_H

#include <pony.h>

// A type descriptor for a runtime test. Every field not named here is 0 or
// NULL, except might_reference_actor, which is true as in compiled code.
constexpr _pony_type_t test_type(uint32_t size, pony_trace_fn trace,
  pony_dispatch_fn dispatch, uint8_t embed_flags)
{
  _pony_type_t t{};
  t.size = size;
  t.trace = trace;
  t.dispatch = dispatch;
  t.might_reference_actor = true;
  t.embed_flags = embed_flags;
  return t;
}

#endif
