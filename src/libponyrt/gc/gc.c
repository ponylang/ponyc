#include "gc.h"
#include "../actor/actor.h"
#include "../sched/scheduler.h"
#include "../mem/pagemap.h"
#include "../mem/pool.h"
#include "../tracing/tracing.h"
#include "sections.h"
#include "embedflags.h"
#include "ponyassert.h"
#include <string.h>
#ifdef USE_SYSTEMATIC_TESTING
#include <stdlib.h>
#endif

// The send, receive and remote mark functions below take routed: whether the
// type can share an address with an object of another type
// (PONY_EMBED_ROUTED). Pass it as a constant: inlining each call drops the
// checks that the constant rules out, so the plain and routed dispatchers each
// get their own version.

#define GC_IMMUT_HEAP_EQUIV 1024

DEFINE_STACK(ponyint_gcstack, gcstack_t, void);

// Whether every holder of an object of this type traces the object's fields
// itself, so it is never an immutable root. An owner traces an immutable root
// as the type its object map records, and for an address shared by a struct
// and the field at its start, that can be the field's type from an earlier
// epoch.
static bool traced_by_holders(pony_type_t* t)
{
  return (t != NULL) && (t->might_reference_actor ||
    ((t->embed_flags & PONY_EMBED_ROUTED) != 0));
}

static void acquire_actor(pony_ctx_t* ctx, pony_actor_t* actor)
{
  actorref_t* aref = ponyint_actormap_getorput(&ctx->acquire, actor);
  aref->rc += GC_INC_MORE;
}

static void acquire_object(pony_ctx_t* ctx, pony_actor_t* actor,
  const object_t* source)
{
  actorref_t* aref = ponyint_actormap_getorput(&ctx->acquire, actor);
  object_t* obj = ponyint_actorref_getorput(aref, source->address,
    source->type);

  obj->rc += GC_INC_MORE;
  obj->immutable = source->immutable;
}

#define GC_VISITS_MIN 64

static size_t visit_slot(gc_visitset_t* set, void* p, pony_type_t* t)
{
  size_t mask = set->capacity - 1;
  size_t i = (ponyint_hash_ptr(p) ^ ponyint_hash_ptr(t)) & mask;

  while((set->slots[i].address != NULL) &&
    ((set->slots[i].address != p) || (set->slots[i].type != t)))
    i = (i + 1) & mask;

  return i;
}

static void visits_resize(gc_visitset_t* set, size_t capacity)
{
  gc_visit_t* old = set->slots;
  size_t old_capacity = set->capacity;

  set->slots =
    (gc_visit_t*)ponyint_pool_alloc_size(capacity * sizeof(gc_visit_t));
  memset(set->slots, 0, capacity * sizeof(gc_visit_t));
  set->capacity = capacity;

  for(size_t i = 0; i < old_capacity; i++)
  {
    if(old[i].address != NULL)
      set->slots[visit_slot(set, old[i].address, old[i].type)] = old[i];
  }

  if(old != NULL)
    ponyint_pool_free_size(old_capacity * sizeof(gc_visit_t), old);
}

// Records that this trace visited p as t. True on the first visit.
static bool first_visit(pony_ctx_t* ctx, void* p, pony_type_t* t)
{
  gc_visitset_t* set = &ctx->visits;
  pony_assert(p != NULL);

  if((set->count + 1) * 2 > set->capacity)
    visits_resize(set,
      (set->capacity == 0) ? GC_VISITS_MIN : set->capacity * 2);

  size_t i = visit_slot(set, p, t);
  if(set->slots[i].address != NULL)
    return false;

  set->slots[i].address = p;
  set->slots[i].type = t;
  set->count++;
  return true;
}

void ponyint_gc_free_visits(pony_ctx_t* ctx)
{
  gc_visitset_t* set = &ctx->visits;

  if(set->slots != NULL)
    ponyint_pool_free_size(set->capacity * sizeof(gc_visit_t), set->slots);

  memset(set, 0, sizeof(*set));
}

void ponyint_gc_end_visits(pony_ctx_t* ctx)
{
  gc_visitset_t* set = &ctx->visits;

  if((set->capacity > GC_VISITS_MIN) && (set->count * 8 < set->capacity))
  {
    ponyint_gc_free_visits(ctx);
    return;
  }

  if(set->count != 0)
  {
    memset(set->slots, 0, set->capacity * sizeof(gc_visit_t));
    set->count = 0;
  }
}

void ponyint_gc_end_message_visits(pony_ctx_t* ctx)
{
  // ponyint_gc_end_visits on an empty set would release storage larger than
  // GC_VISITS_MIN that an earlier trace kept for the next one.
  if(ctx->visits.count != 0)
    ponyint_gc_end_visits(ctx);
}

// The amount added to this actor's heap use, to provoke a collection, for an
// object another actor owns: the size of its heap chunk, or the type's size
// when the object is inside an actor's own allocation and has no chunk.
static size_t foreign_size(chunk_t* chunk, pony_type_t* t)
{
  if(chunk != NULL)
    return ponyint_heap_size(chunk);

  return t->size;
}

static void recurse(pony_ctx_t* ctx, void* p, void* f)
{
  if(f != NULL)
  {
    ctx->stack = ponyint_gcstack_push(ctx->stack, p);
    ctx->stack = ponyint_gcstack_push(ctx->stack, f);
  }
}

void ponyint_gc_walktuple(pony_ctx_t* ctx, void* box, pony_trace_fn walk)
{
  // The walk is the key's type: a function can't share an address with a
  // descriptor, so the key differs from every visit of the box itself, and a
  // visit of the box doesn't stop its walk.
  if(first_visit(ctx, box, (pony_type_t*)walk))
    recurse(ctx, box, (void*)walk);
}

