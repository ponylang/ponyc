#ifndef TYPE_MEMBER_GRAPH_H
#define TYPE_MEMBER_GRAPH_H

#include <platform.h>
#include "guard.h"

PONY_EXTERN_C_BEGIN

/**
 * The members of one union, and which of them are strict subtypes of which
 * others. A union doesn't need a member that is a strict subtype of another
 * one. A subtype check can end without an answer, so each relation is a
 * guard_rel_t, and so is each answer: GUARD_REL_YES or GUARD_REL_NO if every
 * way to settle the undecided relations gives that answer, and otherwise
 * GUARD_REL_INDETERMINATE. No answer depends on the order of the members.
 *
 * The members are numbered from 0. Nothing here depends on types.
 */
typedef struct member_graph_t member_graph_t;

/**
 * A graph of `count` members in which each member can be dropped and none is a
 * strict subtype of another. Free it with member_graph_free.
 */
member_graph_t* member_graph_make(size_t count);

void member_graph_free(member_graph_t* graph);

/**
 * Set whether member `sub` is a strict subtype of member `super`, which has to
 * be another member.
 */
void member_graph_set_strict(member_graph_t* graph, size_t sub, size_t super,
  guard_rel_t rel);

/**
 * Set whether the rule that the graph is for allows `member` to be dropped.
 */
void member_graph_set_droppable(member_graph_t* graph, size_t member,
  guard_rel_t rel);

/**
 * Whether the union drops `member`: it's droppable, and it's a strict subtype
 * of another member. Subtyping isn't always transitive, so strict subtypes can
 * form a cycle. If all members of a cycle are droppable, and none is a strict
 * subtype of a member outside of it, the union keeps all of them.
 */
guard_rel_t member_graph_dropped(member_graph_t* graph, size_t member);

/**
 * Whether a predicate holds for every member that the union keeps. `holds` has
 * the answer for each member. Every member of the graph has to be droppable.
 */
guard_rel_t member_graph_all_hold(member_graph_t* graph,
  const guard_rel_t* holds);

PONY_EXTERN_C_END

#endif
