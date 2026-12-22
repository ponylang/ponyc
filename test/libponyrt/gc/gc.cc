#include <platform.h>
#include <ponyassert.h>

#include <actor/actor.h>
#include <gc/embedflags.h>
#include <gc/gc.h>
#include <gc/trace.h>
#include <mem/heap.h>
#include <mem/pagemap.h>
#include <mem/pool.h>
#include <sched/scheduler.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

// One GC epoch (a message send, a message receive, or a GC mark) can reach
// the same object through several aliases in any order, such as a tag and a
// val in one message.

namespace
{
// A child larger than its parent, so the two are in different size classes
// and add different amounts of heap pressure.
struct Child
{
  pony_type_t* type;
  size_t pad[8];
};

struct Parent
{
  pony_type_t* type;
  Child* child;
};

size_t parent_traced;

void trace_parent(pony_ctx_t* ctx, void* p)
{
  parent_traced++;
  Parent* parent = static_cast<Parent*>(p);
  pony_traceknown(ctx, parent->child, parent->child->type, PONY_TRACE_MUTABLE);
}

// An object that holds a parent as a val.
struct Holder
{
  pony_type_t* type;
  Parent* parent;
};

void trace_holder(pony_ctx_t* ctx, void* p)
{
  Holder* holder = static_cast<Holder*>(p);
  pony_traceknown(ctx, holder->parent, holder->parent->type,
    PONY_TRACE_IMMUTABLE);
}

struct Deep
{
  const char* name;
  int mutability;
  bool might_reference_actor;
};

const Deep VAL = {"val", PONY_TRACE_IMMUTABLE, false};
const Deep VAL_MIGHT_REFERENCE_ACTOR =
  {"val-might-reference-actor", PONY_TRACE_IMMUTABLE, true};
const Deep ISO = {"iso", PONY_TRACE_MUTABLE, false};
const Deep ISO_MIGHT_REFERENCE_ACTOR =
  {"iso-might-reference-actor", PONY_TRACE_MUTABLE, true};
const Deep deep_cases[] =
  {VAL, VAL_MIGHT_REFERENCE_ACTOR, ISO, ISO_MIGHT_REFERENCE_ACTOR};

bool is_val(const Deep& d)
{
  return d.mutability == PONY_TRACE_IMMUTABLE;
}

bool traces_fields(const Deep& d)
{
  return !is_val(d) || d.might_reference_actor;
}

enum Visit { TagAlias, DeepAlias };

using Sequence = std::vector<Visit>;

std::vector<Sequence> all_sequences()
{
  std::vector<Sequence> out;
  for(size_t len = 1; len <= 3; len++)
  {
    for(size_t bits = 0; bits < ((size_t)1 << len); bits++)
    {
      Sequence s;
      for(size_t i = 0; i < len; i++)
        s.push_back(((bits >> i) & 1) ? DeepAlias : TagAlias);
      out.push_back(s);
    }
  }
  return out;
}

bool has_deep(const Sequence& s)
{
  for(Visit v : s)
    if(v == DeepAlias)
      return true;
  return false;
}

std::string describe(const Deep& d, const Sequence& s)
{
  std::string out = d.name;
  out += ":";
  for(Visit v : s)
    out += (v == DeepAlias) ? " DeepAlias" : " TagAlias";
  return out;
}

struct Seed
{
  size_t rc;
  bool immutable;
};

// The mutability of each visit to one object in one trace.
using Mutabilities = std::vector<int>;

// Every sequence of up to three visits that has a mutable one.
std::vector<Mutabilities> mutable_sequences()
{
  const int modes[] =
    {PONY_TRACE_MUTABLE, PONY_TRACE_IMMUTABLE, PONY_TRACE_OPAQUE};
  std::vector<Mutabilities> out;
  std::vector<Mutabilities> shorter = {{}};
  for(size_t len = 1; len <= 3; len++)
  {
    std::vector<Mutabilities> longer;
    for(const Mutabilities& s : shorter)
    {
      for(int mode : modes)
      {
        longer.push_back(s);
        longer.back().push_back(mode);
      }
    }

    for(const Mutabilities& s : longer)
    {
      if(std::count(s.begin(), s.end(), PONY_TRACE_MUTABLE) > 0)
        out.push_back(s);
    }

    shorter = longer;
  }
  return out;
}

bool immutable_before_mutable(const Mutabilities& s)
{
  for(int mutability : s)
  {
    if(mutability == PONY_TRACE_MUTABLE)
      return false;
    if(mutability == PONY_TRACE_IMMUTABLE)
      return true;
  }
  return false;
}

std::string describe(pony_type_t* t, const Mutabilities& s)
{
  std::string out = t->might_reference_actor ?
    "might reference an actor:" : "can't reference an actor:";
  for(int mutability : s)
    out += (mutability == PONY_TRACE_MUTABLE) ? " mutable" :
      (mutability == PONY_TRACE_IMMUTABLE) ? " immutable" : " opaque";
  return out;
}

std::string describe(const Seed& seed)
{
  return ", seed rc " + std::to_string(seed.rc) +
    (seed.immutable ? ", recorded as immutable" : "");
}

// An actor that already held a counted reference must trace the fields
// until the owner receives its first immutable acquire for the object.
size_t remote_val_traced(const Deep& d, const Seed& seed)
{
  if(d.might_reference_actor)
    return 1;

  if(!seed.immutable && (seed.rc > 0))
    return 1;

  return 0;
}

size_t chunk_size(void* p)
{
  return ponyint_heap_size(ponyint_pagemap_get_chunk(p));
}

class GcAliasOrder : public testing::Test
{
protected:
  pony_ctx_t* ctx;
  pony_actor_t a{};
  pony_actor_t b{};
  _pony_type_t actor_type{};
  _pony_type_t parent_type{};
  _pony_type_t parent_type_r{};
  _pony_type_t child_type{};
  _pony_type_t holder_type{};

  void SetUp() override
  {
    ponyint_register_thread();
    ctx = pony_ctx();
    ctx->current = &a;
    a.type = &actor_type;
    b.type = &actor_type;
    ponyint_heap_init(&a.heap);
    ponyint_heap_init(&b.heap);

    // A zero-initialised gc_t records the actor's own reference as already
    // counted in epoch 0. Start both actors in their first live epoch.
    ponyint_gc_done(&a.gc);
    ponyint_gc_done(&b.gc);

    parent_type.size = sizeof(Parent);
    parent_type.trace = trace_parent;
    parent_type_r = parent_type;
    parent_type_r.might_reference_actor = true;
    child_type.size = sizeof(Child);
    holder_type.size = sizeof(Holder);
    holder_type.trace = trace_holder;
    holder_type.might_reference_actor = true;
  }

  void TearDown() override
  {
    ponyint_actormap_destroy(&ctx->acquire);
    ctx->current = NULL;
    ctx->msg_target = NULL;
    ponyint_gc_destroy(&a.gc);
    ponyint_gc_destroy(&b.gc);
    ponyint_heap_destroy(&a.heap);
    ponyint_heap_destroy(&b.heap);
    ponyint_unregister_thread();
  }

  pony_type_t* type_for(const Deep& d)
  {
    return d.might_reference_actor ? &parent_type_r : &parent_type;
  }

  Parent* alloc_parent(pony_actor_t* owner, const Deep& d)
  {
    Child* child = static_cast<Child*>(ponyint_heap_alloc(owner, &owner->heap,
      sizeof(Child), TRACK_NO_FINALISERS));
    child->type = &child_type;
    Parent* parent = static_cast<Parent*>(ponyint_heap_alloc(owner,
      &owner->heap, sizeof(Parent), TRACK_NO_FINALISERS));
    parent->type = type_for(d);
    parent->child = child;
    return parent;
  }

  void trace(Parent* p, const Deep& d, const Sequence& s)
  {
    parent_traced = 0;
    for(Visit v : s)
    {
      if(v == DeepAlias)
        pony_traceknown(ctx, p, type_for(d), d.mutability);
      else
        pony_traceknown(ctx, p, type_for(d), PONY_TRACE_OPAQUE);
    }
    ponyint_gc_handlestack(ctx);
  }

  void trace_as(Parent* p, const Mutabilities& sequence)
  {
    parent_traced = 0;
    for(int mutability : sequence)
      pony_traceknown(ctx, p, p->type, mutability);
    ponyint_gc_handlestack(ctx);
  }

  // These actors have no scheduler to deliver acquire messages.
  void end_epoch()
  {
    ponyint_actormap_destroy(&ctx->acquire);
    ponyint_gc_done(&a.gc);
    ctx->msg_target = NULL;
  }

  object_t* local(void* p)
  {
    size_t index = HASHMAP_UNKNOWN;
    return ponyint_objectmap_getobject(&a.gc.local, p, &index);
  }