void ponyint_gc_markwalktuple(pony_ctx_t* ctx, void* box, pony_trace_fn walk)
{
  // The visit set costs an entry for each box. So for the first walk of a box
  // in this actor's own heap, use the mark of its allocation. The mark can only
  // stand for one kind of walk, and that's the first one that needs it in this
  // collection. A box whose type has a trace function can't use the mark,
  // because a visit that runs the function needs it.
  //
  // If the mark is already set, the visit set decides. C code can visit a box
  // with a mode that isn't opaque, which sets the mark but walks nothing. So a
  // box that the same walk reaches again is walked a second time, and then no
  // more.
  if(((ctx->marked_walk == NULL) || (ctx->marked_walk == walk)) &&
    ((*(pony_type_t**)box)->trace == NULL))
  {
    pony_actor_t* actor = NULL;
    chunk_t* chunk = ponyint_pagemap_get(box, &actor);

    if((chunk != NULL) && (actor == ctx->current))
    {
      ctx->marked_walk = walk;

      if(ponyint_heap_mark_plain(chunk, box) == HEAP_MARK_NEW)
      {
        recurse(ctx, box, (void*)walk);
        return;
      }
    }
  }

  ponyint_gc_walktuple(ctx, box, walk);
}

typedef enum
{
  MARK_HANDLED,
  MARK_OPAQUE,
  MARK_BORROWED_WITHOUT_REFERENCE,
  MARK_BORROWED_WITH_REFERENCE,
  MARK_FIELDS_SKIPPED,
  MARK_COUNT
} mark_offset_t;

// On a repeat visit the stored offset determines what remains to be done.
typedef enum
{
  VISIT_SKIP = MARK_HANDLED,
  VISIT_AFTER_OPAQUE = MARK_OPAQUE,
  VISIT_AFTER_FIRST_BORROW = MARK_BORROWED_WITHOUT_REFERENCE,
  VISIT_AFTER_REBORROW = MARK_BORROWED_WITH_REFERENCE,
  VISIT_AFTER_FIELDS_SKIPPED = MARK_FIELDS_SKIPPED,
  VISIT_FIRST = MARK_COUNT
} visit_t;

enum { GC_EPOCH_STRIDE = 8 };
pony_static_assert(GC_EPOCH_STRIDE >= (int)MARK_COUNT,
  "A mark offset must not reach the next epoch");
pony_static_assert((GC_EPOCH_STRIDE & (GC_EPOCH_STRIDE - 1)) == 0,
  "The epoch stride must be a power of two to wrap at zero");

static visit_t begin_visit(gc_t* gc, object_t* obj, int mutability)
{
  pony_assert(gc->mark != 0);
  if(!ponyint_object_marked(obj, gc->mark))
  {
    obj->mark = gc->mark + ((mutability == PONY_TRACE_OPAQUE) ? MARK_OPAQUE :
      MARK_HANDLED);
    return VISIT_FIRST;
  }

  if((mutability == PONY_TRACE_OPAQUE) || (obj->mark == gc->mark))
    return VISIT_SKIP;

  visit_t visit = (visit_t)(obj->mark - gc->mark);

  if((visit == VISIT_AFTER_FIELDS_SKIPPED) &&
    (mutability == PONY_TRACE_IMMUTABLE))
    return VISIT_SKIP;

  obj->mark = gc->mark;
  return visit;
}

// Traces p's fields, unless the visit is opaque or can leave them to the owner.
// An immutable visit that leaves them records that, so that a later mutable
// visit in this epoch traces them.
//
// A mutable visit goes without tracing the fields only when this epoch has
// already traced them, never because this actor has recorded the object as
// immutable. The sender and the receiver of a message each keep their own
// record, so if one skipped the fields because of its record, the two could
// count different references for the message. A mark follows the same rule, so
// that this actor keeps the references it reaches through a mutable path.
static void visit_fields(pony_ctx_t* ctx, gc_t* gc, object_t* obj, void* p,
  pony_type_t* t, int mutability)
{
  if(mutability == PONY_TRACE_OPAQUE)
    return;

  if((mutability == PONY_TRACE_MUTABLE) || traced_by_holders(t))
    recurse(ctx, p, t->trace);
  else
    obj->mark = gc->mark + MARK_FIELDS_SKIPPED;
}

// An opaque borrow has a pending acquire for this object until the epoch ends.
static void record_opaque_borrow(gc_t* gc, object_t* obj)
{
  pony_assert(obj->rc <= 1);
  obj->mark = gc->mark + ((obj->rc == 0) ? MARK_BORROWED_WITHOUT_REFERENCE :
    MARK_BORROWED_WITH_REFERENCE);
}

// True when the caller must trace the fields until the owner receives the
// immutable acquire.
static bool acquire_immutable(pony_ctx_t* ctx, pony_actor_t* actor,
  object_t* obj, visit_t visit)
{
  obj->immutable = true;
  if((visit == VISIT_AFTER_FIRST_BORROW) || (visit == VISIT_AFTER_REBORROW))
  {
    size_t index = HASHMAP_UNKNOWN;
    actorref_t* aref = ponyint_actormap_getactor(&ctx->acquire, actor, &index);
    pony_assert(aref != NULL);
    object_t* pending = ponyint_actorref_getobject(aref, obj->address);
    pony_assert(pending != NULL);
    pending->type = obj->type;
    pending->immutable = true;
    return visit == VISIT_AFTER_REBORROW;
  }

  obj->rc += GC_INC_MORE;
  acquire_object(ctx, actor, obj);
  return true;
}

// True when u is embedded at the start of t, directly or through other
// embedded objects, so the two share an address and t's trace covers u. t must
// be routed: only classes and structs are, and their instance slots hold a
// type or NULL, where a primitive's holds its own instance.
static bool embeds_at_start(pony_type_t* t, pony_type_t* u)
{
  pony_assert((t->embed_flags & PONY_EMBED_ROUTED) != 0);

  for(pony_type_t* x = (pony_type_t*)t->instance; x != NULL;
    x = (pony_type_t*)x->instance)
  {
    if(x == u)
      return true;
  }

  return false;
}

// A struct that starts with an embedded field with a non-zero size shares its
// address and its object-map entry with that field. Within one trace epoch, a
// visit as a type that encloses the type already traced there traces the
// object again as the enclosing type, and records that type as the one traced
// there. The receiver's visits are a subset of the sender's (a sender that held
// an object mutably and sends it as val traces its fields; the receiver
// doesn't), and both decide by this rule, so every enclosing type the receiver
// traces again, the sender traced too.
static bool retrace_enclosing(object_t* obj, pony_type_t* t, int mutability)
{
  if((mutability == PONY_TRACE_OPAQUE) || (obj->type == t) ||
    (obj->type == NULL) || !embeds_at_start(t, obj->type))
    return false;

  obj->type = t;
  return true;
}

