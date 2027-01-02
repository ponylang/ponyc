#include "type_assume.h"
#include "viewpoint.h"
#include "cap.h"
#include "typeparam.h"
#include "../ast/ast.h"
#include "../ast/token.h"
#include "../pkg/program.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <limits.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>


// One entry on the assumption stack. The stored ASTs are raw pointers
// into caller-owned AST trees; the caller is contractually required to
// keep them alive until the matching type_assume_leave returns. See the
// API docstring in type_assume.h for the full lifetime contract.
typedef struct
{
  ast_t* a;
  ast_t* b;  // NULL for single-argument operations
  uint64_t a_key; // See type_key.
  uint64_t b_key;
  uint64_t caps_key; // See caps_key, or 0 before that computes it.
  int tag;   // The caller's context for the assumption; see type_assume.h.
  int rests_on; // For a proven pair; see type_assume_leave_proven.
  size_t growth; // See type_assume_growth.
  size_t size;   // The size of both types, or 0 before pair_size counts it.

  // See size_without_growth, which counts it. SIZE_MAX before that.
  size_t alias_size;

  // Whether type_assume_growth leaves the pair out: an earlier pair has the
  // same structure (same_structure), or type_assume_dont_count was called.
  bool repeat;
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


// The type parameters that the outermost subtype check names, also through
// their constraints, and the definitions whose constraints were looked at for
// that. Valid while in_scope_known is set.
static __pony_thread_local astlist_t* in_scope = NULL;
static __pony_thread_local astlist_t* in_scope_seen = NULL;
static __pony_thread_local bool in_scope_known = false;

static void forget_in_scope(void)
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


static bool assume_same_type(ast_t* a, ast_t* b, void* env)
{
  (void)env;
  return type_assume_same(a, b, true);
}


// Whether each member of the union or intersection `a` is the same as some
// member of `b`, and each member of `b` the same as some member of `a`. A
// member of `a` is compared with the member of `b` at the same position
// first, and only the members of `b` that no member of `a` matched are
// looked for in `a`, so two unions with their members in the same order are
// compared once each, however deeply they nest.
static bool members_same(ast_t* a, ast_t* b, bool caps)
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
    bool found = (b_at != NULL) && type_assume_same(a_child, b_at, caps);

    if(found)
      matched[at] = true;

    size_t index = 0;

    for(ast_t* b_child = ast_child(b);
      !found && (b_child != NULL);
      b_child = ast_sibling(b_child), index++)
    {
      if((b_child != b_at) && type_assume_same(a_child, b_child, caps))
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
      found = type_assume_same(b_child, a_child, caps);
    }

    ok = found;
  }

  if(matched != local)
    ponyint_pool_free_size(size, matched);

  return ok;
}


