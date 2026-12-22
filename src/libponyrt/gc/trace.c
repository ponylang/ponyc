#include "trace.h"
#include "gc.h"
#include "embedflags.h"
#include "../sched/scheduler.h"
#include "../sched/cpu.h"
#include "../actor/actor.h"
#include "../tracing/tracing.h"
#include "ponyassert.h"
#include <string.h>

PONY_EXTERN_C_BEGIN

PONY_API void pony_gc_send(pony_ctx_t* ctx, pony_actor_t* to)
{
  pony_assert(ctx->current != NULL);
  pony_assert(ctx->stack == NULL);
  pony_assert(ctx->visits.count == 0);
  pony_assert(!ctx->box_cache_used);
  ctx->trace_object = ponyint_gc_sendobject;
  ctx->trace_routed = ponyint_gc_sendrouted;
  ctx->trace_actor = ponyint_gc_sendactor;
  ctx->trace_walk = ponyint_gc_walktuple;

  // Record the destination of the message being traced so the send-trace can
  // recognise a self-send and pin its objects against the local sweep. Cleared
  // by pony_send_done; updated per message by pony_send_next when several
  // sends are traced in one round (see pony_send_next). Carried as an argument
  // (not a separate call) precisely so it survives the message-merge optimiser:
  // that pass rewrites a later message's pony_gc_send into pony_send_next via
  // setCalledFunction, which keeps the destination operand.
  ctx->msg_target = to;
}

PONY_API void pony_gc_recv(pony_ctx_t* ctx)
{
  pony_assert(ctx->current != NULL);
  pony_assert(ctx->stack == NULL);
  pony_assert(ctx->visits.count == 0);
  pony_assert(!ctx->box_cache_used);
  ctx->trace_object = ponyint_gc_recvobject;
  ctx->trace_routed = ponyint_gc_recvrouted;
  ctx->trace_actor = ponyint_gc_recvactor;
  ctx->trace_walk = ponyint_gc_walktuple;
}

void ponyint_gc_mark(pony_ctx_t* ctx)
{
  pony_assert(ctx->stack == NULL);
  pony_assert(ctx->visits.count == 0);
  pony_assert(!ctx->box_cache_used);
  ctx->trace_object = ponyint_gc_markobject;
  ctx->trace_routed = ponyint_gc_markrouted;
  ctx->trace_actor = ponyint_gc_markactor;
  ctx->trace_walk = ponyint_gc_markwalktuple;
  ctx->marked_walk = NULL;
}

void ponyint_trace_box_cache_clear(pony_ctx_t* ctx)
{
  if(ctx->box_cache_used)
  {
    memset(ctx->box_cache, 0, sizeof(ctx->box_cache));
    ctx->box_cache_used = false;
  }
}

// Ends the visits after the stack is drained, so the next trace starts with an
// empty set.
static void finish_message_trace(pony_ctx_t* ctx)
{
  ponyint_gc_handlestack(ctx);
  ponyint_trace_box_cache_clear(ctx);
  ponyint_gc_end_message_visits(ctx);
}

PONY_API void pony_send_done(pony_ctx_t* ctx)
{
  pony_assert(ctx->current != NULL);
  finish_message_trace(ctx);
  ponyint_gc_sendacquire(ctx);
  ponyint_gc_done(ponyint_actor_gc(ctx->current));

  // Clear the self-send destination now the send round is finished so it never
  // lingers past the trace. Defensive: every pony_gc_send sets it afresh (the
  // ASIO and bootstrap paths pass NULL), so nothing reads a stale value.
  ctx->msg_target = NULL;
  ctx->trace_object = NULL;
  ctx->trace_routed = NULL;
  ctx->trace_walk = NULL;
}

PONY_API void pony_recv_done(pony_ctx_t* ctx)
{
  pony_assert(ctx->current != NULL);
  finish_message_trace(ctx);
  ponyint_gc_done(ponyint_actor_gc(ctx->current));
  ctx->trace_object = NULL;
  ctx->trace_routed = NULL;
  ctx->trace_walk = NULL;
}