// Records the type a non-opaque visit traces with in this epoch.
static void note_traced_type(object_t* obj, pony_type_t* t, int mutability)
{
  if(mutability != PONY_TRACE_OPAQUE)
    obj->type = t;
}

// Whether a visit goes on after begin_visit. visit says whether this epoch has
// already counted the object's references, and it stays VISIT_SKIP when a
// routed visit traces the object again as an enclosing type, so a caller that
// counts by visit doesn't count twice; the result says only whether to trace.
static PONY_FORCEINLINE bool continue_visit(object_t* obj, pony_type_t* t,
  int mutability, visit_t visit, bool routed)
{
  if(visit == VISIT_SKIP)
    return routed && retrace_enclosing(obj, t, mutability);

  if(routed)
    note_traced_type(obj, t, mutability);

  return true;
}

static void send_local_actor(gc_t* gc)
{
  // Increment the current actor rc if it hasn't been yet.
  if(gc->rc_mark != gc->mark)
  {
    gc->rc_mark = gc->mark;
    gc->rc++;
  }
}

static void recv_local_actor(gc_t* gc)
{
  // Decrement the current actor rc if it hasn't been yet.
  if(gc->rc_mark != gc->mark)
  {
    gc->rc_mark = gc->mark;
    pony_assert(gc->rc > 0);
    gc->rc--;
  }
}

static void send_remote_actor(pony_ctx_t* ctx, gc_t* gc, actorref_t* aref)
{
  if(aref->mark == gc->mark)
    return;

  aref->mark = gc->mark;

  // Dec. If we can't, add to the acquire message.
  if(aref->rc <= 1)
  {
    aref->rc += (GC_INC_MORE - 1);
    acquire_actor(ctx, aref->actor);
  } else {
    aref->rc--;
  }

  // only update if cycle detector is enabled
  if(!ponyint_actor_getnoblock())
    gc->delta = ponyint_deltamap_update(gc->delta, aref->actor, aref->rc);
}

static void recv_remote_actor(pony_ctx_t* ctx, gc_t* gc, actorref_t* aref)
{
  if(aref->mark == gc->mark)
    return;

  if(aref->rc == 0)
  {
    // Increase apparent used memory to provoke GC.
    ponyint_heap_used(ponyint_actor_heap(ctx->current), GC_ACTOR_HEAP_EQUIV);
  }

  aref->mark = gc->mark;
  aref->rc++;

  // only update if cycle detector is enabled
  if(!ponyint_actor_getnoblock())
    gc->delta = ponyint_deltamap_update(gc->delta, aref->actor, aref->rc);
}

static void mark_remote_actor(pony_ctx_t* ctx, gc_t* gc, actorref_t* aref)
{
  if(aref->mark == gc->mark)
    return;

  // Increase apparent used memory to provoke GC.
  ponyint_heap_used(ponyint_actor_heap(ctx->current), GC_ACTOR_HEAP_EQUIV);

  aref->mark = gc->mark;

  if(aref->rc == 0)
  {
    // Invent some references to this actor and acquire it.
    aref->rc += GC_INC_MORE;
    acquire_actor(ctx, aref->actor);

    // only update if cycle detector is enabled
    if(!ponyint_actor_getnoblock())
      gc->delta = ponyint_deltamap_update(gc->delta, aref->actor, aref->rc);
  }
}

static PONY_FORCEINLINE void send_local_object(pony_ctx_t* ctx, void* p,
  pony_type_t* t, int mutability, bool routed)
{
  gc_t* gc = ponyint_actor_gc(ctx->current);
  object_t* obj = ponyint_objectmap_getorput(&gc->local, p, t);
  visit_t visit = begin_visit(gc, obj, mutability);

  if(!continue_visit(obj, t, mutability, visit, routed))
    return;

  if(visit == VISIT_FIRST)
  {
    // Implicitly send the owner.
    send_local_actor(gc);
    obj->rc++;
  }

  if(mutability == PONY_TRACE_IMMUTABLE)
    obj->immutable = true;

  visit_fields(ctx, gc, obj, p, t, mutability);
}

static PONY_FORCEINLINE void recv_local_object(pony_ctx_t* ctx, void* p,
  pony_type_t* t, int mutability, bool routed)
{
  // get the object
  size_t index = HASHMAP_UNKNOWN;
  gc_t* gc = ponyint_actor_gc(ctx->current);
  object_t* obj = ponyint_objectmap_getobject(&gc->local, p, &index);
  pony_assert(obj != NULL);
  if(obj->type == NULL)
    obj->type = t;
  visit_t visit = begin_visit(gc, obj, mutability);

  if(!continue_visit(obj, t, mutability, visit, routed))
    return;

  if(visit == VISIT_FIRST)
  {
    // Implicitly receive the owner.
    recv_local_actor(gc);
    obj->rc--;
  }

  if(mutability == PONY_TRACE_IMMUTABLE)
    obj->immutable = true;

  visit_fields(ctx, gc, obj, p, t, mutability);
}

// Pushes t's trace function for p onto the trace stack on the first visit to p
// as t in the current mark or message trace, for a visit that no heap mark bit
// or object map entry records.
static PONY_NOINLINE void visit_once(pony_ctx_t* ctx, void* p, pony_type_t* t)
{
  if((t->trace != NULL) && first_visit(ctx, p, t))
    recurse(ctx, p, t->trace);
}

static void mark_local_object(pony_ctx_t* ctx, chunk_t* chunk, void* p,
  pony_type_t* t, int mutability)
{
  if(mutability != PONY_TRACE_OPAQUE)
  {
    switch(ponyint_heap_mark_plain(chunk, p))
    {
      case HEAP_MARK_NEW:
      case HEAP_MARK_INTERIOR_FIRST:
        recurse(ctx, p, t->trace);
        return;

      case HEAP_MARK_INTERIOR:
        // A repeat visit inside an unmarked allocation, as through an object
        // embedded in it, is recorded so a cycle through embedded objects
        // ends.
        visit_once(ctx, p, t);
        return;

      case HEAP_MARK_MARKED:
      case HEAP_MARK_COVERED:
        return;

      case HEAP_MARK_SHARED_START_FIRST:
      case HEAP_MARK_SHARED_START:
        pony_assert(0);
        return;
    }
  } else {
    // Do a shallow mark. If the same address is later marked as something that
    // is not opaque, it will recurse.
    ponyint_heap_mark_shallow(chunk, p);
  }
}

