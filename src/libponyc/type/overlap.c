#include "overlap.h"
#include "reify.h"
#include "subtype.h"
#include "typealias.h"
#include "typeparam.h"
#include "../pkg/package.h"
#include "../../libponyrt/ds/fun.h"
#include "../../libponyrt/ds/hash.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <string.h>

/*
 * The engine relates two types with three relations that share one
 * substitution per top-level query:
 *
 * - REL_UNIFY: can the two types become the same type (an invariant position,
 *   such as a type argument)?
 * - REL_SUB: can the first type become a subtype of the second?
 * - REL_OVERLAP: can one runtime value have both types?
 *
 * Every type parameter is a variable, except the method type parameters of
 * the method comparisons in progress (see method_check). The substitution is
 * a union-find over the type parameters' root definitions, with a binding and
 * a list of constraints for each class. Only REL_UNIFY binds or links, and
 * only where every solution of the conjuncts checked so far must bind or link
 * the same way, so a binding never removes a solution. That is what makes
 * OVERLAP_NO a proof: each rule that returns it shows that no instantiation
 * consistent with the forced bindings satisfies the relation.
 *
 * A disjunction of two or more alternatives tries each one from the same state
 * and restores the state after each one, even after one that succeeds,
 * because no alternative is forced. A disjunction of one alternative runs it
 * without a restore: that alternative must hold, so the bindings it makes are
 * forced.
 */

typedef enum
{
  REL_UNIFY,
  REL_SUB,
  REL_OVERLAP
} rel_t;

// The most operations one query counts before it stops with
// OVERLAP_INDETERMINATE. The engine counts its own work: relation steps,
// checks of remembered results and copies of what they read, occurs-check
// visits, scans of the frames in progress, methods examined by shape, the
// nodes that the check for a type that holds no type parameter visits, the
// size of each alias reference whose unfold the engine looks up, and the
// nodes of the trees it makes and of the pairs it hashes and compares. For a
// pair that holds no type parameter, subtype.c does the work, and the engine
// counts the work that subtype.c reports after each call (see closed_sub). So
// the budget bounds the work of the whole query, except that a call of
// subtype.c runs to its end even when its work passes the budget.
//
// A query that stops at the budget gives a result that depends on how much
// work the engine needed, so it can differ between the two orders of the
// same pair, or after a change that makes the engine do more work. The
// budget is valid only for checks that act on OVERLAP_NO alone and treat
// INDETERMINATE like MAYBE: a stop can hide a "never matches" result but
// can't make one. A check that would act on INDETERMINATE, or that needs the
// same result in both orders, needs this budget reviewed before it uses the
// engine.
#define OVERLAP_BUDGET 250000

// The most calls of relate, open_walk, occurs_walk and flatten_isect that one
// query has in progress at once. Each of them goes down one level of a type,
// of an alias or of a binding, and calls itself or the others for the next
// level. A query that needs more stops with OVERLAP_INDETERMINATE, like one
// that reaches the budget. A relation step in progress holds several nested
// C calls, more than any of the other three, so this limit bounds the C stack
// that the engine takes for a query. In a debug build, 128 nested calls take
// up to about 310 KB, which fits within a 1 MB stack but not within 128 KB.
// A call of subtype.c for a pair that holds no type parameter takes more
// stack on top of that. subtype.c's guard bounds that stack only for a check
// that comes back to the same definitions with type arguments that keep
// changing. A check through a long chain of distinct definitions takes stack
// in proportion to the chain's length.
//
// libponyc checks types on ponyc's main thread, and in pony-lsp on the
// runtime's scheduler threads. On Windows, both have the 1 MB default stack.
// On other platforms, the main thread's stack size is RLIMIT_STACK. A
// scheduler thread's stack size is RLIMIT_STACK when that limit is finite and
// at least PTHREAD_STACK_MIN, and otherwise the C library's default for a new
// thread, which is 128 KB on musl.
#define OVERLAP_MAX_DEPTH 128

// One query's counts and limits. A query resets the counts and active_limit
// when it starts, so a query can't run inside another on the same thread.
// work_limit stays until a test changes it.
static __pony_thread_local bool query_running = false;
static __pony_thread_local size_t step_count = 0;
static __pony_thread_local size_t validation_count = 0;
static __pony_thread_local size_t occurs_visit_count = 0;
static __pony_thread_local size_t scan_count = 0;
static __pony_thread_local size_t node_count = 0;
static __pony_thread_local size_t work_limit = 0;
static __pony_thread_local size_t active_limit = OVERLAP_BUDGET;
static __pony_thread_local bool limit_hit = false;

// Counts n operations. Returns false once the counters together pass the
// limit.
static bool tick_n(size_t* counter, size_t n)
{
  *counter += n;

  if((step_count + validation_count + occurs_visit_count + scan_count +
    node_count) > active_limit)
    limit_hit = true;

  return !limit_hit;
}

static bool tick(size_t* counter)
{
  return tick_n(counter, 1);
}

static size_t tree_nodes(ast_t* t)
{
  size_t n = 1;

  for(ast_t* c = ast_child(t); c != NULL; c = ast_sibling(c))
    n += tree_nodes(c);

  return n;
}

// The number of type nodes in t, counting nominal types and alias references
// with their type arguments only.
static size_t type_size(ast_t* t)
{
  ast_t* children;

  switch(ast_id(t))
  {
    case TK_NOMINAL:
      children = ast_childidx(t, 2);
      break;

    case TK_TYPEALIASREF:
      children = ast_childidx(t, 1);
      break;

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    case TK_ARROW:
      children = t;
      break;

    default:
      return 1;
  }

  size_t size = 1;

  for(ast_t* c = ast_child(children); c != NULL; c = ast_sibling(c))
    size += type_size(c);

  return size;
}

// Counts the nodes of a tree the engine made.
static void count_tree(ast_t* t)
{
  if(t != NULL)
    tick_n(&node_count, tree_nodes(t));
}

static void* grow(void* p, size_t* cap, size_t len, size_t elem)
{
  if(len < *cap)
    return p;

  size_t new_cap = (*cap == 0) ? 8 : (*cap * 2);
  p = ponyint_pool_realloc_size(*cap * elem, new_cap * elem, p);
  *cap = new_cap;
  return p;
}

// A class of the union-find. Only a root's binding and constraints count.
typedef struct node_t node_t;

// A part of a node that a step read: its link or its binding.
typedef struct read_key_t
{
  node_t* node;
  bool binding;
} read_key_t;

struct node_t
{
  ast_t* def;
  node_t* parent;
  ast_t* binding;
  ast_t** cons;
  size_t cons_len;
  size_t cons_cap;
  size_t rank;

  // Each version changes to a fresh value from a counter when the part of
  // the node it covers changes, and goes back to the old value when the trail
  // restores the change. The counter never repeats a value within a query,
  // so two equal versions mean the same state of that part. The link version
  // covers the parent, the rank and the constraints, which a link changes.
  // The binding version covers the binding.
  size_t link_version;
  size_t binding_version;

  // What a read set records for a read of this node's link or binding.
  read_key_t link_key;
  read_key_t binding_key;
};

static size_t node_hash(node_t* n)
{
  return ponyint_hash_ptr(n->def);
}

static bool node_cmp(node_t* a, node_t* b)
{
  return a->def == b->def;
}

static void node_free(node_t* n)
{
  if(n->cons != NULL)
    ponyint_pool_free_size(n->cons_cap * sizeof(ast_t*), n->cons);

  POOL_FREE(node_t, n);
}

DECLARE_HASHMAP(overlap_nodes, overlap_nodes_t, node_t);
DEFINE_HASHMAP(overlap_nodes, overlap_nodes_t, node_t, node_hash, node_cmp,
  node_free);

static size_t key_version(read_key_t* k)
{
  return k->binding ? k->node->binding_version : k->node->link_version;
}

static size_t reads_hash(read_key_t* k)
{
  return ponyint_hash_ptr(k);
}

static bool reads_cmp(read_key_t* a, read_key_t* b)
{
  return a == b;
}

DECLARE_HASHMAP(overlap_reads, overlap_reads_t, read_key_t);
DEFINE_HASHMAP(overlap_reads, overlap_reads_t, read_key_t, reads_hash,
  reads_cmp, NULL);

typedef struct read_t
{
  read_key_t* key;
  size_t version;
} read_t;

// A frame in progress that a result depends on: its position on the stack and
// the number its push was given. A later frame at the same position has
// another number.
typedef struct dep_t
{
  size_t index;
  size_t gen;
} dep_t;

typedef struct query_t query_t;

#define NO_FRAME ((size_t)-1)

typedef struct memo_entry_t memo_entry_t;

struct memo_entry_t
{
  size_t hash;
  rel_t rel;
  ast_t* a;
  ast_t* b;
  overlap_t result;
  read_t* reads;
  size_t count;

  // The frames in progress the result depends on, in stack order. The entry
  // holds only while the last of them is still on the stack.
  dep_t* deps;
  size_t dep_count;

  // Whether a and b are copies that the entry owns.
  bool owns_keys;

  // The frame whose list of dependents holds the entry, and the entry's
  // position in that list, or NO_FRAME for an entry with no frames.
  size_t list_frame;
  size_t list_pos;

  // Set only in a lookup key: the query whose method type parameters in
  // progress the key's types are compared with.
  query_t* query;

  // Set only in a key that removes this stored entry.
  memo_entry_t* exact;
};

DECLARE_HASHMAP(overlap_memo, overlap_memo_t, memo_entry_t);

// The frames in progress with one relation and one pair of heads, oldest
// first. A type's head is what head_of gives: the definition of a nominal
// type, the root definition of a type parameter, one value each for unions,
// intersections and tuples, and one value for every other kind of type. For
// REL_UNIFY the pair of heads has no order.
typedef struct bucket_t
{
  rel_t rel;
  const void* head_a;
  const void* head_b;
  size_t* frames;
  size_t len;
  size_t cap;
} bucket_t;

static size_t bucket_hash(bucket_t* b)
{
  size_t ha = ponyint_hash_ptr(b->head_a);
  size_t hb = ponyint_hash_ptr(b->head_b);

  // `ha ^ hb` alone would give every pair of equal heads the same hash.
  if(b->rel == REL_UNIFY)
    return ponyint_hash_size((ha + hb) ^ (ha * hb) ^ (size_t)b->rel);

  return ponyint_hash_size(ha ^ (hb * 31) ^ (size_t)b->rel);
}

static bool bucket_cmp(bucket_t* a, bucket_t* b)
{
  if(a->rel != b->rel)
    return false;

  if((a->head_a == b->head_a) && (a->head_b == b->head_b))
    return true;

  return (a->rel == REL_UNIFY) && (a->head_a == b->head_b) &&
    (a->head_b == b->head_a);
}

static void bucket_free(bucket_t* b)
{
  if(b->frames != NULL)
    ponyint_pool_free_size(b->cap * sizeof(size_t), b->frames);

  POOL_FREE(bucket_t, b);
}

DECLARE_HASHMAP(overlap_buckets, overlap_buckets_t, bucket_t);
DEFINE_HASHMAP(overlap_buckets, overlap_buckets_t, bucket_t, bucket_hash,
  bucket_cmp, bucket_free);

typedef struct tree_list_t
{
  ast_t** trees;
  size_t len;
  size_t cap;
} tree_list_t;

static void tree_list_add(tree_list_t* list, ast_t* tree)
{
  list->trees = (ast_t**)grow(list->trees, &list->cap, list->len,
    sizeof(ast_t*));
  list->trees[list->len++] = tree;
}

static void tree_list_free(tree_list_t* list)
{
  for(size_t i = 0; i < list->len; i++)
  {
    if(list->trees[i] != NULL)
      ast_free_unattached(list->trees[i]);
  }

  if(list->trees != NULL)
    ponyint_pool_free_size(list->cap * sizeof(ast_t*), list->trees);

  memset(list, 0, sizeof(tree_list_t));
}

// A relation step in progress. A step that meets a pair already in progress
// with the same relation, which this file calls a revisit, assumes the pair
// holds and gives OVERLAP_MAYBE.
typedef struct frame_t
{
  rel_t rel;
  ast_t* a;
  ast_t* b;
  size_t size;
  bucket_t* bucket;
  size_t gen;
  size_t trail_start;

  // The frames below this one that its result depends on, through a revisit,
  // the guard or a remembered result: their indices, ascending.
  size_t* deps;
  size_t dep_len;
  size_t dep_cap;

  // The parts of union-find nodes that this frame, and every frame that has
  // finished inside it, read. NULL until the first read.
  overlap_reads_t* reads;

  // The trees made while this frame was the innermost one.
  tree_list_t trees;

  // The remembered results whose deepest frame is this one.
  memo_entry_t** dependents;
  size_t dependents_len;
  size_t dependents_cap;
} frame_t;

typedef enum
{
  TRAIL_BIND,
  TRAIL_LINK,
  TRAIL_LINK_VERSION,
  TRAIL_BINDING_VERSION
} trail_kind_t;

// A change to `node` that a restore undoes, with what it needs to undo it.
typedef struct trail_t
{
  trail_kind_t kind;
  node_t* node;

  union
  {
    // TRAIL_LINK: the root that `node` was linked to, and the root's rank
    // and number of constraints before the link.
    struct
    {
      node_t* root;
      size_t rank;
      size_t cons_len;
    } link;

    // TRAIL_LINK_VERSION and TRAIL_BINDING_VERSION: the version before the
    // change.
    size_t version;
  } old;
} trail_t;

static size_t owned_hash(ast_t* root)
{
  return ponyint_hash_ptr(root);
}

static bool owned_cmp(ast_t* a, ast_t* b)
{
  return a == b;
}

DECLARE_HASHMAP(overlap_owned, overlap_owned_t, ast_t);
DEFINE_HASHMAP(overlap_owned, overlap_owned_t, ast_t, owned_hash, owned_cmp,
  NULL);

// Whether some method of the providers, which are nominal types with these
// definitions, can satisfy each method of the interface `super_def` by the
// checks that compare no types (see structural).
typedef struct avail_t
{
  ast_t* super_def;
  ast_t** defs;
  size_t len;
  bool available;
} avail_t;

static size_t avail_hash(avail_t* e)
{
  size_t h = ponyint_hash_ptr(e->super_def);

  for(size_t i = 0; i < e->len; i++)
    h = (h * 31) + ponyint_hash_ptr(e->defs[i]);

  return ponyint_hash_size(h);
}

static bool avail_cmp(avail_t* a, avail_t* b)
{
  if((a->super_def != b->super_def) || (a->len != b->len))
    return false;

  for(size_t i = 0; i < a->len; i++)
  {
    if(a->defs[i] != b->defs[i])
      return false;
  }

  return true;
}

static void avail_free(avail_t* e)
{
  if(e->defs != NULL)
    ponyint_pool_free_size(e->len * sizeof(ast_t*), e->defs);

  POOL_FREE(avail_t, e);
}

DECLARE_HASHMAP(overlap_avail, overlap_avail_t, avail_t);
DEFINE_HASHMAP(overlap_avail, overlap_avail_t, avail_t, avail_hash,
  avail_cmp, avail_free);

// subtype.c's result for a pair that holds no type parameter.
typedef struct closed_entry_t
{
  size_t hash;
  ast_t* a;
  ast_t* b;
  overlap_t result;

  // Whether a and b are copies that the entry owns.
  bool owns_keys;
} closed_entry_t;