// The capability comparison follows the subtype cache's fingerprint
// (subtype_cache.c, fingerprint_node): if the two differ, a cycle can close on
// an assumption whose answer differs from the query's. If this finds two types
// the same, type_key has to be equal for them. With `caps`, add_caps has to
// return the same for them too. Otherwise a lookup misses a pair that answers
// it.
// Without `caps`, a type parameter's recorded changes still count, so the types
// that match one query that way are finitely many, up to repeated union and
// intersection members: type_assume_growth relies on that.
// Structural comparison never re-enters the subtype machinery, as semantic
// equivalence (is_eqtype) would on every type argument.
bool type_assume_same(ast_t* query, ast_t* stored, bool caps)
{
  if((query == NULL) || (stored == NULL))
    return query == stored;

  token_id qid = ast_id(query);
  if(qid != ast_id(stored))
    return false;

  if(caps &&
    ((ast_checkflag(query, AST_FLAG_NOT_CONSTRUCTABLE) !=
        ast_checkflag(stored, AST_FLAG_NOT_CONSTRUCTABLE)) ||
      (ast_can_carry_written_as_union(qid) &&
        (ast_checkflag(query, AST_FLAG_WRITTEN_AS_UNION) !=
          ast_checkflag(stored, AST_FLAG_WRITTEN_AS_UNION)))))
    return false;

  switch(qid)
  {
    // Leaves that only have a kind.
    case TK_NONE:
    case TK_BOOL_TRUE:
    case TK_BOOL_FALSE:
    case TK_DONTCARETYPE:
    case TK_ERRORTYPE:
    case TK_INFERTYPE:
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
        if(caps && (qid == TK_TYPEALIASREF) &&
          (ast_checkflag(q_arg, AST_FLAG_DEFAULT_TYPEARG) !=
            ast_checkflag(s_arg, AST_FLAG_DEFAULT_TYPEARG)))
          return false;

        if(!type_assume_same(q_arg, s_arg, caps))
          return false;

        q_arg = ast_sibling(q_arg);
        s_arg = ast_sibling(s_arg);
      }

      return (q_arg == NULL) && (s_arg == NULL);
    }

    case TK_TYPEPARAMREF:
      if(ast_data(query) != ast_data(stored))
        return false;

      if(caps && ((type_start_cap(query) != type_start_cap(stored)) ||
        (type_eph(query) != type_eph(stored)) ||
        (type_is_instance(query) != type_is_instance(stored))))
        return false;

      return cap_series_equal(query, stored);

    case TK_UNIONTYPE:
      // The order of a union's members doesn't change the type, so each member
      // of one has to be the same as some member of the other.
      return members_same(query, stored, caps);

    case TK_ISECTTYPE:
    {
      bool q_mod = ast_checkflag(query, AST_FLAG_MODIFIED_SUBJECT);
      bool s_mod = ast_checkflag(stored, AST_FLAG_MODIFIED_SUBJECT);

      if((q_mod != s_mod) ||
        (ast_checkflag(query, AST_FLAG_ALIASED_SUBJECT) !=
          ast_checkflag(stored, AST_FLAG_ALIASED_SUBJECT)))
        return false;

      if(!q_mod)
        return members_same(query, stored, caps);

      // Modified-subject intersections encode subject position and arity in
      // child order, matching subtype_cache fingerprinting.
    }
    // fallthrough

    case TK_TUPLETYPE:
    case TK_TYPEARGS:
    {
      ast_t* q_child = ast_child(query);
      ast_t* s_child = ast_child(stored);

      while((q_child != NULL) && (s_child != NULL))
      {
        if(!type_assume_same(q_child, s_child, caps))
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

      return type_assume_same(q_lhs, s_lhs, caps)
        && type_assume_same(q_rhs, s_rhs, caps);
    }

    // Bare capability nodes on the LHS of a TK_ARROW. TK_ISO and TK_TRN
    // can carry an optional TK_EPHEMERAL child, which must match.
    case TK_ISO:
    case TK_TRN:
      return ast_bare_cap_eph(query) == ast_bare_cap_eph(stored);

    // Other capability and viewpoint leaves. They appear as the LHS of a
    // TK_ARROW, where two leaf nodes of the same kind have no children to
    // compare further, so kind equality (already established by the qid
    // check above) is the answer.
    case TK_REF:
    case TK_VAL:
    case TK_BOX:
    case TK_TAG:
    case TK_CAP_READ:
    case TK_CAP_SEND:
    case TK_CAP_SHARE:
    case TK_CAP_ALIAS:
    case TK_CAP_ANY:
    case TK_CAP_SEND_STAR:
    case TK_CAP_ANY_STAR:
      return true;

    case TK_THISTYPE:
      return ast_checkflag(query, AST_FLAG_ENCLOSING_THIS) ==
        ast_checkflag(stored, AST_FLAG_ENCLOSING_THIS);

    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
      return type_assume_same(ast_child(query), ast_child(stored), caps);

    default:
      return false;
  }
}


// The parts of a type are the types in it that type_assume_same compares. This
// returns the part after `part`, or the first one if `part` is NULL.
static ast_t* next_part(ast_t* type, ast_t* part)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
      return (part != NULL) ? ast_sibling(part) :
        ast_child(ast_childidx(type, 2));

    case TK_TYPEALIASREF:
      return (part != NULL) ? ast_sibling(part) :
        ast_child(ast_childidx(type, 1));

    case TK_TYPEPARAMREF:
      return NULL;

    case TK_ARROW:
      // The marks that come after the two sides are capability changes.
      return (part == NULL) ? ast_child(type) :
        (part == ast_child(type)) ? ast_sibling(part) : NULL;

    default:
      return (part != NULL) ? ast_sibling(part) : ast_child(type);
  }
}


static uint64_t add_key(uint64_t key, uint64_t value)
{
  key = (key ^ value) * 0x9E3779B97F4A7C15ULL;
  return key ^ (key >> 32);
}


