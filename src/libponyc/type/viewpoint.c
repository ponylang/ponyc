#include "viewpoint.h"
#include "alias.h"
#include "assemble.h"
#include "cap.h"
#include "subtype.h"
#include "type_assume.h"
#include "typealias.h"
#include "typeparam.h"
#include "../ast/astbuild.h"
#include "../pass/names.h"
#include "../pkg/program.h"
#include "../../libponyrt/ds/fun.h"
#include "../../libponyrt/ds/hash.h"
#include "ponyassert.h"
#include <string.h>

enum
{
  VIEW_UPPER_NO,
  VIEW_UPPER_YES,
  VIEW_UPPER_FORCE
};

typedef enum
{
  VIEWPOINT_NORMAL = 0,
  VIEWPOINT_EPH_VAL = 1,
  // Skips ephemeral downgrade checks (used for subtrees with zero
  // non-sendable leaves and already-reduced irreducible TK_ARROW results).
  VIEWPOINT_NO_DOWNGRADE = 2
} viewpoint_mode_t;

bool viewpoint_defers_arrow_container(ast_t* ast)
{
  if(ast == NULL)
    return false;

  switch(ast_id(ast))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    case TK_TYPEALIASREF:
      return true;

    case TK_TYPEARGS:
      return (ast_parent(ast) != NULL) &&
        (ast_id(ast_parent(ast)) == TK_TYPEALIASREF);

    default:
      return false;
  }
}

bool viewpoint_left_side_ok(ast_t* arrow)
{
  pony_assert(ast_id(arrow) == TK_ARROW);
  ast_t* left = ast_child(arrow);

  switch(ast_id(left))
  {
    case TK_ISO:
    case TK_TRN:
    case TK_REF:
    case TK_VAL:
    case TK_BOX:
    case TK_THISTYPE:
    case TK_TYPEPARAMREF:
      return true;

    case TK_ARROW:
    case TK_NOMINAL:
    case TK_TAG:
    case TK_UNIONTYPE:
      return !ast_arrow_has_unbuilt_left(arrow);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold_defer_arrows(left);
      token_id body = (unfolded != NULL) ? ast_id(unfolded) : TK_NONE;
      ast_free_unattached(unfolded);

      return (body == TK_TYPEPARAMREF) ||
        (((body == TK_NOMINAL) || (body == TK_ARROW) ||
          (body == TK_UNIONTYPE)) &&
          !ast_arrow_has_unbuilt_left(arrow));
    }

    default: {}
  }

  return false;
}

bool viewpoint_typeparams_have_caps(ast_t* ast)
{
  if(ast == NULL)
    return true;

  if((ast_id(ast) == TK_TYPEPARAMREF) && (type_cap(ast) == TK_NONE))
    return false;

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    if(!viewpoint_typeparams_have_caps(child))
      return false;
  }

  return true;
}

bool viewpoint_in_typeargs(ast_t* type)
{
  ast_t* parent = ast_parent(type);

  while(parent != NULL)
  {
    switch(ast_id(parent))
    {
      case TK_TYPEARGS:
        return true;

      case TK_UNIONTYPE:
      case TK_ISECTTYPE:
      case TK_TUPLETYPE:
      case TK_ARROW:
        parent = ast_parent(parent);
        break;

      default:
        return false;
    }
  }

  return false;
}

static size_t alias_def_hash(ast_t* def)
{
  return ponyint_hash_ptr(def);
}

static bool alias_def_cmp(ast_t* a, ast_t* b)
{
  return a == b;
}

// A set of type aliases, which the program owns.
DECLARE_HASHMAP(alias_defs, alias_defs_t, ast_t);
DEFINE_HASHMAP(alias_defs, alias_defs_t, ast_t, alias_def_hash, alias_def_cmp,
  NULL);

// Whether `type` names a recursive alias outside the type arguments of a
// nominal type. Adds the other aliases that it names there to `seen`, and the
// new ones to `work`.
static bool names_recursive_alias(ast_t* type, alias_defs_t* seen,
  astlist_t** work)
{
  switch(ast_id(type))
  {
    case TK_TYPEALIASREF:
    {
      ast_t* def = (ast_t*)ast_data(type);

      if(typealias_is_recursive(def))
        return true;

      size_t index = HASHMAP_UNKNOWN;

      if(alias_defs_get(seen, def, &index) == NULL)
      {
        alias_defs_put(seen, def);
        *work = astlist_push(*work, def);
      }
      break;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    case TK_ARROW:
    case TK_TYPEARGS:
    case TK_PROVIDES:
      break;

    default:
      return false;
  }

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    if(names_recursive_alias(child, seen, work))
      return true;
  }

  return false;
}

// Whether `type` leads to a recursive alias
// without going into the type arguments of a nominal type.
static bool leads_to_recursive_alias(ast_t* type)
{
  alias_defs_t seen;
  alias_defs_init(&seen, 8);
  astlist_t* work = NULL;
  bool leads = names_recursive_alias(type, &seen, &work);

  // A chain of aliases can be too long for a function that calls itself.
  while(!leads && (work != NULL))
  {
    ast_t* def;
    work = astlist_pop(work, &def);
    leads = names_recursive_alias(ast_childidx(def, 3), &seen, &work);
  }

  astlist_free(work);
  alias_defs_destroy(&seen);
  return leads;
}

// Whether `type` has an alias that can't be opened yet. With `any`, that's each
// alias until PASS_TYPEALIAS_RECURSION has accepted all of them.
static bool has_closed_alias(ast_t* type, bool any)
{
  switch(ast_id(type))
  {
    case TK_TYPEALIASREF:
    {
      ast_t* def = (ast_t*)ast_data(type);

      if(program_aliases_checked(def))
        return false;

      // An alias that doesn't lead to a recursive one always expands to an end.
      return any || !program_aliases_resolved(def) ||
        leads_to_recursive_alias(type);
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    case TK_ARROW:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(has_closed_alias(child, any))
          return true;
      }

      return false;

    default:
      return false;
  }
}

bool viewpoint_waits_for_aliases(ast_t* type)
{
  return has_closed_alias(type, false);
}

bool viewpoint_can_reduce_arrow(ast_t* arrow)
{
  pony_assert(ast_id(arrow) == TK_ARROW);

  // PASS_TYPEALIAS_RECURSION opens aliases whose definitions can still have
  // viewpoints with recorded steps. If each unfold reduced those too, its time
  // would double with each alias in a chain.
  return viewpoint_typeparams_have_caps(arrow) && names_resolved(arrow) &&
    !has_closed_alias(arrow, true);
}

ast_t* viewpoint_reduce(ast_t* arrow, ast_t* left, bool in_typeargs,
  pass_opt_t* opt)
{
  pony_assert(ast_id(arrow) == TK_ARROW);
  ast_t* right = ast_childidx(arrow, 1);

  if(in_typeargs && leads_to_recursive_alias(right))
  {
    ast_t* result = ast_dup(arrow);
    ast_t* old_left = ast_child(result);
    ast_replace(&old_left, ast_dup(left));
    return result;
  }

  return viewpoint_rebuild_arrow(arrow, left, right, VIEWPOINT_REBUILD_KEEP,
    opt);
}

bool viewpoint_can_open(ast_t* type)
{
  if(ast_id(type) != TK_ARROW)
    return false;

  ast_t* right = type;

  while(ast_id(right) == TK_ARROW)
    right = ast_childidx(right, 1);

  switch(ast_id(right))
  {
    case TK_TYPEALIASREF:
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      return viewpoint_typeparams_have_caps(type) && names_resolved(type);

    default:
      return false;
  }
}

ast_t* viewpoint_open(ast_t* type, pass_opt_t* opt)
{
  if(!viewpoint_can_open(type))
    return NULL;

  AST_GET_CHILDREN(type, left, right);
  return viewpoint_rebuild_arrow(type, left, right, VIEWPOINT_REBUILD_KEEP,
    opt);
}

bool viewpoint_left_is_known(ast_t* arrow)
{
  pony_assert(ast_id(arrow) == TK_ARROW);

  switch(ast_id(ast_child(arrow)))
  {
    case TK_ISO:
    case TK_TRN:
    case TK_REF:
    case TK_VAL:
    case TK_BOX:
    case TK_TAG:
      return true;

    default:
      return false;
  }
}

// Whether viewpoint_can_open is true for `type`, or for a member of it that
// isn't in a type argument.
static bool has_viewpoint_to_open(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_ARROW:
      return viewpoint_can_open(type);

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(has_viewpoint_to_open(child))
          return true;
      }

      return false;

    default:
      return false;
  }
}

static void open_members(ast_t** astp, pass_opt_t* opt)
{
  if(!has_viewpoint_to_open(*astp))
    return;

  ast_t* opened = viewpoint_open(*astp, opt);

  if(opened != NULL)
  {
    ast_replace(astp, opened);
    return;
  }

  ast_t* child = ast_child(*astp);

  while(child != NULL)
  {
    open_members(&child, opt);
    child = ast_sibling(child);
  }
}

ast_t* viewpoint_open_members(ast_t* type, pass_opt_t* opt)
{
  if(!has_viewpoint_to_open(type))
    return NULL;

  ast_t* result = ast_dup(type);
  open_members(&result, opt);
  return result;
}

ast_t* viewpoint_or_alias_open(ast_t* type, pass_opt_t* opt)
{
  return (ast_id(type) == TK_TYPEALIASREF) ? typealias_unfold(type) :
    viewpoint_open(type, opt);
}

typedef struct type_visit_t
{
  ast_t* key;
  const struct type_visit_t* prev;
} type_visit_t;

typedef struct leaf_visit_t
{
  ast_t* alias_ref;
  unsigned int tuple_depth;
  bool cycled_in_tuple;
  struct leaf_visit_t* prev;
} leaf_visit_t;

static bool type_visit_contains_node(const type_visit_t* visited, ast_t* key)
{
  for(const type_visit_t* v = visited; v != NULL; v = v->prev)
  {
    if(v->key == key)
      return true;
  }

  return false;
}

static bool type_visit_contains_alias(const type_visit_t* visited,
  ast_t* alias_ref)
{
  for(const type_visit_t* v = visited; v != NULL; v = v->prev)
  {
    if((ast_id(v->key) == TK_TYPEALIASREF) &&
      type_assume_same(v->key, alias_ref, true))
      return true;
  }

  return false;
}

static ast_t* viewpoint_type_mode(ast_t* l_type, ast_t* r_type,
  viewpoint_mode_t mode, pass_opt_t* opt);

// Whether `cap` and `eph` are `iso^` or `trn^` once any alias is resolved.
static bool pair_is_ephemeral_isolated(token_id cap, token_id eph)
{
  cap_aliasing(&cap, &eph);
  return (eph == TK_EPHEMERAL) && ((cap == TK_ISO) || (cap == TK_TRN));
}

static void apply_eph_val_cap(bool eph_val, token_id* cap, token_id* eph)
{
  if(eph_val && pair_is_ephemeral_isolated(*cap, *eph))
  {
    *cap = TK_VAL;
    *eph = TK_NONE;
  }
}

static bool add_cap_pair(token_id cap, token_id eph, token_id* caps,
  token_id* ephs, int* count);

// The downgrade that AST_FLAG_ARROW_EPH_VAL stores on `arrow`.
static viewpoint_downgrade_t arrow_stored_downgrade(ast_t* arrow)
{
  return ast_checkflag(arrow, AST_FLAG_ARROW_EPH_VAL) ?
    VIEWPOINT_DOWNGRADE_ALWAYS : VIEWPOINT_DOWNGRADE_NEVER;
}

viewpoint_downgrade_t viewpoint_arrow_downgrade(ast_t* arrow, pass_opt_t* opt)
{
  pony_assert(ast_id(arrow) == TK_ARROW);
  (void)opt;
  return arrow_stored_downgrade(arrow);
}

static bool caps_have_pair_ephemeral_isolated(const token_id* caps,
  const token_id* ephs, int count)
{
  for(int i = 0; i < count; i++)
  {
    if(pair_is_ephemeral_isolated(caps[i], ephs[i]))
      return true;
  }

  return false;
}

bool viewpoint_downgrade_left_caps(viewpoint_downgrade_t downgrade,
  token_id* caps, token_id* ephs, int* count)
{
  switch(downgrade)
  {
    case VIEWPOINT_DOWNGRADE_NEVER:
      return true;

    case VIEWPOINT_DOWNGRADE_ALWAYS:
    {
      // Rewrite in place: each pair is read before any write can reach it.
      int n = *count;
      *count = 0;

      for(int i = 0; i < n; i++)
      {
        token_id cap = caps[i];
        token_id eph = ephs[i];
        apply_eph_val_cap(true, &cap, &eph);

        if(!add_cap_pair(cap, eph, caps, ephs, count))
          return false;
      }

      return true;
    }

    case VIEWPOINT_DOWNGRADE_VARIES:
      if(!caps_have_pair_ephemeral_isolated(caps, ephs, *count))
        return true;

      return add_cap_pair(TK_VAL, TK_NONE, caps, ephs, count);
  }

  pony_assert(0);
  return false;
}

#ifndef PONY_NDEBUG
// TODO(#7989): remove with AST_FLAG_ARROW_EPH_VAL.
bool viewpoint_arrow_eph_val_shadow(ast_t* arrow)
{
  return ast_checkflag(arrow, AST_FLAG_ARROW_EPH_VAL);
}

static bool caps_contain_pair(token_id cap, token_id eph,
  const token_id* caps, const token_id* ephs, int count)
{
  for(int i = 0; i < count; i++)
  {
    if((caps[i] == cap) && (ephs[i] == eph))
      return true;
  }

  return false;
}

// TODO(#7989): remove with AST_FLAG_ARROW_EPH_VAL.
// Assert that the list `after` is the list `before` with each pair mapped by
// apply_eph_val_cap(eph_val), as a set.
static void shadow_check_downgraded_caps(const token_id* before_caps,
  const token_id* before_ephs, int before_count, const token_id* after_caps,
  const token_id* after_ephs, int after_count, bool eph_val)
{
  token_id want_caps[CAP_SPLIT_MAX];
  token_id want_ephs[CAP_SPLIT_MAX];

  for(int i = 0; i < before_count; i++)
  {
    want_caps[i] = before_caps[i];
    want_ephs[i] = before_ephs[i];
    apply_eph_val_cap(eph_val, &want_caps[i], &want_ephs[i]);
    pony_assert(caps_contain_pair(want_caps[i], want_ephs[i], after_caps,
      after_ephs, after_count));
  }

  for(int i = 0; i < after_count; i++)
    pony_assert(caps_contain_pair(after_caps[i], after_ephs[i], want_caps,
      want_ephs, before_count));
}
#endif

// viewpoint_downgrade_left_caps. Debug builds also check the result against
// apply_eph_val_cap applied to each pair.
// TODO(#7989): call viewpoint_downgrade_left_caps directly once
// AST_FLAG_ARROW_EPH_VAL is gone.
static bool downgrade_left_caps_checked(viewpoint_downgrade_t downgrade,
  token_id* caps, token_id* ephs, int* count)
{
#ifndef PONY_NDEBUG
  token_id before_caps[CAP_SPLIT_MAX];
  token_id before_ephs[CAP_SPLIT_MAX];
  int before_count = *count;
  memcpy(before_caps, caps, sizeof(token_id) * (size_t)before_count);
  memcpy(before_ephs, ephs, sizeof(token_id) * (size_t)before_count);
#endif

  bool ok = viewpoint_downgrade_left_caps(downgrade, caps, ephs, count);

#ifndef PONY_NDEBUG
  if(ok)
    shadow_check_downgraded_caps(before_caps, before_ephs, before_count, caps,
      ephs, *count, downgrade == VIEWPOINT_DOWNGRADE_ALWAYS);
#endif

  return ok;
}

bool viewpoint_arrow_left_caps(ast_t* arrow, token_id* caps, token_id* ephs,
  int* count, pass_opt_t* opt)
{
  if(!caps_have_pair_ephemeral_isolated(caps, ephs, *count))
    return true;

  viewpoint_downgrade_t d = viewpoint_arrow_downgrade(arrow, opt);
  VIEWPOINT_DOWNGRADE_SHADOW(arrow, d);
  return downgrade_left_caps_checked(d, caps, ephs, count);
}

