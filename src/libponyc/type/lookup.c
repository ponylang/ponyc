#include "lookup.h"
#include "guard.h"
#include "typeparam.h"
#include "assemble.h"
#include "cap.h"
#include "reify.h"
#include "typealias.h"
#include "viewpoint.h"
#include "subtype.h"
#include "../ast/token.h"
#include "../ast/id.h"
#include "../ast/printbuf.h"
#include "../../libponyrt/ds/fun.h"
#include "../../libponyrt/ds/hash.h"
#include "../../libponyrt/mem/pool.h"
#include "../pass/pass.h"
#include "../pass/expr.h"
#include "../pass/traits.h"
#include "../pkg/package.h"
#include "../pkg/program.h"
#include "../ast/frame.h"
#include "../expr/call.h"
#include "../expr/literal.h"
#include "ponyassert.h"
#include <string.h>

// Set while looking up a union's members with their default methods.
static __pony_thread_local bool lookup_member_defaults = false;

// Set when a lookup meets an undecided guard, so a union knows that a member
// took its default method only because its guard wasn't decided yet.
static __pony_thread_local bool lookup_saw_undecided_guard = false;

// A list of types on the stack, the innermost one first.
typedef struct type_stack_t
{
  ast_t* type;
  struct type_stack_t* outer;
} type_stack_t;

// The methods that a lookup finds, the last one found first. `check_typeargs`
// is true when an intersection's member only counts if its method accepts the
// first `written` of `typeargs`, with its own defaults for the rest. `in_isect`
// is true while the lookup is on a member of an intersection. `called_on` has
// the types for found_method_t's `called_on`. It's NULL when the lookup is for a
// `.>` chain, which has its own rules for the methods that count. `views` has
// the type parameters and arrows that the lookup is inside. During a lookup on a
// type parameter's constraint, `receiver` is that type parameter, or an arrow or
// an alias to it. When one type parameter constrains another, it's the outermost
// one. Otherwise it's NULL. With `each_member`, a union's members each count by
// themselves, for a union whose members' methods don't agree on a signature.
// `this_cap` is as in lookup_memo_t.
typedef struct found_methods_t
{
  ast_t* typeargs;
  size_t written;
  bool check_typeargs;
  bool in_isect;
  type_stack_t* called_on;
  type_stack_t* views;
  ast_t* receiver;
  found_method_t* first;
  bool each_member;
  token_id this_cap;
} found_methods_t;

// What the `call_type` of a lookup on a reference is: NULL, the reference, or
// `receiver` in lookup_memo_t.
typedef enum
{
  CALL_TYPE_NONE,
  CALL_TYPE_SELF,
  CALL_TYPE_RECEIVER
} call_type_kind_t;

typedef struct ref_entry_t
{
  // NULL in ref_memo_t's `used`, which compares only hashes.
  ast_t* ref;
  size_t variant;
  size_t hash;
  void* result;
} ref_entry_t;

// Whether the types in `a` are written at the same places as those in `b`, for
// two lists of type arguments that type_same_tree gives true for. The lists
// themselves can be at different places.
static bool same_places(ast_t* a, ast_t* b)
{
  ast_t* ca = ast_child(a);
  ast_t* cb = ast_child(b);

  while((ca != NULL) && (cb != NULL))
  {
    if((ast_line(ca) != ast_line(cb)) || (ast_pos(ca) != ast_pos(cb)) ||
      (ast_source(ca) != ast_source(cb)) || !same_places(ca, cb))
      return false;

    ca = ast_sibling(ca);
    cb = ast_sibling(cb);
  }

  return true;
}

// `hash` with the places that same_places compares. `used` in ref_memo_t
// compares only hashes, so places that are close to each other need different
// ones. Otherwise the search takes a first use for a repeat, doesn't record
// what's inside, and can take exponential time.
static size_t hash_places(ast_t* a, size_t hash)
{
  for(ast_t* child = ast_child(a); child != NULL; child = ast_sibling(child))
  {
    hash = ponyint_hash_size(hash ^ ponyint_hash_ptr(ast_source(child)));
    hash = ponyint_hash_size(hash ^ ast_line(child));
    hash = ponyint_hash_size(hash ^ ast_pos(child));
    hash = hash_places(child, hash);
  }

  return hash;
}

static size_t ref_entry_hash(ref_entry_t* e)
{
  return e->hash;
}

static bool ref_entry_cmp(ref_entry_t* a, ref_entry_t* b)
{
  if(a->hash != b->hash)
    return false;

  if(a->ref == NULL)
    return true;

  return (a->variant == b->variant) && type_same_tree(a->ref, b->ref) &&
    ((ast_id(a->ref) != TK_TYPEALIASREF) ||
      same_places(ast_childidx(a->ref, 1), ast_childidx(b->ref, 1)));
}

static void ref_entry_free(ref_entry_t* e)
{
  ast_free(e->ref);
  POOL_FREE(ref_entry_t, e);
}

DECLARE_HASHMAP(ref_entries, ref_entries_t, ref_entry_t);
DEFINE_HASHMAP(ref_entries, ref_entries_t, ref_entry_t, ref_entry_hash,
  ref_entry_cmp, ref_entry_free);

// Results of a search through references to type aliases and type parameters. A
// type can name either many times. If each one names the one below it twice,
// looking up every use takes exponential time.
//
// A result is for a reference and a `variant`, a number for what else the
// result depends on. It can have the type arguments of an alias in it, and
// errors show where those are written. So two references to an alias share a
// result only if their type arguments are at the same places too. References to
// a type parameter share one wherever they are.
//
// A copy of each result takes a lot of memory when many references have one
// use. So the search records the result for a reference at its second use.
// `used` has the first uses. `again` is true inside a reference that the search
// goes through again with the same variant. The first time recorded each
// reference inside that has more than one use, so the others don't need
// a record.
typedef struct ref_memo_t
{
  ref_entries_t results;
  ref_entries_t used;
  bool again;
  void (*free_result)(void* result);
} ref_memo_t;

static ref_memo_t* ref_memo_create(void (*free_result)(void* result))
{
  ref_memo_t* memo = POOL_ALLOC(ref_memo_t);
  memset(memo, 0, sizeof(ref_memo_t));
  memo->free_result = free_result;
  return memo;
}

static ref_entry_t ref_memo_key(ast_t* ref, size_t variant)
{
  size_t hash = ponyint_hash_size(type_tree_hash(ref) ^ variant);

  if(ast_id(ref) == TK_TYPEALIASREF)
    hash = hash_places(ast_childidx(ref, 1), hash);

  ref_entry_t key = {ref, variant, hash, NULL};
  return key;
}

// If `memo` has a result for `ref`, write it to `*result` and return true. The
// memo still owns it. A NULL memo has none.
static bool ref_memo_get(ref_memo_t* memo, ast_t* ref, size_t variant,
  void** result)
{
  if(memo == NULL)
    return false;

  ref_entry_t key = ref_memo_key(ref, variant);
  size_t index = HASHMAP_UNKNOWN;
  ref_entry_t* e = ref_entries_get(&memo->results, &key, &index);

  if(e == NULL)
    return false;

  *result = e->result;
  return true;
}

// Start the search through `ref`, which `memo` has no result for. Returns
// whether to record what it gives. Call ref_memo_leave with `*outer_again`
// after the search. With `first`, record the first use too.
static bool ref_memo_enter(ref_memo_t* memo, ast_t* ref, size_t variant,
  bool first, bool* outer_again)
{
  *outer_again = memo->again;
  memo->again = false;

  if(first)
    return true;

  ref_entry_t key = ref_memo_key(ref, variant);
  key.ref = NULL;
  size_t index = HASHMAP_UNKNOWN;

  if(ref_entries_get(&memo->used, &key, &index) != NULL)
  {
    memo->again = true;
    return !*outer_again;
  }

  ref_entry_t* e = POOL_ALLOC(ref_entry_t);
  *e = key;
  ref_entries_put(&memo->used, e);
  return false;
}

static void ref_memo_leave(ref_memo_t* memo, bool outer_again)
{
  memo->again = outer_again;
}

// Record `result`, which `memo` then owns.
static void ref_memo_put(ref_memo_t* memo, ast_t* ref, size_t variant,
  void* result)
{
  ref_entry_t* e = POOL_ALLOC(ref_entry_t);
  *e = ref_memo_key(ref, variant);
  e->ref = ast_dup(ref);
  e->result = result;
  e = ref_entries_put(&memo->results, e);

  if(e != NULL)
  {
    memo->free_result(e->result);
    ref_entry_free(e);
  }
}

static void ref_memo_free(ref_memo_t* memo)
{
  if(memo == NULL)
    return;

  size_t i = HASHMAP_BEGIN;
  ref_entry_t* e;

  while((e = ref_entries_next(&memo->results, &i)) != NULL)
    memo->free_result(e->result);

  ref_entries_destroy(&memo->results);
  ref_entries_destroy(&memo->used);
  POOL_FREE(ref_memo_t, memo);
}

// What a lookup gave for one reference. `list` has the methods that it
// collected. `undecided` is whether it set lookup_saw_undecided_guard.
typedef struct ref_result_t
{
  deferred_reification_t* method;
  found_method_t* list;
  bool undecided;
} ref_result_t;

// The ref_result_t for each reference in one lookup, for the variant that
// lookup_variant gives. Those with CALL_TYPE_RECEIVER are for `receiver`. The
// methods collected depend on the type parameters and arrows around them, so a
// lookup that collects methods uses another memo inside each of those. When
// `skip_defaults` is true, the lookup doesn't check default arguments.
// `this_cap` is what lookup_this_cap gives for the whole receiver.
typedef struct lookup_memo_t
{
  ast_t* receiver;
  ref_memo_t* refs;
  bool skip_defaults;
  token_id this_cap;
} lookup_memo_t;

// When `found` isn't NULL, the lookup adds to it and doesn't check default
// arguments. A lookup that returns NULL adds nothing, except from a union that
// counts_union_members holds for.
// `orig` is the type of the method's `this`, before memo->this_cap replaces its
// capability. `call_type` is the type that the call is on. When it's NULL, the
// method of an intersection is chosen without checking that the receiver can
// call it.
static deferred_reification_t* lookup_base(pass_opt_t* opt, ast_t* from,
  ast_t* orig, ast_t* call_type, ast_t* type, const char* name, bool errors,
  bool allow_private, found_methods_t* found, lookup_memo_t* memo);

static bool arrow_right_can_be_box_or_tag(ast_t* right, pass_opt_t* opt)
{
  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;

  if(!viewpoint_possible_caps(right, caps, ephs, &count, opt) || (count == 0))
    return true;

  for(int i = 0; i < count; i++)
  {
    token_id c = caps[i];
    token_id e = ephs[i];
    cap_aliasing(&c, &e);

    if((c == TK_BOX) || (c == TK_TAG))
      return true;
  }

  return false;
}

static bool arrow_can_yield_non_eph_iso_or_trn(ast_t* type, pass_opt_t* opt)
{
  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;

  if(!viewpoint_possible_caps(type, caps, ephs, &count, opt) || (count == 0))
    return true;

  for(int i = 0; i < count; i++)
  {
    token_id c = caps[i];
    token_id e = ephs[i];
    cap_aliasing(&c, &e);

    if((e != TK_EPHEMERAL) && ((c == TK_ISO) || (c == TK_TRN)))
      return true;
  }

  return false;
}

// Unfold `alias`, the type of a receiver. A receiver is a value, so this leaves
// out the members of a union that only a constraint or a type argument needs.
// Returns NULL if typealias_unfold does. The caller frees the result.
static ast_t* unfold_receiver(ast_t* alias, pass_opt_t* opt)
{
  ast_t* folded = fold_as_value(alias, opt);
  return (folded != alias) ? folded : typealias_unfold(alias);
}

// Downcast isolated capabilities on the left side of a TK_ARROW receiver so
// `this->` in a `fun box` method never adapts through `iso` or `trn` (#1887).
// When `eph_val` is set, the receiver's ephemeral `iso^`/`trn^` count as
// `val` and stay unchanged.
static ast_t* downcast_arrow_left(ast_t* left, ast_t* right, bool eph_val,
  ast_t* from, pass_opt_t* opt)
{
  bool is_chain = (from != NULL) && ((ast_id(from) == TK_CHAIN) ||
    (ast_id(from) == TK_FUNCHAIN) || (ast_id(from) == TK_BECHAIN));

  switch(ast_id(left))
  {
    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = unfold_receiver(left, opt);

      if(unfolded == NULL)
        return left;

      ast_t* res = downcast_arrow_left(unfolded, right, eph_val, from, opt);

      if(res != unfolded)
        ast_free_unattached(unfolded);

      return res;
    }

    case TK_TRN:
      return ast_from(left, TK_BOX);

    case TK_ISO:
      if(!arrow_right_can_be_box_or_tag(right, opt))
        return ast_from(left, TK_REF);

      return left;

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    {
      token_id cap = type_cap(left);
      token_id eph = type_eph(left);
      cap_aliasing(&cap, &eph);

      if(cap == TK_ISO)
      {
        if(eph == TK_EPHEMERAL)
        {
          if(eph_val)
            return left;

          return convert_cap_and_ephemeral(left, TK_REF, TK_NONE,
            CAPENTRY_LOOKUP_RECEIVER, (from != NULL) ? from : left);
        }

        if(!arrow_right_can_be_box_or_tag(right, opt))
          return convert_cap_and_ephemeral(left, TK_REF, TK_NONE,
            CAPENTRY_LOOKUP_RECEIVER, (from != NULL) ? from : left);

        return left;
      }

      if(cap == TK_TRN)
      {
        if(eph == TK_EPHEMERAL)
        {
          if(eph_val)
            return left;

          token_id target = is_chain ? TK_BOX : TK_REF;
          return convert_cap_and_ephemeral(left, target, TK_NONE,
            CAPENTRY_LOOKUP_RECEIVER, (from != NULL) ? from : left);
        }

        return convert_cap_and_ephemeral(left, TK_BOX, TK_NONE,
          CAPENTRY_LOOKUP_RECEIVER, (from != NULL) ? from : left);
      }

      return left;
    }

    case TK_ARROW:
    {
      // A left side with whole-type steps is judged as its least upper bound.
      if(!arrow_mods_empty(left))
      {
        ast_t* bound = viewpoint_arrow_lub_target(left,
          CAPENTRY_LOOKUP_RECEIVER, (from != NULL) ? from : left, opt);

        if(bound == NULL)
          return left;

        ast_t* res = downcast_arrow_left(bound, right, eph_val, from, opt);

        if(res != bound)
          ast_free_unattached(bound);

        return res;
      }

      // When `eph_val` is set, ephemeral iso^/trn^ from `left` count as val.
      if(eph_val && !arrow_can_yield_non_eph_iso_or_trn(left, opt))
        return left;

      AST_GET_CHILDREN(left, inner_left, inner_right);
      viewpoint_downgrade_t inner_d = viewpoint_arrow_downgrade(left, opt);
      VIEWPOINT_DOWNGRADE_SHADOW(left, inner_d);
      bool inner_eph_val = inner_d != VIEWPOINT_DOWNGRADE_NEVER;
      ast_t* new_right = downcast_arrow_left(inner_right, right, eph_val, from,
        opt);
      // Pass pre-downcast `inner_right` so downcasting an inner `trn` to `box`
      // does not keep an enclosing `iso` as `iso` and collapse `iso->box` to
      // `tag`.
      ast_t* new_left = downcast_arrow_left(inner_left, inner_right,
        inner_eph_val, from, opt);

      if((new_left == inner_left) && (new_right == inner_right))
        return left;

      ast_t* res = viewpoint_rebuild_arrow(left, new_left, new_right,
        VIEWPOINT_REBUILD_KEEP, opt);

      if(new_left != inner_left)
        ast_free_unattached(new_left);

      if(new_right != inner_right)
        ast_free_unattached(new_right);

      return (res != NULL) ? res : left;
    }

    default:
      return left;
  }
}