// A visit to a type that can share an address with an object of another type,
// in this actor's own heap or its own allocation (no chunk). Kept out of line:
// inlined into the routed mark, it makes each routed visit slower.
static PONY_NOINLINE void mark_local_object_routed(pony_ctx_t* ctx,
  chunk_t* chunk, void* p, pony_type_t* t, int mutability)
{
  // Every mark of this actor runs the actor's own trace, which traces its
  // embedded fields in place.
  if(chunk == NULL)
    return;

  if(mutability == PONY_TRACE_OPAQUE)
  {
    // Do a shallow mark. If the same address is later marked as something that
    // is not opaque, it will recurse.
    ponyint_heap_mark_shallow(chunk, p);
    return;
  }

  // Only a type embedded at the start of a struct, or a field with no size,
  // can be at the start of an allocation of another type, and a field with no
  // size is always traced opaque. So a visit as any other type is a visit to
  // the allocation's own type, and its trace covers what is embedded in it.
  switch(ponyint_heap_mark_routed(chunk, p,
    (t->embed_flags & PONY_EMBED_AT_START) != 0))
  {
    case HEAP_MARK_NEW:
      recurse(ctx, p, t->trace);
      return;

    case HEAP_MARK_SHARED_START_FIRST:
    case HEAP_MARK_INTERIOR_FIRST:
      // This call set the allocation's shallow mark, so it is the first such
      // visit in this mark. A repeat finds the shallow mark set and goes to
      // the visit set, keyed by type, so each type at an address is traced at
      // most twice in a mark.
      recurse(ctx, p, t->trace);
      return;

    case HEAP_MARK_MARKED:
    case HEAP_MARK_COVERED:
      return;

    case HEAP_MARK_SHARED_START:
    case HEAP_MARK_INTERIOR:
      break;
  }

  visit_once(ctx, p, t);
}

static PONY_FORCEINLINE void send_remote_object(pony_ctx_t* ctx,
  pony_actor_t* actor, void* p, pony_type_t* t, int mutability, bool routed)
{
  gc_t* gc = ponyint_actor_gc(ctx->current);
  actorref_t* aref = ponyint_actormap_getorput(&gc->foreign, actor);
#ifdef USE_RUNTIMESTATS
  size_t mem_used_before = ponyint_objectmap_total_mem_size(&aref->map);
  size_t mem_allocated_before = ponyint_objectmap_total_alloc_size(&aref->map);
#endif

  object_t* obj = ponyint_actorref_getorput(aref, p, t);

#ifdef USE_RUNTIMESTATS
  size_t mem_used_after = ponyint_objectmap_total_mem_size(&aref->map);
  size_t mem_allocated_after = ponyint_objectmap_total_alloc_size(&aref->map);
  ctx->current->actorstats.foreign_actormap_objectmap_mem_used +=
    (mem_used_after - mem_used_before);
  ctx->current->actorstats.foreign_actormap_objectmap_mem_allocated +=
    (mem_allocated_after - mem_allocated_before);
#endif

  visit_t visit = begin_visit(gc, obj, mutability);

  if(!continue_visit(obj, t, mutability, visit, routed))
    return;

  if(visit == VISIT_FIRST)
  {
    // Implicitly send the owner.
    send_remote_actor(ctx, gc, aref);

    bool self_send = (ctx->msg_target == ctx->current);
    if(self_send)
      obj->self_send_pins++;

    if((mutability == PONY_TRACE_IMMUTABLE) && !obj->immutable && (obj->rc > 0))
    {
      // One of the borrowed references goes to the message.
      obj->rc += (GC_INC_MORE - 1);
      obj->immutable = true;
      acquire_object(ctx, actor, obj);

      mutability = PONY_TRACE_MUTABLE;
    } else if(obj->rc <= 1) {
      // Borrow enough references to send one and retain a reference here.
      if(mutability == PONY_TRACE_IMMUTABLE)
        obj->immutable = true;

      if(mutability == PONY_TRACE_OPAQUE)
        record_opaque_borrow(gc, obj);

      obj->rc += (GC_INC_MORE - 1);
      acquire_object(ctx, actor, obj);
    } else {
      obj->rc--;
    }
  } else if((visit != VISIT_SKIP) && (mutability == PONY_TRACE_IMMUTABLE) &&
    !obj->immutable) {
    if(acquire_immutable(ctx, actor, obj, visit))
      mutability = PONY_TRACE_MUTABLE;
  }

  visit_fields(ctx, gc, obj, p, t, mutability);
}

