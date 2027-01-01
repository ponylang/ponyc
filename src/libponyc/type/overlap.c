#include "overlap.h"
#include "reify.h"
#include "subtype.h"
#include "typealias.h"
#include "viewpoint.h"
#include "typeparam.h"
#include "../pkg/package.h"
#include "../pkg/program.h"
#include "../../libponyrt/ds/fun.h"
#include "../../libponyrt/ds/hash.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <string.h>

/*
 * The engine relates two types with four relations that share one
 * substitution per top-level query:
 *
 * - REL_UNIFY: can the two types become the same type (an invariant position,
 *   such as a type argument)?
 * - REL_BIND: the same for a type parameter's binding and another type that the
 *   type parameter must be. The capability of these two themselves isn't known,
 *   because each use of a type parameter can change it, as `A!` does.
 * - REL_SUB: can the first type become a subtype of the second?
 * - REL_OVERLAP: can one runtime value have both types?
 *
 * Every type parameter is a variable, except the method type parameters of
 * the method comparisons in progress (see method_check). The substitution is
 * a union-find over the type parameters' root definitions, with a set of
 * bindings and a set of constraints for each class (see the Bindings
 * comment). Only REL_UNIFY and REL_BIND bind or link, and only where every
 * solution of the conjuncts checked so far must bind or link the same way, so
 * a binding never removes a solution. That is what makes OVERLAP_NO a proof:
 * each rule that returns it shows that no instantiation consistent with the
 * forced bindings satisfies the relation.
 *
 * A disjunction of two or more alternatives tries each one from the same state
 * and restores the state after each one, even after one that succeeds,
 * because no alternative is forced. A disjunction of one alternative runs it
 * without a restore: that alternative must hold, so the bindings it makes are
 * forced.
 *
 * Each type the relations see is in canonical form (see canon_measure), and
 * the engine sorts the lists it walks: types with cmp_type, which orders
 * definitions by key (see def_key), and a type's methods by name. So, except
 * as the Keys comment says, the order of the declarations, of a type's
 * methods, of the members of a union, an intersection or a provides list,
 * and of the two types of a query changes neither the result nor the work.
 */

typedef enum
{
  REL_UNIFY,
  REL_BIND,
  REL_SUB,
  REL_OVERLAP
} rel_t;

static bool is_unify(rel_t rel)
{
  return (rel == REL_UNIFY) || (rel == REL_BIND);
}

// The most operations that one query counts before it stops with
// OVERLAP_INDETERMINATE. A call can run two queries (see could_overlap). The
// engine counts its own work, in five counts that the budget limits together:
//
// - Steps: relation steps; methods examined by shape, and lookups of a method
//   in a type; the entries of the provides lists the engine walks, and the
//   traits it finds and looks up there; the members of a type it walks to
//   find a method's position for a key; the types it visits to flatten
//   intersections; the pairs it builds from the terms of a class (see
//   add_class_terms); the members of each union or intersection it splits
//   (see split_keeps); the types it puts in or replaces in a set of types
//   that one value must have, and the classes whose terms such a set holds
//   (see shared_value); the bindings it copies when it links two classes;
//   and CLOSED_PAIR_COST for each pair it gives subtype.c.
// - Validations: the saved versions it checks to decide whether a remembered
//   result still holds, or copies to remember one.
// - Occurs visits: the types the occurs check visits, and the nodes of the
//   leaves and type arguments it searches.
// - Scans: the frames in progress it examines to find a repeated step or to
//   stop a growing chain, once for each node of the frame's pair where it
//   compares the pair in full; and the frames that a remembered result adds to
//   what a step depends on.
// - Nodes: the nodes of the trees it makes, puts in canonical form and sorts,
//   where a copy of a method counts its signature and one node for each
//   default argument (see signature_nodes); the size of each pair it hashes
//   and compares, or gives subtype.c; the sizes of the types it compares to
//   find or merge the bindings and constraints of classes, or to find a union
//   in a set of types that one value must have; the nodes it visits to find
//   whether a type holds no type parameter; and the size of each alias
//   reference whose unfold it looks up.
//
// It doesn't count the rest of the work of building the keys of definitions
// (see def_key): a query builds the key of each definition it meets once, so
// that work depends only on which definitions it meets. The counts also
// don't follow the time that one comparison of two keys takes, which grows
// with the bytes the two keys share at their start: with the length of names
// and with the depth of nested anonymous definitions.
//
// The engine gives subtype.c only a pair that holds no type parameter and that
// the rules that compare no types don't decide (see closed_sub), and counts the
// pair's size and CLOSED_PAIR_COST. It doesn't count subtype.c's work, except
// for calls of could_overlap that subtype.c gets to. So one query gives
// subtype.c at most about OVERLAP_BUDGET / CLOSED_PAIR_COST pairs, and a union
// of more classes than that against an interface whose methods they have with
// other types in their signatures stops at the budget. The budget doesn't bound
// the time subtype.c takes. Each pair takes as long as subtype.c takes on it,
// so a query whose pairs are slow in subtype.c, such as the pairs of
// ponylang/ponyc#8091, can take up to about OVERLAP_BUDGET / CLOSED_PAIR_COST
// times as long as one such pair.
//
// The budget also limits how far other shapes reach. A class can hold a few
// tens of distinct bindings before the query stops, as the engine relates each
// new binding with each binding of the class, and a value of the class relates
// each pair of its terms; larger bindings take more work each, so fewer of them
// fit. An intersection with bound type parameters against an interface takes
// one walk for each choice of bindings (see isect_sub_interface): with two
// bindings for each class of a chain, the query stops at a chain of about seven
// classes.
//
// The work doesn't depend on the order of declarations, methods, members or
// arguments, except as the Keys comment says, so neither does where a query
// stops. A query that stops at the budget gives a result that depends on how
// much work the engine needed, so the result can change after a change that
// makes the engine do more work, or after a definition is renamed. The
// match checks act on a stop: it never exempts a check and never gives
// "can never match", and where a capability check then fails, the error
// says that the check stopped before it decided. In code generation, a
// match result that rests on a stop, an acceptance included, and a trace
// probe that does are compile errors. So a stop can make a valid program
// fail to compile, but can't make the compiler accept an unsound one, and
// the budget must stay high enough that real programs don't reach it.
#define OVERLAP_BUDGET 250000

// The steps that each pair the engine gives to subtype.c counts, whatever
// work subtype.c does on it (see OVERLAP_BUDGET). It is high enough that one
// query gives subtype.c at most a few hundred pairs, and low enough that a
// query that gives subtype.c a few pairs stays far below the budget.
#define CLOSED_PAIR_COST 1000

// The most calls of relate, open_walk, occurs_walk and flatten_isect that a
// query has in progress at once, with those of the queries that it runs inside
// (see could_overlap). Each of them goes down one level of a type,
// of an alias or of a binding, and calls itself or the others for the next
// level. A query that needs more stops with OVERLAP_INDETERMINATE, like one
// that reaches the budget. A relation step in progress holds several nested
// C calls, more than any of the other three, so this limit bounds the C stack
// that the engine takes for a query. In a debug build, 128 nested calls take
// up to about 310 KB, which fits within a 1 MB stack but not within 128 KB.
// A call of subtype.c for a pair that holds no type parameter takes more
// stack on top of that. subtype.c limits that stack only for a check that comes
// back to the same definitions with other type arguments (see
// SUBTYPE_DEPTH_LIMIT). A check through a long chain of distinct definitions
// takes stack in proportion to the chain's length.
//
// ponyc requests a stack of PONY_COMPILER_STACK_SIZE bytes (see
// CMakeLists.txt) to check types. A program written in Pony that uses libponyc
// checks them on the runtime's scheduler threads. Those have the default size
// (see ponyint_thread_set_stack_size) unless the program calls
// use_compiler_stack_size, and a low memory limit can reduce the size that it
// sets. So a long chain that ponyc checks can overflow a scheduler thread's
// stack.
#define OVERLAP_MAX_DEPTH 128

// The counts of one call of could_overlap, and the limit of its query in
// progress. A call resets the counts when it starts, unless it runs inside
// another call on the same thread. Then it adds to the counts of that one, and
// has the same limit. Each other query sets active_limit, and each query clears
// limit_hit. work_limit stays until a test changes it. depth_count has the calls
// that count toward OVERLAP_MAX_DEPTH.
static __pony_thread_local bool query_running = false;
static __pony_thread_local size_t depth_count = 0;
static __pony_thread_local size_t step_count = 0;
static __pony_thread_local size_t validation_count = 0;
static __pony_thread_local size_t occurs_visit_count = 0;
static __pony_thread_local size_t scan_count = 0;
static __pony_thread_local size_t node_count = 0;
static __pony_thread_local size_t work_limit = 0;
static __pony_thread_local size_t active_limit = OVERLAP_BUDGET;
static __pony_thread_local bool limit_hit = false;

#ifndef PONY_NDEBUG
typedef struct work_counts_t
{
  size_t steps;
  size_t validations;
  size_t occurs_visits;
  size_t scans;
  size_t nodes;
} work_counts_t;

static work_counts_t counts_get(void)
{
  work_counts_t c = {step_count, validation_count, occurs_visit_count,
    scan_count, node_count};
  return c;
}

static void counts_set(work_counts_t c)
{
  step_count = c.steps;
  validation_count = c.validations;
  occurs_visit_count = c.occurs_visits;
  scan_count = c.scans;
  node_count = c.nodes;
}
#endif

static void counts_clear(void)
{
  step_count = 0;
  validation_count = 0;
  occurs_visit_count = 0;
  scan_count = 0;
  node_count = 0;
}

static size_t counts_total(void)
{
  return step_count + validation_count + occurs_visit_count + scan_count +
    node_count;
}

// Counts n operations. Returns false once the counters together pass the
// limit.
static bool tick_n(size_t* counter, size_t n)
{
  *counter += n;

  if(counts_total() > active_limit)
    limit_hit = true;

  return !limit_hit;
}

static bool tick(size_t* counter)
{
  return tick_n(counter, 1);
}

// A nominal type has five or six children: its package, its name, its type
// arguments, its capability, its `^`, and an optional sixth: the package
// name that the source wrote before the name, or TK_NONE. A nominal type that
// an alias unfolds to can have a seventh, a mark on a private type. The sixth
// and the seventh record only how the source spelled the type: in canonical
// form a nominal type has exactly six children, and the sixth is TK_NONE (see
// canon_in_place).
#define NOMINAL_CHILDREN 6

// The number of nodes in t. A nominal type counts as its canonical form
// does: a missing sixth child as one node, and no seventh. So the count of a
// nominal type doesn't depend on how the source spelled it or how the
// compiler built it. The rule for a missing sixth child keeps the count of a
// five-child nominal type equal to that of its canonical form. No current
// query reaches a nominal type with five children, so the rule is defensive.
static size_t tree_nodes(ast_t* t)
{
  size_t n = 1;
  size_t i = 0;
  bool nominal = ast_id(t) == TK_NOMINAL;

  for(ast_t* c = ast_child(t); c != NULL; c = ast_sibling(c), i++)
  {
    if(nominal && (i == NOMINAL_CHILDREN))
      break;

    n += tree_nodes(c);
  }

  if(nominal && (i == (NOMINAL_CHILDREN - 1)))
    n++;

  return n;
}

size_t type_size(ast_t* t)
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

// A class of the union-find. Only a root's bindings and constraints count.
typedef struct node_t node_t;

// A part of a node that a step read: its link or its bindings.
typedef struct read_key_t
{
  node_t* node;
  bool binding;
} read_key_t;

struct node_t
{
  ast_t* def;
  node_t* parent;

  // The class's bindings: each type that a forced unification made the class
  // equal to, sorted by cmp_type, with no two the same (see bind_add).
  ast_t** bindings;
  size_t bindings_len;
  size_t bindings_cap;

  // The class's constraints, sorted by cmp_type, with no two the same (see
  // uf_link).
  ast_t** cons;
  size_t cons_len;
  size_t cons_cap;
  size_t rank;

  // Each version changes to a fresh value from a counter when the part of
  // the node it covers changes, and goes back to the old value when the trail
  // restores the change. The counter never repeats a value within a query,
  // so two equal versions mean the same state of that part. The link version
  // covers the parent, the rank and the constraints, which a link changes.
  // The binding version covers the bindings.
  size_t link_version;
  size_t binding_version;

  // What a read set records for a read of this node's link or bindings.
  read_key_t link_key;
  read_key_t binding_key;

  // The stamp of the last walk that marked the node (see stamp_mark).
  size_t stamp;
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
  if(n->bindings != NULL)
    ponyint_pool_free_size(n->bindings_cap * sizeof(ast_t*), n->bindings);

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
  bool derived;
  ast_t* a;
  ast_t* b;
  overlap_t result;
  read_t* reads;
  size_t count;

  // The frames in progress the result depends on, in stack order. The entry
  // holds only while the last of them is still on the stack.
  dep_t* deps;
  size_t dep_count;