// When a box method is called on an iso or trn receiver, `this->` must not
// adapt through iso or trn (#1887). Replaces isolated capabilities in
// `receiver` where needed, returning a new copy if modified or `receiver`
// otherwise. `from` supplies the source position for recorded capability
// entries.
static ast_t* downcast_iso_trn_receiver_to_ref(ast_t* receiver, ast_t* from,
  pass_opt_t* opt) {
  switch (ast_id(receiver))
  {
    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
      switch (cap_single(receiver))
      {
        case TK_TRN:
        case TK_ISO:
          return convert_cap_and_ephemeral(receiver,
            cap_box_this(cap_single(receiver)), TK_NONE,
            CAPENTRY_LOOKUP_RECEIVER, (from != NULL) ? from : receiver);

        default:
          return receiver;
      }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = unfold_receiver(receiver, opt);

      if(unfolded == NULL)
        return receiver;

      ast_t* result = downcast_iso_trn_receiver_to_ref(unfolded, from, opt);

      if(result != unfolded)
        ast_free_unattached(unfolded);

      return result;
    }

    case TK_ARROW:
    {
      // A receiver with whole-type steps is judged as its least upper bound.
      if(!arrow_mods_empty(receiver))
      {
        ast_t* bound = viewpoint_arrow_lub_target(receiver,
          CAPENTRY_LOOKUP_RECEIVER, (from != NULL) ? from : receiver, opt);

        if(bound == NULL)
          return receiver;

        ast_t* res = downcast_iso_trn_receiver_to_ref(bound, from, opt);

        if(res != bound)
          ast_free_unattached(bound);

        return res;
      }

      AST_GET_CHILDREN(receiver, left, right);
      viewpoint_downgrade_t d = viewpoint_arrow_downgrade(receiver, opt);
      VIEWPOINT_DOWNGRADE_SHADOW(receiver, d);
      bool eph_val = d != VIEWPOINT_DOWNGRADE_NEVER;

      ast_t* downcasted_right = downcast_iso_trn_receiver_to_ref(right, from,
        opt);
      // Pass pre-downcast `right` so downcasting an inner `trn` to `box` does
      // not keep an outer `iso` as `iso` and collapse `iso->box` to `tag`.
      ast_t* downcasted_left = downcast_arrow_left(left, right, eph_val, from,
        opt);

      if((downcasted_left == left) && (downcasted_right == right))
        return receiver;

      ast_t* cur = viewpoint_rebuild_arrow(receiver, downcasted_left,
        downcasted_right, VIEWPOINT_REBUILD_KEEP, opt);

      if(downcasted_left != left)
        ast_free_unattached(downcasted_left);

      if(downcasted_right != right)
        ast_free_unattached(downcasted_right);

      if((cur != NULL) && (ast_id(cur) != TK_ARROW))
      {
        ast_t* final = downcast_iso_trn_receiver_to_ref(cur, from, opt);

        if(final != cur)
        {
          ast_free_unattached(cur);
          cur = final;
        }
      }

      return (cur != NULL) ? cur : receiver;
    }

    default:
      pony_assert(0);
      return NULL;
  }
}

typedef enum
{
  GUARD_FALSE,
  GUARD_TRUE,
  GUARD_UNDECIDED
} guard_result_t;

// Whether a reified guard type has a part that is known only at full
// instantiation: a type parameter, including one of the method's own or one
// in a type alias's type arguments, or `this` from a type argument.
static bool guard_type_open(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_TYPEPARAMREF:
    case TK_THISTYPE:
      return true;

    default: {}
  }

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if(guard_type_open(child))
      return true;
  }

  return false;
}

// Whether a test against a type with no members, such as `Any val`, is
// decided by the subject's own capability alone. That capability is fixed
// when the subject is a nominal type with a single capability, whatever type
// parameters its type arguments name.
static bool cap_decides_guard(ast_t* sub, ast_t* super, pass_opt_t* opt)
{
  if(ast_id(sub) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(sub);

    if(unfolded == NULL)
      return false;

    bool decides = cap_decides_guard(unfolded, super, opt);

    if(unfolded != sub)
      ast_free_unattached(unfolded);

    return decides;
  }

  if(ast_id(sub) != TK_NOMINAL)
    return false;

  switch(ast_id(ast_childidx(sub, 3)))
  {
    case TK_ISO:
    case TK_TRN:
    case TK_REF:
    case TK_VAL:
    case TK_BOX:
    case TK_TAG:
      break;

    default:
      return false;
  }

  return is_top_type(super, true, opt);
}

// Whether a guard type as written mentions `this`.
static bool guard_type_open_this(ast_t* type)
{
  if(ast_id(type) == TK_THISTYPE)
    return true;

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if(guard_type_open_this(child))
      return true;
  }

  return false;
}

// Evaluate a guard before full instantiation: a test whose types are still
// open, or whose check has no answer, is undecided, and `and` and `or` combine
// results with three-valued logic.
static guard_result_t lookup_evaluate_guard(deferred_reification_t* fun,
  ast_t* guard, pass_opt_t* opt)
{
  switch(ast_id(guard))
  {
    case TK_IFTYPEGUARD:
    {
      AST_GET_CHILDREN(guard, subtype, supertype);

      // Reification replaces `this` with the receiver's static type, so look
      // for it before. A guard's subject can't mention `this`.
      if(guard_type_open_this(supertype))
        return GUARD_UNDECIDED;

      ast_t* r_sub = deferred_reify_keep_isects(fun, subtype, opt);
      ast_t* r_super = deferred_reify_keep_isects(fun, supertype, opt);
      guard_result_t result;
      bool stopped = false;

      if(guard_type_open(r_super) ||
        (guard_type_open(r_sub) && !cap_decides_guard(r_sub, r_super, opt)))
        result = GUARD_UNDECIDED;
      else if(is_subtype_constraint_noting_guard(r_sub, r_super, &stopped, opt))
        result = GUARD_TRUE;
      else
        result = stopped ? GUARD_UNDECIDED : GUARD_FALSE;

      ast_free_unattached(r_sub);
      ast_free_unattached(r_super);
      return result;
    }

    case TK_IFTYPEGUARD_AND:
    {
      guard_result_t result = GUARD_TRUE;

      for(ast_t* child = ast_child(guard); child != NULL;
        child = ast_sibling(child))
      {
        guard_result_t r = lookup_evaluate_guard(fun, child, opt);

        if(r == GUARD_FALSE)
          return GUARD_FALSE;

        if(r == GUARD_UNDECIDED)
          result = GUARD_UNDECIDED;
      }

      return result;
    }

    case TK_IFTYPEGUARD_OR:
    {
      guard_result_t result = GUARD_FALSE;

      for(ast_t* child = ast_child(guard); child != NULL;
        child = ast_sibling(child))
      {
        guard_result_t r = lookup_evaluate_guard(fun, child, opt);

        if(r == GUARD_TRUE)
          return GUARD_TRUE;

        if(r == GUARD_UNDECIDED)
          result = GUARD_UNDECIDED;
      }

      return result;
    }

    default:
      pony_assert(0);
      return GUARD_FALSE;
  }
}

// The specialization a call selects, if every guard before it is false and
// its own guard is true before full instantiation. NULL when the default
// method is selected or a guard is undecided: an undecided specialization can
// run, so the call takes the default method's signature, which every
// specialization's signature satisfies.
static ast_t* lookup_select_specialization(ast_t* default_method,
  ast_t* typeparams, ast_t* typeargs, ast_t* thistype, pass_opt_t* opt)
{
  ast_t* parent = ast_parent(default_method);

  if((parent == NULL) || (ast_id(parent) != TK_METHODGROUP))
    return NULL;

  deferred_reification_t* temp = deferred_reify_new(default_method,
    typeparams, typeargs, thistype);
  ast_t* result = NULL;

  for(ast_t* spec = ast_sibling(default_method); spec != NULL;
    spec = ast_sibling(spec))
  {
    ast_t* guard = ast_childidx(spec, 5);
    guard_result_t r = lookup_evaluate_guard(temp, guard, opt);

    if(r == GUARD_UNDECIDED)
    {
      lookup_saw_undecided_guard = true;
      break;
    }

    if(r == GUARD_TRUE)
    {
      result = spec;
      break;
    }
  }

  deferred_reify_free(temp);
  return result;
}

// Whether `from`, a reference to a method, is used without the default of the
// parameter at `index` named `name`: the call supplies the parameter, or it's
// an `addressof`.
static bool unused_default(ast_t* from, size_t index, const char* name)
{
  if(from == NULL)
    return false;

  ast_t* call = ast_parent(from);

  // A call with type arguments, recv.f[A](...), puts them between the call
  // and the method's name.
  if((call != NULL) && (ast_id(call) == TK_QUALIFY))
    call = ast_parent(call);

  if((call != NULL) && (ast_id(call) == TK_ADDRESS))
    return true;

  if((call == NULL) || (ast_id(call) != TK_CALL))
    return false;

  AST_GET_CHILDREN(call, postfix, positional, named);
  ast_t* arg = ast_childidx(positional, index);

  if((arg != NULL) && (ast_id(arg) != TK_NONE))
    return true;

  if(ast_id(named) == TK_NAMEDARGS)
  {
    for(ast_t* n = ast_child(named); n != NULL; n = ast_sibling(n))
    {
      if(ast_name(ast_child(n)) == name)
        return true;
    }
  }

  return false;
}

// Append to `buf` the name of the method or lambda that declares `param`,
// with the name of its type for a method: "T.m".
static void print_param_owner(printbuf_t* buf, ast_t* param)
{
  ast_t* owner = ast_parent(ast_parent(param));

  switch(ast_id(owner))
  {
    case TK_FUN:
    case TK_BE:
    case TK_NEW:
    {
      ast_t* entity = method_entity(owner);

      if((entity != NULL) && (ast_id(ast_child(entity)) == TK_ID))
        printbuf(buf, "%s.", ast_name(ast_child(entity)));

      printbuf(buf, "%s", ast_name(ast_childidx(owner, 1)));
      break;
    }

    default:
      printbuf(buf, "a lambda");
  }
}

// Check the default argument of `param`, a parameter of `method`, that a call
// at `from` needs before the method's own check has reached it. It is checked
// in the frames of the method that declares it. A default that needs itself
// through other defaults is an error.
static bool check_default_param(pass_opt_t* opt, ast_t* from, ast_t* method,
  ast_t* param)
{
  typecheck_t* t = &opt->check;
  ast_t* anchor = t->frame->module;

  if((anchor != NULL) && program_default_check_in_progress(anchor, param))
  {
    printbuf_t* owner = printbuf_new();
    print_param_owner(owner, param);
    ast_error(opt->check.errors, from,
      "default argument of parameter '%s' of '%s' uses itself through "
      "default arguments", ast_name(ast_child(param)), owner->m);
    printbuf_free(owner);

    // The parameters on the cycle, from the one re-entered to the latest.
    astlist_t* cycle = NULL;
    for(astlist_t* p = program_default_checks(anchor); p != NULL;
      p = astlist_next(p))
    {
      cycle = astlist_push(cycle, astlist_data(p));
      if(astlist_data(p) == param)
        break;
    }

    for(astlist_t* p = cycle; p != NULL; p = astlist_next(p))
    {
      ast_t* on_cycle = astlist_data(p);
      printbuf_t* its_owner = printbuf_new();
      print_param_owner(its_owner, on_cycle);
      ast_error_continue(opt->check.errors, ast_child(on_cycle),
        "default argument of parameter '%s' of '%s' is here",
        ast_name(ast_child(on_cycle)), its_owner->m);
      printbuf_free(its_owner);
    }

    astlist_free(cycle);
    return false;
  }

  ast_t* entity = method_entity(method);

  ast_t* file = ast_nearest(method, TK_FILE);
  ast_t* module = (file != NULL) ? ast_parent(file) : NULL;

  if((file == NULL) || (module == NULL) || (entity == NULL))
    return ast_visit_scope(&param, pass_pre_expr, pass_expr, opt, PASS_EXPR)
      == AST_OK;

  frame_push(t, NULL);
  frame_push(t, module);
  frame_push(t, file);
  frame_push(t, entity);
  frame_push(t, method);

  ast_result_t r = ast_visit(&param, pass_pre_expr, pass_expr, opt,
    PASS_EXPR);

  // A check that stopped early didn't end its mark.
  program_default_check_end(anchor, param);

  frame_pop(t);
  frame_pop(t);
  frame_pop(t);
  frame_pop(t);
  frame_pop(t);

  return r == AST_OK;
}

// Whether `type` names `def` as itself or as a member of a union,
// intersection or tuple, following aliases. A type argument doesn't name it.
// `seen` has the aliases that the search has followed. It doesn't have to
// follow one again, because it ends when it finds `def`.
static bool alias_names(ast_t* type, ast_t* def, astlist_t** seen)
{
  if(type == NULL)
    return false;

  switch(ast_id(type))
  {
    case TK_NOMINAL:
      return ast_data(type) == def;

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      {
        if(alias_names(c, def, seen))
          return true;
      }
      return false;

    case TK_ARROW:
      return alias_names(ast_childidx(type, 1), def, seen);

    case TK_TYPEALIASREF:
    {
      ast_t* alias = (ast_t*)ast_data(type);

      if((alias == NULL) || (astlist_find(*seen, alias) != NULL))
        return false;

      *seen = astlist_push(*seen, alias);
      return alias_names(ast_child(ast_childidx(alias, 3)), def, seen);
    }

    default:
      return false;
  }
}

// Whether a public type alias in `def`'s package names `def`. Such a
// type is accessible outside its package.
static bool is_published(ast_t* def)
{
  ast_t* package = ast_nearest(def, TK_MODULE);

  if(package == NULL)
    return false;

  astlist_t* seen = NULL;
  bool result = false;

  for(ast_t* file = ast_child(package); !result && (file != NULL);
    file = ast_sibling(file))
  {
    for(ast_t* e = ast_child(file); !result && (e != NULL); e = ast_sibling(e))
    {
      result = (ast_id(e) == TK_TYPE) &&
        !is_name_private(ast_name(ast_child(e))) &&
        alias_names(ast_child(ast_childidx(e, 3)), def, &seen);
    }
  }

  astlist_free(seen);
  return result;
}

