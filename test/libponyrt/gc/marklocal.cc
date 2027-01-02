#include <actor/actor.h>
#include <gc/frames.h>
#include <gc/map_format.h>
#include <gc/trace.h>
#include <gc/embedflags.h>
#include <gc/sections.h>
#include <mem/heap.h>
#include <mem/pagemap.h>
#include <sched/scheduler.h>
#include <threads.h>

#include <cerrno>
#include <cstdlib>
#include <functional>
#include <string>
#include <gtest/gtest.h>

#include "test_type.h"
#include "test_sections.h"
#ifdef PLATFORM_IS_LINUX
#  include <sys/resource.h>
#endif
#ifdef PLATFORM_IS_WINDOWS
#  include <windows.h>
#endif

namespace
{
struct Node
{
  pony_type_t* type;
  Node* child;
};

void trace_node(pony_ctx_t* ctx, void* p)
{
  Node* node = static_cast<Node*>(p);
  if(node->child != nullptr)
    pony_traceunknown(ctx, node->child, PONY_TRACE_MUTABLE);
}

void trace_frame(pony_ctx_t* ctx, void* p)
{
  errno = ERANGE;
#ifdef PLATFORM_IS_WINDOWS
  SetLastError(ERROR_INVALID_PARAMETER);
#endif
  pony_trace(ctx, p);
  pony_traceunknown(ctx, p, PONY_TRACE_MUTABLE);
}

size_t visit_count = 0;

void count_visit(pony_ctx_t* ctx, void* p)
{
  (void)ctx;
  (void)p;
  visit_count++;
}

const _pony_type_t counted_type =
  test_type(sizeof(Node), count_visit, nullptr, 0);
const _pony_type_t counted_routed_type =
  test_type(sizeof(Node), count_visit, nullptr, PONY_EMBED_ROUTED);
PONY_CONSTANT_SECTION const Node constant_node = {&counted_type, nullptr};
Node writable_node = {&counted_type, nullptr};
Node writable_routed_node = {&counted_routed_type, nullptr};

// A struct in memory from calloc, as Pony code gets one over FFI. The trace
// stops following next after a few calls, so a mark that never finished fails
// the test instead of hanging it.
struct CycleNode
{
  CycleNode* next;
};

const size_t max_cycle_traces = 8;
size_t cycle_traces = 0;

void trace_cycle_node(pony_ctx_t* ctx, void* p);

_pony_type_t cycle_type =
  test_type(sizeof(CycleNode), trace_cycle_node, nullptr, 0);

void trace_cycle_node(pony_ctx_t* ctx, void* p)
{
  cycle_traces++;
  CycleNode* node = static_cast<CycleNode*>(p);

  if(cycle_traces < max_cycle_traces)
    pony_traceknown(ctx, node->next, &cycle_type, PONY_TRACE_MUTABLE);
}

void trace_no_roots(pony_ctx_t*, void*)
{
}

// Runs f in the last of this many nested calls.
template<typename F>
PONY_NOINLINE bool in_calls(size_t calls, F f)
{
  // The write after the call keeps it from becoming a jump.
  volatile char frame[256];
  frame[0] = 0;
  bool result = (calls <= 1) ? f() : in_calls(calls - 1, f);
  frame[0] = 1;
  return result;
}

void dispatch_nothing(pony_ctx_t*, pony_actor_t*, pony_msg_t*)
{
}

// An actor type with an embedded field. It is not in the descriptor section.
_pony_type_t other_actor_type = test_type(
  (uint32_t)(sizeof(pony_actor_t) + 64), nullptr, dispatch_nothing,
  PONY_EMBED_ACTOR_LOOKUP);

class LocalGc : public testing::Test
{
protected:
  pony_ctx_t* ctx;
  pony_actor_t actor{};
  uint32_t first_epoch = 0;
  _pony_type_t actor_type{};
  _pony_type_t node_type{};
  gc_frame_t frames[1000];

  void SetUp() override
  {
    ponyint_register_thread();
    ctx = pony_ctx();
    ctx->current = &actor;
    actor.type = &actor_type;
    node_type.size = sizeof(Node);
    node_type.trace = trace_node;
    ponyint_heap_init(&actor.heap);
    // An actor's GC epoch is never zero.
    ponyint_gc_done(&actor.gc);
    first_epoch = actor.gc.mark;
  }

  // The epoch that follows one completed boundary collection.
  static uint32_t next_epoch(uint32_t mark)
  {
    gc_t gc{};
    gc.mark = mark;
    ponyint_gc_done(&gc);
    return gc.mark;
  }

  void TearDown() override
  {
    ponyint_gc_destroy(&actor.gc);
    ponyint_heap_destroy(&actor.heap);
    ponyint_unregister_thread();
  }

  // Runs the actor's messages, as a scheduler does. ponyint_actor_run requires
  // that no actor is current.
  void run_actor()
  {
    ctx->current = nullptr;
    ponyint_actor_run(ctx, &actor);
  }

  bool poll(pony_trace_fn trace = nullptr, void* frame = nullptr)
  {
    pony_ctx_t* marking = ponyint_gc_poll(ctx, nullptr, ponyint_gc_actor(ctx));
    if(marking == nullptr)
      return false;
    if(trace != nullptr)
      trace(marking, frame);
    return ponyint_gc_finish(marking);
  }

  // Polls with count frame records between the poll and a frame that the
  // collector can't trace. Returns true if that started a collection, which is
  // then refused.
  bool poll_refused(size_t count = 0)
  {
    auto* next = reinterpret_cast<gc_frame_t*>(
      reinterpret_cast<uintptr_t>(frames) | PONY_GC_RETURN_SLOT_TAG);
    for(size_t i = 0; i < count; i++)
    {
      frames[i].trace = trace_no_roots;
      frames[i].parent = next;
      next = &frames[i];
    }
    pony_ctx_t* marking = ponyint_gc_poll(ctx, next, ponyint_gc_actor(ctx));
    if(marking == nullptr)
      return false;
    EXPECT_FALSE(ponyint_gc_finish(marking));
    return true;
  }

