#include <platform.h>
#include <gtest/gtest.h>

#include <initializer_list>
#include <random>

#include <sched/scheduler.h>

/** A one-second interval converts to ~2e9 cycles, the scale the scheduler's
 * other timing thresholds use.
 */
TEST(SchedStatsIntervalTest, OneSecondIsTwoBillionCycles)
{
  ASSERT_EQ(UINT64_C(2000000000),
    ponyint_sched_stats_interval_cycles(1));
}

/** The conversion is done at 64-bit width: an interval whose cycle count
 * exceeds 2^32 must not be truncated. 3 seconds is 6e9 cycles, which is past
 * 2^32; a 32-bit multiply would truncate it to ~1.7e9.
 */
TEST(SchedStatsIntervalTest, LargeIntervalDoesNotTruncate)
{
  ASSERT_EQ(UINT64_C(6000000000),
    ponyint_sched_stats_interval_cycles(3));
}

/** The widest accepted interval (UINT32_MAX is the sentinel that disables
 * stats, so UINT32_MAX - 1 is the largest real value) still fits in 64 bits.
 */
TEST(SchedStatsIntervalTest, MaxIntervalDoesNotOverflow)
{
  ASSERT_EQ(UINT64_C(8589934588000000000),
    ponyint_sched_stats_interval_cycles(UINT32_MAX - 1));
}

namespace
{
  bool has(const uint64_t* map, uint32_t i)
  {
    return (map[i / 64] & (UINT64_C(1) << (i % 64))) != 0;
  }

  // A clock the test sets; counts its reads.
  uint64_t fake_now = 0;
  int clock_reads = 0;

  uint64_t fake_clock()
  {
    clock_reads++;
    return fake_now;
  }

  const uint64_t interval = 1000;

  // Maps of `words` 64-bit words, one bit per scheduler, plus the asking
  // thread's re-ask state.
  struct Asker
  {
    uint64_t blocked[3] = {0, 0, 0};
    uint64_t poked[3] = {0, 0, 0};
    sched_reask_t reask = {0, 0, -1, false};
    size_t words = 2;
    uint32_t self = 0;
    uint32_t min_index = 0;
    bool asio_noisy = false;
    bool allow_reask = true;

    void block(uint32_t i) { blocked[i / 64] |= (UINT64_C(1) << (i % 64)); }
    void mark(uint32_t i) { poked[i / 64] |= (UINT64_C(1) << (i % 64)); }

    void block_and_mark(std::initializer_list<uint32_t> list)
    {
      for(uint32_t i : list)
      {
        block(i);
        mark(i);
      }
    }

    int32_t pick()
    {
      return ponyint_sched_pick_activation(blocked, poked, words, self,
        min_index, asio_noisy, allow_reask, &reask, interval, fake_clock);
    }
  };

  class SchedPickActivationTest : public testing::Test
  {
  protected:
    void SetUp() override
    {
      fake_now = 0;
      clock_reads = 0;
    }
  };
}

/** A blocked, unmarked scheduler is picked, lowest index first, without
 * reading the clock. The pick becomes the last target and clears the
 * interval skip; the re-ask time and cursor are left alone.
 */
TEST_F(SchedPickActivationTest, UnmarkedComesFirstLowestIndex)
{
  Asker a;
  a.block(5);
  a.block(3);
  a.block_and_mark({1});
  a.reask = {5, 7, -1, true};
  ASSERT_EQ(3, a.pick());
  ASSERT_EQ(0, clock_reads);
  ASSERT_EQ(3, a.reask.last_target);
  ASSERT_EQ(UINT64_C(5), a.reask.tsc);
  ASSERT_EQ(7u, a.reask.cursor);
  ASSERT_FALSE(a.reask.skip_interval);
}

/** Without re-asks allowed, only unmarked schedulers are picked, the clock is
 * not read, and a pick of none changes nothing.
 */