static int compare_keys(const void* a, const void* b)
{
  uint64_t a_key = *(const uint64_t*)a;
  uint64_t b_key = *(const uint64_t*)b;
  return (a_key > b_key) - (a_key < b_key);
}

// Adds the keys of the members of a union or an intersection to `key`, and
// frees `members`. Neither the order of the members nor a repeated member
// counts, as in members_same.
static uint64_t add_member_keys(uint64_t key, uint64_t* members, size_t count)
{
  if(count == 0)
    return key;

  qsort(members, count, sizeof(uint64_t), compare_keys);

  for(size_t i = 0; i < count; i++)
  {
    if((i == 0) || (members[i] != members[i - 1]))
      key = add_key(key, members[i]);
  }

  ponyint_pool_free_size(count * sizeof(uint64_t), members);
  return key;
}

// Space for the key of each part of `type`, for add_member_keys. It isn't on
// the stack, because types can nest deeply.
static uint64_t* new_member_keys(ast_t* type, size_t* count)
{
  *count = 0;

  for(ast_t* part = next_part(type, NULL); part != NULL;
    part = next_part(type, part))
    (*count)++;

  return (*count == 0) ? NULL :
    (uint64_t*)ponyint_pool_alloc_size(*count * sizeof(uint64_t));
}


// `hash_ref` gives the number for a reference to a type parameter.
static uint64_t type_key_with(ast_t* type, type_assume_hash_ref_t* hash_ref,
  void* arg)
{
  if(type == NULL)
    return 0;

  token_id id = ast_id(type);
  uint64_t key = add_key(1, id);

  if((id == TK_UNIONTYPE) || (id == TK_ISECTTYPE))
  {
    size_t count;
    uint64_t* members = new_member_keys(type, &count);
    size_t at = 0;

    for(ast_t* part = next_part(type, NULL); part != NULL;
      part = next_part(type, part))
      members[at++] = type_key_with(part, hash_ref, arg);

    return add_member_keys(key, members, count);
  }

  if((id == TK_NOMINAL) || (id == TK_TYPEALIASREF))
    key = add_key(key, (uintptr_t)ast_data(type));
  else if(id == TK_TYPEPARAMREF)
    key = add_key(key, hash_ref(type, arg));
  else if(id == TK_THISTYPE)
    key = add_key(key, ast_checkflag(type, AST_FLAG_ENCLOSING_THIS) ? 1 : 0);

  for(ast_t* part = next_part(type, NULL); part != NULL;
    part = next_part(type, part))
    key = add_key(key, type_key_with(part, hash_ref, arg));

  return key;
}


static uint64_t hash_ref_by_def(ast_t* ref, void* arg)
{
  (void)arg;
  return (uintptr_t)ast_data(ref);
}


uint64_t type_assume_hash(ast_t* type, type_assume_hash_ref_t* hash_ref,
  void* arg)
{
  pony_assert(type != NULL);
  return type_key_with(type, (hash_ref != NULL) ? hash_ref : hash_ref_by_def,
    arg);
}


static uint64_t hash_ref_by_method(ast_t* ref, void* arg)
{
  (void)arg;
  ast_t* def = (ast_t*)ast_data(ref);

  if(def == NULL)
    return 0;

  typeparam_place_t place = typeparam_place(def);
  return add_key((uintptr_t)place.owner, (uintptr_t)place.method);
}


// A number that is equal for two types that are the same for type_assume_same,
// with or without capabilities. It's also equal if they name other type
// parameters of the same methods, because an assumption can answer such a query
// (is_assumption_instance in subtype.c).
static uint64_t type_key(ast_t* type)
{
  return type_key_with(type, hash_ref_by_method, NULL);
}


// Adds the capability and the ephemerality of `type` to `key`. `type` has to be
// a nominal type, an alias or a type parameter.
static uint64_t add_own_cap(uint64_t key, ast_t* type)
{
  token_id cap = (ast_id(type) == TK_NOMINAL) ? type_cap(type) :
    type_start_cap(type);
  return add_key(add_key(key, cap), type_eph(type));
}


