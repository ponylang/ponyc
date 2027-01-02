#ifndef TYPE_PAIR_TABLE_H
#define TYPE_PAIR_TABLE_H

#include <platform.h>
#include "../ast/ast.h"

PONY_EXTERN_C_BEGIN

/**
 * The pairs of types that a check of two recursive types gets to, and what is
 * known about each one.
 *
 * The check assumes that each pair holds. If the check of a pair fails, the
 * pairs that relied on it need another check. When there is nothing left to
 * check, the pairs that didn't fail hold together. Which ones those are doesn't
 * depend on the order of the checks, as long as a pair that failed never makes
 * another one hold.
 *
 *   pair_table_add(table, sub, super, context);
 *
 *   while(pair_table_next(table, &pair))
 *   {
 *     if(!<a check of the pair>)
 *       pair_table_fail(table, pair);
 *   }
 *
 * The check of a pair adds each pair that it needs. If pair_table_holds returns
 * true for the other pair, the check uses that result and calls
 * pair_table_rely.
 *
 * type_pairs_t also has pairs of types, but it doesn't record which pairs rely
 * on which.
 */
typedef struct pair_table_t pair_table_t;

pair_table_t* pair_table_new(void);

void pair_table_free(pair_table_t* table);

/**
 * Returns the number of the pair, and adds the pair if the table doesn't have
 * it. The first pair is number 0. Pairs of the same types with a different
 * `context` are different pairs. The table copies the types. Two types are the
 * same if type_assume_same returns true for them with `caps`.
 */
size_t pair_table_add(pair_table_t* table, ast_t* sub, ast_t* super,
  uint32_t context);

/**
 * Returns the number of the pair, or SIZE_MAX if the table doesn't have it.
 */
size_t pair_table_find(pair_table_t* table, ast_t* sub, ast_t* super,
  uint32_t context);

/**
 * The number of pairs in the table.
 */
size_t pair_table_size(pair_table_t* table);

/**
 * The number of nodes in the types of all pairs, as type_assume_size counts
 * them. A type that is in many pairs counts once.
 */
size_t pair_table_node_count(pair_table_t* table);

/**
 * Get the types and the context of a pair. The types belong to the table.
 */
void pair_table_get(pair_table_t* table, size_t pair, ast_t** sub,
  ast_t** super, uint32_t* context);

/**
 * Whether the pair holds. True until pair_table_fail is called for it.
 */
bool pair_table_holds(pair_table_t* table, size_t pair);

/**
 * Record that the check of `user` used the result of `used`.
 */
void pair_table_rely(pair_table_t* table, size_t user, size_t used);

/**
 * Take a pair that needs a check: one that relied on a pair that failed, or
 * else one that had no check yet. Returns false if there is none.
 */
bool pair_table_next(pair_table_t* table, size_t* pair);

/**
 * Record that a pair doesn't hold. Does nothing if it already failed.
 */
void pair_table_fail(pair_table_t* table, size_t pair);

/**
 * The place of a pair in the order in which pairs failed: 0 for the first pair
 * that failed, 1 for the next one, and so on. SIZE_MAX if the pair holds.
 */
size_t pair_table_fail_order(pair_table_t* table, size_t pair);

/**
 * Mark a pair, for the caller's own use. Returns false if it was marked before.
 */
bool pair_table_mark(pair_table_t* table, size_t pair);

PONY_EXTERN_C_END

#endif