void ponyint_mark_done(pony_ctx_t* ctx)
{
  ponyint_gc_markimmutable(ctx, ponyint_actor_gc(ctx->current));
  ponyint_gc_handlestack(ctx);
  ponyint_trace_box_cache_clear(ctx);
  ponyint_gc_end_visits(ctx);

#ifdef USE_RUNTIMESTATS
  uint64_t used_cpu = ponyint_sched_cpu_used(ctx);
  ctx->schedulerstats.actor_gc_mark_cpu += used_cpu;
  ctx->current->actorstats.gc_mark_cpu += used_cpu;
#endif

  TRACING_ACTOR_GC_MARK_END(ctx->current);
  ponyint_gc_sendacquire(ctx);
  TRACING_ACTOR_GC_SWEEP_START(ctx->current);
  ponyint_gc_sweep(ctx, ponyint_actor_gc(ctx->current));
  ponyint_gc_done(ponyint_actor_gc(ctx->current));
  ctx->trace_object = NULL;
  ctx->trace_routed = NULL;
  ctx->trace_walk = NULL;
}

PONY_API void pony_send_next(pony_ctx_t* ctx, pony_actor_t* to)
{
  pony_assert(ctx->current != NULL);
  // Finish tracing the previous message FIRST, while msg_target still names its
  // destination. That also empties its visits, so this message traces unowned
  // memory again. Only then
  // switch msg_target to this message's destination, so each message's objects
  // (top-level and recursively-reached) are classified against the right
  // destination even when the message-merge optimiser folds several sends into
  // one trace round.
  finish_message_trace(ctx);
  ctx->msg_target = to;
  ponyint_gc_done(ponyint_actor_gc(ctx->current));
}

// Tagged pointers have bit 63 set. They encode a machine word directly in the
// pointer and have no heap allocation to trace.
static bool tagged_pointer(void* p)
{
  return (sizeof(uintptr_t) >= 8) && (((uintptr_t)p >> 63) != 0);
}

#if !defined(PONY_NDEBUG) || defined(PONY_ALWAYS_ASSERT)
// Whether a visit of an object of type t with mode m would leave elements
// untraced: a boxed tuple with an element the GC traces and no trace function
// is traced only by a walk over its fields, so it must be visited as opaque.
static bool untraced_box(pony_type_t* t, int m)
{
  return (m != PONY_TRACE_OPAQUE) && (t->fields != NULL) &&
    ((t->embed_flags & PONY_TUPLE_HAS_TRACED_ELEMENT) != 0) &&
    (t->trace == NULL);
}
#endif

PONY_API void pony_trace(pony_ctx_t* ctx, void* p)
{
  // An empty Array holds a null pointer, which points at no memory.
  if((p == NULL) || tagged_pointer(p))
    return;

  ctx->trace_object(ctx, p, NULL, PONY_TRACE_OPAQUE);
}

PONY_API void pony_traceknown_routed(pony_ctx_t* ctx, void* p,
  pony_type_t* t, int m)
{
  if(tagged_pointer(p))
    return;

  pony_assert(!untraced_box(t, m));

  // C code can't know whether a type is routed, so this takes any type.
  if(t->dispatch != NULL)
  {
    ctx->trace_actor(ctx, (pony_actor_t*)p);
    return;
  }

  if((t->embed_flags & PONY_EMBED_ROUTED) == 0)
  {
    ctx->trace_object(ctx, p, t, m);
    return;
  }

  // An object with no size can share its address with another object, so it
  // is traced as opaque; a non-opaque visit would mark that address as traced.
  if(t->size == 0)
    m = PONY_TRACE_OPAQUE;

  pony_assert(ctx->trace_routed != NULL);
  ctx->trace_routed(ctx, p, t, m);
}

