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

// Fixed counts, so every machine runs the same mix of threads. Threads beyond
// the core count make the tests slower: a pop that waits for a preempted thread
// continues once that thread runs. The NULL-contract tests have a time limit,
// so on a slow machine they do fewer pushes.
const size_t shuffle_threads = 4;
const size_t producer_threads = 3;
// A steal takes more than one element only when at least four are queued, so
// the steal-half NULL-contract test needs at least that many producers.
const size_t steal_half_producers = 5;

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

// Each thread pops from its own queue, or takes from another thread's queue
// when its own is empty, and pushes every element it gets to a randomly
// chosen queue. With `steal_half`, taking from another queue steals a batch
// from its front, and the thread pushes the extras onto its own queue. No
// element may be held by two threads at once, and at the end every element
// must be on exactly one queue.
void run_shuffle(size_t elem_count, uint64_t pops_per_thread,
  bool steal_half = false)
{
  const size_t threads = shuffle_threads;
  std::vector<mpmcq_t> queues(threads);
  std::vector<elem_t> elems = make_elems(elem_count);
  std::atomic<uint64_t> double_holds{0};
  std::atomic<uint64_t> stale_payloads{0};
  std::atomic<uint64_t> multi_steals{0};

  for(mpmcq_t& queue : queues)
    ponyint_mpmcq_init(&queue);

  for(size_t i = 0; i < elem_count; i++)
    ponyint_mpmcq_push(&queues[i % threads], &elems[i].link);

  // Checks and rewrites the payload of an element this thread now holds.
  auto hold = [&](elem_t* e, uint64_t value)
  {
    if(e->held.exchange(true, std::memory_order_relaxed))
      double_holds.fetch_add(1, std::memory_order_relaxed);

    if(e->payload != e->payload_copy)
      stale_payloads.fetch_add(1, std::memory_order_relaxed);

    e->payload = value;
    e->payload_copy = value;
    e->held.store(false, std::memory_order_relaxed);
  };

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

        if(victim == index)
          continue;

        if(steal_half)
        {
          link = ponyint_mpmcq_steal_half(&queues[victim]);

          if(link != nullptr)
          {
            mpmcq_link_t* extra = ponyint_mpmcq_chain_next(link);

            if(extra != nullptr)
              multi_steals.fetch_add(1, std::memory_order_relaxed);

            while(extra != nullptr)
            {
              mpmcq_link_t* next = ponyint_mpmcq_chain_next(extra);
              hold(elem(extra), rng + popped);
              popped++;
              ponyint_mpmcq_push(&queues[index], extra);
              extra = next;
            }
          }
        } else {
          link = ponyint_mpmcq_pop(&queues[victim]);
        }
      }

      if(link == nullptr)
        continue;

      popped++;
      rng ^= rng << 13;
      rng ^= rng >> 7;
      rng ^= rng << 17;
      hold(elem(link), rng);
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

  if(steal_half)
    ASSERT_LT(0u, multi_steals.load()) << "no steal took more than one";

  for(size_t i = 0; i < elem_count; i++)
    ASSERT_EQ(1, drained[i]) << "element " << i;
}

// Each producer has one element: it pushes it, counts the completed push, and
// pushes it again only after the consumer has taken it. The queue stays
// short, so takes often run while a push is still linking an element. The
// consumer takes only when a completed push is still untaken, so every take
// must return an element: NULL is allowed only when the queue is empty. With
// `steal_half`, the consumer steals with ponyint_mpmcq_steal_half and walks the
// returned chain. Every 64th take it first waits, for a bounded time, until
// every producer's element is queued, so some steals take more than one.
//
// On a busy machine each yield can give the core to another process for a whole
// time slice. So the producers stop after a time limit, well before the
// watchdog.
void run_null_contract(size_t producers, bool steal_half)
{
  const uint64_t pushes_per_producer = 200000;
  const auto deadline =
    std::chrono::steady_clock::now() + std::chrono::seconds(10);
  mpmcq_t queue;
  std::vector<elem_t> elems = make_elems(producers);
  std::vector<std::atomic<bool>> taken(producers);
  std::atomic<uint64_t> completed{0};
  std::atomic<size_t> finished{0};
  uint64_t take_count = 0;
  uint64_t null_takes = 0;
  uint64_t attempts = 0;
  uint64_t multi_takes = 0;

  for(std::atomic<bool>& t : taken)
    t.store(true, std::memory_order_relaxed);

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
          if(((i % 64) == 0) && (std::chrono::steady_clock::now() > deadline))
            break;

          while(!taken[p].load(std::memory_order_acquire))
            std::this_thread::yield();

          taken[p].store(false, std::memory_order_relaxed);
          ponyint_mpmcq_push(&queue, &elems[p].link);
          completed.fetch_add(1, std::memory_order_release);
        }

        finished.fetch_add(1, std::memory_order_release);
      });
    }

    while(true)
    {
      if(completed.load(std::memory_order_acquire) <= take_count)
      {
        if((finished.load(std::memory_order_acquire) == producers) &&
          (completed.load(std::memory_order_acquire) == take_count))
          break;

        continue;
      }

      // A producer that has finished pushes no more, so the wait stops then.
      if(steal_half && ((attempts++ % 64) == 0))
      {
        for(int y = 0; (y < 1000) &&
          (finished.load(std::memory_order_relaxed) == 0) &&
          ((completed.load(std::memory_order_acquire) - take_count) <
            producers); y++)
        {
          std::this_thread::yield();
        }
      }

      mpmcq_link_t* link = steal_half ?
        ponyint_mpmcq_steal_half(&queue) : ponyint_mpmcq_pop(&queue);

      if(link == nullptr)
      {
        null_takes++;
        continue;
      }

      if(steal_half && (ponyint_mpmcq_chain_next(link) != nullptr))
        multi_takes++;

      while(link != nullptr)
      {
        mpmcq_link_t* next =
          steal_half ? ponyint_mpmcq_chain_next(link) : nullptr;
        take_count++;
        taken[(size_t)elem(link)->id].store(true, std::memory_order_release);
        link = next;
      }
    }

    for(std::thread& t : pool)
      t.join();
  }

  ASSERT_EQ(nullptr, ponyint_mpmcq_pop(&queue));
  ponyint_mpmcq_destroy(&queue);
  ASSERT_EQ(0u, null_takes);

  if(steal_half)
    ASSERT_LT(0u, multi_takes) << "no steal took more than one";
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