static bool caps_have_ephemeral_isolated(const token_id* caps,
  const token_id* ephs, int count, bool* is_concrete)
{
  bool any_eph_iso = false;
  bool all_eph_iso = true;

  for(int i = 0; i < count; i++)
  {
    if(pair_is_ephemeral_isolated(caps[i], ephs[i]))
      any_eph_iso = true;
    else
      all_eph_iso = false;
  }

  if(!any_eph_iso)
    return false;

  if(is_concrete != NULL)
    *is_concrete = all_eph_iso;
  return true;
}

static bool viewpoint_left_is_ephemeral_isolated_impl(ast_t* l_type,
  bool* is_concrete, const type_visit_t* visited, pass_opt_t* opt)
{
  switch(ast_id(l_type))
  {
    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    {
      if(cap_series_ends_in_view(l_type) || is_cap_star(type_cap(l_type)))
      {
        token_id caps[CAP_SPLIT_MAX];
        token_id ephs[CAP_SPLIT_MAX];
        int count = 0;

        if(!viewpoint_possible_caps(l_type, caps, ephs,
          &count, opt) || (count == 0))
        {
          if(is_concrete != NULL)
            *is_concrete = false;
          return true;
        }

        return caps_have_ephemeral_isolated(caps, ephs, count, is_concrete);
      }

      token_id cap = type_cap(l_type);
      token_id eph = type_eph(l_type);
      cap_aliasing(&cap, &eph);

      if(eph != TK_EPHEMERAL)
        return false;

      switch(cap)
      {
        case TK_ISO:
        case TK_TRN:
          if(is_concrete != NULL)
            *is_concrete = true;
          return true;

        case TK_CAP_SEND:
        case TK_CAP_ANY:
          if(is_concrete != NULL)
            *is_concrete = false;
          return true;

        default:
          return false;
      }
    }

    case TK_TYPEALIASREF:
    {
      if(type_visit_contains_alias(visited, l_type))
        return false;

      ast_t* unfolded = typealias_unfold(l_type);

      if(unfolded == NULL)
        return false;

      type_visit_t next = { l_type, visited };
      bool ok = viewpoint_left_is_ephemeral_isolated_impl(unfolded, is_concrete,
        &next, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      bool any = false;
      bool all_concrete = true;

      for(ast_t* child = ast_child(l_type); child != NULL;
        child = ast_sibling(child))
      {
        bool child_concrete = false;

        if(viewpoint_left_is_ephemeral_isolated_impl(child, &child_concrete,
          visited, opt))
        {
          any = true;

          if(!child_concrete)
            all_concrete = false;
        } else {
          all_concrete = false;
        }
      }

      if(!any)
        return false;

      if(is_concrete != NULL)
        *is_concrete = all_concrete;
      return true;
    }

    case TK_ARROW:
    {
      token_id caps[CAP_SPLIT_MAX];
      token_id ephs[CAP_SPLIT_MAX];
      int count = 0;

      if(viewpoint_possible_caps(l_type, caps, ephs,
        &count, opt) && (count > 0))
        return caps_have_ephemeral_isolated(caps, ephs, count, is_concrete);

      // viewpoint_possible_caps returns false when some instantiation is
      // unreadable (e.g. tag); another instantiation may still yield iso^ or
      // trn^.
      AST_GET_CHILDREN(l_type, left, right);

      // Whole-type steps set the ephemerality of every instantiation: the
      // arrow can be ephemeral only if the steps can leave a value
      // ephemeral.
      if(!arrow_mods_empty(l_type))
      {
        if(arrow_mods_may_leave_ephemeral(l_type))
        {
          if(is_concrete != NULL)
            *is_concrete = false;
          return true;
        }

        return false;
      }

      viewpoint_downgrade_t d = viewpoint_arrow_downgrade(l_type, opt);
      VIEWPOINT_DOWNGRADE_SHADOW(l_type, d);

      if(d == VIEWPOINT_DOWNGRADE_ALWAYS)
      {
        if(viewpoint_left_is_ephemeral_isolated_impl(right, NULL, visited, opt))
        {
          if(is_concrete != NULL)
            *is_concrete = false;
          return true;
        }

        return false;
      }

      if(viewpoint_left_is_ephemeral_isolated_impl(left, NULL, visited, opt) ||
        viewpoint_left_is_ephemeral_isolated_impl(right, NULL, visited, opt))
      {
        if(is_concrete != NULL)
          *is_concrete = false;
        return true;
      }

      return false;
    }

    default:
      return false;
  }
}

static void ctx_visit_slot(ast_t* slot, bool is_leaf,
  viewpoint_ctx_visit_t visit, void* env)
{
  if(ast_id(slot) == TK_NONE)
    return;

  ast_t* parent = ast_parent(slot);
  visit(&slot, is_leaf, env);
  pony_assert(ast_parent(slot) == parent);
  (void)parent;
}

void viewpoint_ctx_each_type(ast_t* arrow, viewpoint_ctx_visit_t visit,
  void* env)
{
  ast_t* ctx = ast_arrow_view_ctx(arrow);

  if(ctx == NULL)
    return;

  ast_t* leaf = ast_child(ctx);
  ast_t* seg = ast_sibling(leaf);
  ctx_visit_slot(leaf, true, visit, env);

  for(; seg != NULL; seg = ast_sibling(seg))
  {
    ast_t* gate = ast_child(seg);
    ast_t* sibs = ast_sibling(gate);
    ctx_visit_slot(gate, false, visit, env);

    if(ast_id(sibs) != TK_VIEWSIBS)
      continue;

    for(ast_t* sib = ast_child(sibs); sib != NULL; sib = ast_sibling(sib))
    {
      ast_t* c = sib;
      visit(&c, false, env);
      pony_assert(ast_parent(c) == sibs);
      sib = c;
    }
  }
}

// Whether two leaves, or two gates, are the same.
static bool ctx_slot_same(ast_t* a, ast_t* b, viewpoint_same_type_t same,
  void* env)
{
  if((ast_id(a) == TK_NONE) || (ast_id(b) == TK_NONE))
    return ast_id(a) == ast_id(b);

  return same(a, b, env);
}

static bool ctx_same(ast_t* a, ast_t* b, viewpoint_same_type_t same, void* env)
{
  if((a == NULL) || (b == NULL))
    return a == b;

  ast_t* a_leaf = ast_child(a);
  ast_t* b_leaf = ast_child(b);

  if(!ctx_slot_same(a_leaf, b_leaf, same, env))
    return false;

  ast_t* a_seg = ast_sibling(a_leaf);
  ast_t* b_seg = ast_sibling(b_leaf);

  for(; (a_seg != NULL) && (b_seg != NULL);
    a_seg = ast_sibling(a_seg), b_seg = ast_sibling(b_seg))
  {
    ast_t* a_gate = ast_child(a_seg);
    ast_t* b_gate = ast_child(b_seg);

    if(!ctx_slot_same(a_gate, b_gate, same, env))
      return false;

    ast_t* a_sibs = ast_sibling(a_gate);
    ast_t* b_sibs = ast_sibling(b_gate);

    if(ast_id(a_sibs) != ast_id(b_sibs))
      return false;

    if(ast_id(a_sibs) != TK_VIEWSIBS)
      continue;

    ast_t* a_sib = ast_child(a_sibs);
    ast_t* b_sib = ast_child(b_sibs);

    for(; (a_sib != NULL) && (b_sib != NULL);
      a_sib = ast_sibling(a_sib), b_sib = ast_sibling(b_sib))
    {
      if(!same(a_sib, b_sib, env))
        return false;
    }

    if((a_sib != NULL) || (b_sib != NULL))
      return false;
  }

  return (a_seg == NULL) && (b_seg == NULL);
}

bool viewpoint_arrow_same_marks(ast_t* a, ast_t* b, viewpoint_same_type_t same,
  void* env)
{
  pony_assert(ast_id(a) == TK_ARROW);
  pony_assert(ast_id(b) == TK_ARROW);

  return (arrow_stored_downgrade(a) == arrow_stored_downgrade(b)) &&
    arrow_mods_equal(a, b) &&
    ctx_same(ast_arrow_view_ctx(a), ast_arrow_view_ctx(b), same, env);
}

// Whether an arrow is a view through ref, val or box and nothing else.
static bool arrow_is_plain_view(ast_t* arrow)
{
  if(ast_id(arrow) != TK_ARROW)
    return false;

  token_id left = ast_id(ast_child(arrow));

  return ((left == TK_REF) || (left == TK_VAL) || (left == TK_BOX)) &&
    (arrow_stored_downgrade(arrow) == VIEWPOINT_DOWNGRADE_NEVER) &&
    arrow_mods_empty(arrow) && (ast_arrow_view_ctx(arrow) == NULL);
}

bool viewpoint_can_shorten_arrow(ast_t* type)
{
  if(!arrow_is_plain_view(type))
    return false;

  AST_GET_CHILDREN(type, outer, right);
  return arrow_is_plain_view(right) &&
    (cap_view_twice(ast_id(outer), ast_id(ast_child(right))) != TK_NONE);
}

void viewpoint_shorten_arrow(ast_t* arrow)
{
  pony_assert(viewpoint_can_shorten_arrow(arrow));
  AST_GET_CHILDREN(arrow, outer, right);
  AST_GET_CHILDREN(right, inner, type);

  ast_setid(outer, cap_view_twice(ast_id(outer), ast_id(inner)));
  ast_t* r_type = ast_dup(type);
  ast_replace(&right, r_type);
}

static void ctx_slot_fingerprint(ast_t* slot, void (*append)(uint32_t),
  void (*visit_type)(ast_t*))
{
  if(ast_id(slot) == TK_NONE)
  {
    append(0);
    return;
  }

  append(1);
  visit_type(slot);
}

void viewpoint_arrow_marks_fingerprint(ast_t* arrow, void (*append)(uint32_t),
  void (*visit_type)(ast_t*))
{
  append((arrow_stored_downgrade(arrow) == VIEWPOINT_DOWNGRADE_ALWAYS) ? 1 : 0);
  arrow_mods_fingerprint(arrow, append);

  // visit_type writes each type as a self-delimiting fingerprint sequence. A
  // leaf or gate can be absent, so a tag before it records whether it is
  // present, and a tag records whether each segment holds TK_VIEWSIBS or
  // TK_VIEWFORCED. A count before each list gives its length. Then the
  // context's part of the fingerprint sequence ends where the left side's
  // part begins.
  ast_t* ctx = ast_arrow_view_ctx(arrow);

  if(ctx == NULL)
  {
    append(0);
    return;
  }

  append(1);
  ast_t* leaf = ast_child(ctx);
  ctx_slot_fingerprint(leaf, append, visit_type);
  append((uint32_t)(ast_childcount(ctx) - 1));

  for(ast_t* seg = ast_sibling(leaf); seg != NULL; seg = ast_sibling(seg))
  {
    ast_t* gate = ast_child(seg);
    ast_t* sibs = ast_sibling(gate);
    ctx_slot_fingerprint(gate, append, visit_type);

    if(ast_id(sibs) != TK_VIEWSIBS)
    {
      append(0);
      continue;
    }

    append(1);
    append((uint32_t)ast_childcount(sibs));

    for(ast_t* sib = ast_child(sibs); sib != NULL; sib = ast_sibling(sib))
      visit_type(sib);
  }
}

bool viewpoint_left_is_ephemeral_isolated(ast_t* l_type,
  bool* is_concrete, pass_opt_t* opt)
{
  return viewpoint_left_is_ephemeral_isolated_impl(l_type, is_concrete,
    NULL, opt);
}

static bool arrow_left_can_pass_mutable_impl(ast_t* left,
  viewpoint_downgrade_t downgrade, const type_visit_t* visited, pass_opt_t* opt)
{
  switch(ast_id(left))
  {
    case TK_VAL:
    case TK_BOX:
    case TK_TAG:
      return false;

    case TK_ISO:
    case TK_TRN:
    case TK_REF:
      return true;

    case TK_THISTYPE:
      return (opt != NULL) ? viewpoint_this_can_be_ref(opt) : true;

    case TK_TYPEALIASREF:
    {
      if(type_visit_contains_alias(visited, left))
        return true;

      ast_t* unfolded = typealias_unfold(left);

      if(unfolded == NULL)
        return true;

      type_visit_t next = { left, visited };
      bool ok = arrow_left_can_pass_mutable_impl(unfolded, downgrade,
        &next, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(left); child != NULL;
        child = ast_sibling(child))
      {
        if(arrow_left_can_pass_mutable_impl(child, downgrade, visited, opt))
          return true;
      }
      return false;

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    case TK_ARROW:
    {
      token_id caps[CAP_SPLIT_MAX];
      token_id ephs[CAP_SPLIT_MAX];
      int count = 0;

      if(!viewpoint_possible_caps(left, caps, ephs, &count, opt) ||
        (count == 0) || !downgrade_left_caps_checked(downgrade, caps, ephs,
          &count))
        return true;

      for(int i = 0; i < count; i++)
      {
        token_id c = caps[i];
        token_id e = ephs[i];
        cap_aliasing(&c, &e);

        if(cap_mutable(c))
          return true;
      }

      return false;
    }

    default:
      return true;
  }
}

bool viewpoint_arrow_left_can_pass_mutable(ast_t* arrow, pass_opt_t* opt)
{
  pony_assert(ast_id(arrow) == TK_ARROW);
  viewpoint_downgrade_t d = viewpoint_arrow_downgrade(arrow, opt);
  VIEWPOINT_DOWNGRADE_SHADOW(arrow, d);
  return arrow_left_can_pass_mutable_impl(ast_child(arrow), d, NULL, opt);
}

// Whether every instantiation of `left` (after the arrow's downgrade
// `downgrade`) is `val` or `tag`, which forces every leaf adapted through
// `left->` to be sendable.
static bool arrow_left_forces_sendable_impl(ast_t* left,
  viewpoint_downgrade_t downgrade, const type_visit_t* visited, pass_opt_t* opt)
{
  switch(ast_id(left))
  {
    case TK_VAL:
    case TK_TAG:
      return true;

    case TK_ISO:
    case TK_TRN:
    case TK_REF:
    case TK_BOX:
    case TK_THISTYPE:
      return false;

    case TK_TYPEALIASREF:
    {
      if(type_visit_contains_alias(visited, left))
        return false;

      ast_t* unfolded = typealias_unfold(left);

      if(unfolded == NULL)
        return false;

      type_visit_t next = { left, visited };
      bool ok = arrow_left_forces_sendable_impl(unfolded, downgrade, &next,
        opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(left); child != NULL;
        child = ast_sibling(child))
      {
        if(!arrow_left_forces_sendable_impl(child, downgrade, visited, opt))
          return false;
      }
      return ast_child(left) != NULL;

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    case TK_ARROW:
    {
      token_id caps[CAP_SPLIT_MAX];
      token_id ephs[CAP_SPLIT_MAX];
      int count = 0;

      if(!viewpoint_possible_caps(left, caps, ephs, &count,
        opt) || (count == 0) || !downgrade_left_caps_checked(downgrade, caps,
          ephs, &count))
        return false;

      for(int i = 0; i < count; i++)
      {
        token_id c = caps[i];
        token_id e = ephs[i];
        cap_aliasing(&c, &e);

        if((c != TK_VAL) && (c != TK_TAG))
          return false;
      }

      return true;
    }

    default:
      return false;
  }
}

static bool type_contains_tuple_impl(ast_t* type, const type_visit_t* visited)
{
  switch(ast_id(type))
  {
    case TK_TUPLETYPE:
      return true;

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(type_contains_tuple_impl(child, visited))
          return true;
      }
      return false;

    case TK_TYPEALIASREF:
    {
      if(type_visit_contains_alias(visited, type))
        return false;

      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return false;

      type_visit_t next = { type, visited };
      bool has = type_contains_tuple_impl(unfolded, &next);
      ast_free_unattached(unfolded);
      return has;
    }

    case TK_ARROW:
      return type_contains_tuple_impl(ast_childidx(type, 1), visited);

    default:
      return false;
  }
}

static bool type_contains_tuple(ast_t* type)
{
  return type_contains_tuple_impl(type, NULL);
}

static bool type_can_be_tuple(ast_t* type, const type_visit_t* visited,
  pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_TUPLETYPE:
      return true;

    case TK_NOMINAL:
      // is_top_type gives the exact result for an interface only because
      // traits.c's check_unguarded_declarations rejects a method with an
      // iftype guard that has no unguarded declaration, so an interface with
      // methods has them for every type argument. If that rule is relaxed,
      // this and bound_non_sendable_leaves need a check for a type argument
      // that leaves the interface empty, as overlap.c's never_empty does.
      // Otherwise a tuple of two non-sendable values counts as one leaf, and
      // a read through a consumed iso keeps its iso^.
      return is_top_type(type, true, opt);

    case TK_TYPEPARAMREF:
    {
      ast_t* def = (ast_t*)ast_data(type);
      ast_t* root = typeparam_root(def);
      ast_t* constraint = typeparam_constraint(type);

      if(constraint == NULL)
        return true;

      if(type_visit_contains_node(visited, root))
        return true;

      type_visit_t next = { root, visited };
      return type_can_be_tuple(constraint, &next, opt);
    }

    case TK_TYPEALIASREF:
    {
      if(type_visit_contains_alias(visited, type))
        return false;

      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return true;

      type_visit_t next = { type, visited };
      bool can = type_can_be_tuple(unfolded, &next, opt);
      ast_free_unattached(unfolded);
      return can;
    }

    case TK_ARROW:
      return type_can_be_tuple(ast_childidx(type, 1), visited, opt);

    case TK_UNIONTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(type_can_be_tuple(child, visited, opt))
          return true;
      }
      return false;

    case TK_ISECTTYPE:
    {
      bool all_can = true;

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(type_contains_tuple(child))
          return true;

        if(!type_can_be_tuple(child, visited, opt))
          all_can = false;
      }

      return all_can;
    }

    default:
      return false;
  }
}

