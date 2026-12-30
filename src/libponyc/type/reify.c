#include "reify.h"
#include "../pkg/program.h"
#include "../pass/expr.h"
#include "../pass/traits.h"
#include "isect.h"
#include "subtype.h"
#include "typealias.h"
#include "typeparam.h"
#include "type_assume.h"
#include "viewpoint.h"
#include "assemble.h"
#include "alias.h"
#include "../ast/token.h"
#include "../ast/astbuild.h"
#include "../pkg/package.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <string.h>
#include "cap.h"
#include "guard.h"

static ast_t* find_typearg(ast_t* ast, ast_t* typeparams, ast_t* typeargs)
{
  ast_t* ref_def = NULL;
  switch(ast_id(ast))
  {
    case TK_REFERENCE:
      ref_def = (ast_t*)ast_data(ast);
      if(ref_def == NULL)
        ref_def = ast_get(ast, ast_name(ast_child(ast)));
      if(ref_def == NULL)
        return NULL;

      // Resolve to the root of the ast_data chain for TK_TYPEPARAM nodes,
      // same as the TK_TYPEPARAMREF case below.
      if(ast_id(ref_def) == TK_TYPEPARAM)
        ref_def = typeparam_root(ref_def);

      break;

    case TK_TYPEPARAMREF:
      ref_def = (ast_t*)ast_data(ast);
      pony_assert(ref_def != NULL);
      ref_def = typeparam_root(ref_def);
      break;

    default:
      pony_assert(0);
  }

  // Iterate pairwise through the typeparams and typeargs,
  // until we find the one corresponding to this ref
  ast_t* typeparam = ast_child(typeparams);
  ast_t* typearg = ast_child(typeargs);

  while((typeparam != NULL) && (typearg != NULL))
  {
    ast_t* param_def = (ast_t*)ast_data(typeparam);
    pony_assert(param_def != NULL);
    param_def = typeparam_root(param_def);

    if(ref_def == param_def)
      return typearg;

    // Not the type variable we are looking for, move on to next
    typeparam = ast_sibling(typeparam);
    typearg = ast_sibling(typearg);
  }

  return NULL;
}

// Whether `ast` contains a TK_ARROW in a structural position outside
// TK_NOMINAL typeargs (the positions capability and modifier application
// descends into).
static bool type_has_deferred_arrow(ast_t* ast)
{
  if(ast == NULL)
    return false;

  if(ast_id(ast) == TK_ARROW)
    return true;

  if(!viewpoint_defers_arrow_container(ast))
    return false;

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    if(type_has_deferred_arrow(child))
      return true;
  }

  return false;
}

// Reduces the viewpoint `*astp`. `in_typeargs` is whether it is, or is going to
// be, in a list of type arguments.
static void reify_arrow(ast_t** astp, bool in_typeargs, pass_opt_t* opt)
{
  ast_t* ast = *astp;
  pony_assert(ast_id(ast) == TK_ARROW);

  if(!viewpoint_can_reduce_arrow_in(ast, in_typeargs))
    return;

  ast_t* right = ast_childidx(ast, 1);

  if(viewpoint_recorded_type(ast) == NULL)
    reify_reduce_arrow_lefts(right, opt);

  ast_t* r_type = viewpoint_reduce(ast, ast_child(ast), in_typeargs, opt);

  if(r_type != NULL)
    ast_replace(astp, r_type);
}

static bool is_alias_typeargs(ast_t* ast, bool* alias_resolved)
{
  if((ast_id(ast) != TK_TYPEARGS) || (ast_parent(ast) == NULL) ||
    (ast_id(ast_parent(ast)) != TK_TYPEALIASREF))
  {
    *alias_resolved = false;
    return false;
  }

  ast_t* alias_def = (ast_t*)ast_data(ast_parent(ast));
  *alias_resolved = (alias_def != NULL) && (ast_id(alias_def) == TK_TYPE) &&
    program_aliases_resolved(alias_def);
  return true;
}

static typealias_arrow_defer_t alias_typearg_defer_action(ast_t* typeargs,
  ast_t* arg, bool alias_resolved)
{
  if(!alias_resolved)
    return TYPEALIAS_ARROW_DEFER;

  bool ref_modified = false;
  alias_paths_t paths;

  if(!typealias_typearg_paths(typeargs, arg, &paths, &ref_modified))
    return TYPEALIAS_ARROW_PASS_THROUGH;

  return typealias_typearg_arrow_defer(paths, ref_modified);
}

static void reduce_deferred_arrows(ast_t** astp, bool in_typeargs,
  pass_opt_t* opt)
{
  ast_t* ast = *astp;

  if(ast_id(ast) == TK_ARROW)
  {
    if((viewpoint_recorded_type(ast) == NULL) &&
      !viewpoint_typeparams_have_caps(ast))
      return;

    ast_t* left = ast_child(ast);
    reduce_deferred_arrows(&left, in_typeargs, opt);
    reify_arrow(astp, in_typeargs, opt);
    return;
  }

  if(!viewpoint_defers_arrow_container(ast))
    return;

  bool alias_resolved = false;
  bool check_alias_args = is_alias_typeargs(ast, &alias_resolved);

  if(ast_id(ast) == TK_TYPEARGS)
    in_typeargs = true;

  ast_t* child = ast_child(ast);

  while(child != NULL)
  {
    bool was_arrow = (ast_id(child) == TK_ARROW);

    if(!check_alias_args ||
      (alias_typearg_defer_action(ast, child, alias_resolved) !=
        TYPEALIAS_ARROW_DEFER))
      reduce_deferred_arrows(&child, in_typeargs, opt);

    if(was_arrow)
      child = typeexpr_hoist_same_kind_child(child);

    child = ast_sibling(child);
  }
}

static void reify_reduce_all_arrows_impl(ast_t** astp, bool in_typeargs,
  bool defer_structural, pass_opt_t* opt)
{
  ast_t* ast = *astp;

  if(ast_id(ast) == TK_ARROW)
  {
    ast_t* left = ast_child(ast);

    if(viewpoint_recorded_type(ast) == NULL)
      reify_reduce_all_arrows_impl(&left, in_typeargs, false, opt);

    if(!defer_structural)
    {
      reify_arrow(astp, in_typeargs, opt);
      ast = *astp;
    }

    if(ast_id(ast) == TK_ARROW)
    {
      ast_t* new_right = ast_childidx(ast, 1);
      reify_reduce_all_arrows_impl(&new_right, in_typeargs, true, opt);
      return;
    }
  }

  bool child_in_typeargs = false;

  if(ast_id(ast) == TK_TYPEARGS)
    child_in_typeargs = true;
  else if((ast_id(ast) == TK_UNIONTYPE) || (ast_id(ast) == TK_ISECTTYPE) ||
    (ast_id(ast) == TK_TUPLETYPE))
    child_in_typeargs = in_typeargs;

  bool child_defer = defer_structural && viewpoint_defers_arrow_container(ast);
  bool alias_resolved = false;
  bool check_alias_args = is_alias_typeargs(ast, &alias_resolved);

  ast_t* child = ast_child(ast);

  while(child != NULL)
  {
    bool arg_defer = child_defer;

    if(check_alias_args)
    {
      typealias_arrow_defer_t defer = alias_typearg_defer_action(ast, child,
        alias_resolved);

      if(defer == TYPEALIAS_ARROW_DEFER)
        arg_defer = true;
      else if(defer == TYPEALIAS_ARROW_RESET)
        arg_defer = false;
    }

    bool was_arrow = (ast_id(child) == TK_ARROW);
    reify_reduce_all_arrows_impl(&child, child_in_typeargs, arg_defer, opt);

    if(was_arrow)
      child = typeexpr_hoist_same_kind_child(child);

    child = ast_sibling(child);
  }
}

void reify_reduce_all_arrows(ast_t** astp, bool in_typeargs, pass_opt_t* opt)
{
  reify_reduce_all_arrows_impl(astp, in_typeargs, false, opt);
}

bool reify_has_any_arrow(ast_t* type)
{
  if(type == NULL)
    return false;

  if(ast_id(type) == TK_ARROW)
    return true;

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    if(reify_has_any_arrow(child))
      return true;
  }

  return false;
}

bool reify_needs_arrow_left_reduction(ast_t* type)
{
  if(type == NULL)
    return false;

  switch(ast_id(type))
  {
    case TK_ARROW:
    {
      AST_GET_CHILDREN(type, left, right);

      if((viewpoint_recorded_type(type) == NULL) && reify_has_any_arrow(left))
        return true;

      return reify_needs_arrow_left_reduction(right);
    }

    case TK_TYPEALIASREF:
      for(ast_t* arg = ast_child(ast_childidx(type, 1)); arg != NULL;
        arg = ast_sibling(arg))
      {
        if(reify_needs_arrow_left_reduction(arg))
          return true;
      }
      return false;

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(reify_needs_arrow_left_reduction(child))
          return true;
      }
      return false;

    default:
      return false;
  }
}

void reify_reduce_arrow_lefts(ast_t* type, pass_opt_t* opt)
{
  if(type == NULL)
    return;

  switch(ast_id(type))
  {
    case TK_ARROW:
    {
      AST_GET_CHILDREN(type, left, right);

      if((viewpoint_recorded_type(type) == NULL) && reify_has_any_arrow(left))
        reify_reduce_all_arrows(&left, false, opt);

      reify_reduce_arrow_lefts(right, opt);
      return;
    }

    case TK_TYPEALIASREF:
      for(ast_t* arg = ast_child(ast_childidx(type, 1)); arg != NULL;
        arg = ast_sibling(arg))
        reify_reduce_arrow_lefts(arg, opt);
      return;

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
        reify_reduce_arrow_lefts(child, opt);
      return;

    default:
      return;
  }
}

enum { PENDING_CAPSET_WORK_LIMIT = 4096 };

static bool type_has_cap_reachable_arrow(ast_t* type)
{
  if(type == NULL)
    return false;

  switch(ast_id(type))
  {
    case TK_ARROW:
      return true;

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(type_has_cap_reachable_arrow(child))
          return true;
      }
      return false;

    case TK_TYPEALIASREF:
    {
      ast_t* def = (ast_t*)ast_data(type);

      if((def != NULL) && typealias_body_has_cap_reachable_arrow(def))
        return true;

      if((def == NULL) || (ast_id(def) != TK_TYPE))
        return false;

      const int blocking = ALIAS_PATH_NOMINAL | ALIAS_PATH_ARROW_LEFT;
      size_t idx = 0;

      for(ast_t* arg = ast_child(ast_childidx(type, 1)); arg != NULL;
        arg = ast_sibling(arg), idx++)
      {
        if((alias_paths_without(typealias_param_paths(def, idx),
            blocking) != 0) && type_has_cap_reachable_arrow(arg))
          return true;
      }

      return false;
    }

    default:
      return false;
  }
}

typedef struct pending_capset_entry_t
{
  ast_t* tree;
  size_t nodes;
  struct pending_capset_entry_t* next;
} pending_capset_entry_t;

typedef struct pending_capset_ctx_t
{
  token_id cap;
  token_id eph;
  ast_t* ref;
  bool strip_arrows;
  pass_opt_t* opt;
  size_t steps;
  alias_memo_t* memo;
  pending_capset_entry_t* entries;
  astlist_t* active;
} pending_capset_ctx_t;

static bool pending_capset_is_active(astlist_t* active, ast_t* type)
{
  for(astlist_t* p = active; p != NULL; p = astlist_next(p))
  {
    if(type_same_tree(astlist_data(p), type))
      return true;
  }

  return false;
}

static void append_pending_capset_member(ast_t* container, ast_t** last,
  ast_t* child, token_id kind, alias_memo_t** seen)
{
  if(ast_id(child) == kind)
  {
    ast_t* sub = ast_pop(child);

    while(sub != NULL)
    {
      append_pending_capset_member(container, last, sub, kind, seen);
      sub = ast_pop(child);
    }

    ast_free_unattached(child);
    return;
  }

  const void* existing = NULL;
  uintptr_t count = 0;

  if((*seen != NULL) && alias_memo_get(*seen, child, &existing))
    count = (uintptr_t)existing;

  // Unions deduplicate identical members; intersections keep up to two copies
  // so is_isect_compatible still checks self-compatibility (e.g., iso & iso).
  uintptr_t max_copies = (kind == TK_ISECTTYPE) ? 2 : 1;

  if(count >= max_copies)
  {
    ast_free_unattached(child);
    return;
  }

  alias_memo_add(seen, child, (const void*)(count + 1));
  ast_list_append(container, last, child);
}

static ast_t* apply_pending_capset_to_type_rec(ast_t* type,
  pending_capset_ctx_t* ctx, bool* hit_cycle)
{
  ctx->steps++;

  switch(ast_id(type))
  {
    case TK_NOMINAL:
    {
      ast_t* r = ast_dup(type);

      if(is_bare_nominal(r) && cap_compatible_with_bare(ctx->cap))
      {
        type_convert(r, CAPENTRY_ALIAS, TK_VAL, TK_VAL, TK_NONE, TK_NONE,
          ctx->ref);
        type_set_eph(r, TK_NONE);
      } else {
        type_convert(r, CAPENTRY_ALIAS, ctx->cap, ctx->cap, TK_NONE, TK_NONE,
          ctx->ref);

        if(!is_bare_nominal(r))
          type_set_eph(r, ctx->eph);
      }

      return r;
    }

    case TK_TYPEPARAMREF:
    {
      ast_t* r = ast_dup(type);
      type_set_pending_capset(r, ctx->cap, ctx->eph);
      return r;
    }

    case TK_TYPEALIASREF:
    {
      const void* cached = NULL;

      if((ctx->memo != NULL) && alias_memo_get(ctx->memo, type, &cached))
      {
        const pending_capset_entry_t* entry =
          (const pending_capset_entry_t*)cached;

        if(ctx->steps + entry->nodes <= PENDING_CAPSET_WORK_LIMIT)
        {
          ctx->steps += entry->nodes;
          return ast_dup(entry->tree);
        }

        ctx->steps = PENDING_CAPSET_WORK_LIMIT + 1;
      }

      if(pending_capset_is_active(ctx->active, type))
      {
        *hit_cycle = true;
      } else if((ctx->steps <= PENDING_CAPSET_WORK_LIMIT) &&
        type_has_cap_reachable_arrow(type)) {
        ast_t* unfolded = typealias_unfold_nested(type);

        if(unfolded != NULL)
        {
          viewpoint_reduce_deferred_arrows(&unfolded, false, ctx->opt);
          ctx->active = astlist_push(ctx->active, type);
          bool sub_cycle = false;
          ast_t* r = apply_pending_capset_to_type_rec(unfolded, ctx,
            &sub_cycle);
          ast_t* popped = NULL;
          ctx->active = astlist_pop(ctx->active, &popped);
          ast_free_unattached(unfolded);

          if(sub_cycle)
            *hit_cycle = true;
          else if(ctx->steps <= PENDING_CAPSET_WORK_LIMIT)
          {
            size_t nodes = ast_nodecount_bounded(r, PENDING_CAPSET_WORK_LIMIT);

            if(nodes <= PENDING_CAPSET_WORK_LIMIT)
            {
              pending_capset_entry_t* entry =
                POOL_ALLOC(pending_capset_entry_t);
              entry->tree = ast_dup(r);
              entry->nodes = nodes;
              entry->next = ctx->entries;
              ctx->entries = entry;
              alias_memo_add(&ctx->memo, type, entry);
            }
          }

          return r;
        }
      }

      ast_t* r = ast_dup(type);

      if(is_bare(r, ctx->opt) && cap_compatible_with_bare(ctx->cap))
      {
        type_replace_cap_eph(r, TK_VAL, TK_NONE);
      } else {
        type_replace_cap_eph(r, ctx->cap, ctx->eph);
      }

      return r;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      token_id kind = ast_id(type);
      ast_t* r = ast_from(type, kind);
      ast_t* last = NULL;
      alias_memo_t* seen = NULL;

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        append_pending_capset_member(r, &last,
          apply_pending_capset_to_type_rec(child, ctx, hit_cycle), kind, &seen);
      }

      alias_memo_free(seen);

      if(ast_childcount(r) == 1)
      {
        ast_t* only = ast_pop(r);
        ast_free_unattached(r);
        return only;
      }

      return r;
    }

    case TK_TUPLETYPE:
    {
      ast_t* r = ast_from(type, TK_TUPLETYPE);
      ast_t* last = NULL;

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        ast_list_append(r, &last,
          apply_pending_capset_to_type_rec(child, ctx, hit_cycle));
      }

      return r;
    }

    case TK_ARROW:
    {
      AST_GET_CHILDREN(type, left, right);
      ast_t* r_right = apply_pending_capset_to_type_rec(right, ctx, hit_cycle);

      // As in apply_cap_to_type (typealias.c), the set replaces the changes
      // that the arrow records, and leaves a written viewpoint unless
      // strip_arrows is set (for constraint upper bounds).
      if(ctx->strip_arrows || (viewpoint_recorded_type(type) != NULL))
        return r_right;

      if(arrow_mods_empty(type))
        return ast_from_arrow(type, left, r_right);

      ast_t* dup = ast_dup(type);
      ast_t* dup_right = ast_childidx(dup, 1);
      ast_replace(&dup_right, r_right);
      return dup;
    }

    default:
      return ast_dup(type);
  }
}

ast_t* apply_pending_capset_to_type(ast_t* type, token_id cap,
  token_id eph, ast_t* ref, bool strip_arrows, pass_opt_t* opt)
{
  pony_assert(is_cap_set(cap));
  unfold_scope_begin();
  pending_capset_ctx_t ctx = {
    cap, eph, ref, strip_arrows, opt, 0, NULL, NULL, NULL
  };
  bool hit_cycle = false;
  ast_t* r = apply_pending_capset_to_type_rec(type, &ctx, &hit_cycle);
  unfold_scope_end();
  alias_memo_free(ctx.memo);

  while(ctx.entries != NULL)
  {
    pending_capset_entry_t* next = ctx.entries->next;
    ast_free_unattached(ctx.entries->tree);
    POOL_FREE(pending_capset_entry_t, ctx.entries);
    ctx.entries = next;
  }

  pony_assert(ctx.active == NULL);
  return r;
}

static bool is_non_tracking_eph_leaf(ast_t* type)
{
  if(type == NULL)
    return false;

  token_id id = ast_id(type);

  if(((id != TK_NOMINAL) && (id != TK_TYPEPARAMREF)) ||
    (type_eph(type) != TK_EPHEMERAL))
    return false;

  return type_is_non_tracking_eph_leaf(type);
}

static void strip_non_tracking_eph(ast_t* type)
{
  if(type == NULL)
    return;

  if(is_non_tracking_eph_leaf(type))
  {
    type_set_eph(type, TK_NONE);
    return;
  }

  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
        strip_non_tracking_eph(child);
      break;

    case TK_ARROW:
      strip_non_tracking_eph(ast_childidx(type, 1));
      break;

    default: {}
  }
}

static void scan_reified_typearg_needs(ast_t* type, bool* need_canon,
  bool* need_strip)
{
  if((type == NULL) || (*need_canon && *need_strip))
    return;

  switch(ast_id(type))
  {
    case TK_TYPEPARAMREF:
      if(!*need_canon && typeparam_can_canonicalize_explicit_cap(type))
        *need_canon = true;

      if(!*need_strip && is_non_tracking_eph_leaf(type))
        *need_strip = true;
      break;

    case TK_NOMINAL:
      if(!*need_strip && is_non_tracking_eph_leaf(type))
        *need_strip = true;
      break;

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* child = ast_child(type);
        (child != NULL) && !(*need_canon && *need_strip);
        child = ast_sibling(child))
        scan_reified_typearg_needs(child, need_canon, need_strip);
      break;

    case TK_ARROW:
      scan_reified_typearg_needs(ast_childidx(type, 1), need_canon, need_strip);
      break;

    default: {}
  }
}

ast_t* reify_typeparamref_typearg(ast_t* ref, ast_t* typearg, pass_opt_t* opt)
{
  ast_t* orig_typearg = typearg;
  ast_t* pending_base = NULL;
  ast_t* result = NULL;

  if(type_starts_with_pending_capset(ref))
  {
    token_id cap;
    token_id eph;

    if(cap_typeparam_pending_start(ref, &cap, &eph))
    {
      pending_base = apply_pending_capset_to_type(typearg, cap, eph, ref,
        false, opt);

      if(cap_series_empty(ref))
      {
        result = pending_base;
        pending_base = NULL;
      } else if(pending_base != NULL) {
        typearg = pending_base;
      }
    }
  }

  if(result != NULL)
  {
    // Empty pending alias capset: already complete.
  } else if(cap_series_eph_only(ref)) {
    result = apply_eph_changes(typearg, ref, opt);
  } else {
    // Replay the reference's recorded capability changes on the type argument.
    // A type argument that is itself a type parameter reference gets the
    // changes after its own.
    ast_t* converted = NULL;

    if(!cap_series_empty(ref))
    {
      converted = typeparam_apply_series(typearg, ref, opt);
      typearg = converted;
    }

    // Keep in sync with cap_param_replay_split in src/libponyc/type/cap.c:
    // when a non-empty series does not own ephemerality, apply type_eph(ref)
    // after typeparam_apply_series; otherwise inherited-signature comparison
    // disagrees with concrete reification.
    if(cap_series_owns_eph(ref))
    {
      result = typearg;
    } else {
      ast_t* modified = apply_modifier(typearg, type_eph(ref), opt);

      if((converted != NULL) && (modified != converted))
        ast_free_unattached(converted);

      result = modified;
    }
  }

  if((pending_base != NULL) && (result != pending_base))
    ast_free_unattached(pending_base);

  if(result != NULL)
  {
    bool need_canon = false;
    bool need_strip = false;
    scan_reified_typearg_needs(result, &need_canon, &need_strip);

    if((need_canon || need_strip) && (result == orig_typearg))
      result = ast_dup(result);

    if(need_strip)
      strip_non_tracking_eph(result);

    if(need_canon)
      typeparam_canonicalize_leaves(result, ref);
  }

  return result;
}

// Whether `type` is a type argument of an alias or a lambda type.
static bool is_alias_typearg(ast_t* type)
{
  ast_t* parent = ast_parent(type);

  if((parent == NULL) || (ast_id(parent) != TK_TYPEARGS))
    return false;

  ast_t* ref = ast_parent(parent);
  return (ref != NULL) && ((ast_id(ref) == TK_TYPEALIASREF) ||
    ((ast_id(ref) == TK_NOMINAL) && is_lambda_type_def((ast_t*)ast_data(ref))));
}

// Whether `type` is the constraint of a type parameter, or a member of an `&`
// in it.
static bool is_constraint_member(ast_t* type)
{
  ast_t* parent = ast_parent(type);

  while((parent != NULL) && (ast_id(parent) == TK_ISECTTYPE))
  {
    type = parent;
    parent = ast_parent(type);
  }

  return (parent != NULL) && (ast_id(parent) == TK_TYPEPARAM) &&
    (ast_childidx(parent, 1) == type);
}

bool keeps_not_constructable(ast_t* type)
{
  return is_alias_typearg(type) || is_constraint_member(type);
}

// Whether the type that takes the place of `ref`, with the type argument
// `typearg`, gets AST_FLAG_NOT_CONSTRUCTABLE.
static bool gets_not_constructable(ast_t* ref, ast_t* typearg)
{
  ast_t* def = (ast_t*)ast_data(ref);

  // This is part of the expansion of an alias, so the type argument was written
  // for the alias. With the flag, `ref` took the place of a union.
  if(is_alias_typeparam(def))
    return (ast_checkflag(ref, AST_FLAG_NOT_CONSTRUCTABLE) ||
      ast_checkflag(typearg, AST_FLAG_NOT_CONSTRUCTABLE)) &&
      keeps_not_constructable(ref);

  // With the flag, `ref` itself took the place of another type parameter or of
  // a union.
  return is_alias_typearg(ref) &&
    (ast_checkflag(ref, AST_FLAG_NOT_CONSTRUCTABLE) || !is_constructable(def));
}

// Whether `type` has a type alias or intersection outside nominal type
// arguments. Deferring reduction of such arrows during default-argument
// reification keeps them intact until PASS_FLATTEN or expr_nominal checks
// viewed alias intersections, matching top-level PASS_NAME_RESOLUTION before
// PASS_TYPEALIAS_RECURSION.
static bool arrow_has_alias_or_isect(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_TYPEALIASREF:
    case TK_ISECTTYPE:
      return true;

    case TK_UNIONTYPE:
    case TK_TUPLETYPE:
    case TK_ARROW:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(arrow_has_alias_or_isect(child))
          return true;
      }

      return false;

    default:
      return false;
  }
}

typedef enum
{
  REIFY_ARROWS_REDUCE,
  REIFY_ARROWS_DEFER_STRUCTURAL,
  REIFY_ARROWS_DEFER_ALL
} reify_arrow_mode_t;

static void reify_typeparamref(pass_opt_t* opt, ast_t** astp, ast_t* typeparams,
  ast_t* typeargs, reify_arrow_mode_t arrow_mode, bool defer_alias_arrows,
  typealias_precheck_t** prechecks, bool in_typeargs)
{
  ast_t* ast = *astp;
  pony_assert(ast_id(ast) == TK_TYPEPARAMREF);

  ast_t* typearg = find_typearg(ast, typeparams, typeargs);
  if (typearg == NULL)
    return;

  ast_t* orig_typearg = typearg;
  bool needs_reduce = !cap_series_empty(ast) || (type_eph(ast) != TK_NONE) ||
    type_starts_with_pending_capset(ast);
  bool arg_in_typeargs = in_typeargs || viewpoint_in_typeargs(ast);
  ast_t* reduced = NULL;

  if((arrow_mode == REIFY_ARROWS_REDUCE) && !defer_alias_arrows &&
    reify_has_any_arrow(typearg))
  {
    reduced = ast_dup(typearg);
    reify_reduce_all_arrows(&reduced, arg_in_typeargs, opt);
    typearg = reduced;
  } else if(needs_reduce && type_has_deferred_arrow(typearg)) {
    reduced = ast_dup(typearg);
    reduce_deferred_arrows(&reduced, arg_in_typeargs, opt);
    typearg = reduced;
  }

  bool not_constructable = gets_not_constructable(ast, typearg);
  ast_t* r_type = reify_typeparamref_typearg(ast, typearg, opt);

  if(needs_reduce && (prechecks != NULL) &&
    ((reduced != NULL) || (r_type != orig_typearg)) &&
    isect_has_alias_isect_or_arrow(orig_typearg))
    typealias_record_isect_precheck(prechecks, orig_typearg,
      isect_precheck_amp_kind(ast));

  ast_replace(astp, r_type);

  if(not_constructable)
    ast_setflag(*astp, AST_FLAG_NOT_CONSTRUCTABLE);
  else
    ast_clearflag(*astp, AST_FLAG_NOT_CONSTRUCTABLE);

  if((reduced != NULL) && (reduced != r_type))
    ast_free_unattached(reduced);
}

static void reify_reference(ast_t** astp, ast_t* typeparams, ast_t* typeargs)
{
  ast_t* ast = *astp;
  pony_assert(ast_id(ast) == TK_REFERENCE);

  ast_t* typearg = find_typearg(ast, typeparams, typeargs);
  if (typearg == NULL)
    return;

  ast_setid(ast, TK_TYPEREF);
  ast_add(ast, ast_from(ast, TK_NONE));    // 1st child: module reference
  ast_append(ast, ast_from(ast, TK_NONE)); // 3rd child: type args
  ast_settype(ast, typearg);
}