  actorref_t* foreign_ref()
  {
    size_t index = HASHMAP_UNKNOWN;
    return ponyint_actormap_getactor(&a.gc.foreign, &b, &index);
  }

  object_t* foreign(void* p)
  {
    actorref_t* aref = foreign_ref();
    return (aref == NULL) ? NULL : ponyint_actorref_getobject(aref, p);
  }

  object_t* acquired(void* p)
  {
    size_t index = HASHMAP_UNKNOWN;
    actorref_t* aref = ponyint_actormap_getactor(&ctx->acquire, &b, &index);
    return (aref == NULL) ? NULL : ponyint_actorref_getobject(aref, p);
  }

  size_t acquired_actor_rc()
  {
    size_t index = HASHMAP_UNKNOWN;
    actorref_t* aref = ponyint_actormap_getactor(&ctx->acquire, &b, &index);
    return (aref == NULL) ? 0 : aref->rc;
  }

  size_t acquired_rc(void* p)
  {
    object_t* obj = acquired(p);
    return (obj == NULL) ? 0 : obj->rc;
  }

  object_t* seed_foreign(Parent* p, const Deep& d, size_t rc, bool immutable)
  {
    actorref_t* aref = ponyint_actormap_getorput(&a.gc.foreign, &b);
    object_t* obj = ponyint_actorref_getorput(aref, p, type_for(d));
    obj->rc = rc;
    obj->immutable = immutable;
    return obj;
  }
};
}

TEST_F(GcAliasOrder, SendLocal)
{
  for(const Deep& d : deep_cases)
  {
    for(const Sequence& s : all_sequences())
    {
      // A box field of an iso is traced as mutable and can hold a val, so a
      // mutable visit can find an object already recorded as immutable.
      for(bool recorded : {false, true})
      {
        SCOPED_TRACE(describe(d, s) +
          (recorded ? ", recorded as immutable" : ""));
        Parent* p = alloc_parent(&a, d);
        size_t actor_rc = a.gc.rc;

        if(recorded)
          ponyint_objectmap_getorput(&a.gc.local, p, type_for(d))->immutable =
            true;

        pony_gc_send(ctx, &b);
        trace(p, d, s);

        object_t* obj = local(p);
        ASSERT_NE(nullptr, obj);
        EXPECT_EQ(1u, obj->rc);
        EXPECT_EQ(actor_rc + 1, a.gc.rc);

        object_t* child = local(p->child);

        if(has_deep(s))
        {
          EXPECT_EQ(is_val(d) || recorded, obj->immutable);
          EXPECT_EQ(traces_fields(d) ? 1u : 0u, parent_traced);

          if(traces_fields(d))
          {
            ASSERT_NE(nullptr, child);
            EXPECT_EQ(1u, child->rc);
          } else {
            EXPECT_EQ(nullptr, child);
          }
        } else {
          EXPECT_EQ(recorded, obj->immutable);
          EXPECT_EQ(0u, parent_traced);
          EXPECT_EQ(nullptr, child);
        }

        end_epoch();
      }
    }
  }
}

TEST_F(GcAliasOrder, RecvLocal)
{
  for(const Deep& d : deep_cases)
  {
    for(const Sequence& s : all_sequences())
    {
      for(bool recorded : {false, true})
      {
        SCOPED_TRACE(describe(d, s) +
          (recorded ? ", recorded as immutable" : ""));
        Parent* p = alloc_parent(&a, d);

        // The receive supplies the missing parent descriptor. It consumes the
        // child's reference only if it traces the parent's fields.
        object_t* obj = ponyint_objectmap_getorput(&a.gc.local, p, nullptr);
        obj->rc = 1;
        obj->immutable = recorded;
        object_t* child = ponyint_objectmap_getorput(&a.gc.local, p->child,
          &child_type);
        child->rc = 1;
        a.gc.rc++;
        size_t actor_rc = a.gc.rc;

        pony_gc_recv(ctx);
        trace(p, d, s);

        // A later untyped visit must preserve the descriptor.
        pony_trace(ctx, p);
        EXPECT_EQ(type_for(d), obj->type);
        EXPECT_EQ(0u, obj->rc);
        EXPECT_EQ(actor_rc - 1, a.gc.rc);

        if(has_deep(s))
        {
          EXPECT_EQ(is_val(d) || recorded, obj->immutable);
          EXPECT_EQ(traces_fields(d) ? 1u : 0u, parent_traced);
          EXPECT_EQ(traces_fields(d) ? 0u : 1u, child->rc);
        } else {
          EXPECT_EQ(recorded, obj->immutable);
          EXPECT_EQ(0u, parent_traced);
          EXPECT_EQ(1u, child->rc);
        }

        end_epoch();
      }
    }
  }
}

TEST_F(GcAliasOrder, RecvRemote)
{
  // The first object received from b adds heap pressure for b itself.
  pony_gc_recv(ctx);
  trace(alloc_parent(&b, VAL), VAL, {TagAlias});
  end_epoch();

  for(const Deep& d : deep_cases)
  {
    Parent* reference = alloc_parent(&b, d);
    size_t used = a.heap.used;
    pony_gc_recv(ctx);
    trace(reference, d, {DeepAlias});
    size_t deep_only_pressure = a.heap.used - used;
    end_epoch();

    reference = alloc_parent(&b, d);
    used = a.heap.used;
    pony_gc_recv(ctx);
    trace(reference, d, {TagAlias});
    size_t tag_only_pressure = a.heap.used - used;
    end_epoch();

    // This actor doesn't trace a val that can't reference an actor, so it
    // adds pressure beyond the val's own size for what the val reaches.
    if(!traces_fields(d))
      EXPECT_GT(deep_only_pressure, chunk_size(reference));

    for(const Sequence& s : all_sequences())
    {
      SCOPED_TRACE(describe(d, s));
      Parent* p = alloc_parent(&b, d);
      actorref_t* aref = foreign_ref();
      size_t actor_rc = (aref == NULL) ? 0 : aref->rc;
      used = a.heap.used;

      pony_gc_recv(ctx);
      trace(p, d, s);

      object_t* obj = foreign(p);
      ASSERT_NE(nullptr, obj);
      EXPECT_EQ(1u, obj->rc);
      EXPECT_EQ(actor_rc + 1, foreign_ref()->rc);

      object_t* child = foreign(p->child);

      if(has_deep(s))
      {
        EXPECT_EQ(is_val(d), obj->immutable);
        EXPECT_EQ(traces_fields(d) ? 1u : 0u, parent_traced);
        EXPECT_EQ(deep_only_pressure, a.heap.used - used);

        if(traces_fields(d))
        {
          ASSERT_NE(nullptr, child);
          EXPECT_EQ(1u, child->rc);
        } else {
          EXPECT_EQ(nullptr, child);
        }
      } else {
        EXPECT_FALSE(obj->immutable);
        EXPECT_EQ(0u, parent_traced);
        EXPECT_EQ(tag_only_pressure, a.heap.used - used);
        EXPECT_EQ(nullptr, child);
      }

      end_epoch();
    }
  }
}

TEST_F(GcAliasOrder, RecvRemoteAlreadyHeld)
{
  for(const Deep& d : deep_cases)
  {
    for(const Seed& seed : {Seed{1, false}, Seed{1, true}})
    {
      for(const Sequence& s : all_sequences())
      {
        if(!has_deep(s))
          continue;

        SCOPED_TRACE(describe(d, s) + (seed.immutable ? " immutable" :
          " mutable"));
        Parent* p = alloc_parent(&b, d);
        object_t* obj = seed_foreign(p, d, seed.rc, seed.immutable);
        foreign_ref()->rc++;
        size_t used = a.heap.used;

        pony_gc_recv(ctx);
        trace(p, d, s);

        EXPECT_EQ(seed.rc + 1, obj->rc);
        EXPECT_EQ(is_val(d) || seed.immutable, obj->immutable);

        EXPECT_EQ(traces_fields(d) ? 1u : 0u, parent_traced);
        EXPECT_EQ(traces_fields(d) ? chunk_size(p->child) : 0,
          a.heap.used - used);
        end_epoch();
      }
    }
  }
}

