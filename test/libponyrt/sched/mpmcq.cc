#include <platform.h>

#include <sched/mpmcq.h>
#include <ponyassert.h>

#include <gtest/gtest.h>

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>

namespace
{

struct elem_t
{
  mpmcq_link_t link;
  int id;
  // Plain fields: run_shuffle writes them before a push and reads them after
  // a pop, and its own atomics are relaxed. Only the queue orders these
  // accesses, so a missing release or acquire in the queue shows up as a data
  // race under ThreadSanitizer.
  uint64_t payload;
  uint64_t payload_copy;
  std::atomic<bool> held;
};

static_assert(offsetof(elem_t, link) == 0,
  "elem() converts a link pointer to its element with a cast");

elem_t* elem(mpmcq_link_t* link)
{
  return reinterpret_cast<elem_t*>(link);
}

std::vector<elem_t> make_elems(size_t count)
{
  std::vector<elem_t> elems(count);

  for(size_t i = 0; i < count; i++)
    elems[i].id = (int)i;

  return elems;
}

// Fixed counts, so every machine runs the same interleavings. Threads beyond
// the core count make the tests slower but not weaker: a pop that waits for a
// preempted thread continues once that thread runs.
const size_t shuffle_threads = 4;
const size_t producer_threads = 3;

// A queue operation that never returns hangs the test binary. The watchdog
// turns that into a failure with a message.
class watchdog_t
{
public:
  explicit watchdog_t(const char* what)
    : thread_([this, what]
      {
        std::unique_lock<std::mutex> lock(mutex_);

        if(!cv_.wait_for(lock, std::chrono::seconds(120),
          [this] { return done_; }))
        {
          fprintf(stderr, "%s did not finish within 120 seconds\n", what);
          abort();
        }
      })
  {}

  ~watchdog_t()
  {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      done_ = true;
    }

    cv_.notify_one();
    thread_.join();
  }

private:
  std::mutex mutex_;
  std::condition_variable cv_;
  bool done_ = false;
  std::thread thread_;
};

class MpmcqTest : public testing::Test
{
protected:
  mpmcq_t q;

  void SetUp() override
  {
    ponyint_mpmcq_init(&q);
  }

  void TearDown() override
  {
    ASSERT_EQ(nullptr, ponyint_mpmcq_pop(&q));
    ponyint_mpmcq_destroy(&q);
  }

  int pop_id()
  {
    mpmcq_link_t* link = ponyint_mpmcq_pop(&q);
    return (link == nullptr) ? -1 : elem(link)->id;
  }
};

// Each thread pops from its own queue, or from another thread's queue when
// its own is empty, and pushes every element it gets to a randomly chosen
// queue. No element may be held by two threads at once, and at the end every
// element must be on exactly one queue.
void run_shuffle(size_t elem_count, uint64_t pops_per_thread)
{
  const size_t threads = shuffle_threads;
  std::vector<mpmcq_t> queues(threads);
  std::vector<elem_t> elems = make_elems(elem_count);
  std::atomic<uint64_t> double_holds{0};
  std::atomic<uint64_t> stale_payloads{0};

  for(mpmcq_t& queue : queues)
    ponyint_mpmcq_init(&queue);

  for(size_t i = 0; i < elem_count; i++)
    ponyint_mpmcq_push(&queues[i % threads], &elems[i].link);

  auto worker = [&](size_t index)
  {
    uint64_t rng = 0x9e3779b97f4a7c15ULL * (index + 1);
    size_t victim = index;
    uint64_t popped = 0;

    while(popped < pops_per_thread)
    {
      mpmcq_link_t* link = ponyint_mpmcq_pop(&queues[index]);

      if(link == nullptr)
      {
        victim = (victim + 1) % threads;
        link = ponyint_mpmcq_pop(&queues[victim]);
      }

      if(link == nullptr)
        continue;

      elem_t* e = elem(link);
      popped++;

      if(e->held.exchange(true, std::memory_order_relaxed))
        double_holds.fetch_add(1, std::memory_order_relaxed);

      if(e->payload != e->payload_copy)
        stale_payloads.fetch_add(1, std::memory_order_relaxed);

      rng ^= rng << 13;
      rng ^= rng >> 7;
      rng ^= rng << 17;
      e->payload = rng;
      e->payload_copy = rng;

      e->held.store(false, std::memory_order_relaxed);
      ponyint_mpmcq_push(&queues[rng % threads], link);
    }
  };

  {
    watchdog_t watchdog("the shuffle workers");
    std::vector<std::thread> pool;

    for(size_t i = 0; i < threads; i++)
      pool.emplace_back(worker, i);

    for(std::thread& t : pool)
      t.join();
  }

  std::vector<int> drained(elem_count, 0);

  for(mpmcq_t& queue : queues)
  {
    mpmcq_link_t* link;

    while((link = ponyint_mpmcq_pop(&queue)) != nullptr)
      drained[(size_t)elem(link)->id]++;

    ponyint_mpmcq_destroy(&queue);
  }

  ASSERT_EQ(0u, double_holds.load()) << "an element was held twice";
  ASSERT_EQ(0u, stale_payloads.load()) << "a holder read a stale payload";

  for(size_t i = 0; i < elem_count; i++)
    ASSERT_EQ(1, drained[i]) << "element " << i;
}

}