static size_t closed_entry_hash(closed_entry_t* e)
{
  return e->hash;
}

static bool closed_entry_cmp(closed_entry_t* a, closed_entry_t* b)
{
  return (a->hash == b->hash) && type_same_tree(a->a, b->a) &&
    type_same_tree(a->b, b->b);
}

static void closed_entry_free(closed_entry_t* e)
{
  if(e->owns_keys)
  {
    ast_free_unattached(e->a);
    ast_free_unattached(e->b);
  }

  POOL_FREE(closed_entry_t, e);
}

DECLARE_HASHMAP(overlap_closed, overlap_closed_t, closed_entry_t);
DEFINE_HASHMAP(overlap_closed, overlap_closed_t, closed_entry_t,
  closed_entry_hash, closed_entry_cmp, closed_entry_free);

// A set of alias unfolds, by their position in the query's list.
typedef struct unfold_set_t
{
  uint8_t* seen;
  size_t cap;
} unfold_set_t;

// Marks the unfold at `index`. Returns false if it was already marked.
static bool unfold_set_add(unfold_set_t* set, size_t index)
{
  if(index >= set->cap)
  {
    size_t new_cap = (set->cap == 0) ? 16 : set->cap;

    while(new_cap <= index)
      new_cap *= 2;

    set->seen = (uint8_t*)ponyint_pool_realloc_size(set->cap, new_cap,
      set->seen);
    memset(set->seen + set->cap, 0, new_cap - set->cap);
    set->cap = new_cap;
  }

  if(set->seen[index] != 0)
    return false;

  set->seen[index] = 1;
  return true;
}

static bool unfold_set_has(unfold_set_t* set, size_t index)
{
  return (index < set->cap) && (set->seen[index] != 0);
}

static void unfold_set_free(unfold_set_t* set)
{
  if(set->seen != NULL)
    ponyint_pool_free_size(set->cap, set->seen);
}

// The substitution, the remembered results and the stack of an open query.
typedef struct ctx_t
{
  overlap_nodes_t nodes;

  trail_t* trail;
  size_t trail_len;
  size_t trail_cap;
  size_t next_version;

  overlap_memo_t memo;
  overlap_buckets_t buckets;

  // The trees that frames in progress keep.
  overlap_owned_t owned;

  frame_t* frames;
  size_t frame_len;
  size_t frame_cap;
  size_t next_gen;
} ctx_t;

struct query_t
{
  pass_opt_t* opt;
  ctx_t* ctx;

  // Both types are closed (see closed), so no step needs the substitution,
  // the memo or the stack.
  bool closed;

  // The roots of the method type parameters of the method comparisons in
  // progress. The engine never binds or links them (see method_check).
  ast_t** opaque;
  size_t opaque_len;
  size_t opaque_cap;

  // Trees that stay until the query ends: the stripped inputs, the
  // constraints of the union-find nodes, and the trees of frames that
  // finished with bindings that point into them.
  tree_list_t trees;

  // Every alias unfold of the query, kept until it ends. unfold_index maps
  // each distinct alias reference to its position in this list and to
  // whether its body held `^` (see unfold).
  tree_list_t unfolds;
  alias_memo_t* unfold_index;

  // The unfolds whose expansion open_walk found to hold a type parameter, an
  // arrow or `^`, which no later step of the query changes.
  unfold_set_t open_unfolds;

  // The results of structural's check for missing methods, and of subtype.c
  // for pairs that hold no type parameter. NULL until first used.
  overlap_avail_t* avail;
  overlap_closed_t* closed_results;

  // The calls of relate, open_walk, occurs_walk and flatten_isect in
  // progress (see OVERLAP_MAX_DEPTH).
  size_t depth;
};

// Starts a call that counts toward OVERLAP_MAX_DEPTH. At the limit, the query
// stops, and the caller returns at once without the call.
static bool depth_enter(query_t* q)
{
  if(q->depth == OVERLAP_MAX_DEPTH)
  {
    limit_hit = true;
    return false;
  }

  q->depth++;
  return true;
}

static bool is_opaque_root(query_t* q, ast_t* root)
{
  for(size_t i = 0; i < q->opaque_len; i++)
  {
    if(q->opaque[i] == root)
      return true;
  }

  return false;
}

static bool is_opaque_ref(query_t* q, ast_t* ref)
{
  ast_t* def = (ast_t*)ast_data(ref);
  return (def != NULL) && is_opaque_root(q, typeparam_root(def));
}

// Remembered results compare the method type parameters of the comparisons
// in progress as one type, which a stored key holds as a reference whose data
// is this placeholder. Such a type parameter has no union-find node, so a
// relation step that reaches one gives OVERLAP_MAYBE, and the occurs check
// counts it as a flexible occurrence, without looking at which one it is or
// at its constraint. No binding names one, because unify_var binds no term
// with a flexible occurrence, and no link joins one. So a NO found for a pair
// is a proof for every pair that differs from it only in which of these type
// parameters it names, or in whether two of its positions name the same one.
// The two pairs can still meet different revisits, because a revisit compares
// exact trees, but a revisit only makes a result more permissive.
static int opaque_placeholder;

static bool is_placeholder(ast_t* ref)
{
  return ast_data(ref) == (void*)&opaque_placeholder;
}

// A stored key holds the placeholder for each method type parameter that was
// in progress when it was stored. A placeholder in the stored key matches a
// reference in the probe, from the current step, to any method type
// parameter now in progress, and nothing else; such a reference in the probe
// matches only a placeholder. Only the memo's key functions read a stored
// key, so no other code meets the placeholder.
static bool key_ref_same(ast_t* stored, ast_t* probe, bool* result, void* env)
{
  query_t* q = (query_t*)env;
  bool placeholder = is_placeholder(stored);
  bool opaque = is_opaque_ref(q, probe);

  if(!placeholder && !opaque)
    return false;

  *result = placeholder && opaque;
  return true;
}

static bool key_ref_hash(ast_t* ref, size_t* result, void* env)
{
  query_t* q = (query_t*)env;

  if(!is_placeholder(ref) && !is_opaque_ref(q, ref))
    return false;

  *result = ponyint_hash_ptr(&opaque_placeholder);
  return true;
}

static type_tree_hook_t key_hook(query_t* q)
{
  type_tree_hook_t hook = {key_ref_same, key_ref_hash, q};
  return hook;
}

static size_t key_hash(query_t* q, ast_t* t)
{
  type_tree_hook_t hook = key_hook(q);
  return type_tree_hash_hooked(t, &hook);
}

// Whether the probe type, from the current step, matches the stored key type.
static bool key_same(query_t* q, ast_t* stored, ast_t* probe)
{
  type_tree_hook_t hook = key_hook(q);
  return type_same_tree_hooked(stored, probe, &hook);
}

static void placeholders_in_place(query_t* q, ast_t* t)
{
  if((ast_id(t) == TK_TYPEPARAMREF) && is_opaque_ref(q, t))
  {
    ast_setdata(t, (void*)&opaque_placeholder);
    return;
  }

  for(ast_t* c = ast_child(t); c != NULL; c = ast_sibling(c))
    placeholders_in_place(q, c);
}

static bool has_opaque_ref(query_t* q, ast_t* t)
{
  if((ast_id(t) == TK_TYPEPARAMREF) && is_opaque_ref(q, t))
    return true;

  for(ast_t* c = ast_child(t); c != NULL; c = ast_sibling(c))
  {
    if(has_opaque_ref(q, c))
      return true;
  }

  return false;
}

// A copy of a key type with the placeholder for each method type parameter in
// progress, which the memo owns.
static ast_t* key_copy(query_t* q, ast_t* t)
{
  ast_t* copy = ast_dup(t);
  placeholders_in_place(q, copy);
  count_tree(copy);
  return copy;
}

// REL_UNIFY is symmetric, so both orders of a pair share one key.
static size_t pair_hash(query_t* q, rel_t rel, ast_t* a, ast_t* b)
{
  size_t ha = key_hash(q, a);
  size_t hb = key_hash(q, b);

  if(rel == REL_UNIFY)
    return ponyint_hash_size((ha ^ hb) + (ha * hb) + (size_t)rel);

  return ponyint_hash_size((ha * 31) ^ (hb * 7) ^ (size_t)rel);
}

static size_t memo_hash(memo_entry_t* e)
{
  return e->hash;
}

// A lookup passes its key first. Growing the map and moving entries during an
// insert compare two stored entries, which are distinct, so exact trees
// decide.
static bool memo_cmp(memo_entry_t* probe, memo_entry_t* stored)
{
  if(probe->exact != NULL)
    return probe->exact == stored;

  query_t* q = probe->query;
  pony_assert(stored->query == NULL);

  if((probe->hash != stored->hash) || (probe->rel != stored->rel))
    return false;

  if(q == NULL)
    return type_same_tree(stored->a, probe->a) &&
      type_same_tree(stored->b, probe->b);

  if(key_same(q, stored->a, probe->a) && key_same(q, stored->b, probe->b))
    return true;

  return (probe->rel == REL_UNIFY) && key_same(q, stored->a, probe->b) &&
    key_same(q, stored->b, probe->a);
}

static void memo_free(memo_entry_t* e)
{
  if(e->reads != NULL)
    ponyint_pool_free_size(e->count * sizeof(read_t), e->reads);

  if(e->deps != NULL)
    ponyint_pool_free_size(e->dep_count * sizeof(dep_t), e->deps);

  if(e->owns_keys)
  {
    ast_free_unattached(e->a);
    ast_free_unattached(e->b);
  }

  POOL_FREE(memo_entry_t, e);
}

DEFINE_HASHMAP(overlap_memo, overlap_memo_t, memo_entry_t, memo_hash,
  memo_cmp, memo_free);

static ctx_t* ctx_get(query_t* q)
{
  if(q->ctx != NULL)
    return q->ctx;

  ctx_t* ctx = POOL_ALLOC(ctx_t);
  memset(ctx, 0, sizeof(ctx_t));
  overlap_nodes_init(&ctx->nodes, 8);
  overlap_memo_init(&ctx->memo, 32);
  overlap_buckets_init(&ctx->buckets, 16);
  overlap_owned_init(&ctx->owned, 16);
  ctx->next_version = 1;
  q->ctx = ctx;
  return ctx;
}

static void ctx_free(ctx_t* ctx)
{
  if(ctx == NULL)
    return;

  pony_assert(ctx->frame_len == 0);

  overlap_nodes_destroy(&ctx->nodes);
  overlap_memo_destroy(&ctx->memo);
  overlap_buckets_destroy(&ctx->buckets);
  overlap_owned_destroy(&ctx->owned);

  if(ctx->trail != NULL)
    ponyint_pool_free_size(ctx->trail_cap * sizeof(trail_t), ctx->trail);

  if(ctx->frames != NULL)
    ponyint_pool_free_size(ctx->frame_cap * sizeof(frame_t), ctx->frames);

  POOL_FREE(ctx_t, ctx);
}

static void query_free(query_t* q)
{
  pony_assert(q->opaque_len == 0);
  ctx_free(q->ctx);
  tree_list_free(&q->trees);
  tree_list_free(&q->unfolds);

  if(q->unfold_index != NULL)
    alias_memo_free(q->unfold_index);

  unfold_set_free(&q->open_unfolds);

  if(q->avail != NULL)
  {
    overlap_avail_destroy(q->avail);
    POOL_FREE(overlap_avail_t, q->avail);
  }

  if(q->closed_results != NULL)
  {
    overlap_closed_destroy(q->closed_results);
    POOL_FREE(overlap_closed_t, q->closed_results);
  }

  if(q->opaque != NULL)
    ponyint_pool_free_size(q->opaque_cap * sizeof(ast_t*), q->opaque);
}

// Keeps a tree the engine made, and counts its nodes. The tree stays until
// the innermost frame in progress ends, or until the query ends when no frame
// is in progress. The substitution and the frames point into it, so freeing
// it earlier would let the pool allocator give its memory to another tree
// that a stale pointer would then match.
//
// Every tree the engine makes goes through keep(), or into q->trees,
// q->unfolds or a frame's list directly, and stays until the query or that
// frame ends. closed_sub and the remembered results store pointers to their
// keys, and copy a key only when frame_owned finds its tree in a frame's
// list. A tree that the engine freed in any other way could leave a stored
// key pointing to freed memory.
static ast_t* keep(query_t* q, ast_t* ast)
{
  if(ast == NULL)
    return NULL;

  count_tree(ast);
  ctx_t* ctx = q->ctx;

  if((ctx == NULL) || (ctx->frame_len == 0))
  {
    tree_list_add(&q->trees, ast);
    return ast;
  }

  tree_list_add(&ctx->frames[ctx->frame_len - 1].trees, ast);
  overlap_owned_put(&ctx->owned, ast);
  return ast;
}

// Whether a frame in progress keeps the tree that t is part of, so that the
// tree can be freed before the query ends.
static bool frame_owned(ctx_t* ctx, ast_t* t)
{
  while(ast_parent(t) != NULL)
    t = ast_parent(t);

  size_t index = HASHMAP_UNKNOWN;
  return overlap_owned_get(&ctx->owned, t, &index) != NULL;
}

// `^` inside type arguments doesn't change which runtime types match, so every
// type the relations see has it removed. `!` stays: on `iso` and `trn` it
// changes the capability, as `String iso!` is `String tag`. An alias reference
// is a leaf here apart from its type arguments and its own `^`: its unfolded
// body is stripped when a relation unfolds it.
static bool has_eph(ast_t* t);

static bool children_have_eph(ast_t* t)
{
  for(ast_t* c = ast_child(t); c != NULL; c = ast_sibling(c))
  {
    if(has_eph(c))
      return true;
  }

  return false;
}

static bool has_eph(ast_t* t)
{
  switch(ast_id(t))
  {
    case TK_NOMINAL:
      return (ast_id(ast_childidx(t, 4)) == TK_EPHEMERAL) ||
        children_have_eph(ast_childidx(t, 2));

    case TK_TYPEPARAMREF:
      return ast_id(ast_childidx(t, 2)) == TK_EPHEMERAL;

    case TK_TYPEALIASREF:
      return (ast_id(ast_childidx(t, 3)) == TK_EPHEMERAL) ||
        children_have_eph(ast_childidx(t, 1));

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    case TK_ARROW:
      return children_have_eph(t);

    default:
      return false;
  }
}

static void strip_in_place(ast_t* t);

static void strip_children(ast_t* t)
{
  for(ast_t* c = ast_child(t); c != NULL; c = ast_sibling(c))
    strip_in_place(c);
}

static void strip_eph(ast_t* eph)
{
  if(ast_id(eph) == TK_EPHEMERAL)
    ast_setid(eph, TK_NONE);
}

static void strip_in_place(ast_t* t)
{
  switch(ast_id(t))
  {
    case TK_NOMINAL:
      strip_eph(ast_childidx(t, 4));
      strip_children(ast_childidx(t, 2));
      break;

    case TK_TYPEPARAMREF:
      strip_eph(ast_childidx(t, 2));
      break;

    case TK_TYPEALIASREF:
      strip_eph(ast_childidx(t, 3));
      strip_children(ast_childidx(t, 1));
      break;

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    case TK_ARROW:
      strip_children(t);
      break;

    default: {}
  }
}

// A stripped copy of t, or NULL when t has nothing to strip.
static ast_t* strip_copy(ast_t* t)
{
  if((t == NULL) || !has_eph(t))
    return NULL;

  ast_t* copy = ast_dup(t);
  strip_in_place(copy);
  return copy;
}

