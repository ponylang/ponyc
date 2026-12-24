#include "export.h"

// ponyc must not export these: a tuple or a bare lambda is in their signature.
uint8_t Types_takes_pair(void* x) { (void)x; return 0; }
void* Types_gives_pair(void) { return 0; }
uint8_t Types_takes_pair_second(uint8_t x) { return x; }
void* BoxedPair_get(void* self) { return self; }
uint8_t Types_takes_callback(void* x) { (void)x; return 0; }
void* Types_gives_callback(void) { return 0; }
uint8_t EitherPair_get(void* x) { (void)x; return 0; }

double call_alias(double x) { return Types_alias_result(x); }

uint32_t call_alias_argument(uint32_t x) { return Types_alias_argument(x); }

uint8_t call_none(uint8_t x)
{
  Types_none(0, x, 0);
  return Types_after_none(0, Types_before_none(x, 0));
}

uint64_t call_viewpoint(void* b) { return Boxed_get(b); }
uint32_t call_alias_of_alias(void* b) { return BoxedTwice_get(b); }
uint64_t call_guard(void) { return Picked_get(); }
uint64_t call_this_guard(void* h) { return HolderOfBox_get(h); }
void* call_this_guard_fails(void* h) { return HolderOfRef_get(h); }
uint64_t call_tag_class(void* k) { return Kept_get(k); }

// A union that becomes a number for this type argument.
uint8_t call_same(void* b, uint64_t x)
{
  uint8_t (*same)(void*, uint64_t) = Boxed_same;
  return same(b, x);
}