  Node* node(size_t size = sizeof(Node))
  {
    Node* p = static_cast<Node*>(ponyint_heap_alloc(&actor, &actor.heap, size,
      TRACK_NO_FINALISERS));
    p->type = &node_type;
    p->child = nullptr;
    return p;
  }
};

TEST_F(LocalGc, ReclaimsGarbageAndTracesFrameThroughPromotedObject)
{
  Node* parent = node();
  parent->child = node();
  parent->child->child = parent;
  Node promoted{&node_type, parent};
  size_t live = actor.heap.used;
  Node* dead = node();
  size_t before = actor.heap.used;
  actor.heap.next_gc = before;
  ASSERT_FALSE(poll(trace_frame, &promoted));
  EXPECT_EQ(before, actor.heap.used);

  actor.heap.next_gc--;
  errno = EDOM;
#ifdef PLATFORM_IS_WINDOWS
  SetLastError(ERROR_INVALID_HANDLE);
#endif
  bool collected = poll(trace_frame, &promoted);
#ifdef PLATFORM_IS_WINDOWS
  DWORD saved_error = GetLastError();
#endif
  int saved_errno = errno;
#ifdef PLATFORM_IS_WINDOWS
  EXPECT_EQ(ERROR_INVALID_HANDLE, saved_error);
#endif
  ASSERT_TRUE(collected);
  EXPECT_EQ(EDOM, saved_errno);
  EXPECT_EQ(live, actor.heap.used);
  EXPECT_EQ(first_epoch, actor.gc.mark);
  EXPECT_TRUE(ctx->collected_locally);
  EXPECT_EQ(dead, node());
}

TEST_F(LocalGc, TracesReachableForeignMutableObjectsToOwnedChildren)
{
  pony_actor_t other{};
  ponyint_heap_init(&other.heap);
  Node* foreign = static_cast<Node*>(ponyint_heap_alloc(&other, &other.heap,
    sizeof(Node), TRACK_NO_FINALISERS));
  foreign->type = &node_type;
  foreign->child = nullptr;
  pony_gc_recv(ctx);
  pony_traceunknown(ctx, foreign, PONY_TRACE_MUTABLE);
  pony_recv_done(ctx);

  Node* parent = node();
  parent->child = foreign;
  foreign->child = node();
  size_t live = actor.heap.used;
  Node* dead = node();
  actor.heap.next_gc = 0;
  EXPECT_TRUE(poll(trace_frame, parent));
  EXPECT_EQ(live, actor.heap.used);
  EXPECT_EQ(dead, node());
  ponyint_heap_destroy(&other.heap);
}

// A collection walks all frames, so the actor allocates more before the next
// one if there are many.
TEST_F(LocalGc, CountsTheFramesThatItWalkedInTheNextThreshold)
{
  size_t thresholds[3];
  for(size_t i = 0; i < 3; i++)
  {
    gc_frame_t frames[1000] = {};
    size_t count = i * 500;
    for(size_t j = 0; j < count; j++)
    {
      frames[j].trace = trace_no_roots;
      frames[j].parent = (j + 1 < count) ? &frames[j + 1] : nullptr;
    }
    node();
    actor.heap.next_gc = 0;
    pony_ctx_t* marking = ponyint_gc_poll(ctx,
      (count > 0) ? &frames[0] : nullptr, ponyint_gc_actor(ctx));
    ASSERT_NE(nullptr, marking);
    ASSERT_TRUE(ponyint_gc_finish(marking));
    EXPECT_EQ(0u, actor.heap.used);
    thresholds[i] = actor.heap.next_gc;
  }
  EXPECT_LT(thresholds[0], thresholds[1]);
  EXPECT_EQ(thresholds[1] - thresholds[0], thresholds[2] - thresholds[1]);
}

// The check that a collecting copy makes before it recurses.
TEST_F(LocalGc, HasStackUntilTheLimit)
{
  uintptr_t limit = ctx->gc_stack_limit;
  // The limit leaves most of the stack for calls that don't collect.
  size_t left = ponyint_thread_stack_left();
  EXPECT_LT(0u, left);
#ifdef PLATFORM_IS_LINUX
  // This is the main thread. Its stack can grow up to RLIMIT_STACK.
  struct rlimit stack;
  ASSERT_EQ(0, getrlimit(RLIMIT_STACK, &stack));
  if(stack.rlim_cur != RLIM_INFINITY)
    EXPECT_LT(stack.rlim_cur / 2, left);
#endif
  uintptr_t here = (uintptr_t)PONY_FRAME_ADDRESS();
  EXPECT_LT(limit, here);
  EXPECT_LT(here - limit, left / 2);
  EXPECT_TRUE(ponyint_gc_has_stack(ctx));
  ctx->gc_stack_limit = here;
  EXPECT_FALSE(ponyint_gc_has_stack(ctx));
  ctx->gc_stack_limit = limit;
}

static size_t counted_traces = 0;

static void trace_counted(pony_ctx_t* ctx, void* p)
{
  counted_traces++;
  trace_node(ctx, p);
}

// The body of the behavior that the actor of the current test runs.
static std::function<void()> behavior;

// If the runtime kept a stack root's address after ponyint_gc_finish, a later
// collection would read whatever the slot holds then.
TEST_F(LocalGc, KeepsNoReferenceToAStackRootAfterItsCollection)
{
  _pony_type_t counted_type{};
  counted_type.size = sizeof(Node);
  counted_type.trace = trace_counted;
  counted_traces = 0;
  behavior = [&]
  {
    Node* child = node();
    size_t live = actor.heap.used;
    node();
    Node copy{&counted_type, child};
    actor.heap.next_gc = 0;
    pony_ctx_t* marking = ponyint_gc_poll(ctx, nullptr, ponyint_gc_actor(ctx));
    ASSERT_NE(nullptr, marking);
    pony_traceknown(marking, &copy, &counted_type, PONY_TRACE_MUTABLE);
    ASSERT_TRUE(ponyint_gc_finish(marking));
    EXPECT_EQ(1u, counted_traces);
    EXPECT_EQ(live, actor.heap.used);

    // The slot now holds another value, which refers to garbage.
    copy.child = node();
    actor.heap.next_gc = 0;
    ASSERT_TRUE(poll());
    EXPECT_EQ(1u, counted_traces);
    EXPECT_EQ(0u, actor.heap.used);
  };
  actor_type.dispatch = [](pony_ctx_t*, pony_actor_t*, pony_msg_t*) {
    behavior();
  };
  actor.batch_size = PONY_SCHED_BATCH;
  ponyint_messageq_init(&actor.q);
  pony_msg_t* msg = pony_alloc_msg(POOL_INDEX(sizeof(pony_msg_t)), 0);
  ponyint_actor_messageq_push(&actor.q, msg, msg);
  run_actor();
  // The local collections make the boundary after the behavior collect.
  EXPECT_EQ(next_epoch(first_epoch), actor.gc.mark);
  EXPECT_EQ(1u, counted_traces);

  // The actor's next behavior allocates, so the boundary after it collects
  // again.
  behavior = [&] { node(); };
  actor.heap.next_gc = 0;
  msg = pony_alloc_msg(POOL_INDEX(sizeof(pony_msg_t)), 0);
  ponyint_actor_messageq_push(&actor.q, msg, msg);
  run_actor();
  ponyint_messageq_destroy(&actor.q, false);
  EXPECT_EQ(next_epoch(next_epoch(first_epoch)), actor.gc.mark);
  EXPECT_EQ(1u, counted_traces);
  behavior = nullptr;
}

TEST_F(LocalGc, PollCollectsTheRunningActor)
{
  node();
  actor.heap.next_gc = 0;
  ASSERT_TRUE(poll());
  ASSERT_EQ(0u, actor.heap.used);
  actor.heap.next_gc = HEAP_MAX;

  pony_actor_t other{};
  _pony_type_t other_type{};
  other.type = &other_type;
  ponyint_heap_init(&other.heap);
  ponyint_gc_done(&other.gc);

  ctx->current = &other;
  Node* dead = static_cast<Node*>(ponyint_heap_alloc(&other, &other.heap,
    sizeof(Node), TRACK_NO_FINALISERS));
  dead->type = &node_type;
  dead->child = nullptr;
  node();
  size_t used = actor.heap.used;
  other.heap.next_gc = 0;
  pony_ctx_t* marking = ponyint_gc_poll(ctx, nullptr, ponyint_gc_actor(ctx));
  bool collected = marking != nullptr && ponyint_gc_finish(marking);
  ctx->current = &actor;
  EXPECT_TRUE(collected);
  EXPECT_EQ(0u, other.heap.used);
  EXPECT_EQ(used, actor.heap.used);
  ponyint_gc_destroy(&other.gc);
  ponyint_heap_destroy(&other.heap);
}

TEST_F(LocalGc, HeapChargesCrossTheStrictThresholdAndSweepResetsIt)
{
  for(bool large : {false, true})
  {
    actor.heap.next_gc = large ? HEAP_MAX : HEAP_MIN;
    ponyint_heap_used(&actor.heap, actor.heap.next_gc);
    EXPECT_FALSE(poll());
    node(large ? HEAP_MAX + 1 : HEAP_MIN);
    EXPECT_TRUE(poll());
    EXPECT_FALSE(poll());
    EXPECT_EQ(0u, actor.heap.used);
  }
}

TEST_F(LocalGc, MissingNativeFrameRefusesWithoutSweeping)
{
  actor_type.trace = [](pony_ctx_t*, void*) {
    ADD_FAILURE() << "Actor fields were traced after frame discovery failed";
  };
  Node* root = node();
  actor.heap.next_gc = 0;
  size_t used = actor.heap.used;
  auto* token = reinterpret_cast<gc_frame_t*>(
    reinterpret_cast<uintptr_t>(&actor) | 1);
  errno = EDOM;
#ifdef PLATFORM_IS_WINDOWS
  SetLastError(ERROR_INVALID_HANDLE);
#endif
  pony_ctx_t* mark = ponyint_gc_poll(ctx, token, ponyint_gc_actor(ctx));
  ASSERT_NE(nullptr, mark);
  trace_frame(mark, root);
  bool collected = ponyint_gc_finish(mark);
#ifdef PLATFORM_IS_WINDOWS
  DWORD saved_error = GetLastError();
#endif
  int saved_errno = errno;
#ifdef PLATFORM_IS_WINDOWS
  EXPECT_EQ(ERROR_INVALID_HANDLE, saved_error);
#endif
  EXPECT_EQ(EDOM, saved_errno);
  EXPECT_FALSE(collected);
  EXPECT_EQ(used, actor.heap.used);
  EXPECT_FALSE(ctx->collected_locally);
}

// A stack that took longer to walk makes the actor allocate more before the
// next collection, as it does after a collection that succeeds.
TEST_F(LocalGc, RefusedCollectionDelaysTheNextOneByWhatItWalked)
{
  const size_t step = 16;
  size_t waits[3];
  for(size_t i = 0; i < 3; i++)
  {
    size_t count = i * 500;
    actor.heap.used = 1 << 20;
    pony_triggergc(ctx);
    ASSERT_TRUE(poll_refused(count));
    while(!poll_refused(count))
    {
      ponyint_heap_used(&actor.heap, step);
      ASSERT_LT(actor.heap.used, size_t(1) << 22);
    }
    waits[i] = actor.heap.used - (1 << 20);
    EXPECT_EQ(0u, actor.heap.next_gc);
  }
  EXPECT_LT(waits[0], waits[1]);
  EXPECT_NEAR((double)(waits[1] - waits[0]), (double)(waits[2] - waits[1]),
    (double)step);
}

// About as many collections are refused while the heap grows from 64 KB to
// 128 KB as while it grows from 128 KB to 256 KB, although the second growth
// takes twice as many polls.
TEST_F(LocalGc, RefusedCollectionsDependOnHowManyTimesTheHeapDoubles)
{
  actor.heap.next_gc = 0;
  actor.heap.used = 1 << 16;
  size_t refused[2] = {0, 0};
  size_t polls = 0;
  for(size_t i = 0; i < 2; i++)
  {
    size_t end = actor.heap.used * 2;
    while(actor.heap.used < end)
    {
      refused[i] += poll_refused() ? 1 : 0;
      polls++;
      ponyint_heap_used(&actor.heap, 32);
    }
  }
  EXPECT_LT(0u, refused[1]);
  EXPECT_NEAR((double)refused[0], (double)refused[1], 1.0);
  EXPECT_LT(refused[0] + refused[1], polls / 100);
}

TEST_F(LocalGc, RefusedCollectionOfAHugeHeapDoesNotWrapTheLimit)
{
  actor.heap.next_gc = 0;
  actor.heap.used = SIZE_MAX - 512;
  ASSERT_TRUE(poll_refused(100));
  EXPECT_FALSE(poll_refused(100));
  pony_triggergc(ctx);
  EXPECT_TRUE(poll_refused(100));
}

// For example, a method that calls an untraceable one in a loop polls in that
// loop, and doesn't need the frame that the collector can't trace.
TEST_F(LocalGc, PollInAnOlderCallWaitsOnlyForTheWalk)
{
  const size_t start = 1 << 20;
  actor.heap.next_gc = 0;
  for(size_t used : {start / 2, start})
  {
    actor.heap.used = used;
    ASSERT_TRUE(in_calls(2, [&] { return poll_refused(10); }));
  }
  size_t polls = 0;
  while(!poll())
  {
    polls++;
    ponyint_heap_used(&actor.heap, 16);
    EXPECT_FALSE(in_calls(2, [&] { return poll_refused(10); }));
    ASSERT_LT(actor.heap.used, start + (start / 16));
  }
  EXPECT_LT(0u, polls);
  EXPECT_EQ(0u, actor.heap.used);
}

TEST_F(LocalGc, PollInTheSameCallOrAYoungerOneWaitsLonger)
{
  const size_t more = 1024;
  auto refused = [&] { return poll_refused(); };
  actor.heap.next_gc = 0;
  actor.heap.used = 1 << 20;
  ASSERT_TRUE(in_calls(2, refused));
  ponyint_heap_used(&actor.heap, more);
  EXPECT_FALSE(in_calls(2, refused));
  EXPECT_FALSE(in_calls(5, refused));

  // An older call is refused too. Then it waits as long as the others.
  EXPECT_TRUE(in_calls(1, refused));
  ponyint_heap_used(&actor.heap, more);
  for(size_t depth : {1, 2, 5})
    EXPECT_FALSE(in_calls(depth, refused));
}

// A loop calls a method that calls itself, and the collector can't trace any of
// those calls. Each one allocates and polls after the call that it made
// returns, so the youngest one polls first. Then the loop polls.
TEST_F(LocalGc, LoopCollectsThoughCallsAtEveryDepthAreRefused)
{
  const size_t calls = 10;
  const size_t size = 100;
  size_t refused = 0;
  for(size_t i = 0; i < 2000; i++)
  {
    for(size_t depth = calls; depth > 0; depth--)
    {
      ponyint_heap_used(&actor.heap, size);
      refused += in_calls(depth, [&] { return poll_refused(); }) ? 1 : 0;
    }
    poll();
    ASSERT_LT(actor.heap.used, actor.heap.next_gc + (20 * calls * size));
  }
  EXPECT_LT(calls, refused);
}

// A call that was refused returns. Then a loop in a younger call does what
// PollInAnOlderCallWaitsOnlyForTheWalk describes.
TEST_F(LocalGc, LoopCollectsAfterAnOlderCallWasRefusedAndReturned)
{
  const size_t size = 48;
  auto refused = [&] { return poll_refused(); };
  actor.heap.next_gc = 0;
  actor.heap.used = 1 << 14;
  ASSERT_TRUE(in_calls(2, refused));
  size_t collected = 0;
  for(size_t i = 0; i < 100; i++)
  {
    for(size_t j = 0; j < 1000; j++)
    {
      ponyint_heap_used(&actor.heap, size);
      in_calls(6, refused);
    }
    collected += in_calls(4, [&] { return poll(); }) ? 1 : 0;
  }
  EXPECT_LT(90u, collected);
}

TEST_F(LocalGc, CollectionEndsTheWaitOfAnEarlierRefusal)
{
  actor.heap.next_gc = 0;
  node();
  // This sets a limit far above the size of the heap after the next collection.
  // So the last poll collects only if that collection removed the limit.
  ASSERT_TRUE(poll_refused(1000));
  ASSERT_FALSE(poll());
  ponyint_heap_used(&actor.heap, 1 << 20);
  ASSERT_TRUE(poll());
  ASSERT_EQ(0u, actor.heap.used);

  actor.heap.next_gc = 0;
  node();
  EXPECT_TRUE(poll());
  EXPECT_EQ(0u, actor.heap.used);
}

TEST_F(LocalGc, TriggerCollectsAfterARefusal)
{
  actor.heap.next_gc = 0;
  node();
  ASSERT_TRUE(poll_refused(1));
  ASSERT_FALSE(poll());
  pony_triggergc(ctx);
  EXPECT_TRUE(poll());
  EXPECT_EQ(0u, actor.heap.used);
}

#if defined(PLATFORM_IS_LINUX) && defined(__x86_64__) && !defined(__ILP32__)
extern "C" bool gc_test_caller(pony_ctx_t*, unsigned);

uintptr_t expected_address;

extern "C" bool gc_test_poll(pony_ctx_t* ctx, gc_frame_t* token,
  uintptr_t address)
{
  expected_address = address;
  pony_ctx_t* marking = ponyint_gc_poll(ctx, token, ponyint_gc_actor(ctx));
  EXPECT_NE(nullptr, marking);
  return marking != nullptr && ponyint_gc_finish(marking);
}

uintptr_t observed_root;
uintptr_t observed_address;
uintptr_t observed_value;

extern "C" void gc_test_trace(pony_ctx_t*, void* record)
{
  auto* roots = static_cast<uintptr_t*>(record) + 2;
  observed_root = roots[0];
  observed_address = roots[1];
  observed_value = roots[2];
}

// Both return PCs describe the same activation. The callee preserves rbx
// but can overwrite rax.
asm(R"(
  .text
  .globl gc_test_caller
  .type gc_test_caller,@function
gc_test_caller:
  .cfi_startproc
  pushq %rbx
  .cfi_adjust_cfa_offset 8
  .cfi_offset %rbx,-16
  subq $16,%rsp
  .cfi_adjust_cfa_offset 16
  movq $49,8(%rsp)
  leaq 8(%rsp),%rdx
  movl $37,%ebx
  movl %esi,%eax
  leaq 25(%rsp),%rsi
  cmpl $2,%eax
  je 5f
  testl %eax,%eax
  je 1f
  call gc_test_poll
2:
  jmp 4f
1:
  call gc_test_poll
3:
  jmp 4f
5:
  call gc_test_poll
6:
4:
  addq $16,%rsp
  .cfi_adjust_cfa_offset -16
  popq %rbx
  .cfi_adjust_cfa_offset -8
  .cfi_restore %rbx
  ret
  .cfi_endproc
  .size gc_test_caller,.-gc_test_caller

  .pushsection pony_gc_sites,"a",@progbits
  .balign 8
  .macro gc_site pc,reg,offset
    .quad gc_test_caller-.
    .quad gc_test_trace-.
    .long \pc-gc_test_caller,4
    .byte 4,8
    .short 0
    .long 0
    .byte 1,8
    .short \reg
    .long 0
    .byte 2,8
    .short 7
    .long 8
    .byte 3,8
    .short 7
    .long \offset
  .endm
  gc_site 2b,3,8
  gc_site 3b,0,8
  gc_site 6b,3,20
  .purgem gc_site
  .popsection
)");

TEST_F(LocalGc, IndexedUnwindRefusesThenCollectsThroughSupportedSite)
{
  Node* dead = node();
  actor.heap.next_gc = 0;
  size_t used = actor.heap.used;
  // Without maps, the collector doesn't unwind.
  ASSERT_TRUE(poll_refused());
  size_t without_unwinding = ctx->gc_retry_above;
  struct Maps
  {
    Maps() { ponyint_gc_maps_init(); }
    ~Maps() { ponyint_gc_maps_destroy(); }
  } maps;
  observed_root = 0;
  for(unsigned invalid : {0u, 2u})
  {
    SCOPED_TRACE(invalid);
    // After a refusal, a poll starts a collection only if the actor allocated
    // more or requested one.
    pony_triggergc(ctx);
    EXPECT_FALSE(gc_test_caller(ctx, invalid));
    // The limit includes the cost of the frames that the walk unwound.
    EXPECT_GT(ctx->gc_retry_above, without_unwinding);
    EXPECT_EQ(0u, observed_root);
    EXPECT_EQ(used, actor.heap.used);
    EXPECT_EQ(0u, actor.heap.next_gc);
    EXPECT_FALSE(ctx->collected_locally);
  }

  pony_triggergc(ctx);
  ASSERT_TRUE(gc_test_caller(ctx, 1));
  EXPECT_EQ(37u, observed_root);
  EXPECT_EQ(expected_address, observed_address);
  EXPECT_EQ(49u, observed_value);
  EXPECT_EQ(0u, actor.heap.used);
  EXPECT_EQ(dead, node());
}
#endif

// A mark inside a behaviour doesn't trace an object in the constant section,
// and does trace a writable object outside every heap.
TEST_F(LocalGc, ConstantsAreNotTraced)
{
  SKIP_WITHOUT_SECTIONS();
  ponyint_section_bounds_init();
  ASSERT_TRUE(ponyint_in_const_section(&constant_node));
  ASSERT_FALSE(ponyint_in_const_section(&writable_node));
  node();
  visit_count = 0;

  actor.heap.next_gc = 0;
  pony_ctx_t* marking = ponyint_gc_poll(ctx, nullptr, ponyint_gc_actor(ctx));
  ASSERT_NE(nullptr, marking);
  pony_traceknown(marking, const_cast<Node*>(&constant_node), &counted_type,
    PONY_TRACE_MUTABLE);
  pony_traceknown(marking, &writable_node, &counted_type, PONY_TRACE_MUTABLE);
  ASSERT_TRUE(ponyint_gc_finish(marking));
  EXPECT_EQ(1u, visit_count);
}

// A mark inside a behaviour takes routed traces too: a writable routed object
// outside every heap is traced.
TEST_F(LocalGc, RoutedObjectOutsideHeapsIsTraced)
{
  node();
  visit_count = 0;

  actor.heap.next_gc = 0;
  pony_ctx_t* marking = ponyint_gc_poll(ctx, nullptr, ponyint_gc_actor(ctx));
  ASSERT_NE(nullptr, marking);
  pony_traceknown_routed(marking, &writable_routed_node, &counted_routed_type,
    PONY_TRACE_MUTABLE);
  ASSERT_TRUE(ponyint_gc_finish(marking));
  EXPECT_EQ(1u, visit_count);
}

// A mark inside a behaviour traces each node of a cycle through memory no
// actor owns once.
TEST_F(LocalGc, UnownedCycleIsTracedOnce)
{
  CycleNode* first = static_cast<CycleNode*>(calloc(1, sizeof(CycleNode)));
  CycleNode* second = static_cast<CycleNode*>(calloc(1, sizeof(CycleNode)));
  first->next = second;
  second->next = first;
  cycle_traces = 0;

  // A mark runs only when the actor's heap holds something.
  node();
  actor.heap.next_gc = 0;
  pony_ctx_t* marking = ponyint_gc_poll(ctx, nullptr, ponyint_gc_actor(ctx));
  ASSERT_NE(nullptr, marking);
  pony_traceknown(marking, first, &cycle_type, PONY_TRACE_MUTABLE);
  ASSERT_TRUE(ponyint_gc_finish(marking));
  EXPECT_EQ(2u, cycle_traces);

  free(first);
  free(second);
}

TEST_F(LocalGc, ShallowAndReadableNeighboursHaveIndependentChildren)
{
  Node* opaque = node();
  Node* readable = node();
  Node* promoted = node();
  readable->child = node();
  promoted->child = node();
  size_t live = actor.heap.used;
  opaque->child = node();
  for(unsigned i = 6; i < 32; i++)
    node();
  pony_actor_t* owner;
  ASSERT_EQ(ponyint_pagemap_get(opaque, &owner),
    ponyint_pagemap_get(opaque->child, &owner));

  actor.heap.next_gc = 0;
  pony_ctx_t* marking = ponyint_gc_poll(ctx, nullptr, ponyint_gc_actor(ctx));
  ASSERT_NE(nullptr, marking);
  pony_trace(marking, opaque);
  pony_traceunknown(marking, readable, PONY_TRACE_MUTABLE);
  pony_trace(marking, promoted);
  pony_traceunknown(marking, promoted, PONY_TRACE_MUTABLE);
  pony_trace(marking, readable);
  ASSERT_TRUE(ponyint_gc_finish(marking));
  EXPECT_EQ(live, actor.heap.used);
  EXPECT_EQ(opaque->child, node());
}

struct Views
{
  pony_type_t* type;
  Node* children[3];
};

template<unsigned Index>
void trace_view(pony_ctx_t* ctx, void* p)
{
  pony_traceunknown(ctx, static_cast<Views*>(p)->children[Index],
    PONY_TRACE_MUTABLE);
}

TEST_F(LocalGc, AlternateDescriptorsAtOneAddressKeepTheirOwnChildren)
{
  _pony_type_t types[3]{};
  types[0].trace = trace_view<0>;
  types[1].trace = trace_view<1>;
  types[2].trace = trace_view<2>;
  for(auto& type : types)
    type.size = sizeof(Views);
  auto* root = static_cast<Views*>(ponyint_heap_alloc(&actor, &actor.heap,
    sizeof(Views), TRACK_NO_FINALISERS));
  root->type = &types[0];
  for(Node*& child : root->children)
    child = node();
  size_t live = actor.heap.used;
  Node* dead = node();
  for(bool reverse : {false, true})
  {
    actor.heap.next_gc = 0;
    pony_ctx_t* marking = ponyint_gc_poll(ctx, nullptr, ponyint_gc_actor(ctx));
    ASSERT_NE(nullptr, marking);
    for(unsigned i = 0; i < 3; i++)
      pony_traceknown(marking, root, &types[reverse ? 2 - i : i],
        PONY_TRACE_MUTABLE);
    ASSERT_TRUE(ponyint_gc_finish(marking));
    EXPECT_EQ(live, actor.heap.used);
    EXPECT_EQ(dead, node());
  }
}

size_t finalised;

void final_node(void*)
{
  finalised++;
}

TEST_F(LocalGc, CancelledFinalisersDoNotRunOrDelayCollection)
{
  finalised = 0;
  node_type.final = final_node;
  Node* small = static_cast<Node*>(ponyint_heap_alloc(&actor, &actor.heap,
    sizeof(Node), TRACK_ALL_FINALISERS));
  Node* large = static_cast<Node*>(ponyint_heap_alloc(&actor, &actor.heap,
    HEAP_MAX * 2, TRACK_ALL_FINALISERS));
  Node* kept = static_cast<Node*>(ponyint_heap_alloc(&actor, &actor.heap,
    sizeof(Node), TRACK_ALL_FINALISERS));
  small->type = large->type = kept->type = &node_type;
  small->child = large->child = kept->child = nullptr;
  ponyint_gc_final_ready(ctx, kept);
  ponyint_gc_final_cancel(ctx, small);
  ponyint_gc_final_cancel(ctx, large);
  // A pointer into an object leaves its finaliser in place.
  ponyint_gc_final_cancel(ctx, &kept->child);

  // Every remaining finaliser is ready, so the poll collects the cancelled
  // objects without running their finalisers.
  actor.heap.next_gc = 0;
  size_t before = actor.heap.used;
  ASSERT_TRUE(poll());
  EXPECT_EQ(GC_WAIT_NONE, actor.gc_wait_finaliser);
  EXPECT_LE(actor.heap.used, before - sizeof(Node) - HEAP_MAX * 2);
  EXPECT_EQ(0u, finalised);

  ponyint_heap_final(&actor.heap);
  EXPECT_EQ(1u, finalised);
}

class FinaliserGcRequest : public LocalGc
{
protected:
  void SetUp() override
  {
    LocalGc::SetUp();
    finalised = 0;
    node_type.final = [](void* p) {
      final_node(p);
      pony_triggergc(pony_ctx());
    };
    Node* dead = static_cast<Node*>(ponyint_heap_alloc(&actor, &actor.heap,
      sizeof(Node), TRACK_ALL_FINALISERS));
    dead->type = &node_type;
    dead->child = nullptr;
    ponyint_gc_final_ready(ctx, dead);
    actor.gc.rc = 1;
    actor.batch_size = PONY_SCHED_BATCH;
    actor.internal_flags = ACTOR_FLAG_CD_CONTACTED;
    ponyint_messageq_init(&actor.q);
  }