TEST_F(SchedPickActivationTest, NoReaskWhenNotAllowed)
{
  Asker a;
  a.allow_reask = false;
  a.block_and_mark({2});
  a.reask.skip_interval = true;
  a.reask.last_target = 9;
  fake_now = interval * 10;
  ASSERT_EQ(-1, a.pick());
  ASSERT_EQ(0, clock_reads);
  ASSERT_EQ(9, a.reask.last_target);

  a.block(4);
  ASSERT_EQ(4, a.pick());
}

/** A scheduler never picks itself, even when its own blocked bit is set. */
TEST_F(SchedPickActivationTest, NeverPicksSelf)
{
  Asker a;
  a.self = 3;
  a.block(3);
  a.block(7);
  ASSERT_EQ(7, a.pick());

  Asker b;
  b.self = 70;
  b.block(70);
  ASSERT_EQ(-1, b.pick());
}

/** Schedulers below the minimum thread count never go passive, so they are
 * never picked, also when the minimum is past a whole word.
 */
TEST_F(SchedPickActivationTest, SkipsBelowMinimum)
{
  Asker a;
  a.min_index = 3;
  a.block(1);
  a.block(2);
  a.block(4);
  ASSERT_EQ(4, a.pick());

  Asker b;
  b.min_index = 66;
  b.block(10);
  b.block(65);
  b.block(66);
  ASSERT_EQ(66, b.pick());
}

/** Nothing blocked: no pick, and no clock read. */
TEST_F(SchedPickActivationTest, NothingBlocked)
{
  Asker a;
  ASSERT_EQ(-1, a.pick());
  ASSERT_EQ(0, clock_reads);
}

/** With the minimum at the thread count (--ponynoscale), nothing is a
 * candidate.
 */
TEST_F(SchedPickActivationTest, NoneWhenMinimumIsTheThreadCount)
{
  Asker a;
  a.words = 1;
  a.min_index = 3;
  a.block(1);
  a.block_and_mark({2});
  fake_now = interval * 10;
  ASSERT_EQ(-1, a.pick());
}

/** Every blocked scheduler marked: no re-ask until the interval has
 * passed since the last one, then one re-ask, which starts a new interval.
 */
TEST_F(SchedPickActivationTest, ReaskWaitsForTheInterval)
{
  Asker a;
  a.block_and_mark({2, 5});
  a.reask.tsc = 100;
  a.reask.last_target = 9;

  fake_now = 100 + interval - 1;
  ASSERT_EQ(-1, a.pick());
  ASSERT_EQ(9, a.reask.last_target);

  fake_now = 100 + interval;
  ASSERT_EQ(2, a.pick());
  ASSERT_EQ(fake_now, a.reask.tsc);
  ASSERT_EQ(2, a.reask.last_target);

  fake_now = fake_now + interval - 1;
  ASSERT_EQ(-1, a.pick());
}

/** Successive re-asks go round the marked schedulers in turn and wrap. */
TEST_F(SchedPickActivationTest, ReasksGoRoundAndWrap)
{
  Asker a;
  a.block_and_mark({2, 5, 70});
  uint32_t expected[] = {2, 5, 70, 2};

  for(uint32_t e : expected)
  {
    fake_now += interval;
    ASSERT_EQ((int32_t)e, a.pick());
  }
}

/** A re-ask needs both bits: a marked scheduler whose blocked bit is clear
 * is not a candidate.
 */
TEST_F(SchedPickActivationTest, ReaskNeedsBlockedAndMarked)
{
  Asker a;
  a.mark(3);
  a.block_and_mark({6});
  fake_now = interval;
  ASSERT_EQ(6, a.pick());
}

/** Once an asked scheduler has taken work, the next re-ask doesn't wait for
 * the interval, and the one after it does again.
 */
TEST_F(SchedPickActivationTest, SkipIntervalReasksAtOnce)
{
  Asker a;
  a.block_and_mark({2, 5});
  a.reask.tsc = 100;
  fake_now = 101;
  a.reask.skip_interval = true;
  ASSERT_EQ(2, a.pick());
  ASSERT_FALSE(a.reask.skip_interval);
  ASSERT_EQ(-1, a.pick());
}

