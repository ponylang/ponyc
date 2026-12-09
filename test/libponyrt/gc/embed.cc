#include <platform.h>
#include <ponyassert.h>

#include <actor/actor.h>
#include <gc/gc.h>
#include <gc/sections.h>
#include <gc/embedflags.h>
#include <gc/trace.h>
#include <mem/heap.h>
#include <mem/pagemap.h>
#include <mem/pool.h>
#include <sched/scheduler.h>

#include <gtest/gtest.h>

#include "test_type.h"
#include "test_sections.h"

// GC visits to objects that share memory with other objects.

namespace
{
struct Child
{
  pony_type_t* type;
  size_t pad;
};

// A class embedded at the start of S.
struct C
{
  pony_type_t* type;
  uint64_t x;
};

struct S
{
  C c;
  Child* d;
};

// Allocates as compiled code allocates a struct that starts with an embedded
// field.
void* alloc_shared_start(pony_actor_t* actor, size_t size)
{
  if(size <= HEAP_MAX)
    return ponyint_heap_alloc_small_shared_start(actor, &actor->heap,
      ponyint_heap_index(size));

  return ponyint_heap_alloc_large_shared_start(actor, &actor->heap, size);
}

size_t c_traced;
size_t s_traced;
int field_mutability;

void trace_c(pony_ctx_t* ctx, void* p)
{
  (void)ctx;
  (void)p;
  c_traced++;
}

size_t plain_traces;
size_t routed_traces;

void count_plain(pony_ctx_t* ctx, void* p, pony_type_t* t, int m)
{
  (void)ctx;
  (void)p;
  (void)t;
  (void)m;
  plain_traces++;
}

void count_routed(pony_ctx_t* ctx, void* p, pony_type_t* t, int m)
{
  (void)ctx;
  (void)p;
  (void)t;
  (void)m;
  routed_traces++;
}

void dispatch_none(pony_ctx_t* ctx, pony_actor_t* actor, pony_msg_t* m)
{
  (void)ctx;
  (void)actor;
  (void)m;
}

void trace_s(pony_ctx_t* ctx, void* p)
{
  s_traced++;
  S* s = static_cast<S*>(p);
  // An embedded field is traced in place, as compiled code does.
  trace_c(ctx, &s->c);
  pony_traceknown(ctx, s->d, s->d->type, field_mutability);
}

class GcSharedAddress : public testing::Test
{
protected:
  pony_ctx_t* ctx;
  pony_actor_t a{};
  pony_actor_t b{};
  _pony_type_t actor_type{};
  _pony_type_t c_type{};
  _pony_type_t s_type{};
  _pony_type_t child_type{};
  _pony_type_t zero_type{};

  void SetUp() override
  {
    ponyint_register_thread();
    ctx = pony_ctx();
    ctx->current = &a;
    a.type = &actor_type;
    b.type = &actor_type;
    // An embedded struct with no size at offset 0 of a struct, so it shares
    // the struct's address.
    zero_type.size = 0;
    zero_type.might_reference_actor = true;
    zero_type.embed_flags = PONY_EMBED_ROUTED;
    ponyint_heap_init(&a.heap);
    ponyint_heap_init(&b.heap);
    ponyint_gc_done(&a.gc);
    ponyint_gc_done(&b.gc);

    // Holders trace the fields of these types.
    c_type.size = sizeof(C);
    c_type.trace = trace_c;
    c_type.might_reference_actor = true;
    // C is embedded at the start of S.
    c_type.embed_flags = PONY_EMBED_ROUTED | PONY_EMBED_AT_START;
    s_type.size = sizeof(S);
    s_type.trace = trace_s;
    s_type.instance = &c_type;
    s_type.might_reference_actor = true;
    s_type.embed_flags = PONY_EMBED_ROUTED;
    child_type.size = sizeof(Child);
    child_type.might_reference_actor = true;

    c_traced = 0;
    s_traced = 0;
    field_mutability = PONY_TRACE_MUTABLE;
  }

  void TearDown() override
  {
    ponyint_gc_free_visits(ctx);
    ponyint_actormap_destroy(&ctx->acquire);
    ctx->current = NULL;
    ctx->msg_target = NULL;
    ponyint_gc_destroy(&a.gc);
    ponyint_gc_destroy(&b.gc);
    ponyint_heap_destroy(&a.heap);
    ponyint_heap_destroy(&b.heap);
    ponyint_unregister_thread();
  }

  S* alloc_s(pony_actor_t* owner)
  {
    Child* child = static_cast<Child*>(ponyint_heap_alloc(owner, &owner->heap,
      sizeof(Child), TRACK_NO_FINALISERS));
    child->type = &child_type;
    S* s = static_cast<S*>(alloc_shared_start(owner, sizeof(S)));
    s->c.type = &c_type;
    s->c.x = 7;
    s->d = child;
    return s;
  }

  void visit(S* s, bool c_first, int mutability)
  {
    if(c_first)
    {
      pony_traceknown_routed(ctx, s, &c_type, mutability);
      pony_traceknown_routed(ctx, s, &s_type, mutability);
    } else {
      pony_traceknown_routed(ctx, s, &s_type, mutability);
      pony_traceknown_routed(ctx, s, &c_type, mutability);
    }
    ponyint_gc_handlestack(ctx);
  }

  object_t* local(pony_actor_t* owner, void* p)
  {
    size_t index = HASHMAP_UNKNOWN;
    return ponyint_objectmap_getobject(&owner->gc.local, p, &index);
  }

  object_t* foreign(pony_actor_t* holder, pony_actor_t* owner, void* p)
  {
    size_t index = HASHMAP_UNKNOWN;
    actorref_t* aref = ponyint_actormap_getactor(&holder->gc.foreign, owner,
      &index);
    return (aref == NULL) ? NULL : ponyint_actorref_getobject(aref, p);
  }

  // A mark of the owner's own heap starts with every allocation unmarked.
  void start_local_mark(pony_actor_t* owner)
  {
    ponyint_heap_startgc(&owner->heap
#ifdef USE_RUNTIMESTATS
      , owner
#endif
      );
    ponyint_gc_mark(ctx);
  }

  void end_local_mark(pony_actor_t* owner)
  {
    ponyint_heap_endgc(&owner->heap, 0
#ifdef USE_RUNTIMESTATS
      , owner
#endif
      );
    end_epoch(owner);
  }

  void end_epoch(pony_actor_t* actor)
  {
    ponyint_gc_end_visits(ctx);
    ponyint_actormap_destroy(&ctx->acquire);
    ponyint_gc_done(&actor->gc);
    ctx->msg_target = NULL;
  }
};
}

// Whichever type the mark visits first, the struct's own trace runs once.
TEST_F(GcSharedAddress, MarkTracesStructAfterItsFirstField)
{
  for(bool c_first : {true, false})
  {
    SCOPED_TRACE(c_first ? "C first" : "S first");
    S* s = alloc_s(&a);
    s_traced = 0;
    field_mutability = PONY_TRACE_MUTABLE;
    start_local_mark(&a);
    visit(s, c_first, PONY_TRACE_MUTABLE);
    EXPECT_EQ(1u, s_traced);
    // The struct's trace marked d.
    EXPECT_EQ(HEAP_MARK_MARKED,
      ponyint_heap_mark_plain(ponyint_pagemap_get_chunk(s->d), s->d));
    // The visit as the struct's own type marked its allocation, so neither
    // visit was recorded in the visit set.
    EXPECT_EQ(HEAP_MARK_MARKED,
      ponyint_heap_mark_plain(ponyint_pagemap_get_chunk(s), s));
    EXPECT_EQ(0u, ctx->visits.count);
    end_local_mark(&a);
  }
}

// A mark that records many visits grows the set that holds them and still
// finds every one; a later mark that records few gives the storage back.
TEST_F(GcSharedAddress, VisitSetGrowsAndShrinks)
{
  const size_t count = 100;
  S* objects[count];
  for(size_t i = 0; i < count; i++)
    objects[i] = alloc_s(&a);

  start_local_mark(&a);

  // Each struct's first field is visited twice before the struct. Both visits
  // trace it; the second is recorded in the set, which grows.
  for(size_t i = 0; i < count; i++)
  {
    pony_traceknown_routed(ctx, objects[i], &c_type, PONY_TRACE_MUTABLE);
    pony_traceknown_routed(ctx, objects[i], &c_type, PONY_TRACE_MUTABLE);
  }

  ponyint_gc_handlestack(ctx);
  EXPECT_EQ(count * 2, c_traced);
  EXPECT_EQ(count, ctx->visits.count);
  EXPECT_GE(ctx->visits.capacity, count * 2);

  // A third visit to each finds its record and doesn't trace again.
  for(size_t i = 0; i < count; i++)
    pony_traceknown_routed(ctx, objects[i], &c_type, PONY_TRACE_MUTABLE);

  ponyint_gc_handlestack(ctx);
  EXPECT_EQ(count * 2, c_traced);

  for(size_t i = 0; i < count; i++)
    pony_traceknown_routed(ctx, objects[i], &s_type, PONY_TRACE_MUTABLE);

  ponyint_gc_handlestack(ctx);
  EXPECT_EQ(count, s_traced);
  end_local_mark(&a);
  EXPECT_GE(ctx->visits.capacity, count * 2);

  // The next mark traces the struct again.
  s_traced = 0;
  start_local_mark(&a);
  pony_traceknown_routed(ctx, objects[0], &c_type, PONY_TRACE_MUTABLE);
  pony_traceknown_routed(ctx, objects[0], &s_type, PONY_TRACE_MUTABLE);
  ponyint_gc_handlestack(ctx);
  EXPECT_EQ(1u, s_traced);
  end_local_mark(&a);
  EXPECT_EQ(0u, ctx->visits.capacity);
}