TEST_F(MpmcqTest, PopOnEmptyReturnsNull)
{
  ASSERT_EQ(nullptr, ponyint_mpmcq_pop(&q));
  ASSERT_EQ(nullptr, ponyint_mpmcq_pop(&q));
}

TEST_F(MpmcqTest, PopsInPushOrder)
{
  std::vector<elem_t> elems = make_elems(10);

  for(elem_t& e : elems)
    ponyint_mpmcq_push(&q, &e.link);

  for(int i = 0; i < 10; i++)
    ASSERT_EQ(i, pop_id());

  ASSERT_EQ(-1, pop_id());
}

// Pushing and popping a single element empties the queue each time, so each
// push after the first goes into a queue the previous pop emptied.
TEST_F(MpmcqTest, EmptiesAndRefillsWithOneElement)
{
  std::vector<elem_t> elems = make_elems(2);

  for(int round = 0; round < 3; round++)
  {
    ponyint_mpmcq_push(&q, &elems[0].link);
    ASSERT_EQ(0, pop_id());
    ASSERT_EQ(-1, pop_id());
  }

  ponyint_mpmcq_push(&q, &elems[1].link);
  ponyint_mpmcq_push(&q, &elems[0].link);
  ASSERT_EQ(1, pop_id());
  ASSERT_EQ(0, pop_id());
}

TEST_F(MpmcqTest, RepushedElementGoesToTheBack)
{
  std::vector<elem_t> elems = make_elems(3);

  for(elem_t& e : elems)
    ponyint_mpmcq_push(&q, &e.link);

  mpmcq_link_t* first = ponyint_mpmcq_pop(&q);
  ASSERT_EQ(0, elem(first)->id);
  ponyint_mpmcq_push(&q, first);

  ASSERT_EQ(1, pop_id());
  ASSERT_EQ(2, pop_id());
  ASSERT_EQ(0, pop_id());
}

TEST_F(MpmcqTest, ElementMovesToAnotherQueue)
{
  std::vector<elem_t> elems = make_elems(2);
  mpmcq_t other;
  ponyint_mpmcq_init(&other);

  ponyint_mpmcq_push(&q, &elems[0].link);
  ponyint_mpmcq_push(&q, &elems[1].link);

  ponyint_mpmcq_push(&other, ponyint_mpmcq_pop(&q));

  ASSERT_EQ(1, pop_id());
  ASSERT_EQ(-1, pop_id());
  ASSERT_EQ(0, elem(ponyint_mpmcq_pop(&other))->id);
  ASSERT_EQ(nullptr, ponyint_mpmcq_pop(&other));
  ponyint_mpmcq_destroy(&other);
}

TEST_F(MpmcqTest, PushingAQueuedElementAsserts)
{
#if !defined(PONY_NDEBUG) || defined(PONY_ALWAYS_ASSERT)
  testing::FLAGS_gtest_death_test_style = "threadsafe";
  std::vector<elem_t> elems = make_elems(1);
  ponyint_mpmcq_push(&q, &elems[0].link);
  EXPECT_DEATH(ponyint_mpmcq_push(&q, &elems[0].link), "was_queued");
  ASSERT_EQ(0, pop_id());
#else
  GTEST_SKIP() << "needs a build with assertions";
#endif
}