static PONY_FORCEINLINE void recv_remote_object(pony_ctx_t* ctx,
  pony_actor_t* actor, void* p, pony_type_t* t, int mutability, chunk_t* chunk,
  bool routed)
{
  gc_t* gc = ponyint_actor_gc(ctx->current);
  actorref_t* aref = ponyint_actormap_getorput(&gc->foreign, actor);
#ifdef USE_RUNTIMESTATS
  size_t mem_used_before = ponyint_objectmap_total_mem_size(&aref->map);
  size_t mem_allocated_before = ponyint_objectmap_total_alloc_size(&aref->map);
#endif

  object_t* obj = ponyint_actorref_getorput(aref, p, t);

#ifdef USE_RUNTIMESTATS
  size_t mem_used_after = ponyint_objectmap_total_mem_size(&aref->map);
  size_t mem_allocated_after = ponyint_objectmap_total_alloc_size(&aref->map);
  ctx->current->actorstats.foreign_actormap_objectmap_mem_used +=
    (mem_used_after - mem_used_before);
  ctx->current->actorstats.foreign_actormap_objectmap_mem_allocated +=
    (mem_allocated_after - mem_allocated_before);
#endif

  // If this object was self-sent, this receive consumes one of the in-flight
  // self-sent references that pinned it against the local sweep. Drop the pin
  // before the dedup early-return below, so a receive in the same GC epoch as
  // the send still consumes it and the pin can never get stuck non-zero (which
  // would leak the object by pinning it forever). The pin is a best-effort
  // optimisation hint, not refcount state: because this runs before the dedup
  // and the send-side increment runs after it, an object reached via several
  // references in one message can be decremented more than the matching send
  // incremented, unpinning it a round early. That only forgoes some acquire
  // amortisation (reverting to the pre-fix release/reacquire churn) -- it can
  // never collect a still-referenced object, since the reference counting that
  // governs collection is untouched.
  if(obj->self_send_pins > 0)
    obj->self_send_pins--;

  visit_t visit = begin_visit(gc, obj, mutability);

  if(!continue_visit(obj, t, mutability, visit, routed))
    return;

  if(visit == VISIT_FIRST)
  {
    // Implicitly receive the owner.
    recv_remote_actor(ctx, gc, aref);

    if(obj->rc == 0)
    {
      // Increase apparent used memory to provoke GC.
      ponyint_heap_used(ponyint_actor_heap(ctx->current),
        foreign_size(chunk, t));

      if(mutability == PONY_TRACE_IMMUTABLE && !traced_by_holders(t))
        ponyint_heap_used(ponyint_actor_heap(ctx->current),
          GC_IMMUT_HEAP_EQUIV);
    }

    obj->rc++;
  } else if((visit != VISIT_SKIP) && (obj->rc == 1) &&
    (mutability == PONY_TRACE_IMMUTABLE) && !traced_by_holders(t)) {
    // The earlier tag visit supplied this actor's only reference. Account
    // for the memory reachable through fields this visit doesn't trace.
    ponyint_heap_used(ponyint_actor_heap(ctx->current), GC_IMMUT_HEAP_EQUIV);
  }

  if(mutability == PONY_TRACE_IMMUTABLE)
    obj->immutable = true;

  visit_fields(ctx, gc, obj, p, t, mutability);
}

static PONY_FORCEINLINE void mark_remote_object(pony_ctx_t* ctx,
  pony_actor_t* actor, void* p, pony_type_t* t, int mutability, chunk_t* chunk,
  bool routed)
{
  gc_t* gc = ponyint_actor_gc(ctx->current);
  actorref_t* aref = ponyint_actormap_getorput(&gc->foreign, actor);
#ifdef USE_RUNTIMESTATS
  size_t mem_used_before = ponyint_objectmap_total_mem_size(&aref->map);
  size_t mem_allocated_before = ponyint_objectmap_total_alloc_size(&aref->map);
#endif

  object_t* obj = ponyint_actorref_getorput(aref, p, t);

#ifdef USE_RUNTIMESTATS
  size_t mem_used_after = ponyint_objectmap_total_mem_size(&aref->map);
  size_t mem_allocated_after = ponyint_objectmap_total_alloc_size(&aref->map);
  ctx->current->actorstats.foreign_actormap_objectmap_mem_used +=
    (mem_used_after - mem_used_before);
  ctx->current->actorstats.foreign_actormap_objectmap_mem_allocated +=
    (mem_allocated_after - mem_allocated_before);
#endif

  visit_t visit = begin_visit(gc, obj, mutability);

  if(!continue_visit(obj, t, mutability, visit, routed))
    return;

  if(visit == VISIT_FIRST)
  {
    // Increase apparent used memory to provoke GC.
    ponyint_heap_used(ponyint_actor_heap(ctx->current),
      foreign_size(chunk, t));

    // Implicitly mark the owner.
    mark_remote_actor(ctx, gc, aref);
  }

  // Charge for fields traced by the owner even when the first immutable
  // acquire also requires this actor to trace them.
  if(mutability == PONY_TRACE_IMMUTABLE && !traced_by_holders(t))
    ponyint_heap_used(ponyint_actor_heap(ctx->current), GC_IMMUT_HEAP_EQUIV);

  if(visit == VISIT_SKIP)
  {
    // Already counted in this epoch.
  } else if((mutability == PONY_TRACE_IMMUTABLE) && !obj->immutable &&
    (obj->rc > 0)) {
    if(acquire_immutable(ctx, actor, obj, visit))
      mutability = PONY_TRACE_MUTABLE;
  } else if(obj->rc == 0) {
    // If we haven't seen this object, it's an object that is reached from
    // another immutable object we received, or it's a pointer to an embedded
    // field received in an iso. Invent some references to this object and
    // acquire it.
    if(mutability == PONY_TRACE_IMMUTABLE)
      obj->immutable = true;

    if(mutability == PONY_TRACE_OPAQUE)
      record_opaque_borrow(gc, obj);

    obj->rc += GC_INC_MORE;
    acquire_object(ctx, actor, obj);
  }

  visit_fields(ctx, gc, obj, p, t, mutability);
}

// The actor whose allocation holds p, for an object with no heap chunk; NULL
// if t lacks PONY_EMBED_IN_ACTOR or no actor holds p. pagemap_actor is the
// actor the pagemap gave for p, if any.
static pony_actor_t* embedded_field_owner(pony_ctx_t* ctx, void* p,
  pony_type_t* t, pony_actor_t* pagemap_actor)
{
  if((t->embed_flags & PONY_EMBED_IN_ACTOR) == 0)
    return NULL;

  if(pagemap_actor != NULL)
    return pagemap_actor;

  pony_actor_t* current = ctx->current;

  if((current != NULL) && ponyint_actor_contains(current, p))
    return current;

  return ponyint_actor_in_pool(p);
}

// The actor that owns an object with no heap chunk, or NULL for a raw trace
// (pony_trace, with no type), a constant, or memory no actor owns. No actor
// collects unowned memory, so a non-opaque visit to it traces what it
// references here, at most once for each address and type in a trace, so a
// reference cycle through unowned memory ends.
// pagemap_actor is the actor the pagemap gave for p, if any.
static PONY_FORCEINLINE pony_actor_t* chunkless_owner_or_trace(pony_ctx_t* ctx,
  void* p, pony_type_t* t, int mutability, pony_actor_t* pagemap_actor)
{
  if((t == NULL) || ponyint_in_const_section(p))
    return NULL;

  pony_actor_t* actor = embedded_field_owner(ctx, p, t, pagemap_actor);

  if((actor == NULL) && (mutability != PONY_TRACE_OPAQUE))
    visit_once(ctx, p, t);

  return actor;
}

