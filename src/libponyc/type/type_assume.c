#include "type_assume.h"
#include "viewpoint.h"
#include "cap.h"
#include "typeparam.h"
#include "../ast/ast.h"
#include "../ast/token.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <limits.h>
#include <string.h>


// One entry on the assumption stack. The stored ASTs are raw pointers
// into caller-owned AST trees; the caller is contractually required to
// keep them alive until the matching type_assume_leave returns. See the
// API docstring in type_assume.h for the full lifetime contract.
typedef struct
{
  ast_t* a;
  ast_t* b;  // NULL for single-argument operations
  int tag;   // The caller's context for the assumption; see type_assume.h.
  int rests_on; // For a proven pair; see type_assume_leave_proven.

  // The hashes of a and b, once hash_entry has set them. The named ones
  // include which type parameters a and b name.
  bool hashed;
  uint64_t hash_a;
  uint64_t hash_b;
  uint64_t named_a;
  uint64_t named_b;
} assume_entry_t;


// Per-op assumption stack. Grow-and-keep: the buffer's capacity is
// preserved between top-level subtype-machinery calls so subsequent
// calls reuse the allocation. The stack is logically empty between
// top-level entries (every push pairs with a pop), but the buffer
// stays for the lifetime of the thread.
typedef struct
{
  assume_entry_t* entries;
  size_t len;
  size_t cap;
} assume_stack_t;


static __pony_thread_local assume_stack_t assume_stacks[TYPE_ASSUME_OP_COUNT];

// Per-op pairs proven, and pairs refuted, during the current top-level check.
// Unlike the stack, these entries own copies of their ASTs.
static __pony_thread_local assume_stack_t proven_stacks[TYPE_ASSUME_OP_COUNT];
static __pony_thread_local assume_stack_t refuted_stacks[TYPE_ASSUME_OP_COUNT];

// A chain of checks whose types differ only in which copies of the same type
// parameters they name can go past the limit that type_assume_drifts has. It
// can be long, and each union member or method on the way can start another.
// The bounds of the copies can also grow, and then each step can take twice as
// long as the last one. So CHAIN_LIMIT bounds how many checks with different
// types can be in progress, and one top-level check can make EXTRA_CHECKS
// checks past the limit, and none once its guard searches have looked at
// GUARD_SEARCHES pairs.
#define CHAIN_LIMIT 32
#define EXTRA_CHECKS 300
#define GUARD_SEARCHES 20000

// The limits when `larger` is set. The type checker counts types that differ
// only in copies as one. With type arguments in place of the type parameters
// they're different types, and a method that reorders three type parameters can
// have twelve of them in progress. So the number of different types only has
// LARGER_CHAIN_LIMIT.
//
// Types that get larger at each step would use too much memory before that.
// LARGER_GROWTH is how many times larger than the first one a type can get. If
// type arguments only change places, that is at most the number of type
// parameters.
//
// Reach also compares types that the program never converts, and those can
// start new chains at each step, so LARGER_EXTRA_CHECKS limits the number of
// checks too. A type that is n times as large as the first one counts n times.
//
// A conversion that the type checker accepts can still go past these limits,
// and then the program crashes (#7654). An interface with ten type parameters
// where each of ten methods changes another one is enough.
#define LARGER_CHAIN_LIMIT 100
#define LARGER_EXTRA_CHECKS 1000
#define LARGER_GROWTH 64

// The checks past the limit that the current top-level check has made.
static __pony_thread_local size_t extra_checks[TYPE_ASSUME_OP_COUNT];

// The pairs that the guard searches of the current top-level check looked at.
static __pony_thread_local size_t guard_searches[TYPE_ASSUME_OP_COUNT];


static bool assume_same_type(ast_t* a, ast_t* b, void* env)
{
  (void)env;
  return type_assume_same(a, b, true);
}


static bool same_type(ast_t* query, ast_t* stored, bool caps, bool sources);

// The type parameters that the outermost subtype check names, also through
// their constraints, and the definitions whose constraints were looked at for
// that. Valid while in_scope_known is set.
static __pony_thread_local astlist_t* in_scope = NULL;
static __pony_thread_local astlist_t* in_scope_seen = NULL;
static __pony_thread_local bool in_scope_known = false;