  void TearDown() override
  {
    ponyint_messageq_destroy(&actor.q, false);
    LocalGc::TearDown();
  }

  void run_and_check_request()
  {
    run_actor();
    ASSERT_EQ(1u, finalised);
    ASSERT_EQ(next_epoch(first_epoch), actor.gc.mark);
    ASSERT_EQ(0u, actor.heap.used);
    EXPECT_FALSE(poll());
    node();
    EXPECT_TRUE(poll());
  }
};

TEST_F(FinaliserGcRequest, DuringMessageBoundarySweep)
{
  actor_type.dispatch = [](pony_ctx_t*, pony_actor_t*, pony_msg_t*) {};
  pony_msg_t* msg = pony_alloc_msg(POOL_INDEX(sizeof(pony_msg_t)), 0);
  ponyint_actor_messageq_push(&actor.q, msg, msg);
  actor.heap.next_gc = actor.heap.used - 1;
  run_and_check_request();
}

TEST_F(FinaliserGcRequest, DuringBlockedSweep)
{
  run_and_check_request();
}

TEST_F(LocalGc, TriggerCollectsAtNextEligiblePoll)
{
  node();
  ASSERT_FALSE(poll());
  pony_triggergc(ctx);
  ASSERT_TRUE(poll());
  EXPECT_EQ(0u, actor.heap.used);
  node();
  EXPECT_FALSE(poll());
}

bool sweep_after_reference_deletions(pony_actor_t* actor)
{
  ponyint_heap_startgc(&actor->heap
#ifdef USE_RUNTIMESTATS
    , actor
#endif
    );
  return ponyint_heap_endgc(&actor->heap, UINT64_MAX
#ifdef USE_RUNTIMESTATS
    , actor
#endif
    );
}

TEST_F(LocalGc, ReferenceDeletionCanHoldAZeroThreshold)
{
  actor.heap.next_gc = 0;
  EXPECT_TRUE(sweep_after_reference_deletions(&actor));
  EXPECT_EQ(0u, actor.heap.next_gc);
}

TEST_F(FinaliserGcRequest, NewRequestTakesPriorityOverThresholdHold)
{
  actor.heap.next_gc = 1;
  EXPECT_FALSE(sweep_after_reference_deletions(&actor));
  EXPECT_EQ(1u, finalised);
  EXPECT_EQ(0u, actor.heap.next_gc);
}

TEST_F(LocalGc, RecycledFinaliserAllocationsDoNotCountAsForeignMemory)
{
  finalised = 0;
  node_type.trace = nullptr;
  node_type.final = [](void* p) {
    if(++finalised > 1)
      return;
    pony_ctx_t* ctx = pony_ctx();
    for(size_t i = 0; i < (POOL_ALIGN / HEAP_MIN) + 1; i++)
      pony_alloc(ctx, HEAP_MIN);
    pony_alloc(ctx, HEAP_MAX * 2);
    Node* pending = static_cast<Node*>(ponyint_heap_alloc(ctx->current,
      &ctx->current->heap, HEAP_MIN * 2, TRACK_ALL_FINALISERS));
    pending->type = static_cast<Node*>(p)->type;
    ponyint_gc_final_ready(ctx, pending);
  };
  volatile Node* first = static_cast<Node*>(ponyint_heap_alloc(&actor,
    &actor.heap, sizeof(Node), TRACK_ALL_FINALISERS));
  first->type = &node_type;
#ifdef USE_RUNTIMESTATS
  size_t expected_used = actor.actorstats.heap_mem_used + HEAP_MIN;
  size_t expected_allocated = actor.actorstats.heap_mem_allocated;
#endif
  sweep_after_reference_deletions(&actor);
  EXPECT_EQ(1u, finalised);
  EXPECT_EQ(HEAP_MIN * 2u, actor.heap.used);
#ifdef USE_RUNTIMESTATS
  EXPECT_EQ(1u, actor.actorstats.heap_num_allocated);
  EXPECT_EQ(expected_used, actor.actorstats.heap_mem_used);
  EXPECT_EQ(expected_allocated, actor.actorstats.heap_mem_allocated);
  size_t previous_frees = actor.actorstats.heap_free_counter;
#endif

  pony_actor_t peer{};
  ponyint_gc_createactor(&actor, &peer);
  node();
  pony_triggergc(ctx);
  ASSERT_TRUE(poll());
  EXPECT_EQ(GC_ACTOR_HEAP_EQUIV + HEAP_MIN * 2u, actor.heap.used);
#ifdef USE_RUNTIMESTATS
  EXPECT_EQ(previous_frees + 1, actor.actorstats.heap_free_counter);
#endif
  ponyint_heap_final(&actor.heap);
  EXPECT_EQ(2u, finalised);
}

TEST_F(LocalGc, RetainsConstructedFinalisableObjectsAndTheirChildren)
{
  finalised = 0;
  node_type.final = final_node;
  Node* small = static_cast<Node*>(ponyint_heap_alloc(&actor, &actor.heap,
    sizeof(Node), TRACK_ALL_FINALISERS));
  Node* large = static_cast<Node*>(ponyint_heap_alloc(&actor, &actor.heap,
    HEAP_MAX * 2, TRACK_ALL_FINALISERS));
  small->type = large->type = &node_type;
  small->child = node();
  large->child = node();
  size_t live = actor.heap.used;
  Node* dead = node();
  ponyint_gc_final_ready(ctx, small);
  actor.heap.next_gc = 0;
  size_t before = actor.heap.used;
  EXPECT_FALSE(poll());
  EXPECT_EQ(before, actor.heap.used);
  EXPECT_EQ(GC_WAIT_FOR_BOUNDARY, actor.gc_wait_finaliser);
  // Reporting the large object's constructor leaves the wait in place. An
  // explicit request clears it.
  ponyint_gc_final_ready(ctx, large);
  EXPECT_EQ(GC_WAIT_FOR_BOUNDARY, actor.gc_wait_finaliser);
  pony_triggergc(ctx);
  for(size_t i = 0; i < 2; i++)
  {
    actor.heap.next_gc = 0;
    ASSERT_TRUE(poll());
    EXPECT_EQ(0u, finalised);
    EXPECT_EQ(live, actor.heap.used);
    EXPECT_EQ(dead, node());
  }
  ponyint_heap_final(&actor.heap);
  EXPECT_EQ(2u, finalised);
}

// The sweep records traceability separately for small and large chunks.
class FinaliserBoundary : public LocalGc,
  public testing::WithParamInterface<size_t>
{
protected:
  // The finaliser of an object of this type doesn't need what the object refers
  // to.
  _pony_type_t flagged{};

  void SetUp() override
  {
    LocalGc::SetUp();
    flagged = test_type((uint32_t)GetParam(), trace_node, nullptr,
      PONY_FINAL_NEEDS_NO_REFS);
    flagged.final = final_node;
  }

  // Sends an object to another actor. While that actor has it, a collection
  // doesn't read the fields of an object that only its finaliser needs.
  void share_an_object()
  {
    pony_actor_t peer{};
    Node* shared = node();
    pony_gc_send(ctx, &peer);
    pony_trace(ctx, shared);
    pony_send_done(ctx);
  }

  Node* finalisable()
  {
    finalised = 0;
    node_type.final = final_node;
    Node* resource = static_cast<Node*>(ponyint_heap_alloc(&actor,
      &actor.heap, GetParam(), TRACK_ALL_FINALISERS));
    resource->type = &node_type;
    resource->child = node();
    return resource;
  }

  chunk_t* chunk_of(void* p)
  {
    return ponyint_pagemap_get_chunk(p);
  }

  // This actor sent the object to another actor, and sending it counted its
  // child too, so a boundary keeps both without tracing either.
  void mark_held_elsewhere(Node* resource)
  {
    ponyint_heap_mark_shallow(chunk_of(resource), resource);
    ponyint_heap_mark_shallow(chunk_of(resource->child), resource->child);
  }
};

INSTANTIATE_TEST_SUITE_P(Sizes, FinaliserBoundary,
  testing::Values(sizeof(Node), size_t(HEAP_MAX * 2)));

TEST_P(FinaliserBoundary, MarkKeepsOnlyReadableFinalisersEligible)
{
  Node* resource = finalisable();
  ponyint_gc_final_ready(ctx, resource);
  for(bool readable : {true, false, true})
  {
    // Clear the wait as a boundary collection does.
    actor.gc_wait_finaliser = GC_WAIT_NONE;
    ponyint_heap_startgc(&actor.heap
#ifdef USE_RUNTIMESTATS
      , &actor
#endif
      );
    if(readable)
    {
      ponyint_heap_mark_plain(chunk_of(resource), resource);
      ponyint_heap_mark_plain(chunk_of(resource->child), resource->child);
    } else {
      mark_held_elsewhere(resource);
    }
    ponyint_heap_endgc(&actor.heap, 0
#ifdef USE_RUNTIMESTATS
      , &actor
#endif
      );
    actor.heap.next_gc = 0;
    EXPECT_EQ(readable, poll());
    EXPECT_EQ(readable ? GC_WAIT_NONE : GC_WAIT_FOR_BOUNDARY,
      actor.gc_wait_finaliser);
    EXPECT_EQ(0u, finalised);
  }
}

TEST_P(FinaliserBoundary, DeepMarkMakesAnUnreportedFinaliserEligible)
{
  // Native code can allocate a finalisable object without reporting a
  // constructor's completion.
  Node* resource = finalisable();
  ponyint_heap_startgc(&actor.heap
#ifdef USE_RUNTIMESTATS
    , &actor
#endif
    );
  ponyint_heap_mark_plain(chunk_of(resource), resource);
  ponyint_heap_mark_plain(chunk_of(resource->child), resource->child);
  ponyint_heap_endgc(&actor.heap, 0
#ifdef USE_RUNTIMESTATS
    , &actor
#endif
    );
  actor.heap.next_gc = 0;
  EXPECT_TRUE(poll());
  EXPECT_EQ(GC_WAIT_NONE, actor.gc_wait_finaliser);
  EXPECT_EQ(0u, finalised);
}

TEST_P(FinaliserBoundary, UntraceableFinaliserWithNothingToTraceIsKept)
{
  // A type with no trace function has no fields to trace, so keeping its
  // object doesn't need them to be defined.
  static _pony_type_t plain{};
  plain.size = GetParam();
  plain.final = final_node;
  finalised = 0;
  void* resource = ponyint_heap_alloc(&actor, &actor.heap, GetParam(),
    TRACK_ALL_FINALISERS);
  *static_cast<pony_type_t**>(resource) = &plain;
  ponyint_gc_final_ready(ctx, resource);
  ponyint_heap_startgc(&actor.heap
#ifdef USE_RUNTIMESTATS
    , &actor
#endif
    );
  ponyint_heap_mark_shallow(chunk_of(resource), resource);
  ponyint_heap_endgc(&actor.heap, 0
#ifdef USE_RUNTIMESTATS
    , &actor
#endif
    );
  for(int i = 0; i < 2; i++)
  {
    SCOPED_TRACE(i);
    actor.heap.next_gc = 0;
    EXPECT_TRUE(poll());
    EXPECT_EQ(GC_WAIT_NONE, actor.gc_wait_finaliser);
  }
  EXPECT_EQ(0u, finalised);
  // Keeping it didn't claim a readable reference, so it stays untraceable.
  bool traceable = true;
  ponyint_heap_visit_finalisers(&actor.heap,
    [](void* arg, void*, bool t) { *static_cast<bool*>(arg) = t; return true; },
    &traceable, nullptr);
  EXPECT_FALSE(traceable);
  EXPECT_NE(resource, ponyint_heap_alloc(&actor, &actor.heap, GetParam(),
    TRACK_NO_FINALISERS));
}

TEST_P(FinaliserBoundary, FinaliserThatNeedsNoRefsIsKeptWithoutItsFields)
{
  flagged.trace = [](pony_ctx_t*, void*) {
    ADD_FAILURE() << "traced the fields of an object that only its finaliser "
      "needs";
  };
  share_an_object();

  for(bool constructed : {true, false})
  {
    SCOPED_TRACE(constructed);
    // Free what the round before this one left.
    actor.heap.next_gc = 0;
    ASSERT_TRUE(poll());
    Node* resource = finalisable();
    resource->type = &flagged;
    Node* child = resource->child;
    if(constructed)
      ponyint_gc_final_ready(ctx, resource);
    size_t used = actor.heap.used;

    // The second collection finds the field pointing at freed memory.
    for(int i = 0; i < 2; i++)
    {
      SCOPED_TRACE(i);
      actor.heap.next_gc = 0;
      EXPECT_TRUE(poll());
      EXPECT_EQ(GC_WAIT_NONE, actor.gc_wait_finaliser);
      EXPECT_EQ(used - HEAP_MIN, actor.heap.used);
      EXPECT_EQ(0u, finalised);
    }

    EXPECT_EQ(child, node());
    ponyint_heap_final(&actor.heap);
    EXPECT_EQ(1u, finalised);
  }
}

TEST_P(FinaliserBoundary, FinaliserThatNeedsNoRefsDoesNotHideAReadableRoot)
{
  Node* resource = finalisable();
  resource->type = &flagged;
  ponyint_gc_final_ready(ctx, resource);
  size_t used = actor.heap.used;
  actor.heap.next_gc = 0;
  EXPECT_TRUE(poll(trace_frame, resource));
  EXPECT_EQ(used, actor.heap.used);
  EXPECT_EQ(0u, finalised);
}

TEST_P(FinaliserBoundary, FinaliserThatNeedsRefsKeepsThem)
{
  // The finaliser of `holder` needs what `holder` refers to. That is
  // `resource`, whose own finaliser doesn't need what `resource` refers to. A
  // collection can visit either one first, so this tries both orders.
  for(bool flagged_first : {true, false})
  {
    SCOPED_TRACE(flagged_first);
    Node* first = finalisable();
    Node* second = finalisable();
    Node* resource = flagged_first ? first : second;
    Node* holder = flagged_first ? second : first;
    resource->type = &flagged;
    holder->child = resource;
    ponyint_gc_final_ready(ctx, first);
    ponyint_gc_final_ready(ctx, second);
    size_t used = actor.heap.used;
    actor.heap.next_gc = 0;
    EXPECT_TRUE(poll());
    EXPECT_EQ(0u, finalised);
    // Only the first child of `holder` is garbage.
    EXPECT_EQ(used - HEAP_MIN, actor.heap.used);
    ponyint_heap_final(&actor.heap);
    EXPECT_EQ(2u, finalised);
    actor.heap.next_gc = 0;
    ASSERT_TRUE(poll());
    ASSERT_EQ(0u, actor.heap.used);
  }
}

TEST_P(FinaliserBoundary, SharedObjectThatOnlyAnotherActorReadsKeepsItsFields)
{
  // The finaliser doesn't need the fields, but the other actor can read them.
  pony_actor_t peer{};
  for(int mutability : {PONY_TRACE_MUTABLE, PONY_TRACE_IMMUTABLE})
  {
    SCOPED_TRACE(mutability);
    // A message doesn't trace the fields of an immutable object that can't
    // refer to an actor.
    flagged.might_reference_actor = mutability == PONY_TRACE_MUTABLE;
    Node* resource = finalisable();
    resource->type = &flagged;
    ponyint_gc_final_ready(ctx, resource);
    pony_gc_send(ctx, &peer);
    pony_traceunknown(ctx, resource, mutability);
    pony_send_done(ctx);
    size_t used = actor.heap.used;
    actor.heap.next_gc = 0;
    EXPECT_TRUE(poll());
    EXPECT_EQ(used, actor.heap.used);
    EXPECT_EQ(0u, finalised);
  }
}

TEST_P(FinaliserBoundary, FinaliserWithNothingToTraceIsKeptWhileSharing)
{
  flagged.trace = NULL;
  flagged.embed_flags = 0;
  Node* resource = finalisable();
  resource->type = &flagged;
  ponyint_gc_final_ready(ctx, resource);
  share_an_object();
  size_t used = actor.heap.used;
  actor.heap.next_gc = 0;
  EXPECT_TRUE(poll());
  // The type has no trace function, so the collection doesn't find the child.
  EXPECT_EQ(used - HEAP_MIN, actor.heap.used);
  EXPECT_EQ(0u, finalised);
}

TEST_P(FinaliserBoundary, OneFinaliserThatNeedsRefsStillWaits)
{
  share_an_object();
  Node* resource = finalisable();
  resource->type = &flagged;
  ponyint_gc_final_ready(ctx, resource);
  Node* other = finalisable();
  ponyint_gc_final_ready(ctx, other);
  actor.heap.next_gc = 0;
  EXPECT_FALSE(poll());
  EXPECT_EQ(GC_WAIT_FOR_BOUNDARY, actor.gc_wait_finaliser);
  EXPECT_EQ(0u, finalised);
}

TEST_P(FinaliserBoundary, InteriorMarkLeavesAFinaliserUntraceable)
{
  // An interior pointer, such as one to an embedded field, doesn't show
  // that the object's other fields are defined.
  Node* resource = finalisable();
  ponyint_gc_final_ready(ctx, resource);
  ponyint_heap_startgc(&actor.heap
#ifdef USE_RUNTIMESTATS
    , &actor
#endif
    );
  ponyint_heap_mark_plain(chunk_of(resource), &resource->child);
  ponyint_heap_mark_shallow(chunk_of(resource->child), resource->child);
  ponyint_heap_endgc(&actor.heap, 0
#ifdef USE_RUNTIMESTATS
    , &actor
#endif
    );
  actor.heap.next_gc = 0;
  EXPECT_FALSE(poll());
  EXPECT_EQ(GC_WAIT_FOR_BOUNDARY, actor.gc_wait_finaliser);
  EXPECT_EQ(0u, finalised);
}

TEST_P(FinaliserBoundary, ReadableRootMakesAnUntraceableFinaliserEligible)
{
  // An object sent away as iso and received back, for example, is reached
  // only shallowly at the boundary but readably while the behavior runs.
  Node* resource = finalisable();
  ponyint_gc_final_ready(ctx, resource);
  ponyint_heap_startgc(&actor.heap
#ifdef USE_RUNTIMESTATS
    , &actor
#endif
    );
  mark_held_elsewhere(resource);
  ponyint_heap_endgc(&actor.heap, 0
#ifdef USE_RUNTIMESTATS
    , &actor
#endif
    );
  auto readable_root = [](pony_ctx_t* marking, void* p) {
    pony_traceknown(marking, p, *(pony_type_t**)p, PONY_TRACE_MUTABLE);
  };
  Node* child = resource->child;
  actor.heap.next_gc = 0;
  EXPECT_TRUE(poll(readable_root, resource));
  EXPECT_EQ(GC_WAIT_NONE, actor.gc_wait_finaliser);
  EXPECT_NE(child, node());
  actor.heap.next_gc = 0;
  EXPECT_TRUE(poll());
  EXPECT_EQ(0u, finalised);
  EXPECT_NE(child, node());
}

TEST_P(FinaliserBoundary, OtherRootsLeaveAnUntraceableFinaliserWaiting)
{
  // A tag, a reference to an embedded field, or a view under another
  // descriptor doesn't show that the object's fields are defined.
  pony_trace_fn roots[] = {
    [](pony_ctx_t* marking, void* p) { pony_trace(marking, p); },
    [](pony_ctx_t* marking, void* p) {
      static _pony_type_t field{};
      field.size = sizeof(void*);
      Node* node = static_cast<Node*>(p);
      pony_traceknown(marking, &node->child, &field, PONY_TRACE_MUTABLE);
    },
    [](pony_ctx_t* marking, void* p) {
      static _pony_type_t other{};
      other.size = sizeof(Node);
      pony_traceknown(marking, p, &other, PONY_TRACE_MUTABLE);
    },
  };
  Node* resource = finalisable();
  ponyint_gc_final_ready(ctx, resource);
  ponyint_heap_startgc(&actor.heap
#ifdef USE_RUNTIMESTATS
    , &actor
#endif
    );
  mark_held_elsewhere(resource);
  ponyint_heap_endgc(&actor.heap, 0
#ifdef USE_RUNTIMESTATS
    , &actor
#endif
    );
  for(size_t i = 0; i < sizeof(roots) / sizeof(roots[0]); i++)
  {
    SCOPED_TRACE(i);
    pony_trace_fn root = roots[i];
    actor.gc_wait_finaliser = GC_WAIT_NONE;
    actor.heap.next_gc = 0;
    EXPECT_FALSE(poll(root, resource));
    EXPECT_EQ(GC_WAIT_FOR_BOUNDARY, actor.gc_wait_finaliser);
  }
  EXPECT_EQ(0u, finalised);
}

TEST_P(FinaliserBoundary, UnrelatedConstructorDoesNotClearFinaliserWait)
{
  Node* resource = finalisable();
  ponyint_gc_final_ready(ctx, resource);
  ponyint_heap_startgc(&actor.heap
#ifdef USE_RUNTIMESTATS
    , &actor
#endif
    );
  mark_held_elsewhere(resource);
  ponyint_heap_endgc(&actor.heap, 0
#ifdef USE_RUNTIMESTATS
    , &actor
#endif
    );
  actor.heap.next_gc = 0;
  for(bool requested : {false, true})
  {
    if(requested)
    {
      pony_triggergc(ctx);
      EXPECT_EQ(GC_WAIT_NONE, actor.gc_wait_finaliser);
    } else {
      // Clear the wait as a boundary collection does.
      actor.gc_wait_finaliser = GC_WAIT_NONE;
    }
    EXPECT_FALSE(poll());
    EXPECT_EQ(GC_WAIT_FOR_BOUNDARY, actor.gc_wait_finaliser);

    Node* unrelated = static_cast<Node*>(ponyint_heap_alloc(&actor,
      &actor.heap, sizeof(Node), TRACK_ALL_FINALISERS));
    unrelated->type = &node_type;
    unrelated->child = nullptr;
    ponyint_gc_final_ready(ctx, unrelated);
    pony_ctx_t* marking = ponyint_gc_poll(ctx, nullptr, ponyint_gc_actor(ctx));
    EXPECT_EQ(nullptr, marking);
    if(marking != nullptr)
      EXPECT_FALSE(ponyint_gc_finish(marking));
  }
  EXPECT_EQ(0u, finalised);
}

TEST_F(LocalGc, SharedFinaliserWithFieldsRequiresAReadableRoot)
{
  pony_actor_t peer{};
  finalised = 0;
  node_type.final = final_node;
  Node* resource = static_cast<Node*>(ponyint_heap_alloc(&actor, &actor.heap,
    sizeof(Node), TRACK_ALL_FINALISERS));
  resource->type = &node_type;
  resource->child = node();
  ponyint_gc_final_ready(ctx, resource);
  pony_gc_send(ctx, &peer);
  pony_trace(ctx, resource);
  pony_send_done(ctx);

  size_t live = actor.heap.used;
  Node* dead = node();
  size_t before = actor.heap.used;
  actor.heap.next_gc = 0;
  node_type.trace = [](pony_ctx_t*, void*) {
    ADD_FAILURE() << "The owner traced a finaliser with only an opaque root";
  };
  EXPECT_FALSE(poll());
  EXPECT_EQ(before, actor.heap.used);
  EXPECT_EQ(0u, finalised);

  node_type.trace = trace_node;
  Node* unrelated = static_cast<Node*>(ponyint_heap_alloc(&actor, &actor.heap,
    sizeof(Node), TRACK_ALL_FINALISERS));
  unrelated->type = &node_type;
  unrelated->child = nullptr;
  ponyint_gc_final_ready(ctx, unrelated);
  EXPECT_EQ(nullptr, ponyint_gc_poll(ctx, nullptr, ponyint_gc_actor(ctx)));
  pony_triggergc(ctx);
  resource->child->child = unrelated;
  ASSERT_TRUE(poll(trace_frame, resource));
  EXPECT_EQ(live + HEAP_MIN, actor.heap.used);
  EXPECT_EQ(dead, node());
  EXPECT_EQ(0u, finalised);
  ponyint_heap_final(&actor.heap);
  EXPECT_EQ(2u, finalised);
}

TEST_F(LocalGc, ActorRunFailsWhenAnActorIsCurrent)
{
#if defined(NDEBUG) && !defined(PONY_ALWAYS_ASSERT)
  GTEST_SKIP() << "pony_assert is compiled out in release";
#endif
  testing::FLAGS_gtest_death_test_style = "threadsafe";
  // SetUp made the actor current, as it is while one of its behaviors runs.
  EXPECT_DEATH({
      actor_type.dispatch = [](pony_ctx_t*, pony_actor_t*, pony_msg_t*) {};
      actor.batch_size = PONY_SCHED_BATCH;
      ponyint_messageq_init(&actor.q);
      pony_msg_t* msg = pony_alloc_msg(POOL_INDEX(sizeof(pony_msg_t)), 0);
      ponyint_actor_messageq_push(&actor.q, msg, msg);
      ponyint_actor_run(ctx, &actor);
    }, "current == NULL");
}

TEST_F(LocalGc, BoundaryCollectsAfterALocalCollection)
{
  node();
  actor_type.dispatch = [](pony_ctx_t* ctx, pony_actor_t*, pony_msg_t*) {
    pony_ctx_t* marking = ponyint_gc_poll(ctx, nullptr, ponyint_gc_actor(ctx));
    if(marking != nullptr)
      ponyint_gc_finish(marking);
  };
  actor.heap.next_gc = 0;
  actor.batch_size = PONY_SCHED_BATCH;
  ponyint_messageq_init(&actor.q);
  pony_msg_t* msg = pony_alloc_msg(POOL_INDEX(sizeof(pony_msg_t)), 0);
  ponyint_actor_messageq_push(&actor.q, msg, msg);
  run_actor();
  ponyint_messageq_destroy(&actor.q, false);
  EXPECT_EQ(0u, actor.heap.used);
  // The local collection left the heap under its threshold, so only the
  // request makes the boundary collect.
  EXPECT_EQ(next_epoch(first_epoch), actor.gc.mark);
  EXPECT_FALSE(ctx->collected_locally);
}

TEST_F(LocalGc, BoundaryCollectsAfterARefusal)
{
  actor.heap.next_gc = 0;
  node();
  actor_type.dispatch = [](pony_ctx_t* ctx, pony_actor_t* actor, pony_msg_t*) {
    pony_ctx_t* marking = ponyint_gc_poll(ctx, reinterpret_cast<gc_frame_t*>(
      reinterpret_cast<uintptr_t>(actor) | PONY_GC_RETURN_SLOT_TAG), actor);
    ASSERT_NE(nullptr, marking);
    EXPECT_FALSE(ponyint_gc_finish(marking));
    EXPECT_NE(0u, ctx->gc_retry_above);
  };
  actor.batch_size = PONY_SCHED_BATCH;
  ponyint_messageq_init(&actor.q);
  pony_msg_t* msg = pony_alloc_msg(POOL_INDEX(sizeof(pony_msg_t)), 0);
  ponyint_actor_messageq_push(&actor.q, msg, msg);
  run_actor();
  ponyint_messageq_destroy(&actor.q, false);
  EXPECT_EQ(0u, actor.heap.used);
  // The next behavior doesn't wait.
  EXPECT_EQ(0u, ctx->gc_retry_above);
}

TEST_F(LocalGc, BoundaryClearsFinaliserWait)
{
  pony_actor_t peer{};
  Node* exported = node();
  pony_gc_send(ctx, &peer);
  pony_trace(ctx, exported);
  pony_send_done(ctx);
  finalised = 0;
  node_type.final = final_node;
  Node* resource = static_cast<Node*>(ponyint_heap_alloc(&actor, &actor.heap,
    sizeof(Node), TRACK_ALL_FINALISERS));
  resource->type = &node_type;
  resource->child = nullptr;
  ponyint_gc_final_ready(ctx, resource);

  pony_triggergc(ctx);
  EXPECT_FALSE(poll());
  EXPECT_TRUE(actor.gc_wait_finaliser);
  actor_type.dispatch = [](pony_ctx_t*, pony_actor_t*, pony_msg_t*) {};
  actor.batch_size = PONY_SCHED_BATCH;
  ponyint_messageq_init(&actor.q);
  pony_msg_t* msg = pony_alloc_msg(POOL_INDEX(sizeof(pony_msg_t)), 0);
  ponyint_actor_messageq_push(&actor.q, msg, msg);
  run_actor();
  ponyint_messageq_destroy(&actor.q, false);
  EXPECT_EQ(1u, finalised);
  EXPECT_FALSE(actor.gc_wait_finaliser);
}

TEST_F(LocalGc, ReceivedObjectCanDeferAnUnreachableFinaliser)
{
  pony_actor_t owner{};
  ponyint_heap_init(&owner.heap);
  Node* foreign = static_cast<Node*>(ponyint_heap_alloc(&owner, &owner.heap,
    sizeof(Node), TRACK_NO_FINALISERS));
  foreign->type = &node_type;
  foreign->child = nullptr;
  pony_gc_recv(ctx);
  pony_traceunknown(ctx, foreign, PONY_TRACE_MUTABLE);
  pony_recv_done(ctx);

  finalised = 0;
  node_type.final = final_node;
  Node* resource = static_cast<Node*>(ponyint_heap_alloc(&actor, &actor.heap,
    sizeof(Node), TRACK_ALL_FINALISERS));
  resource->type = &node_type;
  resource->child = foreign;
  ponyint_gc_final_ready(ctx, resource);
  node_type.trace = [](pony_ctx_t*, void*) {
    ADD_FAILURE() << "Unreachable finaliser fields were traced";
  };

  pony_triggergc(ctx);
  EXPECT_FALSE(poll());
  EXPECT_EQ(nullptr, ponyint_gc_poll(ctx, nullptr, ponyint_gc_actor(ctx)));
  EXPECT_EQ(0u, finalised);
  ponyint_heap_final(&actor.heap);
  EXPECT_EQ(1u, finalised);
  ponyint_heap_destroy(&owner.heap);
}

TEST_F(LocalGc, RetainsTraceFreeFinaliserWhileSharing)
{
  pony_actor_t peer{};
  Node* exported = node();
  pony_gc_send(ctx, &peer);
  pony_trace(ctx, exported);
  pony_send_done(ctx);
  _pony_type_t resource_type{};
  resource_type.size = sizeof(Node);
  resource_type.final = final_node;
  finalised = 0;
  Node* resource = static_cast<Node*>(ponyint_heap_alloc(&actor, &actor.heap,
    sizeof(Node), TRACK_ALL_FINALISERS));
  resource->type = &resource_type;
  ponyint_gc_final_ready(ctx, resource);

  size_t live = actor.heap.used;
  Node* dead = node();
  actor.heap.next_gc = 0;
  ASSERT_TRUE(poll());
  EXPECT_EQ(live, actor.heap.used);
  EXPECT_EQ(dead, node());
  EXPECT_EQ(0u, finalised);
  ponyint_heap_final(&actor.heap);
  EXPECT_EQ(1u, finalised);
}

TEST_F(LocalGc, NativeStoreRecognisesManagedDestinations)
{
  Node* owned = node();
  ponyint_gc_native_store(&owned->child);
  EXPECT_FALSE(actor.gc_native_alias);

  pony_actor_t other{};
  ponyint_heap_init(&other.heap);
  Node* foreign = static_cast<Node*>(ponyint_heap_alloc(&other, &other.heap,
    sizeof(Node), TRACK_NO_FINALISERS));
  foreign->type = &node_type;
  foreign->child = nullptr;
  pony_gc_recv(ctx);
  pony_traceunknown(ctx, foreign, PONY_TRACE_MUTABLE);
  pony_recv_done(ctx);
  ponyint_gc_native_store(&foreign->child);
  EXPECT_FALSE(actor.gc_native_alias);
  ponyint_heap_destroy(&other.heap);

  Node external{};
  ponyint_gc_native_store(&external.child);
  EXPECT_TRUE(actor.gc_native_alias);
}

// An actor's trace function traces the actor's own fields, so a store to an
// address inside the running actor leaves the flag clear. The actor's type
// gives the size of the actor's memory, which is larger than pony_actor_t when
// the actor has fields. The address just before the actor, the address just
// after it, and a field of another actor are outside it.
TEST_F(LocalGc, NativeStoreRecognisesTheRunningActor)
{
  const size_t fields = 64;
  actor_type.size = sizeof(pony_actor_t) + fields;
  uintptr_t start = reinterpret_cast<uintptr_t>(&actor);
  auto store = [](uintptr_t address)
  {
    ponyint_gc_native_store(reinterpret_cast<void*>(address));
  };

  store(start);
  EXPECT_FALSE(actor.gc_native_alias);
  store(start + sizeof(pony_actor_t) + (fields - 1));
  EXPECT_FALSE(actor.gc_native_alias);

  store(start + sizeof(pony_actor_t) + fields);
  EXPECT_TRUE(actor.gc_native_alias);

  actor.gc_native_alias = false;
  store(start - 1);
  EXPECT_TRUE(actor.gc_native_alias);

  actor.gc_native_alias = false;
  Node external{};
  ponyint_gc_native_store(&external.child);
  EXPECT_TRUE(actor.gc_native_alias);

  // The other actor is one that pony_create made. Its type has
  // PONY_EMBED_ACTOR_LOOKUP and is outside the descriptor section, so the page
  // map records the actor for its memory.
  actor.gc_native_alias = false;
  ctx->current = nullptr;
  pony_actor_t* other = pony_create(ctx, &other_actor_type, true);
  ctx->current = &actor;
  pony_actor_t* recorded = nullptr;
  uintptr_t other_field =
    reinterpret_cast<uintptr_t>(other) + sizeof(pony_actor_t) + 8;
  EXPECT_EQ(nullptr,
    ponyint_pagemap_get(reinterpret_cast<void*>(other_field), &recorded));
  EXPECT_EQ(other, recorded);
  store(other_field);
  EXPECT_TRUE(actor.gc_native_alias);
  ctx->current = nullptr;
  ponyint_destroy(other);
  ctx->current = &actor;
}

// Nothing can be stored at a null address, so it leaves the flag clear. Any
// other address outside the Pony heap sets it.
TEST_F(LocalGc, NativeStoreIgnoresNull)
{
  actor_type.size = sizeof(pony_actor_t);
  ponyint_gc_native_store(nullptr);
  EXPECT_FALSE(actor.gc_native_alias);

  ponyint_gc_native_store(reinterpret_cast<void*>(uintptr_t(8)));
  EXPECT_TRUE(actor.gc_native_alias);
}

TEST_F(LocalGc, KeepsHeapChargeForRetainedPeerActors)
{
  pony_actor_t peer{};
  ponyint_gc_createactor(&actor, &peer);
  size_t charge = actor.heap.used;
  ASSERT_GT(charge, 0u);
  size_t index = HASHMAP_UNKNOWN;
  actorref_t* ref = ponyint_actormap_getactor(&actor.gc.foreign, &peer, &index);
  ASSERT_NE(nullptr, ref);
  size_t rc = ref->rc;
  node();
  actor.heap.next_gc = 0;
  ASSERT_TRUE(poll());
  EXPECT_EQ(charge, actor.heap.used);
  EXPECT_EQ(rc, ref->rc);
}

TEST_F(LocalGc, MutableExportsAreRetainedWithoutTracingTheirFields)
{
  pony_actor_t peer{};
  Node* root = node();
  root->child = node();
  size_t live = actor.heap.used;
  pony_gc_send(ctx, &peer);
  pony_traceunknown(ctx, root, PONY_TRACE_MUTABLE);
  pony_send_done(ctx);
  node_type.trace = [](pony_ctx_t*, void*) {
    ADD_FAILURE() << "The owner traced a mutable export";
  };

  Node* dead = node();
  actor.heap.next_gc = 0;
  ASSERT_TRUE(poll());
  EXPECT_EQ(live, actor.heap.used);
  EXPECT_EQ(dead, node());
}

TEST_F(LocalGc, ImmutableExportRetainsItsUnexportedChild)
{
  pony_actor_t peer{};
  Node* root = node();
  root->child = node();
  size_t live = actor.heap.used;
  pony_gc_send(ctx, &peer);
  pony_traceunknown(ctx, root, PONY_TRACE_IMMUTABLE);
  pony_send_done(ctx);
  ASSERT_EQ(1u, ponyint_objectmap_size(&actor.gc.local));

  Node* dead = node();
  actor.heap.next_gc = 0;
  ASSERT_TRUE(poll());
  EXPECT_EQ(live, actor.heap.used);
  EXPECT_EQ(dead, node());
}

TEST_F(LocalGc, ActiveReceiveDefersPruningUntilTraceCompletes)
{
  Node* root = node();
  pony_gc_send(ctx, &actor);
  pony_traceunknown(ctx, root, PONY_TRACE_MUTABLE);
  pony_send_done(ctx);
  actor.heap.next_gc = 0;

  pony_gc_recv(ctx);
  pony_traceunknown(ctx, root, PONY_TRACE_MUTABLE);
  EXPECT_FALSE(poll());
  EXPECT_EQ(1u, ponyint_objectmap_size(&actor.gc.local));
  pony_recv_done(ctx);
  uint32_t mark = actor.gc.mark;
  ASSERT_TRUE(poll());
  EXPECT_EQ(mark, actor.gc.mark);
  EXPECT_EQ(0u, ponyint_objectmap_size(&actor.gc.local));
  EXPECT_EQ(0u, actor.heap.used);
}
}