static deferred_reification_t* lookup_nominal(pass_opt_t* opt, ast_t* from,
  ast_t* orig, ast_t* type, const char* name, bool errors, bool allow_private,
  bool check_defaults)
{
  pony_assert(ast_id(type) == TK_NOMINAL);

  ast_t* def = (ast_t*)ast_data(type);
  AST_GET_CHILDREN(def, type_id, typeparams);
  const char* type_name = ast_name(type_id);
  bool cap_set = is_bare_cap_set(type);

  if(is_name_private(type_name) && (from != NULL) && (opt != NULL)
    && !allow_private && !cap_set)
  {
    typecheck_t* t = &opt->check;

    if((ast_nearest(def, TK_MODULE) != t->frame->module) &&
      !is_published(def))
    {
      if(errors)
      {
        ast_error(opt->check.errors, from, "can't lookup fields or methods "
          "on private types from other modules");
      }

      return NULL;
    }
  }

  ast_t* find = lookup_member_def(def, name);

  if(find != NULL)
  {
    switch(ast_id(find))
    {
      case TK_FVAR:
      case TK_FLET:
      case TK_EMBED:
        break;

      case TK_NEW:
      case TK_BE:
      case TK_FUN:
      {
        if((opt != NULL) && !lookup_member_defaults)
        {
          ast_t* spec = lookup_select_specialization(find, typeparams,
            ast_childidx(type, 2), orig, opt);

          if(spec != NULL)
            find = spec;
        }

        // Typecheck default args immediately.
        if((opt != NULL) && check_defaults)
        {
          AST_GET_CHILDREN(find, cap, id, typeparams, params);
          ast_t* param = ast_child(params);

          while(param != NULL)
          {
            AST_GET_CHILDREN(param, name, type, def_arg);

            // A default is checked when a call needs it, and only then: a
            // default the call doesn't use can be one whose check is what
            // led here.
            if((ast_id(def_arg) != TK_NONE) && (ast_type(def_arg) == NULL) &&
              !unused_default(from, ast_index(param),
                ast_name(ast_child(param))))
            {
              // A provided method's default is checked once, in the trait
              // that it comes from, and taken from there.
              ast_t* member = provided_signature_source(find, opt);
              ast_t* checked_in = (member != NULL) ? member : find;
              ast_t* checked = (member != NULL) ?
                ast_childidx(ast_childidx(member, 3), ast_index(param)) :
                param;
              ast_t* checked_arg = ast_childidx(checked, 2);

              if(ast_type(checked_arg) == NULL)
              {
                ast_t* child = ast_child(checked_arg);

                if(ast_id(child) == TK_CALL)
                  ast_settype(child, ast_from(child, TK_INFERTYPE));

                // A default argument is its own expression: the union
                // lookup flags don't apply to the calls in it.
                bool outer_defaults = lookup_member_defaults;
                bool outer_undecided = lookup_saw_undecided_guard;
                lookup_member_defaults = false;
                bool ok = check_default_param(opt, from, checked_in, checked);
                lookup_member_defaults = outer_defaults;
                lookup_saw_undecided_guard = outer_undecided;

                if(!ok)
                  return NULL;
              }

              if((member != NULL) &&
                !take_provided_default(find, param, opt))
                return NULL;

              def_arg = ast_childidx(param, 2);

              if(!coerce_literals(&def_arg, type, opt))
                return NULL;
            }

            param = ast_sibling(param);
          }
        }
        break;
      }

      default:
        pony_assert(0);
        find = NULL;
    }
  }

  if(find == NULL)
  {
    if(errors)
    {
      if(type_name[0] == '$')
      {
        ast_error(opt->check.errors, from,
          "couldn't find '%s' in anonymous type", name);

        ast_t* members = ast_childidx(def, 4);
        ast_t* member = ast_child(members);

        while(member != NULL)
        {
          if((ast_id(member) == TK_FUN) || (ast_id(member) == TK_BE) ||
            (ast_id(member) == TK_METHODGROUP))
          {
            ast_t* m = (ast_id(member) == TK_METHODGROUP)
              ? ast_child(member) : member;
            ast_t* member_id = ast_childidx(m, 1);
            const char* member_name = ast_name(member_id);

            if(member_name[0] != '$' && member_name[0] != '_')
              ast_error_continue(opt->check.errors, member,
                "it has a method named '%s'", member_name);
          }

          member = ast_sibling(member);
        }
      } else {
        ast_error(opt->check.errors, from, "couldn't find '%s' in '%s'", name,
          cap_set ? ast_print_type(type, opt->strtab) : type_name);
      }
    }

    return NULL;
  }

  if(is_name_private(name) && (from != NULL) && (opt != NULL) && !allow_private)
  {
    typecheck_t* t = &opt->check;

    switch(ast_id(find))
    {
      case TK_FVAR:
      case TK_FLET:
      case TK_EMBED:
        if(t->frame->type != def)
        {
          if(errors)
          {
            ast_error(opt->check.errors, from,
              "can't lookup private fields from outside the type");
          }

          return NULL;
        }
        break;

      case TK_NEW:
      case TK_BE:
      case TK_FUN:
      {
        if(!lookup_check_private_method(opt, from, def, name, errors))
          return NULL;
        break;
      }

      default:
        pony_assert(0);
        return NULL;
    }

    if(name == stringtab(opt->strtab, "_final"))
    {
      switch(ast_id(find))
      {
        case TK_NEW:
        case TK_BE:
        case TK_FUN:
          if(errors)
            ast_error(opt->check.errors, from,
              "can't lookup a _final function");

          return NULL;

        default: {}
      }
    } else if((name == stringtab(opt->strtab, "_init")) && (ast_id(def) == TK_PRIMITIVE)) {
      switch(ast_id(find))
      {
        case TK_NEW:
        case TK_BE:
        case TK_FUN:
          break;

        default:
          pony_assert(0);
      }

      if(errors)
        ast_error(opt->check.errors, from,
          "can't lookup an _init function on a primitive");

      return NULL;
    } else if((name == stringtab(opt->strtab, "_init")) &&
      (ast_id(def) == TK_TRAIT) && (ast_id(find) == TK_FUN) &&
      ((ast_id(ast_child(find)) == TK_BOX) ||
        (ast_id(ast_child(find)) == TK_VAL)) &&
      (ast_id(ast_childidx(find, 2)) == TK_NONE) &&
      (ast_childcount(ast_childidx(find, 3)) == 0)) {
      // A primitive can provide this _init as its own, and only the runtime
      // calls that. verify_primitive_init requires a primitive's _init to be
      // a box function with no type parameters or parameters, and a box
      // function also provides a val one.
      if(errors)
        ast_error(opt->check.errors, from,
          "can't lookup an _init function that a primitive can provide");

      return NULL;
    }
  }

  ast_t* typeargs = ast_childidx(type, 2);

  ast_t* orig_initial = orig;
  if(ast_id(find) == TK_FUN && ast_id(ast_child(find)) == TK_BOX)
    orig = downcast_iso_trn_receiver_to_ref(orig, from, opt);

  deferred_reification_t* reified = deferred_reify_new(find, typeparams,
    typeargs, orig);

  // free if we made a copy of orig
  if(orig != orig_initial)
    ast_free(orig);

  return reified;
}

// What `this` stands for in a method that a call at `from` runs on `type`, a
// receiver or a member of one. `this_cap` is what lookup_this_cap gives for the
// whole receiver. The caller frees the result.
static ast_t* lookup_this_type(ast_t* type, token_id this_cap, ast_t* from)
{
  if(this_cap == TK_NONE)
    return ast_dup(type);

  // This records the change, so a type argument that later replaces a type
  // parameter in `type` gets the capability too.
  return convert_cap_and_ephemeral(type, this_cap, TK_NONE,
    CAPENTRY_LOOKUP_RECEIVER, (from != NULL) ? from : type);
}

// lookup_nominal, with `this_cap` as the capability of `this` unless that's
// TK_NONE.
static deferred_reification_t* lookup_with_this(pass_opt_t* opt, ast_t* from,
  ast_t* orig, token_id this_cap, ast_t* type, const char* name, bool errors,
  bool allow_private, bool check_defaults)
{
  if(this_cap == TK_NONE)
    return lookup_nominal(opt, from, orig, type, name, errors, allow_private,
      check_defaults);

  ast_t* this_type = lookup_this_type(orig, this_cap, from);
  deferred_reification_t* result = lookup_nominal(opt, from, this_type, type,
    name, errors, allow_private, check_defaults);
  ast_free_unattached(this_type);
  return result;
}

// The type parameter that `def`'s constraint names, or NULL.
static ast_t* constraint_typeparam_def(ast_t* def)
{
  ast_t* constraint = ast_childidx(def, 1);

  if(ast_id(constraint) != TK_TYPEPARAMREF)
    return NULL;

  return (ast_t*)ast_data(constraint);
}

// Whether `def` is on a loop of bare type parameter constraints, as in
// `[A: B, B: A]`. An unconstrained `[A]` has the constraint `A`, a loop of
// one. Such a loop constrains nothing. A type parameter whose chain only
// leads into a loop, such as `C` in `[C: B, B: A, A: B]`, isn't on it.
static bool on_constraint_loop(ast_t* def)
{
  ast_t* slow = def;
  ast_t* fast = def;

  while(true)
  {
    for(int i = 0; i < 2; i++)
    {
      fast = constraint_typeparam_def(fast);

      if(fast == NULL)
        return false;

      if(fast == def)
        return true;
    }

    slow = constraint_typeparam_def(slow);

    // A loop that doesn't pass through `def`.
    if(slow == fast)
      return false;
  }
}

// The type that `ref`, a reference to a type alias or a type parameter, leads
// to: what the alias unfolds to, or the type parameter's constraint. NULL if
// there is none. The caller frees it with ast_free_unattached.
static ast_t* referenced_type(ast_t* ref)
{
  if(ast_id(ref) == TK_TYPEALIASREF)
    return typealias_unfold(ref);

  ast_t* def = (ast_t*)ast_data(ref);
  return on_constraint_loop(def) ? NULL : ast_childidx(def, 1);
}

static bool has_type(astlist_t* list, ast_t* type)
{
  for(astlist_t* t = list; t != NULL; t = astlist_next(t))
  {
    if(type_same_tree(astlist_data(t), type))
      return true;
  }

  return false;
}

static bool same_or_null(ast_t* a, ast_t* b)
{
  return (a == b) || ((a != NULL) && (b != NULL) && type_same_tree(a, b));
}

// Whether `a` and `b` are the same method with the same types in it.
static bool same_reification(deferred_reification_t* a,
  deferred_reification_t* b)
{
  return (a->ast == b->ast) && (a->others == NULL) && (b->others == NULL) &&
    same_or_null(a->thistype, b->thistype) &&
    same_or_null(a->type_typeargs, b->type_typeargs) &&
    same_or_null(a->type_typeparams, b->type_typeparams) &&
    same_or_null(a->method_typeargs, b->method_typeargs) &&
    same_or_null(a->method_typeparams, b->method_typeparams);
}

token_id lookup_this_cap(ast_t* type)
{
  if(ast_id(type) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(type);

    if(unfolded == NULL)
      return TK_NONE;

    token_id cap = lookup_this_cap(unfolded);
    ast_free_unattached(unfolded);
    return cap;
  }

  return (ast_id(type) == TK_UNIONTYPE) ? cap_dispatch(type) : TK_NONE;
}

// Make `orig`, with the capability `this_cap` if that isn't TK_NONE, what
// `this` stands for in `method`. This has the same iso/trn-to-ref downcast that
// lookup_nominal applies.
static void set_thistype(deferred_reification_t* method, ast_t* orig,
  token_id this_cap, ast_t* from, pass_opt_t* opt)
{
  ast_t* thistype = lookup_this_type(orig, this_cap, from);

  if((ast_id(method->ast) == TK_FUN) &&
    (ast_id(ast_child(method->ast)) == TK_BOX))
  {
    ast_t* downcast = downcast_iso_trn_receiver_to_ref(thistype, from, opt);

    if(downcast != thistype)
      ast_free(thistype);

    thistype = downcast;
  }

  ast_free(method->thistype);
  method->thistype = thistype;
  deferred_reify_changed(method);

  for(deferred_other_t* o = method->others; o != NULL; o = o->next)
  {
    if(o->method->thistype != NULL)
      set_thistype(o->method, orig, this_cap, from, opt);
  }
}

// Add the types in `stack` to `m`'s `called_on`.
static void push_called_on(found_method_t* m, type_stack_t* stack)
{
  for(type_stack_t* t = stack; t != NULL; t = t->outer)
  {
    if(t->type != NULL)
      m->called_on = astlist_push(m->called_on, ast_dup(t->type));
  }
}

static void add_method(found_methods_t* found, deferred_reification_t* method,
  ast_t* from, pass_opt_t* opt)
{
  switch(ast_id(method->ast))
  {
    case TK_NEW:
    case TK_FUN:
    case TK_BE:
      break;

    default:
      return;
  }

  found_method_t* m = POOL_ALLOC(found_method_t);
  m->method = method->ast;
  m->reify = deferred_reify_dup(method);
  m->called_on = NULL;

  // A call on a type parameter has it as `this`, not a member of its
  // constraint.
  if((found->receiver != NULL) && (m->reify->thistype != NULL))
    set_thistype(m->reify, found->receiver, found->this_cap, from, opt);

  push_called_on(m, found->called_on);
  m->next = found->first;
  found->first = m;
}

// Whether each member of a union counts by itself, whatever the union's other
// members have. Inside an intersection they do: `((A | B) & C)` is
// `((A & C) | (B & C))`.
static bool counts_union_members(found_methods_t* found)
{
  return (found != NULL) && (found->each_member ||
    (found->in_isect && (found->called_on != NULL)));
}

static void free_method(found_method_t* m)
{
  while(m->called_on != NULL)
  {
    ast_t* type;
    m->called_on = astlist_pop(m->called_on, &type);
    ast_free_unattached(type);
  }

  deferred_reify_free(m->reify);
  POOL_FREE(found_method_t, m);
}

// Drop the methods found after `first`, or all of them when `first` is NULL.
static void drop_methods(found_methods_t* found, found_method_t* first)
{
  while(found->first != first)
  {
    found_method_t* m = found->first;
    found->first = m->next;
    free_method(m);
  }
}

// Remove repeats from `found`. When the lookup found the same method earlier,
// drop the types in `called_on` that the earlier entry has too, and drop the
// later entry if no types are left. The order of the others doesn't change.
//
// An entry can start with no types: lookup_and_record leaves out the types
// around the reference, so only a method on a union's member inside it has any.
// Dropping that entry is safe, because a call that can run the method there can
// also run it as a union's member (see call_may_run in expr/call.c).
static void remove_repeats(found_methods_t* found)
{
  for(found_method_t** link = &found->first; *link != NULL;)
  {
    found_method_t* m = *link;
    bool repeated = false;

    // The lookup found the later ones in the list first.
    for(found_method_t* e = m->next; !repeated && (e != NULL); e = e->next)
    {
      if(!same_reification(e->reify, m->reify))
        continue;

      astlist_t* rest = NULL;

      while(m->called_on != NULL)
      {
        ast_t* type;
        m->called_on = astlist_pop(m->called_on, &type);

        if(has_type(e->called_on, type))
          ast_free_unattached(type);
        else
          rest = astlist_push(rest, type);
      }

      m->called_on = rest;
      repeated = rest == NULL;
    }

    if(repeated)
    {
      *link = m->next;
      free_method(m);
    } else {
      link = &m->next;
    }
  }
}

// Add copies of `list`, the methods collected for a reference, to `found`. Each
// copy also gets the types in `found->called_on`.
static void add_copies(found_methods_t* found, found_method_t* list)
{
  found_method_t** end = &found->first;
  found_method_t* rest = found->first;

  for(found_method_t* m = list; m != NULL; m = m->next)
  {
    found_method_t* copy = POOL_ALLOC(found_method_t);
    copy->method = m->method;
    copy->reify = deferred_reify_dup(m->reify);
    copy->called_on = NULL;

    for(astlist_t* t = m->called_on; t != NULL; t = astlist_next(t))
      copy->called_on = astlist_push(copy->called_on,
        ast_dup(astlist_data(t)));

    push_called_on(copy, found->called_on);
    *end = copy;
    end = &copy->next;
  }

  *end = rest;
}

static void ref_result_free(void* result)
{
  ref_result_t* r = (ref_result_t*)result;
  deferred_reify_free(r->method);
  found_method_free(r->list);
  POOL_FREE(ref_result_t, r);
}