static bool collect_isect_members_impl(ast_t* type, astlist_t** members,
  astlist_t** owned, const type_visit_t* visited)
{
  switch(ast_id(type))
  {
    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(!collect_isect_members_impl(child, members, owned, visited))
          return false;
      }
      return true;

    case TK_TYPEALIASREF:
    {
      if(type_visit_contains_alias(visited, type))
        return false;

      ast_t* unfolded = typealias_unfold_defer_arrows(type);

      if(unfolded == NULL)
        return false;

      *owned = astlist_push(*owned, unfolded);
      type_visit_t next = { type, visited };
      return collect_isect_members_impl(unfolded, members, owned, &next);
    }

    default:
      *members = astlist_push(*members, type);
      return true;
  }
}

static bool collect_isect_members(ast_t* type, astlist_t** members,
  astlist_t** owned)
{
  return collect_isect_members_impl(type, members, owned, NULL);
}

static unsigned int count_non_sendable_leaves_impl(ast_t* type,
  leaf_visit_t* visited, unsigned int tuple_depth, pass_opt_t* opt);

// count_non_sendable_leaves_impl for the intersection type, whose members
// collect_isect_members gave.
static unsigned int count_isect_non_sendable_leaves(ast_t* type,
  astlist_t* members, leaf_visit_t* visited, unsigned int tuple_depth,
  pass_opt_t* opt)
{
  unsigned int result = 0;
  bool all_can_be_tuple = true;
  bool any_contains_tuple = false;

  for(astlist_t* p = members; p != NULL; p = astlist_next(p))
  {
    ast_t* m = astlist_data(p);

    if(type_contains_tuple(m))
      any_contains_tuple = true;

    if(!type_can_be_tuple(m, NULL, opt))
      all_can_be_tuple = false;
  }

  if(!all_can_be_tuple && !any_contains_tuple)
  {
    // No runtime value of this intersection can be a tuple, so all
    // members denote one object reference.
    for(astlist_t* p = members; p != NULL; p = astlist_next(p))
    {
      unsigned int c = count_non_sendable_leaves_impl(astlist_data(p),
        visited, tuple_depth, opt);

      if(c > result)
        result = c;

      if(result >= 2)
      {
        result = 2;
        break;
      }
    }

    return result;
  }

  if(any_contains_tuple)
  {
    // Positional counting deduplicates matching element positions across
    // intersected tuple members of the same arity.
    bool positional = true;
    size_t tuple_count = 0;
    size_t arity = 0;
    ast_t* only_tuple = NULL;

    for(astlist_t* p = members; p != NULL; p = astlist_next(p))
    {
      ast_t* m = astlist_data(p);

      if(ast_id(m) == TK_TUPLETYPE)
      {
        size_t n = ast_childcount(m);

        if(tuple_count == 0)
        {
          arity = n;
          only_tuple = m;
        } else if(n != arity) {
          positional = false;
          break;
        }

        tuple_count++;
      } else if(type_contains_tuple(m) ||
        (count_non_sendable_leaves_impl(m, visited, tuple_depth,
          opt) != 0)) {
        positional = false;
        break;
      }
    }

    if(positional && (tuple_count > 0))
    {
      for(size_t j = 0; j < arity; j++)
      {
        unsigned int c = 0;

        if(tuple_count == 1)
        {
          c = count_non_sendable_leaves_impl(ast_childidx(only_tuple, j),
            visited, tuple_depth + 1, opt);
        } else {
          ast_t* tmp = ast_from(type, TK_ISECTTYPE);

          for(astlist_t* p = members; p != NULL; p = astlist_next(p))
          {
            ast_t* m = astlist_data(p);

            if(ast_id(m) == TK_TUPLETYPE)
              ast_append(tmp, ast_dup(ast_childidx(m, j)));
          }

          c = count_non_sendable_leaves_impl(tmp, visited,
            tuple_depth + 1, opt);
          ast_free_unattached(tmp);
        }

        result += c;

        if(result >= 2)
        {
          result = 2;
          break;
        }
      }

      return result;
    }
  }

  // In a mixed intersection that contains a tuple branch (such as
  // `T! & T & ((U8, U8) | NonTuple val)` for `T: NonTuple #any`),
  // repeated references to the same unconverted non-tuple type parameter
  // denote one object reference, so count each root at most once.
  // Concrete empty interfaces (such as `Any ref & Any ref`) denote one
  // value whose runtime matching checks tuple aliasing separately, so
  // count them collectively as at most one.
  bool seen_top_nominal = false;

  for(astlist_t* p = members; p != NULL; p = astlist_next(p))
  {
    ast_t* m = astlist_data(p);
    unsigned int c = count_non_sendable_leaves_impl(m, visited,
      tuple_depth, opt);

    if(c == 0)
      continue;

    if((ast_id(m) == TK_NOMINAL) && is_top_type(m, true, opt))
    {
      if(seen_top_nominal)
        continue;

      seen_top_nominal = true;
    }

    if((ast_id(m) == TK_TYPEPARAMREF) && cap_series_empty(m))
    {
      ast_t* m_root = typeparam_root((ast_t*)ast_data(m));
      bool seen = false;

      for(astlist_t* q = members; q != p; q = astlist_next(q))
      {
        ast_t* prev = astlist_data(q);

        if((ast_id(prev) == TK_TYPEPARAMREF) && cap_series_empty(prev) &&
          (typeparam_root((ast_t*)ast_data(prev)) == m_root) &&
          (count_non_sendable_leaves_impl(prev, visited, tuple_depth,
            opt) > 0))
        {
          seen = true;
          break;
        }
      }

      if(seen)
        continue;
    }

    result += c;

    if(result >= 2)
    {
      result = 2;
      break;
    }
  }

  return result;
}

// 2 if a value of `type` can be a tuple, which can hold two potentially
// non-sendable leaves such as (String ref, String ref); otherwise 1.
static unsigned int whole_bound_non_sendable_leaves(ast_t* type,
  const type_visit_t* visited, pass_opt_t* opt)
{
  return type_can_be_tuple(type, visited, opt) ? 2 : 1;
}

// The largest number of potentially non-sendable leaves, saturating at 2, of
// a type argument that fits `bound`, a declared type parameter constraint.
//
// A type argument fits a nominal bound only with one of the bound's own
// capabilities, so a bound whose capabilities are all sendable admits no
// potentially non-sendable leaf. A tuple fits a nominal bound only if the
// bound is an empty interface, so any other non-sendable nominal bound admits
// at most one such leaf. (Any val | NonTuple ref) admits a val, a tuple of
// vals, or one NonTuple ref. A `!` or `^` on a type parameter, on a
// constraint member, or in a type argument keeps a sendable capability
// sendable and a non-sendable one non-sendable, and never makes a type a
// tuple.
//
// This relies on check_isect_types: every member of an intersection type
// argument has the same capability.
static unsigned int bound_non_sendable_leaves(ast_t* bound,
  const type_visit_t* visited, pass_opt_t* opt)
{
  switch(ast_id(bound))
  {
    case TK_NOMINAL:
    {
      if(!cap_series_empty(bound))
        break;

      cap_member_t members[CAP_MEMBERS_MAX];
      int n = cap_members(type_cap(bound), TK_NONE, members);

      if(n == 0)
        break;

      bool all_sendable = true;

      for(int i = 0; i < n; i++)
      {
        if(!cap_sendable(members[i].cap))
          all_sendable = false;
      }

      if(all_sendable)
        return 0;

      // A tuple fits an empty interface. is_top_type gives the exact result
      // for an interface bound only while traits.c's
      // check_unguarded_declarations holds; see
      // type_can_be_tuple.
      return is_top_type(bound, true, opt) ? 2 : 1;
    }

    case TK_UNIONTYPE:
    {
      // Each value of a type argument that fits a union fits one member.
      unsigned int most = 0;

      for(ast_t* child = ast_child(bound); child != NULL;
        child = ast_sibling(child))
      {
        unsigned int c = bound_non_sendable_leaves(child, visited, opt);

        if(c > most)
          most = c;
      }

      return most;
    }

    case TK_ISECTTYPE:
    {
      if(type_contains_tuple(bound))
        break;

      // A type argument fits an intersection when it fits every member.
      unsigned int least = 2;

      for(ast_t* child = ast_child(bound); child != NULL;
        child = ast_sibling(child))
      {
        unsigned int c = bound_non_sendable_leaves(child, visited, opt);

        if(c < least)
          least = c;
      }

      return least;
    }

    case TK_TYPEPARAMREF:
    {
      if(!cap_series_empty(bound))
        break;

      ast_t* root = typeparam_root((ast_t*)ast_data(bound));
      ast_t* constraint = ast_childidx(root, 1);

      if((ast_id(constraint) == TK_NONE) ||
        type_visit_contains_node(visited, root))
        break;

      type_visit_t next = { root, visited };
      return bound_non_sendable_leaves(constraint, &next, opt);
    }

    case TK_TYPEALIASREF:
    {
      if(type_visit_contains_alias(visited, bound))
        break;

      ast_t* unfolded = typealias_unfold(bound);

      if(unfolded == NULL)
        break;

      type_visit_t next = { bound, visited };
      unsigned int c = bound_non_sendable_leaves(unfolded, &next, opt);
      ast_free_unattached(unfolded);
      return c;
    }

    default: {}
  }

  return whole_bound_non_sendable_leaves(bound, visited, opt);
}

// The largest number of potentially non-sendable leaves, saturating at 2, of
// a value of a type parameter that isn't sendable.
static unsigned int count_typeparam_non_sendable_leaves(ast_t* type,
  pass_opt_t* opt)
{
  // The count from the whole constraint in scope, including iftype
  // narrowings of it.
  unsigned int whole = whole_bound_non_sendable_leaves(type, NULL, opt);

  ast_t* root = typeparam_root((ast_t*)ast_data(type));
  ast_t* constraint = ast_childidx(root, 1);

  // A recorded capability change can give the value a capability that isn't
  // one its type argument has.
  if((ast_id(constraint) == TK_NONE) || !cap_series_empty(type))
    return whole;

  // The count from the declared constraint, member by member. A narrowing
  // only takes type arguments away, so this count holds under every
  // narrowing, including one on A! or A^. Both counts are upper bounds, so
  // the lower one is too.
  type_visit_t visit = { root, NULL };
  unsigned int declared = bound_non_sendable_leaves(constraint, &visit, opt);
  return (declared < whole) ? declared : whole;
}

// Count the maximum simultaneous potentially non-sendable leaf positions in
// `type` across all nesting depths, saturating at 2.
static unsigned int count_non_sendable_leaves_impl(ast_t* type,
  leaf_visit_t* visited, unsigned int tuple_depth, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_TUPLETYPE:
    {
      unsigned int total = 0;

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        total += count_non_sendable_leaves_impl(child, visited,
          tuple_depth + 1, opt);

        if(total >= 2)
          return 2;
      }

      return total;
    }

    case TK_UNIONTYPE:
    {
      unsigned int max_count = 0;

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        unsigned int c = count_non_sendable_leaves_impl(child, visited,
          tuple_depth, opt);

        if(c > max_count)
          max_count = c;

        if(max_count >= 2)
          return 2;
      }

      return max_count;
    }

    case TK_ISECTTYPE:
    {
      astlist_t* members = NULL;
      astlist_t* owned = NULL;
      unsigned int result = 2;

      if(collect_isect_members(type, &members, &owned))
        result = count_isect_non_sendable_leaves(type, members, visited,
          tuple_depth, opt);

      astlist_free(members);

      for(astlist_t* p = owned; p != NULL; p = astlist_next(p))
        ast_free_unattached(astlist_data(p));

      astlist_free(owned);
      return result;
    }

    case TK_TYPEALIASREF:
    {
      for(leaf_visit_t* v = visited; v != NULL; v = v->prev)
      {
        if(type_assume_same(v->alias_ref, type, true))
        {
          if(tuple_depth > v->tuple_depth)
            v->cycled_in_tuple = true;

          return 0;
        }
      }

      ast_t* unfolded = typealias_unfold_defer_arrows(type);

      if(unfolded == NULL)
        return 1;

      leaf_visit_t next = { type, tuple_depth, false, visited };
      unsigned int c = count_non_sendable_leaves_impl(unfolded, &next,
        tuple_depth, opt);
      ast_free_unattached(unfolded);

      if((c >= 1) && next.cycled_in_tuple)
        return 2;

      return c;
    }

    case TK_NOMINAL:
      return is_type_sendable(type, opt) ? 0 : 1;

    case TK_TYPEPARAMREF:
    {
      if(is_type_sendable(type, opt))
        return 0;

      return count_typeparam_non_sendable_leaves(type, opt);
    }

    case TK_ARROW:
    {
      AST_GET_CHILDREN(type, left, right);
      viewpoint_downgrade_t d = viewpoint_arrow_downgrade(type, opt);
      VIEWPOINT_DOWNGRADE_SHADOW(type, d);

      if(arrow_left_forces_sendable_impl(left, d, NULL, opt))
        return 0;

      unsigned int r_count = count_non_sendable_leaves_impl(right, visited,
        tuple_depth, opt);

      if(r_count == 0)
        return 0;

      if(r_count >= 2)
        return 2;

      if((ast_id(right) == TK_NOMINAL) || (ast_id(right) == TK_TYPEPARAMREF))
        return is_type_sendable(type, opt) ? 0 : 1;

      // r_count == 1: right has at most one non-sendable leaf, so reducing the
      // inner arrow cannot alias two leaves inside right. Check whether the
      // adapted type is sendable (e.g. `iso->(String ref, U64)`, `iso->MyStr`).
      ast_t* reduced = viewpoint_rebuild_arrow(type, left, right,
        VIEWPOINT_REBUILD_KEEP, opt);

      if(reduced == NULL)
        return 1;

      bool is_send = is_type_sendable(reduced, opt);
      ast_free_unattached(reduced);
      return is_send ? 0 : 1;
    }

    default:
      return 1;
  }
}

static unsigned int count_non_sendable_leaves(ast_t* type, pass_opt_t* opt)
{
  return count_non_sendable_leaves_impl(type, NULL, 0, opt);
}

// Count tuple elements with at least one potentially non-sendable leaf,
// saturating at 2.
static unsigned int count_tuple_non_sendable_elems(ast_t* tuple,
  pass_opt_t* opt)
{
  unsigned int nonzero = 0;

  for(ast_t* child = ast_child(tuple); child != NULL;
    child = ast_sibling(child))
  {
    if(count_non_sendable_leaves(child, opt) > 0)
    {
      nonzero++;

      if(nonzero >= 2)
        return 2;
    }
  }

  return nonzero;
}

// One deferred inner arrow. `next` is the arrow whose right side this one is.
// The first entry is the innermost arrow, and its right side is the leaf.
typedef struct inner_arrow_t
{
  ast_t* arrow;
  const struct inner_arrow_t* next;
} inner_arrow_t;