static ast_t* strip(query_t* q, ast_t* t)
{
  ast_t* copy = strip_copy(t);
  return (copy == NULL) ? t : keep(q, copy);
}

// Removes `^` from the parameter and result types of a method the engine
// made.
static void strip_signature(ast_t* method)
{
  for(ast_t* p = ast_child(ast_childidx(method, 3)); p != NULL;
    p = ast_sibling(p))
    strip_in_place(ast_childidx(p, 1));

  strip_in_place(ast_childidx(method, 4));
}

// The unfold of an alias reference, with `^` removed, made once for each
// distinct reference in an open query. Sets *index to the unfold's position
// in the query's list, and *eph to whether the body held `^` before the
// removal. A closed query unfolds only the aliases at the head of the types
// it decomposes, and gives each nominal type to subtype.c whole, so it
// doesn't meet a recursive alias and needs neither.
static ast_t* unfold(query_t* q, ast_t* ref, size_t* index, bool* eph)
{
  const void* known;

  if(q->closed)
  {
    pony_assert((index == NULL) && (eph == NULL));
    ast_t* body = typealias_unfold(ref);

    if((body != NULL) && has_eph(body))
      strip_in_place(body);

    count_tree(body);
    tree_list_add(&q->unfolds, body);
    return body;
  }

  if(q->unfold_index == NULL)
    q->unfold_index = alias_memo_create();

  // The memo holds the position plus one, shifted left by one, with the
  // lowest bit set when the body held `^`.
  size_t i;
  bool had_eph;

  if(alias_memo_get(q->unfold_index, ref, &known))
  {
    size_t value = (size_t)(uintptr_t)known;
    i = (value >> 1) - 1;
    had_eph = (value & 1) != 0;
  } else {
    ast_t* body = typealias_unfold(ref);
    had_eph = (body != NULL) && has_eph(body);

    if(had_eph)
      strip_in_place(body);

    count_tree(body);
    i = q->unfolds.len;
    tree_list_add(&q->unfolds, body);
    alias_memo_put(q->unfold_index, ref,
      (const void*)(uintptr_t)(((i + 1) << 1) | (had_eph ? 1 : 0)));
  }

  if(index != NULL)
    *index = i;

  if(eph != NULL)
    *eph = had_eph;

  return q->unfolds.trees[i];
}

// The type with aliases at its head unfolded and arrows replaced by their
// right side. Capabilities don't matter here, so an arrow is the type on its
// right. NULL if an unfold fails.
static ast_t* norm(query_t* q, ast_t* t)
{
  while(t != NULL)
  {
    switch(ast_id(t))
    {
      case TK_TYPEALIASREF:
        t = unfold(q, t, NULL, NULL);
        break;

      case TK_ARROW:
        t = ast_childidx(t, 1);
        break;

      default:
        return t;
    }
  }

  return NULL;
}

// Whether t is made only of nominal types, unions, intersections and tuples.
static bool plain(ast_t* t)
{
  switch(ast_id(t))
  {
    case TK_NOMINAL:
      t = ast_childidx(t, 2);
      break;

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      break;

    default:
      return false;
  }

  for(ast_t* c = ast_child(t); c != NULL; c = ast_sibling(c))
  {
    if(!plain(c))
      return false;
  }

  return true;
}

static bool open_walk(query_t* q, ast_t* t, unfold_set_t* seen);

// Counts each node it visits, and the size of each alias reference, which
// finding its unfold hashes. At a limit, t counts as open.
static bool open_walk_impl(query_t* q, ast_t* t, unfold_set_t* seen)
{
  if(!tick(&node_count))
    return true;

  switch(ast_id(t))
  {
    case TK_NOMINAL:
      t = ast_childidx(t, 2);
      break;

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      break;

    case TK_TYPEALIASREF:
    {
      if(!tick_n(&node_count, type_size(t)))
        return true;

      // subtype.c unfolds the alias itself, so it would meet a `^` that the
      // engine removes from the body, and compare `String iso^` with
      // `String iso` as different types. Such an alias counts as open, so
      // the relations unfold it instead.
      size_t index = 0;
      bool eph = false;
      ast_t* body = unfold(q, t, &index, &eph);

      if((body == NULL) || eph || unfold_set_has(&q->open_unfolds, index))
        return true;

      // Each distinct reference needs one visit. Marking it before the walk
      // also ends the walk where a reference recurs into itself.
      if(!unfold_set_add(seen, index))
        return false;

      // An open result is final even when the walk met a reference in
      // progress, which it took as closed. A closed result isn't, so only
      // open results are kept.
      if(!open_walk(q, body, seen))
        return false;

      unfold_set_add(&q->open_unfolds, index);
      return true;
    }

    default:
      // A type parameter, an arrow and every other kind of type make t open.
      return true;
  }

  for(ast_t* c = ast_child(t); c != NULL; c = ast_sibling(c))
  {
    if(open_walk(q, c, seen))
      return true;
  }

  return false;
}

static bool open_walk(query_t* q, ast_t* t, unfold_set_t* seen)
{
  if(!depth_enter(q))
    return true;

  bool open = open_walk_impl(q, t, seen);
  q->depth--;
  return open;
}

// Whether t, with its aliases expanded, is made only of nominal types,
// unions, intersections and tuples, with no `^` in an alias body. subtype.c
// can then decide it alone: it holds no type parameter, and no arrow, whose
// left side needs the method it belongs to.
static bool closed(query_t* q, ast_t* t)
{
  if(plain(t))
    return true;

  unfold_set_t seen;
  memset(&seen, 0, sizeof(unfold_set_t));
  bool open = open_walk(q, t, &seen);
  unfold_set_free(&seen);
  return !open;
}

static void record_read(ctx_t* ctx, read_key_t* k)
{
  if(ctx->frame_len == 0)
    return;

  frame_t* f = &ctx->frames[ctx->frame_len - 1];

  if(f->reads == NULL)
  {
    f->reads = POOL_ALLOC(overlap_reads_t);
    overlap_reads_init(f->reads, 8);
  }

  size_t index = HASHMAP_UNKNOWN;

  if(overlap_reads_get(f->reads, k, &index) == NULL)
    overlap_reads_putindex(f->reads, k, index);
}

// A step reads a node's link wherever it follows the node's parent or uses
// the node's constraints, and a root's binding wherever it uses the binding,
// including to find that there is none. A step that only compares two
// classes reads links alone, so a bind elsewhere in either class doesn't
// make a remembered result of that step stale.
static void read_node(ctx_t* ctx, node_t* n)
{
  record_read(ctx, &n->link_key);
}

static ast_t* binding_of(ctx_t* ctx, node_t* root)
{
  record_read(ctx, &root->binding_key);
  return root->binding;
}

// The union-find node of the type parameter that ref refers to, or NULL if
// ref has no definition or is a method type parameter in progress.
//
// The node is keyed by the type parameter's root definition and uses the
// root's constraint. Inside an `iftype`, a reference can refer to a narrowed
// copy whose constraint is narrower; the root's constraint admits every type
// the narrowed one does, so using it can only turn a NO into a MAYBE.
static node_t* node_of(query_t* q, ast_t* ref)
{
  ast_t* def = (ast_t*)ast_data(ref);

  if(def == NULL)
    return NULL;

  def = typeparam_root(def);

  if(is_opaque_root(q, def))
    return NULL;

  ctx_t* ctx = ctx_get(q);
  node_t key;
  key.def = def;
  size_t index = HASHMAP_UNKNOWN;
  node_t* n = overlap_nodes_get(&ctx->nodes, &key, &index);

  if(n != NULL)
    return n;

  n = POOL_ALLOC(node_t);
  memset(n, 0, sizeof(node_t));
  n->def = def;
  n->link_key.node = n;
  n->binding_key.node = n;
  n->binding_key.binding = true;
  overlap_nodes_putindex(&ctx->nodes, n, index);

  ast_t* constraint = ast_childidx(def, 1);

  // An unconstrained type parameter's constraint refers to the parameter
  // itself, which says nothing.
  bool self = (ast_id(constraint) == TK_TYPEPARAMREF) &&
    (ast_data(constraint) != NULL) &&
    (typeparam_root((ast_t*)ast_data(constraint)) == def);

  if((ast_id(constraint) != TK_NONE) && !self)
  {
    // The node lives until the query ends, and so must its constraint.
    ast_t* stripped = strip_copy(constraint);

    if(stripped != NULL)
    {
      count_tree(stripped);
      tree_list_add(&q->trees, stripped);
    } else {
      stripped = constraint;
    }

    n->cons = (ast_t**)grow(n->cons, &n->cons_cap, 0, sizeof(ast_t*));
    n->cons[n->cons_len++] = stripped;
  }

  return n;
}

// Every node on the path is part of what the current frame read, including
// a node that a later bind or link changes.
static node_t* find(ctx_t* ctx, node_t* n)
{
  read_node(ctx, n);

  while(n->parent != NULL)
  {
    n = n->parent;
    read_node(ctx, n);
  }

  return n;
}

static trail_t* trail_push(ctx_t* ctx, trail_kind_t kind, node_t* node)
{
  ctx->trail = (trail_t*)grow(ctx->trail, &ctx->trail_cap, ctx->trail_len,
    sizeof(trail_t));
  trail_t* e = &ctx->trail[ctx->trail_len++];
  e->kind = kind;
  e->node = node;
  return e;
}

static void touch(ctx_t* ctx, node_t* n, bool binding)
{
  size_t* version = binding ? &n->binding_version : &n->link_version;
  trail_t* e = trail_push(ctx,
    binding ? TRAIL_BINDING_VERSION : TRAIL_LINK_VERSION, n);
  e->old.version = *version;
  *version = ctx->next_version++;
}

static void uf_bind(ctx_t* ctx, node_t* root, ast_t* type)
{
  pony_assert((root->parent == NULL) && (root->binding == NULL));
  trail_push(ctx, TRAIL_BIND, root);
  root->binding = type;
  touch(ctx, root, true);
}

// The package's qualified name, which is the same on every machine, or "".
static const char* def_package(ast_t* def)
{
  ast_t* module = ast_nearest(def, TK_MODULE);

  if((module == NULL) || (ast_data(module) == NULL))
    return "";

  return module_qualified_name(module);
}

// The definition's file, or "".
static const char* def_file(ast_t* def)
{
  source_t* source = ast_source(def);

  if((source == NULL) || (source->file == NULL))
    return "";

  return source->file;
}

// Whether definition a comes before definition b in the source: by package,
// file, line, position and then name. Files are compared only within one
// package, whose files share a directory, so the comparison depends only on
// their names and the order is the same on every machine.
static bool def_before(ast_t* a, ast_t* b)
{
  int c = strcmp(def_package(a), def_package(b));

  if(c != 0)
    return c < 0;

  c = strcmp(def_file(a), def_file(b));

  if(c != 0)
    return c < 0;

  if(ast_line(a) != ast_line(b))
    return ast_line(a) < ast_line(b);

  if(ast_pos(a) != ast_pos(b))
    return ast_pos(a) < ast_pos(b);

  return strcmp(ast_name(ast_child(a)), ast_name(ast_child(b))) < 0;
}

// Whether root a, rather than root b, stays the root when two roots of equal
// rank are linked. The root's binding stands for the class, so a binding that
// holds no type parameter wins: subtype.c compares it exactly. Otherwise the
// definition that comes first in the source wins. Neither the order of the
// query's types nor where the nodes are in memory changes the choice.
static bool prefer_root(query_t* q, node_t* a, node_t* b)
{
  ast_t* ba = binding_of(q->ctx, a);
  ast_t* bb = binding_of(q->ctx, b);
  bool ca = (ba != NULL) && closed(q, ba);
  bool cb = (bb != NULL) && closed(q, bb);

  if(ca != cb)
    return ca;

  return !def_before(b->def, a->def);
}

// Links two roots, by rank and without path compression, so that the trail
// can undo every link.
static node_t* uf_link(query_t* q, node_t* a, node_t* b)
{
  ctx_t* ctx = q->ctx;
  pony_assert((a->parent == NULL) && (b->parent == NULL) && (a != b));
  node_t* child = b;
  node_t* root = a;

  if((a->rank < b->rank) || ((a->rank == b->rank) && !prefer_root(q, a, b)))
  {
    child = a;
    root = b;
  }

  trail_t* e = trail_push(ctx, TRAIL_LINK, child);
  e->old.link.root = root;
  e->old.link.rank = root->rank;
  e->old.link.cons_len = root->cons_len;
  child->parent = root;

  if(root->rank == child->rank)
    root->rank++;

  for(size_t i = 0; i < child->cons_len; i++)
  {
    root->cons = (ast_t**)grow(root->cons, &root->cons_cap, root->cons_len,
      sizeof(ast_t*));
    root->cons[root->cons_len++] = child->cons[i];
  }

  touch(ctx, child, false);
  touch(ctx, root, false);
  return root;
}

static size_t mark(query_t* q)
{
  return (q->ctx == NULL) ? 0 : q->ctx->trail_len;
}

static void rollback(query_t* q, size_t to)
{
  ctx_t* ctx = q->ctx;

  if(ctx == NULL)
    return;

  while(ctx->trail_len > to)
  {
    trail_t* e = &ctx->trail[--ctx->trail_len];

    switch(e->kind)
    {
      case TRAIL_LINK_VERSION:
        e->node->link_version = e->old.version;
        break;

      case TRAIL_BINDING_VERSION:
        e->node->binding_version = e->old.version;
        break;

      case TRAIL_BIND:
        e->node->binding = NULL;
        break;

      case TRAIL_LINK:
        e->node->parent = NULL;
        e->old.link.root->rank = e->old.link.rank;
        e->old.link.root->cons_len = e->old.link.cons_len;
        break;
    }
  }
}

static overlap_t relate(query_t* q, rel_t rel, ast_t* a, ast_t* b);

typedef overlap_t (*conjunct_fn)(query_t* q, void* env, size_t i);

// NO if any conjunct is NO, else INDETERMINATE if any is, else MAYBE.
//
// A conjunct can bind a type parameter that an earlier conjunct needed, so the
// result of a single pass would depend on the order of the conjuncts. When a
// pass ends with more bindings or links than it started with, every conjunct
// runs again. Each extra pass needs a new bind or link that stays, so the
// passes are bounded by the number of type parameters.
static overlap_t all_of(query_t* q, size_t n, conjunct_fn fn, void* env)
{
  int8_t local[16];
  int8_t* results = local;

  if(n > 16)
    results = (int8_t*)ponyint_pool_alloc_size(n);

  overlap_t out = OVERLAP_MAYBE;

  while(true)
  {
    size_t start = mark(q);

    for(size_t i = 0; i < n; i++)
    {
      results[i] = (int8_t)fn(q, env, i);

      if(results[i] == OVERLAP_NO)
      {
        out = OVERLAP_NO;
        goto done;
      }

      if(limit_hit)
      {
        out = OVERLAP_INDETERMINATE;
        goto done;
      }
    }

    if(mark(q) <= start)
      break;
  }

  for(size_t i = 0; i < n; i++)
  {
    if(results[i] == OVERLAP_INDETERMINATE)
      out = OVERLAP_INDETERMINATE;
  }

done:
  if(results != local)
    ponyint_pool_free_size(n, results);

  return out;
}