  // Whether the entry holds only outside of the alternatives of disjunctions
  // (see unify_linked).
  bool outside_only;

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
// REL_UNIFY and REL_BIND the pair of heads has no order.
typedef struct bucket_t
{
  rel_t rel;
  bool derived;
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
  size_t rel = ((size_t)b->rel * 2) + (b->derived ? 1 : 0);

  if(is_unify(b->rel))
    return ponyint_hash_size((ha + hb) ^ (ha * hb) ^ rel);

  return ponyint_hash_size(ha ^ (hb * 31) ^ rel);
}

static bool bucket_cmp(bucket_t* a, bucket_t* b)
{
  if((a->rel != b->rel) || (a->derived != b->derived))
    return false;

  if((a->head_a == b->head_a) && (a->head_b == b->head_b))
    return true;

  return is_unify(a->rel) && (a->head_a == b->head_b) &&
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
  bool derived;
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

  // Whether the result holds only outside of the alternatives of disjunctions
  // (see unify_linked).
  bool outside_only;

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
    // and list of constraints before the link.
    struct
    {
      node_t* root;
      size_t rank;
      ast_t** cons;
      size_t cons_len;
      size_t cons_cap;
    } link;

    // TRAIL_BIND: the position of the binding that was added.
    size_t index;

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

// A set of definitions, which the program owns.
DECLARE_HASHMAP(overlap_defs, overlap_defs_t, ast_t);
DEFINE_HASHMAP(overlap_defs, overlap_defs_t, ast_t, owned_hash, owned_cmp,
  NULL);

// The traits that the definition `def` provides (see provided_traits).
typedef struct provided_t
{
  ast_t* def;
  overlap_defs_t traits;
} provided_t;

static size_t provided_hash(provided_t* e)
{
  return ponyint_hash_ptr(e->def);
}

static bool provided_cmp(provided_t* a, provided_t* b)
{
  return a->def == b->def;
}

static void provided_free(provided_t* e)
{
  overlap_defs_destroy(&e->traits);
  POOL_FREE(provided_t, e);
}

DECLARE_HASHMAP(overlap_provided, overlap_provided_t, provided_t);
DEFINE_HASHMAP(overlap_provided, overlap_provided_t, provided_t,
  provided_hash, provided_cmp, provided_free);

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

// The key of a definition: a string of bytes, compared byte by byte, that
// orders definitions the same way in every compile and on every platform
// (see def_key).
typedef struct def_key_t
{
  ast_t* def;
  uint8_t* bytes;
  size_t len;
  size_t cap;
} def_key_t;

static size_t def_key_hash(def_key_t* k)
{
  return ponyint_hash_ptr(k->def);
}

static bool def_key_cmp(def_key_t* a, def_key_t* b)
{
  return a->def == b->def;
}

static void def_key_free(def_key_t* k)
{
  if(k->bytes != NULL)
    ponyint_pool_free_size(k->cap, k->bytes);

  POOL_FREE(def_key_t, k);
}

DECLARE_HASHMAP(overlap_def_keys, overlap_def_keys_t, def_key_t);
DEFINE_HASHMAP(overlap_def_keys, overlap_def_keys_t, def_key_t, def_key_hash,
  def_key_cmp, def_key_free);

// A method, its type, and its position among the methods of its type that
// have its name (see program_method_positions).
typedef struct method_pos_t
{
  ast_t* method;
  ast_t* def;
  size_t position;
} method_pos_t;

static size_t method_pos_hash(method_pos_t* e)
{
  return ponyint_hash_ptr(e->method);
}

static bool method_pos_cmp(method_pos_t* a, method_pos_t* b)
{
  return a->method == b->method;
}

static void method_pos_free(method_pos_t* e)
{
  POOL_FREE(method_pos_t, e);
}

DECLARE_HASHMAP(overlap_method_pos, overlap_method_pos_t, method_pos_t);
DEFINE_HASHMAP(overlap_method_pos, overlap_method_pos_t, method_pos_t,
  method_pos_hash, method_pos_cmp, method_pos_free);

// The keys of the definitions that one query has compared, and the
// positions of the methods of each type whose methods those keys name.
typedef struct overlap_keys_t
{
  overlap_def_keys_t defs;
  overlap_method_pos_t positions;
  overlap_defs_t indexed;
} overlap_keys_t;

static overlap_keys_t* keys_new(void)
{
  overlap_keys_t* keys = POOL_ALLOC(overlap_keys_t);
  overlap_def_keys_init(&keys->defs, 16);
  overlap_method_pos_init(&keys->positions, 16);
  overlap_defs_init(&keys->indexed, 8);
  return keys;
}

static void keys_free(overlap_keys_t* keys)
{
  if(keys == NULL)
    return;

  overlap_def_keys_destroy(&keys->defs);
  overlap_method_pos_destroy(&keys->positions);
  overlap_defs_destroy(&keys->indexed);
  POOL_FREE(overlap_keys_t, keys);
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

  // The last stamp that stamp_new gave.
  size_t last_stamp;
} ctx_t;

struct query_t
{
  pass_opt_t* opt;
  ctx_t* ctx;

  // Both types are closed (see closed), so no step needs the substitution,
  // the memo or the stack.
  bool closed;

  // The relation step in progress was reached through a type parameter's
  // binding or constraint (see all_pairs_bound), or through the methods of an
  // intersection whose members were found by following a binding (see
  // isect_sub_interface).
  bool derived;

  // The roots of the method type parameters of the method comparisons in
  // progress. While they are here, no step binds or links through a reference
  // to one of them (see opaque_placeholder).
  ast_t** opaque;
  size_t opaque_len;
  size_t opaque_cap;

  // The narrowings that the two types of the query name (see note_narrowings).
  ast_t** narrowings;
  size_t narrowings_len;
  size_t narrowings_cap;

  // A reference to each type parameter that the two types of the query name,
  // or NULL if they name none (see note_named_typeparams).
  ast_t* named_typeparams;

  // Trees that stay until the query ends: the inputs, the constraints of the
  // union-find nodes, and the trees of frames that finished with bindings that
  // point into them.
  tree_list_t trees;

  // Every alias unfold of the query, kept until it ends. unfold_index maps
  // each distinct alias reference to its position in this list (see unfold).
  tree_list_t unfolds;
  alias_memo_t* unfold_index;

  // The unfolds whose expansion open_walk found to hold a type parameter or
  // an arrow, which no later step of the query changes.
  unfold_set_t open_unfolds;

  // The results of structural's check for missing methods, of subtype.c for
  // pairs that hold no type parameter, and of the walk of provides lists
  // (see provided_traits). NULL until first used.
  overlap_avail_t* avail;
  overlap_closed_t* closed_results;
  overlap_provided_t* provided;

  // The alternatives of disjunctions in progress (see any_of).
  size_t alternatives;

  // In an acyclic query, no class can reach itself through its bindings:
  // unify_var and unify_classes leave out each binding and link that would
  // allow it. Such a query also skips the steps that unify_linked adds, and
  // the guard counts every step on two nominal types. `differs` says whether a
  // query that isn't acyclic did something that an acyclic one wouldn't (see
  // could_overlap).
  bool acyclic;
  bool differs;

  // The keys of the definitions the query has compared (see def_key). NULL
  // until first used.
  overlap_keys_t* keys;

#ifndef PONY_NDEBUG
  // The keys that only the checks of a debug build use (see check_begin).
  overlap_keys_t* check_keys;
#endif
};

// Starts a call that counts toward OVERLAP_MAX_DEPTH. At the limit, the query
// stops, and the caller returns at once without the call.
static bool depth_enter(void)
{
  if(depth_count == OVERLAP_MAX_DEPTH)
  {
    limit_hit = true;
    return false;
  }

  depth_count++;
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

// Remembered results compare the method type parameters of the comparisons in
// progress as one type, which a stored key holds as a reference whose data is
// this placeholder. A unification or subtype step that reaches such a type
// parameter gives OVERLAP_MAYBE, and the occurs check gives OCC_UNKNOWN for
// it, without looking at which one it is or at its constraint. A method
// comparison relates no values, so no value step reaches one. So a NO found
// for a pair is a proof for every pair that differs from it only in which of
// these type parameters it names, or in whether two of its positions name the
// same one.
// The two pairs can still meet different revisits, because a revisit compares
// exact trees, but a revisit only makes a result more permissive.
//
// While the comparison is in progress, unify_var binds no term for which the
// occurs check gives OCC_UNKNOWN, and no step binds or links through a
// reference to such a type parameter. No earlier binding or link holds one,
// also if the types of the query name a type parameter of the method: the
// method that is compared then has other type parameters (see reify_member).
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

// REL_UNIFY and REL_BIND are symmetric, so both orders of a pair share one key.
static size_t pair_hash(query_t* q, rel_t rel, bool derived, ast_t* a,
  ast_t* b)
{
  size_t ha = key_hash(q, a);
  size_t hb = key_hash(q, b);
  size_t r = ((size_t)rel * 2) + (derived ? 1 : 0);

  if(is_unify(rel))
    return ponyint_hash_size((ha ^ hb) + (ha * hb) + r);

  return ponyint_hash_size((ha * 31) ^ (hb * 7) ^ r);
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

  if((probe->hash != stored->hash) || (probe->rel != stored->rel) ||
    (probe->derived != stored->derived))
    return false;

  if(q == NULL)
    return type_same_tree(stored->a, probe->a) &&
      type_same_tree(stored->b, probe->b);

  if(key_same(q, stored->a, probe->a) && key_same(q, stored->b, probe->b))
    return true;

  return is_unify(probe->rel) && key_same(q, stored->a, probe->b) &&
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

  // A link that stays keeps the root's list from before it (see uf_link).
  for(size_t i = 0; i < ctx->trail_len; i++)
  {
    trail_t* e = &ctx->trail[i];

    if((e->kind == TRAIL_LINK) && (e->old.link.cons != NULL))
      ponyint_pool_free_size(e->old.link.cons_cap * sizeof(ast_t*),
        e->old.link.cons);
  }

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

  if(q->provided != NULL)
  {
    overlap_provided_destroy(q->provided);
    POOL_FREE(overlap_provided_t, q->provided);
  }

  if(q->opaque != NULL)
    ponyint_pool_free_size(q->opaque_cap * sizeof(ast_t*), q->opaque);

  if(q->narrowings != NULL)
    ponyint_pool_free_size(q->narrowings_cap * sizeof(ast_t*), q->narrowings);

  ast_free_unattached(q->named_typeparams);
  keys_free(q->keys);

#ifndef PONY_NDEBUG
  keys_free(q->check_keys);
#endif
}

// Keeps a tree the engine made. The tree stays until the innermost frame in
// progress ends, or until the query ends when no frame is in progress. The
// substitution and the frames point into it, so freeing it earlier would let
// the pool allocator give its memory to another tree that a stale pointer
// would then match.
//
// Every tree the engine makes goes through keep_uncounted, or into q->trees,
// q->unfolds or a frame's list directly, and stays until the query or that
// frame ends. closed_sub and the remembered results store pointers to their
// keys, and copy a key only when frame_owned finds its tree in a frame's
// list. A tree that the engine freed in any other way could leave a stored
// key pointing to freed memory.
static ast_t* keep_uncounted(query_t* q, ast_t* ast)
{
  if(ast == NULL)
    return NULL;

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

// Keeps a tree the engine made, and counts its nodes.
static ast_t* keep(query_t* q, ast_t* ast)
{
  count_tree(ast);
  return keep_uncounted(q, ast);
}

// The nodes of a copy of a method, counting each parameter's default argument
// as one node. The engine compares only the kind of a default argument. Its
// expression is a tree that an earlier pass can change.
static size_t signature_nodes(ast_t* method)
{
  size_t n = 1;
  ast_t* params = ast_childidx(method, 3);

  for(ast_t* c = ast_child(method); c != NULL; c = ast_sibling(c))
  {
    if(c != params)
    {
      n += tree_nodes(c);
      continue;
    }

    n++;

    for(ast_t* p = ast_child(params); p != NULL; p = ast_sibling(p))
    {
      AST_GET_CHILDREN(p, id, type);
      n += 2 + tree_nodes(id) + tree_nodes(type);
    }
  }

  return n;
}

// Keeps a copy of a method that the engine made, and counts its signature
// (see signature_nodes).
static ast_t* keep_method(query_t* q, ast_t* method)
{
  tick_n(&node_count, signature_nodes(method));
  return keep_uncounted(q, method);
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

// Keys.
//
// The engine orders definitions by key wherever it needs an order: to put
// the two types of a query in order (see could_overlap), to sort the members
// of unions and intersections, the entries of a provides list and the
// bindings of a class, and to pick the root when it links two classes of
// equal rank. A key depends on what a definition is and where it is
// declared, not on where anything is in memory or on a path of the machine.
// Except as the paragraphs after the list say, it doesn't depend on the
// order of declarations, methods, members or arguments either.
//
// - A package: the name of its directory (module_filename) with ASCII
//   letters in lower case, then module_load_index, which tells apart two
//   packages with one such name by the order in which they were loaded. The
//   program's own package, the one the compiler was given, has a key of its
//   own with no name, so the name of the directory that holds the program
//   changes no key. It comes before every other package.
// - A type or an alias: its package's key and its name.
// - An anonymous definition, which the compiler makes for a lambda type or an
//   object literal: the key of the definition it was made in, its slot
//   there, the slot's fields (see anon_key_t), with the position of the
//   slot's method among the methods of its name, and its ordinal. Its name
//   comes from a counter for the whole package, so it changes when an
//   earlier declaration moves, and the key doesn't use it.
// - A type parameter: its owner's key and its position. A method that owns
//   one is keyed by its type's key, its name and its position among the
//   methods of that name. A renamed copy of a type parameter
//   (program_copy_typeparam) has its origin's key with a mark of its own and
//   its place in the order in which the compiler made the copies.
//
//   When the compiler checks an inherited method, it can use a copy of the
//   method, or of only its type parameters, that isn't in a type. The key of a
//   type parameter there is a mark and its position. Two copies can have the
//   same key, so one query must not get type parameters of two copies (see
//   cmp_defs). guard_covers_alt (guard.c) uses one list for the two guards that
//   it compares.
//
//   A check of the constraints of type parameters can use copies that aren't in
//   a list (clone_tp_graph and forced_copies in alias.c). The key of one is a
//   mark and its name.
//
// An ordinal follows the order in which the compiler made the anonymous
// definitions of one slot, which is the order they are written in. So two or
// more lambda types in one union, intersection or provides list, or inside
// the members of one, take their order in the engine from the order they are
// written in. The lambda types of FFI declarations of one name share a slot,
// so they take their order from the order of the declarations, also across
// files. For some type parameter constraints that hold two lambda types, the
// compiler makes different anonymous definitions in the two orders of the
// lambda types (ponylang/ponyc#8111).
//
// The copies of one type parameter follow the order of the checks that needed
// them, so a declaration that moves can change the order of two copies.
//
// The `iftype` specializations of one method keep the order in which they
// are written, which the language gives a meaning: the engine meets them in
// that order when it compares a type's methods, and their positions are
// part of keys. Reordering them changes the program, and can change the
// work.
//
// A package's key holds the name of its directory when another package is
// the program, and no name when it is the program. So when a package is
// compiled as the program and then as a dependency of another program, its
// definitions take other places in the order, and a query on its types can
// stop at a different point in the two compiles.
//
// Reordering such members or declarations, or renaming a definition, a method
// or a package's directory, or reordering a list of type parameters, changes
// the order of the keys, and so the order in which the engine meets pairs. Two
// paths to one package's directory can also give two keys, as on Windows a
// symbolic link, a junction or a short name gives the directory another name.
// The key also keeps the case of a letter that isn't an ASCII letter, so two
// names that differ only in the case of such letters give two keys. A query's
// work can then change, so a query can stop at a different point: at the work
// budget, at the depth limit, at the guard on expansive cycles (see
// GUARD_LIMIT) or at the limit on recursive bindings (see
// RECURSIVE_BINDING_LIMIT). A query that stops at none of these, and isn't
// acyclic (see could_overlap), gives the same result in every such order,
// because a class keeps every binding and constraint (see the Bindings
// comment), the engine relates every pair that it reaches through a binding or
// a constraint with its own rules (see all_pairs_bound), and a value step
// relates one set of types however it reaches them (see shared_value). There
// are two exceptions. First, a query that comes back to a pair in progress
// inside an alternative that added a binding or a link (ponylang/ponyc#9352,
// see the Bindings comment). Second, where the compiler builds different
// definitions in two orders, the engine compares what it receives: the
// anonymous definitions of ponylang/ponyc#8111.
//
// Each part of a key starts with a byte that tells its kind, and a string or
// a nested key starts with its length, so no part is the start of another.
// So two names compare by length first, and then byte by byte: `zz` comes
// before `aaa`.

static void key_raw(def_key_t* k, const uint8_t* data, size_t n)
{
  if(k->len + n > k->cap)
  {
    size_t cap = (k->cap == 0) ? 32 : k->cap;

    while(cap < (k->len + n))
      cap *= 2;

    k->bytes = (uint8_t*)ponyint_pool_realloc_size(k->cap, cap, k->bytes);
    k->cap = cap;
  }

  if(n > 0)
    memcpy(k->bytes + k->len, data, n);

  k->len += n;
}

static void key_tag(def_key_t* k, uint8_t tag)
{
  key_raw(k, &tag, 1);
}

static void key_tagged_int(def_key_t* k, uint8_t tag, uint64_t v)
{
  uint8_t b[9];
  b[0] = tag;

  for(size_t i = 0; i < 8; i++)
    b[1 + i] = (uint8_t)(v >> (56 - (8 * i)));

  key_raw(k, b, 9);
}

static void key_int(def_key_t* k, uint64_t v)
{
  key_tagged_int(k, 'i', v);
}

static void key_str(def_key_t* k, const char* s)
{
  size_t n = (s == NULL) ? 0 : strlen(s);
  key_tagged_int(k, 's', n);
  key_raw(k, (const uint8_t*)s, n);
}

static int key_cmp(const def_key_t* a, const def_key_t* b)
{
  size_t n = (a->len < b->len) ? a->len : b->len;
  int c = (n == 0) ? 0 : memcmp(a->bytes, b->bytes, n);

  if(c != 0)
    return (c < 0) ? -1 : 1;

  if(a->len != b->len)
    return (a->len < b->len) ? -1 : 1;

  return 0;
}

static const def_key_t* def_key(overlap_keys_t* keys, ast_t* def);

static void key_def(overlap_keys_t* keys, def_key_t* k, ast_t* def)
{
  const def_key_t* inner = def_key(keys, def);
  key_tagged_int(k, 'k', inner->len);
  key_raw(k, inner->bytes, inner->len);
}

// Puts the ASCII letters of the n bytes at s in lower case.
static void ascii_lower(char* s, size_t n)
{
  for(size_t i = 0; i < n; i++)
  {
    if((s[i] >= 'A') && (s[i] <= 'Z'))
      s[i] = (char)(s[i] - 'A' + 'a');
  }
}

// Whether `module` is the program's own package, the one the compiler was
// given, which program_load puts first.
static bool is_program_package(ast_t* module)
{
  return ast_child(ast_parent(module)) == module;
}

// The name part of a package's key: nothing for the program's own package,
// and otherwise the name of its directory with ASCII letters in lower case.
static void key_package_name(def_key_t* k, ast_t* module)
{
  pony_assert((module != NULL) && (ast_data(module) != NULL));

  if(is_program_package(module))
    return;

  const char* name = module_filename(module);
  size_t n = strlen(name);
  size_t start = k->len;
  key_raw(k, (const uint8_t*)name, n);
  ascii_lower((char*)k->bytes + start, n);
}

// A package's key (see the Keys comment). The program's own package has a
// tag of its own and no load index, as a program has one such package.
static void key_package(def_key_t* k, ast_t* module)
{
  def_key_t name;
  memset(&name, 0, sizeof(def_key_t));
  key_package_name(&name, module);

  if(is_program_package(module))
  {
    key_tag(k, 'r');
  } else {
    key_tagged_int(k, 's', name.len);
    key_raw(k, name.bytes, name.len);
    key_int(k, module_load_index(module));
  }

  if(name.bytes != NULL)
    ponyint_pool_free_size(name.cap, name.bytes);
}

typedef struct positions_env_t
{
  overlap_method_pos_t* positions;
  ast_t* def;
} positions_env_t;

static void add_method_position(void* env, ast_t* method, size_t position)
{
  positions_env_t* p = (positions_env_t*)env;
  method_pos_t* e = POOL_ALLOC(method_pos_t);
  e->method = method;
  e->def = p->def;
  e->position = position;
  overlap_method_pos_put(p->positions, e);
}

// Sets *position to the position of `method` among the methods of the type
// `def` that have its name, or returns false when `method` isn't a method of
// `def`. A query walks the members of each type once, the first time a key
// needs one of its methods, and counts each member the walk visits, so the
// count doesn't depend on which method the query meets first.
static bool method_position(overlap_keys_t* keys, ast_t* def, ast_t* method,
  size_t* position)
{
  size_t index = HASHMAP_UNKNOWN;

  if(overlap_defs_get(&keys->indexed, def, &index) == NULL)
  {
    overlap_defs_putindex(&keys->indexed, def, index);
    positions_env_t env = {&keys->positions, def};
    tick_n(&step_count,
      program_method_positions(def, add_method_position, &env));
  }

  method_pos_t probe;
  probe.method = method;
  index = HASHMAP_UNKNOWN;
  method_pos_t* e = overlap_method_pos_get(&keys->positions, &probe, &index);

  if((e == NULL) || (e->def != def))
    return false;

  *position = e->position;
  return true;
}

// The type that a method is in. NULL when the method is a copy that isn't in a
// type, or when there is no method.
static ast_t* method_type(ast_t* method)
{
  ast_t* members = (method != NULL) ? ast_parent(method) : NULL;

  if((members != NULL) && (ast_id(members) == TK_METHODGROUP))
    members = ast_parent(members);

  return (members != NULL) ? ast_parent(members) : NULL;
}

static void build_key(overlap_keys_t* keys, def_key_t* k, ast_t* def)
{
  switch(ast_id(def))
  {
    case TK_MODULE:
      key_tag(k, 'P');
      key_package(k, def);
      return;

    case TK_TYPE:
    case TK_INTERFACE:
    case TK_TRAIT:
    case TK_PRIMITIVE:
    case TK_STRUCT:
    case TK_CLASS:
    case TK_ACTOR:
    {
      const anon_key_t* anon = program_anon_key(def);

      if(anon != NULL)
      {
        key_tag(k, 'A');
        key_def(keys, k, anon->enclosing);
        key_int(k, (uint64_t)anon->slot);
        key_str(k, anon->name);

        if(anon_slot_has_method(anon->slot))
        {
          // A correct compiler keeps the method. If a pass freed it, a
          // later method could take its address, and the key could then be
          // another definition's. So when the method isn't a member of the
          // enclosing definition with its name, the query stops (see
          // cmp_defs). A method found among the members can be read.
          size_t position = 0;

          if(!method_position(keys, anon->enclosing, anon->method,
              &position) ||
            (program_member_name(anon->method) != anon->name))
            limit_hit = true;

          key_int(k, position);
        }

        key_int(k, anon->index);
        key_int(k, anon->ordinal);
        return;
      }

      // Only the compiler's anonymous definitions have hygienic names.
      pony_assert(ast_name(ast_child(def))[0] != '$');
      key_tag(k, 'N');
      key_def(keys, k, ast_nearest(def, TK_MODULE));
      key_str(k, ast_name(ast_child(def)));
      return;
    }

    case TK_TYPEPARAM:
    {
      ast_t* params = ast_parent(def);

      if(params == NULL)
      {
        ast_t* origin = program_alpha_origin(def);

        if(origin == NULL)
        {
          // A copy for one check (see the Keys comment).
          key_tag(k, 'C');
          key_str(k, ast_name(ast_child(def)));
          return;
        }

        key_tag(k, 'X');
        key_def(keys, k, origin);
        key_int(k, program_alpha_index(def));
        return;
      }

      ast_t* owner = ast_parent(params);
      key_tag(k, 'T');

      if((owner != NULL) && !program_is_method(owner))
      {
        key_def(keys, k, owner);
      } else {
        ast_t* type = method_type(owner);

        if(type != NULL)
        {
          size_t position = 0;

          if(!method_position(keys, type, owner, &position))
            limit_hit = true;

          key_tag(k, 'M');
          key_def(keys, k, type);
          key_str(k, program_member_name(owner));
          key_int(k, position);
        } else {
          // A copy that isn't in a type (see the Keys comment).
          key_tag(k, 'D');
        }
      }

      key_int(k, ast_index(def));
      return;
    }

    default:
      // The engine keys only the definitions above.
      pony_assert(false);
      return;
  }
}

static const def_key_t* def_key(overlap_keys_t* keys, ast_t* def)
{
  def_key_t probe;
  probe.def = def;
  size_t index = HASHMAP_UNKNOWN;
  def_key_t* k = overlap_def_keys_get(&keys->defs, &probe, &index);

  if(k != NULL)
    return k;

  k = POOL_ALLOC(def_key_t);
  memset(k, 0, sizeof(def_key_t));
  k->def = def;
  build_key(keys, k, def);

  // Building the key can add the keys of other definitions, which moves the
  // index.
  overlap_def_keys_put(&keys->defs, k);
  return k;
}

static overlap_keys_t* query_keys(query_t* q)
{
  if(q->keys == NULL)
    q->keys = keys_new();

  return q->keys;
}

#ifndef PONY_NDEBUG
// What a check that only a debug build makes saves before it compares types
// and restores after it.
typedef struct check_state_t
{
  work_counts_t counts;
  bool hit;
} check_state_t;

// Starts such a check. Building a key counts work and can set limit_hit, and
// a key built here would not be built, or counted, later in the query. So
// the check builds its keys apart from the query's and restores the counts
// and limit_hit when it ends (see check_end), and a debug build stops at the
// same points as a release build.
static overlap_keys_t* check_begin(query_t* q, check_state_t* state)
{
  state->counts = counts_get();
  state->hit = limit_hit;

  if(q->check_keys == NULL)
    q->check_keys = keys_new();

  return q->check_keys;
}

static void check_end(check_state_t* state)
{
  counts_set(state->counts);
  limit_hit = state->hit;
}
#endif

static int cmp_size(size_t a, size_t b)
{
  return (a < b) ? -1 : ((a > b) ? 1 : 0);
}

// Definitions by key. Two different definitions in one query should never have
// the same key. If they do, canon_members would keep only one of two different
// members, which could give a false NO, so the query stops with
// OVERLAP_INDETERMINATE, and the comparison orders them by address, which
// keeps the sort consistent until it ends.
static int cmp_defs(overlap_keys_t* keys, ast_t* a, ast_t* b)
{
  if(a == b)
    return 0;

  if((a == NULL) || (b == NULL))
    return (a == NULL) ? -1 : 1;

  int c = key_cmp(def_key(keys, a), def_key(keys, b));

  if(c == 0)
  {
    limit_hit = true;
    return ((uintptr_t)a < (uintptr_t)b) ? -1 : 1;
  }

  return c;
}

static ast_t* typeparam_def(ast_t* ref)
{
  ast_t* def = (ast_t*)ast_data(ref);
  return (def == NULL) ? NULL : typeparam_root(def);
}

static int cmp_impl(overlap_keys_t* keys, ast_t* a, ast_t* b);

#define NO_SKIPPED_CHILD ((size_t)-1)

// The children in order, except the one at index `skip`.
static int cmp_children(overlap_keys_t* keys, ast_t* a, ast_t* b, size_t skip)
{
  ast_t* x = ast_child(a);
  ast_t* y = ast_child(b);

  for(size_t i = 0; (x != NULL) && (y != NULL); i++)
  {
    int c = (i == skip) ? 0 : cmp_impl(keys, x, y);

    if(c != 0)
      return c;

    x = ast_sibling(x);
    y = ast_sibling(y);
  }

  if((x == NULL) && (y == NULL))
    return 0;

  return (x == NULL) ? -1 : 1;
}

// A list of types: by length, then by position.
static int cmp_list(overlap_keys_t* keys, ast_t* a, ast_t* b)
{
  int c = cmp_size(ast_childcount(a), ast_childcount(b));
  return (c != 0) ? c : cmp_children(keys, a, b, NO_SKIPPED_CHILD);
}

// The last tie-break, for two nodes with the same token: their names and what
// else type_same_tree compares beyond the rules of cmp_impl, then their
// children in order. `compared` is the index of a child list that the caller
// found equal, or NO_SKIPPED_CHILD. Comparing it again would double the time
// at each level of nested type arguments.
static int cmp_tree(overlap_keys_t* keys, ast_t* a, ast_t* b, size_t compared)
{
  int c = 0;

  switch(ast_id(a))
  {
    case TK_ID:
      c = strcmp(ast_name(a), ast_name(b));
      c = (c < 0) ? -1 : ((c > 0) ? 1 : 0);
      break;

    case TK_THISTYPE:
      c = (ast_checkflag(a, AST_FLAG_ENCLOSING_THIS) ? 1 : 0) -
        (ast_checkflag(b, AST_FLAG_ENCLOSING_THIS) ? 1 : 0);
      break;

    case TK_CAPENTRY:
      c = lexint_cmp(ast_int(a), ast_int(b));
      c = (c < 0) ? -1 : ((c > 0) ? 1 : 0);
      break;

    default: {}
  }

  return (c != 0) ? c : cmp_children(keys, a, b, compared);
}

static int cmp_impl(overlap_keys_t* keys, ast_t* a, ast_t* b)
{
  if(a == b)
    return 0;

  int c = cmp_size(ast_id(a), ast_id(b));

  if(c == 0)
    c = cmp_size(ast_checkflag(a, AST_FLAG_NOT_CONSTRUCTABLE),
      ast_checkflag(b, AST_FLAG_NOT_CONSTRUCTABLE));

  if((c == 0) && ast_can_carry_written_as_union(ast_id(a)))
    c = cmp_size(ast_checkflag(a, AST_FLAG_WRITTEN_AS_UNION),
      ast_checkflag(b, AST_FLAG_WRITTEN_AS_UNION));

  if(c != 0)
    return c;

  size_t compared = NO_SKIPPED_CHILD;

  switch(ast_id(a))
  {
    case TK_NOMINAL:
      compared = 2;

      if(((c = cmp_defs(keys, (ast_t*)ast_data(a), (ast_t*)ast_data(b))) != 0)
        || ((c = cmp_list(keys, ast_childidx(a, 2), ast_childidx(b, 2))) != 0)
        || ((c = cmp_impl(keys, ast_childidx(a, 3), ast_childidx(b, 3))) != 0)
        || ((c = cmp_impl(keys, ast_childidx(a, 4), ast_childidx(b, 4))) != 0))
        return c;
      break;

    case TK_TYPEPARAMREF:
      if(((c = cmp_defs(keys, typeparam_def(a), typeparam_def(b))) != 0) ||
        ((c = cmp_impl(keys, ast_childidx(a, 1), ast_childidx(b, 1))) != 0) ||
        ((c = cmp_impl(keys, ast_childidx(a, 2), ast_childidx(b, 2))) != 0))
        return c;
      break;

    case TK_TYPEALIASREF:
      compared = 1;

      if(((c = cmp_defs(keys, (ast_t*)ast_data(a), (ast_t*)ast_data(b))) != 0)
        || ((c = cmp_list(keys, ast_childidx(a, 1), ast_childidx(b, 1))) != 0)
        || ((c = cmp_impl(keys, ast_childidx(a, 2), ast_childidx(b, 2))) != 0)
        || ((c = cmp_impl(keys, ast_childidx(a, 3), ast_childidx(b, 3))) != 0))
        return c;

      for(ast_t* arg_a = ast_child(ast_childidx(a, 1)),
        *arg_b = ast_child(ast_childidx(b, 1));
        (arg_a != NULL) && (arg_b != NULL);
        arg_a = ast_sibling(arg_a), arg_b = ast_sibling(arg_b))
      {
        c = cmp_size(ast_checkflag(arg_a, AST_FLAG_DEFAULT_TYPEARG),
          ast_checkflag(arg_b, AST_FLAG_DEFAULT_TYPEARG));

        if(c != 0)
          return c;
      }
      break;

    case TK_TUPLETYPE:
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      // Arity first, then the elements or members in order.
      return cmp_list(keys, a, b);

    default: {}
  }

  return cmp_tree(keys, a, b, compared);
}

// A total order on types: 0 exactly when type_same_tree holds for two types
// in canonical form, so sorting never puts different types in an order that
// depends on the order they started in.
static int cmp_type(overlap_keys_t* keys, ast_t* a, ast_t* b)
{
  int c = cmp_impl(keys, a, b);

  // Comparing the trees again walks both, so only a debug build does it.
#ifndef PONY_NDEBUG
  pony_assert((c != 0) || type_same_tree(a, b));
#endif

  return c;
}

typedef int (*sort_cmp_fn)(void* env, const void* a, const void* b);

// A merge sort, so that the comparisons it makes are bounded by
// n * ceil(log2 n).
static void sort_items(void* items, size_t n, size_t size, sort_cmp_fn cmp,
  void* env)
{
  if(n < 2)
    return;

  uint8_t* base = (uint8_t*)items;
  uint8_t* tmp = (uint8_t*)ponyint_pool_alloc_size(n * size);

  for(size_t width = 1; width < n; width *= 2)
  {
    for(size_t lo = 0; lo < n; lo += 2 * width)
    {
      size_t mid = ((lo + width) < n) ? (lo + width) : n;
      size_t hi = ((lo + (2 * width)) < n) ? (lo + (2 * width)) : n;
      size_t i = lo;
      size_t j = mid;
      size_t k = lo;

      while((i < mid) && (j < hi))
      {
        if(cmp(env, base + (j * size), base + (i * size)) < 0)
          memcpy(tmp + (k++ * size), base + (j++ * size), size);
        else
          memcpy(tmp + (k++ * size), base + (i++ * size), size);
      }

      while(i < mid)
        memcpy(tmp + (k++ * size), base + (i++ * size), size);

      while(j < hi)
        memcpy(tmp + (k++ * size), base + (j++ * size), size);
    }

    memcpy(base, tmp, n * size);
  }

  ponyint_pool_free_size(n * size, tmp);
}

static size_t ceil_log2(size_t k)
{
  size_t n = 0;

  while(((size_t)1 << n) < k)
    n++;

  return n;
}

// Counts a sort of `k` items of `nodes` nodes in all. A sort counts the nodes
// it sorts once for each level of a merge sort, not the comparisons it makes,
// so the count doesn't depend on the order the items start in. A sort that
// passes the limit still runs: the query stops at its next check.
static void tick_sort(size_t nodes, size_t k)
{
  tick_n(&node_count, nodes * ceil_log2(k));
}

static int cmp_type_items(void* env, const void* a, const void* b)
{
  return cmp_type((overlap_keys_t*)env, *(ast_t* const*)a,
    *(ast_t* const*)b);
}

// What a sort counts for one member of a union or intersection at each level
// (see tick_sort). Two nominal types with no type arguments compare by their
// definitions' keys alone, so such a member counts as one node.
static size_t member_weight(ast_t* member, size_t nodes)
{
  if((ast_id(member) == TK_NOMINAL) &&
    (ast_id(ast_childidx(member, 2)) == TK_NONE))
    return 1;

  return nodes;
}

// Sets *nodes to the number of nodes of t, and *cost to the work of t's
// canonical form when t is in that form: its nodes, and a sort of the members
// of each union and intersection. With `keys`, returns whether t is in
// canonical form: each type parameter reference refers to its root
// definition, and each union and intersection has two or more members, none
// of them of its own kind, in strictly ascending order. *nodes and *cost are
// set only when t is in canonical form. Without `keys`, t must be in that
// form. A nominal type in canonical form records no package name that the
// source wrote and no mark on a private type (see NOMINAL_CHILDREN), so types
// that differ only in how the source spelled them, such as `p.Same` and
// `Same`, are one type.
static bool canon_measure(overlap_keys_t* keys, ast_t* t, size_t* nodes,
  size_t* cost)
{
  bool alt = (ast_id(t) == TK_UNIONTYPE) || (ast_id(t) == TK_ISECTTYPE);
  size_t n = 1;
  size_t c = 1;
  size_t weight = 0;
  size_t k = 0;
  ast_t* prev = NULL;

  if((keys != NULL) && (ast_id(t) == TK_TYPEPARAMREF))
  {
    ast_t* def = (ast_t*)ast_data(t);

    if((def != NULL) && (typeparam_root(def) != def))
      return false;
  }

  if((keys != NULL) && (ast_id(t) == TK_NOMINAL) &&
    ((ast_childcount(t) != NOMINAL_CHILDREN) ||
    (ast_id(ast_childidx(t, NOMINAL_CHILDREN - 1)) != TK_NONE)))
    return false;

  for(ast_t* child = ast_child(t); child != NULL; child = ast_sibling(child))
  {
    size_t cn = 0;
    size_t cc = 0;

    // A member is checked before it is compared with the one before it, as
    // cmp_type needs canonical types.
    if(!canon_measure(keys, child, &cn, &cc))
      return false;

    n += cn;
    c += cc;

    if(!alt)
      continue;

    if((keys != NULL) && ((ast_id(child) == ast_id(t)) ||
      ((prev != NULL) && (cmp_type(keys, prev, child) >= 0))))
      return false;

    weight += member_weight(child, cn);
    prev = child;
    k++;
  }

  if((keys != NULL) && alt && (k < 2))
    return false;

  *nodes = n;
  *cost = c + (weight * ceil_log2(k));
  return true;
}

#ifndef PONY_NDEBUG
static bool canonical(overlap_keys_t* keys, ast_t* t)
{
  size_t nodes = 0;
  size_t cost = 0;
  return canon_measure(keys, t, &nodes, &cost);
}
#endif

static void canon_in_place(query_t* q, ast_t** tp);

// Sorts the members of the union or intersection *tp, whose members are
// already canonical, takes the members of a member of the same kind in its
// place, and removes a member that is the same as the one before it. A
// union or intersection left with one member is replaced by that member.
static void canon_members(query_t* q, ast_t** tp)
{
  ast_t* t = *tp;
  token_id id = ast_id(t);
  ast_t** items = NULL;
  size_t len = 0;
  size_t cap = 0;
  ast_t* c;

  while((c = ast_pop(t)) != NULL)
  {
    if(ast_id(c) != id)
    {
      items = (ast_t**)grow(items, &cap, len, sizeof(ast_t*));
      items[len++] = c;
      continue;
    }

    ast_t* g;

    while((g = ast_pop(c)) != NULL)
    {
      ast_set_scope(g, t);
      items = (ast_t**)grow(items, &cap, len, sizeof(ast_t*));
      items[len++] = g;
    }

    ast_free(c);
  }

  sort_items(items, len, sizeof(ast_t*), cmp_type_items, query_keys(q));
  size_t kept = 0;

  for(size_t i = 0; i < len; i++)
  {
    if((kept > 0) && (cmp_type(query_keys(q), items[kept - 1], items[i]) == 0))
      ast_free(items[i]);
    else
      items[kept++] = items[i];
  }

  if(kept == 1)
  {
    ast_t* only = items[0];
    ast_set_scope(only, ast_scope_parent(t));
    ast_replace(tp, only);
  } else {
    for(size_t i = 0; i < kept; i++)
      ast_append(t, items[i]);
  }

  if(items != NULL)
    ponyint_pool_free_size(cap * sizeof(ast_t*), items);
}

// Puts the tree *tp, which the engine made and owns, in canonical form in
// place. *tp changes when it is a union or intersection left with one member.
static void canon_in_place(query_t* q, ast_t** tp)
{
  ast_t* t = *tp;
  ast_t* c = ast_child(t);

  while(c != NULL)
  {
    ast_t* r = c;
    canon_in_place(q, &r);
    c = ast_sibling(r);
  }

  switch(ast_id(t))
  {
    case TK_TYPEPARAMREF:
    {
      ast_t* def = (ast_t*)ast_data(t);

      if(def != NULL)
        ast_setdata(t, typeparam_root(def));

      break;
    }

    case TK_NOMINAL:
    {
      ast_t* extra;

      while((extra = ast_childidx(t, NOMINAL_CHILDREN)) != NULL)
        ast_remove(extra);

      ast_t* written = ast_childidx(t, NOMINAL_CHILDREN - 1);

      if(written == NULL)
        ast_append(t, ast_from(t, TK_NONE));
      else if(ast_id(written) != TK_NONE)
        ast_replace(&written, ast_from(t, TK_NONE));

      break;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      canon_members(q, tp);
      break;

    default: {}
  }
}

// Counts the work of the canonical form of t, which must be in that form.
static void count_canon(ast_t* t)
{
  size_t nodes = 0;
  size_t cost = 0;
  canon_measure(NULL, t, &nodes, &cost);
  tick_n(&node_count, cost);
}

// t in canonical form: t itself when it is in that form, and otherwise a
// copy. Sets *cost to the work of the canonical form, which is the same
// whether or not t had to be copied. When a frame in progress keeps t's tree
// (see keep), the copy goes into the innermost frame's list, which ends no
// later than that frame; otherwise it stays until the query ends. So
// frame_owned gives the same answer for the copy as for t, and the
// remembered results copy, and count, their keys in the same cases. The
// copy's nodes aren't counted again.
static ast_t* canon_copy(query_t* q, ast_t* t, size_t* cost)
{
  size_t nodes = 0;

  if(canon_measure(query_keys(q), t, &nodes, cost))
    return t;

  ast_t* r = ast_dup(t);
  canon_in_place(q, &r);
  canon_measure(NULL, r, &nodes, cost);
  ctx_t* ctx = q->ctx;

  if((ctx != NULL) && (ctx->frame_len > 0) && frame_owned(ctx, t))
  {
    tree_list_add(&ctx->frames[ctx->frame_len - 1].trees, r);
    overlap_owned_put(&ctx->owned, r);
  } else {
    tree_list_add(&q->trees, r);
  }

  return r;
}

// t in canonical form. Counts the work of the canonical form (see canon_copy).
static ast_t* counted_canon(query_t* q, ast_t* t)
{
  if(t == NULL)
    return NULL;

  size_t cost = 0;
  ast_t* r = canon_copy(q, t, &cost);
  tick_n(&node_count, cost);
  return r;
}

// The unfold of an alias reference, or of a viewpoint that viewpoint_can_open
// allows, in canonical form, made once for each distinct reference in a query.
// Sets *index, when it isn't NULL, to the unfold's position in the query's
// list. Counts the unfold's nodes and the work of its canonical form once.
static ast_t* unfold(query_t* q, ast_t* ref, size_t* index)
{
  const void* known;

  // Finding the unfold hashes the reference, and can compare it with a
  // reference that the memo holds.
  tick_n(&node_count, type_size(ref));

  if(q->unfold_index == NULL)
    q->unfold_index = alias_memo_create();

  // The memo holds the position plus one.
  size_t i;

  if(alias_memo_get(q->unfold_index, ref, &known))
  {
    i = (size_t)(uintptr_t)known - 1;
  } else {
    ast_t* body = viewpoint_or_alias_open(ref, q->opt);

    if(body != NULL)
    {
      canon_in_place(q, &body);
      count_canon(body);
    }

    count_tree(body);
    i = q->unfolds.len;
    tree_list_add(&q->unfolds, body);
    alias_memo_put(q->unfold_index, ref,
      (const void*)(uintptr_t)(i + 1));
  }

  if(index != NULL)
    *index = i;

  return q->unfolds.trees[i];
}

// The type with the aliases at its head unfolded, or NULL if an unfold fails. A
// viewpoint there that viewpoint_can_open allows is unfolded too, because it
// can change the capabilities inside the type. The capability of the type
// itself doesn't matter here, so any other arrow is the type on its right.
static ast_t* norm(query_t* q, ast_t* t)
{
  while(t != NULL)
  {
    switch(ast_id(t))
    {
      case TK_TYPEALIASREF:
        t = unfold(q, t, NULL);
        break;

      case TK_ARROW:
        t = viewpoint_can_open(t) ? unfold(q, t, NULL) : ast_childidx(t, 1);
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

// Counts each node it visits. At a limit, t counts as open.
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

    case TK_ARROW:
      if(!viewpoint_left_is_known(t) || !viewpoint_can_open(t))
        return true;
      // fallthrough

    case TK_TYPEALIASREF:
    {
      size_t index = 0;
      ast_t* body = unfold(q, t, &index);

      if((body == NULL) || limit_hit ||
        unfold_set_has(&q->open_unfolds, index))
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
      // A type parameter and every other kind of type make t open.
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
  if(!depth_enter())
    return true;

  bool open = open_walk_impl(q, t, seen);
  depth_count--;
  return open;
}

// Whether t, with its aliases and viewpoints expanded, is made only of nominal
// types, unions, intersections and tuples. subtype.c can then decide it alone:
// it holds no type parameter, and no arrow whose left side needs the method it
// belongs to.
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
// the node's constraints, and a root's bindings wherever it uses them,
// including to find that there are none. A step that only compares two
// classes reads links alone, so a bind elsewhere in either class doesn't
// make a remembered result of that step stale.
static void read_node(ctx_t* ctx, node_t* n)
{
  record_read(ctx, &n->link_key);
}

// Bindings.
//
// A forced unification of a class with a type that isn't a type parameter
// adds the type to the class's bindings (see unify_var). A forced
// unification of two classes links them, and the root's bindings and
// constraints become both classes' (see unify_classes). Each instantiation
// that satisfies the forced unifications makes the type parameter equal to
// each binding of its class and a subtype of each constraint. class_uses
// gives, for each relation and each side of a pair, the terms of a class
// that a step reads and how it relates each one, and a step reads every
// term of those parts (see class_terms_next), except where the list below
// says. The step combines the results as all_of does: NO if any of them is
// NO. Each NO shows that no instantiation that satisfies the forced
// unifications satisfies the pair, so the NO is a proof. Treating the
// bindings as one intersection would lose a NO: an intersection is a subtype
// of a type when one member is, so a binding that gives MAYBE would hide
// another binding's NO.
//
// A class's bindings are a set, sorted by cmp_type, and a type that is the
// same as a binding isn't added again (see bind_add). Its constraints are a
// set in the same way (see merge_cons). So apart from the bindings that
// unify_var leaves out (see below), both depend on which types the class was
// unified and linked with, not on the order in which the engine met them, and
// a step that reads them relates the same pairs in the same order.
//
// Within one pass of all_of, bindings and links are only added: a restore
// undoes only the changes that an alternative of a disjunction made, when the
// alternative ends. Apart from the three steps listed below and the bindings
// that unify_var leaves out, a new binding or constraint of a class, or a link
// of two classes, never turns a NO of a step that reads the class into another
// result, because the step reads every term that class_uses gives it, and a
// link gives the merged class the terms of both. It can turn a MAYBE into NO,
// or into INDETERMINATE, where the guard stops a pair that the new term leads
// to, or where the class then has too many bindings for a later one.
//
// unify_var leaves out some bindings, and later steps don't read them. For a
// recursive one past RECURSIVE_BINDING_LIMIT, its step gives INDETERMINATE
// instead of MAYBE. For one whose occurs check gives OCC_UNKNOWN, as when it
// names a type parameter of a method in progress (see opaque_placeholder), its
// step gives what its pairs give. A new binding can make unify_var leave out a
// later one, and a step that needs the later one can then lose its NO.
//
// Three steps read less after a link than before, and the pairs that they
// leave out are related elsewhere:
//
// - A unification of two type parameters of one class gives MAYBE at once,
//   except, inside an alternative of a disjunction of a query that isn't
//   acyclic, of two that aren't the same tree (see unify_linked). Before the
//   link, unify_classes related each binding of one class with each binding and
//   constraint of the other. Each of those bindings is the term of a unify_var,
//   which in every pass relates it with each binding and constraint of the
//   merged class.
// - unify_classes links two classes with no bindings without reading their
//   constraints. Such a link gives no NO before it either, and each step
//   that reads the merged class later reads the merged constraints.
// - A split of a union or an intersection relates one member for each class
//   whose type parameters are members (see split_keeps), so after a link it
//   relates one member where it related two before. A step on the member
//   that it keeps reads the merged class, which holds every term of both
//   classes, so it relates every pair that a step on the other would.
//
// A step builds its list of pairs from a class's terms when it starts, so a
// binding or link that a later step makes leaves the list short. all_of runs
// every conjunct again after a pass that added a binding or a link, so in
// its last pass each conjunct reads every term that any conjunct adds. Every
// relation runs inside all_of: the query runs as the one conjunct of all_of
// (see could_overlap), and so does each alternative of a disjunction (see
// any_of). So a step that stops when the substitution grows, and gives what
// it found so far, runs again in the new substitution (see
// isect_sub_interface and shared_value). A conjunct that gives NO in one
// order of the conjuncts gives NO in that last pass of every order, because
// the state it read is part of the last state of every order.
//
// So a query that neither guard, RECURSIVE_BINDING_LIMIT, the depth limit, a
// work limit nor the budget stops gives the same result in every order in
// which it meets the pairs that bind, with one exception: an alternative of a
// disjunction adds a binding or a link and then comes back to a pair that was
// in progress when the alternative started (ponylang/ponyc#9352). The revisit
// takes the pair as it was without the binding, and the alternative's own
// passes don't run that pair again. An acyclic query leaves out bindings and
// links that depend on the order, so neither this paragraph nor the one before
// it holds for one (see could_overlap).
//
// Each pass of all_of after the first needs a new binding or link that stays.
// A link joins two classes, so there are fewer links than classes. A class's
// bindings are distinct types that the query met, as trees: the subtrees of
// the query's types and of the signatures, provides entries, constraints and
// unfolds it made. cmp_type compares alias references without unfolding them,
// so a recursive alias adds one binding, not a series. So the passes are at
// most one more than the links and bindings that the conjuncts add. The guard
// bounds how large the types that a chain of steps meets can grow (see
// GUARD_LIMIT). From one pass to the next, RECURSIVE_BINDING_LIMIT ends a
// series in which each recursive binding of a class leads to a larger one.
// OVERLAP_BUDGET bounds the work of all the passes together, also when the
// bindings of one class grow through another class that occurs in its own
// bindings.
//
// A class can reach itself through its bindings. A recursive alias can solve
// `A = Wrap[B]` with `B = Box[A]`, and `A = B = U8` solves `A = (B | U8)` with
// `A = B`. So code that follows bindings has to end when it comes back to a
// class: relate ends at a pair that is in progress, the occurs check visits
// each class once in each context, value_expand takes the terms of each class
// once, and flatten_isect stops. Only a class that reaches itself through
// tuple elements alone would need an infinite type, and unify_var and
// unify_classes give NO for it.

// Adds each narrowing that `type`, one of the two types of a query, names, or
// that the constraint of such a narrowing names. A narrowing is the type
// parameter that an `iftype` or a guard makes, with a tighter constraint. A
// value has a type that names one only where the condition holds, so each type
// parameter satisfies its narrowings' constraints throughout the query. A query
// needs them all before it starts, because a class's constraints can't change.
//
// This leaves out a narrowing that isn't finished (see
// typeparam_modified_narrowing): until then, a part of its constraint is one
// for the type parameter with a `!`, and not for the type parameter itself.
static void note_narrowings(query_t* q, ast_t* type)
{
  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(type);

    if((typeparam_origin(def) == NULL) ||
      (typeparam_modified_narrowing(def) != NULL))
      return;

    for(size_t i = 0; i < q->narrowings_len; i++)
    {
      if(q->narrowings[i] == def)
        return;
    }

    q->narrowings = (ast_t**)grow(q->narrowings, &q->narrowings_cap,
      q->narrowings_len, sizeof(ast_t*));
    q->narrowings[q->narrowings_len++] = def;
    note_narrowings(q, ast_childidx(def, 1));
    return;
  }

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
    note_narrowings(q, child);
}

// Adds each type parameter that `type`, one of the two types of a query, names,
// for reify_member. A match inside a generic method can name that method's type
// parameters, and lead to a comparison of the method itself. The list has a
// narrowing apart from its root, because its constraint can name one too.
static void note_named_typeparams(query_t* q, ast_t* type)
{
  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    if(q->named_typeparams == NULL)
      q->named_typeparams = ast_from(type, TK_TYPEARGS);

    for(ast_t* ref = ast_child(q->named_typeparams); ref != NULL;
      ref = ast_sibling(ref))
    {
      if(ast_data(ref) == ast_data(type))
        return;
    }

    ast_append(q->named_typeparams, ast_dup(type));
    return;
  }

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
    note_named_typeparams(q, child);
}

// Adds `constraint` to the constraints of `n`, a class of one type parameter.
static void add_cons(query_t* q, node_t* n, ast_t* constraint)
{
  // The node lives until the query ends, and so must its constraint.
  ast_t* canon = counted_canon(q, constraint);
  size_t at = 0;

  while(at < n->cons_len)
  {
    tick_n(&node_count, type_size(canon) + type_size(n->cons[at]));
    int c = cmp_type(query_keys(q), canon, n->cons[at]);

    if(c == 0)
      return;

    if(c < 0)
      break;

    at++;
  }

  n->cons = (ast_t**)grow(n->cons, &n->cons_cap, n->cons_len, sizeof(ast_t*));

  for(size_t i = n->cons_len; i > at; i--)
    n->cons[i] = n->cons[i - 1];

  n->cons[at] = canon;
  n->cons_len++;
}

// The union-find node of the type parameter that ref refers to, or NULL if
// ref has no definition or is a method type parameter in progress.
//
// The node is keyed by the type parameter's root definition. Its constraints
// are the root's and those of the query's narrowings of it (see
// note_narrowings).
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
    add_cons(q, n, constraint);
  }

  for(size_t i = 0; i < q->narrowings_len; i++)
  {
    if(typeparam_root(q->narrowings[i]) == def)
      add_cons(q, n, ast_childidx(q->narrowings[i], 1));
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

// A stamp for a walk that meets each class once. The walk marks the root of
// each class it meets with the stamp (see stamp_mark). The stamps of one
// query never repeat, so no mark from another walk has it.
static size_t stamp_new(query_t* q)
{
  return ++ctx_get(q)->last_stamp;
}

// Marks the root `root` with `stamp`. False if the walk that has the stamp
// marked it before.
static bool stamp_mark(node_t* root, size_t stamp)
{
  pony_assert(root->parent == NULL);

  if(root->stamp == stamp)
    return false;

  root->stamp = stamp;
  return true;
}

// One read of a class: its root, and the root's bindings and constraints as
// they were when the read was made. Every step that uses a class's bindings
// or constraints reads them this way (see read_root), and a step that only
// compares two classes follows their links with find alone.
//
// A bind or a link can move the lists, and a restore can put back older
// ones, so a read holds only until the substitution next changes. A step
// copies what it needs into its pairs or its own list before it relates
// anything, and reads the class again after. A debug build checks that no
// read is used after such a change (see read_valid).
typedef struct class_read_t
{
  node_t* root;
  ast_t** bindings;
  size_t bindings_len;
  ast_t** cons;
  size_t cons_len;

#ifndef PONY_NDEBUG
  // The trail's length and the next version when the read was made. A bind
  // or a link adds to the trail and takes a version; a restore shortens the
  // trail. So any of them changes one of the two.
  ctx_t* ctx;
  size_t trail_len;
  size_t next_version;
#endif
} class_read_t;

#ifndef PONY_NDEBUG
// Whether each type of `list` comes before the next in the order of
// cmp_type, from position `from` to before `to`.
static bool sorted_range(query_t* q, ast_t** list, size_t from, size_t to)
{
  check_state_t state;
  overlap_keys_t* keys = check_begin(q, &state);
  bool ok = true;

  for(size_t i = from + 1; ok && (i < to); i++)
    ok = cmp_type(keys, list[i - 1], list[i]) < 0;

  check_end(&state);
  return ok;
}
#endif

// Reads the class of the node n: follows its links to the root, which reads
// each link on the path, and reads the root's bindings and constraints. The
// read records both parts of the root, so a remembered result of the step
// that made it holds only while neither changes. Both lists are sets in the
// order of cmp_type, which a debug build checks where they change (see
// bind_insert and merge_cons).
static void read_root(query_t* q, node_t* n, class_read_t* out)
{
  ctx_t* ctx = q->ctx;
  node_t* root = find(ctx, n);
  record_read(ctx, &root->binding_key);
  out->root = root;
  out->bindings = root->bindings;
  out->bindings_len = root->bindings_len;
  out->cons = root->cons;
  out->cons_len = root->cons_len;

#ifndef PONY_NDEBUG
  pony_assert(root->parent == NULL);
  out->ctx = ctx;
  out->trail_len = ctx->trail_len;
  out->next_version = ctx->next_version;
#endif
}

// Reads the class of the type parameter that ref refers to (see read_root).
// False when node_of gives no node for ref.
static bool read_class(query_t* q, ast_t* ref, class_read_t* out)
{
  node_t* n = node_of(q, ref);

  if(n == NULL)
    return false;

  read_root(q, n, out);
  return true;
}

// Checks, in a debug build, that the substitution hasn't changed since the
// read was made.
static void read_valid(const class_read_t* r)
{
#ifndef PONY_NDEBUG
  pony_assert((r->ctx->trail_len == r->trail_len) &&
    (r->ctx->next_version == r->next_version));
#else
  (void)r;
#endif
}

static ast_t* read_binding(const class_read_t* r, size_t i)
{
  read_valid(r);
  pony_assert(i < r->bindings_len);
  return r->bindings[i];
}

static ast_t* read_cons(const class_read_t* r, size_t i)
{
  read_valid(r);
  pony_assert(i < r->cons_len);
  return r->cons[i];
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

// Whether a binding of the class that `r` read is the same type as `type`.
// Sets *pos to where `type` is or would go in the order of cmp_type. The
// search compares `type` with at most ceil(log2(n + 1)) of the n bindings,
// and each comparison counts the size of `type`.
static bool bind_find(query_t* q, const class_read_t* r, ast_t* type,
  size_t* pos)
{
  size_t lo = 0;
  size_t hi = r->bindings_len;
  size_t size = type_size(type);

  while(lo < hi)
  {
    size_t mid = lo + ((hi - lo) / 2);
    tick_n(&node_count, size);
    int c = cmp_type(query_keys(q), type, read_binding(r, mid));

    if(c == 0)
    {
      *pos = mid;
      return true;
    }

    if(c < 0)
      hi = mid;
    else
      lo = mid + 1;
  }

  *pos = lo;
  return false;
}

// Adds `type` to the bindings of `root` at `lo`, where bind_find found that
// it goes.
static void bind_insert(query_t* q, node_t* root, ast_t* type, size_t lo)
{
  ctx_t* ctx = q->ctx;
  pony_assert(root->parent == NULL);
  root->bindings = (ast_t**)grow(root->bindings, &root->bindings_cap,
    root->bindings_len, sizeof(ast_t*));
  memmove(&root->bindings[lo + 1], &root->bindings[lo],
    (root->bindings_len - lo) * sizeof(ast_t*));
  root->bindings[lo] = type;
  root->bindings_len++;

#ifndef PONY_NDEBUG
  size_t from = (lo > 0) ? (lo - 1) : 0;
  size_t to = ((lo + 2) < root->bindings_len) ? (lo + 2) : root->bindings_len;
  pony_assert(sorted_range(q, root->bindings, from, to));
#endif

  trail_t* e = trail_push(ctx, TRAIL_BIND, root);
  e->old.index = lo;
  touch(ctx, root, true);
}

// Adds `type` to the bindings of `root`, unless a binding is already the same
// type.
static void bind_add(query_t* q, node_t* root, ast_t* type)
{
  class_read_t r;
  read_root(q, root, &r);
  size_t lo;

  if(!bind_find(q, &r, type, &lo))
    bind_insert(q, root, type, lo);
}

// Whether root a, rather than root b, stays the root when two roots of equal
// rank are linked: the type parameter with the lower key (see def_key).
// Neither the order of the query's types or of the declarations nor where the
// nodes are in memory changes the choice.
static bool prefer_root(query_t* q, node_t* a, node_t* b)
{
  return cmp_defs(query_keys(q), a->def, b->def) < 0;
}

// The constraints of two classes as one list, sorted by cmp_type, with a
// constraint that both lists hold once. Each comparison counts the sizes of
// both types. The merge compares the same pairs whichever list comes first,
// so the count doesn't depend on which class is the root.
static ast_t** merge_cons(query_t* q, node_t* a, node_t* b, size_t* len,
  size_t* cap)
{
  ast_t** out = NULL;
  *len = 0;
  *cap = 0;
  size_t i = 0;
  size_t j = 0;

  while((i < a->cons_len) || (j < b->cons_len))
  {
    ast_t* next;

    if(j == b->cons_len)
    {
      next = a->cons[i++];
    } else if(i == a->cons_len) {
      next = b->cons[j++];
    } else {
      tick_n(&node_count, type_size(a->cons[i]) + type_size(b->cons[j]));
      int c = cmp_type(query_keys(q), a->cons[i], b->cons[j]);

      if(c <= 0)
      {
        next = a->cons[i++];

        if(c == 0)
          j++;
      } else {
        next = b->cons[j++];
      }
    }

    out = (ast_t**)grow(out, cap, *len, sizeof(ast_t*));
    out[(*len)++] = next;
  }

#ifndef PONY_NDEBUG
  pony_assert(sorted_range(q, out, 0, *len));
#endif

  return out;
}

// Which of two roots stays the root when uf_link links them.
static node_t* link_root(query_t* q, node_t* a, node_t* b)
{
  if((a->rank < b->rank) || ((a->rank == b->rank) && !prefer_root(q, a, b)))
    return b;

  return a;
}

// Links two roots, by rank and without path compression, so that the trail
// can undo every link. The root's constraints become both classes' in a new
// list, and the trail keeps the root's old list to restore.
static node_t* uf_link(query_t* q, node_t* a, node_t* b)
{
  ctx_t* ctx = q->ctx;
  pony_assert((a->parent == NULL) && (b->parent == NULL) && (a != b));
  node_t* root = link_root(q, a, b);
  node_t* child = (root == a) ? b : a;

  size_t cons_len;
  size_t cons_cap;
  ast_t** cons = merge_cons(q, root, child, &cons_len, &cons_cap);

  trail_t* e = trail_push(ctx, TRAIL_LINK, child);
  e->old.link.root = root;
  e->old.link.rank = root->rank;
  e->old.link.cons = root->cons;
  e->old.link.cons_len = root->cons_len;
  e->old.link.cons_cap = root->cons_cap;
  child->parent = root;

  if(root->rank == child->rank)
    root->rank++;

  root->cons = cons;
  root->cons_len = cons_len;
  root->cons_cap = cons_cap;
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
      {
        // The trail undoes changes newest first, so the binding is still
        // where it was added.
        node_t* n = e->node;
        size_t i = e->old.index;
        pony_assert(i < n->bindings_len);
        memmove(&n->bindings[i], &n->bindings[i + 1],
          (n->bindings_len - i - 1) * sizeof(ast_t*));
        n->bindings_len--;
        break;
      }

      case TRAIL_LINK:
      {
        node_t* root = e->old.link.root;
        e->node->parent = NULL;
        root->rank = e->old.link.rank;

        if(root->cons != NULL)
          ponyint_pool_free_size(root->cons_cap * sizeof(ast_t*), root->cons);

        root->cons = e->old.link.cons;
        root->cons_len = e->old.link.cons_len;
        root->cons_cap = e->old.link.cons_cap;
        break;
      }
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
// runs again. The Bindings comment bounds the passes and says why the result
// then doesn't depend on the order in which the conjuncts add bindings.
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

// One alternative of a disjunction, as the one conjunct of all_of.
typedef struct alternative_t
{
  conjunct_fn fn;
  void* env;
  size_t i;
} alternative_t;

static overlap_t run_alternative(query_t* q, void* env, size_t i)
{
  (void)i;
  alternative_t* alt = (alternative_t*)env;
  return alt->fn(q, alt->env, alt->i);
}

// MAYBE if any alternative is MAYBE, else INDETERMINATE if any is, else NO.
// Each alternative starts from the same state, and runs as the one conjunct
// of all_of: a step builds its list of pairs from a class's bindings and
// constraints when it starts, so a binding or link that a later step of the
// alternative makes needs another pass of the alternative.
static overlap_t any_of(query_t* q, size_t n, conjunct_fn fn, void* env)
{
  overlap_t out = OVERLAP_NO;

  for(size_t i = 0; i < n; i++)
  {
    size_t m = mark(q);
    alternative_t alt = {fn, env, i};
    q->alternatives++;
    overlap_t r = all_of(q, 1, run_alternative, &alt);
    q->alternatives--;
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

static bool is_method_or_group(ast_t* m)
{
  return program_is_method(m) || (ast_id(m) == TK_METHODGROUP);
}

// Whether the interface `def` has a member that subtype.c's
// is_group_or_unguarded_method accepts, so that is_top_type gives false for
// the interface.
static bool never_empty(ast_t* def)
{
  for(ast_t* m = ast_child(ast_childidx(def, 4)); m != NULL;
    m = ast_sibling(m))
  {
    if(is_method_or_group(m) && is_group_or_unguarded_method(m))
      return true;
  }

  return false;
}

static ast_t* nominal_def(ast_t* t)
{
  return (ast_id(t) == TK_NOMINAL) ? (ast_t*)ast_data(t) : NULL;
}

static bool nominal_sub_no(query_t* q, ast_t* a, ast_t* b);

// Whether the rules that compare no types show that `a` can't be a subtype
// of `b` (see nominal_sub_no): NO when they do, INDETERMINATE when the query
// stops, and MAYBE when they don't decide, as for a pair that isn't two
// nominal types of different definitions.
static overlap_t type_free_sub(query_t* q, ast_t* a, ast_t* b)
{
  ast_t* da = nominal_def(a);
  ast_t* db = nominal_def(b);

  if((da == NULL) || (db == NULL) || (da == db))
    return OVERLAP_MAYBE;

  bool no = nominal_sub_no(q, a, b);

  if(limit_hit)
    return OVERLAP_INDETERMINATE;

  return no ? OVERLAP_NO : OVERLAP_MAYBE;
}

// subtype.c's answer for a pair that holds no type parameter. A pair of two
// nominal types of different definitions first meets the rules that compare no
// types (see nominal_sub_no), and a pair that they give NO for doesn't reach
// subtype.c. Each other distinct pair is checked once per query. The engine
// counts the pair's size and CLOSED_PAIR_COST, not the work that subtype.c
// does: subtype.c compares a definition's methods in the order they are
// declared and stops at the first one that definitely fails, so its work
// depends on that order. ponylang/ponyc#8130 tracks counting it. So the budget
// can't stop a call of subtype.c, and one call takes as long as subtype.c takes
// on the pair, such as a pair of ponylang/ponyc#8091. Of the checks that come
// back to the same definitions, subtype.c's guard ends those whose types keep
// growing and those that go over a limit. But a check through a long chain of
// distinct definitions takes time and stack that grow with the chain's length.
static overlap_t closed_sub(query_t* q, ast_t* a, ast_t* b)
{
  overlap_t pre = type_free_sub(q, a, b);

  if(pre != OVERLAP_MAYBE)
    return pre;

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

  if(!tick_n(&step_count, CLOSED_PAIR_COST))
    return OVERLAP_INDETERMINATE;

  bool stopped = false;
  overlap_t r = OVERLAP_MAYBE;

  if(!is_subtype_ignore_cap_noting_guard(a, b, &stopped, q->opt))
    r = stopped ? OVERLAP_INDETERMINATE : OVERLAP_NO;

  // The entry needs copies when a frame in progress keeps the tree and frees it
  // when it ends. Every other tree stays until the query ends.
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

// Two types that hold no type parameter are the same type only when each is
// a subtype of the other.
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

// The pairs as conjuncts, each with a type parameter's binding or constraint in
// place of the type parameter. No pair at or below them goes to subtype.c: the
// engine relates them with its own rules, which don't compare the capabilities
// of the members of a union or an intersection inside a type argument.
// subtype.c compares those capabilities, so one of these pairs could give NO in
// subtype.c where the type parameter's own pair gives MAYBE, and which of these
// pairs a query meets depends on the bindings it has made so far. q->derived
// marks these pairs, the pairs of a value's types of which one came through a
// binding or a constraint (see shared_value), and the pairs of an
// intersection's methods once the walk of its members has followed a binding
// (see isect_sub_interface). It is part of the keys of remembered results and
// frames in progress, because a pair related this way and the same pair given
// to subtype.c can give different results. A pair that isn't marked doesn't go
// to subtype.c either when the rules that compare no types decide it (see
// closed_sub). Frees the list.
static overlap_t all_pairs_bound(query_t* q, pairs_t* p)
{
  bool derived = q->derived;
  q->derived = true;
  overlap_t r = all_pairs(q, p);
  q->derived = derived;
  return r;
}

// Whether a pair goes to subtype.c (see closed_sub): every pair of a query with
// `closed` set, and otherwise a pair that holds no type parameter and that the
// engine didn't reach through a binding or a constraint (see all_pairs_bound).
static bool goes_closed(query_t* q, ast_t* a, ast_t* b)
{
  return q->closed || (!q->derived && closed(q, a) && closed(q, b));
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
// A step that expands no definition makes its pair smaller, puts in place of a
// type parameter one of its class's bindings or constraints, or puts in place
// of an alias reference its unfold, of which a query makes one for each
// distinct reference. Such steps bind type parameters only to parts of types
// that are there already, so they add no endless supply of bindings. So a
// chain of such steps meets only pairs of parts of the types it started with,
// of those bindings and constraints and of those unfolds, and a long enough
// one repeats a pair, which the revisit ends. So an endless chain has endless
// definition-expanding steps, and their heads come from finitely many
// definitions. Take the steps of such a chain that have one relation and one
// pair of heads. If the guard never stops the chain, each of these steps has
// fewer than GUARD_LIMIT earlier steps with a smaller pair, so their sizes are
// bounded. There are finitely many pairs of bounded size, because
// type_same_tree compares definitions by pointer, except that reify_member can
// give the type parameters of a method new copies at each step. A chain that
// names no copies repeats a pair, and the revisit ends it. One that does can go
// on to OVERLAP_MAX_DEPTH or OVERLAP_BUDGET.
//
// A step on two types of one definition that isn't an interface only compares
// their type arguments, so it expands no definition, and the guard doesn't
// stop it. When a class of type parameters reaches itself through its
// bindings, such steps can meet larger and larger pairs before one repeats,
// and the guard would stop a chain that a revisit ends. In an acyclic query,
// no class does, and the guard counts those steps too.
//
// The guard bounds how far a chain grows, not how much work the steps under
// it take: chains that grow in different ways don't share remembered results,
// and the number of them can grow exponentially with the number of
// definitions in a cycle. OVERLAP_BUDGET bounds that work. A chain that never
// grows can still pass through many definitions; OVERLAP_MAX_DEPTH bounds how
// many frames it has in progress.
//
// Any limit above 0 ends every chain that names no copies. With a limit of
// 3, a chain can grow twice with the same relation and heads and still end in
// a revisit or a NO, and the third growth stops it. A higher limit lets more
// chains end that way, but each growth multiplies the work of a chain that
// fans out over several methods before the guard stops it.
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

static node_t* var_root(query_t* q, ast_t* t)
{
  node_t* n = node_of(q, t);
  return (n == NULL) ? NULL : find(q->ctx, n);
}

// Sets *ra and *rb to the roots of a and b where they are type parameters,
// and to NULL elsewhere. Returns false if node_of gives no node for a type
// parameter, as for a method type parameter in progress: a relation step that
// reaches one gives MAYBE.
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

// Whether a split of a union or an intersection relates the member `m`. A
// split relates each member except a type parameter of a class that an
// earlier member is a type parameter of. Two type parameters of one class
// are the same type in every instantiation that satisfies the forced
// unifications, so a pair with one of them holds exactly when the same pair
// with the other does. A split combines its pairs as all_of or any_of does,
// and a conjunction or a disjunction of two pairs that hold in the same
// instantiations holds in exactly those instantiations. So a split that
// leaves one of them out holds in the same instantiations as a split that
// relates both. The members are in canonical order, so for each class the split
// keeps the class's type parameter that comes first in that order. *stamp is
// the split's stamp (see stamp_new), or 0 until the split meets a type
// parameter. Counts a step.
static bool split_keeps(query_t* q, ast_t* m, size_t* stamp)
{
  tick(&step_count);

  if(ast_id(m) != TK_TYPEPARAMREF)
    return true;

  node_t* r = var_root(q, m);

  if(r == NULL)
    return true;

  if(*stamp == 0)
    *stamp = stamp_new(q);

  return stamp_mark(r, *stamp);
}

// Adds to `p` a pair of each member of the union or intersection `u` that a
// split relates (see split_keeps) with `other`, or of `other` with each
// member.
static void add_split(query_t* q, pairs_t* p, rel_t rel, ast_t* u,
  ast_t* other, bool u_first)
{
  size_t stamp = 0;

  for(ast_t* c = ast_child(u); c != NULL; c = ast_sibling(c))
  {
    if(!split_keeps(q, c, &stamp))
      continue;

    if(u_first)
      pairs_add(p, rel, c, other);
    else
      pairs_add(p, rel, other, c);
  }
}

// How a class occurs in a type. Where a type has several occurrences, the
// highest value counts.
typedef enum
{
  OCC_NONE,
  // The class occurs, and a type may solve the equation.
  OCC_FLEX,
  // No result: the type names a method type parameter in progress, the walk
  // stopped before the end, or the type has a part that the walk doesn't
  // handle.
  OCC_UNKNOWN,
  // Only an infinite type could solve the equation.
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
// visit of a class's bindings or of an alias reference with the same context
// finds nothing new. A visit that reaches its own key again, through a
// recursive alias or a class that occurs in its own binding, finds nothing
// that the first visit doesn't find. The visit walks each of the `count` trees
// in `bodies`.
static occ_t occurs_seen_walk(query_t* q, node_t* root, occ_key_kind_t kind,
  uintptr_t id, ast_t** bodies, size_t count, uint8_t bits,
  overlap_occ_t** seen)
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

  occ_t r = OCC_NONE;

  for(size_t i = 0; (i < count) && (r != OCC_RIGID); i++)
  {
    occ_t ri = occurs_walk(q, root, bodies[i], bits, seen);

    if(ri > r)
      r = ri;
  }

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

    if(r > out)
      out = r;
  }

  return out;
}

static occ_t occurs_walk_impl(query_t* q, node_t* root, ast_t* t,
  uint8_t bits, overlap_occ_t** seen)
{
  if(!tick(&occurs_visit_count))
    return OCC_UNKNOWN;

  switch(ast_id(t))
  {
    case TK_TYPEPARAMREF:
    {
      // unify_var adds no binding that names a method type parameter in
      // progress (see opaque_placeholder).
      if(is_opaque_ref(q, t))
        return OCC_UNKNOWN;

      class_read_t r;

      if(!read_class(q, t, &r))
        return OCC_UNKNOWN;

      if(r.root == root)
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

      if(r.bindings_len == 0)
        return OCC_NONE;

      // The walk changes no class, so the read holds while it runs.
      read_valid(&r);
      return occurs_seen_walk(q, root, OCC_KEY_BINDING, (uintptr_t)r.root,
        r.bindings, r.bindings_len, bits, seen);
    }

    case TK_TYPEALIASREF:
    {
      // The body names only the alias's own type parameters. The search of
      // the type arguments counts their nodes.
      if(!tick_n(&occurs_visit_count, type_size(t)))
        return OCC_UNKNOWN;

      if(!type_has_typeparamref(ast_childidx(t, 1)))
        return OCC_NONE;

      size_t index = 0;
      ast_t* body = unfold(q, t, &index);

      if((body == NULL) || limit_hit)
        return OCC_UNKNOWN;

      return occurs_seen_walk(q, root, OCC_KEY_ALIAS, (uintptr_t)index, &body,
        1, bits, seen);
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
      if(!tick_n(&occurs_visit_count, tree_nodes(t)))
        return OCC_UNKNOWN;

      return type_has_typeparamref(t) ? OCC_UNKNOWN : OCC_NONE;
  }
}

static occ_t occurs_walk(query_t* q, node_t* root, ast_t* t, uint8_t bits,
  overlap_occ_t** seen)
{
  if(!depth_enter())
    return OCC_UNKNOWN;

  occ_t r = occurs_walk_impl(q, root, t, bits, seen);
  depth_count--;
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

// What a step reads of a class, by the relation and by the side of the pair
// that the class's type parameter is on (see class_uses).
typedef enum
{
  USE_UNIFY,
  USE_SUB_LEFT,
  USE_SUB_RIGHT,
  USE_VALUE
} class_use_t;

// The parts of a class.
#define TERMS_BINDINGS 1
#define TERMS_CONS 2

// Whether a step reads the terms of one part of a class, and how it relates
// each of them with the other type of its pair: the relation, and whether
// the term is the pair's first type.
typedef struct part_use_t
{
  bool used;
  rel_t rel;
  bool term_first;
} part_use_t;

typedef struct class_use_entry_t
{
  part_use_t bindings;
  part_use_t cons;
} class_use_entry_t;

// A part that a step doesn't read. Nothing reads its relation.
#define PART_UNUSED {false, REL_UNIFY, false}

// What each step reads of a class, and how it relates each term it reads with
// the other type x of its pair. An instantiation that satisfies the forced
// unifications makes the type parameter equal to each binding b and a
// subtype of each constraint c, and each rule follows from that:
//
// - The class unified with x (unify_var): b = x for each binding, and
//   x <: c for each constraint, as the type parameter is x.
// - The class as a subtype of x (sub_step): b <: x for each binding. The
//   constraints give no condition: a subtype of a constraint can be a subtype
//   of x when the constraint isn't. Relating a constraint with x here could
//   give a false NO, so the table leaves the part out.
// - x as a subtype of the class (sub_step): x <: b and x <: c.
// - A value of the class's type (shared_value): the value has each binding
//   and each constraint as its type, so they join x in the set of types that
//   one value must have. shared_value relates that set itself, so it reads
//   only which parts the table uses.
//
// A step that reads a class reads every term of each part that this table
// gives it (see class_terms_next), except in the cases that the Bindings
// comment lists.
static const class_use_entry_t class_uses[] =
{
  // USE_UNIFY
  {{true, REL_BIND, true}, {true, REL_SUB, false}},
  // USE_SUB_LEFT
  {{true, REL_SUB, true}, PART_UNUSED},
  // USE_SUB_RIGHT
  {{true, REL_SUB, false}, {true, REL_SUB, false}},
  // USE_VALUE
  {{true, REL_OVERLAP, true}, {true, REL_OVERLAP, true}}
};

#define NO_SKIP ((size_t)-1)

// A walk over the terms of a class that one step reads: the bindings, then
// the constraints, of the parts in `which` that class_uses gives the step.
typedef struct class_terms_t
{
  const class_read_t* read;
  const class_use_entry_t* entry;
  uint8_t which;
  size_t skip;
  bool in_cons;
  size_t next;
} class_terms_t;

// Starts a walk over the terms of the class that `r` read, as class_uses
// gives them for `use`, for the parts in `which`. The walk leaves out the
// binding at `skip`, unless skip is NO_SKIP.
static void class_terms_init(class_terms_t* it, class_use_t use,
  const class_read_t* r, uint8_t which, size_t skip)
{
  it->read = r;
  it->entry = &class_uses[use];
  it->which = which;
  it->skip = skip;
  it->in_cons = false;
  it->next = 0;
}

// Sets *term to the next term of the walk, and *how to how the step relates
// it. False when the walk has no more terms.
static bool class_terms_next(class_terms_t* it, ast_t** term,
  const part_use_t** how)
{
  if(!it->in_cons)
  {
    const part_use_t* use = &it->entry->bindings;

    if(use->used && ((it->which & TERMS_BINDINGS) != 0))
    {
      while(it->next < it->read->bindings_len)
      {
        size_t i = it->next++;

        if(i == it->skip)
          continue;

        *term = read_binding(it->read, i);
        *how = use;
        return true;
      }
    }

    it->in_cons = true;
    it->next = 0;
  }

  const part_use_t* use = &it->entry->cons;

  if(!use->used || ((it->which & TERMS_CONS) == 0) ||
    (it->next >= it->read->cons_len))
    return false;

  *term = read_cons(it->read, it->next++);
  *how = use;
  return true;
}

// Adds to `p` the pairs of `other` with the terms of the class that `r` read,
// as class_uses gives them for `use`, for the parts in `which`. Leaves out
// the binding at `skip`, unless skip is NO_SKIP. Counts a step for each
// pair.
//
// The guard isn't checked here. A step that expands a term replaces a type
// parameter with one of finitely many types, so a chain that grows without
// end also has steps that expand definitions, where relate checks the guard
// (see GUARD_LIMIT).
static void add_class_terms(pairs_t* p, class_use_t use,
  const class_read_t* r, uint8_t which, ast_t* other, size_t skip)
{
  pony_assert(use != USE_VALUE);
  class_terms_t it;
  class_terms_init(&it, use, r, which, skip);
  ast_t* term;
  const part_use_t* how;

  while(class_terms_next(&it, &term, &how))
  {
    tick(&step_count);

    if(how->term_first)
      pairs_add(p, how->rel, term, other);
    else
      pairs_add(p, how->rel, other, term);
  }
}

// unify_var adds a recursive binding, one in which the class occurs, only to a
// class that has fewer bindings than this. With `A: Cmp[A]`, a binding `A =
// Wrap[A]` can lead to a method that needs `A = Wrap[Wrap[A]]`, and so on.
// Each pass of all_of would add at least one. The guard doesn't end such a
// series, because it compares only steps in progress. A step whose binding is
// left out gives INDETERMINATE instead of MAYBE.
//
// The limit counts all the bindings of the class, so the order in which they
// come decides which ones are left out. It is high enough that a class can
// keep each recursive binding that a few signatures give it. A higher limit
// makes a series take more work before it ends. A binding in which the class
// doesn't occur has no limit, because types without a cycle can give a class
// any number of them.
#define RECURSIVE_BINDING_LIMIT 8

// `root` is the class of a type parameter that a forced unification makes
// equal to `term`, which isn't a type parameter. term must be the same type as
// each of the class's bindings and a subtype of each of its constraints. An
// occurrence of the class in term reached through tuple elements alone needs
// an infinite type, so the pair is NO. Otherwise term becomes a binding of the
// class, unless it names a method type parameter in progress (OCC_UNKNOWN), or
// it is recursive (OCC_FLEX) and the class has RECURSIVE_BINDING_LIMIT
// bindings or the query is acyclic. A binding that the limit leaves out gives
// INDETERMINATE instead of MAYBE. One that an acyclic query leaves out gives
// MAYBE, so a disjunction ends at that alternative. The pairs hold without the
// binding too: the type parameter is term in every instantiation that
// satisfies the forced unifications.
static overlap_t unify_var(query_t* q, node_t* root, ast_t* term)
{
  class_read_t r;
  read_root(q, root, &r);

  // A term that is already a binding of the class needs no occurs check: each
  // later bind or link has its own. The occurs check reads classes and changes
  // none, so the read and pos still hold after it.
  size_t pos;
  bool known = bind_find(q, &r, term, &pos);
  occ_t o = known ? OCC_NONE : occurs(q, r.root, term);

  if(limit_hit)
    return OVERLAP_INDETERMINATE;

  if(o == OCC_RIGID)
    return OVERLAP_NO;

  pairs_t p;
  pairs_init(&p);
  add_class_terms(&p, USE_UNIFY, &r, TERMS_BINDINGS | TERMS_CONS, term,
    NO_SKIP);

  bool stopped = false;

  if(o == OCC_FLEX)
  {
    q->differs = true;
    stopped = !q->acyclic && (r.bindings_len >= RECURSIVE_BINDING_LIMIT);
  }

  if((o == OCC_NONE) ? !known : ((o == OCC_FLEX) && !q->acyclic && !stopped))
    bind_insert(q, r.root, term, pos);

  overlap_t out = all_pairs_bound(q, &p);
  return (stopped && (out == OVERLAP_MAYBE)) ? OVERLAP_INDETERMINATE : out;
}

// For each binding of the class that `a` read, the position of the binding of
// the class that `b` read that is the same type, or NO_SKIP. A merge of the
// two sorted lists; each comparison counts the sizes of both types. The
// caller frees the array, of a->bindings_len entries.
static size_t* same_bindings(query_t* q, const class_read_t* a,
  const class_read_t* b)
{
  size_t* same = (size_t*)ponyint_pool_alloc_size(
    a->bindings_len * sizeof(size_t));
  size_t j = 0;

  for(size_t i = 0; i < a->bindings_len; i++)
  {
    same[i] = NO_SKIP;
    ast_t* x = read_binding(a, i);

    while(j < b->bindings_len)
    {
      ast_t* y = read_binding(b, j);
      tick_n(&node_count, type_size(x) + type_size(y));
      int c = cmp_type(query_keys(q), x, y);

      if(c > 0)
      {
        j++;
        continue;
      }

      if(c == 0)
        same[i] = j++;

      break;
    }
  }

  return same;
}

// Unifies two classes, `ra` and `rb`. Each binding of one class must unify
// with each binding of the other, except one that is the same type, and be a
// subtype of each of the other's constraints. The classes are linked, so the
// root's bindings become both classes' bindings, and its constraints both
// classes' constraints. Linking two classes with no bindings checks no
// constraints, so two type parameters whose constraints no type satisfies
// together give MAYBE.
//
// An occurrence of one class in a binding of the other, reached through tuple
// elements alone, needs an infinite type, so the pair is NO.
//
// If a class occurs in a binding of the other in another way, or the occurs
// check has no result, the link can make a class reach itself. An acyclic
// query then relates the pairs but doesn't link: the two type parameters are
// the same type in every instantiation that satisfies the forced unifications.
//
// Linking before the bindings are related means that outside an alternative, a
// later pair of the same two classes is answered at once (see unify_linked),
// which keeps chains of bound type parameters linear.
static overlap_t unify_classes(query_t* q, node_t* ra, node_t* rb)
{
  class_read_t a;
  class_read_t b;
  read_root(q, ra, &a);
  read_root(q, rb, &b);
  occ_t o = OCC_NONE;

  for(size_t i = 0; (i < a.bindings_len) && (o != OCC_RIGID); i++)
  {
    occ_t oi = occurs(q, b.root, read_binding(&a, i));

    if(oi > o)
      o = oi;
  }

  for(size_t i = 0; (i < b.bindings_len) && (o != OCC_RIGID); i++)
  {
    occ_t oi = occurs(q, a.root, read_binding(&b, i));

    if(oi > o)
      o = oi;
  }

  if(limit_hit)
    return OVERLAP_INDETERMINATE;

  if(o == OCC_RIGID)
    return OVERLAP_NO;

  if((a.bindings_len == 0) && (b.bindings_len == 0))
  {
    uf_link(q, a.root, b.root);
    return OVERLAP_MAYBE;
  }

  // Each binding of one class unifies with each binding of the other, except
  // a binding that is the same type, which needs no pair.
  pairs_t p;
  pairs_init(&p);

  if((a.bindings_len > 0) && (b.bindings_len > 0))
  {
    size_t* same = same_bindings(q, &a, &b);

    for(size_t i = 0; i < a.bindings_len; i++)
      add_class_terms(&p, USE_UNIFY, &b, TERMS_BINDINGS,
        read_binding(&a, i), same[i]);

    ponyint_pool_free_size(a.bindings_len * sizeof(size_t), same);
  }

  for(size_t i = 0; i < a.bindings_len; i++)
    add_class_terms(&p, USE_UNIFY, &b, TERMS_CONS, read_binding(&a, i),
      NO_SKIP);

  for(size_t i = 0; i < b.bindings_len; i++)
    add_class_terms(&p, USE_UNIFY, &a, TERMS_CONS, read_binding(&b, i),
      NO_SKIP);

  if(o != OCC_NONE)
  {
    q->differs = true;

    if(q->acyclic)
      return all_pairs_bound(q, &p);
  }

  // The link and the binds below can move the lists, so the bindings that
  // the root takes from the child are copied first. Each copy counts.
  bool a_stays = link_root(q, a.root, b.root) == a.root;
  const class_read_t* child = a_stays ? &b : &a;
  size_t len = child->bindings_len;
  ast_t** moved = NULL;

  if(len > 0)
  {
    tick_n(&step_count, len);
    moved = (ast_t**)ponyint_pool_alloc_size(len * sizeof(ast_t*));

    for(size_t i = 0; i < len; i++)
      moved[i] = read_binding(child, i);
  }

  node_t* root = uf_link(q, a.root, b.root);

  for(size_t i = 0; i < len; i++)
    bind_add(q, root, moved[i]);

  if(moved != NULL)
    ponyint_pool_free_size(len * sizeof(ast_t*), moved);

  return all_pairs_bound(q, &p);
}

// Unifies two references to type parameters of one class that aren't the same
// tree, such as `A` and `B`, or `A` and `A!`. Each binding of the class came
// from a unify_var, which relates it with the class's other terms again in
// each pass of all_of. An alternative runs only its own steps again, and the
// unify_var can be outside of it. A binding that the alternative adds to
// another class then doesn't reach the pairs of this class. Inside an
// alternative, this step therefore relates each binding of the class with the
// other bindings and with the constraints.
//
// Each step that reads the bindings runs again when they change, so nested
// alternatives that each add a binding can take exponential work. An acyclic
// query skips this step.
static overlap_t unify_linked(query_t* q, node_t* root)
{
  if(q->acyclic)
    return OVERLAP_MAYBE;

  if(q->alternatives == 0)
  {
    q->ctx->frames[q->ctx->frame_len - 1].outside_only = true;
    return OVERLAP_MAYBE;
  }

  q->differs = true;

  class_read_t r;
  read_root(q, root, &r);
  rel_t rel = class_uses[USE_UNIFY].bindings.rel;
  pairs_t p;
  pairs_init(&p);

  for(size_t i = 0; i < r.bindings_len; i++)
  {
    ast_t* binding = read_binding(&r, i);
    add_class_terms(&p, USE_UNIFY, &r, TERMS_CONS, binding, NO_SKIP);

    for(size_t j = i + 1; j < r.bindings_len; j++)
    {
      tick(&step_count);
      pairs_add(&p, rel, binding, read_binding(&r, j));
    }
  }

  return all_pairs_bound(q, &p);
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

static overlap_t unify_step(query_t* q, rel_t rel, ast_t* a, ast_t* b)
{
  node_t* ra;
  node_t* rb;

  if(!var_roots(q, a, b, &ra, &rb))
    return OVERLAP_MAYBE;

  if((ra != NULL) && (rb != NULL))
  {
    if(ra == rb)
      return type_same_tree(a, b) ? OVERLAP_MAYBE : unify_linked(q, ra);

    return unify_classes(q, ra, rb);
  }

  if(ra != NULL)
    return unify_var(q, ra, b);

  if(rb != NULL)
    return unify_var(q, rb, a);

  if(goes_closed(q, a, b))
    return closed_unify(q, a, b);

  token_id ia = ast_id(a);
  token_id ib = ast_id(b);

  // Two different interfaces, unions or intersections can be the same type
  // when each is a subtype of the other.
  if((ia == TK_UNIONTYPE) || (ia == TK_ISECTTYPE) ||
    (ib == TK_UNIONTYPE) || (ib == TK_ISECTTYPE))
    return mutual_sub(q, a, b);

  if((ia == TK_TUPLETYPE) && (ib == TK_TUPLETYPE))
    return tuple_elementwise(q, rel, a, b);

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

// The method reified with the nominal type's type arguments. It declares no
// type parameter that the nominal type or the types of the query name. If it
// needs renamed copies, it uses earlier ones that none of these types name, if
// there are any. So the steps of `fun m[X](): J[X]` come back to a type that
// the query has met, and don't make a new one each time.
static ast_t* reify_member(query_t* q, ast_t* method, ast_t* nominal)
{
  ast_t* def = nominal_def(nominal);
  ast_t* r = reify_method_def_apart(method, ast_childidx(def, 1),
    ast_childidx(nominal, 2), q->named_typeparams, q->opt);

  if((r != NULL) && (r != method))
    keep_method(q, r);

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

// Whether method `sub` can satisfy method `super` by these checks, which
// compare no types: method_shape_compatible's, method_defaults_compatible's,
// method_receiver_compatible's and partiality. `\noalloc\` isn't compared:
// leaving out a check can only turn a NO into a MAYBE. Reifying a method
// doesn't change the result.
static bool method_shape_ok(ast_t* sub, ast_t* super)
{
  if(!method_shape_compatible(sub, super, true, NULL) ||
    !method_defaults_compatible(sub, super, NULL) ||
    !method_receiver_compatible(sub, super))
    return false;

  // A NO here holds only while subtype.c's is_reified_fun_sub_fun has the
  // same rule for partiality. If nothing can call `super`, that rule doesn't
  // count.
  return (ast_id(ast_childidx(sub, 6)) != TK_QUESTION) ||
    (ast_id(ast_childidx(super, 6)) == TK_QUESTION) ||
    !method_always_fits(super);
}

// One method of the sub type, reified with its type's type arguments, against
// one method of an interface whose shape it matches (method_shape_ok).
//
// A method type parameter is universally quantified. While a comparison is in
// progress, node_of gives no node for its method type parameters, and every
// relation step that reaches one gives MAYBE, so a NO found here doesn't
// depend on what they are and holds for every instantiation of them. They stay
// out of the substitution because reify_member's copies of a method can
// refer to the same type parameter definitions, either the originals or
// renamed copies, so a binding made in one comparison of a method would carry
// into another comparison of the same method.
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
      keep_method(q, rr_sub);

    if(rr_sub == NULL)
    {
      q->opaque_len = opaque_mark;
      return OVERLAP_MAYBE;
    }
  }

  pairs_t p;
  pairs_init(&p);
  pairs_add(&p, REL_SUB, counted_canon(q, ast_childidx(rr_sub, 4)),
    counted_canon(q, super_result));

  ast_t* sub_param = ast_child(ast_childidx(rr_sub, 3));
  ast_t* super_param = ast_child(super_params);

  while((sub_param != NULL) && (super_param != NULL))
  {
    pairs_add(&p, REL_SUB, counted_canon(q, ast_childidx(super_param, 1)),
      counted_canon(q, ast_childidx(sub_param, 1)));
    sub_param = ast_sibling(sub_param);
    super_param = ast_sibling(super_param);
  }

  overlap_t r = all_pairs(q, &p);
  q->opaque_len = opaque_mark;

  // If nothing can call `super`, its types make no difference (see
  // check_simplified_methodgroup_sub in type/subtype.c).
  if((r == OVERLAP_NO) && !method_always_fits(r_super))
    return OVERLAP_MAYBE;

  if((r == OVERLAP_MAYBE) &&
    typeparam_note_method_match(r_sub, r_super, q->opt))
  {
    subtype_note_context_stop();
    return OVERLAP_INDETERMINATE;
  }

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
// specializations: the sub type's method matches if any of them can. Counts
// one step for the lookup, which the caller makes whether or not it finds a
// method.
//
// The lookup is ast_get, as in subtype.c, which reads the symbol tables
// without the write access that a frozen AST forbids during code generation.
// It goes on to the scopes of the package when the definition has no member
// of that name. Those scopes hold no methods, so only the definition's own
// scope can give a method.
static ast_t* first_method(ast_t* provider, const char* name, bool* group)
{
  tick(&step_count);
  ast_t* raw = ast_get(nominal_def(provider), name);

  if((raw == NULL) || !is_method_or_group(raw))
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

static int cmp_member_names(void* env, const void* a, const void* b)
{
  (void)env;
  int c = strcmp(program_member_name(*(ast_t* const*)a),
    program_member_name(*(ast_t* const*)b));
  return (c < 0) ? -1 : ((c > 0) ? 1 : 0);
}

// The methods and method groups of the definition `def`, sorted by name, as
// the order of a type's methods doesn't change the type. Sets *len to their
// number. The caller frees the array, of *cap entries.
static ast_t** sorted_members(ast_t* def, size_t* len, size_t* cap)
{
  ast_t** members = NULL;
  *len = 0;
  *cap = 0;

  for(ast_t* m = ast_child(ast_childidx(def, 4)); m != NULL;
    m = ast_sibling(m))
  {
    if(!is_method_or_group(m))
      continue;

    members = (ast_t**)grow(members, cap, *len, sizeof(ast_t*));
    members[(*len)++] = m;
  }

  tick_sort(*len, *len);
  sort_items(members, *len, sizeof(ast_t*), cmp_member_names, NULL);
  return members;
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
  size_t len = 0;
  size_t cap = 0;
  ast_t** members = sorted_members(super_def, &len, &cap);

  for(size_t i = 0; i < len; i++)
  {
    if(!tick(&step_count))
      break;

    ast_t* m = members[i];

    if(compared_member(m) && !member_available(providers, count, m))
    {
      available = false;
      break;
    }
  }

  if(members != NULL)
    ponyint_pool_free_size(cap * sizeof(ast_t*), members);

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
// interface `super`.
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
  size_t cap = 0;
  s.methods = sorted_members(super_def, &s.method_len, &cap);

  overlap_t r = all_of(q, s.method_len, run_method, &s);

  if(s.methods != NULL)
    ponyint_pool_free_size(cap * sizeof(ast_t*), s.methods);

  return r;
}

static int cmp_pair_subs(void* env, const void* a, const void* b)
{
  return cmp_type((overlap_keys_t*)env, ((const pair_t*)a)->a,
    ((const pair_t*)b)->a);
}

// Adds to `p`, which must be empty, a pair for each entry of the nominal
// type's provides list, reified with the type's type arguments, against
// `super`, sorted by the entries' types.
static void add_provides(query_t* q, pairs_t* p, ast_t* nominal,
  bool traits_only, ast_t* super)
{
  pony_assert(p->len == 0);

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
      keep(q, r);

    pairs_add(p, REL_SUB, counted_canon(q, r), super);
  }

  // The provides list is a set: its order doesn't change the type.
  size_t nodes = 0;

  for(size_t i = 0; i < p->len; i++)
    nodes += tree_nodes(p->items[i].a);

  tick_sort(nodes, p->len);
  sort_items(p->items, p->len, sizeof(pair_t), cmp_pair_subs, query_keys(q));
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
// type arguments that unify, a type it lists after `is`, or its methods. The
// two types are of one definition, or nominal_sub_no has compared their
// bareness.
static overlap_t interface_super(query_t* q, ast_t* a, ast_t* b)
{
  ast_t* da = nominal_def(a);
  ast_t* db = nominal_def(b);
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

// The traits that `def` provides through its provides list and the provides
// lists of those traits. An interface in a provides list doesn't make its
// implementers subtypes of the traits it lists (ponylang/ponyc#7832), so the
// walk doesn't follow it, and neither does subtype.c's
// nominal_provides_trait.
//
// The walk examines each trait's list once, and the query walks once for
// each definition. It counts each entry it examines and each trait it finds,
// so the count doesn't depend on the order of the lists.
static overlap_defs_t* provided_traits(query_t* q, ast_t* def)
{
  if(q->provided == NULL)
  {
    q->provided = POOL_ALLOC(overlap_provided_t);
    overlap_provided_init(q->provided, 8);
  }

  provided_t key;
  key.def = def;
  size_t index = HASHMAP_UNKNOWN;
  provided_t* e = overlap_provided_get(q->provided, &key, &index);

  if(e != NULL)
    return &e->traits;

  e = POOL_ALLOC(provided_t);
  e->def = def;
  overlap_defs_init(&e->traits, 8);
  overlap_provided_putindex(q->provided, e, index);

  // The definitions whose lists are still to examine.
  ast_t** pending = NULL;
  size_t len = 0;
  size_t cap = 0;
  size_t entries = 0;
  size_t found = 0;
  pending = (ast_t**)grow(pending, &cap, len, sizeof(ast_t*));
  pending[len++] = def;

  while(len > 0)
  {
    ast_t* d = pending[--len];

    for(ast_t* entry = ast_child(ast_childidx(d, 3)); entry != NULL;
      entry = ast_sibling(entry))
    {
      entries++;
      ast_t* entry_def = nominal_def(entry);

      if((entry_def == NULL) || (ast_id(entry_def) != TK_TRAIT))
        continue;

      size_t i = HASHMAP_UNKNOWN;

      if(overlap_defs_get(&e->traits, entry_def, &i) != NULL)
        continue;

      overlap_defs_putindex(&e->traits, entry_def, i);
      found++;
      pending = (ast_t**)grow(pending, &cap, len, sizeof(ast_t*));
      pending[len++] = entry_def;
    }
  }

  ponyint_pool_free_size(cap * sizeof(ast_t*), pending);
  tick_n(&step_count, entries + found);
  return &e->traits;
}

// Whether `def` provides the trait `trait` (see provided_traits).
static bool provides_trait(query_t* q, ast_t* def, ast_t* trait)
{
  tick(&step_count);
  size_t index = HASHMAP_UNKNOWN;
  return overlap_defs_get(provided_traits(q, def), trait, &index) != NULL;
}

// Whether a nominal type `a` can't be a subtype of a nominal type `b` with
// another definition, by rules that compare no types. The result is false if
// `b` is a capability set without a type. A struct or a `\nosupertype` type is
// a subtype of no other definition. No type is a subtype of a concrete type
// with another definition. An interface is a subtype of no trait, even one that
// its provides list names, and another type is a subtype of a trait only
// through its provides list. A type is a subtype of an interface only when both
// are bare or neither is, and when it has a method of a matching shape for each
// of the interface's methods.
//
// A NO here holds only while subtype.c's is_part_sub_part,
// is_nominal_sub_entity, is_nominal_sub_interface, is_struct_sub_trait,
// can_provide_methods, is_nominal_sub_structural_members,
// is_interface_sub_trait and nominal_provides_trait have the same rules, and
// while pass/syntax.c rejects a provides list on a `\nosupertype` type.
static bool nominal_sub_no(query_t* q, ast_t* a, ast_t* b)
{
  ast_t* da = nominal_def(a);
  ast_t* db = nominal_def(b);
  pony_assert((da != NULL) && (db != NULL) && (da != db));
  token_id ka = ast_id(da);
  token_id kb = ast_id(db);

  if(is_bare_cap_set(b))
    return false;

  if((ka == TK_STRUCT) || ast_has_annotation(da, "nosupertype", q->opt->strtab))
    return true;

  if(is_concrete_def(db))
    return true;

  if(kb == TK_TRAIT)
    return (ka == TK_INTERFACE) || !provides_trait(q, da, db);

  if(kb == TK_INTERFACE)
    return (is_bare(a, q->opt) != is_bare(b, q->opt)) ||
      !all_available(q, &a, 1, db);

  return false;
}

static overlap_t nominal_sub(query_t* q, ast_t* a, ast_t* b)
{
  ast_t* da = nominal_def(a);
  ast_t* db = nominal_def(b);

  if((da == NULL) || (db == NULL))
    return OVERLAP_MAYBE;

  token_id kb = ast_id(db);

  if(da == db)
  {
    if(kb == TK_INTERFACE)
      return interface_super(q, a, b);

    return unify_typeargs(q, a, b);
  }

  overlap_t pre = type_free_sub(q, a, b);

  if(pre != OVERLAP_MAYBE)
    return pre;

  if(kb == TK_TRAIT)
  {
    pairs_t p;
    pairs_init(&p);
    add_provides(q, &p, a, true, b);
    return any_pairs(q, &p);
  }

  if(kb == TK_INTERFACE)
    return interface_super(q, a, b);

  return OVERLAP_MAYBE;
}

// A choice of one binding of a class with two or more bindings, for one walk
// of flatten_isect.
typedef struct isect_choice_t
{
  node_t* node;
  size_t index;
} isect_choice_t;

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

  // The binding the walk takes for each class with two or more bindings, in
  // the order the walk meets the classes. The walk adds a class it meets
  // that isn't in the list, with its first binding. `fixed` of them come
  // from an earlier walk (see isect_sub_interface).
  isect_choice_t* choices;
  size_t choices_len;
  size_t choices_cap;
  size_t fixed;
} isect_members_t;

// The members of an intersection with bound type parameters followed and
// nested intersections flattened. False if a member isn't a nominal type,
// such as an unbound type parameter: its methods are unknown. False also if a
// binding reaches its own class again: `A = (A & T)` would only say that A is
// a subtype of T, so A could have methods that T doesn't.
static bool flatten_isect(query_t* q, ast_t* t, isect_members_t* m);

// The binding the walk takes for the class `r`, which has `len` bindings.
static size_t isect_choice(isect_members_t* m, node_t* r, size_t len)
{
  if(len == 1)
    return 0;

  for(size_t i = 0; i < m->choices_len; i++)
  {
    if(m->choices[i].node == r)
      return (m->choices[i].index < len) ? m->choices[i].index : 0;
  }

  m->choices = (isect_choice_t*)grow(m->choices, &m->choices_cap,
    m->choices_len, sizeof(isect_choice_t));
  m->choices[m->choices_len].node = r;
  m->choices[m->choices_len].index = 0;
  m->choices_len++;
  return 0;
}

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
      // The intersection is a subtype of an interface, and a type parameter
      // in it is each of its bindings, as for a subtype step with the class
      // on the left (see class_uses), which reads no constraint.
      pony_assert(class_uses[USE_SUB_LEFT].bindings.used &&
        !class_uses[USE_SUB_LEFT].cons.used);
      class_read_t c;

      if(!read_class(q, t, &c) || (c.bindings_len == 0))
        return false;

      node_t* r = c.root;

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

      ast_t* binding = read_binding(&c, isect_choice(m, r, c.bindings_len));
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
  if(!depth_enter())
    return false;

  bool ok = flatten_isect_impl(q, t, m);
  depth_count--;
  return ok;
}

// Moves to the next choice of bindings in the order of an odometer whose
// last digit is the class the walk met last, and drops the choices after
// it, which the next walk can meet in another way. False when every choice
// has been made. Each class of a choice is still a root with the same
// bindings, as the walk before stopped if the substitution grew (see
// isect_sub_interface).
static bool isect_next_choice(query_t* q, isect_members_t* m)
{
  while(m->choices_len > 0)
  {
    isect_choice_t* c = &m->choices[m->choices_len - 1];
    class_read_t r;
    read_root(q, c->node, &r);
    pony_assert(r.root == c->node);

    if((c->index + 1) < r.bindings_len)
    {
      c->index++;
      m->fixed = m->choices_len;
      return true;
    }

    m->choices_len--;
  }

  return false;
}

// An intersection is a subtype of an interface when its members provide the
// interface's methods between them, as subtype.c's
// is_isect_sub_interface_members checks, so it is compared with the
// members' combined methods, not member by member.
//
// A bound type parameter in the intersection is each of its bindings, so
// the walk can take any one of them. The check walks once for each choice of
// one binding for each class with two or more bindings that the walk meets,
// and combines the results as all_of does: NO if any choice gives NO. Every
// instantiation makes the type parameter equal to each of its bindings, so
// a NO for one choice is a proof for the type parameter. Treating the
// bindings as members of one intersection would lose that NO, because the
// members of an intersection can provide an interface's methods between
// them when no binding alone does.
//
// The number of walks is the product of the numbers of bindings of the
// classes that the walks meet, so it grows exponentially with a chain of
// classes with two or more bindings each. OVERLAP_BUDGET stops such a chain.
//
// A walk whose comparison binds or links can leave a class with more
// bindings, or merge it into another class, so the choices still to make no
// longer cover the classes. The check then stops and gives what the walks so
// far combine to. A NO is still a proof. A MAYBE or INDETERMINATE isn't
// remembered, because the substitution grew (see stack_pop), and the all_of
// that the step runs in runs it again (see all_of).
static overlap_t isect_sub_interface(query_t* q, ast_t* a, ast_t* b)
{
  isect_members_t m;
  memset(&m, 0, sizeof(isect_members_t));
  overlap_t out = OVERLAP_MAYBE;

  do
  {
    m.len = 0;
    m.path_len = 0;
    m.done_len = 0;
    m.choices_len = m.fixed;
    overlap_t r = OVERLAP_MAYBE;
    size_t start = mark(q);

    // The walk visits canonical trees, so the order of the members it finds
    // follows their canonical form.
    if(flatten_isect(q, a, &m))
    {
      // Once the walk has followed a binding, every pair of the comparison
      // is related as all_pairs_bound relates a pair, also a pair whose member
      // didn't come through a binding. Relating more pairs this way only
      // keeps more of them away from subtype.c.
      bool derived = q->derived;
      q->derived = derived || (m.done_len > 0);
      r = structural(q, m.members, m.len, b);
      q->derived = derived;
    }

    if(r == OVERLAP_NO)
    {
      out = OVERLAP_NO;
      break;
    }

    if(r == OVERLAP_INDETERMINATE)
      out = OVERLAP_INDETERMINATE;

    if(limit_hit)
    {
      out = OVERLAP_INDETERMINATE;
      break;
    }

    if(mark(q) > start)
      break;
  } while(isect_next_choice(q, &m));

  if(m.members != NULL)
    ponyint_pool_free_size(m.cap * sizeof(ast_t*), m.members);

  if(m.path != NULL)
    ponyint_pool_free_size(m.path_cap * sizeof(node_t*), m.path);

  if(m.done != NULL)
    ponyint_pool_free_size(m.done_cap * sizeof(node_t*), m.done);

  if(m.choices != NULL)
    ponyint_pool_free_size(m.choices_cap * sizeof(isect_choice_t), m.choices);

  return out;
}

typedef struct union_walk_t
{
  unfold_set_t unfolds;
  size_t stamp;
} union_walk_t;

static bool isect_reaches_union_walk(query_t* q, ast_t* t, union_walk_t* seen);

static bool isect_reaches_union_impl(query_t* q, ast_t* t, union_walk_t* seen)
{
  if(!tick(&node_count))
    return true;

  if(t == NULL)
    return false;

  switch(ast_id(t))
  {
    case TK_UNIONTYPE:
      return true;

    case TK_ISECTTYPE:
      for(ast_t* c = ast_child(t); c != NULL; c = ast_sibling(c))
      {
        if(isect_reaches_union_walk(q, c, seen))
          return true;
      }

      return false;

    case TK_ARROW:
      if(!viewpoint_left_is_known(t) || !viewpoint_can_open(t))
        return isect_reaches_union_walk(q, ast_childidx(t, 1), seen);
      // fallthrough

    case TK_TYPEALIASREF:
    {
      size_t index = 0;
      ast_t* body = unfold(q, t, &index);

      if((body == NULL) || limit_hit)
        return true;

      if(!unfold_set_add(&seen->unfolds, index))
        return false;

      return isect_reaches_union_walk(q, body, seen);
    }

    case TK_TYPEPARAMREF:
    {
      class_read_t r;

      if(!read_class(q, t, &r))
        return true;

      if(seen->stamp == 0)
        seen->stamp = stamp_new(q);

      if(!stamp_mark(r.root, seen->stamp))
        return false;

      for(size_t i = 0; i < r.bindings_len; i++)
      {
        if(!tick(&scan_count) ||
          isect_reaches_union_walk(q, read_binding(&r, i), seen))
          return true;
      }

      for(size_t i = 0; i < r.cons_len; i++)
      {
        if(!tick(&scan_count) ||
          isect_reaches_union_walk(q, read_cons(&r, i), seen))
          return true;
      }

      return false;
    }

    default:
      return false;
  }
}

static bool isect_reaches_union_walk(query_t* q, ast_t* t, union_walk_t* seen)
{
  if(!depth_enter())
    return true;

  bool reaches = isect_reaches_union_impl(q, t, seen);
  depth_count--;
  return reaches;
}

// Whether an intersection `a` contains a union directly or through aliases,
// viewpoints, or type-parameter bindings/constraints. When it does,
// subtype.c's distributed_isect_sub_x can prove `a <: b` across union choices
// even when no single member of `a` is a subtype of `b`.
static bool isect_reaches_union(query_t* q, ast_t* a)
{
  union_walk_t seen;
  memset(&seen, 0, sizeof(union_walk_t));
  bool reaches = isect_reaches_union_walk(q, a, &seen);
  unfold_set_free(&seen.unfolds);
  return reaches;
}

static overlap_t sub_isect_or_union(query_t* q, ast_t* a, ast_t* b,
  token_id ia, token_id ib)
{
  if((ia == TK_ISECTTYPE) && isect_reaches_union(q, a))
    return limit_hit ? OVERLAP_INDETERMINATE : OVERLAP_MAYBE;

  pairs_t p;
  pairs_init(&p);

  if(ia == TK_ISECTTYPE)
    add_split(q, &p, REL_SUB, a, b, true);

  if(ib == TK_UNIONTYPE)
    add_split(q, &p, REL_SUB, b, a, false);

  return any_pairs(q, &p);
}

// A tuple as a subtype or a value of a nominal type, with `rel` REL_SUB or
// REL_OVERLAP. A tuple is an instance of no class, actor, primitive, struct
// or trait, and has no methods, so only an interface that can have no
// methods can hold it (never_empty), and only when each element relates to
// that interface. With REL_OVERLAP, an element for which
// is_bare_element_in_cap_set is true always does. A NO here holds only while
// subtype.c's is_tuple_sub_nominal has the same rule.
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

  for(ast_t* c = ast_child(tuple); c != NULL; c = ast_sibling(c))
  {
    if((rel != REL_OVERLAP) || !is_bare_element_in_cap_set(c, nominal, q->opt))
      pairs_add(&p, rel, c, nominal);
  }

  return all_pairs(q, &p);
}

static overlap_t sub_step(query_t* q, ast_t* a, ast_t* b)
{
  node_t* ra;
  node_t* rb;

  if(!var_roots(q, a, b, &ra, &rb))
    return OVERLAP_MAYBE;

  // A type parameter is each of its bindings, so it is a subtype of `b` only
  // if each of them is. This comes before a union super is split, because
  // the type parameter can be the whole union. An unbound type parameter can
  // be an intersection such as `(T1 & T2)`, which is a subtype of more than
  // its constraint shows, so a class with no term to read gives MAYBE.
  if(ra != NULL)
  {
    class_read_t r;
    read_root(q, ra, &r);
    pairs_t p;
    pairs_init(&p);
    add_class_terms(&p, USE_SUB_LEFT, &r, TERMS_BINDINGS | TERMS_CONS, b,
      NO_SKIP);

    if(p.len == 0)
    {
      pairs_free(&p);
      return OVERLAP_MAYBE;
    }

    return all_pairs_bound(q, &p);
  }

  if(goes_closed(q, a, b))
    return closed_sub(q, a, b);

  token_id ia = ast_id(a);
  token_id ib = ast_id(b);

  if(ia == TK_UNIONTYPE)
  {
    pairs_t p;
    pairs_init(&p);
    add_split(q, &p, REL_SUB, a, b, true);
    return all_pairs(q, &p);
  }

  if(ib == TK_ISECTTYPE)
  {
    pairs_t p;
    pairs_init(&p);
    add_split(q, &p, REL_SUB, b, a, false);
    return all_pairs(q, &p);
  }

  // A subtype of a type parameter is a subtype of each of its bindings and
  // of each of its constraints.
  if(rb != NULL)
  {
    pairs_t p;
    pairs_init(&p);
    class_read_t r;
    read_root(q, rb, &r);
    add_class_terms(&p, USE_SUB_RIGHT, &r, TERMS_BINDINGS | TERMS_CONS, a,
      NO_SKIP);
    return all_pairs_bound(q, &p);
  }

  if((ia == TK_ISECTTYPE) && is_interface(b))
    return isect_sub_interface(q, a, b);

  if((ia == TK_ISECTTYPE) || (ib == TK_UNIONTYPE))
    return sub_isect_or_union(q, a, b, ia, ib);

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

// Shared values.
//
// A value of a type parameter's type has each binding and each constraint of
// the class as its type (see class_uses), and a value of an intersection has
// each member as its type. So when a type of an overlap step is a type
// parameter or an intersection, shared_value puts in its place those types,
// and theirs in turn, and relates the set S of types that results: one value
// must have every type in S. S is a set, sorted by cmp_type, and holds a type
// that is the same as another once. A type parameter for which node_of gives
// no node can be any type, so it adds no type to S.
//
// One value can have every type in S only if every two types in S overlap,
// and if, for each union U in S, some member of U overlaps every other type
// in S. shared_value relates these conditions in a row for each type in S,
// in the order of S. The row of a type x that isn't a union relates x with
// each later type that isn't a union. The row of a union U is a disjunction:
// each alternative relates one member of U with every other type in S, and
// the members are those that a split relates (see split_keeps). The row of U
// also covers the pair of U with a type x that isn't a union: an alternative
// whose member overlaps x is one where U overlaps x. The rows combine as
// all_of combines conjuncts: NO if any row gives NO. Each pair that a row
// relates is of two types of S, or of a member of one union of S and another
// type of S, so a set in which each such pair shares a value gives MAYBE even
// when no value has every type. Trying each choice of one member of every
// union together would take work that grows exponentially with the number
// of unions.
//
// So a union that is one of the step's own types can give NO where the same
// union in S gives MAYBE. overlap_step splits such a union before it makes S,
// and each of its members joins S in an alternative of its own, so that
// member and a member of the union of a row are chosen together. A union
// that S reaches through a binding, a constraint or an intersection has only
// its row.
//
// Each NO is a proof. The row of x gives NO only when, for some later type y,
// no value has both x and y as its types. The row of U gives NO only when,
// for each member of U, some other type in S has no value in common with the
// member, and a value of U is a value of one of its members. Either way, no
// value has every type in S, and an instantiation that gave a value both
// types of the step would give it every type in S.
//
// The rows depend only on S, so neither the order of the step's two types nor
// the order of the members of an intersection or of the classes that S reads
// changes the result or the work. A type added to S never turns a NO into
// another result: it adds a row, and a conjunct to each alternative of
// each union's row, and a conjunction with more conjuncts, or a disjunction
// whose alternatives have more conjuncts, gives NO wherever it gave NO
// before. So the step reads the substitution monotonically: a new binding or
// constraint adds a type to S, and the link of two classes whose terms S
// holds leaves S as it was. So two steps that reach the same terms relate
// the same set, whether they reach them through one type parameter, through
// two type parameters of one class or of two classes, or through an
// intersection.
//
// A pair that S relates has the mark of all_pairs_bound when either type came
// through a binding or a constraint. A type that is in S both that way and as
// a part of the step's own types keeps the second way, so a new binding
// doesn't change how a pair that S held before is related.
//
// S is made when the step starts. When a row binds or links, the rows stop,
// and the step gives what the rows so far combine to: a NO is still a proof,
// and a MAYBE or INDETERMINATE isn't remembered, because the substitution
// grew (see stack_pop), and the all_of that the step runs in runs it again
// with the new S (see all_of). An alternative of a union's row stops in the
// same way, and runs again as the one conjunct of an all_of (see any_of).
// The restore at the end of the alternative undoes what it bound or linked,
// so when it runs again it makes S anew for itself (see run_member).

// A type of S, and whether it came through a binding or a constraint.
typedef struct value_item_t
{
  ast_t* type;
  bool derived;
} value_item_t;

typedef struct value_set_t
{
  // The two types of the step, and whether the step is a derived pair.
  ast_t* a;
  ast_t* b;
  bool derived;

  // The trail's length when S was made (see mark).
  size_t built;

  value_item_t* items;
  size_t len;
  size_t cap;

  // The types still to put in S.
  value_item_t* pending;
  size_t pending_len;
  size_t pending_cap;

  // The stamp that marks the classes whose terms S holds (see stamp_new),
  // or 0 until S holds a class's terms.
  size_t stamp;

  // The unions of S: cmp_type orders types by kind first, so they are
  // together, from union_lo to before union_hi.
  size_t union_lo;
  size_t union_hi;

  // The row in progress, and for a union's row the union's members.
  size_t row;
  ast_t** members;
  size_t members_len;
  size_t members_cap;
} value_set_t;

static void value_push(value_set_t* s, ast_t* type, bool derived)
{
  tick(&step_count);
  s->pending = (value_item_t*)grow(s->pending, &s->pending_cap,
    s->pending_len, sizeof(value_item_t));
  s->pending[s->pending_len].type = type;
  s->pending[s->pending_len].derived = derived;
  s->pending_len++;
}

// Adds the class `root` to the classes whose terms S holds. False if S
// already holds them. Counts a step.
static bool value_add_class(query_t* q, value_set_t* s, node_t* root)
{
  tick(&step_count);

  if(s->stamp == 0)
    s->stamp = stamp_new(q);

  return stamp_mark(root, s->stamp);
}

// Puts the pending types in S, with each intersection replaced by its members
// and each type parameter by its class's terms. False when the query stops.
static bool value_expand(query_t* q, value_set_t* s)
{
  while(s->pending_len > 0)
  {
    value_item_t x = s->pending[--s->pending_len];
    ast_t* t = norm(q, x.type);

    if(limit_hit)
      return false;

    // An alias that can't be unfolded can be any type.
    if(t == NULL)
      continue;

    switch(ast_id(t))
    {
      case TK_ISECTTYPE:
        for(ast_t* c = ast_child(t); c != NULL; c = ast_sibling(c))
          value_push(s, c, x.derived);
        break;

      case TK_TYPEPARAMREF:
      {
        class_read_t r;

        if(!read_class(q, t, &r) || !value_add_class(q, s, r.root))
          break;

        class_terms_t it;
        class_terms_init(&it, USE_VALUE, &r, TERMS_BINDINGS | TERMS_CONS,
          NO_SKIP);
        ast_t* term;
        const part_use_t* how;

        while(class_terms_next(&it, &term, &how))
          value_push(s, term, true);

        break;
      }

      default:
        s->items = (value_item_t*)grow(s->items, &s->cap, s->len,
          sizeof(value_item_t));
        s->items[s->len++].type = t;
        s->items[s->len - 1].derived = x.derived;
        break;
    }

    if(limit_hit)
      return false;
  }

  return true;
}

static int cmp_value_items(void* env, const void* a, const void* b)
{
  return cmp_type((overlap_keys_t*)env, ((const value_item_t*)a)->type,
    ((const value_item_t*)b)->type);
}

// Sorts S by cmp_type and keeps a type that is the same as another once.
static void value_sort(query_t* q, value_set_t* s)
{
  size_t nodes = 0;

  for(size_t i = 0; i < s->len; i++)
    nodes += type_size(s->items[i].type);

  tick_sort(nodes, s->len);
  overlap_keys_t* keys = query_keys(q);
  sort_items(s->items, s->len, sizeof(value_item_t), cmp_value_items, keys);
  size_t kept = 0;

  for(size_t i = 0; i < s->len; i++)
  {
    value_item_t* x = &s->items[i];

    if((kept > 0) && (cmp_type(keys, s->items[kept - 1].type, x->type) == 0))
      s->items[kept - 1].derived = s->items[kept - 1].derived && x->derived;
    else
      s->items[kept++] = *x;
  }

  s->len = kept;
  s->union_lo = s->len;
  s->union_hi = s->len;

  for(size_t i = 0; i < s->len; i++)
  {
    if(ast_id(s->items[i].type) != TK_UNIONTYPE)
      continue;

    if(s->union_lo == s->len)
      s->union_lo = i;

    s->union_hi = i + 1;
  }
}

static void value_free(value_set_t* s)
{
  if(s->items != NULL)
    ponyint_pool_free_size(s->cap * sizeof(value_item_t), s->items);

  if(s->pending != NULL)
    ponyint_pool_free_size(s->pending_cap * sizeof(value_item_t), s->pending);

  if(s->members != NULL)
    ponyint_pool_free_size(s->members_cap * sizeof(ast_t*), s->members);
}

// Makes S from the step's two types in the current substitution. False when
// the query stops.
static bool value_build(query_t* q, value_set_t* s, ast_t* a, ast_t* b,
  bool derived)
{
  memset(s, 0, sizeof(value_set_t));
  s->a = a;
  s->b = b;
  s->derived = derived;
  value_push(s, a, derived);
  value_push(s, b, derived);

  if(!value_expand(q, s))
    return false;

  if(s->len >= 2)
    value_sort(q, s);

  s->built = mark(q);
  return !limit_hit;
}

// Relates x with each type of S from position `from` on, except those from
// skip_lo to before skip_hi, in the order of S, and combines the results as
// all_of does. Stops at a NO, at a limit, or when the substitution grows, and
// gives what the pairs so far combine to: the all_of that the caller runs in
// then runs it again (see the Shared values comment).
static overlap_t value_pairs(query_t* q, const value_set_t* s, ast_t* x,
  bool derived, size_t from, size_t skip_lo, size_t skip_hi)
{
  overlap_t out = OVERLAP_MAYBE;
  size_t start = mark(q);
  bool outer = q->derived;

  for(size_t j = from; j < s->len; j++)
  {
    if((j >= skip_lo) && (j < skip_hi))
      continue;

    q->derived = derived || s->items[j].derived;
    overlap_t r = relate(q, REL_OVERLAP, x, s->items[j].type);
    q->derived = outer;

    if(r == OVERLAP_NO)
      return OVERLAP_NO;

    if((r == OVERLAP_INDETERMINATE) || limit_hit)
      out = OVERLAP_INDETERMINATE;

    if(limit_hit || (mark(q) > start))
      break;
  }

  return out;
}

// The position of the union `u` in S, or s->len.
static size_t value_find(query_t* q, const value_set_t* s, ast_t* u)
{
  overlap_keys_t* keys = query_keys(q);

  for(size_t i = s->union_lo; i < s->union_hi; i++)
  {
    tick_n(&node_count, type_size(u));

    if(cmp_type(keys, s->items[i].type, u) == 0)
      return i;
  }

  return s->len;
}

// Alternative m of a union's row: the union's m-th member with every other
// type of S. A binding or link in a pass of the alternative can add terms to
// the classes that S read, and the restore at the end of the alternative
// undoes it, so a later pass of the alternative makes S again in the
// substitution of that pass and relates the member with that S.
static overlap_t run_member(query_t* q, void* env, size_t m)
{
  value_set_t* s = (value_set_t*)env;
  ast_t* u = s->items[s->row].type;
  ast_t* member = s->members[m];
  bool derived = s->items[s->row].derived;

  if(mark(q) == s->built)
    return value_pairs(q, s, member, derived, 0, s->row, s->row + 1);

  value_set_t now;
  overlap_t r = OVERLAP_INDETERMINATE;

  if(value_build(q, &now, s->a, s->b, s->derived))
  {
    size_t i = value_find(q, &now, u);
    r = value_pairs(q, &now, member, derived, 0, i, i + 1);
  }

  value_free(&now);
  return r;
}

// The row of the type at position i of S (see the Shared values comment).
static overlap_t value_row(query_t* q, value_set_t* s, size_t i)
{
  s->row = i;
  value_item_t* x = &s->items[i];

  if((i < s->union_lo) || (i >= s->union_hi))
  {
    size_t skip_lo = (i < s->union_lo) ? s->union_lo : s->len;
    size_t skip_hi = (i < s->union_lo) ? s->union_hi : s->len;
    return value_pairs(q, s, x->type, x->derived, i + 1, skip_lo, skip_hi);
  }

  s->members_len = 0;
  size_t stamp = 0;

  for(ast_t* c = ast_child(x->type); c != NULL; c = ast_sibling(c))
  {
    if(!split_keeps(q, c, &stamp))
      continue;

    s->members = (ast_t**)grow(s->members, &s->members_cap, s->members_len,
      sizeof(ast_t*));
    s->members[s->members_len++] = c;
  }

  if(limit_hit)
    return OVERLAP_INDETERMINATE;

  return any_of(q, s->members_len, run_member, s);
}

// Whether one value can have both `a` and `b` as its types, where at least one
// of them is a type parameter or an intersection and neither is a union (see
// the Shared values comment).
static overlap_t shared_value(query_t* q, ast_t* a, ast_t* b)
{
  value_set_t s;
  overlap_t out = OVERLAP_MAYBE;

  if(!value_build(q, &s, a, b, q->derived))
  {
    out = OVERLAP_INDETERMINATE;
  } else {
    for(size_t i = 0; i < s.len; i++)
    {
      overlap_t r = value_row(q, &s, i);

      if(r == OVERLAP_NO)
      {
        out = OVERLAP_NO;
        break;
      }

      if((r == OVERLAP_INDETERMINATE) || limit_hit)
        out = OVERLAP_INDETERMINATE;

      if(limit_hit || (mark(q) > s.built))
        break;
    }
  }

  value_free(&s);
  return out;
}

static overlap_t overlap_step(query_t* q, ast_t* a, ast_t* b)
{
  token_id ia = ast_id(a);
  token_id ib = ast_id(b);

  // A value of a union is a value of one of its members. The union is split
  // before a type parameter or an intersection on the other side is replaced
  // by its types, so that each member meets all of them (see shared_value).
  if((ia == TK_UNIONTYPE) || (ib == TK_UNIONTYPE))
  {
    pairs_t p;
    pairs_init(&p);

    if(ia == TK_UNIONTYPE)
      add_split(q, &p, REL_OVERLAP, a, b, true);
    else
      add_split(q, &p, REL_OVERLAP, b, a, false);

    return any_pairs(q, &p);
  }

  if((ia == TK_ISECTTYPE) || (ib == TK_ISECTTYPE) ||
    (ia == TK_TYPEPARAMREF) || (ib == TK_TYPEPARAMREF))
    return shared_value(q, a, b);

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

    // A value of a concrete type is an instance of exactly that type, so it
    // has the other type only if that type is a supertype.
    if(is_concrete_def(da))
      return relate(q, REL_SUB, a, b);

    if(is_concrete_def(db))
      return relate(q, REL_SUB, b, a);

    // Two traits or interfaces give MAYBE without comparing their methods,
    // unless one of them is bare. A bare one and one that isn't give NO. That
    // holds only while subtype.c's can_provide_methods and
    // nominal_provides_trait make no type a subtype of two such types.
    bool bare = is_bare(a, q->opt);

    if(bare != is_bare(b, q->opt))
      return OVERLAP_NO;

    if(!bare)
      return OVERLAP_MAYBE;

    // A value has two bare types only if one is a subtype of the other. That
    // holds only while subtype.c's bare_methods_match needs the two signatures
    // to be statically equivalent.
    pairs_t p;
    pairs_init(&p);
    pairs_add(&p, REL_SUB, a, b);
    pairs_add(&p, REL_SUB, b, a);
    return any_pairs(q, &p);
  }

  return OVERLAP_MAYBE;
}

static overlap_t dispatch(query_t* q, rel_t rel, ast_t* a, ast_t* b)
{
  switch(rel)
  {
    case REL_UNIFY:
    case REL_BIND:
      return unify_step(q, rel, a, b);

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

static bucket_t* bucket_get(ctx_t* ctx, rel_t rel, bool derived,
  const void* head_a, const void* head_b)
{
  bucket_t key;
  key.rel = rel;
  key.derived = derived;
  key.head_a = head_a;
  key.head_b = head_b;
  size_t index = HASHMAP_UNKNOWN;
  bucket_t* b = overlap_buckets_get(&ctx->buckets, &key, &index);

  if(b != NULL)
    return b;

  b = POOL_ALLOC(bucket_t);
  memset(b, 0, sizeof(bucket_t));
  b->rel = rel;
  b->derived = derived;
  b->head_a = head_a;
  b->head_b = head_b;
  overlap_buckets_putindex(&ctx->buckets, b, index);
  return b;
}

static void stack_push(ctx_t* ctx, rel_t rel, bool derived, ast_t* a,
  ast_t* b, size_t size, bucket_t* bucket)
{
  ctx->frames = (frame_t*)grow(ctx->frames, &ctx->frame_cap, ctx->frame_len,
    sizeof(frame_t));
  size_t index = ctx->frame_len++;
  frame_t* f = &ctx->frames[index];
  memset(f, 0, sizeof(frame_t));
  f->rel = rel;
  f->derived = derived;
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

// Sets e's read set to what the frame f read, with the current versions.
static void copy_reads(memo_entry_t* e, frame_t* f)
{
  e->reads = NULL;
  e->count = (f->reads == NULL) ? 0 : overlap_reads_size(f->reads);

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

static void memo_put(query_t* q, size_t hash, frame_t* f, overlap_t result,
  bool with_deps)
{
  ctx_t* ctx = q->ctx;
  memo_entry_t key;
  memset(&key, 0, sizeof(memo_entry_t));
  key.hash = hash;
  key.rel = f->rel;
  key.derived = f->derived;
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
    e->derived = f->derived;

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
  e->outside_only = f->outside_only && (result != OVERLAP_NO);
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

  copy_reads(e, f);
}

// Whether a remembered result holds here, in the current state and stack.
// Every part of the read set is checked.
static bool memo_valid(query_t* q, memo_entry_t* e)
{
  ctx_t* ctx = q->ctx;

  if(e->outside_only && (q->alternatives > 0))
  {
    // An acyclic query has no such entry, so it would use the result.
    q->differs = true;
    return false;
  }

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
// A result depends on the pair, on the state of the classes it read, on
// whether an alternative is in progress, and, through revisits and the guard,
// on the frames in progress. A frame's read set holds the link of every
// union-find node on every find path that it or a frame inside it walked, the
// bindings of every class whose bindings they used, and the read sets of the
// remembered results they used. An entry stores the version that each part it
// read had when the frame finished, and it is used again only while every one
// of those versions is unchanged, so the classes it read are in the same
// state.
//
// A frame also records whether its result holds only outside of the
// alternatives of disjunctions, because it leaves a pair of linked classes to
// the steps that gave them their bindings (see unify_linked). Such an entry
// isn't used inside an alternative. A NO always holds. An entry made inside an
// alternative holds outside too: inside, unify_linked relates more pairs, and
// each of them holds in every solution.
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
//   on that frame's own frames and on what that frame read.
//
// Neither kind of entry can turn a result into a false NO: a NO entry is a
// proof wherever it is used, and the other entries hold no NO. A result found
// in one stack can still differ from the result a recomputation in another
// stack would find, because more frames in progress mean more revisits and
// guard stops, which only make a result more permissive. So on expansive
// cycles the order in which the engine meets pairs can decide between NO and
// INDETERMINATE, or between MAYBE and INDETERMINATE; both are sound. That
// order comes from the canonical form of the query's types, which follows
// the order in which they were written only as the Keys comment says.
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

// Makes e, whose deepest frame is f at `depth`, rest on f's own frames
// instead, and on what f read, which includes what e read. False if something
// that e read has changed, as when e was made in an alternative that has
// ended. Then e can't be used again.
static bool promote(ctx_t* ctx, memo_entry_t* e, frame_t* f, size_t depth)
{
  pony_assert(e->deps[e->dep_count - 1].index == depth);

  // Counts the whole read set at once, so the count doesn't depend on the
  // order of the reads.
  tick_n(&validation_count, e->count);

  for(size_t i = 0; i < e->count; i++)
  {
    size_t index = HASHMAP_UNKNOWN;
    pony_assert((f->reads != NULL) &&
      (overlap_reads_get(f->reads, e->reads[i].key, &index) != NULL));
    (void)index;

    if(key_version(e->reads[i].key) != e->reads[i].version)
      return false;
  }

  if(e->reads != NULL)
    ponyint_pool_free_size(e->count * sizeof(read_t), e->reads);

  copy_reads(e, f);
  pony_assert(!e->outside_only || f->outside_only);
  e->outside_only = f->outside_only;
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

  return true;
}

// Settles the remembered results that rest on the frame f at `depth`, which is
// ending. They hold only while f is in progress, so each is freed, unless f
// ended with MAYBE or INDETERMINATE and the trail where it started, and no
// limit stopped the query. When f ended that way, f itself holds wherever its
// own frames are in progress and what it read hasn't changed. So does each
// result that rests on f, which then rests on f's frames and reads instead.
// None of these results is NO, so this can't make a result a false NO. An
// entry is also freed if something that it read has changed.
static void settle_dependents(ctx_t* ctx, frame_t* f, size_t depth,
  bool promotes)
{
  while(f->dependents_len > 0)
  {
    memo_entry_t* e = f->dependents[--f->dependents_len];
    e->list_frame = NO_FRAME;

    if(promotes && promote(ctx, e, f, depth))
      continue;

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

  if(f->outside_only)
    parent->outside_only = true;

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

static bool same_pair(rel_t rel, bool derived, frame_t* f, ast_t* a,
  ast_t* b)
{
  if(f->derived != derived)
    return false;

  if(type_same_tree(f->a, a) && type_same_tree(f->b, b))
    return true;

  return is_unify(rel) && type_same_tree(f->a, b) &&
    type_same_tree(f->b, a);
}

// The type with the aliases at its head unfolded, and the viewpoints there that
// viewpoint_can_open allows, or NULL if an unfold fails. Unlike norm, this
// keeps every other arrow, whose capability depends on its left side.
static ast_t* unfold_head(query_t* q, ast_t* t)
{
  while((t != NULL) && ((ast_id(t) == TK_TYPEALIASREF) ||
    viewpoint_can_open(t)))
    t = unfold(q, t, NULL);

  return t;
}

// The capabilities that `t` can have, without a `^`, or CAPSET_ANY if they
// aren't known.
static capset_t known_caps(query_t* q, ast_t* t)
{
  t = unfold_head(q, t);

  if(t == NULL)
    return CAPSET_ANY;

  if(ast_id(t) == TK_NOMINAL)
  {
    token_id cap = type_cap(t);
    token_id eph = type_eph(t);

    if((cap == TK_NONE) || is_cap_set(cap))
      return CAPSET_ANY;

    return capset_of(cap, (eph == TK_EPHEMERAL) ? TK_NONE : eph);
  }

  if(ast_id(t) != TK_ARROW)
    return CAPSET_ANY;

  ast_t* left = ast_child(t);
  token_id views[CAP_SPLIT_MAX];
  token_id view_ephs[CAP_SPLIT_MAX];
  int view_count = 0;

  if(ast_id(left) == TK_THISTYPE)
  {
    views[0] = TK_REF;
    views[1] = TK_VAL;
    views[2] = TK_BOX;
    view_ephs[0] = TK_NONE;
    view_ephs[1] = TK_NONE;
    view_ephs[2] = TK_NONE;
    view_count = 3;
  } else if(ast_is_dispatch_this(left)) {
    if(!viewpoint_possible_caps(left, views, view_ephs, &view_count, q->opt) ||
      (view_count == 0))
      return CAPSET_ANY;
  } else {
    return CAPSET_ANY;
  }

  capset_t right = known_caps(q, ast_childidx(t, 1));

  if(right == CAPSET_ANY)
    return CAPSET_ANY;

  cap_member_t members[CAP_MEMBERS_MAX];
  int count = capset_members(right, members);
  capset_t result = 0;

  for(int i = 0; i < view_count; i++)
  {
    for(int k = 0; k < count; k++)
    {
      token_id cap = members[k].cap;
      token_id eph = members[k].eph;

      if(!cap_view_upper(views[i], view_ephs[i], &cap, &eph))
        return CAPSET_ANY;

      result |= capset_of(cap, (eph == TK_EPHEMERAL) ? TK_NONE : eph);
    }
  }

  return result;
}

// `r` is the result of unifying the type arguments `a` and `b`, which ignores
// their own capabilities. This compares those too: two type arguments are the
// same type only if their capabilities are the same. An iso^ and an iso differ
// too, but only a pair of closed types is compared for that. `a` and `b` must
// be the types as they were before norm, which drops the arrow of a B->C iso:
// that type's capability depends on B.
static overlap_t unify_caps(query_t* q, ast_t* a, ast_t* b, overlap_t r)
{
  if(r == OVERLAP_NO)
    return r;

  if((known_caps(q, a) & known_caps(q, b)) == 0)
    return OVERLAP_NO;

  if(q->derived || type_same_tree(a, b) || !closed(q, a) || !closed(q, b))
    return r;

  if(!tick_n(&step_count, CLOSED_PAIR_COST))
    return OVERLAP_INDETERMINATE;

  bool stopped = false;

  if(is_eqtype_exact_noting_guard(a, b, &stopped, q->opt))
    return r;

  return stopped ? OVERLAP_INDETERMINATE : OVERLAP_NO;
}

static overlap_t relate(query_t* q, rel_t rel, ast_t* a, ast_t* b)
{
  if(!tick(&step_count))
    return OVERLAP_INDETERMINATE;

  if((a == NULL) || (b == NULL))
    return OVERLAP_MAYBE;

  // libponyc keeps pony_assert in release builds, and this check walks both
  // trees on every step, so only a debug build makes it.
#ifndef PONY_NDEBUG
  check_state_t state;
  overlap_keys_t* keys = check_begin(q, &state);
  pony_assert(canonical(keys, a) && canonical(keys, b));
  check_end(&state);
#endif

  if(q->closed)
  {
    ast_t* na = norm(q, a);
    ast_t* nb = norm(q, b);

    if((na == NULL) || (nb == NULL))
      return OVERLAP_MAYBE;

    if(!depth_enter())
      return OVERLAP_INDETERMINATE;

    overlap_t r = dispatch(q, rel, na, nb);
    depth_count--;
    return r;
  }

  ctx_t* ctx = ctx_get(q);
  size_t size = type_size(a) + type_size(b);

  // Hashing the pair, and comparing it with a remembered pair, take time in
  // proportion to its size.
  if(!tick_n(&node_count, size))
    return OVERLAP_INDETERMINATE;

  bool derived = q->derived;
  size_t hash = pair_hash(q, rel, derived, a, b);
  memo_entry_t key;
  memset(&key, 0, sizeof(memo_entry_t));
  key.hash = hash;
  key.rel = rel;
  key.derived = derived;
  key.a = a;
  key.b = b;
  key.query = q;
  size_t index = HASHMAP_UNKNOWN;
  memo_entry_t* e = overlap_memo_get(&ctx->memo, &key, &index);

  if(e != NULL)
  {
    bool valid = memo_valid(q, e);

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

      if(e->outside_only)
      {
        pony_assert(ctx->frame_len > 0);
        ctx->frames[ctx->frame_len - 1].outside_only = true;
      }

      return e->result;
    }
  }

  ast_t* na = norm(q, a);
  ast_t* nb = norm(q, b);

  if((na == NULL) || (nb == NULL))
    return OVERLAP_MAYBE;

  bucket_t* bucket = bucket_get(ctx, rel, derived, head_of(na), head_of(nb));

  // A revisit assumes the pair holds. The frames above the revisited one now
  // rest on that assumption.
  size_t smaller = 0;

  for(size_t i = 0; i < bucket->len; i++)
  {
    if(!tick(&scan_count))
      return OVERLAP_INDETERMINATE;

    size_t idx = bucket->frames[i];

    // Only a pair of the same size can be the same pair, and comparing two
    // pairs takes time in proportion to their size, so such a frame counts
    // as that many frames examined.
    if(ctx->frames[idx].size != size)
    {
      if(ctx->frames[idx].size < size)
        smaller++;

      continue;
    }

    if(!tick_n(&scan_count, size - 1))
      return OVERLAP_INDETERMINATE;

    if(same_pair(rel, derived, &ctx->frames[idx], a, b))
    {
      depend(ctx, idx);
      return OVERLAP_MAYBE;
    }
  }

  if(!depth_enter())
    return OVERLAP_INDETERMINATE;

  stack_push(ctx, rel, derived, a, b, size, bucket);

  bool nominals = (ast_id(na) == TK_NOMINAL) && (ast_id(nb) == TK_NOMINAL);
  bool only_typeargs = nominals && !q->acyclic && (nominal_def(na) != NULL) &&
    (nominal_def(na) == nominal_def(nb)) && !is_interface(na);
  bool expands = (nominals && !only_typeargs) ||
    ((rel == REL_SUB) && (ast_id(na) == TK_ISECTTYPE) && is_interface(nb));

  overlap_t r;

  // The guard would stop this step in an acyclic query (see guard_trips).
  if(only_typeargs && (smaller >= GUARD_LIMIT))
    q->differs = true;

  if(expands && guard_trips(ctx))
    r = OVERLAP_INDETERMINATE;
  else
    r = dispatch(q, rel, na, nb);

  if(rel == REL_UNIFY)
    r = unify_caps(q, a, b, r);

  stack_pop(q, hash, r);
  depth_count--;
  return r;
}

// Runs a query with a budget of its own, or, if it runs `inside` another one,
// with what that one has left. Sets *differs to whether it did something that an
// acyclic query wouldn't.
static overlap_t run_query(ast_t* a, ast_t* b, pass_opt_t* opt,
  bool acyclic, bool inside, bool* differs)
{
  limit_hit = false;

  if(!inside)
    active_limit = counts_total() + (((work_limit != 0) &&
      (work_limit < OVERLAP_BUDGET)) ? work_limit : OVERLAP_BUDGET);

  size_t depth = depth_count;

  query_t q;
  memset(&q, 0, sizeof(query_t));
  q.opt = opt;
  q.acyclic = acyclic;
  note_narrowings(&q, a);
  note_narrowings(&q, b);
  note_named_typeparams(&q, a);
  note_named_typeparams(&q, b);
  ast_t* sa = counted_canon(&q, a);
  ast_t* sb = counted_canon(&q, b);

  // REL_OVERLAP is symmetric, so the query starts with the lower type first,
  // and the order of the arguments doesn't change the work.
  if((sa != NULL) && (sb != NULL) && (cmp_type(query_keys(&q), sa, sb) > 0))
  {
    ast_t* t = sa;
    sa = sb;
    sb = t;
  }

  q.closed = (sa != NULL) && (sb != NULL) && closed(&q, sa) && closed(&q, sb);

  // The query runs as the one conjunct of all_of, for the reason any_of gives.
  pairs_t p;
  pairs_init(&p);
  pairs_add(&p, REL_OVERLAP, sa, sb);
  overlap_t r = all_pairs(&q, &p);

  if(limit_hit)
    r = OVERLAP_INDETERMINATE;

  pony_assert(depth_count == depth);
  *differs = q.differs;
  query_free(&q);
  return r;
}

// Runs the one or two queries of a call. See run_query for `inside`.
static overlap_t run_queries(ast_t* a, ast_t* b, pass_opt_t* opt, bool inside)
{
  bool differs;
  overlap_t r = run_query(a, b, opt, false, inside, &differs);

  // The steps that an acyclic query leaves out can give more proofs, but they
  // can also hide one. They can use up a limit before the query reaches the
  // part that rules out the pair. They can also make a later binding
  // recursive, and unify_var can then leave it out. An acyclic query can still
  // find such a proof, and a NO is a proof in both.
  if((r != OVERLAP_NO) && differs)
  {
    bool hit = limit_hit;

    if(run_query(a, b, opt, true, inside, &differs) == OVERLAP_NO)
      r = OVERLAP_NO;

    // A MAYBE comes from a first run that no limit stopped.
    limit_hit = hit || (limit_hit && (r == OVERLAP_INDETERMINATE));
  }

  return r;
}

overlap_t could_overlap(ast_t* a, ast_t* b, pass_opt_t* opt)
{
  // A check in subtype.c that a query starts can simplify an `iftype` guard,
  // and guard.c calls could_overlap for that.
  if(query_running)
  {
    bool outer_hit = limit_hit;
    overlap_t r = run_queries(a, b, opt, true);

    // With more budget and depth left, the same pair can have an answer.
    if((r == OVERLAP_INDETERMINATE) && limit_hit)
      subtype_note_context_stop();

    limit_hit = outer_hit;
    return r;
  }

  query_running = true;
  counts_clear();
  overlap_t r = run_queries(a, b, opt, false);
  query_running = false;
  return r;
}

const char* overlap_package_key(ast_t* module, pass_opt_t* opt)
{
  def_key_t name;
  memset(&name, 0, sizeof(def_key_t));
  key_package_name(&name, module);
  char* buf = (char*)ponyint_pool_alloc_size(name.len + 1);

  if(name.len > 0)
    memcpy(buf, name.bytes, name.len);

  buf[name.len] = '\0';

  if(name.bytes != NULL)
    ponyint_pool_free_size(name.cap, name.bytes);

  return stringtab_consume(opt->strtab, buf, name.len + 1);
}

int overlap_cmp_type(ast_t* a, ast_t* b, pass_opt_t* opt)
{
  pony_assert(!query_running);

  // Building keys can set limit_hit, which overlap_limit_hit reports for the
  // last call.
  bool hit = limit_hit;
  query_t q;
  memset(&q, 0, sizeof(query_t));
  q.opt = opt;
  size_t cost = 0;
  ast_t* ca = canon_copy(&q, a, &cost);
  ast_t* cb = canon_copy(&q, b, &cost);
  int c = cmp_type(query_keys(&q), ca, cb);
  query_free(&q);
  limit_hit = hit;
  return c;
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

bool overlap_out_of_budget(void)
{
  return query_running && (counts_total() > active_limit);
}