// Apply a chain of deferred inner arrows (innermost first) to `leaf`.
// Every arrow at or outer to `downgrade_from` adapts with `eph_val = true`.
static ast_t* apply_inner_arrows(const inner_arrow_t* chain, ast_t* leaf,
  const inner_arrow_t* downgrade_from, pass_opt_t* opt)
{
  ast_t* cur = ast_dup(leaf);
  bool downgrading = false;

  for(const inner_arrow_t* a = chain; (a != NULL) && (cur != NULL);
    a = a->next)
  {
    if(a == downgrade_from)
      downgrading = true;

    ast_t* next = viewpoint_rebuild_arrow(a->arrow, ast_child(a->arrow), cur,
      downgrading ? VIEWPOINT_REBUILD_EPH_VAL : VIEWPOINT_REBUILD_KEEP, opt);
    ast_free_unattached(cur);
    cur = next;
  }

  return cur;
}

// Selectively downgrade `elem` under an ephemeral-isolated outer viewpoint
// `l_type` (and optional deferred inner-arrow `chain`): subtrees with zero
// non-sendable leaves keep normal ephemeral adaptation, while potentially
// non-sendable leaves and intersections adapt uniformly through `val->`.
static ast_t* viewpoint_downgrade_elem(ast_t* l_type,
  const inner_arrow_t* chain, const inner_arrow_t* downgrade_from,
  const type_visit_t* visited, ast_t* elem, pass_opt_t* opt)
{
  if(count_non_sendable_leaves(elem, opt) == 0)
  {
    if(chain == NULL)
      return viewpoint_type_mode(l_type, elem, VIEWPOINT_NO_DOWNGRADE, opt);

    ast_t* inner_c = apply_inner_arrows(chain, elem, NULL, opt);

    if(inner_c == NULL)
      return NULL;

    ast_t* res = viewpoint_type_mode(l_type, inner_c, VIEWPOINT_NO_DOWNGRADE,
      opt);
    ast_free_unattached(inner_c);
    return res;
  }

  switch(ast_id(elem))
  {
    case TK_TUPLETYPE:
    {
      const inner_arrow_t* next_dg =
        ((chain != NULL) && (count_tuple_non_sendable_elems(elem, opt) >= 2)) ?
        chain : downgrade_from;

      ast_t* type = ast_from(elem, TK_TUPLETYPE);

      for(ast_t* child = ast_child(elem); child != NULL;
        child = ast_sibling(child))
      {
        ast_t* adapted = viewpoint_downgrade_elem(l_type, chain, next_dg,
          visited, child, opt);

        if(adapted == NULL)
        {
          ast_free_unattached(type);
          return NULL;
        }

        ast_append(type, adapted);
      }

      return type;
    }

    case TK_UNIONTYPE:
    {
      ast_t* type = ast_from(elem, TK_UNIONTYPE);

      for(ast_t* child = ast_child(elem); child != NULL;
        child = ast_sibling(child))
      {
        ast_t* adapted = viewpoint_downgrade_elem(l_type, chain,
          downgrade_from, visited, child, opt);

        if(adapted == NULL)
        {
          ast_free_unattached(type);
          return NULL;
        }

        ast_append(type, adapted);
      }

      return type;
    }

    case TK_TYPEALIASREF:
    {
      if(type_visit_contains_alias(visited, elem))
        return ast_dup(elem);

      ast_t* unfolded = typealias_unfold_defer_arrows(elem);

      if(unfolded == NULL)
        return NULL;

      type_visit_t next = { elem, visited };
      ast_t* res = viewpoint_downgrade_elem(l_type, chain, downgrade_from,
        &next, unfolded, opt);
      ast_free_unattached(unfolded);
      return res;
    }

    case TK_ARROW:
    {
      ast_t* elem_right = ast_childidx(elem, 1);
      inner_arrow_t next_chain = { elem, chain };
      return viewpoint_downgrade_elem(l_type, &next_chain, downgrade_from,
        visited, elem_right, opt);
    }

    case TK_ISECTTYPE:
    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    {
      // Downgrade intersections uniformly so members stay compatible (e.g.
      // (A #send & B #any) becomes (A #share & B #share)).
      if(chain == NULL)
        return viewpoint_type_mode(l_type, elem, VIEWPOINT_EPH_VAL, opt);

      const inner_arrow_t* leaf_dg =
        (count_non_sendable_leaves(elem, opt) >= 2) ? chain : downgrade_from;
      ast_t* inner_c = apply_inner_arrows(chain, elem, leaf_dg, opt);

      if(inner_c == NULL)
        return NULL;

      ast_t* res = viewpoint_type_mode(l_type, inner_c, VIEWPOINT_EPH_VAL, opt);
      ast_free_unattached(inner_c);
      return res;
    }

    default:
      pony_assert(0);
      return NULL;
  }
}

// Top-down adaptation of an ephemeral-isolated outer viewpoint `l_type` over a
// chain of unreduced inner arrows. Adapts sendable leaves and union branches
// individually before an inner non-ephemeral `iso->` compacts two or more
// non-sendable leaves into `iso`.
static ast_t* viewpoint_adapt_inner_arrow_chain(ast_t* l_type,
  const inner_arrow_t* chain, const type_visit_t* visited,
  ast_t* inner_right, pass_opt_t* opt)
{
  // Whole-type steps only alias or make ephemeral, so they add no mutability
  // the left side doesn't already pass.
  if(!viewpoint_arrow_left_can_pass_mutable(chain->arrow, opt))
  {
    ast_t* reduced = apply_inner_arrows(chain, inner_right, NULL, opt);

    if(reduced == NULL)
      return NULL;

    // Avoid re-entering viewpoint_adapt_inner_arrow when `reduced` stays an
    // irreducible TK_ARROW.
    viewpoint_mode_t outer_mode = (ast_id(reduced) == TK_ARROW) ?
      VIEWPOINT_NO_DOWNGRADE : VIEWPOINT_NORMAL;
    ast_t* res = viewpoint_type_mode(l_type, reduced, outer_mode, opt);
    ast_free_unattached(reduced);
    return res;
  }

  switch(ast_id(inner_right))
  {
    case TK_TYPEALIASREF:
    {
      if(type_visit_contains_alias(visited, inner_right))
        return ast_dup(inner_right);

      ast_t* unfolded = typealias_unfold_defer_arrows(inner_right);

      if(unfolded == NULL)
        return NULL;

      type_visit_t next = { inner_right, visited };
      ast_t* res = viewpoint_adapt_inner_arrow_chain(l_type, chain, &next,
        unfolded, opt);
      ast_free_unattached(unfolded);
      return res;
    }

    case TK_UNIONTYPE:
    {
      ast_t* type = ast_from(inner_right, TK_UNIONTYPE);

      for(ast_t* child = ast_child(inner_right); child != NULL;
        child = ast_sibling(child))
      {
        ast_t* adapted = viewpoint_adapt_inner_arrow_chain(l_type, chain,
          visited, child, opt);

        if(adapted == NULL)
        {
          ast_free_unattached(type);
          return NULL;
        }

        ast_append(type, adapted);
      }

      return type;
    }

    case TK_TUPLETYPE:
    {
      bool downgrade = count_tuple_non_sendable_elems(inner_right, opt) >= 2;
      ast_t* type = ast_from(inner_right, TK_TUPLETYPE);

      for(ast_t* child = ast_child(inner_right); child != NULL;
        child = ast_sibling(child))
      {
        ast_t* adapted = downgrade ?
          viewpoint_downgrade_elem(l_type, chain, chain, visited, child, opt) :
          viewpoint_adapt_inner_arrow_chain(l_type, chain, visited, child, opt);

        if(adapted == NULL)
        {
          ast_free_unattached(type);
          return NULL;
        }

        ast_append(type, adapted);
      }

      return type;
    }

    case TK_ARROW:
    {
      ast_t* next_right = ast_childidx(inner_right, 1);
      inner_arrow_t next_chain = { inner_right, chain };
      return viewpoint_adapt_inner_arrow_chain(l_type, &next_chain, visited,
        next_right, opt);
    }

    case TK_ISECTTYPE:
    case TK_TYPEPARAMREF:
    {
      viewpoint_mode_t outer_mode =
        (count_non_sendable_leaves(inner_right, opt) >= 2) ?
        VIEWPOINT_EPH_VAL : VIEWPOINT_NORMAL;
      ast_t* reduced = apply_inner_arrows(chain, inner_right,
        (outer_mode == VIEWPOINT_EPH_VAL) ? chain : NULL, opt);

      if(reduced == NULL)
        return NULL;

      // Avoid recursing back into viewpoint_adapt_inner_arrow when `reduced`
      // stayed an irreducible TK_ARROW and outer_mode is VIEWPOINT_NORMAL.
      if((ast_id(reduced) == TK_ARROW) && (outer_mode == VIEWPOINT_NORMAL))
        outer_mode = VIEWPOINT_NO_DOWNGRADE;

      ast_t* res = viewpoint_type_mode(l_type, reduced, outer_mode, opt);
      ast_free_unattached(reduced);
      return res;
    }

    default:
    {
      ast_t* reduced = apply_inner_arrows(chain, inner_right, NULL, opt);

      if(reduced == NULL)
        return NULL;

      viewpoint_mode_t outer_mode = (ast_id(reduced) == TK_ARROW) ?
        VIEWPOINT_NO_DOWNGRADE : VIEWPOINT_NORMAL;
      ast_t* res = viewpoint_type_mode(l_type, reduced, outer_mode, opt);
      ast_free_unattached(reduced);
      return res;
    }
  }
}

static ast_t* viewpoint_adapt_inner_arrow(ast_t* l_type, ast_t* inner,
  pass_opt_t* opt)
{
  // An inner arrow with a whole-type `!` or `^` stays nested: the chain adapts
  // each inner arrow over the leaf, which would apply the step to the leaf.
  pony_assert(arrow_mods_empty(inner));
  inner_arrow_t chain = { inner, NULL };
  return viewpoint_adapt_inner_arrow_chain(l_type, &chain, NULL,
    ast_childidx(inner, 1), opt);
}

// Whether the capability of `type`, a side of an arrow, comes from a view. A
// bound of that side can then be one capability that stands for several.
static bool side_is_view(ast_t* type)
{
  return (ast_id(type) == TK_ARROW) ||
    (((ast_id(type) == TK_NOMINAL) || (ast_id(type) == TK_TYPEPARAMREF)) &&
    cap_series_ends_in_view(type));
}

// flatten.c's defer_adapted records the types this removes from a reduced
// arrow: it follows how this unfolds alias references, adapts each member of
// a union, intersection or tuple, adapts inner arrows (deferring a left alias
// reference whole and adapting the right side), and keeps nominal types
// whole. A change to any of those needs the same change there.
static ast_t* viewpoint_type_impl(ast_t* l_type, ast_t* r_type,
  viewpoint_mode_t mode, pass_opt_t* opt)
{
  // Unfold left type aliases before inspecting r_type so tuple and
  // intersection checks use the underlying viewpoint origin.
  if(ast_id(l_type) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(l_type);

    if(unfolded == NULL)
      return NULL;

    ast_t* result = viewpoint_type_mode(unfolded, r_type, mode, opt);
    ast_free_unattached(unfolded);
    return result;
  }

  // Distribute union and intersection left viewpoints (such as when reifying
  // T^->... with T = (Pair iso | Pair val)) across their members.
  if((ast_id(l_type) == TK_UNIONTYPE) || (ast_id(l_type) == TK_ISECTTYPE))
  {
    ast_t* type = ast_from(l_type, ast_id(l_type));

    for(ast_t* child = ast_child(l_type); child != NULL;
      child = ast_sibling(child))
    {
      ast_t* adapted = viewpoint_type_mode(child, r_type, mode, opt);

      if(adapted == NULL)
      {
        ast_free_unattached(type);
        return NULL;
      }

      ast_append(type, adapted);
    }

    return type;
  }

  // Nothing can be read through a tuple. A type argument can put one here
  // before the flatten pass has checked it, so leave the arrow for that check.
  if(ast_id(l_type) == TK_TUPLETYPE)
  {
    BUILD(arrow, l_type,
      NODE(TK_ARROW, TREE(ast_dup(l_type)) TREE(ast_dup(r_type))));
    return arrow;
  }

  bool l_is_concrete = false;
  bool l_is_eph_isolated =
    viewpoint_left_is_ephemeral_isolated(l_type, &l_is_concrete, opt);

  if(mode == VIEWPOINT_EPH_VAL)
  {
    if(l_is_eph_isolated && l_is_concrete)
    {
      ast_t* val_cap = ast_from(l_type, TK_VAL);
      ast_t* result = viewpoint_type_mode(val_cap, r_type, VIEWPOINT_NORMAL,
        opt);
      ast_free_unattached(val_cap);
      return result;
    }

    if(!l_is_eph_isolated)
      mode = VIEWPOINT_NORMAL;
  }

  if((ast_id(l_type) == TK_ARROW) && arrow_mods_empty(l_type))
  {
    // Viewpoints adapt left to right, so (T1->T2)->T3 isn't T1->(T2->T3):
    // (trn->trn^)->box is box, but trn->(trn^->box) is val. A ref T2 is the
    // exception: T1->ref has the capability of T1, so (T1->ref)->T3 is T1->T3,
    // unless the inner arrow has a whole-type `!` or `^`, or adapts an iso^ or
    // trn^ T1 as val. A ref that comes from a view can stand for several
    // capabilities.
    AST_GET_CHILDREN(l_type, left, right);
    viewpoint_downgrade_t l_d = viewpoint_arrow_downgrade(l_type, opt);
    VIEWPOINT_DOWNGRADE_SHADOW(l_type, l_d);

    if(((ast_id(right) == TK_NOMINAL) || (ast_id(right) == TK_TYPEPARAMREF)) &&
      (type_cap(right) == TK_REF) && !cap_series_ends_in_view(right) &&
      (l_d == VIEWPOINT_DOWNGRADE_NEVER))
      return viewpoint_type_mode(left, r_type, mode, opt);
  }

  int upper = VIEW_UPPER_NO;
  ast_t* r_owned = NULL;

  switch(ast_id(r_type))
  {
    case TK_TUPLETYPE:
    {
      unsigned int nonzero = ((mode == VIEWPOINT_NORMAL) && l_is_eph_isolated) ?
        count_tuple_non_sendable_elems(r_type, opt) : 0;
      bool downgrade = nonzero >= 2;

      viewpoint_mode_t elem_mode = (!downgrade && (nonzero == 0) &&
        (mode == VIEWPOINT_NORMAL) && l_is_eph_isolated) ?
        VIEWPOINT_NO_DOWNGRADE : mode;

      ast_t* type = ast_from(r_type, TK_TUPLETYPE);

      for(ast_t* child = ast_child(r_type); child != NULL;
        child = ast_sibling(child))
      {
        ast_t* adapted = downgrade ?
          viewpoint_downgrade_elem(l_type, NULL, NULL, NULL, child, opt) :
          viewpoint_type_mode(l_type, child, elem_mode, opt);

        if(adapted == NULL)
        {
          ast_free_unattached(type);
          return NULL;
        }

        ast_append(type, adapted);
      }

      return type;
    }

    case TK_ISECTTYPE:
    {
      if((mode == VIEWPOINT_NORMAL) && l_is_eph_isolated &&
        (count_non_sendable_leaves(r_type, opt) >= 2))
        return viewpoint_type_mode(l_type, r_type, VIEWPOINT_EPH_VAL, opt);

      ast_t* type = ast_from(r_type, TK_ISECTTYPE);

      for(ast_t* child = ast_child(r_type); child != NULL;
        child = ast_sibling(child))
      {
        ast_t* adapted = viewpoint_type_mode(l_type, child, mode, opt);

        if(adapted == NULL)
        {
          ast_free_unattached(type);
          return NULL;
        }

        ast_append(type, adapted);
      }

      return type;
    }

    case TK_UNIONTYPE:
    {
      // Only one union branch holds at runtime, so branches cannot alias.
      ast_t* type = ast_from(r_type, TK_UNIONTYPE);

      for(ast_t* child = ast_child(r_type); child != NULL;
        child = ast_sibling(child))
      {
        ast_t* adapted = viewpoint_type_mode(l_type, child, mode, opt);

        if(adapted == NULL)
        {
          ast_free_unattached(type);
          return NULL;
        }

        ast_append(type, adapted);
      }

      return type;
    }

    case TK_TYPEPARAMREF:
      if((mode == VIEWPOINT_NORMAL) && l_is_eph_isolated &&
        (count_non_sendable_leaves(r_type, opt) >= 2))
        return viewpoint_type_mode(l_type, r_type, VIEWPOINT_EPH_VAL, opt);

      upper = VIEW_UPPER_NO;
      break;

    case TK_TYPEALIASREF:
    {
      unfold_scope_begin();
      ast_t* unfolded = ((mode == VIEWPOINT_NORMAL) && l_is_eph_isolated) ?
        typealias_unfold_defer_arrows(r_type) : typealias_unfold(r_type);
      ast_t* result = (unfolded != NULL) ?
        viewpoint_type_mode(l_type, unfolded, mode, opt) : NULL;
      ast_free_unattached(unfolded);
      unfold_scope_end();
      return result;
    }

    case TK_NOMINAL:
    {
      if(cap_series_ends_in_view(r_type))
      {
        token_id caps[CAP_SPLIT_MAX];
        token_id ephs[CAP_SPLIT_MAX];
        int count = 0;

        if(!viewpoint_possible_caps(r_type, caps, ephs, &count,
          opt) || (count == 0))
        {
          upper = VIEW_UPPER_NO;
          break;
        }

        bool all_share = true;

        for(int i = 0; i < count; i++)
        {
          token_id c = caps[i];
          token_id e = ephs[i];
          cap_aliasing(&c, &e);

          if((c != TK_VAL) && (c != TK_TAG))
            all_share = false;
        }

        if(all_share)
          upper = VIEW_UPPER_FORCE;
        else if(count == 1)
          upper = VIEW_UPPER_YES;
        else
          upper = VIEW_UPPER_NO;
        break;
      }

      switch(type_cap(r_type))
      {
        case TK_ISO:
        case TK_TRN:
        case TK_REF:
        case TK_BOX:
          // A known refcap on the right can be compacted.
          upper = VIEW_UPPER_YES;
          break;

        case TK_VAL:
        case TK_TAG:
        case TK_CAP_SHARE:
          // No refcap on the left modifies these.
          upper = VIEW_UPPER_FORCE;
          break;

        default: {}
      }
      break;
    }

    case TK_ARROW:
    {
      AST_GET_CHILDREN(r_type, inner_left, inner_right);

      if((mode == VIEWPOINT_NORMAL) && l_is_eph_isolated &&
        arrow_mods_empty(r_type))
        return viewpoint_adapt_inner_arrow(l_type, r_type, opt);

      ast_t* reduced = viewpoint_rebuild_arrow(r_type, inner_left,
        inner_right, VIEWPOINT_REBUILD_KEEP, opt);

      if(reduced == NULL)
        return NULL;

      if(ast_id(reduced) != TK_ARROW)
      {
        ast_t* result = viewpoint_type_mode(l_type, reduced, mode, opt);
        ast_free_unattached(reduced);
        return result;
      }

      r_type = reduced;
      r_owned = reduced;
      break;
    }

    default:
      pony_assert(0);
      return NULL;
  }

  switch(ast_id(l_type))
  {
    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    case TK_ARROW:
    {
      if(side_is_view(l_type))
      {
        token_id caps[CAP_SPLIT_MAX];
        token_id ephs[CAP_SPLIT_MAX];
        int count = 0;

        if(!viewpoint_possible_caps(l_type, caps, ephs, &count,
          opt) || (count != 1))
        {
          if(upper == VIEW_UPPER_YES)
            upper = VIEW_UPPER_NO;
          break;
        }

        token_id c = caps[0];
        token_id e = ephs[0];
        cap_aliasing(&c, &e);

        if(c == TK_REF)
        {
          ast_t* res = (r_owned != NULL) ? r_owned : ast_dup(r_type);
          return res;
        }

        break;
      }

      switch(type_cap(l_type))
      {
        case TK_REF:
        {
          // ref->T = T
          ast_t* res = (r_owned != NULL) ? r_owned : ast_dup(r_type);
          return res;
        }

        case TK_CAP_SEND:
        case TK_CAP_SHARE:
        case TK_CAP_READ:
        case TK_CAP_ALIAS:
        case TK_CAP_ANY:
        case TK_CAP_SEND_STAR:
        case TK_CAP_ANY_STAR:
          // Don't compact through an unknown refcap.
          if(upper == VIEW_UPPER_YES)
            upper = VIEW_UPPER_NO;
          break;

        default: {}
      }
      break;
    }

    case TK_THISTYPE:
      if(upper == VIEW_UPPER_YES)
        upper = VIEW_UPPER_NO;
      break;

    case TK_ISO:
    case TK_TRN:
    case TK_REF:
    case TK_VAL:
    case TK_BOX:
    case TK_TAG:
      break;

    default:
      ast_free_unattached(r_owned);
      pony_assert(0);
      return NULL;
  }

  BUILD(arrow, l_type,
    NODE(TK_ARROW,
      TREE(ast_dup(l_type))
      TREE((r_owned != NULL) ? r_owned : ast_dup(r_type))));

  if(mode == VIEWPOINT_EPH_VAL)
    ast_setflag(arrow, AST_FLAG_ARROW_EPH_VAL);

  ast_arrow_mark_provenance(arrow);

  if(upper != VIEW_UPPER_NO)
  {
    ast_t* arrow_upper = viewpoint_upper(arrow, opt);

    if(arrow_upper == NULL)
      return arrow;

    if(arrow != arrow_upper)
    {
      ast_free_unattached(arrow);
      arrow = arrow_upper;
    }
  }

  return arrow;
}