// MAYBE if any alternative is MAYBE, else INDETERMINATE if any is, else NO.
// Each alternative starts from the same state.
static overlap_t any_of(query_t* q, size_t n, conjunct_fn fn, void* env)
{
  overlap_t out = OVERLAP_NO;

  for(size_t i = 0; i < n; i++)
  {
    size_t m = mark(q);
    overlap_t r = fn(q, env, i);
    rollback(q, m);

    if(r == OVERLAP_MAYBE)
      return OVERLAP_MAYBE;

    if(r == OVERLAP_INDETERMINATE)
      out = OVERLAP_INDETERMINATE;

    if(limit_hit)
      return OVERLAP_INDETERMINATE;
  }

  return out;
}

typedef struct pair_t
{
  rel_t rel;
  ast_t* a;
  ast_t* b;
} pair_t;

// The pairs a list holds before it allocates. Each relation step in progress
// holds a few lists on the C stack, so this sets much of the stack space that
// a frame takes.
#define PAIRS_LOCAL 2

typedef struct pairs_t
{
  pair_t* items;
  size_t len;
  size_t cap;
  pair_t local[PAIRS_LOCAL];
} pairs_t;

static void pairs_init(pairs_t* p)
{
  p->items = p->local;
  p->len = 0;
  p->cap = PAIRS_LOCAL;
}

static void pairs_add(pairs_t* p, rel_t rel, ast_t* a, ast_t* b)
{
  if(p->len == p->cap)
  {
    size_t new_cap = p->cap * 2;
    pair_t* items = (pair_t*)ponyint_pool_alloc_size(new_cap * sizeof(pair_t));
    memcpy(items, p->items, p->len * sizeof(pair_t));

    if(p->items != p->local)
      ponyint_pool_free_size(p->cap * sizeof(pair_t), p->items);

    p->items = items;
    p->cap = new_cap;
  }

  pair_t* x = &p->items[p->len++];
  x->rel = rel;
  x->a = a;
  x->b = b;
}

static void pairs_free(pairs_t* p)
{
  if(p->items != p->local)
    ponyint_pool_free_size(p->cap * sizeof(pair_t), p->items);
}

static overlap_t run_pair(query_t* q, void* env, size_t i)
{
  pair_t* x = &((pairs_t*)env)->items[i];
  return relate(q, x->rel, x->a, x->b);
}

// The pairs as conjuncts (see all_of). Frees the list.
static overlap_t all_pairs(query_t* q, pairs_t* p)
{
  overlap_t r = all_of(q, p->len, run_pair, p);
  pairs_free(p);
  return r;
}

// The pairs as alternatives (see any_of). Frees the list. A single
// alternative runs without a restore: it must hold, so the bindings it makes
// are forced.
static overlap_t any_pairs(query_t* q, pairs_t* p)
{
  overlap_t r = (p->len == 1) ? run_pair(q, p, 0) :
    any_of(q, p->len, run_pair, p);
  pairs_free(p);
  return r;
}

// Each child of `compound` against `other` (or `other` against each child).
static void add_children(pairs_t* p, rel_t rel, ast_t* compound, ast_t* other,
  bool compound_first)
{
  for(ast_t* c = ast_child(compound); c != NULL; c = ast_sibling(c))
  {
    if(compound_first)
      pairs_add(p, rel, c, other);
    else
      pairs_add(p, rel, other, c);
  }
}

static void add_elementwise(pairs_t* p, rel_t rel, ast_t* a, ast_t* b)
{
  ast_t* x = ast_child(a);
  ast_t* y = ast_child(b);

  while((x != NULL) && (y != NULL))
  {
    pairs_add(p, rel, x, y);
    x = ast_sibling(x);
    y = ast_sibling(y);
  }
}

static bool is_concrete_def(ast_t* def)
{
  switch(ast_id(def))
  {
    case TK_CLASS:
    case TK_ACTOR:
    case TK_PRIMITIVE:
    case TK_STRUCT:
      return true;

    default:
      return false;
  }
}

static bool is_method(ast_t* m)
{
  switch(ast_id(m))
  {
    case TK_FUN:
    case TK_BE:
    case TK_NEW:
    case TK_METHODGROUP:
      return true;

    default:
      return false;
  }
}

// Whether the interface `def` has a member that subtype.c's
// is_group_or_unguarded_method accepts, so that its
// interface_emptiness_post_traits gives TOP_TYPE_NO for the interface. A
// method with a guard isn't a member of the interface for type arguments that
// make the guard false, so an interface whose methods all have guards can
// have no methods.
static bool never_empty(ast_t* def)
{
  for(ast_t* m = ast_child(ast_childidx(def, 4)); m != NULL;
    m = ast_sibling(m))
  {
    if(is_method(m) && is_group_or_unguarded_method(m))
      return true;
  }

  return false;
}

// subtype.c's answer for a pair that holds no type parameter. Each distinct
// pair goes to subtype.c once per query. The engine counts the pair's size
// before the call, and the work subtype.c reports (subtype_work_count) after
// it. So the budget stops the query at the first pair after subtype.c's work
// passes it, but can't stop one call of subtype.c. subtype.c's guard ends a
// check that comes back to the same definitions with type arguments that
// keep changing, but a check through a long chain of distinct definitions
// takes time and stack that grow with the chain's length.
static overlap_t closed_sub(query_t* q, ast_t* a, ast_t* b)
{
  if(!tick_n(&node_count, type_size(a) + type_size(b)))
    return OVERLAP_INDETERMINATE;

  if(q->closed_results == NULL)
  {
    q->closed_results = POOL_ALLOC(overlap_closed_t);
    overlap_closed_init(q->closed_results, 8);
  }

  closed_entry_t key;
  key.hash = ponyint_hash_size((type_tree_hash(a) * 31) ^ type_tree_hash(b));
  key.a = a;
  key.b = b;
  size_t index = HASHMAP_UNKNOWN;
  closed_entry_t* e = overlap_closed_get(q->closed_results, &key, &index);

  if(e != NULL)
    return e->result;

  bool stopped = false;
  overlap_t r = OVERLAP_MAYBE;
  size_t work = subtype_work_count();

  if(!is_subtype_ignore_cap_noting_guard(a, b, &stopped, q->opt))
    r = stopped ? OVERLAP_INDETERMINATE : OVERLAP_NO;

  tick_n(&node_count, subtype_work_count() - work);

  // The entry needs copies only of a tree that a frame in progress keeps and
  // frees when it ends. Every other tree stays until the query ends.
  e = POOL_ALLOC(closed_entry_t);
  e->hash = key.hash;
  e->owns_keys = (q->ctx != NULL) &&
    (frame_owned(q->ctx, a) || frame_owned(q->ctx, b));

  if(e->owns_keys)
  {
    e->a = ast_dup(a);
    e->b = ast_dup(b);
    count_tree(e->a);
    count_tree(e->b);
  } else {
    e->a = a;
    e->b = b;
  }

  e->result = r;
  overlap_closed_putindex(q->closed_results, e, index);
  return r;
}

static overlap_t closed_unify(query_t* q, ast_t* a, ast_t* b)
{
  overlap_t r1 = closed_sub(q, a, b);

  if(r1 == OVERLAP_NO)
    return OVERLAP_NO;

  overlap_t r2 = closed_sub(q, b, a);

  if(r2 == OVERLAP_NO)
    return OVERLAP_NO;

  return ((r1 == OVERLAP_INDETERMINATE) || (r2 == OVERLAP_INDETERMINATE)) ?
    OVERLAP_INDETERMINATE : OVERLAP_MAYBE;
}

static ast_t* nominal_def(ast_t* t)
{
  return (ast_id(t) == TK_NOMINAL) ? (ast_t*)ast_data(t) : NULL;
}

static bool is_interface(ast_t* t)
{
  ast_t* def = nominal_def(t);
  return (def != NULL) && (ast_id(def) == TK_INTERFACE);
}

// Guard on expansive cycles.
//
// A chain of nested relation steps that never revisits a pair can still grow
// without end through recursive definitions, as with `interface Iter[A]` whose
// method returns `Iter[(B, A)]` (ponylang/ponyc#1216). Every step that expands
// a definition checks the frames in progress with the same relation and heads:
// if at least GUARD_LIMIT of them have a strictly smaller pair, the step gives
// OVERLAP_INDETERMINATE.
//
// A step that expands no definition makes its pair smaller or follows a
// binding. The bindings are finite, and no class's binding reaches that class
// again: unify_var binds only when the occurs check finds no occurrence, and
// unify_step links two bound classes only when neither binding names the
// other class. So an endless chain has endless definition-expanding steps,
// and their heads come from finitely many definitions. Take the steps of such
// a chain that have one relation and one pair of heads. If the guard never
// stops the chain, each of these steps has fewer than GUARD_LIMIT earlier
// steps with a smaller pair, so their sizes are bounded. There are finitely
// many pairs of bounded size: reify_method_def's copy of a method refers to
// the same type parameter definitions each time, and type_same_tree compares
// definitions by pointer. So the chain repeats a pair, and the revisit ends
// it. A step into a type argument has a smaller pair than the frames it is
// nested in, so those frames don't count toward the guard.
//
// The guard bounds how far a chain grows, not how much work the steps under
// it take: chains that grow in different ways don't share remembered results,
// and the number of them can grow exponentially with the number of
// definitions in a cycle. OVERLAP_BUDGET bounds that work. A chain that never
// grows can still pass through many definitions; OVERLAP_MAX_DEPTH bounds how
// many frames it has in progress.
//
// Any limit above 0 ends every chain. With a limit of 3, a chain can grow
// twice with the same relation and heads and still end in a revisit or a
// NO, and the third growth stops it. A higher limit lets more chains end
// that way, but each growth multiplies the work of a chain that fans out
// over several methods before the guard stops it.
#define GUARD_LIMIT 3

// Records that the innermost frame's result depends on the frame at `index`
// being in progress.
static void depend(ctx_t* ctx, size_t index)
{
  pony_assert(ctx->frame_len > 0);
  size_t top = ctx->frame_len - 1;

  if(index >= top)
    return;

  frame_t* f = &ctx->frames[top];
  size_t pos = f->dep_len;

  while((pos > 0) && (f->deps[pos - 1] > index))
    pos--;

  if((pos > 0) && (f->deps[pos - 1] == index))
    return;

  f->deps = (size_t*)grow(f->deps, &f->dep_cap, f->dep_len, sizeof(size_t));
  memmove(&f->deps[pos + 1], &f->deps[pos],
    (f->dep_len - pos) * sizeof(size_t));
  f->deps[pos] = index;
  f->dep_len++;
}

static bool guard_trips(ctx_t* ctx)
{
  pony_assert(ctx->frame_len > 0);
  size_t top = ctx->frame_len - 1;
  frame_t* f = &ctx->frames[top];
  bucket_t* b = f->bucket;
  size_t counted[GUARD_LIMIT];
  size_t count = 0;

  for(size_t i = 0; i < b->len; i++)
  {
    if(!tick(&scan_count))
      return true;

    size_t idx = b->frames[i];

    if((idx != top) && (ctx->frames[idx].size < f->size))
    {
      counted[count++] = idx;

      if(count == GUARD_LIMIT)
      {
        for(size_t k = 0; k < count; k++)
          depend(ctx, counted[k]);

        return true;
      }
    }
  }

  return false;
}

// The guard for a step that expands an unbound type parameter's constraints,
// whose frame has the type parameter as a head. Such a step replaces the type
// parameter with one of finitely many constraint types, so a chain that grows
// without end also expands nominal pairs, where relate checks the guard. This
// check stops such a chain at its constraint steps as well.
static bool guard_stops_expansion(query_t* q)
{
  return (q->ctx != NULL) && (q->ctx->frame_len > 0) && guard_trips(q->ctx);
}

static node_t* var_root(query_t* q, ast_t* t)
{
  node_t* n = node_of(q, t);
  return (n == NULL) ? NULL : find(q->ctx, n);
}

// Sets *ra and *rb to the roots of a and b where they are type parameters,
// and to NULL elsewhere. Returns false if a type parameter has no union-find
// node, as a method type parameter in progress has none: a relation step
// that reaches one gives MAYBE.
static bool var_roots(query_t* q, ast_t* a, ast_t* b, node_t** ra, node_t** rb)
{
  *ra = NULL;
  *rb = NULL;

  if((ast_id(a) == TK_TYPEPARAMREF) && ((*ra = var_root(q, a)) == NULL))
    return false;

  if((ast_id(b) == TK_TYPEPARAMREF) && ((*rb = var_root(q, b)) == NULL))
    return false;

  return true;
}

typedef enum
{
  OCC_NONE,
  OCC_FLEX,
  OCC_RIGID
} occ_t;

#define OCC_UNDER_NOMINAL 1
#define OCC_UNDER_TUPLE 2
#define OCC_UNDER_ALT 4

typedef enum
{
  OCC_KEY_BINDING,
  OCC_KEY_ALIAS
} occ_key_kind_t;

typedef struct occ_seen_t
{
  occ_key_kind_t kind;
  uintptr_t id;
  uint8_t bits;
  occ_t result;
} occ_seen_t;

static size_t occ_seen_hash(occ_seen_t* e)
{
  return ponyint_hash_size((e->id * 16) ^ ((size_t)e->kind * 8) ^ e->bits);
}

static bool occ_seen_cmp(occ_seen_t* a, occ_seen_t* b)
{
  return (a->kind == b->kind) && (a->id == b->id) && (a->bits == b->bits);
}

static void occ_seen_free(occ_seen_t* e)
{
  POOL_FREE(occ_seen_t, e);
}

DECLARE_HASHMAP(overlap_occ, overlap_occ_t, occ_seen_t);
DEFINE_HASHMAP(overlap_occ, overlap_occ_t, occ_seen_t, occ_seen_hash,
  occ_seen_cmp, occ_seen_free);

static occ_t occurs_walk(query_t* q, node_t* root, ast_t* t, uint8_t bits,
  overlap_occ_t** seen);

// Within one walk the substitution and the root don't change, so a second
// visit of a binding or an alias reference with the same context finds
// nothing new. A visit that reaches its own key again, through a recursive
// alias, finds nothing that the first visit doesn't find.
static occ_t occurs_seen_walk(query_t* q, node_t* root, occ_key_kind_t kind,
  uintptr_t id, ast_t* body, uint8_t bits, overlap_occ_t** seen)
{
  if(*seen == NULL)
  {
    *seen = POOL_ALLOC(overlap_occ_t);
    overlap_occ_init(*seen, 8);
  }

  occ_seen_t key;
  key.kind = kind;
  key.id = id;
  key.bits = bits;
  size_t index = HASHMAP_UNKNOWN;
  occ_seen_t* e = overlap_occ_get(*seen, &key, &index);

  if(e != NULL)
    return e->result;

  e = POOL_ALLOC(occ_seen_t);
  *e = key;
  e->result = OCC_NONE;
  overlap_occ_putindex(*seen, e, index);

  occ_t r = occurs_walk(q, root, body, bits, seen);
  e->result = r;
  return r;
}

static occ_t occurs_children(query_t* q, node_t* root, ast_t* t, uint8_t bits,
  overlap_occ_t** seen)
{
  occ_t out = OCC_NONE;

  for(ast_t* c = ast_child(t); c != NULL; c = ast_sibling(c))
  {
    occ_t r = occurs_walk(q, root, c, bits, seen);

    if(r == OCC_RIGID)
      return r;

    if(r == OCC_FLEX)
      out = OCC_FLEX;
  }

  return out;
}