static void forget_in_scope()
{
  astlist_free(in_scope);
  astlist_free(in_scope_seen);
  in_scope = NULL;
  in_scope_seen = NULL;
  in_scope_known = false;
}

static void add_in_scope(ast_t* type)
{
  if((ast_id(type) == TK_TYPEPARAMREF) && (ast_data(type) != NULL))
  {
    // A guard can give a type parameter another constraint than its root has.
    ast_t* def = (ast_t*)ast_data(type);
    ast_t* root = typeparam_root(def);

    if(!astlist_find(in_scope, root))
      in_scope = astlist_push(in_scope, root);

    if(!astlist_find(in_scope_seen, def))
    {
      in_scope_seen = astlist_push(in_scope_seen, def);
      add_in_scope(ast_childidx(def, 1));
    }
  }

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
    add_in_scope(c);
}

// Whether each member of the union or intersection `a` is the same as some
// member of `b`, and each member of `b` the same as some member of `a`. A
// member of `a` is compared with the member of `b` at the same position
// first, and only the members of `b` that no member of `a` matched are
// looked for in `a`, so two unions with their members in the same order are
// compared once each, however deeply they nest.
static bool members_same(ast_t* a, ast_t* b, bool caps, bool sources)
{
  size_t b_count = ast_childcount(b);
  bool local[32];
  size_t size = b_count * sizeof(bool);
  bool* matched = (b_count <= 32) ? local :
    (bool*)ponyint_pool_alloc_size(size);
  memset(matched, 0, size);

  bool ok = true;
  ast_t* b_at = ast_child(b);
  size_t at = 0;

  for(ast_t* a_child = ast_child(a);
    ok && (a_child != NULL);
    a_child = ast_sibling(a_child))
  {
    bool found = (b_at != NULL) && same_type(a_child, b_at, caps, sources);

    if(found)
      matched[at] = true;

    size_t index = 0;

    for(ast_t* b_child = ast_child(b);
      !found && (b_child != NULL);
      b_child = ast_sibling(b_child), index++)
    {
      if((b_child != b_at) && same_type(a_child, b_child, caps, sources))
      {
        found = true;
        matched[index] = true;
      }
    }

    ok = found;

    if(b_at != NULL)
    {
      b_at = ast_sibling(b_at);
      at++;
    }
  }

  size_t index = 0;

  for(ast_t* b_child = ast_child(b);
    ok && (b_child != NULL);
    b_child = ast_sibling(b_child), index++)
  {
    if(matched[index])
      continue;

    bool found = false;

    for(ast_t* a_child = ast_child(a);
      !found && (a_child != NULL);
      a_child = ast_sibling(a_child))
    {
      found = same_type(b_child, a_child, caps, sources);
    }

    ok = found;
  }

  if(matched != local)
    ponyint_pool_free_size(size, matched);

  return ok;
}