// A record from one mark doesn't survive into the next: a repeat visit there
// is traced again.
TEST_F(GcSharedAddress, VisitSetKeepsNoRecordAcrossMarks)
{
  const size_t count = 100;
  S* objects[count];
  for(size_t i = 0; i < count; i++)
    objects[i] = alloc_s(&a);

  // Enough records that the set keeps its storage after this mark.
  start_local_mark(&a);
  for(size_t i = 0; i < count; i++)
  {
    pony_traceknown_routed(ctx, objects[i], &c_type, PONY_TRACE_MUTABLE);
    pony_traceknown_routed(ctx, objects[i], &c_type, PONY_TRACE_MUTABLE);
  }
  ponyint_gc_handlestack(ctx);
  end_local_mark(&a);
  ASSERT_GE(ctx->visits.capacity, count * 2);

  c_traced = 0;
  start_local_mark(&a);
  pony_traceknown_routed(ctx, objects[0], &c_type, PONY_TRACE_MUTABLE);
  pony_traceknown_routed(ctx, objects[0], &c_type, PONY_TRACE_MUTABLE);
  ponyint_gc_handlestack(ctx);
  EXPECT_EQ(2u, c_traced);
  end_local_mark(&a);
}

// The end of an actor's mark empties the visit set.
TEST_F(GcSharedAddress, MarkDoneEmptiesTheVisitSet)
{
  S* s = alloc_s(&a);

  start_local_mark(&a);
  pony_traceknown_routed(ctx, s, &c_type, PONY_TRACE_MUTABLE);
  pony_traceknown_routed(ctx, s, &c_type, PONY_TRACE_MUTABLE);
  ASSERT_NE(0u, ctx->visits.count);
  ponyint_mark_done(ctx);
  EXPECT_EQ(0u, ctx->visits.count);

  ponyint_heap_endgc(&a.heap, 0
#ifdef USE_RUNTIMESTATS
    , &a
#endif
    );
}

namespace
{
// A struct that starts with a struct that starts with C: three types share
// one address.
struct T
{
  S s;
  Child* e;
};

size_t t_traced;

void trace_t(pony_ctx_t* ctx, void* p)
{
  t_traced++;
  T* t = static_cast<T*>(p);
  trace_s(ctx, &t->s);
  pony_traceknown(ctx, t->e, t->e->type, field_mutability);
}
}

class GcNestedSharedAddress : public GcSharedAddress
{
protected:
  _pony_type_t inner_s_type{};
  _pony_type_t t_type{};

  void SetUp() override
  {
    GcSharedAddress::SetUp();
    // S embedded at T's start.
    inner_s_type = s_type;
    inner_s_type.embed_flags = PONY_EMBED_ROUTED | PONY_EMBED_AT_START;
    t_type.size = sizeof(T);
    t_type.trace = trace_t;
    t_type.instance = &inner_s_type;
    t_type.might_reference_actor = true;
    t_type.embed_flags = PONY_EMBED_ROUTED;
    t_traced = 0;
  }

  T* alloc_t(pony_actor_t* owner)
  {
    Child* d = static_cast<Child*>(ponyint_heap_alloc(owner, &owner->heap,
      sizeof(Child), TRACK_NO_FINALISERS));
    d->type = &child_type;
    Child* e = static_cast<Child*>(ponyint_heap_alloc(owner, &owner->heap,
      sizeof(Child), TRACK_NO_FINALISERS));
    e->type = &child_type;
    T* t = static_cast<T*>(alloc_shared_start(owner, sizeof(T)));
    t->s.c.type = &c_type;
    t->s.c.x = 7;
    t->s.d = d;
    t->e = e;
    return t;
  }
};

// The visit set keys a visit by address and type: repeat visits as C don't
// hide a visit as S at the same address.
TEST_F(GcNestedSharedAddress, VisitSetKeysByType)
{
  T* t = alloc_t(&a);
  start_local_mark(&a);
  pony_traceknown_routed(ctx, t, &c_type, PONY_TRACE_MUTABLE);
  pony_traceknown_routed(ctx, t, &c_type, PONY_TRACE_MUTABLE);
  pony_traceknown_routed(ctx, t, &inner_s_type, PONY_TRACE_MUTABLE);
  ponyint_gc_handlestack(ctx);
  EXPECT_EQ(1u, s_traced);
  EXPECT_EQ(HEAP_MARK_MARKED,
    ponyint_heap_mark_plain(ponyint_pagemap_get_chunk(t->s.d), t->s.d));
  end_local_mark(&a);
}

// A send that visits the innermost field first and then the outermost struct
// traces the outer struct: it encloses the field through two levels.
TEST_F(GcNestedSharedAddress, SendRetracesThroughTwoLevels)
{
  field_mutability = PONY_TRACE_IMMUTABLE;
  T* t = alloc_t(&a);
  ctx->current = &a;
  pony_gc_send(ctx, &b);
  pony_traceknown_routed(ctx, t, &c_type, PONY_TRACE_IMMUTABLE);
  pony_traceknown_routed(ctx, t, &t_type, PONY_TRACE_IMMUTABLE);
  ponyint_gc_handlestack(ctx);
  EXPECT_EQ(1u, t_traced);
  object_t* e = local(&a, t->e);
  ASSERT_NE(nullptr, e);
  EXPECT_EQ(1u, e->rc);
  end_epoch(&a);
}

// An immutable root embedded in the actor that owns it has no heap chunk. The
// owner's mark leaves it to the actor's own trace.
TEST_F(GcSharedAddress, ImmutableRootWithoutAChunk)
{
  _pony_type_t root_type = c_type;
  root_type.might_reference_actor = false;
  root_type.embed_flags = PONY_EMBED_IN_ACTOR;
  C inside{};
  inside.type = &root_type;
  object_t* obj = ponyint_objectmap_getorput(&a.gc.local, &inside, &root_type);
  obj->immutable = true;
  obj->rc = 1;

  start_local_mark(&a);
  ponyint_gc_markimmutable(ctx, &a.gc);
  ponyint_gc_handlestack(ctx);
  EXPECT_EQ(0u, c_traced);
  end_local_mark(&a);
}

// A routed type is never an immutable root, even without
// might_reference_actor: the type the object map records for its address can
// be the field at a struct's start rather than the struct.
TEST_F(GcSharedAddress, RoutedTypeIsNeverAnImmutableRoot)
{
  _pony_type_t routed_type = c_type;
  routed_type.might_reference_actor = false;
  _pony_type_t plain_type = c_type;
  plain_type.might_reference_actor = false;
  plain_type.embed_flags = 0;

  S* s = alloc_s(&a);
  S* t = alloc_s(&a);
  object_t* routed = ponyint_objectmap_getorput(&a.gc.local, s, &routed_type);
  routed->immutable = true;
  routed->rc = 1;
  object_t* plain = ponyint_objectmap_getorput(&a.gc.local, t, &plain_type);
  plain->immutable = true;
  plain->rc = 1;

  size_t i = HASHMAP_BEGIN;
  EXPECT_EQ(plain, ponyint_gc_next_immutable_root(&a.gc, &i));
  EXPECT_EQ(nullptr, ponyint_gc_next_immutable_root(&a.gc, &i));
  end_epoch(&a);
}

// Sending and receiving visits as both types count the struct's field once on
// each side, so the counts match.
TEST_F(GcSharedAddress, SendAndReceiveCountStructFieldOnce)
{
  // A failed ASSERT returns from run, so the other order is still checked.
  auto run = [&](bool c_first)
  {
    field_mutability = PONY_TRACE_IMMUTABLE;
    S* s = alloc_s(&a);

    ctx->current = &a;
    pony_gc_send(ctx, &b);
    visit(s, c_first, PONY_TRACE_IMMUTABLE);
    object_t* sent = local(&a, s->d);
    ASSERT_NE(nullptr, sent);
    EXPECT_EQ(1u, sent->rc);
    ASSERT_NE(nullptr, local(&a, s));
    EXPECT_EQ(1u, local(&a, s)->rc);
    end_epoch(&a);

    ctx->current = &b;
    pony_gc_recv(ctx);
    visit(s, c_first, PONY_TRACE_IMMUTABLE);
    object_t* received = foreign(&b, &a, s->d);
    ASSERT_NE(nullptr, received);
    EXPECT_EQ(1u, received->rc);
    ASSERT_NE(nullptr, foreign(&b, &a, s));
    EXPECT_EQ(1u, foreign(&b, &a, s)->rc);
    end_epoch(&b);
    ctx->current = &a;
  };

  for(bool c_first : {true, false})
  {
    SCOPED_TRACE(c_first ? "C first" : "S first");
    run(c_first);
  }
}

// An actor that gets its own object back in a message counts the struct's
// field once, whichever type is visited first, so the counts return to zero.
TEST_F(GcSharedAddress, ReceivingOwnObjectCountsStructFieldOnce)
{
  // A failed ASSERT returns from run, so the other order is still checked.
  auto run = [&](bool c_first)
  {
    field_mutability = PONY_TRACE_IMMUTABLE;
    S* s = alloc_s(&a);

    ctx->current = &a;
    pony_gc_send(ctx, &b);
    visit(s, c_first, PONY_TRACE_IMMUTABLE);
    end_epoch(&a);
    ASSERT_NE(nullptr, local(&a, s->d));
    ASSERT_EQ(1u, local(&a, s->d)->rc);

    pony_gc_recv(ctx);
    visit(s, c_first, PONY_TRACE_IMMUTABLE);
    EXPECT_EQ(0u, local(&a, s->d)->rc);
    EXPECT_EQ(0u, local(&a, s)->rc);
    end_epoch(&a);
  };

  for(bool c_first : {true, false})
  {
    SCOPED_TRACE(c_first ? "C first" : "S first");
    run(c_first);
  }
}