static occ_t occurs_walk_impl(query_t* q, node_t* root, ast_t* t,
  uint8_t bits, overlap_occ_t** seen)
{
  if(!tick(&occurs_visit_count))
    return OCC_FLEX;

  switch(ast_id(t))
  {
    case TK_TYPEPARAMREF:
    {
      // A method type parameter in progress is flexible, so no binding names
      // one (see opaque_placeholder).
      if(is_opaque_ref(q, t))
        return OCC_FLEX;

      node_t* n = node_of(q, t);

      if(n == NULL)
        return OCC_FLEX;

      node_t* r = find(q->ctx, n);

      if(r == root)
      {
        // Only a path through tuple elements alone needs an infinite type.
        // Under a type argument, a recursive alias can make the two sides
        // equivalent, such as `type S is Pair[S, (S | U8)]` for
        // `A = Pair[A, (A | U8)]`. Under a union, the other members can
        // absorb the occurrence: `(Any tag, U8)` solves
        // `A = ((A | Any tag), U8)`. An occurrence under an intersection
        // counts the same way, which is conservative: the engine doesn't
        // prove that such an equation has a solution.
        if(bits == OCC_UNDER_TUPLE)
          return OCC_RIGID;

        return OCC_FLEX;
      }

      ast_t* binding = binding_of(q->ctx, r);

      if(binding == NULL)
        return OCC_NONE;

      return occurs_seen_walk(q, root, OCC_KEY_BINDING, (uintptr_t)r,
        binding, bits, seen);
    }

    case TK_TYPEALIASREF:
    {
      // The body names only the alias's own type parameters.
      if(!type_has_typeparamref(ast_childidx(t, 1)))
        return OCC_NONE;

      // Finding the unfold hashes the reference.
      if(!tick_n(&occurs_visit_count, type_size(t)))
        return OCC_FLEX;

      size_t index = 0;
      ast_t* body = unfold(q, t, &index, NULL);

      if(body == NULL)
        return OCC_FLEX;

      return occurs_seen_walk(q, root, OCC_KEY_ALIAS, (uintptr_t)index, body,
        bits, seen);
    }

    case TK_ARROW:
      return occurs_walk(q, root, ast_childidx(t, 1), bits, seen);

    case TK_NOMINAL:
      return occurs_children(q, root, ast_childidx(t, 2),
        (uint8_t)(bits | OCC_UNDER_NOMINAL), seen);

    case TK_TUPLETYPE:
      return occurs_children(q, root, t, (uint8_t)(bits | OCC_UNDER_TUPLE),
        seen);

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      return occurs_children(q, root, t, (uint8_t)(bits | OCC_UNDER_ALT), seen);

    default:
      return type_has_typeparamref(t) ? OCC_FLEX : OCC_NONE;
  }
}

static occ_t occurs_walk(query_t* q, node_t* root, ast_t* t, uint8_t bits,
  overlap_occ_t** seen)
{
  if(!depth_enter(q))
    return OCC_FLEX;

  occ_t r = occurs_walk_impl(q, root, t, bits, seen);
  q->depth--;
  return r;
}

// Where the class `root` occurs in `t`, through bindings and alias unfolds.
//
// Each walk starts with no record of earlier walks. A record of bindings known
// to hold no type parameter would let walks skip them, but its marks would
// have to follow every restore of the substitution.
static occ_t occurs(query_t* q, node_t* root, ast_t* t)
{
  overlap_occ_t* seen = NULL;
  occ_t r = occurs_walk(q, root, t, 0, &seen);

  if(seen != NULL)
  {
    overlap_occ_destroy(seen);
    POOL_FREE(overlap_occ_t, seen);
  }

  return r;
}

static overlap_t check_bound_constraints(query_t* q, node_t* root, ast_t* type)
{
  if(root->cons_len == 0)
    return OVERLAP_MAYBE;

  if(guard_stops_expansion(q))
    return OVERLAP_INDETERMINATE;

  pairs_t p;
  pairs_init(&p);

  for(size_t i = 0; i < root->cons_len; i++)
    pairs_add(&p, REL_SUB, type, root->cons[i]);

  return all_pairs(q, &p);
}

// `root` is unbound. A binding is made only when no occurrence of the class
// is in `term`. An occurrence reached through tuple elements alone needs an
// infinite type, so the pair is NO. Any other occurrence gives MAYBE and
// binds nothing: a binding that names its own class would break the guard's
// argument that no binding reaches its own class (see GUARD_LIMIT).
static overlap_t unify_var(query_t* q, node_t* root, ast_t* term)
{
  occ_t o = occurs(q, root, term);

  if(limit_hit)
    return OVERLAP_INDETERMINATE;

  if(o == OCC_RIGID)
    return OVERLAP_NO;

  if(o == OCC_FLEX)
    return OVERLAP_MAYBE;

  uf_bind(q->ctx, root, term);
  return check_bound_constraints(q, root, term);
}

static overlap_t mutual_sub(query_t* q, ast_t* a, ast_t* b)
{
  pairs_t p;
  pairs_init(&p);
  pairs_add(&p, REL_SUB, a, b);
  pairs_add(&p, REL_SUB, b, a);
  return all_pairs(q, &p);
}

static overlap_t unify_typeargs(query_t* q, ast_t* a, ast_t* b)
{
  ast_t* args_a = ast_childidx(a, 2);
  ast_t* args_b = ast_childidx(b, 2);

  if(ast_childcount(args_a) != ast_childcount(args_b))
    return OVERLAP_MAYBE;

  pairs_t p;
  pairs_init(&p);
  add_elementwise(&p, REL_UNIFY, args_a, args_b);
  return all_pairs(q, &p);
}

// Two tuples relate when they have the same number of elements and each pair
// of elements relates. A NO for different numbers of elements holds only
// while subtype.c's is_tuple_sub_tuple has the same rule.
static overlap_t tuple_elementwise(query_t* q, rel_t rel, ast_t* a, ast_t* b)
{
  if(ast_childcount(a) != ast_childcount(b))
    return OVERLAP_NO;

  pairs_t p;
  pairs_init(&p);
  add_elementwise(&p, rel, a, b);
  return all_pairs(q, &p);
}

static overlap_t unify_step(query_t* q, ast_t* a, ast_t* b)
{
  node_t* ra;
  node_t* rb;

  if(!var_roots(q, a, b, &ra, &rb))
    return OVERLAP_MAYBE;

  if((ra != NULL) && (rb != NULL))
  {
    if(ra == rb)
      return OVERLAP_MAYBE;

    ast_t* ba = binding_of(q->ctx, ra);
    ast_t* bb = binding_of(q->ctx, rb);

    // Linking before the bindings are compared means that a later pair of
    // the same two classes is answered at once, which keeps chains of bound
    // type parameters linear. After a link, the root's binding stands for
    // both classes, so a binding that names the other class would name its
    // own class. When either binding names the other class, the bindings are
    // compared without a link.
    if((ba != NULL) && (bb != NULL))
    {
      occ_t oa = occurs(q, ra, bb);
      occ_t ob = occurs(q, rb, ba);

      if(limit_hit)
        return OVERLAP_INDETERMINATE;

      if((oa == OCC_NONE) && (ob == OCC_NONE))
        uf_link(q, ra, rb);

      return relate(q, REL_UNIFY, ba, bb);
    }

    // With one side bound, the unbound side is unified with the binding,
    // occurs check included, instead of being linked to the bound side.
    if(ba != NULL)
      return unify_var(q, rb, ba);

    if(bb != NULL)
      return unify_var(q, ra, bb);

    // Until ponylang/ponyc#7705 rejects intersections of classes as type
    // arguments, any two constraints can share an instantiation, such as
    // `(C1 & C2)`, so linking checks none. After it, linking can check that
    // the constraints have a common subtype.
    uf_link(q, ra, rb);
    return OVERLAP_MAYBE;
  }

  if(ra != NULL)
  {
    ast_t* ba = binding_of(q->ctx, ra);

    if(ba != NULL)
      return relate(q, REL_UNIFY, ba, b);

    return unify_var(q, ra, b);
  }

  if(rb != NULL)
  {
    ast_t* bb = binding_of(q->ctx, rb);

    if(bb != NULL)
      return relate(q, REL_UNIFY, a, bb);

    return unify_var(q, rb, a);
  }

  if(q->closed || (closed(q, a) && closed(q, b)))
    return closed_unify(q, a, b);

  token_id ia = ast_id(a);
  token_id ib = ast_id(b);

  // Two different interfaces, unions or intersections can be the same type
  // when each is a subtype of the other.
  if((ia == TK_UNIONTYPE) || (ia == TK_ISECTTYPE) ||
    (ib == TK_UNIONTYPE) || (ib == TK_ISECTTYPE))
    return mutual_sub(q, a, b);

  if((ia == TK_TUPLETYPE) && (ib == TK_TUPLETYPE))
    return tuple_elementwise(q, REL_UNIFY, a, b);

  if((ia == TK_TUPLETYPE) || (ib == TK_TUPLETYPE))
    return mutual_sub(q, a, b);

  if((ia == TK_NOMINAL) && (ib == TK_NOMINAL))
  {
    ast_t* da = nominal_def(a);
    ast_t* db = nominal_def(b);

    if((da == NULL) || (db == NULL))
      return OVERLAP_MAYBE;

    if(da == db)
    {
      if(ast_id(da) == TK_INTERFACE)
        return mutual_sub(q, a, b);

      return unify_typeargs(q, a, b);
    }

    if(is_concrete_def(da) && is_concrete_def(db))
      return OVERLAP_NO;

    return mutual_sub(q, a, b);
  }

  return OVERLAP_MAYBE;
}

// The method reified with the nominal type's type arguments, with `^`
// removed from its signature where the engine made a copy.
static ast_t* reify_member(query_t* q, ast_t* method, ast_t* nominal)
{
  ast_t* def = nominal_def(nominal);
  ast_t* r = reify_method_def(method, ast_childidx(def, 1),
    ast_childidx(nominal, 2), q->opt);

  if((r != NULL) && (r != method))
  {
    strip_signature(r);
    keep(q, r);
  }

  return r;
}

static void add_opaque(query_t* q, ast_t* root)
{
  if((root == NULL) || is_opaque_root(q, root))
    return;

  q->opaque = (ast_t**)grow(q->opaque, &q->opaque_cap, q->opaque_len,
    sizeof(ast_t*));
  q->opaque[q->opaque_len++] = root;
}

static bool callee_default(ast_t* param)
{
  ast_t* value = ast_childidx(param, 2);
  return (ast_id(value) != TK_NONE) &&
    (ast_id(ast_child(value)) != TK_LOCATION);
}

// Whether method `sub` can satisfy method `super` by these checks, which
// compare no types: method_shape_compatible's, the number of parameters and
// partiality. A `fun` and a `be` differ only in receiver capability, which
// the engine ignores. `\noalloc\` isn't compared: leaving out a check can
// only turn a NO into a MAYBE. Reifying a method doesn't change the result.
//
// A sub method can have more parameters than a non-bare interface method when
// each extra trailing parameter has a default other than `__loc`. The
// language design allows that, but subtype.c rejects it until
// ponylang/ponyc#7243 is fixed. The engine accepts it on purpose: a MAYBE
// where subtype.c gives NO is sound, and stays right after that fix.
static bool method_shape_ok(ast_t* sub, ast_t* super)
{
  if(!method_shape_compatible(sub, super, false, NULL))
    return false;

  ast_t* sub_params = ast_childidx(sub, 3);
  size_t sub_count = ast_childcount(sub_params);
  size_t super_count = ast_childcount(ast_childidx(super, 3));

  if(sub_count < super_count)
    return false;

  if(sub_count > super_count)
  {
    if(ast_id(ast_child(super)) == TK_AT)
      return false;

    for(ast_t* p = ast_childidx(sub_params, super_count); p != NULL;
      p = ast_sibling(p))
    {
      if(!callee_default(p))
        return false;
    }
  }

  // A NO here holds only while subtype.c's is_reified_fun_sub_fun has the
  // same rule for partiality.
  return (ast_id(ast_childidx(sub, 6)) != TK_QUESTION) ||
    (ast_id(ast_childidx(super, 6)) == TK_QUESTION);
}

// One method of the sub type, reified with its type's type arguments, against
// one method of an interface whose shape it matches (method_shape_ok).
//
// A method type parameter is universally quantified. While a comparison is
// in progress, its method type parameters have no union-find node, and every
// relation step that reaches one gives MAYBE, so a NO found here doesn't
// depend on what they are and holds for every instantiation of them. They
// stay out of the substitution because reify_method_def's copy of a method
// refers to the same type parameter definitions each time, either the
// original or its one renamed copy, so a binding made in one comparison of a
// method would carry into another comparison of the same method.
//
// Unlike subtype.c's method comparisons, this doesn't set
// opt->check.comparing_methods. The flag changes only how subtype.c reads
// `this->` types, and no pair that the engine gives subtype.c holds an arrow
// (see closed). subtype.c sets the flag for the comparisons it makes itself.
static overlap_t method_check(query_t* q, ast_t* r_sub, ast_t* r_super)
{
  ast_t* super_tps = ast_childidx(r_super, 2);
  ast_t* super_params = ast_childidx(r_super, 3);
  ast_t* super_result = ast_childidx(r_super, 4);
  size_t opaque_mark = q->opaque_len;
  ast_t* rr_sub = r_sub;

  if(ast_id(super_tps) != TK_NONE)
  {
    // The interface method's signature refers to the definitions that
    // typeargs names, and so does the sub method once renamed with typeargs.
    ast_t* typeargs = typeargs_naming_typeparams(super_tps);

    for(ast_t* arg = ast_child(typeargs); arg != NULL; arg = ast_sibling(arg))
    {
      ast_t* def = (ast_t*)ast_data(arg);

      if(def != NULL)
        add_opaque(q, typeparam_root(def));
    }

    rr_sub = reify_method_def(r_sub, ast_childidx(r_sub, 2), typeargs, q->opt);
    ast_free_unattached(typeargs);

    if((rr_sub != NULL) && (rr_sub != r_sub))
    {
      strip_signature(rr_sub);
      keep(q, rr_sub);
    }

    if(rr_sub == NULL)
    {
      q->opaque_len = opaque_mark;
      return OVERLAP_MAYBE;
    }
  }

  pairs_t p;
  pairs_init(&p);
  pairs_add(&p, REL_SUB, strip(q, ast_childidx(rr_sub, 4)),
    strip(q, super_result));

  ast_t* sub_param = ast_child(ast_childidx(rr_sub, 3));
  ast_t* super_param = ast_child(super_params);

  while((sub_param != NULL) && (super_param != NULL))
  {
    pairs_add(&p, REL_SUB, strip(q, ast_childidx(super_param, 1)),
      strip(q, ast_childidx(sub_param, 1)));
    sub_param = ast_sibling(sub_param);
    super_param = ast_sibling(super_param);
  }

  overlap_t r = all_pairs(q, &p);
  q->opaque_len = opaque_mark;
  return r;
}

typedef struct candidates_t
{
  ast_t** subs;
  size_t len;
  size_t cap;
  ast_t* r_super;
} candidates_t;

static overlap_t run_candidate(query_t* q, void* env, size_t i)
{
  candidates_t* c = (candidates_t*)env;
  return method_check(q, c->subs[i], c->r_super);
}