PONY_API void pony_traceknown(pony_ctx_t* ctx, void* p, pony_type_t* t, int m)
{
  if(tagged_pointer(p))
    return;

  // A type with PONY_EMBED_ROUTED is traced with pony_traceknown_routed
  // (pony.h).
  pony_assert((t->embed_flags & PONY_EMBED_ROUTED) == 0);
  pony_assert(!untraced_box(t, m));

  if(t->dispatch != NULL)
  {
    ctx->trace_actor(ctx, (pony_actor_t*)p);
  } else {
    ctx->trace_object(ctx, p, t, m);
  }
}

PONY_API void pony_traceunknown(pony_ctx_t* ctx, void* p, int m)
{
  if(tagged_pointer(p))
    return;

  pony_type_t* t = *(pony_type_t**)p;

  // A trace that can reach a type with PONY_EMBED_ROUTED calls
  // pony_traceunknown_routed instead (pony.h).
  pony_assert((t->embed_flags & PONY_EMBED_ROUTED) == 0);
  pony_assert(!untraced_box(t, m));

  if(t->dispatch != NULL)
  {
    ctx->trace_actor(ctx, (pony_actor_t*)p);
  } else {
    ctx->trace_object(ctx, p, t, m);
  }
}

PONY_API void pony_traceunknown_routed(pony_ctx_t* ctx, void* p, int m)
{
  if(tagged_pointer(p))
    return;

  // A struct object doesn't start with a descriptor pointer, so it is never
  // traced here, and only a struct can be a routed type with no size: unlike
  // pony_traceknown_routed, this needs no opaque rule.
  pony_type_t* t = *(pony_type_t**)p;
  pony_assert(!untraced_box(t, m));

  if(t->dispatch != NULL)
  {
    ctx->trace_actor(ctx, (pony_actor_t*)p);
  } else if((t->embed_flags & PONY_EMBED_ROUTED) != 0) {
    pony_assert(ctx->trace_routed != NULL);
    ctx->trace_routed(ctx, p, t, m);
  } else {
    ctx->trace_object(ctx, p, t, m);
  }
}

PONY_API bool ponyint_trace_box(pony_ctx_t* ctx, void* box, void* key)
{
  if(tagged_pointer(box))
    return false;

  // A heap object starts at a multiple of its size class, so a box's low
  // HEAP_MINBITS bits are 0, and more low bits are 0 for larger classes.
  // Adding a copy shifted by log2 of the slot count spreads boxes of every
  // size class over the slots. The key drops its low 4 bits first: function
  // alignment often makes them 0. Then it gets the same shifted copy.
  uintptr_t b = (uintptr_t)box >> HEAP_MINBITS;
  uintptr_t k = (uintptr_t)key >> 4;
  size_t slot = ((b + (b >> PONY_BOX_CACHE_BITS)) ^
    (k + (k >> PONY_BOX_CACHE_BITS))) & (PONY_BOX_CACHE_SIZE - 1);
  box_cache_entry_t* e = &ctx->box_cache[slot];

  if((e->box == box) && (e->key == key))
    return false;

  e->box = box;
  e->key = key;
  ctx->box_cache_used = true;

  pony_type_t* t = *(pony_type_t**)box;
  pony_assert(t->fields != NULL);
  pony_assert((t->embed_flags & PONY_TUPLE_HAS_TRACED_ELEMENT) != 0);
  ctx->trace_object(ctx, box, t, PONY_TRACE_OPAQUE);
  return true;
}

PONY_API void ponyint_trace_tuple(pony_ctx_t* ctx, void* box,
  pony_trace_fn walk)
{
  if(tagged_pointer(box))
    return;

  pony_type_t* t = *(pony_type_t**)box;
  pony_assert(t->fields != NULL);

  // Tuples are never routed.
  ctx->trace_object(ctx, box, t, PONY_TRACE_OPAQUE);
  ctx->trace_walk(ctx, box, walk);
}

PONY_EXTERN_C_END