// A type recorded for the address in an earlier epoch doesn't stop a later
// epoch from tracing the struct when its first field is visited first.
TEST_F(GcSharedAddress, EarlierEpochTypeDoesNotBlockTheStructTrace)
{
  field_mutability = PONY_TRACE_IMMUTABLE;
  S* s = alloc_s(&a);

  ctx->current = &a;
  pony_gc_send(ctx, &b);
  pony_traceknown_routed(ctx, s, &s_type, PONY_TRACE_IMMUTABLE);
  ponyint_gc_handlestack(ctx);
  end_epoch(&a);
  ASSERT_NE(nullptr, local(&a, s->d));
  ASSERT_EQ(1u, local(&a, s->d)->rc);

  pony_gc_send(ctx, &b);
  visit(s, true, PONY_TRACE_IMMUTABLE);
  EXPECT_EQ(2u, local(&a, s->d)->rc);
  end_epoch(&a);
}

// An actor holding another actor's struct and that struct's first field marks
// the struct's other field in every collection, including after an earlier
// collection recorded the struct's type for the address.
TEST_F(GcSharedAddress, RemoteMarkTracesStructAfterItsFirstField)
{
  field_mutability = PONY_TRACE_MUTABLE;
  S* s = alloc_s(&b);
  actorref_t* aref = ponyint_actormap_getorput(&a.gc.foreign, &b);
  aref->rc = GC_INC_MORE;
  object_t* obj = ponyint_actorref_getorput(aref, s, &s_type);
  obj->rc = GC_INC_MORE;
  object_t* d = ponyint_actorref_getorput(aref, s->d, &child_type);
  d->rc = GC_INC_MORE;

  for(bool c_first : {true, false, true})
  {
    SCOPED_TRACE(c_first ? "C first" : "S first");
    ctx->current = &a;
    ponyint_gc_mark(ctx);
    visit(s, c_first, PONY_TRACE_MUTABLE);
    EXPECT_TRUE(ponyint_object_marked(d, a.gc.mark));
    end_epoch(&a);
  }
}

// pony_traceknown_routed traces an object with no size as opaque whatever
// mode it is given, so the struct's field is still counted when it is sent.
TEST_F(GcSharedAddress, ZeroSizeVisitIsOpaqueWhateverTheMode)
{
  field_mutability = PONY_TRACE_IMMUTABLE;
  S* s = alloc_s(&a);
  pony_gc_send(ctx, &b);
  pony_traceknown_routed(ctx, s, &zero_type, PONY_TRACE_MUTABLE);
  pony_traceknown_routed(ctx, s, &s_type, PONY_TRACE_IMMUTABLE);
  ponyint_gc_handlestack(ctx);
  ASSERT_NE(nullptr, local(&a, s->d));
  EXPECT_EQ(1u, local(&a, s->d)->rc);
  ASSERT_NE(nullptr, local(&a, s));
  EXPECT_EQ(&s_type, local(&a, s)->type);
  end_epoch(&a);
}

// pony_traceknown_routed takes an actor's type, as C code calls it for any
// type: the actor is counted as a reference to another actor.
TEST_F(GcSharedAddress, RoutedEntryPointTakesAnActor)
{
  actor_type.dispatch = dispatch_none;
  pony_gc_recv(ctx);
  pony_traceknown_routed(ctx, &b, &actor_type, PONY_TRACE_OPAQUE);
  ponyint_gc_handlestack(ctx);
  size_t index = HASHMAP_UNKNOWN;
  actorref_t* aref = ponyint_actormap_getactor(&a.gc.foreign, &b, &index);
  ASSERT_NE(nullptr, aref);
  EXPECT_GT(aref->rc, 0u);
  EXPECT_EQ(nullptr, local(&a, &b));
  end_epoch(&a);
}

// The routed entry points take a type that isn't routed, as C code calls them
// without knowing which types are, and send it to the plain trace.
TEST_F(GcSharedAddress, RoutedEntryPointTakesAPlainType)
{
  Child* child = static_cast<Child*>(ponyint_heap_alloc(&a, &a.heap,
    sizeof(Child), TRACK_NO_FINALISERS));
  child->type = &child_type;
  pony_gc_send(ctx, &b);

  trace_object_fn plain = ctx->trace_object;
  trace_object_fn routed = ctx->trace_routed;
  ctx->trace_object = count_plain;
  ctx->trace_routed = count_routed;
  plain_traces = 0;
  routed_traces = 0;
  pony_traceknown_routed(ctx, child, &child_type, PONY_TRACE_MUTABLE);
  pony_traceunknown_routed(ctx, child, PONY_TRACE_MUTABLE);
  ctx->trace_object = plain;
  ctx->trace_routed = routed;
  EXPECT_EQ(2u, plain_traces);
  EXPECT_EQ(0u, routed_traces);

  pony_traceunknown_routed(ctx, child, PONY_TRACE_MUTABLE);
  ponyint_gc_handlestack(ctx);
  ASSERT_NE(nullptr, local(&a, child));
  EXPECT_EQ(1u, local(&a, child)->rc);
  end_epoch(&a);
}

// pony_traceunknown_routed takes an actor, found by its descriptor: the actor
// is counted as a reference to another actor.
TEST_F(GcSharedAddress, UnknownRoutedEntryPointTakesAnActor)
{
  actor_type.dispatch = dispatch_none;
  pony_gc_recv(ctx);
  pony_traceunknown_routed(ctx, &b, PONY_TRACE_OPAQUE);
  ponyint_gc_handlestack(ctx);
  size_t index = HASHMAP_UNKNOWN;
  actorref_t* aref = ponyint_actormap_getactor(&a.gc.foreign, &b, &index);
  ASSERT_NE(nullptr, aref);
  EXPECT_GT(aref->rc, 0u);
  EXPECT_EQ(nullptr, local(&a, &b));
  end_epoch(&a);
}

// An opaque visit to an object with no size at the struct's address doesn't
// mark the address as traced: the struct's field is still counted when it is
// sent.
TEST_F(GcSharedAddress, ZeroSizeVisitDoesNotHideTheStruct)
{
  field_mutability = PONY_TRACE_IMMUTABLE;
  S* s = alloc_s(&a);
  pony_gc_send(ctx, &b);
  pony_traceknown_routed(ctx, s, &zero_type, PONY_TRACE_OPAQUE);
  pony_traceknown_routed(ctx, s, &s_type, PONY_TRACE_IMMUTABLE);
  ponyint_gc_handlestack(ctx);
  ASSERT_NE(nullptr, local(&a, s->d));
  EXPECT_EQ(1u, local(&a, s->d)->rc);
  // The object map records the struct's type for the shared address, not the
  // empty one visited first.
  ASSERT_NE(nullptr, local(&a, s));
  EXPECT_EQ(&s_type, local(&a, s)->type);
  end_epoch(&a);

  // The same holds for the actor that receives them.
  ctx->current = &b;
  pony_gc_recv(ctx);
  pony_traceknown_routed(ctx, s, &zero_type, PONY_TRACE_OPAQUE);
  pony_traceknown_routed(ctx, s, &s_type, PONY_TRACE_IMMUTABLE);
  ponyint_gc_handlestack(ctx);
  ASSERT_NE(nullptr, foreign(&b, &a, s));
  EXPECT_EQ(&s_type, foreign(&b, &a, s)->type);
  end_epoch(&b);
  ctx->current = &a;
}

// Start and end a collection of one actor's heap.
namespace
{
void start_gc(pony_actor_t* actor)
{
  ponyint_heap_startgc(&actor->heap
#ifdef USE_RUNTIMESTATS
    , actor
#endif
    );
}

void end_gc(pony_actor_t* actor)
{
  ponyint_heap_endgc(&actor->heap, 0
#ifdef USE_RUNTIMESTATS
    , actor
#endif
    );
}
}

// An allocation whose start is shared is marked only by a visit of its own
// type, is kept while its start is visited, and loses the record when it is
// freed, so a later allocation in the same slot is marked as usual.
TEST(HeapMarkVisit, SharedStartLastsAsLongAsTheAllocation)
{
  // 16 KiB is a large allocation, whose freed chunk the heap reuses for the
  // next allocation of that size.
  static_assert(16384 > HEAP_MAX, "16 KiB must be a large allocation");
  for(size_t size : {(size_t)64, (size_t)16384})
  {
    SCOPED_TRACE(size);
    ponyint_register_thread();
    pony_actor_t actor{};
    _pony_type_t type{};
    actor.type = &type;
    ponyint_heap_init(&actor.heap);

    // Another allocation, kept throughout, so a small chunk stays in use and
    // the freed slot is reused inside it.
    char* keeper = static_cast<char*>(ponyint_heap_alloc(&actor, &actor.heap,
      size, TRACK_NO_FINALISERS));
    char* p = static_cast<char*>(alloc_shared_start(&actor, size));
    chunk_t* chunk = ponyint_pagemap_get_chunk(p);
    chunk_t* keeper_chunk = ponyint_pagemap_get_chunk(keeper);

    // Each collection that visits its start keeps it, and it stays recorded.
    // A visit of the allocation's own type marks it, and every later visit
    // finds it marked.
    for(int i = 0; i < 2; i++)
    {
      start_gc(&actor);
      ponyint_heap_mark_routed(keeper_chunk, keeper, true);
      EXPECT_EQ(HEAP_MARK_SHARED_START_FIRST,
        ponyint_heap_mark_routed(chunk, p, true));
      EXPECT_EQ(HEAP_MARK_SHARED_START,
        ponyint_heap_mark_routed(chunk, p, true));
      EXPECT_EQ(HEAP_MARK_NEW, ponyint_heap_mark_routed(chunk, p, false));
      EXPECT_EQ(HEAP_MARK_MARKED, ponyint_heap_mark_routed(chunk, p, true));
      EXPECT_EQ(HEAP_MARK_MARKED, ponyint_heap_mark_routed(chunk, p, false));
      end_gc(&actor);
    }

    // A collection that doesn't visit it frees it. An allocation that reuses
    // the memory is marked as usual.
    start_gc(&actor);
    ponyint_heap_mark_routed(keeper_chunk, keeper, true);
    end_gc(&actor);

    char* q = static_cast<char*>(ponyint_heap_alloc(&actor, &actor.heap,
      size, TRACK_NO_FINALISERS));
    ASSERT_EQ(p, q);
    chunk = ponyint_pagemap_get_chunk(q);
    start_gc(&actor);
    EXPECT_EQ(HEAP_MARK_NEW, ponyint_heap_mark_routed(chunk, q, true));
    end_gc(&actor);

    ponyint_heap_destroy(&actor.heap);
    ponyint_unregister_thread();
  }
}