// The first method of the member named `name` of the nominal type
// `provider`, or NULL. A method group's default comes first, followed by its
// specializations: the sub type's method matches if any of them can.
static ast_t* first_method(ast_t* provider, const char* name, bool* group)
{
  ast_t* raw = ast_get(nominal_def(provider), name, NULL);

  if((raw == NULL) || !is_method(raw))
    return NULL;

  *group = ast_id(raw) == TK_METHODGROUP;
  return *group ? ast_child(raw) : raw;
}

// Adds the methods of `provider` that can satisfy the interface method
// `super`, reified with the provider's type arguments.
static void add_candidates(query_t* q, candidates_t* c, ast_t* provider,
  ast_t* super)
{
  bool group = false;
  ast_t* first = first_method(provider, ast_name(ast_childidx(super, 1)),
    &group);

  for(ast_t* m = first; (m != NULL) && !limit_hit;
    m = group ? ast_sibling(m) : NULL)
  {
    if(!method_shape_ok(m, super))
      continue;

    ast_t* r = reify_member(q, m, provider);

    if(r == NULL)
      continue;

    c->subs = (ast_t**)grow(c->subs, &c->cap, c->len, sizeof(ast_t*));
    c->subs[c->len++] = r;
  }
}

typedef struct structural_t
{
  ast_t** providers;
  size_t provider_len;
  ast_t* super;
  ast_t** methods;
  size_t method_len;
} structural_t;

// Whether the engine compares the interface member `member`, a method or a
// method group. A method with a guard is a member of the interface only for
// the type arguments that make its guard true, and the engine doesn't
// evaluate guards. So a member whose methods all have guards isn't compared:
// a trait or interface can declare a guarded method with no default
// (ponylang/ponyc#7985).
//
// For a method group, subtype.c's simplify_reified_methodgroup picks the
// method to compare by the interface's type arguments: a specialization whose
// guard holds, or the default. The engine compares every method of the group
// and gives NO only when each one gives NO, so the result doesn't depend on
// which method subtype.c picks, or on whether each specialization's signature
// satisfies the default's. A NO here holds only while subtype.c's
// is_nominal_sub_structural_members and is_isect_sub_interface_members
// require the sub type to have a method that satisfies one of the methods of
// such a member.
static bool compared_member(ast_t* member)
{
  if(ast_id(member) != TK_METHODGROUP)
    return ast_id(ast_childidx(member, 5)) == TK_NONE;

  for(ast_t* m = ast_child(member); m != NULL; m = ast_sibling(m))
  {
    if(ast_id(ast_childidx(m, 5)) == TK_NONE)
      return true;
  }

  return false;
}

// Whether a provider has a method that can satisfy the interface method
// `super` by the checks that compare no types. Counts each method it
// examines.
static bool method_available(ast_t** providers, size_t count, ast_t* super)
{
  const char* name = ast_name(ast_childidx(super, 1));

  for(size_t k = 0; k < count; k++)
  {
    bool group = false;

    for(ast_t* m = first_method(providers[k], name, &group); m != NULL;
      m = group ? ast_sibling(m) : NULL)
    {
      if(!tick(&step_count))
        return true;

      if(method_shape_ok(m, super))
        return true;
    }
  }

  return false;
}

// Whether a provider has a method that can satisfy the interface member
// `member`, or one of its methods if it is a method group, by the checks that
// compare no types.
static bool member_available(ast_t** providers, size_t count, ast_t* member)
{
  if(ast_id(member) != TK_METHODGROUP)
    return method_available(providers, count, member);

  for(ast_t* m = ast_child(member); m != NULL; m = ast_sibling(m))
  {
    if(method_available(providers, count, m))
      return true;
  }

  return false;
}

// Whether the providers can satisfy every method of the interface
// `super_def` by the checks that compare no types. The answer depends only on
// the definitions, so the query computes it once for each list of
// definitions.
static bool all_available(query_t* q, ast_t** providers, size_t count,
  ast_t* super_def)
{
  pony_assert(count > 0);

  if(!tick_n(&step_count, count))
    return true;

  avail_t key;
  key.super_def = super_def;
  key.defs = (ast_t**)ponyint_pool_alloc_size(count * sizeof(ast_t*));
  key.len = count;

  for(size_t k = 0; k < count; k++)
    key.defs[k] = nominal_def(providers[k]);

  if(q->avail == NULL)
  {
    q->avail = POOL_ALLOC(overlap_avail_t);
    overlap_avail_init(q->avail, 8);
  }

  size_t index = HASHMAP_UNKNOWN;
  avail_t* e = overlap_avail_get(q->avail, &key, &index);

  if(e != NULL)
  {
    ponyint_pool_free_size(count * sizeof(ast_t*), key.defs);
    return e->available;
  }

  bool available = true;

  for(ast_t* m = ast_child(ast_childidx(super_def, 4)); m != NULL;
    m = ast_sibling(m))
  {
    if(!tick(&step_count))
      break;

    if(!is_method(m))
      continue;

    if(compared_member(m) && !member_available(providers, count, m))
    {
      available = false;
      break;
    }
  }

  // An answer cut short by the limit isn't kept.
  if(limit_hit)
  {
    ponyint_pool_free_size(count * sizeof(ast_t*), key.defs);
    return true;
  }

  e = POOL_ALLOC(avail_t);
  *e = key;
  e->available = available;
  overlap_avail_putindex(q->avail, e, index);
  return available;
}

// The method `super_method` of the interface against the providers' methods
// of that name.
static overlap_t run_super_method(query_t* q, structural_t* s,
  ast_t* super_method)
{
  ast_t* r_super = reify_member(q, super_method, s->super);

  if(r_super == NULL)
    return OVERLAP_MAYBE;

  candidates_t c;
  memset(&c, 0, sizeof(candidates_t));
  c.r_super = r_super;

  for(size_t k = 0; (k < s->provider_len) && !limit_hit; k++)
    add_candidates(q, &c, s->providers[k], super_method);

  overlap_t r;

  if(limit_hit)
    r = OVERLAP_INDETERMINATE;
  else if(c.len == 0)
    r = OVERLAP_NO;
  else if(c.len == 1)
    r = method_check(q, c.subs[0], r_super);
  else
    r = any_of(q, c.len, run_candidate, &c);

  if(c.subs != NULL)
    ponyint_pool_free_size(c.cap * sizeof(ast_t*), c.subs);

  return r;
}

typedef struct group_env_t
{
  structural_t* s;
  ast_t* group;
} group_env_t;

static overlap_t run_group_method(query_t* q, void* env, size_t i)
{
  group_env_t* g = (group_env_t*)env;
  return run_super_method(q, g->s, ast_childidx(g->group, i));
}

// One member of the interface against the providers' methods of that name.
static overlap_t run_method(query_t* q, void* env, size_t i)
{
  structural_t* s = (structural_t*)env;
  ast_t* member = s->methods[i];

  if(!compared_member(member))
    return OVERLAP_MAYBE;

  if(ast_id(member) != TK_METHODGROUP)
    return run_super_method(q, s, member);

  group_env_t g;
  g.s = s;
  g.group = member;
  return any_of(q, ast_childcount(member), run_group_method, &g);
}

// Whether the providers' methods together can satisfy every method of the
// interface `super`. Receiver capabilities don't count.
static overlap_t structural(query_t* q, ast_t** providers, size_t count,
  ast_t* super)
{
  ast_t* super_def = nominal_def(super);

  // A definition's methods include the ones it inherits only after the
  // traits pass, and a method missing before then would give a false NO.
  pass_id pass = (pass_id)ast_checkflag(super_def, AST_FLAG_PASS_MASK);
  pony_assert(pass >= PASS_TRAITS);

  for(size_t k = 0; k < count; k++)
  {
    pass = (pass_id)ast_checkflag(nominal_def(providers[k]),
      AST_FLAG_PASS_MASK);
    pony_assert(pass >= PASS_TRAITS);
  }

  (void)pass;

  // A method that no provider can satisfy gives NO whatever the types are,
  // so it is found before any method's types are compared, which can take
  // much longer.
  bool available = all_available(q, providers, count, super_def);

  if(limit_hit)
    return OVERLAP_INDETERMINATE;

  if(!available)
    return OVERLAP_NO;

  ast_t* members = ast_childidx(super_def, 4);

  if(!tick_n(&step_count, ast_childcount(members)))
    return OVERLAP_INDETERMINATE;

  structural_t s;
  s.providers = providers;
  s.provider_len = count;
  s.super = super;
  s.methods = NULL;
  s.method_len = 0;
  size_t cap = 0;

  for(ast_t* m = ast_child(members); m != NULL; m = ast_sibling(m))
  {
    if(!is_method(m))
      continue;

    s.methods = (ast_t**)grow(s.methods, &cap, s.method_len, sizeof(ast_t*));
    s.methods[s.method_len++] = m;
  }

  overlap_t r = all_of(q, s.method_len, run_method, &s);

  if(s.methods != NULL)
    ponyint_pool_free_size(cap * sizeof(ast_t*), s.methods);

  return r;
}

static void add_provides(query_t* q, pairs_t* p, ast_t* nominal,
  bool traits_only, ast_t* super)
{
  ast_t* def = nominal_def(nominal);
  ast_t* typeparams = ast_childidx(def, 1);
  ast_t* typeargs = ast_childidx(nominal, 2);

  for(ast_t* entry = ast_child(ast_childidx(def, 3)); entry != NULL;
    entry = ast_sibling(entry))
  {
    ast_t* entry_def = nominal_def(entry);

    if(entry_def == NULL)
      continue;

    // An interface that lists a trait doesn't make its implementers subtypes
    // of the trait (ponylang/ponyc#7832). Such an entry would give NO anyway,
    // since an interface is never a subtype of a trait, but leaving it out
    // also changes results: with one trait entry left, the disjunction has a
    // single alternative, which runs without a restore, so the bindings it
    // makes stay for the conjuncts after it.
    if(traits_only && (ast_id(entry_def) != TK_TRAIT))
      continue;

    ast_t* r = reify(entry, typeparams, typeargs, q->opt, true);

    if(r == NULL)
      continue;

    if(r != entry)
    {
      strip_in_place(r);
      keep(q, r);
    }

    pairs_add(p, REL_SUB, strip(q, r), super);
  }
}

typedef struct iface_alts_t
{
  ast_t* a;
  ast_t* b;
  bool same;
  pairs_t provides;
} iface_alts_t;

static overlap_t run_iface_alt(query_t* q, void* env, size_t i)
{
  iface_alts_t* alts = (iface_alts_t*)env;

  if(alts->same)
  {
    if(i == 0)
      return unify_typeargs(q, alts->a, alts->b);

    i--;
  }

  if(i < alts->provides.len)
    return run_pair(q, &alts->provides, i);

  ast_t* providers[1] = {alts->a};
  return structural(q, providers, 1, alts->b);
}

// The nominal type `a` against the interface `b`: the same interface with
// type arguments that unify, a type it lists after `is`, or its methods.
static overlap_t interface_super(query_t* q, ast_t* a, ast_t* b)
{
  ast_t* da = nominal_def(a);
  ast_t* db = nominal_def(b);

  // A NO here holds only while subtype.c's is_nominal_sub_structural_members
  // has the same rule.
  if(is_bare(a, q->opt) != is_bare(b, q->opt))
    return OVERLAP_NO;

  iface_alts_t alts;
  alts.a = a;
  alts.b = b;
  alts.same = da == db;
  pairs_init(&alts.provides);
  add_provides(q, &alts.provides, a, false, b);

  size_t n = (alts.same ? 1 : 0) + alts.provides.len + 1;
  overlap_t r = (n == 1) ? run_iface_alt(q, &alts, 0) :
    any_of(q, n, run_iface_alt, &alts);
  pairs_free(&alts.provides);
  return r;
}

// Whether the bare type `a` can be a subtype of `b` by subtype.c's rule that a
// bare type is a subtype of `Pointer[None]`. That rule is subtype.c's only
// one that makes a type a subtype of a concrete type with another
// definition; every other rule for a concrete supertype needs the same
// definition. A new rule of that kind needs a matching case here, or the
// engine's NO for a different concrete definition is false. A type argument
// other than a nominal type can become None when the type parameters are
// instantiated.
static bool bare_under_pointer(query_t* q, ast_t* a, ast_t* b)
{
  if(!is_bare(a, q->opt) || !is_pointer(b))
    return false;

  ast_t* arg = ast_child(ast_childidx(b, 2));
  return (arg == NULL) || (ast_id(arg) != TK_NOMINAL) || is_none(arg);
}

static overlap_t nominal_sub(query_t* q, ast_t* a, ast_t* b)
{
  ast_t* da = nominal_def(a);
  ast_t* db = nominal_def(b);

  if((da == NULL) || (db == NULL))
    return OVERLAP_MAYBE;

  token_id ka = ast_id(da);
  token_id kb = ast_id(db);

  if(da == db)
  {
    if(kb == TK_INTERFACE)
      return interface_super(q, a, b);

    return unify_typeargs(q, a, b);
  }

  // A NO here holds only while subtype.c's is_nominal_sub_interface,
  // is_struct_sub_trait and is_nominal_sub_structural_members have the same
  // rules for a struct and a `\nosupertype` type, and while pass/syntax.c
  // rejects a provides list on a `\nosupertype` type.
  if((ka == TK_STRUCT) || ast_has_annotation(da, "nosupertype", q->opt->strtab))
    return OVERLAP_NO;

  if(bare_under_pointer(q, a, b))
    return OVERLAP_MAYBE;

  if(is_concrete_def(db))
    return OVERLAP_NO;

  if(kb == TK_TRAIT)
  {
    // A NO here holds only while subtype.c's is_interface_sub_trait has the
    // same rule.
    if(ka == TK_INTERFACE)
      return OVERLAP_NO;

    pairs_t p;
    pairs_init(&p);
    add_provides(q, &p, a, true, b);

    if(p.len == 0)
    {
      pairs_free(&p);
      return OVERLAP_NO;
    }

    return any_pairs(q, &p);
  }

  if(kb == TK_INTERFACE)
    return interface_super(q, a, b);

  return OVERLAP_MAYBE;
}

typedef struct isect_members_t
{
  ast_t** members;
  size_t len;
  size_t cap;

  // The classes whose bindings the walk is inside.
  node_t** path;
  size_t path_len;
  size_t path_cap;

  // The classes whose bindings the walk has flattened.
  node_t** done;
  size_t done_len;
  size_t done_cap;
} isect_members_t;

// The members of an intersection with bound type parameters followed and
// nested intersections flattened. False if a member isn't a nominal type,
// such as an unbound type parameter: its methods are unknown. False also if a
// binding reaches its own class again, which unify_step and unify_var never
// let happen.
static bool flatten_isect(query_t* q, ast_t* t, isect_members_t* m);