const char* find_dangling_default_ref(ast_t* ast, ast_t* typeparams,
  size_t pos)
{
  if(ast == NULL)
    return NULL;

  if(ast_id(ast) == TK_TYPEPARAMREF)
  {
    ast_t* ref_def = typeparam_root((ast_t*)ast_data(ast));
    ast_t* tp = ast_child(typeparams);
    size_t j = 0;

    while(tp != NULL)
    {
      if(j >= pos)
      {
        ast_t* tp_root = typeparam_root(tp);
        if(ref_def == tp_root)
          return ast_name(ast_child(tp));
      }
      tp = ast_sibling(tp);
      j++;
    }
  }

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    const char* name = find_dangling_default_ref(child, typeparams, pos);
    if(name != NULL)
      return name;
  }

  return NULL;
}

// Whether `reified`, the default of `typeparam` with these type arguments, gets
// AST_FLAG_NOT_CONSTRUCTABLE. It isn't in the type arguments of the alias yet,
// so nothing else can see that it will be one.
static bool default_is_not_constructable(ast_t* typeparam, ast_t* reified,
  ast_t* typeparams, ast_t* typeargs)
{
  if(!is_alias_typeparam(typeparam))
    return false;

  ast_t* defarg = ast_childidx(typeparam, 2);

  if((ast_id(defarg) == TK_UNIONTYPE) ||
    ast_checkflag(defarg, AST_FLAG_WRITTEN_AS_UNION))
    return ast_id(reified) != TK_UNIONTYPE;

  if(ast_id(defarg) != TK_TYPEPARAMREF)
    return false;

  ast_t* typearg = find_typearg(defarg, typeparams, typeargs);
  return (typearg != NULL) &&
    ast_checkflag(typearg, AST_FLAG_NOT_CONSTRUCTABLE);
}

static ast_t* reify_impl(ast_t* ast, ast_t* typeparams, ast_t* typeargs,
  reify_arrow_mode_t arrow_mode, bool defer_alias_arrows,
  typealias_precheck_t** prechecks, bool in_typeargs, bool canonicalize_unused,
  bool root_in_constraint, pass_opt_t* opt, bool duplicate);

// Reifies `defarg`, a reference to an alias that is the default of an alias's
// type parameter. AST_FLAG_NOT_CONSTRUCTABLE only stays on a type in a place
// where it counts, so this does it in the type arguments of an alias.
static ast_t* reify_alias_default(ast_t* defarg, ast_t* typeparams,
  ast_t* typeargs, bool defer_alias_arrows, pass_opt_t* opt)
{
  ast_t* ref = ast_from(defarg, TK_TYPEALIASREF);
  ast_t* args = ast_from(defarg, TK_TYPEARGS);
  ast_add(ref, args);
  ast_add(args, defarg);
  reify_impl(args, typeparams, typeargs, REIFY_ARROWS_REDUCE,
    defer_alias_arrows, NULL, true, false, false, opt, false);
  ast_t* reified = ast_pop(args);
  ast_free(ref);
  return reified;
}

static ast_t* reify_default_impl(ast_t* typeparam, ast_t* typeparams,
  ast_t* typeargs_so_far, bool defer_alias_arrows, pass_opt_t* opt)
{
  ast_t* defarg = ast_childidx(typeparam, 2);

  if(ast_id(defarg) == TK_NONE)
    return NULL;

  if(is_alias_typeparam(typeparam) && (ast_id(defarg) == TK_TYPEALIASREF))
    return reify_alias_default(defarg, typeparams, typeargs_so_far,
      defer_alias_arrows, opt);

  ast_t* reified = reify_impl(defarg, typeparams, typeargs_so_far,
    REIFY_ARROWS_REDUCE, defer_alias_arrows, NULL, true, false, false, opt,
    true);

  if(default_is_not_constructable(typeparam, reified, typeparams,
    typeargs_so_far))
    ast_setflag(reified, AST_FLAG_NOT_CONSTRUCTABLE);

  return reified;
}

// Reify a type parameter's default against the type arguments decided so far.
// Sibling references in the default must already be TK_TYPEPARAMREF nodes
// (via resolve_default_typeargs) so that reify() can substitute them.
ast_t* reify_default(ast_t* typeparam, ast_t* typeparams,
  ast_t* typeargs_so_far, pass_opt_t* opt)
{
  return reify_default_impl(typeparam, typeparams, typeargs_so_far, false, opt);
}

bool defaults_supply_all_typeargs(ast_t* typeparams, pass_opt_t* opt)
{
  ast_t* typeargs = ast_from(typeparams, TK_NONE);
  bool ok = reify_defaults(typeparams, typeargs, false, opt);
  ast_free_unattached(typeargs);
  return ok;
}

static bool reify_defaults_impl(ast_t* typeparams, ast_t* typeargs,
  bool errors, bool defer_alias_arrows, pass_opt_t* opt)
{
  pony_assert(
    (ast_id(typeparams) == TK_TYPEPARAMS) ||
    (ast_id(typeparams) == TK_NONE)
    );
  pony_assert(
    (ast_id(typeargs) == TK_TYPEARGS) ||
    (ast_id(typeargs) == TK_NONE)
    );

  size_t param_count = ast_childcount(typeparams);
  size_t arg_count = ast_childcount(typeargs);

  if(param_count == arg_count)
    return true;

  if(param_count < arg_count)
  {
    if(errors)
    {
      ast_error(opt->check.errors, typeargs, "too many type arguments");
      ast_error_continue(opt->check.errors, typeparams, "definition is here");
    }

    return false;
  }

  // Pick up default type arguments if they exist.
  ast_setid(typeargs, TK_TYPEARGS);
  ast_t* typeparam = ast_childidx(typeparams, arg_count);

  while(typeparam != NULL)
  {
    ast_t* defarg = ast_childidx(typeparam, 2);

    const char* dangling = find_dangling_default_ref(defarg, typeparams,
      arg_count);

    if(dangling != NULL)
    {
      if(errors)
      {
        ast_error(opt->check.errors, typeargs, "not enough type arguments");
        ast_error_continue(opt->check.errors, defarg,
          "default refers to type parameter %s", dangling);
      }

      return false;
    }

    ast_t* reified = reify_default_impl(typeparam, typeparams, typeargs,
      defer_alias_arrows, opt);

    if(reified == NULL)
      break;

    ast_append(typeargs, reified);
    typeparam = ast_sibling(typeparam);
    arg_count++;
  }

  if(typeparam != NULL)
  {
    if(errors)
    {
      ast_error(opt->check.errors, typeargs, "not enough type arguments");
      ast_error_continue(opt->check.errors, typeparams, "definition is here");
    }

    return false;
  }

  return true;
}

bool reify_defaults(ast_t* typeparams, ast_t* typeargs, bool errors,
  pass_opt_t* opt)
{
  return reify_defaults_impl(typeparams, typeargs, errors, false, opt);
}

bool reify_defaults_defer_arrows(ast_t* typeparams, ast_t* typeargs,
  bool errors, pass_opt_t* opt)
{
  return reify_defaults_impl(typeparams, typeargs, errors, true, opt);
}

static bool written_same_type(ast_t* a, ast_t* b, void* env)
{
  (void)env;
  return type_written_same(a, b);
}

// Whether two nominal types that the names pass hasn't resolved yet are written
// with the same name in the same file.
static bool unresolved_same(ast_t* a, ast_t* b)
{
  return !type_unresolved_apart(a, b) &&
    type_written_same(ast_child(a), ast_child(b)) &&
    type_written_same(ast_childidx(a, 1), ast_childidx(b, 1));
}

bool type_written_same(ast_t* a, ast_t* b)
{
  if((ast_id(a) != ast_id(b)) ||
    (ast_checkflag(a, AST_FLAG_NOT_CONSTRUCTABLE) !=
    ast_checkflag(b, AST_FLAG_NOT_CONSTRUCTABLE)))
    return false;

  switch(ast_id(a))
  {
    case TK_ID:
      return ast_name(a) == ast_name(b);

    case TK_NOMINAL:
    {
      // The same definition with the same arguments and capability, however
      // its module was named where it was written. An ephemeral val, box or
      // tag is the same type as the plain one.
      if((ast_data(a) != ast_data(b)) ||
        ((ast_data(a) == NULL) && !unresolved_same(a, b)) ||
        !type_written_same(ast_childidx(a, 2), ast_childidx(b, 2)) ||
        (type_cap(a) != type_cap(b)))
        return false;

      switch(type_cap(a))
      {
        case TK_VAL:
        case TK_BOX:
        case TK_TAG:
          return true;

        default:
          return type_eph(a) == type_eph(b);
      }
    }

    case TK_TYPEPARAMREF:
    case TK_TYPEALIASREF:
      // The name alone does not identify the definition: two type
      // parameters, or two aliases from different modules, can share a
      // name.
      if(ast_data(a) != ast_data(b))
        return false;
      break;

    case TK_ARROW:
      if(!viewpoint_arrow_same_marks(a, b, written_same_type, NULL))
        return false;
      break;

    case TK_CAPENTRY:
      // A type parameter's recorded changes are part of the type: two
      // references to it with different changes are different types.
      return cap_entry_same(a, b);

    default: {}
  }

  ast_t* ca = ast_child(a);
  ast_t* cb = ast_child(b);

  while((ca != NULL) && (cb != NULL))
  {
    if(!type_written_same(ca, cb))
      return false;

    ca = ast_sibling(ca);
    cb = ast_sibling(cb);
  }

  return (ca == NULL) && (cb == NULL);
}

// A member's unfold, or NULL if the member is not an alias reference. A
// reference whose unfold is being produced, as `T` is while `type T is G[T]`
// unfolds through `G`'s body, is compared as written, the same way
// type_written_same compares an alias reference nested inside a member. The
// answer is the same as with the unfold: that unfold contains the union being
// built, so it can't be the same type as one of the union's members.
static ast_t* unfold_member(ast_t* member)
{
  if((ast_id(member) != TK_TYPEALIASREF) || typealias_unfolding(member))
    return NULL;

  return typealias_unfold_nested(member);
}

// A member of a union or intersection that is compared with the others.
typedef struct member_t
{
  ast_t* type;
  // The type to compare: what unfold_member returns, or `type` if it returns
  // NULL. This field is NULL until the first comparison.
  ast_t* compared;
  // The member as a flat type: the unfold of an alias, or else `compared` made
  // flat. This field is NULL until a comparison needs it.
  ast_t* flat;
  // Whether is_substituted holds for the member.
  bool subst;
} member_t;

static ast_t* compared_type(member_t* m)
{
  if(m->compared == NULL)
  {
    ast_t* unfolded = unfold_member(m->type);
    m->compared = (unfolded != NULL) ? unfolded : m->type;
  }

  return m->compared;
}

static bool is_alias(member_t* m)
{
  return ast_id(m->type) == TK_TYPEALIASREF;
}

// The unfold of an alias is flat only if aliases repeat often. With `nested`,
// the result is flat for every alias. One member_t always gets the same
// `nested`.
static ast_t* flat_type(member_t* m, bool nested)
{
  if(m->flat == NULL)
  {
    ast_t* flat = (is_alias(m) && !nested) ? typealias_unfold(m->type) :
      typealias_flatten(compared_type(m));
    m->flat = (flat != NULL) ? flat : compared_type(m);
  }

  return m->flat;
}

static void free_compared(member_t* m)
{
  if((m->flat != NULL) && (m->flat != m->compared))
    ast_free_unattached(m->flat);

  if(m->compared != m->type)
    ast_free_unattached(m->compared);
}

static bool same_member(member_t* a, member_t* b, bool nested,
  alias_memo_t** same);

// Whether two elements of tuples, or two members of unions or intersections in
// them, are the same type. `same` has the pairs of aliases that the comparison
// has come to. If one of those pairs differs, the whole comparison ends with
// false, so a pair that repeats doesn't need another look.
static bool same_element(ast_t* a, ast_t* b, alias_memo_t** same)
{
  if(type_written_same(a, b))
    return true;

  bool a_alias = ast_id(a) == TK_TYPEALIASREF;
  bool b_alias = ast_id(b) == TK_TYPEALIASREF;

  // Until PASS_TYPEALIAS_RECURSION has accepted the aliases, one can refer to
  // itself through a tuple without end.
  if((a_alias && !program_aliases_checked((ast_t*)ast_data(a))) ||
    (b_alias && !program_aliases_checked((ast_t*)ast_data(b))))
    return false;

  if(a_alias && b_alias)
  {
    ast_t* pair = ast_from(a, TK_TUPLETYPE);
    ast_append(pair, a);
    ast_append(pair, b);
    const void* ignored;
    bool found = alias_memo_get(*same, pair, &ignored);

    if(!found)
      alias_memo_add(same, pair, NULL);

    ast_free_unattached(pair);

    if(found)
      return true;
  }

  member_t ma = {a, NULL, NULL, false};
  member_t mb = {b, NULL, NULL, false};
  bool ok = same_member(&ma, &mb, true, same);
  free_compared(&ma);
  free_compared(&mb);
  return ok;
}

static bool same_elements(ast_t* a, ast_t* b, alias_memo_t** same)
{
  ast_t* ca = ast_child(a);
  ast_t* cb = ast_child(b);

  while((ca != NULL) && (cb != NULL))
  {
    if(!same_element(ca, cb, same))
      return false;

    ca = ast_sibling(ca);
    cb = ast_sibling(cb);
  }

  return (ca == NULL) && (cb == NULL);
}

// Whether two members of a union or intersection are the same type, looking
// through type alias references, including those in tuples. The same member
// of a type parameter's constraint reaches reify either with the reference
// still in it or with it unfolded, depending on the path, so a comparison
// that stopped at the reference would keep a member on one path and drop it
// on the other. The unfold of an alias can be flat, so if one member is such
// an alias and the other isn't an alias, compare flat types too. `nested` is
// whether this is for same_element. Then unions and intersections are always
// compared as flat types.
static bool same_member(member_t* a, member_t* b, bool nested,
  alias_memo_t** same)
{
  ast_t* ca = compared_type(a);
  ast_t* cb = compared_type(b);

  if(type_written_same(ca, cb))
    return true;

  if(ast_id(ca) != ast_id(cb))
    return false;

  if(ast_id(ca) == TK_TUPLETYPE)
    return same_elements(ca, cb, same);

  if((ast_id(ca) != TK_UNIONTYPE) && (ast_id(ca) != TK_ISECTTYPE))
    return false;

  if(nested)
    return same_elements(flat_type(a, true), flat_type(b, true), same);

  return (is_alias(a) != is_alias(b)) &&
    typealias_unfolds_flat(is_alias(a) ? a->type : b->type) &&
    type_written_same(flat_type(a, false), flat_type(b, false));
}

static bool same_members(member_t* a, member_t* b)
{
  alias_memo_t* same = NULL;
  bool ok = same_member(a, b, false, &same);
  alias_memo_free(same);
  return ok;
}

// Whether this reification replaced a member of a union or intersection: a
// type parameter by its type argument, a non-deferred viewpoint by its
// reduction, or a renaming alias by the type it renames.
static bool is_substituted(ast_t* member, ast_t** before, size_t index,
  size_t count)
{
  return (index < count) && (before[index] != NULL) &&
    (before[index] != member);
}

// Append `m` to `to` unless a member already there is the same type and one
// of the two is a substituted type argument. `kept` has the members of `to`.
static void append_member(ast_t* to, ast_t* m, bool m_subst, member_t* kept,
  size_t* count, typealias_precheck_t** prechecks,
  typealias_precheck_amp_t precheck_amp)
{
  member_t member = {m, NULL, NULL, m_subst};

  for(size_t i = 0; i < *count; i++)
  {
    if((m_subst || kept[i].subst) && same_members(&member, &kept[i]))
    {
      if((prechecks != NULL) && !type_same_tree(m, kept[i].type) &&
        isect_has_alias_isect_or_arrow(m))
        typealias_record_isect_precheck(prechecks, m, precheck_amp);

      free_compared(&member);
      return;
    }
  }

  ast_append(to, m);
  kept[(*count)++] = member;
}

// Whether two members of `ast` are the same type and one of them is a
// substituted type argument.
static bool has_substituted_repeat(ast_t* ast, ast_t** before, size_t count)
{
  size_t size = ast_childcount(ast) * sizeof(member_t);
  member_t* members = (member_t*)ponyint_pool_alloc_size(size);
  size_t n = 0;
  bool found = false;

  for(ast_t* m = ast_child(ast); (m != NULL) && !found; m = ast_sibling(m))
  {
    member_t member = {m, NULL, NULL,
      is_substituted(m, before, n, count)};
    members[n] = member;

    for(size_t i = 0; (i < n) && !found; i++)
      found = (member.subst || members[i].subst) &&
        same_members(&members[n], &members[i]);

    n++;
  }

  for(size_t i = 0; i < n; i++)
    free_compared(&members[i]);

  ponyint_pool_free_size(size, members);
  return found;
}

// A type argument that is a union, put in place of a member of a union, makes
// a nested union equal to the flat one, and the same type argument for two
// members, or for a member written beside it, repeats a member. Keep what a
// substitution makes flat and without repeats, so instantiations that put
// (A | None) in place of A again and again reach the same type instead of
// growing, and (A | B) with U8 for both is U8.
//
// Only what the reification replaced changes: a nested union or repeated
// member written in the source stays as written. Other paths reach the same
// type without reifying it, and they must name the same type. A viewpoint
// that an alias body keeps for a capability (flatten_arrow) is reduced here,
// where the flatten pass would have reduced and flattened it.
static void flatten_substituted(ast_t** astp, ast_t** before, size_t count,
  typealias_precheck_t** prechecks)
{
  ast_t* ast = *astp;
  bool changes = false;
  size_t index = 0;

  for(ast_t* m = ast_child(ast); m != NULL; m = ast_sibling(m), index++)
  {
    if(is_substituted(m, before, index, count) && (ast_id(m) == ast_id(ast)))
    {
      changes = true;
      break;
    }
  }

  if(!changes && !has_substituted_repeat(ast, before, count))
    return;

  typealias_precheck_amp_t precheck_amp = (prechecks != NULL) ?
    isect_precheck_amp_kind(ast) : TYPEALIAS_PRECHECK_INHERIT;
  size_t cap = 0;
  index = 0;

  for(ast_t* m = ast_child(ast); m != NULL; m = ast_sibling(m), index++)
  {
    if(is_substituted(m, before, index, count) && (ast_id(m) == ast_id(ast)))
      cap += ast_childcount(m);
    else
      cap++;
  }

  member_t* kept = (member_t*)ponyint_pool_alloc_size(cap * sizeof(member_t));
  size_t n = 0;
  ast_t* flat = ast_from(ast, ast_id(ast));
  index = 0;

  for(ast_t* m = ast_child(ast); m != NULL; m = ast_sibling(m), index++)
  {
    bool m_subst = is_substituted(m, before, index, count);

    if(m_subst && (ast_id(m) == ast_id(ast)))
    {
      for(ast_t* c = ast_child(m); c != NULL; c = ast_sibling(c))
        append_member(flat, c, true, kept, &n, prechecks, precheck_amp);
    } else {
      append_member(flat, m, m_subst, kept, &n, prechecks, precheck_amp);
    }
  }

  for(size_t i = 0; i < n; i++)
    free_compared(&kept[i]);

  ponyint_pool_free_size(cap * sizeof(member_t), kept);

  // Not a parameter, because unfolding an alias can unfold other aliases
  // through functions that don't know why, and they have to keep them too.
  bool keep = (ast_id(flat) == TK_ISECTTYPE) && typealias_keeping_isects();

  // A union is never constructable, and that stays so when it gets one member.
  bool one_of_union = false;

  if((ast_childcount(flat) == 1) && !keep)
  {
    one_of_union = ast_id(flat) == TK_UNIONTYPE;
    ast_t* only = ast_dup(ast_child(flat));
    ast_free(flat);
    flat = only;
  }

  ast_replace(astp, flat);

  if(one_of_union && keeps_not_constructable(*astp))
    ast_setflag(*astp, AST_FLAG_NOT_CONSTRUCTABLE);
}

// Whether this reification replaces a type parameter reference in `ast`.
static bool has_substituted_typeparam(ast_t* ast, ast_t* typeparams,
  ast_t* typeargs)
{
  if((ast_id(ast) == TK_TYPEPARAMREF) &&
    (find_typearg(ast, typeparams, typeargs) != NULL))
    return true;

  for(ast_t* c = ast_child(ast); c != NULL; c = ast_sibling(c))
  {
    if(has_substituted_typeparam(c, typeparams, typeargs))
      return true;
  }

  return false;
}

// Whether this reification replaces `ast`, a reference to a renaming alias
// such as `Id[X]` whose type arguments it substitutes, by the type argument
// the reference renames. Repeated instantiations that put `Id[A]` in place of
// `A` then reach the same type instead of growing, as `Id[Id[A]]` and
// `Id[Id[Id[A]]]` would. A union or intersection member replaced this way is
// flattened like a substituted type parameter.
static bool renamed_by(ast_t* ast, ast_t* typeparams, ast_t* typeargs)
{
  return (ast_id(ast) == TK_TYPEALIASREF) &&
    (typealias_ref_renames(ast) != SIZE_MAX) &&
    has_substituted_typeparam(ast_childidx(ast, 1), typeparams, typeargs);
}

// Whether `param->unused_type` can replace an unused argument for `tp` without
// violating constructable or linked constraints if checked later.
static bool unused_type_fits_constraint(ast_t* tp, bool linked,
  const alias_param_growth_t* param)
{
  if(linked)
    return false;

  if(param->none_fits)
    return true;

  if(type_has_typeparamref(ast_childidx(tp, 1)))
    return false;

  if((param->unused_type == NULL) ||
    (ast_id(param->unused_type) != TK_NOMINAL) ||
    is_bare_nominal(param->unused_type))
    return false;

  ast_t* def = (ast_t*)ast_data(param->unused_type);

  if(def == NULL)
    return false;

  switch(ast_id(def))
  {
    case TK_CLASS:
    case TK_PRIMITIVE:
    case TK_ACTOR:
      return true;

    default:
      return false;
  }
}

typedef enum peel_unused_mode_t
{
  PEEL_NONE = 0,
  PEEL_UNLINKED,
  PEEL_LINKED
} peel_unused_mode_t;

// Search `type` for an inner reference to `alias_def` whose TK_TYPEARGS has the
// same arity as `outer_args`. When `peel_unused` is non-NULL, accept an inner
// reference only if every slot with `peel_unused[i] != PEEL_LINKED` (or
// `i >= count`) matches `outer_args`.
static ast_t* find_same_alias_args(ast_t* type, ast_t* alias_def,
  ast_t* outer_args, const uint8_t* peel_unused, size_t count)
{
  if(type == NULL)
    return NULL;

  if((ast_id(type) == TK_TYPEALIASREF) && ((ast_t*)ast_data(type) == alias_def))
  {
    ast_t* inner_args = ast_childidx(type, 1);

    if((inner_args != NULL) && (ast_id(inner_args) == TK_TYPEARGS))
    {
      ast_t* ia = ast_child(inner_args);
      ast_t* oa = ast_child(outer_args);
      size_t j = 0;
      bool ok = true;

      while((ia != NULL) && (oa != NULL))
      {
        if((peel_unused != NULL) &&
          ((j >= count) || (peel_unused[j] != PEEL_LINKED)) &&
          !type_written_same(ia, oa))
        {
          ok = false;
          break;
        }

        ia = ast_sibling(ia);
        oa = ast_sibling(oa);
        j++;
      }

      if(ok && (ia == NULL) && (oa == NULL))
        return inner_args;
    }
  }

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
  {
    ast_t* found = find_same_alias_args(c, alias_def, outer_args, peel_unused,
      count);

    if(found != NULL)
      return found;
  }

  return NULL;
}

static void replace_unused_alias_arg(ast_t** argp, ast_t* replacement)
{
  ast_t* rep = ast_dup(replacement);

  if(ast_checkflag(*argp, AST_FLAG_DEFAULT_TYPEARG))
    ast_setflag(rep, AST_FLAG_DEFAULT_TYPEARG);
  else
    ast_clearflag(rep, AST_FLAG_DEFAULT_TYPEARG);

  ast_replace(argp, rep);
}

static void reify_ast_impl(ast_t** astp, ast_t* typeparams, ast_t* typeargs,
  reify_arrow_mode_t arrow_mode, bool defer_alias_arrows,
  typealias_precheck_t** prechecks, bool in_typeargs, bool canonicalize_unused,
  bool in_constraint_isect, bool restricted_this, pass_opt_t* opt);

typedef struct reify_env_t
{
  ast_t* typeparams;
  ast_t* typeargs;
  bool defer_alias_arrows;
  bool canonicalize_unused;
  bool restricted_this;
  pass_opt_t* opt;
} reify_env_t;

// Substitute into a view context's types with arrows deferred, as into the
// arrow's right side.
static void reify_ctx_type(ast_t** typep, void* env)
{
  reify_env_t* e = (reify_env_t*)env;
  reify_ast_impl(typep, e->typeparams, e->typeargs,
    REIFY_ARROWS_DEFER_STRUCTURAL, e->defer_alias_arrows, NULL, false,
    e->canonicalize_unused, false, e->restricted_this, e->opt);
}

static bool has_alias_typeparams(ast_t* typeparams)
{
  if((typeparams == NULL) || (ast_id(typeparams) != TK_TYPEPARAMS))
    return false;

  for(ast_t* tp = ast_child(typeparams); tp != NULL; tp = ast_sibling(tp))
  {
    if(ast_checkflag(tp, AST_FLAG_ALIAS_TYPEPARAM))
      return true;
  }

  return false;
}

static ast_t* find_alias_typearg(ast_t* ref, ast_t* typeparams,
  ast_t* typeargs)
{
  ast_t* ref_def = typeparam_root((ast_t*)ast_data(ref));

  if(ref_def == NULL)
    return NULL;

  ast_t* tp = ast_child(typeparams);
  ast_t* ta = ast_child(typeargs);

  while((tp != NULL) && (ta != NULL))
  {
    if(ast_checkflag(tp, AST_FLAG_ALIAS_TYPEPARAM) &&
      (typeparam_root(tp) == ref_def))
      return ta;

    tp = ast_sibling(tp);
    ta = ast_sibling(ta);
  }

  return NULL;
}

static ast_t* find_non_alias_typeparam(ast_t* def, ast_t* typeparams)
{
  for(ast_t* tp = ast_child(typeparams); tp != NULL; tp = ast_sibling(tp))
  {
    if(!ast_checkflag(tp, AST_FLAG_ALIAS_TYPEPARAM) &&
      (typeparam_root(tp) == def))
      return tp;
  }

  return NULL;
}

typedef struct written_visit_t
{
  ast_t* def;
  const struct written_visit_t* prev;
} written_visit_t;

static bool written_visited(const written_visit_t* visited, ast_t* def)
{
  for(const written_visit_t* v = visited; v != NULL; v = v->prev)
  {
    if(v->def == def)
      return true;
  }

  return false;
}

static void replace_written_ref(ast_t** astp, ast_t* r_type)
{
  ast_t* ast = *astp;

  if(ast_checkflag(ast, AST_FLAG_WRITTEN_AS_UNION) &&
    ast_can_carry_written_as_union(ast_id(r_type)))
    ast_setflag(r_type, AST_FLAG_WRITTEN_AS_UNION);

  if(ast_checkflag(ast, AST_FLAG_NOT_CONSTRUCTABLE))
    ast_setflag(r_type, AST_FLAG_NOT_CONSTRUCTABLE);

  if(ast_checkflag(ast, AST_FLAG_DEFAULT_TYPEARG))
    ast_setflag(r_type, AST_FLAG_DEFAULT_TYPEARG);
  else
    ast_clearflag(r_type, AST_FLAG_DEFAULT_TYPEARG);

  if(ast_parent(ast) != NULL)
  {
    ast_replace(astp, r_type);
  } else {
    ast_free_unattached(ast);
    *astp = r_type;
  }
}