// A mark inside a behaviour runs a boxed tuple's walk once for each
// (box, walk) pair, whether the box is in this actor's chunk or another
// actor's, and whether a plain opaque visit of the box came first.
namespace
{
size_t tuple_walks = 0;

void walk_node(pony_ctx_t* ctx, void* p)
{
  tuple_walks++;
  Node* box = static_cast<Node*>(p);
  pony_trace(ctx, box->child);
}

uint32_t node_fields[2];
}

TEST_F(LocalGc, TupleWalkRunsOncePerMark)
{
  _pony_type_t box_type = test_type(sizeof(Node), trace_node, nullptr, 0);
  box_type.fields = node_fields;

  pony_actor_t other{};
  other.type = &actor_type;
  ponyint_heap_init(&other.heap);

  for(bool foreign : {false, true})
  {
    for(bool plain_first : {false, true})
    {
      SCOPED_TRACE(std::string(foreign ? "foreign box" : "own box") +
        (plain_first ? ", after a plain opaque visit" : ", first visit"));
      Node* box;

      if(foreign)
      {
        box = static_cast<Node*>(ponyint_heap_alloc(&other, &other.heap,
          sizeof(Node), TRACK_NO_FINALISERS));
      } else {
        box = node();
      }

      box->type = &box_type;
      Node* child = node();
      box->child = child;
      tuple_walks = 0;

      actor.heap.next_gc = 0;
      pony_ctx_t* marking =
        ponyint_gc_poll(ctx, nullptr, ponyint_gc_actor(ctx));
      ASSERT_NE(nullptr, marking);
      if(plain_first)
        pony_traceunknown(marking, box, PONY_TRACE_OPAQUE);
      ponyint_trace_tuple(marking, box, walk_node);
      ponyint_trace_tuple(marking, box, walk_node);
      ASSERT_TRUE(ponyint_gc_finish(marking));
      EXPECT_EQ(1u, tuple_walks);
      (void)child;
    }
  }

  ponyint_heap_destroy(&other.heap);
}

