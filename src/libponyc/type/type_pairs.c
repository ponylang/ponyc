#include "type_pairs.h"
#include "cap.h"
#include "typealias.h"
#include "typeparam.h"
#include "../../libponyrt/ds/fun.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"

struct type_pair_t
{
  ast_t* a;
  ast_t* b;
  size_t hash;
  bool equal;

  // The equal pair that was added before this one.
  type_pair_t* older;
};

// A copy of a type parameter stands for the original.
static bool same_typeparam(ast_t* a, ast_t* b, bool* result, void* env)
{
  (void)env;
  *result = (typeparam_root((ast_t*)ast_data(a)) ==
      typeparam_root((ast_t*)ast_data(b))) &&
    (type_cap(a) == type_cap(b)) && (type_eph(a) == type_eph(b)) &&
    cap_series_equal(a, b);
  return true;
}

static bool hash_typeparam(ast_t* ref, size_t* result, void* env)
{
  (void)env;
  *result = ponyint_hash_ptr(typeparam_root((ast_t*)ast_data(ref)));
  return true;
}

static const type_tree_hook_t typeparam_hook = {same_typeparam,
  hash_typeparam, NULL};

bool type_same_apart_from_copies(ast_t* a, ast_t* b)
{
  return type_same_tree_hooked(a, b, &typeparam_hook);
}

static size_t type_pair_hash(type_pair_t* p)
{
  return p->hash;
}

static bool type_pair_cmp(type_pair_t* x, type_pair_t* y)
{
  return (x->hash == y->hash) &&
    type_same_apart_from_copies(x->a, y->a) &&
    type_same_apart_from_copies(x->b, y->b);
}

static void type_pair_free(type_pair_t* p)
{
  ast_free_unattached(p->a);
  ast_free_unattached(p->b);
  POOL_FREE(type_pair_t, p);
}

DEFINE_HASHMAP(type_pair_map, type_pair_map_t, type_pair_t, type_pair_hash,
  type_pair_cmp, type_pair_free);

static size_t hash_pair(ast_t* a, ast_t* b)
{
  return ponyint_hash_size((type_tree_hash_hooked(a, &typeparam_hook) * 31) ^
    type_tree_hash_hooked(b, &typeparam_hook));
}

bool type_pairs_find(type_pairs_t* pairs, ast_t* a, ast_t* b, bool* equal)
{
  if(type_pair_map_size(&pairs->map) == 0)
    return false;

  type_pair_t key;
  key.a = a;
  key.b = b;
  key.hash = hash_pair(a, b);
  size_t index = HASHMAP_UNKNOWN;
  type_pair_t* found = type_pair_map_get(&pairs->map, &key, &index);

  if(found == NULL)
    return false;

  *equal = found->equal;
  return true;
}

void type_pairs_add(type_pairs_t* pairs, ast_t* a, ast_t* b, bool equal)
{
  type_pair_t* p = POOL_ALLOC(type_pair_t);
  p->a = ast_dup(a);
  p->b = ast_dup(b);
  p->hash = hash_pair(a, b);
  p->equal = equal;
  p->older = NULL;

  if(equal)
  {
    p->older = pairs->equal;
    pairs->equal = p;
  }

  type_pair_t* replaced = type_pair_map_put(&pairs->map, p);
  pony_assert(replaced == NULL);
  (void)replaced;
}

void type_pairs_drop_equal(type_pairs_t* pairs, type_pair_t* newest)
{
  while(pairs->equal != newest)
  {
    type_pair_t* p = pairs->equal;
    pairs->equal = p->older;
    type_pair_map_remove(&pairs->map, p);
    type_pair_free(p);
  }
}

void type_pairs_free(type_pairs_t* pairs)
{
  type_pair_map_destroy(&pairs->map);
}
