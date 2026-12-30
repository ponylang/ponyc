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
#include "../ast/astbuild.h"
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
#include "../expr/infer.h"
#include "../expr/literal.h"
#include "ponyassert.h"
#include <string.h>

// Set while looking up a union's members with their default methods.
static __pony_thread_local bool lookup_member_defaults = false;

// Set when a lookup meets an undecided guard, so a union knows that a member
// took its default method only because its guard wasn't decided yet.
static __pony_thread_local bool lookup_saw_undecided_guard = false;

// A list of types on the stack, the innermost one first. `view` is as in
// called_on_t.
typedef struct type_stack_t
{
  ast_t* type;
  ast_t* view;
  struct type_stack_t* outer;
} type_stack_t;

// Whether the constraints of the type parameters around a lookup allow the
// receiver to be `member`, a union's member.
typedef struct allowed_t
{
  ast_t* member;
  bool allowed;
  struct allowed_t* next;
} allowed_t;

// The type parameters and arrows that a lookup is inside, the innermost one
// first. `outside` has the answers that the lookup inside `type` got about the
// ones around `type`.
typedef struct view_stack_t
{
  ast_t* type;
  allowed_t* outside;
  struct view_stack_t* outer;
} view_stack_t;

typedef struct ref_memo_t ref_memo_t;