static bool flatten_isect_impl(query_t* q, ast_t* t, isect_members_t* m)
{
  if(!tick(&step_count))
    return false;

  t = norm(q, t);

  if(t == NULL)
    return false;

  switch(ast_id(t))
  {
    case TK_TYPEPARAMREF:
    {
      node_t* r = var_root(q, t);
      ast_t* binding = (r == NULL) ? NULL : binding_of(q->ctx, r);

      if(binding == NULL)
        return false;

      for(size_t i = 0; i < m->path_len; i++)
      {
        if(m->path[i] == r)
          return false;
      }

      // An intersection with a type twice is that type, so a class whose
      // binding the walk has flattened adds nothing. Without this, bindings
      // that name other bound classes more than once would make the walk
      // exponential in their number.
      for(size_t i = 0; i < m->done_len; i++)
      {
        if(m->done[i] == r)
          return true;
      }

      m->done = (node_t**)grow(m->done, &m->done_cap, m->done_len,
        sizeof(node_t*));
      m->done[m->done_len++] = r;
      m->path = (node_t**)grow(m->path, &m->path_cap, m->path_len,
        sizeof(node_t*));
      m->path[m->path_len++] = r;
      bool ok = flatten_isect(q, binding, m);
      m->path_len--;
      return ok;
    }

    case TK_ISECTTYPE:
      for(ast_t* c = ast_child(t); c != NULL; c = ast_sibling(c))
      {
        if(!flatten_isect(q, c, m))
          return false;
      }
      return true;

    case TK_NOMINAL:
      if(nominal_def(t) == NULL)
        return false;

      m->members = (ast_t**)grow(m->members, &m->cap, m->len, sizeof(ast_t*));
      m->members[m->len++] = t;
      return true;

    default:
      return false;
  }
}

static bool flatten_isect(query_t* q, ast_t* t, isect_members_t* m)
{
  if(!depth_enter(q))
    return false;

  bool ok = flatten_isect_impl(q, t, m);
  q->depth--;
  return ok;
}

// An intersection is a subtype of an interface when its members provide the
// interface's methods between them, as subtype.c's
// is_isect_sub_interface_members checks, so it is compared with the
// members' combined methods, not member by member.
static overlap_t isect_sub_interface(query_t* q, ast_t* a, ast_t* b)
{
  isect_members_t m;
  memset(&m, 0, sizeof(isect_members_t));
  overlap_t r = OVERLAP_MAYBE;

  if(flatten_isect(q, a, &m))
    r = structural(q, m.members, m.len, b);

  if(m.members != NULL)
    ponyint_pool_free_size(m.cap * sizeof(ast_t*), m.members);

  if(m.path != NULL)
    ponyint_pool_free_size(m.path_cap * sizeof(node_t*), m.path);

  if(m.done != NULL)
    ponyint_pool_free_size(m.done_cap * sizeof(node_t*), m.done);

  return r;
}

// A tuple as a subtype or a value of a nominal type, with `rel` REL_SUB or
// REL_OVERLAP. A tuple is an instance of no class, actor, primitive, struct
// or trait, and has no methods, so only an interface that can have no
// methods can hold it (never_empty), and only when each element relates to
// that interface. A NO here holds only while subtype.c's
// is_tuple_sub_nominal has the same rule.
static overlap_t tuple_under_nominal(query_t* q, rel_t rel, ast_t* tuple,
  ast_t* nominal)
{
  ast_t* def = nominal_def(nominal);

  if(def == NULL)
    return OVERLAP_MAYBE;

  if((ast_id(def) != TK_INTERFACE) || never_empty(def))
    return OVERLAP_NO;

  pairs_t p;
  pairs_init(&p);
  add_children(&p, rel, tuple, nominal, true);
  return all_pairs(q, &p);
}

static overlap_t sub_step(query_t* q, ast_t* a, ast_t* b)
{
  node_t* ra;
  node_t* rb;

  if(!var_roots(q, a, b, &ra, &rb))
    return OVERLAP_MAYBE;

  ast_t* ba = (ra == NULL) ? NULL : binding_of(q->ctx, ra);

  if(ba != NULL)
    return relate(q, REL_SUB, ba, b);

  ast_t* bb = (rb == NULL) ? NULL : binding_of(q->ctx, rb);

  if(bb != NULL)
    return relate(q, REL_SUB, a, bb);

  if(q->closed || (closed(q, a) && closed(q, b)))
    return closed_sub(q, a, b);

  // Until ponylang/ponyc#7705 rejects intersections of classes as type
  // arguments, an unbound type parameter can be an intersection such as
  // `(C1 & C2)`, which is a subtype of more than its constraint shows. After
  // it, a concrete super can be unified with the type parameter instead.
  // This comes before a union super is split, because the type parameter can
  // be the whole union.
  if(ra != NULL)
    return OVERLAP_MAYBE;

  token_id ia = ast_id(a);
  token_id ib = ast_id(b);
  pairs_t p;
  pairs_init(&p);

  if(ia == TK_UNIONTYPE)
  {
    add_children(&p, REL_SUB, a, b, true);
    return all_pairs(q, &p);
  }

  if(ib == TK_ISECTTYPE)
  {
    add_children(&p, REL_SUB, b, a, false);
    return all_pairs(q, &p);
  }

  // A subtype of a type parameter is a subtype of each of its constraints.
  if(rb != NULL)
  {
    if(rb->cons_len == 0)
      return OVERLAP_MAYBE;

    if(guard_stops_expansion(q))
      return OVERLAP_INDETERMINATE;

    for(size_t i = 0; i < rb->cons_len; i++)
      pairs_add(&p, REL_SUB, a, rb->cons[i]);

    return all_pairs(q, &p);
  }

  if((ia == TK_ISECTTYPE) && is_interface(b))
    return isect_sub_interface(q, a, b);

  if((ia == TK_ISECTTYPE) || (ib == TK_UNIONTYPE))
  {
    if(ia == TK_ISECTTYPE)
      add_children(&p, REL_SUB, a, b, true);

    if(ib == TK_UNIONTYPE)
      add_children(&p, REL_SUB, b, a, false);

    return any_pairs(q, &p);
  }

  if((ia == TK_TUPLETYPE) && (ib == TK_TUPLETYPE))
    return tuple_elementwise(q, REL_SUB, a, b);

  if(ia == TK_TUPLETYPE)
  {
    if(ib != TK_NOMINAL)
      return OVERLAP_MAYBE;

    return tuple_under_nominal(q, REL_SUB, a, b);
  }

  // A NO here holds only while subtype.c's is_single_sub_tuple has the same
  // rule.
  if(ib == TK_TUPLETYPE)
    return (ia == TK_NOMINAL) ? OVERLAP_NO : OVERLAP_MAYBE;

  if((ia == TK_NOMINAL) && (ib == TK_NOMINAL))
    return nominal_sub(q, a, b);

  return OVERLAP_MAYBE;
}

// A value of an unbound type parameter's type is a value of each of its
// constraints.
static overlap_t var_value(query_t* q, node_t* root, ast_t* other)
{
  if(root->cons_len == 0)
    return OVERLAP_MAYBE;

  if(guard_stops_expansion(q))
    return OVERLAP_INDETERMINATE;

  pairs_t p;
  pairs_init(&p);

  for(size_t i = 0; i < root->cons_len; i++)
    pairs_add(&p, REL_OVERLAP, root->cons[i], other);

  return all_pairs(q, &p);
}

static overlap_t overlap_step(query_t* q, ast_t* a, ast_t* b)
{
  node_t* ra;
  node_t* rb;

  if(!var_roots(q, a, b, &ra, &rb))
    return OVERLAP_MAYBE;

  // One value of a type parameter's type has that type.
  if((ra != NULL) && (ra == rb))
    return OVERLAP_MAYBE;

  ast_t* ba = (ra == NULL) ? NULL : binding_of(q->ctx, ra);

  if(ba != NULL)
    return relate(q, REL_OVERLAP, ba, b);

  ast_t* bb = (rb == NULL) ? NULL : binding_of(q->ctx, rb);

  if(bb != NULL)
    return relate(q, REL_OVERLAP, a, bb);

  token_id ia = ast_id(a);
  token_id ib = ast_id(b);
  pairs_t p;
  pairs_init(&p);

  if((ia == TK_UNIONTYPE) || (ib == TK_UNIONTYPE))
  {
    if(ia == TK_UNIONTYPE)
      add_children(&p, REL_OVERLAP, a, b, true);
    else
      add_children(&p, REL_OVERLAP, b, a, false);

    return any_pairs(q, &p);
  }

  if((ia == TK_ISECTTYPE) || (ib == TK_ISECTTYPE))
  {
    if(ia == TK_ISECTTYPE)
      add_children(&p, REL_OVERLAP, a, b, true);
    else
      add_children(&p, REL_OVERLAP, b, a, false);

    return all_pairs(q, &p);
  }

  if(ra != NULL)
    return var_value(q, ra, b);

  if(rb != NULL)
    return var_value(q, rb, a);

  if((ia == TK_TUPLETYPE) && (ib == TK_TUPLETYPE))
    return tuple_elementwise(q, REL_OVERLAP, a, b);

  if((ia == TK_TUPLETYPE) && (ib == TK_NOMINAL))
    return tuple_under_nominal(q, REL_OVERLAP, a, b);

  if((ib == TK_TUPLETYPE) && (ia == TK_NOMINAL))
    return tuple_under_nominal(q, REL_OVERLAP, b, a);

  if((ia == TK_NOMINAL) && (ib == TK_NOMINAL))
  {
    ast_t* da = nominal_def(a);
    ast_t* db = nominal_def(b);

    if((da == NULL) || (db == NULL))
      return OVERLAP_MAYBE;

    // A value of a bare type can also have the type `Pointer[None]`, so the
    // bare side is the sub even when `Pointer` is the concrete one.
    if(is_bare(a, q->opt) && is_pointer(b))
      return relate(q, REL_SUB, a, b);

    if(is_bare(b, q->opt) && is_pointer(a))
      return relate(q, REL_SUB, b, a);

    // A value of a concrete type is an instance of exactly that type, so it
    // has the other type only if that type is a supertype.
    if(is_concrete_def(da))
      return relate(q, REL_SUB, a, b);

    if(is_concrete_def(db))
      return relate(q, REL_SUB, b, a);

    // Two traits or interfaces give MAYBE without comparing their methods,
    // unless one is bare and the other isn't. That NO holds only while
    // subtype.c's is_nominal_sub_structural_members and
    // nominal_provides_trait make no type a subtype of two such types.
    if(is_bare(a, q->opt) != is_bare(b, q->opt))
      return OVERLAP_NO;

    return OVERLAP_MAYBE;
  }

  return OVERLAP_MAYBE;
}

static overlap_t dispatch(query_t* q, rel_t rel, ast_t* a, ast_t* b)
{
  switch(rel)
  {
    case REL_UNIFY:
      return unify_step(q, a, b);

    case REL_SUB:
      return sub_step(q, a, b);

    case REL_OVERLAP:
      return overlap_step(q, a, b);
  }

  return OVERLAP_MAYBE;
}

static int head_union;
static int head_isect;
static int head_tuple;
static int head_other;

static const void* head_of(ast_t* t)
{
  switch(ast_id(t))
  {
    case TK_NOMINAL:
      return (ast_data(t) != NULL) ? (const void*)ast_data(t) : &head_other;

    case TK_TYPEPARAMREF:
    {
      ast_t* def = (ast_t*)ast_data(t);
      return (def != NULL) ? (const void*)typeparam_root(def) : &head_other;
    }

    case TK_UNIONTYPE:
      return &head_union;

    case TK_ISECTTYPE:
      return &head_isect;

    case TK_TUPLETYPE:
      return &head_tuple;

    default:
      return &head_other;
  }
}

static bucket_t* bucket_get(ctx_t* ctx, rel_t rel, const void* head_a,
  const void* head_b)
{
  bucket_t key;
  key.rel = rel;
  key.head_a = head_a;
  key.head_b = head_b;
  size_t index = HASHMAP_UNKNOWN;
  bucket_t* b = overlap_buckets_get(&ctx->buckets, &key, &index);

  if(b != NULL)
    return b;

  b = POOL_ALLOC(bucket_t);
  memset(b, 0, sizeof(bucket_t));
  b->rel = rel;
  b->head_a = head_a;
  b->head_b = head_b;
  overlap_buckets_putindex(&ctx->buckets, b, index);
  return b;
}

static void stack_push(ctx_t* ctx, rel_t rel, ast_t* a, ast_t* b, size_t size,
  bucket_t* bucket)
{
  ctx->frames = (frame_t*)grow(ctx->frames, &ctx->frame_cap, ctx->frame_len,
    sizeof(frame_t));
  size_t index = ctx->frame_len++;
  frame_t* f = &ctx->frames[index];
  memset(f, 0, sizeof(frame_t));
  f->rel = rel;
  f->a = a;
  f->b = b;
  f->size = size;
  f->bucket = bucket;
  f->gen = ctx->next_gen++;
  f->trail_start = ctx->trail_len;

  bucket->frames = (size_t*)grow(bucket->frames, &bucket->cap, bucket->len,
    sizeof(size_t));
  bucket->frames[bucket->len++] = index;
}

static void reads_free(overlap_reads_t* reads)
{
  overlap_reads_destroy(reads);
  POOL_FREE(overlap_reads_t, reads);
}

// Lists `e` with the deepest frame it depends on.
static void dependents_add(ctx_t* ctx, memo_entry_t* e)
{
  pony_assert(e->dep_count > 0);
  size_t index = e->deps[e->dep_count - 1].index;
  frame_t* f = &ctx->frames[index];
  f->dependents = (memo_entry_t**)grow(f->dependents, &f->dependents_cap,
    f->dependents_len, sizeof(memo_entry_t*));
  e->list_frame = index;
  e->list_pos = f->dependents_len;
  f->dependents[f->dependents_len++] = e;
}

static void dependents_remove(ctx_t* ctx, memo_entry_t* e)
{
  if(e->list_frame == NO_FRAME)
    return;

  frame_t* f = &ctx->frames[e->list_frame];
  memo_entry_t* last = f->dependents[--f->dependents_len];
  f->dependents[e->list_pos] = last;
  last->list_pos = e->list_pos;
  e->list_frame = NO_FRAME;
}

static void memo_put(query_t* q, size_t hash, frame_t* f, overlap_t result,
  bool with_deps)
{
  ctx_t* ctx = q->ctx;
  memo_entry_t key;
  memset(&key, 0, sizeof(memo_entry_t));
  key.hash = hash;
  key.rel = f->rel;
  key.a = f->a;
  key.b = f->b;
  key.query = q;
  size_t index = HASHMAP_UNKNOWN;
  memo_entry_t* e = overlap_memo_get(&ctx->memo, &key, &index);

  if(e == NULL)
  {
    e = POOL_ALLOC(memo_entry_t);
    memset(e, 0, sizeof(memo_entry_t));
    e->hash = hash;
    e->rel = f->rel;

    // A key needs a copy to hold placeholders, or to outlive the frame that
    // keeps the tree it is part of. The other trees stay until the query
    // ends.
    e->owns_keys = frame_owned(ctx, f->a) || frame_owned(ctx, f->b) ||
      ((q->opaque_len > 0) &&
        (has_opaque_ref(q, f->a) || has_opaque_ref(q, f->b)));

    if(e->owns_keys)
    {
      e->a = key_copy(q, f->a);
      e->b = key_copy(q, f->b);
    } else {
      e->a = f->a;
      e->b = f->b;
    }

    e->list_frame = NO_FRAME;
    overlap_memo_putindex(&ctx->memo, e, index);
  } else {
    dependents_remove(ctx, e);

    if(e->reads != NULL)
      ponyint_pool_free_size(e->count * sizeof(read_t), e->reads);

    if(e->deps != NULL)
      ponyint_pool_free_size(e->dep_count * sizeof(dep_t), e->deps);
  }

  e->result = result;
  e->reads = NULL;
  e->count = (f->reads == NULL) ? 0 : overlap_reads_size(f->reads);
  e->deps = NULL;
  e->dep_count = with_deps ? f->dep_len : 0;

  if(e->dep_count > 0)
  {
    e->deps = (dep_t*)ponyint_pool_alloc_size(e->dep_count * sizeof(dep_t));

    for(size_t i = 0; i < e->dep_count; i++)
    {
      e->deps[i].index = f->deps[i];
      e->deps[i].gen = ctx->frames[f->deps[i]].gen;
    }

    dependents_add(ctx, e);
  }

  if(e->count == 0)
    return;

  // Copying the read set takes time and memory in proportion to its size.
  tick_n(&validation_count, e->count);
  e->reads = (read_t*)ponyint_pool_alloc_size(e->count * sizeof(read_t));
  size_t i = HASHMAP_BEGIN;
  size_t k = 0;
  read_key_t* r;

  while((r = overlap_reads_next(f->reads, &i)) != NULL)
  {
    e->reads[k].key = r;
    e->reads[k].version = key_version(r);
    k++;
  }

  pony_assert(k == e->count);
}