// The allocators compiled code calls for a struct that starts with an
// embedded field record its shared start.
TEST(HeapMarkVisit, SharedStartAllocatorsRecordTheSharedStart)
{
  ponyint_register_thread();
  pony_ctx_t* ctx = pony_ctx();
  pony_actor_t actor{};
  _pony_type_t type{};
  actor.type = &type;
  ponyint_heap_init(&actor.heap);
  ctx->current = &actor;

  char* small = static_cast<char*>(pony_alloc_small_shared_start(ctx,
    ponyint_heap_index(64)));
  char* large = static_cast<char*>(pony_alloc_large_shared_start(ctx,
    HEAP_MAX * 2));

  start_gc(&actor);
  EXPECT_EQ(HEAP_MARK_SHARED_START_FIRST,
    ponyint_heap_mark_routed(ponyint_pagemap_get_chunk(small), small, true));
  EXPECT_EQ(HEAP_MARK_SHARED_START_FIRST,
    ponyint_heap_mark_routed(ponyint_pagemap_get_chunk(large), large, true));
  end_gc(&actor);

  ctx->current = NULL;
  ponyint_heap_destroy(&actor.heap);
  ponyint_unregister_thread();
}

// An interior visit keeps its allocation through the sweep.
TEST(HeapMarkVisit, InteriorVisitKeepsAllocation)
{
  ponyint_register_thread();
  pony_actor_t actor{};
  _pony_type_t type{};
  actor.type = &type;
  ponyint_heap_init(&actor.heap);

  for(size_t size : {(size_t)64, (size_t)HEAP_MAX * 2})
  {
    SCOPED_TRACE(size);
    char* p = static_cast<char*>(ponyint_heap_alloc(&actor, &actor.heap, size,
      TRACK_NO_FINALISERS));
    chunk_t* chunk = ponyint_pagemap_get_chunk(p);
    start_gc(&actor);
    EXPECT_EQ(HEAP_MARK_INTERIOR_FIRST,
      ponyint_heap_mark_routed(chunk, p + 16, true));
    end_gc(&actor);
    void* next = ponyint_heap_alloc(&actor, &actor.heap, size,
      TRACK_NO_FINALISERS);
    EXPECT_NE(static_cast<void*>(p), next);
  }

  ponyint_heap_destroy(&actor.heap);
  ponyint_unregister_thread();
}

TEST(HeapMarkVisit, ReportsInteriorPointers)
{
  ponyint_register_thread();
  pony_actor_t actor{};
  _pony_type_t type{};
  actor.type = &type;
  ponyint_heap_init(&actor.heap);

  // The plain mark reports interior pointers the same way.
  for(bool plain : {false, true})
  {
    for(size_t size : {(size_t)64, (size_t)HEAP_MAX * 2})
    {
      SCOPED_TRACE(plain ? "plain" : "routed");
      SCOPED_TRACE(size);
      char* p = static_cast<char*>(ponyint_heap_alloc(&actor, &actor.heap,
        size, TRACK_NO_FINALISERS));
      chunk_t* chunk = ponyint_pagemap_get_chunk(p);
      auto mark = [&](char* q)
      {
        return plain ? ponyint_heap_mark_plain(chunk, q) :
          ponyint_heap_mark_routed(chunk, q, true);
      };
      start_gc(&actor);
      EXPECT_EQ(HEAP_MARK_INTERIOR_FIRST, mark(p + 16));
      EXPECT_EQ(HEAP_MARK_INTERIOR, mark(p + 16));
      EXPECT_EQ(HEAP_MARK_NEW, mark(p));
      EXPECT_EQ(HEAP_MARK_MARKED, mark(p));
      EXPECT_EQ(HEAP_MARK_COVERED, mark(p + 16));
      end_gc(&actor);
    }
  }

  ponyint_heap_destroy(&actor.heap);
  ponyint_unregister_thread();
}

// The plain mark is for types that can't be at a shared start, so it marks
// such an allocation on the first visit to its start.
TEST(HeapMarkVisit, PlainMarkMarksASharedStart)
{
  ponyint_register_thread();
  pony_actor_t actor{};
  _pony_type_t type{};
  actor.type = &type;
  ponyint_heap_init(&actor.heap);

  for(size_t size : {(size_t)64, (size_t)HEAP_MAX * 2})
  {
    SCOPED_TRACE(size);
    char* p = static_cast<char*>(alloc_shared_start(&actor, size));
    chunk_t* chunk = ponyint_pagemap_get_chunk(p);
    start_gc(&actor);
    EXPECT_EQ(HEAP_MARK_NEW, ponyint_heap_mark_plain(chunk, p));
    EXPECT_EQ(HEAP_MARK_MARKED, ponyint_heap_mark_plain(chunk, p));
    end_gc(&actor);
  }

  ponyint_heap_destroy(&actor.heap);
  ponyint_unregister_thread();
}

// A small slot with a finaliser uses the same bit for "fully constructed" that
// a slot without one uses for a shared start. A routed visit to the start of
// such a slot still marks it: the bit isn't read as a shared start.
TEST(HeapMarkVisit, FinaliserSlotIsNotASharedStart)
{
  ponyint_register_thread();
  pony_ctx_t* ctx = pony_ctx();
  pony_actor_t actor{};
  _pony_type_t actor_type{};
  actor.type = &actor_type;
  ponyint_heap_init(&actor.heap);
  ctx->current = &actor;

  _pony_type_t type{};
  type.final = [](void*) {};
  void** p = static_cast<void**>(ponyint_heap_alloc(&actor, &actor.heap, 64,
    TRACK_ALL_FINALISERS));
  *p = &type;
  ponyint_gc_final_ready(ctx, p);
  chunk_t* chunk = ponyint_pagemap_get_chunk(p);

  // The slot's traceable bit is set, the bit a shared-start read could misread.
  bool traceable = false;
  ponyint_heap_visit_finalisers(&actor.heap,
    [](void* arg, void*, bool t) { *static_cast<bool*>(arg) = t; return true; },
    &traceable, nullptr);
  ASSERT_TRUE(traceable);

  start_gc(&actor);
  EXPECT_EQ(HEAP_MARK_NEW, ponyint_heap_mark_routed(chunk, p, true));
  end_gc(&actor);

  ctx->current = NULL;
  ponyint_heap_destroy(&actor.heap);
  ponyint_unregister_thread();
}

// A shallow mark doesn't mark the allocation: a later visit to its start marks
// it, except a routed visit that may be the start field at a shared start, and
// no later visit is reported as the first.
TEST(HeapMarkVisit, ShallowMarkLeavesTheAllocationToMark)
{
  ponyint_register_thread();
  pony_actor_t actor{};
  _pony_type_t type{};
  actor.type = &type;
  ponyint_heap_init(&actor.heap);

  for(size_t size : {(size_t)64, (size_t)HEAP_MAX * 2})
  {
    SCOPED_TRACE(size);
    char* p = static_cast<char*>(ponyint_heap_alloc(&actor, &actor.heap,
      size, TRACK_NO_FINALISERS));
    chunk_t* chunk = ponyint_pagemap_get_chunk(p);

    start_gc(&actor);
    ponyint_heap_mark_shallow(chunk, p);
    EXPECT_EQ(HEAP_MARK_INTERIOR,
      ponyint_heap_mark_routed(chunk, p + 16, true));
    EXPECT_EQ(HEAP_MARK_NEW, ponyint_heap_mark_plain(chunk, p));
    EXPECT_EQ(HEAP_MARK_COVERED, ponyint_heap_mark_plain(chunk, p + 16));
    end_gc(&actor);

    // The start isn't shared, so a routed visit that may be the start field
    // marks it too.
    start_gc(&actor);
    ponyint_heap_mark_shallow(chunk, p);
    EXPECT_EQ(HEAP_MARK_NEW, ponyint_heap_mark_routed(chunk, p, true));
    end_gc(&actor);

    char* q = static_cast<char*>(alloc_shared_start(&actor, size));
    chunk_t* q_chunk = ponyint_pagemap_get_chunk(q);

    start_gc(&actor);
    ponyint_heap_mark_shallow(q_chunk, q);
    EXPECT_EQ(HEAP_MARK_SHARED_START,
      ponyint_heap_mark_routed(q_chunk, q, true));
    EXPECT_EQ(HEAP_MARK_NEW, ponyint_heap_mark_routed(q_chunk, q, false));
    end_gc(&actor);

    start_gc(&actor);
    ponyint_heap_mark_shallow(q_chunk, q);
    EXPECT_EQ(HEAP_MARK_NEW, ponyint_heap_mark_plain(q_chunk, q));
    end_gc(&actor);
  }

  ponyint_heap_destroy(&actor.heap);
  ponyint_unregister_thread();
}