// `member`, a union's member, as the type parameters and arrows that the lookup
// is inside make it. Unattached, unless it's `member` itself.
static ast_t* view_member(found_methods_t* found, ast_t* member,
  pass_opt_t* opt)
{
  ast_t* type = member;

  for(type_stack_t* v = found->views; v != NULL; v = v->outer)
  {
    ast_t* viewed = (ast_id(v->type) == TK_ARROW) ?
      viewpoint_rebuild_arrow(v->type, ast_child(v->type), type,
        VIEWPOINT_REBUILD_KEEP, opt) :
      reify_typeparamref_typearg(v->type, type, opt);

    if((viewed == NULL) || (viewed == type))
      continue;

    if(type != member)
      ast_free_unattached(type);

    type = viewed;
  }

  return type;
}

// Whether the receiver can be a `member`, a member of a union that the lookup
// is on. False only when the constraint of a type parameter around the union
// rules it out.
static bool receiver_can_be(found_methods_t* found, ast_t* member,
  pass_opt_t* opt)
{
  for(type_stack_t* v = found->views; v != NULL; v = v->outer)
  {
    // Outside an arrow, or a change to the type parameter's capability, the
    // member has another capability than the one it's written with. The
    // constraints there can't be compared with `member`.
    if(ast_id(v->type) != TK_TYPEPARAMREF)
      return true;

    if(!typeparam_can_be((ast_t*)ast_data(v->type), member, opt))
      return false;

    if(!cap_series_empty(v->type) || (type_eph(v->type) != TK_NONE))
      return true;
  }

  return true;
}

// Whether the receiver can be a member of `type`, a union that the lookup is
// on.
static bool receiver_can_be_any(found_methods_t* found, ast_t* type,
  pass_opt_t* opt)
{
  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    if(receiver_can_be(found, child, opt))
      return true;
  }

  return false;
}

// The method type arguments of a call that uses `method`: the first `written`
// of `typeargs`, with the method's own defaults for the rest. With `all`,
// `written` is all of them, so the method's defaults don't count. NULL if the
// method doesn't accept them. Without `concrete`, it accepts a type argument
// that has to be concrete and isn't. When `receiver` isn't NULL, it's what
// `this` stands for, with `this_cap` as for set_thistype. The caller frees the
// result.
static ast_t* typeargs_for_method(deferred_reification_t* method,
  ast_t* receiver, token_id this_cap, ast_t* typeargs, size_t written,
  bool all, bool concrete, ast_t* from, pass_opt_t* opt)
{
  // A constraint can mention `this`, which is the receiver of the call. A union
  // around the intersection compares its members' methods with `this` as each
  // member, so change only a copy.
  deferred_reification_t* on_receiver = NULL;

  if((receiver != NULL) && (method->thistype != NULL))
  {
    on_receiver = deferred_reify_dup(method);
    set_thistype(on_receiver, receiver, this_cap, from, opt);
  }

  ast_t* r_method = deferred_reify_method_def(
    (on_receiver != NULL) ? on_receiver : method, method->ast, opt);
  deferred_reify_free(on_receiver);

  ast_t* typeparams = ast_dup(ast_childidx(r_method, 2));
  ast_free_unattached(r_method);
  ast_t* result = NULL;

  if(ast_id(typeparams) != TK_NONE)
  {
    result = ast_from(typeargs, TK_TYPEARGS);
    ast_t* typearg = ast_child(typeargs);

    for(size_t i = 0; i < written; i++)
    {
      ast_append(result, typearg);
      typearg = ast_sibling(typearg);
    }

    bool ok = (all ?
        (ast_childcount(typeparams) == written) :
        reify_defaults(typeparams, result, false, opt)) &&
      (concrete ? check_constraints(NULL, typeparams, result, false, opt) :
        typeargs_meet_constraints(typeparams, result, opt));

    if(!ok)
    {
      ast_free_unattached(result);
      result = NULL;
    }
  }

  ast_free_unattached(typeparams);
  return result;
}

// Whether `method` accepts a call's method type arguments. `typeargs` is NULL
// when the call has none, and then only a method without type parameters
// accepts them. The other arguments are those of typeargs_for_method.
static bool accepts_typeargs(deferred_reification_t* method, ast_t* receiver,
  token_id this_cap, ast_t* typeargs, size_t written, bool all, bool concrete,
  ast_t* from, pass_opt_t* opt)
{
  if(typeargs == NULL)
    return ast_id(ast_childidx(method->ast, 2)) == TK_NONE;

  ast_t* own = typeargs_for_method(method, receiver, this_cap, typeargs,
    written, all, concrete, from, opt);
  bool ok = own != NULL;
  ast_free_unattached(own);
  return ok;
}

// Whether `method`, found on one member of an intersection, isn't a field and
// accepts the call's method type arguments. Accepts any type arguments when
// `found->check_typeargs` is false, or when `method` is bare and the call is a
// chain. A constructor can't be chained. Doesn't check the receiver's
// capability.
static bool call_can_use(found_methods_t* found, deferred_reification_t* method,
  ast_t* from, pass_opt_t* opt)
{
  bool for_chain = found->called_on == NULL;

  if((ast_id(method->ast) != TK_FUN) && (ast_id(method->ast) != TK_BE) &&
    (for_chain || (ast_id(method->ast) != TK_NEW)))
    return false;

  // A chain can't use a type with a bare member method, whatever its type
  // arguments are.
  if(!found->check_typeargs ||
    (for_chain && (ast_id(ast_child(method->ast)) == TK_AT)))
    return true;

  // A chain has all of the call's type arguments, defaults included.
  return accepts_typeargs(method, found->receiver, found->this_cap,
    found->typeargs, found->written, for_chain, true, from, opt);
}

// Look up `name` on `type`: the constraint of `view` when that's a type
// parameter, or its right side when it's an arrow.
static deferred_reification_t* lookup_in_view(pass_opt_t* opt, ast_t* from,
  ast_t* orig, ast_t* call_type, ast_t* view, ast_t* type, const char* name,
  bool errors, bool allow_private, found_methods_t* found,
  lookup_memo_t* memo)
{
  if(found == NULL)
    return lookup_base(opt, from, orig, call_type, type, name, errors,
      allow_private, found, memo);

  type_stack_t views = {view, found->views};
  lookup_memo_t inner = {memo->receiver, NULL, memo->skip_defaults,
    memo->this_cap};
  found->views = &views;
  deferred_reification_t* result = lookup_base(opt, from, orig, call_type,
    type, name, errors, allow_private, found, &inner);
  found->views = views.outer;
  ref_memo_free(inner.refs);
  return result;
}

static deferred_reification_t* lookup_typeparam(pass_opt_t* opt, ast_t* from,
  ast_t* orig, ast_t* call_type, ast_t* type, const char* name, bool errors,
  bool allow_private, found_methods_t* found, lookup_memo_t* memo)
{
  ast_t* def = (ast_t*)ast_data(type);
  ast_t* constraint = ast_childidx(def, 1);

  if(on_constraint_loop(def))
  {
    if(errors)
    {
      ast_t* type_id = ast_child(def);
      const char* type_name = ast_name(type_id);
      ast_error(opt->check.errors, from, "couldn't find '%s' in '%s'",
        name, type_name);
    }

    return NULL;
  }

  bool outermost = (found != NULL) && (found->receiver == NULL);

  if(outermost)
    found->receiver = orig;

  // Lookup on the constraint instead.
  deferred_reification_t* result = lookup_in_view(opt, from, orig, call_type,
    type, constraint, name, errors, allow_private, found, memo);

  if(outermost)
    found->receiver = NULL;

  // The constraint lookup may have set thistype to one member of an
  // intersection or union constraint. The actual receiver is the type parameter
  // itself.
  if((result != NULL) && (result->thistype != NULL))
    set_thistype(result, orig, memo->this_cap, from, opt);

  return result;
}

static deferred_reification_t* lookup_isect(pass_opt_t* opt, ast_t* from,
  ast_t* call_type, ast_t* type, const char* name, bool errors,
  bool allow_private, found_methods_t* found, lookup_memo_t* memo);

static deferred_reification_t* lookup_union_members(pass_opt_t* opt,
  ast_t* from, ast_t* orig, ast_t* call_type, ast_t* type, const char* name,
  bool errors, bool allow_private, found_methods_t* found,
  lookup_memo_t* memo)
{
  // A type parameter or an arrow around the union can give its members another
  // capability than the one they're written with. call_type is NULL when
  // a type parameter or an arrow is around a type that contains this union.
  bool written_cap = (call_type == orig) &&
    (ast_id(orig) != TK_TYPEPARAMREF) && (ast_id(orig) != TK_ARROW);
  ast_t* child = ast_child(type);
  deferred_reification_t* result = NULL;
  ast_t* reified_result = NULL;
  bool ok = true;
  bool need_called_on = (found != NULL) && (found->called_on != NULL);

  // If the constraints rule every member out, the receiver is never one of
  // them. Every member counts then, so that the call still has a method.
  bool can_be_any = need_called_on && receiver_can_be_any(found, type, opt);

  while(child != NULL)
  {
    type_stack_t called_on = {NULL, NULL};
    found_method_t* found_first = (found != NULL) ? found->first : NULL;

    if(need_called_on)
    {
      called_on.type = view_member(found, child, opt);
      called_on.outer = found->called_on;
      found->called_on = &called_on;
    }

    deferred_reification_t* r = lookup_base(opt, from, child,
      written_cap ? child : NULL, child, name, errors, allow_private, found,
      memo);

    if(need_called_on)
    {
      found->called_on = called_on.outer;

      if(called_on.type != child)
        ast_free_unattached(called_on.type);

      if(can_be_any && !receiver_can_be(found, child, opt))
        drop_methods(found, found_first);
    }

    if(r == NULL)
    {
      // All possible types in the union must have this. One that has it but
      // gave NULL has reported why.
      if(errors && !lookup_has_member(child, name))
      {
        ast_error(opt->check.errors, from, "couldn't find %s in %s",
          name, ast_print_type(child, opt->strtab));
      }

      ok = false;
    } else {
      switch(ast_id(r->ast))
      {
        case TK_FVAR:
        case TK_FLET:
        case TK_EMBED:
          if(errors)
          {
            ast_error(opt->check.errors, from,
              "can't lookup field %s in %s in a union type",
              name, ast_print_type(child, opt->strtab));
          }

          deferred_reify_free(r);
          ok = false;
          break;

        default:
        {
          errorframe_t frame = NULL;
          errorframe_t* pframe = errors ? &frame : NULL;

          if(result == NULL)
          {
            // If we don't have a result yet, use this one.
            result = r;
          } else {
            if(reified_result == NULL)
              reified_result = deferred_reify_method_def_apart(result,
                result->ast, type, opt);

            ast_t* reified_r = deferred_reify_method_def_apart(r, r->ast, type,
              opt);

            // The members can disagree on whether they need a concrete type
            // argument. lookup_check_concrete checks the call against each.
            if(!is_subtype_fun_for_call(reified_r, reified_result,
              pframe, opt))
            {
              if(is_subtype_fun_for_call(reified_result, reified_r,
                pframe, opt))
              {
                // Use the supertype function. Require the most specific
                // arguments and return the least specific result.
                if(errors)
                  errorframe_discard(pframe);

                deferred_reify_add_other(r, reified_r, result, reified_result,
                  TK_UNIONTYPE, opt);
                ast_free_unattached(reified_result);
                reified_result = reified_r;
                result = r;
              } else {
                if(errors)
                {
                  errorframe_t frame = NULL;
                  ast_error_frame(&frame, from,
                    "a member of the union type has an incompatible method "
                    "signature");
                  errorframe_append(&frame, pframe);
                  errorframe_report(&frame, opt->check.errors);
                }

                ast_free_unattached(reified_r);
                deferred_reify_free(r);
                ok = false;
              }
            } else {
              deferred_reify_add_other(result, reified_result, r, reified_r,
                TK_UNIONTYPE, opt);
              ast_free_unattached(reified_r);
            }
          }
          break;
        }
      }
    }

    child = ast_sibling(child);
  }

  if(reified_result != NULL)
    ast_free_unattached(reified_result);

  if(!ok)
  {
    deferred_reify_free(result);
    result = NULL;
  }

  return result;
}

// A call on a union takes the members' selected specializations when one
// signature satisfies them all and every member's guard was decided.
// Otherwise it takes the members' default methods. Each member's
// specializations satisfy its own default, so whichever one a member selects
// at full instantiation can run behind the default's signature.
static deferred_reification_t* lookup_union(pass_opt_t* opt, ast_t* from,
  ast_t* orig, ast_t* call_type, ast_t* type, const char* name, bool errors,
  bool allow_private, found_methods_t* found, lookup_memo_t* memo)
{
  found_method_t* found_first = (found != NULL) ? found->first : NULL;
  found_method_t* selected = found_first;

  if(!lookup_member_defaults)
  {
    bool outer_undecided = lookup_saw_undecided_guard;
    lookup_saw_undecided_guard = false;
    deferred_reification_t* r = lookup_union_members(opt, from, orig, call_type,
      type, name, false, allow_private, found, memo);
    bool undecided = lookup_saw_undecided_guard;
    lookup_saw_undecided_guard = outer_undecided || undecided;

    if((r != NULL) && !undecided)
      return r;

    if(r != NULL)
      deferred_reify_free(r);

    if(counts_union_members(found))
    {
      // Set these aside, in case the default methods don't agree either.
      selected = found->first;
      found->first = found_first;
    } else if(found != NULL) {
      drop_methods(found, found_first);
    }
  }

  bool outer = lookup_member_defaults;
  lookup_member_defaults = true;
  deferred_reification_t* r = lookup_union_members(opt, from, orig, call_type,
    type, name, errors, allow_private, found, memo);
  lookup_member_defaults = outer;

  if(selected != found_first)
  {
    // Without one signature for the whole union, each member uses the method
    // that it selects.
    found_method_t* unused = (r != NULL) ? selected : found->first;
    found_method_t* used = (r != NULL) ? found->first : selected;
    found->first = unused;
    drop_methods(found, found_first);
    found->first = used;
  }

  if((r == NULL) && (found != NULL) && !counts_union_members(found))
  {
    drop_methods(found, found_first);

    if(found->check_typeargs)
    {
      // The call checks its type arguments against only one member's method.
      // Another member can be an intersection whose methods don't accept them,
      // and any of its methods can be the one that runs.
      found->check_typeargs = false;
      r = lookup_union(opt, from, orig, call_type, type, name, errors,
        allow_private, found, memo);
      found->check_typeargs = true;
    }
  }

  return r;
}

bool cap_can_recover(token_id cap)
{
  switch(cap)
  {
    case TK_ISO:
    case TK_TRN:
    case TK_VAL:
    case TK_TAG:
      return false;

    case TK_REF:
    case TK_BOX:
      return true;

    default:
      pony_assert(0);
      return false;
  }
}

void receiver_check_types(pass_opt_t* opt, ast_t* call, ast_t* lhs,
  ast_t* r_type, token_id cap, bool can_recover, ast_t** a_type,
  ast_t** t_type)
{
  *t_type = convert_cap_and_ephemeral(r_type, cap, TK_EPHEMERAL, CAPENTRY_NEED,
    lhs);

  if(can_recover && cap_can_recover(cap))
    *a_type = unisolated(r_type, call, opt);
  else
    *a_type = r_type;
}

bool receiver_type_may_call(pass_opt_t* opt, ast_t* call, ast_t* lhs,
  ast_t* r_type, token_id cap, bool can_recover)
{
  ast_t* a_type;
  ast_t* t_type;
  receiver_check_types(opt, call, lhs, r_type, cap, can_recover, &a_type,
    &t_type);
  bool ok = is_subtype(a_type, t_type, NULL, opt);

  if(a_type != r_type)
    ast_free_unattached(a_type);

  ast_free_unattached(t_type);
  return ok;
}

bool method_checks_receiver(ast_t* method)
{
  return (ast_id(method) == TK_FUN) && (ast_id(ast_child(method)) != TK_AT);
}

