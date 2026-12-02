#include <platform.h>

#include <actor/actor.h>
#include <gc/embedflags.h>
#include <gc/gc.h>
#include <gc/sections.h>
#include <gc/trace.h>
#include <mem/heap.h>
#include <sched/scheduler.h>

#include <gtest/gtest.h>

#include "test_type.h"
#include "test_sections.h"
#include <cstring>
#include <stdlib.h>

// The GC skips objects in the compiler's constant section, so nothing there may
// be written at run time.

namespace
{
PONY_CONSTANT_SECTION const uint64_t constant_value = 7;

// A constant holding a pointer, which the loader must relocate.
PONY_CONSTANT_SECTION const uint64_t* const constant_pointer = &constant_value;

// Read-only, but not in the constant section.
const uint64_t outside_constant = 7;

// Relocated in position-independent code, so on ELF it sits in .data.rel.ro,
// after both sections.
const uint64_t* const outside_pointer = &outside_constant;

uint64_t writable_value = 7;
uint64_t zeroed_value;
}

TEST(Sections, ConstantSectionObjectsAreConstants)
{
  SKIP_WITHOUT_SECTIONS();
  ponyint_section_bounds_init();

  ASSERT_TRUE(ponyint_in_const_section(&constant_value));
  ASSERT_TRUE(ponyint_in_const_section(&constant_pointer));
}

namespace
{
PONY_DESCRIPTOR_SECTION constexpr _pony_type_t descriptor_in_section =
  test_type(64, nullptr, nullptr, 0);
}

// Descriptors and the other constants are in separate ranges, so no constant
// can be taken for a descriptor.
TEST(Sections, DescriptorsAreApartFromOtherConstants)
{
  SKIP_WITHOUT_SECTIONS();
  ponyint_section_bounds_init();

  ASSERT_TRUE(ponyint_desc_section_holds(&descriptor_in_section));
  ASSERT_FALSE(ponyint_in_const_section(&descriptor_in_section));
  ASSERT_FALSE(ponyint_desc_section_holds(
    reinterpret_cast<const _pony_type_t*>(&constant_value)));
}

TEST(Sections, OtherMemoryIsNotConstant)
{
  ponyint_section_bounds_init();

  uint64_t local = 7;
  void* heap = malloc(64);

  ASSERT_FALSE(ponyint_in_const_section(&outside_constant));
  ASSERT_FALSE(ponyint_in_const_section(&outside_pointer));
  ASSERT_FALSE(ponyint_in_const_section(&writable_value));
  ASSERT_FALSE(ponyint_in_const_section(&zeroed_value));
  ASSERT_FALSE(ponyint_in_const_section(&local));
  ASSERT_FALSE(ponyint_in_const_section(heap));

  free(heap);
}

namespace
{
size_t constant_traced;

void trace_counted(pony_ctx_t* ctx, void* p)
{
  (void)ctx;
  (void)p;
  constant_traced++;
}

struct Object
{
  const _pony_type_t* type;
  uint64_t x;
};

const _pony_type_t counted_type =
  test_type(sizeof(Object), trace_counted, nullptr, 0);
const _pony_type_t counted_routed_type =
  test_type(sizeof(Object), trace_counted, nullptr, PONY_EMBED_ROUTED);

PONY_CONSTANT_SECTION const Object constant_object = {&counted_type, 1};
PONY_CONSTANT_SECTION const Object constant_routed_object =
  {&counted_routed_type, 1};
Object writable_object = {&counted_type, 1};
Object writable_routed_object = {&counted_routed_type, 1};
}