// A trace of an interface-typed reference reads the descriptor at run time.
// C's descriptor has PONY_EMBED_ROUTED and PONY_EMBED_AT_START, so the trace
// doesn't mark S's allocation when it reaches C at S's address, and a visit as
// S still traces S's other field.
TEST_F(GcSharedAddress, UnknownTraceOfTheFirstFieldLeavesTheStructToTrace)
{
  S* s = alloc_s(&a);
  start_local_mark(&a);
  pony_traceunknown_routed(ctx, s, PONY_TRACE_MUTABLE);
  pony_traceknown_routed(ctx, s, &s_type, PONY_TRACE_MUTABLE);
  ponyint_gc_handlestack(ctx);
  EXPECT_EQ(1u, s_traced);
  EXPECT_EQ(HEAP_MARK_MARKED,
    ponyint_heap_mark_plain(ponyint_pagemap_get_chunk(s->d), s->d));
  end_local_mark(&a);
}

// The object map can record a struct's address as the type of its first field.
// If the owner marked that entry as an immutable root, it would trace only the
// field and mark the struct's allocation, and the struct's other field would
// be freed.
TEST_F(GcSharedAddress, ImmutableEntryAsTheFirstFieldLeavesTheStructToTrace)
{
  _pony_type_t routed_c = c_type;
  routed_c.might_reference_actor = false;
  S* s = alloc_s(&a);
  object_t* obj = ponyint_objectmap_getorput(&a.gc.local, s, &routed_c);
  obj->immutable = true;
  obj->rc = 1;

  start_local_mark(&a);
  ponyint_gc_markimmutable(ctx, &a.gc);
  pony_traceknown_routed(ctx, s, &s_type, PONY_TRACE_MUTABLE);
  ponyint_gc_handlestack(ctx);
  EXPECT_EQ(1u, s_traced);
  EXPECT_EQ(HEAP_MARK_MARKED,
    ponyint_heap_mark_plain(ponyint_pagemap_get_chunk(s->d), s->d));
  end_local_mark(&a);
}

// Another actor's struct sent as its first field, mutable, and then as the
// struct, immutable: the second visit traces the struct but borrows nothing
// more and doesn't make the object immutable.
TEST_F(GcSharedAddress, SendRepeatAsTheStructBorrowsNothingMore)
{
  S* s = alloc_s(&b);
  actorref_t* aref = ponyint_actormap_getorput(&a.gc.foreign, &b);
  aref->rc = GC_INC_MORE;
  object_t* obj = ponyint_actorref_getorput(aref, s, &c_type);
  obj->rc = GC_INC_MORE;
  object_t* d = ponyint_actorref_getorput(aref, s->d, &child_type);
  d->rc = GC_INC_MORE;

  ctx->current = &a;
  pony_gc_send(ctx, &b);
  pony_traceknown_routed(ctx, s, &c_type, PONY_TRACE_MUTABLE);
  pony_traceknown_routed(ctx, s, &s_type, PONY_TRACE_IMMUTABLE);
  ponyint_gc_handlestack(ctx);
  EXPECT_EQ(1u, s_traced);
  EXPECT_EQ(GC_INC_MORE - 1, obj->rc);
  EXPECT_FALSE(obj->immutable);
  end_epoch(&a);
}

// The same visits in a mark of another actor's struct acquire nothing more.
TEST_F(GcSharedAddress, RemoteMarkRepeatAsTheStructAcquiresNothingMore)
{
  S* s = alloc_s(&b);
  actorref_t* aref = ponyint_actormap_getorput(&a.gc.foreign, &b);
  aref->rc = GC_INC_MORE;
  object_t* obj = ponyint_actorref_getorput(aref, s, &c_type);
  obj->rc = GC_INC_MORE;
  object_t* d = ponyint_actorref_getorput(aref, s->d, &child_type);
  d->rc = GC_INC_MORE;

  ctx->current = &a;
  ponyint_gc_mark(ctx);
  pony_traceknown_routed(ctx, s, &c_type, PONY_TRACE_MUTABLE);
  pony_traceknown_routed(ctx, s, &s_type, PONY_TRACE_IMMUTABLE);
  ponyint_gc_handlestack(ctx);
  EXPECT_EQ(1u, s_traced);
  EXPECT_EQ(GC_INC_MORE, obj->rc);
  EXPECT_FALSE(obj->immutable);
  end_epoch(&a);
}

namespace
{
// A class embedded in a class. b_type is routed, as it is when B is also
// embedded at the start of a struct elsewhere in the program.
struct B
{
  pony_type_t* type;
  uint64_t x;
};

struct A
{
  pony_type_t* type;
  B b;
  Child* d;
};

size_t a_traced;
size_t b_traced;

void trace_b(pony_ctx_t* ctx, void* p)
{
  (void)ctx;
  (void)p;
  b_traced++;
}

void trace_a(pony_ctx_t* ctx, void* p)
{
  a_traced++;
  A* a = static_cast<A*>(p);
  trace_b(ctx, &a->b);
  pony_traceknown(ctx, a->d, a->d->type, PONY_TRACE_MUTABLE);
}

class GcEmbeddedInClass : public testing::Test
{
protected:
  pony_ctx_t* ctx;
  pony_actor_t a{};
  _pony_type_t actor_type{};
  _pony_type_t a_type{};
  _pony_type_t b_type{};
  _pony_type_t child_type{};

  void SetUp() override
  {
    ponyint_register_thread();
    ctx = pony_ctx();
    ctx->current = &a;
    a.type = &actor_type;
    ponyint_heap_init(&a.heap);
    ponyint_gc_done(&a.gc);

    a_type.size = sizeof(A);
    a_type.trace = trace_a;
    a_type.might_reference_actor = true;
    b_type.size = sizeof(B);
    b_type.trace = trace_b;
    b_type.might_reference_actor = true;
    b_type.embed_flags = PONY_EMBED_ROUTED;
    child_type.size = sizeof(Child);
    child_type.might_reference_actor = true;
    a_traced = 0;
    b_traced = 0;
  }

  void TearDown() override
  {
    ponyint_gc_free_visits(ctx);
    ponyint_actormap_destroy(&ctx->acquire);
    ctx->current = NULL;
    ponyint_gc_destroy(&a.gc);
    ponyint_heap_destroy(&a.heap);
    ponyint_unregister_thread();
  }

  A* alloc_a()
  {
    Child* child = static_cast<Child*>(ponyint_heap_alloc(&a, &a.heap,
      sizeof(Child), TRACK_NO_FINALISERS));
    child->type = &child_type;
    A* obj = static_cast<A*>(ponyint_heap_alloc(&a, &a.heap, sizeof(A),
      TRACK_NO_FINALISERS));
    obj->type = &a_type;
    obj->b.type = &b_type;
    obj->d = child;
    return obj;
  }

  void start_mark()
  {
    ponyint_heap_startgc(&a.heap
#ifdef USE_RUNTIMESTATS
      , &a
#endif
      );
    ponyint_gc_mark(ctx);
  }

  void end_mark()
  {
    ponyint_heap_endgc(&a.heap, 0
#ifdef USE_RUNTIMESTATS
      , &a
#endif
      );
    ponyint_gc_end_visits(ctx);
    ponyint_gc_done(&a.gc);
  }
};
}

// A mark that reaches B through a pointer into its allocation traces B on the
// first visit and on the first repeat, which is recorded; later visits don't
// trace B, and once the class that starts the allocation is traced, a pointer
// to B needs nothing more.
TEST_F(GcEmbeddedInClass, InteriorVisitsEndAndAreCoveredByTheClass)
{
  A* obj = alloc_a();
  start_mark();
  for(int i = 0; i < 3; i++)
    pony_traceknown_routed(ctx, &obj->b, &b_type, PONY_TRACE_MUTABLE);
  ponyint_gc_handlestack(ctx);
  EXPECT_EQ(2u, b_traced);
  EXPECT_EQ(0u, a_traced);

  pony_traceknown(ctx, obj, &a_type, PONY_TRACE_MUTABLE);
  ponyint_gc_handlestack(ctx);
  EXPECT_EQ(1u, a_traced);
  EXPECT_EQ(3u, b_traced);

  pony_traceknown_routed(ctx, &obj->b, &b_type, PONY_TRACE_MUTABLE);
  ponyint_gc_handlestack(ctx);
  EXPECT_EQ(3u, b_traced);
  end_mark();
}

// A type embedded in a class shares no address, so it takes the plain trace.
// The plain mark bounds repeat visits through a pointer into the allocation the
// same way: B is traced on the first visit and on the first repeat, which is
// recorded; later visits don't trace B, and once A is traced a pointer to B
// needs nothing more.
TEST_F(GcEmbeddedInClass, PlainInteriorVisitsEnd)
{
  _pony_type_t plain_b = b_type;
  plain_b.embed_flags = 0;
  A* obj = alloc_a();
  start_mark();
  for(int i = 0; i < 3; i++)
    pony_traceknown(ctx, &obj->b, &plain_b, PONY_TRACE_MUTABLE);
  ponyint_gc_handlestack(ctx);
  EXPECT_EQ(2u, b_traced);

  pony_traceknown(ctx, obj, &a_type, PONY_TRACE_MUTABLE);
  pony_traceknown(ctx, &obj->b, &plain_b, PONY_TRACE_MUTABLE);
  ponyint_gc_handlestack(ctx);
  EXPECT_EQ(1u, a_traced);
  EXPECT_EQ(3u, b_traced);
  end_mark();
}