// Whether a call on `receiver` can run `method`. A call whose arguments rule
// out recovering the receiver can still fail.
static bool receiver_may_run(ast_t* receiver, deferred_reification_t* method,
  ast_t* from, pass_opt_t* opt)
{
  if(!method_checks_receiver(method->ast))
    return true;

  switch(ast_id(receiver))
  {
    case TK_UNIONTYPE:
      // Each member only has to match itself with the method's capability.
      // Comparing the whole union would compare each member with all of them.
      for(ast_t* child = ast_child(receiver); child != NULL;
        child = ast_sibling(child))
      {
        if(!receiver_may_run(child, method, from, opt))
          return false;
      }

      return true;

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = unfold_receiver(receiver, opt);

      if(unfolded == NULL)
        return false;

      bool ok = receiver_may_run(unfolded, method, from, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    default:
      return receiver_type_may_call(opt, from, from, receiver,
        ast_id(ast_child(method->ast)), true);
  }
}

// Replace `*best` with `method` if `*best` is NULL, or if the signature of
// `method` is a subtype of that of `*best` and not equal to it: it takes the
// least specific arguments and returns the most specific result. If one of the
// signatures is a subtype of the other, the types of the method that goes are
// joined into the signature of the one that stays. Takes ownership of `method`.
// `*signature` is the signature of `*best`, or NULL when nothing needed it yet.
// The caller frees both. `whole` is as in method_call_t.
static void keep_best_method(pass_opt_t* opt, ast_t* whole,
  deferred_reification_t** best, ast_t** signature,
  deferred_reification_t* method)
{
  if(*best == NULL)
  {
    *best = method;
    return;
  }

  if(*signature == NULL)
    *signature = deferred_reify_method_def_apart(*best, (*best)->ast, whole,
      opt);

  ast_t* r_method = deferred_reify_method_def_apart(method, method->ast, whole,
    opt);

  // Only the signatures choose the method. If they are equal, the first one
  // stays, whichever needs a concrete type argument. Default arguments don't
  // count here: lookup_omitted_default looks at those of all the members.
  // TODO(#6992): when neither function is a subtype of the other, the first
  // member's parameter types decide which arguments fit, a `__loc` included.
  if(is_subtype_fun_for_call(*signature, r_method, NULL, opt))
  {
    deferred_reify_add_other(*best, *signature, method, r_method, TK_ISECTTYPE,
      opt);
    ast_free_unattached(r_method);
  } else if(is_subtype_fun_for_call(r_method, *signature, NULL, opt)) {
    deferred_reify_add_other(method, r_method, *best, *signature, TK_ISECTTYPE,
      opt);
    ast_free_unattached(*signature);
    *signature = r_method;
    *best = method;
  } else {
    ast_free_unattached(r_method);
    deferred_reify_free(method);
  }
}

// The method of an intersection: the first member's, or a later one's when that
// is a subtype of it. Its signature also has the types of each other member's
// method that is a subtype or a supertype of it. When `receiver` isn't NULL,
// only methods that it can call count.
static deferred_reification_t* isect_pick(pass_opt_t* opt, ast_t* from,
  ast_t* type, ast_t* receiver, const char* name, bool allow_private,
  found_methods_t* found, lookup_memo_t* memo)
{
  deferred_reification_t* result = NULL;
  ast_t* reified_result = NULL;

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    found_method_t* found_first = (found != NULL) ? found->first : NULL;
    deferred_reification_t* r = lookup_base(opt, from, child, receiver, child,
      name, false, allow_private, found, memo);

    if(r == NULL)
      continue;

    if((found != NULL) && !call_can_use(found, r, from, opt))
    {
      if(!counts_union_members(found))
        drop_methods(found, found_first);

      deferred_reify_free(r);
      continue;
    }

    token_id id = ast_id(r->ast);

    // Ignore fields, and methods that the receiver can't call.
    if((id == TK_FVAR) || (id == TK_FLET) || (id == TK_EMBED) ||
      ((receiver != NULL) && !receiver_may_run(receiver, r, from, opt)))
    {
      deferred_reify_free(r);
      continue;
    }

    keep_best_method(opt, type, &result, &reified_result, r);
  }

  ast_free_unattached(reified_result);
  return result;
}

static deferred_reification_t* lookup_isect(pass_opt_t* opt, ast_t* from,
  ast_t* call_type, ast_t* type, const char* name, bool errors,
  bool allow_private, found_methods_t* found, lookup_memo_t* memo)
{
  size_t error_count = errors_get_count(opt->check.errors);
  bool outer_isect = (found != NULL) && found->in_isect;

  if(found != NULL)
    found->in_isect = true;

  deferred_reification_t* result = isect_pick(opt, from, type, NULL, name,
    allow_private, found, memo);

  if(found != NULL)
  {
    found->in_isect = outer_isect;

    // With `found`, isect_pick skips methods that reject the call's type
    // arguments, so it can return another method than it does without `found`.
    // A union compares the returned method with those of its other members, so
    // return the one that a lookup without `found` gives.
    if(result != NULL)
    {
      deferred_reify_free(result);
      result = isect_pick(opt, from, type, NULL, name, allow_private, NULL,
        memo);
    }
  }

  // If the receiver can't call that method, use one that it can. Without `from`
  // the lookup isn't for a call in the source, so there's no receiver to check.
  if((result != NULL) && (call_type != NULL) && (from != NULL) &&
    !receiver_may_run(call_type, result, from, opt))
  {
    lookup_memo_t inner = {call_type, NULL, memo->skip_defaults,
      memo->this_cap};
    deferred_reification_t* callable = isect_pick(opt, from, type, call_type,
      name, allow_private, NULL,
      (memo->receiver == call_type) ? memo : &inner);
    ref_memo_free(inner.refs);

    if(callable != NULL)
    {
      deferred_reify_free(result);
      result = callable;
    }
  }

  // Each type was looked up without errors, so only a found method whose
  // default argument doesn't type-check reported anything, and then that is
  // the error.
  if(errors && (result == NULL) &&
    (errors_get_count(opt->check.errors) == error_count))
    ast_error(opt->check.errors, from, "couldn't find '%s'", name);

  return result;
}

// Sets `*kind` to the kind of `call_type` for a lookup on `type`, a reference.
// Returns false if the other uses of the reference can't share the result.
static bool memo_call_type(lookup_memo_t* memo, ast_t* orig, ast_t* call_type,
  ast_t* type, call_type_kind_t* kind)
{
  if(call_type == NULL)
    *kind = CALL_TYPE_NONE;
  else if(call_type == type)
    *kind = CALL_TYPE_SELF;
  else if(call_type == memo->receiver)
    *kind = CALL_TYPE_RECEIVER;
  else
    return false;

  return orig == type;
}

// A number for what the result of a lookup on a reference depends on, besides
// the reference and what is the same for the whole lookup.
static size_t lookup_variant(call_type_kind_t kind, bool errors,
  found_methods_t* found)
{
  size_t variant = (size_t)kind;
  variant = (variant * 2) + errors;
  variant = (variant * 2) + lookup_member_defaults;
  variant = (variant * 2) + (found != NULL);
  variant = (variant * 2) + ((found != NULL) && found->in_isect);
  return (variant * 2) + ((found != NULL) && found->check_typeargs);
}

// Look up `name` on what `type`, a reference, leads to: the type that an alias
// unfolds to, or a type parameter's constraint.
static deferred_reification_t* lookup_target(pass_opt_t* opt, ast_t* from,
  ast_t* orig, ast_t* call_type, ast_t* type, const char* name, bool errors,
  bool allow_private, found_methods_t* found, lookup_memo_t* memo)
{
  if(ast_id(type) == TK_TYPEPARAMREF)
    return lookup_typeparam(opt, from, orig, call_type, type, name, errors,
      allow_private, found, memo);

  ast_t* unfolded = unfold_receiver(type, opt);

  if(unfolded == NULL)
    return NULL;

  deferred_reification_t* result = lookup_base(opt, from, orig, call_type,
    unfolded, name, errors, allow_private, found, memo);
  ast_free_unattached(unfolded);
  return result;
}

// Look up `name` on what `type` leads to, and record the result in `memo`.
static deferred_reification_t* lookup_and_record(pass_opt_t* opt, ast_t* from,
  ast_t* orig, ast_t* call_type, ast_t* type, const char* name, bool errors,
  bool allow_private, found_methods_t* found, lookup_memo_t* memo,
  size_t variant)
{
  // The types around the reference differ for each use of it, so leave them out
  // of `called_on` in the methods that this collects. found->called_on still
  // can't be NULL, because that means the lookup is for a `.>` chain.
  type_stack_t none = {NULL, NULL};
  found_method_t* outer_first = NULL;
  type_stack_t* outer_called_on = NULL;

  if(found != NULL)
  {
    outer_first = found->first;
    outer_called_on = found->called_on;
    found->first = NULL;

    if(outer_called_on != NULL)
      found->called_on = &none;
  }

  size_t error_count = errors_get_count(opt->check.errors);
  bool outer_undecided = lookup_saw_undecided_guard;
  lookup_saw_undecided_guard = false;
  deferred_reification_t* result = lookup_target(opt, from, orig, call_type,
    type, name, errors, allow_private, found, memo);
  bool undecided = lookup_saw_undecided_guard;
  lookup_saw_undecided_guard = outer_undecided || undecided;
  found_method_t* list = NULL;

  if(found != NULL)
  {
    remove_repeats(found);
    list = found->first;
    found->first = outer_first;
    found->called_on = outer_called_on;
    add_copies(found, list);
  }

  // A default argument that doesn't type-check reports an error even without
  // `errors`. lookup_isect counts the errors of the lookups on its members, so
  // don't record a result that came with one.
  if(!errors && (errors_get_count(opt->check.errors) != error_count))
  {
    found_method_free(list);
    return result;
  }

  ref_result_t* r = POOL_ALLOC(ref_result_t);
  r->method = deferred_reify_dup(result);
  r->list = list;
  r->undecided = undecided;
  ref_memo_put(memo->refs, type, variant, r);
  return result;
}

static deferred_reification_t* lookup_ref(pass_opt_t* opt, ast_t* from,
  ast_t* orig, ast_t* call_type, ast_t* type, const char* name, bool errors,
  bool allow_private, found_methods_t* found, lookup_memo_t* memo)
{
  call_type_kind_t kind = CALL_TYPE_NONE;

  if(!memo_call_type(memo, orig, call_type, type, &kind))
    return lookup_target(opt, from, orig, call_type, type, name, errors,
      allow_private, found, memo);

  size_t variant = lookup_variant(kind, errors, found);
  void* known;

  if(ref_memo_get(memo->refs, type, variant, &known))
  {
    // With errors, the lookup that recorded the result reported what's wrong.
    ref_result_t* r = (ref_result_t*)known;

    if(found != NULL)
      add_copies(found, r->list);

    lookup_saw_undecided_guard = lookup_saw_undecided_guard || r->undecided;
    return deferred_reify_dup(r->method);
  }

  if(memo->refs == NULL)
    memo->refs = ref_memo_create(ref_result_free);

  // Another lookup with errors would report the same ones again. And when the
  // lookup collects methods, lookup_typeparam uses another memo, so another
  // lookup would go through the whole constraint again.
  bool first = errors ||
    ((found != NULL) && (ast_id(type) == TK_TYPEPARAMREF));
  bool outer_again;
  deferred_reification_t* result;

  if(ref_memo_enter(memo->refs, type, variant, first, &outer_again))
    result = lookup_and_record(opt, from, orig, call_type, type, name, errors,
      allow_private, found, memo, variant);
  else
    result = lookup_target(opt, from, orig, call_type, type, name, errors,
      allow_private, found, memo);

  ref_memo_leave(memo->refs, outer_again);
  return result;
}

static deferred_reification_t* lookup_base(pass_opt_t* opt, ast_t* from,
  ast_t* orig, ast_t* call_type, ast_t* type, const char* name, bool errors,
  bool allow_private, found_methods_t* found, lookup_memo_t* memo)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
      return lookup_union(opt, from, orig, call_type, type, name, errors,
        allow_private, found, memo);

    case TK_ISECTTYPE:
      return lookup_isect(opt, from, call_type, type, name, errors,
        allow_private, found, memo);

    case TK_TUPLETYPE:
      if(errors)
        ast_error(opt->check.errors, from, "can't lookup by name on a tuple");

      return NULL;

    case TK_DONTCARETYPE:
      if(errors)
        ast_error(opt->check.errors, from, "can't lookup by name on '_'");

      return NULL;

    case TK_NOMINAL:
    {
      deferred_reification_t* result = lookup_with_this(opt, from, orig,
        memo->this_cap, type, name, errors, allow_private,
        (found == NULL) && !memo->skip_defaults);

      if((result != NULL) && (found != NULL) &&
        (!counts_union_members(found) ||
          call_can_use(found, result, from, opt)))
        add_method(found, result, from, opt);

      return result;
    }

    case TK_ARROW:
      return lookup_in_view(opt, from, orig, call_type, type,
        ast_childidx(type, 1), name, errors, allow_private, found, memo);

    case TK_TYPEPARAMREF:
    case TK_TYPEALIASREF:
      return lookup_ref(opt, from, orig, call_type, type, name, errors,
        allow_private, found, memo);

    case TK_FUNTYPE:
      if(errors)
        ast_error(opt->check.errors, from,
          "can't lookup by name on a function type");

      return NULL;

    case TK_INFERTYPE:
    case TK_ERRORTYPE:
      // Can only happen due to a local inference fail earlier
      return NULL;

    default: {}
  }

  // No other kind of type has members.
  pony_assert(!errors);
  return NULL;
}

// Look up `name` on `type`, with `type` as the receiver.
static deferred_reification_t* lookup_type(pass_opt_t* opt, ast_t* from,
  ast_t* type, const char* name, bool errors, bool allow_private,
  bool skip_defaults, found_methods_t* found)
{
  // With `found`, `type` can be one member of the receiver.
  lookup_memo_t memo = {type, NULL, skip_defaults,
    (found != NULL) ? found->this_cap : lookup_this_cap(type)};
  deferred_reification_t* result = lookup_base(opt, from, type, type, type,
    name, errors, allow_private, found, &memo);
  ref_memo_free(memo.refs);
  return result;
}

astlist_t* lookup_reachable_methods(pass_opt_t* opt,
  deferred_reification_t* fun, ast_t* typeargs)
{
  ast_t* group = ast_parent(fun->ast);

  if((group == NULL) || (ast_id(group) != TK_METHODGROUP))
    return astlist_push(NULL, fun->ast);

  ast_t* default_method = ast_child(group);
  astlist_t* list = NULL;

  for(ast_t* spec = ast_sibling(default_method); spec != NULL;
    spec = ast_sibling(spec))
  {
    // A specialization can name its type parameters differently from the
    // default, so bind the call's type arguments to its own.
    deferred_reification_t* spec_fun = deferred_reify_dup_for(fun,
      ast_childidx(spec, 2), typeargs, opt);
    guard_result_t r = lookup_evaluate_guard(spec_fun, ast_childidx(spec, 5),
      opt);
    deferred_reify_free(spec_fun);

    if(r == GUARD_FALSE)
      continue;

    list = astlist_push(list, spec);

    if(r == GUARD_TRUE)
      return astlist_reverse(list);
  }

  if(!ast_checkflag(default_method, AST_FLAG_OVERRIDDEN_DEFAULT))
    list = astlist_push(list, default_method);
  return astlist_reverse(list);
}