TEST_F(GcAliasOrder, SendRemote)
{
  const Seed seeds[] = {{0, false}, {1, false}, {2, false}, {1, true},
    {2, true}};

  for(const Deep& d : deep_cases)
  {
    for(const Seed& seed : seeds)
    {
      for(const Sequence& s : all_sequences())
      {
        SCOPED_TRACE(describe(d, s) + describe(seed));
        Parent* p = alloc_parent(&b, d);
        object_t* obj = seed_foreign(p, d, seed.rc, seed.immutable);
        size_t owner_rc = foreign_ref()->rc;

        pony_gc_send(ctx, &b);
        trace(p, d, s);

        // The message holds one reference to the object and one to its owner.
        // Whatever this actor adds to its own counts, it also acquires from
        // the owner.
        EXPECT_EQ(seed.rc + acquired_rc(p), obj->rc + 1);
        EXPECT_EQ(owner_rc + acquired_actor_rc(), foreign_ref()->rc + 1);
        EXPECT_EQ(a.gc.mark, foreign_ref()->mark);

        bool upgrade = has_deep(s) && is_val(d) && !seed.immutable;
        EXPECT_EQ(((seed.rc <= 1) || upgrade) ? GC_INC_MORE : 0u,
          acquired_rc(p));

        if(seed.immutable && (seed.rc > 1))
          EXPECT_EQ(nullptr, acquired(p));

        if(!has_deep(s))
        {
          EXPECT_EQ(seed.immutable, obj->immutable);
          EXPECT_EQ(0u, parent_traced);
        } else if(is_val(d)) {
          EXPECT_TRUE(obj->immutable);

          if(!seed.immutable)
          {
            object_t* acq = acquired(p);
            ASSERT_NE(nullptr, acq);
            EXPECT_TRUE(acq->immutable);
          }

          EXPECT_EQ(remote_val_traced(d, seed), parent_traced);
        } else {
          EXPECT_EQ(seed.immutable, obj->immutable);
          EXPECT_EQ(1u, parent_traced);
        }

        if(parent_traced == 1)
        {
          object_t* child = foreign(p->child);
          ASSERT_NE(nullptr, child);
          EXPECT_EQ(static_cast<size_t>(GC_INC_MORE), acquired_rc(p->child));
          EXPECT_EQ(static_cast<size_t>(GC_INC_MORE - 1), child->rc);
        }

        end_epoch();
      }
    }
  }
}

// A trace with a mutable visit of an object traces the object's fields once, on
// both ends of a message, whatever other visits the trace makes. The owner, b,
// sends the object to a, for each combination of whether a and b have recorded
// it as immutable. Then a records the object as immutable and sends it back.
TEST_F(GcAliasOrder, MessageWithAMutableVisitTracesFieldsOnBothEnds)
{
  for(const Deep& d : {ISO, ISO_MIGHT_REFERENCE_ACTOR})
  {
    for(const Mutabilities& sequence : mutable_sequences())
    {
      for(int recorded = 0; recorded < 4; recorded++)
      {
        bool a_immutable = (recorded & 1) != 0;
        bool b_immutable = (recorded & 2) != 0;
        SCOPED_TRACE(describe(type_for(d), sequence) +
          (a_immutable ? ", a recorded it as immutable" : "") +
          (b_immutable ? ", b recorded it as immutable" : ""));
        Parent* p = alloc_parent(&b, d);
        size_t index = HASHMAP_UNKNOWN;
        size_t a_rc = a_immutable ? 1 : 0;
        object_t* a_obj = seed_foreign(p, d, a_rc, a_immutable);
        object_t* b_obj = ponyint_objectmap_getorput(&b.gc.local, p, p->type);
        b_obj->immutable = b_immutable;

        ctx->current = &b;
        pony_gc_send(ctx, &a);
        trace_as(p, sequence);
        EXPECT_EQ(1u, parent_traced);
        object_t* b_child = ponyint_objectmap_getobject(&b.gc.local, p->child,
          &index);
        ASSERT_NE(nullptr, b_child);
        EXPECT_EQ(1u, b_obj->rc);
        EXPECT_EQ(1u, b_child->rc);
        EXPECT_EQ(b_immutable || immutable_before_mutable(sequence),
          b_obj->immutable);
        ponyint_gc_done(&b.gc);

        ctx->current = &a;
        pony_gc_recv(ctx);
        trace_as(p, sequence);
        EXPECT_EQ(1u, parent_traced);
        ASSERT_NE(nullptr, foreign(p->child));
        EXPECT_EQ(a_rc + 1, a_obj->rc);
        EXPECT_EQ(1u, foreign(p->child)->rc);
        EXPECT_EQ(a_immutable || immutable_before_mutable(sequence),
          a_obj->immutable);
        end_epoch();

        // Give a two references, so that it sends one of its own, and record
        // the object as immutable in a, so that an immutable visit acquires
        // nothing.
        a_obj->rc = 2;
        a_obj->immutable = true;
        foreign(p->child)->rc = 2;
        foreign_ref()->rc = 2;
        pony_gc_send(ctx, &b);
        trace_as(p, sequence);
        EXPECT_EQ(1u, parent_traced);
        EXPECT_EQ(1u, a_obj->rc);
        EXPECT_EQ(1u, foreign(p->child)->rc);
        end_epoch();

        ctx->current = &b;
        pony_gc_recv(ctx);
        trace_as(p, sequence);
        EXPECT_EQ(1u, parent_traced);
        EXPECT_EQ(0u, b_obj->rc);
        EXPECT_EQ(0u, b_child->rc);
        ponyint_gc_done(&b.gc);
        ctx->current = &a;
        end_epoch();
      }
    }
  }
}

// The sender doesn't own the object, so it may first acquire references from
// the owner. A trace with a mutable visit still traces the fields once.
TEST_F(GcAliasOrder, RemoteSendWithAMutableVisitTracesFields)
{
  for(const Deep& d : {ISO, ISO_MIGHT_REFERENCE_ACTOR})
  {
    for(const Mutabilities& sequence : mutable_sequences())
    {
      for(const Seed& seed : {Seed{0, false}, Seed{1, false}, Seed{2, false},
        Seed{1, true}, Seed{2, true}})
      {
        SCOPED_TRACE(describe(type_for(d), sequence) + describe(seed));
        Parent* p = alloc_parent(&b, d);
        object_t* obj = seed_foreign(p, d, seed.rc, seed.immutable);

        pony_gc_send(ctx, &b);
        trace_as(p, sequence);
        EXPECT_EQ(1u, parent_traced);

        // The sender acquires references when it has fewer than two, so that it
        // can send one and keep one. It also acquires when it first records the
        // object as immutable, because the owner records that from the acquire.
        bool newly_immutable =
          !seed.immutable && immutable_before_mutable(sequence);
        size_t more = ((seed.rc <= 1) || newly_immutable) ? GC_INC_MORE : 0;
        EXPECT_EQ(more, acquired_rc(p));
        EXPECT_EQ(seed.rc + more - 1, obj->rc);
        EXPECT_EQ(seed.immutable || newly_immutable, obj->immutable);

        if(newly_immutable)
        {
          ASSERT_NE(nullptr, acquired(p));
          EXPECT_TRUE(acquired(p)->immutable);
        }

        ASSERT_NE(nullptr, foreign(p->child));
        EXPECT_EQ(static_cast<size_t>(GC_INC_MORE), acquired_rc(p->child));
        EXPECT_EQ(static_cast<size_t>(GC_INC_MORE - 1),
          foreign(p->child)->rc);
        end_epoch();
      }
    }
  }
}

TEST_F(GcAliasOrder, RemoteMarkWithAMutableVisitTracesFields)
{
  for(const Deep& d : {ISO, ISO_MIGHT_REFERENCE_ACTOR})
  {
    for(const Mutabilities& sequence : mutable_sequences())
    {
      for(const Seed& seed : {Seed{0, false}, Seed{GC_INC_MORE, false},
        Seed{GC_INC_MORE, true}})
      {
        SCOPED_TRACE(describe(type_for(d), sequence) + describe(seed));
        Parent* p = alloc_parent(&b, d);
        object_t* obj = seed_foreign(p, d, seed.rc, seed.immutable);

        ponyint_gc_mark(ctx);
        trace_as(p, sequence);
        EXPECT_EQ(1u, parent_traced);

        bool newly_immutable =
          !seed.immutable && immutable_before_mutable(sequence);
        size_t more = ((seed.rc == 0) || newly_immutable) ? GC_INC_MORE : 0;
        EXPECT_EQ(more, acquired_rc(p));
        EXPECT_EQ(seed.rc + more, obj->rc);
        EXPECT_EQ(seed.immutable || newly_immutable, obj->immutable);

        if(newly_immutable)
        {
          ASSERT_NE(nullptr, acquired(p));
          EXPECT_TRUE(acquired(p)->immutable);
        }

        ASSERT_NE(nullptr, foreign(p->child));
        EXPECT_EQ(static_cast<size_t>(GC_INC_MORE), foreign(p->child)->rc);
        EXPECT_EQ(static_cast<size_t>(GC_INC_MORE), acquired_rc(p->child));
        end_epoch();
      }
    }
  }
}

