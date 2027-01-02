#include "pair_table.h"
#include "type_assume.h"
#include "typeparam.h"
#include "../../libponyrt/ds/hash.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <string.h>

// There can be far more pairs than types, so a pair has only the numbers of its
// types.
typedef struct stored_type_t
{
  ast_t* type;
  uint64_t hash;
  uint32_t number;
} stored_type_t;

static size_t stored_type_hash(stored_type_t* type)
{
  return (size_t)type->hash;
}

static bool stored_type_cmp(stored_type_t* a, stored_type_t* b)
{
  return (a->hash == b->hash) && type_assume_same(a->type, b->type, true);
}

static void stored_type_free(stored_type_t* type)
{
  ast_free_unattached(type->type);
  POOL_FREE(stored_type_t, type);
}

DECLARE_HASHMAP(stored_types, stored_types_t, stored_type_t);
DEFINE_HASHMAP(stored_types, stored_types_t, stored_type_t, stored_type_hash,
  stored_type_cmp, stored_type_free);

// No number: the end of a list, or the fail_order of a pair that holds.
#define NONE UINT32_MAX

typedef struct pair_t
{
  uint32_t sub;
  uint32_t super;
  uint32_t context;
  // The next pair in the same bucket.
  uint32_t next;
  // The newest entry in `users` for this pair.
  uint32_t users;
  // See pair_table_fail_order. NONE if the pair holds.
  uint32_t fail_order;
  bool queued;
  bool marked;
} pair_t;

typedef struct user_t
{
  uint32_t pair;
  uint32_t next;
} user_t;

struct pair_table_t
{
  // How many nodes the stored types have together.
  size_t node_count;
  stored_types_t types;
  // The types by number.
  ast_t** by_number;
  size_t type_count;
  size_t type_space;

  pair_t* pairs;
  size_t pair_count;
  size_t pair_space;

  // The first pair of each bucket. The size is a power of two.
  uint32_t* buckets;
  size_t bucket_count;

  user_t* users;
  size_t user_count;
  size_t user_space;

  // The pairs that need another check.
  uint32_t* queue;
  size_t queue_count;
  size_t queue_space;

  // The pairs from here on had no check yet.
  size_t unchecked;

  // The number of pairs that failed.
  uint32_t fail_count;
};

// Returns `array` with space for one more than `count` elements.
static void* grow(void* array, size_t count, size_t* space, size_t size)
{
  if(count < *space)
    return array;

  // The numbers have to fit in 32 bits, and NONE isn't one of them.
  pony_assert(count < (NONE / 2));
  size_t new_space = (*space == 0) ? 64 : (*space * 2);
  void* new_array = ponyint_pool_alloc_size(new_space * size);

  if(array != NULL)
  {
    memcpy(new_array, array, count * size);
    ponyint_pool_free_size(*space * size, array);
  }

  *space = new_space;
  return new_array;
}

static void free_array(void* array, size_t space, size_t size)
{
  if(array != NULL)
    ponyint_pool_free_size(space * size, array);
}

pair_table_t* pair_table_new(void)
{
  pair_table_t* table = POOL_ALLOC(pair_table_t);
  memset(table, 0, sizeof(pair_table_t));
  stored_types_init(&table->types, 64);
  return table;
}

void pair_table_free(pair_table_t* table)
{
  if(table == NULL)
    return;

  stored_types_destroy(&table->types);
  free_array(table->by_number, table->type_space, sizeof(ast_t*));
  free_array(table->pairs, table->pair_space, sizeof(pair_t));
  free_array(table->buckets, table->bucket_count, sizeof(uint32_t));
  free_array(table->users, table->user_space, sizeof(user_t));
  free_array(table->queue, table->queue_space, sizeof(uint32_t));
  POOL_FREE(pair_table_t, table);
}