static ast_t* viewpoint_type_mode(ast_t* l_type, ast_t* r_type,
  viewpoint_mode_t mode, pass_opt_t* opt)
{
  // Cycle base case for ASSUME_VIEWPOINT: viewpoint adaptation of a
  // self-reference propagates the rhs identity. ast_dup so callers that
  // re-parent the result via ast_append don't detach r_type from its
  // current parent.
  if(type_assume_enter_tagged(TYPE_ASSUME_VIEWPOINT, l_type, r_type,
    (int)mode, NULL, false, 0, 0, NULL) != -1)
    return ast_dup(r_type);

  ast_t* result = viewpoint_type_impl(l_type, r_type, mode, opt);
  type_assume_leave(TYPE_ASSUME_VIEWPOINT);
  return result;
}

// Apply one whole-type step to `type`, which the caller owns, as alias or
// consume_type does. Returns the result, which may be `type`, or NULL.
static ast_t* apply_whole_step(ast_t* type, cap_eph_op_t op, pass_opt_t* opt)
{
  ast_t* result = NULL;

  switch(op)
  {
    case CAP_EPH_ALIAS:
      result = alias(type, opt);
      break;

    case CAP_EPH_CONSUME:
      result = consume_type(type, TK_NONE, true, NULL, opt);
      break;

    case CAP_EPH_UNALIAS:
      result = consume_type(type, TK_ALIASED, true, NULL, opt);
      break;

    // Each of these two is two steps: `!` then `^`, and `^` then `!`.
    case CAP_EPH_ALIAS_KEEP_EPH:
    case CAP_EPH_STRIP:
    {
      bool alias_first = (op == CAP_EPH_ALIAS_KEEP_EPH);
      ast_t* first = alias_first ? alias(type, opt) :
        consume_type(type, TK_NONE, true, NULL, opt);

      if(first == NULL)
        break;

      result = alias_first ? consume_type(first, TK_NONE, true, NULL, opt) :
        alias(first, opt);

      if((first != type) && (first != result))
        ast_free_unattached(first);

      break;
    }
  }

  if(result != type)
    ast_free_unattached(type);

  return result;
}

ast_t* viewpoint_rebuild_arrow(ast_t* orig, ast_t* l_type, ast_t* r_type,
  viewpoint_rebuild_t mode, pass_opt_t* opt)
{
  pony_assert(ast_id(orig) == TK_ARROW);
  viewpoint_downgrade_t d = viewpoint_arrow_downgrade(orig, opt);
  VIEWPOINT_DOWNGRADE_SHADOW(orig, d);
  bool eph_val = (mode == VIEWPOINT_REBUILD_EPH_VAL) ||
    (d != VIEWPOINT_DOWNGRADE_NEVER);

  ast_t* result = viewpoint_type_mode(l_type, r_type,
    eph_val ? VIEWPOINT_EPH_VAL : VIEWPOINT_NORMAL, opt);

  ast_t* view_ctx = ast_arrow_view_ctx(orig);

  if((view_ctx != NULL) && (result != NULL) && (ast_id(result) == TK_ARROW) &&
    (ast_arrow_view_ctx(result) == NULL))
    ast_arrow_set_view_ctx(result, ast_dup(view_ctx));

  // The whole-type steps of `orig` apply to whatever the new sides adapt to:
  // a record on an arrow, a recorded change on a nominal type or a type
  // parameter, or each member of a union or tuple.
  cap_eph_op_t ops[2];
  size_t count = arrow_mods_ops(orig, ops);

  for(size_t i = 0; (i < count) && (result != NULL); i++)
    result = apply_whole_step(result, ops[i], opt);

  return result;
}

ast_t* viewpoint_type(ast_t* l_type, ast_t* r_type, pass_opt_t* opt)
{
  return viewpoint_type_mode(l_type, r_type, VIEWPOINT_NORMAL, opt);
}

static ast_t* consume_type_owned(ast_t* r_type, pass_opt_t* opt)
{
  ast_t* res = consume_type(r_type, TK_NONE, true, NULL, opt);
  return (res == r_type) ? ast_dup(res) : res;
}

static ast_t* viewpoint_extract_with_cap(token_id cap, ast_t* r_type,
  pass_opt_t* opt)
{
  ast_t* cap_node = ast_from(r_type, cap);
  ast_t* res = viewpoint_type(cap_node, r_type, opt);
  ast_free_unattached(cap_node);
  return res;
}

// Encode non-ephemeral extracting viewpoint adaptation through existing
// viewpoint nodes: `box->R` matches `trn ▷ R` on {ref, val, box, tag}, and
// `iso->(box->R)` matches `iso ▷ R` on {ref, val, box, tag}. On `#any` and
// mixed arrows both remain sound upper approximations (never yielding `iso`
// or `trn` when `R` could be `ref` or `box`).
static ast_t* viewpoint_extract_iso_box(token_id l_cap, ast_t* r_type,
  pass_opt_t* opt)
{
  ast_t* box_r = viewpoint_extract_with_cap(TK_BOX, r_type, opt);

  if((l_cap == TK_TRN) || (box_r == NULL))
    return box_r;

  ast_t* res = viewpoint_extract_with_cap(TK_ISO, box_r, opt);
  ast_free_unattached(box_r);
  return res;
}

static bool arrow_left_is_simple_non_ephemeral(ast_t* left)
{
  ast_t* unfolded = NULL;

  if(ast_id(left) == TK_TYPEALIASREF)
  {
    unfolded = typealias_unfold(left);

    if(unfolded == NULL)
      return false;

    left = unfolded;
  }

  bool ok = false;

  switch(ast_id(left))
  {
    case TK_ISO:
    case TK_TRN:
    case TK_REF:
    case TK_VAL:
    case TK_BOX:
    case TK_TAG:
    case TK_THISTYPE:
      ok = true;
      break;

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
      if(cap_series_owns_eph(left))
      {
        token_id caps[CAP_SPLIT_MAX];
        token_id ephs[CAP_SPLIT_MAX];
        int count = 0;

        if(!cap_series_possible_caps(left, caps, ephs, &count, false) ||
          (count == 0))
          break;

        ok = true;

        for(int i = 0; i < count; i++)
        {
          if(ephs[i] == TK_EPHEMERAL)
          {
            ok = false;
            break;
          }
        }
        break;
      }

      ok = (type_eph(left) != TK_EPHEMERAL);
      break;

    default: {}
  }

  if(unfolded != NULL)
    ast_free_unattached(unfolded);

  return ok;
}

// `consume_type(TK_ARROW)` places `^` on the rightmost leaf, and `alias()`
// only aliases that leaf. Consuming a sendable arrow is therefore sound only
// when every left origin is simple and non-ephemeral and the rightmost leaf
// is `iso` or `#send`; otherwise `alias()` would leave an ephemeral or
// isolated left side unaliased and allow duplicating an `iso`.
static bool arrow_rightmost_is_iso_or_send(ast_t* type)
{
  ast_t* cur = type;
  ast_t* owned = NULL;

  while(true)
  {
    if(ast_id(cur) == TK_TYPEALIASREF)
    {
      ast_t* unfolded = typealias_unfold(cur);
      ast_free_unattached(owned);

      if(unfolded == NULL)
        return false;

      cur = unfolded;
      owned = unfolded;
      continue;
    }

    if(ast_id(cur) == TK_ARROW)
    {
      AST_GET_CHILDREN(cur, left, right);

      if(!arrow_left_is_simple_non_ephemeral(left))
      {
        ast_free_unattached(owned);
        return false;
      }

      cur = right;
      continue;
    }

    break;
  }

  bool ok = false;

  if((ast_id(cur) == TK_NOMINAL) || (ast_id(cur) == TK_TYPEPARAMREF))
  {
    token_id cap = type_cap(cur);
    token_id eph = type_eph(cur);
    cap_aliasing(&cap, &eph);
    ok = (cap == TK_ISO) || (cap == TK_CAP_SEND);
  }

  ast_free_unattached(owned);
  return ok;
}

static void classify_extract_caps(const token_id* caps, const token_id* ephs,
  int count, bool* has_iso, bool* has_trn, bool* has_ref_or_box,
  bool* has_non_none_eph)
{
  *has_iso = false;
  *has_trn = false;
  *has_ref_or_box = false;

  for(int i = 0; i < count; i++)
  {
    token_id c = caps[i];
    token_id e = ephs[i];

    if((has_non_none_eph != NULL) && (e != TK_NONE))
      *has_non_none_eph = true;

    cap_aliasing(&c, &e);

    switch(c)
    {
      case TK_ISO:
        *has_iso = true;
        break;

      case TK_TRN:
        *has_trn = true;
        break;

      case TK_REF:
      case TK_BOX:
        *has_ref_or_box = true;
        break;

      case TK_VAL:
      case TK_TAG:
        break;

      default:
        *has_ref_or_box = true;
        break;
    }
  }
}

static ast_t* viewpoint_extract_isolated(token_id l_cap, ast_t* r_type,
  pass_opt_t* opt)
{
  pony_assert((l_cap == TK_ISO) || (l_cap == TK_TRN));

  switch(ast_id(r_type))
  {
    case TK_ISECTTYPE:
      // Reject incompatible input intersections (matching `consume_type`)
      // before adapting, because extracting adaptation can weaken incompatible
      // pairs such as `(I1 ref & I2 val)` into compatible capabilities.
      if(!is_isect_compatible(r_type, true, opt))
        return NULL;
      // fall-through
    case TK_UNIONTYPE:
    case TK_TUPLETYPE:
    {
      ast_t* res = ast_from(r_type, ast_id(r_type));

      for(ast_t* child = ast_child(r_type); child != NULL;
        child = ast_sibling(child))
      {
        ast_t* elem = viewpoint_extract_isolated(l_cap, child, opt);

        if(elem == NULL)
        {
          ast_free_unattached(res);
          return NULL;
        }

        ast_append(res, elem);
      }

      if((ast_id(r_type) == TK_ISECTTYPE) &&
        !is_isect_compatible(res, true, opt))
      {
        ast_free_unattached(res);
        return NULL;
      }

      return res;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(r_type);

      if(unfolded == NULL)
        return NULL;

      ast_t* res = viewpoint_extract_isolated(l_cap, unfolded, opt);
      ast_free_unattached(unfolded);
      return res;
    }

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    {
      if(cap_series_ends_in_view(r_type))
      {
        token_id caps[CAP_SPLIT_MAX];
        token_id ephs[CAP_SPLIT_MAX];
        int count = 0;

        if(viewpoint_possible_caps(r_type, caps, ephs, &count,
          opt) && (count > 0))
        {
          bool has_iso, has_trn, has_ref_or_box;
          bool has_non_none_eph = (type_eph(r_type) != TK_NONE);
          classify_extract_caps(caps, ephs, count, &has_iso, &has_trn,
            &has_ref_or_box, &has_non_none_eph);

          if(!has_trn && !has_ref_or_box)
          {
            if(!has_iso)
            {
              if(!has_non_none_eph)
                return ast_dup(r_type);

              return viewpoint_extract_with_cap(TK_VAL, r_type, opt);
            }

            return consume_type_owned(r_type, opt);
          }
          else if(!has_iso && !has_ref_or_box)
          {
            return viewpoint_extract_with_cap(TK_VAL, r_type, opt);
          }
        }

        return viewpoint_extract_iso_box(l_cap, r_type, opt);
      }

      token_id r_cap = type_cap(r_type);
      token_id r_eph = type_eph(r_type);
      cap_aliasing(&r_cap, &r_eph);

      switch(r_cap)
      {
        case TK_ISO:
        case TK_CAP_SEND:
        case TK_CAP_SEND_STAR:
          return consume_type_owned(r_type, opt);

        case TK_VAL:
        case TK_TAG:
        case TK_CAP_SHARE:
          if(type_eph(r_type) == TK_NONE)
            return ast_dup(r_type);

          // Adapt modified capabilities (`iso!`, `#send!`, `val^`) through
          // `val->` so `!` adapts as `tag`/`#share` and `^` drops.
          return viewpoint_extract_with_cap(TK_VAL, r_type, opt);

        case TK_TRN:
          // `iso ▷ trn` and `trn ▷ trn` both yield `val`.
          return viewpoint_extract_with_cap(TK_VAL, r_type, opt);

        case TK_REF:
        case TK_BOX:
        case TK_CAP_READ:
        case TK_CAP_ALIAS:
        case TK_CAP_ANY:
        case TK_CAP_ANY_STAR:
          return viewpoint_extract_iso_box(l_cap, r_type, opt);

        default: {}
      }

      pony_assert(0);
      return NULL;
    }

    case TK_ARROW:
    {
      token_id caps[CAP_SPLIT_MAX];
      token_id ephs[CAP_SPLIT_MAX];
      int count = 0;

      if(viewpoint_possible_caps(r_type, caps, ephs, &count,
        opt) && (count > 0))
      {
        bool has_iso, has_trn, has_ref_or_box;
        classify_extract_caps(caps, ephs, count, &has_iso, &has_trn,
          &has_ref_or_box, NULL);

        if(!has_trn && !has_ref_or_box)
        {
          if(!has_iso)
            return ast_dup(r_type);

          if(arrow_rightmost_is_iso_or_send(r_type))
            return consume_type_owned(r_type, opt);
        }
        else if(!has_iso && !has_ref_or_box)
        {
          return viewpoint_extract_with_cap(TK_VAL, r_type, opt);
        }
      }

      return viewpoint_extract_iso_box(l_cap, r_type, opt);
    }

    case TK_FUNTYPE:
    case TK_LAMBDATYPE:
    case TK_BARELAMBDATYPE:
    case TK_INFERTYPE:
    case TK_ERRORTYPE:
    case TK_DONTCARETYPE:
      return ast_dup(r_type);

    default: {}
  }

  pony_assert(0);
  return NULL;
}

