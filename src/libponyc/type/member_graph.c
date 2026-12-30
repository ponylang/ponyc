#include "member_graph.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <string.h>

struct member_graph_t
{
  size_t count;

  // A guard_rel_t for each pair: strict[(sub * count) + super].
  uint8_t* strict;

  // A guard_rel_t for each member.
  uint8_t* droppable;

  // Whether each member can be a strict subtype of another one.
  uint8_t* has_super;
};

// A set of members, with a byte for each one.
typedef uint8_t members_t;

static members_t* members_make(member_graph_t* graph)
{
  members_t* set = (members_t*)ponyint_pool_alloc_size(graph->count);
  memset(set, 0, graph->count);
  return set;
}

static void members_free(member_graph_t* graph, members_t* set)
{
  ponyint_pool_free_size(graph->count, set);
}

member_graph_t* member_graph_make(size_t count)
{
  pony_assert(count > 0);

  member_graph_t* graph = POOL_ALLOC(member_graph_t);
  graph->count = count;
  graph->strict = (uint8_t*)ponyint_pool_alloc_size(count * count);
  graph->droppable = (uint8_t*)ponyint_pool_alloc_size(count);
  memset(graph->strict, GUARD_REL_NO, count * count);
  memset(graph->droppable, GUARD_REL_YES, count);
  graph->has_super = (uint8_t*)ponyint_pool_alloc_size(count);
  memset(graph->has_super, 0, count);
  return graph;
}

void member_graph_free(member_graph_t* graph)
{
  ponyint_pool_free_size(graph->count * graph->count, graph->strict);
  ponyint_pool_free_size(graph->count, graph->droppable);
  ponyint_pool_free_size(graph->count, graph->has_super);
  POOL_FREE(member_graph_t, graph);
}

void member_graph_set_strict(member_graph_t* graph, size_t sub, size_t super,
  guard_rel_t rel)
{
  pony_assert((sub < graph->count) && (super < graph->count) &&
    (sub != super));
  pony_assert(graph->strict[(sub * graph->count) + super] == GUARD_REL_NO);
  graph->strict[(sub * graph->count) + super] = (uint8_t)rel;

  if(rel != GUARD_REL_NO)
    graph->has_super[sub] = 1;
}

void member_graph_set_droppable(member_graph_t* graph, size_t member,
  guard_rel_t rel)
{
  pony_assert(member < graph->count);
  graph->droppable[member] = (uint8_t)rel;
}

// Whether `sub` is a strict subtype of `super`. With `possible`, that counts if
// it's undecided.
static bool has_edge(member_graph_t* graph, size_t sub, size_t super,
  bool possible)
{
  uint8_t rel = graph->strict[(sub * graph->count) + super];
  return (rel == GUARD_REL_YES) ||
    (possible && (rel == GUARD_REL_INDETERMINATE));
}

// Adds to `found`, which already has the members to start from, each member
// that a path from one of those leads to, or with `backwards`, that has a path
// to one of those. If `within` isn't NULL, a path only goes through members of
// `within`.
static void find_reachable(member_graph_t* graph, members_t* found,
  const members_t* within, bool possible, bool backwards)
{
  size_t* todo = (size_t*)ponyint_pool_alloc_size(
    graph->count * sizeof(size_t));
  size_t todo_count = 0;

  for(size_t i = 0; i < graph->count; i++)
  {
    if(found[i])
      todo[todo_count++] = i;
  }

  while(todo_count > 0)
  {
    size_t from = todo[--todo_count];

    for(size_t i = 0; i < graph->count; i++)
    {
      if(found[i] || ((within != NULL) && !within[i]))
        continue;

      if(backwards ? has_edge(graph, i, from, possible) :
        has_edge(graph, from, i, possible))
      {
        found[i] = 1;
        todo[todo_count++] = i;
      }
    }
  }

  ponyint_pool_free_size(graph->count * sizeof(size_t), todo);
}

// Whether `member`, which is or can be droppable, stays however the undecided
// relations are settled. That is so if each member that it can lead to is
// droppable and leads back to it, because the ones that it leads to are then a
// cycle.
static bool always_kept(member_graph_t* graph, size_t member)
{
  members_t* ahead = members_make(graph);
  members_t* behind = members_make(graph);
  ahead[member] = 1;
  behind[member] = 1;
  find_reachable(graph, ahead, NULL, true, false);
  find_reachable(graph, behind, NULL, false, true);
  bool kept = true;

  for(size_t i = 0; kept && (i < graph->count); i++)
  {
    if((i != member) && ahead[i])
      kept = behind[i] && (graph->droppable[i] == GUARD_REL_YES);
  }

  members_free(graph, ahead);
  members_free(graph, behind);
  return kept;
}