// Whether a remembered result holds in the current state and stack. Every
// part of the read set is checked.
static bool memo_valid(ctx_t* ctx, memo_entry_t* e)
{
  if(e->dep_count > 0)
  {
    // Frames leave the stack innermost first, so while the last frame the
    // result depends on is in progress, so are the others.
    dep_t* last = &e->deps[e->dep_count - 1];

    if((last->index >= ctx->frame_len) ||
      (ctx->frames[last->index].gen != last->gen))
      return false;
  }

  // Counting the whole read set at once keeps the count the same whatever
  // order the reads are in.
  if(!tick_n(&validation_count, e->count))
    return false;

  for(size_t i = 0; i < e->count; i++)
  {
    if(key_version(e->reads[i].key) != e->reads[i].version)
      return false;
  }

  return true;
}

// Remembered results.
//
// A result depends on the pair, on the state of the classes it read, and,
// through revisits and the guard, on the frames in progress. A frame's read
// set holds the link of every union-find node on every find path that it or
// a frame inside it walked, the binding of every class whose binding they
// used, and the read sets of the remembered results they used. An entry
// stores the version of each part it read when the frame finished, and it is
// used again only while every one of those versions is unchanged, so the
// classes it read are in the same state.
//
// A frame also records which frames below it its result depends on: the
// frame a revisit reached, the frames the guard counted when it stopped a
// step, and the frames that a remembered result it used depends on. A frame
// passes the ones below its parent on to its parent when it ends.
//
// - NO is remembered, with no frames, unless the work limit, the work budget
//   or the depth limit stopped the query. The state it was found in either
//   equals the state where it is used, or the trail has restored a change it
//   read, which changes a version. A revisit inside it gave MAYBE, the most
//   permissive answer, and the guard gave INDETERMINATE, so the NO doesn't
//   rest on a frame in progress.
// - MAYBE and INDETERMINATE are remembered when the frame ended with the trail
//   where it started and no limit stopped the query, so their end state is
//   their start state. An entry with frames is used again only while the
//   innermost of those frames is still in progress, so the revisits and guard
//   stops it rests on would happen again.
//   When that frame ends, settle_dependents frees the entry, or makes it rest
//   on that frame's own frames.
//
// Neither kind of entry can turn a result into a false NO: a NO entry is a
// proof wherever it is used, and the other entries hold no NO. A result found
// in one stack can still differ from the result a recomputation in another
// stack would find, because more frames in progress mean more revisits and
// guard stops, which only make a result more permissive. So on expansive
// cycles the order in which the engine meets pairs can decide between NO and
// INDETERMINATE, or between MAYBE and INDETERMINATE; both are sound.
//
// Entries with frames let the steps under one frame share a result. The keys
// count the method type parameters of the comparisons in progress as one
// type (see key_same). So when the methods of a definition give pairs that
// differ only in those type parameters, the methods share one entry. A cycle
// whose methods all grow the type arguments the same way then does the work
// of one method at each level, not of all of them. Methods that grow the type
// arguments in different ways make different pairs, which share nothing, and
// OVERLAP_BUDGET bounds that work.
//
// Each read set goes only into the innermost frame, and a finished frame's
// set goes into its parent's, so every enclosing frame ends with the same set
// as when each read goes into every frame. The engine doesn't count the
// merges. Each merge moves at most one entry for each part of each
// union-find node, and the nodes are the type parameters that the query's
// types and the definitions they reach name, so the merges add at most that
// many operations to each counted step.

// e's frames with the deepest one, f at `depth`, replaced by f's own frames.
static void promote(ctx_t* ctx, memo_entry_t* e, frame_t* f, size_t depth)
{
  pony_assert(e->deps[e->dep_count - 1].index == depth);
  size_t old_count = e->dep_count;
  size_t cap = (old_count - 1) + f->dep_len;
  dep_t* deps = NULL;
  size_t count = 0;

  if(cap > 0)
  {
    deps = (dep_t*)ponyint_pool_alloc_size(cap * sizeof(dep_t));
    size_t i = 0;
    size_t j = 0;

    // Both lists are ascending and below `depth`: merge them, dropping
    // duplicates.
    while((i < (old_count - 1)) || (j < f->dep_len))
    {
      size_t index;

      if((j == f->dep_len) ||
        ((i < (old_count - 1)) && (e->deps[i].index < f->deps[j])))
      {
        index = e->deps[i++].index;
      } else {
        index = f->deps[j++];

        if((i < (old_count - 1)) && (e->deps[i].index == index))
          i++;
      }

      deps[count].index = index;
      deps[count].gen = ctx->frames[index].gen;
      count++;
    }
  }

  ponyint_pool_free_size(old_count * sizeof(dep_t), e->deps);

  if(count == 0)
  {
    e->deps = NULL;
  } else if(count < cap) {
    e->deps = (dep_t*)ponyint_pool_alloc_size(count * sizeof(dep_t));
    memcpy(e->deps, deps, count * sizeof(dep_t));
    ponyint_pool_free_size(cap * sizeof(dep_t), deps);
  } else {
    e->deps = deps;
  }

  e->dep_count = count;

  if(count > 0)
    dependents_add(ctx, e);
}

// Settles the remembered results that rest on the frame f at `depth`, which
// is ending. They hold only while f is in progress, so each is freed, unless
// f ended with MAYBE or INDETERMINATE and the trail where it started, and no
// limit stopped the query. Then f itself holds wherever its own frames are in
// progress, and so does each result that rests on f, which then rests on f's
// frames instead. None of these results is NO, so this can't make a result a
// false NO.
static void settle_dependents(ctx_t* ctx, frame_t* f, size_t depth,
  bool promotes)
{
  while(f->dependents_len > 0)
  {
    memo_entry_t* e = f->dependents[--f->dependents_len];
    e->list_frame = NO_FRAME;

    if(promotes)
    {
      promote(ctx, e, f, depth);
      continue;
    }

    memo_entry_t key;
    memset(&key, 0, sizeof(memo_entry_t));
    key.hash = e->hash;
    key.exact = e;
    memo_entry_t* removed = overlap_memo_remove(&ctx->memo, &key);
    pony_assert(removed == e);
    (void)removed;
    memo_free(e);
  }

  if(f->dependents != NULL)
    ponyint_pool_free_size(f->dependents_cap * sizeof(memo_entry_t*),
      f->dependents);
}

// Frees the trees of the frame f at `depth`, or, when bindings the frame made
// and kept can point into them, hands them to the parent, or to the query
// when f is the outermost frame.
static void release_trees(query_t* q, frame_t* f, size_t depth, bool keep_them)
{
  ctx_t* ctx = q->ctx;

  for(size_t i = 0; i < f->trees.len; i++)
  {
    ast_t* t = f->trees.trees[i];

    if(keep_them && (depth > 0))
    {
      tree_list_add(&ctx->frames[depth - 1].trees, t);
      continue;
    }

    overlap_owned_remove(&ctx->owned, t);

    if(keep_them)
      tree_list_add(&q->trees, t);
    else
      ast_free_unattached(t);
  }

  f->trees.len = 0;
  tree_list_free(&f->trees);
}

static void stack_pop(query_t* q, size_t hash, overlap_t result)
{
  ctx_t* ctx = q->ctx;
  size_t depth = ctx->frame_len - 1;
  frame_t* f = &ctx->frames[depth];
  bucket_t* bucket = f->bucket;
  pony_assert((bucket->len > 0) && (bucket->frames[bucket->len - 1] == depth));
  bucket->len--;

  bool unchanged = ctx->trail_len == f->trail_start;
  bool remember = !limit_hit && ((result == OVERLAP_NO) || unchanged);

  if(remember)
    memo_put(q, hash, f, result, result != OVERLAP_NO);

  settle_dependents(ctx, f, depth, remember && (result != OVERLAP_NO));
  release_trees(q, f, depth, !unchanged);
  ctx->frame_len--;

  if(depth == 0)
  {
    pony_assert(f->dep_len == 0);

    if(f->deps != NULL)
      ponyint_pool_free_size(f->dep_cap * sizeof(size_t), f->deps);

    if(f->reads != NULL)
      reads_free(f->reads);

    return;
  }

  frame_t* parent = &ctx->frames[depth - 1];

  // depend() records for the innermost frame, which is now the parent.
  for(size_t i = 0; i < f->dep_len; i++)
    depend(ctx, f->deps[i]);

  if(f->deps != NULL)
    ponyint_pool_free_size(f->dep_cap * sizeof(size_t), f->deps);

  if(f->reads == NULL)
    return;

  if(parent->reads == NULL)
  {
    parent->reads = f->reads;
    return;
  }

  overlap_reads_t* big = parent->reads;
  overlap_reads_t* small = f->reads;

  if(overlap_reads_size(small) > overlap_reads_size(big))
  {
    big = f->reads;
    small = parent->reads;
  }

  size_t i = HASHMAP_BEGIN;
  read_key_t* r;

  while((r = overlap_reads_next(small, &i)) != NULL)
  {
    size_t index = HASHMAP_UNKNOWN;

    if(overlap_reads_get(big, r, &index) == NULL)
      overlap_reads_putindex(big, r, index);
  }

  reads_free(small);
  parent->reads = big;
}

static bool same_pair(rel_t rel, frame_t* f, ast_t* a, ast_t* b)
{
  if(type_same_tree(f->a, a) && type_same_tree(f->b, b))
    return true;

  return (rel == REL_UNIFY) && type_same_tree(f->a, b) &&
    type_same_tree(f->b, a);
}

static overlap_t relate(query_t* q, rel_t rel, ast_t* a, ast_t* b)
{
  if(!tick(&step_count))
    return OVERLAP_INDETERMINATE;

  if((a == NULL) || (b == NULL))
    return OVERLAP_MAYBE;

  if(q->closed)
  {
    ast_t* na = norm(q, a);
    ast_t* nb = norm(q, b);

    if((na == NULL) || (nb == NULL))
      return OVERLAP_MAYBE;

    if(!depth_enter(q))
      return OVERLAP_INDETERMINATE;

    overlap_t r = dispatch(q, rel, na, nb);
    q->depth--;
    return r;
  }

  ctx_t* ctx = ctx_get(q);
  size_t size = type_size(a) + type_size(b);

  // Hashing the pair, and comparing it with a remembered pair, take time in
  // proportion to its size.
  if(!tick_n(&node_count, size))
    return OVERLAP_INDETERMINATE;

  size_t hash = pair_hash(q, rel, a, b);
  memo_entry_t key;
  memset(&key, 0, sizeof(memo_entry_t));
  key.hash = hash;
  key.rel = rel;
  key.a = a;
  key.b = b;
  key.query = q;
  size_t index = HASHMAP_UNKNOWN;
  memo_entry_t* e = overlap_memo_get(&ctx->memo, &key, &index);

  if(e != NULL)
  {
    bool valid = memo_valid(ctx, e);

    if(limit_hit)
      return OVERLAP_INDETERMINATE;

    if(valid && !tick_n(&scan_count, e->dep_count))
      return OVERLAP_INDETERMINATE;

    if(valid)
    {
      for(size_t i = 0; i < e->count; i++)
        record_read(ctx, e->reads[i].key);

      for(size_t i = 0; i < e->dep_count; i++)
        depend(ctx, e->deps[i].index);

      return e->result;
    }
  }

  ast_t* na = norm(q, a);
  ast_t* nb = norm(q, b);

  if((na == NULL) || (nb == NULL))
    return OVERLAP_MAYBE;

  bucket_t* bucket = bucket_get(ctx, rel, head_of(na), head_of(nb));

  // A revisit assumes the pair holds. The frames above the revisited one now
  // rest on that assumption.
  for(size_t i = 0; i < bucket->len; i++)
  {
    if(!tick(&scan_count))
      return OVERLAP_INDETERMINATE;

    size_t idx = bucket->frames[i];

    // Only a pair of the same size can be the same pair, and comparing two
    // pairs takes time in proportion to their size, so such a frame counts
    // as that many frames examined.
    if(ctx->frames[idx].size != size)
      continue;

    if(!tick_n(&scan_count, size - 1))
      return OVERLAP_INDETERMINATE;

    if(same_pair(rel, &ctx->frames[idx], a, b))
    {
      depend(ctx, idx);
      return OVERLAP_MAYBE;
    }
  }

  if(!depth_enter(q))
    return OVERLAP_INDETERMINATE;

  stack_push(ctx, rel, a, b, size, bucket);

  bool expands = ((ast_id(na) == TK_NOMINAL) && (ast_id(nb) == TK_NOMINAL)) ||
    ((rel == REL_SUB) && (ast_id(na) == TK_ISECTTYPE) && is_interface(nb));

  overlap_t r;

  if(expands && guard_trips(ctx))
    r = OVERLAP_INDETERMINATE;
  else
    r = dispatch(q, rel, na, nb);

  stack_pop(q, hash, r);
  q->depth--;
  return r;
}

overlap_t could_overlap(ast_t* a, ast_t* b, pass_opt_t* opt)
{
  pony_assert(!query_running);
  query_running = true;
  step_count = 0;
  validation_count = 0;
  occurs_visit_count = 0;
  scan_count = 0;
  node_count = 0;
  limit_hit = false;
  active_limit = ((work_limit != 0) && (work_limit < OVERLAP_BUDGET)) ?
    work_limit : OVERLAP_BUDGET;

  query_t q;
  memset(&q, 0, sizeof(query_t));
  q.opt = opt;

  ast_t* sa = strip(&q, a);
  ast_t* sb = strip(&q, b);
  q.closed = (sa != NULL) && (sb != NULL) && closed(&q, sa) && closed(&q, sb);

  overlap_t r = relate(&q, REL_OVERLAP, sa, sb);

  if(limit_hit)
    r = OVERLAP_INDETERMINATE;

  pony_assert(q.depth == 0);
  query_free(&q);
  query_running = false;
  return r;
}

size_t overlap_step_count(void)
{
  return step_count;
}

size_t overlap_validation_count(void)
{
  return validation_count;
}

size_t overlap_occurs_visit_count(void)
{
  return occurs_visit_count;
}

size_t overlap_scan_count(void)
{
  return scan_count;
}

size_t overlap_node_count(void)
{
  return node_count;
}

void overlap_set_work_limit(size_t limit)
{
  work_limit = limit;
}

bool overlap_limit_hit(void)
{
  return limit_hit;
}