ast_t* viewpoint_extract(ast_t* l_type, ast_t* r_type, pass_opt_t* opt)
{
  switch(ast_id(l_type))
  {
    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(l_type);

      if(unfolded == NULL)
        return NULL;

      ast_t* result = viewpoint_extract(unfolded, r_type, opt);
      ast_free_unattached(unfolded);
      return result;
    }

    case TK_ISO:
    case TK_TRN:
      return viewpoint_extract_isolated(ast_id(l_type), r_type, opt);

    case TK_REF:
      return consume_type_owned(r_type, opt);

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    {
      if(cap_series_ends_in_view(l_type))
      {
        token_id caps[CAP_SPLIT_MAX];
        token_id ephs[CAP_SPLIT_MAX];
        int count = 0;

        if(viewpoint_possible_caps(l_type, caps, ephs, &count,
          opt) && (count > 0))
        {
          bool all_ref = true;
          bool all_non_eph_iso_trn = true;
          bool any_iso = false;

          for(int i = 0; i < count; i++)
          {
            token_id c = caps[i];
            token_id e = ephs[i];
            cap_aliasing(&c, &e);

            if(c != TK_REF)
              all_ref = false;

            if((e != TK_NONE) || ((c != TK_ISO) && (c != TK_TRN)))
              all_non_eph_iso_trn = false;

            if(c == TK_ISO)
              any_iso = true;
          }

          if(all_ref)
            return consume_type_owned(r_type, opt);

          if(all_non_eph_iso_trn)
            return viewpoint_extract_isolated(any_iso ? TK_ISO : TK_TRN,
              r_type, opt);
        }
        break;
      }

      token_id l_cap = type_cap(l_type);
      token_id l_eph = type_eph(l_type);
      cap_aliasing(&l_cap, &l_eph);

      if(((l_cap == TK_ISO) || (l_cap == TK_TRN)) && (l_eph == TK_NONE))
        return viewpoint_extract_isolated(l_cap, r_type, opt);

      if(l_cap == TK_REF)
        return consume_type_owned(r_type, opt);
      break;
    }

    default: {}
  }

  ast_t* adapted = viewpoint_type(l_type, r_type, opt);

  if(adapted == NULL)
    return NULL;

  ast_t* res = consume_type(adapted, TK_NONE, true, NULL, opt);

  if(res != adapted)
    ast_free_unattached(adapted);

  return res;
}

// Apply an arrow's whole-type steps to `bound`, a bound of the arrow without
// them that the caller owns. When the bound records the view that made it,
// the steps go after the view, so that replay applies them to each capability
// the view gives before joining (cap_series_replay). Otherwise the bound has
// one capability, and the steps apply to it.
static void apply_mods_to_bound(ast_t* bound, ast_t* arrow)
{
  cap_eph_op_t ops[2];
  size_t count = arrow_mods_ops(arrow, ops);

  for(size_t i = 0; i < count; i++)
    type_change_eph(bound, ops[i], arrow);
}

// Whether the upper and lower bounds of an arrow with whole-type steps must
// come from its listed capabilities. They must when the left side is itself
// an arrow or its capability comes from a view: the bound joins the left
// side's capabilities before the steps could apply, and a step doesn't keep
// the order of capabilities ((iso^)! is iso, which isn't below val, although
// iso^ is). A right side that is an arrow doesn't need this: nested_view_bound
// compares the bound, with the steps applied, with each capability the whole
// arrow can have.
static bool mods_need_listed_bound(ast_t* arrow)
{
  return !arrow_mods_empty(arrow) && side_is_view(ast_child(arrow));
}

// The upper or lower bound of an arrow with whole-type steps whose left side
// is itself an arrow or a type whose capability comes from a view. When that
// left side has one capability, the arrow with that capability on its left
// has the same bound, and computing it through viewpoint_upper or
// viewpoint_lower keeps the link to the target's type arguments. Otherwise the
// bound joins the capabilities the arrow can have.
static ast_t* listed_mods_bound(ast_t* arrow, bool upper, pass_opt_t* opt)
{
  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;
  ast_t* left = ast_child(arrow);

  if(viewpoint_possible_caps(left, caps, ephs, &count, opt) && (count == 1) &&
    (ephs[0] == TK_NONE) && !is_cap_set(caps[0]))
  {
    ast_t* single = ast_dup(arrow);
    ast_t* single_left = ast_child(single);
    ast_replace(&single_left, ast_from(left, caps[0]));
    ast_t* bound = upper ? viewpoint_upper(single, opt) :
      viewpoint_lower(single, opt);
    ast_free_unattached(single);
    return bound;
  }

  return viewpoint_arrow_join_target(arrow, upper, NULL, CAPENTRY_NEED, arrow,
    NULL, opt);
}

typedef enum
{
  POSSIBLE_CAPS_ALL,

  // A left side that can't be read through, such as a tag, adds nothing. In the
  // other modes, the capabilities can't be listed then.
  POSSIBLE_CAPS_SKIP_UNREADABLE,

  // A type parameter has only the capabilities that its constraint and each
  // enclosing iftype leave it. The capability written on it can be a wider set.
  POSSIBLE_CAPS_NARROWED
} possible_caps_mode_t;

static bool possible_caps_impl(ast_t* type, token_id this_cap,
  const cap_member_t* start, bool with_mods, possible_caps_mode_t mode,
  token_id* caps, token_id* ephs, int* count, pass_opt_t* opt);

// `start`, a capability that the start of `type` can stand for, with the
// ephemerality that `type` starts with. Each member of #send* and #any* has its
// own.
static cap_member_t start_of(ast_t* type, cap_member_t start)
{
  if(!is_cap_star(type_start_cap(type)))
    start.eph = type_start_eph(type);

  return start;
}

// Whether `bound` is an upper or lower bound of `arrow` when the target of both
// starts from `start`: whether each capability that `arrow` can have then is
// below or above one that `bound` can have. Returns false if the capabilities
// of `arrow` can't be listed.
static bool bounds_from_start(ast_t* arrow, ast_t* bound, bool upper,
  cap_member_t start, pass_opt_t* opt)
{
  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;

  if(!possible_caps_impl(arrow, TK_CAP_READ, &start, true, POSSIBLE_CAPS_ALL,
    caps, ephs, &count, opt))
    return false;

  token_id b_caps[CAP_SPLIT_MAX];
  token_id b_ephs[CAP_SPLIT_MAX];
  int b_count = 0;

  if(!cap_series_replay_split(bound, start_of(bound, start), b_caps, b_ephs,
    &b_count))
    return false;

  for(int i = 0; i < count; i++)
  {
    bool found = false;
    cap_aliasing(&caps[i], &ephs[i]);

    for(int j = 0; (j < b_count) && !found; j++)
    {
      token_id b_cap = b_caps[j];
      token_id b_eph = b_ephs[j];
      cap_aliasing(&b_cap, &b_eph);
      found = upper ? is_cap_sub_cap(caps[i], ephs[i], b_cap, b_eph) :
        is_cap_sub_cap(b_cap, b_eph, caps[i], ephs[i]);
    }

    if(!found)
      return false;
  }

  return true;
}

// Returns an upper or lower bound of `arrow`, given `bound`, the one computed
// from the bounds of its sides, or NULL if they give none. `bound` can be wrong
// when a side is a viewpoint. The side's bound can stand for several
// capabilities, and a view doesn't keep the order of capabilities: trn^ is
// below val, but trn->trn^ is trn, which isn't below trn->val.
//
// So if a side is a viewpoint, `bound` is the result only if it's a view of the
// target and is a bound for each capability that the target can start from.
// Otherwise this function frees it, and the result is the least upper or
// greatest lower bound of every capability that `arrow` can have, or NULL if
// they can't be listed. If `bound` was converted, it's the same for every start
// of the target, so the result is at least as close.
static ast_t* nested_view_bound(ast_t* arrow, ast_t* bound, bool upper,
  pass_opt_t* opt)
{
  if(!side_is_view(ast_child(arrow)) && !side_is_view(ast_childidx(arrow, 1)))
    return bound;

  // A side that is an alias gives an arrow with the alias unfolded.
  if((bound != NULL) && (ast_id(bound) == TK_ARROW))
    return bound;

  ast_t* target = viewpoint_arrow_target(arrow);

  if(target == NULL)
    return bound;

  cap_member_t starts[CAP_MEMBERS_MAX];
  int start_count = cap_members(type_start_cap(target), TK_NONE, starts);
  bool bounds_all = (bound != NULL) && !cap_series_has_conversion(bound);

  for(int i = 0; bounds_all && (i < start_count); i++)
  {
    bounds_all = bounds_from_start(arrow, bound, upper,
      start_of(target, starts[i]), opt);
  }

  if(bounds_all)
    return bound;

  ast_free_unattached(bound);
  return viewpoint_arrow_join_target(arrow, upper, NULL, CAPENTRY_NEED, arrow,
    NULL, opt);
}

// An upper bound of an arrow, computed from the bounds of its sides. See
// nested_view_bound for when it is wrong or missing.
static ast_t* upper_from_sides(ast_t* type, pass_opt_t* opt)
{
  // T = N | A
  // s = {k}
  // upper(s p'->T k p) = isect[k' in s](T (k'->k) eph(s, p', p))
  // eph(s, p', p) = { unalias(p) if p' = ^, forall k in s . k in {iso, trn}
  //                 { p          otherwise
  // Unless the arrow's downgrade is VIEWPOINT_DOWNGRADE_NEVER, the bound uses
  // val for ephemeral iso^/trn^ on the left instead of unaliasing p:
  // iso^->k and trn^->k are never above val->k.
  pony_assert(ast_id(type) == TK_ARROW);

  AST_GET_CHILDREN(type, left, right);
  viewpoint_downgrade_t d = viewpoint_arrow_downgrade(type, opt);
  VIEWPOINT_DOWNGRADE_SHADOW(type, d);
  bool eph_val = d != VIEWPOINT_DOWNGRADE_NEVER;
  ast_t* r_right = right;

  switch(ast_id(right))
  {
    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
      break;

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      return viewpoint_rebuild_arrow(type, left, right, VIEWPOINT_REBUILD_KEEP,
        opt);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(right);

      if(unfolded == NULL)
        return NULL;

      ast_t* result = viewpoint_rebuild_arrow(type, left, unfolded,
        VIEWPOINT_REBUILD_KEEP, opt);
      ast_free_unattached(unfolded);
      return result;
    }

    case TK_ARROW:
      r_right = viewpoint_upper(right, opt);

      if(r_right == NULL)
        return NULL;

      if((ast_id(r_right) != TK_NOMINAL) &&
        (ast_id(r_right) != TK_TYPEPARAMREF))
      {
        ast_free_unattached(r_right);
        return NULL;
      }
      break;

    default:
      pony_assert(0);
      return NULL;
  }

  token_id l_cap = TK_NONE;
  token_id l_eph = TK_NONE;

  switch(ast_id(left))
  {
    case TK_ISO:
    case TK_TRN:
    case TK_REF:
    case TK_VAL:
    case TK_BOX:
    case TK_TAG:
      l_cap = ast_id(left);
      break;

    case TK_THISTYPE:
      l_cap = TK_BOX;
      break;

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
      l_cap = type_cap(left);
      l_eph = type_eph(left);
      break;

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(left);

      if(unfolded == NULL)
      {
        if(r_right != right)
          ast_free_unattached(r_right);

        return NULL;
      }

      ast_t* result = viewpoint_rebuild_arrow(type, unfolded, r_right,
        VIEWPOINT_REBUILD_KEEP, opt);

      if(r_right != right)
        ast_free_unattached(r_right);

      ast_free_unattached(unfolded);
      return result;
    }

    case TK_ARROW:
    {
      ast_t* l_upper = viewpoint_upper(left, opt);

      if((l_upper == NULL) ||
        ((ast_id(l_upper) != TK_NOMINAL) &&
          (ast_id(l_upper) != TK_TYPEPARAMREF)))
      {
        ast_free_unattached(l_upper);

        if(r_right != right)
          ast_free_unattached(r_right);

        return NULL;
      }

      l_cap = type_cap(l_upper);
      l_eph = type_eph(l_upper);
      ast_free_unattached(l_upper);
      break;
    }

    default:
      pony_assert(0);
      return NULL;
  }

  apply_eph_val_cap(eph_val, &l_cap, &l_eph);

  token_id r_cap = type_cap(r_right);
  token_id r_eph = type_eph(r_right);
  token_id in_eph = r_eph;

  // No result: left side could be a tag.
  if(!cap_view_upper(l_cap, l_eph, &r_cap, &r_eph))
  {
    if(r_right != right)
      ast_free_unattached(r_right);

    return NULL;
  }

  ast_t* rr_right = ast_dup(r_right);
  type_view(rr_right, CAPENTRY_VIEW_UPPER, r_cap, r_eph, l_cap, l_eph, in_eph,
    type);
  apply_mods_to_bound(rr_right, type);

  if(r_right != right)
    ast_free_unattached(r_right);

  return rr_right;
}

ast_t* viewpoint_upper(ast_t* type, pass_opt_t* opt)
{
  pony_assert(ast_id(type) == TK_ARROW);

  if(mods_need_listed_bound(type))
    return listed_mods_bound(type, true, opt);

  ast_t* bound = upper_from_sides(type, opt);
  return nested_view_bound(type, bound, true, opt);
}

ast_t* viewpoint_full_upper(ast_t* type, pass_opt_t* opt)
{
  ast_t* upper = viewpoint_upper(type, opt);

  while((upper != NULL) && (ast_id(upper) == TK_ARROW))
  {
    ast_t* next = viewpoint_upper(upper, opt);
    ast_free_unattached(upper);
    upper = next;
  }

  return upper;
}

token_id viewpoint_receiver_cap(ast_t* type, pass_opt_t* opt)
{
  ast_t* bound = NULL;

  switch(ast_id(type))
  {
    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
      return cap_single(type);

    case TK_TYPEALIASREF:
      bound = typealias_unfold(type);
      break;

    case TK_ARROW:
      bound = viewpoint_full_upper(type, opt);
      break;

    default: {}
  }

  if(bound == NULL)
    return TK_NONE;

  token_id cap = viewpoint_receiver_cap(bound, opt);
  ast_free_unattached(bound);
  return cap;
}