// Finds the actor that owns an object, and the heap chunk the object is in, if
// any. False when the memory has no heap chunk and chunkless_owner_or_trace
// finds no owner for it, after tracing an unowned object as that function
// does.
static PONY_FORCEINLINE bool object_owner_or_trace(pony_ctx_t* ctx, void* p,
  pony_type_t* t, int mutability, pony_actor_t** actor, chunk_t** chunk)
{
  *actor = NULL;
  *chunk = ponyint_pagemap_get(p, actor);

  if(*chunk != NULL)
    return true;

  *actor = chunkless_owner_or_trace(ctx, p, t, mutability, *actor);
  return *actor != NULL;
}

void ponyint_gc_sendobject(pony_ctx_t* ctx, void* p, pony_type_t* t,
  int mutability)
{
  pony_actor_t* actor;
  chunk_t* chunk;

  if(!object_owner_or_trace(ctx, p, t, mutability, &actor, &chunk))
    return;

  if(actor == ctx->current)
    send_local_object(ctx, p, t, mutability, false);
  else
    send_remote_object(ctx, actor, p, t, mutability, false);
}

void ponyint_gc_sendrouted(pony_ctx_t* ctx, void* p, pony_type_t* t,
  int mutability)
{
  pony_actor_t* actor;
  chunk_t* chunk;

  if(!object_owner_or_trace(ctx, p, t, mutability, &actor, &chunk))
    return;

  if(actor == ctx->current)
    send_local_object(ctx, p, t, mutability, true);
  else
    send_remote_object(ctx, actor, p, t, mutability, true);
}

void ponyint_gc_recvobject(pony_ctx_t* ctx, void* p, pony_type_t* t,
  int mutability)
{
  pony_actor_t* actor;
  chunk_t* chunk;

  if(!object_owner_or_trace(ctx, p, t, mutability, &actor, &chunk))
    return;

  if(actor == ctx->current)
    recv_local_object(ctx, p, t, mutability, false);
  else
    recv_remote_object(ctx, actor, p, t, mutability, chunk, false);
}

void ponyint_gc_recvrouted(pony_ctx_t* ctx, void* p, pony_type_t* t,
  int mutability)
{
  pony_actor_t* actor;
  chunk_t* chunk;

  if(!object_owner_or_trace(ctx, p, t, mutability, &actor, &chunk))
    return;

  if(actor == ctx->current)
    recv_local_object(ctx, p, t, mutability, true);
  else
    recv_remote_object(ctx, actor, p, t, mutability, chunk, true);
}

// Marks an object in memory with no heap chunk. It is kept out of line so
// that it adds no register pressure to the heap-object path of
// ponyint_gc_markobject, which every mark of a heap object takes.
static PONY_NOINLINE void markobject_chunkless(pony_ctx_t* ctx, void* p,
  pony_type_t* t, int mutability, pony_actor_t* pagemap_actor)
{
  pony_actor_t* actor = chunkless_owner_or_trace(ctx, p, t, mutability,
    pagemap_actor);

  // Every mark of this actor runs the actor's own trace, which traces its
  // embedded fields in place.
  if((actor != NULL) && (actor != ctx->current))
    mark_remote_object(ctx, actor, p, t, mutability, NULL, false);
}

void ponyint_gc_markobject(pony_ctx_t* ctx, void* p, pony_type_t* t,
  int mutability)
{
  pony_actor_t* actor = NULL;
  chunk_t* chunk = ponyint_pagemap_get(p, &actor);

  // markobject tests for a missing chunk itself instead of calling
  // object_owner_or_trace. mark_local_object needs a chunk, and the test here
  // keeps a second NULL-chunk test out of the plain local mark of a heap
  // object.
  if(chunk == NULL)
  {
    markobject_chunkless(ctx, p, t, mutability, actor);
    return;
  }

  if(actor == ctx->current)
    mark_local_object(ctx, chunk, p, t, mutability);
  else
    mark_remote_object(ctx, actor, p, t, mutability, chunk, false);
}

void ponyint_gc_markrouted(pony_ctx_t* ctx, void* p, pony_type_t* t,
  int mutability)
{
  pony_actor_t* actor;
  chunk_t* chunk;

  if(!object_owner_or_trace(ctx, p, t, mutability, &actor, &chunk))
    return;

  if(actor == ctx->current)
    mark_local_object_routed(ctx, chunk, p, t, mutability);
  else
    mark_remote_object(ctx, actor, p, t, mutability, chunk, true);
}

void ponyint_gc_sendactor(pony_ctx_t* ctx, pony_actor_t* actor)
{
  gc_t* gc = ponyint_actor_gc(ctx->current);

  if(actor == ctx->current)
  {
    send_local_actor(gc);
  } else {
    actorref_t* aref = ponyint_actormap_getorput(&gc->foreign, actor);
    send_remote_actor(ctx, gc, aref);
  }
}

void ponyint_gc_recvactor(pony_ctx_t* ctx, pony_actor_t* actor)
{
  gc_t* gc = ponyint_actor_gc(ctx->current);

  if(actor == ctx->current)
  {
    recv_local_actor(gc);
  } else {
    actorref_t* aref = ponyint_actormap_getorput(&gc->foreign, actor);
    recv_remote_actor(ctx, gc, aref);
  }
}

void ponyint_gc_markactor(pony_ctx_t* ctx, pony_actor_t* actor)
{
  if(actor == ctx->current)
    return;

  gc_t* gc = ponyint_actor_gc(ctx->current);
  actorref_t* aref = ponyint_actormap_getorput(&gc->foreign, actor);
  mark_remote_actor(ctx, gc, aref);
}