TEST_F(GcAliasOrder, MarkRemote)
{
  const Seed seeds[] = {{0, false}, {GC_INC_MORE, false}, {GC_INC_MORE, true}};

  for(const Deep& d : deep_cases)
  {
    for(const Seed& seed : seeds)
    {
      Parent* reference = alloc_parent(&b, d);
      seed_foreign(reference, d, seed.rc, seed.immutable);
      size_t used = a.heap.used;
      ponyint_gc_mark(ctx);
      trace(reference, d, {DeepAlias});
      size_t deep_only_pressure = a.heap.used - used;
      size_t deep_only_traced = parent_traced;
      end_epoch();

      reference = alloc_parent(&b, d);
      seed_foreign(reference, d, seed.rc, seed.immutable);
      used = a.heap.used;
      ponyint_gc_mark(ctx);
      ponyint_gc_markactor(ctx, &b);
      size_t before_object = a.heap.used;
      trace(reference, d, {TagAlias});
      EXPECT_EQ(chunk_size(reference), a.heap.used - before_object);
      size_t tag_only_pressure = a.heap.used - used;
      end_epoch();

      // A val this mark doesn't trace adds pressure beyond its own size for
      // what the val reaches. Mark another of b's objects first, so that the
      // pressure for b itself isn't counted.
      if(is_val(d) && (deep_only_traced == 0))
      {
        Parent* other = alloc_parent(&b, d);
        Parent* val = alloc_parent(&b, d);
        seed_foreign(val, d, seed.rc, seed.immutable);
        ponyint_gc_mark(ctx);
        trace(other, d, {TagAlias});
        used = a.heap.used;
        trace(val, d, {DeepAlias});
        EXPECT_GT(a.heap.used - used, chunk_size(val));
        end_epoch();
      }

      for(const Sequence& s : all_sequences())
      {
        SCOPED_TRACE(describe(d, s) + describe(seed));
        Parent* p = alloc_parent(&b, d);
        object_t* obj = seed_foreign(p, d, seed.rc, seed.immutable);
        size_t owner_rc = seed.rc;
        foreign_ref()->rc = owner_rc;
        used = a.heap.used;

        ponyint_gc_mark(ctx);
        trace(p, d, s);

        // Marking hands over no reference: whatever this actor adds to its own
        // count, it acquires from the owner.
        EXPECT_EQ(seed.rc + acquired_rc(p), obj->rc);
        EXPECT_TRUE(ponyint_object_marked(obj, a.gc.mark));
        EXPECT_EQ(owner_rc + acquired_actor_rc(), foreign_ref()->rc);
        EXPECT_EQ(owner_rc == 0 ? GC_INC_MORE : 0u, acquired_actor_rc());
        EXPECT_EQ(a.gc.mark, foreign_ref()->mark);

        bool upgrade = has_deep(s) && is_val(d) && !seed.immutable;
        EXPECT_EQ(((seed.rc == 0) || upgrade) ? GC_INC_MORE : 0u,
          acquired_rc(p));

        if(seed.immutable)
          EXPECT_EQ(nullptr, acquired(p));

        if(!has_deep(s))
        {
          EXPECT_EQ(seed.immutable, obj->immutable);
          EXPECT_EQ(0u, parent_traced);
        } else if(is_val(d)) {
          EXPECT_TRUE(obj->immutable);

          if(!seed.immutable)
          {
            object_t* acq = acquired(p);
            ASSERT_NE(nullptr, acq);
            EXPECT_TRUE(acq->immutable);
          }

          EXPECT_EQ(remote_val_traced(d, seed), parent_traced);
        } else {
          EXPECT_EQ(seed.immutable, obj->immutable);
          EXPECT_EQ(1u, parent_traced);
        }

        if(has_deep(s))
        {
          EXPECT_EQ(deep_only_pressure, a.heap.used - used);
        } else {
          EXPECT_EQ(tag_only_pressure, a.heap.used - used);
        }

        if(parent_traced == 1)
        {
          object_t* child = foreign(p->child);
          ASSERT_NE(nullptr, child);
          EXPECT_EQ(a.gc.mark, child->mark);
          EXPECT_EQ(static_cast<size_t>(GC_INC_MORE), acquired_rc(p->child));
          EXPECT_EQ(acquired_rc(p->child), child->rc);
        }

        end_epoch();
      }
    }
  }
}

TEST_F(GcAliasOrder, TagOnlyEpochDoesNotCarryOver)
{
  Parent* p = alloc_parent(&a, ISO);

  pony_gc_send(ctx, &b);
  trace(p, ISO, {TagAlias});
  end_epoch();
  EXPECT_EQ(0u, parent_traced);

  pony_gc_send(ctx, &b);
  trace(p, ISO, {DeepAlias, DeepAlias});
  end_epoch();
  EXPECT_EQ(1u, parent_traced);

  pony_gc_send(ctx, &b);
  trace(p, ISO, {TagAlias, DeepAlias});
  end_epoch();
  EXPECT_EQ(1u, parent_traced);

  EXPECT_EQ(3u, local(p)->rc);
  EXPECT_EQ(2u, local(p->child)->rc);
}

TEST_F(GcAliasOrder, SkippedFieldsDoNotCarryOver)
{
  Parent* p = alloc_parent(&a, VAL);

  pony_gc_send(ctx, &b);
  trace_as(p, {PONY_TRACE_IMMUTABLE});
  end_epoch();
  EXPECT_EQ(0u, parent_traced);

  pony_gc_send(ctx, &b);
  trace_as(p, {PONY_TRACE_MUTABLE});
  end_epoch();
  EXPECT_EQ(1u, parent_traced);

  EXPECT_EQ(2u, local(p)->rc);
  ASSERT_NE(nullptr, local(p->child));
  EXPECT_EQ(1u, local(p->child)->rc);
}

TEST_F(GcAliasOrder, SweepKeepsCurrentOpaqueMarks)
{
  Parent* held = alloc_parent(&b, ISO);
  Parent* borrowed = alloc_parent(&b, ISO);
  Parent* expired = alloc_parent(&b, ISO);
  ponyint_gc_mark(ctx);
  trace(expired, ISO, {TagAlias});
  trace(held, ISO, {TagAlias});
  end_epoch();

  ponyint_gc_mark(ctx);
  trace(held, ISO, {TagAlias});
  trace(borrowed, ISO, {TagAlias});
  // Suppress delivery of the release to the fixture's unscheduled actor.
  ponyint_actor_setpendingdestroy(&b);
  ponyint_gc_sweep(ctx, &a.gc);
  EXPECT_NE(nullptr, foreign(held));
  EXPECT_NE(nullptr, foreign(borrowed));
  EXPECT_EQ(nullptr, foreign(expired));
  end_epoch();
}

TEST_F(GcAliasOrder, EpochRolloverClearsVisitMarks)
{
  Parent* local_parent = alloc_parent(&a, ISO);
  Parent* foreign_parent = alloc_parent(&b, ISO);
  pony_gc_send(ctx, &b);
  trace(local_parent, ISO, {TagAlias});
  trace(foreign_parent, ISO, {TagAlias});
  uint32_t first_epoch = a.gc.mark;
  ASSERT_TRUE(ponyint_object_marked(local(local_parent), first_epoch));
  ASSERT_TRUE(ponyint_object_marked(foreign(foreign_parent), first_epoch));
  size_t local_rc = local(local_parent)->rc;
  size_t foreign_rc = foreign(foreign_parent)->rc;
  a.gc.mark = UINT32_MAX - first_epoch + 1;
  end_epoch();
  EXPECT_EQ(first_epoch, a.gc.mark);
  EXPECT_EQ(0u, a.gc.rc_mark);
  EXPECT_EQ(0u, local(local_parent)->mark);
  EXPECT_EQ(0u, foreign_ref()->mark);
  EXPECT_EQ(0u, foreign(foreign_parent)->mark);
  EXPECT_EQ(local_rc, local(local_parent)->rc);
  EXPECT_EQ(foreign_rc, foreign(foreign_parent)->rc);
}

TEST_F(GcAliasOrder, SelfSendPinsOncePerMessage)
{
  for(const Sequence& s : all_sequences())
  {
    SCOPED_TRACE(describe(VAL_MIGHT_REFERENCE_ACTOR, s));
    Parent* p = alloc_parent(&b, VAL_MIGHT_REFERENCE_ACTOR);

    pony_gc_send(ctx, &a);
    trace(p, VAL_MIGHT_REFERENCE_ACTOR, s);

    object_t* obj = foreign(p);
    ASSERT_NE(nullptr, obj);
    EXPECT_EQ(1u, obj->self_send_pins);
    end_epoch();
  }
}

TEST_F(GcAliasOrder, MergedSendRetainsCreditFromBothMessages)
{
  Parent* p = alloc_parent(&b, VAL);
  object_t* obj = seed_foreign(p, VAL, 1, false);
  pony_gc_send(ctx, &b);
  trace(p, VAL, {TagAlias});
  pony_send_next(ctx, &b);
  trace(p, VAL, {TagAlias, DeepAlias});

  ASSERT_NE(nullptr, acquired(p));
  EXPECT_EQ(2u * GC_INC_MORE, acquired_rc(p));
  EXPECT_TRUE(acquired(p)->immutable);
  EXPECT_EQ(&parent_type, acquired(p)->type);
  EXPECT_EQ((2u * GC_INC_MORE) - 1, obj->rc);
  EXPECT_EQ(1u, parent_traced);
  end_epoch();
}