static found_method_t* find_methods(pass_opt_t* opt, ast_t* from, ast_t* type,
  const char* name, ast_t* typeargs, size_t written, bool check_typeargs,
  bool need_called_on, bool each_member, token_id this_cap)
{
  type_stack_t whole = {type, NULL};
  found_methods_t found = {typeargs, written, check_typeargs, false,
    need_called_on ? &whole : NULL, NULL, NULL, NULL, each_member, this_cap};
  deferred_reify_free(lookup_type(opt, from, type, name, false, false, true,
    &found));

  found_method_t* list = NULL;

  while(found.first != NULL)
  {
    found_method_t* m = found.first;
    found.first = m->next;
    m->next = list;
    list = m;
  }

  return list;
}

found_method_t* lookup_methods(pass_opt_t* opt, ast_t* from, ast_t* type,
  const char* name, ast_t* typeargs, size_t written)
{
  token_id this_cap = lookup_this_cap(type);
  found_method_t* list = find_methods(opt, from, type, name, typeargs, written,
    written != 0, true, false, this_cap);

  // lookup_call can find a method for a union where lookup_base finds none.
  if(list == NULL)
    list = find_methods(opt, from, type, name, typeargs, written, written != 0,
      true, true, this_cap);

  return list;
}

typedef struct constructor_search_t
{
  found_methods_t* call;
  // The definitions of the type parameters that the search is inside, with NULL
  // for a type alias.
  type_stack_t* followed;
  // The number of types in `followed`.
  size_t depth;
  // The value of `depth` for the outermost of `followed` that the search came
  // back to from inside the innermost one. SIZE_MAX if there is none.
  size_t loop_depth;
  alias_memo_t* memo;
} constructor_search_t;

static ast_t* total_constructor(pass_opt_t* opt, ast_t* from, ast_t* type,
  const char* name, constructor_search_t* search)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    {
      ast_t* first = NULL;

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        ast_t* total = total_constructor(opt, from, child, name, search);

        if(total == NULL)
          return NULL;

        if(first == NULL)
          first = total;
      }

      return first;
    }

    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        ast_t* total = total_constructor(opt, from, child, name, search);

        if(total != NULL)
          return total;
      }

      return NULL;

    case TK_NOMINAL:
    {
      deferred_reification_t* fun = lookup_nominal(opt, from, type, type, name,
        false, true, false);

      if(fun == NULL)
        return NULL;

      ast_t* method = fun->ast;
      bool total = (ast_id(method) == TK_NEW) &&
        (ast_id(ast_childidx(method, 6)) != TK_QUESTION) &&
        call_can_use(search->call, fun, from, opt);
      deferred_reify_free(fun);
      return total ? method : NULL;
    }

    case TK_ARROW:
      return total_constructor(opt, from, ast_childidx(type, 1), name,
        search);

    case TK_TYPEPARAMREF:
    case TK_TYPEALIASREF:
    {
      const void* known;

      if(alias_memo_get(search->memo, type, &known))
        return (ast_t*)known;

      type_stack_t follow = {NULL, search->followed};
      ast_t* target;

      if(ast_id(type) == TK_TYPEALIASREF)
      {
        target = typealias_unfold(type);

        if(target == NULL)
          return NULL;
      } else {
        follow.type = typeparam_resolve(type, from, opt->strtab);

        // Constraints and narrowings can lead back to the same type parameter:
        // `B: A` where `A <: B` holds.
        size_t depth = search->depth;

        for(type_stack_t* f = search->followed; f != NULL; f = f->outer)
        {
          if(f->type == follow.type)
          {
            if(depth < search->loop_depth)
              search->loop_depth = depth;

            return NULL;
          }

          depth--;
        }

        target = ast_childidx(follow.type, 1);
      }

      size_t outer_loop_depth = search->loop_depth;
      search->loop_depth = SIZE_MAX;
      search->followed = &follow;
      search->depth++;
      ast_t* total = total_constructor(opt, from, target, name, search);
      search->followed = follow.outer;
      ast_free_unattached(target);

      // Don't record NULL if the search came back to a type around `type`. That
      // can have stopped it before it got to a constructor that another use of
      // `type` finds.
      bool looped = search->loop_depth < search->depth;

      if((total != NULL) || !looped)
        alias_memo_add(&search->memo, type, total);

      if(!looped || (outer_loop_depth < search->loop_depth))
        search->loop_depth = outer_loop_depth;

      search->depth--;

      return total;
    }

    default:
      return NULL;
  }
}

ast_t* lookup_total_constructor(pass_opt_t* opt, ast_t* from, ast_t* type,
  const char* name, ast_t* typeargs)
{
  type_stack_t whole = {type, NULL};
  size_t written = (typeargs != NULL) ? ast_childcount(typeargs) : 0;
  found_methods_t call = {typeargs, written, true, false, &whole, NULL, NULL,
    NULL, false, TK_NONE};
  constructor_search_t search = {&call, NULL, 0, SIZE_MAX, NULL};
  ast_t* total = total_constructor(opt, from, type, name, &search);
  alias_memo_free(search.memo);
  return total;
}

void found_method_free(found_method_t* list)
{
  while(list != NULL)
  {
    found_method_t* next = list->next;
    free_method(list);
    list = next;
  }
}

static int method_caps(found_method_t* list, token_id* caps)
{
  int count = 0;

  for(found_method_t* m = list; m != NULL; m = m->next)
  {
    token_id cap;

    switch(ast_id(m->method))
    {
      case TK_FUN:
        cap = ast_id(ast_child(m->method));
        break;

      case TK_BE:
        // A behaviour leaves its receiver as it is, the same as a tag method.
        cap = TK_TAG;
        break;

      default:
        continue;
    }

    int i = 0;

    while((i < count) && (caps[i] != cap))
      i++;

    if(i == count)
    {
      pony_assert(count < FUN_CAP_MAX);
      caps[count++] = cap;
    }
  }

  return count;
}

int lookup_method_caps(pass_opt_t* opt, ast_t* from, ast_t* type,
  const char* name, ast_t* typeargs, token_id this_cap, token_id* caps)
{
  size_t written = (typeargs != NULL) ? ast_childcount(typeargs) : 0;
  found_method_t* list = find_methods(opt, from, type, name, typeargs, written,
    true, false, false, this_cap);
  int count = method_caps(list, caps);
  found_method_free(list);

  if(count == 0)
  {
    // `type` can be one member of the union that the call is on, so this is the
    // same case as in lookup_union.
    list = find_methods(opt, from, type, name, typeargs, written, false,
      false, false, this_cap);
    count = method_caps(list, caps);
    found_method_free(list);
  }

  if(count == 0)
  {
    // lookup_call can find a method for a union where lookup_base finds none.
    list = find_methods(opt, from, type, name, typeargs, written, false,
      false, true, this_cap);
    count = method_caps(list, caps);
    found_method_free(list);
  }

  return count;
}

// A call that call_candidates finds methods for. `written` and `all` are as for
// typeargs_for_method, and `receiver` and `this_cap` are as in found_methods_t.
// Only bare methods count when `bare` is true, and only others when it's false.
// With `check_defaults`, a default argument that doesn't type-check reports an
// error. `whole` is the type whose members' methods are compared with each
// other. That is the type that the call is on, its constraint if that type is a
// type parameter, or an intersection inside it. The signatures of those methods
// are filled in apart from it (reify_method_def_apart).
typedef struct method_call_t
{
  ast_t* from;
  const char* name;
  bool allow_private;
  bool check_defaults;
  ast_t* typeargs;
  size_t written;
  bool all;
  bool bare;
  ast_t* receiver;
  token_id this_cap;
  ast_t* whole;

  // The candidates for each reference, for the call and its `receiver`. The
  // variant is lookup_member_defaults.
  ref_memo_t* refs;
} method_call_t;

typedef struct candidate_t
{
  deferred_reification_t* method;
  ast_t* signature;

  // Whether an earlier candidate can stand in for this one.
  bool repeated;

  // Whether the call can't use this method, only because this one, or every
  // method of some union member, needs a concrete type argument. The object's
  // own method is still a subtype of it. So it counts when each member of
  // a union has to have a subtype of another method.
  bool needs_concrete;

  struct candidate_t* next;
} candidate_t;

static void candidate_free(candidate_t* c)
{
  ast_free_unattached(c->signature);
  deferred_reify_free(c->method);
  POOL_FREE(candidate_t, c);
}

static void candidates_free(candidate_t* list)
{
  while(list != NULL)
  {
    candidate_t* next = list->next;
    candidate_free(list);
    list = next;
  }
}

static candidate_t* candidate_copy(candidate_t* c)
{
  candidate_t* copy = POOL_ALLOC(candidate_t);
  copy->method = deferred_reify_dup(c->method);
  copy->signature = ast_dup(c->signature);
  copy->repeated = false;
  copy->needs_concrete = c->needs_concrete;
  copy->next = NULL;
  return copy;
}

static candidate_t* candidate_copies(candidate_t* list)
{
  candidate_t* copies = NULL;
  candidate_t** end = &copies;

  for(candidate_t* c = list; c != NULL; c = c->next)
  {
    *end = candidate_copy(c);
    end = &(*end)->next;
  }

  return copies;
}

// Remove each candidate in `list` that has the same method, types and
// `needs_concrete` as an earlier one.
static void merge_candidates(candidate_t* list)
{
  for(candidate_t* c = list; c != NULL; c = c->next)
  {
    for(candidate_t** link = &c->next; *link != NULL;)
    {
      candidate_t* d = *link;

      if((d->needs_concrete != c->needs_concrete) ||
        !same_reification(d->method, c->method))
      {
        link = &d->next;
        continue;
      }

      *link = d->next;
      candidate_free(d);
    }
  }
}

static void ref_candidates_free(void* result)
{
  candidates_free((candidate_t*)result);
}

static candidate_t* call_candidates(pass_opt_t* opt, method_call_t* call,
  ast_t* orig, ast_t* type);

// The candidates of what `type`, a reference, leads to: the type that an alias
// unfolds to, or a type parameter's constraint.
static candidate_t* target_candidates(pass_opt_t* opt, method_call_t* call,
  ast_t* orig, ast_t* type)
{
  ast_t* target = (ast_id(type) == TK_TYPEALIASREF) ?
    unfold_receiver(type, opt) : referenced_type(type);

  if(target == NULL)
    return NULL;

  if(ast_id(type) == TK_TYPEALIASREF)
  {
    candidate_t* list = call_candidates(opt, call, orig, target);
    ast_free_unattached(target);
    return list;
  }

  candidate_t* list;

  if(call->receiver == NULL)
  {
    method_call_t inner = *call;
    inner.receiver = orig;
    inner.refs = NULL;
    list = call_candidates(opt, &inner, orig, target);
    ref_memo_free(inner.refs);
  } else {
    list = call_candidates(opt, call, orig, target);
  }

  // `this` stands for the type parameter, not for a member of its constraint.
  for(candidate_t* c = list; c != NULL; c = c->next)
  {
    if(c->method->thistype != NULL)
    {
      set_thistype(c->method, orig, call->this_cap, call->from, opt);
      ast_free_unattached(c->signature);
      c->signature = deferred_reify_method_def_apart(c->method,
        c->method->ast, call->whole, opt);
    }
  }

  return list;
}

static candidate_t* ref_candidates(pass_opt_t* opt, method_call_t* call,
  ast_t* orig, ast_t* type)
{
  // The methods have `orig` as their `this`, so other uses can share them only
  // when `orig` is the reference itself.
  if(orig != type)
    return target_candidates(opt, call, orig, type);

  size_t variant = lookup_member_defaults ? 1 : 0;
  void* known;

  if(ref_memo_get(call->refs, type, variant, &known))
    return candidate_copies((candidate_t*)known);

  if(call->refs == NULL)
    call->refs = ref_memo_create(ref_candidates_free);

  bool outer_again;
  bool record = ref_memo_enter(call->refs, type, variant, false, &outer_again);
  candidate_t* list = target_candidates(opt, call, orig, type);
  ref_memo_leave(call->refs, outer_again);

  if(record)
  {
    merge_candidates(list);
    ref_memo_put(call->refs, type, variant, candidate_copies(list));
  }

  return list;
}

static candidate_t* nominal_candidate(pass_opt_t* opt, method_call_t* call,
  ast_t* orig, ast_t* type)
{
  deferred_reification_t* method = lookup_with_this(opt, call->from, orig,
    call->this_cap, type, call->name, false, call->allow_private,
    call->check_defaults);

  if(method == NULL)
    return NULL;

  token_id id = ast_id(method->ast);

  bool ok = ((id == TK_FUN) || (id == TK_BE) || (id == TK_NEW)) &&
    ((ast_id(ast_child(method->ast)) == TK_AT) == call->bare);
  bool needs_concrete = false;

  if(ok && !accepts_typeargs(method, call->receiver, call->this_cap,
    call->typeargs, call->written, call->all, true, call->from, opt))
  {
    needs_concrete = true;
    ok = (call->typeargs != NULL) && accepts_typeargs(method, call->receiver,
      call->this_cap, call->typeargs, call->written, call->all, false,
      call->from, opt);
  }

  if(!ok)
  {
    deferred_reify_free(method);
    return NULL;
  }

  candidate_t* c = POOL_ALLOC(candidate_t);
  c->method = method;
  c->signature = deferred_reify_method_def_apart(method, method->ast,
    call->whole, opt);
  c->repeated = false;
  c->needs_concrete = needs_concrete;
  c->next = NULL;
  return c;
}

static bool any_method_is_usable(candidate_t* list)
{
  for(candidate_t* c = list; c != NULL; c = c->next)
  {
    if(!c->needs_concrete)
      return true;
  }

  return false;
}

static bool any_method_is_subtype(pass_opt_t* opt, candidate_t* list,
  ast_t* signature)
{
  for(candidate_t* c = list; c != NULL; c = c->next)
  {
    if(is_subtype_fun_for_call(c->signature, signature, NULL, opt))
      return true;
  }

  return false;
}

static bool signatures_are_equal(candidate_t* a, candidate_t* b,
  pass_opt_t* opt)
{
  return
    is_subtype_fun_for_call(a->signature, b->signature, NULL, opt) &&
    is_subtype_fun_for_call(b->signature, a->signature, NULL, opt);
}

// Whether one of the candidates before `c`, which is in `members[i]`, has an
// equal signature. `c` then only adds its types to that candidate's signature.
// Most members of a big union have the same signature, and this compares each
// one with only the different ones.
static bool is_repeated(method_call_t* call, candidate_t** members, size_t i,
  candidate_t* c, pass_opt_t* opt)
{
  // Methods with equal signatures can have different default type arguments.
  if((call->typeargs != NULL) &&
    (ast_childcount(ast_childidx(c->method->ast, 2)) > call->written))
    return false;

  for(size_t j = 0; j <= i; j++)
  {
    for(candidate_t* d = members[j]; (d != NULL) && (d != c); d = d->next)
    {
      if(!d->repeated && (c->needs_concrete || !d->needs_concrete) &&
        (ast_id(d->method->ast) == ast_id(c->method->ast)) &&
        signatures_are_equal(c, d, opt))
        return true;
    }
  }

  return false;
}

// A copy of `c`, a candidate of one member of a union, joined with the others
// of that member that have an equal signature. `list` has the member's
// candidates.
static candidate_t* member_candidate(candidate_t* c, candidate_t* list,
  pass_opt_t* opt)
{
  candidate_t* copy = candidate_copy(c);

  for(candidate_t* d = list; d != NULL; d = d->next)
  {
    if((d != c) && signatures_are_equal(c, d, opt))
      deferred_reify_add_other(copy->method, copy->signature,
        deferred_reify_dup(d->method), d->signature, TK_ISECTTYPE, opt);
  }

  return copy;
}

