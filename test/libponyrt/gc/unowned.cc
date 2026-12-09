#include <platform.h>

#include <actor/actor.h>
#include <gc/embedflags.h>
#include <gc/gc.h>
#include <gc/trace.h>
#include <mem/heap.h>
#include <mem/pagemap.h>
#include <sched/scheduler.h>

#include <gtest/gtest.h>

#include <cstdlib>

// GC visits to memory that no actor owns, such as a struct from C.

namespace
{
// A struct in memory from calloc, as Pony code gets one over FFI.
struct Node
{
  Node* next;
};

// A trace that never finished would hang the test, so the trace functions stop
// following next after this many calls.
const size_t max_traces = 8;

size_t node_traces;

// Every type below sets might_reference_actor, as compiled code does.

_pony_type_t node_type{};
_pony_type_t routed_node_type{};

void trace_node(pony_ctx_t* ctx, void* p)
{
  node_traces++;
  Node* node = static_cast<Node*>(p);

  if(node_traces < max_traces)
    pony_traceknown(ctx, node->next, &node_type, PONY_TRACE_MUTABLE);
}

// Traces next through pony_traceknown_routed, as compiled code does for a type
// with PONY_EMBED_ROUTED.
void trace_routed_node(pony_ctx_t* ctx, void* p)
{
  node_traces++;
  Node* node = static_cast<Node*>(p);

  if(node_traces < max_traces)
    pony_traceknown_routed(ctx, node->next, &routed_node_type,
      PONY_TRACE_MUTABLE);
}

// A node with two children, for graphs where one node has two parents.
struct Pair
{
  Pair* left;
  Pair* right;
};

size_t pair_traces;

_pony_type_t pair_type{};

void trace_pair(pony_ctx_t* ctx, void* p)
{
  pair_traces++;
  Pair* pair = static_cast<Pair*>(p);

  if(pair->left != NULL)
    pony_traceknown(ctx, pair->left, &pair_type, PONY_TRACE_MUTABLE);

  if(pair->right != NULL)
    pony_traceknown(ctx, pair->right, &pair_type, PONY_TRACE_MUTABLE);
}

// A struct whose first field is an embedded struct, so the two share an
// address. Compiled code traces both through pony_traceknown_routed.
struct Inner
{
  size_t x;
};

struct Outer
{
  Inner inner;
};

size_t inner_traces;
size_t outer_traces;

_pony_type_t inner_type{};
_pony_type_t outer_type{};

void trace_inner(pony_ctx_t* ctx, void* p)
{
  (void)ctx;
  (void)p;
  inner_traces++;
}

void trace_outer(pony_ctx_t* ctx, void* p)
{
  outer_traces++;
  Outer* outer = static_cast<Outer*>(p);
  pony_traceknown_routed(ctx, &outer->inner, &inner_type, PONY_TRACE_MUTABLE);
}

// A struct that holds a reference to an object on an actor's heap.
struct Holder
{
  Holder* next;
  void* object;
};

size_t holder_traces;

_pony_type_t holder_type{};
_pony_type_t object_type{};

void trace_holder(pony_ctx_t* ctx, void* p)
{
  holder_traces++;
  Holder* holder = static_cast<Holder*>(p);

  if(holder_traces < max_traces)
    pony_traceknown(ctx, holder->next, &holder_type, PONY_TRACE_MUTABLE);

  pony_traceknown(ctx, holder->object, &object_type, PONY_TRACE_MUTABLE);
}

// A struct with no field to trace, so its type has no trace function.
_pony_type_t plain_type{};

class GcUnowned : public testing::Test
{
protected:
  pony_ctx_t* ctx;
  pony_actor_t a{};
  pony_actor_t b{};
  _pony_type_t actor_type{};
  Node* first;
  Node* second;