// The methods that a lookup finds, the last one found first. `check_typeargs`
// is true when an intersection's member only counts if its method accepts the
// first `written` of `typeargs`, with its own defaults for the rest. `in_isect`
// is true while the lookup is on a member of an intersection. `called_on` has
// the types for found_method_t's `called_on`. It's NULL when the lookup is for
// a `.>` chain, which has its own rules for the methods that count. `views` has
// the type parameters and arrows that the lookup is inside. During a lookup on
// a type parameter's constraint, `receiver` is that type parameter, or an arrow
// or an alias to it. When one type parameter constrains another, it's the
// outermost one. Otherwise it's NULL. With `each_member`, a union's members
// each count by themselves, for a union whose members' methods don't agree on a
// signature. `can_be` has what typeparam_can_be gives for a member and a type
// parameter's definition, which is the variant.
// `this_cap` is as in lookup_memo_t.
typedef struct found_methods_t
{
  ast_t* typeargs;
  size_t written;
  bool check_typeargs;
  bool in_isect;
  type_stack_t* called_on;
  view_stack_t* views;
  ast_t* receiver;
  found_method_t* first;
  bool each_member;
  token_id this_cap;
  ref_memo_t* can_be;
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
// use. So a search that uses ref_memo_enter records the result for a reference
// at its second use. `used` has the first uses. `again` is true inside a
// reference that the search goes through again with the same variant. The first
// time recorded each reference inside that has more than one use, so the others
// don't need a record.
struct ref_memo_t
{
  ref_entries_t results;
  ref_entries_t used;
  bool again;
  void (*free_result)(void* result);
};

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

// What a lookup that collects methods gave for one type parameter, where the
// type parameters around it gave the answers in `outside`.
typedef struct param_result_t
{
  allowed_t* outside;
  ref_result_t* result;
  struct param_result_t* next;
} param_result_t;

typedef struct param_results_t
{
  param_result_t* first;
} param_results_t;

// The ref_result_t for each reference in one lookup, for the variant that
// lookup_variant gives. Those with CALL_TYPE_RECEIVER are for `receiver`. The
// methods collected depend on the type parameters and arrows around them, so a
// lookup that collects methods uses other `refs` inside each of those. `params`
// has the param_results_t for each type parameter in a lookup that collects
// methods. lookup_in_view decides where another `params` starts. When
// `skip_defaults` is true, the lookup doesn't check default arguments.
// `this_cap` is what lookup_this_cap gives for the whole receiver. `typeargs`
// has the call's method type arguments, or NULL. The first `written` of them
// are the ones that a method without the others replaces by its own defaults.
// `call` is the call if its arguments can stop the receiver from recovering, or
// NULL. `typeparam` is the outermost type parameter that the lookup is in, or
// NULL. It's the `this` in the constraints that `typeargs` have to meet.
// `this_open` is true where the lookup doesn't know what a method's `this` is.
// A member of a union or an intersection can have another capability than the
// object. That doesn't matter for an intersection that is the receiver itself,
// or for a union that lookup_this_cap gives one capability for. If `this_open`
// is true, `object` is the type parameter or the arrow that is the type of the
// object, or NULL if there's none.
typedef struct lookup_memo_t
{
  ast_t* receiver;
  ref_memo_t* refs;
  ref_memo_t* params;
  bool skip_defaults;
  token_id this_cap;
  ast_t* typeargs;
  size_t written;
  ast_t* call;
  ast_t* typeparam;
  bool this_open;
  ast_t* object;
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

// Whether `left` can instantiate to a capability (`ref` or non-ephemeral `trn`)
// that passes a right-hand non-ephemeral `trn` through as non-ephemeral `trn`.
static bool arrow_left_preserves_trn(ast_t* left, pass_opt_t* opt)
{
  switch(ast_id(left))
  {
    case TK_REF:
      return true;

    case TK_TRN:
      return ast_bare_cap_eph(left) == TK_NONE;

    case TK_ISO:
    case TK_VAL:
    case TK_BOX:
    case TK_TAG:
      return false;

    case TK_NOMINAL:
      if(!cap_series_ends_in_view(left))
      {
        token_id c = type_cap(left);
        token_id e = type_eph(left);
        cap_aliasing(&c, &e);
        return (c == TK_REF) || ((c == TK_TRN) && (e != TK_EPHEMERAL));
      }
      break;

    default: {}
  }

  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;

  if(!viewpoint_possible_caps(left, caps, ephs, &count, opt) || (count == 0))
    return true;

  for(int i = 0; i < count; i++)
  {
    token_id c = caps[i];
    token_id e = ephs[i];
    cap_aliasing(&c, &e);

    if((c == TK_REF) || ((c == TK_TRN) && (e != TK_EPHEMERAL)))
      return true;
  }

  return false;
}

// Whether `node` can resolve to a `trn` whose downcast depends on an enclosing
// view.
static bool side_needs_adapting_view(ast_t* node)
{
  switch(ast_id(node))
  {
    case TK_TRN:
      return true;

    case TK_ISO:
    case TK_REF:
    case TK_VAL:
    case TK_BOX:
    case TK_TAG:
      return false;

    case TK_NOMINAL:
      if(!cap_series_ends_in_view(node))
      {
        token_id c = type_cap(node);
        token_id e = type_eph(node);
        cap_aliasing(&c, &e);
        return c == TK_TRN;
      }
      return true;

    default:
      return true;
  }
}

// Unfold `alias`, the type of a receiver. A receiver is a value, so this leaves
// out the members of a union that only a constraint or a type argument needs.
// Returns NULL if typealias_unfold does. The caller frees the result.
static ast_t* unfold_receiver(ast_t* alias, pass_opt_t* opt)
{
  ast_t* folded = fold_as_value(alias, opt);
  return (folded != alias) ? folded : typealias_unfold(alias);
}

static ast_t* arrow_box_fallback(ast_t* type, ast_t* from)
{
  return convert_cap_and_ephemeral(type, TK_BOX, TK_NONE,
    CAPENTRY_LOOKUP_RECEIVER, (from != NULL) ? from : type);
}

static ast_t* arrow_join_target_lookup(ast_t* arrow, const token_id* caps,
  const token_id* ephs, int count, viewpoint_cap_map_t* map, ast_t* pos)
{
  token_id cap = TK_NONE;
  token_id eph = TK_NONE;

  if(!viewpoint_join_caps(caps, ephs, count, true, map, &cap, &eph, NULL))
    return NULL;

  return convert_cap_and_ephemeral(arrow, cap, eph, CAPENTRY_LOOKUP_RECEIVER,
    pos);
}

// Whether `side`, a side of an arrow, is itself an arrow.
static bool side_is_arrow(ast_t* side, pass_opt_t* opt)
{
  if(ast_id(side) != TK_TYPEALIASREF)
    return ast_id(side) == TK_ARROW;

  ast_t* unfolded = unfold_receiver(side, opt);
  bool is_arrow = (unfolded != NULL) && side_is_arrow(unfolded, opt);
  ast_free_unattached(unfolded);
  return is_arrow;
}

// Whether `from` retains its receiver instead of consuming it: a `.>` chain
// returns the receiver, and a `~` partial application captures it in a
// non-ephemeral field. In both cases a `trn^` receiver stays alive and `this`
// in a `fun box` method must be `box` rather than `ref` (see cap_box_this).
static bool keeps_receiver(ast_t* from)
{
  if(from == NULL)
    return false;

  switch(ast_id(from))
  {
    case TK_CHAIN:
    case TK_FUNCHAIN:
    case TK_BECHAIN:
    case TK_TILDE:
    case TK_FUNAPP:
    case TK_BEAPP:
      return true;

    default:
      return false;
  }
}

// The capability that replaces an iso^ or trn^ in the left side of `arrow`.
// `val_cap` is the one to use where it can adapt as `val`.
static token_id downcast_eph_cap(ast_t* arrow, token_id val_cap, ast_t* from,
  pass_opt_t* opt)
{
  switch(viewpoint_arrow_downgrade(arrow, opt))
  {
    case VIEWPOINT_DOWNGRADE_NEVER:
      return TK_REF;

    case VIEWPOINT_DOWNGRADE_EXCEPT_ISO:
    case VIEWPOINT_DOWNGRADE_VARIES:
      // A retained receiver can remain an iso or a trn after the call. If
      // `this` were a val, the method could keep a val of an object that can
      // still change.
      return keeps_receiver(from) ? TK_BOX : val_cap;

    case VIEWPOINT_DOWNGRADE_ALWAYS:
      return val_cap;
  }

  pony_assert(0);
  return TK_BOX;
}

static bool isolated_to_box_this(token_id* cap, token_id* eph, bool kept)
{
  cap_aliasing(cap, eph);

  if((*cap != TK_ISO) && (*cap != TK_TRN))
    return false;

  *cap = cap_box_this(*cap, *eph, kept);
  *eph = TK_NONE;
  return true;
}

static bool isolated_to_this(token_id* cap, token_id* eph)
{
  return isolated_to_box_this(cap, eph, false);
}

static bool isolated_to_kept_this(token_id* cap, token_id* eph)
{
  return isolated_to_box_this(cap, eph, true);
}

// Downcast isolated capabilities on the left side of a TK_ARROW receiver so
// `this->` in a `fun box` method never adapts through `iso` or `trn` (#1887).
// When `in_adapting_view` is true, an enclosing left side adapts `trn` instead
// of passing it through, so `trn` or `trn^` can map to `ref` instead of `box`.
static token_id downcast_iso_trn_cap(token_id cap, token_id eph, ast_t* right,
  token_id eph_cap, bool kept, bool in_adapting_view, pass_opt_t* opt)
{
  if(cap == TK_ISO)
  {
    if(eph == TK_EPHEMERAL)
      return eph_cap;

    if(!arrow_right_can_be_box_or_tag(right, opt))
      return TK_REF;

    return TK_NONE;
  }

  if(cap == TK_TRN)
  {
    if(eph == TK_EPHEMERAL)
      return (eph_cap == TK_REF) ?
        (in_adapting_view ? TK_REF : cap_box_this(TK_TRN, TK_EPHEMERAL, kept)) :
        eph_cap;

    return in_adapting_view ? TK_REF : TK_BOX;
  }

  return TK_NONE;
}

static ast_t* downcast_arrow_left(ast_t* left, ast_t* right, token_id eph_cap,
  bool in_adapting_view, ast_t* from, pass_opt_t* opt)
{
  bool kept = keeps_receiver(from);

  switch(ast_id(left))
  {
    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = unfold_receiver(left, opt);

      if(unfolded == NULL)
        return left;

      ast_t* res = downcast_arrow_left(unfolded, right, eph_cap,
        in_adapting_view, from, opt);

      if(res != unfolded)
        ast_free_unattached(unfolded);

      return res;
    }

    case TK_ISO:
    case TK_TRN:
    {
      token_id target = downcast_iso_trn_cap(ast_id(left),
        ast_bare_cap_eph(left), right, eph_cap, kept, in_adapting_view, opt);
      return (target != TK_NONE) ? ast_from(left, target) : left;
    }

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    {
      if(cap_series_ends_in_view(left))
        return left;

      token_id cap = type_cap(left);
      token_id eph = type_eph(left);
      cap_aliasing(&cap, &eph);

      token_id target = downcast_iso_trn_cap(cap, eph, right, eph_cap, kept,
        in_adapting_view, opt);

      if(target != TK_NONE)
      {
        return convert_cap_and_ephemeral(left, target, TK_NONE,
          CAPENTRY_LOOKUP_RECEIVER, (from != NULL) ? from : left);
      }

      return left;
    }

    case TK_ARROW:
    {
      // A left side with whole-type steps is judged as its least upper bound.
      if(!arrow_mods_empty(left))
      {
        ast_t* bound = viewpoint_arrow_join_target(left, true, NULL,
          CAPENTRY_LOOKUP_RECEIVER, (from != NULL) ? from : left, NULL, opt);

        if(bound == NULL)
          return left;

        ast_t* res = downcast_arrow_left(bound, right, eph_cap,
          in_adapting_view, from, opt);

        if(res != bound)
          ast_free_unattached(bound);

        return res;
      }

      AST_GET_CHILDREN(left, inner_left, inner_right);
      bool right_adapts = in_adapting_view ||
        (side_needs_adapting_view(inner_right) &&
          !arrow_left_preserves_trn(inner_left, opt));
      ast_t* new_right = downcast_arrow_left(inner_right, right, eph_cap,
        right_adapts, from, opt);
      // Pass pre-downcast `inner_right` so downcasting an inner `trn` to `box`
      // does not keep an enclosing `iso` as `iso` and collapse `iso->box` to
      // `tag`.
      ast_t* new_left = downcast_arrow_left(inner_left, inner_right, eph_cap,
        in_adapting_view, from, opt);

      if((new_left == inner_left) && (new_right == inner_right))
        return left;

      ast_t* res = viewpoint_rebuild_arrow(left, new_left, new_right, opt);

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

static ast_t* downcast_receiver(ast_t* receiver, token_id val_cap,
  bool in_adapting_view, ast_t* from, pass_opt_t* opt);

// Whether a value of type `arrow` can be an iso or a trn, or its capabilities
// can't be listed. Writes listed capabilities into `caps`/`ephs`/`count`
// (`*count == 0` when capabilities couldn't be listed).
static bool can_be_isolated(ast_t* arrow, token_id* caps, token_id* ephs,
  int* count, pass_opt_t* opt)
{
  *count = 0;

  if(!viewpoint_possible_caps(arrow, caps, ephs, count, opt) || (*count == 0))
  {
    *count = 0;
    return true;
  }

  for(int i = 0; i < *count; i++)
  {
    token_id c = caps[i];
    token_id e = ephs[i];
    cap_aliasing(&c, &e);

    if((c == TK_ISO) || (c == TK_TRN))
      return true;
  }

  return false;
}

// The type of `this` in a method with a box receiver that is called on
// `receiver`, an arrow that can be an iso or a trn. `caps`/`ephs`/`count` are
// the precomputed possible capabilities of `receiver` (`count == 0` when they
// couldn't be listed); `tried_val` is true when `TK_VAL` already failed
// coverage.
//
// Adaptation doesn't keep the order of capabilities: iso^ is below val, but
// box->iso^ is tag and box->val is val. So the right change for one view can be
// wrong with another view around it, and each change needs a check for every
// instantiation. A change that keeps the views is better than the join of all
// the capabilities, because a later iftype can still narrow it. If
// `count == 1`, there is nothing to narrow.
static ast_t* downcast_nested_arrow(ast_t* receiver, const token_id* caps,
  const token_id* ephs, int count, bool tried_val, ast_t* from,
  pass_opt_t* opt)
{
  static const token_id val_caps[] = {TK_VAL, TK_BOX};
  bool kept = keeps_receiver(from);
  viewpoint_cap_map_t* map = kept ? isolated_to_kept_this : isolated_to_this;
  ast_t* pos = (from != NULL) ? from : receiver;

  if(count == 1)
    return arrow_join_target_lookup(receiver, caps, ephs, count, map, pos);

  for(size_t i = tried_val ? 1 : 0;
    i < (sizeof(val_caps) / sizeof(val_caps[0])); i++)
  {
    ast_t* changed = downcast_receiver(receiver, val_caps[i], false, from, opt);

    if(changed != receiver)
    {
      if(viewpoint_receiver_covered(receiver, changed, kept, opt))
        return changed;

      ast_free_unattached(changed);
    }
  }

  if(count > 0)
    return arrow_join_target_lookup(receiver, caps, ephs, count, map, pos);

  // Capabilities couldn't be listed (for example, an unreadable tag side);
  // fall back to plain `box` rather than keeping an unverified arrow.
  return arrow_box_fallback(receiver, from);
}

// Downcast an isolated `TK_ARROW` (with empty whole-type modifiers) using its
// precomputed possible capabilities `caps`/`ephs`/`count` (`count == 0` when
// they couldn't be listed).
static ast_t* downcast_isolated_arrow_with_caps(ast_t* receiver,
  const token_id* caps, const token_id* ephs, int count, ast_t* from,
  pass_opt_t* opt)
{
  bool tried_val = false;

  // Single-cap arrows collapse directly to their exact mapped capability
  // (for example, `trn->iso` -> `ref`) rather than transforming arrow sides.
  if((count != 1) && !side_is_arrow(ast_child(receiver), opt) &&
    !side_is_arrow(ast_childidx(receiver, 1), opt))
  {
    ast_t* changed = downcast_receiver(receiver, TK_VAL, false, from, opt);

    // Not covered if the left side has a capability set, for example.
    if((changed != receiver) &&
      viewpoint_receiver_covered(receiver, changed, keeps_receiver(from), opt))
      return changed;

    if(changed != receiver)
      ast_free_unattached(changed);

    tried_val = true;
  }

  return downcast_nested_arrow(receiver, caps, ephs, count, tried_val, from,
    opt);
}

// When a box method is called on an iso or trn receiver, `this->` must not
// adapt through iso or trn (#1887). Replaces isolated capabilities in
// `receiver` where needed, returning a new copy if modified or `receiver`
// otherwise. `from` is the call or method-reference node, which indicates
// whether the call retains its receiver and supplies the source position for
// recorded capability entries.
static ast_t* downcast_isolated_receiver(ast_t* receiver, ast_t* from,
  pass_opt_t* opt)
{
  switch(ast_id(receiver))
  {
    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = unfold_receiver(receiver, opt);

      if(unfolded == NULL)
        return receiver;

      ast_t* result = downcast_isolated_receiver(unfolded, from, opt);

      if(result != unfolded)
        ast_free_unattached(unfolded);

      return result;
    }

    case TK_ARROW:
    {
      if(!arrow_mods_empty(receiver))
        break;

      token_id caps[CAP_SPLIT_MAX];
      token_id ephs[CAP_SPLIT_MAX];
      int count = 0;

      // `this->` can't adapt through an iso or a trn here.
      if(!can_be_isolated(receiver, caps, ephs, &count, opt))
        return receiver;

      return downcast_isolated_arrow_with_caps(receiver, caps, ephs, count,
        from, opt);
    }

    default: {}
  }

  return downcast_receiver(receiver, TK_VAL, false, from, opt);
}

// downcast_isolated_receiver, for a receiver or the right side of one. An
// iso^ or trn^ that can adapt as `val` becomes `val_cap`, or a box if it varies
// and the receiver is retained. When `in_adapting_view` is true, an enclosing
// arrow left side cannot preserve `trn` (neither `ref` nor non-ephemeral
// `trn`), so a `trn` on the right is adapted by that left side rather than
// passing through unchanged and can map to `ref`.
static ast_t* downcast_receiver(ast_t* receiver, token_id val_cap,
  bool in_adapting_view, ast_t* from, pass_opt_t* opt)
{
  switch (ast_id(receiver))
  {
    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    {
      token_id cap = type_cap(receiver);
      token_id eph = type_eph(receiver);
      cap_aliasing(&cap, &eph);
      bool ends_in_view = cap_series_ends_in_view(receiver);

      if(!ends_in_view && ((cap == TK_TRN) || (cap == TK_ISO)))
      {
        token_id target = in_adapting_view ? TK_REF :
          cap_box_this(cap, eph, keeps_receiver(from));
        return convert_cap_and_ephemeral(receiver, target, TK_NONE,
          CAPENTRY_LOOKUP_RECEIVER, (from != NULL) ? from : receiver);
      }

      if((ast_id(receiver) == TK_TYPEPARAMREF) || ends_in_view ||
        is_cap_set(cap))
      {
        // It can be an iso for some type arguments and a val for others. Change
        // each capability before the join, as for an arrow.
        token_id caps[CAP_SPLIT_MAX];
        token_id ephs[CAP_SPLIT_MAX];
        int count = 0;

        if(!viewpoint_possible_caps(receiver, caps, ephs, &count, opt) ||
          (count == 0))
          return !in_adapting_view ? arrow_box_fallback(receiver, from) :
            receiver;

        token_id cap_out = TK_NONE;
        token_id eph_out = TK_NONE;
        bool changed = false;
        viewpoint_cap_map_t* map = in_adapting_view ?
          viewpoint_isolated_to_ref :
          (keeps_receiver(from) ? isolated_to_kept_this : isolated_to_this);

        if(viewpoint_join_caps(caps, ephs, count, true, map, &cap_out,
          &eph_out, &changed) && changed)
          return convert_cap_and_ephemeral(receiver, cap_out, eph_out,
            CAPENTRY_LOOKUP_RECEIVER, (from != NULL) ? from : receiver);
      }

      return receiver;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = unfold_receiver(receiver, opt);

      if(unfolded == NULL)
        return receiver;

      ast_t* result = downcast_receiver(unfolded, val_cap, in_adapting_view,
        from, opt);

      if(result != unfolded)
        ast_free_unattached(unfolded);

      return result;
    }

    case TK_ARROW:
    {
      // A receiver with whole-type steps is judged as its least upper bound.
      // Isolated and non-isolated capabilities (such as iso and val, or iso
      // and box) join to tag, so change each capability before the join. For a
      // retained receiver, a trn^ and a val would join to val; the caller keeps
      // the trn, so `this` can't be a val.
      if(!arrow_mods_empty(receiver))
      {
        viewpoint_cap_map_t* map = in_adapting_view ?
          viewpoint_isolated_to_ref :
          (keeps_receiver(from) ? isolated_to_kept_this : isolated_to_this);
        ast_t* pos = (from != NULL) ? from : receiver;

        token_id caps[CAP_SPLIT_MAX];
        token_id ephs[CAP_SPLIT_MAX];
        int count = 0;

        if(viewpoint_possible_caps(receiver, caps, ephs, &count, opt) &&
          (count > 0))
          return arrow_join_target_lookup(receiver, caps, ephs, count, map,
            pos);

        if(!in_adapting_view)
          return arrow_box_fallback(receiver, from);

        return receiver;
      }

      AST_GET_CHILDREN(receiver, left, right);

      bool right_adapts = in_adapting_view ||
        (side_needs_adapting_view(right) &&
          !arrow_left_preserves_trn(left, opt));
      ast_t* downcasted_right = downcast_receiver(right, val_cap, right_adapts,
        from, opt);
      // Pass pre-downcast `right` so downcasting an inner `trn` to `box` does
      // not keep an outer `iso` as `iso` and collapse `iso->box` to `tag`.
      ast_t* downcasted_left = downcast_arrow_left(left, right,
        downcast_eph_cap(receiver, val_cap, from, opt), in_adapting_view,
        from, opt);

      if((downcasted_left == left) && (downcasted_right == right))
        return receiver;

      ast_t* cur = viewpoint_rebuild_arrow(receiver, downcasted_left,
        downcasted_right, opt);

      if(downcasted_left != left)
        ast_free_unattached(downcasted_left);

      if(downcasted_right != right)
        ast_free_unattached(downcasted_right);

      if((cur != NULL) && (ast_id(cur) != TK_ARROW))
      {
        ast_t* final = !in_adapting_view ?
          downcast_isolated_receiver(cur, from, opt) :
          downcast_receiver(cur, val_cap, true, from, opt);

        if(final != cur)
        {
          ast_free_unattached(cur);
          cur = final;
        }
      }

      return (cur != NULL) ? cur : receiver;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      ast_t* changed = NULL;
      ast_t* last = NULL;

      for(ast_t* child = ast_child(receiver); child != NULL;
        child = ast_sibling(child))
      {
        ast_t* d = !in_adapting_view ?
          downcast_isolated_receiver(child, from, opt) :
          downcast_receiver(child, val_cap, true, from, opt);

        if((d != child) && (changed == NULL))
        {
          changed = ast_from(receiver, ast_id(receiver));

          for(ast_t* prev = ast_child(receiver); prev != child;
            prev = ast_sibling(prev))
            ast_list_append(changed, &last, ast_dup(prev));
        }

        if(changed != NULL)
          ast_list_append(changed, &last, (d != child) ? d : ast_dup(child));
      }

      return (changed != NULL) ? changed : receiver;
    }

    case TK_TUPLETYPE:
      return receiver;

    default:
      pony_assert(0);
      return NULL;
  }
}

static void set_thistype(deferred_reification_t* method, ast_t* orig,
  token_id this_cap, ast_t* from, pass_opt_t* opt);

typedef enum
{
  GUARD_FALSE,
  GUARD_TRUE,
  GUARD_UNDECIDED,
  GUARD_INDETERMINATE
} guard_result_t;

static guard_result_t combine_guard_result(guard_result_t cur,
  guard_result_t next, guard_result_t decides)
{
  if((cur == decides) || (next == decides))
    return decides;

  if((cur == GUARD_INDETERMINATE) || (next == GUARD_INDETERMINATE))
    return GUARD_INDETERMINATE;

  if((cur == GUARD_UNDECIDED) || (next == GUARD_UNDECIDED))
    return GUARD_UNDECIDED;

  return cur;
}

// About the most work (see subtype_work_count) that one lookup does for the
// clauses that guard_run_t limits. Guards that name each other through an
// interface can take exponentially long.
#define LOOKUP_WORK_LIMIT 30000

// For the evaluation of the guards of one method group, in order.
typedef struct guard_run_t
{
  // True to find the type of a call before the reach pass. When it's false, a
  // clause has no limit if its types are all known: the reach pass has to agree
  // with the method that runs, and lookup_reachable_methods lists the methods
  // that can run.
  bool for_call;

  // True after a guard that the receiver's type arguments alone don't decide.
  // Before that, a clause that depends only on them has no limit. After that,
  // each clause has one if `for_call` is true.
  bool past_receiver;

  // What is left of LOOKUP_WORK_LIMIT.
  size_t work_left;
} guard_run_t;

// Whether a reified guard type has a part that is known only at full
// instantiation: a type parameter, including one of the method's own or one
// in a type alias's type arguments, or `this` from a type argument or from the
// type of the receiver.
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

static subtype_work_limit_t limit_run(guard_run_t* run, size_t* before)
{
  *before = subtype_work_count();
  return subtype_limit_work(run->work_left);
}

// Returns whether the work ran out. What the evaluation gave means nothing
// then.
static bool unlimit_run(guard_run_t* run, subtype_work_limit_t outer,
  size_t before)
{
  size_t used = subtype_work_count() - before;
  run->work_left = (used < run->work_left) ? (run->work_left - used) : 0;
  return subtype_unlimit_work(outer);
}

// A copy of `type`, from the guard of `spec`, with the types that `fun` gives
// its type parameters and `this`.
static ast_t* reify_guard_type(deferred_reification_t* fun, ast_t* type,
  ast_t* spec, pass_opt_t* opt)
{
  bool in_constraint = type_in_constraint_position(type);
  ast_t* copy = ast_dup(type);

  // The guard's own narrowings would make it hold.
  guard_strip_method_narrowings(copy, spec);
  ast_t* r_type = in_constraint ?
    deferred_reify_constraint(fun, copy, opt) :
    deferred_reify_keep_isects(fun, copy, opt);
  ast_free_unattached(copy);
  return r_type;
}

// Evaluate `clause` of the guard of `spec`, if its types are known or the
// capability of its subject decides it. Otherwise it's undecided, and `*open`
// is the clause with the types that `fun` gives. If the work runs out, it's
// undecided and `*open` isn't set. `*receiver_only` is set if the clause
// depends only on the receiver's type arguments. If `needed` is false, a clause
// that depends on anything else is undecided.
static guard_result_t evaluate_known_clause(deferred_reification_t* fun,
  ast_t* clause, ast_t* spec, bool needed, ast_t** open, bool* receiver_only,
  guard_run_t* run, pass_opt_t* opt)
{
  AST_GET_CHILDREN(clause, subtype, supertype);

  ast_t* own_typeparams = ast_childidx(spec, 2);

  // A guard's subject can't mention `this`.
  *receiver_only = !type_contains_thistype(supertype) &&
    !type_mentions_typeparams(subtype, own_typeparams) &&
    !type_mentions_typeparams(supertype, own_typeparams);
  bool limited = run->for_call && (run->past_receiver || !*receiver_only);

  if((!needed && !*receiver_only) || (limited && (run->work_left == 0)))
    return GUARD_UNDECIDED;

  subtype_work_limit_t outer;
  size_t before = 0;

  if(limited)
    outer = limit_run(run, &before);

  ast_t* r_sub = reify_guard_type(fun, subtype, spec, opt);
  ast_t* r_super = reify_guard_type(fun, supertype, spec, opt);
  subtype_count_limited(r_sub);
  subtype_count_limited(r_super);
  bool is_open = guard_type_open(r_super) ||
    (guard_type_open(r_sub) && !cap_decides_guard(r_sub, r_super, opt));
  guard_result_t result = GUARD_UNDECIDED;

  if(!is_open)
  {
    bool stopped = false;

    if(is_subtype_constraint_noting_guard(r_sub, r_super, &stopped, opt))
      result = GUARD_TRUE;
    else
      result = stopped ? GUARD_INDETERMINATE : GUARD_FALSE;
  }

  if(limited && unlimit_run(run, outer, before))
  {
    result = GUARD_UNDECIDED;
    is_open = false;
  }

  if(is_open)
  {
    BUILD(r_clause, clause,
      NODE(TK_IFTYPEGUARD, TREE(r_sub) TREE(r_super) NONE));
    *open = r_clause;
  } else {
    ast_free_unattached(r_sub);
    ast_free_unattached(r_super);
  }

  return result;
}

// Evaluate the clauses from evaluate_known_clause that are open, all of them
// together. `guard` is an `and` or an `or` of them.
static guard_result_t evaluate_open_clauses(ast_t* guard, guard_run_t* run,
  pass_opt_t* opt)
{
  size_t before;
  subtype_work_limit_t outer = limit_run(run, &before);
  iftype_eval_t eval = guard_eval((ast_childcount(guard) == 1) ?
    ast_child(guard) : guard, NULL, opt);

  if(unlimit_run(run, outer, before))
    return GUARD_UNDECIDED;

  switch(eval)
  {
    case IFTYPE_TRUE: return GUARD_TRUE;
    case IFTYPE_FALSE: return GUARD_FALSE;
    case IFTYPE_INDETERMINATE: return GUARD_INDETERMINATE;
    default: return GUARD_UNDECIDED;
  }
}

// Evaluate the guard of `spec` before full instantiation. When `this_open` is
// true, `fun` doesn't have the type of `this` in the method that runs, so
// nothing is known about a clause that mentions `this`.
static guard_result_t lookup_evaluate_guard(deferred_reification_t* fun,
  ast_t* spec, bool this_open, guard_run_t* run, pass_opt_t* opt)
{
  ast_t* guard = ast_childidx(spec, 5);

  // A false clause decides an `and`, and a true clause decides an `or`. A
  // clause with the other result says nothing about the rest.
  bool single = ast_id(guard) == TK_IFTYPEGUARD;
  bool disjunction = ast_id(guard) == TK_IFTYPEGUARD_OR;
  guard_result_t decides = disjunction ? GUARD_TRUE : GUARD_FALSE;
  guard_result_t result = disjunction ? GUARD_FALSE : GUARD_TRUE;

  // The result from the clauses that depend only on the receiver's type
  // arguments, for `run->past_receiver`.
  guard_result_t receiver_result = result;
  ast_t* open_clauses = NULL;

  for(ast_t* clause = single ? guard : ast_child(guard); clause != NULL;
    clause = single ? NULL : ast_sibling(clause))
  {
    // The result is known. The other clauses matter only for
    // `run->past_receiver`, and only if the next guard is evaluated.
    if((result == decides) && (disjunction || run->past_receiver ||
      (receiver_result == decides)))
      break;

    guard_result_t r = GUARD_UNDECIDED;
    ast_t* open = NULL;
    bool receiver_only = false;

    if(!this_open || !type_contains_thistype(ast_childidx(clause, 1)))
      r = evaluate_known_clause(fun, clause, spec, result != decides, &open,
        &receiver_only, run, opt);

    if(!receiver_only)
      receiver_result = GUARD_UNDECIDED;
    else
      receiver_result = combine_guard_result(receiver_result, r, decides);

    if(open != NULL)
    {
      if(open_clauses == NULL)
        open_clauses = ast_from(guard, disjunction ? TK_IFTYPEGUARD_OR :
          TK_IFTYPEGUARD_AND);

      ast_append(open_clauses, open);
    } else {
      result = combine_guard_result(result, r, decides);
    }
  }

  if((open_clauses != NULL) && (result != decides))
  {
    guard_result_t r = evaluate_open_clauses(open_clauses, run, opt);
    result = combine_guard_result(result, r, decides);
  }

  ast_free_unattached(open_clauses);

  if((receiver_result == GUARD_UNDECIDED) ||
    (receiver_result == GUARD_INDETERMINATE))
    run->past_receiver = true;

  return result;
}

// The capability that a value of `type` has if it can have only one. Otherwise,
// TK_NONE. Writes the normalized ephemerality into `*eph` when `eph` is not
// NULL.
static token_id only_cap(ast_t* type, token_id* eph, pass_opt_t* opt)
{
  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;

  if(eph != NULL)
    *eph = TK_NONE;

  if(!viewpoint_possible_caps(type, caps, ephs, &count, opt) || (count != 1))
    return TK_NONE;

  // A trn! is a box.
  cap_aliasing(&caps[0], &ephs[0]);

  if(eph != NULL)
    *eph = ephs[0];

  return caps[0];
}

// Whether `this_type`, from set_thistype, is the type of `this` whatever
// capability `receiver` has. If not, it can be only a bound of the types that
// `this` can have.
static bool this_is_exact(ast_t* receiver, ast_t* this_type, pass_opt_t* opt)
{
  return type_same_tree(receiver, this_type) ||
    (only_cap(receiver, NULL, opt) != TK_NONE);
}

// The specialization a call selects, if every guard before it is false and
// its own guard is true before full instantiation. NULL when the default
// method is selected or a guard is undecided or indeterminate: such a
// specialization can run, so the call takes the default method's signature,
// which every specialization's signature satisfies. `this_open` and `object`
// are as in lookup_memo_t.
static ast_t* lookup_select_specialization(ast_t* default_method,
  ast_t* typeparams, ast_t* typeargs, ast_t* m_typeargs, ast_t* thistype,
  bool this_open, ast_t* object, ast_t* from, pass_opt_t* opt)
{
  ast_t* parent = ast_parent(default_method);

  if((parent == NULL) || (ast_id(parent) != TK_METHODGROUP))
    return NULL;

  deferred_reification_t* temp = deferred_reify_new(default_method,
    typeparams, typeargs, thistype);
  token_id object_eph = TK_NONE;
  token_id object_cap = (this_open && (object != NULL)) ?
    only_cap(object, &object_eph, opt) : TK_NONE;

  if((object_cap != TK_NONE) && (ast_id(default_method) == TK_FUN) &&
    (ast_id(ast_child(default_method)) == TK_BOX))
    object_cap = cap_box_this(object_cap, object_eph, keeps_receiver(from));

  set_thistype(temp, thistype, object_cap, from, opt);

  if(object_cap != TK_NONE)
    this_open = false;
  else
    this_open = this_open || !this_is_exact(thistype, temp->thistype, opt);

  ast_t* result = NULL;
  guard_run_t run = {opt->program_pass < PASS_REACH, false, LOOKUP_WORK_LIMIT};

  if((m_typeargs != NULL) && (ast_childcount(m_typeargs) !=
    ast_childcount(ast_childidx(default_method, 2))))
    m_typeargs = NULL;

  for(ast_t* spec = ast_sibling(default_method); spec != NULL;
    spec = ast_sibling(spec))
  {
    deferred_reification_t* spec_fun = deferred_reify_dup_for(temp,
      ast_childidx(spec, 2), m_typeargs, opt);
    guard_result_t r = lookup_evaluate_guard(spec_fun, spec, this_open, &run,
      opt);
    deferred_reify_free(spec_fun);

    if((r == GUARD_UNDECIDED) || (r == GUARD_INDETERMINATE))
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

// The expression that uses `from`, a reference to a method, or NULL. Type
// arguments, as in recv.f[A](...), are between the two.
static ast_t* method_ref_user(ast_t* from)
{
  ast_t* user = ast_parent(from);

  if((user != NULL) && ((ast_id(user) == TK_QUALIFY) ||
    (method_ref_unqualified(user) == from)))
    user = ast_parent(user);

  return user;
}

// Whether `from`, a reference to a method, is used without the default of the
// parameter at `index` named `name`: the call supplies the parameter, or it's
// an `addressof`.
static bool unused_default(ast_t* from, size_t index, const char* name)
{
  if(from == NULL)
    return false;

  ast_t* call = method_ref_user(from);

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

// Check the default argument of `param`, a parameter of `method`, unless that
// was done already. `from` is as for check_default_param.
static bool check_default(pass_opt_t* opt, ast_t* from, ast_t* method,
  ast_t* param)
{
  ast_t* def_arg = ast_childidx(param, 2);

  if(ast_type(def_arg) != NULL)
    return true;

  ast_t* child = ast_child(def_arg);

  if(ast_id(child) == TK_CALL)
    ast_settype(child, ast_from(child, TK_INFERTYPE));

  // A default argument is its own expression: the union lookup flags don't
  // apply to the calls in it.
  bool outer_defaults = lookup_member_defaults;
  bool outer_undecided = lookup_saw_undecided_guard;
  lookup_member_defaults = false;
  bool ok = check_default_param(opt, from, method, param);
  lookup_member_defaults = outer_defaults;
  lookup_saw_undecided_guard = outer_undecided;
  return ok;
}

static deferred_reification_t* lookup_nominal(pass_opt_t* opt, ast_t* from,
  ast_t* orig, bool this_open, ast_t* object, ast_t* type, const char* name,
  ast_t* m_typeargs, bool errors, bool allow_private, bool check_defaults)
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
            ast_childidx(type, 2), m_typeargs, orig, this_open, object,
            from, opt);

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

              if(member == NULL)
              {
                if(!check_default(opt, from, find, param))
                  return NULL;
              } else {
                // The type can combine several traits that have this method.
                // Check the default of each one. Otherwise, the order of the
                // provides list would decide if there's an error.
                astlist_t* members = provided_signature_sources(find, opt);
                bool ok = true;

                for(astlist_t* m = members; ok && (m != NULL);
                  m = astlist_next(m))
                {
                  ast_t* params = ast_childidx(astlist_data(m), 3);
                  ok = check_default(opt, from, astlist_data(m),
                    ast_childidx(params, ast_index(param)));
                }

                astlist_free(members);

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
    orig = downcast_isolated_receiver(orig, from, opt);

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
static ast_t* lookup_this_type(ast_t* type, token_id this_cap, ast_t* from,
  pass_opt_t* opt)
{
  if(this_cap == TK_NONE)
    return ast_dup(type);

  // `this` is a value. The receiver of a `.>` can have more members than a
  // value needs (entity_access).
  ast_t* value = fold_as_value(type, opt);

  // This records the change, so a type argument that later replaces a type
  // parameter in `type` gets the capability too.
  ast_t* result = convert_cap_and_ephemeral(value, this_cap, TK_NONE,
    CAPENTRY_LOOKUP_RECEIVER, (from != NULL) ? from : type);

  if((value != type) && (value != result))
    ast_free_unattached(value);

  return result;
}

// lookup_this_type for a `fun box`. lookup_nominal makes the same change to
// `this` in the method that it looks up, so that the version of the method that
// runs is the one that was checked.
static ast_t* lookup_box_this_type(ast_t* type, token_id this_cap, ast_t* from,
  pass_opt_t* opt)
{
  ast_t* this_type = lookup_this_type(type, this_cap, from, opt);
  ast_t* downcast = downcast_isolated_receiver(this_type, from, opt);

  if(downcast != this_type)
    ast_free_unattached(this_type);

  return downcast;
}

// lookup_nominal, with `memo->this_cap` as the capability of `this` unless
// that's TK_NONE.
static deferred_reification_t* lookup_with_this(pass_opt_t* opt, ast_t* from,
  ast_t* orig, lookup_memo_t* memo, ast_t* type, const char* name, bool errors,
  bool allow_private, bool check_defaults)
{
  if(memo->this_cap == TK_NONE)
    return lookup_nominal(opt, from, orig, memo->this_open, memo->object, type,
      name, memo->typeargs, errors, allow_private, check_defaults);

  ast_t* this_type = lookup_this_type(orig, memo->this_cap, from, opt);
  deferred_reification_t* result = lookup_nominal(opt, from, this_type,
    memo->this_open, memo->object, type, name, memo->typeargs, errors,
    allow_private, check_defaults);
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
// there is none. The caller frees it with ast_free_unattached. For walks that
// record their answer for each reference (see typealias_unfold_nested).
static ast_t* referenced_type(ast_t* ref)
{
  if(ast_id(ref) == TK_TYPEALIASREF)
    return typealias_unfold_nested(ref);

  ast_t* def = (ast_t*)ast_data(ref);
  return on_constraint_loop(def) ? NULL : ast_childidx(def, 1);
}

// `type` as the left side of the arrow `view` sees it, or `type` itself if that
// is no type.
static ast_t* see_through(ast_t* view, ast_t* type, pass_opt_t* opt)
{
  ast_t* viewed = viewpoint_rebuild_with_bound(view, type, opt);
  return (viewed != NULL) ? viewed : type;
}

ast_t* called_on_type(called_on_t* on, pass_opt_t* opt)
{
  return (on->view != NULL) ? see_through(on->view, on->type, opt) : on->type;
}

static called_on_t* called_on_push(called_on_t* list, ast_t* type, ast_t* view)
{
  called_on_t* on = POOL_ALLOC(called_on_t);
  on->type = ast_dup(type);
  on->view = ast_dup(view);
  on->next = list;
  return on;
}

static called_on_t* called_on_pop(called_on_t* list)
{
  called_on_t* next = list->next;
  ast_free_unattached(list->type);
  ast_free_unattached(list->view);
  POOL_FREE(called_on_t, list);
  return next;
}

static bool same_or_null(ast_t* a, ast_t* b)
{
  return (a == b) || ((a != NULL) && (b != NULL) && type_same_tree(a, b));
}

static bool has_called_on(called_on_t* list, called_on_t* on)
{
  for(called_on_t* t = list; t != NULL; t = t->next)
  {
    if(type_same_tree(t->type, on->type) && same_or_null(t->view, on->view))
      return true;
  }

  return false;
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

enum
{
  THIS_CAP_REF = 1 << 0,
  THIS_CAP_VAL = 1 << 1,
  THIS_CAP_BOX = 1 << 2,
  THIS_CAP_ALL = THIS_CAP_REF | THIS_CAP_VAL | THIS_CAP_BOX
};

static unsigned this_cap_bit(token_id cap)
{
  switch(cap)
  {
    case TK_REF: return THIS_CAP_REF;
    case TK_VAL: return THIS_CAP_VAL;
    case TK_BOX: return THIS_CAP_BOX;
    default: return THIS_CAP_ALL;
  }
}

static unsigned merge_this_cap_masks(unsigned a, unsigned b)
{
  if(a == 0)
    return b;

  if(b == 0)
    return a;

  unsigned out = (a & b) & (THIS_CAP_REF | THIS_CAP_VAL);

  if(((a | b) & THIS_CAP_BOX) ||
    ((a & THIS_CAP_REF) && (b & THIS_CAP_VAL)) ||
    ((a & THIS_CAP_VAL) && (b & THIS_CAP_REF)))
    out |= THIS_CAP_BOX;

  return out;
}

// Combine `{ref, val, box}` dispatch masks for non-tag, non-tuple members of
// an intersection, keeping the more specific capability (`ref` over `box`,
// `val` over `box`).
static unsigned isect_this_cap_masks(unsigned a, unsigned b)
{
  if(a == 0)
    return b;

  if(b == 0)
    return a;

  unsigned out = (a & b) & THIS_CAP_BOX;

  if(((a & THIS_CAP_REF) && (b & (THIS_CAP_REF | THIS_CAP_BOX))) ||
    ((b & THIS_CAP_REF) && (a & (THIS_CAP_REF | THIS_CAP_BOX))))
    out |= THIS_CAP_REF;

  if(((a & THIS_CAP_VAL) && (b & (THIS_CAP_VAL | THIS_CAP_BOX))) ||
    ((b & THIS_CAP_VAL) && (a & (THIS_CAP_VAL | THIS_CAP_BOX))))
    out |= THIS_CAP_VAL;

  return (out != 0) ? out : (a | b);
}

static unsigned caps_box_this_mask(const token_id* caps, const token_id* ephs,
  int count, bool kept, bool* has_isolated)
{
  unsigned mask = 0;
  *has_isolated = false;

  for(int i = 0; i < count; i++)
  {
    token_id c = caps[i];
    token_id e = ephs[i];
    cap_aliasing(&c, &e);

    if((c == TK_ISO) || (c == TK_TRN))
      *has_isolated = true;

    mask |= this_cap_bit(cap_box_this(c, e, kept));
  }

  return mask;
}

static token_id plain_arrow_leaf_cap(ast_t* node)
{
  token_id eph = TK_NONE;
  token_id cap = cap_dispatch_concrete(node, &eph);

  if(((cap == TK_BOX) || (cap == TK_REF)) && (eph == TK_NONE))
    return cap;

  return TK_NONE;
}

static bool arrow_same_type(ast_t* a, ast_t* b, void* env)
{
  (void)env;
  return type_same_tree(a, b);
}

static token_id plain_arrow_spine_cap(ast_t* node)
{
  if(ast_id(node) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(node);
    token_id cap = (unfolded != NULL) ? plain_arrow_spine_cap(unfolded) :
      TK_NONE;
    ast_free_unattached(unfolded);
    return cap;
  }

  if(ast_id(node) == TK_ARROW)
  {
    if(!arrow_mods_empty(node))
      return TK_NONE;

    return plain_arrow_spine_cap(ast_childidx(node, 1));
  }

  return plain_arrow_leaf_cap(node);
}

static bool is_plain_shared_arrow(ast_t* node)
{
  return (ast_id(node) == TK_ARROW) && arrow_mods_empty(node) &&
    (plain_arrow_spine_cap(ast_childidx(node, 1)) != TK_NONE);
}

static bool same_arrow_spine(ast_t* a, ast_t* b)
{
  if(ast_id(a) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(a);
    bool ok = (unfolded != NULL) && same_arrow_spine(unfolded, b);
    ast_free_unattached(unfolded);
    return ok;
  }

  if(ast_id(b) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(b);
    bool ok = (unfolded != NULL) && same_arrow_spine(a, unfolded);
    ast_free_unattached(unfolded);
    return ok;
  }

  if((ast_id(a) == TK_ARROW) && (ast_id(b) == TK_ARROW))
  {
    if(!arrow_mods_empty(a) || !arrow_mods_empty(b))
      return false;

    return viewpoint_arrow_same_marks(a, b, arrow_same_type, NULL) &&
      type_same_tree(ast_child(a), ast_child(b)) &&
      same_arrow_spine(ast_childidx(a, 1), ast_childidx(b, 1));
  }

  token_id ca = plain_arrow_leaf_cap(a);
  return (ca != TK_NONE) && (ca == plain_arrow_leaf_cap(b));
}

typedef struct union_concrete_t
{
  bool kept;
  bool has_open;
  unsigned mask;
  alias_memo_t* memo;
} union_concrete_t;

typedef struct union_open_memo_t
{
  unsigned mask;
  bool downcast_hit;
  bool same_arrow;
  ast_t* arrow_template;
  struct union_open_memo_t* next;
} union_open_memo_t;

typedef struct union_this_cap_t
{
  ast_t* from;
  pass_opt_t* opt;
  bool kept;
  bool top_level;
  bool downcast_hit;
  bool same_arrow;
  ast_t* arrow_template;
  unsigned mask;
  alias_memo_t* concrete_memo;
  alias_memo_t* open_memo;
  union_open_memo_t* open_entries;
  alias_memo_t* member_memo;
} union_this_cap_t;

static bool union_box_decided(const union_this_cap_t* s)
{
  return (s->mask == THIS_CAP_BOX) ||
    (s->top_level && s->downcast_hit && ((s->mask & THIS_CAP_BOX) != 0) &&
      !s->same_arrow);
}

static void record_arrow_member(union_this_cap_t* s, ast_t* post)
{
  if(!s->same_arrow)
    return;

  if(!is_plain_shared_arrow(post))
  {
    s->same_arrow = false;
    return;
  }

  if(s->arrow_template == NULL)
    s->arrow_template = ast_dup(post);
  else if(!same_arrow_spine(s->arrow_template, post))
    s->same_arrow = false;
}

static void apply_open_memo_entry(union_this_cap_t* s,
  const union_open_memo_t* entry)
{
  if(entry->mask != 0)
    s->mask = merge_this_cap_masks(s->mask, entry->mask);

  if(entry->downcast_hit)
    s->downcast_hit = true;

  if(!entry->same_arrow)
    s->same_arrow = false;
  else if(entry->arrow_template != NULL)
    record_arrow_member(s, entry->arrow_template);
}

static unsigned join_caps_box_this_mask(const token_id* caps,
  const token_id* ephs, int count, bool kept)
{
  token_id lub_cap = TK_NONE;
  token_id lub_eph = TK_NONE;
  viewpoint_cap_map_t* map = kept ? isolated_to_kept_this : isolated_to_this;

  if(!viewpoint_join_caps(caps, ephs, count, true, map, &lub_cap, &lub_eph,
    NULL))
    return THIS_CAP_BOX;

  return this_cap_bit(cap_box_this(lub_cap, lub_eph, kept));
}

// Possible dispatched `this` capabilities in `{ref, val, box}` for an open
// nominal, type parameter, or arrow member, matching what lookup_box_this_types
// produces. Sets `s->downcast_hit` when isolated capabilities were downcast.
static unsigned open_member_this_cap_mask(ast_t* type, union_this_cap_t* s,
  bool top_union_member)
{
  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;

  if((ast_id(type) == TK_TYPEPARAMREF) || (ast_id(type) == TK_NOMINAL))
  {
    if(top_union_member)
      s->same_arrow = false;

    if(!viewpoint_possible_caps(type, caps, ephs, &count, s->opt) ||
      (count == 0))
    {
      s->downcast_hit = true;
      return THIS_CAP_BOX;
    }

    bool has_isolated = false;
    unsigned mask = caps_box_this_mask(caps, ephs, count, s->kept,
      &has_isolated);

    if(!has_isolated)
      return mask;

    s->downcast_hit = true;
    return join_caps_box_this_mask(caps, ephs, count, s->kept);
  }

  pony_assert(ast_id(type) == TK_ARROW);

  if(!arrow_mods_empty(type))
  {
    if(top_union_member)
      s->same_arrow = false;

    s->downcast_hit = true;

    if(!viewpoint_possible_caps(type, caps, ephs, &count, s->opt) ||
      (count == 0))
      return THIS_CAP_BOX;

    return join_caps_box_this_mask(caps, ephs, count, s->kept);
  }

  ast_t* downcast = NULL;

  if(viewpoint_possible_caps(type, caps, ephs, &count, s->opt) && (count > 0))
  {
    bool has_isolated = false;
    unsigned mask = caps_box_this_mask(caps, ephs, count, s->kept,
      &has_isolated);

    if(!has_isolated)
    {
      if(top_union_member)
        record_arrow_member(s, type);

      return mask;
    }

    if(count == 1)
    {
      if(top_union_member)
        s->same_arrow = false;

      s->downcast_hit = true;
      return mask;
    }

    downcast = downcast_isolated_arrow_with_caps(type, caps, ephs, count,
      s->from, s->opt);
  }
  else
  {
    downcast = downcast_isolated_arrow_with_caps(type, caps, ephs, 0,
      s->from, s->opt);
  }

  if(downcast != type)
    s->downcast_hit = true;

  if(top_union_member)
    record_arrow_member(s, downcast);

  token_id direct_eph = TK_NONE;
  token_id direct_cap = cap_dispatch_concrete(downcast, &direct_eph);

  if(direct_cap != TK_NONE)
  {
    token_id direct = cap_box_this(direct_cap, direct_eph, s->kept);

    if(downcast != type)
      ast_free_unattached(downcast);

    return this_cap_bit(direct);
  }

  unsigned mask = 0;
  count = 0;

  if(viewpoint_possible_caps(downcast, caps, ephs, &count, s->opt) &&
    (count > 0))
  {
    for(int i = 0; i < count; i++)
      mask |= this_cap_bit(cap_box_this(caps[i], ephs[i], s->kept));
  }
  else
  {
    mask = THIS_CAP_ALL;
  }

  if(downcast != type)
    ast_free_unattached(downcast);

  return mask;
}

static unsigned member_this_cap_mask(ast_t* type, union_this_cap_t* s);

static unsigned open_isect_this_cap_mask(ast_t* type, union_this_cap_t* s)
{
  unsigned mask = 0;
  bool saw_tag = false;
  bool saw_trn_box = false;

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if(ast_id(child) == TK_TUPLETYPE)
      continue;

    token_id child_eph = TK_NONE;
    token_id child_cap = cap_dispatch_concrete(child, &child_eph);

    if(child_cap != TK_NONE)
    {
      if(child_cap == TK_TAG)
      {
        saw_tag = true;
        continue;
      }

      token_id box_this = cap_box_this(child_cap, child_eph, s->kept);

      if((child_cap == TK_TRN) && (box_this == TK_BOX))
      {
        saw_trn_box = true;
        s->downcast_hit = true;
        continue;
      }

      mask = isect_this_cap_masks(mask, this_cap_bit(box_this));
      continue;
    }

    unsigned cm = (ast_id(child) == TK_ISECTTYPE) ?
      open_isect_this_cap_mask(child, s) : member_this_cap_mask(child, s);

    if(cm != 0)
      mask = isect_this_cap_masks(mask, cm);
  }

  if(saw_trn_box)
    return THIS_CAP_BOX;

  if(mask != 0)
    return mask;

  return saw_tag ? THIS_CAP_BOX : 0;
}

enum
{
  CONCRETE_MEMO_OPEN = THIS_CAP_ALL + 1
};

pony_static_assert((CONCRETE_MEMO_OPEN & THIS_CAP_ALL) == 0,
  "CONCRETE_MEMO_OPEN must not overlap THIS_CAP_ALL");

// First pass over a union: merge cheap concrete members only, so a `box` /
// non-ephemeral `trn` member or a concrete `ref`/`val` pair short-circuits to
// THIS_CAP_BOX without analysing open members.
static void union_concrete_cap_mask(ast_t* type, union_concrete_t* c)
{
  if(c->mask == THIS_CAP_BOX)
    return;

  switch(ast_id(type))
  {
    case TK_TYPEALIASREF:
    {
      const void* cached = NULL;

      if(alias_memo_get(c->memo, type, &cached))
      {
        uintptr_t bits = (uintptr_t)cached;
        unsigned sub_mask = (unsigned)(bits & THIS_CAP_ALL);

        if(sub_mask != 0)
          c->mask = merge_this_cap_masks(c->mask, sub_mask);

        if((bits & CONCRETE_MEMO_OPEN) != 0)
          c->has_open = true;

        return;
      }

      // Mark open before unfolding so a recursive alias is checked in
      // union_open_cap_mask.
      alias_memo_add(&c->memo, type,
        (const void*)(uintptr_t)CONCRETE_MEMO_OPEN);

      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
      {
        c->has_open = true;
        return;
      }

      union_concrete_t sub = {c->kept, false, 0, c->memo};
      union_concrete_cap_mask(unfolded, &sub);
      ast_free_unattached(unfolded);

      c->memo = sub.memo;
      uintptr_t bits = (uintptr_t)sub.mask |
        (sub.has_open ? CONCRETE_MEMO_OPEN : 0);
      alias_memo_put(c->memo, type, (const void*)bits);

      if(sub.mask != 0)
        c->mask = merge_this_cap_masks(c->mask, sub.mask);

      if(sub.has_open)
        c->has_open = true;

      return;
    }

    case TK_UNIONTYPE:
      for(ast_t* child = ast_child(type);
        (child != NULL) && (c->mask != THIS_CAP_BOX);
        child = ast_sibling(child))
        union_concrete_cap_mask(child, c);
      return;

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    case TK_ISECTTYPE:
    {
      token_id eph = TK_NONE;
      token_id cap = cap_dispatch_concrete(type, &eph);

      if(cap != TK_NONE)
        c->mask = merge_this_cap_masks(c->mask,
          this_cap_bit(cap_box_this(cap, eph, c->kept)));
      else
        c->has_open = true;

      return;
    }

    default:
      c->has_open = true;
      return;
  }
}

// Second pass over a union: merge only the open members that the concrete pass
// skipped.
static void union_open_cap_mask(ast_t* type, union_this_cap_t* s)
{
  if(union_box_decided(s))
    return;

  switch(ast_id(type))
  {
    case TK_TYPEALIASREF:
    {
      const void* cached = NULL;

      if(alias_memo_get(s->concrete_memo, type, &cached) &&
        (((uintptr_t)cached & CONCRETE_MEMO_OPEN) == 0))
        return;

      if(alias_memo_get(s->open_memo, type, &cached))
      {
        apply_open_memo_entry(s, (const union_open_memo_t*)cached);
        return;
      }

      union_open_memo_t* entry = (union_open_memo_t*)
        ponyint_pool_alloc_size(sizeof(union_open_memo_t));
      entry->mask = THIS_CAP_ALL;
      entry->downcast_hit = false;
      entry->same_arrow = false;
      entry->arrow_template = NULL;
      entry->next = s->open_entries;
      s->open_entries = entry;
      alias_memo_add(&s->open_memo, type, entry);

      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
      {
        apply_open_memo_entry(s, entry);
        return;
      }

      union_this_cap_t sub = {
        .from = s->from,
        .opt = s->opt,
        .kept = s->kept,
        .top_level = false,
        .downcast_hit = false,
        .same_arrow = s->same_arrow,
        .arrow_template = NULL,
        .mask = 0,
        .concrete_memo = s->concrete_memo,
        .open_memo = s->open_memo,
        .open_entries = s->open_entries,
        .member_memo = s->member_memo
      };

      union_open_cap_mask(unfolded, &sub);
      ast_free_unattached(unfolded);

      s->concrete_memo = sub.concrete_memo;
      s->open_memo = sub.open_memo;
      s->open_entries = sub.open_entries;
      s->member_memo = sub.member_memo;

      entry->mask = sub.mask;
      entry->downcast_hit = sub.downcast_hit;
      entry->same_arrow = sub.same_arrow;
      entry->arrow_template = sub.arrow_template;

      apply_open_memo_entry(s, entry);
      return;
    }

    case TK_UNIONTYPE:
      for(ast_t* child = ast_child(type);
        (child != NULL) && !union_box_decided(s);
        child = ast_sibling(child))
        union_open_cap_mask(child, s);
      return;

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    {
      token_id eph = TK_NONE;

      if(cap_dispatch_concrete(type, &eph) != TK_NONE)
        return;

      s->mask = merge_this_cap_masks(s->mask,
        open_member_this_cap_mask(type, s, true));
      return;
    }

    case TK_ISECTTYPE:
    {
      token_id eph = TK_NONE;

      if(cap_dispatch_concrete(type, &eph) != TK_NONE)
        return;

      s->same_arrow = false;
      unsigned cm = open_isect_this_cap_mask(type, s);
      s->mask = merge_this_cap_masks(s->mask, (cm != 0) ? cm : THIS_CAP_ALL);
      return;
    }

    case TK_ARROW:
      s->mask = merge_this_cap_masks(s->mask,
        open_member_this_cap_mask(type, s, true));
      return;

    default:
      s->same_arrow = false;
      s->mask = merge_this_cap_masks(s->mask, member_this_cap_mask(type, s));
      return;
  }
}

enum
{
  MEMBER_MEMO_DOWNCAST = THIS_CAP_ALL + 1
};

pony_static_assert((MEMBER_MEMO_DOWNCAST & THIS_CAP_ALL) == 0,
  "MEMBER_MEMO_DOWNCAST must not overlap THIS_CAP_ALL");

static unsigned member_this_cap_mask(ast_t* type, union_this_cap_t* s)
{
  switch(ast_id(type))
  {
    case TK_TYPEALIASREF:
    {
      const void* cached = NULL;

      if(alias_memo_get(s->member_memo, type, &cached))
      {
        uintptr_t bits = (uintptr_t)cached;

        if((bits & MEMBER_MEMO_DOWNCAST) != 0)
          s->downcast_hit = true;

        return (unsigned)(bits & THIS_CAP_ALL);
      }

      alias_memo_add(&s->member_memo, type,
        (const void*)(uintptr_t)THIS_CAP_ALL);

      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return THIS_CAP_ALL;

      bool prev_downcast = s->downcast_hit;
      s->downcast_hit = false;
      unsigned mask = member_this_cap_mask(unfolded, s);
      ast_free_unattached(unfolded);

      bool sub_downcast = s->downcast_hit;
      s->downcast_hit = prev_downcast || sub_downcast;
      uintptr_t bits = (uintptr_t)mask |
        (sub_downcast ? MEMBER_MEMO_DOWNCAST : 0);
      alias_memo_put(s->member_memo, type, (const void*)bits);
      return mask;
    }

    case TK_UNIONTYPE:
    {
      union_concrete_t c = {s->kept, false, 0, s->concrete_memo};
      union_concrete_cap_mask(type, &c);
      s->concrete_memo = c.memo;

      union_this_cap_t inner = {
        .from = s->from,
        .opt = s->opt,
        .kept = s->kept,
        .top_level = false,
        .downcast_hit = false,
        .same_arrow = false,
        .arrow_template = NULL,
        .mask = c.mask,
        .concrete_memo = s->concrete_memo,
        .open_memo = s->open_memo,
        .open_entries = s->open_entries,
        .member_memo = s->member_memo
      };

      if(c.has_open && (inner.mask != THIS_CAP_BOX))
        union_open_cap_mask(type, &inner);

      s->concrete_memo = inner.concrete_memo;
      s->open_memo = inner.open_memo;
      s->open_entries = inner.open_entries;
      s->member_memo = inner.member_memo;
      s->downcast_hit |= inner.downcast_hit;
      return (inner.mask != 0) ? inner.mask : THIS_CAP_ALL;
    }

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    {
      token_id eph = TK_NONE;
      token_id cap = cap_dispatch_concrete(type, &eph);

      if(cap != TK_NONE)
        return this_cap_bit(cap_box_this(cap, eph, s->kept));

      return open_member_this_cap_mask(type, s, false);
    }

    case TK_ARROW:
      return open_member_this_cap_mask(type, s, false);

    case TK_ISECTTYPE:
    {
      unsigned mask = open_isect_this_cap_mask(type, s);
      return (mask != 0) ? mask : THIS_CAP_ALL;
    }

    case TK_TUPLETYPE:
      return 0;

    default:
      return THIS_CAP_ALL;
  }
}

token_id lookup_this_cap(ast_t* type, ast_t* from, pass_opt_t* opt)
{
  if(ast_id(type) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(type);

    if(unfolded == NULL)
      return TK_NONE;

    token_id cap = lookup_this_cap(unfolded, from, opt);
    ast_free_unattached(unfolded);
    return cap;
  }

  if(ast_id(type) != TK_UNIONTYPE)
    return TK_NONE;

  bool kept = keeps_receiver(from);
  union_concrete_t c = {kept, false, 0, NULL};
  union_concrete_cap_mask(type, &c);

  union_this_cap_t s = {
    .from = from,
    .opt = opt,
    .kept = kept,
    .top_level = true,
    .downcast_hit = false,
    .same_arrow = (c.mask == 0),
    .arrow_template = NULL,
    .mask = c.mask,
    .concrete_memo = c.memo,
    .open_memo = NULL,
    .open_entries = NULL,
    .member_memo = NULL
  };

  if(c.has_open && (s.mask != THIS_CAP_BOX))
    union_open_cap_mask(type, &s);

  bool shared_arrow = s.same_arrow && (s.arrow_template != NULL);
  ast_free_unattached(s.arrow_template);
  alias_memo_free(s.concrete_memo);
  alias_memo_free(s.open_memo);
  alias_memo_free(s.member_memo);

  for(union_open_memo_t* e = s.open_entries; e != NULL; )
  {
    union_open_memo_t* next = e->next;
    ast_free_unattached(e->arrow_template);
    ponyint_pool_free_size(sizeof(union_open_memo_t), e);
    e = next;
  }

  // When a downcast open member (e.g. `this->D trn` -> `this->D box`) can
  // dispatch as `box`, force `TK_BOX` unless all members share one view.
  // Non-downcast open unions keep per-member `this` capabilities.
  if(s.downcast_hit && ((s.mask & THIS_CAP_BOX) != 0) && !shared_arrow)
    return TK_BOX;

  switch(s.mask)
  {
    case THIS_CAP_REF: return TK_REF;
    case THIS_CAP_VAL: return TK_VAL;
    case THIS_CAP_BOX: return TK_BOX;
    default: return TK_NONE;
  }
}

// lookup_box_this_type for each member of `type`.
static ast_t* lookup_box_this_types(ast_t* type, token_id this_cap,
  ast_t* from, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return ast_dup(type);

      ast_t* this_type = lookup_box_this_types(unfolded, this_cap, from, opt);
      ast_free_unattached(unfolded);
      return this_type;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      ast_t* this_type = ast_from(type, ast_id(type));

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
        ast_append(this_type,
          lookup_box_this_types(child, this_cap, from, opt));

      return this_type;
    }

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    case TK_ARROW:
      return lookup_box_this_type(type, this_cap, from, opt);

    default:
      return ast_dup(type);
  }
}

ast_t* lookup_receiver_this(ast_t* type, ast_t* from, pass_opt_t* opt)
{
  return lookup_box_this_types(type, lookup_this_cap(type, from, opt), from,
    opt);
}

// Make `orig`, with the capability `this_cap` if that isn't TK_NONE, what
// `this` stands for in `method`.
static void set_thistype(deferred_reification_t* method, ast_t* orig,
  token_id this_cap, ast_t* from, pass_opt_t* opt)
{
  bool is_box = (ast_id(method->ast) == TK_FUN) &&
    (ast_id(ast_child(method->ast)) == TK_BOX);
  ast_t* thistype = is_box ? lookup_box_this_type(orig, this_cap, from, opt) :
    lookup_this_type(orig, this_cap, from, opt);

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
      m->called_on = called_on_push(m->called_on, t->type, t->view);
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
    m->called_on = called_on_pop(m->called_on);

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

      called_on_t* rest = NULL;

      while(m->called_on != NULL)
      {
        called_on_t* on = m->called_on;

        if(has_called_on(e->called_on, on))
        {
          m->called_on = called_on_pop(on);
        } else {
          m->called_on = on->next;
          on->next = rest;
          rest = on;
        }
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

    for(called_on_t* t = m->called_on; t != NULL; t = t->next)
      copy->called_on = called_on_push(copy->called_on, t->type, t->view);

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

static void allowed_free(allowed_t* list)
{
  while(list != NULL)
  {
    allowed_t* a = list;
    list = a->next;
    ast_free_unattached(a->member);
    POOL_FREE(allowed_t, a);
  }
}

static void param_results_free(void* results)
{
  param_results_t* p = (param_results_t*)results;

  while(p->first != NULL)
  {
    param_result_t* r = p->first;
    p->first = r->next;
    allowed_free(r->outside);
    ref_result_free(r->result);
    POOL_FREE(param_result_t, r);
  }

  POOL_FREE(param_results_t, p);
}

static void can_be_free(void* result)
{
  (void)result;
}

// Whether `view` is a type parameter that has the capability that it's declared
// with.
static bool is_plain_typeparam(ast_t* view)
{
  return (ast_id(view) == TK_TYPEPARAMREF) && cap_series_empty(view) &&
    (type_eph(view) == TK_NONE);
}

// Makes `type` the type of `on`, for the union's member `member`. NULL changes
// nothing.
static void set_viewed(type_stack_t* on, ast_t* member, ast_t* type)
{
  if((type == NULL) || (type == on->type))
    return;

  if(on->type != member)
    ast_free_unattached(on->type);

  on->type = type;
}

// Sets the `type` and `view` of `on` to `member`, a union's member, as the type
// parameters and arrows that the lookup is inside make it. `on->type` is
// unattached, unless it's `member` itself. The lookup owns `on->view`.
static void view_member(found_methods_t* found, ast_t* member,
  type_stack_t* on, pass_opt_t* opt)
{
  on->type = member;
  on->view = NULL;

  for(view_stack_t* v = found->views; v != NULL; v = v->outer)
  {
    if(is_plain_typeparam(v->type))
      continue;

    if(on->view != NULL)
    {
      set_viewed(on, member, see_through(on->view, on->type, opt));
      on->view = NULL;
    }

    if(ast_id(v->type) == TK_ARROW)
      on->view = v->type;
    else
      set_viewed(on, member, reify_typeparamref_typearg(v->type, on->type,
        opt));
  }
}

// typeparam_can_be, once for each `def` and `member` in the lookup.
static bool found_can_be(found_methods_t* found, ast_t* def, ast_t* member,
  pass_opt_t* opt)
{
  void* known;

  if(ref_memo_get(found->can_be, member, (size_t)def, &known))
    return known != NULL;

  if(found->can_be == NULL)
    found->can_be = ref_memo_create(can_be_free);

  bool ok = typeparam_can_be(def, member, opt);
  ref_memo_put(found->can_be, member, (size_t)def, ok ? (void*)def : NULL);
  return ok;
}

// Whether the receiver can be a `member`, a member of a union that the lookup
// is on inside `view` and the ones around it. False only when the constraint of
// one of those type parameters rules it out.
static bool receiver_can_be(found_methods_t* found, view_stack_t* view,
  ast_t* member, pass_opt_t* opt)
{
  // Outside an arrow, or a change to the type parameter's capability, the
  // member has another capability than the one it's written with. The
  // constraints there can't be compared with `member`.
  if((view == NULL) || (ast_id(view->type) != TK_TYPEPARAMREF))
    return true;

  if(!found_can_be(found, (ast_t*)ast_data(view->type), member, opt))
    return false;

  if(!is_plain_typeparam(view->type))
    return true;

  for(allowed_t* a = view->outside; a != NULL; a = a->next)
  {
    if(type_same_tree(a->member, member))
      return a->allowed;
  }

  allowed_t* a = POOL_ALLOC(allowed_t);
  a->member = ast_dup(member);
  a->allowed = receiver_can_be(found, view->outer, member, opt);
  a->next = view->outside;
  view->outside = a;
  return a->allowed;
}

// Whether the receiver can be a member of `type`, a union that the lookup is
// on.
static bool receiver_can_be_any(found_methods_t* found, ast_t* type,
  pass_opt_t* opt)
{
  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    if(receiver_can_be(found, found->views, child, opt))
      return true;
  }

  return false;
}

// The method type arguments of a call that uses `method`: the first `written`
// of `typeargs`, with the method's own defaults for the rest. With `all`,
// `written` is all of them, so the method's defaults don't count. NULL if the
// method doesn't accept them (including constructability requirements). When
// `receiver` isn't NULL, it's what `this` stands for, with `this_cap` as for
// set_thistype. The caller frees the result.
static ast_t* typeargs_for_method(deferred_reification_t* method,
  ast_t* receiver, token_id this_cap, ast_t* typeargs, size_t written,
  bool all, ast_t* from, pass_opt_t* opt)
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
      check_constraints(NULL, typeparams, result, false, opt);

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
  token_id this_cap, ast_t* typeargs, size_t written, bool all, ast_t* from,
  pass_opt_t* opt)
{
  if(typeargs == NULL)
    return ast_id(ast_childidx(method->ast, 2)) == TK_NONE;

  ast_t* own = typeargs_for_method(method, receiver, this_cap, typeargs,
    written, all, from, opt);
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
    found->typeargs, found->written, for_chain, from, opt);
}

static bool is_in_typeparam(view_stack_t* views)
{
  for(view_stack_t* v = views; v != NULL; v = v->outer)
  {
    if(ast_id(v->type) == TK_TYPEPARAMREF)
      return true;
  }

  return false;
}

// Look up `name` on `type`: the constraint of `view` when that's a type
// parameter, or its right side when it's an arrow. If `outside` isn't NULL, a
// lookup that collects methods sets it to the answers about the type parameters
// around `view` that the result depends on, and the caller frees them.
static deferred_reification_t* lookup_in_view(pass_opt_t* opt, ast_t* from,
  ast_t* orig, ast_t* call_type, ast_t* view, ast_t* type, const char* name,
  bool errors, bool allow_private, found_methods_t* found,
  lookup_memo_t* memo, allowed_t** outside)
{
  if(found == NULL)
    return lookup_base(opt, from, orig, call_type, type, name, errors,
      allow_private, found, memo);

  // The methods have the outermost type parameter as `this`. An arrow, or a
  // type parameter with another capability such as `A!`, changes the type of
  // each union's member inside it. So nothing found outside those counts inside
  // them.
  bool share = is_plain_typeparam(view) && is_in_typeparam(found->views);

  if(share && (memo->params == NULL))
    memo->params = ref_memo_create(param_results_free);

  view_stack_t views = {view, NULL, found->views};
  lookup_memo_t inner = {memo->receiver, NULL, share ? memo->params : NULL,
    memo->skip_defaults, memo->this_cap, memo->typeargs, memo->written,
    memo->call, memo->typeparam, memo->this_open, memo->object};
  found->views = &views;
  deferred_reification_t* result = lookup_base(opt, from, orig, call_type,
    type, name, errors, allow_private, found, &inner);
  found->views = views.outer;
  ref_memo_free(inner.refs);

  if(!share)
    ref_memo_free(inner.params);

  if(outside != NULL)
    *outside = views.outside;
  else
    allowed_free(views.outside);

  return result;
}

// `outside` is as in lookup_in_view.
static deferred_reification_t* lookup_typeparam(pass_opt_t* opt, ast_t* from,
  ast_t* orig, ast_t* call_type, ast_t* type, const char* name, bool errors,
  bool allow_private, found_methods_t* found, lookup_memo_t* memo,
  allowed_t** outside)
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

  // Which methods accept the call's type arguments can depend on the outermost
  // type parameter, so what the lookup finds inside it doesn't count outside.
  ref_memo_t* outer_refs = memo->refs;
  bool sets_this = (memo->typeargs != NULL) && (memo->typeparam == NULL);

  if(sets_this)
  {
    memo->typeparam = orig;
    memo->refs = NULL;
  }

  // Lookup on the constraint instead.
  deferred_reification_t* result = lookup_in_view(opt, from, orig, call_type,
    type, constraint, name, errors, allow_private, found, memo, outside);

  if(sets_this)
  {
    ref_memo_free(memo->refs);
    memo->refs = outer_refs;
    memo->typeparam = NULL;
  }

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

// Whether a call can be checked against both methods. If they have different
// numbers of parameters, check_later_params in expr/call.c looks at the ones
// that the joined method doesn't have.
static bool signatures_can_join(ast_t* a, ast_t* b)
{
  // A bare method and an ordinary one are called in different ways, and so are
  // a constructor and a method.
  if(((ast_id(a) == TK_NEW) != (ast_id(b) == TK_NEW)) ||
    ((ast_id(ast_child(a)) == TK_AT) != (ast_id(ast_child(b)) == TK_AT)))
    return false;

  return (ast_childcount(ast_childidx(a, 2)) ==
    ast_childcount(ast_childidx(b, 2))) &&
    ((ast_id(ast_child(a)) != TK_AT) ||
    (ast_childcount(ast_childidx(a, 3)) == ast_childcount(ast_childidx(b, 3))));
}

// The method of a union or an intersection for the members that a lookup went
// through so far.
typedef struct joined_method_t
{
  deferred_reification_t* method;
  // The signature with the types of all of those members' methods, or NULL when
  // nothing needed it yet. The fields after it are only set with it.
  ast_t* signature;
  // The signature of `method` itself. But if `method` is from a union in an
  // intersection, or the other way around, and no method there has the types of
  // them all, this is `signature`.
  ast_t* own;
  // Whether `own` is `signature` because of that, for a union in an
  // intersection.
  bool is_mixed;
} joined_method_t;

static void joined_method_find_signatures(joined_method_t* joined,
  ast_t* whole, pass_opt_t* opt)
{
  deferred_reification_t* method = joined->method;
  joined->signature = deferred_reify_method_def_apart(method, method->ast,
    whole, opt);
  joined->own = deferred_reify_own_def(method, whole, opt);

  for(deferred_other_t* o = method->others; o != NULL; o = o->next)
  {
    if(o->members_of == ast_id(whole))
      continue;

    bool in_isect = o->members_of == TK_UNIONTYPE;
    ast_t* sub = in_isect ? joined->signature : joined->own;
    ast_t* super = in_isect ? joined->own : joined->signature;

    if(!is_subtype_fun_for_call(sub, super, NULL, opt))
    {
      ast_free_unattached(joined->own);
      joined->own = ast_dup(joined->signature);
      joined->is_mixed = in_isect;
    }

    return;
  }
}

static void joined_method_free_signatures(joined_method_t* joined)
{
  ast_free_unattached(joined->signature);
  ast_free_unattached(joined->own);
  joined->signature = NULL;
  joined->own = NULL;
}

// Joins the types of `method`, of a member of `whole`, into `joined`. One of
// the two methods stays: the more general one for a union, or the more specific
// one for an intersection. A partial application gets its default arguments
// from it, and check_noalloc_call looks at whether it's a behaviour. The
// other members of `whole` don't change which one that is. If it's neither, the
// first one stays, whichever needs a concrete type argument. But a union in an
// intersection that is_mixed doesn't have a method for all of its members, so a
// method of another member stays instead. `preferred` can be NULL. If it's one
// of the two, that one stays.
//
// False if neither method is a subtype of the other and signatures_can_join is
// false. `joined` has only one of them then. Takes ownership of `method`.
static bool join_method(joined_method_t* joined, deferred_reification_t* method,
  deferred_reification_t* preferred, ast_t* whole, errorframe_t* errorf,
  pass_opt_t* opt)
{
  if(joined->method == NULL)
  {
    joined->method = method;
    return true;
  }

  if(joined->signature == NULL)
    joined_method_find_signatures(joined, whole, opt);

  joined_method_t next = {method, NULL, NULL, false};
  joined_method_find_signatures(&next, whole, opt);
  bool is_union = ast_id(whole) == TK_UNIONTYPE;
  ast_t* sub = is_union ? next.own : joined->own;
  ast_t* super = is_union ? joined->own : next.own;
  bool stays = is_subtype_fun_for_call(sub, super, errorf, opt);
  bool goes = !stays &&
    is_subtype_fun_for_call(super, sub, errorf, opt);
  bool joins = stays || goes || signatures_can_join(joined->own, next.own);

  if(joins && (errorf != NULL) && (*errorf != NULL))
    errorframe_discard(errorf);

  if(joined->is_mixed != next.is_mixed)
    goes = joined->is_mixed;

  if(preferred != NULL)
  {
    if(deferred_reify_is_same_method(joined->method, preferred))
      goes = false;
    else if(deferred_reify_is_same_method(method, preferred))
      goes = true;
  }

  // Each member of a union has the parameters of the shortest method. An
  // intersection's method has those of the longest one.
  size_t count = ast_childcount(ast_childidx(joined->own, 3));
  size_t next_count = ast_childcount(ast_childidx(next.own, 3));

  if(joins && (count != next_count))
    goes = (next_count < count) == is_union;

  if(goes)
  {
    joined_method_t last = *joined;
    *joined = next;
    next = last;
  }

  if(!joins)
  {
    deferred_reify_free(next.method);
  } else if(deferred_reify_add_other(joined->method, joined->signature,
    next.method, next.signature, ast_id(whole), opt)) {
    ast_free_unattached(joined->own);
    joined->own = next.own;
    joined->is_mixed = next.is_mixed;
    next.own = NULL;
  }

  joined_method_free_signatures(&next);
  return joins;
}

// Whether `receiver` is a type parameter with the capability that it's declared
// with, and can be a member of `type`, a union in its constraint.
static bool typeparam_can_be_any(ast_t* receiver, ast_t* type, pass_opt_t* opt)
{
  if((ast_id(receiver) != TK_TYPEPARAMREF) || !cap_series_empty(receiver) ||
    (type_eph(receiver) != TK_NONE))
    return false;

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    if(typeparam_can_be((ast_t*)ast_data(receiver), child, opt))
      return true;
  }

  return false;
}

static deferred_reification_t* lookup_union_members(pass_opt_t* opt,
  ast_t* from, ast_t* orig, ast_t* call_type, ast_t* type, const char* name,
  bool errors, bool allow_private, found_methods_t* found,
  lookup_memo_t* memo)
{
  // A type parameter or an arrow around the union can give its members another
  // capability than the one they're written with. The receiver of a call on a
  // member is then the type parameter or the arrow.
  bool written_cap = (call_type == orig) &&
    (ast_id(orig) != TK_TYPEPARAMREF) && (ast_id(orig) != TK_ARROW);
  ast_t* child = ast_child(type);
  joined_method_t joined = {NULL, NULL, NULL, false};
  bool ok = true;
  bool need_called_on = (found != NULL) && (found->called_on != NULL);

  // If the constraints rule every member out, the receiver is never one of
  // them. Every member counts then, so that the call still has a method.
  bool can_be_any = need_called_on && receiver_can_be_any(found, type, opt);
  bool can_be_typeparam = (found == NULL) && typeparam_can_be_any(orig, type,
    opt);

  while(child != NULL)
  {
    if(can_be_typeparam && !typeparam_can_be((ast_t*)ast_data(orig), child,
      opt))
    {
      child = ast_sibling(child);
      continue;
    }

    type_stack_t called_on = {NULL, NULL, NULL};
    found_method_t* found_first = (found != NULL) ? found->first : NULL;

    if(need_called_on)
    {
      view_member(found, child, &called_on, opt);
      called_on.outer = found->called_on;
      found->called_on = &called_on;
    }

    deferred_reification_t* r = lookup_base(opt, from, child,
      written_cap ? child : call_type, child, name, errors, allow_private,
      found, memo);

    if(need_called_on)
    {
      found->called_on = called_on.outer;

      if(called_on.type != child)
        ast_free_unattached(called_on.type);

      if(can_be_any && !receiver_can_be(found, found->views, child, opt))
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

          if(!join_method(&joined, r, NULL, type, pframe, opt))
          {
            if(errors)
            {
              errorframe_t outer = NULL;
              ast_error_frame(&outer, from,
                "a member of the union type has an incompatible method "
                "signature");
              errorframe_append(&outer, pframe);
              errorframe_report(&outer, opt->check.errors);
            }

            ok = false;
          }

          break;
        }
      }
    }

    child = ast_sibling(child);
  }

  joined_method_free_signatures(&joined);

  if(!ok)
  {
    deferred_reify_free(joined.method);
    return NULL;
  }

  return joined.method;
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

// Whether a call on `receiver`, or an `addressof`, can run `method`. `memo` has
// the call and its type arguments. If `from` is in neither of the two, a call
// whose arguments rule out recovering the receiver can still fail.
static bool receiver_may_run(ast_t* receiver, deferred_reification_t* method,
  ast_t* from, lookup_memo_t* memo, pass_opt_t* opt)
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
        if(!receiver_may_run(child, method, from, memo, opt))
          return false;
      }

      return true;

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = unfold_receiver(receiver, opt);

      if(unfolded == NULL)
        return false;

      bool ok = receiver_may_run(unfolded, method, from, memo, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    default:
    {
      ast_t* user = (memo->call == NULL) ? method_ref_user(from) : NULL;
      bool is_address = (user != NULL) && (ast_id(user) == TK_ADDRESS);

      if((memo->call == NULL) && !is_address)
        return receiver_type_may_call(opt, from, from, receiver,
          ast_id(ast_child(method->ast)), true);

      ast_t* fun = deferred_reify_own_def(method, NULL, opt);
      bool ok = is_address ?
        addressof_may_use_method(opt, from, receiver, fun, memo->typeargs) :
        call_may_use_method(opt, memo->call, receiver, fun, memo->typeargs);
      ast_free_unattached(fun);
      return ok;
    }
  }
}