// Substitute AST_FLAG_ALIAS_TYPEPARAM parameters into a TK_TYPEPARAM's written
// constraint without unfolding aliases or flattening unions. When a non-alias
// parameter in `typeparams` has a written constraint that mentions an alias
// parameter (for example, a nested alias lambda's captured outer method type
// parameter), replace the parameter reference with its expanded written
// constraint so the recorded written constraint matches
// is_constructable_with_typeargs.
static void reify_alias_written_constraint(ast_t** astp, ast_t* typeparams,
  ast_t* typeargs, const written_visit_t* visited, bool* changed)
{
  ast_t* ast = *astp;

  if(ast == NULL)
    return;

  switch(ast_id(ast))
  {
    case TK_TYPEPARAMREF:
    {
      ast_t* typearg = find_alias_typearg(ast, typeparams, typeargs);

      if(typearg != NULL)
      {
        replace_written_ref(astp, ast_dup(typearg));
        *changed = true;
        return;
      }

      ast_t* def = typeparam_root((ast_t*)ast_data(ast));

      if((def != NULL) && !written_visited(visited, def) &&
        (find_non_alias_typeparam(def, typeparams) != NULL))
      {
        ast_t* def_written = typeparam_written_constraint(def);

        if((def_written != NULL) && (ast_id(def_written) != TK_NONE))
        {
          ast_t* expanded = ast_dup(def_written);
          written_visit_t next_visited = {def, visited};
          bool sub_changed = false;
          reify_alias_written_constraint(&expanded, typeparams, typeargs,
            &next_visited, &sub_changed);

          if(sub_changed)
          {
            replace_written_ref(astp, expanded);
            *changed = true;
          } else {
            ast_free_unattached(expanded);
          }
        }
      }

      return;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    case TK_ARROW:
    {
      ast_t* child = ast_child(ast);

      while(child != NULL)
      {
        ast_t* next = ast_sibling(child);
        reify_alias_written_constraint(&child, typeparams, typeargs, visited,
          changed);
        child = next;
      }

      return;
    }

    case TK_NOMINAL:
    case TK_TYPEALIASREF:
    {
      ast_t* ta = ast_childidx(ast, (ast_id(ast) == TK_NOMINAL) ? 2 : 1);

      if((ta == NULL) || (ast_id(ta) != TK_TYPEARGS))
        return;

      ast_t* child = ast_child(ta);

      while(child != NULL)
      {
        ast_t* next = ast_sibling(child);
        reify_alias_written_constraint(&child, typeparams, typeargs, visited,
          changed);
        child = next;
      }

      return;
    }

    default:
      return;
  }
}

static ast_t* alias_written_for(ast_t* tp, ast_t* alias_typeparams,
  ast_t* alias_typeargs)
{
  ast_t* orig = typeparam_written_constraint(tp);

  if(orig == NULL)
    return NULL;

  ast_t* written = ast_dup(orig);

  if(has_alias_typeparams(alias_typeparams) && (alias_typeargs != NULL) &&
    (ast_id(alias_typeargs) == TK_TYPEARGS))
  {
    bool changed = false;
    reify_alias_written_constraint(&written, alias_typeparams, alias_typeargs,
      NULL, &changed);
  }

  return written;
}

static bool same_written_constraint(ast_t* a, ast_t* b)
{
  if((a == NULL) || (b == NULL))
    return a == b;

  return type_same_tree(a, b);
}

static void reify_ast_impl(ast_t** astp, ast_t* typeparams, ast_t* typeargs,
  reify_arrow_mode_t arrow_mode, bool defer_alias_arrows,
  typealias_precheck_t** prechecks, bool in_typeargs, bool canonicalize_unused,
  bool in_constraint_isect, bool restricted_this, pass_opt_t* opt)
{
  ast_t* ast = *astp;
  ast_t* child = ast_child(ast);

  // For a union or intersection, the members that are type parameters or
  // viewpoints, so that flatten_substituted can tell which members this
  // reification replaced. Under REIFY_ARROWS_REDUCE, reify_arrow reduces
  // viewpoints, including those kept by flatten_arrow for alias capabilities
  // or enclosing arrows.
  bool is_typeexpr = (ast_id(ast) == TK_UNIONTYPE) ||
    (ast_id(ast) == TK_ISECTTYPE);
  size_t count = 0;
  ast_t** before = NULL;

  if(is_typeexpr)
  {
    for(ast_t* m = child; m != NULL; m = ast_sibling(m))
    {
      if((ast_id(m) == TK_TYPEPARAMREF) || (ast_id(m) == TK_ARROW) ||
        renamed_by(m, typeparams, typeargs))
      {
        count = ast_childcount(ast);
        break;
      }
    }
  }

  bool rename = renamed_by(ast, typeparams, typeargs);

  if(count > 0)
  {
    before = (ast_t**)ponyint_pool_alloc_size(count * sizeof(ast_t*));
    size_t i = 0;

    for(ast_t* m = child; m != NULL; m = ast_sibling(m), i++)
    {
      before[i] = ((ast_id(m) == TK_TYPEPARAMREF) ||
        (ast_id(m) == TK_ARROW) ||
        renamed_by(m, typeparams, typeargs)) ? m : NULL;
    }
  }

  if(ast_id(ast) == TK_ARROW)
  {
    // Defer inner TK_ARROW reductions on the right side so the outermost
    // arrow adapts them top-down.
    ast_t* left = child;
    ast_t* right = ast_sibling(left);
    ast_t* alias = (ast_id(left) == TK_TYPEALIASREF) ? ast_dup(left) : NULL;
    reify_arrow_mode_t left_mode = (arrow_mode == REIFY_ARROWS_DEFER_ALL) ?
      REIFY_ARROWS_DEFER_ALL : REIFY_ARROWS_REDUCE;
    reify_ast_impl(&left, typeparams, typeargs, left_mode, defer_alias_arrows,
      prechecks, false, canonicalize_unused, in_constraint_isect,
      restricted_this, opt);

    // A left side that reification replaced, by substitution or by rebuilding
    // an inner arrow, is the compiler's, and so is what an alias stands for
    // once reification has changed its type arguments in place. A left side
    // copied unchanged stays unmarked, so the flatten pass still checks it.
    if((left != child) ||
      ((alias != NULL) && !type_written_same(alias, left)))
      ast_arrow_mark_provenance(*astp);

    ast_free_unattached(alias);

    reify_arrow_mode_t right_mode = (arrow_mode == REIFY_ARROWS_DEFER_ALL) ?
      REIFY_ARROWS_DEFER_ALL : REIFY_ARROWS_DEFER_STRUCTURAL;
    reify_ast_impl(&right, typeparams, typeargs, right_mode, defer_alias_arrows,
      prechecks, in_typeargs, canonicalize_unused, in_constraint_isect,
      restricted_this, opt);

    reify_env_t env = {typeparams, typeargs, defer_alias_arrows,
      canonicalize_unused, restricted_this, opt};
    viewpoint_ctx_each_type(ast, reify_ctx_type, &env);
  } else {
    reify_arrow_mode_t child_mode = REIFY_ARROWS_REDUCE;

    if(arrow_mode == REIFY_ARROWS_DEFER_ALL)
      child_mode = REIFY_ARROWS_DEFER_ALL;
    else if((arrow_mode == REIFY_ARROWS_DEFER_STRUCTURAL) &&
      viewpoint_defers_arrow_container(ast))
      child_mode = REIFY_ARROWS_DEFER_STRUCTURAL;

    bool child_in_typeargs = false;

    if(ast_id(ast) == TK_TYPEARGS)
      child_in_typeargs = true;
    else if((ast_id(ast) == TK_UNIONTYPE) || (ast_id(ast) == TK_ISECTTYPE) ||
      (ast_id(ast) == TK_TUPLETYPE))
      child_in_typeargs = in_typeargs;

    ast_t* alias_def = NULL;
    size_t alias_param_count = 0;
    const alias_growth_t* alias_growth = NULL;
    bool canon_unused_args = false;

    if((ast_id(ast) == TK_TYPEARGS) && (ast_parent(ast) != NULL) &&
      (ast_id(ast_parent(ast)) == TK_TYPEALIASREF))
    {
      ast_t* def = (ast_t*)ast_data(ast_parent(ast));

      if((def != NULL) && (ast_id(def) == TK_TYPE) &&
        (ast_id(ast_childidx(def, 1)) == TK_TYPEPARAMS))
      {
        alias_def = def;
        alias_param_count = ast_childcount(ast_childidx(def, 1));

        // Canonicalize unused alias arguments only after PASS_TRAITS and
        // outside alias-body expansion, so constraint and viewpoint errors on
        // unused arguments are still checked.
        if(canonicalize_unused && (prechecks == NULL) &&
          program_aliases_checked(alias_def) &&
          (program_last_pass_done(alias_def) >= PASS_TRAITS) &&
          ((opt == NULL) || !opt->in_traits_pass))
        {
          ast_t* tp_parent = ast_parent(typeparams);

          if((tp_parent == NULL) || (ast_id(tp_parent) != TK_TYPE))
          {
            alias_growth = program_alias_growth(alias_def);
            canon_unused_args = (alias_growth != NULL);
          }
        }
      }
    }

    uint8_t* peel_unused = NULL;
    bool child_in_constraint = in_constraint_isect &&
      ((ast_id(ast) == TK_ISECTTYPE) || (ast_id(ast) == TK_UNIONTYPE) ||
        (ast_id(ast) == TK_TUPLETYPE) || (ast_id(ast) == TK_ARROW));
    bool saved_isect = (opt != NULL) ? opt->check.in_isect_norm : false;
    bool set_isect = restricted_this && !saved_isect &&
      ((!in_constraint_isect && type_is_value_isect(ast)) ||
        ((ast_id(ast) == TK_TYPEALIASREF) &&
          (ast_id(ast_childidx(ast, 1)) == TK_TYPEARGS) &&
          typealias_contains_isect(ast)));

    if(set_isect)
      opt->check.in_isect_norm = true;

    size_t idx = 0;

    while(child != NULL)
    {
      reify_arrow_mode_t arg_mode = child_mode;
      typealias_precheck_t** arg_prechecks = prechecks;

      if((arrow_mode == REIFY_ARROWS_DEFER_ALL) && (alias_def != NULL) &&
        (idx < alias_param_count) &&
        (typealias_param_paths(alias_def, idx) == 0))
      {
        arg_mode = REIFY_ARROWS_REDUCE;
        arg_prechecks = NULL;
      }

      if(canon_unused_args && (idx < alias_growth->count) &&
        (alias_growth->params[idx].unused_type != NULL) &&
        has_substituted_typeparam(child, typeparams, typeargs))
      {
        ast_t* tp = ast_childidx(ast_childidx(alias_def, 1), idx);
        bool linked = typealias_param_is_linked(tp);

        if(unused_type_fits_constraint(tp, linked,
          &alias_growth->params[idx]))
        {
          replace_unused_alias_arg(&child,
            alias_growth->params[idx].unused_type);
          child = ast_sibling(child);
          idx++;
          continue;
        }

        if(peel_unused == NULL)
        {
          peel_unused = (uint8_t*)ponyint_pool_alloc_size(
            alias_growth->count * sizeof(uint8_t));
          memset(peel_unused, PEEL_NONE,
            alias_growth->count * sizeof(uint8_t));
        }

        peel_unused[idx] = linked ? PEEL_LINKED : PEEL_UNLINKED;
      }

      reify_ast_impl(&child, typeparams, typeargs, arg_mode, defer_alias_arrows,
        arg_prechecks, child_in_typeargs, canonicalize_unused,
        child_in_constraint, restricted_this, opt);
      child = ast_sibling(child);
      idx++;
    }

    if(peel_unused != NULL)
    {
      bool has_linked = false;
      idx = 0;

      for(ast_t* arg = ast_child(ast); arg != NULL;
        arg = ast_sibling(arg), idx++)
      {
        if(idx >= alias_growth->count)
          break;

        if(peel_unused[idx] == PEEL_LINKED)
        {
          has_linked = true;
          continue;
        }

        if(peel_unused[idx] != PEEL_UNLINKED)
          continue;

        ast_t* inner_args = find_same_alias_args(arg, alias_def, ast, NULL, 0);

        if(inner_args != NULL)
          replace_unused_alias_arg(&arg, ast_childidx(inner_args, idx));
      }

      if(has_linked)
      {
        ast_t* inner_args = NULL;
        idx = 0;

        for(ast_t* arg = ast_child(ast); arg != NULL;
          arg = ast_sibling(arg), idx++)
        {
          if(idx >= alias_growth->count)
            break;

          if(peel_unused[idx] != PEEL_LINKED)
            continue;

          inner_args = find_same_alias_args(arg, alias_def, ast, peel_unused,
            alias_growth->count);

          if(inner_args != NULL)
            break;
        }

        if(inner_args != NULL)
        {
          // Duplicate before replacing any slot, because `inner_args` is a
          // descendant of an argument in `ast` that replacement will free.
          ast_t* inner_copy = ast_dup(inner_args);
          ast_t* oa = ast_child(ast);
          ast_t* ia = ast_child(inner_copy);
          idx = 0;

          while((oa != NULL) && (ia != NULL))
          {
            if((idx < alias_growth->count) && (peel_unused[idx] == PEEL_LINKED))
              replace_unused_alias_arg(&oa, ia);

            oa = ast_sibling(oa);
            ia = ast_sibling(ia);
            idx++;
          }

          ast_free_unattached(inner_copy);
        }
      }

      ponyint_pool_free_size(alias_growth->count * sizeof(uint8_t),
        peel_unused);
    }

    if(set_isect)
      opt->check.in_isect_norm = saved_isect;
  }

  // The type of a type parameter is the constraint it was declared with, which
  // substitution doesn't change (typeparam_written_constraint).
  ast_t* type = (ast_id(ast) != TK_TYPEPARAM) ? ast_type(ast) : NULL;

  if(type != NULL)
  {
    reify_arrow_mode_t type_mode = (arrow_mode == REIFY_ARROWS_DEFER_ALL) ?
      REIFY_ARROWS_DEFER_ALL : REIFY_ARROWS_REDUCE;
    reify_ast_impl(&type, typeparams, typeargs, type_mode, defer_alias_arrows,
      prechecks, false, canonicalize_unused, false, restricted_this, opt);
  }

  // A reified copy can land in a different type context (such as a primitive
  // inheriting a trait method), so clear any prior check stamp on template
  // nodes unless keeping stamps for intersection precheck reification.
  if((arrow_mode != REIFY_ARROWS_DEFER_ALL) &&
    ((ast_id(ast) == TK_ISECTTYPE) || (ast_id(ast) == TK_TYPEALIASREF)))
    ast_clearflag(ast, AST_FLAG_ISECT_CHECKED);

  switch(ast_id(ast))
  {
    case TK_TYPEPARAMREF:
      reify_typeparamref(opt, astp, typeparams, typeargs, arrow_mode,
        defer_alias_arrows, prechecks, in_typeargs);
      break;

    case TK_ARROW:
      if((arrow_mode == REIFY_ARROWS_REDUCE) &&
        (!defer_alias_arrows || !arrow_has_alias_or_isect(ast)))
        reify_arrow(astp, in_typeargs || viewpoint_in_typeargs(ast), opt);
      break;

    case TK_REFERENCE:
      reify_reference(astp, typeparams, typeargs);
      break;

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      // With no member a type parameter or a viewpoint, none was replaced.
      if(before != NULL)
        flatten_substituted(astp, before, count, prechecks);
      break;

    case TK_TYPEALIASREF:
    {
      ast_t* renamed = rename ? typealias_unrename(ast) : NULL;

      if(renamed == NULL)
        break;

      ast_replace(astp, renamed);

      if(!keeps_not_constructable(*astp))
        ast_clearflag(*astp, AST_FLAG_NOT_CONSTRUCTABLE);
      break;
    }

    default: {}
  }

  if(before != NULL)
    ponyint_pool_free_size(count * sizeof(ast_t*), before);
}

static ast_t* reify_impl(ast_t* ast, ast_t* typeparams, ast_t* typeargs,
  reify_arrow_mode_t arrow_mode, bool defer_alias_arrows,
  typealias_precheck_t** prechecks, bool in_typeargs, bool canonicalize_unused,
  bool root_in_constraint, pass_opt_t* opt, bool duplicate)
{
  (void)opt;
  pony_assert(
    (ast_id(typeparams) == TK_TYPEPARAMS) ||
    (ast_id(typeparams) == TK_NONE)
    );
  pony_assert(
    (ast_id(typeargs) == TK_TYPEARGS) ||
    (ast_id(typeargs) == TK_NONE)
    );

  bool in_constraint = root_in_constraint || type_in_constraint_position(ast);
  bool restricted_this = (opt != NULL) &&
    viewpoint_entity_has_restricted_this(opt);
  ast_t* r_ast;
  if(duplicate)
    r_ast = ast_dup(ast);
  else
    r_ast = ast;

  reify_ast_impl(&r_ast, typeparams, typeargs, arrow_mode, defer_alias_arrows,
    prechecks, in_typeargs, canonicalize_unused, in_constraint,
    restricted_this, opt);
  return r_ast;
}

ast_t* reify(ast_t* ast, ast_t* typeparams, ast_t* typeargs, pass_opt_t* opt,
  bool duplicate)
{
  return reify_impl(ast, typeparams, typeargs, REIFY_ARROWS_REDUCE, false, NULL,
    false, true, false, opt, duplicate);
}

ast_t* reify_keep_unused(ast_t* ast, ast_t* typeparams, ast_t* typeargs,
  pass_opt_t* opt, bool duplicate)
{
  return reify_impl(ast, typeparams, typeargs, REIFY_ARROWS_REDUCE, false, NULL,
    false, false, false, opt, duplicate);
}

ast_t* reify_defer_arrows(ast_t* ast, ast_t* typeparams, ast_t* typeargs,
  pass_opt_t* opt, bool duplicate)
{
  return reify_impl(ast, typeparams, typeargs, REIFY_ARROWS_DEFER_STRUCTURAL,
    false, NULL, false, false, false, opt, duplicate);
}

ast_t* reify_defer_isect_arrows(ast_t* ast, ast_t* typeparams, ast_t* typeargs,
  pass_opt_t* opt, bool duplicate, typealias_precheck_t** prechecks)
{
  pony_assert(prechecks != NULL);
  return reify_impl(ast, typeparams, typeargs, REIFY_ARROWS_DEFER_ALL, false,
    prechecks, false, false, false, opt, duplicate);
}

// Point the references to `root` in `ast` at `alpha`.
static void rename_typeparam_refs(ast_t* ast, ast_t* root, ast_t* alpha)
{
  if(ast_id(ast) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(ast);
    if((def != NULL) && (typeparam_root(def) == root))
      ast_setdata(ast, alpha);
  }

  for(ast_t* c = ast_child(ast); c != NULL; c = ast_sibling(c))
    rename_typeparam_refs(c, root, alpha);
}

// Whether `type` refers to a type parameter in `roots`, a list of type
// parameters or of references to them. A copy of a type parameter and a
// narrowed one also refer to what their constraints refer to.
static bool mentions_typeparams(ast_t* type, ast_t* roots, astlist_t** seen)
{
  if(type == NULL)
    return false;

  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(type);
    ast_t* root = (def != NULL) ? typeparam_root(def) : NULL;

    // What an iftype condition says about a type parameter is in the
    // constraint of the narrowed one.
    if((def != root) && !astlist_find(*seen, def))
    {
      *seen = astlist_push(*seen, def);

      if(mentions_typeparams(ast_childidx(def, 1), roots, seen))
        return true;
    }

    for(ast_t* r = ast_child(roots); (root != NULL) && (r != NULL);
      r = ast_sibling(r))
    {
      ast_t* r_def = (ast_id(r) == TK_TYPEPARAM) ? r : (ast_t*)ast_data(r);

      if(typeparam_root(r_def) == root)
        return true;
    }

    if((root != NULL) && (program_alpha_origin(root) != NULL) &&
      !astlist_find(*seen, root))
    {
      *seen = astlist_push(*seen, root);

      if(mentions_typeparams(ast_childidx(root, 1), roots, seen))
        return true;
    }
  }

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
  {
    if(mentions_typeparams(c, roots, seen))
      return true;
  }

  return false;
}

static bool mentions_any(ast_t* type, ast_t* roots)
{
  if((type == NULL) || (ast_id(roots) == TK_NONE))
    return false;

  astlist_t* seen = NULL;
  bool r = mentions_typeparams(type, roots, &seen);
  astlist_free(seen);
  return r;
}

// Whether `root` is a copy of a type parameter from a step of a check that can
// be recursive, or is in place of one in a comparison of guards.
static bool is_step_copy(ast_t* root)
{
  return (program_alpha_origin(root) != NULL) &&
    (program_alpha_kind(root) != TYPEPARAM_COPY_GUARD);
}

// Whether `type` refers to a copy of a method's type parameter from a step of a
// check, other than to one of `own`.
static bool mentions_other_copy(ast_t* type, ast_t* own)
{
  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    ast_t* root = typeparam_root((ast_t*)ast_data(type));

    if(is_step_copy(root) &&
      (typeparam_method(program_alpha_origin(root)) != NULL) &&
      (typeparam_root_index(own, root) < 0))
      return true;
  }

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
  {
    if(mentions_other_copy(c, own))
      return true;
  }

  return false;
}

// Whether the constraints in `typeparams` are the ones in the source after
// substitution.
static bool has_source_constraints(ast_t* typeparams, ast_t* alias_typeparams,
  ast_t* alias_typeargs)
{
  bool check_written = has_alias_typeparams(alias_typeparams) &&
    (alias_typeargs != NULL) && (ast_id(alias_typeargs) == TK_TYPEARGS);

  for(ast_t* tp = ast_child(typeparams); tp != NULL; tp = ast_sibling(tp))
  {
    if(!type_assume_same(ast_childidx(tp, 1),
      ast_childidx(typeparam_root(tp), 1), true))
      return false;

    if(check_written)
    {
      ast_t* rewritten = alias_written_for(tp, alias_typeparams,
        alias_typeargs);
      bool same = same_written_constraint(rewritten,
        typeparam_written_constraint(typeparam_root(tp)));
      ast_free_unattached(rewritten);

      if(!same)
        return false;
    }
  }

  return true;
}

// The type parameters that lasting_typeparam is copying.
typedef struct lasting_path_t
{
  ast_t* def;
  size_t depth;
  const struct lasting_path_t* prev;
} lasting_path_t;

typedef struct lasting_copy_t
{
  ast_t* def;
  ast_t* kept;
  struct lasting_copy_t* next;
} lasting_copy_t;

// The results of lasting_typeparam. The constraints of many type parameters can
// lead to the same one, and copying it for each way to get there can take
// exponentially long. `leads_back` is the depth in the path of the outermost
// type parameter that the last constraint leads back to, or SIZE_MAX if there
// is none. Such a constraint names the root of that one, so the result isn't
// the same on another path.
typedef struct lasting_copies_t
{
  lasting_copy_t* first;
  size_t leads_back;
} lasting_copies_t;

static void lasting_copies_free(lasting_copies_t* copies)
{
  while(copies->first != NULL)
  {
    lasting_copy_t* copy = copies->first;
    copies->first = copy->next;
    POOL_FREE(lasting_copy_t, copy);
  }
}

static ast_t* lasting_typeparam(ast_t* def, const lasting_path_t* path,
  lasting_copies_t* copies);

// Name type parameters that the program keeps, except in the references to
// `own`, which the caller replaces.
static void name_lasting_typeparams(ast_t* ast, ast_t* own,
  const lasting_path_t* path, lasting_copies_t* copies)
{
  if(ast_id(ast) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(ast);

    if((own == NULL) || (typeparam_root_index(own, typeparam_root(def)) < 0))
      ast_setdata(ast, lasting_typeparam(def, path, copies));
  }

  for(ast_t* c = ast_child(ast); c != NULL; c = ast_sibling(c))
    name_lasting_typeparams(c, own, path, copies);
}

static uint64_t hash_typeparam(ast_t* ref, void* arg)
{
  (void)arg;
  return (uint64_t)(uintptr_t)ast_data(ref);
}

// Whether `typeargs`, a set of copies that the program keeps, is a type
// parameter that a guard narrowed (see lasting_typeparam).
static bool is_narrowed_copy(ast_t* typeargs)
{
  ast_t* def = (ast_t*)ast_data(ast_child(typeargs));
  return typeparam_root(def) != def;
}

// A type parameter that the program keeps, with the root of `def` and the
// constraint `constraint`, which this takes.
static ast_t* narrowed_copy(ast_t* def, ast_t* constraint)
{
  ast_t* root = typeparam_root(def);
  size_t hash = (size_t)type_assume_hash(constraint, hash_typeparam, NULL);

  for(const typeparam_copies_t* c = program_typeparam_copies(root, hash);
    c != NULL; c = c->next)
  {
    ast_t* kept = (ast_t*)ast_data(ast_child(c->typeargs));

    if(is_narrowed_copy(c->typeargs) &&
      type_assume_same(ast_childidx(kept, 1), constraint, true))
    {
      ast_free_unattached(constraint);
      return kept;
    }
  }

  ast_t* kept = program_copy_typeparam(root, TYPEPARAM_COPY_STEP);
  ast_setdata(kept, root);
  ast_t* old = ast_childidx(kept, 1);
  ast_replace(&old, constraint);

  ast_t* id = ast_child(def);
  BUILD(ref, def, NODE(TK_TYPEPARAMREF, TREE(id) NONE NONE));
  ast_setdata(ref, kept);
  ast_t* typeargs = ast_from(def, TK_TYPEARGS);
  ast_set_scope(typeargs, NULL);
  ast_append(typeargs, ref);
  program_add_typeparam_copies(root, hash, typeargs, true);
  return kept;
}

// The type parameter that a copy's constraint names in place of `def`. The
// program keeps the copy after a comparison ends, so the constraint can't name
// a type parameter that the comparison made for itself. If that is one that a
// guard narrowed, the program keeps another one with the same root and the same
// constraint. If not, or if its constraint leads back to it, this gives the
// root. The root can still be freed before the copy, if its method isn't
// attached to a type. The constraint is then only read for the addresses in it
// (copies_have_constraints).
static ast_t* lasting_typeparam(ast_t* def, const lasting_path_t* path,
  lasting_copies_t* copies)
{
  if(!typeparam_is_temporary(def))
    return def;

  ast_t* root = typeparam_root(def);

  if((root == def) || typeparam_is_temporary(root))
    return root;

  for(lasting_copy_t* c = copies->first; c != NULL; c = c->next)
  {
    if(c->def == def)
      return c->kept;
  }

  for(const lasting_path_t* p = path; p != NULL; p = p->prev)
  {
    if(p->def == def)
    {
      if(p->depth < copies->leads_back)
        copies->leads_back = p->depth;

      return root;
    }
  }

  lasting_path_t next = {def, (path != NULL) ? (path->depth + 1) : 0, path};
  size_t leads_back = copies->leads_back;
  copies->leads_back = SIZE_MAX;
  ast_t* constraint = ast_dup(ast_childidx(def, 1));
  name_lasting_typeparams(constraint, NULL, &next, copies);
  ast_t* kept = narrowed_copy(def, constraint);

  if(copies->leads_back >= next.depth)
  {
    lasting_copy_t* copy = POOL_ALLOC(lasting_copy_t);
    copy->def = def;
    copy->kept = kept;
    copy->next = copies->first;
    copies->first = copy;
    copies->leads_back = leads_back;
  } else if(leads_back < copies->leads_back) {
    copies->leads_back = leads_back;
  }

  return kept;
}