// The capability comparison follows the subtype cache's fingerprint
// (subtype_cache.c, fingerprint_node): if the two differ, a cycle can close on
// an assumption whose answer differs from the query's. Without `caps`, a type
// parameter's recorded changes still count, so the types that match one query
// that way are finitely many, up to repeated union and intersection members:
// drift_count relies on that. Two types that are the same here have the same
// structure_hash.
//
// With `sources` and without `caps`, references to one type parameter or to
// copies of it are the same, whatever their recorded changes. One that the
// outermost check names (type_assume_in_scope) is the same only as itself.
//
// Structural comparison never re-enters the subtype machinery, as semantic
// equivalence (is_eqtype) would on every type argument.
static bool same_type(ast_t* query, ast_t* stored, bool caps, bool sources)
{
  if((query == NULL) || (stored == NULL))
    return query == stored;

  pony_assert(!caps || !sources);

  token_id qid = ast_id(query);
  if(qid != ast_id(stored))
    return false;

  switch(qid)
  {
    case TK_NONE:
      return true;

    case TK_NOMINAL:
    case TK_TYPEALIASREF:
    {
      if(ast_data(query) != ast_data(stored))
        return false;

      if(caps)
      {
        token_id q_cap = (qid == TK_NOMINAL) ? type_cap(query) :
          type_start_cap(query);
        token_id s_cap = (qid == TK_NOMINAL) ? type_cap(stored) :
          type_start_cap(stored);

        if((q_cap != s_cap) || (type_eph(query) != type_eph(stored)) ||
          !cap_series_equal(query, stored))
          return false;
      }

      // typeargs at index 2 for TK_NOMINAL, index 1 for TK_TYPEALIASREF
      size_t idx = (qid == TK_NOMINAL) ? 2 : 1;
      ast_t* q_arg = ast_child(ast_childidx(query, idx));
      ast_t* s_arg = ast_child(ast_childidx(stored, idx));

      while((q_arg != NULL) && (s_arg != NULL))
      {
        if(!same_type(q_arg, s_arg, caps, sources))
          return false;

        q_arg = ast_sibling(q_arg);
        s_arg = ast_sibling(s_arg);
      }

      return (q_arg == NULL) && (s_arg == NULL);
    }

    case TK_TYPEPARAMREF:
      if(sources)
      {
        ast_t* q_def = typeparam_root((ast_t*)ast_data(query));
        ast_t* s_def = typeparam_root((ast_t*)ast_data(stored));

        return (q_def == s_def) ||
          ((typeparam_source(q_def) == typeparam_source(s_def)) &&
          !type_assume_in_scope(q_def) && !type_assume_in_scope(s_def));
      }

      if(ast_data(query) != ast_data(stored))
        return false;

      if(caps && ((type_start_cap(query) != type_start_cap(stored)) ||
        (type_eph(query) != type_eph(stored))))
        return false;

      return cap_series_equal(query, stored);

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      // The order of a union's or an intersection's members doesn't change
      // the type, so each member of one has to be the same as some member
      // of the other.
      return members_same(query, stored, caps, sources);

    case TK_TUPLETYPE:
    case TK_TYPEARGS:
    {
      ast_t* q_child = ast_child(query);
      ast_t* s_child = ast_child(stored);

      while((q_child != NULL) && (s_child != NULL))
      {
        if(!same_type(q_child, s_child, caps, sources))
          return false;

        q_child = ast_sibling(q_child);
        s_child = ast_sibling(s_child);
      }

      return (q_child == NULL) && (s_child == NULL);
    }

    case TK_ARROW:
    {
      if(caps && !viewpoint_arrow_same_marks(query, stored, assume_same_type,
        NULL))
        return false;

      ast_t* q_lhs = ast_child(query);
      ast_t* q_rhs = ast_sibling(q_lhs);
      ast_t* s_lhs = ast_child(stored);
      ast_t* s_rhs = ast_sibling(s_lhs);

      return same_type(q_lhs, s_lhs, caps, sources)
        && same_type(q_rhs, s_rhs, caps, sources);
    }

    // Capability and viewpoint leaves. They appear as the LHS of a
    // TK_ARROW, where two arrows with matching LHS caps and matching
    // RHS types are the same assumption. Two leaf nodes of the same
    // kind have no children to compare further, so kind equality
    // (already established by the qid check above) is the answer.
    case TK_ISO:
    case TK_TRN:
    case TK_REF:
    case TK_VAL:
    case TK_BOX:
    case TK_TAG:
    case TK_CAP_READ:
    case TK_CAP_SEND:
    case TK_CAP_SHARE:
    case TK_CAP_ALIAS:
    case TK_CAP_ANY:
    case TK_THISTYPE:
      return true;

    default:
      return false;
  }
}


bool type_assume_same(ast_t* query, ast_t* stored, bool caps)
{
  return same_type(query, stored, caps, false);
}


static uint64_t mix(uint64_t hash, uint64_t value)
{
  hash = (hash ^ value) * 0x9E3779B97F4A7C15;
  return hash ^ (hash >> 32);
}