// receiver_may_run for `method` and each method that it has types from.
static bool receiver_may_run_joined(ast_t* receiver,
  deferred_reification_t* method, ast_t* from, lookup_memo_t* memo,
  pass_opt_t* opt)
{
  if(!receiver_may_run(receiver, method, from, memo, opt))
    return false;

  for(deferred_other_t* o = method->others; o != NULL; o = o->next)
  {
    if(!receiver_may_run_joined(receiver, o->method, from, memo, opt))
      return false;
  }

  return true;
}

// Whether `method`, and each method that it has types from, accepts the type
// arguments in `memo`.
static bool joined_accept_typeargs(deferred_reification_t* method,
  lookup_memo_t* memo, ast_t* from, pass_opt_t* opt)
{
  if(memo->typeargs == NULL)
    return true;

  if((ast_id(method->ast) == TK_FUN) || (ast_id(method->ast) == TK_BE) ||
    (ast_id(method->ast) == TK_NEW))
  {
    if(!accepts_typeargs(method, memo->typeparam, memo->this_cap,
      memo->typeargs, memo->written, false, from, opt))
      return false;
  }

  for(deferred_other_t* o = method->others; o != NULL; o = o->next)
  {
    if(!joined_accept_typeargs(o->method, memo, from, opt))
      return false;
  }

  return true;
}