// A raw trace (pony_trace) has no type. When its memory has no heap chunk, as
// for memory from C, a send, receive or mark leaves it alone.
TEST(Sections, RawTraceOfMemoryOutsideTheHeap)
{
  ponyint_register_thread();
  ponyint_section_bounds_init();
  pony_ctx_t* ctx = pony_ctx();
  _pony_type_t actor_type{};
  pony_actor_t actor{};
  actor.type = &actor_type;
  ponyint_heap_init(&actor.heap);
  ponyint_gc_done(&actor.gc);
  ctx->current = &actor;
  void* from_c = malloc(64);

  for(const char* mode : {"mark", "send", "receive"})
  {
    SCOPED_TRACE(mode);

    if(strcmp(mode, "send") == 0)
      pony_gc_send(ctx, &actor);
    else if(strcmp(mode, "receive") == 0)
      pony_gc_recv(ctx);
    else
      ponyint_gc_mark(ctx);

    pony_trace(ctx, from_c);
    pony_trace(ctx, nullptr);
    ponyint_gc_handlestack(ctx);
    size_t index = HASHMAP_UNKNOWN;
    EXPECT_EQ(nullptr,
      ponyint_objectmap_getobject(&actor.gc.local, from_c, &index));
    EXPECT_EQ(0u, ponyint_actormap_size(&ctx->acquire));
    EXPECT_EQ(0u, ponyint_actormap_size(&actor.gc.foreign));

    ponyint_gc_end_visits(ctx);
    ponyint_actormap_destroy(&ctx->acquire);
    ponyint_gc_done(&actor.gc);
    ctx->msg_target = NULL;
  }

  free(from_c);
  ctx->current = NULL;
  ponyint_gc_destroy(&actor.gc);
  ponyint_heap_destroy(&actor.heap);
  ponyint_unregister_thread();
}

// A send, receive or mark doesn't trace an object in the constant section, on
// the plain or the routed path; a writable object outside every heap is traced,
// unless the visit is opaque.
TEST(Sections, GcDoesNotTraceConstants)
{
  SKIP_WITHOUT_SECTIONS();
  ponyint_register_thread();
  ponyint_section_bounds_init();
  pony_ctx_t* ctx = pony_ctx();
  _pony_type_t actor_type{};
  pony_actor_t actor{};
  actor.type = &actor_type;
  ponyint_heap_init(&actor.heap);
  ponyint_gc_done(&actor.gc);
  ctx->current = &actor;

  for(const char* mode : {"mark", "send", "receive"})
  {
    SCOPED_TRACE(mode);
    constant_traced = 0;

    if(strcmp(mode, "send") == 0)
      pony_gc_send(ctx, &actor);
    else if(strcmp(mode, "receive") == 0)
      pony_gc_recv(ctx);
    else
      ponyint_gc_mark(ctx);

    pony_traceknown(ctx, const_cast<Object*>(&constant_object),
      &counted_type, PONY_TRACE_MUTABLE);
    pony_traceknown_routed(ctx, const_cast<Object*>(&constant_routed_object),
      &counted_routed_type, PONY_TRACE_MUTABLE);
    ponyint_gc_handlestack(ctx);
    EXPECT_EQ(0u, constant_traced);

    pony_traceknown(ctx, &writable_object, &counted_type, PONY_TRACE_OPAQUE);
    pony_traceknown_routed(ctx, &writable_routed_object, &counted_routed_type,
      PONY_TRACE_OPAQUE);
    ponyint_gc_handlestack(ctx);
    EXPECT_EQ(0u, constant_traced);

    pony_traceknown(ctx, &writable_object, &counted_type, PONY_TRACE_MUTABLE);
    pony_traceknown_routed(ctx, &writable_routed_object, &counted_routed_type,
      PONY_TRACE_MUTABLE);
    ponyint_gc_handlestack(ctx);
    EXPECT_EQ(2u, constant_traced);

    ponyint_gc_end_visits(ctx);
    ponyint_actormap_destroy(&ctx->acquire);
    ponyint_gc_done(&actor.gc);
    ctx->msg_target = NULL;
  }

  ctx->current = NULL;
  ponyint_gc_destroy(&actor.gc);
  ponyint_heap_destroy(&actor.heap);
  ponyint_unregister_thread();
}