// Whether the undecided relations can be settled so that `member` stays: by
// itself, because it isn't a strict subtype of anything, or in a cycle. The
// members that stay together all lead to each other, and none has to lead to
// another member. Start with every member, and take out the ones that can't
// stay with this one.
static bool can_stay(member_graph_t* graph, size_t member)
{
  members_t* within = members_make(graph);

  for(size_t i = 0; i < graph->count; i++)
    within[i] = graph->droppable[i] != GUARD_REL_NO;

  bool closed = false;

  while(!closed && within[member])
  {
    members_t* ahead = members_make(graph);
    members_t* behind = members_make(graph);
    ahead[member] = 1;
    behind[member] = 1;
    find_reachable(graph, ahead, within, true, false);
    find_reachable(graph, behind, within, true, true);
    closed = true;

    for(size_t i = 0; i < graph->count; i++)
      within[i] = ahead[i] && behind[i];

    // Mark first and take out later, so that each member is tested against the
    // same set.
    members_t* leaves = members_make(graph);

    for(size_t i = 0; i < graph->count; i++)
    {
      for(size_t j = 0; within[i] && !leaves[i] && (j < graph->count); j++)
        leaves[i] = !within[j] && has_edge(graph, i, j, false);
    }

    for(size_t i = 0; i < graph->count; i++)
    {
      if(leaves[i])
      {
        within[i] = 0;
        closed = false;
      }
    }

    members_free(graph, leaves);
    members_free(graph, ahead);
    members_free(graph, behind);
  }

  members_free(graph, within);
  return closed;
}

guard_rel_t member_graph_dropped(member_graph_t* graph, size_t member)
{
  pony_assert(member < graph->count);
  guard_rel_t droppable = (guard_rel_t)graph->droppable[member];

  if((droppable == GUARD_REL_NO) || !graph->has_super[member])
    return GUARD_REL_NO;

  // A strict supertype that isn't a strict subtype of anything can't be in a
  // cycle, so no cycle keeps this member.
  for(size_t i = 0; i < graph->count; i++)
  {
    if(has_edge(graph, member, i, false) && !graph->has_super[i])
      return droppable;
  }

  if(always_kept(graph, member))
    return GUARD_REL_NO;

  if((droppable == GUARD_REL_YES) && !can_stay(graph, member))
    return GUARD_REL_YES;

  return GUARD_REL_INDETERMINATE;
}

guard_rel_t member_graph_all_hold(member_graph_t* graph,
  const guard_rel_t* holds)
{
  bool all = true;
  bool none = true;

  for(size_t i = 0; i < graph->count; i++)
  {
    pony_assert(graph->droppable[i] == GUARD_REL_YES);
    all = all && (holds[i] == GUARD_REL_YES);
    none = none && (holds[i] == GUARD_REL_NO);
  }

  // A union keeps at least one member.
  if(all)
    return GUARD_REL_YES;

  if(none)
    return GUARD_REL_NO;

  // The members that hold or can hold, and don't have to lead to one that
  // doesn't. If each member that doesn't hold can lead to one of these, the
  // undecided relations can be settled so that all of those are dropped.
  members_t* leads_to_fail = members_make(graph);

  for(size_t i = 0; i < graph->count; i++)
    leads_to_fail[i] = holds[i] == GUARD_REL_NO;

  find_reachable(graph, leads_to_fail, NULL, false, true);
  members_t* escapes = members_make(graph);

  for(size_t i = 0; i < graph->count; i++)
    escapes[i] = !leads_to_fail[i];

  find_reachable(graph, escapes, NULL, true, true);
  guard_rel_t result = GUARD_REL_YES;

  for(size_t i = 0; i < graph->count; i++)
  {
    if((holds[i] == GUARD_REL_NO) && !escapes[i])
    {
      result = GUARD_REL_NO;
      break;
    }

    if((result == GUARD_REL_YES) && (holds[i] != GUARD_REL_YES) &&
      (member_graph_dropped(graph, i) != GUARD_REL_YES))
      result = GUARD_REL_INDETERMINATE;
  }

  members_free(graph, leads_to_fail);
  members_free(graph, escapes);
  return result;
}