static bool is_field(ast_t* def)
{
  return (ast_id(def) == TK_FVAR) || (ast_id(def) == TK_FLET) ||
    (ast_id(def) == TK_EMBED);
}

// The method of an intersection: the one that join_method keeps. Its signature
// also has the types of the other members' methods. With `check_receiver`, only
// methods that `receiver` can call count. With `check_typeargs`, only methods
// that accept the type arguments in `memo` count. `receiver` can be NULL.
// `preferred` is as in join_method.
static deferred_reification_t* isect_pick(pass_opt_t* opt, ast_t* from,
  ast_t* type, ast_t* receiver, bool check_receiver, bool check_typeargs,
  const char* name, bool allow_private, found_methods_t* found,
  lookup_memo_t* memo, deferred_reification_t* preferred)
{
  joined_method_t joined = {NULL, NULL, NULL, false};
  lookup_memo_t inner = {receiver, NULL, NULL, memo->skip_defaults,
    memo->this_cap, memo->typeargs, memo->written, memo->call,
    memo->typeparam, memo->this_open, memo->object};

  // A member can be a union with another intersection in it, which has to know
  // the receiver. Results for another receiver can't be shared.
  if((receiver != NULL) && (memo->receiver != receiver))
    memo = &inner;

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

    // Ignore fields (see isect_field), and methods that the receiver can't call.
    if(is_field(r->ast) ||
      (check_receiver && (receiver != NULL) &&
        !receiver_may_run_joined(receiver, r, from, memo, opt)) ||
      (check_typeargs && !joined_accept_typeargs(r, memo, from, opt)))
    {
      deferred_reify_free(r);
      continue;
    }

    join_method(&joined, r, preferred, type, NULL, opt);
  }

  ref_memo_free(inner.refs);
  ref_memo_free(inner.params);
  joined_method_free_signatures(&joined);
  return joined.method;
}