void ponyint_gc_createactor(pony_actor_t* current, pony_actor_t* actor)
{
  gc_t* gc = ponyint_actor_gc(current);
  actorref_t* aref = ponyint_actormap_getorput(&gc->foreign, actor);
  aref->rc = GC_INC_MORE;

  // only update if cycle detector is enabled
  if(!ponyint_actor_getnoblock())
    gc->delta = ponyint_deltamap_update(gc->delta, actor, aref->rc);

  // Increase apparent used memory to provoke GC.
  ponyint_heap_used(ponyint_actor_heap(current), GC_ACTOR_HEAP_EQUIV);
}

object_t* ponyint_gc_next_immutable_root(gc_t* gc, size_t* i)
{
  object_t* obj;
  while((obj = ponyint_objectmap_next(&gc->local, i)) != NULL)
  {
    if(obj->immutable && (obj->rc > 0) && !traced_by_holders(obj->type))
    {
      pony_assert(obj->type != NULL);
      return obj;
    }
  }
  return NULL;
}

void ponyint_gc_markimmutable(pony_ctx_t* ctx, gc_t* gc)
{
  size_t i = HASHMAP_BEGIN;
  object_t* obj;
  while((obj = ponyint_gc_next_immutable_root(gc, &i)) != NULL)
  {
    chunk_t* chunk = ponyint_pagemap_get_chunk(obj->address);

    // An object embedded in this actor has no heap chunk, and every mark of
    // the actor runs its own trace, which traces the object in place.
    if(chunk == NULL)
      continue;

    mark_local_object(ctx, chunk, obj->address, obj->type,
      PONY_TRACE_IMMUTABLE);
  }
}

void ponyint_gc_handlestack(pony_ctx_t* ctx)
{
  pony_trace_fn f;
  void *p;

  while(ctx->stack != NULL)
  {
    ctx->stack = ponyint_gcstack_pop(ctx->stack, (void**)&f);
    ctx->stack = ponyint_gcstack_pop(ctx->stack, &p);
    f(ctx, p);
  }
}

void ponyint_gc_discardstack(pony_ctx_t* ctx)
{
  pony_trace_fn f;
  void *p;

  while(ctx->stack != NULL)
  {
    ctx->stack = ponyint_gcstack_pop(ctx->stack, (void**)&f);
    ctx->stack = ponyint_gcstack_pop(ctx->stack, &p);
  }
}

void ponyint_gc_sweep(pony_ctx_t* ctx, gc_t* gc)
{
  TRACING_ACTOR_GC_OBJECTMAP_SWEEP_START(ctx->current);
  ponyint_objectmap_sweep(&gc->local);
  TRACING_ACTOR_GC_OBJECTMAP_SWEEP_END(ctx->current);

#ifdef USE_RUNTIMESTATS
  size_t objectmap_mem_used_freed = 0;
  size_t objectmap_mem_allocated_freed = 0;
#endif

  TRACING_ACTOR_GC_ACTORMAP_SWEEP_START(ctx->current);

  gc->delta = ponyint_actormap_sweep(ctx, &gc->foreign, gc->mark, gc->delta,
#ifdef USE_RUNTIMESTATS
    ponyint_actor_getnoblock(), &objectmap_mem_used_freed,
    &objectmap_mem_allocated_freed);
#else
    ponyint_actor_getnoblock());
#endif

#ifdef USE_RUNTIMESTATS
  ctx->current->actorstats.foreign_actormap_objectmap_mem_used -= objectmap_mem_used_freed;
  ctx->current->actorstats.foreign_actormap_objectmap_mem_allocated -= objectmap_mem_allocated_freed;

  pony_assert((ponyint_actormap_partial_mem_size(&gc->foreign)
    + ctx->current->actorstats.foreign_actormap_objectmap_mem_used)
    == ponyint_actormap_total_mem_size(&gc->foreign));
  pony_assert((ponyint_actormap_partial_alloc_size(&gc->foreign)
    + ctx->current->actorstats.foreign_actormap_objectmap_mem_allocated)
    == ponyint_actormap_total_alloc_size(&gc->foreign));
#endif

  TRACING_ACTOR_GC_ACTORMAP_SWEEP_END(ctx->current);
}

bool ponyint_gc_acquire(gc_t* gc, actorref_t* aref)
{
  size_t rc = aref->rc;
  gc->rc += rc;

  objectmap_t* map = &aref->map;
  size_t i = HASHMAP_BEGIN;
  object_t* obj;

  while((obj = ponyint_objectmap_next(map, &i)) != NULL)
  {
    // Add to our RC. The object may not be in our object map, if it was
    // reached through another immutable reference.
    object_t* obj_local = ponyint_objectmap_getorput(&gc->local, obj->address,
      obj->type);
    obj_local->rc += obj->rc;

    // Mark as immutable if necessary.
    if(obj->immutable)
      obj_local->immutable = true;
  }

  ponyint_actorref_free(aref);
  return rc > 0;
}

bool ponyint_gc_release(gc_t* gc, actorref_t* aref)
{
  size_t rc = aref->rc;
  pony_assert(gc->rc >= rc);
  gc->rc -= rc;

  objectmap_t* map = &aref->map;
  size_t i = HASHMAP_BEGIN;
  object_t* obj;
  size_t index = HASHMAP_UNKNOWN;

  while((obj = ponyint_objectmap_next(map, &i)) != NULL)
  {
    void* p = obj->address;
    object_t* obj_local = ponyint_objectmap_getobject(&gc->local, p, &index);

    pony_assert(obj_local->rc >= obj->rc);
    obj_local->rc -= obj->rc;
  }

  ponyint_actorref_free(aref);
  return rc > 0;
}

size_t ponyint_gc_rc(gc_t* gc)
{
  return gc->rc;
}

deltamap_t* ponyint_gc_delta(gc_t* gc)
{
  deltamap_t* delta = gc->delta;
  gc->delta = NULL;
  return delta;
}

#ifdef USE_SYSTEMATIC_TESTING
// Order two actorrefs by their target actor's stable creation-order id. ids are
// unique per actor, so there are no ties and the order is total and
// layout-independent.
static int gc_actorref_systematic_testing_id_cmp(const void* a, const void* b)
{
  uint64_t ia = (*(actorref_t* const*)a)->actor->systematic_testing_id;
  uint64_t ib = (*(actorref_t* const*)b)->actor->systematic_testing_id;
  return (ia > ib) - (ia < ib);
}