// Adds the capabilities of the types inside `type` to `key`, but not the
// capabilities of `type` itself. An assumption about the structure of two types
// ignores their own capabilities (assumption_implies in subtype.c), so a key
// that had them could differ for a query that the assumption answers.
static uint64_t add_caps(uint64_t key, ast_t* type)
{
  if(type == NULL)
    return key;

  bool any_order = (ast_id(type) == TK_UNIONTYPE) ||
    (ast_id(type) == TK_ISECTTYPE);
  uint64_t* members = NULL;
  size_t count = 0;
  size_t at = 0;

  if(any_order)
    members = new_member_keys(type, &count);

  for(ast_t* part = next_part(type, NULL); part != NULL;
    part = next_part(type, part))
  {
    token_id id = ast_id(part);
    uint64_t part_key = any_order ? 1 : key;

    if((id == TK_NOMINAL) || (id == TK_TYPEALIASREF) ||
      (id == TK_TYPEPARAMREF))
    {
      part_key = add_own_cap(part_key, part);

      // Tell apart (A ref | B val) and (A val | B ref). An assumption can
      // answer a query that names another type parameter, so leave out which
      // one this is.
      if(any_order && (id != TK_TYPEPARAMREF))
        part_key = add_key(part_key, (uintptr_t)ast_data(part));
    }

    part_key = add_caps(part_key, part);

    if(any_order)
      members[at++] = part_key;
    else
      key = part_key;
  }

  return any_order ? add_member_keys(key, members, count) : key;
}


uint64_t type_assume_hash_caps(ast_t* type)
{
  uint64_t key = add_caps(type_assume_hash(type, NULL, NULL), type);

  switch(ast_id(type))
  {
    case TK_NOMINAL:
    case TK_TYPEALIASREF:
    case TK_TYPEPARAMREF:
      return add_own_cap(key, type);

    default:
      return key;
  }
}


// A number that is equal for two pairs if one can answer the other. type_key
// ignores capabilities, so thousands of the pairs that one check compares can
// have the same type keys.
static uint64_t caps_key(assume_entry_t* entry)
{
  if(entry->caps_key == 0)
  {
    uint64_t key = add_caps(add_key(add_caps(1, entry->a), 1), entry->b);
    entry->caps_key = (key != 0) ? key : 1;
  }

  return entry->caps_key;
}


static assume_entry_t make_entry(ast_t* a, ast_t* b)
{
  pony_assert(a != NULL);

  assume_entry_t entry;
  entry.a = a;
  entry.b = b;
  entry.a_key = type_key(a);
  entry.b_key = type_key(b);
  entry.caps_key = 0;
  entry.tag = 0;
  entry.rests_on = 0;
  entry.growth = 0;
  entry.size = 0;
  entry.alias_size = SIZE_MAX;
  entry.repeat = false;
  return entry;
}


// Append `entry` to `stack`, growing the buffer if needed.
static void push_entry(assume_stack_t* stack, assume_entry_t entry)
{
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

  stack->entries[stack->len] = entry;
  stack->len++;
}


// Append a copy of `entry` to `stack`, a proven or a refuted stack. Those own
// their ASTs, so this copies the ASTs too.
static void push_copy(assume_stack_t* stack, assume_entry_t entry, int tag,
  int rests_on)
{
  entry.a = ast_dup(entry.a);
  entry.b = (entry.b != NULL) ? ast_dup(entry.b) : NULL;
  entry.tag = tag;
  entry.rests_on = rests_on;
  push_entry(stack, entry);
}


// Whether `entry` answers `query` under `tag`. An assumption that `implies`
// accepts has the same types as the query, apart from the capabilities of the
// two types themselves and from which type parameters of the same method they
// name. The keys leave out both, so the keys of the two pairs are equal.
static bool entry_answers(assume_entry_t* entry, assume_entry_t* query,
  int tag, type_assume_implies_t implies)
{
  if((entry->tag != tag) || (entry->a_key != query->a_key) ||
    (entry->b_key != query->b_key) || (caps_key(entry) != caps_key(query)))
    return false;

  return (type_assume_same(query->a, entry->a, true) &&
    type_assume_same(query->b, entry->b, true)) ||
    ((implies != NULL) && (query->b != NULL) && (entry->b != NULL) &&
      implies(query->a, query->b, entry->a, entry->b, tag));
}