// isect_pick for the methods that `receiver` and `check_typeargs` leave, or
// `result` if there are none. If it's one of them, the method of `result` still
// gives the default arguments. Takes ownership of `result`.
static deferred_reification_t* isect_pick_again(pass_opt_t* opt, ast_t* from,
  ast_t* type, ast_t* receiver, bool check_typeargs, const char* name,
  bool allow_private, lookup_memo_t* memo, deferred_reification_t* result)
{
  deferred_reification_t* picked = isect_pick(opt, from, type, receiver, true,
    check_typeargs, name, allow_private, NULL, memo, result);

  if(picked == NULL)
    return result;

  deferred_reify_free(result);
  return picked;
}

// What `type`, an alias, unfolds to for a lookup. A receiver is a value, as in
// unfold_receiver. lookup_ref records the result for each reference, so this
// keeps the aliases in the type. Their groups also decide which method a partial
// application uses (#4088). The caller frees the result, which can be NULL.
static ast_t* unfold_for_lookup(ast_t* type, pass_opt_t* opt)
{
  ast_t* unfolded = fold_as_value(type, opt);
  return (unfolded == type) ? typealias_unfold_nested(type) : unfolded;
}

// A search for a field in the members of an intersection.
typedef struct field_search_t
{
  ast_t* from;
  const char* name;
  bool allow_private;
  lookup_memo_t* memo;

  // The aliases and type parameters that the search went through.
  alias_memo_t* seen;
  astlist_t* fields;
} field_search_t;