  void SetUp() override
  {
    ponyint_register_thread();
    ctx = pony_ctx();
    ctx->current = &a;
    a.type = &actor_type;
    ponyint_heap_init(&a.heap);
    ponyint_gc_done(&a.gc);
    node_type.might_reference_actor = true;
    node_type.size = sizeof(Node);
    node_type.trace = trace_node;
    routed_node_type.might_reference_actor = true;
    routed_node_type.size = sizeof(Node);
    routed_node_type.trace = trace_routed_node;
    routed_node_type.embed_flags = PONY_EMBED_ROUTED;
    pair_type.might_reference_actor = true;
    pair_type.size = sizeof(Pair);
    pair_type.trace = trace_pair;
    inner_type.might_reference_actor = true;
    inner_type.size = sizeof(Inner);
    inner_type.trace = trace_inner;
    inner_type.embed_flags = PONY_EMBED_ROUTED | PONY_EMBED_AT_START;
    outer_type.might_reference_actor = true;
    outer_type.size = sizeof(Outer);
    outer_type.trace = trace_outer;
    outer_type.instance = &inner_type;
    outer_type.embed_flags = PONY_EMBED_ROUTED;
    holder_type.might_reference_actor = true;
    holder_type.size = sizeof(Holder);
    holder_type.trace = trace_holder;
    object_type.might_reference_actor = true;
    object_type.size = sizeof(Node);
    plain_type.might_reference_actor = true;
    plain_type.size = sizeof(Node);
    node_traces = 0;
    pair_traces = 0;
    inner_traces = 0;
    outer_traces = 0;
    holder_traces = 0;

    first = static_cast<Node*>(calloc(1, sizeof(Node)));
    second = static_cast<Node*>(calloc(1, sizeof(Node)));
    first->next = second;
    second->next = first;
  }

  void TearDown() override
  {
    free(first);
    free(second);
    ponyint_gc_free_visits(ctx);
    ponyint_actormap_destroy(&ctx->acquire);
    ctx->current = NULL;
    ctx->msg_target = NULL;
    ponyint_gc_destroy(&a.gc);
    ponyint_heap_destroy(&a.heap);
    ponyint_unregister_thread();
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
    ponyint_mark_done(ctx);
    ponyint_heap_endgc(&a.heap, 0
#ifdef USE_RUNTIMESTATS
      , &a
#endif
      );
  }
};
}

// A mark traces each node of a cycle through unowned memory once.
TEST_F(GcUnowned, MarkTracesEachNodeOfACycleOnce)
{
  start_mark();
  pony_traceknown(ctx, first, &node_type, PONY_TRACE_MUTABLE);
  ponyint_gc_handlestack(ctx);
  EXPECT_EQ(2u, node_traces);
  end_mark();
  EXPECT_EQ(0u, ctx->visits.count);
}

TEST_F(GcUnowned, NextMarkTracesTheNodesAgain)
{
  start_mark();
  pony_traceknown(ctx, first, &node_type, PONY_TRACE_MUTABLE);
  end_mark();

  node_traces = 0;
  start_mark();
  pony_traceknown(ctx, first, &node_type, PONY_TRACE_MUTABLE);
  ponyint_gc_handlestack(ctx);
  EXPECT_EQ(2u, node_traces);
  end_mark();
}

// An opaque visit doesn't trace the node, so it doesn't stop a later non-opaque
// visit in the same mark from tracing it.
TEST_F(GcUnowned, OpaqueVisitLeavesTheNodeToTrace)
{
  start_mark();
  pony_traceknown(ctx, first, &node_type, PONY_TRACE_OPAQUE);
  ponyint_gc_handlestack(ctx);
  EXPECT_EQ(0u, node_traces);
  pony_traceknown(ctx, first, &node_type, PONY_TRACE_MUTABLE);
  ponyint_gc_handlestack(ctx);
  EXPECT_EQ(2u, node_traces);
  end_mark();
}