// The walk's trace of a box's element keeps the element alive through a mark
// inside a behaviour, whether the box is in this actor's chunk or another
// actor's. Each case starts from an empty heap, so a dead element would be
// the lowest free slot, which the next allocation takes.
TEST_F(LocalGc, TupleWalkKeepsTheElement)
{
  for(bool foreign : {false, true})
  {
    SCOPED_TRACE(foreign ? "foreign box" : "own box");
    ponyint_heap_destroy(&actor.heap);
    ponyint_heap_init(&actor.heap);

    _pony_type_t box_type = test_type(sizeof(Node), trace_node, nullptr, 0);
    box_type.fields = node_fields;

    pony_actor_t other{};
    other.type = &actor_type;
    ponyint_heap_init(&other.heap);

    Node* box;

    if(foreign)
      box = static_cast<Node*>(ponyint_heap_alloc(&other, &other.heap,
        sizeof(Node), TRACK_NO_FINALISERS));
    else
      box = node();

    box->type = &box_type;
    Node* child = node();
    box->child = child;

    actor.heap.next_gc = 0;
    pony_ctx_t* marking = ponyint_gc_poll(ctx, nullptr, ponyint_gc_actor(ctx));
    ASSERT_NE(nullptr, marking);
    ponyint_trace_tuple(marking, box, walk_node);
    ASSERT_TRUE(ponyint_gc_finish(marking));
    EXPECT_NE(child, node());

    ponyint_heap_destroy(&other.heap);
  }
}