static void set_copy_caps(ast_t* type)
{
  if((ast_id(type) == TK_TYPEPARAMREF) &&
    (program_alpha_origin((ast_t*)ast_data(type)) != NULL))
    typeparam_set_cap(type);

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
    set_copy_caps(c);
}

static void canonicalize_copy_caps(ast_t* type)
{
  if((ast_id(type) == TK_TYPEPARAMREF) &&
    (program_alpha_origin((ast_t*)ast_data(type)) != NULL))
    typeparam_canonicalize_explicit_cap(type, type);

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
    canonicalize_copy_caps(c);
}

static bool copies_are_canon_cached(ast_t* typeargs)
{
  ast_t* first = ast_child(typeargs);

  if(first == NULL)
    return false;

  ast_t* def = (ast_t*)ast_data(first);
  return (def != NULL) && program_get_typeparam_canon(def, NULL);
}

static bool own_needs_canon(ast_t* own)
{
  for(ast_t* tp = ast_child(own); tp != NULL; tp = ast_sibling(tp))
  {
    ast_t* root = typeparam_root(tp);

    if((root != NULL) && !program_get_typeparam_canon(root, NULL))
      return true;
  }

  return false;
}

// Normalize non-`own` TK_TYPEPARAMREF nodes to typeparam_root (matching
// typeparam_record_written's refer_to_roots) and rename `own` references to the
// copies in `typeargs`.
static void normalize_written_refs(ast_t* ast, ast_t* own, ast_t* typeargs)
{
  if(ast == NULL)
    return;

  if(ast_id(ast) == TK_TYPEPARAMREF)
  {
    ast_t* root = typeparam_root((ast_t*)ast_data(ast));

    if(root != NULL)
    {
      int index = typeparam_root_index(own, root);

      if(index >= 0)
        ast_setdata(ast, ast_data(ast_childidx(typeargs, index)));
      else
        ast_setdata(ast, root);
    }
  }

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
    normalize_written_refs(child, own, typeargs);
}

static ast_t* copied_written(ast_t* orig, ast_t* own, ast_t* typeargs)
{
  if(orig == NULL)
    return NULL;

  ast_t* copy = ast_dup(orig);
  normalize_written_refs(copy, own, typeargs);
  return copy;
}

// The constraint of `tp` for a copy of it, where the references to its
// siblings `own` are references to the copies `typeargs`.
static ast_t* copied_constraint(ast_t* tp, ast_t* own, ast_t* typeargs,
  lasting_copies_t* copies)
{
  ast_t* constraint = ast_dup(ast_childidx(tp, 1));
  name_lasting_typeparams(constraint, own, NULL, copies);
  ast_t* arg = ast_child(typeargs);

  for(ast_t* o = ast_child(own); o != NULL; o = ast_sibling(o))
  {
    rename_typeparam_refs(constraint, typeparam_root(o), (ast_t*)ast_data(arg));
    arg = ast_sibling(arg);
  }

  set_copy_caps(constraint);
  return constraint;
}

typedef struct own_refs_t
{
  ast_t* own;
  lasting_copies_t* copies;
} own_refs_t;

// For type_assume_hash: a constraint of one of `own` has the same hash as that
// of its copy.
static uint64_t hash_own_ref(ast_t* ref, void* arg)
{
  own_refs_t* refs = (own_refs_t*)arg;
  ast_t* def = (ast_t*)ast_data(ref);
  int index = typeparam_root_index(refs->own, typeparam_root(def));
  return (index >= 0) ? (uint64_t)index :
    (uint64_t)(uintptr_t)lasting_typeparam(def, NULL, refs->copies);
}

static bool is_growing_constraint(ast_t* constraint, ast_t* own);

static ast_t* alias_written_for_tp(ast_t* tp, ast_t* own,
  ast_t* alias_typeparams, ast_t* alias_typeargs, ast_t* bounded_typeargs,
  ast_t** effective_args_out)
{
  ast_t* raw = alias_written_for(tp, alias_typeparams, alias_typeargs);

  if((bounded_typeargs != NULL) && (raw != NULL) &&
    is_growing_constraint(raw, own))
  {
    ast_free_unattached(raw);

    if(effective_args_out != NULL)
      *effective_args_out = bounded_typeargs;

    return alias_written_for(tp, alias_typeparams, bounded_typeargs);
  }

  if(effective_args_out != NULL)
    *effective_args_out = alias_typeargs;

  return raw;
}

// Whether the copies `typeargs` have the constraints of `own`.
static bool copies_have_constraints(ast_t* typeargs, ast_t* own,
  ast_t* alias_typeparams, ast_t* alias_typeargs, ast_t* bounded_typeargs,
  lasting_copies_t* copies, bool want_canon_cached)
{
  ast_t* arg = ast_child(typeargs);
  bool same = true;

  for(ast_t* tp = ast_child(own); same && (tp != NULL); tp = ast_sibling(tp))
  {
    ast_t* constraint = copied_constraint(tp, own, typeargs, copies);

    if(want_canon_cached)
      canonicalize_copy_caps(constraint);

    ast_t* raw_written = alias_written_for_tp(tp, own, alias_typeparams,
      alias_typeargs, bounded_typeargs, NULL);
    ast_t* copy_written = copied_written(raw_written, own, typeargs);
    ast_free_unattached(raw_written);

    same = type_assume_same(constraint, ast_childidx((ast_t*)ast_data(arg), 1),
      true) &&
      same_written_constraint(copy_written,
        typeparam_written_constraint((ast_t*)ast_data(arg)));
    ast_free_unattached(copy_written);
    ast_free_unattached(constraint);
    arg = ast_sibling(arg);
  }

  return same;
}

// The number of types that must not mention a method's own type parameters: the
// types the method is filled in for, `other` (see reify_method_def_apart), and
// the two types of the outermost subtype check (type_assume_outermost).
#define AVOID_COUNT 5

static bool avoided(ast_t** avoid, ast_t* roots)
{
  for(size_t i = 0; i < AVOID_COUNT; i++)
  {
    if(mentions_any(avoid[i], roots))
      return true;
  }

  return false;
}

// The type arguments that refer to copies of `own`, the type parameters of a
// method or a type, with the constraints in `own`. No type in `avoid` mentions
// the copies.
static ast_t* typeparam_copies(ast_t* own, ast_t** avoid,
  typeparam_copy_t kind, ast_t* alias_typeparams, ast_t* alias_typeargs,
  ast_t* bounded_typeargs, pass_opt_t* opt)
{
  ast_t* first = typeparam_source(ast_child(own));
  bool want_canon_cached = (opt != NULL) && (opt->program_pass >= PASS_REFER) &&
    !program_is_cap_canon_suppressed(first);
  size_t hash = 0;
  lasting_copies_t copies = {NULL, SIZE_MAX};
  own_refs_t refs = {own, &copies};

  for(ast_t* tp = ast_child(own); tp != NULL; tp = ast_sibling(tp))
  {
    ast_t* effective_args = alias_typeargs;

    if(bounded_typeargs != NULL)
    {
      ast_t* raw = alias_written_for_tp(tp, own, alias_typeparams,
        alias_typeargs, bounded_typeargs, &effective_args);
      ast_free_unattached(raw);
    }

    hash = (hash * 31) +
      (size_t)type_assume_hash(ast_childidx(tp, 1), hash_own_ref, &refs);
    hash = (hash * 31) +
      (size_t)is_constructable_with_typeargs(tp, alias_typeparams,
        effective_args);
  }

  for(const typeparam_copies_t* c = program_typeparam_copies(first, hash);
    c != NULL; c = c->next)
  {
    ast_t* typeargs = c->typeargs;

    if(c->reusable && !is_narrowed_copy(typeargs) &&
      (program_alpha_kind((ast_t*)ast_data(ast_child(typeargs))) == kind) &&
      (copies_are_canon_cached(typeargs) == want_canon_cached) &&
      copies_have_constraints(typeargs, own, alias_typeparams, alias_typeargs,
        bounded_typeargs, &copies, want_canon_cached) &&
      !avoided(avoid, typeargs))
    {
      lasting_copies_free(&copies);
      return typeargs;
    }
  }

  // The program keeps these for longer than own can exist.
  ast_t* typeargs = ast_from(own, TK_TYPEARGS);
  ast_set_scope(typeargs, NULL);

  for(ast_t* tp = ast_child(own); tp != NULL; tp = ast_sibling(tp))
  {
    ast_t* source = typeparam_source(tp);
    pony_assert(!typeparam_is_temporary(source));
    ast_t* copy = program_copy_typeparam(source, kind);

    ast_t* id = ast_child(tp);
    BUILD(ref, tp, NODE(TK_TYPEPARAMREF, TREE(id) NONE NONE));
    ast_setdata(ref, copy);

    // The result type of a lambda can come from here, and the lambda goes
    // through the passes again. They have nothing to do in this.
    ast_pass_record(ref, PASS_EXPR);
    ast_pass_record(ast_childidx(ref, 1), PASS_EXPR);
    ast_append(typeargs, ref);
  }

  ast_t* arg = ast_child(typeargs);

  for(ast_t* tp = ast_child(own); tp != NULL; tp = ast_sibling(tp))
  {
    ast_t* copy = (ast_t*)ast_data(arg);
    ast_t* raw_written = alias_written_for_tp(tp, own, alias_typeparams,
      alias_typeargs, bounded_typeargs, NULL);
    ast_t* copy_written = copied_written(raw_written, own, typeargs);
    ast_free_unattached(raw_written);
    typeparam_record_written(copy, copy_written);
    ast_free_unattached(copy_written);

    ast_t* constraint = ast_childidx(copy, 1);
    ast_replace(&constraint, copied_constraint(tp, own, typeargs, &copies));
    arg = ast_sibling(arg);
  }

  lasting_copies_free(&copies);

  // Order matters across the copies: refresh start capabilities first so
  // capset caching reads accurate bounds, then cache satisfiable capsets for
  // every copy before canonicalizing explicit caps that reference them.
  for(ast_t* a = ast_child(typeargs); a != NULL; a = ast_sibling(a))
  {
    set_copy_caps(ast_childidx((ast_t*)ast_data(a), 1));
    set_copy_caps(a);
  }

  if(want_canon_cached)
  {
    for(ast_t* a = ast_child(typeargs); a != NULL; a = ast_sibling(a))
      typeparam_cache_canon((ast_t*)ast_data(a), opt);

    for(ast_t* a = ast_child(typeargs); a != NULL; a = ast_sibling(a))
    {
      canonicalize_copy_caps(ast_childidx((ast_t*)ast_data(a), 1));
      canonicalize_copy_caps(a);
    }
  }

  // The checks that find the capabilities give wrong answers after the work ran
  // out.
  program_add_typeparam_copies(first, hash, typeargs, !subtype_work_spent());
  return typeargs;
}

ast_t* guard_typeparam_copies(ast_t* typeparams)
{
  if((ast_id(typeparams) != TK_TYPEPARAMS) ||
    typeparam_is_temporary(typeparam_source(ast_child(typeparams))))
    return NULL;

  ast_t* avoid[AVOID_COUNT] = {NULL, NULL, NULL, NULL, NULL};
  type_assume_outermost(TYPE_ASSUME_SUBTYPE, &avoid[3], &avoid[4]);
  return typeparam_copies(typeparams, avoid,
    is_step_copy(typeparam_root(ast_child(typeparams))) ?
      TYPEPARAM_COPY_GUARD_STEP : TYPEPARAM_COPY_GUARD, NULL, NULL, NULL, NULL);
}

// Whether a constraint of one of `own` grows at each step of a recursive check.
// `B[Z]` does, where `Z` is a copy from an earlier step. So does a type
// parameter with a constraint like that, and `Z^`, because it doesn't have the
// constraint of `Z`.
static bool is_growing_constraint(ast_t* constraint, ast_t* own)
{
  astlist_t* path = NULL;
  bool ends = true;

  while(ends && is_plain_typeparamref(constraint))
  {
    ast_t* root = typeparam_root((ast_t*)ast_data(constraint));

    // The caller looks at the constraint of each of `own`.
    ends = (typeparam_root_index(own, root) < 0) && !astlist_find(path, root);
    path = astlist_push(path, root);
    constraint = ast_childidx(root, 1);
  }

  astlist_free(path);
  return ends && mentions_other_copy(constraint, own);
}

// The type arguments `typeargs`, with a copy of the receiver's type parameter
// in place of each one that mentions a copy from an earlier step.
static ast_t* bounded_typeargs(ast_t* own, ast_t* typeparams, ast_t* typeargs,
  ast_t** avoid, pass_opt_t* opt)
{
  ast_t* bounded = ast_dup(typeargs);
  ast_t* copy = ast_child(typeparam_copies(typeparams, avoid,
    TYPEPARAM_COPY_STEP, NULL, NULL, NULL, opt));
  ast_t* arg = ast_child(bounded);

  while(arg != NULL)
  {
    if(mentions_other_copy(arg, own))
      ast_replace(&arg, ast_dup(copy));

    arg = ast_sibling(arg);
    copy = ast_sibling(copy);
  }

  return bounded;
}

// A check with constraints that grow never meets the same pair again. So fill
// in the constraint from `declared` with copies of the receiver's type
// parameters instead. What holds for every type argument also holds for the
// one that grows.
// A chain of type parameters that ends in another constraint doesn't need that:
// see is_renaming in subtype.c.
static ast_t* bound_growing_constraints(ast_t* own, ast_t* declared,
  ast_t* orig_typeparams, ast_t* typeparams, ast_t* typeargs, ast_t** avoid,
  ast_t** bounded_args_out, pass_opt_t* opt)
{
  ast_t* bounded = ast_dup(own);
  ast_t* b_typeargs = NULL;
  ast_t* b = ast_child(bounded);
  ast_t* d = ast_child(declared);
  bool check_written = has_alias_typeparams(orig_typeparams);

  for(ast_t* tp = ast_child(own); tp != NULL; tp = ast_sibling(tp))
  {
    bool grow_constraint = is_growing_constraint(ast_childidx(tp, 1), own);
    bool grow_written = false;

    if(!grow_constraint && check_written)
    {
      ast_t* raw = alias_written_for(tp, orig_typeparams, typeargs);
      grow_written = (raw != NULL) && is_growing_constraint(raw, own);
      ast_free_unattached(raw);
    }

    if(grow_constraint || grow_written)
    {
      if(b_typeargs == NULL)
        b_typeargs = bounded_typeargs(own, typeparams, typeargs, avoid, opt);

      if(grow_constraint)
      {
        ast_t* constraint = ast_childidx(b, 1);
        ast_replace(&constraint, reify(ast_childidx(d, 1), typeparams,
          b_typeargs, opt, true));
      }
    }

    b = ast_sibling(b);
    d = ast_sibling(d);
  }

  *bounded_args_out = b_typeargs;
  return bounded;
}

// Make a filled in method declare the copies that `typeargs` refers to.
static ast_t* declare_copies(ast_t* r_ast, ast_t* typeargs, pass_opt_t* opt)
{
  r_ast = reify(r_ast, ast_childidx(r_ast, 2), typeargs, opt, false);
  ast_t* arg = ast_child(typeargs);

  for(ast_t* tp = ast_child(ast_childidx(r_ast, 2)); tp != NULL;
    tp = ast_sibling(tp))
  {
    ast_setdata(tp, ast_data(arg));
    arg = ast_sibling(arg);
  }

  return r_ast;
}

// `this` is filled in before the type parameters, because a type argument can
// have a `this` of its own. But `thistype` can also name one of `typeparams`:
// in a method of `I[T: I[C]]`, a call on a `T` finds the method of `I[C]`. The
// `T` that takes the place of `this` has to stay. So this makes `r_ast` refer
// to copies of the type parameters, and returns a list of those to use in place
// of `typeparams`. The caller frees it. NULL if `typeparams` will do.
static ast_t* keep_thistype_apart(ast_t** r_ast, ast_t* typeparams,
  ast_t* typeargs, ast_t* thistype, pass_opt_t* opt)
{
  if((thistype == NULL) || (typeparams == NULL) ||
    !mentions_any(thistype, typeparams) || !type_contains_thistype(*r_ast))
    return NULL;

  ast_t* anchor = typeparam_source(ast_child(typeparams));
  program_push_suppress_cap_canon(anchor);

  ast_t* avoid[AVOID_COUNT] = {typeargs, thistype, NULL, NULL, NULL};
  ast_t* copies = typeparam_copies(typeparams, avoid, TYPEPARAM_COPY_STEP,
    NULL, NULL, NULL, opt);
  *r_ast = reify(*r_ast, typeparams, copies, opt, false);

  ast_t* apart = reify(typeparams, typeparams, copies, opt, true);
  ast_t* copy = ast_child(copies);

  for(ast_t* tp = ast_child(apart); tp != NULL; tp = ast_sibling(tp))
  {
    ast_setdata(tp, ast_data(copy));
    copy = ast_sibling(copy);
  }

  program_pop_suppress_cap_canon(anchor);
  return apart;
}

// Fill in `this` and the type arguments of the type. reify_receiver does the
// same steps for a method that has type parameters.
static ast_t* reify_type(ast_t* r_ast, ast_t* typeparams, ast_t* typeargs,
  ast_t* thistype, bool in_constraint, pass_opt_t* opt)
{
  ast_t* apart = keep_thistype_apart(&r_ast, typeparams, typeargs, thistype,
    opt);

  if(thistype != NULL)
    r_ast = viewpoint_replacethis(r_ast, thistype, false, opt);

  if(typeparams != NULL)
    r_ast = reify_impl(r_ast, (apart != NULL) ? apart : typeparams, typeargs,
      REIFY_ARROWS_REDUCE, false, NULL, false, true, in_constraint, opt,
      false);

  ast_free_unattached(apart);
  return r_ast;
}

// Fill in `r_ast`, a copy of a method, with the receiver's type arguments and
// `thistype`. The result declares no type parameter that `other` mentions. Sets
// `*renamed` if the result declares copies.
static ast_t* reify_receiver(ast_t* r_ast, ast_t* typeparams, ast_t* typeargs,
  ast_t* thistype, ast_t* other, bool* renamed, pass_opt_t* opt)
{
  *renamed = false;
  ast_t* own = ast_childidx(r_ast, 2);

  if(ast_id(own) == TK_NONE)
    return reify_type(r_ast, typeparams, typeargs, thistype, false, opt);

  bool need_canon = own_needs_canon(own);
  ast_t* avoid[AVOID_COUNT] = {typeargs, thistype, other, NULL, NULL};
  type_assume_outermost(TYPE_ASSUME_SUBTYPE, &avoid[3], &avoid[4]);

  if(avoided(avoid, own))
  {
    ast_t* anchor = typeparam_source(ast_child(own));
    bool defer_canon = need_canon && (typeparams != NULL) && (opt != NULL) &&
      (opt->program_pass >= PASS_REFER) &&
      !program_is_cap_canon_suppressed(anchor);

    if(defer_canon)
      program_push_suppress_cap_canon(anchor);

    r_ast = declare_copies(r_ast,
      typeparam_copies(own, avoid, TYPEPARAM_COPY_STEP, NULL, NULL, NULL, opt),
      opt);

    if(defer_canon)
      program_pop_suppress_cap_canon(anchor);
    *renamed = true;
  }

  ast_t* orig_typeparams = typeparams;
  ast_t* apart = keep_thistype_apart(&r_ast, typeparams, typeargs, thistype,
    opt);

  if(apart != NULL)
    typeparams = apart;

  if(thistype != NULL)
    r_ast = viewpoint_replacethis(r_ast, thistype, false, opt);

  if(typeparams == NULL)
    return r_ast;

  own = ast_childidx(r_ast, 2);

  // Only a type argument can bring in a copy from an earlier step.
  ast_t* declared = mentions_other_copy(typeargs, own) ? ast_dup(own) : NULL;

  r_ast = reify(r_ast, typeparams, typeargs, opt, false);
  own = ast_childidx(r_ast, 2);

  if(!has_source_constraints(own, orig_typeparams, typeargs) ||
    ((opt != NULL) && (opt->program_pass >= PASS_REFER) &&
      need_canon &&
      !program_is_cap_canon_suppressed(typeparam_source(ast_child(own)))))
  {
    ast_t* bounded = NULL;
    ast_t* b_typeargs = NULL;

    if(declared != NULL)
      bounded = bound_growing_constraints(own, declared, orig_typeparams,
        typeparams, typeargs, avoid, &b_typeargs, opt);

    r_ast = declare_copies(r_ast,
      typeparam_copies((bounded != NULL) ? bounded : own, avoid,
        TYPEPARAM_COPY_STEP, orig_typeparams, typeargs, b_typeargs, opt), opt);
    ast_free_unattached(b_typeargs);
    ast_free_unattached(bounded);
    *renamed = true;
  }

  ast_free_unattached(declared);
  ast_free_unattached(apart);
  return r_ast;
}

ast_t* reify_method_def(ast_t* ast, ast_t* typeparams, ast_t* typeargs,
  pass_opt_t* opt)
{
  return reify_method_def_apart(ast, typeparams, typeargs, NULL, opt);
}

ast_t* reify_method_def_apart(ast_t* ast, ast_t* typeparams, ast_t* typeargs,
  ast_t* other, pass_opt_t* opt)
{
  switch(ast_id(ast))
  {
    case TK_FUN:
    case TK_BE:
    case TK_NEW:
      break;

    default:
      pony_assert(false);
  }

  // Duplicate everything except the body and docstring (children 7-8).
  bool dup_child[9] = {true, true, true, true, true, true, true, false, false};
  ast_t* r_ast = ast_dup_partial(ast, dup_child, true, true, true);

  // The method's own type arguments replace its type parameters.
  if(typeparams == ast_childidx(ast, 2))
    return reify(r_ast, typeparams, typeargs, opt, false);

  bool renamed;
  return reify_receiver(r_ast, typeparams, typeargs, NULL, other, &renamed,
    opt);
}

ast_t* typeargs_naming_typeparams(ast_t* typeparams)
{
  BUILD(typeargs, typeparams, NODE(TK_TYPEARGS));

  for(ast_t* tp = ast_child(typeparams); tp != NULL; tp = ast_sibling(tp))
  {
    ast_t* id = ast_child(tp);
    BUILD(typearg, tp, NODE(TK_TYPEPARAMREF, TREE(id) NONE NONE));

    // A reified method's type parameters are copies, whose symbol table
    // still binds each name to the original parameter, which its signature
    // refers to.
    ast_t* def = ast_get(tp, ast_name(id));

    // Unless the method declares renamed copies (declare_copies): its
    // parameter's data is then the renamed copy, which is its own data and
    // in no tree, and its signature refers to that.
    ast_t* alpha = (ast_t*)ast_data(tp);
    if((alpha != NULL) && (alpha != tp) && (ast_data(alpha) == alpha) &&
      (ast_parent(alpha) == NULL))
      def = alpha;

    ast_setdata(typearg, def);
    typeparam_set_cap(typearg);
    ast_append(typeargs, typearg);
  }

  return typeargs;
}

deferred_reification_t* deferred_reify_new(ast_t* ast, ast_t* typeparams,
  ast_t* typeargs, ast_t* thistype)
{
  pony_assert(((typeparams != NULL) && (typeargs != NULL)) ||
    ((typeparams == NULL) && (typeargs == NULL)));

  deferred_reification_t* deferred = POOL_ALLOC(deferred_reification_t);

  deferred->ast = ast;
  deferred->type_typeparams = ast_dup(typeparams);
  deferred->type_typeargs = ast_dup(typeargs);
  deferred->thistype = ast_dup(thistype);
  deferred->method_typeparams = NULL;
  deferred->method_typeargs = NULL;
  deferred->all_typeparams = NULL;
  deferred->all_typeargs = NULL;
  deferred->others = NULL;
  deferred->joined = NULL;
  deferred->conflicts = NULL;
  deferred->had_conflict = false;

  return deferred;
}

static ast_t* append_lists(ast_t* a, ast_t* b)
{
  ast_t* list = ast_dup(a);

  for(ast_t* child = ast_child(b); child != NULL; child = ast_sibling(child))
    ast_append(list, child);

  return list;
}

void deferred_reify_add_method_typeparams(deferred_reification_t* deferred,
  ast_t* typeparams, ast_t* typeargs, pass_opt_t* opt)
{
  pony_assert((deferred->method_typeparams == NULL) &&
    (deferred->method_typeargs == NULL));
  pony_assert((deferred->all_typeparams == NULL) &&
    (deferred->all_typeargs == NULL));

  pony_assert(((typeparams != NULL) && (typeargs != NULL)) ||
    ((typeparams == NULL) && (typeargs == NULL)));

  if(typeparams == NULL)
    return;

  deferred_reify_changed(deferred);

  for(deferred_other_t* o = deferred->others; o != NULL; o = o->next)
    deferred_reify_add_method_typeparams(o->method,
      ast_childidx(o->method->ast, 2), typeargs, opt);

  ast_t* r_typeparams = ast_dup(typeparams);
  deferred->method_typeargs = ast_dup(typeargs);

  r_typeparams = reify_type(r_typeparams, deferred->type_typeparams,
    deferred->type_typeargs, deferred->thistype, false, opt);

  deferred->method_typeparams = r_typeparams;

  if(mentions_any(deferred->type_typeargs, typeparams))
  {
    deferred->all_typeparams = append_lists(deferred->type_typeparams,
      r_typeparams);
    deferred->all_typeargs = append_lists(deferred->type_typeargs, typeargs);
  }
}

// How many aliases inside each other may_have_isect looks into. Past that, it
// returns true, and the alias gets unfolded.
#define ISECT_MAX_ALIAS_DEPTH 8

// Whether `type`, or a member of a union in it, can be an intersection. For an
// alias, this looks at the type arguments and the body, and unfolds nothing. A
// type parameter gives false, so for the body of an alias, look at the type
// arguments too.
static bool may_have_isect(ast_t* type, int depth)
{
  switch(ast_id(type))
  {
    case TK_ISECTTYPE:
      return true;

    case TK_UNIONTYPE:
    case TK_ARROW:
      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      {
        if(may_have_isect(c, depth))
          return true;
      }
      return false;

    case TK_TYPEALIASREF:
    {
      ast_t* typeargs = ast_childidx(type, 1);

      for(ast_t* c = ast_child(typeargs); c != NULL; c = ast_sibling(c))
      {
        if(may_have_isect(c, depth))
          return true;
      }

      ast_t* body = typealias_body((ast_t*)ast_data(type));
      return (body == NULL) || (depth >= ISECT_MAX_ALIAS_DEPTH) ||
        may_have_isect(body, depth + 1);
    }

    default:
      return false;
  }
}

static bool is_one_type_ignoring_cap(ast_t* type, pass_opt_t* opt)
{
  ast_t* first = ast_child(type);

  for(ast_t* m = ast_sibling(first); m != NULL; m = ast_sibling(m))
  {
    if(!is_subtype_ignore_cap(m, first, NULL, opt) ||
      !is_subtype_ignore_cap(first, m, NULL, opt))
      return false;
  }

  return true;
}