// A mark through the routed entry point traces each node of a cycle once.
TEST_F(GcUnowned, RoutedMarkTracesEachNodeOfACycleOnce)
{
  start_mark();
  pony_traceknown_routed(ctx, first, &routed_node_type, PONY_TRACE_MUTABLE);
  ponyint_gc_handlestack(ctx);
  EXPECT_EQ(2u, node_traces);
  end_mark();
}

TEST_F(GcUnowned, MarkTracesANodeWithTwoParentsOnce)
{
  // top has children left and right, which both have child bottom.
  Pair* pairs = static_cast<Pair*>(calloc(4, sizeof(Pair)));
  Pair* top = &pairs[0];
  Pair* left = &pairs[1];
  Pair* right = &pairs[2];
  Pair* bottom = &pairs[3];
  top->left = left;
  top->right = right;
  left->left = bottom;
  right->left = bottom;

  start_mark();
  pony_traceknown(ctx, top, &pair_type, PONY_TRACE_MUTABLE);
  ponyint_gc_handlestack(ctx);
  EXPECT_EQ(4u, pair_traces);
  end_mark();

  free(pairs);
}

// A struct and the struct embedded at its start share an address, and a mark
// traces the address once as each type.
TEST_F(GcUnowned, MarkTracesEachTypeAtAnAddress)
{
  Outer* outer = static_cast<Outer*>(calloc(1, sizeof(Outer)));

  start_mark();
  pony_traceknown_routed(ctx, &outer->inner, &inner_type, PONY_TRACE_MUTABLE);
  pony_traceknown_routed(ctx, outer, &outer_type, PONY_TRACE_MUTABLE);
  ponyint_gc_handlestack(ctx);
  EXPECT_EQ(1u, inner_traces);
  EXPECT_EQ(1u, outer_traces);
  end_mark();

  free(outer);
}

// A send traces each node of the cycle once for each message, and the visit
// set is empty after the send.
TEST_F(GcUnowned, SendTracesEachNodeOnceForEachMessage)
{
  for(pony_type_t* t : {&node_type, &routed_node_type})
  {
    SCOPED_TRACE(t == &node_type ? "plain" : "routed");
    node_traces = 0;
    pony_gc_send(ctx, &b);
    pony_traceknown_routed(ctx, first, t, PONY_TRACE_MUTABLE);
    pony_send_next(ctx, &b);
    EXPECT_EQ(2u, node_traces);
    pony_traceknown_routed(ctx, first, t, PONY_TRACE_MUTABLE);
    pony_send_done(ctx);
    EXPECT_EQ(4u, node_traces);
    ASSERT_EQ(0u, ctx->visits.count);
  }
}

// A mark marks a heap object that only a cycle through unowned memory reaches.
TEST_F(GcUnowned, MarkReachesAHeapObjectThroughUnownedMemory)
{
  void* object = ponyint_heap_alloc(&a, &a.heap, sizeof(Node),
    TRACK_NO_FINALISERS);
  Holder* holder = static_cast<Holder*>(calloc(1, sizeof(Holder)));
  holder->next = holder;
  holder->object = object;

  start_mark();
  pony_traceknown(ctx, holder, &holder_type, PONY_TRACE_MUTABLE);
  ponyint_gc_handlestack(ctx);
  chunk_t* chunk = ponyint_pagemap_get_chunk(object);
  ASSERT_NE(nullptr, chunk);
  EXPECT_EQ(HEAP_MARK_MARKED, ponyint_heap_mark_plain(chunk, object));
  end_mark();

  free(holder);
}