TEST_F(MpmcqTest, StealHalfOnEmptyReturnsNull)
{
  ASSERT_EQ(nullptr, ponyint_mpmcq_steal_half(&q));
}

// A steal looks at no more than MPMCQ_STEAL_HALF_WALK elements that have a
// successor and takes the first half of them, rounding up. The taken elements
// come back in queue order, ending in NULL, and the queue keeps the rest in
// order. The taken elements can be pushed again, which in builds with
// assertions checks that the steal marked them as off the queue. Each case
// drains both queues, so a failed check leaves nothing linked to elements that
// go out of scope.
TEST_F(MpmcqTest, StealHalfTakesHalfOfWhatItLooksAt)
{
  const size_t walk = MPMCQ_STEAL_HALF_WALK;
  const size_t lengths[] = { 1, 2, 3, 4, 5, walk + 1, walk + 2, walk * 3 };
  // A steal that leaves the queue in a bad state can make a later pop spin
  // forever.
  watchdog_t watchdog("StealHalfTakesHalfOfWhatItLooksAt");

  for(size_t length : lengths)
  {
    SCOPED_TRACE(testing::Message() << "length " << length);
    const size_t takeable = std::min(length - 1, walk);
    const size_t expected = (length == 1) ? 1 : ((takeable + 1) / 2);
    std::vector<elem_t> elems = make_elems(length);
    mpmcq_t thief;
    ponyint_mpmcq_init(&thief);

    for(elem_t& e : elems)
      ponyint_mpmcq_push(&q, &e.link);

    mpmcq_link_t* link = ponyint_mpmcq_steal_half(&q);
    size_t taken = 0;

    while(link != nullptr)
    {
      EXPECT_EQ((int)taken, elem(link)->id);
      mpmcq_link_t* next = ponyint_mpmcq_chain_next(link);
      ponyint_mpmcq_push(&thief, link);
      taken++;
      link = next;
    }

    EXPECT_EQ(expected, taken);

    size_t next_id = 0;

    while((link = ponyint_mpmcq_pop(&thief)) != nullptr)
      EXPECT_EQ((int)next_id++, elem(link)->id);

    EXPECT_EQ(taken, next_id);

    while((link = ponyint_mpmcq_pop(&q)) != nullptr)
      EXPECT_EQ((int)next_id++, elem(link)->id);

    EXPECT_EQ(length, next_id);

    ponyint_mpmcq_destroy(&thief);
  }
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

// Thieves steal a batch from another thread's queue and push the extras onto
// their own. Queues hold many elements, so steals take several at once while
// other threads pop and push the same queues.
TEST(MpmcqConcurrentTest, StealHalfShuffleWithManyElements)
{
  run_shuffle(64, 1000000, true);
}

// With few elements, steals race pushes that are still linking and pops of
// the same queue's last element.
TEST(MpmcqConcurrentTest, StealHalfShuffleWithFewElements)
{
  run_shuffle(6, 200000, true);
}

// NULL is allowed only when the queue is empty, even when a pop runs while a
// push is still linking an element.
TEST(MpmcqConcurrentTest, PopReturnsNullOnlyWhenEmpty)
{
  run_null_contract(producer_threads, false);
}

// The same for steal-half.
TEST(MpmcqConcurrentTest, StealHalfReturnsNullOnlyWhenEmpty)
{
  run_null_contract(steal_half_producers, true);
}

// Each producer pushes its own elements in order. One consumer takes them all;
// each producer's elements must come out in the order that producer pushed
// them. With `steal_half`, the consumer steals batches and walks each chain.
static void run_order(bool steal_half)
{
  const size_t producers = producer_threads;
  const size_t per_producer = 200000;
  mpmcq_t queue;
  std::vector<elem_t> elems = make_elems(producers * per_producer);
  std::vector<size_t> next_expected(producers, 0);
  size_t taken = 0;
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

    while(taken < elems.size())
    {
      mpmcq_link_t* link = steal_half ?
        ponyint_mpmcq_steal_half(&queue) : ponyint_mpmcq_pop(&queue);

      while(link != nullptr)
      {
        mpmcq_link_t* next =
          steal_half ? ponyint_mpmcq_chain_next(link) : nullptr;
        size_t id = (size_t)elem(link)->id;
        size_t p = id / per_producer;

        if((id % per_producer) != next_expected[p])
          out_of_order++;

        next_expected[p] = (id % per_producer) + 1;
        taken++;
        link = next;
      }
    }

    for(std::thread& t : pool)
      t.join();
  }

  ASSERT_EQ(nullptr, ponyint_mpmcq_pop(&queue));
  ponyint_mpmcq_destroy(&queue);
  ASSERT_EQ(0u, out_of_order);
}

TEST(MpmcqConcurrentTest, KeepsEachProducersOrder)
{
  run_order(false);
}

TEST(MpmcqConcurrentTest, StealHalfKeepsEachProducersOrder)
{
  run_order(true);
}