// A hash of a type without its capabilities. Two types that type_assume_same
// treats as the same, with or without `caps`, have the same hash. `hash_ref`
// gives the hash of each type parameter reference. If it's NULL, two types that
// differ in which type parameters they name have the same hash too.
static uint64_t structure_hash(ast_t* type, type_assume_hash_ref_t* hash_ref,
  void* arg)
{
  token_id id = ast_id(type);
  uint64_t hash = mix(1, (uint64_t)id);

  switch(id)
  {
    case TK_NOMINAL:
    case TK_TYPEALIASREF:
      hash = mix(hash, (uint64_t)(uintptr_t)ast_data(type));
      return mix(hash,
        structure_hash(ast_childidx(type, (id == TK_NOMINAL) ? 2 : 1),
          hash_ref, arg));

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      // The order of the members and repeated members make no difference.
      uint64_t low = UINT64_MAX;
      uint64_t high = 0;

      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      {
        uint64_t member = structure_hash(c, hash_ref, arg);
        low = (member < low) ? member : low;
        high = (member > high) ? member : high;
      }

      return mix(mix(hash, low), high);
    }

    case TK_TUPLETYPE:
    case TK_TYPEARGS:
      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
        hash = mix(hash, structure_hash(c, hash_ref, arg));

      return hash;

    case TK_ARROW:
    {
      ast_t* left = ast_child(type);
      return mix(mix(hash, structure_hash(left, hash_ref, arg)),
        structure_hash(ast_sibling(left), hash_ref, arg));
    }

    case TK_TYPEPARAMREF:
      return (hash_ref != NULL) ? mix(hash, hash_ref(type, arg)) : hash;

    default:
      return hash;
  }
}


static uint64_t hash_ref_by_name(ast_t* ref, void* arg)
{
  (void)arg;
  return (uint64_t)(uintptr_t)ast_data(ref);
}


uint64_t type_assume_hash(ast_t* type, type_assume_hash_ref_t* hash_ref,
  void* arg)
{
  pony_assert(type != NULL);
  return structure_hash(type, (hash_ref != NULL) ? hash_ref : hash_ref_by_name,
    arg);
}


static void hash_entry(assume_entry_t* entry)
{
  if(entry->hashed)
    return;

  entry->hash_a = structure_hash(entry->a, NULL, NULL);
  entry->named_a = type_assume_hash(entry->a, NULL, NULL);

  if(entry->b != NULL)
  {
    entry->hash_b = structure_hash(entry->b, NULL, NULL);
    entry->named_b = type_assume_hash(entry->b, NULL, NULL);
  }

  entry->hashed = true;
}


// Whether the types in two entries have the same hashes. Deep types often
// differ only at their innermost arguments, so a comparison takes long to find
// that out.
static bool same_hashes(assume_entry_t* x, assume_entry_t* y)
{
  if((ast_id(x->a) != ast_id(y->a)) || (ast_data(x->a) != ast_data(y->a) &&
    (ast_id(x->a) == TK_NOMINAL)))
    return false;

  hash_entry(x);
  hash_entry(y);
  return (x->hash_a == y->hash_a) && (x->hash_b == y->hash_b);
}


// Append a copy of `entry` to `stack`, growing the buffer if needed.
static void push_entry(assume_stack_t* stack, const assume_entry_t* entry)
{
  pony_assert(entry->a != NULL);

  if((stack == &assume_stacks[TYPE_ASSUME_SUBTYPE]) && (stack->len == 0))
    forget_in_scope();

  if(stack->len == stack->cap)
  {
    size_t new_cap = (stack->cap == 0) ? 8 : (stack->cap * 2);
    size_t old_size = stack->cap * sizeof(assume_entry_t);
    size_t new_size = new_cap * sizeof(assume_entry_t);
    stack->entries = (assume_entry_t*)ponyint_pool_realloc_size(
      old_size, new_size, stack->entries);
    stack->cap = new_cap;
  }

  stack->entries[stack->len] = *entry;
  stack->len++;
}