// Adds the field of `type`, or of each of its members if it's an intersection
// or a reference to one. So it doesn't matter how the members are grouped.
static void find_fields(pass_opt_t* opt, field_search_t* search, ast_t* type)
{
  const void* ignored;

  switch(ast_id(type))
  {
    case TK_ISECTTYPE:
      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
        find_fields(opt, search, c);

      return;

    case TK_TYPEPARAMREF:
      if(alias_memo_get(search->seen, type, &ignored))
        return;

      alias_memo_add(&search->seen, type, NULL);
      find_fields(opt, search, ast_childidx((ast_t*)ast_data(type), 1));
      return;

    case TK_TYPEALIASREF:
    {
      if(alias_memo_get(search->seen, type, &ignored))
        return;

      alias_memo_add(&search->seen, type, NULL);
      ast_t* unfolded = unfold_for_lookup(type, opt);

      if(unfolded != NULL)
        find_fields(opt, search, unfolded);

      ast_free_unattached(unfolded);
      return;
    }

    case TK_UNIONTYPE:
      // A lookup never finds a field in a union. isect_pick has looked for a
      // method in it, and a second lookup at each level of a nested constraint
      // would double the time.
      return;

    default:
    {
      deferred_reification_t* r = lookup_base(opt, search->from, type, NULL,
        type, search->name, false, search->allow_private, NULL, search->memo);

      if((r != NULL) && is_field(r->ast))
        search->fields = astlist_push(search->fields, (ast_t*)r);
      else
        deferred_reify_free(r);
    }
  }
}

static ast_t* field_type(pass_opt_t* opt, deferred_reification_t* r)
{
  return deferred_reify_for_check(r, ast_childidx(r->ast, 1), opt);
}

// Whether `a` and `b` are the same field of the same class, and its type in `a`
// is the same as in `b` or more specific.
static bool field_stands_for(pass_opt_t* opt, deferred_reification_t* a,
  deferred_reification_t* b)
{
  if(a->ast != b->ast)
    return false;

  ast_t* a_type = field_type(opt, a);
  ast_t* b_type = field_type(opt, b);
  bool ok = guard_type_is_more_specific(a_type, b_type, NULL, opt) ||
    (types_are_equivalent(a_type, b_type, opt) &&
    guard_equivalent_types_merge(a_type, b_type, opt));
  ast_free_unattached(a_type);
  ast_free_unattached(b_type);
  return ok;
}