TEST_F(GcAliasOrder, OwnerReceivesImmutableCredit)
{
  for(size_t rc : {0u, 1u, 2u})
  {
    Parent* p = alloc_parent(&b, VAL);
    object_t* local_obj = ponyint_objectmap_getorput(&b.gc.local, p, nullptr);
    local_obj->rc = rc;
    seed_foreign(p, VAL, rc, false)->type = nullptr;
    pony_gc_send(ctx, &b);
    pony_trace(ctx, p);
    if(rc <= 1)
    {
      ASSERT_NE(nullptr, acquired(p));
      EXPECT_EQ(nullptr, acquired(p)->type);
    }
    pony_traceknown(ctx, p, &parent_type, PONY_TRACE_IMMUTABLE);
    pony_trace(ctx, p);
    EXPECT_EQ(&parent_type, foreign(p)->type);
    ponyint_gc_handlestack(ctx);

    size_t index = HASHMAP_UNKNOWN;
    actorref_t* loan = ponyint_actormap_getactor(&ctx->acquire, &b, &index);
    ASSERT_NE(nullptr, loan);
    ponyint_actormap_clearindex(&ctx->acquire, index);
    ponyint_gc_acquire(&b.gc, loan);
    EXPECT_EQ(rc + GC_INC_MORE, local_obj->rc);
    EXPECT_TRUE(local_obj->immutable);
    EXPECT_EQ(&parent_type, local_obj->type);
    end_epoch();
  }
}

TEST_F(GcAliasOrder, UntypedEntryTakesDescriptorFromTypedVisit)
{
  for(bool same_epoch : {true, false})
  {
    Parent* p = alloc_parent(&a, VAL);
    pony_gc_send(ctx, &b);
    pony_trace(ctx, p);
    if(!same_epoch)
    {
      end_epoch();
      pony_gc_send(ctx, &b);
    }
    pony_traceknown(ctx, p, &parent_type, PONY_TRACE_IMMUTABLE);
    ponyint_gc_handlestack(ctx);
    ASSERT_NE(nullptr, local(p));
    EXPECT_EQ(&parent_type, local(p)->type);
    EXPECT_TRUE(local(p)->immutable);
    end_epoch();
  }
}

// The direct tag reaches the parent before the val inside the holder, even
// when the holder is visited first.
TEST_F(GcAliasOrder, ValThroughAnotherObjectAfterTag)
{
  for(pony_actor_t* owner : {&a, &b})
  {
    SCOPED_TRACE((owner == &a) ? "send local" : "mark remote");
    Parent* p = alloc_parent(owner, VAL_MIGHT_REFERENCE_ACTOR);
    Holder* holder = static_cast<Holder*>(ponyint_heap_alloc(owner,
      &owner->heap, sizeof(Holder), TRACK_NO_FINALISERS));
    holder->type = &holder_type;
    holder->parent = p;

    object_t* obj;
    if(owner == &a)
    {
      pony_gc_send(ctx, &b);
    } else {
      seed_foreign(p, VAL_MIGHT_REFERENCE_ACTOR, 1, true);
      ponyint_gc_mark(ctx);
    }

    parent_traced = 0;
    pony_traceknown(ctx, holder, &holder_type, PONY_TRACE_IMMUTABLE);
    pony_traceknown(ctx, p, type_for(VAL_MIGHT_REFERENCE_ACTOR),
      PONY_TRACE_OPAQUE);
    ponyint_gc_handlestack(ctx);

    obj = (owner == &a) ? local(p) : foreign(p);
    ASSERT_NE(nullptr, obj);
    EXPECT_TRUE(obj->immutable);
    EXPECT_EQ(1u, parent_traced);

    object_t* child = (owner == &a) ? local(p->child) : foreign(p->child);
    ASSERT_NE(nullptr, child);
    EXPECT_EQ(a.gc.mark, child->mark);
    end_epoch();
  }
}

// A boxed tuple: ponyint_trace_tuple visits the box opaque and runs the walk,
// which traces the box's element, once per trace for each (box, walk) pair. A
// collection can run it twice if the box's type has no trace function.
namespace
{
struct Box
{
  pony_type_t* type;
  Child* elem;
};

size_t walks;
size_t box_traces;

void walk_box(pony_ctx_t* ctx, void* p)
{
  walks++;
  Box* box = static_cast<Box*>(p);
  pony_traceknown(ctx, box->elem, box->elem->type, PONY_TRACE_OPAQUE);
}

void trace_box(pony_ctx_t* ctx, void* p)
{
  box_traces++;
  Box* box = static_cast<Box*>(p);
  pony_traceknown(ctx, box->elem, box->elem->type, PONY_TRACE_MUTABLE);
}

// Only a tuple's descriptor has a field list; the walk reads none of it here.
uint32_t box_fields[2];

class GcTupleWalk : public GcAliasOrder
{
protected:
  _pony_type_t box_type{};

  void SetUp() override
  {
    GcAliasOrder::SetUp();
    box_type.size = sizeof(Box);
    box_type.trace = trace_box;
    box_type.might_reference_actor = true;
    box_type.fields = box_fields;
    walks = 0;
    box_traces = 0;
  }

  // Makes box_type the type of a tuple with an element that only a walk traces.
  void make_untraced()
  {
    box_type.trace = nullptr;
    box_type.embed_flags = PONY_TUPLE_HAS_TRACED_ELEMENT;
  }

  Box* alloc_box(pony_actor_t* owner, size_t size = sizeof(Box))
  {
    Child* elem = static_cast<Child*>(ponyint_heap_alloc(owner, &owner->heap,
      sizeof(Child), TRACK_NO_FINALISERS));
    elem->type = &child_type;
    Box* box = static_cast<Box*>(ponyint_heap_alloc(owner, &owner->heap,
      size, TRACK_NO_FINALISERS));
    box->type = &box_type;
    box->elem = elem;
    return box;
  }

  void start_heap_gc()
  {
#ifdef USE_RUNTIMESTATS
    ponyint_heap_startgc(&a.heap, &a);
#else
    ponyint_heap_startgc(&a.heap);
#endif
  }

  // Sweeps the heap. The next collection starts without marks.
  void end_heap_gc()
  {
#ifdef USE_RUNTIMESTATS
    ponyint_heap_endgc(&a.heap, 0, &a);
#else
    ponyint_heap_endgc(&a.heap, 0);
#endif
  }

  // Ends a send, receive or mark trace: drains the trace stack, empties the
  // box cache and ends the visits, as the runtime's end paths do.
  void finish_trace()
  {
    ponyint_gc_handlestack(ctx);
    ponyint_trace_box_cache_clear(ctx);
    ponyint_gc_end_visits(ctx);
  }
};
}

TEST_F(GcTupleWalk, SendWalksOncePerBox)
{
  for(bool plain_first : {false, true})
  {
    SCOPED_TRACE(plain_first ? "after a plain opaque visit" : "first visit");
    Box* box = alloc_box(&a);
    walks = 0;
    box_traces = 0;

    pony_gc_send(ctx, &b);
    if(plain_first)
      pony_traceunknown(ctx, box, PONY_TRACE_OPAQUE);
    ponyint_trace_tuple(ctx, box, walk_box);
    ponyint_trace_tuple(ctx, box, walk_box);
    finish_trace();

    EXPECT_EQ(1u, walks);
    EXPECT_EQ(0u, box_traces);
    object_t* obj = local(box);
    ASSERT_NE(nullptr, obj);
    EXPECT_EQ(1u, obj->rc);
    EXPECT_FALSE(obj->immutable);
    object_t* elem = local(box->elem);
    ASSERT_NE(nullptr, elem);
    EXPECT_EQ(1u, elem->rc);
    end_epoch();
  }
}

TEST_F(GcTupleWalk, DescriptorTraceStillRunsAfterTheWalk)
{
  Box* box = alloc_box(&a);

  pony_gc_send(ctx, &b);
  ponyint_trace_tuple(ctx, box, walk_box);
  pony_traceknown(ctx, box, &box_type, PONY_TRACE_MUTABLE);
  finish_trace();

  EXPECT_EQ(1u, walks);
  EXPECT_EQ(1u, box_traces);
  end_epoch();
}