// Push a pair whose types outlive the ones in `entry`.
static void push_copy(assume_stack_t* stack, const assume_entry_t* entry,
  int tag, int rests_on)
{
  assume_entry_t copy = *entry;
  copy.a = ast_dup(entry->a);
  copy.b = (entry->b != NULL) ? ast_dup(entry->b) : NULL;
  copy.tag = tag;
  copy.rests_on = rests_on;
  push_entry(stack, &copy);
}


// Whether `entry`, whatever its tag, answers `query`.
static bool entry_answers(assume_entry_t* entry, assume_entry_t* query,
  type_assume_implies_t implies)
{
  if(!same_hashes(entry, query))
    return false;

  return ((query->named_a == entry->named_a) &&
    (query->named_b == entry->named_b) &&
    type_assume_same(query->a, entry->a, true) &&
    type_assume_same(query->b, entry->b, true)) ||
    ((implies != NULL) && (query->b != NULL) && (entry->b != NULL) &&
      implies(query->a, query->b, entry->a, entry->b, entry->tag));
}


static bool is_refuted(type_assume_op_t op, assume_entry_t* query,
  int refute_tag)
{
  assume_stack_t* refuted = &refuted_stacks[op];

  if(refuted->len > 0)
    hash_entry(query);

  // There can be many of these, so don't look at a type before its hash.
  for(size_t i = 0; i < refuted->len; i++)
  {
    assume_entry_t* entry = &refuted->entries[i];
    hash_entry(entry);

    if((entry->named_a == query->named_a) &&
      (entry->named_b == query->named_b) && (entry->tag == refute_tag) &&
      entry_answers(entry, query, NULL))
      return true;
  }

  return false;
}


int type_assume_enter_tagged(type_assume_op_t op, ast_t* a, ast_t* b,
  int tag, type_assume_implies_t implies, bool use_refuted, int refute_tag,
  size_t min_proven_rests_on, int* rests_on)
{
  pony_assert(op < TYPE_ASSUME_OP_COUNT);
  pony_assert(a != NULL);

  // Walk existing entries first; if any implies the query, the caller is on
  // a cycle and we return its index without pushing. Matching never
  // re-enters the subtype machinery, so walking before pushing is safe.
  assume_entry_t query = {a, b, tag, 0, false, 0, 0, 0, 0};
  assume_stack_t* stack = &assume_stacks[op];
  for(size_t i = 0; i < stack->len; i++)
  {
    if((stack->entries[i].tag == tag) &&
      entry_answers(&stack->entries[i], &query, implies))
      return (int)i;
  }

  assume_stack_t* proven = &proven_stacks[op];
  for(size_t i = 0; i < proven->len; i++)
  {
    if((proven->entries[i].rests_on < (int)min_proven_rests_on) ||
      (proven->entries[i].tag != tag))
      continue;

    if(entry_answers(&proven->entries[i], &query, implies))
    {
      if(rests_on != NULL)
        *rests_on = proven->entries[i].rests_on;

      return TYPE_ASSUME_PROVEN;
    }
  }

  if(use_refuted && is_refuted(op, &query, refute_tag))
    return TYPE_ASSUME_REFUTED;

  push_entry(stack, &query);
  return -1;
}


bool type_assume_refuted(type_assume_op_t op, ast_t* a, ast_t* b,
  int refute_tag)
{
  pony_assert(op < TYPE_ASSUME_OP_COUNT);

  assume_entry_t query = {a, b, 0, 0, false, 0, 0, 0, 0};
  return is_refuted(op, &query, refute_tag);
}


bool type_assume_hits_below_floor(type_assume_op_t op, ast_t* a, ast_t* b,
  size_t floor, type_assume_implies_t implies)
{
  pony_assert(op < TYPE_ASSUME_OP_COUNT);
  pony_assert(a != NULL);

  assume_stack_t* stack = &assume_stacks[op];
  size_t limit = (floor < stack->len) ? floor : stack->len;

  assume_entry_t query = {a, b, 0, 0, false, 0, 0, 0, 0};

  for(size_t i = 0; i < limit; i++)
  {
    if(entry_answers(&stack->entries[i], &query, implies))
      return true;
  }

  return false;
}


