#include <gtest/gtest.h>
#include <platform.h>

#include <random>
#include <string>
#include <utility>
#include <vector>

#include <type/member_graph.h>


// Compares member_graph with the rule that it stands for, applied to every way
// to settle the undecided relations.

namespace
{

// A graph with an answer or no answer for each relation.
struct Relations
{
  size_t count;
  std::vector<guard_rel_t> strict;
  std::vector<guard_rel_t> droppable;
  std::vector<guard_rel_t> holds;

  explicit Relations(size_t n) : count(n), strict(n * n, GUARD_REL_NO),
    droppable(n, GUARD_REL_YES), holds(n, GUARD_REL_YES) {}

  // Each relation that can be undecided.
  std::vector<guard_rel_t*> all()
  {
    std::vector<guard_rel_t*> result;

    for(size_t i = 0; i < count; i++)
    {
      for(size_t j = 0; j < count; j++)
      {
        if(i != j)
          result.push_back(&strict[(i * count) + j]);
      }
    }

    for(size_t i = 0; i < count; i++)
      result.push_back(&droppable[i]);

    for(size_t i = 0; i < count; i++)
      result.push_back(&holds[i]);

    return result;
  }

  member_graph_t* graph() const
  {
    member_graph_t* g = member_graph_make(count);

    for(size_t i = 0; i < count; i++)
    {
      member_graph_set_droppable(g, i, droppable[i]);

      for(size_t j = 0; j < count; j++)
      {
        if(i != j)
          member_graph_set_strict(g, i, j, strict[(i * count) + j]);
      }
    }

    return g;
  }
};

// The members that the union drops, as a bit for each one. `strict` has a set
// of members for each member: those that it's a strict subtype of.
uint32_t dropped_members(std::vector<uint32_t> strict, uint32_t droppable)
{
  size_t n = strict.size();
  std::vector<uint32_t>& reach = strict;
  uint32_t result = 0;

  for(size_t i = 0; i < n; i++)
    strict[i] &= ~((uint32_t)1 << i);

  uint32_t has_super = 0;

  for(size_t i = 0; i < n; i++)
    has_super |= (uint32_t)(strict[i] != 0) << i;

  for(size_t k = 0; k < n; k++)
  {
    for(size_t i = 0; i < n; i++)
    {
      if((reach[i] >> k) & 1)
        reach[i] |= reach[k];
    }
  }

  for(size_t i = 0; i < n; i++)
  {
    bool in_kept_cycle = true;

    for(size_t j = 0; j < n; j++)
    {
      if(((reach[i] >> j) & 1) &&
        (!((reach[j] >> i) & 1) || !((droppable >> j) & 1)))
        in_kept_cycle = false;
    }

    if(((droppable >> i) & 1) && ((has_super >> i) & 1) && !in_kept_cycle)
      result |= (uint32_t)1 << i;
  }

  return result;
}

guard_rel_t combine(bool seen_true, bool seen_false)
{
  if(seen_true && seen_false)
    return GUARD_REL_INDETERMINATE;

  return seen_true ? GUARD_REL_YES : GUARD_REL_NO;
}

// The answers over every way to settle the undecided relations of `r`.
void settle_all(Relations r, std::vector<guard_rel_t>& dropped,
  guard_rel_t& all_hold)
{
  size_t n = r.count;

  // The relations that hold, as bits: a word for each member's strict
  // supertypes, one for which members are droppable, and one for which of them
  // the predicate holds.
  std::vector<uint32_t> words(n + 2, 0);
  std::vector<std::pair<size_t, uint32_t>> undecided;

  auto add = [&](guard_rel_t rel, size_t word, size_t bit)
  {
    if(rel == GUARD_REL_YES)
      words[word] |= (uint32_t)1 << bit;
    else if(rel == GUARD_REL_INDETERMINATE)
      undecided.push_back({word, (uint32_t)1 << bit});
  };

  for(size_t i = 0; i < n; i++)
  {
    for(size_t j = 0; j < n; j++)
      add(r.strict[(i * n) + j], i, j);

    add(r.droppable[i], n, i);
    add(r.holds[i], n + 1, i);
  }

  uint32_t ever_dropped = 0;
  uint32_t ever_kept = 0;
  bool hold_true = false;
  bool hold_false = false;

  for(size_t bits = 0; bits < ((size_t)1 << undecided.size()); bits++)
  {
    std::vector<uint32_t> settled = words;

    for(size_t i = 0; i < undecided.size(); i++)
    {
      if((bits >> i) & 1)
        settled[undecided[i].first] |= undecided[i].second;
    }

    uint32_t holds = settled[n + 1];
    uint32_t droppable = settled[n];
    settled.resize(n);
    uint32_t drops = dropped_members(settled, droppable);
    uint32_t kept = ~drops & (((uint32_t)1 << n) - 1);
    ever_dropped |= drops;
    ever_kept |= kept;

    if((kept & ~holds) == 0)
      hold_true = true;
    else
      hold_false = true;
  }

  dropped.clear();

  for(size_t i = 0; i < n; i++)
    dropped.push_back(combine((ever_dropped >> i) & 1, (ever_kept >> i) & 1));

  all_hold = combine(hold_true, hold_false);
}

std::string describe(const Relations& r)
{
  const char names[] = {'n', 'y', '?'};
  std::string text = "strict ";

  for(guard_rel_t rel : r.strict)
    text += names[rel];

  text += " droppable ";

  for(guard_rel_t rel : r.droppable)
    text += names[rel];

  text += " holds ";

  for(guard_rel_t rel : r.holds)
    text += names[rel];

  return text;
}

void compare_dropped(const Relations& r)
{
  std::vector<guard_rel_t> dropped;
  guard_rel_t all_hold;
  settle_all(r, dropped, all_hold);
  member_graph_t* g = r.graph();

  for(size_t i = 0; i < r.count; i++)
    ASSERT_EQ(dropped[i], member_graph_dropped(g, i)) << "member " << i <<
      ": " << describe(r);

  member_graph_free(g);
}

void compare_all_hold(const Relations& r)
{
  std::vector<guard_rel_t> dropped;
  guard_rel_t all_hold;
  settle_all(r, dropped, all_hold);
  member_graph_t* g = r.graph();
  ASSERT_EQ(all_hold, member_graph_all_hold(g, r.holds.data())) << describe(r);
  member_graph_free(g);
}

}