// The field `name` of `type`, an intersection, or NULL if it has none. Only the
// constraint of a type parameter, as written or as an iftype narrows it, can
// lead to a class here. If several members have the field, it's the one with
// the most specific type (see field_stands_for). If there is none, sets
// `*conflict` to two of them that don't agree. The caller frees those.
static deferred_reification_t* isect_field(pass_opt_t* opt, ast_t* from,
  ast_t* type, const char* name, bool allow_private, lookup_memo_t* memo,
  deferred_reification_t* conflict[2])
{
  field_search_t search = {from, name, allow_private, memo, NULL, NULL};
  find_fields(opt, &search, type);
  deferred_reification_t* result = NULL;

  for(astlist_t* f = search.fields; (f != NULL) && (result == NULL);
    f = astlist_next(f))
  {
    result = (deferred_reification_t*)astlist_data(f);

    for(astlist_t* o = search.fields; (o != NULL) && (result != NULL);
      o = astlist_next(o))
    {
      deferred_reification_t* other = (deferred_reification_t*)astlist_data(o);

      if((o != f) && !field_stands_for(opt, result, other))
      {
        conflict[0] = result;
        conflict[1] = other;
        result = NULL;
      }
    }
  }

  if(result != NULL)
    conflict[0] = conflict[1] = NULL;

  for(astlist_t* f = search.fields; f != NULL; f = astlist_next(f))
  {
    deferred_reification_t* r = (deferred_reification_t*)astlist_data(f);

    if((r != result) && (r != conflict[0]) && (r != conflict[1]))
      deferred_reify_free(r);
  }

  astlist_free(search.fields);
  alias_memo_free(search.seen);
  return result;
}

static void report_field_conflict(pass_opt_t* opt, ast_t* from, ast_t* type,
  const char* name, deferred_reification_t* conflict[2])
{
  if(conflict[0]->ast != conflict[1]->ast)
  {
    ast_error(opt->check.errors, from, "can't use field '%s' of %s: more than "
      "one class in it has a field with that name", name,
      ast_print_type(type, opt->strtab));
    return;
  }

  ast_t* a = field_type(opt, conflict[0]);
  ast_t* b = field_type(opt, conflict[1]);
  ast_error(opt->check.errors, from, "can't use field '%s' of %s: its type is "
    "%s in one member and %s in another, and neither is more specific", name,
    ast_print_type(type, opt->strtab), ast_print_type(a, opt->strtab),
    ast_print_type(b, opt->strtab));
  ast_free_unattached(a);
  ast_free_unattached(b);
}

static deferred_reification_t* lookup_isect(pass_opt_t* opt, ast_t* from,
  ast_t* call_type, ast_t* type, const char* name, bool errors,
  bool allow_private, found_methods_t* found, lookup_memo_t* memo)
{
  size_t error_count = errors_get_count(opt->check.errors);
  bool outer_isect = (found != NULL) && found->in_isect;

  if(found != NULL)
    found->in_isect = true;

  // Without `from` the lookup isn't for a call in the source, so there's no
  // receiver to check.
  ast_t* receiver = (from != NULL) ? call_type : NULL;
  deferred_reification_t* result = isect_pick(opt, from, type, receiver, false,
    false, name, allow_private, found, memo, NULL);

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
      result = isect_pick(opt, from, type, receiver, false, false, name,
        allow_private, NULL, memo, NULL);
    }
  }

  // If the receiver can't call that method, or one that it has types from, use
  // only the ones that the receiver can call.
  if((result != NULL) && (receiver != NULL) &&
    !receiver_may_run_joined(receiver, result, from, memo, opt))
    result = isect_pick_again(opt, from, type, receiver, false, name,
      allow_private, memo, result);

  // The same for the call's type arguments. `result` doesn't have the methods
  // that add nothing to it, and the receiver can't always call those.
  if((result != NULL) && !joined_accept_typeargs(result, memo, from, opt))
    result = isect_pick_again(opt, from, type, receiver, true, name,
      allow_private, memo, result);

  deferred_reification_t* conflict[2] = {NULL, NULL};

  // Each type was looked up without errors, so only a found method whose
  // default argument doesn't type-check reported anything. Then that is the
  // error, and another lookup would report it again.
  if((result == NULL) && (errors_get_count(opt->check.errors) == error_count))
    result = isect_field(opt, from, type, name, allow_private, memo, conflict);

  if(errors && (result == NULL) &&
    (errors_get_count(opt->check.errors) == error_count))
  {
    if(conflict[0] != NULL)
      report_field_conflict(opt, from, type, name, conflict);
    else
      ast_error(opt->check.errors, from, "couldn't find '%s'", name);
  }

  deferred_reify_free(conflict[0]);
  deferred_reify_free(conflict[1]);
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
      allow_private, found, memo, NULL);

  ast_t* unfolded = unfold_for_lookup(type, opt);

  if(unfolded == NULL)
    return NULL;

  deferred_reification_t* result = lookup_base(opt, from, orig, call_type,
    unfolded, name, errors, allow_private, found, memo);
  ast_free_unattached(unfolded);
  return result;
}

// Look up `name` on what `type` leads to, and set `*record` to the result for
// the other uses of `type`. It's NULL if they can't use it. If `outside` isn't
// NULL, `type` is a type parameter, and `outside` is as in lookup_in_view.
static deferred_reification_t* lookup_and_record(pass_opt_t* opt, ast_t* from,
  ast_t* orig, ast_t* call_type, ast_t* type, const char* name, bool errors,
  bool allow_private, found_methods_t* found, lookup_memo_t* memo,
  allowed_t** outside, ref_result_t** record)
{
  *record = NULL;

  // The types around the reference differ for each use of it, so leave them out
  // of `called_on` in the methods that this collects. found->called_on still
  // can't be NULL, because that means the lookup is for a `.>` chain.
  type_stack_t none = {NULL, NULL, NULL};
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
  deferred_reification_t* result = (outside != NULL) ?
    lookup_typeparam(opt, from, orig, call_type, type, name, errors,
      allow_private, found, memo, outside) :
    lookup_target(opt, from, orig, call_type, type, name, errors,
      allow_private, found, memo);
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
  *record = r;
  return result;
}

// The result for another use of the reference that `r` is for.
static deferred_reification_t* reuse_result(found_methods_t* found,
  ref_result_t* r)
{
  if(found != NULL)
    add_copies(found, r->list);

  lookup_saw_undecided_guard = lookup_saw_undecided_guard || r->undecided;
  return deferred_reify_dup(r->method);
}

// lookup_ref for a type parameter, when the lookup collects methods. What it
// collects depends on which members of a union the type parameters around it
// allow, so another use shares the result only if those give the same answers.
static deferred_reification_t* lookup_typeparam_ref(pass_opt_t* opt,
  ast_t* from, ast_t* orig, ast_t* call_type, ast_t* type, const char* name,
  bool errors, bool allow_private, found_methods_t* found,
  lookup_memo_t* memo, size_t variant)
{
  void* known;

  if(!ref_memo_get(memo->params, type, variant, &known))
  {
    if(memo->params == NULL)
      memo->params = ref_memo_create(param_results_free);

    param_results_t* none = POOL_ALLOC(param_results_t);
    none->first = NULL;
    ref_memo_put(memo->params, type, variant, none);
    known = none;
  }

  param_results_t* results = (param_results_t*)known;

  for(param_result_t* p = results->first; p != NULL; p = p->next)
  {
    allowed_t* a = p->outside;

    while((a != NULL) &&
      (receiver_can_be(found, found->views, a->member, opt) == a->allowed))
      a = a->next;

    if(a == NULL)
      return reuse_result(found, p->result);
  }

  allowed_t* outside = NULL;
  ref_result_t* record;
  deferred_reification_t* result = lookup_and_record(opt, from, orig,
    call_type, type, name, errors, allow_private, found, memo, &outside,
    &record);

  if(record == NULL)
  {
    allowed_free(outside);
    return result;
  }

  param_result_t* p = POOL_ALLOC(param_result_t);
  p->outside = outside;
  p->result = record;
  p->next = results->first;
  results->first = p;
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

  if((found != NULL) && (ast_id(type) == TK_TYPEPARAMREF))
    return lookup_typeparam_ref(opt, from, orig, call_type, type, name, errors,
      allow_private, found, memo, variant);

  void* known;

  // With errors, the lookup that recorded the result reported what's wrong.
  if(ref_memo_get(memo->refs, type, variant, &known))
    return reuse_result(found, (ref_result_t*)known);

  if(memo->refs == NULL)
    memo->refs = ref_memo_create(ref_result_free);

  // Another lookup with errors would report the same ones again.
  bool outer_again;
  deferred_reification_t* result;

  if(ref_memo_enter(memo->refs, type, variant, errors, &outer_again))
  {
    ref_result_t* record;
    result = lookup_and_record(opt, from, orig, call_type, type, name, errors,
      allow_private, found, memo, NULL, &record);

    if(record != NULL)
      ref_memo_put(memo->refs, type, variant, record);
  }
  else
    result = lookup_target(opt, from, orig, call_type, type, name, errors,
      allow_private, found, memo);

  ref_memo_leave(memo->refs, outer_again);
  return result;
}

// Whether the receiver `type` is an intersection, or an alias of one.
static bool is_or_unfolds_to_isect(ast_t* type, pass_opt_t* opt)
{
  if(ast_id(type) != TK_TYPEALIASREF)
    return ast_id(type) == TK_ISECTTYPE;

  ast_t* unfolded = unfold_receiver(type, opt);
  bool is_isect = (unfolded != NULL) && is_or_unfolds_to_isect(unfolded, opt);
  ast_free_unattached(unfolded);
  return is_isect;
}

// Sets `this_open` for the members of a union or an intersection that a lookup
// on `orig` leads to. A union or an intersection has no capability of its own,
// so only a type parameter or an arrow can be the `object`.
static void open_this(lookup_memo_t* memo, ast_t* orig)
{
  bool is_alias = ast_id(orig) == TK_TYPEALIASREF;
  ast_t* type = is_alias ? typealias_unfold(orig) : orig;
  bool has_cap = (type != NULL) &&
    ((ast_id(type) == TK_TYPEPARAMREF) || (ast_id(type) == TK_ARROW));

  if(is_alias)
    ast_free_unattached(type);

  memo->this_open = true;
  memo->object = has_cap ? orig : NULL;
}

static void close_this(lookup_memo_t* memo)
{
  memo->this_open = false;
  memo->object = NULL;
}

static deferred_reification_t* lookup_base(pass_opt_t* opt, ast_t* from,
  ast_t* orig, ast_t* call_type, ast_t* type, const char* name, bool errors,
  bool allow_private, found_methods_t* found, lookup_memo_t* memo)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    {
      // lookup_this_cap only gives a capability if the union is the receiver.
      bool opens = !memo->this_open && (memo->this_cap == TK_NONE);

      if(opens)
        open_this(memo, orig);

      deferred_reification_t* result = lookup_union(opt, from, orig, call_type,
        type, name, errors, allow_private, found, memo);

      if(opens)
        close_this(memo);

      return result;
    }

    case TK_ISECTTYPE:
    {
      // If the object is seen through a type parameter or an arrow, `orig` is
      // that type and not this intersection.
      bool opens = !memo->this_open && (memo->this_cap == TK_NONE) &&
        !is_or_unfolds_to_isect(orig, opt);

      if(opens)
        open_this(memo, orig);

      deferred_reification_t* result = lookup_isect(opt, from, call_type, type,
        name, errors, allow_private, found, memo);

      if(opens)
        close_this(memo);

      return result;
    }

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
        memo, type, name, errors, allow_private,
        (found == NULL) && !memo->skip_defaults);

      if((result != NULL) && (found != NULL) &&
        (!counts_union_members(found) ||
          call_can_use(found, result, from, opt)))
        add_method(found, result, from, opt);

      return result;
    }

    case TK_ARROW:
      return lookup_in_view(opt, from, orig, call_type, type,
        ast_childidx(type, 1), name, errors, allow_private, found, memo, NULL);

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

// Look up `name` for a call on `type`. `call`, `typeargs` and `written` are as
// in lookup_memo_t.
static deferred_reification_t* lookup_with_typeargs(pass_opt_t* opt,
  ast_t* call, ast_t* from, ast_t* type, const char* name, ast_t* typeargs,
  size_t written, bool errors, bool allow_private, bool skip_defaults,
  found_methods_t* found)
{
  // With `found`, `type` can be one member of the receiver.
  lookup_memo_t memo = {type, NULL, NULL, skip_defaults,
    (found != NULL) ? found->this_cap : lookup_this_cap(type, from, opt),
    typeargs, written, call, NULL, false, NULL};
  deferred_reification_t* result = lookup_base(opt, from, type, type, type,
    name, errors, allow_private, found, &memo);
  ref_memo_free(memo.refs);
  ref_memo_free(memo.params);
  return result;
}

// Look up `name` on `type`, with `type` as the receiver.
static deferred_reification_t* lookup_type(pass_opt_t* opt, ast_t* from,
  ast_t* type, const char* name, bool errors, bool allow_private,
  bool skip_defaults, found_methods_t* found)
{
  return lookup_with_typeargs(opt, NULL, from, type, name, NULL, 0, errors,
    allow_private, skip_defaults, found);
}

// As lookup_reachable_methods_ex. If `for_call` is true, a guard that takes too
// much work is undecided, as it is for the type of the call.
static astlist_t* reachable_methods(pass_opt_t* opt,
  deferred_reification_t* fun, ast_t* typeargs, bool for_call,
  bool stop_on_indeterminate, bool* indeterminate)
{
  pony_assert(!stop_on_indeterminate || (indeterminate != NULL));

  if(indeterminate != NULL)
    *indeterminate = false;

  ast_t* group = ast_parent(fun->ast);

  if((group == NULL) || (ast_id(group) != TK_METHODGROUP))
    return astlist_push(NULL, fun->ast);

  ast_t* default_method = ast_child(group);
  astlist_t* list = NULL;
  guard_run_t run = {for_call, false, LOOKUP_WORK_LIMIT};

  for(ast_t* spec = ast_sibling(default_method); spec != NULL;
    spec = ast_sibling(spec))
  {
    // A specialization can name its type parameters differently from the
    // default, so bind the call's type arguments to its own.
    deferred_reification_t* spec_fun = deferred_reify_dup_for(fun,
      ast_childidx(spec, 2), typeargs, opt);
    // The callers look up `fun` on a type that can leave out a part of the
    // receiver, such as the arrow around it.
    guard_result_t r = lookup_evaluate_guard(spec_fun, spec, true, &run, opt);
    deferred_reify_free(spec_fun);

    if(r == GUARD_FALSE)
      continue;

    if(r == GUARD_INDETERMINATE)
    {
      if(indeterminate != NULL)
        *indeterminate = true;

      if(stop_on_indeterminate)
        return astlist_reverse(list);
    }

    list = astlist_push(list, spec);

    if(r == GUARD_TRUE)
      return astlist_reverse(list);
  }

  if(!ast_checkflag(default_method, AST_FLAG_OVERRIDDEN_DEFAULT))
    list = astlist_push(list, default_method);
  return astlist_reverse(list);
}

astlist_t* lookup_reachable_methods_ex(pass_opt_t* opt,
  deferred_reification_t* fun, ast_t* typeargs, bool stop_on_indeterminate,
  bool* indeterminate)
{
  return reachable_methods(opt, fun, typeargs, false, stop_on_indeterminate,
    indeterminate);
}

astlist_t* lookup_reachable_methods(pass_opt_t* opt,
  deferred_reification_t* fun, ast_t* typeargs)
{
  return reachable_methods(opt, fun, typeargs, false, false, NULL);
}