// An opaque visit to B, as for a tag reference to it, keeps the allocation that
// holds it through the sweep without tracing B.
TEST_F(GcEmbeddedInClass, OpaqueInteriorVisitKeepsTheAllocation)
{
  A* obj = alloc_a();
  start_mark();
  pony_traceknown_routed(ctx, &obj->b, &b_type, PONY_TRACE_OPAQUE);
  ponyint_gc_handlestack(ctx);
  EXPECT_EQ(0u, b_traced);
  end_mark();

  // Enough allocations of the same size to reuse any freed slot in its chunk.
  for(int i = 0; i < 64; i++)
  {
    void* next = ponyint_heap_alloc(&a, &a.heap, sizeof(A),
      TRACK_NO_FINALISERS);
    ASSERT_NE(static_cast<void*>(obj), next);
  }
}

// Once the class that starts the allocation is traced, a pointer into it to B
// needs nothing more.
TEST_F(GcEmbeddedInClass, InteriorVisitAfterTheClassIsCovered)
{
  A* obj = alloc_a();
  start_mark();
  pony_traceknown(ctx, obj, &a_type, PONY_TRACE_MUTABLE);
  ponyint_gc_handlestack(ctx);
  EXPECT_EQ(1u, b_traced);

  pony_traceknown_routed(ctx, &obj->b, &b_type, PONY_TRACE_MUTABLE);
  ponyint_gc_handlestack(ctx);
  EXPECT_EQ(1u, b_traced);
  end_mark();
}

namespace
{
void dispatch_nothing(pony_ctx_t* ctx, pony_actor_t* self, pony_msg_t* msg)
{
  (void)ctx;
  (void)self;
  (void)msg;
}
}

// Actor descriptors are in the descriptor section, as compiled ones are.
PONY_DESCRIPTOR_SECTION constexpr _pony_type_t small_actor_type =
  test_type((uint32_t)(sizeof(pony_actor_t) + 64), nullptr,
    dispatch_nothing, PONY_EMBED_ACTOR_LOOKUP);

// Descriptors in the descriptor section for the pool-memory tests: a type with
// no dispatch function, an actor type without PONY_EMBED_ACTOR_LOOKUP, and a
// 16-byte actor type with it.
PONY_DESCRIPTOR_SECTION constexpr _pony_type_t not_an_actor_type =
  test_type(64, nullptr, nullptr, PONY_EMBED_ACTOR_LOOKUP);
// Its size isn't a pool size on 32-bit or 64-bit, so its pool block extends
// past it.
PONY_DESCRIPTOR_SECTION constexpr _pony_type_t plain_actor_type =
  test_type((uint32_t)(sizeof(pony_actor_t) + 72), nullptr,
    dispatch_nothing, 0);
PONY_DESCRIPTOR_SECTION constexpr _pony_type_t tiny_actor_type =
  test_type(16, nullptr, dispatch_nothing, PONY_EMBED_ACTOR_LOOKUP);

// An actor type whose descriptor isn't in the descriptor section, as when an
// ELF program is linked without ponyc's linker script.
static struct _pony_type_t writable_actor_type =
  test_type((uint32_t)(sizeof(pony_actor_t) + 64), nullptr,
    dispatch_nothing, PONY_EMBED_ACTOR_LOOKUP);

// The same bytes as tiny_actor_type, but in the constant section, where a
// string literal or a primitive instance can hold bytes that read as an actor
// descriptor.
PONY_CONSTANT_SECTION constexpr _pony_type_t lookalike_actor_type =
  test_type(16, nullptr, dispatch_nothing, PONY_EMBED_ACTOR_LOOKUP);

// An actor whose block comes from an arena's block class, not a size class.
const size_t block_actor_size = POOL_MAX + POOL_ALIGN;
PONY_DESCRIPTOR_SECTION constexpr _pony_type_t block_actor_type =
  test_type((uint32_t)block_actor_size, nullptr,
    dispatch_nothing, PONY_EMBED_ACTOR_LOOKUP);

// Larger than an arena, so the pool gives it a mapping of its own.
const size_t huge_actor_size = 16 * 1024 * 1024;
PONY_DESCRIPTOR_SECTION constexpr _pony_type_t huge_actor_type =
  test_type((uint32_t)huge_actor_size, nullptr,
    dispatch_nothing, PONY_EMBED_ACTOR_LOOKUP);

namespace
{
// The actor whose allocation holds p: the pagemap's actor for an actor
// pony_create recorded there, otherwise ponyint_actor_in_pool's answer.
pony_actor_t* actor_at(void* p)
{
  pony_actor_t* actor = NULL;

  if((ponyint_pagemap_get(p, &actor) == NULL) && (actor != NULL))
    return actor;

  return ponyint_actor_in_pool(p);
}

// Asserts whether the actor's descriptor is in the descriptor section, and how
// the actor is found from field: by pool lookup when its descriptor is there,
// the arena pool is in use and the actor fits an arena, and from the pagemap
// otherwise.
void assert_lookup_path(pony_actor_t* actor, void* field, bool in_section)
{
  ASSERT_EQ(in_section, ponyint_desc_section_holds(actor->type));

  bool by_pool = in_section && ponyint_pool_size_in_arena(actor->type->size);

  pony_actor_t* pagemap_actor = nullptr;
  ponyint_pagemap_get(field, &pagemap_actor);
  ASSERT_EQ(by_pool ? nullptr : actor, pagemap_actor);
}
}

// An actor is found from the address of one of its fields.
TEST(EmbeddedInActor, FindsTheActorFromAnInteriorAddress)
{
  SKIP_WITHOUT_SECTIONS();
  ponyint_register_thread();
  ponyint_section_bounds_init();

  pony_actor_t* actor = pony_create(pony_ctx(), &small_actor_type, true);
  char* field = reinterpret_cast<char*>(actor) + sizeof(pony_actor_t) + 8;
  ASSERT_NO_FATAL_FAILURE(
    assert_lookup_path(actor, field, /*in_section=*/true));
  EXPECT_EQ(actor, actor_at(field));

  uint64_t local = 0;
  EXPECT_EQ(nullptr, actor_at(&local));

  ponyint_destroy(actor);
  ponyint_unregister_thread();
}

namespace
{
// A field embedded in an actor is traced by the call compiled code uses for its
// type: a type that can share an address with an object of another type is
// routed.
void trace_field(pony_ctx_t* ctx, void* field, pony_type_t* t, bool routed)
{
  if(routed)
    pony_traceknown_routed(ctx, field, t, PONY_TRACE_MUTABLE);
  else
    pony_traceknown(ctx, field, t, PONY_TRACE_MUTABLE);
}
}

// An actor that marks a field embedded in another actor adds the field's size
// to its own heap use, as it adds a heap object's size.
TEST(EmbeddedInActor, RemoteMarkOfAnEmbeddedFieldCountsItsSize)
{
  SKIP_WITHOUT_SECTIONS();
  // The owner is found by pool lookup, or from the pagemap for an actor whose
  // descriptor isn't in the descriptor section (and, with the memalign pool,
  // for every actor).
  for(const _pony_type_t* owner_type : {&small_actor_type,
    static_cast<const _pony_type_t*>(&writable_actor_type)})
  for(bool routed : {false, true})
  {
    SCOPED_TRACE(routed ? "routed" : "plain");
    SCOPED_TRACE(owner_type == &small_actor_type ? "small_actor_type" :
      "writable_actor_type");
    ponyint_register_thread();
    ponyint_section_bounds_init();
    pony_ctx_t* ctx = pony_ctx();

    pony_actor_t* owner = pony_create(ctx, owner_type, true);
    char* field = reinterpret_cast<char*>(owner) + sizeof(pony_actor_t) + 8;
    ASSERT_NO_FATAL_FAILURE(
      assert_lookup_path(owner, field,
        /*in_section=*/owner_type == &small_actor_type));
    _pony_type_t field_type{};
    field_type.size = 24;
    field_type.embed_flags = PONY_EMBED_IN_ACTOR |
      (routed ? PONY_EMBED_ROUTED : 0);

    pony_actor_t holder{};
    _pony_type_t holder_type{};
    holder.type = &holder_type;
    ponyint_heap_init(&holder.heap);
    ponyint_gc_done(&holder.gc);
    ctx->current = &holder;

    ponyint_gc_mark(ctx);
    // Marking the owner charges for the actor; measure the field alone.
    ponyint_gc_markactor(ctx, owner);
    size_t before = holder.heap.used;
    trace_field(ctx, field, &field_type, routed);
    ponyint_gc_handlestack(ctx);
    EXPECT_EQ(before + field_type.size, holder.heap.used);

    ponyint_actormap_destroy(&ctx->acquire);
    ponyint_gc_done(&holder.gc);
    ctx->current = NULL;
    ponyint_gc_destroy(&holder.gc);
    ponyint_heap_destroy(&holder.heap);
    ponyint_destroy(owner);
    ponyint_unregister_thread();
  }
}