// A lower bound of an arrow, computed from the bounds of its sides. See
// nested_view_bound for when it is wrong or missing.
static ast_t* lower_from_sides(ast_t* type, pass_opt_t* opt)
{
  // T = N | A
  // s = {k}
  // lower(s p'->T k p) = union[k' in s](T (k'->k) eph(s, p', p))
  // eph(s, p', p) = { unalias(p) if p' = ^, exists k in s . k in {iso, trn}
  //                 { p          otherwise
  // When the arrow's downgrade is VIEWPOINT_DOWNGRADE_ALWAYS, ephemeral
  // iso^/trn^ on the left adapt as non-ephemeral val instead of unaliasing p.
  pony_assert(ast_id(type) == TK_ARROW);

  AST_GET_CHILDREN(type, left, right);
  viewpoint_downgrade_t d = viewpoint_arrow_downgrade(type, opt);
  VIEWPOINT_DOWNGRADE_SHADOW(type, d);
  bool eph_val = d == VIEWPOINT_DOWNGRADE_ALWAYS;
  ast_t* r_right = right;

  switch(ast_id(right))
  {
    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
      break;

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      return viewpoint_rebuild_arrow(type, left, right, VIEWPOINT_REBUILD_KEEP,
        opt);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(right);

      if(unfolded == NULL)
        return NULL;

      ast_t* result = viewpoint_rebuild_arrow(type, left, unfolded,
        VIEWPOINT_REBUILD_KEEP, opt);
      ast_free_unattached(unfolded);
      return result;
    }

    case TK_ARROW:
      r_right = viewpoint_lower(right, opt);

      if(r_right == NULL)
        return NULL;

      if((ast_id(r_right) != TK_NOMINAL) &&
        (ast_id(r_right) != TK_TYPEPARAMREF))
      {
        ast_free_unattached(r_right);
        return NULL;
      }
      break;

    default:
      pony_assert(0);
      return NULL;
  }

  token_id l_cap = TK_NONE;
  token_id l_eph = TK_NONE;
  bool left_eph_val_applied = false;

  switch(ast_id(left))
  {
    case TK_ISO:
    case TK_TRN:
    case TK_REF:
    case TK_VAL:
    case TK_BOX:
    case TK_TAG:
      l_cap = ast_id(left);
      break;

    case TK_THISTYPE:
      l_cap = TK_CAP_READ;
      break;

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(left);

      if(unfolded == NULL)
      {
        if(r_right != right)
          ast_free_unattached(r_right);

        return NULL;
      }

      ast_t* result = viewpoint_rebuild_arrow(type, unfolded, r_right,
        VIEWPOINT_REBUILD_KEEP, opt);

      if(r_right != right)
        ast_free_unattached(r_right);

      ast_free_unattached(unfolded);
      return result;
    }

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
      if(!cap_series_ends_in_view(left))
      {
        l_cap = type_cap(left);
        l_eph = type_eph(left);
        break;
      }
      /* fall through */

    case TK_ARROW:
    {
      token_id l_caps[CAP_SPLIT_MAX];
      token_id l_ephs[CAP_SPLIT_MAX];
      int l_count = 0;

      if(!viewpoint_possible_caps(left, l_caps, l_ephs, &l_count, opt) ||
        (l_count == 0))
      {
        if(r_right != right)
          ast_free_unattached(r_right);

        return NULL;
      }

      token_id u_caps[CAP_SPLIT_MAX];
      token_id u_ephs[CAP_SPLIT_MAX];
      int u_count = 0;
      bool all_non_eph_read = true;
      bool has_ref = false;
      bool has_val = false;
      bool has_box = false;

      for(int i = 0; i < l_count; i++)
      {
        token_id lc = l_caps[i];
        token_id le = l_ephs[i];
        apply_eph_val_cap(eph_val, &lc, &le);
        cap_aliasing(&lc, &le);

        if(!add_cap_pair(lc, le, u_caps, u_ephs, &u_count))
        {
          if(r_right != right)
            ast_free_unattached(r_right);

          return NULL;
        }

        if(le != TK_NONE)
          all_non_eph_read = false;
        else if(lc == TK_REF)
          has_ref = true;
        else if(lc == TK_VAL)
          has_val = true;
        else if(lc == TK_BOX)
          has_box = true;
        else
          all_non_eph_read = false;
      }

      if(u_count == 1)
      {
        l_cap = u_caps[0];
        l_eph = u_ephs[0];
        left_eph_val_applied = true;
        break;
      }

      if(all_non_eph_read)
      {
        if(!has_ref && has_val && has_box)
          l_cap = TK_VAL;
        else if(has_ref && !has_val && has_box)
          l_cap = TK_REF;
        else
          l_cap = TK_CAP_READ;

        l_eph = TK_NONE;
        left_eph_val_applied = true;
        break;
      }

      // The left side has several capabilities, and not all are a ref, val or
      // box. nested_view_bound works out the bound.
      if(r_right != right)
        ast_free_unattached(r_right);

      return NULL;
    }

    default:
      pony_assert(0);
      return NULL;
  }

  if(!left_eph_val_applied)
    apply_eph_val_cap(eph_val, &l_cap, &l_eph);

  token_id r_cap = type_cap(r_right);
  token_id r_eph = type_eph(r_right);
  token_id in_eph = r_eph;

  // No result: left side could be a tag.
  if(!cap_view_lower(l_cap, l_eph, &r_cap, &r_eph))
  {
    if(r_right != right)
      ast_free_unattached(r_right);

    return NULL;
  }

  ast_t* rr_right = ast_dup(r_right);
  type_view(rr_right, CAPENTRY_VIEW_LOWER, r_cap, r_eph, l_cap, l_eph, in_eph,
    type);
  apply_mods_to_bound(rr_right, type);

  if(r_right != right)
    ast_free_unattached(r_right);

  return rr_right;
}

ast_t* viewpoint_lower(ast_t* type, pass_opt_t* opt)
{
  pony_assert(ast_id(type) == TK_ARROW);

  if(mods_need_listed_bound(type))
    return listed_mods_bound(type, false, opt);

  ast_t* bound = lower_from_sides(type, opt);
  return nested_view_bound(type, bound, false, opt);
}

static void replace_type_impl(ast_t** astp, ast_t* target, ast_t* with,
  bool defer_arrow, pass_opt_t* opt);

typedef struct replace_env_t
{
  ast_t* target;
  ast_t* with;
  pass_opt_t* opt;
} replace_env_t;

// Substitute into a view context's types with arrows deferred, as into the
// arrow's right side.
static void replace_ctx_type(ast_t** typep, bool is_leaf, void* env)
{
  (void)is_leaf;
  replace_env_t* e = (replace_env_t*)env;
  replace_type_impl(typep, e->target, e->with, true, e->opt);
}

static void replace_type_impl(ast_t** astp, ast_t* target, ast_t* with,
  bool defer_arrow, pass_opt_t* opt)
{
  ast_t* ast = *astp;
  ast_t* child = ast_child(ast);

  if(ast_id(ast) == TK_ARROW)
  {
    ast_t* left = child;
    ast_t* right = ast_sibling(left);
    replace_type_impl(&left, target, with, false, opt);

    // A left side that this replaced, by substitution or by rebuilding an
    // inner arrow, is the compiler's. A left side copied unchanged stays
    // unmarked, so the flatten pass still checks it. This replaces a type
    // parameter with the same parameter, or `this` with a receiver type or a
    // capability. None of these can make an alias that stands for a type
    // parameter stand for anything else, so an alias left side that this
    // changes in place needs no mark.
    if(left != child)
      ast_arrow_mark_provenance(*astp);

    replace_type_impl(&right, target, with, true, opt);

    replace_env_t env = {target, with, opt};
    viewpoint_ctx_each_type(ast, replace_ctx_type, &env);
  } else {
    bool child_defer = defer_arrow && viewpoint_defers_arrow_container(ast);

    while(child != NULL)
    {
      replace_type_impl(&child, target, with, child_defer, opt);
      child = ast_sibling(child);
    }
  }

  ast_t* node_type = ast_type(ast);

  if(node_type != NULL)
    replace_type_impl(&node_type, target, with, false, opt);

  if(ast_id(ast) == ast_id(target))
  {
    switch(ast_id(target))
    {
      case TK_THISTYPE:
        // Replace `this`.
        ast_replace(astp, ast_dup(with));
        break;

      case TK_TYPEPARAMREF:
      {
        // Match by start capability and typeparam_root (lambda-copied
        // defs, #2820) so occurrences already split (e.g. T val) stay
        // unchanged.
        ast_t* target_def = (ast_t*)ast_data(target);
        ast_t* left_def = (ast_t*)ast_data(ast);
        token_id eph = type_eph(ast);

        if(type_start_cap(ast) == type_start_cap(target))
        {
          ast_t* left_root = typeparam_root(left_def);

          if(typeparam_root(target_def) == left_root)
          {
            ast_t* a_with = with;
            bool has_series = !cap_series_empty(ast);
            bool owns_eph = cap_series_owns_eph(ast);
            bool defer_eph = has_series && (ast_id(with) == TK_TYPEPARAMREF);

            if(!defer_eph)
              a_with = apply_modifier(with, eph, opt);

            if(a_with == with)
              a_with = ast_dup(with);

            if((ast_id(a_with) == TK_TYPEPARAMREF) &&
              (typeparam_root((ast_t*)ast_data(a_with)) == left_root))
              ast_setdata(a_with, left_def);

            // The occurrence's recorded changes apply on top of the split. They
            // stay recorded: with A as an iso^, `A!` is an iso, and that isn't
            // the same as A when A is an iso. In `iftype A <: X iso^`, the
            // constraint makes the second one an X iso^.
            if(defer_eph)
            {
              bool replayed = cap_series_append(a_with, ast);

              if(owns_eph)
              {
                if(!replayed)
                  type_set_eph(a_with, eph);
              } else {
                ast_t* mod_with = apply_modifier(a_with, eph, opt);

                if(mod_with != a_with)
                {
                  ast_free_unattached(a_with);
                  a_with = mod_with;
                }
              }
            }

            ast_replace(astp, a_with);
          }
        }
        break;
      }

      default:
        pony_assert(0);
    }
  } else if((ast_id(ast) == TK_ARROW) && !defer_arrow &&
    viewpoint_can_reduce_arrow(ast)) {
    // Recalculate outermost arrow types top-down.
    ast_t* r_type = viewpoint_reduce(ast, ast_child(ast),
      viewpoint_in_typeargs(ast), opt);

    if(r_type != NULL)
      ast_replace(astp, r_type);
  }
}

static void replace_type(ast_t** astp, ast_t* target, ast_t* with,
  pass_opt_t* opt)
{
  replace_type_impl(astp, target, with, false, opt);
}

static ast_t* viewpoint_replace(ast_t* ast, ast_t* target, ast_t* with,
  bool duplicate, pass_opt_t* opt)
{
  // Target is thistype or a typeparamref. With is a type (when replacing
  // `this` in a reified method signature) or a single capability (when
  // typechecking arrow types).
  pony_assert(
    (ast_id(target) == TK_THISTYPE) ||
    (ast_id(target) == TK_TYPEPARAMREF));

  ast_t* r_ast;

  if(duplicate)
    r_ast = ast_dup(ast);
  else
    r_ast = ast;

  replace_type(&r_ast, target, with, opt);
  return r_ast;
}

ast_t* viewpoint_replacethis(ast_t* ast, ast_t* with, bool duplicate, pass_opt_t* opt)
{
  ast_t* thistype = ast_from(ast, TK_THISTYPE);
  ast_t* r_ast = viewpoint_replace(ast, thistype, with, duplicate, opt);
  ast_free_unattached(thistype);
  return r_ast;
}

static void replace_typeparam(ast_t* tuple, ast_t* type, ast_t* typeparamref,
  pass_opt_t* opt, cap_member_t member)
{
  // The split states only what the type argument is. Each occurrence keeps
  // its own recorded changes and ^/! modifier, which replace_type applies on
  // top.
  ast_t* r_tp = ast_dup(typeparamref);
  type_clear_changes(r_tp);
  type_set_eph(r_tp, TK_NONE);
  type_set_start_cap(r_tp, member.cap);
  type_set_eph(r_tp, member.eph);
  ast_t* r_type = viewpoint_replace(type, typeparamref, r_tp, true, opt);
  ast_free_unattached(r_tp);
  ast_append(tuple, r_type);
}

ast_t* viewpoint_this_as_receiver(ast_t* type, pass_opt_t* opt)
{
  ast_t* this_cap = ast_from(type, cap_for_this(&opt->check));
  ast_t* r_type = viewpoint_replacethis(type, this_cap, true, opt);
  ast_free_unattached(this_cap);
  return r_type;
}

// Whether `ref` refers to a type parameter that stands for an enclosing `this`
// that is never ref.
static bool is_this_never_ref(ast_t* ref)
{
  ast_t* def = (ast_t*)ast_data(ref);
  return (ast_id(ref) == TK_TYPEPARAMREF) && (def != NULL) &&
    ast_checkflag(def, AST_FLAG_THIS_NEVER_REF);
}

ast_t* viewpoint_reifytypeparam(ast_t* type, ast_t* typeparamref, pass_opt_t* opt)
{
  pony_assert(ast_id(typeparamref) == TK_TYPEPARAMREF);
  // A case split enumerates what the type argument's capability can be,
  // which is the start.
  token_id cap = type_start_cap(typeparamref);

  if(!is_cap_set(cap))
    return NULL;

  cap_member_t members[CAP_MEMBERS_MAX];
  int count = cap_members(cap, TK_NONE, members);
  ast_t* tuple = ast_from(type, TK_TUPLETYPE);

  for(int i = 0; i < count; i++)
  {
    if((cap == TK_CAP_READ) && (members[i].cap == TK_REF) &&
      is_this_never_ref(typeparamref))
      continue;

    replace_typeparam(tuple, type, typeparamref, opt, members[i]);
  }

  return tuple;
}

bool viewpoint_this_can_be_ref(pass_opt_t* opt)
{
  // Without a typechecker frame, `this` might be ref.
  if((opt == NULL) || opt->check.comparing_methods)
    return true;

  // A primitive is never ref, so in its box methods `this` is val or box.
  ast_t* entity = opt->check.frame->type;
  return (entity == NULL) || (ast_id(entity) != TK_PRIMITIVE);
}

void mark_enclosing_this(ast_t* type)
{
  if(ast_id(type) == TK_THISTYPE)
    ast_setflag(type, AST_FLAG_ENCLOSING_THIS);

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
    mark_enclosing_this(child);
}

ast_t* viewpoint_reifythis(ast_t* type, pass_opt_t* opt)
{
  ast_t* tuple = ast_from(type, TK_TUPLETYPE);

  if(viewpoint_this_can_be_ref(opt))
  {
    ast_t* this_ref = ast_from(type, TK_REF);
    ast_append(tuple, viewpoint_replacethis(type, this_ref, true, opt));
    ast_free_unattached(this_ref);
  }

  ast_t* this_val = ast_from(type, TK_VAL);
  ast_append(tuple, viewpoint_replacethis(type, this_val, true, opt));
  ast_free_unattached(this_val);

  ast_t* this_box = ast_from(type, TK_BOX);
  ast_append(tuple, viewpoint_replacethis(type, this_box, true, opt));
  ast_free_unattached(this_box);

  return tuple;
}

static bool reify_arrow_find(ast_t* test, ast_t* a, ast_t* b, ast_t** r_a,
  ast_t** r_b, pass_opt_t* opt)
{
  while(ast_id(test) == TK_ARROW)
  {
    AST_GET_CHILDREN(test, left, right);

    switch(ast_id(left))
    {
      case TK_THISTYPE:
      {
        *r_a = viewpoint_reifythis(a, opt);
        if(r_b != NULL)
          *r_b = viewpoint_reifythis(b, opt);
        return true;
      }

      case TK_TYPEPARAMREF:
      {
        ast_t* r = viewpoint_reifytypeparam(a, left, opt);

        if(r == NULL)
          break;

        *r_a = r;
        if(r_b != NULL)
          *r_b = viewpoint_reifytypeparam(b, left, opt);
        return true;
      }

      case TK_ARROW:
        if(reify_arrow_find(left, a, b, r_a, r_b, opt))
          return true;
        break;

      default: {}
    }

    test = right;
  }

  if(ast_id(test) == TK_TYPEPARAMREF)
  {
    ast_t* r = viewpoint_reifytypeparam(a, test, opt);

    if(r == NULL)
      return false;

    *r_a = r;
    if(r_b != NULL)
      *r_b = viewpoint_reifytypeparam(b, test, opt);
    return true;
  }

  return false;
}