// Joins `c`, which can stand in for a method of each member, with those
// methods. members[i] has the candidates of the member that `c` is from.
static void join_members(candidate_t* c, candidate_t** members, size_t count,
  size_t i, pass_opt_t* opt)
{
  for(size_t j = 0; j < count; j++)
  {
    candidate_t* d = (j != i) ? members[j] : NULL;

    while((d != NULL) && !is_subtype_fun_for_call(d->signature,
      c->signature, NULL, opt))
      d = d->next;

    if(d == NULL)
      continue;

    candidate_t* other = member_candidate(d, members[j], opt);
    deferred_reify_add_other(c->method, c->signature,
      deferred_reify_dup(other->method), other->signature, TK_UNIONTYPE, opt);
    candidate_free(other);
  }
}

// A member's method can be used for a call on the union when every member has
// one that is a subtype of it.
static candidate_t* union_candidates(pass_opt_t* opt, method_call_t* call,
  ast_t* type)
{
  size_t count = ast_childcount(type);
  size_t size = count * sizeof(candidate_t*);
  candidate_t** members = (candidate_t**)ponyint_pool_alloc_size(size);
  ast_t* child = ast_child(type);

  // Whichever specialization runs, it's a subtype of its default method.
  bool outer = lookup_member_defaults;
  lookup_member_defaults = true;

  for(size_t i = 0; i < count; i++)
  {
    members[i] = call_candidates(opt, call, child, child);
    child = ast_sibling(child);
  }

  lookup_member_defaults = outer;
  candidate_t* list = NULL;
  candidate_t** end = &list;

  // An object of any member can be the receiver, so each member needs a method
  // that takes the type arguments.
  bool usable = true;

  for(size_t i = 0; usable && (i < count); i++)
    usable = any_method_is_usable(members[i]);

  for(size_t i = 0; i < count; i++)
  {
    for(candidate_t* c = members[i]; c != NULL; c = c->next)
    {
      c->repeated = is_repeated(call, members, i, c, opt);
      bool ok = !c->repeated;

      for(size_t j = 0; ok && (j < count); j++)
        ok = (i == j) || any_method_is_subtype(opt, members[j], c->signature);

      if(ok)
      {
        *end = member_candidate(c, members[i], opt);
        join_members(*end, members, count, i, opt);
        (*end)->needs_concrete = !usable || c->needs_concrete;
        end = &(*end)->next;
      }
    }
  }

  for(size_t i = 0; i < count; i++)
    candidates_free(members[i]);

  ponyint_pool_free_size(size, members);
  return list;
}

// The methods of `type`'s members that a call can use, and those that it can't
// use only because they need a concrete type argument. `orig` is as for
// lookup_base. Doesn't check the receiver's capability.
static candidate_t* call_candidates(pass_opt_t* opt, method_call_t* call,
  ast_t* orig, ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
      return nominal_candidate(opt, call, orig, type);

    case TK_UNIONTYPE:
      return union_candidates(opt, call, type);

    case TK_ISECTTYPE:
    {
      candidate_t* list = NULL;
      candidate_t** end = &list;

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        *end = call_candidates(opt, call, child, child);

        while(*end != NULL)
          end = &(*end)->next;
      }

      return list;
    }

    case TK_ARROW:
      return call_candidates(opt, call, orig, ast_childidx(type, 1));

    case TK_TYPEPARAMREF:
    case TK_TYPEALIASREF:
      return ref_candidates(opt, call, orig, type);

    default:
      return NULL;
  }
}

// Whether `method` accepts the call's type arguments, with its own defaults for
// those that the program doesn't write, and lookup_check_concrete holds for the
// result on `type`. True when the call has no type arguments.
static bool call_can_take_typeargs(pass_opt_t* opt, method_call_t* call,
  ast_t* type, deferred_reification_t* method)
{
  if(call->typeargs == NULL)
    return true;

  ast_t* typeargs = typeargs_for_method(method, NULL, TK_NONE, call->typeargs,
    call->written, false, true, call->from, opt);
  bool ok = (typeargs != NULL) &&
    lookup_check_concrete(opt, call->from, type, call->name, typeargs, false);
  ast_free_unattached(typeargs);
  return ok;
}

// Whether `type` is an intersection or has one that a lookup on it reaches.
// Unlike has_isect, this includes the right side of an arrow and constraints.
// If `mixes` isn't NULL, only an intersection counts for which
// lookup_mixes_kinds holds with that name, and `*isect` is set to a copy of it.
// An intersection in its members doesn't count: in an `iftype X <: C`, X can
// have the constraint `((A & B) | C) & C`, and an X is always a C there.
// `without` has the references that don't reach an intersection.
static bool reaches_isect(ast_t* type, const char* mixes, ast_t** isect,
  alias_memo_t** without)
{
  switch(ast_id(type))
  {
    case TK_ISECTTYPE:
      if(mixes == NULL)
        return true;

      if(!lookup_mixes_kinds(type, mixes))
        return false;

      *isect = ast_dup(type);
      return true;

    case TK_UNIONTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(reaches_isect(child, mixes, isect, without))
          return true;
      }

      return false;

    case TK_ARROW:
      return reaches_isect(ast_childidx(type, 1), mixes, isect, without);

    case TK_TYPEPARAMREF:
    case TK_TYPEALIASREF:
    {
      const void* ignored;

      if(alias_memo_get(*without, type, &ignored))
        return false;

      ast_t* target = referenced_type(type);
      bool result = (target != NULL) &&
        reaches_isect(target, mixes, isect, without);
      ast_free_unattached(target);

      if(!result)
        alias_memo_add(without, type, NULL);

      return result;
    }

    default:
      return false;
  }
}

static bool looks_at_isect(ast_t* type, const char* mixes, ast_t** isect)
{
  alias_memo_t* memo = NULL;
  bool result = reaches_isect(type, mixes, isect, &memo);
  alias_memo_free(memo);
  return result;
}

// The type whose members a call on `type` looks at, for `whole` in
// method_call_t.
static ast_t* whole_of_call(ast_t* type)
{
  while(ast_id(type) == TK_TYPEPARAMREF)
  {
    ast_t* constraint = referenced_type(type);

    if(constraint == NULL)
      break;

    type = constraint;
  }

  return type;
}

// The kinds of method that an object of a type can have under one name.
enum
{
  KIND_ORDINARY = 1 << 0,
  KIND_BARE = 1 << 1,
  KIND_CONSTRUCTOR = 1 << 2,
  KIND_COUNT = 1 << 3
};

// Sets *kinds for the method named `name` of `type`. Returns false if `type`
// doesn't have the method.
static bool find_kinds(ast_t* type, const char* name, int* kinds,
  alias_memo_t** memo)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
    {
      ast_t* def = (ast_t*)ast_data(type);
      ast_t* member = (def != NULL) ? lookup_member_def(def, name) : NULL;

      if((member == NULL) || (ast_id(member) == TK_FVAR) ||
        (ast_id(member) == TK_FLET) || (ast_id(member) == TK_EMBED))
        return false;

      if(ast_id(member) == TK_NEW)
        *kinds = KIND_CONSTRUCTOR;
      else if((ast_id(member) == TK_FUN) &&
        (ast_id(ast_child(member)) == TK_AT))
        *kinds = KIND_BARE;
      else
        *kinds = KIND_ORDINARY;

      return true;
    }

    case TK_UNIONTYPE:
    {
      // An object of any member is one of the union.
      *kinds = 0;

      for(ast_t* m = ast_child(type); m != NULL; m = ast_sibling(m))
      {
        int member_kinds;

        if(!find_kinds(m, name, &member_kinds, memo))
          return false;

        *kinds |= member_kinds;
      }

      return true;
    }

    case TK_ISECTTYPE:
    {
      // An object of the intersection is one of every member.
      bool found = false;
      *kinds = KIND_COUNT - 1;

      for(ast_t* m = ast_child(type); m != NULL; m = ast_sibling(m))
      {
        int member_kinds;

        if(find_kinds(m, name, &member_kinds, memo))
        {
          *kinds &= member_kinds;
          found = true;
        }
      }

      return found;
    }

    case TK_ARROW:
      return find_kinds(ast_childidx(type, 1), name, kinds, memo);

    case TK_TYPEPARAMREF:
    case TK_TYPEALIASREF:
    {
      // The memo has NULL for a type that doesn't have the method.
      static const int all[KIND_COUNT] = {0, 1, 2, 3, 4, 5, 6, 7};
      const void* known;

      if(alias_memo_get(*memo, type, &known))
      {
        if(known != NULL)
          *kinds = *(const int*)known;

        return known != NULL;
      }

      ast_t* target = referenced_type(type);
      bool ok = (target != NULL) && find_kinds(target, name, kinds, memo);
      ast_free_unattached(target);
      alias_memo_add(memo, type, ok ? &all[*kinds] : NULL);
      return ok;
    }

    default:
      return false;
  }
}

static bool method_kinds(ast_t* type, const char* name, int* kinds)
{
  alias_memo_t* memo = NULL;
  bool ok = find_kinds(type, name, kinds, &memo);
  alias_memo_free(memo);
  return ok;
}

bool lookup_has_method(ast_t* type, const char* name)
{
  int kinds;
  return method_kinds(type, name, &kinds);
}

bool lookup_is_bare(ast_t* type, const char* name)
{
  int kinds;
  return method_kinds(type, name, &kinds) && (kinds == KIND_BARE);
}

bool lookup_mixes_kinds(ast_t* type, const char* name)
{
  int kinds;
  return method_kinds(type, name, &kinds) && (kinds == 0);
}

static void report_mixed_kinds(pass_opt_t* opt, ast_t* from, ast_t* isect,
  const char* name)
{
  errorframe_t frame = NULL;
  ast_error_frame(&frame, from, "can't use '%s' of %s: the members' '%s' "
    "methods are of different kinds, so no object can have all of them", name,
    ast_print_type(isect, opt->strtab), name);

  for(ast_t* m = ast_child(isect); m != NULL; m = ast_sibling(m))
  {
    int kinds;

    if(!method_kinds(m, name, &kinds))
      continue;

    const char* kind;

    switch(kinds)
    {
      case KIND_ORDINARY: kind = "it's an ordinary method"; break;
      case KIND_BARE: kind = "it's a bare method"; break;
      case KIND_CONSTRUCTOR: kind = "it's a constructor"; break;
      case 0: kind = "the methods are of different kinds too"; break;
      default: kind = "it can be of more than one kind"; break;
    }

    ast_error_frame(&frame, m, "in %s, %s",
      ast_print_type(m, opt->strtab), kind);
  }

  errorframe_report(&frame, opt->check.errors);
}

static deferred_reification_t* lookup_for_call(pass_opt_t* opt, ast_t* from,
  ast_t* type, const char* name, ast_t* typeargs, bool errors,
  bool allow_private, bool skip_defaults)
{
  // Without an intersection, a call uses the method that lookup_base gives.
  if(!looks_at_isect(type, NULL, NULL))
    return lookup_type(opt, from, type, name, errors, allow_private,
      skip_defaults, NULL);

  // Without `errors`, the type can come from a type argument. Generic code
  // stays valid with a type argument that has such an intersection.
  ast_t* mixed = NULL;

  if(errors && looks_at_isect(type, name, &mixed))
  {
    report_mixed_kinds(opt, from, mixed, name);
    ast_free_unattached(mixed);
    return NULL;
  }

  // Type arguments that the program doesn't write are all inferred or all
  // defaults, so the list is complete. Count them all as written.
  size_t written = written_typeargs(typeargs);

  if((written == 0) && (typeargs != NULL))
    written = ast_childcount(typeargs);

  size_t error_count = errors_get_count(opt->check.errors);
  deferred_reification_t* method = lookup_type(opt, from, type, name, false,
    allow_private, skip_defaults, NULL);
  bool bare = (method != NULL) ? (ast_id(ast_child(method->ast)) == TK_AT) :
    lookup_is_bare(type, name);
  method_call_t call = {from, name, allow_private, !skip_defaults, typeargs,
    written, false, bare, NULL, lookup_this_cap(type), whole_of_call(type),
    NULL};

  if(method != NULL)
  {
    token_id id = ast_id(method->ast);

    if((id == TK_FVAR) || (id == TK_FLET) || (id == TK_EMBED) ||
      (receiver_may_run(type, method, from, opt) &&
        call_can_take_typeargs(opt, &call, type, method)))
      return method;
  } else if(errors_get_count(opt->check.errors) != error_count) {
    // A default argument doesn't type-check.
    return NULL;
  }

  candidate_t* list = call_candidates(opt, &call, type, type);
  ref_memo_free(call.refs);

  if(errors_get_count(opt->check.errors) != error_count)
  {
    // The same, for a method that lookup_base doesn't look at because the
    // object uses a specialization of it.
    candidates_free(list);
    deferred_reify_free(method);
    return NULL;
  }

  merge_candidates(list);
  deferred_reification_t* best = NULL;
  ast_t* signature = NULL;

  for(candidate_t* c = list; c != NULL; c = c->next)
  {
    if(!c->needs_concrete && receiver_may_run(type, c->method, from, opt) &&
      call_can_take_typeargs(opt, &call, type, c->method))
    {
      keep_best_method(opt, call.whole, &best, &signature, c->method);
      c->method = NULL;
    }
  }

  ast_free_unattached(signature);
  candidates_free(list);

  if(best != NULL)
  {
    deferred_reify_free(method);
    return best;
  }

  if((method == NULL) && errors)
    return lookup_type(opt, from, type, name, true, allow_private,
      skip_defaults, NULL);

  return method;
}

deferred_reification_t* lookup_call(pass_opt_t* opt, ast_t* from, ast_t* type,
  const char* name, ast_t* typeargs, bool errors, bool allow_private)
{
  return lookup_for_call(opt, from, type, name, typeargs, errors,
    allow_private, false);
}

deferred_reification_t* lookup_call_skip_defaults(pass_opt_t* opt, ast_t* from,
  ast_t* type, const char* name, ast_t* typeargs, bool errors,
  bool allow_private)
{
  return lookup_for_call(opt, from, type, name, typeargs, errors,
    allow_private, true);
}

// Whether `type`'s method `name` can take `typeargs`, for a nominal `type`.
static bool nominal_takes_concrete(pass_opt_t* opt, ast_t* from, ast_t* type,
  const char* name, ast_t* typeargs, bool errors)
{
  deferred_reification_t* method = lookup_nominal(opt, from, type, type, name,
    false, true, false);

  if(method == NULL)
    return true;

  bool ok = true;

  if((ast_id(method->ast) == TK_FUN) || (ast_id(method->ast) == TK_BE))
  {
    ast_t* r_method = deferred_reify_method_def(method, method->ast, opt);
    ast_t* typeparam = ast_child(ast_childidx(r_method, 2));
    ast_t* typearg = ast_child(typeargs);

    while(ok && (typeparam != NULL) && (typearg != NULL))
    {
      ok = typearg_concrete_if_required(typeparam, typearg, opt);

      if(!ok && errors)
        report_typearg_not_concrete(from, typeparam, typearg, opt);

      typeparam = ast_sibling(typeparam);
      typearg = ast_sibling(typearg);
    }

    ast_free_unattached(r_method);
  }

  deferred_reify_free(method);
  return ok;
}

// Whether `typeargs` meet the constraints of `method`. True if `method` has
// another number of type parameters.
static bool typeargs_fit(pass_opt_t* opt, deferred_reification_t* method,
  ast_t* typeargs)
{
  if((ast_id(method->ast) != TK_FUN) && (ast_id(method->ast) != TK_BE))
    return true;

  ast_t* r_method = deferred_reify_method_def(method, method->ast, opt);
  ast_t* typeparams = ast_childidx(r_method, 2);
  bool ok = (ast_id(typeparams) == TK_NONE) ||
    (ast_childcount(typeparams) != ast_childcount(typeargs)) ||
    check_constraints(NULL, typeparams, typeargs, false, opt);
  ast_free_unattached(r_method);
  return ok;
}