// Drain ctx->acquire and send each referenced actor an ACTORMSG_ACQUIRE,
// ordered by the target actor's stable creation-order id rather than by the
// actormap's pointer-hash iteration order. Each send schedules its recipient,
// so sending in a layout-independent order is what keeps a fixed seed's
// interleaving reproducible under ASLR. See pony_actor_t.systematic_testing_id.
static void gc_drain_acquire_ordered(pony_ctx_t* ctx)
{
  size_t n = ponyint_actormap_size(&ctx->acquire);

  if(n > 0)
  {
    actorref_t** refs =
      (actorref_t**)ponyint_pool_alloc_size(n * sizeof(actorref_t*));
    size_t i = HASHMAP_BEGIN;
    size_t k = 0;
    actorref_t* aref;

    while((aref = ponyint_actormap_next(&ctx->acquire, &i)) != NULL)
    {
      ponyint_actormap_clearindex(&ctx->acquire, i);
      refs[k++] = aref;
    }

    qsort(refs, n, sizeof(actorref_t*),
      gc_actorref_systematic_testing_id_cmp);

    for(k = 0; k < n; k++)
    {
      aref = refs[k];
#ifdef USE_RUNTIMESTATS
      ctx->schedulerstats.mem_used_actors += (sizeof(actorref_t)
        + ponyint_objectmap_total_mem_size(&aref->map));
      ctx->schedulerstats.mem_allocated_actors += (POOL_ALLOC_SIZE(actorref_t)
        + ponyint_objectmap_total_alloc_size(&aref->map));
#endif
      ponyint_sendp(ctx, aref->actor, ACTORMSG_ACQUIRE, aref);
    }

    ponyint_pool_free_size(n * sizeof(actorref_t*), refs);
  }

  pony_assert(ponyint_actormap_size(&ctx->acquire) == 0);
}
#endif

void ponyint_gc_sendacquire(pony_ctx_t* ctx)
{
#ifdef USE_SYSTEMATIC_TESTING
  gc_drain_acquire_ordered(ctx);
#else
  size_t i = HASHMAP_BEGIN;
  actorref_t* aref;

  while((aref = ponyint_actormap_next(&ctx->acquire, &i)) != NULL)
  {
#ifdef USE_RUNTIMESTATS
    ctx->schedulerstats.mem_used_actors += (sizeof(actorref_t)
      + ponyint_objectmap_total_mem_size(&aref->map));
    ctx->schedulerstats.mem_allocated_actors += (POOL_ALLOC_SIZE(actorref_t)
      + ponyint_objectmap_total_alloc_size(&aref->map));
#endif

    ponyint_actormap_clearindex(&ctx->acquire, i);
    ponyint_sendp(ctx, aref->actor, ACTORMSG_ACQUIRE, aref);
  }

  pony_assert(ponyint_actormap_size(&ctx->acquire) == 0);
#endif
}

void ponyint_gc_sendrelease(pony_ctx_t* ctx, gc_t* gc)
{
#ifdef USE_RUNTIMESTATS
  size_t objectmap_mem_used_freed = 0;
  size_t objectmap_mem_allocated_freed = 0;
#endif

  gc->delta = ponyint_actormap_sweep(ctx, &gc->foreign, gc->mark, gc->delta,
#ifdef USE_RUNTIMESTATS
    ponyint_actor_getnoblock(), &objectmap_mem_used_freed,
    &objectmap_mem_allocated_freed);
#else
    ponyint_actor_getnoblock());
#endif

#ifdef USE_RUNTIMESTATS
  ctx->current->actorstats.foreign_actormap_objectmap_mem_used -= objectmap_mem_used_freed;
  ctx->current->actorstats.foreign_actormap_objectmap_mem_allocated -= objectmap_mem_allocated_freed;
#endif
}

static void clear_object_marks(objectmap_t* map)
{
  size_t i = HASHMAP_BEGIN;
  object_t* obj;
  while((obj = ponyint_objectmap_next(map, &i)) != NULL)
    obj->mark = 0;
}

static PONY_NOINLINE void reset_marks(gc_t* gc)
{
  // Zero is reserved for an unvisited entry. Forget all visits before epoch
  // numbers are reused, including borrows whose acquire has already been sent.
  gc->mark = GC_EPOCH_STRIDE;
  gc->rc_mark = 0;
  clear_object_marks(&gc->local);

  size_t i = HASHMAP_BEGIN;
  actorref_t* aref;
  while((aref = ponyint_actormap_next(&gc->foreign, &i)) != NULL)
  {
    aref->mark = 0;
    clear_object_marks(&aref->map);
  }
}

void ponyint_gc_done(gc_t* gc)
{
  gc->mark += GC_EPOCH_STRIDE;
  if(gc->mark == 0)
    reset_marks(gc);
}

void ponyint_gc_destroy(gc_t* gc)
{
  ponyint_objectmap_destroy(&gc->local);
  ponyint_actormap_destroy(&gc->foreign);

  if(gc->delta != NULL)
  {
    ponyint_deltamap_free(gc->delta);
    gc->delta = NULL;
  }
}

#ifdef USE_RUNTIMESTATS
size_t ponyint_gc_total_mem_size(pony_actor_t* actor, gc_t* gc)
{
  // gc total mem size
  return
    // objectmap size
      ponyint_objectmap_total_mem_size(&gc->local)
    // foreign actormap size (without objectmaps inside actormaps)
    + ponyint_actormap_partial_mem_size(&gc->foreign)
    + actor->actorstats.foreign_actormap_objectmap_mem_used
    // deltamap size
    + (gc->delta != NULL ? ponyint_deltamap_total_mem_size(gc->delta) : 0);
}

size_t ponyint_gc_total_alloc_size(pony_actor_t* actor, gc_t* gc)
{
  // gc total mem allocated
  return
    // objectmap allocated
      ponyint_objectmap_total_alloc_size(&gc->local)
    // foreign actormap allocated (without objectmaps inside actormaps)
    + ponyint_actormap_partial_alloc_size(&gc->foreign)
    + actor->actorstats.foreign_actormap_objectmap_mem_allocated
    // deltamap allocated
    + (gc->delta != NULL ? ponyint_deltamap_total_alloc_size(gc->delta) : 0);
}
#endif