// Each message of a send adds one to the reference count of a heap object that
// unowned memory references, as it does for a heap object the message
// references directly, and each message of a receive takes one away.
TEST_F(GcUnowned, MessagesCountWhatUnownedMemoryReferences)
{
  void* object = ponyint_heap_alloc(&a, &a.heap, sizeof(Node),
    TRACK_NO_FINALISERS);
  Holder* holder = static_cast<Holder*>(calloc(1, sizeof(Holder)));
  holder->next = holder;
  holder->object = object;

  pony_gc_send(ctx, &b);
  pony_traceknown(ctx, holder, &holder_type, PONY_TRACE_MUTABLE);
  pony_send_next(ctx, &b);
  pony_traceknown(ctx, holder, &holder_type, PONY_TRACE_MUTABLE);
  pony_send_done(ctx);
  EXPECT_EQ(2u, holder_traces);

  size_t index = HASHMAP_UNKNOWN;
  object_t* obj = ponyint_objectmap_getobject(&a.gc.local, object, &index);
  ASSERT_NE(nullptr, obj);
  EXPECT_EQ(2u, obj->rc);

  pony_gc_recv(ctx);
  pony_traceknown(ctx, holder, &holder_type, PONY_TRACE_MUTABLE);
  pony_recv_done(ctx);
  pony_gc_recv(ctx);
  pony_traceknown(ctx, holder, &holder_type, PONY_TRACE_MUTABLE);
  pony_recv_done(ctx);
  EXPECT_EQ(4u, holder_traces);
  EXPECT_EQ(0u, obj->rc);

  free(holder);
}

// A receive traces each node of the cycle once, and the visit set is empty
// after the receive, so the next receive traces the nodes again.
TEST_F(GcUnowned, ReceiveTracesEachNodeOnce)
{
  for(pony_type_t* t : {&node_type, &routed_node_type})
  {
    SCOPED_TRACE(t == &node_type ? "plain" : "routed");
    node_traces = 0;
    pony_gc_recv(ctx);
    pony_traceknown_routed(ctx, first, t, PONY_TRACE_MUTABLE);
    pony_recv_done(ctx);
    EXPECT_EQ(2u, node_traces);
    ASSERT_EQ(0u, ctx->visits.count);

    pony_gc_recv(ctx);
    pony_traceknown_routed(ctx, first, t, PONY_TRACE_MUTABLE);
    pony_recv_done(ctx);
    EXPECT_EQ(4u, node_traces);
  }
}

// A message trace that visits no unowned memory leaves the visit set alone, so
// the storage that a large mark kept stays for the next mark.
TEST_F(GcUnowned, MessageTraceWithNoVisitsKeepsTheStorageAMarkKept)
{
  // Enough visits that the mark keeps the storage.
  const size_t count = 100;
  Node* nodes = static_cast<Node*>(calloc(count, sizeof(Node)));
  for(size_t i = 0; i < count; i++)
    nodes[i].next = &nodes[i];

  start_mark();
  for(size_t i = 0; i < count; i++)
    pony_traceknown(ctx, &nodes[i], &node_type, PONY_TRACE_MUTABLE);
  end_mark();
  size_t capacity = ctx->visits.capacity;
  ASSERT_GE(capacity, count * 2);

  pony_gc_send(ctx, &b);
  pony_send_next(ctx, &b);
  EXPECT_EQ(capacity, ctx->visits.capacity);
  pony_send_done(ctx);
  EXPECT_EQ(capacity, ctx->visits.capacity);

  // A message trace through memory whose type has no trace function records no
  // visit either.
  Node* plain = static_cast<Node*>(calloc(1, sizeof(Node)));
  pony_gc_send(ctx, &b);
  pony_traceknown(ctx, plain, &plain_type, PONY_TRACE_MUTABLE);
  pony_send_done(ctx);
  EXPECT_EQ(capacity, ctx->visits.capacity);
  free(plain);

  pony_gc_recv(ctx);
  pony_recv_done(ctx);
  EXPECT_EQ(capacity, ctx->visits.capacity);

  // ponyint_gc_end_visits on the empty set releases the storage.
  ponyint_gc_end_visits(ctx);
  EXPECT_EQ(0u, ctx->visits.capacity);

  free(nodes);
}