static stored_type_t* find_type(pair_table_t* table, ast_t* type,
  uint64_t hash)
{
  stored_type_t key = {type, hash, NONE};
  size_t index = HASHMAP_UNKNOWN;
  return stored_types_get(&table->types, &key, &index);
}

// The module of a definition that `type` names, or NULL if there is none.
static ast_t* find_module(ast_t* type)
{
  ast_t* def = NULL;

  switch(ast_id(type))
  {
    case TK_NOMINAL:
    case TK_TYPEALIASREF:
      def = (ast_t*)ast_data(type);
      break;

    case TK_TYPEPARAMREF:
      def = (ast_t*)ast_data(type);

      if(def != NULL)
        def = typeparam_root(def);
      break;

    default: {}
  }

  ast_t* module = ast_nearest(def, TK_MODULE);

  for(ast_t* child = ast_child(type); (module == NULL) && (child != NULL);
    child = ast_sibling(child))
    module = find_module(child);

  return module;
}

static uint32_t store_type(pair_table_t* table, ast_t* type)
{
  uint64_t hash = type_assume_hash_caps(type);
  stored_type_t* stored = find_type(table, type, hash);

  if(stored != NULL)
    return stored->number;

  table->by_number = (ast_t**)grow(table->by_number, table->type_count,
    &table->type_space, sizeof(ast_t*));

  stored = POOL_ALLOC(stored_type_t);
  stored->type = ast_dup(type);
  stored->hash = hash;
  table->node_count += type_assume_size(type);

  // ast_dup gives the copy the parent of `type`. That can be a part of a tree
  // that is freed before the table is, or that is freed already. The module of
  // a definition lasts as long as the program.
  ast_set_scope(stored->type, find_module(type));

  // If the copy weren't the same as `type`, the table would get a new pair each
  // time, and a check that uses it might never end.
  pony_assert(type_assume_same(stored->type, type, true));
  stored->number = (uint32_t)table->type_count;
  table->by_number[table->type_count++] = stored->type;
  stored_types_put(&table->types, stored);
  return stored->number;
}

static size_t bucket_of(pair_table_t* table, uint32_t sub, uint32_t super,
  uint32_t context)
{
  size_t hash = ponyint_hash_size(((size_t)sub * 31) + context);
  hash = ponyint_hash_size(hash ^ super);
  return hash & (table->bucket_count - 1);
}

static void more_buckets(pair_table_t* table)
{
  free_array(table->buckets, table->bucket_count, sizeof(uint32_t));
  table->bucket_count = (table->bucket_count == 0) ? 64 :
    (table->bucket_count * 2);
  size_t size = table->bucket_count * sizeof(uint32_t);
  table->buckets = (uint32_t*)ponyint_pool_alloc_size(size);
  // Each byte of NONE is 0xFF.
  memset(table->buckets, 0xFF, size);

  for(size_t i = 0; i < table->pair_count; i++)
  {
    pair_t* pair = &table->pairs[i];
    size_t bucket = bucket_of(table, pair->sub, pair->super, pair->context);
    pair->next = table->buckets[bucket];
    table->buckets[bucket] = (uint32_t)i;
  }
}

static size_t find_pair(pair_table_t* table, uint32_t sub, uint32_t super,
  uint32_t context)
{
  if(table->bucket_count == 0)
    return SIZE_MAX;

  size_t bucket = bucket_of(table, sub, super, context);

  for(uint32_t i = table->buckets[bucket]; i != NONE; i = table->pairs[i].next)
  {
    pair_t* pair = &table->pairs[i];

    if((pair->sub == sub) && (pair->super == super) &&
      (pair->context == context))
      return i;
  }

  return SIZE_MAX;
}

size_t pair_table_find(pair_table_t* table, ast_t* sub, ast_t* super,
  uint32_t context)
{
  stored_type_t* stored_sub = find_type(table, sub, type_assume_hash_caps(sub));
  stored_type_t* stored_super = find_type(table, super,
    type_assume_hash_caps(super));

  if((stored_sub == NULL) || (stored_super == NULL))
    return SIZE_MAX;

  return find_pair(table, stored_sub->number, stored_super->number, context);
}