// A viewpoint through a union applies to each member of an intersection: with
// `(M ref | M val)` for `T`, `T->(A ref & B ref)` is
// `((A ref | A val) & (B ref | B val))`. The union of intersections for that,
// `((A ref & B ref) | (A val & B val))`, or NULL if `isect` isn't such a type.
// The caller frees it.
static ast_t* union_of_viewed_isects(ast_t* isect, pass_opt_t* opt)
{
  // The union that each member is, without the aliases and the unions in it.
  ast_t* unions = ast_from(isect, TK_ISECTTYPE);

  for(ast_t* c = ast_child(isect); c != NULL; c = ast_sibling(c))
    ast_append(unions, type_union_members(c));

  size_t count = ast_childcount(ast_child(unions));
  bool viewed = count > 1;

  for(ast_t* u = ast_child(unions); viewed && (u != NULL); u = ast_sibling(u))
    viewed = (ast_childcount(u) == count) && is_one_type_ignoring_cap(u, opt);

  ast_t* result = NULL;

  if(viewed)
  {
    result = ast_from(isect, TK_UNIONTYPE);

    for(size_t i = 0; i < count; i++)
    {
      ast_t* member = ast_from(isect, TK_ISECTTYPE);

      for(ast_t* u = ast_child(unions); u != NULL; u = ast_sibling(u))
        ast_append(member, ast_childidx(u, i));

      ast_append(result, member);
    }

    if(!isect_types_valid_outside_typeargs(result, opt))
    {
      ast_free_unattached(result);
      result = NULL;
    }
  }

  ast_free_unattached(unions);
  return result;
}

// The inherited body of a trait's method can have the intersection of a type
// parameter and what an iftype condition says about it as the type of an
// expression. preserve_narrowed_constraint in traits.c makes it, with the type
// parameter first. With a machine word or a tuple as the type argument, a value
// of that intersection would be boxed, and a value of the type argument isn't.
// With a class, code generation can't make an object of the intersection. The
// branch only runs if the type argument meets the condition, so use the type
// argument, even if it isn't a subtype of the condition: `U64 val` meets
// `Any #any`. With a trait or an interface, the condition can have another
// capability, such as `#any`, and a match on the value then depends on a
// capability that the value doesn't have. An intersection that code can
// declare stays, whatever is in the type arguments of its members.
//
// A viewpoint through an intersection also makes one: with `(M ref & Any ref)`
// for `T`, `T->C ref` is `(C ref & C ref)`. An alias for such an intersection,
// or for a union with one, is replaced by the changed type. Other aliases stay.
//
// Returns whether the type changed.
static bool use_narrowed_typeargs(ast_t** astp, pass_opt_t* opt)
{
  ast_t* ast = *astp;

  if(ast_id(ast) == TK_TYPEALIASREF)
  {
    // Without type arguments, an alias names a type that code can declare.
    if((ast_child(ast_childidx(ast, 1)) == NULL) || !may_have_isect(ast, 0))
      return false;

    ast_t* unfolded = typealias_unfold(ast);
    pony_assert(unfolded != NULL);

    if(!use_narrowed_typeargs(&unfolded, opt))
    {
      ast_free_unattached(unfolded);
      return false;
    }

    ast_replace(astp, unfolded);
    return true;
  }

  if((ast_id(ast) != TK_UNIONTYPE) && (ast_id(ast) != TK_ISECTTYPE))
    return false;

  bool changed = false;

  size_t count = ast_childcount(ast);
  ast_t** before = (ast_t**)ponyint_pool_alloc_size(count * sizeof(ast_t*));
  size_t i = 0;

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    before[i++] = child;

    if(use_narrowed_typeargs(&child, opt))
      changed = true;
  }

  if(ast_id(ast) == TK_UNIONTYPE)
  {
    // The type argument can repeat a member, or be a union itself.
    flatten_substituted(astp, before, count, NULL);
  } else {
    ast_t* replacement = union_of_viewed_isects(ast, opt);

    if((replacement == NULL) && !isect_types_valid_outside_typeargs(ast, opt))
      replacement = ast_dup(ast_child(ast));

    if(replacement != NULL)
    {
      ast_replace(astp, replacement);
      changed = true;
    }
  }

  ponyint_pool_free_size(count * sizeof(ast_t*), before);
  return changed;
}

static ast_t* deferred_reify_keep_isects_impl(deferred_reification_t* deferred,
  ast_t* ast, bool root_in_constraint, pass_opt_t* opt)
{
  bool in_constraint = root_in_constraint || type_in_constraint_position(ast);
  ast_t* r_ast = ast_dup(ast);

  // Replace both lists at once. A second reify would also replace the method's
  // type parameters that the type's arguments put in.
  if(deferred->all_typeparams != NULL)
    return reify_type(r_ast, deferred->all_typeparams, deferred->all_typeargs,
      deferred->thistype, in_constraint, opt);

  r_ast = reify_type(r_ast, deferred->type_typeparams,
    deferred->type_typeargs, deferred->thistype, in_constraint, opt);

  if(deferred->method_typeparams != NULL)
    r_ast = reify_impl(r_ast, deferred->method_typeparams,
      deferred->method_typeargs, REIFY_ARROWS_REDUCE, false, NULL, false, true,
      in_constraint, opt, false);

  return r_ast;
}

ast_t* deferred_reify_keep_isects(deferred_reification_t* deferred, ast_t* ast,
  pass_opt_t* opt)
{
  return deferred_reify_keep_isects_impl(deferred, ast, false, opt);
}

ast_t* deferred_reify_constraint(deferred_reification_t* deferred, ast_t* ast,
  pass_opt_t* opt)
{
  return deferred_reify_keep_isects_impl(deferred, ast, true, opt);
}

// How many aliases inside each other may_be_one_word and may_be_one_tuple look
// into. Past that, they return true, and the alias gets unfolded.
#define STORAGE_MAX_ALIAS_DEPTH 8

bool is_word_or_none(ast_t* type)
{
  return is_machine_word(type) || is_none(type);
}

// False only if `type` can't be one machine word or None, whatever the type
// arguments of the aliases around it are. This unfolds nothing.
static bool may_be_one_word(ast_t* type, int depth)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
      return is_word_or_none(type);

    case TK_UNIONTYPE:
      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      {
        if(!may_be_one_word(c, depth))
          return false;
      }
      return true;

    case TK_TYPEALIASREF:
    {
      ast_t* body = typealias_body((ast_t*)ast_data(type));
      return (body == NULL) || (depth >= STORAGE_MAX_ALIAS_DEPTH) ||
        may_be_one_word(body, depth + 1);
    }

    case TK_TYPEPARAMREF:
    case TK_ARROW:
      return true;

    default:
      return false;
  }
}

// Whether each member of `type` is one machine word or None, with any
// capability. It's `*word`, a copy of the first one with the capability `val`.
// No member's own capability fits all of them, and code can't write to either.
static bool find_one_word(ast_t* type, ast_t** word)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
      if(!is_word_or_none(type))
        return false;

      if(*word == NULL)
        *word = replace_cap_and_ephemeral(type, TK_VAL, TK_NONE);

      return ast_data(type) == ast_data(*word);

    case TK_UNIONTYPE:
      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      {
        if(!find_one_word(c, word))
          return false;
      }
      return true;

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);
      pony_assert(unfolded != NULL);
      bool found = find_one_word(unfolded, word);
      ast_free_unattached(unfolded);
      return found;
    }

    default:
      return false;
  }
}

ast_t* type_one_word_or_none(ast_t* type)
{
  if((ast_id(type) == TK_NOMINAL) || !may_be_one_word(type, 0))
    return NULL;

  ast_t* word = NULL;

  if(find_one_word(type, &word))
    return word;

  ast_free_unattached(word);
  return NULL;
}

// False only if `type` can't be one tuple, whatever the type arguments of the
// aliases around it are. This unfolds nothing.
static bool may_be_one_tuple(ast_t* type, int depth)
{
  switch(ast_id(type))
  {
    case TK_TUPLETYPE:
    case TK_TYPEPARAMREF:
    case TK_ARROW:
      return true;

    case TK_UNIONTYPE:
      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      {
        if(!may_be_one_tuple(c, depth))
          return false;
      }
      return true;

    case TK_TYPEALIASREF:
    {
      ast_t* body = typealias_body((ast_t*)ast_data(type));
      return (body == NULL) || (depth >= STORAGE_MAX_ALIAS_DEPTH) ||
        may_be_one_tuple(body, depth + 1);
    }

    default:
      return false;
  }
}

// Appends a copy of each member of `type` to `members`. The members of a member
// that is a union, or an alias of one, take its place.
static void append_members(ast_t* members, ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
        append_members(members, c);
      break;

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);
      pony_assert(unfolded != NULL);
      append_members(members, unfolded);
      ast_free_unattached(unfolded);
      break;
    }

    default:
      ast_append(members, ast_dup(type));
      break;
  }
}

bool type_includes(ast_t* super, ast_t* sub, bool* no_answer, pass_opt_t* opt)
{
  return is_subtype_ignore_cap_and_eph_noting_guard(sub, super, no_answer, opt);
}

// The tuple in `members`, a union, that includes every other member, or NULL if
// there's none. Sets `undecided` if there's none only because a subtype check
// stopped without an answer (see is_subtype_noting_guard).
static ast_t* find_widest_tuple(ast_t* members, bool* undecided,
  pass_opt_t* opt)
{
  *undecided = false;

  for(ast_t* m = ast_child(members); m != NULL; m = ast_sibling(m))
  {
    if(ast_id(m) != TK_TUPLETYPE)
      return NULL;
  }

  for(ast_t* m = ast_child(members); m != NULL; m = ast_sibling(m))
  {
    bool widest = true;
    bool stopped = false;

    for(ast_t* c = ast_child(members); widest && (c != NULL);
      c = ast_sibling(c))
    {
      bool no_answer = false;

      if((c != m) && !type_includes(m, c, &no_answer, opt))
      {
        widest = no_answer;
        stopped = true;
      }
    }

    if(widest && !stopped)
    {
      *undecided = false;
      return m;
    }

    if(widest)
      *undecided = true;
  }

  return NULL;
}

// Whether `type` is a struct or a bare type, or an alias of one. Those can't be
// in a union, because their values have no descriptor.
static bool is_never_in_union(ast_t* type, pass_opt_t* opt)
{
  if(ast_id(type) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(type);
    pony_assert(unfolded != NULL);
    bool never = is_never_in_union(unfolded, opt);
    ast_free_unattached(unfolded);
    return never;
  }

  return (ast_id(type) == TK_NOMINAL) &&
    ((ast_id((ast_t*)ast_data(type)) == TK_STRUCT) || is_bare(type, opt));
}

// Adds each member of `type` that isn't in the union `element` yet.
static void add_element(ast_t* element, ast_t* type)
{
  ast_t* members = ast_from(type, TK_UNIONTYPE);
  append_members(members, type);
  ast_t* m;

  while((m = ast_pop(members)) != NULL)
  {
    bool found = false;

    for(ast_t* c = ast_child(element); !found && (c != NULL);
      c = ast_sibling(c))
      found = type_written_same(c, m);

    if(found)
      ast_free_unattached(m);
    else
      ast_append(element, m);
  }

  ast_free_unattached(members);
}

// The element at `index` of the tuple that the union `members` is stored as.
// `widest` is the member that includes all others.
static ast_t* stored_element(ast_t* members, ast_t* widest, size_t index,
  pass_opt_t* opt)
{
  ast_t* type = ast_childidx(widest, index);

  // A struct or a bare lambda. The type in the widest member stores all of
  // them.
  for(ast_t* m = ast_child(members); m != NULL; m = ast_sibling(m))
  {
    if(is_never_in_union(ast_childidx(m, index), opt))
      return ast_dup(type);
  }

  ast_t* element = ast_from(type, TK_UNIONTYPE);
  add_element(element, type);

  for(ast_t* m = ast_child(members); m != NULL; m = ast_sibling(m))
  {
    if(m != widest)
      add_element(element, ast_childidx(m, index));
  }

  if(ast_childcount(element) > 1)
    return element;

  ast_t* only = ast_pop(element);
  ast_free_unattached(element);
  return only;
}

// The type checker treats a union of tuples as equivalent to one of the tuples
// if the others are subtypes of it, and a value can go from Array[T] to
// Array[U] if T and U are equivalent. So such a union has to be stored like
// that tuple.
//
// All types that share a reach type, and all that are equivalent, have to be
// stored in the same way. A viewpoint or a `!` can change the capability of an
// element and make a member a subtype of another one. So neither the capability
// of an element nor its ^ counts here (see type_includes). A ^ can still make a
// difference, for example through a `!` in the signature of a method.
//
// Returns the tuple that `type`, a union, is stored as, or NULL if it's stored
// as a pointer.
static ast_t* union_stored_as_tuple(ast_t* type, pass_opt_t* opt)
{
  if(!may_be_one_tuple(type, 0))
    return NULL;

  ast_t* members = ast_from(type, TK_UNIONTYPE);
  append_members(members, type);
  bool undecided;
  ast_t* widest = find_widest_tuple(members, &undecided, opt);

  if(widest == NULL)
  {
    ast_free_unattached(members);
    return NULL;
  }

  ast_t* tuple = ast_from(type, TK_TUPLETYPE);
  size_t count = ast_childcount(widest);

  for(size_t i = 0; i < count; i++)
    ast_append(tuple, stored_element(members, widest, i, opt));

  ast_set_scope(members, NULL);
  ast_settype(tuple, members);
  return tuple;
}

bool type_storage_undecided(ast_t* type, pass_opt_t* opt)
{
  if((ast_id(type) != TK_UNIONTYPE) || !may_be_one_tuple(type, 0))
    return false;

  ast_t* members = type_union_members(type);
  bool undecided;
  find_widest_tuple(members, &undecided, opt);
  ast_free_unattached(members);
  return undecided;
}

void type_storage_undecided_error(errorframe_t* frame, ast_t* at, ast_t* type,
  pass_opt_t* opt)
{
  ast_error_frame(frame, at,
    "can't compile this type: the compiler can't decide whether one of the "
    "tuples in the union includes all the others, and that decides how a "
    "value is stored");
  ast_error_frame(frame, at, "the type is %s",
    ast_print_type(type, opt->strtab));
  ast_error_frame(frame, at, "if a type in one tuple has to fit an interface "
    "in the other, it can help to list the interface after 'is' in the type's "
    "definition. Otherwise, use a class in place of one of the tuples");
}

ast_t* type_union_members(ast_t* type)
{
  ast_t* members = ast_from(type, TK_UNIONTYPE);
  append_members(members, type);
  ast_set_scope(members, NULL);
  return members;
}

ast_t* type_stored_union(ast_t* type)
{
  return (ast_id(type) == TK_TUPLETYPE) ? ast_type(type) : NULL;
}

static bool has_stored_union(ast_t* type)
{
  if(type_stored_union(type) != NULL)
    return true;

  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      {
        if(has_stored_union(c))
          return true;
      }
      return false;

    default:
      return false;
  }
}

static ast_t* restore_unions(ast_t* type)
{
  ast_t* stored = type_stored_union(type);

  if(stored != NULL)
    type = stored;
  else if(!has_stored_union(type))
    return ast_dup(type);

  ast_t* restored = ast_from(type, ast_id(type));

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
  {
    ast_t* child = restore_unions(c);

    if((ast_id(type) == TK_UNIONTYPE) && (ast_id(child) == TK_UNIONTYPE))
    {
      append_members(restored, child);
      ast_free_unattached(child);
    } else {
      ast_append(restored, child);
    }
  }

  return restored;
}

ast_t* type_without_storage(ast_t* type)
{
  return has_stored_union(type) ? restore_unions(type) : NULL;
}

// Whether type_use_storage can change `type`, whatever the type arguments of
// the aliases around it are. This unfolds nothing.
static bool may_change_storage(ast_t* type, int depth)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
      if(may_be_one_word(type, depth) || may_be_one_tuple(type, depth))
        return true;
      // fallthrough

    case TK_TUPLETYPE:
      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      {
        if(may_change_storage(c, depth))
          return true;
      }
      return false;

    case TK_TYPEALIASREF:
    {
      ast_t* body = typealias_body((ast_t*)ast_data(type));
      return (body == NULL) || (depth >= STORAGE_MAX_ALIAS_DEPTH) ||
        may_change_storage(body, depth + 1);
    }

    case TK_TYPEPARAMREF:
    case TK_ARROW:
      // Inside the body of an alias, a type argument can be any type.
      return depth > 0;

    default:
      return false;
  }
}

// Whether a member of `type`, a union that is stored as a pointer, is a union
// that would be stored as a tuple by itself, or for which that's undecided.
static bool has_union_stored_as_tuple(ast_t* type, pass_opt_t* opt)
{
  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
  {
    if((ast_id(c) != TK_TYPEALIASREF) && (ast_id(c) != TK_UNIONTYPE))
      continue;

    ast_t* members = type_union_members(c);
    bool undecided = false;
    bool found = may_be_one_tuple(members, 0) &&
      ((find_widest_tuple(members, &undecided, opt) != NULL) || undecided);
    ast_free_unattached(members);

    if(found)
      return true;
  }

  return false;
}

static bool use_storage(ast_t** astp, pass_opt_t* opt)
{
  ast_t* ast = *astp;

  if(!may_change_storage(ast, 0))
    return false;

  ast_t* word = type_one_word_or_none(ast);

  if(word != NULL)
  {
    ast_replace(astp, word);
    return true;
  }

  if(ast_id(ast) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(ast);
    pony_assert(unfolded != NULL);

    if(!use_storage(&unfolded, opt))
    {
      ast_free_unattached(unfolded);
      return false;
    }

    ast_replace(astp, unfolded);
    return true;
  }

  bool changed = false;

  if(ast_id(ast) == TK_UNIONTYPE)
  {
    ast_t* stored = union_stored_as_tuple(ast, opt);

    if((stored == NULL) && has_union_stored_as_tuple(ast, opt))
    {
      stored = ast_from(ast, TK_UNIONTYPE);
      append_members(stored, ast);
    }

    if(stored != NULL)
    {
      ast_replace(astp, stored);
      ast = *astp;
      changed = true;
    }
  }

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    if(use_storage(&child, opt))
      changed = true;
  }

  return changed;
}

void type_use_storage(ast_t** astp, pass_opt_t* opt)
{
  use_storage(astp, opt);
}

ast_t* type_with_storage(ast_t* type, pass_opt_t* opt)
{
  if(!may_change_storage(type, 0))
    return NULL;

  ast_t* copy = ast_dup(type);

  if(use_storage(&copy, opt))
    return copy;

  ast_free_unattached(copy);
  return NULL;
}

ast_t* deferred_reify_for_check(deferred_reification_t* deferred, ast_t* ast,
  pass_opt_t* opt)
{
  ast_t* r_ast = deferred_reify_keep_isects(deferred, ast, opt);
  use_narrowed_typeargs(&r_ast, opt);
  return r_ast;
}

ast_t* deferred_reify(deferred_reification_t* deferred, ast_t* ast,
  pass_opt_t* opt)
{
  ast_t* r_ast = deferred_reify_for_check(deferred, ast, opt);
  type_use_storage(&r_ast, opt);
  return r_ast;
}

// Whether a call can have a value of `type`, the type of a parameter or a
// result.
static bool is_value_type(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_NONE:
    case TK_DONTCARETYPE:
    case TK_ERRORTYPE:
      return false;

    default:
      return true;
  }
}

// A signature has a type for its result, and then for each parameter.
static size_t type_count(ast_t* method)
{
  return ast_childcount(ast_childidx(method, 3)) + 1;
}

static ast_t* type_at(ast_t* signature, size_t index)
{
  if(index == 0)
    return ast_childidx(signature, 4);

  return ast_childidx(ast_childidx(ast_childidx(signature, 3), index - 1), 1);
}

static token_id* conflicts_alloc(size_t count)
{
  token_id* conflicts = (token_id*)ponyint_pool_alloc_size(
    count * sizeof(token_id));

  for(size_t i = 0; i < count; i++)
    conflicts[i] = TK_NONE;

  return conflicts;
}

static void conflicts_free(token_id* conflicts, size_t count)
{
  if(conflicts != NULL)
    ponyint_pool_free_size(count * sizeof(token_id), conflicts);
}

// `signature` with the type parameters of `to`, another method with as many.
static ast_t* with_typeparams_of(ast_t* signature, ast_t* to, pass_opt_t* opt)
{
  ast_t* typeparams = ast_childidx(signature, 2);

  if(ast_id(typeparams) == TK_NONE)
    return ast_dup(signature);

  ast_t* typeargs = typeargs_naming_typeparams(ast_childidx(to, 2));

  // If `to` has a guard, the names in its scope are for the type parameters as
  // the guard narrows them. A signature has the declared ones (see
  // reify_one_method_def), so name those.
  for(ast_t* arg = ast_child(typeargs); arg != NULL; arg = ast_sibling(arg))
  {
    ast_t* def = (ast_t*)ast_data(arg);

    if(typeparam_origin(def) != NULL)
    {
      ast_setdata(arg, typeparam_root(def));
      typeparam_set_cap(arg);
    }
  }

  ast_t* renamed = reify_method_def(signature, typeparams, typeargs, opt);
  ast_free_unattached(typeargs);
  return renamed;
}

// How to join the types at index `i` of the signatures of the members of
// a union or an intersection. Index 0 is the result.
static token_id join_kind(token_id members_of, size_t i)
{
  if(i == 0)
    return members_of;

  return (members_of == TK_UNIONTYPE) ? TK_ISECTTYPE : TK_UNIONTYPE;
}

// Whether the result `type` includes `other` in a union, or is included in it
// in an intersection, and not the other way around.
static bool result_is_enough(ast_t* type, ast_t* other, token_id id,
  pass_opt_t* opt)
{
  ast_t* sub = (id == TK_UNIONTYPE) ? other : type;
  ast_t* super = (id == TK_UNIONTYPE) ? type : other;
  return is_subtype(sub, super, NULL, opt) &&
    !types_are_equivalent(type, other, opt);
}

// Adds `type`, or each of its members if it's an intersection, to `isect`,
// without the ones that are there already.
static void append_isect_members(ast_t* isect, ast_t* type)
{
  if(ast_id(type) == TK_ISECTTYPE)
  {
    for(ast_t* child = ast_child(type); child != NULL;
      child = ast_sibling(child))
      append_isect_members(isect, child);

    return;
  }

  for(ast_t* child = ast_child(isect); child != NULL;
    child = ast_sibling(child))
  {
    if(type_same_tree(child, type))
      return;
  }

  ast_append(isect, ast_dup(type));
}

static ast_t* reify_one_method_def(deferred_reification_t* deferred, ast_t* ast,
  ast_t* other, pass_opt_t* opt);
static ast_t* joined_signature(deferred_reification_t* deferred,
  deferred_other_t* end, ast_t* other, const size_t* only, token_id** conflicts,
  pass_opt_t* opt);

static void join_others(deferred_reification_t* deferred, pass_opt_t* opt);

typedef enum
{
  // No value has both types.
  BRANCH_NEVER,
  BRANCH_AGREES,
  BRANCH_DIFFERS
} branch_t;

// Pairs each type parameter that `open` names with the part of `type` in its
// place. The first pair for a type parameter counts.
static void bind_typeparams(ast_t* open, ast_t* type, ast_t* typeparams,
  ast_t* typeargs)
{
  if(ast_id(open) == TK_TYPEPARAMREF)
  {
    ast_t* def = typeparam_root((ast_t*)ast_data(open));

    for(ast_t* p = ast_child(typeparams); p != NULL; p = ast_sibling(p))
    {
      if(typeparam_root((ast_t*)ast_data(p)) == def)
        return;
    }

    ast_t* param = ast_dup(def);
    ast_setdata(param, def);
    ast_append(typeparams, param);
    ast_append(typeargs, ast_dup(type));
    return;
  }

  if((ast_id(open) != ast_id(type)) || ((ast_id(open) != TK_TUPLETYPE) &&
    ((ast_id(open) != TK_NOMINAL) || (ast_data(open) != ast_data(type)))))
    return;

  if(ast_id(open) == TK_NOMINAL)
  {
    open = ast_childidx(open, 2);
    type = ast_childidx(type, 2);
  }

  ast_t* t = ast_child(type);

  for(ast_t* o = ast_child(open); (o != NULL) && (t != NULL);
    o = ast_sibling(o))
  {
    bind_typeparams(o, t, typeparams, typeargs);
    t = ast_sibling(t);
  }
}

// Whether a value can have both a trait with the type arguments `open` and the
// same trait with `args`, and then whether `type` is a subtype of the result
// `open_type`.
// Type arguments are invariant, so the type parameters in `open` can only stand
// for one type each.
static branch_t solve_branch(ast_t* open, ast_t* args, ast_t* open_type,
  ast_t* type, pass_opt_t* opt)
{
  ast_t* typeparams = ast_from(open, TK_TYPEPARAMS);
  ast_t* typeargs = ast_from(open, TK_TYPEARGS);
  ast_t* arg = ast_child(args);

  for(ast_t* o = ast_child(open); (o != NULL) && (arg != NULL);
    o = ast_sibling(o))
  {
    bind_typeparams(o, arg, typeparams, typeargs);
    arg = ast_sibling(arg);
  }

  branch_t result = BRANCH_AGREES;
  arg = ast_child(args);

  for(ast_t* o = ast_child(open); (o != NULL) && (arg != NULL) &&
    (result != BRANCH_NEVER); o = ast_sibling(o))
  {
    ast_t* r = reify(o, typeparams, typeargs, opt, true);

    if(!is_eqtype_exact(r, arg, NULL, opt))
    {
      result = (is_concrete_nominal(r) && is_concrete_nominal(arg) &&
        (ast_data(r) != ast_data(arg))) ? BRANCH_NEVER : BRANCH_DIFFERS;
    }

    ast_free_unattached(r);
    arg = ast_sibling(arg);
  }

  if(result == BRANCH_AGREES)
  {
    ast_t* r = reify(open_type, typeparams, typeargs, opt, true);

    if(!is_subtype(type, r, NULL, opt))
      result = BRANCH_DIFFERS;

    ast_free_unattached(r);
  }

  ast_free_unattached(typeparams);
  ast_free_unattached(typeargs);
  return result;
}

// solve_branch for each way that `def` with `args` provides `trait`.
static branch_t solve_provided(ast_t* def, ast_t* args, ast_t* trait,
  ast_t* open, ast_t* open_type, ast_t* type, pass_opt_t* opt)
{
  if(def == trait)
    return solve_branch(open, args, open_type, type, opt);

  branch_t result = BRANCH_NEVER;

  for(ast_t* child = ast_child(ast_childidx(def, 3)); (child != NULL) &&
    (result != BRANCH_DIFFERS); child = ast_sibling(child))
  {
    if(ast_id(child) != TK_NOMINAL)
      return BRANCH_DIFFERS;

    ast_t* r_child = (ast_id(args) == TK_NONE) ? child :
      reify(child, ast_childidx(def, 1), args, opt, true);
    branch_t branch = solve_provided((ast_t*)ast_data(r_child),
      ast_childidx(r_child, 2), trait, open, open_type, type, opt);

    if(branch != BRANCH_NEVER)
      result = branch;

    if(r_child != child)
      ast_free_unattached(r_child);
  }

  return result;
}

// Combines the results of two branches of a union.
static branch_t both_branches(branch_t a, branch_t b)
{
  if((a == BRANCH_DIFFERS) || (b == BRANCH_DIFFERS))
    return BRANCH_DIFFERS;

  return (a == BRANCH_NEVER) ? b : a;
}