void type_assume_leave_refuted(type_assume_op_t op, int refute_tag)
{
  pony_assert(op < TYPE_ASSUME_OP_COUNT);
  assume_stack_t* stack = &assume_stacks[op];
  pony_assert(stack->len > 0);

  stack->len--;
  assume_entry_t* entry = &stack->entries[stack->len];
  push_copy(&refuted_stacks[op], entry, refute_tag, 0);
}


void type_assume_check_reset(type_assume_op_t op)
{
  pony_assert(op < TYPE_ASSUME_OP_COUNT);
  type_assume_proven_rollback(op, 0);
  extra_checks[op] = 0;
  guard_searches[op] = 0;

  assume_stack_t* refuted = &refuted_stacks[op];

  while(refuted->len > 0)
  {
    refuted->len--;
    ast_free_unattached(refuted->entries[refuted->len].a);
    ast_free_unattached(refuted->entries[refuted->len].b);
  }
}


void type_assume_leave_proven(type_assume_op_t op, int rests_on)
{
  pony_assert(op < TYPE_ASSUME_OP_COUNT);
  assume_stack_t* stack = &assume_stacks[op];
  pony_assert(stack->len > 0);

  stack->len--;
  assume_entry_t* entry = &stack->entries[stack->len];
  push_copy(&proven_stacks[op], entry, entry->tag, rests_on);
}


size_t type_assume_proven_mark(type_assume_op_t op)
{
  pony_assert(op < TYPE_ASSUME_OP_COUNT);
  return proven_stacks[op].len;
}


void type_assume_proven_settle(type_assume_op_t op, size_t mark, int depth,
  int rests_on)
{
  pony_assert(op < TYPE_ASSUME_OP_COUNT);
  assume_stack_t* proven = &proven_stacks[op];
  pony_assert(mark <= proven->len);

  for(size_t i = mark; i < proven->len; i++)
  {
    int entry_rests_on = proven->entries[i].rests_on;

    if((entry_rests_on != INT_MAX) && (entry_rests_on >= depth))
      proven->entries[i].rests_on = rests_on;
  }
}


void type_assume_proven_rollback(type_assume_op_t op, size_t mark)
{
  pony_assert(op < TYPE_ASSUME_OP_COUNT);
  assume_stack_t* proven = &proven_stacks[op];
  pony_assert(mark <= proven->len);

  while(proven->len > mark)
  {
    proven->len--;
    ast_free_unattached(proven->entries[proven->len].a);
    ast_free_unattached(proven->entries[proven->len].b);
  }
}


bool type_assume_enter(type_assume_op_t op, ast_t* a, ast_t* b)
{
  return type_assume_enter_tagged(op, a, b, 0, NULL, false, 0, 0, NULL) == -1;
}


void type_assume_leave(type_assume_op_t op)
{
  pony_assert(op < TYPE_ASSUME_OP_COUNT);

  // Stack must be non-empty: caller pairs leave only with a true return
  // from enter for this op. An empty stack means the caller either
  // passed the wrong op or didn't check the enter return.
  assume_stack_t* stack = &assume_stacks[op];
  pony_assert(stack->len > 0);

  stack->len--;
}


size_t type_assume_depth(type_assume_op_t op)
{
  pony_assert(op < TYPE_ASSUME_OP_COUNT);
  return assume_stacks[op].len;
}


bool type_assume_outermost(type_assume_op_t op, ast_t** a, ast_t** b)
{
  pony_assert(op < TYPE_ASSUME_OP_COUNT);

  if(assume_stacks[op].len == 0)
    return false;

  *a = assume_stacks[op].entries[0].a;
  *b = assume_stacks[op].entries[0].b;
  return true;
}


bool type_assume_in_scope(ast_t* typeparam)
{
  if(!in_scope_known)
  {
    ast_t* a;
    ast_t* b;

    if(type_assume_outermost(TYPE_ASSUME_SUBTYPE, &a, &b))
    {
      add_in_scope(a);

      if(b != NULL)
        add_in_scope(b);
    }

    in_scope_known = true;
  }

  return astlist_find(in_scope, typeparam) != NULL;
}


