#include <platform.h>
#include <gtest/gtest.h>

#include <cstring>
#include <random>
#include <set>

#include <asio/event.h>
#include <asio/eventset.h>

namespace
{
  // More than the set keeps in place, so that the tests use its hash map too.
  const size_t EVENT_COUNT = ASIO_EVENTSET_INLINE + 13;

  class AsioEventSetTest : public testing::Test
  {
  protected:
    void SetUp() override
    {
      memset(static_cast<void*>(&_set), 0, sizeof(_set));
    }

    void TearDown() override
    {
      ponyint_asio_eventset_destroy(&_set);
    }

    // The set compares pointers and never reads an event, so the events here
    // are only addresses.
    asio_event_t* event(size_t i)
    {
      return reinterpret_cast<asio_event_t*>(&_storage[i]);
    }

    void expect_holds_exactly(const std::set<size_t>& model)
    {
      ASSERT_EQ(model.size(), ponyint_asio_eventset_size(&_set));

      for(size_t i = 0; i < EVENT_COUNT; i++)
        ASSERT_EQ(model.count(i) == 1,
          ponyint_asio_eventset_contains(&_set, event(i))) << "event " << i;
    }

    asio_eventset_t _set;
    char _storage[EVENT_COUNT];
  };
}

TEST_F(AsioEventSetTest, AnEmptySetHoldsNothing)
{
  expect_holds_exactly({});
  ASSERT_FALSE(ponyint_asio_eventset_contains(&_set, nullptr));
}

TEST_F(AsioEventSetTest, NullIsInNoSet)
{
  // One event leaves the other in-place slots empty.
  ponyint_asio_eventset_add(&_set, event(0));
  ASSERT_FALSE(ponyint_asio_eventset_contains(&_set, nullptr));

  ponyint_asio_eventset_remove(&_set, nullptr);
  expect_holds_exactly({0});
}

TEST_F(AsioEventSetTest, HoldsEachEventUntilItIsRemoved)
{
  std::set<size_t> model;

  for(size_t i = 0; i < EVENT_COUNT; i++)
  {
    ponyint_asio_eventset_add(&_set, event(i));
    model.insert(i);
    expect_holds_exactly(model);
  }

  for(size_t i = 0; i < EVENT_COUNT; i++)
  {
    ponyint_asio_eventset_remove(&_set, event(i));
    model.erase(i);
    expect_holds_exactly(model);
  }
}

TEST_F(AsioEventSetTest, RemovingAnEventThatIsNotInTheSetChangesNothing)
{
  // With no hash map, and with one.
  for(size_t held : {size_t(1), EVENT_COUNT - 1})
  {
    std::set<size_t> model;

    for(size_t i = 0; i < held; i++)
    {
      ponyint_asio_eventset_add(&_set, event(i));
      model.insert(i);
    }

    ponyint_asio_eventset_remove(&_set, event(EVENT_COUNT - 1));
    expect_holds_exactly(model);
    ponyint_asio_eventset_destroy(&_set);
  }
}

TEST_F(AsioEventSetTest, DestroyLeavesAnEmptySetThatCanBeUsedAgain)
{
  for(size_t i = 0; i < EVENT_COUNT; i++)
    ponyint_asio_eventset_add(&_set, event(i));

  ponyint_asio_eventset_destroy(&_set);
  expect_holds_exactly({});

  ponyint_asio_eventset_add(&_set, event(EVENT_COUNT - 1));
  expect_holds_exactly({EVENT_COUNT - 1});
}

// Adds and removes in a random order, so that events move between the
// in-place slots and the hash map in every combination, and the map is
// emptied and needed again.
TEST_F(AsioEventSetTest, MatchesAModelThroughRandomAddsAndRemoves)
{
  for(unsigned seed = 1; seed <= 20; seed++)
  {
    std::mt19937 random(seed);
    std::set<size_t> model;

    for(size_t step = 0; step < 2000; step++)
    {
      size_t i = random() % EVENT_COUNT;

      // Drain the set from time to time, so that it empties its hash map.
      bool add = (model.count(i) == 0) && ((step % 400) < 300);

      if(add)
      {
        ponyint_asio_eventset_add(&_set, event(i));
        model.insert(i);
      } else {
        ponyint_asio_eventset_remove(&_set, event(i));
        model.erase(i);
      }

      ASSERT_EQ(model.size(), ponyint_asio_eventset_size(&_set))
        << "seed " << seed << " step " << step;
      ASSERT_EQ(model.count(i) == 1,
        ponyint_asio_eventset_contains(&_set, event(i)))
        << "seed " << seed << " step " << step;
    }

    expect_holds_exactly(model);
    ponyint_asio_eventset_destroy(&_set);
  }
}