// Like solve_branch, for a method of an interface, when `typeparam` is the type
// parameter that the call is on. In the branch for the class of `method`, the
// type parameter stands for that class with the same type arguments, and with
// each capability that `constraint`, a part of the type parameter's constraint,
// has it with. A branch where a check has no answer isn't left out.
static branch_t solve_interface(ast_t* typeparam, ast_t* constraint,
  deferred_reification_t* open, ast_t* open_type,
  deferred_reification_t* method, ast_t* type, pass_opt_t* opt)
{
  switch(ast_id(constraint))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      branch_t result = BRANCH_NEVER;

      for(ast_t* child = ast_child(constraint); child != NULL;
        child = ast_sibling(child))
        result = both_branches(result, solve_interface(typeparam, child, open,
          open_type, method, type, opt));

      return result;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(constraint);

      if(unfolded == NULL)
        return BRANCH_DIFFERS;

      branch_t result = solve_interface(typeparam, unfolded, open, open_type,
        method, type, opt);
      ast_free_unattached(unfolded);
      return result;
    }

    case TK_TYPEPARAMREF:
    {
      ast_t* upper = typeparam_constraint(constraint);
      return (upper != NULL) ? solve_interface(typeparam, upper, open,
        open_type, method, type, opt) : BRANCH_DIFFERS;
    }

    case TK_NOMINAL:
      break;

    default:
      return BRANCH_DIFFERS;
  }

  if((ast_t*)ast_data(constraint) != method_entity(method->ast))
    return BRANCH_NEVER;

  ast_t* arg = (method->type_typeargs == NULL) ? NULL :
    ast_child(method->type_typeargs);

  for(ast_t* c_arg = ast_child(ast_childidx(constraint, 2));
    (c_arg != NULL) && (arg != NULL); c_arg = ast_sibling(c_arg))
  {
    bool stopped;

    if(!is_eqtype_exact_noting_guard(c_arg, arg, &stopped, opt))
      return stopped ? BRANCH_DIFFERS : BRANCH_NEVER;

    arg = ast_sibling(arg);
  }

  ast_t* def = (ast_t*)ast_data(typeparam);
  ast_t* typeparams = ast_from(def, TK_TYPEPARAMS);
  ast_append(typeparams, ast_dup(def));
  ast_t* typeargs = ast_from(def, TK_TYPEARGS);
  ast_append(typeargs, ast_dup(constraint));

  // Without the copies, these would take the types if they have no parent.
  BUILD(interface, open->ast,
    NODE(TK_NOMINAL, NONE TREE(ast_dup(ast_child(method_entity(open->ast))))
      TREE(ast_dup(open->type_typeargs)) NODE(TK_BOX) NONE));
  ast_setdata(interface, method_entity(open->ast));
  ast_t* r_interface = reify(interface, typeparams, typeargs, opt, true);
  branch_t result = BRANCH_NEVER;
  bool stopped;

  if(!is_subtype_ignore_cap_noting_guard(constraint, r_interface, &stopped,
    opt))
  {
    if(stopped)
      result = BRANCH_DIFFERS;
  } else {
    ast_t* r = reify(open_type, typeparams, typeargs, opt, true);
    ast_t* r_type = reify(type, typeparams, typeargs, opt, true);
    result = is_subtype(r_type, r, NULL, opt) ? BRANCH_AGREES :
      BRANCH_DIFFERS;
    ast_free_unattached(r);
    ast_free_unattached(r_type);
  }

  ast_free_unattached(r_interface);
  ast_free_unattached(interface);
  ast_free_unattached(typeparams);
  ast_free_unattached(typeargs);
  return result;
}

// Whether the result of each method that `method` is joined from is a subtype
// of `open_type`, the result of `open`, a method of a trait or an interface,
// for a value that has both types. Leaves out `end` and the others after it.
static branch_t solve_branches(deferred_reification_t* open, ast_t* open_type,
  deferred_reification_t* method, deferred_other_t* end, ast_t* signature,
  pass_opt_t* opt)
{
  ast_t* def = method_entity(method->ast);
  branch_t result = BRANCH_DIFFERS;

  if((ast_id(def) != TK_TRAIT) && (ast_id(def) != TK_INTERFACE))
  {
    ast_t* none = ast_from(def, TK_NONE);
    ast_t* own = reify_one_method_def(method, method->ast, NULL, opt);
    ast_t* renamed = with_typeparams_of(own, signature, opt);

    if(ast_id(method_entity(open->ast)) == TK_TRAIT)
      result = solve_provided(def,
        (method->type_typeargs != NULL) ? method->type_typeargs : none,
        method_entity(open->ast), open->type_typeargs, open_type,
        ast_childidx(renamed, 4), opt);
    else if((open->thistype != NULL) &&
      (ast_id(open->thistype) == TK_TYPEPARAMREF) &&
      (typeparam_constraint(open->thistype) != NULL))
      result = solve_interface(open->thistype,
        typeparam_constraint(open->thistype), open, open_type, method,
        ast_childidx(renamed, 4), opt);

    ast_free_unattached(renamed);
    ast_free_unattached(own);
    ast_free_unattached(none);
  }

  for(deferred_other_t* o = method->others; (o != end) &&
    (result != BRANCH_DIFFERS); o = o->next)
  {
    result = both_branches(result, solve_branches(open, open_type, o->method,
      NULL, signature, opt));
  }

  return result;
}

// Whether `type`, a result that names type parameters, holds each result of
// `other` too. `T: (Integer[T] & Int)` has a branch for each type in Int. In
// the one for U8, only U8 can be the T of Integer[T], so a T result is a U8
// there.
//
// `type` is from a type that every value has, so it's right in a branch that is
// left out too: P and Q can both be no Boxed[P] and no Boxed[Q], and (P | Q) a
// Boxed[(P | Q)].
static bool branches_give(ast_t* type, deferred_reification_t* method,
  deferred_other_t* end, deferred_reification_t* other,
  deferred_other_t* other_end, ast_t* signature, pass_opt_t* opt)
{
  token_id kind = ast_id(method_entity(method->ast));

  if(((kind == TK_TRAIT) || (kind == TK_INTERFACE)) &&
    (method->type_typeargs != NULL) &&
    (ast_id(method->type_typeargs) == TK_TYPEARGS))
  {
    ast_t* own = reify_one_method_def(method, method->ast, NULL, opt);
    ast_t* renamed = with_typeparams_of(own, signature, opt);
    bool same = type_same_tree(ast_childidx(renamed, 4), type);
    ast_free_unattached(renamed);
    ast_free_unattached(own);

    if(same && (solve_branches(method, type, other, other_end, signature,
      opt) != BRANCH_DIFFERS))
      return true;
  }

  for(deferred_other_t* o = method->others; o != end; o = o->next)
  {
    if(branches_give(type, o->method, NULL, other, other_end, signature, opt))
      return true;
  }

  return false;
}

// How many capabilities a receiver can't have for a method that needs `cap`.
static int cap_strictness(token_id cap)
{
  switch(cap)
  {
    case TK_ISO: return 4;
    case TK_TRN: return 3;
    case TK_REF:
    case TK_VAL: return 2;
    case TK_BOX: return 1;
    default: return 0;
  }
}

// Joins the kind of `other` and its capability into `signature`.
// A receiver that satisfies the result satisfies both methods for a union. In
// an intersection, only methods that the receiver satisfies count, so the
// result is the capability that is easier to satisfy.
static bool join_receivers(ast_t* signature, ast_t* other, token_id members_of)
{
  bool differ = false;

  if((ast_id(signature) == TK_BE) && (ast_id(other) == TK_FUN))
  {
    ast_setid(signature, TK_FUN);
    differ = true;
  }

  ast_t* cap = ast_child(signature);
  token_id from = ast_id(cap);
  token_id o_cap = ast_id(ast_child(other));
  bool is_new = ast_id(signature) == TK_NEW;

  if((!is_new && (ast_id(signature) != TK_FUN)) || (from == TK_AT) ||
    (o_cap == TK_AT) || (from == o_cap))
    return differ;

  int strict = cap_strictness(from);
  int o_strict = cap_strictness(o_cap);
  token_id to = from;

  if(is_new)
  {
    // The capability of a constructor is that of its result. No constructor
    // gives both a ref and a val, but the order of the members can't decide.
    if(strict == o_strict)
      to = (members_of == TK_UNIONTYPE) ? TK_BOX : TK_TRN;
    else if((strict > o_strict) == (members_of == TK_UNIONTYPE))
      to = o_cap;
  } else if(strict == o_strict) {
    // One of them is ref and the other is val. A trn^ satisfies both.
    if(members_of == TK_UNIONTYPE)
      to = TK_TRN;
  } else if((strict < o_strict) == (members_of == TK_UNIONTYPE)) {
    to = o_cap;
  }

  if(to == from)
    return differ;

  ast_setid(cap, to);
  return true;
}

// The signature of a method joined with its others before `end`.
typedef struct joined_prefix_t
{
  deferred_other_t* end;
  ast_t* signature;
  token_id* conflicts;
  struct joined_prefix_t* next;
} joined_prefix_t;

// A method whose types join_types joins: `method` without `end` and the others
// after it.
typedef struct join_source_t
{
  deferred_reification_t* method;
  deferred_other_t* end;

  // With the type parameters of the signature that gets the types.
  ast_t* signature;

  // The conflicts between the methods that it is joined from, or NULL.
  token_id* conflicts;

  // The shorter prefixes of `method` that are known.
  joined_prefix_t* prefixes;
} join_source_t;

// A type to join, for one position of a signature.
typedef struct join_item_t
{
  // NULL once the type of another item stands for this one.
  ast_t* type;

  // The conflict in the source of the type. Such a type doesn't exist.
  token_id conflict;

  // The item whose type stands for this one. An item that still has its own
  // type stands for itself.
  size_t into;
} join_item_t;

// Whether `open`, a result that names type parameters, holds each result that
// `b` stands for, or one that is the same as the type of `b`. `a` and `b` are
// items of `sources`, members of an intersection, and `open` is from `a`.
static bool branches_cover(join_source_t* sources, join_item_t* items,
  size_t count, size_t a, size_t b, ast_t* signature, pass_opt_t* opt)
{
  ast_t* open = items[a].type;

  if(!type_has_typeparamref(open))
    return false;

  bool all = true;

  for(size_t j = 0; j < count; j++)
  {
    if(items[j].into != b)
      continue;

    bool covers = false;

    for(size_t i = 0; !covers && (i < count); i++)
    {
      covers = (items[i].into == a) &&
        branches_give(open, sources[i].method, sources[i].end,
          sources[j].method, sources[j].end, signature, opt);
    }

    if(!covers)
      all = false;
    else if(type_same_tree(type_at(sources[j].signature, 0), items[b].type))
      return true;
  }

  return all;
}

// Whether `a` is enough without `b` for position `i`: a result that includes
// the other one in a union, and that the other one includes in an intersection.
// For a parameter, it's the other way around, and an argument is consumed.
static bool is_enough(ast_t* a, ast_t* b, size_t i, token_id kind,
  pass_opt_t* opt)
{
  if(i == 0)
    return result_is_enough(a, b, kind, opt);

  return (kind == TK_ISECTTYPE) ? takes_fewer(a, b, opt) :
    takes_fewer(b, a, opt);
}

// Makes the type of item `a` stand for item `b` and each item that `b` stands
// for.
static void merge_items(join_item_t* items, size_t count, size_t a, size_t b)
{
  items[b].type = NULL;

  for(size_t j = 0; j < count; j++)
  {
    if(items[j].into == b)
      items[j].into = a;
  }
}

// Joins item `b` into item `a` if some type stands for both. With `settled`,
// the items have no intersection, so that's only if one of them isn't needed.
static bool join_items(join_source_t* sources, join_item_t* items, size_t count,
  size_t a, size_t b, size_t i, token_id kind, bool settled, ast_t* signature,
  pass_opt_t* opt)
{
  ast_t* type = items[a].type;
  ast_t* other = items[b].type;
  ast_t* joined;

  if(type_same_tree(type, other))
  {
    joined = type;
  } else {
    joined = settled ? NULL : type_join(opt, kind, i != 0, type, other);

    if(joined == NULL)
    {
      bool branches = (i == 0) && (kind == TK_ISECTTYPE);

      if(is_enough(type, other, i, kind, opt) || (branches &&
        branches_cover(sources, items, count, a, b, signature, opt)))
        joined = type;
      else if(is_enough(other, type, i, kind, opt) || (branches &&
        branches_cover(sources, items, count, b, a, signature, opt)))
        joined = other;
      else
        return false;
    }
  }

  if(joined != type)
    ast_free_unattached(type);

  if(joined != other)
    ast_free_unattached(other);

  items[a].type = joined;
  merge_items(items, count, a, b);
  return true;
}

// Whether `type`, for position `i` of a member of a union or an intersection,
// stands for `other` too: joining the two gives `type` again, or an equivalent
// type that is as specific or more specific, such as Two[A, A] for Two[A, F64]
// in an `iftype A <: F64`.
static bool covers_type(ast_t* type, ast_t* other, size_t i,
  token_id members_of, pass_opt_t* opt)
{
  token_id kind = join_kind(members_of, i);
  ast_t* joined = type_join(opt, kind, i != 0, type, other);
  bool covers = (joined != NULL) && (type_same_tree(joined, type) ||
    guard_type_is_more_specific(joined, type, NULL, opt) ||
    (types_are_equivalent(joined, type, opt) &&
    guard_equivalent_types_merge(joined, type, opt)));
  ast_free_unattached(joined);

  // An argument that fits a C iso fits a C ref, which no type joins with it.
  // Two unions count as one with all their members, so a union that includes
  // another one isn't always enough.
  return covers || ((kind == TK_ISECTTYPE) &&
    is_enough(type, other, i, kind, opt));
}

// The first of the last run of others of `method` before `end` that are members
// of one type. NULL if there are none.
static deferred_other_t* last_run(deferred_reification_t* method,
  deferred_other_t* end)
{
  deferred_other_t* run = NULL;

  for(deferred_other_t* o = method->others; o != end; o = o->next)
  {
    if((run == NULL) || (run->members_of != o->members_of))
      run = o;
  }

  return run;
}

// The type at position `i` of `method` joined with its others before `end`,
// with the type parameters of `signature` if that isn't NULL. NULL if no type
// joins theirs. Also NULL, with `*absent` set, if the joined signature has no
// parameter there. `prefixes` has the prefixes of `method` that are known. The
// caller frees the type.
static ast_t* part_type(deferred_reification_t* method, deferred_other_t* end,
  joined_prefix_t* prefixes, ast_t* signature, size_t i, bool* absent,
  pass_opt_t* opt)
{
  while((prefixes != NULL) && (prefixes->end != end))
    prefixes = prefixes->next;

  token_id* conflicts;
  ast_t* joined;
  bool known = true;

  if(prefixes != NULL)
  {
    joined = prefixes->signature;
    conflicts = prefixes->conflicts;
  } else if((end == NULL) && (method->others != NULL)) {
    join_others(method, opt);
    joined = method->joined;
    conflicts = method->conflicts;
  } else {
    joined = joined_signature(method, end, NULL, &i, &conflicts, opt);
    known = false;
  }

  size_t types = type_count(joined);
  ast_t* type = NULL;
  *absent = i >= types;

  if(!*absent && (conflicts[i] == TK_NONE))
  {
    ast_t* renamed = (signature != NULL) ?
      with_typeparams_of(joined, signature, opt) : ast_dup(joined);
    type = ast_dup(type_at(renamed, i));
    ast_free_unattached(renamed);
  }

  if(!known)
  {
    conflicts_free(conflicts, types);
    ast_free_unattached(joined);
  }

  return type;
}

static bool solves_conflict(ast_t* type, deferred_reification_t* method,
  deferred_other_t* end, joined_prefix_t* prefixes, bool has_conflict,
  ast_t* signature, size_t i, token_id members_of, pass_opt_t* opt);

// solves_conflict for a member of a union that is an intersection. Its members
// are `method` with its others before `run`, and the ones from there to `end`.
// One that another member is enough for doesn't count.
static bool covers_members(ast_t* type, deferred_reification_t* method,
  deferred_other_t* run, deferred_other_t* end, joined_prefix_t* prefixes,
  ast_t* signature, size_t i, pass_opt_t* opt)
{
  size_t count = 1;

  for(deferred_other_t* o = run; o != end; o = o->next)
    count++;

  size_t size = count * sizeof(ast_t*);
  ast_t** types = (ast_t**)ponyint_pool_alloc_size(size);
  bool absent;
  types[0] = part_type(method, run, prefixes, signature, i, &absent, opt);
  size_t j = 1;

  for(deferred_other_t* o = run; o != end; o = o->next)
    types[j++] = part_type(o->method, NULL, NULL, signature, i, &absent, opt);

  token_id kind = join_kind(TK_ISECTTYPE, i);
  deferred_other_t* o = run;
  bool covers = true;

  for(j = 0; covers && (j < count); j++)
  {
    bool redundant = false;

    for(size_t k = 0; !redundant && (types[j] != NULL) && (k < count); k++)
      redundant = (k != j) && (types[k] != NULL) &&
        is_enough(types[k], types[j], i, kind, opt);

    if(!redundant)
      covers = (j == 0) ?
        solves_conflict(type, method, run, prefixes, false, signature, i,
          TK_UNIONTYPE, opt) :
        solves_conflict(type, o->method, NULL, NULL, false, signature, i,
          TK_UNIONTYPE, opt);

    if(j > 0)
      o = o->next;
  }

  for(j = 0; j < count; j++)
    ast_free_unattached(types[j]);

  ponyint_pool_free_size(size, types);
  return covers;
}

// Whether `type` also stands for the type at position `i` of `method`, joined
// with its others before `end`, when a union or an intersection has both. In a
// union, it has to cover the type of each method there. In an intersection, it
// has to cover each member of an intersection, and any member of a union.
// Methods without a conflict among them count as one, with their joined type.
// `has_conflict` is whether it's known that these have one. `prefixes` is as
// for part_type.
static bool solves_conflict(ast_t* type, deferred_reification_t* method,
  deferred_other_t* end, joined_prefix_t* prefixes, bool has_conflict,
  ast_t* signature, size_t i, token_id members_of, pass_opt_t* opt)
{
  if(!has_conflict)
  {
    bool absent;
    ast_t* own_type = part_type(method, end, prefixes, signature, i, &absent,
      opt);

    // A method without the parameter has no type for it.
    if(absent)
      return true;

    if(own_type != NULL)
    {
      bool solves = covers_type(type, own_type, i, members_of, opt);
      ast_free_unattached(own_type);
      return solves;
    }
  }

  deferred_other_t* run = last_run(method, end);
  pony_assert(run != NULL);

  if((members_of == TK_UNIONTYPE) && (run->members_of == TK_ISECTTYPE))
    return covers_members(type, method, run, end, prefixes, signature, i, opt);

  bool all = (members_of == TK_UNIONTYPE) || (run->members_of == TK_ISECTTYPE);
  bool solves = solves_conflict(type, method, run, prefixes, false, signature,
    i, members_of, opt);

  for(deferred_other_t* o = run; (o != end) && (solves == all); o = o->next)
    solves = solves_conflict(type, o->method, NULL, NULL, false, signature, i,
      members_of, opt);

  return solves;
}

// A conflict between members of an intersection concerns each argument, and one
// between members of a union only some.
static token_id worst_conflict(token_id a, token_id b)
{
  return ((a == TK_ISECTTYPE) || (b == TK_NONE)) ? a : b;
}

// Makes an item for the type at position `i` of each of `sources`. An item
// stands for the later ones with the same type. `order` gets the ones that are
// left, without the types that don't exist. Returns how many there are.
static size_t make_items(join_source_t* sources, join_item_t* items,
  size_t* order, size_t count, size_t i)
{
  size_t left = 0;

  for(size_t j = 0; j < count; j++)
  {
    items[j].type = NULL;
    items[j].conflict = TK_NONE;
    items[j].into = j;

    // A method can have fewer parameters than the joined one.
    if(i >= type_count(sources[j].signature))
      continue;

    ast_t* type = type_at(sources[j].signature, i);

    if(sources[j].conflicts != NULL)
      items[j].conflict = sources[j].conflicts[i];

    if(!is_value_type(type))
      continue;

    if(items[j].conflict == TK_NONE)
    {
      size_t same = 0;

      while((same < left) && !type_same_tree(items[order[same]].type, type))
        same++;

      if(same < left)
      {
        items[j].into = order[same];
        continue;
      }

      order[left++] = j;
    }

    items[j].type = ast_dup(type);
  }

  return left;
}

// Makes one item of the `left` ones that still have a type, results of methods,
// if those have an intersection.
static bool intersect_items(join_item_t* items, size_t* order, size_t count,
  size_t total, size_t left, pass_opt_t* opt)
{
  size_t size = left * sizeof(ast_t*);
  ast_t** types = (ast_t**)ponyint_pool_alloc_size(size);
  size_t first = total;
  size_t n = 0;

  for(size_t a = 0; a < total; a++)
  {
    if(items[order[a]].type == NULL)
      continue;

    if(first == total)
      first = a;

    types[n++] = items[order[a]].type;
  }

  ast_t* all = type_intersect_all(opt, ISECT_OF_RESULTS, types, n);
  ponyint_pool_free_size(size, types);

  if(all == NULL)
    return false;

  for(size_t a = first; a < total; a++)
  {
    if(items[order[a]].type == NULL)
      continue;

    ast_free_unattached(items[order[a]].type);

    if(a != first)
      merge_items(items, count, order[first], order[a]);
  }

  items[order[first]].type = all;
  return true;
}

// Joins the types at position `i` of `sources`, the methods of members of a
// union or an intersection, and puts the result in `signature`. A union needs
// an argument that every member takes, and gives a result that any member can
// give. An intersection is the other way around. If no type stands for all of
// them, `signature` gets the first one that's left, and this returns the
// conflict. A parameter of a union's methods gets an intersection of the types
// then, which has no values, for the checks that need what each member takes.
//
// The results for an intersection are intersected all at once. If that gives no
// type, another member can still make one of them redundant, and then the ones
// that are left can have an intersection.
//
// The others are joined two at a time. Two of them can have no join while a
// third one makes one of them redundant. So this isn't a conflict before no two
// of the types that are left join.
static token_id join_types_at(ast_t* signature, join_source_t* sources,
  size_t count, size_t i, token_id members_of, bool* changed, pass_opt_t* opt)
{
  token_id kind = join_kind(members_of, i);
  size_t size = count * sizeof(join_item_t);
  join_item_t* items = (join_item_t*)ponyint_pool_alloc_size(size);
  size_t* order = (size_t*)ponyint_pool_alloc_size(count * sizeof(size_t));
  size_t total = make_items(sources, items, order, count, i);
  size_t left = total;

  if((i != 0) && (members_of == TK_UNIONTYPE) && (total > 1))
    ast_setflag(ast_childidx(ast_childidx(signature, 3), i - 1),
      AST_FLAG_TYPES_DIFFER);

  for(size_t a = 0; (i == 0) && (kind == TK_ISECTTYPE) && (a < total); a++)
  {
    for(size_t b = 0; (items[order[a]].type != NULL) && (b < total); b++)
    {
      if((a == b) || (items[order[b]].type == NULL) ||
        !is_enough(items[order[a]].type, items[order[b]].type, i, kind, opt))
        continue;

      ast_free_unattached(items[order[b]].type);
      merge_items(items, count, order[a], order[b]);
      left--;
    }
  }

  bool again = true;

  while(again && (left > 1))
  {
    again = false;
    bool settled = (i == 0) && (kind == TK_ISECTTYPE);

    if(settled && intersect_items(items, order, count, total, left, opt))
    {
      left = 1;
      break;
    }

    // With `settled`, stop after each pair, because the ones that are left can
    // have an intersection then.
    for(size_t a = 0; !(settled && again) && (a < total); a++)
    {
      for(size_t b = a + 1; !(settled && again) && (b < total); b++)
      {
        if((items[order[a]].type != NULL) && (items[order[b]].type != NULL) &&
          join_items(sources, items, count, order[a], order[b], i, kind,
            settled, signature, opt))
        {
          left--;
          again = true;
        }
      }
    }
  }

  ponyint_pool_free_size(count * sizeof(size_t), order);
  token_id conflict = TK_NONE;

  if(left > 1)
    conflict = members_of;

  for(size_t j = 0; j < count; j++)
  {
    if((items[j].type == NULL) || (items[j].conflict == TK_NONE))
      continue;

    // An intersection takes what any member takes, so the other ones are enough
    // for a parameter.
    bool solved = (members_of == TK_ISECTTYPE) && (i != 0) && (left > 0);

    for(size_t a = 0; !solved && (a < count); a++)
    {
      solved = (items[a].type != NULL) && (items[a].conflict == TK_NONE) &&
        solves_conflict(items[a].type, sources[j].method, sources[j].end,
          sources[j].prefixes, true, signature, i, members_of, opt);
    }

    if(!solved)
      conflict = worst_conflict(conflict, items[j].conflict);

    if(solved || ((left > 0) && (kind == TK_UNIONTYPE)))
    {
      ast_free_unattached(items[j].type);
      items[j].type = NULL;
    }
  }

  ast_t* type = type_at(signature, i);
  ast_t* joined = NULL;

  for(size_t j = 0; j < count; j++)
  {
    if(items[j].type == NULL)
      continue;

    if(joined == NULL)
    {
      joined = items[j].type;
      continue;
    }

    // Equivalent types can both be structs or bare types, which no
    // intersection can have. One is enough then.
    if((i != 0) && (kind == TK_ISECTTYPE) &&
      !types_are_equivalent(joined, items[j].type, opt))
    {
      ast_t* both = ast_from(joined, TK_ISECTTYPE);
      append_isect_members(both, joined);
      append_isect_members(both, items[j].type);
      ast_free_unattached(joined);
      joined = both;
    }

    ast_free_unattached(items[j].type);
  }

  ponyint_pool_free_size(size, items);

  if(type_same_tree(type, joined))
  {
    ast_free_unattached(joined);
  } else {
    ast_replace(&type, joined);
    *changed = true;
  }

  return conflict;
}

// Joins each of `sources` into `signature`, which has the types of the first
// one. `conflicts` gets the conflict for each type. A method can have more or
// fewer parameters than `signature`. Returns whether a type or the receiver
// changed. If `only` isn't NULL, this joins only the types at that position.
static bool join_types(ast_t* signature, token_id* conflicts,
  join_source_t* sources, size_t count, token_id members_of, const size_t* only,
  pass_opt_t* opt)
{
  size_t types = type_count(signature);
  bool changed = false;

  for(size_t j = 0; j < count; j++)
  {
    join_source_t source = sources[j];
    source.signature = with_typeparams_of(source.signature, signature, opt);
    sources[j] = source;

    if(j > 0)
      changed = join_receivers(signature, source.signature, members_of) ||
        changed;
  }

  for(size_t i = 0; i < types; i++)
  {
    conflicts[i] = TK_NONE;

    // A constructor gives the type parameter that it's called on.
    if(((only == NULL) || (i == *only)) &&
      is_value_type(type_at(signature, i)) &&
      ((i != 0) || (ast_id(signature) != TK_NEW)))
      conflicts[i] = join_types_at(signature, sources, count, i, members_of,
        &changed, opt);
  }

  for(size_t j = 0; j < count; j++)
    ast_free_unattached(sources[j].signature);

  return changed;
}

// deferred_reify_method_def_apart, without the types of `deferred->others`.
static ast_t* reify_one_method_def(deferred_reification_t* deferred, ast_t* ast,
  ast_t* other, pass_opt_t* opt)
{
  switch(ast_id(ast))
  {
    case TK_FUN:
    case TK_BE:
    case TK_NEW:
      break;

    default:
      pony_assert(false);
  }

  // Duplicate everything except the body and docstring (children 7-8).
  bool dup_child[9] = {true, true, true, true, true, true, true, false, false};
  ast_t* r_ast = ast_dup_partial(ast, dup_child, true, true, true);

  // The signature is for use outside the method, where the guard's narrowings
  // don't apply. The type arguments keep their own narrowings.
  if(ast_id(ast_childidx(ast, 5)) != TK_NONE)
  {
    for(size_t i = 2; i <= 4; i++)
      guard_strip_method_narrowings(ast_childidx(r_ast, i), ast);
  }

  bool renamed;
  r_ast = reify_receiver(r_ast, deferred->type_typeparams,
    deferred->type_typeargs, deferred->thistype, other, &renamed, opt);

  // The method's own type arguments replace its renamed type parameters.
  if(deferred->method_typeparams != NULL)
    r_ast = reify(r_ast,
      renamed ? ast_childidx(r_ast, 2) : deferred->method_typeparams,
      deferred->method_typeargs, opt, false);

  return r_ast;
}