// Most elements sit on queues, so pops rarely find a queue empty.
TEST(MpmcqConcurrentTest, ShuffleWithManyElements)
{
  run_shuffle(64, 1000000);
}

// With fewer elements than threads, queues keep emptying: pops race pushes
// into an empty queue, and a pop of a queue's last element races a push of
// the other element behind it.
TEST(MpmcqConcurrentTest, ShuffleWithFewElements)
{
  run_shuffle(2, 200000);
}

// Each producer has one element: it pushes it, counts the completed push, and
// pushes it again only after the consumer has popped it. The queue stays
// short, so pops often run while a push is still linking an element. The
// consumer pops only when a completed push is still unpopped, so every pop
// must return an element: NULL is allowed only when the queue is empty.
TEST(MpmcqConcurrentTest, PopReturnsNullOnlyWhenEmpty)
{
  const size_t producers = producer_threads;
  const uint64_t pushes_per_producer = 200000;
  const uint64_t total = producers * pushes_per_producer;
  mpmcq_t queue;
  std::vector<elem_t> elems = make_elems(producers);
  std::vector<std::atomic<bool>> popped(producers);
  std::atomic<uint64_t> completed{0};
  uint64_t pop_count = 0;
  uint64_t null_pops = 0;

  for(std::atomic<bool>& p : popped)
    p.store(true, std::memory_order_relaxed);

  ponyint_mpmcq_init(&queue);

  {
    watchdog_t watchdog("the producers and the consumer");
    std::vector<std::thread> pool;

    for(size_t p = 0; p < producers; p++)
    {
      pool.emplace_back([&, p]
      {
        for(uint64_t i = 0; i < pushes_per_producer; i++)
        {
          while(!popped[p].load(std::memory_order_acquire))
            std::this_thread::yield();

          popped[p].store(false, std::memory_order_relaxed);
          ponyint_mpmcq_push(&queue, &elems[p].link);
          completed.fetch_add(1, std::memory_order_release);
        }
      });
    }

    while(pop_count < total)
    {
      if(completed.load(std::memory_order_acquire) <= pop_count)
        continue;

      mpmcq_link_t* link = ponyint_mpmcq_pop(&queue);

      if(link == nullptr)
      {
        null_pops++;
        continue;
      }

      pop_count++;
      popped[(size_t)elem(link)->id].store(true, std::memory_order_release);
    }

    for(std::thread& t : pool)
      t.join();
  }

  ASSERT_EQ(nullptr, ponyint_mpmcq_pop(&queue));
  ponyint_mpmcq_destroy(&queue);
  ASSERT_EQ(0u, null_pops);
}

// Each producer pushes its own elements in order. One consumer pops them all;
// each producer's elements must come out in the order that producer pushed
// them.
TEST(MpmcqConcurrentTest, KeepsEachProducersOrder)
{
  const size_t producers = producer_threads;
  const size_t per_producer = 200000;
  mpmcq_t queue;
  std::vector<elem_t> elems = make_elems(producers * per_producer);
  std::vector<size_t> next_expected(producers, 0);
  size_t popped = 0;
  uint64_t out_of_order = 0;

  ponyint_mpmcq_init(&queue);

  {
    watchdog_t watchdog("the producers and the consumer");
    std::vector<std::thread> pool;

    for(size_t p = 0; p < producers; p++)
    {
      pool.emplace_back([&, p]
      {
        for(size_t i = 0; i < per_producer; i++)
          ponyint_mpmcq_push(&queue, &elems[(p * per_producer) + i].link);
      });
    }

    while(popped < elems.size())
    {
      mpmcq_link_t* link = ponyint_mpmcq_pop(&queue);

      if(link == nullptr)
        continue;

      size_t id = (size_t)elem(link)->id;
      size_t p = id / per_producer;

      if((id % per_producer) != next_expected[p])
        out_of_order++;

      next_expected[p] = (id % per_producer) + 1;
      popped++;
    }

    for(std::thread& t : pool)
      t.join();
  }

  ASSERT_EQ(nullptr, ponyint_mpmcq_pop(&queue));
  ponyint_mpmcq_destroy(&queue);
  ASSERT_EQ(0u, out_of_order);
}