// Whether two types have the same definitions: for a type reference, the
// same definition. All intersections count as having the same definitions:
// type arguments substituted into an intersection's members can change which
// definitions it refers to, so a chain of intersection checks could reach a
// new set of definitions at every step. Each intersection check is against
// an interface, whose definition the caller compares.
static bool same_definitions(ast_t* a, ast_t* b)
{
  if((a == NULL) || (b == NULL) || (ast_id(a) != ast_id(b)))
    return false;

  if(ast_id(a) == TK_ISECTTYPE)
    return true;

  return (ast_data(a) != NULL) && (ast_data(a) == ast_data(b));
}


// Whether two entries hold the same pair of types, whatever their capabilities,
// in either order. Checking an invariant type argument checks a pair in both
// directions, and both are one structure. With `sources`, copies of one
// type parameter count as the same one, as in same_type.
static bool same_structure(assume_entry_t* x, assume_entry_t* y, bool sources)
{
  // The caller pushes the query before it counts, so nearly every check gets
  // here with a pair and itself. Hashing that pair would slow down every one.
  if((x->a == y->a) && (x->b == y->b))
    return true;

  hash_entry(x);
  hash_entry(y);

  return ((x->hash_a == y->hash_a) && (x->hash_b == y->hash_b) &&
      same_type(x->a, y->a, false, sources) &&
      same_type(x->b, y->b, false, sources)) ||
    ((x->hash_a == y->hash_b) && (x->hash_b == y->hash_a) &&
      same_type(x->a, y->b, false, sources) &&
      same_type(x->b, y->a, false, sources));
}


// Whether `entry` has the same definitions as `query` but another structure. An
// entry that differs only in capabilities or order is one of finitely many, so
// it isn't drift.
static bool drifts_from(assume_entry_t* entry, assume_entry_t* query,
  bool sources)
{
  if((entry->b == NULL) || !same_definitions(query->a, entry->a) ||
    (ast_data(entry->b) != ast_data(query->b)))
    return false;

  return !same_structure(entry, query, sources);
}


// How many types `type` is made of.
static size_t type_size(ast_t* type)
{
  size_t size = 0;

  switch(ast_id(type))
  {
    case TK_NOMINAL:
    case TK_TYPEALIASREF:
    case TK_TYPEPARAMREF:
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    case TK_ARROW:
      size = 1;
      break;

    default: {}
  }

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
    size += type_size(c);

  return size;
}


// Count the structures on op's stack that drift from `query`.
static size_t drift_count(type_assume_op_t op, assume_entry_t* query,
  bool sources)
{
  assume_stack_t* stack = &assume_stacks[op];
  size_t count = 0;

  for(size_t i = 0; i < stack->len; i++)
  {
    assume_entry_t* entry = &stack->entries[i];

    if(!drifts_from(entry, query, sources))
      continue;

    // Count each structure once, whatever its capabilities, order or tag.
    bool counted = false;

    for(size_t j = 0; !counted && (j < i); j++)
    {
      assume_entry_t* earlier = &stack->entries[j];

      counted = (earlier->b != NULL) &&
        same_structure(entry, earlier, sources);
    }

    if(!counted)
      count++;
  }

  return count;
}


// How many times larger the types of `query` are than the first ones on op's
// stack that have its definitions, and at least 1.
static size_t growth(type_assume_op_t op, assume_entry_t* query)
{
  assume_stack_t* stack = &assume_stacks[op];

  for(size_t i = 0; i < stack->len; i++)
  {
    assume_entry_t* entry = &stack->entries[i];

    if(drifts_from(entry, query, false))
    {
      size_t times = (type_size(query->a) + type_size(query->b)) /
        (type_size(entry->a) + type_size(entry->b));
      return (times > 0) ? times : 1;
    }
  }

  return 1;
}


void type_assume_count_guard_search(type_assume_op_t op)
{
  pony_assert(op < TYPE_ASSUME_OP_COUNT);
  guard_searches[op]++;
}