// How many sources add_sources adds.
static size_t count_sources(deferred_reification_t* method, token_id members_of)
{
  deferred_other_t* run = last_run(method, NULL);
  size_t count = 1;

  if((run == NULL) || (run->members_of != members_of))
    return count;

  for(deferred_other_t* o = run; o != NULL; o = o->next)
    count += count_sources(o->method, members_of);

  return count;
}

// Adds `method` to `sources`, whose methods are of members of one union or
// intersection. If `method` is itself joined from members of such a type, this
// adds each of those: joining some of them first can give another type. `other`
// and `only` are as for joined_signature. Returns the number of sources.
static size_t add_sources(deferred_reification_t* method, token_id members_of,
  ast_t* other, const size_t* only, join_source_t* sources, size_t count,
  pass_opt_t* opt)
{
  deferred_other_t* run = last_run(method, NULL);

  if((run == NULL) || (run->members_of != members_of))
  {
    join_others(method, opt);
    join_source_t source = {method, NULL,
      deferred_reify_method_def_apart(method, method->ast, other, opt),
      method->conflicts, NULL};
    sources[count] = source;
    return count + 1;
  }

  token_id* conflicts;
  ast_t* signature = joined_signature(method, run, other, only, &conflicts,
    opt);
  join_source_t source = {method, run, signature, conflicts, NULL};
  sources[count++] = source;

  for(deferred_other_t* o = run; o != NULL; o = o->next)
    count = add_sources(o->method, members_of, other, only, sources, count,
      opt);

  return count;
}

// The signature of `deferred` with the types of its others before `end`, for a
// comparison with a method of the type `other`. `only` is as for join_types.
// The caller frees it and `*conflicts`.
static ast_t* joined_signature(deferred_reification_t* deferred,
  deferred_other_t* end, ast_t* other, const size_t* only, token_id** conflicts,
  pass_opt_t* opt)
{
  ast_t* joined = reify_one_method_def(deferred, deferred->ast, other, opt);
  size_t types = type_count(joined);
  *conflicts = conflicts_alloc(types);
  deferred_other_t* run = deferred->others;
  joined_prefix_t* prefixes = NULL;

  // The others can be members of an intersection and then members of a union
  // that it's in. Join each run of members of one type.
  while(run != end)
  {
    size_t total = 1;
    deferred_other_t* next = run;

    for(; (next != end) && (next->members_of == run->members_of);
      next = next->next)
      total += count_sources(next->method, run->members_of);

    size_t size = total * sizeof(join_source_t);
    join_source_t* sources = (join_source_t*)ponyint_pool_alloc_size(size);
    join_source_t* joining = (join_source_t*)ponyint_pool_alloc_size(size);
    joined_prefix_t* prefix = POOL_ALLOC(joined_prefix_t);
    prefix->end = run;
    prefix->signature = ast_dup(joined);
    prefix->conflicts = *conflicts;
    prefix->next = prefixes;
    prefixes = prefix;
    join_source_t first = {deferred, run, prefix->signature, *conflicts,
      prefixes};
    sources[0] = first;
    size_t count = 1;

    for(deferred_other_t* o = run; o != next; o = o->next)
      count = add_sources(o->method, run->members_of, other, only, sources,
        count, opt);

    pony_assert(count == total);
    memcpy(joining, sources, size);
    token_id* run_conflicts = conflicts_alloc(types);
    join_types(joined, run_conflicts, joining, count, run->members_of, only,
      opt);
    *conflicts = run_conflicts;

    // The first one is in `prefixes`. Only one that add_sources split has an
    // `end`, and its own conflicts.
    for(size_t j = 1; j < count; j++)
    {
      if(sources[j].end != NULL)
        conflicts_free(sources[j].conflicts,
          type_count(sources[j].signature));

      ast_free_unattached(sources[j].signature);
    }

    ponyint_pool_free_size(size, joining);
    ponyint_pool_free_size(size, sources);
    run = next;
  }

  while(prefixes != NULL)
  {
    joined_prefix_t* next = prefixes->next;
    ast_free_unattached(prefixes->signature);
    conflicts_free(prefixes->conflicts, types);
    POOL_FREE(joined_prefix_t, prefixes);
    prefixes = next;
  }

  return joined;
}

// The receiver of the first of the others of `deferred`, or the receiver's type
// arguments, that mentions one of `typeparams`. NULL if none does.
static ast_t* other_that_mentions(deferred_reification_t* deferred,
  ast_t* typeparams)
{
  for(deferred_other_t* o = deferred->others; o != NULL; o = o->next)
  {
    if(mentions_any(o->method->thistype, typeparams))
      return o->method->thistype;

    if(mentions_any(o->method->type_typeargs, typeparams))
      return o->method->type_typeargs;

    ast_t* found = other_that_mentions(o->method, typeparams);

    if(found != NULL)
      return found;
  }

  return NULL;
}

static void join_others(deferred_reification_t* deferred, pass_opt_t* opt)
{
  if((deferred->others == NULL) || (deferred->joined != NULL))
    return;

  // Inside `fun foo[B](x: B)`, the B in a member J[B] of the receiver isn't the
  // one that a call to `foo` has a type argument for.
  ast_t* other = other_that_mentions(deferred, ast_childidx(deferred->ast, 2));
  deferred->joined = joined_signature(deferred, NULL, other, NULL,
    &deferred->conflicts, opt);
}

void deferred_reify_changed(deferred_reification_t* deferred)
{
  if(deferred->joined == NULL)
    return;

  conflicts_free(deferred->conflicts, type_count(deferred->joined));
  deferred->conflicts = NULL;
  ast_free_unattached(deferred->joined);
  deferred->joined = NULL;
}

// Whether a type parameter of the method `other` has another constraint or
// another default than the one of `signature` at the same position. With
// `only_defaults`, the constraints don't count. The methods have as many type
// parameters.
static bool typeparams_differ(ast_t* signature, ast_t* other,
  bool only_defaults, pass_opt_t* opt)
{
  if(ast_id(ast_childidx(signature, 2)) == TK_NONE)
    return false;

  ast_t* renamed = with_typeparams_of(other, signature, opt);
  ast_t* a = ast_child(ast_childidx(signature, 2));
  ast_t* b = ast_child(ast_childidx(renamed, 2));
  bool differ = false;

  while(!differ && (a != NULL) && (b != NULL))
  {
    differ = !type_same_tree(ast_childidx(a, 2), ast_childidx(b, 2)) ||
      (!only_defaults &&
      (!type_same_tree(ast_childidx(a, 1), ast_childidx(b, 1)) ||
      (is_constructable(a) != is_constructable(b))));
    a = ast_sibling(a);
    b = ast_sibling(b);
  }

  ast_free_unattached(renamed);
  return differ;
}

// Whether the result or the type of a parameter mentions `this` in `method`, or
// in one that it's joined from.
static bool signature_mentions_this(deferred_reification_t* method)
{
  size_t count = type_count(method->ast);

  for(size_t i = 0; i < count; i++)
  {
    if(type_contains_thistype(type_at(method->ast, i)))
      return true;
  }

  for(deferred_other_t* o = method->others; o != NULL; o = o->next)
  {
    if(signature_mentions_this(o->method))
      return true;
  }

  return false;
}

bool deferred_reify_is_same_method(deferred_reification_t* a,
  deferred_reification_t* b)
{
  return (a->ast == b->ast) &&
    ((a->type_typeargs == NULL) == (b->type_typeargs == NULL)) &&
    ((a->type_typeargs == NULL) ||
    type_same_tree(a->type_typeargs, b->type_typeargs));
}

// Whether `method`, or one that it's joined from, is not from a trait or an
// interface.
static bool has_class_method(deferred_reification_t* method)
{
  token_id entity = ast_id(method_entity(method->ast));

  if((entity != TK_TRAIT) && (entity != TK_INTERFACE))
    return true;

  for(deferred_other_t* o = method->others; o != NULL; o = o->next)
  {
    if(has_class_method(o->method))
      return true;
  }

  return false;
}

// Far more than the members in ordinary code need.
#define TYPEARGS_WALK_BUDGET 256

// `method`, joined with the first `count` of its others.
typedef struct joined_part_t
{
  deferred_reification_t* method;
  size_t count;
} joined_part_t;

static joined_part_t all_parts(deferred_reification_t* method)
{
  joined_part_t part = {method, 0};

  for(deferred_other_t* o = method->others; o != NULL; o = o->next)
    part.count++;

  return part;
}

// The last of the others in `part`, or NULL if it has none.
static deferred_other_t* last_other(joined_part_t part)
{
  if(part.count == 0)
    return NULL;

  deferred_other_t* o = part.method->others;

  for(size_t i = 1; i < part.count; i++)
    o = o->next;

  return o;
}

// Whether `b` certainly takes all the type arguments that `a` takes. They have
// to fit every member of a union, and one member of an intersection.
//
// Types that repeat others can have exponentially many members. So this gives
// up, with false, after `budget` pairs.
static bool takes_typeargs_of(joined_part_t b, joined_part_t a, size_t* budget,
  pass_opt_t* opt)
{
  if(*budget == 0)
    return false;

  (*budget)--;
  deferred_other_t* a_last = last_other(a);
  deferred_other_t* b_last = last_other(b);
  joined_part_t a_first = {a.method, a.count - 1};
  joined_part_t b_first = {b.method, b.count - 1};

  if((a_last != NULL) && (a_last->members_of == TK_ISECTTYPE))
    return takes_typeargs_of(b, a_first, budget, opt) &&
      takes_typeargs_of(b, all_parts(a_last->method), budget, opt);

  if((b_last != NULL) && (b_last->members_of == TK_UNIONTYPE))
    return takes_typeargs_of(b_first, a, budget, opt) &&
      takes_typeargs_of(all_parts(b_last->method), a, budget, opt);

  if((a_last != NULL) && (takes_typeargs_of(b, a_first, budget, opt) ||
    takes_typeargs_of(b, all_parts(a_last->method), budget, opt)))
    return true;

  if((b_last != NULL) && (takes_typeargs_of(b_first, a, budget, opt) ||
    takes_typeargs_of(all_parts(b_last->method), a, budget, opt)))
    return true;

  if((a_last != NULL) || (b_last != NULL))
    return false;

  ast_t* a_def = deferred_reify_own_def(a.method, NULL, opt);
  ast_t* b_def = deferred_reify_own_def(b.method, NULL, opt);
  bool same = !typeparams_differ(a_def, b_def, false, opt);
  ast_free_unattached(a_def);
  ast_free_unattached(b_def);
  return same;
}

// Whether a call on a member of a union or an intersection with the method
// `other` can take other type arguments than `deferred` says, or gets other
// default type arguments.
static bool other_changes_typeargs(deferred_reification_t* deferred,
  ast_t* signature, deferred_reification_t* other, ast_t* other_signature,
  token_id members_of, pass_opt_t* opt)
{
  if(ast_id(ast_childidx(deferred->ast, 2)) == TK_NONE)
    return false;

  bool joined = (deferred->others != NULL) || (other->others != NULL);

  if(typeparams_differ(signature, other_signature, joined, opt))
    return true;

  if(!joined)
    return false;

  size_t budget = TYPEARGS_WALK_BUDGET;
  joined_part_t a = all_parts(deferred);
  joined_part_t b = all_parts(other);

  return (members_of == TK_UNIONTYPE) ?
    !takes_typeargs_of(b, a, &budget, opt) :
    !takes_typeargs_of(a, b, &budget, opt);
}

static bool are_same_joined(deferred_reification_t* a,
  deferred_reification_t* b)
{
  if(!deferred_reify_is_same_method(a, b))
    return false;

  deferred_other_t* oa = a->others;
  deferred_other_t* ob = b->others;

  while((oa != NULL) && (ob != NULL))
  {
    if((oa->members_of != ob->members_of) ||
      !are_same_joined(oa->method, ob->method))
      return false;

    oa = oa->next;
    ob = ob->next;
  }

  return oa == ob;
}

// Whether `other`, of a member of an intersection with `deferred`, has a method
// of a class that `deferred` doesn't have. A class can tell which type
// arguments another member has, see branches_cover.
static bool adds_class_method(deferred_reification_t* deferred,
  deferred_reification_t* other)
{
  if(other->ast != deferred->ast)
    return has_class_method(other);

  for(deferred_other_t* o = other->others; o != NULL; o = o->next)
  {
    if((o->members_of != TK_ISECTTYPE) || !has_class_method(o->method))
      continue;

    deferred_other_t* has = deferred->others;

    while((has != NULL) && ((has->members_of != TK_ISECTTYPE) ||
      !are_same_joined(has->method, o->method)))
      has = has->next;

    if(has == NULL)
      return true;
  }

  return false;
}

// Joins the types of `other` into `signature`, which has those of `deferred`.
// Returns whether that changed any. Sets `conflict` if two types don't join.
static bool join_other(deferred_reification_t* deferred, ast_t* signature,
  deferred_reification_t* other, ast_t* other_signature, token_id members_of,
  bool* conflict, pass_opt_t* opt)
{
  join_others(other, opt);
  size_t count = type_count(signature);
  token_id* conflicts = conflicts_alloc(count);
  ast_t* before = ast_dup(signature);
  join_source_t sources[] =
  {
    {deferred, NULL, before, NULL, NULL},
    {other, NULL, other_signature, other->conflicts, NULL}
  };
  bool changed = join_types(signature, conflicts, sources, 2, members_of, NULL,
    opt);
  ast_free_unattached(before);

  for(size_t i = 0; i < count; i++)
    *conflict = *conflict || (conflicts[i] != TK_NONE);

  conflicts_free(conflicts, count);
  return changed;
}

// Whether `other` can matter next to `deferred` even if it doesn't change the
// types in the signature.
static bool other_matters(deferred_reification_t* deferred, ast_t* signature,
  deferred_reification_t* other, ast_t* other_signature, token_id members_of,
  pass_opt_t* opt)
{
  // The caller can still change what `this` is in the types of both.
  return ((members_of == TK_ISECTTYPE) && adds_class_method(deferred, other)) ||
    (ast_id(deferred_reify_can_error(other)) !=
    ast_id(deferred_reify_can_error(deferred))) ||
    other_changes_typeargs(deferred, signature, other, other_signature,
    members_of, opt) ||
    (((other->others != NULL) ||
    !deferred_reify_is_same_method(other, deferred)) &&
    (signature_mentions_this(other) || signature_mentions_this(deferred)));
}

// Whether `method`, joined with its others before `end`, has the result of
// `signature`.
static bool part_returns(deferred_reification_t* method, deferred_other_t* end,
  ast_t* signature, pass_opt_t* opt)
{
  bool absent;
  ast_t* type = part_type(method, end, NULL, signature, 0, &absent, opt);
  bool same = (type != NULL) && type_same_tree(type, type_at(signature, 0));
  ast_free_unattached(type);
  return same;
}

// Whether the result of a member of an intersection can matter although the
// ones that `signature` is joined from are enough together. It can be narrower
// than one of those, and then that one doesn't count. So it also matters if
// it's the joined type, but none of them returns that type alone.
static bool narrows_result(deferred_reification_t* deferred, ast_t* signature,
  ast_t* other_signature, token_id members_of, pass_opt_t* opt)
{
  deferred_other_t* run = last_run(deferred, NULL);

  if((members_of != TK_ISECTTYPE) || (run == NULL) ||
    (run->members_of != TK_ISECTTYPE))
    return false;

  if(!type_same_tree(type_at(signature, 0), type_at(other_signature, 0)))
    return true;

  bool has_type = part_returns(deferred, run, other_signature, opt);

  for(deferred_other_t* o = run; !has_type && (o != NULL); o = o->next)
    has_type = part_returns(o->method, NULL, other_signature, opt);

  return !has_type;
}

// Whether `type` is one type, without parts that can have conflicts of their
// own.
static bool has_no_parts(ast_t* type)
{
  while(ast_id(type) == TK_ARROW)
    type = ast_childidx(type, 1);

  return (ast_id(type) == TK_NOMINAL) || (ast_id(type) == TK_TYPEPARAMREF);
}

// Whether an argument that takes its type from a parameter of type `type` can
// always be one for a parameter of type `other` too.
static bool param_covers(ast_t* type, ast_t* other, pass_opt_t* opt)
{
  if(type_same_tree(type, other))
    return true;

  ast_t* types[] = {type, other};
  ast_t* both = type_intersect_all(opt, ISECT_OF_PARAMS, types, 2);
  bool covers = (both != NULL) && type_same_tree(both, type);
  ast_free_unattached(both);
  return covers;
}

// Whether a parameter of `other`, a member of a union, can matter although the
// types in `signature`, joined from `deferred`, are enough for an argument that
// has a type. One that takes its type from the parameter needs a type that is
// valid for all members. So `other` only doesn't matter if one member alone
// covers what it takes. With `reverse`, it's whether one that is joined into
// `deferred` matters next to `other`.
static bool narrows_param(deferred_reification_t* deferred, ast_t* signature,
  ast_t* other_signature, token_id members_of, bool reverse, pass_opt_t* opt)
{
  if(members_of != TK_UNIONTYPE)
    return false;

  deferred_other_t* run = last_run(deferred, NULL);

  if((run != NULL) && (run->members_of != TK_UNIONTYPE))
    run = NULL;

  size_t count = type_count(signature);
  size_t other_count = type_count(other_signature);
  bool narrows = false;

  for(size_t i = 1; !narrows && (i < count) && (i < other_count); i++)
  {
    ast_t* other = type_at(other_signature, i);
    bool has_parts = !has_no_parts(other);
    bool covered = false;
    bool covers = true;

    // The first one is `deferred` without the members in `run`.
    for(deferred_other_t* o = NULL; ; o = (o == NULL) ? run : o->next)
    {
      bool absent = false;
      ast_t* type;

      if(run == NULL)
        type = ast_dup(type_at(signature, i));
      else if(o == NULL)
        type = part_type(deferred, run, NULL, other_signature, i, &absent, opt);
      else
        type = part_type(o->method, NULL, NULL, other_signature, i, &absent,
          opt);

      if(type != NULL)
      {
        has_parts = has_parts || !has_no_parts(type);
        covered = covered || (has_parts && !reverse &&
          param_covers(type, other, opt));
        covers = covers && (!has_parts || !reverse ||
          param_covers(other, type, opt));
        ast_free_unattached(type);
      } else if(!absent) {
        has_parts = true;
        covers = false;
      }

      if((run == NULL) || ((o != NULL) && (o->next == NULL)))
        break;
    }

    // Without parts, a conflict is one for every argument.
    narrows = has_parts && (reverse ? !covers : !covered);
  }

  return narrows;
}

// Whether `other` alone gives what `deferred` and `other` give together, like
// for `A` after `(A & B)` in a union. Only if they have the same method, so
// that it doesn't change which one stays.
static bool other_is_enough(deferred_reification_t* deferred, ast_t* signature,
  deferred_reification_t* other, ast_t* other_signature, token_id members_of,
  pass_opt_t* opt)
{
  if((deferred->others == NULL) ||
    !deferred_reify_is_same_method(deferred, other) ||
    other_matters(other, other_signature, deferred, signature, members_of, opt))
    return false;

  bool conflict = false;
  ast_t* joined = ast_dup(other_signature);
  bool changed = join_other(other, joined, deferred, signature, members_of,
    &conflict, opt);
  ast_free_unattached(joined);
  return !changed && !conflict &&
    !narrows_param(deferred, signature, other_signature, members_of, true, opt);
}

bool deferred_reify_add_other(deferred_reification_t* deferred,
  ast_t* signature, deferred_reification_t* other, ast_t* other_signature,
  token_id members_of, pass_opt_t* opt)
{
  // `signature` doesn't have the types of all the methods after a conflict, so
  // it can't tell whether a later one adds anything.
  deferred->had_conflict = deferred->had_conflict || other->had_conflict;
  bool differ = false;
  bool enough = !deferred->had_conflict && other_is_enough(deferred, signature,
    other, other_signature, members_of, opt);

  if(!deferred->had_conflict)
    differ = join_other(deferred, signature, other, other_signature, members_of,
      &deferred->had_conflict, opt);

  if(!deferred->had_conflict && !differ &&
    !narrows_result(deferred, signature, other_signature, members_of, opt) &&
    !narrows_param(deferred, signature, other_signature, members_of, false,
    opt) &&
    !other_matters(deferred, signature, other, other_signature, members_of,
    opt))
  {
    deferred_reify_free(other);
    return false;
  }

  if(enough)
  {
    deferred_reification_t last = *deferred;
    *deferred = *other;
    *other = last;
    deferred_reify_free(other);
    return true;
  }

  deferred_reify_changed(deferred);
  deferred_other_t** last = &deferred->others;

  while(*last != NULL)
    last = &(*last)->next;

  *last = POOL_ALLOC(deferred_other_t);
  (*last)->method = other;
  (*last)->members_of = members_of;
  (*last)->next = NULL;

  // The members of a union in a union are members of the outer one, and the
  // same goes for an intersection. A group of them can have a conflict that the
  // whole type doesn't have.
  for(deferred_other_t* o = other->others; o != NULL; o = o->next)
  {
    if(o->members_of != members_of)
      return false;
  }

  if(other->others != NULL)
  {
    deferred_reify_changed(other);
    (*last)->next = other->others;
    other->others = NULL;
  }

  return false;
}

ast_t* deferred_reify_own_def(deferred_reification_t* deferred, ast_t* other,
  pass_opt_t* opt)
{
  return reify_one_method_def(deferred, deferred->ast, other, opt);
}

ast_t* deferred_reify_can_error(deferred_reification_t* deferred)
{
  ast_t* can_error = ast_childidx(deferred->ast, 6);

  for(deferred_other_t* o = deferred->others; o != NULL; o = o->next)
  {
    ast_t* other = deferred_reify_can_error(o->method);

    // A value of a union can have the method of any member. One of an
    // intersection has a single method, which has to follow every member's.
    if((ast_id(other) == TK_QUESTION) == (o->members_of == TK_UNIONTYPE))
      can_error = other;
  }

  return can_error;
}

bool deferred_reify_result_conflict(deferred_reification_t* deferred,
  pass_opt_t* opt)
{
  join_others(deferred, opt);
  return (deferred->conflicts != NULL) && (deferred->conflicts[0] != TK_NONE);
}

token_id deferred_reify_param_conflict(deferred_reification_t* deferred,
  size_t index, pass_opt_t* opt)
{
  join_others(deferred, opt);
  return (deferred->conflicts != NULL) ? deferred->conflicts[index + 1] :
    TK_NONE;
}

// The one of `types` that a value has to fit for all of them, or, without
// `of_union`, for any of them. NULL if there is none.
static ast_t* eq_type_for_all(ast_t** types, size_t count, bool of_union,
  pass_opt_t* opt)
{
  for(size_t a = 0; a < count; a++)
  {
    bool found = true;

    for(size_t b = 0; found && (b < count); b++)
      found = is_subtype(types[of_union ? a : b], types[of_union ? b : a], NULL,
        opt);

    if(found)
      return ast_dup(types[a]);
  }

  return NULL;
}

// The type that a value needs for the parameter at `i` of `method` with its
// others before `end`, as `use` needs it. NULL if there is none.
// `*absent` is as for part_type.
static ast_t* needed_param_type(deferred_reification_t* method,
  deferred_other_t* end, size_t i, isect_use_t use, bool* absent,
  pass_opt_t* opt)
{
  ast_t* type = part_type(method, end, NULL, NULL, i, absent, opt);
  deferred_other_t* run = last_run(method, end);
  bool of_union = (run != NULL) && (run->members_of == TK_UNIONTYPE);

  if(*absent)
    return type;

  // type_join accepts more for the parameter of a union than an argument that
  // gets its type from it can have.
  if((type != NULL) && ((use == ISECT_OF_EQ_PARAMS) || !of_union))
    return type;

  ast_free_unattached(type);
  pony_assert(run != NULL);
  size_t size = 1;

  for(deferred_other_t* o = run; o != end; o = o->next)
    size++;

  // `uncovered` has the methods without a type.
  size *= sizeof(void*);
  ast_t** types = (ast_t**)ponyint_pool_alloc_size(size);
  deferred_reification_t** uncovered =
    (deferred_reification_t**)ponyint_pool_alloc_size(size);
  size_t count = 0;
  size_t uncovered_count = 0;
  bool none;
  type = needed_param_type(method, run, i, use, &none, opt);

  // The other members of a union can cover one without a type.
  bool cover_first = (type == NULL) && !none;

  if(type != NULL)
    types[count++] = type;

  for(deferred_other_t* o = run; o != end; o = o->next)
  {
    type = needed_param_type(o->method, NULL, i, use, &none, opt);

    if(type != NULL)
      types[count++] = type;
    else if(!none)
      uncovered[uncovered_count++] = o->method;
  }

  bool cover = cover_first || (uncovered_count > 0);
  ast_t* found = ((use == ISECT_OF_PARAMS) || (cover && !of_union)) ? NULL :
    eq_type_for_all(types, count, of_union, opt);

  if((found == NULL) && of_union && (count > 0))
    found = type_intersect_all(opt, use, types, count);

  bool covers = (found != NULL) && (!cover_first ||
    solves_conflict(found, method, run, NULL, false, NULL, i, TK_UNIONTYPE,
      opt));

  for(size_t m = 0; covers && (m < uncovered_count); m++)
    covers = solves_conflict(found, uncovered[m], NULL, NULL, false, NULL, i,
      TK_UNIONTYPE, opt);

  if(!covers)
  {
    ast_free_unattached(found);
    found = NULL;
  }

  for(size_t a = 0; a < count; a++)
    ast_free_unattached(types[a]);

  ponyint_pool_free_size(size, types);
  ponyint_pool_free_size(size, uncovered);
  return found;
}

bool deferred_reify_joins_isect(deferred_reification_t* deferred)
{
  for(deferred_other_t* o = deferred->others; o != NULL; o = o->next)
  {
    if((o->members_of == TK_ISECTTYPE) || deferred_reify_joins_isect(o->method))
      return true;
  }

  return false;
}

ast_t* deferred_reify_needed_param(deferred_reification_t* deferred,
  size_t index, isect_use_t use, pass_opt_t* opt)
{
  bool absent;
  return needed_param_type(deferred, NULL, index + 1, use, &absent, opt);
}

ast_t* deferred_reify_method_def(deferred_reification_t* deferred, ast_t* ast,
  pass_opt_t* opt)
{
  return deferred_reify_method_def_apart(deferred, ast, NULL, opt);
}

ast_t* deferred_reify_method_def_apart(deferred_reification_t* deferred,
  ast_t* ast, ast_t* other, pass_opt_t* opt)
{
  if((ast != deferred->ast) || (deferred->others == NULL))
    return reify_one_method_def(deferred, ast, other, opt);

  // Only the signature without `other` is kept.
  if(other != NULL)
  {
    token_id* conflicts;
    ast_t* joined = joined_signature(deferred, NULL, other, NULL, &conflicts,
      opt);
    conflicts_free(conflicts, type_count(joined));
    return joined;
  }

  join_others(deferred, opt);
  bool dup_child[9] = {true, true, true, true, true, true, true, false, false};
  return ast_dup_partial(deferred->joined, dup_child, true, true, true);
}