TEST_F(GcTupleWalk, RecvWalksOncePerBox)
{
  for(bool plain_first : {false, true})
  {
    SCOPED_TRACE(plain_first ? "after a plain opaque visit" : "first visit");
    Box* box = alloc_box(&b);
    walks = 0;

    pony_gc_recv(ctx);
    if(plain_first)
      pony_traceunknown(ctx, box, PONY_TRACE_OPAQUE);
    ponyint_trace_tuple(ctx, box, walk_box);
    ponyint_trace_tuple(ctx, box, walk_box);
    finish_trace();

    EXPECT_EQ(1u, walks);
    EXPECT_NE(nullptr, foreign(box));
    object_t* elem = foreign(box->elem);
    ASSERT_NE(nullptr, elem);
    EXPECT_EQ(1u, elem->rc);
    end_epoch();
  }
}

// The box's type has a trace function here.
TEST_F(GcTupleWalk, MarkWalksOncePerBox)
{
  for(pony_actor_t* owner : {&a, &b})
  {
    for(bool plain_first : {false, true})
    {
      SCOPED_TRACE(std::string(owner == &a ? "own box" : "foreign box") +
        (plain_first ? ", after a plain opaque visit" : ", first visit"));
      Box* box = alloc_box(owner);
      walks = 0;

      ponyint_gc_mark(ctx);
      if(plain_first)
        pony_traceunknown(ctx, box, PONY_TRACE_OPAQUE);
      ponyint_trace_tuple(ctx, box, walk_box);
      ponyint_trace_tuple(ctx, box, walk_box);
      finish_trace();

      EXPECT_EQ(1u, walks);
      end_epoch();
    }
  }
}

// The walk's dedupe lasts one trace: a second message walks the box again and
// counts the element again.
TEST_F(GcTupleWalk, EachTraceWalksAgain)
{
  Box* box = alloc_box(&a);

  pony_gc_send(ctx, &b);
  ponyint_trace_tuple(ctx, box, walk_box);
  finish_trace();
  end_epoch();

  pony_gc_send(ctx, &b);
  ponyint_trace_tuple(ctx, box, walk_box);
  finish_trace();

  EXPECT_EQ(2u, walks);
  object_t* elem = local(box->elem);
  ASSERT_NE(nullptr, elem);
  EXPECT_EQ(2u, elem->rc);
  end_epoch();
}

// The walk's dedupe key includes the walk: two different walks of one box in
// one trace each run once.
namespace
{
size_t other_walks;

void other_walk_box(pony_ctx_t* ctx, void* p)
{
  other_walks++;
  walk_box(ctx, p);
}
}

TEST_F(GcTupleWalk, EachWalkRunsOncePerBox)
{
  Box* box = alloc_box(&a);
  other_walks = 0;

  pony_gc_send(ctx, &b);
  ponyint_trace_tuple(ctx, box, walk_box);
  ponyint_trace_tuple(ctx, box, other_walk_box);
  ponyint_trace_tuple(ctx, box, walk_box);
  ponyint_trace_tuple(ctx, box, other_walk_box);
  finish_trace();

  EXPECT_EQ(1u, other_walks);
  EXPECT_EQ(2u, walks);
  end_epoch();
}

// The first walk of a box in a collection uses the mark of the box's allocation
// instead of the visit set.
TEST_F(GcTupleWalk, MarkUsesTheBoxMarkForTheFirstWalk)
{
  make_untraced();

  // A box larger than HEAP_MAX has another kind of heap chunk.
  for(size_t size : {sizeof(Box), size_t{HEAP_MAX * 2}})
  {
    SCOPED_TRACE(size);
    Box* box = alloc_box(&a, size);

    // Each collection can use another walk.
    for(pony_trace_fn walk : {walk_box, other_walk_box, walk_box})
    {
      walks = 0;
      start_heap_gc();
      ponyint_gc_mark(ctx);
      pony_traceunknown(ctx, box, PONY_TRACE_OPAQUE);
      ponyint_trace_tuple(ctx, box, walk);
      ponyint_gc_handlestack(ctx);
      EXPECT_EQ(1u, walks);
      EXPECT_EQ(0u, ctx->visits.count);

      // The visit set decides when the mark is already set. It lets one more
      // walk through.
      for(int again = 0; again < 3; again++)
        ponyint_trace_tuple(ctx, box, walk);
      ponyint_gc_handlestack(ctx);
      EXPECT_EQ(2u, walks);
      EXPECT_EQ(1u, ctx->visits.count);

      finish_trace();
      end_heap_gc();
      end_epoch();

      // The sweep kept the box and the element that the walk traced.
      Box* new_box = alloc_box(&a, size);
      EXPECT_NE(box, new_box);
      EXPECT_NE(box->elem, new_box->elem);
    }
  }
}

// The mark stands for one walk. Boxes that need another one use the visit set.
TEST_F(GcTupleWalk, MarkUsesTheVisitSetForAnotherWalk)
{
  make_untraced();
  Box* box = alloc_box(&a);
  Box* other_box = alloc_box(&a);
  other_walks = 0;

  start_heap_gc();
  ponyint_gc_mark(ctx);
  ponyint_trace_tuple(ctx, box, walk_box);
  EXPECT_EQ(0u, ctx->visits.count);
  ponyint_trace_tuple(ctx, box, other_walk_box);
  ponyint_trace_tuple(ctx, box, other_walk_box);
  EXPECT_EQ(1u, ctx->visits.count);
  ponyint_trace_tuple(ctx, other_box, walk_box);
  EXPECT_EQ(1u, ctx->visits.count);
  ponyint_gc_handlestack(ctx);
  EXPECT_EQ(1u, other_walks);
  // other_walk_box calls walk_box.
  EXPECT_EQ(3u, walks);

  finish_trace();
  end_heap_gc();
  end_epoch();
}

// Only a box in the current actor's heap whose type has no trace function can
// use its mark. A box that can't doesn't decide which walk the mark stands for.
TEST_F(GcTupleWalk, MarkUsesTheVisitSetForOtherBoxes)
{
  Box* traced = alloc_box(&a);
  _pony_type_t traced_type = box_type;
  traced->type = &traced_type;
  make_untraced();
  Box* remote = alloc_box(&b);
  Box unowned = {&box_type, traced->elem};
  Box* own = alloc_box(&a);

  start_heap_gc();
  ponyint_gc_mark(ctx);
  size_t count = 0;
  for(Box* box : {traced, remote, &unowned})
  {
    ponyint_trace_tuple(ctx, box, other_walk_box);
    ponyint_trace_tuple(ctx, box, other_walk_box);
    ponyint_gc_handlestack(ctx);
    EXPECT_EQ(++count, walks);
    EXPECT_EQ(count, ctx->visits.count);
  }

  ponyint_trace_tuple(ctx, own, walk_box);
  EXPECT_EQ(count, ctx->visits.count);

  // The walk left the mark of this box alone, so its trace function still runs.
  pony_traceknown(ctx, traced, &traced_type, PONY_TRACE_MUTABLE);
  ponyint_gc_handlestack(ctx);
  EXPECT_EQ(1u, box_traces);

  finish_trace();
  end_heap_gc();
  end_epoch();
}

// C code can visit a box with a mode that isn't opaque. That sets the mark and
// traces nothing, and the walk still has to run.
TEST_F(GcTupleWalk, MarkFromAVisitDoesNotStopTheWalk)
{
  // A debug runtime asserts on this visit if the type has the flag for a traced
  // element.
  box_type.trace = nullptr;
  Box* box = alloc_box(&a);

  start_heap_gc();
  ponyint_gc_mark(ctx);
  pony_traceunknown(ctx, box, PONY_TRACE_IMMUTABLE);
  ponyint_trace_tuple(ctx, box, walk_box);
  ponyint_gc_handlestack(ctx);
  EXPECT_EQ(1u, walks);

  finish_trace();
  end_heap_gc();
  end_epoch();
}

namespace
{
// Keys only need distinct addresses. Generated code uses function addresses,
// and these keys are 16 bytes apart, a common function alignment.
struct alignas(16) BoxKey
{
  char unused;
};

BoxKey box_keys[PONY_BOX_CACHE_SIZE + 1];

void* key(size_t i)
{
  return &box_keys[i];
}

int stacked_result;

// A trace function that the runtime runs from its trace stack, as it runs a
// walk, and that passes its box to ponyint_trace_box with key(1).
void trace_box_from_stack(pony_ctx_t* ctx, void* p)
{
  stacked_result = ponyint_trace_box(ctx, p, key(1));
}

class GcTraceBox : public GcTupleWalk
{
protected:
  void SetUp() override
  {
    GcTupleWalk::SetUp();
    box_type.embed_flags = PONY_TUPLE_HAS_TRACED_ELEMENT;
    stacked_result = -1;
  }

  // Adds (direct, key(0)) to the trace now, and pushes a trace function that
  // adds (stacked, key(1)) when the trace stack is drained.
  void add_pairs(Box* direct, Box* stacked)
  {
    EXPECT_TRUE(ponyint_trace_box(ctx, direct, key(0)));
    ctx->stack = ponyint_gcstack_push(ctx->stack, stacked);
    ctx->stack = ponyint_gcstack_push(ctx->stack,
      reinterpret_cast<void*>(trace_box_from_stack));
  }