TEST(MemberGraphTest, DroppedForEveryGraphOfThreeMembers)
{
  // Six relations between members and three for whether each is droppable.
  for(size_t code = 0; code < 19683; code++)
  {
    Relations r(3);
    size_t rest = code;

    for(size_t i = 0; i < 9; i++)
    {
      *r.all()[i] = (guard_rel_t)(rest % 3);
      rest /= 3;
    }

    ASSERT_NO_FATAL_FAILURE(compare_dropped(r));
  }
}


TEST(MemberGraphTest, AllHoldForEveryGraphOfThreeMembers)
{
  // Six relations between members and three for whether the predicate holds.
  for(size_t code = 0; code < 19683; code++)
  {
    Relations r(3);
    size_t rest = code;

    for(size_t i = 0; i < 9; i++)
    {
      *r.all()[(i < 6) ? i : (i + 3)] = (guard_rel_t)(rest % 3);
      rest /= 3;
    }

    ASSERT_NO_FATAL_FAILURE(compare_all_hold(r));
  }
}


TEST(MemberGraphTest, RandomGraphsOfFiveMembers)
{
  std::mt19937 random(20261230);

  for(size_t round = 0; round < 6000; round++)
  {
    // Few enough undecided relations to try every way to settle them, and
    // enough edges for cycles.
    Relations r(5);
    size_t undecided = 0;

    for(guard_rel_t* rel : r.all())
    {
      size_t roll = random() % 10;

      if((roll < 3) && (undecided < 9))
      {
        *rel = GUARD_REL_INDETERMINATE;
        undecided++;
      } else {
        *rel = (roll < 6) ? GUARD_REL_YES : GUARD_REL_NO;
      }
    }

    ASSERT_NO_FATAL_FAILURE(compare_dropped(r));
    r.droppable.assign(5, GUARD_REL_YES);
    ASSERT_NO_FATAL_FAILURE(compare_all_hold(r));
  }
}


TEST(MemberGraphTest, KeepsAtLeastOneMember)
{
  // Three members in a cycle, and one below them.
  Relations r(4);
  r.strict[(0 * 4) + 1] = GUARD_REL_YES;
  r.strict[(1 * 4) + 2] = GUARD_REL_YES;
  r.strict[(2 * 4) + 0] = GUARD_REL_YES;
  r.strict[(3 * 4) + 0] = GUARD_REL_YES;
  member_graph_t* g = r.graph();

  ASSERT_EQ(GUARD_REL_NO, member_graph_dropped(g, 0));
  ASSERT_EQ(GUARD_REL_NO, member_graph_dropped(g, 1));
  ASSERT_EQ(GUARD_REL_NO, member_graph_dropped(g, 2));
  ASSERT_EQ(GUARD_REL_YES, member_graph_dropped(g, 3));
  member_graph_free(g);
}


TEST(MemberGraphTest, DropsAnUndecidedPairBelowAThirdMember)
{
  // `(GrowBare[U8] val | LoopI val | Any val)` from
  // design/language/unions-intersections-and-merging.md.
  Relations r(3);
  r.strict[(0 * 3) + 1] = GUARD_REL_INDETERMINATE;
  r.strict[(0 * 3) + 2] = GUARD_REL_YES;
  r.strict[(1 * 3) + 2] = GUARD_REL_YES;
  member_graph_t* g = r.graph();

  ASSERT_EQ(GUARD_REL_YES, member_graph_dropped(g, 0));
  ASSERT_EQ(GUARD_REL_YES, member_graph_dropped(g, 1));
  ASSERT_EQ(GUARD_REL_NO, member_graph_dropped(g, 2));
  member_graph_free(g);
}