static bool is_refuted(type_assume_op_t op, assume_entry_t* query,
  int refute_tag)
{
  assume_stack_t* refuted = &refuted_stacks[op];

  for(size_t i = 0; i < refuted->len; i++)
  {
    if(entry_answers(&refuted->entries[i], query, refute_tag, NULL))
      return true;
  }

  return false;
}


// This and the other PONY_NOINLINE functions here have an assume_entry_t or
// more on the stack. With link-time optimization, the compiler can inline them
// into is_part_sub_part in subtype.c, which calls itself for each type in a
// chain.
PONY_NOINLINE int type_assume_enter_tagged(type_assume_op_t op, ast_t* a,
  ast_t* b, int tag, type_assume_implies_t implies, bool use_refuted,
  int refute_tag, size_t min_proven_rests_on, int* rests_on)
{
  pony_assert(op < TYPE_ASSUME_OP_COUNT);
  assume_entry_t query = make_entry(a, b);

  // Walk existing entries first; if any implies the query, the caller is on
  // a cycle and we return its index without pushing. Matching never
  // re-enters the subtype machinery, so walking before pushing is safe.
  assume_stack_t* stack = &assume_stacks[op];
  for(size_t i = 0; i < stack->len; i++)
  {
    if(entry_answers(&stack->entries[i], &query, tag, implies))
      return (int)i;
  }

  assume_stack_t* proven = &proven_stacks[op];
  for(size_t i = 0; i < proven->len; i++)
  {
    if((proven->entries[i].rests_on < (int)min_proven_rests_on))
      continue;

    if(entry_answers(&proven->entries[i], &query, tag, implies))
    {
      if(rests_on != NULL)
        *rests_on = proven->entries[i].rests_on;

      return TYPE_ASSUME_PROVEN;
    }
  }

  if(use_refuted && is_refuted(op, &query, refute_tag))
    return TYPE_ASSUME_REFUTED;

  query.tag = tag;
  push_entry(stack, query);
  return -1;
}


PONY_NOINLINE bool type_assume_refuted(type_assume_op_t op, ast_t* a, ast_t* b,
  int refute_tag)
{
  pony_assert(op < TYPE_ASSUME_OP_COUNT);

  if(refuted_stacks[op].len == 0)
    return false;

  assume_entry_t query = make_entry(a, b);
  return is_refuted(op, &query, refute_tag);
}


PONY_NOINLINE bool type_assume_hits_below_floor(type_assume_op_t op, ast_t* a,
  ast_t* b, size_t floor, type_assume_implies_t implies)
{
  pony_assert(op < TYPE_ASSUME_OP_COUNT);

  assume_stack_t* stack = &assume_stacks[op];
  size_t limit = (floor < stack->len) ? floor : stack->len;
  assume_entry_t query = make_entry(a, b);

  for(size_t i = 0; i < limit; i++)
  {
    assume_entry_t* entry = &stack->entries[i];

    if(entry_answers(entry, &query, entry->tag, implies))
      return true;
  }

  return false;
}


void type_assume_leave_refuted(type_assume_op_t op, int refute_tag)
{
  type_assume_note_refuted(op, refute_tag);
  assume_stacks[op].len--;
}


PONY_NOINLINE void type_assume_note_refuted(type_assume_op_t op, int refute_tag)
{
  pony_assert(op < TYPE_ASSUME_OP_COUNT);
  assume_stack_t* stack = &assume_stacks[op];
  pony_assert(stack->len > 0);

  push_copy(&refuted_stacks[op], stack->entries[stack->len - 1], refute_tag, 0);
}


void type_assume_check_reset(type_assume_op_t op)
{
  pony_assert(op < TYPE_ASSUME_OP_COUNT);
  type_assume_proven_rollback(op, 0);

  assume_stack_t* refuted = &refuted_stacks[op];

  while(refuted->len > 0)
  {
    refuted->len--;
    ast_free_unattached(refuted->entries[refuted->len].a);
    ast_free_unattached(refuted->entries[refuted->len].b);
  }
}


PONY_NOINLINE void type_assume_leave_proven(type_assume_op_t op, int rests_on)
{
  pony_assert(op < TYPE_ASSUME_OP_COUNT);
  assume_stack_t* stack = &assume_stacks[op];
  pony_assert(stack->len > 0);

  stack->len--;
  assume_entry_t entry = stack->entries[stack->len];
  push_copy(&proven_stacks[op], entry, entry.tag, rests_on);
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
  return type_assume_at(op, 0, a, b);
}


