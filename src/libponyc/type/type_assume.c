#include "type_assume.h"
#include "viewpoint.h"
#include "cap.h"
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
// an assumption whose answer differs from the query's. Without `caps`, a type
// parameter's recorded changes still count, so the types that match one
// query that way are finitely many, up to repeated union and intersection
// members: type_assume_drift_count relies on that.
// Structural comparison never re-enters the subtype machinery, as semantic
// equivalence (is_eqtype) would on every type argument.
bool type_assume_same(ast_t* query, ast_t* stored, bool caps)
{
  if((query == NULL) || (stored == NULL))
    return query == stored;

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
        (type_eph(query) != type_eph(stored))))
        return false;

      return cap_series_equal(query, stored);

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      // The order of a union's or an intersection's members doesn't change
      // the type, so each member of one has to be the same as some member
      // of the other.
      return members_same(query, stored, caps);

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


// Append '(a, b)' to `stack`, growing the buffer if needed.
static void push_entry(assume_stack_t* stack, ast_t* a, ast_t* b, int tag,
  int rests_on)
{
  pony_assert(a != NULL);

  if(stack->len == stack->cap)
  {
    size_t new_cap = (stack->cap == 0) ? 8 : (stack->cap * 2);
    size_t old_size = stack->cap * sizeof(assume_entry_t);
    size_t new_size = new_cap * sizeof(assume_entry_t);
    stack->entries = (assume_entry_t*)ponyint_pool_realloc_size(
      old_size, new_size, stack->entries);
    stack->cap = new_cap;
  }

  stack->entries[stack->len].a = a;
  stack->entries[stack->len].b = b;
  stack->entries[stack->len].tag = tag;
  stack->entries[stack->len].rests_on = rests_on;
  stack->len++;
}


// Whether `entry` answers the query '(a, b)' made under `tag`.
static bool entry_answers(assume_entry_t* entry, ast_t* a, ast_t* b,
  int tag, type_assume_implies_t implies)
{
  if(entry->tag != tag)
    return false;

  return (type_assume_same(a, entry->a, true) &&
    type_assume_same(b, entry->b, true)) ||
    ((implies != NULL) && (b != NULL) && (entry->b != NULL) &&
      implies(a, b, entry->a, entry->b, tag));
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
  assume_stack_t* stack = &assume_stacks[op];
  for(size_t i = 0; i < stack->len; i++)
  {
    if(entry_answers(&stack->entries[i], a, b, tag, implies))
      return (int)i;
  }

  assume_stack_t* proven = &proven_stacks[op];
  for(size_t i = 0; i < proven->len; i++)
  {
    if((proven->entries[i].rests_on < (int)min_proven_rests_on))
      continue;

    if(entry_answers(&proven->entries[i], a, b, tag, implies))
    {
      if(rests_on != NULL)
        *rests_on = proven->entries[i].rests_on;

      return TYPE_ASSUME_PROVEN;
    }
  }

  if(use_refuted && type_assume_refuted(op, a, b, refute_tag))
    return TYPE_ASSUME_REFUTED;

  push_entry(stack, a, b, tag, 0);
  return -1;
}


bool type_assume_refuted(type_assume_op_t op, ast_t* a, ast_t* b,
  int refute_tag)
{
  pony_assert(op < TYPE_ASSUME_OP_COUNT);

  assume_stack_t* refuted = &refuted_stacks[op];

  for(size_t i = 0; i < refuted->len; i++)
  {
    if(entry_answers(&refuted->entries[i], a, b, refute_tag, NULL))
      return true;
  }

  return false;
}


bool type_assume_hits_below_floor(type_assume_op_t op, ast_t* a, ast_t* b,
  size_t floor, type_assume_implies_t implies)
{
  pony_assert(op < TYPE_ASSUME_OP_COUNT);
  pony_assert(a != NULL);

  assume_stack_t* stack = &assume_stacks[op];
  size_t limit = (floor < stack->len) ? floor : stack->len;

  for(size_t i = 0; i < limit; i++)
  {
    assume_entry_t* entry = &stack->entries[i];

    if((type_assume_same(a, entry->a, true) &&
      type_assume_same(b, entry->b, true)) ||
      ((implies != NULL) && (b != NULL) && (entry->b != NULL) &&
        implies(a, b, entry->a, entry->b, entry->tag)))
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
  push_entry(&refuted_stacks[op], ast_dup(entry->a),
    (entry->b != NULL) ? ast_dup(entry->b) : NULL, refute_tag, 0);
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


void type_assume_leave_proven(type_assume_op_t op, int rests_on)
{
  pony_assert(op < TYPE_ASSUME_OP_COUNT);
  assume_stack_t* stack = &assume_stacks[op];
  pony_assert(stack->len > 0);

  stack->len--;
  assume_entry_t* entry = &stack->entries[stack->len];
  push_entry(&proven_stacks[op], ast_dup(entry->a),
    (entry->b != NULL) ? ast_dup(entry->b) : NULL, entry->tag, rests_on);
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


// Whether the pairs (a1, b1) and (a2, b2) have the same structure, ignoring
// capabilities, in either order. Checking an invariant type argument checks
// a pair in both directions, and both are one structure.
static bool same_structure(ast_t* a1, ast_t* b1, ast_t* a2, ast_t* b2)
{
  return (type_assume_same(a1, a2, false) &&
      type_assume_same(b1, b2, false)) ||
    (type_assume_same(a1, b2, false) && type_assume_same(b1, a2, false));
}


size_t type_assume_drift_count(type_assume_op_t op, ast_t* a, ast_t* b)
{
  pony_assert(op < TYPE_ASSUME_OP_COUNT);
  pony_assert((a != NULL) && (b != NULL) && (ast_data(b) != NULL));

  assume_stack_t* stack = &assume_stacks[op];
  size_t count = 0;

  for(size_t i = 0; i < stack->len; i++)
  {
    assume_entry_t* entry = &stack->entries[i];

    if((entry->b == NULL) || !same_definitions(a, entry->a) ||
      (ast_data(entry->b) != ast_data(b)))
      continue;

    // An entry that differs from the query only in capabilities or order
    // is one of finitely many, so it isn't drift.
    if(same_structure(a, b, entry->a, entry->b))
      continue;

    // Count each structure once, whatever its capabilities, order or tag.
    bool counted = false;

    for(size_t j = 0; !counted && (j < i); j++)
    {
      assume_entry_t* earlier = &stack->entries[j];
      counted = (earlier->b != NULL) &&
        same_structure(entry->a, entry->b, earlier->a, earlier->b);
    }

    if(!counted)
      count++;
  }

  return count;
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

  for(size_t i = 0; i < limit; i++)
  {
    assume_entry_t* entry = &stack->entries[i];

    if((entry->b != NULL) && same_definitions(a, entry->a) &&
      (ast_data(entry->b) == ast_data(b)) &&
      !same_structure(a, b, entry->a, entry->b))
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
}