// An actor that receives a field embedded in another actor adds the field's
// size to its own heap use.
TEST(EmbeddedInActor, ReceiveOfAnEmbeddedFieldCountsItsSize)
{
  SKIP_WITHOUT_SECTIONS();
  // The owner is found by pool lookup, or from the pagemap for an actor whose
  // descriptor isn't in the descriptor section (and, with the memalign pool,
  // for every actor).
  for(const _pony_type_t* owner_type : {&small_actor_type,
    static_cast<const _pony_type_t*>(&writable_actor_type)})
  for(bool routed : {false, true})
  {
    SCOPED_TRACE(routed ? "routed" : "plain");
    SCOPED_TRACE(owner_type == &small_actor_type ? "small_actor_type" :
      "writable_actor_type");
    ponyint_register_thread();
    ponyint_section_bounds_init();
    pony_ctx_t* ctx = pony_ctx();

    pony_actor_t* owner = pony_create(ctx, owner_type, true);
    char* field = reinterpret_cast<char*>(owner) + sizeof(pony_actor_t) + 8;
    ASSERT_NO_FATAL_FAILURE(
      assert_lookup_path(owner, field,
        /*in_section=*/owner_type == &small_actor_type));
    _pony_type_t field_type{};
    field_type.size = 24;
    field_type.embed_flags = PONY_EMBED_IN_ACTOR |
      (routed ? PONY_EMBED_ROUTED : 0);

    pony_actor_t holder{};
    _pony_type_t holder_type{};
    holder.type = &holder_type;
    ponyint_heap_init(&holder.heap);
    ponyint_gc_done(&holder.gc);
    ctx->current = &holder;

    pony_gc_recv(ctx);
    // Receiving the owner charges for the actor; measure the field alone.
    ponyint_gc_recvactor(ctx, owner);
    size_t before = holder.heap.used;
    trace_field(ctx, field, &field_type, routed);
    ponyint_gc_handlestack(ctx);
    EXPECT_EQ(before + field_type.size, holder.heap.used);

    ponyint_gc_end_visits(ctx);
    ponyint_actormap_destroy(&ctx->acquire);
    ponyint_gc_done(&holder.gc);
    ctx->current = NULL;
    ponyint_gc_destroy(&holder.gc);
    ponyint_heap_destroy(&holder.heap);
    ponyint_destroy(owner);
    ponyint_unregister_thread();
  }
}

namespace
{
size_t own_field_traced;

void trace_own_field(pony_ctx_t* ctx, void* p)
{
  (void)ctx;
  (void)p;
  own_field_traced++;
}

void end_own_epoch(pony_ctx_t* ctx, pony_actor_t* actor)
{
  ponyint_gc_end_visits(ctx);
  ponyint_actormap_destroy(&ctx->acquire);
  ponyint_gc_done(&actor->gc);
  ctx->msg_target = NULL;
}
}

// An actor that sends a field embedded in itself, and gets it back, counts it
// as its own object: the counts return to where they started, and it never
// holds or acquires itself. Its own mark leaves the field to its own trace.
TEST(EmbeddedInActor, OwnEmbeddedFieldIsALocalObject)
{
  for(bool routed : {false, true})
  {
    SCOPED_TRACE(routed ? "routed" : "plain");
    ponyint_register_thread();
    ponyint_section_bounds_init();
    pony_ctx_t* ctx = pony_ctx();

    pony_actor_t* owner = pony_create(ctx, &small_actor_type, true);
    char* field = reinterpret_cast<char*>(owner) + sizeof(pony_actor_t) + 8;
    _pony_type_t field_type{};
    field_type.size = 24;
    field_type.trace = trace_own_field;
    field_type.embed_flags = PONY_EMBED_IN_ACTOR |
      (routed ? PONY_EMBED_ROUTED : 0);
    pony_actor_t target{};
    ctx->current = owner;
    size_t rc_before = owner->gc.rc;
    size_t index = HASHMAP_UNKNOWN;

    pony_gc_send(ctx, &target);
    trace_field(ctx, field, &field_type, routed);
    ponyint_gc_handlestack(ctx);
    object_t* obj = ponyint_objectmap_getobject(&owner->gc.local, field,
      &index);
    ASSERT_NE(nullptr, obj);
    EXPECT_EQ(1u, obj->rc);
    EXPECT_EQ(rc_before + 1, owner->gc.rc);
    EXPECT_EQ(0u, ponyint_actormap_size(&owner->gc.foreign));
    EXPECT_EQ(0u, ponyint_actormap_size(&ctx->acquire));
    end_own_epoch(ctx, owner);

    pony_gc_recv(ctx);
    trace_field(ctx, field, &field_type, routed);
    ponyint_gc_handlestack(ctx);
    EXPECT_EQ(0u, obj->rc);
    EXPECT_EQ(rc_before, owner->gc.rc);
    EXPECT_EQ(0u, ponyint_actormap_size(&owner->gc.foreign));
    end_own_epoch(ctx, owner);

    own_field_traced = 0;
    ponyint_gc_mark(ctx);
    trace_field(ctx, field, &field_type, routed);
    ponyint_gc_handlestack(ctx);
    EXPECT_EQ(0u, own_field_traced);
    EXPECT_EQ(0u, ponyint_actormap_size(&owner->gc.foreign));
    EXPECT_EQ(0u, ponyint_actormap_size(&ctx->acquire));
    end_own_epoch(ctx, owner);

    ctx->current = NULL;
    ponyint_destroy(owner);
    ponyint_unregister_thread();
  }
}

// Memory just past the current actor, inside the pool block that holds it, is
// not one of the actor's fields: a visit there is traced as memory no actor
// owns.
TEST(EmbeddedInActor, AddressPastTheCurrentActorIsNotItsField)
{
  ponyint_register_thread();
  ponyint_section_bounds_init();
  pony_ctx_t* ctx = pony_ctx();

  // Without PONY_EMBED_ACTOR_LOOKUP, so no pool lookup or pagemap entry finds
  // the actor from the address past it.
  pony_actor_t* owner = pony_create(ctx, &plain_actor_type, true);
  ASSERT_GT(ponyint_pool_used_size(plain_actor_type.size),
    (size_t)plain_actor_type.size);
  char* past = reinterpret_cast<char*>(owner) + plain_actor_type.size;
  _pony_type_t field_type{};
  field_type.size = 8;
  field_type.trace = trace_own_field;
  field_type.embed_flags = PONY_EMBED_IN_ACTOR;
  ctx->current = owner;

  own_field_traced = 0;
  ponyint_gc_mark(ctx);
  pony_traceknown(ctx, past, &field_type, PONY_TRACE_MUTABLE);
  ponyint_gc_handlestack(ctx);
  EXPECT_EQ(1u, own_field_traced);
  end_own_epoch(ctx, owner);

  ctx->current = NULL;
  ponyint_destroy(owner);
  ponyint_unregister_thread();
}

#ifdef POOL_USE_ARENA
// A destroyed actor's freed block, taken from the pool again as plain memory,
// isn't taken for that actor. The arena pool hands a freed block back for the
// next allocation of its size; the memalign pool need not.
TEST(EmbeddedInActor, DestroyedActorsBlockIsNotAnActor)
{
#if !defined(PONY_NDEBUG) || defined(PONY_ALWAYS_ASSERT)
  GTEST_SKIP() << "the debug pool overwrites a freed block's first word";
#endif
  SKIP_WITHOUT_SECTIONS();
  ponyint_register_thread();
  ponyint_section_bounds_init();
  pony_ctx_t* ctx = pony_ctx();

  for(const _pony_type_t* t : {&small_actor_type, &block_actor_type})
  {
    SCOPED_TRACE(t->size);
    ASSERT_TRUE(ponyint_pool_size_in_arena(t->size));

    pony_actor_t* actor = pony_create(ctx, t, true);
    char* field = reinterpret_cast<char*>(actor) + sizeof(pony_actor_t) + 8;
    ASSERT_NO_FATAL_FAILURE(
      assert_lookup_path(actor, field, /*in_section=*/true));
    ASSERT_EQ(actor, actor_at(field));
    ponyint_destroy(actor);

    // The pool hands the block that was just freed back for the same size.
    void* block = ponyint_pool_alloc_size(t->size);
    ASSERT_EQ(static_cast<void*>(actor), block);
    EXPECT_EQ(nullptr, actor_at(field));

    ponyint_pool_free_size(t->size, block);
  }

  ponyint_unregister_thread();
}
#endif

// An actor too large for an arena is found too.
TEST(EmbeddedInActor, FindsAnActorTooLargeForAnArena)
{
  ponyint_register_thread();
  ponyint_section_bounds_init();
  ASSERT_FALSE(ponyint_pool_size_in_arena(huge_actor_size));

  pony_actor_t* actor = pony_create(pony_ctx(), &huge_actor_type, true);
  char* field = reinterpret_cast<char*>(actor) + huge_actor_size - 8;
  EXPECT_EQ(actor, actor_at(field));

  ponyint_destroy(actor);
  EXPECT_EQ(nullptr, actor_at(field));
  ponyint_unregister_thread();
}

// An actor whose descriptor isn't in the descriptor section is found through
// the pagemap, which forgets it when it is destroyed.
TEST(EmbeddedInActor, FindsAnActorWhoseTypeIsNotInTheDescriptorSection)
{
  ponyint_register_thread();
  ponyint_section_bounds_init();
  ASSERT_FALSE(ponyint_desc_section_holds(&writable_actor_type));

  pony_actor_t* actor = pony_create(pony_ctx(), &writable_actor_type, true);
  char* field = reinterpret_cast<char*>(actor) + sizeof(pony_actor_t) + 8;
  EXPECT_EQ(actor, actor_at(field));

  ponyint_destroy(actor);

  pony_actor_t* pagemap_actor = nullptr;
  EXPECT_EQ(nullptr, ponyint_pagemap_get(field, &pagemap_actor));
  EXPECT_EQ(nullptr, pagemap_actor);
  ponyint_unregister_thread();
}