bool type_assume_at(type_assume_op_t op, size_t idx, ast_t** a, ast_t** b)
{
  pony_assert(op < TYPE_ASSUME_OP_COUNT);

  if(idx >= assume_stacks[op].len)
    return false;

  *a = assume_stacks[op].entries[idx].a;
  *b = assume_stacks[op].entries[idx].b;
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


// Whether the pair (a, b) and the pair in `entry` have the same structure,
// ignoring capabilities, in either order. Checking an invariant type argument
// checks a pair in both directions, and both are one structure.
static bool same_structure(ast_t* a, ast_t* b, uint64_t a_key, uint64_t b_key,
  assume_entry_t* entry)
{
  return ((a_key == entry->a_key) && (b_key == entry->b_key) &&
      type_assume_same(a, entry->a, false) &&
      type_assume_same(b, entry->b, false)) ||
    ((a_key == entry->b_key) && (b_key == entry->a_key) &&
      type_assume_same(a, entry->b, false) &&
      type_assume_same(b, entry->a, false));
}


// A definition or a kind of type, and how many of a type's parts name it.
typedef struct
{
  const void* key; // The definition, or NULL.
  token_id id;
  size_t count;
} part_t;

// The parts of a type, counted by what they name. `size` is the total, and
// `nesting` is how many of them are inside each other at most.
typedef struct
{
  part_t* parts;
  size_t len;
  size_t cap;
  size_t size;
  size_t nesting;
} parts_t;

static part_t* find_part(parts_t* s, const void* key, token_id id)
{
  for(size_t i = 0; i < s->len; i++)
  {
    if((s->parts[i].key == key) && (s->parts[i].id == id))
      return &s->parts[i];
  }

  return NULL;
}

static void add_part(parts_t* s, const void* key, token_id id)
{
  part_t* part = find_part(s, key, id);

  if(part == NULL)
  {
    if(s->len == s->cap)
    {
      size_t new_cap = (s->cap == 0) ? 8 : (s->cap * 2);
      s->parts = (part_t*)ponyint_pool_realloc_size(
        s->cap * sizeof(part_t), new_cap * sizeof(part_t), s->parts);
      s->cap = new_cap;
    }

    part = &s->parts[s->len++];
    part->key = key;
    part->id = id;
    part->count = 0;
  }

  part->count++;
  s->size++;
}

// Adds the parts of `type` to `s`. All type parameters are the same part,
// because a check of a generic method can introduce new ones at each step.
// `level` is how many types `type` is inside.
static void add_parts(parts_t* s, ast_t* type, size_t level)
{
  token_id id = ast_id(type);

  if(level >= s->nesting)
    s->nesting = level + 1;

  add_part(s, ((id == TK_NOMINAL) || (id == TK_TYPEALIASREF)) ?
    ast_data(type) : NULL, id);

  for(ast_t* inner = next_part(type, NULL); inner != NULL;
    inner = next_part(type, inner))
    add_parts(s, inner, level + 1);
}

// The number of type parameters that `type` gets to only through the
// constraints of others. A copy of a type parameter can have an earlier one in
// its constraint, and that one an earlier one again. So a pair can get larger
// at each step although its type arguments are always type parameters. One that
// has only another type parameter as its constraint, as in `[Z: A]`, doesn't
// count, because such a chain closes.
static size_t count_bounds(ast_t* type, bool direct, astlist_t** seen)
{
  size_t count = 0;

  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(type);

    // What an iftype condition says about a type parameter is in the constraint
    // of a narrowed one.
    if((def == NULL) || ((typeparam_root(def) == def) &&
      (program_alpha_origin(def) == NULL)) || astlist_find(*seen, def))
      return 0;

    *seen = astlist_push(*seen, def);
    ast_t* constraint = ast_childidx(def, 1);

    if(!direct && !is_plain_typeparamref(constraint))
      count = 1;

    return count + count_bounds(constraint, false, seen);
  }

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
    count += count_bounds(c, direct, seen);

  return count;
}

static size_t bounds_size(ast_t* type)
{
  astlist_t* seen = NULL;
  size_t size = count_bounds(type, true, &seen);
  astlist_free(seen);
  return size;
}