static bool all_concrete(ast_t* typeargs)
{
  for(ast_t* typearg = ast_child(typeargs); typearg != NULL;
    typearg = ast_sibling(typearg))
  {
    if(!is_concrete(typearg))
      return false;
  }

  return true;
}

static bool methods_take_concrete(pass_opt_t* opt, ast_t* from, ast_t* type,
  const char* name, ast_t* typeargs, bool errors, token_id this_cap,
  alias_memo_t** memo)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
      return nominal_takes_concrete(opt, from, type, name, typeargs, errors);

    case TK_UNIONTYPE:
      for(ast_t* m = ast_child(type); m != NULL; m = ast_sibling(m))
      {
        if(!methods_take_concrete(opt, from, m, name, typeargs, errors,
          this_cap, memo))
          return false;
      }

      return true;

    case TK_ISECTTYPE:
    {
      method_call_t call = {from, name, true, false, typeargs,
        ast_childcount(typeargs), true, lookup_is_bare(type, name), NULL,
        this_cap, type, NULL};
      candidate_t* list = call_candidates(opt, &call, type, type);
      ref_memo_free(call.refs);
      bool usable = any_method_is_usable(list);
      candidates_free(list);

      if(usable)
        return true;

      // call_candidates leaves out unions whose methods don't agree, and the
      // bare methods of an intersection that has ordinary ones too. Those can
      // still take `typeargs`. `first` is the first member that needs a
      // concrete type argument and gets another.
      ast_t* first = NULL;

      for(ast_t* m = ast_child(type); m != NULL; m = ast_sibling(m))
      {
        lookup_memo_t lookups = {NULL, NULL, true, this_cap};
        deferred_reification_t* method = lookup_base(opt, from, m, NULL, m,
          name, false, true, NULL, &lookups);
        ref_memo_free(lookups.refs);

        if(method == NULL)
          continue;

        bool fits = typeargs_fit(opt, method, typeargs);
        deferred_reify_free(method);

        if(!methods_take_concrete(opt, from, m, name, typeargs, false,
          this_cap, memo))
        {
          if(first == NULL)
            first = m;
        } else if(fits) {
          return true;
        }
      }

      // Without errors, a second check of `first` would only give false again.
      return (first == NULL) || (errors &&
        methods_take_concrete(opt, from, first, name, typeargs, true, this_cap,
          memo));
    }

    case TK_ARROW:
      return methods_take_concrete(opt, from, ast_childidx(type, 1), name,
        typeargs, errors, this_cap, memo);

    case TK_TYPEPARAMREF:
    case TK_TYPEALIASREF:
    {
      // The memo has NULL for a type that can't take `typeargs`. With errors,
      // the search has to go on, to report that.
      static const bool taken = true;
      const void* known;

      if(alias_memo_get(*memo, type, &known) && ((known != NULL) || !errors))
        return known != NULL;

      ast_t* target = referenced_type(type);
      bool ok = (target == NULL) || methods_take_concrete(opt, from, target,
        name, typeargs, errors, this_cap, memo);
      ast_free_unattached(target);

      if(ok || !errors)
        alias_memo_add(memo, type, ok ? &taken : NULL);

      return ok;
    }

    default: {}
  }

  return true;
}

bool lookup_check_concrete(pass_opt_t* opt, ast_t* from, ast_t* type,
  const char* name, ast_t* typeargs, bool errors)
{
  // No method can reject these. Looking at each one is slow for a big union.
  if(all_concrete(typeargs))
    return true;

  alias_memo_t* memo = NULL;
  bool ok = methods_take_concrete(opt, from, type, name, typeargs, errors,
    lookup_this_cap(type), &memo);
  alias_memo_free(memo);
  return ok;
}

bool lookup_typeargs_fit(pass_opt_t* opt, ast_t* from, ast_t* receiver,
  token_id this_cap, deferred_reification_t* method, ast_t* typeargs)
{
  return (typeargs == NULL) || accepts_typeargs(method, receiver, this_cap,
    typeargs, ast_childcount(typeargs), true, false, from, opt);
}

// How a call can get an argument that it omits.
typedef struct omitted_result_t
{
  omitted_default_t kind;
  // With OMITTED_NONE, a parameter that has no default argument, or NULL.
  ast_t* missing;
} omitted_result_t;

typedef struct omitted_query_t
{
  pass_opt_t* opt;
  ast_t* from;
  const char* name;
  size_t index;
  // All the method type arguments of the call, or NULL, and what
  // lookup_this_cap gives for the type that the call is on.
  ast_t* typeargs;
  token_id this_cap;
  // Whether a member of an intersection counts only if the call can use its
  // method.
  bool only_usable;
  // The type whose capability decides that: a member of a union, or the whole
  // type. `fixed` is true in an intersection, an arrow or the constraint of a
  // type parameter, where a union doesn't change it.
  ast_t* receiver;
  bool fixed;
  bool in_isect;
  // What `this` stands for in the constraints of a method's type parameters:
  // the outermost type parameter that the method comes through, or the arrow
  // around it. NULL if there is none. Then it's the arrow around the type that
  // has the method, or that type.
  ast_t* self;
  // The arrow right around the current type, or NULL. Nothing reads it if
  // `self` isn't NULL.
  ast_t* arrow;
  // The results for aliases and type parameters, outside of an intersection and
  // in one. They depend on `receiver` once `fixed` is true, and on `self`.
  // Without them, the time doubles with each alias or type parameter that uses
  // the one before it twice.
  alias_memo_t* memo[2];
} omitted_query_t;

static omitted_result_t omitted_default_of(omitted_query_t* q, ast_t* type);

// The result for `type` in an intersection, an arrow or a type parameter. From
// here on, the receiver stays the same.
static omitted_result_t omitted_default_fixed(omitted_query_t* q, ast_t* type,
  ast_t* arrow, ast_t* self)
{
  if(q->fixed && (q->self == self))
  {
    ast_t* outer = q->arrow;
    q->arrow = arrow;
    omitted_result_t result = omitted_default_of(q, type);
    q->arrow = outer;
    return result;
  }

  omitted_query_t inner = *q;
  inner.fixed = true;
  inner.arrow = arrow;
  inner.self = self;
  inner.memo[0] = NULL;
  inner.memo[1] = NULL;
  omitted_result_t result = omitted_default_of(&inner, type);
  alias_memo_free(inner.memo[0]);
  alias_memo_free(inner.memo[1]);
  return result;
}

static omitted_result_t omitted_default_of_union(omitted_query_t* q,
  ast_t* type)
{
  omitted_result_t all = {OMITTED_NONE, NULL};
  q->arrow = NULL;

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    ast_t* receiver = q->receiver;

    if(!q->fixed)
      q->receiver = child;

    omitted_result_t member = omitted_default_of(q, child);
    q->receiver = receiver;

    // A member that needs the argument rules out a call without it, whatever
    // the others have. In an intersection, this hides that another member of
    // the union has another kind of default argument than the rest of the
    // intersection. No object can be both of those.
    if(member.kind == OMITTED_NONE)
      return member;

    if((all.kind != OMITTED_NONE) && (all.kind != member.kind))
      all.kind = OMITTED_MIXED;
    else
      all.kind = member.kind;
  }

  return all;
}

static omitted_result_t omitted_default_of_isect(omitted_query_t* q,
  ast_t* type)
{
  omitted_result_t all = {OMITTED_NONE, NULL};
  bool outer = q->in_isect;
  q->in_isect = true;
  q->arrow = NULL;

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    omitted_result_t member = omitted_default_of(q, child);

    if(member.kind == OMITTED_NONE)
    {
      if(all.missing == NULL)
        all.missing = member.missing;
    }
    else if((all.kind != OMITTED_NONE) && (all.kind != member.kind))
    {
      all.kind = OMITTED_MIXED;
    }
    else
    {
      all.kind = member.kind;
    }
  }

  q->in_isect = outer;
  return all;
}

static omitted_result_t omitted_default_of_nominal(omitted_query_t* q,
  ast_t* type)
{
  omitted_result_t result = {OMITTED_NONE, NULL};

  if(!lookup_has_method(type, q->name))
    return result;

  // This gives the specialization that the type arguments select, or the
  // unguarded method while a guard is undecided. Each specialization has a
  // default argument of the same kind wherever the unguarded method has one
  // (guard_spec_compat_with_default).
  deferred_reification_t* method = lookup_nominal(q->opt, q->from, type, type,
    q->name, false, false, false);

  if(method == NULL)
    return result;

  ast_t* param = ast_childidx(ast_childidx(method->ast, 3), q->index);
  ast_t* self = (q->self != NULL) ? q->self :
    ((q->arrow != NULL) ? q->arrow : type);

  if((param != NULL) && (!q->in_isect || !q->only_usable ||
    (receiver_may_run(q->receiver, method, q->from, q->opt) &&
    accepts_typeargs(method, self, q->this_cap, q->typeargs,
      (q->typeargs != NULL) ? ast_childcount(q->typeargs) : 0, true, true,
      q->from, q->opt))))
  {
    switch(param_default_kind(param))
    {
      case DEFAULT_NONE: result.missing = param; break;
      case DEFAULT_CALLEE: result.kind = OMITTED_CALLEE; break;
      case DEFAULT_LOC: result.kind = OMITTED_LOC; break;
    }
  }

  deferred_reify_free(method);
  return result;
}

static omitted_result_t omitted_default_of(omitted_query_t* q, ast_t* type)
{
  static const omitted_result_t none = {OMITTED_NONE, NULL};

  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
      return omitted_default_of_union(q, type);

    case TK_ISECTTYPE:
      return q->fixed ? omitted_default_of_isect(q, type) :
        omitted_default_fixed(q, type, NULL, q->self);

    case TK_ARROW:
      return omitted_default_fixed(q, ast_childidx(type, 1),
        (q->arrow != NULL) ? q->arrow : type, q->self);

    case TK_NOMINAL:
      return omitted_default_of_nominal(q, type);

    case TK_TYPEPARAMREF:
    case TK_TYPEALIASREF:
      break;

    default:
      return none;
  }

  // A memo keeps pointers. With OMITTED_NONE, that's `missing`, and otherwise
  // one of these.
  static const omitted_result_t found[] = {
    {OMITTED_CALLEE, NULL}, {OMITTED_LOC, NULL}, {OMITTED_MIXED, NULL}};
  const size_t count = sizeof(found) / sizeof(found[0]);
  alias_memo_t** memo = &q->memo[q->in_isect ? 1 : 0];
  const void* known = NULL;
  bool is_alias = ast_id(type) == TK_TYPEALIASREF;
  ast_t* inner = is_alias ? typealias_unfold(type) : typeparam_constraint(type);

  // An arrow isn't right around the members of a union or an intersection.
  if(is_alias && (inner != NULL) && ((ast_id(inner) == TK_UNIONTYPE) ||
    (ast_id(inner) == TK_ISECTTYPE)))
    q->arrow = NULL;

  // With an arrow, the result isn't the one for the type alone.
  bool shared = (q->arrow == NULL) || (q->self != NULL);

  if(shared && alias_memo_get(*memo, type, &known))
  {
    if(is_alias)
      ast_free_unattached(inner);

    for(size_t i = 0; i < count; i++)
    {
      if(known == &found[i])
        return found[i];
    }

    omitted_result_t result = {OMITTED_NONE, (ast_t*)known};
    return result;
  }

  omitted_result_t result = none;

  if(inner != NULL)
  {
    if(is_alias)
      result = omitted_default_of(q, inner);
    else
      result = omitted_default_fixed(q, inner, NULL, (q->self != NULL) ?
        q->self : ((q->arrow != NULL) ? q->arrow : type));
  }

  if(is_alias)
    ast_free_unattached(inner);

  if(!shared)
    return result;

  known = result.missing;

  for(size_t i = 0; i < count; i++)
  {
    if(result.kind == found[i].kind)
      known = &found[i];
  }

  alias_memo_add(memo, type, known);
  return result;
}

omitted_default_t lookup_omitted_default(pass_opt_t* opt, ast_t* from,
  ast_t* type, const char* name, ast_t* typeargs, size_t index,
  ast_t** missing)
{
  omitted_query_t q;
  memset(&q, 0, sizeof(q));
  q.opt = opt;
  q.from = from;
  q.name = name;
  q.index = index;
  q.typeargs = typeargs;
  q.this_cap = lookup_this_cap(type);
  q.only_usable = true;
  q.receiver = type;
  omitted_result_t result = omitted_default_of(&q, type);
  alias_memo_free(q.memo[0]);
  alias_memo_free(q.memo[1]);

  if((result.kind == OMITTED_NONE) && (result.missing == NULL))
  {
    // The call can't use the method of any member of an intersection. That is
    // another error, so don't blame a default argument for it.
    q.only_usable = false;
    q.memo[0] = NULL;
    q.memo[1] = NULL;
    result = omitted_default_of(&q, type);
    alias_memo_free(q.memo[0]);
    alias_memo_free(q.memo[1]);
  }

  *missing = result.missing;
  return result.kind;
}

bool lookup_has_member(ast_t* type, const char* name)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
    {
      ast_t* def = (ast_t*)ast_data(type);
      return (def != NULL) && (lookup_member_def(def, name) != NULL);
    }

    case TK_ARROW:
      return lookup_has_member(ast_childidx(type, 1), name);

    default: {}
  }

  return false;
}

deferred_reification_t* lookup(pass_opt_t* opt, ast_t* from, ast_t* type,
  const char* name)
{
  return lookup_type(opt, from, type, name, true, false, false, NULL);
}

deferred_reification_t* lookup_try(pass_opt_t* opt, ast_t* from, ast_t* type,
  const char* name, bool allow_private)
{
  return lookup_type(opt, from, type, name, false, allow_private, false,
    NULL);
}

deferred_reification_t* lookup_try_default(pass_opt_t* opt, ast_t* from,
  ast_t* type, const char* name, bool allow_private)
{
  bool outer = lookup_member_defaults;
  lookup_member_defaults = true;
  deferred_reification_t* r = lookup_try(opt, from, type, name, allow_private);
  lookup_member_defaults = outer;
  return r;
}

bool lookup_check_private_type(pass_opt_t* opt, ast_t* from, ast_t* def,
  const char* name, bool errors)
{
  if(is_name_private(name) && (def != NULL) && (opt != NULL) &&
    (ast_nearest(def, TK_MODULE) != opt->check.frame->module))
  {
    if(errors && (from != NULL))
    {
      ast_error(opt->check.errors, from,
        "can't access a private type from another module");
    }

    return false;
  }

  return true;
}

bool lookup_check_private_method(pass_opt_t* opt, ast_t* from, ast_t* def,
  const char* name, bool errors)
{
  if(is_name_private(name) && (def != NULL) && (opt != NULL) &&
    (ast_nearest(def, TK_MODULE) != opt->check.frame->module))
  {
    if(errors && (from != NULL))
    {
      ast_error(opt->check.errors, from,
        "can't lookup private methods from outside the module");
    }

    return false;
  }

  return true;
}

ast_t* lookup_member_def(ast_t* def, const char* name)
{
  if((def == NULL) || (name == NULL))
    return NULL;

  ast_t* find = ast_get(def, name);

  if(find == NULL)
    return NULL;

  switch(ast_id(find))
  {
    case TK_FVAR:
    case TK_FLET:
    case TK_EMBED:
    case TK_NEW:
    case TK_BE:
    case TK_FUN:
      return find;

    case TK_METHODGROUP:
      return ast_child(find);

    default:
      return NULL;
  }
}