// An actor recorded in the pagemap has its pagemap entries to itself: pool
// blocks of the actor type's size and of POOL_ALIGN bytes, allocated before and
// after it, aren't taken for it. POOL_ALIGN bytes is the size the pool gives
// the actor, so the POOL_ALIGN blocks come from the actor's size class.
TEST(EmbeddedInActor, PagemapActorSharesNoEntry)
{
  ASSERT_LT(writable_actor_type.size, POOL_ALIGN);
  ponyint_register_thread();
  ponyint_section_bounds_init();

  const size_t sizes[2] = {writable_actor_type.size, POOL_ALIGN};
  char* blocks[2][8];
  for(size_t s = 0; s < 2; s++)
    for(size_t i = 0; i < 4; i++)
      blocks[s][i] = static_cast<char*>(ponyint_pool_alloc_size(sizes[s]));
  pony_actor_t* actor = pony_create(pony_ctx(), &writable_actor_type, true);
  for(size_t s = 0; s < 2; s++)
    for(size_t i = 4; i < 8; i++)
      blocks[s][i] = static_cast<char*>(ponyint_pool_alloc_size(sizes[s]));

  // The actor starts on a pagemap entry, and the entry after it isn't the
  // actor's: an actor recorded in too many entries spills into that one.
  EXPECT_EQ(0u, reinterpret_cast<uintptr_t>(actor) % POOL_ALIGN);
  pony_actor_t* next = nullptr;
  ponyint_pagemap_get(reinterpret_cast<char*>(actor) + POOL_ALIGN, &next);
  EXPECT_NE(actor, next);

  for(size_t s = 0; s < 2; s++)
  {
    for(size_t i = 0; i < 8; i++)
    {
      SCOPED_TRACE(sizes[s]);
      SCOPED_TRACE(i);
      memset(blocks[s][i], 0, sizes[s]);
      EXPECT_EQ(nullptr, actor_at(blocks[s][i] + 8));
    }
  }

  ponyint_destroy(actor);
  for(size_t s = 0; s < 2; s++)
    for(size_t i = 0; i < 8; i++)
      ponyint_pool_free_size(sizes[s], blocks[s][i]);
  ponyint_unregister_thread();
}

// An actor type whose actors are recorded in the pagemap. Its size covers three
// pagemap entries, and the pool rounds it up to a block that covers four.
static struct _pony_type_t multi_entry_actor_type =
  test_type((uint32_t)(2 * POOL_ALIGN + 52), nullptr, dispatch_nothing,
    PONY_EMBED_ACTOR_LOOKUP);

// An actor recorded in the pagemap is recorded in every entry of its pool
// block, and destroying it forgets every one of them.
TEST(EmbeddedInActor, PagemapActorIsForgottenAcrossItsWholeBlock)
{
  ponyint_register_thread();
  ponyint_section_bounds_init();
  ASSERT_FALSE(ponyint_desc_section_holds(&multi_entry_actor_type));

  size_t block = ponyint_pool_used_size(multi_entry_actor_type.size);
  size_t size_entries =
    (multi_entry_actor_type.size + POOL_ALIGN - 1) / POOL_ALIGN;
  ASSERT_GT(block / POOL_ALIGN, size_entries);

  pony_actor_t* actor = pony_create(pony_ctx(), &multi_entry_actor_type,
    true);
  char* base = reinterpret_cast<char*>(actor);

  for(size_t offset = 0; offset < block; offset += POOL_ALIGN)
  {
    SCOPED_TRACE(offset);
    pony_actor_t* pagemap_actor = nullptr;
    ponyint_pagemap_get(base + offset, &pagemap_actor);
    EXPECT_EQ(actor, pagemap_actor);
  }

  ponyint_destroy(actor);

  for(size_t offset = 0; offset < block; offset += POOL_ALIGN)
  {
    SCOPED_TRACE(offset);
    pony_actor_t* pagemap_actor = nullptr;
    ponyint_pagemap_get(base + offset, &pagemap_actor);
    EXPECT_NE(actor, pagemap_actor);
  }

  ponyint_unregister_thread();
}

#ifdef USE_RUNTIMESTATS
// An actor recorded in the pagemap is counted at the size the pool gives it,
// the same when it is created and when it is destroyed.
TEST(EmbeddedInActor, PagemapActorIsCountedAtItsAllocationSize)
{
  ASSERT_LT(writable_actor_type.size, POOL_ALIGN);
  ponyint_register_thread();
  ponyint_section_bounds_init();
  pony_ctx_t* ctx = pony_ctx();

  int64_t before = ctx->schedulerstats.mem_allocated_actors;
  pony_actor_t* actor = pony_create(ctx, &writable_actor_type, true);
  size_t size = ponyint_pool_used_size(POOL_ALIGN);
  EXPECT_EQ(size, ponyint_actor_alloc_size(actor));
  EXPECT_EQ(before + (int64_t)size, ctx->schedulerstats.mem_allocated_actors);

  ponyint_destroy(actor);
  EXPECT_EQ(before, ctx->schedulerstats.mem_allocated_actors);
  ponyint_unregister_thread();
}
#endif

namespace
{
// Restores the descriptor section's bounds when a test that changes them ends,
// however it ends.
struct SavedDescriptorBounds
{
  uintptr_t start = ponyint_desc_section_start;
  uintptr_t end = ponyint_desc_section_end;

  ~SavedDescriptorBounds()
  {
    ponyint_desc_section_start = start;
    ponyint_desc_section_end = end;
  }
};
}

// When the descriptor section ends inside an actor type's descriptor, actors of
// that type are still found from their embedded fields: creation and lookup
// agree that the descriptor isn't in the section.
TEST(EmbeddedInActor, DescriptorPartlyInTheDescriptorSection)
{
  ponyint_register_thread();
  ponyint_section_bounds_init();
  SavedDescriptorBounds saved;
  // The actor is created and destroyed under the same bounds, as sections.h
  // requires.
  ponyint_desc_section_start = (uintptr_t)&small_actor_type;
  ponyint_desc_section_end =
    (uintptr_t)&small_actor_type + (sizeof(_pony_type_t) / 2);

  pony_actor_t* actor = pony_create(pony_ctx(), &small_actor_type, true);
  char* field = reinterpret_cast<char*>(actor) + sizeof(pony_actor_t) + 8;
  EXPECT_EQ(actor, actor_at(field));
  ponyint_destroy(actor);
  ponyint_unregister_thread();
}

// Pool memory handed to Pony through FFI isn't taken for an actor unless its
// first word is an actor descriptor in the descriptor section whose type has
// PONY_EMBED_ACTOR_LOOKUP and whose size reaches the address.
TEST(EmbeddedInActor, PoolMemoryThatIsNotAnActor)
{
  SKIP_WITHOUT_SECTIONS();
  ponyint_register_thread();
  ponyint_section_bounds_init();

  size_t size = sizeof(pony_actor_t) + 64;
  char* block = static_cast<char*>(ponyint_pool_alloc_size(size));
  memset(block, 0, size);
  EXPECT_EQ(nullptr, actor_at(block + 16));

  // A first word in the descriptor section that isn't an actor descriptor.
  *reinterpret_cast<const _pony_type_t**>(block) = &not_an_actor_type;
  EXPECT_EQ(nullptr, actor_at(block + 16));

  // An actor descriptor for a type with no embedded field.
  *reinterpret_cast<const _pony_type_t**>(block) = &plain_actor_type;
  EXPECT_EQ(nullptr, actor_at(block + 16));

  // An actor descriptor, but the address is past that actor's size.
  *reinterpret_cast<const _pony_type_t**>(block) = &tiny_actor_type;
  EXPECT_EQ(nullptr, actor_at(block + 16));
#ifdef POOL_USE_ARENA
  // In the arena pool, ponyint_pool_base finds the allocation's start, and
  // ponyint_actor_in_pool takes it for an actor by its descriptor. The
  // memalign pool has no lookup, so its actors are recorded in the pagemap.
  EXPECT_EQ(reinterpret_cast<pony_actor_t*>(block),
    ponyint_actor_in_pool(block + 8));

  // Bytes that read as an actor descriptor, in the constant section rather
  // than the descriptor section, as a string literal or a primitive instance
  // can.
  *reinterpret_cast<const _pony_type_t**>(block) = &lookalike_actor_type;
  EXPECT_EQ(nullptr, ponyint_actor_in_pool(block + 8));

  {
    SavedDescriptorBounds saved;

    // A descriptor that ends exactly where the descriptor section ends.
    *reinterpret_cast<const _pony_type_t**>(block) = &tiny_actor_type;
    ponyint_desc_section_start = (uintptr_t)&tiny_actor_type;
    ponyint_desc_section_end =
      (uintptr_t)&tiny_actor_type + sizeof(_pony_type_t);
    EXPECT_EQ(reinterpret_cast<pony_actor_t*>(block),
      ponyint_actor_in_pool(block + 8));

    // A descriptor that starts in the descriptor section but ends past it.
    ponyint_desc_section_end =
      (uintptr_t)&tiny_actor_type + sizeof(_pony_type_t) - 1;
    EXPECT_EQ(nullptr, actor_at(block + 8));

    // A descriptor that starts before the descriptor section and ends in it.
    ponyint_desc_section_start = (uintptr_t)&tiny_actor_type + 8;
    ponyint_desc_section_end =
      (uintptr_t)&tiny_actor_type + sizeof(_pony_type_t);
    EXPECT_EQ(nullptr, actor_at(block + 8));

    // A descriptor in the descriptor section that isn't aligned: a copy of an
    // actor descriptor one byte into a buffer.
    alignas(16) static char misaligned[sizeof(_pony_type_t) + 1];
    memcpy(misaligned + 1, &tiny_actor_type, sizeof(_pony_type_t));
    ponyint_desc_section_start = (uintptr_t)misaligned;
    ponyint_desc_section_end = (uintptr_t)misaligned + sizeof(misaligned);
    *reinterpret_cast<char**>(block) = misaligned + 1;
    EXPECT_EQ(nullptr, actor_at(block + 8));
  }
#endif

  ponyint_pool_free_size(size, block);
  ponyint_unregister_thread();
}