// Add the type parameters that `type` names to `named`, once each.
static void find_typeparams(ast_t* type, astlist_t** named)
{
  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(type);

    if(!astlist_find(*named, def))
      *named = astlist_push(*named, def);

    return;
  }

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
    find_typeparams(c, named);
}

size_t type_assume_extra_narrowed(ast_t* a, ast_t* b)
{
  astlist_t* named = NULL;
  find_typeparams(a, &named);
  find_typeparams(b, &named);

  astlist_t* seen = NULL;
  count_bounds(a, true, &seen);
  count_bounds(b, true, &seen);
  size_t count = 0;

  for(astlist_t* l = seen; l != NULL; l = astlist_next(l))
  {
    ast_t* def = astlist_data(l);

    if(typeparam_root(def) != def)
      count++;
  }

  for(astlist_t* l = named; (l != NULL) && (count > 0); l = astlist_next(l))
    count--;

  astlist_free(seen);
  astlist_free(named);
  return count;
}

static void parts_free(parts_t* s)
{
  if(s->parts != NULL)
    ponyint_pool_free_size(s->cap * sizeof(part_t), s->parts);
}

// The number of parts that add_parts finds. With `caps`, each recorded
// capability change counts too.
static size_t type_size(ast_t* type, bool caps)
{
  token_id id = ast_id(type);
  size_t size = 1;

  if(caps && ((id == TK_NOMINAL) || (id == TK_TYPEALIASREF) ||
    (id == TK_TYPEPARAMREF)))
    size += cap_series_length(type);

  for(ast_t* part = next_part(type, NULL); part != NULL;
    part = next_part(type, part))
    size += type_size(part, caps);

  return size;
}

size_t type_assume_size(ast_t* type)
{
  return type_size(type, true);
}

static size_t pair_size(assume_entry_t* entry)
{
  if(entry->size == 0)
    entry->size = type_size(entry->a, false) + type_size(entry->b, false) +
      bounds_size(entry->a) + bounds_size(entry->b);

  return entry->size;
}

// Adds the size of the body of each type alias in `type`, and of each one in
// those bodies, to *size. `seen` has the aliases that it has added.
static void add_alias_bodies(parts_t* seen, ast_t* type, size_t* size)
{
  if(ast_id(type) == TK_TYPEALIASREF)
  {
    ast_t* def = (ast_t*)ast_data(type);

    if(find_part(seen, def, TK_TYPE) == NULL)
    {
      add_part(seen, def, TK_TYPE);
      ast_t* body = ast_childidx(def, 3);
      *size += type_size(body, false);
      add_alias_bodies(seen, body, size);
    }
  }

  for(ast_t* part = next_part(type, NULL); part != NULL;
    part = next_part(type, part))
    add_alias_bodies(seen, part, size);
}

// The size that the types in `type` can get to when a check goes through the
// levels of the type aliases that it names, or 0 if it names none. Each type
// parameter in the body of an alias can stand for all of the type arguments in
// `type`.
static size_t alias_size(ast_t* type)
{
  parts_t seen = {NULL, 0, 0, 0, 0};
  size_t size = 0;
  add_alias_bodies(&seen, type, &size);
  bool generic = false;

  for(size_t i = 0; i < seen.len; i++)
  {
    if(ast_id(ast_childidx((ast_t*)seen.parts[i].key, 1)) != TK_NONE)
      generic = true;
  }

  parts_free(&seen);
  return generic ? (size * type_size(type, false)) : size;
}

// The size that a pair in `entry` can get to without growing: its own, or the
// one that the levels of its aliases can have.
static size_t size_without_growth(assume_entry_t* entry)
{
  if(entry->alias_size == SIZE_MAX)
    entry->alias_size = alias_size(entry->a) + alias_size(entry->b);

  return (entry->alias_size > pair_size(entry)) ? entry->alias_size :
    pair_size(entry);
}

// Adds the parts of `type`, and its bounds (bounds_size) as parts that are type
// parameters.
static void add_all_parts(parts_t* s, ast_t* type)
{
  add_parts(s, type, 0);

  for(size_t i = bounds_size(type); i > 0; i--)
    add_part(s, NULL, TK_TYPEPARAMREF);
}

// Whether `large` has every part of `small`.
static bool parts_within(parts_t* small, parts_t* large)
{
  for(size_t i = 0; i < small->len; i++)
  {
    part_t* part = &small->parts[i];
    part_t* other = find_part(large, part->key, part->id);

    if((other == NULL) || (other->count < part->count))
      return false;
  }

  return true;
}