// ponyint_trace_box's visit of a box marks the box, so the box stays alive
// through a mark inside a behaviour that reaches it only through that call.
// The mark starts from an empty heap, so a dead box would be the lowest free
// slot, which the next allocation takes.
TEST_F(LocalGc, TraceBoxKeepsTheBox)
{
  ponyint_heap_destroy(&actor.heap);
  ponyint_heap_init(&actor.heap);

  _pony_type_t box_type = test_type(sizeof(Node), trace_node, nullptr,
    PONY_TUPLE_HAS_TRACED_ELEMENT);
  box_type.fields = node_fields;
  Node* box = node();
  box->type = &box_type;
  box->child = nullptr;

  actor.heap.next_gc = 0;
  pony_ctx_t* marking = ponyint_gc_poll(ctx, nullptr, ponyint_gc_actor(ctx));
  ASSERT_NE(nullptr, marking);
  EXPECT_TRUE(ponyint_trace_box(marking, box,
    reinterpret_cast<void*>(walk_node)));
  ASSERT_TRUE(ponyint_gc_finish(marking));
  EXPECT_NE(box, node());
}

// In a mark inside a behaviour, ponyint_trace_box returns true for the first
// call with a pair and false for the next call with it in the same mark. A
// new mark starts with no pairs.
TEST_F(LocalGc, TraceBoxVisitsEachPairOncePerMark)
{
  _pony_type_t box_type = test_type(sizeof(Node), trace_node, nullptr,
    PONY_TUPLE_HAS_TRACED_ELEMENT);
  box_type.fields = node_fields;
  Node* box = node();
  box->type = &box_type;
  box->child = node();

  for(int mark : {1, 2})
  {
    SCOPED_TRACE("mark " + std::to_string(mark));
    actor.heap.next_gc = 0;
    pony_ctx_t* marking = ponyint_gc_poll(ctx, nullptr, ponyint_gc_actor(ctx));
    ASSERT_NE(nullptr, marking);
    EXPECT_TRUE(ponyint_trace_box(marking, box,
      reinterpret_cast<void*>(walk_node)));

    // The caller walks the elements after a true result.
    walk_node(marking, box);
    EXPECT_FALSE(ponyint_trace_box(marking, box,
      reinterpret_cast<void*>(walk_node)));
    ASSERT_TRUE(ponyint_gc_finish(marking));
  }
}

TEST_F(LocalGc, GcActorReturnsCurrentActor)
{
  EXPECT_EQ(&actor, ponyint_gc_actor(ctx));
  pony_actor_t other{};
  ctx->current = &other;
  EXPECT_EQ(&other, ponyint_gc_actor(ctx));
  ctx->current = &actor;
}
