#ifndef TYPE_TYPE_PAIRS_H
#define TYPE_TYPE_PAIRS_H

#include <platform.h>
#include "../ast/ast.h"
#include "../../libponyrt/ds/hash.h"

PONY_EXTERN_C_BEGIN

typedef struct type_pair_t type_pair_t;

DECLARE_HASHMAP(type_pair_map, type_pair_map_t, type_pair_t);

/**
 * What one comparison of types has found out about the pairs of types in it.
 * Start with a zeroed one and pass it to type_pairs_free at the end. It holds
 * copies of the types.
 *
 * Two types are equal if a comparison that takes each pair it's working on as
 * equal finds no difference. So a pair that was found equal is equal only if
 * the pairs that the comparison was working on are. If one of those turns out
 * to differ, drop the pairs that were found equal since work on it began. A
 * pair that differs stays that way, because assuming that another pair is equal
 * can't make it differ.
 */
typedef struct type_pairs_t
{
  type_pair_map_t map;
  type_pair_t* equal;
} type_pairs_t;

/**
 * Returns whether `a` and `b` are in `pairs`, and if so, sets `equal` to
 * whether they are equal. The order of the two matters.
 */
bool type_pairs_find(type_pairs_t* pairs, ast_t* a, ast_t* b, bool* equal);

/**
 * Adds `a` and `b`, which must not be in `pairs`.
 */
void type_pairs_add(type_pairs_t* pairs, ast_t* a, ast_t* b, bool equal);

/**
 * Drops the equal pairs that were added after `newest`, which is what
 * `pairs->equal` was at some point.
 */
void type_pairs_drop_equal(type_pairs_t* pairs, type_pair_t* newest);

void type_pairs_free(type_pairs_t* pairs);

/**
 * type_same_tree, but a copy of a type parameter stands for the original.
 */
bool type_same_apart_from_copies(ast_t* a, ast_t* b);

PONY_EXTERN_C_END

#endif