// Whether the pair (a, b) has every part of the pair in `entry` and is larger.
static bool has_grown(assume_entry_t* entry, parts_t* a, parts_t* b)
{
  parts_t entry_a = {NULL, 0, 0, 0, 0};
  parts_t entry_b = {NULL, 0, 0, 0, 0};
  add_all_parts(&entry_a, entry->a);
  add_all_parts(&entry_b, entry->b);

  bool grown = ((entry_a.size + entry_b.size) < (a->size + b->size)) &&
    ((parts_within(&entry_a, a) && parts_within(&entry_b, b)) ||
    (parts_within(&entry_a, b) && parts_within(&entry_b, a)));

  parts_free(&entry_a);
  parts_free(&entry_b);
  return grown;
}


void type_assume_dont_count(type_assume_op_t op)
{
  pony_assert(op < TYPE_ASSUME_OP_COUNT);
  assume_stack_t* stack = &assume_stacks[op];
  pony_assert(stack->len > 0);
  stack->entries[stack->len - 1].repeat = true;
}


size_t type_assume_growth(type_assume_op_t op, size_t* different,
  size_t* size, size_t* nesting)
{
  pony_assert(op < TYPE_ASSUME_OP_COUNT);

  assume_stack_t* stack = &assume_stacks[op];
  pony_assert(stack->len > 0);

  assume_entry_t* top = &stack->entries[stack->len - 1];
  pony_assert((top->b != NULL) && (ast_data(top->b) != NULL));

  parts_t a = {NULL, 0, 0, 0, 0};
  parts_t b = {NULL, 0, 0, 0, 0};
  *different = 0;
  top->growth = 0;
  bool largest = true;
  assume_entry_t* first = NULL;

  for(size_t i = 0; i < (stack->len - 1); i++)
  {
    assume_entry_t* entry = &stack->entries[i];

    if(entry->b == NULL)
      continue;

    // If this pair and the newest one are both repeats already, comparing them
    // can't change the result.
    if(entry->repeat && top->repeat)
      continue;

    // A pair that differs from the newest one only in capabilities or order is
    // one of finitely many.
    if(same_structure(top->a, top->b, top->a_key, top->b_key, entry))
    {
      top->repeat = true;
      continue;
    }

    // Each structure counts once.
    if(entry->repeat || !same_definitions(top->a, entry->a) ||
      (ast_data(entry->b) != ast_data(top->b)))
      continue;

    if(a.size == 0)
    {
      add_all_parts(&a, top->a);
      add_all_parts(&b, top->b);
      first = entry;
    }

    (*different)++;

    if(pair_size(entry) >= pair_size(top))
      largest = false;

    // The growth of a pair that isn't the largest is 0.
    if(largest && (entry->growth >= top->growth) &&
      has_grown(entry, &a, &b))
      top->growth = entry->growth + 1;
  }

  if(!largest || ((top->growth > 0) &&
    (pair_size(top) <= size_without_growth(first))))
    top->growth = 0;

  *size = a.size + b.size;
  *nesting = (a.nesting > b.nesting) ? a.nesting : b.nesting;
  parts_free(&a);
  parts_free(&b);
  return top->growth;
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
  uint64_t a_key = type_key(a);
  uint64_t b_key = type_key(b);

  for(size_t i = 0; i < limit; i++)
  {
    assume_entry_t* entry = &stack->entries[i];

    if((entry->b != NULL) && same_definitions(a, entry->a) &&
      (ast_data(entry->b) == ast_data(b)) &&
      !same_structure(a, b, a_key, b_key, entry))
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
    refuted_stacks[op].entries, refuted_stacks[op].len, refuted_stacks[op].cap
  };

  memset(&assume_stacks[op], 0, sizeof(assume_stack_t));
  memset(&proven_stacks[op], 0, sizeof(assume_stack_t));
  memset(&refuted_stacks[op], 0, sizeof(assume_stack_t));
  forget_in_scope();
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
  refuted_stacks[op].entries = (assume_entry_t*)saved.refuted_entries;
  refuted_stacks[op].len = saved.refuted_len;
  refuted_stacks[op].cap = saved.refuted_cap;
  forget_in_scope();
}