bool type_assume_drifts(type_assume_op_t op, ast_t* a, ast_t* b, bool larger)
{
  pony_assert(op < TYPE_ASSUME_OP_COUNT);
  pony_assert((a != NULL) && (b != NULL) && (ast_data(b) != NULL));

  assume_entry_t query = {a, b, 0, 0, false, 0, 0, 0, 0};
  size_t count = drift_count(op, &query, false);

  if(count < TYPE_ASSUME_SAME_DEF_LIMIT)
    return false;

  if(larger)
  {
    size_t times = growth(op, &query);

    if((count >= LARGER_CHAIN_LIMIT) ||
      (extra_checks[op] >= LARGER_EXTRA_CHECKS) || (times > LARGER_GROWTH))
      return true;

    // Checking larger types takes longer.
    extra_checks[op] += times;
    return false;
  } else if((count >= CHAIN_LIMIT) || (extra_checks[op] >= EXTRA_CHECKS) ||
    (guard_searches[op] >= GUARD_SEARCHES) ||
    (drift_count(op, &query, true) >= TYPE_ASSUME_SAME_DEF_LIMIT)) {
    return true;
  }

  extra_checks[op]++;
  return false;
}


bool type_assume_drift_crosses_floor(type_assume_op_t op, ast_t* a, ast_t* b,
  size_t floor)
{
  pony_assert(op < TYPE_ASSUME_OP_COUNT);
  pony_assert((a != NULL) && (b != NULL) && (ast_data(b) != NULL));

  if(floor == 0)
    return false;

  assume_stack_t* stack = &assume_stacks[op];
  size_t limit = (floor < stack->len) ? floor : stack->len;
  assume_entry_t query = {a, b, 0, 0, false, 0, 0, 0, 0};

  for(size_t i = 0; i < limit; i++)
  {
    assume_entry_t* entry = &stack->entries[i];

    if(drifts_from(entry, &query, false))
      return true;
  }

  return false;
}


static void free_stack_buffer(assume_stack_t* stack)
{
  if(stack->entries != NULL)
  {
    ponyint_pool_free_size(stack->cap * sizeof(assume_entry_t),
      stack->entries);
    stack->entries = NULL;
    stack->len = 0;
    stack->cap = 0;
  }
}


type_assume_saved_t type_assume_swap_state(type_assume_op_t op)
{
  pony_assert(op < TYPE_ASSUME_OP_COUNT);

  type_assume_saved_t saved = {
    assume_stacks[op].entries, assume_stacks[op].len, assume_stacks[op].cap,
    proven_stacks[op].entries, proven_stacks[op].len, proven_stacks[op].cap,
    refuted_stacks[op].entries, refuted_stacks[op].len, refuted_stacks[op].cap,
    extra_checks[op], guard_searches[op]
  };

  forget_in_scope();
  memset(&assume_stacks[op], 0, sizeof(assume_stack_t));
  memset(&proven_stacks[op], 0, sizeof(assume_stack_t));
  memset(&refuted_stacks[op], 0, sizeof(assume_stack_t));
  extra_checks[op] = 0;
  guard_searches[op] = 0;
  return saved;
}


void type_assume_restore_state(type_assume_op_t op, type_assume_saved_t saved)
{
  pony_assert(op < TYPE_ASSUME_OP_COUNT);
  pony_assert(assume_stacks[op].len == 0);

  type_assume_check_reset(op);
  free_stack_buffer(&assume_stacks[op]);
  free_stack_buffer(&proven_stacks[op]);
  free_stack_buffer(&refuted_stacks[op]);

  assume_stacks[op].entries = (assume_entry_t*)saved.assume_entries;
  assume_stacks[op].len = saved.assume_len;
  assume_stacks[op].cap = saved.assume_cap;
  proven_stacks[op].entries = (assume_entry_t*)saved.proven_entries;
  proven_stacks[op].len = saved.proven_len;
  proven_stacks[op].cap = saved.proven_cap;
  forget_in_scope();
  refuted_stacks[op].entries = (assume_entry_t*)saved.refuted_entries;
  refuted_stacks[op].len = saved.refuted_len;
  refuted_stacks[op].cap = saved.refuted_cap;
  extra_checks[op] = saved.extra_checks;
  guard_searches[op] = saved.guard_searches;
}