static bool reify_arrow_impl(ast_t* a, ast_t* b, ast_t** r_a, ast_t** r_b,
  pass_opt_t* opt)
{
  pony_assert(ast_id(a) == TK_ARROW);
  pony_assert((b == NULL) == (r_b == NULL));
  return reify_arrow_find(a, a, b, r_a, r_b, opt);
}

ast_t* viewpoint_reifyarrow(ast_t* type, pass_opt_t* opt)
{
  ast_t* r_a = NULL;

  if(!reify_arrow_impl(type, NULL, &r_a, NULL, opt))
    return NULL;

  return r_a;
}

bool viewpoint_reifyarrow_with(ast_t* arrow, ast_t* other, ast_t** r_arrow,
  ast_t** r_other, pass_opt_t* opt)
{
  return reify_arrow_impl(arrow, other, r_arrow, r_other, opt);
}

bool viewpoint_reifypair(ast_t* a, ast_t* b, ast_t** r_a, ast_t** r_b,
  pass_opt_t* opt)
{
  pony_assert(ast_id(b) == TK_ARROW);
  return reify_arrow_impl(a, b, r_a, r_b, opt);
}

bool type_contains_any_this(ast_t* ast)
{
  if(ast == NULL)
    return false;

  if((ast_id(ast) == TK_THISTYPE) || ast_is_enclosing_this(ast))
    return true;

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    if(type_contains_any_this(child))
      return true;
  }

  return false;
}

bool type_contains_thistype(ast_t* ast)
{
  if(ast == NULL)
    return false;

  if(ast_id(ast) == TK_THISTYPE)
    return true;

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    if(type_contains_thistype(child))
      return true;
  }

  return false;
}

static bool add_cap_pair(token_id cap, token_id eph, token_id* caps,
  token_id* ephs, int* count)
{
  for(int i = 0; i < *count; i++)
  {
    if((caps[i] == cap) && (ephs[i] == eph))
      return true;
  }

  if(*count == CAP_SPLIT_MAX)
    return false;

  caps[*count] = cap;
  ephs[*count] = eph;
  (*count)++;
  return true;
}

bool viewpoint_possible_caps_this(ast_t* type, token_id this_cap,
  token_id* caps, token_id* ephs, int* count, pass_opt_t* opt)
{
  return possible_caps_impl(type, this_cap, NULL, true, POSSIBLE_CAPS_ALL, caps,
    ephs, count, opt);
}

bool viewpoint_possible_caps(ast_t* type, token_id* caps, token_id* ephs,
  int* count, pass_opt_t* opt)
{
  return possible_caps_impl(type, TK_CAP_READ, NULL, true, POSSIBLE_CAPS_ALL,
    caps, ephs, count, opt);
}

bool viewpoint_readable_caps(ast_t* type, token_id* caps, token_id* ephs,
  int* count, pass_opt_t* opt)
{
  return possible_caps_impl(type, TK_CAP_READ, NULL, true,
    POSSIBLE_CAPS_SKIP_UNREADABLE, caps, ephs, count, opt);
}

bool viewpoint_narrowed_caps(ast_t* type, token_id* caps, token_id* ephs,
  int* count, pass_opt_t* opt)
{
  return possible_caps_impl(type, TK_CAP_READ, NULL, true,
    POSSIBLE_CAPS_NARROWED, caps, ephs, count, opt);
}

// If `start` isn't NULL, the target of `type` starts from it rather than from
// each capability that its start can stand for.
static bool possible_caps_impl(ast_t* type, token_id this_cap,
  const cap_member_t* start, bool with_mods, possible_caps_mode_t mode,
  token_id* caps, token_id* ephs, int* count, pass_opt_t* opt)
{
  cap_member_t members[CAP_MEMBERS_MAX];

  switch(ast_id(type))
  {
    case TK_ISO:
    case TK_TRN:
    case TK_REF:
    case TK_VAL:
    case TK_BOX:
    case TK_TAG:
      return add_cap_pair(ast_id(type), TK_NONE, caps, ephs, count);

    case TK_THISTYPE:
    {
      int n = cap_members(this_cap, TK_NONE, members);

      for(int i = 0; i < n; i++)
      {
        if(!add_cap_pair(members[i].cap, members[i].eph, caps, ephs, count))
          return false;
      }

      return true;
    }

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    {
      if(start != NULL)
      {
        token_id s_caps[CAP_SPLIT_MAX];
        token_id s_ephs[CAP_SPLIT_MAX];
        int s_count = 0;

        if(!cap_series_replay_split(type, *start, s_caps, s_ephs, &s_count))
          return false;

        for(int i = 0; i < s_count; i++)
        {
          if(!add_cap_pair(s_caps[i], s_ephs[i], caps, ephs, count))
            return false;
        }

        return true;
      }

      if((mode == POSSIBLE_CAPS_NARROWED) && (ast_id(type) == TK_TYPEPARAMREF))
      {
        token_id p_caps[CAP_SPLIT_MAX];
        token_id p_ephs[CAP_SPLIT_MAX];
        int p_count = 0;

        if(!typeparamref_possible_caps(type, p_caps, p_ephs, &p_count))
          return false;

        for(int i = 0; i < p_count; i++)
        {
          if(!add_cap_pair(p_caps[i], p_ephs[i], caps, ephs, count))
            return false;
        }

        return true;
      }

      if(cap_series_ends_in_view(type))
        return cap_series_possible_caps(type, caps, ephs, count, false);

      int n = cap_members(type_cap(type), type_eph(type), members);

      for(int i = 0; i < n; i++)
      {
        if((members[i].cap == TK_REF) && is_this_never_ref(type))
          continue;

        if(!add_cap_pair(members[i].cap, members[i].eph, caps, ephs, count))
          return false;
      }

      return true;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(!possible_caps_impl(child, this_cap, start, true, mode,
          caps, ephs, count, opt))
          return false;
      }

      return true;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return false;

      bool ok = possible_caps_impl(unfolded, this_cap, start, with_mods,
        mode, caps, ephs, count, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_ARROW:
    {
      AST_GET_CHILDREN(type, left, right);
      token_id l_caps[CAP_SPLIT_MAX];
      token_id l_ephs[CAP_SPLIT_MAX];
      token_id r_caps[CAP_SPLIT_MAX];
      token_id r_ephs[CAP_SPLIT_MAX];
      int l_count = 0;
      int r_count = 0;

      if(!possible_caps_impl(left, this_cap, NULL, true, mode,
          l_caps, l_ephs, &l_count, opt) ||
        !possible_caps_impl(right, this_cap, start, true, mode,
          r_caps, r_ephs, &r_count, opt) ||
        !viewpoint_arrow_left_caps(type, l_caps, l_ephs, &l_count, opt))
        return false;

      for(int i = 0; i < l_count; i++)
      {
        token_id lc = l_caps[i];
        token_id le = l_ephs[i];

        for(int j = 0; j < r_count; j++)
        {
          token_id cap = r_caps[j];
          token_id eph = r_ephs[j];

          if(!cap_view_upper(lc, le, &cap, &eph))
          {
            if(mode == POSSIBLE_CAPS_SKIP_UNREADABLE)
              continue;

            return false;
          }

          // A whole-type `!` or `^` applies to each adapted capability
          // before any caller joins them: (iso^)! is iso, which isn't below
          // val, although iso^ is.
          if(with_mods)
            arrow_mods_apply_pair(type, &cap, &eph);

          if(!add_cap_pair(cap, eph, caps, ephs, count))
            return false;
        }
      }

      return true;
    }

    default: {}
  }

  return false;
}

// Whether an arrow's left side, after its downgrade, can be `iso` or
// `trn`, ephemeral or not. For any other left side, the same step on the right
// side gives the same result as a whole-type `!` or `^`, or a more
// conservative one. True when the left side's capabilities can't be listed.
static bool arrow_left_may_be_isolated(ast_t* arrow, pass_opt_t* opt)
{
  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;

  if(!viewpoint_possible_caps(ast_child(arrow), caps, ephs, &count, opt) ||
    !viewpoint_arrow_left_caps(arrow, caps, ephs, &count, opt))
    return true;

  for(int i = 0; i < count; i++)
  {
    token_id cap = caps[i];
    token_id eph = ephs[i];
    cap_aliasing(&cap, &eph);

    if((cap == TK_ISO) || (cap == TK_TRN))
      return true;
  }

  return false;
}

// Whether an arrow's recorded steps leave every capability that the arrow
// without them can have unchanged. False when those capabilities can't be
// listed.
static bool arrow_mods_are_identity(ast_t* arrow, pass_opt_t* opt)
{
  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;

  if(!possible_caps_impl(arrow, TK_CAP_READ, NULL, false, POSSIBLE_CAPS_ALL,
    caps, ephs, &count, opt))
    return false;

  for(int i = 0; i < count; i++)
  {
    token_id cap = caps[i];
    token_id eph = ephs[i];
    token_id mod_cap = cap;
    token_id mod_eph = eph;
    arrow_mods_apply_pair(arrow, &mod_cap, &mod_eph);
    cap_aliasing(&cap, &eph);

    if((cap != mod_cap) || (eph != mod_eph))
      return false;
  }

  return true;
}

// Text in every alias note. An earlier frame that contains it means the error
// already has the note.
static const char* const alias_note_text = "is an alias of a value of type";

void viewpoint_alias_note(errorframe_t* errorf, ast_t* sub, ast_t* super,
  pass_opt_t* opt)
{
  if((errorf == NULL) || (ast_id(sub) != TK_ARROW) || arrow_mods_empty(sub))
    return;

  // Only a record that ends in an alias needs a note: a value of the
  // consumed viewpoint fits a binding written as L->R.
  if(!arrow_mods_may_end_aliased(sub))
    return;

  // A check against a union, a type alias or each instantiation of a type
  // parameter checks the parts again. One note per error is enough.
  for(errormsg_t* f = *errorf; f != NULL; f = f->frame)
  {
    if(strstr(f->msg, alias_note_text) != NULL)
      return;
  }

  // The value aliased is the arrow with every step but the last.
  cap_eph_op_t ops[2];
  size_t count = arrow_mods_ops(sub, ops);
  ast_t* bare = ast_dup(sub);
  ast_remove(arrow_mods(bare));

  for(size_t i = 0; (i + 1) < count; i++)
    arrow_mods_append(bare, ops[i], sub);

  ast_error_frame(errorf, sub,
    "%s %s %s. Pony has no syntax for `!` directly on a viewpoint",
    ast_print_type(sub, opt->strtab), alias_note_text,
    ast_print_type(bare, opt->strtab));

  ast_t* consumed = consume_type(sub, TK_NONE, true, NULL, opt);

  if(consumed == NULL)
  {
    ast_free_unattached(bare);
    return;
  }

  if(is_subtype(consumed, super, NULL, opt))
  {
    ast_error_frame(errorf, sub,
      "consuming the value gives %s, which fits here",
      ast_print_type(consumed, opt->strtab));
  }

  // A written viewpoint over the same right side, if binding the value with
  // it gives a type that fits. A binding with a written type takes the value
  // it is bound to, not its alias.
  const token_id lefts[] = {TK_VAL, TK_BOX};

  for(size_t i = 0; i < sizeof(lefts) / sizeof(lefts[0]); i++)
  {
    ast_t* written = ast_from(sub, TK_ARROW);
    ast_append(written, ast_from(sub, lefts[i]));
    ast_append(written, ast_dup(ast_childidx(sub, 1)));
    bool holds = is_subtype(consumed, written, NULL, opt) &&
      is_subtype(written, super, NULL, opt);

    if(holds)
    {
      ast_error_frame(errorf, sub,
        "binding the value with the written type %s gives a type that fits "
        "here", ast_print_type(written, opt->strtab));
    }

    ast_free_unattached(written);

    if(holds)
      break;
  }

  if(consumed != sub)
    ast_free_unattached(consumed);

  ast_free_unattached(bare);
}

ast_t* viewpoint_arrow_target(ast_t* arrow)
{
  ast_t* target = ast_childidx(arrow, 1);

  while(ast_id(target) == TK_ARROW)
    target = ast_childidx(target, 1);

  if((ast_id(target) != TK_NOMINAL) && (ast_id(target) != TK_TYPEPARAMREF))
    return NULL;

  return target;
}

ast_t* viewpoint_arrow_join_target(ast_t* arrow, bool upper,
  viewpoint_cap_map_t* map, capentry_kind_t kind, ast_t* pos, bool* changed,
    pass_opt_t* opt)
{
  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;

  if(changed != NULL)
    *changed = false;

  if(!viewpoint_possible_caps(arrow, caps, ephs, &count, opt) || (count == 0))
    return NULL;

  ast_t* target = viewpoint_arrow_target(arrow);

  if(target == NULL)
    return NULL;

  token_id cap = TK_NONE;
  token_id eph = TK_NONE;

  for(int i = 0; i < count; i++)
  {
    token_id c = caps[i];
    token_id e = ephs[i];

    if((map != NULL) && map(&c, &e) && (changed != NULL))
      *changed = true;

    if(i == 0)
    {
      cap = c;
      eph = e;
    } else if(upper) {
      cap_lub(&cap, &eph, c, e);
    } else if(!cap_glb(&cap, &eph, c, e)) {
      return NULL;
    }
  }

  if(kind == CAPENTRY_UNISOLATED)
    return type_unisolated(target, cap, eph, pos);

  return convert_cap_and_ephemeral(target, cap, eph, kind, pos);
}

ast_t* viewpoint_arrow_lub_target(ast_t* arrow, capentry_kind_t kind,
  ast_t* pos, pass_opt_t* opt)
{
  return viewpoint_arrow_join_target(arrow, true, NULL, kind, pos, NULL, opt);
}

bool viewpoint_arrow_takes_whole_eph(ast_t* arrow, pass_opt_t* opt)
{
  pony_assert(ast_id(arrow) == TK_ARROW);
  return !arrow_mods_empty(arrow) || arrow_left_may_be_isolated(arrow, opt);
}

// Whether two lists of capabilities hold the same pairs.
static bool same_cap_pairs(const token_id* a_caps, const token_id* a_ephs,
  int a_count, const token_id* b_caps, const token_id* b_ephs, int b_count)
{
  if(a_count != b_count)
    return false;

  for(int i = 0; i < a_count; i++)
  {
    bool found = false;

    for(int j = 0; (j < b_count) && !found; j++)
      found = (a_caps[i] == b_caps[j]) && (a_ephs[i] == b_ephs[j]);

    if(!found)
      return false;
  }

  return true;
}

viewpoint_eph_t viewpoint_arrow_apply_eph(ast_t* arrow, cap_eph_op_t op,
  ast_t* pos, pass_opt_t* opt)
{
  if(!viewpoint_arrow_takes_whole_eph(arrow, opt))
    return VIEWPOINT_EPH_NOT_APPLICABLE;

  token_id before_caps[CAP_SPLIT_MAX];
  token_id before_ephs[CAP_SPLIT_MAX];
  int before_count = 0;
  bool before_listed = viewpoint_possible_caps(arrow, before_caps,
    before_ephs, &before_count, opt);
  ast_t* before = arrow_mods_empty(arrow) ? NULL : ast_dup(arrow_mods(arrow));

  arrow_mods_append(arrow, op, pos);

  token_id after_caps[CAP_SPLIT_MAX];
  token_id after_ephs[CAP_SPLIT_MAX];
  int after_count = 0;
  bool unchanged = before_listed &&
    viewpoint_possible_caps(arrow, after_caps, after_ephs, &after_count, opt) &&
    same_cap_pairs(before_caps, before_ephs, before_count, after_caps,
      after_ephs, after_count);

  // A step that changes no capability the arrow can have leaves its record
  // as it was, so equal types keep equal records.
  if(unchanged)
  {
    if(!arrow_mods_empty(arrow))
      ast_remove(arrow_mods(arrow));

    if(before != NULL)
    {
      ast_add_sibling(ast_childidx(arrow, 1), before);
      before = NULL;
    }
  } else if(!arrow_mods_empty(arrow) && arrow_mods_are_identity(arrow, opt)) {
    ast_remove(arrow_mods(arrow));
  }

  ast_free_unattached(before);
  return unchanged ? VIEWPOINT_EPH_IDENTITY : (arrow_mods_empty(arrow) ?
    VIEWPOINT_EPH_IDENTITY : VIEWPOINT_EPH_RECORDED);
}