  // Checks that the stacked pair was added when the trace ended, and that the
  // trace that follows starts with neither pair.
  void expect_pairs_new(Box* direct, Box* stacked)
  {
    EXPECT_EQ(1, stacked_result);
    EXPECT_TRUE(ponyint_trace_box(ctx, direct, key(0)));
    EXPECT_TRUE(ponyint_trace_box(ctx, stacked, key(1)));
  }
};
}

TEST_F(GcTraceBox, VisitsEachPairOncePerTrace)
{
  Box* box = alloc_box(&a);

  pony_gc_send(ctx, &b);
  EXPECT_TRUE(ponyint_trace_box(ctx, box, key(0)));
  EXPECT_FALSE(ponyint_trace_box(ctx, box, key(0)));
  EXPECT_TRUE(ponyint_trace_box(ctx, box, key(1)));
  EXPECT_FALSE(ponyint_trace_box(ctx, box, key(1)));
  pony_send_done(ctx);

  // The box is visited as opaque, and its elements are left to the caller.
  object_t* obj = local(box);
  ASSERT_NE(nullptr, obj);
  EXPECT_EQ(1u, obj->rc);
  EXPECT_FALSE(obj->immutable);
  EXPECT_EQ(nullptr, local(box->elem));
  EXPECT_EQ(0u, box_traces);
}

#if UINTPTR_MAX > UINT32_MAX
// A tagged pointer encodes a machine word and has no heap object to visit.
TEST_F(GcTraceBox, TaggedPointerIsNotVisited)
{
  void* tagged = reinterpret_cast<void*>(((uintptr_t)1 << 63) | 0x40);

  pony_gc_send(ctx, &b);
  EXPECT_FALSE(ponyint_trace_box(ctx, tagged, key(0)));
  EXPECT_FALSE(ponyint_trace_box(ctx, tagged, key(0)));
  pony_send_done(ctx);
  EXPECT_EQ(0u, ponyint_objectmap_size(&a.gc.local));
}
#endif

// The cache holds PONY_BOX_CACHE_SIZE pairs, so one more pair evicts an
// older one. ponyint_trace_box returns true again for an evicted pair, so the
// caller walks the box again. The newest pair is still in the cache.
TEST_F(GcTraceBox, MoreKeysThanSlotsForceAnEviction)
{
  const size_t count = PONY_BOX_CACHE_SIZE + 1;
  Box* box = alloc_box(&a);

  pony_gc_send(ctx, &b);

  for(size_t i = 0; i < count; i++)
    EXPECT_TRUE(ponyint_trace_box(ctx, box, key(i))) << "key " << i;

  EXPECT_FALSE(ponyint_trace_box(ctx, box, key(count - 1)));
  size_t again = 0;

  for(size_t i = 0; i < (count - 1); i++)
    again += ponyint_trace_box(ctx, box, key(i)) ? 1 : 0;

  EXPECT_GE(again, 1u);
  pony_send_done(ctx);
}

// A pair matches only its own box: distinct boxes with one key each get a
// visit, even when there are more boxes than slots.
TEST_F(GcTraceBox, DistinctBoxesWithOneKeyAreEachVisited)
{
  Box* boxes[PONY_BOX_CACHE_SIZE + 1];

  for(Box*& box : boxes)
    box = alloc_box(&a);

  pony_gc_send(ctx, &b);

  for(size_t i = 0; i < (PONY_BOX_CACHE_SIZE + 1); i++)
    EXPECT_TRUE(ponyint_trace_box(ctx, boxes[i], key(0))) << "box " << i;

  pony_send_done(ctx);

  for(Box* box : boxes)
  {
    object_t* obj = local(box);
    ASSERT_NE(nullptr, obj);
    EXPECT_EQ(1u, obj->rc);
  }
}

// A small heap chunk is POOL_ALIGN bytes at a POOL_ALIGN-aligned address and
// holds objects of one size class at consecutive multiples of the class size.
// For each size class from HEAP_MIN to HEAP_MAX, each aligned group of
// PONY_BOX_CACHE_SIZE boxes in one chunk, or the whole chunk when it holds
// fewer, gets one slot per box for one key, so a second pass over the group
// finds every pair. The boxes here are in pool memory with no heap chunk and
// no owner: a send's visit of such an object ends at once.
TEST_F(GcTraceBox, BoxesOfOneChunkTakeDistinctSlots)
{
  size_t groups = 0;

  for(size_t size = HEAP_MIN; size <= HEAP_MAX; size <<= 1)
  {
    SCOPED_TRACE("size class " + std::to_string(size));
    size_t count = POOL_ALIGN / size;
    size_t group = (count < (size_t)PONY_BOX_CACHE_SIZE) ? count :
      (size_t)PONY_BOX_CACHE_SIZE;
    char* chunk = static_cast<char*>(ponyint_pool_alloc_size(POOL_ALIGN));
    ASSERT_EQ(0u, (uintptr_t)chunk % POOL_ALIGN);
    ASSERT_EQ(nullptr, ponyint_pagemap_get_chunk(chunk));

    for(size_t i = 0; i < count; i++)
    {
      Box* box = reinterpret_cast<Box*>(chunk + (i * size));
      box->type = &box_type;
      box->elem = nullptr;
    }

    for(size_t first = 0; first < count; first += group)
    {
      SCOPED_TRACE("group from box " + std::to_string(first));
      groups++;
      pony_gc_send(ctx, &b);

      for(size_t i = first; i < first + group; i++)
        EXPECT_TRUE(ponyint_trace_box(ctx, chunk + (i * size), key(0)))
          << "first pass, box " << i;

      for(size_t i = first; i < first + group; i++)
        EXPECT_FALSE(ponyint_trace_box(ctx, chunk + (i * size), key(0)))
          << "second pass, box " << i;

      pony_send_done(ctx);
    }

    ponyint_pool_free_size(POOL_ALIGN, chunk);
  }

  EXPECT_GE(groups, 1u);
}

// Each end path empties the pairs after it drains the trace stack, so a pair
// that a function run from the stack adds doesn't make ponyint_trace_box skip
// a box in the next trace.
TEST_F(GcTraceBox, SendNextEmptiesThePairs)
{
  Box* direct = alloc_box(&a);
  Box* stacked = alloc_box(&a);

  pony_gc_send(ctx, &b);
  add_pairs(direct, stacked);
  pony_send_next(ctx, &b);
  expect_pairs_new(direct, stacked);
  pony_send_done(ctx);
}

TEST_F(GcTraceBox, SendDoneEmptiesThePairs)
{
  Box* direct = alloc_box(&a);
  Box* stacked = alloc_box(&a);

  pony_gc_send(ctx, &b);
  add_pairs(direct, stacked);
  pony_send_done(ctx);

  // pony_gc_send asserts that no pair is left over.
  ASSERT_FALSE(ctx->box_cache_used);
  pony_gc_send(ctx, &b);
  expect_pairs_new(direct, stacked);
  pony_send_done(ctx);
}

TEST_F(GcTraceBox, RecvDoneEmptiesThePairs)
{
  Box* direct = alloc_box(&b);
  Box* stacked = alloc_box(&b);

  pony_gc_recv(ctx);
  add_pairs(direct, stacked);
  pony_recv_done(ctx);

  ASSERT_FALSE(ctx->box_cache_used);
  pony_gc_recv(ctx);
  expect_pairs_new(direct, stacked);
  pony_recv_done(ctx);
}

TEST_F(GcTraceBox, MarkDoneEmptiesThePairs)
{
  Box* direct = alloc_box(&a);
  Box* stacked = alloc_box(&a);

  ponyint_gc_mark(ctx);
  add_pairs(direct, stacked);
  ponyint_mark_done(ctx);

  ASSERT_FALSE(ctx->box_cache_used);
  ponyint_gc_mark(ctx);
  expect_pairs_new(direct, stacked);
  ponyint_mark_done(ctx);
}

// The visit that ponyint_trace_box makes has the effect of one
// pony_traceknown visit as opaque, for a send and a receive of a box that
// this actor owns or that another actor owns.
namespace
{
struct VisitEffect
{
  size_t obj_rc;
  bool immutable;
  size_t owner_rc_added;
  size_t acquired_rc;
  size_t acquired_actor_rc;
  size_t pressure;
  bool elem_counted;
  size_t box_traces;