size_t pair_table_add(pair_table_t* table, ast_t* sub, ast_t* super,
  uint32_t context)
{
  uint32_t sub_number = store_type(table, sub);
  uint32_t super_number = store_type(table, super);
  size_t found = find_pair(table, sub_number, super_number, context);

  if(found != SIZE_MAX)
    return found;

  if(table->pair_count >= table->bucket_count)
    more_buckets(table);

  size_t bucket = bucket_of(table, sub_number, super_number, context);

  table->pairs = (pair_t*)grow(table->pairs, table->pair_count,
    &table->pair_space, sizeof(pair_t));

  size_t number = table->pair_count++;
  pair_t* pair = &table->pairs[number];
  pair->sub = sub_number;
  pair->super = super_number;
  pair->context = context;
  pair->next = table->buckets[bucket];
  pair->users = NONE;
  pair->fail_order = NONE;
  pair->queued = false;
  pair->marked = false;
  table->buckets[bucket] = (uint32_t)number;
  return number;
}

size_t pair_table_size(pair_table_t* table)
{
  return table->pair_count;
}

size_t pair_table_node_count(pair_table_t* table)
{
  return table->node_count;
}

void pair_table_get(pair_table_t* table, size_t pair, ast_t** sub,
  ast_t** super, uint32_t* context)
{
  pony_assert(pair < table->pair_count);
  pair_t* p = &table->pairs[pair];
  *sub = table->by_number[p->sub];
  *super = table->by_number[p->super];
  *context = p->context;
}

bool pair_table_holds(pair_table_t* table, size_t pair)
{
  pony_assert(pair < table->pair_count);
  return table->pairs[pair].fail_order == NONE;
}

size_t pair_table_fail_order(pair_table_t* table, size_t pair)
{
  pony_assert(pair < table->pair_count);
  uint32_t order = table->pairs[pair].fail_order;
  return (order == NONE) ? SIZE_MAX : order;
}

void pair_table_rely(pair_table_t* table, size_t user, size_t used)
{
  pony_assert(user < table->pair_count);
  pony_assert(used < table->pair_count);
  uint32_t newest = table->pairs[used].users;

  // A check often uses the same pair a few times in a row.
  if((newest != NONE) && (table->users[newest].pair == user))
    return;

  table->users = (user_t*)grow(table->users, table->user_count,
    &table->user_space, sizeof(user_t));
  table->users[table->user_count].pair = (uint32_t)user;
  table->users[table->user_count].next = newest;
  table->pairs[used].users = (uint32_t)table->user_count++;
}

bool pair_table_next(pair_table_t* table, size_t* pair)
{
  if(table->queue_count > 0)
  {
    *pair = table->queue[--table->queue_count];
    table->pairs[*pair].queued = false;
    return true;
  }

  if(table->unchecked == table->pair_count)
    return false;

  *pair = table->unchecked++;
  return true;
}

void pair_table_fail(pair_table_t* table, size_t pair)
{
  if(!pair_table_holds(table, pair))
    return;

  table->pairs[pair].fail_order = table->fail_count++;

  for(uint32_t i = table->pairs[pair].users; i != NONE;
    i = table->users[i].next)
  {
    uint32_t number = table->users[i].pair;
    pair_t* user = &table->pairs[number];

    if(user->queued || (user->fail_order != NONE))
      continue;

    table->queue = (uint32_t*)grow(table->queue, table->queue_count,
      &table->queue_space, sizeof(uint32_t));
    table->queue[table->queue_count++] = number;
    user->queued = true;
  }
}

bool pair_table_mark(pair_table_t* table, size_t pair)
{
  pony_assert(pair < table->pair_count);
  bool marked = table->pairs[pair].marked;
  table->pairs[pair].marked = true;
  return !marked;
}