deferred_reification_t* deferred_reify_dup(deferred_reification_t* deferred)
{
  if(deferred == NULL)
    return NULL;

  deferred_reification_t* copy = POOL_ALLOC(deferred_reification_t);

  copy->ast = deferred->ast;
  copy->type_typeparams = ast_dup(deferred->type_typeparams);
  copy->type_typeargs = ast_dup(deferred->type_typeargs);
  copy->method_typeparams = ast_dup(deferred->method_typeparams);
  copy->method_typeargs = ast_dup(deferred->method_typeargs);
  copy->all_typeparams = ast_dup(deferred->all_typeparams);
  copy->all_typeargs = ast_dup(deferred->all_typeargs);
  copy->thistype = ast_dup(deferred->thistype);
  copy->others = NULL;
  copy->joined = NULL;
  copy->conflicts = NULL;
  copy->had_conflict = deferred->had_conflict;
  deferred_other_t** last = &copy->others;

  for(deferred_other_t* o = deferred->others; o != NULL; o = o->next)
  {
    *last = POOL_ALLOC(deferred_other_t);
    (*last)->method = deferred_reify_dup(o->method);
    (*last)->members_of = o->members_of;
    (*last)->next = NULL;
    last = &(*last)->next;
  }

  return copy;
}

deferred_reification_t* deferred_reify_dup_for(deferred_reification_t* deferred,
  ast_t* typeparams, ast_t* typeargs, pass_opt_t* opt)
{
  deferred_reification_t* copy = deferred_reify_dup(deferred);
  ast_free_unattached(copy->method_typeparams);
  copy->method_typeparams = NULL;
  ast_free_unattached(copy->method_typeargs);
  copy->method_typeargs = NULL;
  ast_free_unattached(copy->all_typeparams);
  copy->all_typeparams = NULL;
  ast_free_unattached(copy->all_typeargs);
  copy->all_typeargs = NULL;
  deferred_reify_changed(copy);

  for(deferred_other_t* o = copy->others; o != NULL; o = o->next)
  {
    deferred_reification_t* other = o->method;
    o->method = deferred_reify_dup_for(other, NULL, NULL, opt);
    deferred_reify_free(other);
  }

  if((typeargs != NULL) && (ast_id(typeparams) != TK_NONE))
    deferred_reify_add_method_typeparams(copy, typeparams, typeargs, opt);

  return copy;
}

void deferred_reify_free(deferred_reification_t* deferred)
{
  if(deferred != NULL)
  {
    ast_free_unattached(deferred->type_typeparams);
    ast_free_unattached(deferred->type_typeargs);
    ast_free_unattached(deferred->method_typeparams);
    ast_free_unattached(deferred->method_typeargs);
    ast_free_unattached(deferred->all_typeparams);
    ast_free_unattached(deferred->all_typeargs);
    ast_free_unattached(deferred->thistype);
    deferred_reify_changed(deferred);

    deferred_other_t* o = deferred->others;

    while(o != NULL)
    {
      deferred_other_t* next = o->next;
      deferred_reify_free(o->method);
      POOL_FREE(deferred_other_t, o);
      o = next;
    }

    POOL_FREE(deferred_reification_t, deferred);
  }
}

// The ones of iso^ and trn^ that `type` can be. `type` is a type with a
// capability of its own, or a viewpoint.
static capset_t possible_ephemerals(ast_t* type, pass_opt_t* opt)
{
  const capset_t both = CAPSET_ISO_EPH | CAPSET_TRN_EPH;
  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;

  if(ast_id(type) == TK_NOMINAL)
    return capset_of(type_cap(type), type_eph(type)) & both;

  // Without a list, it can be anything.
  if(!viewpoint_readable_caps(type, caps, ephs, &count, opt))
    return both;

  capset_t found = 0;

  for(int i = 0; i < count; i++)
    found |= capset_of(caps[i], ephs[i]);

  return found & both;
}

// As disallowed_ephemeral, with the aliases that it has been to in `seen`.
static ast_t* disallowed_ephemeral_walk(ast_t* type, capset_t allowed,
  capset_t* which, alias_memo_t** seen, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    {
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        ast_t* found = disallowed_ephemeral_walk(child, allowed, which, seen,
          opt);

        if(found != NULL)
          return found;
      }

      return NULL;
    }

    case TK_TYPEALIASREF:
    {
      // The walk ends when it finds one, so an alias that this has been to has
      // none.
      const void* known;

      if(alias_memo_get(*seen, type, &known))
        return NULL;

      alias_memo_add(seen, type, NULL);
      ast_t* unfolded = typealias_unfold_nested(type);

      if(unfolded == NULL)
        return NULL;

      ast_t* found = disallowed_ephemeral_walk(unfolded, allowed, which,
        seen, opt);
      ast_free_unattached(unfolded);
      return (found != NULL) ? type : NULL;
    }

    case TK_ARROW:
    {
      const void* known;

      if(!viewpoint_can_open(type))
        break;

      if(alias_memo_get(*seen, type, &known))
        return NULL;

      alias_memo_add(seen, type, NULL);
      ast_t* opened = viewpoint_open(type, opt);

      if(opened == NULL)
        return NULL;

      ast_t* found = disallowed_ephemeral_walk(opened, allowed, which, seen,
        opt);
      ast_free_unattached(opened);
      return (found != NULL) ? type : NULL;
    }

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
      break;

    default:
      return NULL;
  }

  *which = possible_ephemerals(type, opt) & ~allowed;
  return (*which != 0) ? type : NULL;
}

// The first part of `type` that can be an iso^ or a trn^ that isn't in
// `allowed`, or NULL. Sets `which` to the ones that it can be.
static ast_t* disallowed_ephemeral(ast_t* type, capset_t allowed,
  capset_t* which, pass_opt_t* opt)
{
  if((~allowed & (CAPSET_ISO_EPH | CAPSET_TRN_EPH)) == 0)
    return NULL;

  alias_memo_t* seen = NULL;
  ast_t* found = disallowed_ephemeral_walk(type, allowed, which, &seen, opt);
  alias_memo_free(seen);
  return found;
}

// `may_allow` is whether the type parameter can have another constraint, which
// that of a builtin type can't.
static void disallowed_ephemeral_frame(ast_t* part, capset_t which,
  bool may_allow, errorframe_t* errorf, pass_opt_t* opt)
{
  if(errorf == NULL)
    return;

  const char* caps = (which == CAPSET_ISO_EPH) ? "iso^" :
    (which == CAPSET_TRN_EPH) ? "trn^" : "iso^ or trn^";
  const char* type = ast_print_type(part, opt->strtab);

  if(ast_id(part) == TK_NOMINAL)
    ast_error_frame(errorf, part,
      "%s is ephemeral, and the type parameter doesn't allow %s", type, caps);
  else
    ast_error_frame(errorf, part,
      "%s can be %s, and the type parameter doesn't allow that", type, caps);

  bool written = ((ast_id(part) == TK_NOMINAL) ||
    (ast_id(part) == TK_TYPEPARAMREF)) && (type_eph(part) == TK_EPHEMERAL);

  if(written)
    ast_error_frame(errorf, part, may_allow ?
      "remove the ^, or give the type parameter a constraint with #any*, which "
      "allows iso^ and trn^" : "remove the ^");

  note_star_typeparam(errorf, part, part);
}

// typearg_meets_constraint, or typearg_meets_constraint_noting_guard if
// `guard_stopped` isn't NULL.
static bool meets_constraint(ast_t* typeparam, ast_t* typearg,
  ast_t* typeparams, ast_t* typeargs, errorframe_t* errorf, bool* guard_stopped,
  pass_opt_t* opt)
{
  if(guard_stopped != NULL)
    *guard_stopped = false;

  // Generic code relies on a concrete constraint capability for aliasing and
  // sendability, which capability subtyping doesn't keep: trn is a subtype
  // of box, but trn! is box, not trn. So the check is is_subtype_constraint
  // alone, which requires a concrete constraint capability to match exactly.
  //
  // A type parameter without a constraint has itself as the constraint, which
  // says nothing about an iso^ or a trn^. Generic code for a plain type
  // parameter can give one iso two names. So `typeparam` has to allow each iso^
  // and trn^ that `typearg` can be.
  capset_t which = 0;
  ast_t* ephemeral = disallowed_ephemeral(typearg, typeparam_capset(typeparam),
    &which, opt);

  if(ephemeral != NULL)
  {
    disallowed_ephemeral_frame(ephemeral, which, true, errorf, opt);
    return false;
  }

  ast_t* r_constraint = reify(ast_childidx(typeparam, 1), typeparams,
    typeargs, opt, true);
  // Method comparisons rely on constraint checks, so disable value rules even
  // when called from a value check.
  bool saved = opt->check.checking_value;
  opt->check.checking_value = false;
  bool ok = (guard_stopped != NULL) ?
    is_subtype_constraint_noting_guard(typearg, r_constraint, guard_stopped,
      opt) :
    is_subtype_constraint(typearg, r_constraint, errorf, opt);
  opt->check.checking_value = saved;
  ast_free_unattached(r_constraint);
  return ok;
}

bool typearg_meets_constraint(ast_t* typeparam, ast_t* typearg,
  ast_t* typeparams, ast_t* typeargs, errorframe_t* errorf, pass_opt_t* opt)
{
  return meets_constraint(typeparam, typearg, typeparams, typeargs, errorf,
    NULL, opt);
}

bool typearg_meets_constraint_noting_guard(ast_t* typeparam, ast_t* typearg,
  ast_t* typeparams, ast_t* typeargs, bool* guard_stopped, pass_opt_t* opt)
{
  return meets_constraint(typeparam, typearg, typeparams, typeargs, NULL,
    guard_stopped, opt);
}

bool typeargs_meet_constraints(ast_t* typeparams, ast_t* typeargs,
  pass_opt_t* opt)
{
  ast_t* typearg = ast_child(typeargs);

  for(ast_t* typeparam = ast_child(typeparams); typeparam != NULL;
    typeparam = ast_sibling(typeparam))
  {
    if(!typearg_meets_constraint(typeparam, typearg, typeparams, typeargs, NULL,
      opt))
      return false;

    typearg = ast_sibling(typearg);
  }

  return true;
}

bool typearg_concrete_if_required(ast_t* typeparam, ast_t* typearg,
  pass_opt_t* opt)
{
  if(is_concrete(typearg))
    return true;

  if(is_constructable(typeparam))
    return false;

  return !admits_only_concrete(ast_childidx(typeparam, 1), opt) ||
    admits_only_concrete(typearg, opt);
}

// As typearg_concrete_if_required, for each member if `typearg` is a union.
static bool members_concrete_if_required(ast_t* typeparam, ast_t* typearg,
  pass_opt_t* opt)
{
  switch(ast_id(typearg))
  {
    case TK_UNIONTYPE:
      for(ast_t* child = ast_child(typearg); child != NULL;
        child = ast_sibling(child))
      {
        if(!members_concrete_if_required(typeparam, child, opt))
          return false;
      }

      return true;

    case TK_ARROW:
    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = viewpoint_or_alias_open(typearg, opt);

      if(unfolded == NULL)
        return (ast_id(typearg) == TK_ARROW) &&
          typearg_concrete_if_required(typeparam, typearg, opt);

      bool ok = members_concrete_if_required(typeparam, unfolded, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    default:
      return typearg_concrete_if_required(typeparam, typearg, opt);
  }
}

bool explain_not_concrete(ast_t* type, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_TYPEPARAMREF:
      explain_not_constructable((ast_t*)ast_data(type), opt);
      return true;

    case TK_ARROW:
      return explain_not_concrete(ast_childidx(type, 1), opt);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return false;

      bool explained = explain_not_concrete(unfolded, opt);
      ast_free_unattached(unfolded);
      return explained;
    }

    default:
      return false;
  }
}

void report_typearg_not_concrete(ast_t* orig, ast_t* typeparam,
  ast_t* typearg, pass_opt_t* opt)
{
  ast_error(opt->check.errors, orig, "a constructable constraint can only be "
    "fulfilled by a concrete type argument");
  ast_error_continue(opt->check.errors, typearg, "argument: %s",
    ast_print_type(typearg, opt->strtab));
  ast_error_continue(opt->check.errors, typeparam, "constraint: %s",
    ast_print_type(ast_childidx(typeparam, 1), opt->strtab));

  explain_not_concrete(typearg, opt);
}

// Whether `typeparam` is the B of Array.init[B], the type of an element. It
// takes each type that Array itself does, see check_nominal_constraints. That
// includes a struct and a bare type, which a value of type B can be only
// because init does nothing with it that such a type doesn't allow, see
// array.pony.
static bool is_array_init_typeparam(ast_t* typeparam, pass_opt_t* opt)
{
  ast_t* method = typeparam_method(typeparam_source(typeparam));

  if((method == NULL) ||
    (ast_name(ast_childidx(method, 1)) != stringtab(opt->strtab, "init")))
    return false;

  ast_t* entity = ast_parent(ast_parent(method));

  return (entity != NULL) && (ast_id(entity) == TK_CLASS) &&
    (ast_name(ast_child(entity)) == stringtab(opt->strtab, "Array")) &&
    ast_in_builtin(entity);
}

// Whether `typearg` is `typeparam` itself. An iftype can narrow a type
// parameter, but it's still the same type.
static bool is_own_typearg(ast_t* typeparam, ast_t* typearg)
{
  return is_plain_typeparamref(typearg) &&
    (typeparam_root((ast_t*)ast_data(typearg)) == typeparam_root(typeparam));
}

// Whether `type`, from the constraint of one of `typeparams`, names one of them
// that gets a type argument other than itself.
static bool names_replaced_typeparam(ast_t* type, ast_t* typeparams,
  ast_t* typeargs)
{
  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    ast_t* typearg = find_typearg(type, typeparams, typeargs);

    return (typearg != NULL) &&
      !is_own_typearg((ast_t*)ast_data(type), typearg);
  }

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    if(names_replaced_typeparam(child, typeparams, typeargs))
      return true;
  }

  return false;
}

typearg_fault_t typearg_fault(ast_t* typeparam, ast_t* typearg,
  ast_t* typeparams, ast_t* typeargs, errorframe_t* errorf, pass_opt_t* opt)
{
  if(!is_array_init_typeparam(typeparam, opt))
  {
    if(is_bare(typearg, opt))
      return TYPEARG_BARE;

    // A type parameter can be a member of a union type, so a type argument
    // can't be a struct.
    if(type_union_member(typearg, opt) == UNION_MEMBER_STRUCT)
      return TYPEARG_STRUCT;
  }

  // A type parameter meets its own constraint, unless other type arguments
  // change what the constraint means. The check below is stricter: it can reject
  // a type parameter for the constraint that it has itself, such as
  // `((C iso | C val) & T box)`.
  if(is_own_typearg(typeparam, typearg) &&
    !names_replaced_typeparam(ast_childidx(typeparam, 1), typeparams, typeargs))
    return TYPEARG_OK;

  bool stopped;
  bool ok = typearg_meets_constraint_noting_guard(typeparam, typearg,
    typeparams, typeargs, &stopped, opt);

  if(!ok)
  {
    if(errorf != NULL)
      typearg_meets_constraint(typeparam, typearg, typeparams, typeargs, errorf,
        opt);

    return stopped ? TYPEARG_UNDECIDED : TYPEARG_OUTSIDE_CONSTRAINT;
  }

  if(!typearg_concrete_if_required(typeparam, typearg, opt))
    return TYPEARG_NOT_CONCRETE;

  return TYPEARG_OK;
}

typearg_fault_t typeargs_fault(ast_t* typeparams, ast_t* typeargs,
  pass_opt_t* opt)
{
  typearg_fault_t result = TYPEARG_OK;
  ast_t* typearg = ast_child(typeargs);

  for(ast_t* typeparam = ast_child(typeparams); typeparam != NULL;
    typeparam = ast_sibling(typeparam), typearg = ast_sibling(typearg))
  {
    typearg_fault_t fault = typearg_fault(typeparam, typearg, typeparams,
      typeargs, NULL, opt);

    if((fault == TYPEARG_UNDECIDED) &&
      !typearg_concrete_if_required(typeparam, typearg, opt))
      fault = TYPEARG_NOT_CONCRETE;

    if((fault != TYPEARG_OK) && (fault != TYPEARG_UNDECIDED))
      return fault;

    if(fault == TYPEARG_UNDECIDED)
      result = fault;
  }

  return result;
}

// Whether `def` is the class, primitive or actor made for a lambda, an object
// literal or a partial application. A mutation run also marks its methods.
static bool is_literal_class(ast_t* def)
{
  switch(ast_id(def))
  {
    case TK_CLASS:
    case TK_PRIMITIVE:
    case TK_ACTOR:
      return ast_checkflag(def, AST_FLAG_OBJECT_LITERAL);

    default:
      return false;
  }
}

static bool check_constraints_impl(ast_t* orig, ast_t* typeparams,
  ast_t* typeargs, bool report_errors, pass_opt_t* opt)
{
  ast_t* typeparam = ast_child(typeparams);
  ast_t* typearg = ast_child(typeargs);

  while(typeparam != NULL)
  {
    errorframe_t info = NULL;
    typearg_fault_t fault = typearg_fault(typeparam, typearg, typeparams,
      typeargs, report_errors ? &info : NULL, opt);

    if(fault == TYPEARG_BARE)
    {
      if(report_errors)
      {
        ast_error(opt->check.errors, typearg,
          "a bare type cannot be used as a type argument");
      }

      return false;
    }

    if(fault == TYPEARG_STRUCT)
    {
      if(report_errors)
      {
        ast_error(opt->check.errors, typearg,
          "a struct cannot be used as a type argument");
      }

      return false;
    }

    ast_t* owner = ast_parent(typeparams);

    // The class of a literal has copies of the type parameters around the
    // literal, and gets those as its type arguments. An iftype can narrow one,
    // or one that its constraint names, to a type outside the copied
    // constraint. That isn't an error. A program can't write the class in a
    // result, a field, a type alias or a provides list, so its type arguments
    // are the type parameters that were copied. In an inherited method or a
    // default argument, the type arguments of the trait or of the call replace
    // them, and those are checked there.
    //
    // The interface of a lambda type isn't safe in the same way. A program can
    // write a lambda type in all of those places, and they can give the
    // interface other type arguments. Nothing else checks some of those.
    //
    // The type parameter that stands for an enclosing `this` isn't a copy. Its
    // type argument is a viewpoint, so it is still checked.
    //
    // This is before the check for an unsatisfiable intersection, because a
    // narrowing in a branch that never runs can be one. The specialization that
    // is selected there doesn't matter.
    if((ast_id(typearg) == TK_TYPEPARAMREF) && (owner != NULL) &&
      is_literal_class(owner))
    {
      errorframe_discard(&info);
      typeparam = ast_sibling(typeparam);
      typearg = ast_sibling(typearg);
      continue;
    }

    // `typearg` can be a type parameter whose constraint no type satisfies.
    // Constructive refutation treats that constraint as uninhabited, so it can
    // select a different specialization from the one that runs.
    if(owner != NULL)
    {
      ast_t* tp_constraint = ast_childidx(typeparam, 1);
      ast_t* r_constraint = (ast_id(tp_constraint) != TK_NONE) ?
        reify(tp_constraint, typeparams, typeargs, opt, true) : NULL;
      bool bad_isect = guard_type_has_unsatisfiable_isect(typearg,
        r_constraint, opt) && guard_owner_involves_iftype_spec(owner, orig) &&
        !(report_errors &&
        guard_never_runs(orig, typearg, r_constraint, opt));
      ast_free_unattached(r_constraint);

      if(bad_isect)
      {
        if(report_errors)
        {
          ast_error(opt->check.errors, typearg,
            "unsatisfiable or mixed-capability intersection '%s' cannot be "
            "used as a type argument for a type or method with iftype "
            "specializations", ast_print_type(typearg, opt->strtab));
        }

        errorframe_discard(&info);
        return false;
      }
    }

    if((fault == TYPEARG_OUTSIDE_CONSTRAINT) || (fault == TYPEARG_UNDECIDED))
    {
      if(!report_errors)
        return false;

      ast_t* constraint = ast_childidx(typeparam, 1);
      ast_t* r_constraint = reify(constraint, typeparams, typeargs, opt, true);
      bool ok = guard_never_runs(orig, typearg, r_constraint, opt);

      if(ok)
      {
        errorframe_discard(&info);
      } else {
        errorframe_t frame = NULL;
        ast_error_frame(&frame, orig,
          "type argument is outside its constraint");
        ast_error_frame(&frame, typearg,
          "argument: %s", ast_print_type(typearg, opt->strtab));

        // The constraint of a type parameter with no constraint, or with only
        // #any, is the type parameter.
        if(is_own_constraint(constraint, typeparam))
          ast_error_frame(&frame, typeparam,
            "constraint: #any, which is the same as no constraint");
        else
          ast_error_frame(&frame, typeparam,
            "constraint: %s", ast_print_type(r_constraint, opt->strtab));

        errorframe_append(&frame, &info);
        errorframe_report(&frame, opt->check.errors);
      }

      ast_free_unattached(r_constraint);

      if(!ok)
        return false;

      // typearg_fault stops at the constraint.
      if(!typearg_concrete_if_required(typeparam, typearg, opt))
        fault = TYPEARG_NOT_CONCRETE;
    }

    // In code that never runs, the members of a union don't have to be the same
    // type. Each still has to be concrete.
    if((fault == TYPEARG_NOT_CONCRETE) && !(report_errors &&
      members_concrete_if_required(typeparam, typearg, opt) &&
      guard_never_runs(orig, typearg, NULL, opt)))
    {
      if(report_errors)
        report_typearg_not_concrete(orig, typeparam, typearg, opt);

      return false;
    }

    typeparam = ast_sibling(typeparam);
    typearg = ast_sibling(typearg);
  }

  pony_assert(typeparam == NULL);
  pony_assert(typearg == NULL);
  return true;
}

bool check_constraints(ast_t* orig, ast_t* typeparams, ast_t* typeargs,
  bool report_errors, pass_opt_t* opt)
{
  if(reify_has_any_arrow(typeargs))
  {
    ast_t* reduced_args = ast_dup(typeargs);
    reify_reduce_all_arrows(&reduced_args, true, opt);
    fold_unions(&reduced_args, opt);
    bool ok = check_constraints_impl(orig, typeparams, reduced_args,
      report_errors, opt);
    ast_free_unattached(reduced_args);
    return ok;
  }

  return check_constraints_impl(orig, typeparams, typeargs, report_errors,
    opt);
}

// Reports an error if the type argument of `ast`, a type with one plain type
// parameter, can be an iso^ or a trn^ and `ast` isn't in code that never runs.
static bool check_no_ephemeral_typearg(ast_t* ast, pass_opt_t* opt)
{
  ast_t* typearg = ast_child(ast_childidx(ast, 2));
  capset_t which = 0;
  ast_t* ephemeral = (typearg != NULL) ?
    disallowed_ephemeral(typearg, CAPSET_ANY, &which, opt) : NULL;

  if((ephemeral == NULL) || guard_never_runs(ast, typearg, NULL, opt))
    return true;

  errorframe_t frame = NULL;
  ast_error_frame(&frame, ast, "type argument is outside its constraint");
  disallowed_ephemeral_frame(ephemeral, which, false, &frame, opt);
  errorframe_report(&frame, opt->check.errors);
  return false;
}

// Whether `ast` is the left side of a viewpoint, or part of it, and the
// compiler put it there. It is then the type of a value that was read through,
// and the constraints of that type were checked where the value got it. Outside
// an iftype branch, or in a literal, its type arguments can name a type
// parameter without the narrowing they need. That does no harm: a viewpoint
// uses only the capability of its left side. A program can write an alias
// there, and the constraints of that one do need a check.
static bool in_viewpoint_origin(ast_t* ast)
{
  for(ast_t* parent = ast_parent(ast); parent != NULL;
    ast = parent, parent = ast_parent(parent))
  {
    switch(ast_id(parent))
    {
      case TK_ARROW:
        if((ast_child(parent) == ast) && !ast_arrow_has_unbuilt_left(parent))
          return true;
        break;

      case TK_TYPEARGS:
      case TK_NOMINAL:
      case TK_TYPEALIASREF:
      case TK_UNIONTYPE:
      case TK_ISECTTYPE:
      case TK_TUPLETYPE:
        break;

      default:
        return false;
    }
  }

  return false;
}

// Whether `type` is a struct, also if it's an alias of one or seen through a
// viewpoint. A viewpoint can only change the capability.
static bool names_struct(ast_t* type, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
    {
      ast_t* def = (ast_t*)ast_data(type);
      return (def != NULL) && (ast_id(def) == TK_STRUCT);
    }

    case TK_ARROW:
      return names_struct(ast_childidx(type, 1), opt);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return false;

      bool ok = names_struct(unfolded, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    default:
      return false;
  }
}

bool check_nominal_constraints(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_NOMINAL);
  ast_t* def = (ast_t*)ast_data(ast);

  if(def == NULL)
    return false;

  // For a struct S, the methods of Array[S] have types such as
  // ArrayValues[S, ...], which is valid only when the compiler writes it.
  if(is_addressof_type(def, opt) || is_addressof_type(opt->check.frame->type,
    opt))
    return true;

  // Special case: don't check the constraint of a Pointer or an Array. These
  // builtin types have no constraint on their type parameter, and it is safe
  // to bind a struct as a type argument (which is not safe on any user defined
  // type, as that type might then be used for pattern matching). A type
  // parameter with #send* or #any* still can't be one, as in
  // typearg_meets_constraint. A bare lambda can be one too. If a type outside
  // the builtin package could have one, can_become_bare in pass/finalisers.c
  // would miss it, and a _final could send a message.
  if(is_pointer(ast) || is_literal(ast, "Array"))
    return check_no_ephemeral_typearg(ast, opt);

  ast_t* typeparams = ast_childidx(def, 1);
  ast_t* typeargs = ast_childidx(ast, 2);

  if(!reify_defaults(typeparams, typeargs, true, opt))
    return false;

  if(in_viewpoint_origin(ast))
    return true;

  if(is_nullable_pointer(ast))
  {
    // NullablePointer[A] must be bound to a struct.
    pony_assert(ast_childcount(typeargs) == 1);
    ast_t* typeparam = ast_child(typeparams);
    ast_t* typearg = ast_child(typeargs);
    bool ok = names_struct(typearg, opt) ||
      ((ast_id(typearg) == TK_TYPEPARAMREF) &&
      (ast_data(typearg) == typeparam));

    if(!ok)
    {
      ast_error(opt->check.errors, ast,
        "%s is not allowed: "
        "the type argument to NullablePointer must be a struct",
        ast_print_type(ast, opt->strtab));

      return false;
    }

    return check_no_ephemeral_typearg(ast, opt);
  }

  return check_constraints(typeargs, typeparams, typeargs, true, opt);
}

bool check_alias_ref_constraints(pass_opt_t* opt, ast_t* ast)
{
  pony_assert(ast_id(ast) == TK_TYPEALIASREF);
  ast_t* def = (ast_t*)ast_data(ast);
  pony_assert(def != NULL);

  if(is_addressof_type(opt->check.frame->type, opt))
    return true;

  ast_t* typeparams = ast_childidx(def, 1);
  ast_t* typeargs = ast_childidx(ast, 1);

  if(!reify_defaults(typeparams, typeargs, true, opt))
    return false;

  if(in_viewpoint_origin(ast))
    return true;

  return check_constraints(typeargs, typeparams, typeargs, true, opt);
}