/** The interval is measured as an elapsed time across a wrap of the clock,
 * not as a deadline that overflows.
 */
TEST_F(SchedPickActivationTest, ReaskIntervalAcrossClockWrap)
{
  Asker a;
  a.block_and_mark({4});
  a.reask.tsc = UINT64_MAX - 10;
  fake_now = UINT64_MAX;
  ASSERT_EQ(-1, a.pick());
  fake_now = interval - 12;
  ASSERT_EQ(-1, a.pick());
  fake_now = interval - 11;
  ASSERT_EQ(4, a.pick());
}

/** Against a per-index loop over random maps: the pick matches the rules over
 * random word counts, selves, minimums and cursors.
 */
TEST_F(SchedPickActivationTest, MatchesAPerIndexOracle)
{
  std::mt19937_64 rng(7476);

  for(int round = 0; round < 20000; round++)
  {
    Asker a;
    a.words = 1 + (rng() % 3);
    uint32_t count = (uint32_t)(a.words * 64);
    a.self = (uint32_t)(rng() % count);
    // A quarter of the rounds have no minimum, so the scheduler 0 rules come
    // up often.
    a.min_index = ((rng() % 4) == 0) ? 0 : (uint32_t)(rng() % (count + 1));
    a.reask.cursor = (uint32_t)(rng() % (count + 1));

    // Half the rounds mark every blocked scheduler, so the re-ask path and
    // its wrap come up often.
    bool all_marked = (rng() % 2) == 0;

    for(size_t w = 0; w < a.words; w++)
    {
      a.blocked[w] = rng() & rng();
      a.poked[w] = all_marked ? ~UINT64_C(0) : rng();
    }

    a.reask.skip_interval = (rng() % 4) == 0;
    bool due = a.reask.skip_interval || ((rng() % 2) == 0);
    a.reask.tsc = 0;
    fake_now = (due && !a.reask.skip_interval) ? interval : interval - 1;

    a.allow_reask = (rng() % 4) != 0;
    a.asio_noisy = (rng() % 2) == 0;

    // With no minimum, scheduler 0 is left out while ASIO is quiet. While
    // ASIO is noisy it is a candidate like any other when its blocked bit
    // is set, and otherwise a fallback when no other scheduler is a
    // candidate at that step.
    bool zero_rule = a.min_index == 0;

    auto candidate = [&](uint32_t i, bool fallback)
    {
      if((i == a.self) || (i < a.min_index))
        return false;

      if((i == 0) && zero_rule)
      {
        if(!a.asio_noisy)
          return false;

        return fallback || has(a.blocked, 0);
      }

      return !fallback && has(a.blocked, i);
    };

    int32_t expected = -1;
    bool reask_due = due && a.allow_reask;

    for(int fallback = 0; (fallback < 2) && (expected < 0); fallback++)
    {
      for(uint32_t i = 0; (i < count) && (expected < 0); i++)
      {
        if(candidate(i, fallback != 0) && !has(a.poked, i))
          expected = (int32_t)i;
      }
    }

    if((expected < 0) && a.allow_reask)
    {
      int32_t reask_pick = -1;

      for(int fallback = 0; (fallback < 2) && (reask_pick < 0); fallback++)
      {
        for(uint32_t k = 0; (k < count) && (reask_pick < 0); k++)
        {
          uint32_t i = (a.reask.cursor + k) % count;

          if(candidate(i, fallback != 0) && has(a.poked, i))
            reask_pick = (int32_t)i;
        }
      }

      if(reask_due)
        expected = reask_pick;
    }

    ASSERT_EQ(expected, a.pick()) << "round " << round;
  }
}

/** The re-ask interval is 64 suspend-threshold windows, as the
 * --ponysuspendthreshold help and the RuntimeOptions.ponysuspendthreshold
 * docstring say.
 */
TEST(SchedReaskIntervalTest, IsSixtyFourWindows)
{
  ASSERT_EQ(UINT64_C(64), ponyint_sched_reask_interval(1));
  ASSERT_EQ(UINT64_C(128000000), ponyint_sched_reask_interval(2000000));
}