static found_method_t* find_methods(pass_opt_t* opt, ast_t* from, ast_t* type,
  const char* name, ast_t* typeargs, size_t written, bool check_typeargs,
  bool need_called_on, bool each_member, token_id this_cap)
{
  type_stack_t whole = {type, NULL, NULL};
  found_methods_t found = {typeargs, written, check_typeargs, false,
    need_called_on ? &whole : NULL, NULL, NULL, NULL, each_member, this_cap,
    NULL};
  deferred_reify_free(lookup_type(opt, from, type, name, false, false, true,
    &found));
  ref_memo_free(found.can_be);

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
  token_id this_cap = lookup_this_cap(type, from, opt);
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
      deferred_reification_t* fun = lookup_nominal(opt, from, type, true, NULL,
        type, name, search->call->typeargs, false, true, false);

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

      type_stack_t follow = {NULL, NULL, search->followed};
      ast_t* target;

      if(ast_id(type) == TK_TYPEALIASREF)
      {
        target = typealias_unfold_nested(type);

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
  type_stack_t whole = {type, NULL, NULL};
  size_t written = (typeargs != NULL) ? ast_childcount(typeargs) : 0;
  found_methods_t call = {typeargs, written, true, false, &whole, NULL, NULL,
    NULL, false, TK_NONE, NULL};
  constructor_search_t search = {&call, NULL, 0, SIZE_MAX, NULL};
  ast_t* total = total_constructor(opt, from, type, name, &search);
  alias_memo_free(search.memo);
  ref_memo_free(call.can_be);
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

// Looks at `def`, a type that can have the method `name`. Returns true to stop.
typedef bool method_visit_t(ast_t* def, const char* name, void* state);

// Calls `visit` for each type that a lookup of `name` on `type` can look at,
// with each type parameter and alias only once. Returns whether it stopped.
static bool visit_types(ast_t* type, const char* name, method_visit_t* visit,
  void* state, alias_memo_t** seen)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
    {
      ast_t* def = (ast_t*)ast_data(type);
      return (def != NULL) && visit(def, name, state);
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      for(ast_t* m = ast_child(type); m != NULL; m = ast_sibling(m))
      {
        if(visit_types(m, name, visit, state, seen))
          return true;
      }

      return false;

    case TK_ARROW:
      return visit_types(ast_childidx(type, 1), name, visit, state, seen);

    case TK_TYPEPARAMREF:
    case TK_TYPEALIASREF:
    {
      const void* ignored;

      if(alias_memo_get(*seen, type, &ignored))
        return false;

      alias_memo_add(seen, type, NULL);
      ast_t* target = referenced_type(type);
      bool stopped = (target != NULL) &&
        visit_types(target, name, visit, state, seen);
      ast_free_unattached(target);
      return stopped;
    }

    default:
      return false;
  }
}

static bool is_method_def(ast_t* member)
{
  return (member != NULL) && ((ast_id(member) == TK_FUN) ||
    (ast_id(member) == TK_BE) || (ast_id(member) == TK_NEW));
}

// `first` is the first method that count_differs found, and `bare` the first
// bare one.
typedef struct counts_t
{
  ast_t* first;
  ast_t* bare;
} counts_t;

static bool count_differs(ast_t* def, const char* name, void* state)
{
  counts_t* counts = (counts_t*)state;
  ast_t* method = lookup_member_def(def, name);

  if(!is_method_def(method))
    return false;

  if(counts->first == NULL)
    counts->first = method;

  if(ast_childcount(ast_childidx(method, 2)) !=
    ast_childcount(ast_childidx(counts->first, 2)))
    return true;

  if(ast_id(ast_child(method)) != TK_AT)
    return false;

  if(counts->bare == NULL)
    counts->bare = method;

  return ast_childcount(ast_childidx(method, 3)) !=
    ast_childcount(ast_childidx(counts->bare, 3));
}

bool lookup_counts_differ(ast_t* type, const char* name)
{
  counts_t counts = {NULL, NULL};
  alias_memo_t* seen = NULL;
  bool result = visit_types(type, name, count_differs, &counts, &seen);
  alias_memo_free(seen);
  return result;
}

// `state` is a token_id: TK_QUESTION or TK_NONE as in the methods before, or
// TK_EOF if there was none.
static bool partiality_differs(ast_t* def, const char* name, void* state)
{
  token_id* partial = (token_id*)state;
  ast_t* member = ast_get(def, name);

  if(member == NULL)
    return false;

  // The methods of a method group can differ too.
  if(!is_method_def(member))
    return true;

  token_id own = ast_id(ast_childidx(member, 6));

  if(*partial == TK_EOF)
    *partial = own;

  return own != *partial;
}

bool lookup_all_partial_or_none(ast_t* type, const char* name, bool* partial)
{
  token_id found = TK_EOF;
  alias_memo_t* seen = NULL;
  bool differs = visit_types(type, name, partiality_differs, &found, &seen);
  alias_memo_free(seen);
  *partial = found == TK_QUESTION;
  return !differs && (found != TK_EOF);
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

      if((member == NULL) || is_field(member))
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

static deferred_reification_t* lookup_for_call(pass_opt_t* opt, ast_t* call,
  ast_t* from, ast_t* type, const char* name, ast_t* typeargs, bool errors,
  bool allow_private, bool skip_defaults)
{
  // Type arguments that the program doesn't write are all inferred or all
  // defaults, so the list is complete. Count them all as written.
  size_t written = written_typeargs(typeargs);

  if((written == 0) && (typeargs != NULL))
    written = ast_childcount(typeargs);

  // Without an intersection, a call uses the method that lookup_base gives.
  if(!looks_at_isect(type, NULL, NULL))
    return lookup_with_typeargs(opt, NULL, from, type, name, typeargs, written,
      errors, allow_private, skip_defaults, NULL);

  // Without `errors`, the type can come from a type argument. Generic code
  // stays valid with a type argument that has such an intersection.
  ast_t* mixed = NULL;

  if(errors && looks_at_isect(type, name, &mixed))
  {
    report_mixed_kinds(opt, from, mixed, name);
    ast_free_unattached(mixed);
    return NULL;
  }

  size_t error_count = errors_get_count(opt->check.errors);
  deferred_reification_t* method = lookup_with_typeargs(opt, call, from, type,
    name, typeargs, written, false, allow_private, skip_defaults, NULL);

  // Without a method, any error is from a default argument that doesn't
  // type-check.
  if((method != NULL) || !errors ||
    (errors_get_count(opt->check.errors) != error_count))
    return method;

  return lookup_with_typeargs(opt, call, from, type, name, typeargs, written,
    true, allow_private, skip_defaults, NULL);
}

deferred_reification_t* lookup_call(pass_opt_t* opt, ast_t* from, ast_t* type,
  const char* name, ast_t* typeargs, bool errors, bool allow_private)
{
  return lookup_for_call(opt, NULL, from, type, name, typeargs, errors,
    allow_private, false);
}

deferred_reification_t* lookup_called(pass_opt_t* opt, ast_t* call, ast_t* from,
  ast_t* type, const char* name, ast_t* typeargs, bool errors,
  bool allow_private)
{
  return lookup_for_call(opt, call, from, type, name, typeargs, errors,
    allow_private, false);
}

deferred_reification_t* lookup_call_skip_defaults(pass_opt_t* opt, ast_t* from,
  ast_t* type, const char* name, ast_t* typeargs, bool errors,
  bool allow_private)
{
  return lookup_for_call(opt, NULL, from, type, name, typeargs, errors,
    allow_private, true);
}

// Whether `type`'s method `name` can take `typeargs`, for a nominal `type`.
static bool nominal_takes_concrete(pass_opt_t* opt, ast_t* from, ast_t* type,
  const char* name, ast_t* typeargs, bool errors)
{
  deferred_reification_t* method = lookup_nominal(opt, from, type, true, NULL,
    type, name, typeargs, false, true, false);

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
      lookup_memo_t lookups = {NULL, NULL, NULL, true, this_cap, typeargs,
        ast_childcount(typeargs), NULL, NULL, true, NULL};
      deferred_reification_t* joined = lookup_base(opt, from, type, NULL, type,
        name, false, true, NULL, &lookups);
      ref_memo_free(lookups.refs);
      bool usable = (joined != NULL) &&
        joined_accept_typeargs(joined, &lookups, from, opt);
      deferred_reify_free(joined);

      if(usable)
        return true;

      // Find a member whose method doesn't need the concrete type argument that
      // it gets, even if its constraint rejects it. `first` is the first member
      // that needs a concrete type argument and gets another.
      ast_t* first = NULL;

      for(ast_t* m = ast_child(type); m != NULL; m = ast_sibling(m))
      {
        lookup_memo_t alone = {NULL, NULL, NULL, true, this_cap, NULL, 0,
          NULL, NULL, true, NULL};
        deferred_reification_t* method = lookup_base(opt, from, m, NULL, m,
          name, false, true, NULL, &alone);
        ref_memo_free(alone.refs);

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
    lookup_this_cap(type, from, opt), &memo);
  alias_memo_free(memo);
  return ok;
}

bool lookup_typeargs_fit(pass_opt_t* opt, ast_t* from, ast_t* receiver,
  token_id this_cap, deferred_reification_t* method, ast_t* typeargs)
{
  return (typeargs == NULL) || accepts_typeargs(method, receiver, this_cap,
    typeargs, ast_childcount(typeargs), true, from, opt);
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
  omitted_result_t none = {OMITTED_NONE, NULL};
  bool has_none = false;
  q->arrow = NULL;

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    ast_t* receiver = q->receiver;

    if(!q->fixed)
      q->receiver = child;

    omitted_result_t member = omitted_default_of(q, child);
    q->receiver = receiver;

    if(member.kind == OMITTED_NONE)
    {
      if(!has_none)
        none = member;

      has_none = true;
      continue;
    }

    // A method without the parameter goes with ones that evaluate their default
    // argument.
    if((all.kind == OMITTED_NONE) || (member.kind == OMITTED_MIXED) ||
      ((all.kind == OMITTED_ABSENT) && (member.kind == OMITTED_CALLEE)))
      all.kind = member.kind;
    else if((all.kind != OMITTED_MIXED) && (all.kind != member.kind) &&
      ((all.kind != OMITTED_CALLEE) || (member.kind != OMITTED_ABSENT)))
      all.kind = OMITTED_MIXED_UNION;
  }

  // A member that needs the argument rules out a call without it. In an
  // intersection, this hides that another member of the union has another kind
  // of default argument than the rest of the intersection. No object can be
  // both of those. A partial application doesn't need the argument, but it
  // can't be on a union with a member that is OMITTED_MIXED itself.
  return (has_none && (all.kind != OMITTED_MIXED)) ? none : all;
}

static omitted_result_t omitted_default_of_isect(omitted_query_t* q,
  ast_t* type)
{
  omitted_result_t all = {OMITTED_NONE, NULL};
  bool absent = false;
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
    else if(member.kind == OMITTED_ABSENT)
    {
      absent = true;
    }
    else if(all.kind == OMITTED_NONE)
    {
      all.kind = member.kind;
    }
    else if((all.kind != member.kind) || (member.kind == OMITTED_MIXED_UNION))
    {
      all.kind = OMITTED_MIXED;
    }
  }

  // The method that runs has to take a call that one of the members' methods
  // takes. If that one doesn't have the parameter, it evaluates its own default
  // argument.
  if(absent)
  {
    if(all.kind == OMITTED_NONE)
      all.kind = (all.missing != NULL) ? OMITTED_CALLEE : OMITTED_ABSENT;
    else if(all.kind != OMITTED_CALLEE)
      all.kind = OMITTED_MIXED;
  }

  q->in_isect = outer;
  return all;
}

// The result for the parameter at `q->index` of `method` alone.
static omitted_result_t omitted_default_of_method(omitted_query_t* q,
  ast_t* method)
{
  ast_t* param = ast_childidx(ast_childidx(method, 3), q->index);
  omitted_result_t result = {OMITTED_ABSENT, NULL};

  if(param == NULL)
    return result;

  switch(param_default_kind(param))
  {
    case DEFAULT_NONE:
      result.kind = OMITTED_NONE;
      result.missing = param;
      break;

    case DEFAULT_CALLEE: result.kind = OMITTED_CALLEE; break;
    case DEFAULT_LOC: result.kind = OMITTED_LOC; break;
  }

  return result;
}

// `method` is the unguarded method of a method group and has no default
// argument for the parameter. If a guard is always true, the call can't run
// `method`. Then the specializations that it can run decide, and they need
// default arguments of the same kind.
static omitted_result_t omitted_default_of_specs(omitted_query_t* q,
  deferred_reification_t* method, omitted_result_t unguarded)
{
  ast_t* typeargs = q->typeargs;

  if((typeargs != NULL) && (ast_childcount(typeargs) !=
    ast_childcount(ast_childidx(method->ast, 2))))
    typeargs = NULL;

  bool indeterminate = false;
  astlist_t* methods = reachable_methods(q->opt, method, typeargs, true, true,
    &indeterminate);
  omitted_result_t result = unguarded;

  if(!indeterminate)
  {
    for(astlist_t* m = methods; m != NULL; m = astlist_next(m))
    {
      omitted_result_t spec = omitted_default_of_method(q, astlist_data(m));

      if((m != methods) && (spec.kind != OMITTED_NONE) &&
        (spec.kind != result.kind))
        spec = unguarded;

      result = spec;

      if(result.kind == OMITTED_NONE)
        break;
    }
  }

  astlist_free(methods);
  return result;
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
  deferred_reification_t* method = lookup_nominal(q->opt, q->from, type, true,
    NULL, type, q->name, q->typeargs, false, false, false);

  if(method == NULL)
    return result;

  ast_t* self = (q->self != NULL) ? q->self :
    ((q->arrow != NULL) ? q->arrow : type);
  size_t written = (q->typeargs != NULL) ? ast_childcount(q->typeargs) : 0;
  lookup_memo_t memo = {type, NULL, NULL, true, q->this_cap, q->typeargs,
    written, NULL, NULL, true, NULL};

  bool usable = !q->in_isect || !q->only_usable ||
    (receiver_may_run(q->receiver, method, q->from, &memo, q->opt) &&
    accepts_typeargs(method, self, q->this_cap, q->typeargs, written, true,
      q->from, q->opt));

  if(usable)
  {
    result = omitted_default_of_method(q, method->ast);
    ast_t* group = ast_parent(method->ast);

    if((result.kind == OMITTED_NONE) && (group != NULL) &&
      (ast_id(group) == TK_METHODGROUP) && (ast_child(group) == method->ast))
      result = omitted_default_of_specs(q, method, result);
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
    {OMITTED_CALLEE, NULL}, {OMITTED_LOC, NULL}, {OMITTED_MIXED, NULL},
    {OMITTED_MIXED_UNION, NULL}, {OMITTED_ABSENT, NULL}};
  const size_t count = sizeof(found) / sizeof(found[0]);
  alias_memo_t** memo = &q->memo[q->in_isect ? 1 : 0];
  const void* known = NULL;
  bool is_alias = ast_id(type) == TK_TYPEALIASREF;
  ast_t* inner = is_alias ? typealias_unfold_nested(type) :
    typeparam_constraint(type);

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
  ast_t* type, token_id this_cap, const char* name, ast_t* typeargs,
  size_t index, ast_t** missing)
{
  omitted_query_t q;
  memset(&q, 0, sizeof(q));
  q.opt = opt;
  q.from = from;
  q.name = name;
  q.index = index;
  q.typeargs = typeargs;
  q.this_cap = this_cap;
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