  bool operator==(const VisitEffect& o) const
  {
    return (obj_rc == o.obj_rc) && (immutable == o.immutable) &&
      (owner_rc_added == o.owner_rc_added) &&
      (acquired_rc == o.acquired_rc) &&
      (acquired_actor_rc == o.acquired_actor_rc) &&
      (pressure == o.pressure) && (elem_counted == o.elem_counted) &&
      (box_traces == o.box_traces);
  }
};

void PrintTo(const VisitEffect& e, std::ostream* os)
{
  *os << "{obj_rc " << e.obj_rc << ", immutable " << e.immutable
    << ", owner_rc_added " << e.owner_rc_added << ", acquired_rc "
    << e.acquired_rc << ", acquired_actor_rc " << e.acquired_actor_rc
    << ", pressure " << e.pressure << ", elem_counted " << e.elem_counted
    << ", box_traces " << e.box_traces << "}";
}

class GcTraceBoxVisit : public GcTraceBox
{
protected:
  size_t owner_rc(pony_actor_t* owner)
  {
    if(owner == &a)
      return a.gc.rc;

    actorref_t* aref = foreign_ref();
    return (aref == NULL) ? 0 : aref->rc;
  }

  object_t* held(pony_actor_t* owner, void* p)
  {
    return (owner == &a) ? local(p) : foreign(p);
  }

  // Sends (send) or receives a new box that owner owns, and visits it through
  // ponyint_trace_box (cached) or through pony_traceknown as opaque.
  VisitEffect visit(bool send, pony_actor_t* owner, bool cached)
  {
    Box* box = alloc_box(owner);

    // An actor sends only what it holds, and receives a box of its own only
    // after sending it.
    if(send && (owner == &b))
    {
      actorref_t* aref = ponyint_actormap_getorput(&a.gc.foreign, &b);
      aref->rc = 1;
      ponyint_actorref_getorput(aref, box, &box_type)->rc = 1;
    } else if(!send && (owner == &a)) {
      ponyint_objectmap_getorput(&a.gc.local, box, &box_type)->rc = 1;
      a.gc.rc++;
    }

    box_traces = 0;
    size_t rc_before = owner_rc(owner);
    size_t used = a.heap.used;

    if(send)
      pony_gc_send(ctx, &b);
    else
      pony_gc_recv(ctx);

    if(cached)
      EXPECT_TRUE(ponyint_trace_box(ctx, box, key(0)));
    else
      pony_traceknown(ctx, box, &box_type, PONY_TRACE_OPAQUE);

    finish_trace();

    VisitEffect e;
    object_t* obj = held(owner, box);
    e.obj_rc = (obj == NULL) ? SIZE_MAX : obj->rc;
    e.immutable = (obj != NULL) && obj->immutable;
    e.owner_rc_added = owner_rc(owner) - rc_before;
    e.acquired_rc = acquired_rc(box);
    e.acquired_actor_rc = acquired_actor_rc();
    e.pressure = a.heap.used - used;
    e.elem_counted = held(owner, box->elem) != NULL;
    e.box_traces = box_traces;
    end_epoch();
    return e;
  }
};
}

TEST_F(GcTraceBoxVisit, MatchesOneOpaqueVisit)
{
  // The first object from b adds pressure for b itself, and the first send
  // of b's object counts b. Do both before comparing.
  visit(false, &b, false);
  visit(true, &b, false);

  for(bool send : {true, false})
  {
    for(pony_actor_t* owner : {&a, &b})
    {
      SCOPED_TRACE(std::string(send ? "send" : "recv") +
        ((owner == &a) ? " local" : " remote"));
      VisitEffect opaque = visit(send, owner, false);
      VisitEffect cached = visit(send, owner, true);
      EXPECT_EQ(opaque, cached);
      EXPECT_NE(SIZE_MAX, cached.obj_rc);
    }
  }
}

// The assertions exist only in a runtime that checks asserts.
#if defined(GTEST_HAS_DEATH_TEST) && !defined(USE_SYSTEMATIC_TESTING) && \
  !(defined(PONY_NDEBUG) && !defined(PONY_ALWAYS_ASSERT))

#ifdef PLATFORM_IS_WINDOWS
#include <process.h>
#else
#include <unistd.h>
#endif

// A boxed tuple with an element the GC traces (PONY_TUPLE_HAS_TRACED_ELEMENT)
// and no trace function is traced only by a walk over its fields, so the
// runtime asserts that C code visits it only as opaque, through any of the
// four entry points that take a mode. ponyint_trace_box also asserts that its
// box is a boxed tuple, one whose descriptor has a field list, and that the
// descriptor has PONY_TUPLE_HAS_TRACED_ELEMENT.
namespace
{
enum Entry { Known, KnownRouted, Unknown, UnknownRouted };

const Entry entries[] = {Known, KnownRouted, Unknown, UnknownRouted};

const char* entry_name(Entry e)
{
  switch(e)
  {
    case Known: return "pony_traceknown";
    case KnownRouted: return "pony_traceknown_routed";
    case Unknown: return "pony_traceunknown";
    case UnknownRouted: return "pony_traceunknown_routed";
  }

  return "";
}

void trace_through(pony_ctx_t* ctx, Entry e, Box* box, int mode)
{
  switch(e)
  {
    case Known: pony_traceknown(ctx, box, box->type, mode); break;
    case KnownRouted: pony_traceknown_routed(ctx, box, box->type, mode); break;
    case Unknown: pony_traceunknown(ctx, box, mode); break;
    case UnknownRouted: pony_traceunknown_routed(ctx, box, mode); break;
  }
}

// Ends a death test's child process at once, with status.
void exit_child(int status)
{
  std::fflush(stderr);
  _exit(status);
}

class GcUntracedBox : public GcTupleWalk
{
protected:
  // Sends a box, traced through entry with mode, then ends the child process
  // with status 0.
  void send_and_exit(Entry e, int mode)
  {
    Box* box = alloc_box(&a);
    pony_gc_send(ctx, &b);
    trace_through(ctx, e, box, mode);
    finish_trace();
    exit_child(0);
  }

  // Sends a box through ponyint_trace_box, then ends the child process with
  // status 0.
  void send_trace_box_and_exit()
  {
    Box* box = alloc_box(&a);
    pony_gc_send(ctx, &b);
    ponyint_trace_box(ctx, box, key(0));
    finish_trace();
    exit_child(0);
  }
};
}

// ponyint_trace_box takes only a box with a traced element.
TEST_F(GcUntracedBox, TraceBoxOfUnflaggedBoxAsserts)
{
  box_type.embed_flags = 0;
  EXPECT_DEATH(send_trace_box_and_exit(),
    "ponyint_trace_box: Assertion `\\(t->embed_flags & "
    "PONY_TUPLE_HAS_TRACED_ELEMENT\\) != 0");
}

TEST_F(GcUntracedBox, TraceBoxOfBoxWithoutFieldsAsserts)
{
  box_type.embed_flags = PONY_TUPLE_HAS_TRACED_ELEMENT;
  box_type.fields = NULL;
  EXPECT_DEATH(send_trace_box_and_exit(),
    "ponyint_trace_box: Assertion `t->fields != NULL");
}

TEST_F(GcUntracedBox, NonOpaqueVisitAsserts)
{
  make_untraced();

  for(Entry e : entries)
  {
    SCOPED_TRACE(entry_name(e));

    for(int mode : {PONY_TRACE_MUTABLE, PONY_TRACE_IMMUTABLE})
    {
      SCOPED_TRACE(mode);
      EXPECT_DEATH(send_and_exit(e, mode),
        std::string(entry_name(e)) + ": Assertion `!untraced_box");
    }
  }
}

TEST_F(GcUntracedBox, OpaqueVisitDoesNotAssert)
{
  make_untraced();

  for(Entry e : entries)
  {
    SCOPED_TRACE(entry_name(e));
    EXPECT_EXIT(send_and_exit(e, PONY_TRACE_OPAQUE),
      testing::ExitedWithCode(0), "");
  }
}

// A box with nothing to trace has no flag, so any visit is allowed.
TEST_F(GcUntracedBox, UnflaggedBoxDoesNotAssert)
{
  box_type.embed_flags = 0;
  box_type.trace = NULL;

  for(Entry e : entries)
  {
    SCOPED_TRACE(entry_name(e));

    for(int mode : {PONY_TRACE_MUTABLE, PONY_TRACE_IMMUTABLE})
    {
      SCOPED_TRACE(mode);
      EXPECT_EXIT(send_and_exit(e, mode), testing::ExitedWithCode(0), "");
    }
  }
}

// In a program that takes the fallback (codegen/gentrace.c, takes_fallback), a
// box's descriptor has a trace function, which traces the elements, so any
// visit is allowed.
TEST_F(GcUntracedBox, FlaggedBoxWithTraceFunctionDoesNotAssert)
{
  box_type.embed_flags = PONY_TUPLE_HAS_TRACED_ELEMENT;

  for(Entry e : entries)
  {
    SCOPED_TRACE(entry_name(e));

    for(int mode : {PONY_TRACE_MUTABLE, PONY_TRACE_IMMUTABLE})
    {
      SCOPED_TRACE(mode);
      EXPECT_EXIT(send_and_exit(e, mode), testing::ExitedWithCode(0), "");
    }
  }
}

#endif