/** An unblock from the marked scheduler this one asked last clears both its
 * bits and lets the next re-ask skip the interval.
 */
TEST(SchedNoteUnblockTest, LastAskedSchedulerSkipsTheInterval)
{
  uint64_t blocked[2] = {0, 0};
  uint64_t poked[2] = {0, 0};
  sched_reask_t reask = {0, 0, 70, false};
  blocked[1] = poked[1] = (UINT64_C(1) << 6) | (UINT64_C(1) << 7);

  ponyint_sched_note_unblock(blocked, poked, &reask, 70);
  ASSERT_FALSE(has(blocked, 70));
  ASSERT_FALSE(has(poked, 70));
  ASSERT_TRUE(has(blocked, 71));
  ASSERT_TRUE(has(poked, 71));
  ASSERT_TRUE(reask.skip_interval);
}

/** An unblock from a marked scheduler this one didn't ask last clears its
 * bits and leaves the interval in force.
 */
TEST(SchedNoteUnblockTest, OtherMarkedSchedulerKeepsTheInterval)
{
  uint64_t blocked[2] = {0, 0};
  uint64_t poked[2] = {0, 0};
  sched_reask_t reask = {0, 0, 71, false};
  blocked[1] = poked[1] = (UINT64_C(1) << 6) | (UINT64_C(1) << 7);

  ponyint_sched_note_unblock(blocked, poked, &reask, 70);
  ASSERT_FALSE(has(blocked, 70));
  ASSERT_FALSE(has(poked, 70));
  ASSERT_FALSE(reask.skip_interval);
}

/** An unblock from a scheduler that isn't marked clears its blocked bit and
 * leaves the interval in force.
 */
TEST(SchedNoteUnblockTest, UnmarkedSchedulerKeepsTheInterval)
{
  uint64_t blocked[2] = {UINT64_C(1) << 4, 0};
  uint64_t poked[2] = {0, 0};
  sched_reask_t reask = {0, 0, 4, false};

  ponyint_sched_note_unblock(blocked, poked, &reask, 4);
  ASSERT_FALSE(has(blocked, 4));
  ASSERT_FALSE(reask.skip_interval);
}

/** While ASIO is noisy, scheduler 0 can be passive without ever sending
 * SCHED_BLOCK, so it is a candidate whether or not its blocked bit is set:
 * first as unmarked, then, once marked, for a re-ask.
 */
TEST_F(SchedPickActivationTest, ZeroIsACandidateWhileAsioIsNoisy)
{
  Asker a;
  a.self = 3;
  a.asio_noisy = true;
  ASSERT_EQ(0, a.pick());

  a.mark(0);
  fake_now = interval;
  ASSERT_EQ(0, a.pick());
}

/** While ASIO is noisy, scheduler 0 is only a fallback: a blocked
 * scheduler, unmarked or due for a re-ask, comes first.
 */
TEST_F(SchedPickActivationTest, BlockedSchedulerComesBeforeZero)
{
  Asker a;
  a.self = 3;
  a.asio_noisy = true;
  a.block(5);
  ASSERT_EQ(5, a.pick());

  a.mark(5);
  a.mark(0);
  fake_now = interval;
  ASSERT_EQ(5, a.pick());
}

/** While ASIO is quiet, scheduler 0 keeps stealing and is never asked, even
 * with its blocked bit set.
 */
TEST_F(SchedPickActivationTest, ZeroIsLeftOutWhileAsioIsQuiet)
{
  Asker a;
  a.self = 3;
  a.block(0);
  ASSERT_EQ(-1, a.pick());
  a.block(5);
  ASSERT_EQ(5, a.pick());
}

/** A minimum thread count above 0 leaves scheduler 0 out whatever ASIO
 * does.
 */
TEST_F(SchedPickActivationTest, MinimumAboveZeroIgnoresAsio)
{
  Asker a;
  a.self = 3;
  a.min_index = 2;
  a.asio_noisy = true;
  a.block(0);
  ASSERT_EQ(-1, a.pick());
}
