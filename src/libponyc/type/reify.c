#include "reify.h"
#include "../pkg/program.h"
#include "../pass/expr.h"
#include "../pass/flatten.h"
#include "../pass/names.h"
#include "../pass/traits.h"
#include "../pass/typealias_recursion.h"
#include "isect.h"
#include "subtype.h"
#include "typealias.h"
#include "typeparam.h"
#include "type_assume.h"
#include "viewpoint.h"
#include "written_type.h"
#include "assemble.h"
#include "intersect.h"
#include "alias.h"
#include "../ast/frame.h"
#include "../ast/token.h"
#include "../ast/astbuild.h"
#include "../pkg/package.h"
#include "../../libponyrt/ds/fun.h"
#include "../../libponyrt/ds/hash.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <string.h>
#include "cap.h"
#include "guard.h"

typedef enum
{
  REIFY_NONREC_OFF,
  REIFY_NONREC_CHECK_ALIASES,
  REIFY_NONREC_EARLY
} reify_nonrec_mode_t;

static void reify_reduce_arrow_lefts_impl(ast_t* type,
  reify_nonrec_mode_t nonrec_mode, pass_opt_t* opt);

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

static bool arrow_ready_for_nonrec(ast_t* ast, bool in_typeargs,
  reify_nonrec_mode_t nonrec_mode, pass_opt_t* opt)
{
  if(nonrec_mode == REIFY_NONREC_CHECK_ALIASES)
    return viewpoint_typeparams_have_caps(ast) && names_resolved(ast) &&
      !viewpoint_waits_for_aliases(ast);

  if(nonrec_mode == REIFY_NONREC_EARLY)
    return viewpoint_typeparams_have_caps(ast) && names_resolved(ast) &&
      (find_illegal_alias(opt, ast) == NULL);

  return viewpoint_can_reduce_arrow_in(ast, in_typeargs);
}

// Non-NULL while tracking whether reifying a default simplified an arrow or an
// intersection.
static __pony_thread_local bool* reify_default_simplified_flag = NULL;
// True while building a pre-reduction default AST so flatten_substituted keeps
// TK_ISECTTYPE nodes intact.
static __pony_thread_local bool reify_no_flatten_isects = false;
// True while reifying a default whose prechecks will be committed, so
// reify_ast_impl keeps AST_FLAG_ISECT_CHECKED on inner default type arguments
// that a committed precheck covers.
static __pony_thread_local bool reify_preserve_default_stamps = false;

// Reduces the viewpoint `*astp`. `in_typeargs` is whether it is, or is going to
// be, in a list of type arguments.
static void reify_arrow(ast_t** astp, bool in_typeargs,
  reify_nonrec_mode_t nonrec_mode, pass_opt_t* opt)
{
  ast_t* ast = *astp;
  pony_assert(ast_id(ast) == TK_ARROW);

  if(!arrow_ready_for_nonrec(ast, in_typeargs, nonrec_mode, opt))
    return;

  ast_t* right = ast_childidx(ast, 1);

  if(viewpoint_recorded_type(ast) == NULL)
    reify_reduce_arrow_lefts_impl(right, nonrec_mode, opt);

  ast_t* r_type = viewpoint_reduce(ast, ast_child(ast), in_typeargs, opt);

  if(r_type != NULL)
  {
    if(reify_default_simplified_flag != NULL)
      *reify_default_simplified_flag = true;

    ast_replace(astp, r_type);
  }
}

static bool is_alias_typeargs(ast_t* ast, bool* alias_resolved,
  reify_nonrec_mode_t nonrec_mode)
{
  if((nonrec_mode != REIFY_NONREC_OFF) ||
    (ast_id(ast) != TK_TYPEARGS) || (ast_parent(ast) == NULL) ||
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
  reify_nonrec_mode_t nonrec_mode, pass_opt_t* opt)
{
  ast_t* ast = *astp;

  if(ast_id(ast) == TK_ARROW)
  {
    if((viewpoint_recorded_type(ast) == NULL) &&
      !viewpoint_typeparams_have_caps(ast))
      return;

    ast_t* left = ast_child(ast);
    reduce_deferred_arrows(&left, in_typeargs, nonrec_mode, opt);
    reify_arrow(astp, in_typeargs, nonrec_mode, opt);
    return;
  }

  if(!viewpoint_defers_arrow_container(ast))
    return;

  bool alias_resolved = false;
  bool check_alias_args = is_alias_typeargs(ast, &alias_resolved, nonrec_mode);

  if(ast_id(ast) == TK_TYPEARGS)
    in_typeargs = true;

  ast_t* child = ast_child(ast);

  while(child != NULL)
  {
    bool was_arrow = (ast_id(child) == TK_ARROW);

    if(!check_alias_args ||
      (alias_typearg_defer_action(ast, child, alias_resolved) !=
        TYPEALIAS_ARROW_DEFER))
      reduce_deferred_arrows(&child, in_typeargs, nonrec_mode, opt);

    if(was_arrow)
      child = typeexpr_hoist_same_kind_child(child);

    child = ast_sibling(child);
  }
}


typedef struct reify_temp_reduce_t
{
  ast_t* const* temps;
  size_t pos;
  size_t count;
} reify_temp_reduce_t;

static bool tree_has_temp(ast_t* ast, const reify_temp_reduce_t* temp_reduce)
{
  if((ast == NULL) || (temp_reduce == NULL))
    return false;

  if(ast_id(ast) == TK_TYPEPARAMREF)
  {
    ast_t* ref_def = (ast_t*)ast_data(ast);

    if(ref_def != NULL)
    {
      ast_t* root = typeparam_root(ref_def);

      for(size_t j = temp_reduce->pos; j < temp_reduce->count; j++)
      {
        if(root == temp_reduce->temps[j])
          return true;
      }
    }
  }

  for(ast_t* c = ast_child(ast); c != NULL; c = ast_sibling(c))
  {
    if(tree_has_temp(c, temp_reduce))
      return true;
  }

  return false;
}

static bool arrow_tree_has_temp_left(ast_t* ast,
  const reify_temp_reduce_t* temp_reduce)
{
  if((ast == NULL) || (temp_reduce == NULL))
    return false;

  if((ast_id(ast) == TK_ARROW) && tree_has_temp(ast_child(ast), temp_reduce))
    return true;

  for(ast_t* c = ast_child(ast); c != NULL; c = ast_sibling(c))
  {
    if(arrow_tree_has_temp_left(c, temp_reduce))
      return true;
  }

  return false;
}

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

static bool arrow_deferred_for_isect(ast_t* arrow, bool defer_alias_arrows,
  const reify_temp_reduce_t* temp_reduce)
{
  return defer_alias_arrows && arrow_has_alias_or_isect(arrow) &&
    !arrow_tree_has_temp_left(arrow, temp_reduce);
}

static void reduce_or_defer_arrow(ast_t** astp, bool in_typeargs,
  bool defer_alias_arrows, const reify_temp_reduce_t* temp_reduce,
  reify_nonrec_mode_t nonrec_mode, pass_opt_t* opt)
{
  if(!arrow_deferred_for_isect(*astp, defer_alias_arrows, temp_reduce))
    reify_arrow(astp, in_typeargs, nonrec_mode, opt);
}

static void flatten_substituted(ast_t** astp, ast_t** before, size_t count,
  typealias_precheck_t** prechecks, bool nonrec_check);

static void reify_reduce_all_arrows_impl(ast_t** astp, bool in_typeargs,
  bool defer_structural, bool defer_alias_arrows,
  const reify_temp_reduce_t* temp_reduce, reify_nonrec_mode_t nonrec_mode,
  pass_opt_t* opt)
{
  ast_t* ast = *astp;

  if(ast_id(ast) == TK_ARROW)
  {
    ast_t* left = ast_child(ast);

    if(viewpoint_recorded_type(ast) == NULL)
      reify_reduce_all_arrows_impl(&left, in_typeargs, false,
        defer_alias_arrows, temp_reduce, nonrec_mode, opt);

    if(!defer_structural)
    {
      reduce_or_defer_arrow(astp, in_typeargs, defer_alias_arrows, temp_reduce,
        nonrec_mode, opt);
      ast = *astp;
    }

    if(ast_id(ast) == TK_ARROW)
    {
      ast_t* new_right = ast_childidx(ast, 1);
      bool reduce_inner_temp = arrow_tree_has_temp_left(new_right, temp_reduce);
      reify_reduce_all_arrows_impl(&new_right, in_typeargs,
        !reduce_inner_temp, defer_alias_arrows, temp_reduce, nonrec_mode, opt);

      if(reduce_inner_temp && !defer_structural)
        reduce_or_defer_arrow(astp, in_typeargs, defer_alias_arrows,
          temp_reduce, nonrec_mode, opt);

      return;
    }
  }

  bool child_in_typeargs = false;

  if(ast_id(ast) == TK_TYPEARGS)
    child_in_typeargs = true;
  else if((ast_id(ast) == TK_UNIONTYPE) || (ast_id(ast) == TK_ISECTTYPE) ||
    (ast_id(ast) == TK_TUPLETYPE) || ast_is_dispatch_this(ast))
    child_in_typeargs = in_typeargs;

  bool child_defer = defer_structural && viewpoint_defers_arrow_container(ast);
  bool alias_resolved = false;
  bool check_alias_args = is_alias_typeargs(ast, &alias_resolved, nonrec_mode);

  bool is_compound = !typealias_keeping_isects() &&
    ((ast_id(ast) == TK_UNIONTYPE) || (ast_id(ast) == TK_ISECTTYPE));
  bool has_arrow_child = false;

  if(is_compound)
  {
    for(ast_t* c = ast_child(ast); c != NULL; c = ast_sibling(c))
    {
      if(ast_id(c) == TK_ARROW)
      {
        has_arrow_child = true;
        break;
      }
    }
  }

  ast_t* before_stack[8];
  ast_t** before = NULL;
  size_t before_count = 0;

  if(has_arrow_child)
  {
    before_count = ast_childcount(ast);
    before = (before_count <= 8) ? before_stack :
      (ast_t**)ponyint_pool_alloc_size(before_count * sizeof(ast_t*));
    size_t idx = 0;

    for(ast_t* c = ast_child(ast); c != NULL; c = ast_sibling(c), idx++)
      before[idx] = c;
  }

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
    reify_reduce_all_arrows_impl(&child, child_in_typeargs, arg_defer,
      defer_alias_arrows, temp_reduce, nonrec_mode, opt);

    if(was_arrow && (before == NULL))
      child = typeexpr_hoist_same_kind_child(child);

    child = ast_sibling(child);
  }

  if(before != NULL)
  {
    flatten_substituted(astp, before, before_count, NULL,
      nonrec_mode == REIFY_NONREC_CHECK_ALIASES);

    if(before != before_stack)
      ponyint_pool_free_size(before_count * sizeof(ast_t*), before);
  }

  if((*astp != NULL) && ast_is_dispatch_this(*astp))
    viewpoint_reduce_dispatch_this(astp, opt);
}

void reify_reduce_all_arrows(ast_t** astp, bool in_typeargs, pass_opt_t* opt)
{
  reify_reduce_all_arrows_impl(astp, in_typeargs, false, false, NULL,
    REIFY_NONREC_OFF, opt);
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

static void reify_reduce_arrow_lefts_impl(ast_t* type,
  reify_nonrec_mode_t nonrec_mode, pass_opt_t* opt)
{
  if(type == NULL)
    return;

  switch(ast_id(type))
  {
    case TK_ARROW:
    {
      AST_GET_CHILDREN(type, left, right);

      if((viewpoint_recorded_type(type) == NULL) && reify_has_any_arrow(left))
        reify_reduce_all_arrows_impl(&left, false, false, false, NULL,
          nonrec_mode, opt);

      reify_reduce_arrow_lefts_impl(right, nonrec_mode, opt);
      return;
    }

    case TK_TYPEALIASREF:
      for(ast_t* arg = ast_child(ast_childidx(type, 1)); arg != NULL;
        arg = ast_sibling(arg))
        reify_reduce_arrow_lefts_impl(arg, nonrec_mode, opt);
      return;

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
        reify_reduce_arrow_lefts_impl(child, nonrec_mode, opt);
      return;

    default:
      return;
  }
}

void reify_reduce_arrow_lefts(ast_t* type, pass_opt_t* opt)
{
  reify_reduce_arrow_lefts_impl(type, REIFY_NONREC_OFF, opt);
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
        !viewpoint_waits_for_aliases(type) &&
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

      if(!viewpoint_waits_for_aliases(r) && is_bare(r, ctx->opt) &&
        cap_compatible_with_bare(ctx->cap))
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

// Whether `type` can have a recursive alias as a part outside of type
// arguments, also through other aliases. Doesn't look into an intersection or a
// viewpoint, because apply_modifier handles those. False if the names in the
// aliases of the program aren't resolved yet, because then no alias can be
// opened.
static bool may_have_recursive_part(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_TUPLETYPE:
      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      {
        if(may_have_recursive_part(c))
          return true;
      }

      return false;

    case TK_TYPEALIASREF:
      return program_aliases_resolved((ast_t*)ast_data(type)) &&
        leads_to_recursive_alias(type, false);

    default:
      return false;
  }
}

// `typearg` with `modifier`, which can be TK_NONE. The result can be `typearg`.
// A recursive alias in it stays a reference if one can stand for the result.
// Opening it would double the type with each level of aliases such as
// `type W1[X, Y] is W0[W0[X, Y], Y]`. apply_modifier opens it, because most of
// its callers need the parts of a value's type.
static ast_t* modify_typearg(ast_t* typearg, token_id modifier,
  pass_opt_t* opt)
{
  if((modifier == TK_NONE) || !may_have_recursive_part(typearg) ||
    viewpoint_waits_for_aliases(typearg))
    return apply_modifier(typearg, modifier, opt);

  if(ast_id(typearg) != TK_TYPEALIASREF)
  {
    ast_t* modified = ast_from(typearg, ast_id(typearg));
    bool changed = false;

    for(ast_t* c = ast_child(typearg); c != NULL; c = ast_sibling(c))
    {
      ast_t* part = modify_typearg(c, modifier, opt);
      changed = changed || (part != c);
      ast_append(modified, part);
    }

    if(changed)
      return modified;

    ast_free_unattached(modified);
    return typearg;
  }

  ast_t* modified = NULL;

  if(typealias_is_recursive((ast_t*)ast_data(typearg)))
  {
    modified = typealias_modified(typearg, modifier, opt);
  } else {
    ast_t* opened = typealias_unfold_nested_keep_recursive(typearg);

    if(opened != NULL)
    {
      modified = modify_typearg(opened, modifier, opt);

      if(modified == opened)
        modified = typearg;

      ast_free_unattached(opened);
    }
  }

  return (modified != NULL) ? modified :
    apply_modifier(typearg, modifier, opt);
}

// `typearg` with the recorded changes of `ref`, for which cap_series_eph_only
// is true, one at a time. The result can be `typearg`.
static ast_t* modify_typearg_by_series(ast_t* typearg, ast_t* ref,
  pass_opt_t* opt)
{
  token_id modifiers[CAP_MODIFIERS_MAX];
  int count = cap_series_modifiers(ref, modifiers);

  if(count < 0)
    return apply_eph_changes(typearg, ref, opt);

  ast_t* result = typearg;

  for(int i = 0; i < count; i++)
  {
    ast_t* next = modify_typearg(result, modifiers[i], opt);

    if((result != typearg) && (result != next))
      ast_free_unattached(result);

    result = next;
  }

  return result;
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
    result = modify_typearg_by_series(typearg, ref, opt);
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
      ast_t* modified = modify_typearg(typearg, type_eph(ref), opt);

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

  if(!is_alias_typearg(ref))
    return false;

  // With the flag, `ref` itself took the place of another type parameter or of
  // a union.
  if(ast_checkflag(ref, AST_FLAG_NOT_CONSTRUCTABLE))
    return true;

  // A copy of `def` that ponyc made is the same type parameter under a new
  // name. Its own constraint says whether it's constructable, so it doesn't
  // need the flag. That's also so if `def` is another copy with another
  // constraint, as when two methods are compared.
  if(ast_id(typearg) == TK_TYPEPARAMREF)
  {
    ast_t* arg_def = (ast_t*)ast_data(typearg);

    if((program_alpha_origin(arg_def) != NULL) &&
      (typeparam_source(arg_def) == typeparam_source(def)))
      return false;
  }

  return !is_constructable(def);
}

typedef enum
{
  REIFY_ARROWS_REDUCE,
  REIFY_ARROWS_DEFER_STRUCTURAL,
  REIFY_ARROWS_DEFER_ALL
} reify_arrow_mode_t;

// What `typearg`, the type argument of a class or a method, has to be as a
// member of a union, or NULL if it can stay as it is. It's a type of its own,
// so its equivalent tuples are joined before those of the union. The caller
// frees the result.
static ast_t* typearg_in_union(pass_opt_t* opt, ast_t* typearg)
{
  // Before this pass, types can't be compared. So the signature of an inherited
  // method has the tuples of both unions in one.
  if((opt == NULL) || (opt->program_pass < PASS_EXPR))
    return NULL;

  // If ponyc can't tell, the type argument stays as it is.
  bool undecided = false;
  return type_join_own_tuples(opt, JOIN_EXACT, typearg, &undecided);
}

// Whether `type` is a member of a union, or can be one because it's a type
// argument of an alias. Also if it's seen through viewpoints there, as the X in
// `(this->X | None)` is.
static bool is_part_of_union(ast_t* type)
{
  ast_t* parent = ast_parent(type);

  while((parent != NULL) && (ast_id(parent) == TK_ARROW) &&
    (ast_childidx(parent, 1) == type))
  {
    type = parent;
    parent = ast_parent(type);
  }

  return ((parent != NULL) && (ast_id(parent) == TK_UNIONTYPE)) ||
    typealias_has_typearg(type);
}

static void reify_typeparamref(pass_opt_t* opt, ast_t** astp, ast_t* typeparams,
  ast_t* typeargs, reify_arrow_mode_t arrow_mode, bool defer_alias_arrows,
  reify_nonrec_mode_t nonrec_mode, typealias_precheck_t** prechecks,
  bool in_typeargs)
{
  ast_t* ast = *astp;
  pony_assert(ast_id(ast) == TK_TYPEPARAMREF);

  ast_t* typearg = find_typearg(ast, typeparams, typeargs);
  if (typearg == NULL)
    return;

  // The type argument of an alias isn't a type of its own, because the alias is
  // only another way to write a type.
  ast_t* settled = (is_part_of_union(ast) &&
    !is_alias_typeparam(typeparam_root((ast_t*)ast_data(ast)))) ?
    typearg_in_union(opt, typearg) : NULL;

  if(settled != NULL)
    typearg = settled;

  ast_t* orig_typearg = typearg;
  bool needs_reduce = !cap_series_empty(ast) || (type_eph(ast) != TK_NONE) ||
    type_starts_with_pending_capset(ast);
  bool arg_in_typeargs = in_typeargs || viewpoint_in_typeargs(ast);
  ast_t* reduced = NULL;

  if((arrow_mode == REIFY_ARROWS_REDUCE) && !defer_alias_arrows &&
    reify_has_any_arrow(typearg))
  {
    reduced = ast_dup(typearg);
    reify_reduce_all_arrows_impl(&reduced, arg_in_typeargs, false, false, NULL,
      nonrec_mode, opt);
    typearg = reduced;
  } else if(needs_reduce && type_has_deferred_arrow(typearg)) {
    reduced = ast_dup(typearg);
    reduce_deferred_arrows(&reduced, arg_in_typeargs, nonrec_mode, opt);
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

  if(settled != r_type)
    ast_free_unattached(settled);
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


static int find_typeparam_index(ast_t* ref, ast_t* typeparams)
{
  ast_t* ref_def = (ast_t*)ast_data(ref);

  if(ref_def == NULL)
    return -1;

  ast_t* ref_root = typeparam_root(ref_def);
  int i = 0;

  for(ast_t* tp = ast_child(typeparams); tp != NULL; tp = ast_sibling(tp), i++)
  {
    if(typeparam_root(tp) == ref_root)
      return i;
  }

  return -1;
}

const char* find_dangling_default_ref(ast_t* ast, ast_t* typeparams,
  size_t pos)
{
  if(ast == NULL)
    return NULL;

  if(ast_id(ast) == TK_TYPEPARAMREF)
  {
    int idx = find_typeparam_index(ast, typeparams);

    if((idx >= 0) && ((size_t)idx >= pos))
      return ast_name(ast_child(ast_childidx(typeparams, (size_t)idx)));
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
  const reify_temp_reduce_t* temp_reduce, reify_nonrec_mode_t nonrec_mode,
  typealias_precheck_t** prechecks, bool in_typeargs, bool canonicalize_unused,
  pass_opt_t* opt, bool duplicate);

void reify_mark_copied_arrows(ast_t* type)
{
  if(type == NULL)
    return;

  if(ast_id(type) == TK_ARROW)
    ast_arrow_mark_provenance(type);

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
    reify_mark_copied_arrows(child);
}

bool reify_has_deferred_default(ast_t* ast)
{
  if(ast == NULL)
    return false;

  if(((ast_id(ast) == TK_TYPEARGS) || (ast_id(ast) == TK_NONE)) &&
    ast_checkflag(ast, AST_FLAG_DEFAULT_DEFERRED))
    return true;

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    if(reify_has_deferred_default(child))
      return true;
  }

  return false;
}

bool reify_has_deferred_default_outside_narrowings(ast_t* ast)
{
  if(ast == NULL)
    return false;

  token_id id = ast_id(ast);

  if(id == TK_IFTYPE)
    return false;

  if(((id == TK_TYPEARGS) || (id == TK_NONE)) &&
    ast_checkflag(ast, AST_FLAG_DEFAULT_DEFERRED))
    return true;

  bool skip_guarded = ((id == TK_FUN) || (id == TK_BE) || (id == TK_NEW)) &&
    (ast_id(ast_childidx(ast, 5)) != TK_NONE);
  size_t idx = 0;

  for(ast_t* child = ast_child(ast); child != NULL;
    child = ast_sibling(child), idx++)
  {
    if(skip_guarded && ((idx == 3) || (idx == 4) || (idx == 5) || (idx == 7)))
      continue;

    if(reify_has_deferred_default_outside_narrowings(child))
      return true;
  }

  return false;
}

static bool has_deferred_child(ast_t* ast)
{
  if(ast == NULL)
    return false;

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    if(reify_has_deferred_default(child))
      return true;
  }

  return false;
}

static ast_t* next_wider_typeparam(ast_t* def)
{
  ast_t* parent = typeparam_parent(def);

  if(parent != NULL)
    return parent;

  ast_t* original = (ast_t*)ast_data(def);
  return (original != def) ? original : NULL;
}

// Reifies `defarg`, a reference to an alias that is the default of an alias's
// type parameter. AST_FLAG_NOT_CONSTRUCTABLE only stays on a type in a place
// where it counts, so this does it in the type arguments of an alias. Never
// mutates or consumes `defarg`.
static ast_t* reify_alias_default(ast_t* defarg, ast_t* typeparams,
  ast_t* typeargs, reify_arrow_mode_t arrow_mode, bool defer_alias_arrows,
  const reify_temp_reduce_t* temp_reduce, reify_nonrec_mode_t nonrec_mode,
  pass_opt_t* opt)
{
  ast_t* ref = ast_from(defarg, TK_TYPEALIASREF);
  ast_t* args = ast_from(defarg, TK_TYPEARGS);
  ast_add(ref, args);
  ast_add(args, ast_dup(defarg));
  reify_impl(args, typeparams, typeargs, arrow_mode, defer_alias_arrows,
    temp_reduce, nonrec_mode, NULL, true, false, opt, false);
  ast_t* reified = ast_pop(args);
  ast_set_scope(reified, NULL);
  ast_free(ref);
  return reified;
}

static ast_t* reify_default_raw(ast_t* typeparam, ast_t* defarg,
  ast_t* typeparams, ast_t* typeargs_so_far, reify_arrow_mode_t arrow_mode,
  bool defer_alias_arrows, const reify_temp_reduce_t* temp_reduce,
  reify_nonrec_mode_t nonrec_mode, pass_opt_t* opt)
{
  if(is_alias_typeparam(typeparam) && (ast_id(defarg) == TK_TYPEALIASREF))
    return reify_alias_default(defarg, typeparams, typeargs_so_far, arrow_mode,
      defer_alias_arrows, temp_reduce, nonrec_mode, opt);

  ast_t* reified = reify_impl(defarg, typeparams, typeargs_so_far, arrow_mode,
    defer_alias_arrows, temp_reduce, nonrec_mode, NULL, true, false, opt,
    true);

  if(default_is_not_constructable(typeparam, reified, typeparams,
    typeargs_so_far))
    ast_setflag(reified, AST_FLAG_NOT_CONSTRUCTABLE);

  return reified;
}

static const char* find_dangling_outside_eliminable_pos(ast_t* ast,
  ast_t* typeparams, size_t pos)
{
  if(ast == NULL)
    return NULL;

  if(ast_id(ast) == TK_ARROW)
  {
    ast_t* left = ast_child(ast);

    for(ast_t* rest = ast_sibling(left); rest != NULL; rest = ast_sibling(rest))
    {
      const char* name = find_dangling_outside_eliminable_pos(rest, typeparams,
        pos);

      if(name != NULL)
        return name;
    }

    return NULL;
  }

  if(ast_id(ast) == TK_TYPEALIASREF)
    return NULL;

  if(ast_id(ast) == TK_TYPEPARAMREF)
  {
    int idx = find_typeparam_index(ast, typeparams);

    if((idx >= 0) && ((size_t)idx >= pos))
      return ast_name(ast_child(ast_childidx(typeparams, (size_t)idx)));
  }

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    const char* name = find_dangling_outside_eliminable_pos(child, typeparams,
      pos);

    if(name != NULL)
      return name;
  }

  return NULL;
}

static const char* find_dangling_temp_ref(ast_t* ast, ast_t* const* temps,
  ast_t* typeparams, size_t pos, size_t count)
{
  if(ast == NULL)
    return NULL;

  if(ast_id(ast) == TK_TYPEPARAMREF)
  {
    ast_t* ref_def = (ast_t*)ast_data(ast);

    if(ref_def != NULL)
    {
      ast_t* root = typeparam_root(ref_def);

      for(size_t j = pos; j < count; j++)
      {
        if(root == temps[j])
          return ast_name(ast_child(ast_childidx(typeparams, j)));
      }
    }
  }

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    const char* name = find_dangling_temp_ref(child, temps, typeparams, pos,
      count);

    if(name != NULL)
      return name;
  }

  return NULL;
}

static bool tree_has_waiting_alias(ast_t* ast)
{
  if(ast == NULL)
    return false;

  if((ast_id(ast) == TK_TYPEALIASREF) && viewpoint_waits_for_aliases(ast))
    return true;

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    if(tree_has_waiting_alias(child))
      return true;
  }

  return false;
}

static bool tree_has_typealiasref(ast_t* ast)
{
  if(ast == NULL)
    return false;

  if(ast_id(ast) == TK_TYPEALIASREF)
    return true;

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    if(tree_has_typealiasref(child))
      return true;
  }

  return false;
}

static void ast_stack_push(ast_t*** stack, size_t* len, size_t* cap,
  ast_t* node)
{
  if(*len == *cap)
  {
    size_t new_cap = (*cap == 0) ? 16 : (*cap * 2);
    ast_t** grown = (ast_t**)ponyint_pool_alloc_size(new_cap * sizeof(ast_t*));

    if(*stack != NULL)
    {
      memcpy(grown, *stack, *len * sizeof(ast_t*));
      ponyint_pool_free_size(*cap * sizeof(ast_t*), *stack);
    }

    *stack = grown;
    *cap = new_cap;
  }

  (*stack)[(*len)++] = node;
}

static size_t deferred_ptr_hash(ast_t* ast)
{
  return ponyint_hash_ptr(ast);
}

static bool deferred_ptr_cmp(ast_t* a, ast_t* b)
{
  return a == b;
}

DECLARE_HASHMAP(deferred_node_set, deferred_node_set_t, ast_t);
DEFINE_HASHMAP(deferred_node_set, deferred_node_set_t, ast_t,
  deferred_ptr_hash, deferred_ptr_cmp, NULL);

static bool deferred_set_contains(deferred_node_set_t* set, ast_t* node)
{
  size_t idx = HASHMAP_UNKNOWN;
  return deferred_node_set_get(set, node, &idx) != NULL;
}

static void deferred_set_add(deferred_node_set_t* set, ast_t* node)
{
  size_t idx = HASHMAP_UNKNOWN;

  if(deferred_node_set_get(set, node, &idx) == NULL)
    deferred_node_set_putindex(set, node, idx);
}

// Distinct readiness states for a type parameter's constraint before cap
// computation. Ordered by priority: INVALID > WAITING > HIT_DEFERRED > READY.
typedef enum
{
  CONSTRAINT_READY = 0,
  CONSTRAINT_HIT_DEFERRED = 1,
  CONSTRAINT_WAITING = 2,
  CONSTRAINT_INVALID = 3
} constraint_ready_t;

static constraint_ready_t combine_constraint_ready(constraint_ready_t a,
  constraint_ready_t b)
{
  return (a > b) ? a : b;
}

typedef struct constraint_check_ctx_t
{
  deferred_node_set_t seen_defs;
  deferred_node_set_t seen_tps;
  bool has_unfinished_narrowing;
  reify_nonrec_mode_t nonrec_mode;
  ast_t* subst_typeparams;
  size_t subst_prefix_len;
  deferred_node_set_t* modified_aliases;
  written_types_t* live_written;
  pass_opt_t* opt;
} constraint_check_ctx_t;

static void constraint_check_ctx_init(constraint_check_ctx_t* cc,
  reify_nonrec_mode_t nonrec_mode, ast_t* subst_typeparams,
  size_t subst_prefix_len, deferred_node_set_t* modified_aliases,
  written_types_t* live_written, pass_opt_t* opt)
{
  memset(cc, 0, sizeof(constraint_check_ctx_t));
  deferred_node_set_init(&cc->seen_defs, 16);
  deferred_node_set_init(&cc->seen_tps, 16);
  cc->nonrec_mode = nonrec_mode;
  cc->subst_typeparams = subst_typeparams;
  cc->subst_prefix_len = subst_prefix_len;
  cc->modified_aliases = modified_aliases;
  cc->live_written = live_written;
  cc->opt = opt;
}

static void constraint_check_ctx_destroy(constraint_check_ctx_t* cc)
{
  deferred_node_set_destroy(&cc->seen_defs);
  deferred_node_set_destroy(&cc->seen_tps);
}

static constraint_ready_t orig_typeparam_constraint_ready(ast_t* def,
  constraint_check_ctx_t* cc, bool use_subst_prefix);

static constraint_ready_t constraint_walk_check(ast_t* c,
  constraint_check_ctx_t* cc, bool use_subst_prefix)
{
  if(c == NULL)
    return CONSTRAINT_READY;

  switch(ast_id(c))
  {
    case TK_ISECTTYPE:
    {
      if(ast_checkflag(c, AST_FLAG_MODIFIED_SUBJECT) &&
        (ast_childcount(c) == 2))
        return constraint_walk_check(ast_child(c), cc, use_subst_prefix);

      constraint_ready_t ready = CONSTRAINT_READY;

      for(ast_t* child = ast_child(c);
        (child != NULL) && (ready != CONSTRAINT_INVALID);
        child = ast_sibling(child))
      {
        ready = combine_constraint_ready(ready,
          constraint_walk_check(child, cc, use_subst_prefix));
      }

      return ready;
    }

    case TK_UNIONTYPE:
    case TK_TUPLETYPE:
    {
      constraint_ready_t ready = CONSTRAINT_READY;

      for(ast_t* child = ast_child(c);
        (child != NULL) && (ready != CONSTRAINT_INVALID);
        child = ast_sibling(child))
      {
        ready = combine_constraint_ready(ready,
          constraint_walk_check(child, cc, use_subst_prefix));
      }

      return ready;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* typeargs = ast_childidx(c, 1);

      if(ast_checkflag(typeargs, AST_FLAG_DEFAULT_DEFERRED))
        return CONSTRAINT_HIT_DEFERRED;

      ast_t* def = (ast_t*)ast_data(c);
      ast_t* body = ((def != NULL) && (ast_id(def) == TK_TYPE)) ?
        typealias_body(def) : NULL;

      if((def != NULL) && (cc->modified_aliases != NULL) &&
        deferred_set_contains(cc->modified_aliases, def))
        return CONSTRAINT_HIT_DEFERRED;

      if(((cc->nonrec_mode == REIFY_NONREC_CHECK_ALIASES) &&
          viewpoint_waits_for_aliases(c)) ||
        ((body != NULL) && !names_resolved(body)))
        return CONSTRAINT_WAITING;

      constraint_ready_t ready = CONSTRAINT_READY;

      for(ast_t* arg = ast_child(typeargs);
        (arg != NULL) && (ready != CONSTRAINT_INVALID);
        arg = ast_sibling(arg))
      {
        ready = combine_constraint_ready(ready,
          constraint_walk_check(arg, cc, use_subst_prefix));
      }

      if((ready != CONSTRAINT_INVALID) && (def != NULL) && (body != NULL) &&
        !deferred_set_contains(&cc->seen_defs, def))
      {
        deferred_set_add(&cc->seen_defs, def);

        // Unfolding this might not end.
        if((cc->nonrec_mode == REIFY_NONREC_EARLY) &&
          (find_illegal_alias(cc->opt, c) != NULL))
          return CONSTRAINT_WAITING;

        ready = combine_constraint_ready(ready,
          constraint_walk_check(body, cc, false));
      }

      return ready;
    }

    case TK_ARROW:
    {
      ast_t* recorded = viewpoint_recorded_type(c);

      if(recorded != NULL)
        return constraint_walk_check(recorded, cc, use_subst_prefix);

      return constraint_walk_check(ast_childidx(c, 1), cc, use_subst_prefix);
    }

    case TK_LAMBDATYPE:
    case TK_BARELAMBDATYPE:
      return CONSTRAINT_WAITING;

    case TK_NOMINAL:
      return (ast_data(c) == NULL) ? CONSTRAINT_WAITING : CONSTRAINT_READY;

    case TK_TYPEPARAMREF:
    {
      if(!type_starts_with_pending_capset(c))
      {
        ast_t* tp_def = (ast_t*)ast_data(c);

        if(tp_def != NULL)
        {
          if(use_subst_prefix && (cc->subst_typeparams != NULL))
          {
            int idx = find_typeparam_index(c, cc->subst_typeparams);

            if((idx >= 0) && ((size_t)idx < cc->subst_prefix_len))
              return CONSTRAINT_READY;
          }

          return orig_typeparam_constraint_ready(tp_def, cc, use_subst_prefix);
        }
      }

      return CONSTRAINT_READY;
    }

    default:
      return CONSTRAINT_READY;
  }
}

static constraint_ready_t orig_typeparam_constraint_ready(ast_t* def,
  constraint_check_ctx_t* cc, bool use_subst_prefix)
{
  constraint_ready_t ready = CONSTRAINT_READY;

  for(ast_t* tp = def; (tp != NULL) && (ready != CONSTRAINT_INVALID);
    tp = next_wider_typeparam(tp))
  {
    if(deferred_set_contains(&cc->seen_tps, tp))
      continue;

    deferred_set_add(&cc->seen_tps, tp);

    if(typeparam_modified_narrowing(tp) != NULL)
      cc->has_unfinished_narrowing = true;

    ast_t* c = ast_childidx(tp, 1);

    if(ast_id(c) == TK_NONE)
      continue;

    if(!names_resolved(c) ||
      ((cc->nonrec_mode == REIFY_NONREC_CHECK_ALIASES) &&
        viewpoint_waits_for_aliases(c)))
    {
      ready = combine_constraint_ready(ready, CONSTRAINT_WAITING);
      continue;
    }

    constraint_ready_t walk_ready = constraint_walk_check(c, cc,
      use_subst_prefix);

    if((walk_ready == CONSTRAINT_READY) &&
      !ast_checkflag(c, AST_FLAG_SYNTHESIZED))
    {
      bool post_recursion =
        (program_last_pass_done(c) >= PASS_TYPEALIAS_RECURSION);
      bool valid = post_recursion ? written_type_can_be_constraint(c) :
        written_type_can_be_constraint_live(c, cc->live_written);

      if(!valid)
        walk_ready = CONSTRAINT_INVALID;
    }

    ready = combine_constraint_ready(ready, walk_ready);
  }

  return ready;
}

static bool types_hit_deferred_alias_impl(ast_t* const* roots,
  size_t root_count, ast_t* const* seed_defs, size_t seed_count,
  reify_nonrec_mode_t nonrec_mode, deferred_node_set_t* modified_aliases)
{
  if((roots == NULL) || (root_count == 0))
    return false;

  deferred_node_set_t seen_defs;
  deferred_node_set_init(&seen_defs, 16);

  for(size_t i = 0; i < seed_count; i++)
  {
    if(seed_defs[i] != NULL)
      deferred_set_add(&seen_defs, seed_defs[i]);
  }

  size_t stack_cap = (root_count > 32) ? root_count : 32;
  size_t stack_len = 0;
  ast_t** stack = (ast_t**)ponyint_pool_alloc_size(stack_cap * sizeof(ast_t*));

  for(size_t i = 0; i < root_count; i++)
  {
    if(roots[i] != NULL)
      stack[stack_len++] = roots[i];
  }

  bool hit = false;

  while((stack_len > 0) && !hit)
  {
    ast_t* node = stack[--stack_len];

    if(node == NULL)
      continue;

    token_id id = ast_id(node);

    if(((id == TK_TYPEARGS) || (id == TK_NONE)) &&
      ast_checkflag(node, AST_FLAG_DEFAULT_DEFERRED))
    {
      hit = true;
      break;
    }

    switch(id)
    {
      case TK_ARROW:
      {
        AST_GET_CHILDREN(node, left, right);
        ast_stack_push(&stack, &stack_len, &stack_cap, right);
        ast_stack_push(&stack, &stack_len, &stack_cap, left);
        break;
      }

      case TK_NOMINAL:
      {
        ast_t* ta = ast_childidx(node, 2);

        if(ta != NULL)
          ast_stack_push(&stack, &stack_len, &stack_cap, ta);

        ast_t* def = (ast_t*)ast_data(node);

        if((def != NULL) && is_lambda_type_def(def))
        {
          if((modified_aliases != NULL) &&
            deferred_set_contains(modified_aliases, def))
          {
            hit = true;
            break;
          }

          if(!deferred_set_contains(&seen_defs, def))
          {
            deferred_set_add(&seen_defs, def);
            ast_t* members = ast_childidx(def, 4);

            for(ast_t* m = ast_child(members); m != NULL; m = ast_sibling(m))
            {
              ast_stack_push(&stack, &stack_len, &stack_cap,
                ast_childidx(m, 2));
              ast_stack_push(&stack, &stack_len, &stack_cap,
                ast_childidx(m, 3));
              ast_stack_push(&stack, &stack_len, &stack_cap,
                ast_childidx(m, 4));
            }
          }
        }
        break;
      }

      case TK_UNIONTYPE:
      case TK_ISECTTYPE:
      case TK_TUPLETYPE:
      case TK_TYPEARGS:
      case TK_TYPEPARAMS:
      case TK_TYPEPARAM:
      case TK_PARAMS:
      case TK_PARAM:
        for(ast_t* child = ast_child(node); child != NULL;
          child = ast_sibling(child))
          ast_stack_push(&stack, &stack_len, &stack_cap, child);
        break;

      case TK_TYPEALIASREF:
      {
        ast_t* ta = ast_childidx(node, 1);

        if((ta != NULL) && ast_checkflag(ta, AST_FLAG_DEFAULT_DEFERRED))
        {
          hit = true;
          break;
        }

        if(ta != NULL)
          ast_stack_push(&stack, &stack_len, &stack_cap, ta);

        if((nonrec_mode == REIFY_NONREC_CHECK_ALIASES) &&
          viewpoint_waits_for_aliases(node))
          break;

        ast_t* def = (ast_t*)ast_data(node);

        if((def != NULL) && (ast_id(def) == TK_TYPE))
        {
          if((modified_aliases != NULL) &&
            deferred_set_contains(modified_aliases, def))
          {
            hit = true;
            break;
          }

          if(!deferred_set_contains(&seen_defs, def))
          {
            deferred_set_add(&seen_defs, def);
            ast_t* body = typealias_body(def);

            if(body != NULL)
              ast_stack_push(&stack, &stack_len, &stack_cap, body);
          }
        }
        break;
      }

      default:
        break;
    }
  }

  ponyint_pool_free_size(stack_cap * sizeof(ast_t*), stack);
  deferred_node_set_destroy(&seen_defs);
  return hit;
}

static bool type_hits_deferred_alias_impl(ast_t* root,
  reify_nonrec_mode_t nonrec_mode, deferred_node_set_t* modified_aliases)
{
  if(root == NULL)
    return false;

  return types_hit_deferred_alias_impl(&root, 1, NULL, 0, nonrec_mode,
    modified_aliases);
}

bool reify_type_hits_deferred_alias(ast_t* type)
{
  return type_hits_deferred_alias_impl(type, REIFY_NONREC_OFF, NULL);
}

bool reify_alias_defs_hit_deferred(ast_t* const* defs, size_t count)
{
  if((defs == NULL) || (count == 0))
    return false;

  for(size_t i = 0; i < count; i++)
  {
    if(reify_has_deferred_default(defs[i]))
      return true;
  }

  ast_t** bodies = (ast_t**)ponyint_pool_alloc_size(count * sizeof(ast_t*));

  for(size_t i = 0; i < count; i++)
    bodies[i] = ast_childidx(defs[i], 3);

  bool hit = types_hit_deferred_alias_impl(bodies, count, defs, count,
    REIFY_NONREC_OFF, NULL);
  ponyint_pool_free_size(count * sizeof(ast_t*), bodies);
  return hit;
}

static bool tree_references_earlier_param(ast_t* tree, ast_t* typeparams,
  size_t pos)
{
  if(tree == NULL)
    return false;

  if(ast_id(tree) == TK_TYPEPARAMREF)
  {
    int idx = find_typeparam_index(tree, typeparams);

    if((idx >= 0) && ((size_t)idx < pos))
      return true;
  }

  for(ast_t* c = ast_child(tree); c != NULL; c = ast_sibling(c))
  {
    if(tree_references_earlier_param(c, typeparams, pos))
      return true;
  }

  return false;
}

static void mark_referenced_typeparams(ast_t* tree, ast_t* typeparams,
  bool* referenced, size_t min_idx, size_t count, bool* changed_out)
{
  if(tree == NULL)
    return;

  if(ast_id(tree) == TK_TYPEPARAMREF)
  {
    int idx = find_typeparam_index(tree, typeparams);

    if((idx >= 0) && ((size_t)idx >= min_idx) && ((size_t)idx < count) &&
      !referenced[idx])
    {
      referenced[idx] = true;

      if(changed_out != NULL)
        *changed_out = true;
    }
  }

  for(ast_t* c = ast_child(tree); c != NULL; c = ast_sibling(c))
    mark_referenced_typeparams(c, typeparams, referenced, min_idx, count,
      changed_out);
}

static constraint_ready_t check_typeparamrefs_in_tree(ast_t* tree,
  ast_t* skip_typeparams, constraint_check_ctx_t* cc)
{
  if(tree == NULL)
    return CONSTRAINT_READY;

  constraint_ready_t ready = CONSTRAINT_READY;

  if((ast_id(tree) == TK_TYPEPARAMREF) &&
    !type_starts_with_pending_capset(tree))
  {
    if((skip_typeparams == NULL) ||
      (find_typeparam_index(tree, skip_typeparams) < 0))
    {
      ast_t* tp_def = (ast_t*)ast_data(tree);

      if(tp_def != NULL)
        ready = combine_constraint_ready(ready,
          orig_typeparam_constraint_ready(tp_def, cc, false));
    }
  }

  for(ast_t* c = ast_child(tree); c != NULL; c = ast_sibling(c))
  {
    ready = combine_constraint_ready(ready,
      check_typeparamrefs_in_tree(c, skip_typeparams, cc));
  }

  return ready;
}

static void rewrite_temp_typeparam_refs(ast_t* tree, ast_t* typeparams,
  ast_t* const* temps, size_t pos, size_t count)
{
  if(tree == NULL)
    return;

  if(ast_id(tree) == TK_TYPEPARAMREF)
  {
    int idx = find_typeparam_index(tree, typeparams);

    if((idx >= 0) && ((size_t)idx >= pos) && ((size_t)idx < count))
      ast_setdata(tree, temps[idx]);
  }

  for(ast_t* c = ast_child(tree); c != NULL; c = ast_sibling(c))
    rewrite_temp_typeparam_refs(c, typeparams, temps, pos, count);
}

static bool is_written_capset_ref(ast_t* ref)
{
  return type_starts_with_pending_capset(ref) ||
    (ast_checkflag(ast_childidx(ref, 1), AST_FLAG_WRITTEN_CAP) &&
      is_cap_set(type_start_cap(ref)));
}

static void set_typeparam_cap_with_fallback(ast_t* ref, bool* missing_cap_out)
{
  typeparam_set_cap(ref);

  if(type_start_cap(ref) == TK_NONE)
  {
    ast_t* def = (ast_t*)ast_data(ref);

    // A narrowed constraint in an iftype or guard branch can be legally
    // uninhabited; walk up wider narrowings to find the tightest valid
    // enclosing capability before falling back to the declared parameter.
    for(ast_t* cur = (def != NULL) ? next_wider_typeparam(def) : NULL;
      cur != NULL; cur = next_wider_typeparam(cur))
    {
      ast_setdata(ref, cur);
      typeparam_set_cap(ref);

      if(type_start_cap(ref) != TK_NONE)
        break;
    }

    ast_setdata(ref, def);

    if((missing_cap_out != NULL) && (type_start_cap(ref) == TK_NONE))
      *missing_cap_out = true;
  }
}

static void populate_typeparam_caps_in_tree(ast_t* tree,
  ast_t* skip_typeparams, bool refresh, bool* missing_cap_out)
{
  if(tree == NULL)
    return;

  if((ast_id(tree) == TK_TYPEPARAMREF) && !is_written_capset_ref(tree))
  {
    if((skip_typeparams == NULL) ||
      (find_typeparam_index(tree, skip_typeparams) < 0))
    {
      if(refresh || (type_start_cap(tree) == TK_NONE))
      {
        if(refresh)
          type_set_start_cap(tree, TK_NONE);

        set_typeparam_cap_with_fallback(tree, missing_cap_out);
      }
    }
  }

  for(ast_t* c = ast_child(tree); c != NULL; c = ast_sibling(c))
    populate_typeparam_caps_in_tree(c, skip_typeparams, refresh,
      missing_cap_out);
}

static void refresh_narrowed_typeparam_caps_cb(ast_t** typep, void* env)
{
  (void)env;
  reify_refresh_narrowed_typeparam_caps(*typep);
}

void reify_refresh_narrowed_typeparam_caps(ast_t* ast)
{
  if(ast == NULL)
    return;

  if(ast_id(ast) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(ast);

    if((def != NULL) && (typeparam_parent(def) != NULL) &&
      !type_starts_with_pending_capset(ast) &&
      !ast_checkflag(ast_childidx(ast, 1), AST_FLAG_WRITTEN_CAP) &&
      (cap_series_empty(ast) || cap_series_eph_only(ast)))
    {
      type_set_start_cap(ast, TK_NONE);
      set_typeparam_cap_with_fallback(ast, NULL);
    }
  }

  if(ast_id(ast) == TK_ARROW)
    viewpoint_ctx_each_type(ast, refresh_narrowed_typeparam_caps_cb, NULL);

  if(ast_id(ast) != TK_TYPEPARAM)
    reify_refresh_narrowed_typeparam_caps(ast_type(ast));

  for(ast_t* c = ast_child(ast); c != NULL; c = ast_sibling(c))
  {
    if(ast_id(c) == TK_VIEWCTX)
      continue;

    reify_refresh_narrowed_typeparam_caps(c);
  }
}

typedef enum
{
  REIFY_DEFAULT_OK,
  REIFY_DEFAULT_NONE,
  REIFY_DEFAULT_WAITED,
  REIFY_DEFAULT_DANGLING,
  REIFY_DEFAULT_INVALID_CONSTRAINT
} reify_default_status_t;

typedef struct reify_default_opts_t
{
  bool defer_alias_arrows;
  bool check_written_constraints;
  bool defer_in_narrowings;
  bool allow_wait_deferred;
  reify_nonrec_mode_t nonrec_mode;
  deferred_node_set_t* modified_aliases;
  written_types_t* live_written;
  ast_t* owner_typeargs;
} reify_default_opts_t;

typedef struct reify_precheck_item_t
{
  ast_t* pre_reduce;
  ast_t* owned_temps;
  const typeparam_default_precheck_t* src_precheck;
  size_t slot_index;
  struct reify_precheck_item_t* next;
} reify_precheck_item_t;

static void free_reify_prechecks(reify_precheck_item_t* head)
{
  while(head != NULL)
  {
    reify_precheck_item_t* next = head->next;
    ast_free_unattached(head->pre_reduce);
    ast_free_unattached(head->owned_temps);
    POOL_FREE(reify_precheck_item_t, head);
    head = next;
  }
}

static void append_reify_precheck(reify_precheck_item_t** head,
  reify_precheck_item_t** tail, ast_t* pre_reduce, ast_t* owned_temps,
  const typeparam_default_precheck_t* src_precheck, size_t slot_index)
{
  reify_precheck_item_t* item = POOL_ALLOC(reify_precheck_item_t);
  item->pre_reduce = pre_reduce;
  item->owned_temps = owned_temps;
  item->src_precheck = src_precheck;
  item->slot_index = slot_index;
  item->next = NULL;

  if(*tail == NULL)
    *head = item;
  else
    (*tail)->next = item;

  *tail = item;
}

static bool is_inside_alias_body(ast_t* node);

static ast_t* enclosing_alias_default_tp(ast_t* node)
{
  ast_t* child = node;

  for(ast_t* p = ast_parent(node); p != NULL; child = p, p = ast_parent(p))
  {
    if((ast_id(p) == TK_TYPEPARAM) && (child == ast_childidx(p, 2)) &&
      (ast_parent(p) != NULL) && (ast_parent(ast_parent(p)) != NULL) &&
      (ast_id(ast_parent(ast_parent(p))) == TK_TYPE))
      return p;
  }

  return NULL;
}

static ast_t* enclosing_alias_lambda_iface(ast_t* node, pass_opt_t* opt)
{
  if((node == NULL) || (opt == NULL))
    return NULL;

  ast_t* entity = typealias_enclosing_entity(node);
  return ((entity != NULL) && is_alias_lambda_type(entity, opt)) ?
    entity : NULL;
}

static alias_paths_t alias_paths_to_subtree(ast_t* root, ast_t* node)
{
  if((root == NULL) || (node == NULL))
    return 0;

  size_t cap = 16;
  size_t len = 0;
  ast_t** chain = (ast_t**)ponyint_pool_alloc_size(cap * sizeof(ast_t*));
  ast_t* p = node;

  for(; (p != NULL) && (p != root); p = ast_parent(p))
    ast_stack_push(&chain, &len, &cap, p);

  if(p != root)
  {
    ponyint_pool_free_size(cap * sizeof(ast_t*), chain);
    return 0;
  }

  alias_paths_t at = 1;

  for(size_t k = len; k > 0; k--)
  {
    ast_t* cur = chain[k - 1];
    ast_t* next = (k >= 2) ? chain[k - 2] : NULL;

    switch(ast_id(cur))
    {
      case TK_NOMINAL:
        if(next == ast_childidx(cur, 2))
          at = alias_paths_cross(at, ALIAS_PATH_NOMINAL);
        break;

      case TK_TUPLETYPE:
        at = alias_paths_cross(at, ALIAS_PATH_TUPLE);
        break;

      case TK_ARROW:
        if((next != NULL) && (next == ast_child(cur)))
          at = alias_paths_cross(at, ALIAS_PATH_ARROW_LEFT);
        else if((next != NULL) && (next == ast_childidx(cur, 1)))
          at = alias_paths_cross(at, ALIAS_PATH_MODIFIED);
        break;

      case TK_TYPEALIASREF:
        if((next == ast_childidx(cur, 1)) && (k >= 3))
        {
          ast_t* def = (ast_t*)ast_data(cur);

          if((def != NULL) && (ast_id(def) == TK_TYPE))
          {
            if((ast_id(ast_childidx(cur, 2)) != TK_NONE) ||
              (ast_id(ast_childidx(cur, 3)) != TK_NONE))
              at = alias_paths_cross(at, ALIAS_PATH_MODIFIED);

            size_t idx = ast_index(chain[k - 3]);
            alias_paths_t inner = typealias_param_paths(def, idx);
            at = alias_paths_compose(at, inner);
          }
        }
        break;

      default: {}
    }
  }

  ponyint_pool_free_size(cap * sizeof(ast_t*), chain);
  return at;
}

static bool needs_defer_default_isect(ast_t* owner, pass_opt_t* opt)
{
  if(owner == NULL)
    return false;

  ast_t* program = ast_nearest(owner, TK_PROGRAM);

  if(program == NULL)
    return (opt != NULL) && (opt->program_pass <= PASS_TRAITS);

  if(program_last_pass_done(program) < PASS_TRAITS)
    return true;

  ast_t* entity = typealias_enclosing_entity(owner);
  return (entity != NULL) &&
    ((pass_id)ast_checkflag(entity, AST_FLAG_PASS_MASK) < PASS_TRAITS);
}

static void rebind_temp_refs(ast_t* node, ast_t* const* old_temps,
  ast_t* const* new_temps, size_t pos, size_t count)
{
  if(node == NULL)
    return;

  if(ast_id(node) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(node);

    for(size_t j = pos; j < count; j++)
    {
      if((old_temps[j] != NULL) && (def == old_temps[j]))
      {
        ast_setdata(node, new_temps[j]);
        break;
      }
    }
  }

  if(ast_type(node) != NULL)
    rebind_temp_refs(ast_type(node), old_temps, new_temps, pos, count);

  for(ast_t* c = ast_child(node); c != NULL; c = ast_sibling(c))
    rebind_temp_refs(c, old_temps, new_temps, pos, count);
}

static ast_t* clone_owned_temps(ast_t* copy, ast_t* extra,
  ast_t* const* temps, size_t pos, size_t count)
{
  if(temps == NULL)
    return NULL;

  reify_temp_reduce_t tr = {temps, pos, count};

  if(!tree_has_temp(copy, &tr) &&
    ((extra == NULL) || !tree_has_temp(extra, &tr)))
    return NULL;

  ast_t* owned = ast_from(copy, TK_TYPEPARAMS);
  ast_set_scope(owned, NULL);
  ast_t** clones = (ast_t**)ponyint_pool_alloc_size(count * sizeof(ast_t*));
  memset(clones, 0, count * sizeof(ast_t*));

  for(size_t j = pos; j < count; j++)
  {
    if(temps[j] != NULL)
    {
      clones[j] = ast_dup(temps[j]);
      ast_setdata(clones[j], clones[j]);
      ast_append(owned, clones[j]);
    }
  }

  for(size_t j = pos; j < count; j++)
  {
    if(clones[j] != NULL)
      rebind_temp_refs(clones[j], temps, clones, pos, count);
  }

  rebind_temp_refs(copy, temps, clones, pos, count);

  if(extra != NULL)
    rebind_temp_refs(extra, temps, clones, pos, count);

  ponyint_pool_free_size(count * sizeof(ast_t*), clones);
  return owned;
}

static bool tree_has_alias_or_isect(ast_t* node)
{
  if(node == NULL)
    return false;

  token_id id = ast_id(node);

  if((id == TK_TYPEALIASREF) || (id == TK_ISECTTYPE))
    return true;

  for(ast_t* c = ast_child(node); c != NULL; c = ast_sibling(c))
  {
    if(tree_has_alias_or_isect(c))
      return true;
  }

  return false;
}

static ast_t* build_pre_reduce_subst_args(ast_t* subst_args,
  ast_t* owner_typeargs, size_t pos, bool* owned_out)
{
  *owned_out = false;

  if((owner_typeargs == NULL) || (ast_id(owner_typeargs) != TK_TYPEARGS) ||
    !program_aliases_checked(owner_typeargs) ||
    is_inside_alias_body(owner_typeargs) ||
    (enclosing_alias_default_tp(owner_typeargs) != NULL))
    return subst_args;

  ast_t* copy = NULL;
  ast_t* arg_copy = NULL;
  ast_t* sib = ast_child(owner_typeargs);
  size_t j = 0;

  for(; (sib != NULL) && (j < pos); sib = ast_sibling(sib), j++)
  {
    alias_paths_t paths = 0;

    if(typealias_typearg_paths(owner_typeargs, sib, &paths, NULL) &&
      (paths == 0))
    {
      if(arg_copy != NULL)
        arg_copy = ast_sibling(arg_copy);
      continue;
    }

    if(copy == NULL)
    {
      copy = ast_dup(subst_args);
      *owned_out = true;
      arg_copy = ast_childidx(copy, j);
    }

    if(arg_copy != NULL)
    {
      isect_stamp_nominal_isects_checked(arg_copy);
      arg_copy = ast_sibling(arg_copy);
    }
  }

  return (copy != NULL) ? copy : subst_args;
}

static void maybe_record_default_precheck(ast_t* typeparam, ast_t* defarg,
  ast_t* typeparams, ast_t* subst_args, ast_t* reified, size_t pos,
  const reify_default_opts_t* opts, ast_t* const* temps, size_t count,
  bool simplified, reify_precheck_item_t** prechecks_head,
  reify_precheck_item_t** prechecks_tail, pass_opt_t* opt)
{
  if(!simplified || (prechecks_head == NULL))
    return;

  if(!tree_has_alias_or_isect(defarg) &&
    !tree_has_alias_or_isect(subst_args))
    return;

  bool pre_args_owned = false;
  ast_t* pre_args = build_pre_reduce_subst_args(subst_args,
    opts->owner_typeargs, pos, &pre_args_owned);
  bool prev_no_flatten = reify_no_flatten_isects;
  reify_no_flatten_isects = true;
  ast_t* pre_reduce = reify_default_raw(typeparam, defarg, typeparams,
    pre_args, REIFY_ARROWS_DEFER_ALL, true, NULL, opts->nonrec_mode, opt);
  reify_no_flatten_isects = prev_no_flatten;

  if(pre_args_owned)
    ast_free_unattached(pre_args);

  if(!type_same_tree(reified, pre_reduce))
  {
    ast_t* owned_temps = (temps != NULL) ?
      clone_owned_temps(pre_reduce, NULL, temps, pos, count) : NULL;
    append_reify_precheck(prechecks_head, prechecks_tail, pre_reduce,
      owned_temps, NULL, pos);
  } else {
    ast_free_unattached(pre_reduce);
  }
}

static void propagate_typeparam_default_prechecks(ast_t* typeparam,
  ast_t* typeparams, ast_t* subst_args, size_t pos,
  const reify_default_opts_t* opts, ast_t* const* temps, size_t count,
  reify_precheck_item_t** out_head, reify_precheck_item_t** out_tail,
  pass_opt_t* opt)
{
  const typeparam_default_precheck_t* stored =
    program_typeparam_default_prechecks(typeparam);

  if((stored == NULL) || (out_head == NULL))
    return;

  for(const typeparam_default_precheck_t* p = stored; p != NULL; p = p->next)
  {
    ast_t* r_base = reify_default_raw(typeparam, p->type, typeparams,
      subst_args, REIFY_ARROWS_DEFER_ALL, true, NULL, opts->nonrec_mode, opt);
    ast_t* r_temps = NULL;

    if(p->owned_temps != NULL)
    {
      r_temps = reify_impl(p->owned_temps, typeparams, subst_args,
        REIFY_ARROWS_DEFER_ALL, true, NULL, opts->nonrec_mode, NULL, false,
        false, opt, true);

      for(ast_t* c = ast_child(r_temps); c != NULL; c = ast_sibling(c))
        ast_setdata(c, c);

      guard_rebind_method_typeparams(r_temps, p->owned_temps, r_temps);
      guard_rebind_method_typeparams(r_base, p->owned_temps, r_temps);
    }

    ast_t* outer_temps = clone_owned_temps(r_base, r_temps, temps, pos, count);

    if((outer_temps != NULL) && (r_temps != NULL))
    {
      ast_t* c;

      while((c = ast_pop(outer_temps)) != NULL)
        ast_append(r_temps, c);

      ast_free_unattached(outer_temps);
      outer_temps = r_temps;
    } else if(r_temps != NULL) {
      outer_temps = r_temps;
    }

    append_reify_precheck(out_head, out_tail, r_base, outer_temps, p, pos);
  }
}

static alias_paths_t default_precheck_chain_paths(
  const typeparam_default_precheck_t* src)
{
  alias_paths_t paths = 1;

  for(const typeparam_default_precheck_t* p = src;
    (p != NULL) && (paths != 0); p = p->parent)
  {
    alias_paths_t step = p->paths_frozen ? p->frozen_paths :
      alias_paths_to_subtree(p->owner_tp, p->arg);
    paths = alias_paths_compose(paths, step);
  }

  return paths;
}

static void freeze_tp_default_precheck_cb(typeparam_default_precheck_t* entry,
  void* ctx)
{
  (void)ctx;

  if(entry->paths_frozen)
    return;

  entry->frozen_paths = alias_paths_to_subtree(entry->owner_tp, entry->arg);
  entry->paths_frozen = true;
  entry->arg = NULL;
}

void reify_freeze_typeparam_default_prechecks(ast_t* anchor)
{
  program_for_each_typeparam_default_precheck(anchor,
    freeze_tp_default_precheck_cb, NULL);
}

static void clear_isect_checked_tree(ast_t* node)
{
  if(node == NULL)
    return;

  if((ast_id(node) == TK_ISECTTYPE) || (ast_id(node) == TK_TYPEALIASREF))
    ast_clearflag(node, AST_FLAG_ISECT_CHECKED);

  for(ast_t* c = ast_child(node); c != NULL; c = ast_sibling(c))
    clear_isect_checked_tree(c);
}

static bool is_in_subtree(ast_t* node, ast_t* root)
{
  if((node == NULL) || (root == NULL))
    return false;

  for(ast_t* p = node; p != NULL; p = ast_parent(p))
  {
    if(p == root)
      return true;
  }

  return false;
}

static void lambda_precheck_location(ast_t* iface, ast_t* arg,
  ast_t** method_out, ast_t** root_out, bool* in_constraint_out);

static bool commit_default_prechecks(ast_t* owner_typeargs,
  reify_precheck_item_t* prechecks, bool report_errors, pass_opt_t* opt)
{
  if(prechecks == NULL)
    return true;

  if((opt != NULL) && (opt->speculative_clause != NULL) &&
    is_in_subtree(owner_typeargs, ast_childidx(opt->speculative_clause, 1)))
  {
    if((owner_typeargs != NULL) && (ast_id(owner_typeargs) == TK_TYPEARGS))
    {
      for(reify_precheck_item_t* it = prechecks; it != NULL; it = it->next)
        clear_isect_checked_tree(ast_childidx(owner_typeargs, it->slot_index));
    }

    free_reify_prechecks(prechecks);
    return true;
  }

  bool in_alias_body = (owner_typeargs != NULL) &&
    is_inside_alias_body(owner_typeargs);
  ast_t* owner_alias = in_alias_body ?
    ast_nearest(owner_typeargs, TK_TYPE) : NULL;
  ast_t* owner_default_tp = (!in_alias_body && (owner_typeargs != NULL)) ?
    enclosing_alias_default_tp(owner_typeargs) : NULL;
  ast_t* owner_iface = (!in_alias_body && (owner_default_tp == NULL)) ?
    enclosing_alias_lambda_iface(owner_typeargs, opt) : NULL;
  bool has_args = (owner_typeargs != NULL) &&
    (ast_id(owner_typeargs) == TK_TYPEARGS);
  bool ok = true;

  while(prechecks != NULL)
  {
    reify_precheck_item_t* item = prechecks;
    prechecks = item->next;
    ast_t* arg = has_args ?
      ast_childidx(owner_typeargs, item->slot_index) : NULL;

    if(owner_alias != NULL)
    {
      clear_isect_checked_tree(arg);
      program_add_pending_default_precheck(owner_alias, owner_alias, arg,
        item->pre_reduce, item->owned_temps, item->src_precheck);
      POOL_FREE(reify_precheck_item_t, item);
      continue;
    }

    if(owner_default_tp != NULL)
    {
      alias_paths_t step_paths = alias_paths_to_subtree(owner_default_tp, arg);
      bool step_before_view = (step_paths == 0) ||
        (!alias_paths_enter_type(step_paths) &&
          (alias_paths_without(step_paths, ALIAS_PATH_MODIFIED) == 0));

      if(step_before_view)
        clear_isect_checked_tree(arg);
      else if((arg != NULL) && (item->src_precheck == NULL))
        isect_mark_default_precheck_result(arg, ISECT_AMP_TYPE);

      bool frozen =
        (program_last_pass_done(owner_default_tp) >= PASS_TYPEALIAS_RECURSION);
      alias_paths_t frozen_paths = frozen ? step_paths : 0;
      program_add_typeparam_default_precheck_owned(owner_default_tp, arg,
        item->pre_reduce, item->owned_temps, item->src_precheck,
        frozen_paths, frozen);
      POOL_FREE(reify_precheck_item_t, item);
      continue;
    }

    if(owner_iface != NULL)
    {
      if(program_last_pass_done(owner_iface) < PASS_TYPEALIAS_RECURSION)
      {
        clear_isect_checked_tree(arg);
        program_add_pending_default_precheck(owner_iface, owner_iface, arg,
          item->pre_reduce, item->owned_temps, item->src_precheck);
        POOL_FREE(reify_precheck_item_t, item);
        continue;
      }

      if(isect_precheck_mentions_enclosing_alias_param(item->pre_reduce,
        item->owned_temps))
      {
        alias_paths_t inner_paths = default_precheck_chain_paths(
          item->src_precheck);
        ast_t* method = NULL;
        ast_t* root = NULL;
        bool in_constraint = false;
        lambda_precheck_location(owner_iface, arg, &method, &root,
          &in_constraint);
        alias_paths_t outer_paths = alias_paths_to_subtree(root, arg);
        alias_paths_t paths = alias_paths_compose(outer_paths, inner_paths);

        if(paths != 0)
        {
          bool enters_type = alias_paths_enter_type(paths);
          bool before_view = !enters_type &&
            (alias_paths_without(paths, ALIAS_PATH_MODIFIED) == 0);
          isect_amp_t amp = (in_constraint && !enters_type) ?
            ISECT_AMP_CONSTRAINT : ISECT_AMP_TYPE;

          program_add_alias_step_precheck_owned(owner_iface, item->pre_reduce,
            item->owned_temps, method, paths, in_constraint, false, NULL);

          if(before_view)
            clear_isect_checked_tree(arg);
          else if((arg != NULL) && (item->src_precheck == NULL))
            isect_mark_default_precheck_result(arg, amp);
        } else {
          clear_isect_checked_tree(arg);
          ast_free_unattached(item->pre_reduce);
          ast_free_unattached(item->owned_temps);
        }

        POOL_FREE(reify_precheck_item_t, item);
        continue;
      }
    }

    alias_paths_t inner_paths = default_precheck_chain_paths(
      item->src_precheck);

    if(inner_paths == 0)
    {
      clear_isect_checked_tree(arg);
      ast_free_unattached(item->pre_reduce);
      ast_free_unattached(item->owned_temps);
      POOL_FREE(reify_precheck_item_t, item);
      continue;
    }

    isect_amp_t amp = ISECT_AMP_TYPE;
    bool in_alias_con = false;
    bool before_view = false;
    bool defer = needs_defer_default_isect(owner_typeargs, opt);

    if(arg != NULL)
    {
      if(!isect_default_precheck_context(opt, arg, item->pre_reduce,
          item->owned_temps, &amp, &in_alias_con, &before_view))
      {
        clear_isect_checked_tree(arg);
        ast_free_unattached(item->pre_reduce);
        ast_free_unattached(item->owned_temps);
        POOL_FREE(reify_precheck_item_t, item);
        continue;
      }

      bool outer_before_view = before_view;

      if(alias_paths_enter_type(inner_paths))
      {
        amp = ISECT_AMP_TYPE;
        before_view = false;
      } else if(alias_paths_without(inner_paths, ALIAS_PATH_MODIFIED) == 0) {
        before_view = true;
      }

      if(outer_before_view || (!defer && !report_errors))
        clear_isect_checked_tree(arg);
      else if(!before_view && (item->src_precheck == NULL))
        isect_mark_default_precheck_result(arg, amp);
    }

    if(defer)
    {
      flatten_defer_default_precheck(opt, item->pre_reduce, item->owned_temps,
        owner_typeargs, in_alias_con, before_view, amp);
      POOL_FREE(reify_precheck_item_t, item);
      continue;
    }

    ast_t* at = report_errors ?
      ((arg != NULL) ? arg : owner_typeargs) : NULL;

    if(ok && !isect_check_default_precheck(opt, item->pre_reduce,
      item->owned_temps, at, in_alias_con, before_view, amp))
      ok = false;

    ast_free_unattached(item->pre_reduce);
    ast_free_unattached(item->owned_temps);
    POOL_FREE(reify_precheck_item_t, item);
  }

  return ok;
}

static void lambda_precheck_location(ast_t* iface, ast_t* arg,
  ast_t** method_out, ast_t** root_out, bool* in_constraint_out)
{
  *method_out = NULL;
  *root_out = iface;
  *in_constraint_out = false;
  ast_t* child = arg;

  for(ast_t* p = ast_parent(arg); (p != NULL) && (p != iface);
    child = p, p = ast_parent(p))
  {
    token_id id = ast_id(p);

    if((id == TK_TYPEPARAM) && (child == ast_childidx(p, 1)))
    {
      *in_constraint_out = true;
      *root_out = p;
    } else if((id == TK_FUN) || (id == TK_BE) || (id == TK_NEW)) {
      *method_out = p;

      if(!*in_constraint_out)
        *root_out = p;

      return;
    }
  }
}

void reify_finalize_pending_default_prechecks(pass_opt_t* opt, ast_t* anchor)
{
  pending_default_precheck_t* head =
    program_take_pending_default_prechecks(anchor);

  if(head == NULL)
    return;

  size_t count = 0;

  for(pending_default_precheck_t* p = head; p != NULL; p = p->next)
    count++;

  pending_default_precheck_t** items =
    (pending_default_precheck_t**)ponyint_pool_alloc_size(
      count * sizeof(pending_default_precheck_t*));
  alias_step_precheck_t** promoted =
    (alias_step_precheck_t**)ponyint_pool_alloc_size(
      count * sizeof(alias_step_precheck_t*));
  memset(promoted, 0, count * sizeof(alias_step_precheck_t*));

  size_t idx = 0;

  for(pending_default_precheck_t* p = head; p != NULL; p = p->next)
    items[idx++] = p;

  bool changed = true;

  while(changed)
  {
    changed = false;

    for(size_t i = 0; i < count; i++)
    {
      pending_default_precheck_t* it = items[i];

      if((ast_id(it->owner) != TK_TYPE) ||
        ((promoted[i] == NULL) && (it->type == NULL)))
        continue;

      alias_paths_t inner_paths = default_precheck_chain_paths(
        it->src_precheck);

      if(inner_paths == 0)
        continue;

      alias_paths_t outer_paths = alias_paths_to_subtree(
        ast_childidx(it->owner, 3), it->arg);
      alias_paths_t paths = alias_paths_compose(outer_paths, inner_paths);

      if(paths == 0)
        continue;

      if(promoted[i] == NULL)
      {
        bool step_changed = false;
        promoted[i] = program_add_alias_step_precheck_owned(it->owner,
          it->type, it->owned_temps, NULL, paths, false, false, &step_changed);
        it->type = NULL;
        it->owned_temps = NULL;

        if(step_changed)
          changed = true;
      } else if((promoted[i]->paths | paths) != promoted[i]->paths) {
        program_update_alias_step_precheck_paths(it->owner, promoted[i],
          paths, false);
        changed = true;
      }
    }

    if(changed)
      program_clear_alias_paths(anchor);
  }

  for(size_t i = 0; i < count; i++)
  {
    pending_default_precheck_t* it = items[i];

    if(ast_id(it->owner) != TK_INTERFACE)
      continue;

    alias_paths_t inner_paths = default_precheck_chain_paths(
      it->src_precheck);

    if(inner_paths == 0)
      continue;

    ast_t* method = NULL;
    ast_t* root = NULL;
    bool in_constraint = false;
    lambda_precheck_location(it->owner, it->arg, &method, &root,
      &in_constraint);
    alias_paths_t outer_paths = alias_paths_to_subtree(root, it->arg);
    alias_paths_t paths = alias_paths_compose(outer_paths, inner_paths);

    if(paths == 0)
      continue;

    bool enters_type = alias_paths_enter_type(paths);
    bool before_view = !enters_type &&
      (alias_paths_without(paths, ALIAS_PATH_MODIFIED) == 0);
    isect_amp_t amp = (in_constraint && !enters_type) ?
      ISECT_AMP_CONSTRAINT : ISECT_AMP_TYPE;

    if(isect_precheck_mentions_enclosing_alias_param(it->type,
      it->owned_temps))
    {
      program_add_alias_step_precheck_owned(it->owner, it->type,
        it->owned_temps, method, paths, in_constraint, false, NULL);
    } else {
      flatten_defer_default_precheck(opt, it->type, it->owned_temps, it->arg,
        false, before_view, amp);
    }

    if(!before_view && (it->src_precheck == NULL))
      isect_mark_default_precheck_result(it->arg, amp);

    it->type = NULL;
    it->owned_temps = NULL;
  }

  for(size_t i = 0; i < count; i++)
  {
    ast_free_unattached(items[i]->type);
    ast_free_unattached(items[i]->owned_temps);
    POOL_FREE(pending_default_precheck_t, items[i]);
  }

  ponyint_pool_free_size(count * sizeof(alias_step_precheck_t*), promoted);
  ponyint_pool_free_size(count * sizeof(pending_default_precheck_t*), items);
}

static bool tree_references_any_marked(ast_t* tree, ast_t* typeparams,
  const bool* marked, size_t min_idx, size_t count)
{
  if(tree == NULL)
    return false;

  if(ast_id(tree) == TK_TYPEPARAMREF)
  {
    int idx = find_typeparam_index(tree, typeparams);

    if((idx >= 0) && ((size_t)idx >= min_idx) && ((size_t)idx < count) &&
      marked[(size_t)idx])
      return true;
  }

  for(ast_t* c = ast_child(tree); c != NULL; c = ast_sibling(c))
  {
    if(tree_references_any_marked(c, typeparams, marked, min_idx, count))
      return true;
  }

  return false;
}

typedef struct finished_narrowing_t
{
  ast_t* def;
  ast_t* unfinished;
  struct finished_narrowing_t* next;
} finished_narrowing_t;

// Add each narrowing that `type` leads to and that has a `!` or a `^` on its
// subject to `defs`. The right side of a condition can name another narrowing,
// and the finished constraint depends on that one, so that one comes first.
// Returns false if a constraint on the way isn't resolved or has a type alias
// that might not end when it's unfolded. `illegal` is that alias.
static bool collect_unfinished_narrowings(ast_t* type,
  deferred_node_set_t* seen, astlist_t** defs, ast_t** illegal,
  pass_opt_t* opt)
{
  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    for(ast_t* tp = (ast_t*)ast_data(type);
      (tp != NULL) && !deferred_set_contains(seen, tp);
      tp = next_wider_typeparam(tp))
    {
      deferred_set_add(seen, tp);
      ast_t* constraint = ast_childidx(tp, 1);

      if(!names_resolved(constraint))
        return false;

      *illegal = find_illegal_alias(opt, constraint);

      if((*illegal != NULL) ||
        !collect_unfinished_narrowings(constraint, seen, defs, illegal, opt))
        return false;

      if(typeparam_modified_narrowing(tp) != NULL)
        *defs = astlist_append(*defs, tp);
    }

    return true;
  }

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if(!collect_unfinished_narrowings(child, seen, defs, illegal, opt))
      return false;
  }

  return true;
}

ast_t* find_illegal_alias_in_constraints(ast_t* type, pass_opt_t* opt)
{
  deferred_node_set_t seen;
  deferred_node_set_init(&seen, 16);
  astlist_t* defs = NULL;
  ast_t* illegal = NULL;
  collect_unfinished_narrowings(type, &seen, &defs, &illegal, opt);
  astlist_free(defs);
  deferred_node_set_destroy(&seen);
  return illegal;
}

// Finish the constraints of `defs`, in order, until restore_narrowings puts the
// unfinished ones back. The flatten pass checks the conditions on those.
static finished_narrowing_t* finish_narrowings_for_now(astlist_t* defs,
  pass_opt_t* opt)
{
  finished_narrowing_t* finished = NULL;

  for(astlist_t* l = defs; l != NULL; l = astlist_next(l))
  {
    finished_narrowing_t* f = POOL_ALLOC(finished_narrowing_t);
    f->def = astlist_data(l);
    f->unfinished = ast_childidx(f->def, 1);
    f->next = finished;
    finished = f;

    ast_swap(f->unfinished, ast_dup(f->unfinished));
    ast_t* narrowing = typeparam_modified_narrowing(f->def);

    while(narrowing != NULL)
    {
      typeparam_finish_narrowing(f->def, narrowing, true, opt);
      narrowing = typeparam_modified_narrowing(f->def);
    }
  }

  return finished;
}

static void restore_narrowings(finished_narrowing_t* finished)
{
  while(finished != NULL)
  {
    finished_narrowing_t* next = finished->next;
    ast_t* constraint = ast_childidx(finished->def, 1);
    ast_swap(constraint, finished->unfinished);
    ast_free_unattached(constraint);
    POOL_FREE(finished_narrowing_t, finished);
    finished = next;
  }
}

static reify_default_status_t reify_default_with_temps(ast_t* typeparam,
  ast_t* defarg, ast_t* typeparams, ast_t* typeargs_so_far, size_t pos,
  const reify_default_opts_t* opts, ast_t** out_reified,
  const char** dangling_out, reify_precheck_item_t** prechecks_head,
  reify_precheck_item_t** prechecks_tail, pass_opt_t* opt)
{
  *out_reified = NULL;

  if(dangling_out != NULL)
    *dangling_out = NULL;

  size_t count = ast_childcount(typeparams);
  ast_t** tp_nodes = (ast_t**)ponyint_pool_alloc_size(count * sizeof(ast_t*));
  {
    size_t idx = 0;

    for(ast_t* tp = ast_child(typeparams); tp != NULL;
      tp = ast_sibling(tp), idx++)
      tp_nodes[idx] = tp;
  }

  bool* referenced = (bool*)ponyint_pool_alloc_size(count * sizeof(bool));
  bool* expanded = (bool*)ponyint_pool_alloc_size(count * sizeof(bool));
  memset(referenced, 0, count * sizeof(bool));
  memset(expanded, 0, count * sizeof(bool));
  mark_referenced_typeparams(defarg, typeparams, referenced, 0, count, NULL);

  bool progress = true;

  while(progress)
  {
    progress = false;

    for(size_t j = pos; j < count; j++)
    {
      if(referenced[j] && !expanded[j])
      {
        expanded[j] = true;
        mark_referenced_typeparams(ast_childidx(tp_nodes[j], 1), typeparams,
          referenced, 0, count, &progress);
      }
    }
  }

  ponyint_pool_free_size(count * sizeof(bool), expanded);

  constraint_ready_t ready = CONSTRAINT_READY;
  constraint_ready_t tp_ready = CONSTRAINT_READY;
  constraint_ready_t defarg_ready = CONSTRAINT_READY;
  bool has_unfinished_narrowing = false;

  if(opts->check_written_constraints)
  {
    constraint_check_ctx_t cc;
    constraint_check_ctx_init(&cc, opts->nonrec_mode, typeparams, pos,
      opts->modified_aliases, opts->live_written, opt);

    for(size_t j = pos; j < count; j++)
    {
      if(referenced[j])
        tp_ready = combine_constraint_ready(tp_ready,
          orig_typeparam_constraint_ready(tp_nodes[j], &cc, true));
    }

    ready = tp_ready;

    size_t m = 0;

    for(ast_t* arg = ast_child(typeargs_so_far); (arg != NULL) && (m < pos);
      arg = ast_sibling(arg), m++)
    {
      if(referenced[m])
      {
        ready = combine_constraint_ready(ready,
          check_typeparamrefs_in_tree(arg, NULL, &cc));

        if(!names_resolved(arg))
          ready = combine_constraint_ready(ready, CONSTRAINT_WAITING);
        else
          ready = combine_constraint_ready(ready,
            constraint_walk_check(arg, &cc, false));
      }
    }

    defarg_ready = check_typeparamrefs_in_tree(defarg, typeparams, &cc);
    ready = combine_constraint_ready(ready, defarg_ready);

    has_unfinished_narrowing = cc.has_unfinished_narrowing;
    constraint_check_ctx_destroy(&cc);

    if((opts->defer_in_narrowings && has_unfinished_narrowing) ||
      (opts->allow_wait_deferred && (ready == CONSTRAINT_HIT_DEFERRED)) ||
      ((opts->nonrec_mode == REIFY_NONREC_CHECK_ALIASES) &&
        (ready == CONSTRAINT_WAITING)))
    {
      ponyint_pool_free_size(count * sizeof(bool), referenced);
      ponyint_pool_free_size(count * sizeof(ast_t*), tp_nodes);
      return REIFY_DEFAULT_WAITED;
    }
  }

  finished_narrowing_t* finished = NULL;

  // The capability of a type parameter isn't known before its narrowing is
  // finished, and the default can need it.
  if(has_unfinished_narrowing && (ready == CONSTRAINT_READY))
  {
    deferred_node_set_t seen;
    deferred_node_set_init(&seen, 16);
    astlist_t* defs = NULL;
    ast_t* illegal = NULL;
    bool can_finish = collect_unfinished_narrowings(defarg, &seen, &defs,
      &illegal, opt);
    size_t i = 0;

    for(ast_t* arg = ast_child(typeargs_so_far);
      can_finish && (arg != NULL) && (i < pos); arg = ast_sibling(arg), i++)
    {
      if(referenced[i])
        can_finish = collect_unfinished_narrowings(arg, &seen, &defs,
          &illegal, opt);
    }

    for(size_t j = pos; can_finish && (j < count); j++)
    {
      if(referenced[j])
        can_finish = collect_unfinished_narrowings(tp_nodes[j], &seen, &defs,
          &illegal, opt);
    }

    if(can_finish)
      finished = finish_narrowings_for_now(defs, opt);
    else
      ready = CONSTRAINT_WAITING;

    astlist_free(defs);
    deferred_node_set_destroy(&seen);
  }

  subtype_temp_typeparam_enter();

  ast_t** temps = (ast_t**)ponyint_pool_alloc_size(count * sizeof(ast_t*));
  bool* specialized_temp = (bool*)ponyint_pool_alloc_size(
    count * sizeof(bool));
  memset(temps, 0, count * sizeof(ast_t*));
  memset(specialized_temp, 0, count * sizeof(bool));

  for(size_t j = pos; j < count; j++)
  {
    ast_t* tp_j = tp_nodes[j];
    bool dup_child[3] = {true, true, false};
    temps[j] = ast_dup_partial(tp_j, dup_child, true, false, false);
    ast_setdata(temps[j], temps[j]);

    if(is_alias_typeparam(tp_j))
      ast_setflag(temps[j], AST_FLAG_ALIAS_TYPEPARAM);
  }

  ast_t* subst_args = ast_from(typeparams, TK_TYPEARGS);
  size_t m = 0;

  for(ast_t* arg = ast_child(typeargs_so_far); (arg != NULL) && (m < pos);
    arg = ast_sibling(arg), m++)
    ast_append(subst_args, ast_dup(arg));

  for(size_t j = pos; j < count; j++)
  {
    ast_t* tp_j = tp_nodes[j];
    ast_t* id = ast_child(tp_j);
    BUILD(ref, tp_j, NODE(TK_TYPEPARAMREF, TREE(id) NONE NONE));
    ast_setdata(ref, temps[j]);
    ast_append(subst_args, ref);
  }

  bool declared_missing_cap = false;

  if(!opts->check_written_constraints || (ready == CONSTRAINT_READY))
  {
    size_t idx = 0;

    for(ast_t* arg = ast_child(subst_args); (arg != NULL) && (idx < pos);
      arg = ast_sibling(arg), idx++)
    {
      if(referenced[idx])
        populate_typeparam_caps_in_tree(arg, NULL,
          opts->check_written_constraints, &declared_missing_cap);
    }
  }

  reify_arrow_mode_t arrow_mode = (opts->nonrec_mode != REIFY_NONREC_OFF) ?
    REIFY_ARROWS_DEFER_ALL : REIFY_ARROWS_REDUCE;

  for(size_t j = pos; j < count; j++)
  {
    ast_t* c = ast_childidx(temps[j], 1);

    if(referenced[j] && tree_references_earlier_param(c, typeparams, pos))
    {
      specialized_temp[j] = true;
      ast_t* specialized = reify_impl(c, typeparams, subst_args, arrow_mode,
        false, NULL, opts->nonrec_mode, NULL, false, false, opt, true);

      if(opts->nonrec_mode != REIFY_NONREC_OFF)
        reify_reduce_all_arrows_impl(&specialized, false, false, false, NULL,
          opts->nonrec_mode, opt);

      ast_replace(&c, specialized);

      if(ast_type(temps[j]) != NULL)
        ast_settype(temps[j], NULL);
    } else {
      rewrite_temp_typeparam_refs(c, typeparams, temps, pos, count);

      if(ast_type(temps[j]) != NULL)
        rewrite_temp_typeparam_refs(ast_type(temps[j]), typeparams, temps, pos,
          count);
    }
  }

  // Propagate specialization transitively across later sibling constraints so
  // a sibling constrained by a specialized sibling also falls back to its
  // declared capability instead of injecting TK_ERRORTYPE.
  bool spec_progress = true;

  while(spec_progress)
  {
    spec_progress = false;

    for(size_t j = pos; j < count; j++)
    {
      if(referenced[j] && !specialized_temp[j] &&
        tree_references_any_marked(ast_childidx(tp_nodes[j], 1), typeparams,
          specialized_temp, pos, count))
      {
        specialized_temp[j] = true;
        spec_progress = true;
      }
    }
  }

  ast_t* defarg_copy = ast_dup(defarg);
  bool temps_caps_ready = !opts->check_written_constraints ||
    (ready == CONSTRAINT_READY);

  if(!temps_caps_ready && (tp_ready == CONSTRAINT_READY) &&
    (ready != CONSTRAINT_INVALID))
  {
    constraint_check_ctx_t cc;
    constraint_check_ctx_init(&cc, opts->nonrec_mode, typeparams, pos,
      opts->modified_aliases, opts->live_written, opt);
    temps_caps_ready = true;

    for(size_t j = pos; j < count; j++)
    {
      if(referenced[j] && specialized_temp[j] &&
        (constraint_walk_check(ast_childidx(temps[j], 1), &cc, false) !=
          CONSTRAINT_READY))
      {
        temps_caps_ready = false;
        break;
      }
    }

    constraint_check_ctx_destroy(&cc);
  }

  if(temps_caps_ready)
  {
    for(size_t j = pos; j < count; j++)
    {
      if(referenced[j])
        populate_typeparam_caps_in_tree(ast_childidx(temps[j], 1), NULL,
          opts->check_written_constraints,
          specialized_temp[j] ? NULL : &declared_missing_cap);
    }

    size_t idx = 0;

    for(ast_t* arg = ast_child(subst_args); arg != NULL;
      arg = ast_sibling(arg), idx++)
    {
      if((idx < pos) && referenced[idx] &&
        (!opts->check_written_constraints || (ready == CONSTRAINT_READY)))
      {
        populate_typeparam_caps_in_tree(arg, NULL, false, NULL);
      } else if((idx >= pos) && (idx < count) && referenced[idx]) {
        bool cap_missing = false;
        populate_typeparam_caps_in_tree(arg, NULL, true, &cap_missing);

        if(cap_missing)
        {
          if(specialized_temp[idx])
          {
            // Specialization made the constraint uninhabited, though the
            // declared constraint may be valid. Fall back to the declared cap
            // (a sound upper bound) so constraint checking reports the
            // mismatch instead of injecting TK_ERRORTYPE.
            ast_t* tp_j = tp_nodes[idx];
            ast_t* saved_def = (ast_t*)ast_data(arg);
            ast_setdata(arg, tp_j);
            type_set_start_cap(arg, TK_NONE);
            typeparam_set_cap(arg);
            ast_setdata(arg, saved_def);

            if(type_start_cap(arg) == TK_NONE)
              declared_missing_cap = true;
          } else {
            declared_missing_cap = true;
          }
        }
      }
    }

    if(!opts->check_written_constraints || (defarg_ready == CONSTRAINT_READY))
      populate_typeparam_caps_in_tree(defarg_copy, typeparams,
        opts->check_written_constraints, &declared_missing_cap);

    if(opts->check_written_constraints && (ready == CONSTRAINT_READY) &&
      declared_missing_cap)
      ready = CONSTRAINT_INVALID;
  }

  ast_t* reified = NULL;
  const char* dangling = NULL;
  bool has_waiting_alias = false;
  bool hits_deferred = false;
  reify_temp_reduce_t temp_reduce = {temps, pos, count};
  const reify_temp_reduce_t* tr = opts->defer_alias_arrows ?
    &temp_reduce : NULL;

  bool simplified = false;
  bool* saved_simplified_flag = reify_default_simplified_flag;
  bool saved_preserve_stamps = reify_preserve_default_stamps;
  reify_default_simplified_flag = &simplified;
  reify_preserve_default_stamps = (prechecks_head != NULL);
  viewpoint_default_temps_t default_temps_frame;
  viewpoint_default_temps_push(&default_temps_frame, temps, pos, count);

  reified = reify_default_raw(typeparam, defarg_copy, typeparams,
    subst_args, arrow_mode, opts->defer_alias_arrows, tr,
    opts->nonrec_mode, opt);

  if((opts->nonrec_mode != REIFY_NONREC_OFF) ||
    arrow_tree_has_temp_left(reified, &temp_reduce))
    reify_reduce_all_arrows_impl(&reified, true, false,
      opts->defer_alias_arrows, &temp_reduce, opts->nonrec_mode, opt);

  viewpoint_default_temps_pop(&default_temps_frame);
  reify_preserve_default_stamps = saved_preserve_stamps;
  reify_default_simplified_flag = saved_simplified_flag;

  dangling = find_dangling_temp_ref(reified, temps, typeparams, pos, count);
  bool reified_deferred = (dangling == NULL) &&
    reify_has_deferred_default(reified);
  bool wait_reified_deferred = reified_deferred &&
    (opts->allow_wait_deferred ||
      (opts->nonrec_mode == REIFY_NONREC_CHECK_ALIASES));
  has_waiting_alias = (opts->nonrec_mode == REIFY_NONREC_CHECK_ALIASES) &&
    (tree_has_waiting_alias(reified) ||
      ((dangling != NULL) && tree_has_typealiasref(reified)));
  hits_deferred = (dangling != NULL) && opts->allow_wait_deferred &&
    type_hits_deferred_alias_impl(reified, opts->nonrec_mode,
      opts->modified_aliases);

  if(dangling != NULL)
  {
    for(size_t j = pos; j < count; j++)
    {
      if(!referenced[j])
        continue;

      ast_t* tc = ast_childidx(temps[j], 1);

      if((opts->nonrec_mode == REIFY_NONREC_CHECK_ALIASES) &&
        !has_waiting_alias && tree_has_waiting_alias(tc))
        has_waiting_alias = true;

      if(opts->allow_wait_deferred && !hits_deferred &&
        type_hits_deferred_alias_impl(tc, opts->nonrec_mode,
          opts->modified_aliases))
        hits_deferred = true;
    }
  }

  if((dangling == NULL) && !wait_reified_deferred && (prechecks_head != NULL))
  {
    maybe_record_default_precheck(typeparam, defarg_copy, typeparams,
      subst_args, reified, pos, opts, temps, count, simplified,
      prechecks_head, prechecks_tail, opt);
    propagate_typeparam_default_prechecks(typeparam, typeparams, subst_args,
      pos, opts, temps, count, prechecks_head, prechecks_tail, opt);
  }

  subtype_temp_typeparam_leave();
  restore_narrowings(finished);

  ast_free_unattached(defarg_copy);
  ast_free_unattached(subst_args);

  for(size_t j = pos; j < count; j++)
    ast_free_unattached(temps[j]);

  ponyint_pool_free_size(count * sizeof(bool), specialized_temp);
  ponyint_pool_free_size(count * sizeof(ast_t*), temps);
  ponyint_pool_free_size(count * sizeof(bool), referenced);
  ponyint_pool_free_size(count * sizeof(ast_t*), tp_nodes);

  if(wait_reified_deferred)
  {
    ast_free_unattached(reified);
    return REIFY_DEFAULT_WAITED;
  }

  if(dangling != NULL)
  {
    ast_free_unattached(reified);

    if(((opts->nonrec_mode == REIFY_NONREC_CHECK_ALIASES) &&
        (has_waiting_alias || (ready != CONSTRAINT_READY))) ||
      (opts->allow_wait_deferred && (ready == CONSTRAINT_WAITING)) ||
      hits_deferred)
      return REIFY_DEFAULT_WAITED;

    if(opts->check_written_constraints && (ready == CONSTRAINT_INVALID))
      return REIFY_DEFAULT_INVALID_CONSTRAINT;

    if(dangling_out != NULL)
      *dangling_out = dangling;

    return REIFY_DEFAULT_DANGLING;
  }

  *out_reified = reified;
  return REIFY_DEFAULT_OK;
}

static reify_default_status_t reify_default_impl(ast_t* typeparam,
  ast_t* typeparams, ast_t* typeargs_so_far, size_t pos,
  const reify_default_opts_t* opts, ast_t** out_reified,
  const char** dangling_out, reify_precheck_item_t** prechecks_head,
  reify_precheck_item_t** prechecks_tail, pass_opt_t* opt)
{
  *out_reified = NULL;

  if(dangling_out != NULL)
    *dangling_out = NULL;

  ast_t* defarg = ast_childidx(typeparam, 2);

  if(ast_id(defarg) == TK_NONE)
    return REIFY_DEFAULT_NONE;

  if(find_dangling_default_ref(defarg, typeparams, pos) == NULL)
  {
    ast_t* reified;
    bool simplified = false;
    bool* saved_simplified_flag = reify_default_simplified_flag;
    bool saved_preserve_stamps = reify_preserve_default_stamps;
    reify_default_simplified_flag = &simplified;
    reify_preserve_default_stamps = (prechecks_head != NULL);

    if(opts->nonrec_mode == REIFY_NONREC_OFF)
    {
      reified = reify_default_raw(typeparam, defarg, typeparams,
        typeargs_so_far, REIFY_ARROWS_REDUCE, opts->defer_alias_arrows, NULL,
        REIFY_NONREC_OFF, opt);
    } else {
      reified = reify_default_raw(typeparam, defarg, typeparams,
        typeargs_so_far, REIFY_ARROWS_DEFER_ALL, opts->defer_alias_arrows, NULL,
        opts->nonrec_mode, opt);
      reify_reduce_all_arrows_impl(&reified, true, false,
        opts->defer_alias_arrows, NULL, opts->nonrec_mode, opt);
    }

    reify_preserve_default_stamps = saved_preserve_stamps;
    reify_default_simplified_flag = saved_simplified_flag;

    if(prechecks_head != NULL)
    {
      maybe_record_default_precheck(typeparam, defarg, typeparams,
        typeargs_so_far, reified, pos, opts, NULL, 0, simplified,
        prechecks_head, prechecks_tail, opt);
      propagate_typeparam_default_prechecks(typeparam, typeparams,
        typeargs_so_far, pos, opts, NULL, 0, prechecks_head, prechecks_tail,
        opt);
    }

    *out_reified = reified;
    return REIFY_DEFAULT_OK;
  }

  return reify_default_with_temps(typeparam, defarg, typeparams,
    typeargs_so_far, pos, opts, out_reified, dangling_out, prechecks_head,
    prechecks_tail, opt);
}

ast_t* reify_default(ast_t* typeparam, ast_t* typeparams,
  ast_t* typeargs_so_far, size_t pos, pass_opt_t* opt,
  const char** dangling_out)
{
  reify_default_opts_t opts = {
    .nonrec_mode = REIFY_NONREC_OFF
  };
  ast_t* reified = NULL;
  reify_default_impl(typeparam, typeparams, typeargs_so_far, pos, &opts,
    &reified, dangling_out, NULL, NULL, opt);
  return reified;
}

bool reify_check_default_isects(ast_t* typeparam, ast_t* typeparams,
  ast_t* typeargs_so_far, size_t pos, ast_t* owner, pass_opt_t* opt)
{
  ast_t* defarg = ast_childidx(typeparam, 2);

  if(ast_id(defarg) == TK_NONE)
    return true;

  bool has_stored = program_typeparam_default_prechecks(typeparam) != NULL;

  if(!has_stored && !tree_has_alias_or_isect(defarg) &&
    !tree_has_alias_or_isect(typeargs_so_far))
    return true;

  reify_default_opts_t opts = {
    .nonrec_mode = REIFY_NONREC_OFF
  };
  ast_t* reified = NULL;
  reify_precheck_item_t* prechecks = NULL;
  reify_precheck_item_t* prechecks_tail = NULL;
  reify_default_status_t status = reify_default_impl(typeparam, typeparams,
    typeargs_so_far, pos, &opts, &reified, NULL, &prechecks, &prechecks_tail,
    opt);
  ast_free_unattached(reified);

  if(status != REIFY_DEFAULT_OK)
  {
    free_reify_prechecks(prechecks);
    return true;
  }

  return commit_default_prechecks(owner, prechecks, true, opt);
}

bool defaults_supply_all_typeargs(ast_t* typeparams, pass_opt_t* opt)
{
  ast_t* typeargs = ast_from(typeparams, TK_NONE);
  bool ok = reify_defaults(typeparams, typeargs, false, opt);
  ast_free_unattached(typeargs);
  return ok;
}

static bool check_default_typearg_arity(ast_t* typeparams, ast_t* typeargs,
  bool errors, size_t* arg_count_out, bool* complete_out, pass_opt_t* opt)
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
  *arg_count_out = arg_count;
  *complete_out = (param_count == arg_count);

  if(param_count >= arg_count)
    return true;

  if(errors)
  {
    ast_error(opt->check.errors, typeargs, "too many type arguments");
    ast_error_continue(opt->check.errors, typeparams, "definition is here");
  }

  return false;
}

static bool reify_defaults_impl(ast_t* typeparams, ast_t* typeargs,
  bool errors, bool defer_alias_arrows, pass_opt_t* opt)
{
  size_t arg_count = 0;
  bool complete = false;

  if(!check_default_typearg_arity(typeparams, typeargs, errors, &arg_count,
    &complete, opt))
    return false;

  if(complete)
    return true;

  ast_t* typeparam = ast_childidx(typeparams, arg_count);
  reify_default_opts_t opts = {
    .defer_alias_arrows = defer_alias_arrows,
    .nonrec_mode = REIFY_NONREC_OFF,
    .owner_typeargs = typeargs
  };
  bool track_prechecks = errors ||
    is_inside_alias_body(typeargs) ||
    (enclosing_alias_default_tp(typeargs) != NULL) ||
    (enclosing_alias_lambda_iface(typeargs, opt) != NULL);
  reify_precheck_item_t* prechecks = NULL;
  reify_precheck_item_t* prechecks_tail = NULL;

  while(typeparam != NULL)
  {
    ast_t* defarg = ast_childidx(typeparam, 2);

    if(ast_id(defarg) == TK_NONE)
      break;

    const char* dangling = NULL;
    ast_t* reified = NULL;
    reify_default_status_t status = reify_default_impl(typeparam, typeparams,
      typeargs, arg_count, &opts, &reified, &dangling,
      track_prechecks ? &prechecks : NULL,
      track_prechecks ? &prechecks_tail : NULL, opt);

    if(status == REIFY_DEFAULT_DANGLING)
    {
      free_reify_prechecks(prechecks);

      if(errors)
      {
        ast_error(opt->check.errors, typeargs, "not enough type arguments");
        ast_error_continue(opt->check.errors, defarg,
          "default refers to type parameter %s", dangling);
      }

      return false;
    }

    if(reified == NULL)
      break;

    ast_setid(typeargs, TK_TYPEARGS);
    ast_append(typeargs, reified);
    typeparam = ast_sibling(typeparam);
    arg_count++;
  }

  if(typeparam != NULL)
  {
    free_reify_prechecks(prechecks);

    if(errors)
    {
      ast_error(opt->check.errors, typeargs, "not enough type arguments");
      ast_error_continue(opt->check.errors, typeparams, "definition is here");
    }

    return false;
  }

  return commit_default_prechecks(typeargs, prechecks, errors, opt);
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

bool reify_defaults_deferred(ast_t* typeparams, ast_t* typeargs, bool errors,
  bool defer_alias_arrows, pass_opt_t* opt)
{
  size_t arg_count = 0;
  bool complete = false;

  if(!check_default_typearg_arity(typeparams, typeargs, errors, &arg_count,
    &complete, opt))
    return false;

  if(complete)
    return true;

  bool prog_has_deferred = program_has_deferred_defaults(typeparams);
  bool args_deferred = prog_has_deferred &&
    reify_has_deferred_default(typeargs);
  bool args_has_alias_or_isect = tree_has_alias_or_isect(typeargs);
  ast_t* typeparam = ast_childidx(typeparams, arg_count);

  while(typeparam != NULL)
  {
    ast_t* defarg = ast_childidx(typeparam, 2);

    if(ast_id(defarg) == TK_NONE)
    {
      if(errors)
      {
        ast_error(opt->check.errors, typeargs, "not enough type arguments");
        ast_error_continue(opt->check.errors, typeparams, "definition is here");
      }

      return false;
    }

    bool defarg_deferred = (prog_has_deferred &&
      reify_has_deferred_default(defarg)) ||
      (program_typeparam_default_prechecks(typeparam) != NULL);
    bool defer_for_precheck = false;

    if((find_dangling_default_ref(defarg, typeparams, arg_count) == NULL) &&
      !args_deferred && !defarg_deferred)
    {
      bool simplified = false;
      bool* saved_simplified_flag = reify_default_simplified_flag;
      reify_default_simplified_flag = &simplified;
      ast_t* reified = reify_default_raw(typeparam, defarg, typeparams,
        typeargs, REIFY_ARROWS_REDUCE, defer_alias_arrows, NULL,
        REIFY_NONREC_OFF, opt);
      reify_default_simplified_flag = saved_simplified_flag;

      if(simplified &&
        (args_has_alias_or_isect || tree_has_alias_or_isect(defarg)))
      {
        ast_free_unattached(reified);
        defer_for_precheck = true;
      } else {
        if(prog_has_deferred && reify_has_deferred_default(reified))
          args_deferred = true;

        if(!args_has_alias_or_isect && tree_has_alias_or_isect(reified))
          args_has_alias_or_isect = true;

        ast_setid(typeargs, TK_TYPEARGS);
        ast_append(typeargs, reified);
        typeparam = ast_sibling(typeparam);
        arg_count++;
        continue;
      }
    }

    if(!defer_for_precheck)
    {
      const char* outside = find_dangling_outside_eliminable_pos(defarg,
        typeparams, arg_count);

      if(outside != NULL)
      {
        if(errors)
        {
          ast_error(opt->check.errors, typeargs, "not enough type arguments");
          ast_error_continue(opt->check.errors, defarg,
            "default refers to type parameter %s", outside);
        }

        return false;
      }
    }

    for(ast_t* rest = ast_sibling(typeparam); rest != NULL;
      rest = ast_sibling(rest))
    {
      if(ast_id(ast_childidx(rest, 2)) == TK_NONE)
      {
        if(errors)
        {
          ast_error(opt->check.errors, typeargs, "not enough type arguments");
          ast_error_continue(opt->check.errors, typeparams,
            "definition is here");
        }

        return false;
      }
    }

    ast_setflag(typeargs, AST_FLAG_DEFAULT_DEFERRED);
    program_set_has_deferred_defaults(typeparams);
    return true;
  }

  return true;
}

typedef struct deferred_ctx_t
{
  deferred_node_set_t done;
  deferred_node_set_t visiting;
  deferred_node_set_t checked_tps;
  deferred_node_set_t expanding_tps;
  deferred_node_set_t modified_aliases;
  bool track_modified_aliases;
  ast_t*** waiting_nodes;
  size_t* waiting_count;
  size_t* waiting_cap;
  deferred_node_set_t* waiting_set;
  written_types_t* live_written;
  reify_nonrec_mode_t nonrec_mode;
  reify_deferred_flags_t flags;
  bool changed;
  bool alias_body_changed;
  bool waited;
  pass_opt_t* opt;
} deferred_ctx_t;

static void deferred_ctx_init(deferred_ctx_t* ctx,
  reify_nonrec_mode_t nonrec_mode, reify_deferred_flags_t flags,
  pass_opt_t* opt)
{
  memset(ctx, 0, sizeof(deferred_ctx_t));
  deferred_node_set_init(&ctx->done, 32);
  deferred_node_set_init(&ctx->visiting, 32);
  deferred_node_set_init(&ctx->checked_tps, 16);
  deferred_node_set_init(&ctx->expanding_tps, 16);
  ctx->track_modified_aliases =
    (flags & REIFY_DEFERRED_WAVE_ALIAS_BODY) != 0;

  if(ctx->track_modified_aliases)
    deferred_node_set_init(&ctx->modified_aliases, 16);

  ctx->nonrec_mode = nonrec_mode;
  ctx->flags = flags;
  ctx->opt = opt;
}

static void deferred_ctx_destroy(deferred_ctx_t* ctx)
{
  deferred_node_set_destroy(&ctx->done);
  deferred_node_set_destroy(&ctx->visiting);
  deferred_node_set_destroy(&ctx->checked_tps);
  deferred_node_set_destroy(&ctx->expanding_tps);

  if(ctx->track_modified_aliases)
    deferred_node_set_destroy(&ctx->modified_aliases);

  if(ctx->live_written != NULL)
    written_types_free(ctx->live_written);
}

static bool deferred_ctx_should_stop(const deferred_ctx_t* ctx)
{
  return ((ctx->flags & REIFY_DEFERRED_STOP_ON_CHANGE) != 0) && ctx->changed;
}

static bool deferred_done_contains(deferred_ctx_t* ctx, ast_t* node)
{
  return deferred_set_contains(&ctx->done, node);
}

static void deferred_done_add(deferred_ctx_t* ctx, ast_t* node)
{
  deferred_set_add(&ctx->done, node);
}

static bool deferred_visiting_contains(deferred_ctx_t* ctx, ast_t* node)
{
  return deferred_set_contains(&ctx->visiting, node);
}

static void deferred_visiting_add(deferred_ctx_t* ctx, ast_t* node)
{
  deferred_set_add(&ctx->visiting, node);
}

static void deferred_visiting_remove(deferred_ctx_t* ctx, ast_t* node)
{
  deferred_node_set_remove(&ctx->visiting, node);
}

static void push_clean_ancestor_frames(ast_t* node, pass_opt_t* opt,
  size_t* pushed_out)
{
  ast_t* stack_buf[32];
  ast_t** ancs = stack_buf;
  size_t cap = 32;
  size_t count = 0;
  bool heap = false;

  for(ast_t* p = ast_parent(node); (p != NULL) && (ast_id(p) != TK_PROGRAM);
    p = ast_parent(p))
  {
    if(count == cap)
    {
      if(!heap)
      {
        ast_t** grown = (ast_t**)ponyint_pool_alloc_size(
          cap * 2 * sizeof(ast_t*));
        memcpy(grown, ancs, count * sizeof(ast_t*));
        ancs = grown;
        cap *= 2;
        heap = true;
      } else {
        ast_stack_push(&ancs, &count, &cap, p);
        continue;
      }
    }

    ancs[count++] = p;
  }

  size_t pushed = 0;

  if(frame_push(&opt->check, NULL))
    pushed++;

  for(size_t i = count; i > 0; i--)
  {
    if(frame_push(&opt->check, ancs[i - 1]))
      pushed++;
  }

  if(heap)
    ponyint_pool_free_size(cap * sizeof(ast_t*), ancs);

  *pushed_out = pushed;
}

static void pop_clean_frames(pass_opt_t* opt, size_t pushed)
{
  while(pushed-- > 0)
    frame_pop(&opt->check);
}

static bool resolve_deferred_walk(ast_t* node, deferred_ctx_t* ctx);

static bool is_inside_alias_body(ast_t* node)
{
  for(ast_t* p = ast_parent(node); p != NULL; p = ast_parent(p))
  {
    if(ast_id(p) == TK_PROVIDES)
    {
      ast_t* owner = ast_parent(p);
      return (owner != NULL) && (ast_id(owner) == TK_TYPE);
    }
  }

  return false;
}

static ast_t* enclosing_alias_or_lambda_def(ast_t* node)
{
  for(ast_t* p = ast_parent(node); p != NULL; p = ast_parent(p))
  {
    token_id id = ast_id(p);

    if(id == TK_TYPE)
      return p;

    if((id == TK_INTERFACE) && is_lambda_type_def(p))
      return p;
  }

  return NULL;
}

static bool reified_hits_expanding_tps(ast_t* node, ast_t* cur_tps,
  deferred_ctx_t* ctx)
{
  if(node == NULL)
    return false;

  token_id id = ast_id(node);

  if((id == TK_NOMINAL) || (id == TK_TYPEALIASREF))
  {
    ast_t* args = ast_childidx(node, (id == TK_NOMINAL) ? 2 : 1);

    if((args != NULL) && ast_checkflag(args, AST_FLAG_DEFAULT_DEFERRED))
    {
      ast_t* def = (ast_t*)ast_data(node);

      if(def != NULL)
      {
        ast_t* def_tps = ast_childidx(def, 1);

        if((def_tps == cur_tps) ||
          ((ctx != NULL) && deferred_set_contains(&ctx->expanding_tps,
            def_tps)))
          return true;
      }
    }
  }

  for(ast_t* c = ast_child(node); c != NULL; c = ast_sibling(c))
  {
    if(reified_hits_expanding_tps(c, cur_tps, ctx))
      return true;
  }

  return false;
}

static bool reify_check_deferred_defaults(ast_t* typeparams, ast_t* typeargs,
  reify_nonrec_mode_t nonrec_mode, reify_deferred_flags_t flags,
  deferred_ctx_t* ctx, bool* changed_out, bool* waited_out,
  bool* had_invalid_out, pass_opt_t* opt)
{
  bool defer_in_narrowings = (flags & REIFY_DEFERRED_SKIP_NARROWINGS) != 0;
  bool allow_wait_deferred = (flags & REIFY_DEFERRED_ALLOW_WAIT) != 0;
  bool errors = (flags & REIFY_DEFERRED_NO_ERRORS) == 0;
  size_t param_count = ast_childcount(typeparams);
  size_t k = ast_childcount(typeargs);

  if(k >= param_count)
  {
    ast_clearflag(typeargs, AST_FLAG_DEFAULT_DEFERRED);
    return true;
  }

  if((ctx != NULL) && deferred_set_contains(&ctx->expanding_tps, typeparams))
  {
    if(errors)
    {
      ast_error(opt->check.errors, typeargs, "not enough type arguments");
      ast_error_continue(opt->check.errors, typeparams,
        "default type argument is cyclic");
      ast_clearflag(typeargs, AST_FLAG_DEFAULT_DEFERRED);
    }

    return false;
  }

  ast_t* prefix = ast_from(typeargs, TK_TYPEARGS);

  for(ast_t* arg = ast_child(typeargs); arg != NULL; arg = ast_sibling(arg))
    ast_append(prefix, ast_dup(arg));

  bool* slot_invalid = (bool*)ponyint_pool_alloc_size(
    param_count * sizeof(bool));
  memset(slot_invalid, 0, param_count * sizeof(bool));
  bool any_invalid = false;
  reify_precheck_item_t* prechecks = NULL;
  reify_precheck_item_t* prechecks_tail = NULL;
  bool prefix_has_deferred = allow_wait_deferred &&
    reify_has_deferred_default(prefix);

  for(size_t i = k; i < param_count; i++)
  {
    ast_t* tp = ast_childidx(typeparams, i);
    ast_t* defarg = ast_childidx(tp, 2);

    if(ast_id(defarg) == TK_NONE)
    {
      if(errors)
      {
        ast_error(opt->check.errors, typeargs, "not enough type arguments");
        ast_error_continue(opt->check.errors, typeparams, "definition is here");
        ast_clearflag(typeargs, AST_FLAG_DEFAULT_DEFERRED);
      }

      free_reify_prechecks(prechecks);
      ponyint_pool_free_size(param_count * sizeof(bool), slot_invalid);
      ast_free_unattached(prefix);
      return false;
    }

    if(allow_wait_deferred &&
      (prefix_has_deferred || reify_has_deferred_default(defarg)))
    {
      if(waited_out != NULL)
        *waited_out = true;

      if(ctx != NULL)
        ctx->waited = true;

      free_reify_prechecks(prechecks);
      ponyint_pool_free_size(param_count * sizeof(bool), slot_invalid);
      ast_free_unattached(prefix);
      return true;
    }

    const char* dangling = NULL;
    ast_t* reified = NULL;

    if((ctx != NULL) && (ctx->live_written == NULL) &&
      (program_last_pass_done(typeparams) < PASS_TYPEALIAS_RECURSION))
      ctx->live_written = written_types_create_live();

    reify_default_opts_t def_opts = {
      .defer_alias_arrows = true,
      .check_written_constraints = true,
      .defer_in_narrowings = defer_in_narrowings,
      .allow_wait_deferred = allow_wait_deferred,
      .nonrec_mode = nonrec_mode,
      .modified_aliases = ((ctx != NULL) && ctx->track_modified_aliases) ?
        &ctx->modified_aliases : NULL,
      .live_written = (ctx != NULL) ? ctx->live_written : NULL,
      .owner_typeargs = typeargs
    };
    reify_default_status_t status = reify_default_impl(tp, typeparams, prefix,
      i, &def_opts, &reified, &dangling, &prechecks, &prechecks_tail, opt);

    if(status == REIFY_DEFAULT_WAITED)
    {
      if(waited_out != NULL)
        *waited_out = true;

      if(ctx != NULL)
        ctx->waited = true;

      free_reify_prechecks(prechecks);
      ponyint_pool_free_size(param_count * sizeof(bool), slot_invalid);
      ast_free_unattached(prefix);
      return true;
    }

    if(status == REIFY_DEFAULT_DANGLING)
    {
      if(errors)
      {
        ast_error(opt->check.errors, typeargs, "not enough type arguments");
        ast_error_continue(opt->check.errors, defarg,
          "default refers to type parameter %s", dangling);
        ast_clearflag(typeargs, AST_FLAG_DEFAULT_DEFERRED);
      }

      free_reify_prechecks(prechecks);
      ponyint_pool_free_size(param_count * sizeof(bool), slot_invalid);
      ast_free_unattached(prefix);
      return false;
    }

    if(status == REIFY_DEFAULT_INVALID_CONSTRAINT)
    {
      any_invalid = true;
      slot_invalid[i] = true;
      // Pre-PASS_EXPR type walks skip TK_ERRORTYPE checks unless this program
      // flag is set; use `typeparams` because `typeargs` may be detached.
      program_set_has_type_errortype(typeparams);
      ast_t* err_type = ast_from(typeargs, TK_ERRORTYPE);
      ast_append(prefix, err_type);
      continue;
    }

    if(reified_hits_expanding_tps(reified, typeparams, ctx))
    {
      ast_free_unattached(reified);
      free_reify_prechecks(prechecks);
      ponyint_pool_free_size(param_count * sizeof(bool), slot_invalid);
      ast_free_unattached(prefix);

      if(allow_wait_deferred)
      {
        if(waited_out != NULL)
          *waited_out = true;

        if(ctx != NULL)
          ctx->waited = true;

        return true;
      }

      if(errors)
      {
        ast_error(opt->check.errors, typeargs, "not enough type arguments");
        ast_error_continue(opt->check.errors, defarg,
          "default type argument is cyclic");
        ast_clearflag(typeargs, AST_FLAG_DEFAULT_DEFERRED);
      }

      return false;
    }

    if(allow_wait_deferred && !prefix_has_deferred &&
      reify_has_deferred_default(reified))
      prefix_has_deferred = true;

    ast_append(prefix, reified);
  }

  ast_t* parent = ast_parent(typeargs);
  bool is_alias_ref = (parent != NULL) && (ast_id(parent) == TK_TYPEALIASREF);
  bool is_nominal = (parent != NULL) && (ast_id(parent) == TK_NOMINAL);
  bool synth = ast_checkflag(typeargs, AST_FLAG_SYNTHESIZED) ||
    ((parent != NULL) && ast_checkflag(parent, AST_FLAG_SYNTHESIZED));

  ast_setid(typeargs, TK_TYPEARGS);
  size_t idx = 0;

  while(idx < k)
  {
    ast_t* drop = ast_pop(prefix);
    ast_free_unattached(drop);
    idx++;
  }

  for(size_t i = k; i < param_count; i++)
  {
    ast_t* arg = ast_pop(prefix);

    if(is_alias_ref)
      ast_setflag(arg, AST_FLAG_DEFAULT_TYPEARG);
    else if(is_nominal)
      ast_setflag(arg, AST_FLAG_BUILT_TYPE);

    if(synth)
      ast_setflag_tree(arg, AST_FLAG_SYNTHESIZED);

    if(!slot_invalid[i])
      reify_mark_copied_arrows(arg);

    ast_resetpass(arg, PASS_NAME_RESOLUTION);
    ast_append(typeargs, arg);
  }

  ast_clearflag(typeargs, AST_FLAG_DEFAULT_DEFERRED);
  ponyint_pool_free_size(param_count * sizeof(bool), slot_invalid);
  ast_free_unattached(prefix);

  bool prechecks_ok = true;

  if(ast_nearest(typeargs, TK_PROGRAM) != NULL)
  {
    prechecks_ok = commit_default_prechecks(typeargs, prechecks, errors, opt);
  } else {
    for(ast_t* arg = ast_childidx(typeargs, k); arg != NULL;
      arg = ast_sibling(arg))
      clear_isect_checked_tree(arg);

    free_reify_prechecks(prechecks);
  }

  if(!prechecks_ok && errors)
    return false;

  ast_t* owner_def = enclosing_alias_or_lambda_def(typeargs);
  bool alias_def_changed = (owner_def != NULL);

  if(changed_out != NULL)
    *changed_out = true;

  if(ctx != NULL)
  {
    ctx->changed = true;

    if(alias_def_changed)
    {
      ctx->alias_body_changed = true;

      if(ctx->track_modified_aliases)
        deferred_set_add(&ctx->modified_aliases, owner_def);

      if(ctx->live_written != NULL)
      {
        written_types_free(ctx->live_written);
        ctx->live_written = NULL;
      }
    }
  }

  if(had_invalid_out != NULL)
    *had_invalid_out = any_invalid;

  bool wave_resets = (ctx != NULL) &&
    (ctx->track_modified_aliases ||
      (ctx->nonrec_mode == REIFY_NONREC_CHECK_ALIASES));

  if(alias_def_changed && !wave_resets && program_aliases_resolved(typeparams))
    program_alias_body_changed(typeparams);

  if((ctx != NULL) && deferred_ctx_should_stop(ctx))
    return true;

  if((ctx != NULL) && (nonrec_mode != REIFY_NONREC_EARLY))
  {
    deferred_set_add(&ctx->expanding_tps, typeparams);
    bool walk_ok = true;

    for(ast_t* arg = ast_childidx(typeargs, k); arg != NULL;
      arg = ast_sibling(arg))
    {
      if(!resolve_deferred_walk(arg, ctx))
      {
        walk_ok = false;
        break;
      }

      if(deferred_ctx_should_stop(ctx))
        break;
    }

    deferred_node_set_remove(&ctx->expanding_tps, typeparams);

    if(!walk_ok)
      return false;
  }

  return true;
}

typedef struct alias_graph_frame_t
{
  ast_t* def;
  ast_t** deps;
  size_t dep_count;
  size_t dep_cap;
  size_t dep_idx;
} alias_graph_frame_t;

static void collect_direct_alias_deps(ast_t* node, ast_t*** deps,
  size_t* count, size_t* cap)
{
  if(node == NULL)
    return;

  if(ast_id(node) == TK_TYPEALIASREF)
  {
    ast_t* def = (ast_t*)ast_data(node);

    if((def != NULL) && (ast_id(def) == TK_TYPE))
      ast_stack_push(deps, count, cap, def);
  }

  for(ast_t* c = ast_child(node); c != NULL; c = ast_sibling(c))
    collect_direct_alias_deps(c, deps, count, cap);
}

static bool visit_early_alias_names(ast_t* alias_def, pass_opt_t* opt);

static bool resolve_early_tree(ast_t* tree, bool in_body_step,
  bool* any_alias_resolved, bool* nested_failed, deferred_ctx_t* ctx,
  pass_opt_t* opt);

static bool resolve_alias_graph_impl(ast_t* root_def, bool early_names,
  bool* any_alias_resolved, bool* nested_failed, deferred_ctx_t* ctx,
  pass_opt_t* opt)
{
  if((root_def == NULL) || (ast_id(root_def) != TK_TYPE) ||
    (!early_names && deferred_ctx_should_stop(ctx)))
    return true;

  if(deferred_done_contains(ctx, root_def) ||
    deferred_visiting_contains(ctx, root_def))
    return true;

  size_t stack_cap = 16;
  size_t stack_len = 0;
  alias_graph_frame_t* stack = (alias_graph_frame_t*)ponyint_pool_alloc_size(
    stack_cap * sizeof(alias_graph_frame_t));

  bool ok = early_names ? visit_early_alias_names(root_def, opt) : true;

  if(ok)
  {
    alias_graph_frame_t f;
    memset(&f, 0, sizeof(f));
    f.def = root_def;
    deferred_visiting_add(ctx, root_def);
    collect_direct_alias_deps(ast_childidx(root_def, 1), &f.deps, &f.dep_count,
      &f.dep_cap);
    collect_direct_alias_deps(ast_childidx(root_def, 3), &f.deps, &f.dep_count,
      &f.dep_cap);
    stack[stack_len++] = f;
  }

  while((stack_len > 0) && ok &&
    (early_names || !deferred_ctx_should_stop(ctx)))
  {
    alias_graph_frame_t* top = &stack[stack_len - 1];

    if(top->dep_idx < top->dep_count)
    {
      ast_t* dep = top->deps[top->dep_idx++];

      if(deferred_done_contains(ctx, dep) ||
        deferred_visiting_contains(ctx, dep))
        continue;

      if(!early_names && program_aliases_checked(dep) &&
        !reify_has_deferred_default(dep))
      {
        deferred_done_add(ctx, dep);
        continue;
      }

      if(early_names)
      {
        ok = visit_early_alias_names(dep, opt);

        if(!ok)
          break;
      }

      if(stack_len == stack_cap)
      {
        size_t new_cap = stack_cap * 2;
        alias_graph_frame_t* grown =
          (alias_graph_frame_t*)ponyint_pool_alloc_size(
            new_cap * sizeof(alias_graph_frame_t));
        memcpy(grown, stack, stack_len * sizeof(alias_graph_frame_t));
        ponyint_pool_free_size(stack_cap * sizeof(alias_graph_frame_t), stack);
        stack = grown;
        stack_cap = new_cap;
      }

      alias_graph_frame_t f;
      memset(&f, 0, sizeof(f));
      f.def = dep;
      deferred_visiting_add(ctx, dep);
      collect_direct_alias_deps(ast_childidx(dep, 1), &f.deps, &f.dep_count,
        &f.dep_cap);
      collect_direct_alias_deps(ast_childidx(dep, 3), &f.deps, &f.dep_count,
        &f.dep_cap);
      stack[stack_len++] = f;
      continue;
    }

    ast_t* def = top->def;

    if(reify_has_deferred_default(def))
    {
      size_t pushed = 0;
      push_clean_ancestor_frames(def, opt, &pushed);
      ast_t* tps = ast_childidx(def, 1);
      ast_t* body = ast_childidx(def, 3);

      if(early_names)
      {
        if(ast_id(tps) == TK_TYPEPARAMS)
          ok = resolve_early_tree(tps, true, any_alias_resolved, nested_failed,
            ctx, opt);

        if(ok && (ast_id(body) == TK_PROVIDES))
          ok = resolve_early_tree(body, true, any_alias_resolved, nested_failed,
            ctx, opt);
      } else {
        ok = resolve_deferred_walk(tps, ctx);

        if(ok && !deferred_ctx_should_stop(ctx))
          ok = resolve_deferred_walk(body, ctx);
      }

      pop_clean_frames(opt, pushed);
    }

    if(top->deps != NULL)
      ponyint_pool_free_size(top->dep_cap * sizeof(ast_t*), top->deps);

    stack_len--;
    deferred_visiting_remove(ctx, def);

    if(!ok)
      break;

    if(early_names || !deferred_ctx_should_stop(ctx))
      deferred_done_add(ctx, def);
  }

  while(stack_len > 0)
  {
    alias_graph_frame_t* top = &stack[--stack_len];

    if(top->deps != NULL)
      ponyint_pool_free_size(top->dep_cap * sizeof(ast_t*), top->deps);

    deferred_visiting_remove(ctx, top->def);
  }

  ponyint_pool_free_size(stack_cap * sizeof(alias_graph_frame_t), stack);
  return ok;
}

static bool resolve_deferred_target(ast_t* target, deferred_ctx_t* ctx)
{
  if((target == NULL) || deferred_ctx_should_stop(ctx))
    return true;

  if(ast_id(target) == TK_TYPE)
  {
    if(program_aliases_checked(target) && !reify_has_deferred_default(target))
      return true;

    return resolve_alias_graph_impl(target, false, NULL, NULL, ctx, ctx->opt);
  }

  if(deferred_done_contains(ctx, target))
    return true;

  size_t pushed = 0;
  push_clean_ancestor_frames(target, ctx->opt, &pushed);
  bool ok = resolve_deferred_walk(target, ctx);
  pop_clean_frames(ctx->opt, pushed);
  return ok;
}

static bool resolve_reachable_tps_impl(ast_t* tree, bool early_names,
  bool in_body_step, bool* any_alias_resolved, bool* nested_failed,
  deferred_ctx_t* ctx, pass_opt_t* opt)
{
  if((tree == NULL) || (!early_names && deferred_ctx_should_stop(ctx)))
    return true;

  if(ast_id(tree) == TK_TYPEPARAMREF)
  {
    ast_t* tp_start = (ast_t*)ast_data(tree);

    for(ast_t* tp = tp_start; tp != NULL; tp = next_wider_typeparam(tp))
    {
      if(deferred_done_contains(ctx, tp) ||
        deferred_visiting_contains(ctx, tp))
        continue;

      ast_t* constraint = ast_childidx(tp, 1);

      if(ast_id(constraint) == TK_NONE)
        continue;

      deferred_visiting_add(ctx, tp);
      size_t pushed = 0;
      push_clean_ancestor_frames(tp, opt, &pushed);
      bool ok = true;

      if(early_names)
      {
        ast_t* c = ast_childidx(tp, 1);
        ok = (ast_visit(&c, pre_pass_names, pass_names, opt,
          PASS_NAME_RESOLUTION) == AST_OK);

        if(ok)
          ok = resolve_early_tree(ast_childidx(tp, 1), in_body_step,
            any_alias_resolved, nested_failed, ctx, opt);
      } else {
        ok = resolve_deferred_walk(ast_childidx(tp, 1), ctx);
      }

      pop_clean_frames(opt, pushed);
      deferred_visiting_remove(ctx, tp);

      if(!ok)
        return false;

      if(early_names || !deferred_ctx_should_stop(ctx))
        deferred_done_add(ctx, tp);

      if(!early_names && deferred_ctx_should_stop(ctx))
        return true;
    }
  }

  for(ast_t* c = ast_child(tree); c != NULL; c = ast_sibling(c))
  {
    if(!resolve_reachable_tps_impl(c, early_names, in_body_step,
      any_alias_resolved, nested_failed, ctx, opt))
      return false;

    if(!early_names && deferred_ctx_should_stop(ctx))
      return true;
  }

  return true;
}

static bool resolve_deferred_walk(ast_t* node, deferred_ctx_t* ctx)
{
  if((node == NULL) || deferred_ctx_should_stop(ctx))
    return true;

  if(ast_checkflag(node, AST_FLAG_PRESERVE))
    return true;

  token_id id = ast_id(node);
  bool defer_in_narrowings =
    (ctx->flags & REIFY_DEFERRED_SKIP_NARROWINGS) != 0;

  if(defer_in_narrowings && (id == TK_IFTYPE))
    return true;

  if(id == TK_TYPE)
    return resolve_deferred_target(node, ctx);

  if(((id == TK_NOMINAL) || (id == TK_TYPEALIASREF)) &&
    (ctx->waiting_set != NULL) && deferred_set_contains(ctx->waiting_set, node))
    return true;

  bool track_guard = (id == TK_TYPEPARAMS) || (id == TK_TYPEPARAM);

  if(track_guard)
  {
    if(deferred_done_contains(ctx, node) ||
      deferred_visiting_contains(ctx, node))
      return true;

    deferred_visiting_add(ctx, node);
  }

  bool pop = frame_push(&ctx->opt->check, node);
  bool ok = true;

  if(id == TK_TYPEALIASREF)
  {
    ast_t* def = (ast_t*)ast_data(node);

    if((def != NULL) && (ast_id(def) == TK_TYPE) &&
      !deferred_done_contains(ctx, def))
    {
      if(!program_aliases_checked(def) || reify_has_deferred_default(def))
        ok = resolve_deferred_target(def, ctx);
      else
        deferred_done_add(ctx, def);
    }
  }

  bool skip_guarded_method = defer_in_narrowings &&
    ((id == TK_FUN) || (id == TK_BE) || (id == TK_NEW)) &&
    (ast_id(ast_childidx(node, 5)) != TK_NONE);

  size_t child_idx = 0;

  for(ast_t* child = ast_child(node);
    ok && !deferred_ctx_should_stop(ctx) && (child != NULL);
    child = ast_sibling(child), child_idx++)
  {
    // A method's own guard does not narrow its typeparams (child_idx == 2;
    // see outside_own_guard in names.c), so resolve them before PASS_FLATTEN.
    if(skip_guarded_method && ((child_idx == 3) || (child_idx == 4) ||
      (child_idx == 5) || (child_idx == 7)))
      continue;

    ok = resolve_deferred_walk(child, ctx);
  }

  if(ok && !deferred_ctx_should_stop(ctx) &&
    ((id == TK_NOMINAL) || (id == TK_TYPEALIASREF)))
  {
    ast_t* def = (ast_t*)ast_data(node);
    ast_t* typeargs = ast_childidx(node, (id == TK_NOMINAL) ? 2 : 1);

    if((def != NULL) && (typeargs != NULL) &&
      ast_checkflag(typeargs, AST_FLAG_DEFAULT_DEFERRED))
    {
      if(has_deferred_child(typeargs) &&
        ((ctx->flags & (REIFY_DEFERRED_ALLOW_WAIT |
          REIFY_DEFERRED_NO_ERRORS)) != 0))
      {
        // A deferred child did not resolve in this pass; leave the outer node
        // deferred so capability and modifier reification does not run on it.
        ctx->waited = true;
      } else if(deferred_visiting_contains(ctx, node)) {
        ctx->waited = true;
      } else {
        deferred_visiting_add(ctx, node);
        ast_t* def_typeparams = ast_childidx(def, 1);

        if(ast_id(def_typeparams) == TK_TYPEPARAMS)
          ok = resolve_deferred_target(def_typeparams, ctx);

        if(ok && !deferred_ctx_should_stop(ctx))
          ok = resolve_reachable_tps_impl(typeargs, false, false, NULL, NULL,
            ctx, ctx->opt);

        if(ok && !deferred_ctx_should_stop(ctx) &&
          (ast_id(def_typeparams) == TK_TYPEPARAMS) &&
          !deferred_set_contains(&ctx->checked_tps, def_typeparams))
        {
          deferred_set_add(&ctx->checked_tps, def_typeparams);
          ok = resolve_reachable_tps_impl(def_typeparams, false, false, NULL,
            NULL, ctx, ctx->opt);
        }

        deferred_visiting_remove(ctx, node);

        if(ok && !deferred_ctx_should_stop(ctx) &&
          ast_checkflag(typeargs, AST_FLAG_DEFAULT_DEFERRED) &&
          (ast_id(def_typeparams) == TK_TYPEPARAMS))
        {
          bool resolved_ok = reify_check_deferred_defaults(def_typeparams,
            typeargs, ctx->nonrec_mode, ctx->flags, ctx, NULL, NULL, NULL,
            ctx->opt);

          if((ctx->flags & REIFY_DEFERRED_NO_ERRORS) == 0)
            ok = resolved_ok;
        }
      }

      if(ok && (ctx->waiting_nodes != NULL) &&
        ast_checkflag(typeargs, AST_FLAG_DEFAULT_DEFERRED) &&
        !deferred_set_contains(ctx->waiting_set, node))
      {
        deferred_set_add(ctx->waiting_set, node);
        ast_stack_push(ctx->waiting_nodes, ctx->waiting_count,
          ctx->waiting_cap, node);
      }
    }
  }

  if(pop)
    frame_pop(&ctx->opt->check);

  if(track_guard)
  {
    deferred_visiting_remove(ctx, node);

    if(ok && !deferred_ctx_should_stop(ctx))
      deferred_done_add(ctx, node);
  }

  return ok;
}

static bool reify_resolve_deferred_defaults_list_impl(ast_t** roots,
  size_t count, reify_deferred_flags_t flags, bool push_ancestors,
  ast_t*** waiting_nodes, size_t* waiting_count, size_t* waiting_cap,
  reify_deferred_stats_t* stats, pass_opt_t* opt)
{
  reify_nonrec_mode_t nonrec_mode =
    ((flags & REIFY_DEFERRED_NONREC_ALIASES) != 0) ?
    REIFY_NONREC_CHECK_ALIASES : REIFY_NONREC_OFF;
  deferred_ctx_t ctx;
  deferred_ctx_init(&ctx, nonrec_mode, flags, opt);
  deferred_node_set_t waiting_set;

  if(waiting_nodes != NULL)
  {
    deferred_node_set_init(&waiting_set, 16);
    ctx.waiting_nodes = waiting_nodes;
    ctx.waiting_count = waiting_count;
    ctx.waiting_cap = waiting_cap;
    ctx.waiting_set = &waiting_set;
  }

  bool ok = true;

  for(size_t i = 0; ok && !deferred_ctx_should_stop(&ctx) && (i < count); i++)
  {
    if(push_ancestors)
    {
      size_t pushed = 0;
      push_clean_ancestor_frames(roots[i], opt, &pushed);
      ok = resolve_deferred_walk(roots[i], &ctx);
      pop_clean_frames(opt, pushed);
    } else {
      ok = resolve_deferred_walk(roots[i], &ctx);
    }
  }

  if(stats != NULL)
  {
    stats->changed = ctx.changed;
    stats->waited = ctx.waited;
    stats->alias_body_changed = ctx.alias_body_changed;
  }

  if(waiting_nodes != NULL)
    deferred_node_set_destroy(&waiting_set);

  deferred_ctx_destroy(&ctx);
  return ok;
}

bool reify_resolve_deferred_defaults_list(ast_t** roots, size_t count,
  reify_deferred_flags_t flags, reify_deferred_stats_t* stats, pass_opt_t* opt)
{
  return reify_resolve_deferred_defaults_list_impl(roots, count, flags, false,
    NULL, NULL, NULL, stats, opt);
}

static bool reify_resolve_deferred_defaults_list_fixpoint_impl(ast_t** roots,
  size_t count, reify_deferred_flags_t flags, bool* changed_out,
  pass_opt_t* opt)
{
  if(changed_out != NULL)
    *changed_out = false;

  bool stop_on_change = (flags & REIFY_DEFERRED_STOP_ON_CHANGE) != 0;
  ast_t** work = NULL;
  size_t work_count = 0;
  size_t work_cap = 0;
  bool use_worklist = false;

  while(true)
  {
    reify_deferred_stats_t stats = {false, false, false};
    ast_t** next_work = NULL;
    size_t next_count = 0;
    size_t next_cap = 0;
    bool collect = !stop_on_change;

    bool ok = reify_resolve_deferred_defaults_list_impl(
      use_worklist ? work : roots,
      use_worklist ? work_count : count,
      flags | REIFY_DEFERRED_ALLOW_WAIT,
      use_worklist,
      collect ? &next_work : NULL,
      collect ? &next_count : NULL,
      collect ? &next_cap : NULL,
      &stats, opt);

    if(stats.changed && (changed_out != NULL))
      *changed_out = true;

    if(!ok)
    {
      if(next_work != NULL)
        ponyint_pool_free_size(next_cap * sizeof(ast_t*), next_work);
      if(work != NULL)
        ponyint_pool_free_size(work_cap * sizeof(ast_t*), work);
      return false;
    }

    if(work != NULL)
      ponyint_pool_free_size(work_cap * sizeof(ast_t*), work);

    work = next_work;
    work_count = next_count;
    work_cap = next_cap;

    if(!stats.waited && !stop_on_change)
    {
      if(work != NULL)
        ponyint_pool_free_size(work_cap * sizeof(ast_t*), work);
      return true;
    }

    if(collect && (work_count > 0))
      use_worklist = true;

    if(stats.changed)
      continue;

    reify_deferred_stats_t final_stats = {false, false, false};
    ok = reify_resolve_deferred_defaults_list_impl(
      use_worklist ? work : roots,
      use_worklist ? work_count : count,
      flags & (reify_deferred_flags_t)~REIFY_DEFERRED_ALLOW_WAIT,
      use_worklist, NULL, NULL, NULL, &final_stats, opt);

    if(final_stats.changed && (changed_out != NULL))
      *changed_out = true;

    if(work != NULL)
      ponyint_pool_free_size(work_cap * sizeof(ast_t*), work);

    return ok;
  }
}

bool reify_resolve_deferred_defaults_fixpoint(ast_t* ast,
  reify_deferred_flags_t flags, pass_opt_t* opt)
{
  return reify_resolve_deferred_defaults_list_fixpoint_impl(&ast, 1, flags,
    NULL, opt);
}

static bool resolve_early_alias_defaults_impl(ast_t* alias_ref,
  bool* can_unfold, bool* had_invalid_out, bool* any_alias_resolved_out,
  deferred_ctx_t* ctx, pass_opt_t* opt);

static bool resolve_early_def_typeparams(ast_t* def_tps, bool in_body_step,
  bool* any_alias_resolved, bool* nested_failed, deferred_ctx_t* ctx,
  pass_opt_t* opt)
{
  if((def_tps == NULL) || (ast_id(def_tps) != TK_TYPEPARAMS) ||
    deferred_done_contains(ctx, def_tps) ||
    deferred_visiting_contains(ctx, def_tps))
    return true;

  deferred_visiting_add(ctx, def_tps);
  size_t pushed = 0;
  push_clean_ancestor_frames(def_tps, opt, &pushed);

  ast_t* visit_tps = def_tps;
  bool ok = (ast_visit(&visit_tps, pre_pass_names, pass_names, opt,
    PASS_NAME_RESOLUTION) == AST_OK);

  if(ok)
    ok = resolve_early_tree(visit_tps, in_body_step, any_alias_resolved,
      nested_failed, ctx, opt);

  pop_clean_frames(opt, pushed);
  deferred_visiting_remove(ctx, def_tps);

  if(ok)
    deferred_done_add(ctx, def_tps);

  return ok;
}

static bool visit_early_alias_names(ast_t* alias_def, pass_opt_t* opt)
{
  size_t pushed = 0;
  push_clean_ancestor_frames(alias_def, opt, &pushed);

  ast_t* tps = ast_childidx(alias_def, 1);
  ast_t* provides = ast_childidx(alias_def, 3);
  bool ok = true;

  if(ast_id(tps) == TK_TYPEPARAMS)
  {
    if(ast_visit(&tps, pre_pass_names, pass_names, opt,
      PASS_NAME_RESOLUTION) != AST_OK)
      ok = false;
  }

  if(ok && (ast_id(provides) == TK_PROVIDES))
  {
    if(ast_visit(&provides, pre_pass_names, pass_names, opt,
      PASS_NAME_RESOLUTION) != AST_OK)
      ok = false;
  }

  pop_clean_frames(opt, pushed);
  return ok;
}

static bool resolve_early_tree(ast_t* tree, bool in_body_step,
  bool* any_alias_resolved, bool* nested_failed, deferred_ctx_t* ctx,
  pass_opt_t* opt)
{
  if(tree == NULL)
    return true;

  token_id id = ast_id(tree);

  for(ast_t* c = ast_child(tree); c != NULL; c = ast_sibling(c))
  {
    if(!resolve_early_tree(c, in_body_step, any_alias_resolved, nested_failed,
      ctx, opt))
      return false;
  }

  if(id == TK_TYPEPARAMREF)
  {
    return resolve_reachable_tps_impl(tree, true, in_body_step,
      any_alias_resolved, nested_failed, ctx, opt);
  }

  if(id == TK_TYPEALIASREF)
  {
    ast_t* def = (ast_t*)ast_data(tree);

    if(ast_checkflag(ast_childidx(tree, 1), AST_FLAG_DEFAULT_DEFERRED))
    {
      bool child_can_unfold = false;
      bool child_invalid = false;

      if(!resolve_early_alias_defaults_impl(tree, &child_can_unfold,
        &child_invalid, any_alias_resolved, ctx, opt))
        return false;

      if(child_invalid || (!in_body_step && !child_can_unfold))
        *nested_failed = true;
    }

    if((def != NULL) && (ast_id(def) == TK_TYPE))
    {
      if(!resolve_alias_graph_impl(def, true, any_alias_resolved, nested_failed,
        ctx, opt))
        return false;
    }
  } else if(id == TK_NOMINAL) {
    ast_t* def = (ast_t*)ast_data(tree);
    ast_t* typeargs = ast_childidx(tree, 2);

    if((def != NULL) && ast_checkflag(typeargs, AST_FLAG_DEFAULT_DEFERRED))
    {
      ast_t* def_tps = ast_childidx(def, 1);

      if(ast_id(def_tps) == TK_TYPEPARAMS)
      {
        if(!resolve_early_def_typeparams(def_tps, in_body_step,
          any_alias_resolved, nested_failed, ctx, opt))
          return false;

        if(!has_deferred_child(typeargs) &&
          !reify_has_deferred_default(def_tps) &&
          (find_illegal_alias(opt, typeargs) == NULL) &&
          (find_illegal_alias(opt, def_tps) == NULL))
        {
          bool resolved_here = false;
          bool had_invalid = false;

          if(!reify_check_deferred_defaults(def_tps, typeargs,
            REIFY_NONREC_EARLY,
            REIFY_DEFERRED_ALLOW_WAIT | (ctx->flags & REIFY_DEFERRED_NO_ERRORS),
            ctx, &resolved_here, NULL, &had_invalid, opt))
          {
            if((ctx->flags & REIFY_DEFERRED_NO_ERRORS) == 0)
              return false;
          }

          if(resolved_here &&
            (enclosing_alias_or_lambda_def(typeargs) != NULL))
            *any_alias_resolved = true;

          if(had_invalid ||
            (!in_body_step &&
              ast_checkflag(typeargs, AST_FLAG_DEFAULT_DEFERRED)))
            *nested_failed = true;
        } else if(!in_body_step) {
          *nested_failed = true;
        }
      }
    }
  }

  return true;
}

static bool resolve_early_alias_defaults_impl(ast_t* alias_ref,
  bool* can_unfold, bool* had_invalid_out, bool* any_alias_resolved_out,
  deferred_ctx_t* ctx, pass_opt_t* opt)
{
  *can_unfold = false;

  if(had_invalid_out != NULL)
    *had_invalid_out = false;

  if(deferred_visiting_contains(ctx, alias_ref))
    return true;

  ast_t* typeargs = ast_childidx(alias_ref, 1);

  if(!ast_checkflag(typeargs, AST_FLAG_DEFAULT_DEFERRED))
  {
    *can_unfold = true;
    return true;
  }

  ast_t* def = (ast_t*)ast_data(alias_ref);

  if((def == NULL) || (ast_id(def) != TK_TYPE))
    return true;

  ast_t* def_tps = ast_childidx(def, 1);

  if(ast_id(def_tps) != TK_TYPEPARAMS)
    return true;

  deferred_visiting_add(ctx, alias_ref);
  bool any_alias_resolved = false;
  bool nested_failed = false;

  bool ok = resolve_early_tree(typeargs, false, &any_alias_resolved,
    &nested_failed, ctx, opt);

  if(ok)
    ok = resolve_early_def_typeparams(def_tps, false, &any_alias_resolved,
      &nested_failed, ctx, opt);

  if(!ok)
  {
    deferred_visiting_remove(ctx, alias_ref);
    return false;
  }

  if(any_alias_resolved && (any_alias_resolved_out != NULL))
    *any_alias_resolved_out = true;

  if(nested_failed || has_deferred_child(typeargs) ||
    reify_has_deferred_default(def_tps))
  {
    deferred_visiting_remove(ctx, alias_ref);
    return true;
  }

  if((find_illegal_alias(opt, alias_ref) != NULL) ||
    (find_illegal_alias(opt, def_tps) != NULL))
  {
    deferred_visiting_remove(ctx, alias_ref);
    return true;
  }

  bool resolved_here = false;
  bool had_invalid = false;
  ok = reify_check_deferred_defaults(def_tps, typeargs, REIFY_NONREC_EARLY,
    REIFY_DEFERRED_ALLOW_WAIT | (ctx->flags & REIFY_DEFERRED_NO_ERRORS), ctx,
    &resolved_here, NULL, &had_invalid, opt);

  if(!ok && ((ctx->flags & REIFY_DEFERRED_NO_ERRORS) != 0))
    ok = true;

  if(resolved_here && (enclosing_alias_or_lambda_def(typeargs) != NULL) &&
    (any_alias_resolved_out != NULL))
    *any_alias_resolved_out = true;

  deferred_visiting_remove(ctx, alias_ref);

  if(had_invalid_out != NULL)
    *had_invalid_out = had_invalid;

  if(!ok)
    return false;

  if(had_invalid || ast_checkflag(typeargs, AST_FLAG_DEFAULT_DEFERRED))
    return true;

  *can_unfold = true;
  return true;
}

static ast_t* early_alias_anchor(ast_t* alias_ref)
{
  ast_t* def = (ast_t*)ast_data(alias_ref);
  return (def != NULL) ? def : alias_ref;
}

bool reify_resolve_early_alias_defaults(ast_t* alias_ref, bool* can_unfold,
  pass_opt_t* opt)
{
  ast_t* anchor = early_alias_anchor(alias_ref);

  if(program_aliases_checked(anchor))
  {
    ast_t* typeargs = ast_childidx(alias_ref, 1);

    if(!reify_has_deferred_default(alias_ref))
    {
      *can_unfold = true;
      return true;
    }

    bool ok = reify_resolve_deferred_defaults_fixpoint(alias_ref,
      REIFY_DEFERRED_NONE, opt);
    *can_unfold = ok && !ast_checkflag(typeargs, AST_FLAG_DEFAULT_DEFERRED);
    return ok;
  }

  deferred_ctx_t ctx;
  deferred_ctx_init(&ctx, REIFY_NONREC_EARLY, REIFY_DEFERRED_ALLOW_WAIT, opt);
  bool any_alias_resolved = false;
  bool ok = resolve_early_alias_defaults_impl(alias_ref, can_unfold, NULL,
    &any_alias_resolved, &ctx, opt);
  deferred_ctx_destroy(&ctx);

  if(any_alias_resolved)
    program_reset_alias_recursion_caches(anchor);

  return ok;
}

static ast_t* unwrap_recorded_steps_arrow(ast_t* type)
{
  while((type != NULL) && (ast_id(type) == TK_ARROW) &&
    (viewpoint_recorded_type(type) != NULL))
    type = viewpoint_recorded_type(type);

  return type;
}

typedef struct early_head_done_entry_t
{
  ast_t* def;
  ast_t* param;
} early_head_done_entry_t;

static size_t early_head_done_hash(early_head_done_entry_t* e)
{
  return ponyint_hash_ptr(e->def);
}

static bool early_head_done_cmp(early_head_done_entry_t* a,
  early_head_done_entry_t* b)
{
  return a->def == b->def;
}

static void early_head_done_free(early_head_done_entry_t* e)
{
  POOL_FREE(early_head_done_entry_t, e);
}

DECLARE_HASHMAP(early_head_done_map, early_head_done_map_t,
  early_head_done_entry_t);
DEFINE_HASHMAP(early_head_done_map, early_head_done_map_t,
  early_head_done_entry_t, early_head_done_hash, early_head_done_cmp,
  early_head_done_free);

typedef struct early_head_frame_t
{
  ast_t* ref;
  ast_t* enclosing_def;
  ast_t* def;
  bool entered;
} early_head_frame_t;

bool reify_resolve_early_alias_chain(ast_t* alias_ref, bool* can_unfold,
  bool* changed, pass_opt_t* opt)
{
  *can_unfold = true;

  if(changed != NULL)
    *changed = false;

  ast_t* anchor = early_alias_anchor(alias_ref);

  if(!program_has_deferred_defaults(anchor))
    return true;

  if(program_aliases_checked(anchor))
  {
    ast_t* typeargs = ast_childidx(alias_ref, 1);

    if(!reify_has_deferred_default(alias_ref))
      return true;

    bool local_changed = false;

    if(ast_checkflag(typeargs, AST_FLAG_DEFAULT_DEFERRED))
    {
      if(!reify_resolve_deferred_defaults_list_fixpoint_impl(&alias_ref, 1,
        REIFY_DEFERRED_NONE, &local_changed, opt))
      {
        *can_unfold = false;
        return false;
      }
    } else if(reify_has_deferred_default(typeargs)) {
      reify_resolve_deferred_defaults_list_fixpoint_impl(&typeargs, 1,
        REIFY_DEFERRED_NO_ERRORS, &local_changed, opt);
    }

    if(changed != NULL)
      *changed = local_changed;

    *can_unfold = !ast_checkflag(typeargs, AST_FLAG_DEFAULT_DEFERRED);
    return true;
  }

  deferred_ctx_t early_ctx;
  deferred_ctx_init(&early_ctx, REIFY_NONREC_EARLY, REIFY_DEFERRED_ALLOW_WAIT,
    opt);

  deferred_node_set_t visiting;
  deferred_node_set_init(&visiting, 16);

  early_head_done_map_t done_heads;
  early_head_done_map_init(&done_heads, 16);

  size_t stack_cap = 16;
  size_t stack_len = 0;
  early_head_frame_t* stack = (early_head_frame_t*)ponyint_pool_alloc_size(
    stack_cap * sizeof(early_head_frame_t));

  stack[stack_len++] = (early_head_frame_t){alias_ref, NULL, NULL, false};

  bool ok = true;
  bool local_changed = false;
  bool any_alias_resolved = false;
  ast_t* inner_param = NULL;

  while((stack_len > 0) && ok && *can_unfold)
  {
    early_head_frame_t* top = &stack[stack_len - 1];

    if(!top->entered)
    {
      ast_t* typeargs = ast_childidx(top->ref, 1);

      if(ast_checkflag(typeargs, AST_FLAG_DEFAULT_DEFERRED))
      {
        bool ref_can_unfold = false;

        if(!resolve_early_alias_defaults_impl(top->ref, &ref_can_unfold, NULL,
          &any_alias_resolved, &early_ctx, opt))
        {
          *can_unfold = false;
          ok = false;
          break;
        }

        if(!ast_checkflag(typeargs, AST_FLAG_DEFAULT_DEFERRED))
        {
          local_changed = true;

          if(enclosing_alias_or_lambda_def(typeargs) != NULL)
            any_alias_resolved = true;
        }

        if(!ref_can_unfold)
        {
          *can_unfold = false;
          break;
        }
      } else if(reify_has_deferred_default(typeargs)) {
        // Resolve nested deferred defaults in typeargs without reporting
        // errors: a nested node may depend on an iftype narrowing not yet
        // established.
        bool nested_failed = false;
        bool prev_changed = early_ctx.changed;
        early_ctx.changed = false;
        reify_deferred_flags_t saved_flags = early_ctx.flags;
        early_ctx.flags |= REIFY_DEFERRED_NO_ERRORS;
        bool tree_ok = resolve_early_tree(typeargs, true, &any_alias_resolved,
          &nested_failed, &early_ctx, opt);
        early_ctx.flags = saved_flags;
        bool step_changed = early_ctx.changed;
        early_ctx.changed = prev_changed || step_changed;

        if(!tree_ok)
        {
          *can_unfold = false;
          ok = false;
          break;
        }

        if(step_changed || !reify_has_deferred_default(typeargs))
        {
          local_changed = true;

          if(enclosing_alias_or_lambda_def(typeargs) != NULL)
            any_alias_resolved = true;
        }
      }

      ast_t* def = (ast_t*)ast_data(top->ref);

      if((def == NULL) || (ast_id(def) != TK_TYPE))
      {
        inner_param = NULL;
        stack_len--;
        continue;
      }

      early_head_done_entry_t dkey = {def, NULL};
      size_t didx = HASHMAP_UNKNOWN;
      early_head_done_entry_t* done_e = early_head_done_map_get(&done_heads,
        &dkey, &didx);

      if(done_e != NULL)
      {
        inner_param = done_e->param;
        top->def = def;
        top->entered = true;
        continue;
      }

      if(ast_visit_scope(&def, pre_pass_names, pass_names, opt,
        PASS_NAME_RESOLUTION) != AST_OK)
      {
        *can_unfold = false;
        ok = false;
        break;
      }

      size_t vidx = HASHMAP_UNKNOWN;

      if(deferred_node_set_get(&visiting, def, &vidx) != NULL)
      {
        inner_param = NULL;
        stack_len--;
        continue;
      }

      deferred_node_set_putindex(&visiting, def, vidx);
      top->def = def;
      top->entered = true;

      ast_t* body = unwrap_recorded_steps_arrow(typealias_body(def));

      if(body != NULL)
      {
        if(ast_id(body) == TK_TYPEALIASREF)
        {
          if(stack_len == stack_cap)
          {
            size_t new_cap = stack_cap * 2;
            early_head_frame_t* grown =
              (early_head_frame_t*)ponyint_pool_alloc_size(
                new_cap * sizeof(early_head_frame_t));
            memcpy(grown, stack, stack_len * sizeof(early_head_frame_t));
            ponyint_pool_free_size(stack_cap * sizeof(early_head_frame_t),
              stack);
            stack = grown;
            stack_cap = new_cap;
          }

          stack[stack_len++] = (early_head_frame_t){body, def, NULL, false};
          continue;
        }

        if(ast_id(body) == TK_TYPEPARAMREF)
        {
          inner_param = body;
        } else {
          if(reify_has_deferred_default(body))
          {
            bool nested_failed = false;

            if(!resolve_early_tree(body, true, &any_alias_resolved,
              &nested_failed, &early_ctx, opt))
            {
              *can_unfold = false;
              ok = false;
              break;
            }

            if(!reify_has_deferred_default(body))
            {
              local_changed = true;
              any_alias_resolved = true;
            }

            if(nested_failed || reify_has_deferred_default(body))
            {
              *can_unfold = false;
              break;
            }
          }

          inner_param = NULL;
        }
      } else {
        inner_param = NULL;
      }

      continue;
    }

    ast_t* ref = top->ref;
    ast_t* enclosing_def = top->enclosing_def;
    ast_t* def = top->def;

    if(deferred_set_contains(&visiting, def))
    {
      deferred_node_set_remove(&visiting, def);
      early_head_done_entry_t dkey = {def, NULL};
      size_t didx = HASHMAP_UNKNOWN;

      if(early_head_done_map_get(&done_heads, &dkey, &didx) == NULL)
      {
        early_head_done_entry_t* de = POOL_ALLOC(early_head_done_entry_t);
        de->def = def;
        de->param = inner_param;
        early_head_done_map_putindex(&done_heads, de, didx);
      }
    }

    stack_len--;

    if(inner_param == NULL)
      continue;

    ast_t* def_tps = ast_childidx(def, 1);
    ast_t* typeargs = ast_childidx(ref, 1);

    if(ast_id(def_tps) != TK_TYPEPARAMS)
    {
      inner_param = NULL;
      continue;
    }

    size_t idx = typealias_typeparam_index(def_tps, inner_param);

    if(idx >= ast_childcount(typeargs))
    {
      inner_param = NULL;
      continue;
    }

    ast_t* arg = unwrap_recorded_steps_arrow(ast_childidx(typeargs, idx));

    if(arg == NULL)
    {
      inner_param = NULL;
      continue;
    }

    if(ast_id(arg) == TK_TYPEALIASREF)
    {
      inner_param = NULL;
      stack[stack_len++] = (early_head_frame_t){arg, enclosing_def, NULL,
        false};
    } else if((ast_id(arg) == TK_TYPEPARAMREF) && (enclosing_def != NULL)) {
      ast_t* enc_tps = ast_childidx(enclosing_def, 1);
      inner_param = ((ast_id(enc_tps) == TK_TYPEPARAMS) &&
        (typealias_typeparam_index(enc_tps, arg) != SIZE_MAX)) ? arg : NULL;
    } else {
      inner_param = NULL;
    }
  }

  ponyint_pool_free_size(stack_cap * sizeof(early_head_frame_t), stack);
  early_head_done_map_destroy(&done_heads);
  deferred_node_set_destroy(&visiting);
  deferred_ctx_destroy(&early_ctx);

  if(any_alias_resolved)
    program_reset_alias_recursion_caches(anchor);

  if(changed != NULL)
    *changed = local_changed;

  return ok;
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
static ast_t* unfold_member(ast_t* member, bool nonrec_check)
{
  if((ast_id(member) != TK_TYPEALIASREF) || typealias_unfolding(member) ||
    (nonrec_check && viewpoint_waits_for_aliases(member)))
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

static ast_t* compared_type(member_t* m, bool nonrec_check)
{
  if(m->compared == NULL)
  {
    ast_t* unfolded = unfold_member(m->type, nonrec_check);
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
static ast_t* flat_type(member_t* m, bool nested, bool nonrec_check)
{
  if(m->flat == NULL)
  {
    ast_t* compared = compared_type(m, nonrec_check);

    if(nonrec_check && (viewpoint_waits_for_aliases(m->type) ||
      viewpoint_waits_for_aliases(compared)))
    {
      m->flat = compared;
      return m->flat;
    }

    ast_t* flat = (is_alias(m) && !nested) ? typealias_unfold(m->type) :
      typealias_flatten(compared);
    m->flat = (flat != NULL) ? flat : compared;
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
  bool nonrec_check, alias_memo_t** same);

// Whether two elements of tuples, or two members of unions or intersections in
// them, are the same type. `same` has the pairs of aliases that the comparison
// has come to. If one of those pairs differs, the whole comparison ends with
// false, so a pair that repeats doesn't need another look.
static bool same_element(ast_t* a, ast_t* b, bool nonrec_check,
  alias_memo_t** same)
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
  bool ok = same_member(&ma, &mb, true, nonrec_check, same);
  free_compared(&ma);
  free_compared(&mb);
  return ok;
}

static bool same_elements(ast_t* a, ast_t* b, bool nonrec_check,
  alias_memo_t** same)
{
  ast_t* ca = ast_child(a);
  ast_t* cb = ast_child(b);

  while((ca != NULL) && (cb != NULL))
  {
    if(!same_element(ca, cb, nonrec_check, same))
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
  bool nonrec_check, alias_memo_t** same)
{
  ast_t* ca = compared_type(a, nonrec_check);
  ast_t* cb = compared_type(b, nonrec_check);

  if(type_written_same(ca, cb))
    return true;

  if(ast_id(ca) != ast_id(cb))
    return false;

  if(ast_id(ca) == TK_TUPLETYPE)
    return same_elements(ca, cb, nonrec_check, same);

  if((ast_id(ca) != TK_UNIONTYPE) && (ast_id(ca) != TK_ISECTTYPE))
    return false;

  if(nested)
    return same_elements(flat_type(a, true, nonrec_check),
      flat_type(b, true, nonrec_check), nonrec_check, same);

  return (is_alias(a) != is_alias(b)) &&
    typealias_unfolds_flat(is_alias(a) ? a->type : b->type) &&
    type_written_same(flat_type(a, false, nonrec_check),
      flat_type(b, false, nonrec_check));
}

static bool same_members(member_t* a, member_t* b, bool nonrec_check)
{
  // To make a union can take as many calls as the square of the number of its
  // members, and the nodes of the union don't show that.
  subtype_count_finite();
  alias_memo_t* same = NULL;
  bool ok = same_member(a, b, false, nonrec_check, &same);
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
  typealias_precheck_amp_t precheck_amp, bool nonrec_check)
{
  member_t member = {m, NULL, NULL, m_subst};

  for(size_t i = 0; i < *count; i++)
  {
    if((m_subst || kept[i].subst) &&
      same_members(&member, &kept[i], nonrec_check))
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
static bool has_substituted_repeat(ast_t* ast, ast_t** before, size_t count,
  bool nonrec_check)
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
        same_members(&members[n], &members[i], nonrec_check);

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
  typealias_precheck_t** prechecks, bool nonrec_check)
{
  ast_t* ast = *astp;

  if((ast_id(ast) == TK_ISECTTYPE) && reify_no_flatten_isects)
    return;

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

  if(!changes && !has_substituted_repeat(ast, before, count, nonrec_check))
    return;

  if((ast_id(ast) == TK_ISECTTYPE) && (reify_default_simplified_flag != NULL))
    *reify_default_simplified_flag = true;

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
        append_member(flat, c, true, kept, &n, prechecks, precheck_amp,
          nonrec_check);
    } else {
      append_member(flat, m, m_subst, kept, &n, prechecks, precheck_amp,
        nonrec_check);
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

  bool was_default_arg = ast_checkflag(ast, AST_FLAG_DEFAULT_TYPEARG);
  bool was_built = ast_checkflag(ast, AST_FLAG_BUILT_TYPE);
  bool was_synthesized = ast_checkflag(ast, AST_FLAG_SYNTHESIZED);

  ast_replace(astp, flat);

  if(was_default_arg)
    ast_setflag(*astp, AST_FLAG_DEFAULT_TYPEARG);

  if(was_built)
    ast_setflag(*astp, AST_FLAG_BUILT_TYPE);

  if(was_synthesized)
    ast_setflag(*astp, AST_FLAG_SYNTHESIZED);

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
    !ast_checkflag(ast_childidx(ast, 1), AST_FLAG_DEFAULT_DEFERRED) &&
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
  const reify_temp_reduce_t* temp_reduce, reify_nonrec_mode_t nonrec_mode,
  typealias_precheck_t** prechecks, bool in_typeargs, bool canonicalize_unused,
  pass_opt_t* opt);

typedef struct reify_env_t
{
  ast_t* typeparams;
  ast_t* typeargs;
  bool defer_alias_arrows;
  const reify_temp_reduce_t* temp_reduce;
  reify_nonrec_mode_t nonrec_mode;
  bool canonicalize_unused;
  pass_opt_t* opt;
} reify_env_t;

// Substitute into a view context's types with arrows deferred, as into the
// arrow's right side.
static void reify_ctx_type(ast_t** typep, void* env)
{
  reify_env_t* e = (reify_env_t*)env;
  reify_arrow_mode_t mode = (e->nonrec_mode != REIFY_NONREC_OFF) ?
    REIFY_ARROWS_DEFER_ALL : REIFY_ARROWS_DEFER_STRUCTURAL;
  reify_ast_impl(typep, e->typeparams, e->typeargs, mode,
    e->defer_alias_arrows, e->temp_reduce, e->nonrec_mode, NULL, false,
    e->canonicalize_unused, e->opt);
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
  const reify_temp_reduce_t* temp_reduce, reify_nonrec_mode_t nonrec_mode,
  typealias_precheck_t** prechecks, bool in_typeargs, bool canonicalize_unused,
  pass_opt_t* opt)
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
  bool check_dispatch = ast_is_dispatch_this(ast) &&
    (arrow_mode != REIFY_ARROWS_DEFER_ALL) &&
    (((opt != NULL) && (opt->program_pass >= PASS_REACH)) ||
      type_has_open_ref(ast_child(ast), false));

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
    // Defer inner TK_ARROW reductions on the right side. The outermost arrow
    // evaluates them before it adapts them.
    ast_t* left = child;
    ast_t* right = ast_sibling(left);
    ast_t* alias = (ast_id(left) == TK_TYPEALIASREF) ? ast_dup(left) : NULL;
    reify_arrow_mode_t left_mode = (arrow_mode == REIFY_ARROWS_DEFER_ALL) ?
      REIFY_ARROWS_DEFER_ALL : REIFY_ARROWS_REDUCE;
    reify_ast_impl(&left, typeparams, typeargs, left_mode, defer_alias_arrows,
      temp_reduce, nonrec_mode, prechecks, false, canonicalize_unused,
      opt);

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
      temp_reduce, nonrec_mode, prechecks, in_typeargs, canonicalize_unused,
      opt);

    reify_env_t env = {typeparams, typeargs, defer_alias_arrows, temp_reduce,
      nonrec_mode, canonicalize_unused, opt};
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
      (ast_id(ast) == TK_TUPLETYPE) || ast_is_dispatch_this(ast))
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
          ((opt == NULL) || (opt->traits_phase == TRAITS_PHASE_NONE)))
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

    size_t idx = 0;

    while(child != NULL)
    {
      reify_arrow_mode_t arg_mode = child_mode;
      typealias_precheck_t** arg_prechecks = prechecks;

      if((nonrec_mode == REIFY_NONREC_OFF) &&
        (arrow_mode == REIFY_ARROWS_DEFER_ALL) && (alias_def != NULL) &&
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
        temp_reduce, nonrec_mode, arg_prechecks, child_in_typeargs,
        canonicalize_unused, opt);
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
  }

  // The type of a type parameter is the constraint it was declared with, which
  // substitution doesn't change (typeparam_written_constraint).
  ast_t* type = (ast_id(ast) != TK_TYPEPARAM) ? ast_type(ast) : NULL;

  if(type != NULL)
  {
    reify_arrow_mode_t type_mode = (arrow_mode == REIFY_ARROWS_DEFER_ALL) ?
      REIFY_ARROWS_DEFER_ALL : REIFY_ARROWS_REDUCE;
    reify_ast_impl(&type, typeparams, typeargs, type_mode, defer_alias_arrows,
      temp_reduce, nonrec_mode, prechecks, false, canonicalize_unused, opt);
  }

  // A reified copy can have other members than the template, so clear any prior
  // check stamp on template nodes unless reifying for an intersection precheck
  // or reifying a default whose prechecks will be committed.
  if((arrow_mode != REIFY_ARROWS_DEFER_ALL) && !reify_preserve_default_stamps &&
    ((ast_id(ast) == TK_ISECTTYPE) || (ast_id(ast) == TK_TYPEALIASREF)))
    ast_clearflag(ast, AST_FLAG_ISECT_CHECKED);

  switch(ast_id(ast))
  {
    case TK_TYPEPARAMREF:
      reify_typeparamref(opt, astp, typeparams, typeargs, arrow_mode,
        defer_alias_arrows, nonrec_mode, prechecks, in_typeargs);
      break;

    case TK_ARROW:
      if(arrow_mode == REIFY_ARROWS_REDUCE)
      {
        reduce_or_defer_arrow(astp, in_typeargs || viewpoint_in_typeargs(ast),
          defer_alias_arrows, temp_reduce, nonrec_mode, opt);
      }
      break;

    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
      if(check_dispatch)
        viewpoint_reduce_dispatch_this(astp, opt);
      break;

    case TK_REFERENCE:
      reify_reference(astp, typeparams, typeargs);
      break;

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      // With no member a type parameter or a viewpoint, none was replaced.
      if(before != NULL)
        flatten_substituted(astp, before, count, prechecks,
          nonrec_mode == REIFY_NONREC_CHECK_ALIASES);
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
  const reify_temp_reduce_t* temp_reduce, reify_nonrec_mode_t nonrec_mode,
  typealias_precheck_t** prechecks, bool in_typeargs, bool canonicalize_unused,
  pass_opt_t* opt, bool duplicate)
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

  ast_t* r_ast;
  if(duplicate)
    r_ast = ast_dup(ast);
  else
    r_ast = ast;

  reify_ast_impl(&r_ast, typeparams, typeargs, arrow_mode, defer_alias_arrows,
    temp_reduce, nonrec_mode, prechecks, in_typeargs, canonicalize_unused,
    opt);
  return r_ast;
}

ast_t* reify(ast_t* ast, ast_t* typeparams, ast_t* typeargs, pass_opt_t* opt,
  bool duplicate)
{
  return reify_impl(ast, typeparams, typeargs, REIFY_ARROWS_REDUCE, false, NULL,
    REIFY_NONREC_OFF, NULL, false, true, opt, duplicate);
}

ast_t* reify_keep_unused(ast_t* ast, ast_t* typeparams, ast_t* typeargs,
  pass_opt_t* opt, bool duplicate)
{
  return reify_impl(ast, typeparams, typeargs, REIFY_ARROWS_REDUCE, false, NULL,
    REIFY_NONREC_OFF, NULL, false, false, opt, duplicate);
}

ast_t* reify_defer_arrows(ast_t* ast, ast_t* typeparams, ast_t* typeargs,
  pass_opt_t* opt, bool duplicate)
{
  return reify_impl(ast, typeparams, typeargs, REIFY_ARROWS_DEFER_STRUCTURAL,
    false, NULL, REIFY_NONREC_OFF, NULL, false, false, opt, duplicate);
}

ast_t* reify_defer_isect_arrows(ast_t* ast, ast_t* typeparams, ast_t* typeargs,
  pass_opt_t* opt, bool duplicate, typealias_precheck_t** prechecks)
{
  return reify_impl(ast, typeparams, typeargs, REIFY_ARROWS_DEFER_ALL, false,
    NULL, REIFY_NONREC_OFF, prechecks, false, false, opt, duplicate);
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
  program_add_typeparam_copies(root, hash, typeargs);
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

    if(!is_narrowed_copy(typeargs) &&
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

  program_add_typeparam_copies(first, hash, typeargs);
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
  ast_t* thistype, pass_opt_t* opt)
{
  ast_t* apart = keep_thistype_apart(&r_ast, typeparams, typeargs, thistype,
    opt);

  if(thistype != NULL)
    r_ast = viewpoint_replacethis(r_ast, thistype, false, opt);

  if(typeparams != NULL)
    r_ast = reify_impl(r_ast, (apart != NULL) ? apart : typeparams, typeargs,
      REIFY_ARROWS_REDUCE, false, NULL, REIFY_NONREC_OFF, NULL, false, true,
      opt, false);

  ast_free_unattached(apart);
  return r_ast;
}

// Fill in `r_ast`, a copy of a method, with the receiver's type arguments and
// `thistype`. The result declares no type parameter that `typeargs`, `thistype`
// or `other` mentions. Sets `*renamed` if the result declares copies.
static ast_t* reify_receiver(ast_t* r_ast, ast_t* typeparams, ast_t* typeargs,
  ast_t* thistype, ast_t* other, bool* renamed, pass_opt_t* opt)
{
  *renamed = false;
  ast_t* own = ast_childidx(r_ast, 2);

  if(ast_id(own) == TK_NONE)
    return reify_type(r_ast, typeparams, typeargs, thistype, opt);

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
    deferred->type_typeargs, deferred->thistype, opt);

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
    flatten_substituted(astp, before, count, NULL, false);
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

ast_t* deferred_reify_keep_isects(deferred_reification_t* deferred, ast_t* ast,
  pass_opt_t* opt)
{
  ast_t* r_ast = ast_dup(ast);

  // Replace both lists at once. A second reify would also replace the method's
  // type parameters that the type's arguments put in.
  if(deferred->all_typeparams != NULL)
    return reify_type(r_ast, deferred->all_typeparams, deferred->all_typeargs,
      deferred->thistype, opt);

  r_ast = reify_type(r_ast, deferred->type_typeparams,
    deferred->type_typeargs, deferred->thistype, opt);

  if(deferred->method_typeparams != NULL)
    r_ast = reify_impl(r_ast, deferred->method_typeparams,
      deferred->method_typeargs, REIFY_ARROWS_REDUCE, false, NULL,
      REIFY_NONREC_OFF, NULL, false, true, opt, false);

  return r_ast;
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

static join_conflict_t* conflicts_alloc(size_t count)
{
  join_conflict_t* conflicts = (join_conflict_t*)ponyint_pool_alloc_size(
    count * sizeof(join_conflict_t));

  for(size_t i = 0; i < count; i++)
    conflicts[i] = JOIN_OK;

  return conflicts;
}

static void conflicts_free(join_conflict_t* conflicts, size_t count)
{
  if(conflicts != NULL)
    ponyint_pool_free_size(count * sizeof(join_conflict_t), conflicts);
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
  deferred_other_t* end, ast_t* other, const size_t* only,
  join_conflict_t** conflicts,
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

    // Do not unwrap `TK_DISPATCHTHIS*` here: `solve_interface` requires a
    // single-type receiver, which is unsound for a mixed-capability union.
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
  join_conflict_t* conflicts;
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
  join_conflict_t* conflicts;

  // The shorter prefixes of `method` that are known.
  joined_prefix_t* prefixes;
} join_source_t;

// A type to join, for one position of a signature.
typedef struct join_item_t
{
  // NULL once the type of another item stands for this one.
  ast_t* type;

  // The conflict in the source of the type. Such a type doesn't exist.
  join_conflict_t conflict;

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
  bool enough = (i == 0) ? result_is_enough(a, b, kind, opt) :
    ((kind == TK_ISECTTYPE) ? takes_fewer(a, b, opt) : takes_fewer(b, a, opt));

  return enough && !viewpoint_erases_declared_unsat_origin(b, a, opt);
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

// Whether `a` is enough without `b` for position `i`, as is_enough, or if the
// two are equivalent. `kind` isn't TK_ISECTTYPE for a result.
static guard_rel_t covers_3val(ast_t* a, ast_t* b, size_t i, token_id kind,
  pass_opt_t* opt)
{
  ast_t* sub = (kind == TK_UNIONTYPE) ? b : a;
  ast_t* super = (kind == TK_UNIONTYPE) ? a : b;
  ast_t* arg = (i == 0) ? sub : consume_type(sub, TK_NONE, false, NULL, opt);

  if(arg == NULL)
    return GUARD_REL_NO;

  guard_rel_t rel = guard_is_subtype_3val(arg, super, opt);

  if(arg != sub)
    ast_free_unattached(arg);

  return ((rel == GUARD_REL_YES) &&
    viewpoint_erases_declared_unsat_origin(b, a, opt)) ? GUARD_REL_NO : rel;
}

// Adds what the union for `type` has as members to `members`. `owned` gets the
// unfolded aliases.
static void add_union_members(ast_t* type, astlist_t** members,
  astlist_t** owned)
{
  if((ast_id(type) == TK_TYPEALIASREF) &&
    !typealias_is_recursive((ast_t*)ast_data(type)))
  {
    ast_t* unfolded = typealias_unfold_keep_recursive(type);
    *owned = astlist_push(*owned, unfolded);

    if((unfolded != NULL) && (ast_id(unfolded) == TK_UNIONTYPE))
      type = unfolded;
  }

  if(ast_id(type) != TK_UNIONTYPE)
  {
    *members = astlist_append(*members, type);
    return;
  }

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
    add_union_members(c, members, owned);
}

// Whether ponyc can't compare `a` and `b`, or a member of each of them if
// they're joined to a union.
static bool cant_compare(ast_t* a, ast_t* b, size_t i, token_id kind,
  pass_opt_t* opt)
{
  astlist_t* a_members = NULL;
  astlist_t* b_members = NULL;
  astlist_t* owned = NULL;

  if(kind == TK_UNIONTYPE)
  {
    add_union_members(a, &a_members, &owned);
    add_union_members(b, &b_members, &owned);
  } else {
    a_members = astlist_push(NULL, a);
    b_members = astlist_push(NULL, b);
  }

  bool result = false;

  for(astlist_t* m = a_members; !result && (m != NULL); m = astlist_next(m))
  {
    for(astlist_t* o = b_members; !result && (o != NULL); o = astlist_next(o))
    {
      ast_t* type = astlist_data(m);
      ast_t* other = astlist_data(o);
      result = (covers_3val(type, other, i, kind, opt) ==
        GUARD_REL_INDETERMINATE) || (covers_3val(other, type, i, kind, opt) ==
        GUARD_REL_INDETERMINATE);
    }
  }

  for(astlist_t* o = owned; o != NULL; o = astlist_next(o))
    ast_free_unattached(astlist_data(o));

  astlist_free(owned);
  astlist_free(a_members);
  astlist_free(b_members);
  return result;
}

// Sets `into[b]` to the index of a type that covers `types[b]` (covers_3val),
// also if only a third one shows that, and to `b` if none does. Of several that
// are equivalent, the one that directly covers the most others stays, whatever
// the order.
static void find_covers(ast_t** types, size_t* into, size_t count, size_t i,
  token_id kind, pass_opt_t* opt)
{
  size_t covers_size = count * count * sizeof(bool);
  size_t direct_size = count * sizeof(size_t);
  bool* covers = (bool*)ponyint_pool_alloc_size(covers_size);
  size_t* direct = (size_t*)ponyint_pool_alloc_size(direct_size);

  for(size_t a = 0; a < count; a++)
  {
    into[a] = a;
    direct[a] = 0;

    for(size_t b = 0; b < count; b++)
    {
      covers[(a * count) + b] = (a == b) ||
        (covers_3val(types[a], types[b], i, kind, opt) == GUARD_REL_YES);
      direct[a] += covers[(a * count) + b] ? 1 : 0;
    }
  }

  for(size_t c = 0; c < count; c++)
  {
    for(size_t ab = 0; ab < (count * count); ab++)
      covers[ab] = covers[ab] || (covers[((ab / count) * count) + c] &&
        covers[(c * count) + (ab % count)]);
  }

  // The best one that covers a type isn't covered by a better one.
  for(size_t b = 0; b < count; b++)
  {
    for(size_t a = 0; a < count; a++)
    {
      size_t best = into[b];

      if((a == best) || !covers[(a * count) + best])
        continue;

      if(covers[(best * count) + a])
      {
        int order = strcmp(ast_print_type(types[a], opt->strtab),
          ast_print_type(types[best], opt->strtab));

        if((direct[a] < direct[best]) || ((direct[a] == direct[best]) &&
          ((order > 0) || ((order == 0) && (a > best)))))
          continue;
      }

      into[b] = a;
    }
  }

  ponyint_pool_free_size(covers_size, covers);
  ponyint_pool_free_size(direct_size, direct);
}

// Joins the `left` items, which have the types of the methods, to a union of
// the members that no other one covers (see find_covers). Returns how many
// items are left: all of them if there's no such union.
static size_t join_covering_members(join_item_t* items, size_t* order,
  size_t count, size_t left, size_t i, pass_opt_t* opt)
{
  astlist_t* members = NULL;
  astlist_t* owned = NULL;

  for(size_t a = 0; a < left; a++)
    add_union_members(items[order[a]].type, &members, &owned);

  size_t total = astlist_length(members);
  ast_t** types = (ast_t**)ponyint_pool_alloc_size(total * sizeof(ast_t*));
  size_t* into = (size_t*)ponyint_pool_alloc_size(total * sizeof(size_t));
  size_t n = 0;

  for(astlist_t* m = members; m != NULL; m = astlist_next(m))
    types[n++] = astlist_data(m);

  find_covers(types, into, total, i, TK_UNIONTYPE, opt);
  ast_t* all = NULL;
  bool joins = true;

  for(size_t a = 0; joins && (a < total); a++)
  {
    if(into[a] != a)
      continue;

    ast_t* joined = (all == NULL) ? ast_dup(types[a]) :
      type_join_gather(opt, all, types[a]);
    ast_free_unattached(all);
    all = joined;
    joins = all != NULL;
  }

  ponyint_pool_free_size(total * sizeof(ast_t*), types);
  ponyint_pool_free_size(total * sizeof(size_t), into);

  for(astlist_t* o = owned; o != NULL; o = astlist_next(o))
    ast_free_unattached(astlist_data(o));

  astlist_free(owned);
  astlist_free(members);

  if(!joins)
    return left;

  for(size_t a = 0; a < left; a++)
  {
    ast_free_unattached(items[order[a]].type);

    if(a > 0)
      merge_items(items, count, order[0], order[a]);
  }

  items[order[0]].type = all;
  return 1;
}

// Drops the ones of the `left` items, which have the types of the methods for a
// parameter, that another one covers (see find_covers). Returns how many stay.
static size_t drop_covered_items(join_item_t* items, size_t* order,
  size_t count, size_t left, size_t i, pass_opt_t* opt)
{
  ast_t** types = (ast_t**)ponyint_pool_alloc_size(left * sizeof(ast_t*));
  size_t* into = (size_t*)ponyint_pool_alloc_size(left * sizeof(size_t));
  size_t stay = left;

  for(size_t a = 0; a < left; a++)
    types[a] = items[order[a]].type;

  find_covers(types, into, left, i, TK_ISECTTYPE, opt);

  for(size_t a = 0; a < left; a++)
  {
    if(into[a] == a)
      continue;

    ast_free_unattached(types[a]);
    merge_items(items, count, order[into[a]], order[a]);
    stay--;
  }

  ponyint_pool_free_size(left * sizeof(ast_t*), types);
  ponyint_pool_free_size(left * sizeof(size_t), into);
  return stay;
}

// Joins item `b` into item `a` if some type stands for both. With `settled`,
// the items have no intersection, so that's only if one of them isn't needed.
// If `stopped` isn't NULL, this sets it and joins nothing if ponyc can't
// compare the two.
static bool join_items(join_source_t* sources, join_item_t* items, size_t count,
  size_t a, size_t b, size_t i, token_id kind, bool settled, ast_t* signature,
  bool* stopped, pass_opt_t* opt)
{
  ast_t* type = items[a].type;
  ast_t* other = items[b].type;
  ast_t* joined;

  if(type_same_tree(type, other))
  {
    joined = type;
  } else {
    // join_types_at joins the equivalent tuples in a union of all items.
    if(settled)
      joined = NULL;
    else if(kind == TK_UNIONTYPE)
      joined = type_join_gather(opt, type, other);
    else
      joined = type_join(opt, kind, i != 0, type, other);

    if((joined == NULL) && !settled && (stopped != NULL) &&
      cant_compare(type, other, i, kind, opt))
    {
      *stopped = true;
      return false;
    }

    if(joined == NULL)
    {
      bool branches = (i == 0) && (kind == TK_ISECTTYPE);

      if(is_enough(type, other, i, kind, opt) || (branches &&
        branches_cover(sources, items, count, a, b, signature, opt) &&
        !viewpoint_erases_declared_unsat_origin(other, type, opt)))
        joined = type;
      else if(is_enough(other, type, i, kind, opt) || (branches &&
        branches_cover(sources, items, count, b, a, signature, opt) &&
        !viewpoint_erases_declared_unsat_origin(type, other, opt)))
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
  return (covers &&
      !viewpoint_erases_declared_unsat_origin(other, type, opt)) ||
    ((kind == TK_ISECTTYPE) && is_enough(type, other, i, kind, opt));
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

  join_conflict_t* conflicts;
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

  if(!*absent && (conflicts[i] == JOIN_OK))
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

static join_conflict_t worst_conflict(join_conflict_t a, join_conflict_t b)
{
  return (a > b) ? a : b;
}

// Whether another type can make up for a conflict. It can't if ponyc can't tell
// whether types join, or if they have too many combinations: then nothing says
// what the other type has to stand for.
static bool can_solve(join_conflict_t conflict)
{
  return conflict < JOIN_UNDECIDED;
}

// The conflict in `found` that no other type can make up for, or JOIN_OK if
// there is none.
static join_conflict_t conflict_of_isect(isect_t found)
{
  switch(found)
  {
    case ISECT_UNDECIDED: return JOIN_UNDECIDED;
    case ISECT_TOO_MANY: return JOIN_TOO_MANY;
    default: return JOIN_OK;
  }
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
    items[j].conflict = JOIN_OK;
    items[j].into = j;

    // A method can have fewer parameters than the joined one.
    if(i >= type_count(sources[j].signature))
      continue;

    ast_t* type = type_at(sources[j].signature, i);

    if(sources[j].conflicts != NULL)
      items[j].conflict = sources[j].conflicts[i];

    if(!is_value_type(type))
      continue;

    if(items[j].conflict == JOIN_OK)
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
// if those have an intersection. If not, returns why.
static isect_t intersect_items(join_item_t* items, size_t* order, size_t count,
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

  ast_t* all;
  isect_t found = type_intersect_all(opt, ISECT_OF_RESULTS, types, n, &all);
  ponyint_pool_free_size(size, types);

  if(all == NULL)
    return found;

  for(size_t a = first; a < total; a++)
  {
    if(items[order[a]].type == NULL)
      continue;

    ast_free_unattached(items[order[a]].type);

    if(a != first)
      merge_items(items, count, order[first], order[a]);
  }

  items[order[first]].type = all;
  return found;
}

// Joins the `left` ones of `order` that still have a type, two at a time, for
// join_types_at. Returns how many are left. If `stopped` isn't NULL, this stops
// and sets it at two types that ponyc can't compare.
static size_t join_pairs(join_source_t* sources, join_item_t* items,
  size_t* order, size_t count, size_t total, size_t left, size_t i,
  token_id kind, ast_t* signature, bool* stopped, join_conflict_t* conflict,
  pass_opt_t* opt)
{
  bool again = true;

  while(again && (left > 1))
  {
    again = false;
    bool settled = (i == 0) && (kind == TK_ISECTTYPE);

    if(settled)
    {
      isect_t found = intersect_items(items, order, count, total, left, opt);
      *conflict = conflict_of_isect(found);

      if(found == ISECT_TYPE)
        return 1;
    }

    // With `settled`, stop after each pair, because the ones that are left can
    // have an intersection then.
    for(size_t a = 0; !(settled && again) && (a < total); a++)
    {
      for(size_t b = a + 1; !(settled && again) && (b < total); b++)
      {
        if((items[order[a]].type != NULL) && (items[order[b]].type != NULL) &&
          join_items(sources, items, count, order[a], order[b], i, kind,
            settled, signature, stopped, opt))
        {
          left--;
          again = true;
        }

        if((stopped != NULL) && *stopped)
          return left;
      }
    }
  }

  return left;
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
// of the types that are left join. The equivalent tuples in a union are joined
// after that, all together.
static join_conflict_t join_types_at(ast_t* signature, join_source_t* sources,
  size_t count, size_t i, token_id members_of, bool* changed, pass_opt_t* opt)
{
  token_id kind = join_kind(members_of, i);
  size_t size = count * sizeof(join_item_t);
  join_item_t* items = (join_item_t*)ponyint_pool_alloc_size(size);
  size_t* order = (size_t*)ponyint_pool_alloc_size(count * sizeof(size_t));
  size_t total = make_items(sources, items, order, count, i);
  size_t left = total;

  bool differ = (members_of == TK_UNIONTYPE) && (total > 1);

  // The methods of one source can take different types too, whether or not a
  // type joins those.
  for(size_t j = 0; (i != 0) && !differ && (j < count); j++)
    differ = (i < type_count(sources[j].signature)) &&
      (ast_checkflag(ast_childidx(ast_childidx(sources[j].signature, 3), i - 1),
      AST_FLAG_TYPES_DIFFER) != 0);

  if((i != 0) && differ)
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

  // If ponyc can't compare two of the types, the order of the joins would make
  // a difference. Then the second pass looks at all of the types at once. If
  // that gives no type either, the last one joins what it can.
  join_conflict_t conflict = JOIN_OK;
  bool undecided = false;
  bool again = true;

  for(int pass = 0; again && (pass < 3); pass++)
  {
    if(pass > 0)
    {
      for(size_t a = 0; a < count; a++)
        ast_free_unattached(items[a].type);

      left = total = make_items(sources, items, order, count, i);
      undecided = false;
    }

    if(pass == 1)
      left = (kind == TK_UNIONTYPE) ?
        join_covering_members(items, order, count, left, i, opt) :
        drop_covered_items(items, order, count, left, i, opt);

    bool stopped = false;
    left = join_pairs(sources, items, order, count, total, left, i, kind,
      signature, (pass == 0) ? &stopped : NULL, &conflict, opt);

    for(size_t a = 0; (left == 1) && (kind == TK_UNIONTYPE) && (a < count); a++)
      items[a].type = type_join_complete(opt, items[a].type, &undecided);

    again = stopped || undecided || ((pass == 1) && (left > 1));
  }

  ponyint_pool_free_size(count * sizeof(size_t), order);

  if(undecided)
    conflict = JOIN_UNDECIDED;
  else if(left <= 1)
    conflict = JOIN_OK;
  else
    conflict = worst_conflict(conflict, (members_of == TK_UNIONTYPE) ?
      JOIN_CONFLICT_SOME : JOIN_CONFLICT_EACH);

  for(size_t j = 0; j < count; j++)
  {
    if((items[j].type == NULL) || (items[j].conflict == JOIN_OK))
      continue;

    // An intersection takes what any member takes, so the other ones are enough
    // for a parameter.
    bool solvable = can_solve(items[j].conflict);
    bool solved = solvable && (members_of == TK_ISECTTYPE) && (i != 0) &&
      (left > 0);

    for(size_t a = 0; solvable && !solved && (a < count); a++)
    {
      solved = (items[a].type != NULL) && (items[a].conflict == JOIN_OK) &&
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
static bool join_types(ast_t* signature, join_conflict_t* conflicts,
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
    conflicts[i] = JOIN_OK;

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

  join_conflict_t* conflicts;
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
  deferred_other_t* end, ast_t* other, const size_t* only,
  join_conflict_t** conflicts,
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
    join_conflict_t* run_conflicts = conflicts_alloc(types);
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
  join_conflict_t* conflicts = conflicts_alloc(count);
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
    *conflict = *conflict || (conflicts[i] != JOIN_OK);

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
// own. Below a viewpoint, each capability is such a part.
static bool has_no_parts(ast_t* type)
{
  return (ast_id(type) == TK_NOMINAL) || (ast_id(type) == TK_TYPEPARAMREF);
}

// Whether an argument that takes its type from a parameter of type `type` can
// always be one for a parameter of type `other` too.
static bool param_covers(ast_t* type, ast_t* other, pass_opt_t* opt)
{
  if(type_same_tree(type, other))
    return true;

  ast_t* types[] = {type, other};
  ast_t* both;
  type_intersect_all(opt, ISECT_OF_PARAMS, types, 2, &both);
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

join_conflict_t deferred_reify_result_conflict(
  deferred_reification_t* deferred, pass_opt_t* opt)
{
  join_others(deferred, opt);
  return (deferred->conflicts != NULL) ? deferred->conflicts[0] : JOIN_OK;
}

join_conflict_t deferred_reify_param_conflict(deferred_reification_t* deferred,
  size_t index, pass_opt_t* opt)
{
  join_others(deferred, opt);
  return (deferred->conflicts != NULL) ? deferred->conflicts[index + 1] :
    JOIN_OK;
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

// Whether `method` with its others before `end` has methods of several members
// of a union. Those can take different types for a parameter.
static bool has_methods_of_union(deferred_reification_t* method,
  deferred_other_t* end)
{
  for(deferred_other_t* o = method->others; o != end; o = o->next)
  {
    if((o->members_of == TK_UNIONTYPE) || has_methods_of_union(o->method, NULL))
      return true;
  }

  return false;
}

// The union of `types`, which the caller frees. NULL if they don't join, if
// ponyc can't tell, or if `count` is 0.
static ast_t* union_of_types(ast_t** types, size_t count, pass_opt_t* opt)
{
  ast_t* all = (count > 0) ? ast_dup(types[0]) : NULL;

  for(size_t a = 1; (all != NULL) && (a < count); a++)
  {
    ast_t* both = type_join_gather(opt, all, types[a]);
    ast_free_unattached(all);
    all = both;
  }

  bool undecided = false;
  all = type_join_complete(opt, all, &undecided);

  if(!undecided)
    return all;

  ast_free_unattached(all);
  return NULL;
}

// The type that a value needs for the parameter at `i` of `method` with its
// others before `end`, as `use` needs it. NULL if there is none. `*absent` is
// as for part_type. Sets `*conflict` if ponyc can't tell whether the types
// combine, or if they have too many combinations. Then the type is NULL.
static ast_t* needed_param_type(deferred_reification_t* method,
  deferred_other_t* end, size_t i, isect_use_t use, bool* absent,
  join_conflict_t* conflict, pass_opt_t* opt)
{
  ast_t* type = part_type(method, end, NULL, NULL, i, absent, opt);
  deferred_other_t* run = last_run(method, end);
  bool of_union = (run != NULL) && (run->members_of == TK_UNIONTYPE);

  if(*absent)
    return type;

  // type_join accepts more for the parameter of a union than an argument that
  // gets its type from it can have. The union can be in an intersection.
  if((type != NULL) && ((use == ISECT_OF_EQ_PARAMS) ||
    (!of_union && !has_methods_of_union(method, end))))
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
  type = needed_param_type(method, run, i, use, &none, conflict, opt);

  // The other members of a union can cover one without a type.
  bool cover_first = (type == NULL) && !none;

  if(type != NULL)
    types[count++] = type;

  for(deferred_other_t* o = run; o != end; o = o->next)
  {
    type = needed_param_type(o->method, NULL, i, use, &none, conflict, opt);

    if(type != NULL)
      types[count++] = type;
    else if(!none)
      uncovered[uncovered_count++] = o->method;
  }

  bool cover = cover_first || (uncovered_count > 0);
  ast_t* found = ((use == ISECT_OF_PARAMS) || (cover && !of_union)) ? NULL :
    eq_type_for_all(types, count, of_union, opt);

  if((found == NULL) && of_union && (count > 0))
    *conflict = worst_conflict(*conflict,
      conflict_of_isect(type_intersect_all(opt, use, types, count, &found)));

  // The method of an intersection takes what any of its members takes. So a
  // group of methods without a type doesn't matter, unless ponyc can't tell
  // whether its types combine, or they have too many combinations.
  if((use == ISECT_OF_PARAMS) && !of_union)
  {
    found = union_of_types(types, count, opt);
    cover_first = false;
    uncovered_count = 0;
  }

  bool covers = (found != NULL) && can_solve(*conflict) && (!cover_first ||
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
  size_t index, isect_use_t use, join_conflict_t* conflict, pass_opt_t* opt)
{
  bool absent;
  *conflict = JOIN_OK;
  ast_t* type = needed_param_type(deferred, NULL, index + 1, use, &absent,
    conflict, opt);

  if((type == NULL) && (*conflict == JOIN_OK))
    *conflict = JOIN_CONFLICT_SOME;

  return type;
}

// As deferred_reify_param_fits, for `method` with its others before `end`.
static bool param_fits(deferred_reification_t* method, deferred_other_t* end,
  size_t i, param_fits_fn fits, void* env, pass_opt_t* opt)
{
  deferred_other_t* run = last_run(method, end);

  if(run == NULL)
  {
    bool absent;
    ast_t* type = part_type(method, method->others, NULL, NULL, i, &absent,
      opt);
    bool ok = (type != NULL) && fits(type, env);
    ast_free_unattached(type);
    return ok;
  }

  bool all = run->members_of == TK_UNIONTYPE;
  bool ok = param_fits(method, run, i, fits, env, opt);

  for(deferred_other_t* o = run; (ok == all) && (o != end); o = o->next)
    ok = param_fits(o->method, NULL, i, fits, env, opt);

  return ok;
}

bool deferred_reify_param_fits(deferred_reification_t* deferred, size_t index,
  param_fits_fn fits, void* env, pass_opt_t* opt)
{
  return param_fits(deferred, NULL, index + 1, fits, env, opt);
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
    join_conflict_t* conflicts;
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

      // Without an answer, it can be anything.
      if(unfolded == NULL)
      {
        *which = (CAPSET_ISO_EPH | CAPSET_TRN_EPH) & ~allowed;
        return type;
      }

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
        break;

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

static const char* ephemeral_caps_name(capset_t which)
{
  return (which == CAPSET_ISO_EPH) ? "iso^" :
    (which == CAPSET_TRN_EPH) ? "trn^" : "iso^ or trn^";
}

// `may_allow` is whether the type parameter can have another constraint, which
// that of a builtin type can't.
static void disallowed_ephemeral_frame(ast_t* part, capset_t which,
  bool may_allow, errorframe_t* errorf, pass_opt_t* opt)
{
  if(errorf == NULL)
    return;

  const char* caps = ephemeral_caps_name(which);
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

bool typeparam_allows_ephemerals(ast_t* typeparam, ast_t* typearg,
  pass_opt_t* opt)
{
  capset_t which = 0;
  return disallowed_ephemeral(typearg, typeparam_capset(typeparam), &which,
    opt) == NULL;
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
  bool ok = (guard_stopped != NULL) ?
    is_subtype_constraint_noting_guard(typearg, r_constraint, guard_stopped,
      opt) :
    is_subtype_constraint(typearg, r_constraint, errorf, opt);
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

// Whether both types always have one and the same capability. If they're also
// concrete and `b` is a subtype of `a`, they are the same type. With B: A, each
// B is an A.
static bool has_same_single_cap(ast_t* a, ast_t* b, pass_opt_t* opt)
{
  ast_t* a_open = viewpoint_or_alias_open(a, opt);
  ast_t* b_open = viewpoint_or_alias_open(b, opt);

  if((a_open != NULL) || (b_open != NULL))
  {
    bool same = has_same_single_cap((a_open != NULL) ? a_open : a,
      (b_open != NULL) ? b_open : b, opt);
    ast_free_unattached(a_open);
    ast_free_unattached(b_open);
    return same;
  }

  // One viewpoint does the same to the same type.
  if((ast_id(a) == TK_ARROW) && (ast_id(b) == TK_ARROW))
    return type_same_tree(ast_child(a), ast_child(b)) &&
      has_same_single_cap(ast_childidx(a, 1), ast_childidx(b, 1), opt);

  if(((ast_id(a) != TK_NOMINAL) && (ast_id(a) != TK_TYPEPARAMREF)) ||
    ((ast_id(b) != TK_NOMINAL) && (ast_id(b) != TK_TYPEPARAMREF)))
    return false;

  token_id a_cap = type_cap(a);
  token_id a_eph = type_eph(a);
  token_id b_cap = type_cap(b);
  token_id b_eph = type_eph(b);
  cap_aliasing(&a_cap, &a_eph);
  cap_aliasing(&b_cap, &b_eph);

  if((a_cap != b_cap) || (a_eph != b_eph))
    return false;

  switch(a_cap)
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

// Whether `b`, which is concrete, is the same type as `a`, which is too. With
// B: A, a B is an A, but an A isn't a B. A subtype of a concrete type is that
// type with the same capability or a stronger one. If both have the same
// capability, the answer can't depend on which one that is (see
// one_concrete_members).
static guard_rel_t is_same_concrete(ast_t* a, ast_t* b, pass_opt_t* opt)
{
  if(a == b)
    return GUARD_REL_YES;

  // Then the other direction can't change the answer. Skip it, because one
  // check can use up the whole work limit.
  if(has_same_single_cap(a, b, opt))
    return guard_is_subtype_3val(b, a, opt);

  guard_rel_t same = guard_is_exact_subtype_3val(a, b, opt);
  return (same == GUARD_REL_NO) ? same :
    guard_rel_and(same, guard_is_exact_subtype_3val(b, a, opt));
}

// Opens and flattens `type`. The caller frees the result.
static ast_t* open_members(ast_t* type, pass_opt_t* opt)
{
  ast_t* opened = viewpoint_or_alias_open(type, opt);
  ast_t* flat = typealias_flatten((opened != NULL) ? opened : type);

  if(flat == NULL)
    return (opened != NULL) ? opened : ast_dup(type);

  ast_free_unattached(opened);
  return flat;
}

ast_t* one_concrete_members(ast_t* type, pass_opt_t* opt)
{
  ast_t* members = open_members(type, opt);

  if(ast_id(members) != TK_UNIONTYPE)
    return members;

  for(ast_t* m = ast_child(members); m != NULL; m = ast_sibling(m))
  {
    if(((ast_id(m) != TK_NOMINAL) && (ast_id(m) != TK_TYPEPARAMREF)) ||
      cap_series_ends_in_view(m) ||
      !has_same_single_cap(ast_child(members), m, opt))
      return members;
  }

  ast_t* tags = ast_from(members, TK_UNIONTYPE);

  for(ast_t* m = ast_child(members); m != NULL; m = ast_sibling(m))
    ast_append(tags, replace_cap_and_ephemeral(m, TK_TAG, TK_NONE));

  ast_free_unattached(members);
  return tags;
}

// Whether each member of the union from `b` on is the same type as `a`. Sets
// `*stop` to the first one that isn't or, with `stop_undecided`, for which
// ponyc can't tell.
static guard_rel_t are_same_concrete(ast_t* a, ast_t* b, bool stop_undecided,
  ast_t** stop, pass_opt_t* opt)
{
  guard_rel_t all = GUARD_REL_YES;

  for(; b != NULL; b = ast_sibling(b))
  {
    all = guard_rel_and(all, is_same_concrete(a, b, opt));

    if((all == GUARD_REL_NO) ||
      (stop_undecided && (all == GUARD_REL_INDETERMINATE)))
    {
      *stop = b;
      return all;
    }
  }

  return all;
}

// is_union_of_one_concrete, with GUARD_REL_INDETERMINATE if ponyc can't tell
// whether the members are the same type.
static guard_rel_t is_union_of_one_concrete_3val(ast_t* type, pass_opt_t* opt)
{
  ast_t* u = open_members(type, opt);
  guard_rel_t found = GUARD_REL_NO;

  if(ast_id(u) == TK_UNIONTYPE)
  {
    bool concrete = true;

    for(ast_t* m = ast_child(u); concrete && (m != NULL); m = ast_sibling(m))
      concrete = is_concrete(m);

    // Each comparison can take long if ponyc can't tell, so this doesn't
    // compare all pairs. `other` is the member that the last rejected `a`
    // differs from. The next `a` probably differs from it too.
    ast_t* other = NULL;

    for(ast_t* a = ast_child(u); concrete && (found != GUARD_REL_YES) &&
      (a != NULL); a = ast_sibling(a))
    {
      if((other != NULL) && (is_same_concrete(a, other, opt) == GUARD_REL_NO))
        continue;

      ast_t* stop;
      guard_rel_t all = are_same_concrete(a, ast_child(u), true, &stop, opt);

      // If another member can already be the one that all are the same as, it
      // doesn't matter whether `a` can.
      if((all == GUARD_REL_INDETERMINATE) && (found == GUARD_REL_NO))
        all = guard_rel_and(all,
          are_same_concrete(a, ast_sibling(stop), false, &stop, opt));

      if(all == GUARD_REL_NO)
        other = stop;
      else
        found = all;
    }
  }

  ast_free_unattached(u);
  return found;
}

bool is_union_of_one_concrete(ast_t* type, pass_opt_t* opt)
{
  return is_union_of_one_concrete_3val(type, opt) == GUARD_REL_YES;
}

guard_rel_t typearg_concrete_if_required_3val(ast_t* typeparam, ast_t* typearg,
  pass_opt_t* opt)
{
  if(is_concrete(typearg))
    return GUARD_REL_YES;

  if(is_constructable(typeparam))
    return is_union_of_one_concrete_3val(typearg, opt);

  return (!admits_only_concrete(ast_childidx(typeparam, 1), opt) ||
    admits_only_concrete(typearg, opt)) ? GUARD_REL_YES : GUARD_REL_NO;
}

// Whether typearg_concrete_if_required_3val is GUARD_REL_YES.
static bool typearg_concrete_if_required(ast_t* typeparam, ast_t* typearg,
  pass_opt_t* opt)
{
  return typearg_concrete_if_required_3val(typeparam, typearg, opt) ==
    GUARD_REL_YES;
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

// Reports at `orig` that `typearg` fails typearg_concrete_if_required for
// `typeparam`. `undecided` is whether that's because ponyc can't tell.
static void report_typearg_not_concrete(ast_t* orig, ast_t* typeparam,
  ast_t* typearg, bool undecided, pass_opt_t* opt)
{
  ast_error(opt->check.errors, orig, "a constructable constraint can only be "
    "fulfilled by a concrete type argument");
  ast_error_continue(opt->check.errors, typearg, "argument: %s",
    ast_print_type(typearg, opt->strtab));
  ast_error_continue(opt->check.errors, typeparam, "constraint: %s",
    ast_print_type(ast_childidx(typeparam, 1), opt->strtab));

  if(undecided)
    ast_error_continue(opt->check.errors, typearg,
      "ponyc can't tell whether all the types in %s are the same type",
      ast_print_type(typearg, opt->strtab));

  explain_not_concrete(typearg, opt);
}

// A value of a struct or a bare type has no type descriptor. So a type or
// method can take one as a type argument only if it never puts a value of its
// type parameter in a union, matches on it, or boxes it outside a tuple. It
// also can't use the type parameter as a type argument of a type or method that
// doesn't take one. ponyc doesn't check any of that in the builtin types and
// methods listed below, which take one for their first type parameter.
// Don't add one from another package that can take a bare type:
// typeparam_can_be_bare in expr/control.c accepts only type parameters written
// in builtin, so a _final could then send a message, and C could use a consumed
// field.
bool typeparam_takes(ast_t* typeparam, union_member_t kind)
{
  // Each use of an alias is checked for what the alias expands to, see
  // written_type.h.
  if(is_alias_typeparam(typeparam))
    return true;

  static const char* const types[] = {"Array", "ArrayKeys", "ArrayPairs",
    "ArrayValues", "Iterator", "Pointer", "ReadElement", "ReadSeq",
    "ResizableSeq", "Seq"};
  static const char* const methods[][2] = {{"Array", "init"},
    {"Pointer", "_convert"}};

  ast_t* source = typeparam_source(typeparam);
  ast_t* typeparams = ast_parent(source);

  if((typeparams == NULL) || (ast_child(typeparams) != source))
    return false;

  ast_t* method = typeparam_method(source);
  ast_t* entity = (method != NULL) ? ast_parent(ast_parent(method)) :
    ast_parent(typeparams);

  if((entity == NULL) || !ast_in_builtin(entity))
    return false;

  switch(ast_id(entity))
  {
    case TK_CLASS:
    case TK_STRUCT:
    case TK_INTERFACE:
      break;

    default:
      return false;
  }

  const char* name = ast_name(ast_child(entity));

  if(method != NULL)
  {
    const char* method_name = ast_name(ast_childidx(method, 1));

    for(size_t i = 0; i < (sizeof(methods) / sizeof(methods[0])); i++)
    {
      if((strcmp(name, methods[i][0]) == 0) &&
        (strcmp(method_name, methods[i][1]) == 0))
        return true;
    }

    return false;
  }

  if(strcmp(name, "NullablePointer") == 0)
    return kind == UNION_MEMBER_STRUCT;

  for(size_t i = 0; i < (sizeof(types) / sizeof(types[0])); i++)
  {
    if(strcmp(name, types[i]) == 0)
      return true;
  }

  return false;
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
  // A tuple with a struct or a bare type in it is fine: a boxed tuple has a
  // type descriptor.
  union_member_t kind = type_union_member(typearg, opt);

  if((kind != UNION_MEMBER_OK) && !typeparam_takes(typeparam, kind))
    return (kind == UNION_MEMBER_STRUCT) ? TYPEARG_STRUCT : TYPEARG_BARE;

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

  switch(typearg_concrete_if_required_3val(typeparam, typearg, opt))
  {
    case GUARD_REL_YES: return TYPEARG_OK;
    case GUARD_REL_NO: return TYPEARG_NOT_CONCRETE;
    default: return TYPEARG_CONCRETE_UNDECIDED;
  }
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
      (typearg_concrete_if_required_3val(typeparam, typearg, opt) ==
        GUARD_REL_NO))
      fault = TYPEARG_NOT_CONCRETE;

    if(fault == TYPEARG_CONCRETE_UNDECIDED)
      fault = TYPEARG_UNDECIDED;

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

// The errors are at `orig`. `pos` is where the type arguments have to be valid:
// the constraints around it can make one fit, and the code there can be code
// that never runs. If it's NULL, this checks neither.
static bool check_constraints_impl(ast_t* orig, ast_t* pos, ast_t* typeparams,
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
    // interface other type arguments.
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
        guard_never_runs(pos, typearg, r_constraint, opt));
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

    if((fault != TYPEARG_OK) && (pos != NULL))
    {
      ast_t* r_constraint = reify(ast_childidx(typeparam, 1), typeparams,
        typeargs, opt, true);

      if(typearg_fits_by_constraints(typeparam, typearg, r_constraint, pos,
        opt) == GUARD_REL_YES)
      {
        errorframe_discard(&info);
        fault = TYPEARG_OK;
      }

      ast_free_unattached(r_constraint);
    }

    if((fault == TYPEARG_OUTSIDE_CONSTRAINT) || (fault == TYPEARG_UNDECIDED))
    {
      if(!report_errors)
        return false;

      ast_t* constraint = ast_childidx(typeparam, 1);
      ast_t* r_constraint = reify(constraint, typeparams, typeargs, opt, true);
      bool ok = guard_never_runs(pos, typearg, r_constraint, opt);

      if(ok)
      {
        errorframe_discard(&info);
      } else {
        errorframe_t frame = NULL;
        ast_error_frame(&frame, orig,
          "type argument is outside its constraint");
        // In a lambda type, the type argument is a copy with another position.
        ast_error_frame(&frame, (pos == orig) ? typearg : orig,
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
      guard_rel_t concrete = typearg_concrete_if_required_3val(typeparam,
        typearg, opt);

      if(concrete != GUARD_REL_YES)
        fault = (concrete == GUARD_REL_NO) ? TYPEARG_NOT_CONCRETE :
          TYPEARG_CONCRETE_UNDECIDED;
    }

    // In code that never runs, the members of a union don't have to be the same
    // type. Each still has to be concrete.
    if(((fault == TYPEARG_NOT_CONCRETE) ||
      (fault == TYPEARG_CONCRETE_UNDECIDED)) && !(report_errors &&
      members_concrete_if_required(typeparam, typearg, opt) &&
      guard_never_runs(pos, typearg, NULL, opt)))
    {
      if(report_errors)
        report_typearg_not_concrete(orig, typeparam, typearg,
          fault == TYPEARG_CONCRETE_UNDECIDED, opt);

      return false;
    }

    typeparam = ast_sibling(typeparam);
    typearg = ast_sibling(typearg);
  }

  pony_assert(typeparam == NULL);
  pony_assert(typearg == NULL);
  return true;
}

static bool check_constraints_at(ast_t* orig, ast_t* pos, ast_t* typeparams,
  ast_t* typeargs, bool report_errors, pass_opt_t* opt)
{
  ast_t* args = typeargs;
  unfold_scope_begin();

  if(reify_has_any_arrow(typeargs))
  {
    args = ast_dup(typeargs);
    reify_reduce_all_arrows(&args, true, opt);
    fold_unions(&args, opt);
  }

  bool ok = check_constraints_impl(orig, pos, typeparams, args, report_errors,
    opt);
  unfold_scope_end();

  if(args != typeargs)
    ast_free_unattached(args);

  return ok;
}

bool check_constraints(ast_t* orig, ast_t* typeparams, ast_t* typeargs,
  bool report_errors, pass_opt_t* opt)
{
  return check_constraints_at(orig, orig, typeparams, typeargs, report_errors,
    opt);
}

bool typeargs_fit_at(ast_t* pos, ast_t* typeparams, ast_t* typeargs,
  pass_opt_t* opt)
{
  return check_constraints_at(NULL, pos, typeparams, typeargs, false, opt);
}

// The first part of `typearg` that can be an iso^ or a trn^, or NULL if there
// is none or if `pos` is in code that never runs. Sets `which` to the ones that
// it can be. For `origin`, see pointer_disallowed_caps.
static ast_t* ephemeral_part(ast_t* typearg, ast_t* origin, ast_t* pos,
  capset_t* which, pass_opt_t* opt)
{
  ast_t* part = disallowed_ephemeral(typearg, CAPSET_ANY, which, opt);
  return ((part != NULL) && !guard_never_runs(pos, typearg, origin, opt)) ?
    part : NULL;
}

const char* pointer_disallowed_caps(ast_t* typearg, ast_t* origin, ast_t* pos,
  pass_opt_t* opt)
{
  capset_t which = 0;
  return (ephemeral_part(typearg, origin, pos, &which, opt) != NULL) ?
    ephemeral_caps_name(which) : NULL;
}

// Reports an error if the type argument of `ast`, a type with one plain type
// parameter, can be an iso^ or a trn^ and `pos` isn't in code that never runs.
static bool check_no_ephemeral_typearg(ast_t* ast, ast_t* pos, pass_opt_t* opt)
{
  ast_t* typearg = ast_child(ast_childidx(ast, 2));
  capset_t which = 0;
  ast_t* ephemeral = (typearg != NULL) ?
    ephemeral_part(typearg, NULL, pos, &which, opt) : NULL;

  if(ephemeral == NULL)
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

      case TK_DISPATCHTHIS:
      case TK_DISPATCHTHIS_KEPT:
        return true;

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

// Whether `type` is a type parameter of an alias, also through another alias or
// a viewpoint.
static bool names_alias_typeparam(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_TYPEPARAMREF:
      return is_alias_typeparam((ast_t*)ast_data(type));

    case TK_ARROW:
      return names_alias_typeparam(ast_childidx(type, 1));

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return false;

      bool ok = names_alias_typeparam(unfolded);
      ast_free_unattached(unfolded);
      return ok;
    }

    default:
      return false;
  }
}

static bool check_nominal_constraints_at(pass_opt_t* opt, ast_t* ast,
  ast_t* pos);
static bool check_alias_ref_constraints_at(pass_opt_t* opt, ast_t* ast,
  ast_t* pos);

typedef struct part_constraints_t
{
  ast_t* written;
  bool ok;
} part_constraints_t;

// An alias_descendant_fn that checks the constraints of the types in the lambda
// type that `ctx` names.
static bool check_part_constraints(ast_t* node, alias_part_t part,
  pass_opt_t* opt, void* ctx)
{
  part_constraints_t* parts = (part_constraints_t*)ctx;

  if((part != ALIAS_PART_TYPE) || (node == parts->written) ||
    ((ast_id(node) != TK_NOMINAL) && (ast_id(node) != TK_TYPEALIASREF)))
    return true;

  for(ast_t* p = node; p != NULL; p = ast_parent(p))
  {
    // The expr pass checks the type arguments that the program wrote.
    if(p == parts->written)
      return true;
  }

  // `node` is in a copy of a type in the interface. The walk can come to more
  // than one copy of it.
  ast_mark_copied(node, COPY_SAME);

  if(!((ast_id(node) == TK_NOMINAL) ?
    check_nominal_constraints_at(opt, node, parts->written) :
    check_alias_ref_constraints_at(opt, node, parts->written)))
    parts->ok = false;

  return true;
}

static bool type_checked_here(ast_t* type, pass_opt_t* opt)
{
  // The class of a literal has copies of the types of its captures, and it's
  // the only place that has the scope of the literal.
  bool built = typeexpr_in_built_type(type);

  for(ast_t* p = ast_parent(type); p != NULL; p = ast_parent(p))
  {
    switch(ast_id(p))
    {
      case TK_FUN:
      case TK_BE:
      case TK_NEW:
      {
        ast_t* entity = method_entity(p);

        if((entity != NULL) && method_written_in_trait(entity, p))
          return false;

        break;
      }

      case TK_INTERFACE:
        return !built && !is_generic_lambda_type_def(p);

      case TK_CLASS:
      case TK_ACTOR:
      case TK_PRIMITIVE:
      case TK_STRUCT:
      case TK_TRAIT:
      case TK_TYPE:
        return !built || is_literal_class(p);

      default: {}
    }
  }

  // `type` is in a copy that isn't in the tree.
  return !built && !is_generic_lambda_type_def(opt->check.frame->type);
}

bool lambda_type_checked_here(ast_t* type, pass_opt_t* opt)
{
  ast_t* def = (ast_t*)ast_data(type);

  if(!is_generic_lambda_type_def(def) || is_addressof_type(def, opt))
    return false;

  // Outside the alias, this is what a reference to the alias stands for. The
  // reference is checked. A provides list has no such reference. The interface
  // of another lambda type in the alias isn't in the alias any more.
  if(is_alias_lambda_type(def, opt) && (ast_nearest(type, TK_TYPE) == NULL) &&
    (ast_nearest(type, TK_PROVIDES) == NULL) &&
    !is_lambda_type_def(ast_nearest(type, TK_INTERFACE)))
    return false;

  return type_checked_here(type, opt);
}

bool lambda_types_checked_here(ast_t* type, pass_opt_t* opt)
{
  if(ast_id(type) == TK_TYPEALIASREF)
    return typealias_has_open_lambda((ast_t*)ast_data(type), opt) &&
      type_checked_here(type, opt);

  return lambda_type_checked_here(type, opt);
}

bool check_nominal_constraints(pass_opt_t* opt, ast_t* ast)
{
  if(is_generic_lambda_type_def(opt->check.frame->type))
    return true;

  if(!check_nominal_constraints_at(opt, ast, ast))
    return false;

  if(!lambda_type_checked_here(ast, opt))
    return true;

  part_constraints_t parts = {ast, true};
  return walk_alias_descendants(ast, ast, opt, check_part_constraints,
    &parts) && parts.ok;
}

// `pos` is where the program wrote `ast`, or the lambda type that `ast` is in.
static bool check_nominal_constraints_at(pass_opt_t* opt, ast_t* ast,
  ast_t* pos)
{
  pony_assert(ast_id(ast) == TK_NOMINAL);
  ast_t* def = (ast_t*)ast_data(ast);

  if(def == NULL)
    return false;

  // The types in the signature of an addressof interface are already checked.
  // Some of them are valid only where an iftype or a guard narrows a type
  // parameter, so don't check them again here.
  if(is_addressof_type(def, opt) || is_addressof_type(opt->check.frame->type,
    opt))
    return true;

  // The type parameter of Pointer and of Array has no constraint, and it takes
  // a struct or a bare type. So the only type argument to reject is one that
  // can be an iso^ or a trn^. check_constraints would report an unsatisfiable
  // intersection a second time, because Array has an iftype specialization and
  // isect.c reports it too.
  if(is_pointer(ast) || is_literal(ast, "Array"))
    return check_no_ephemeral_typearg(ast, pos, opt);

  ast_t* typeparams = ast_childidx(def, 1);
  ast_t* typeargs = ast_childidx(ast, 2);

  if(!reify_defaults(typeparams, typeargs, true, opt))
    return false;

  if(in_viewpoint_origin(ast))
    return true;

  if(is_nullable_pointer(ast))
  {
    // NullablePointer[A] must be bound to a struct. Each use of an alias is
    // checked for that with its own type arguments, see written_type.h.
    pony_assert(ast_childcount(typeargs) == 1);
    ast_t* typeparam = ast_child(typeparams);
    ast_t* typearg = ast_child(typeargs);
    bool ok = names_struct(typearg, opt) || names_alias_typeparam(typearg) ||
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

    return check_no_ephemeral_typearg(ast, pos, opt);
  }

  return check_constraints_at(typeargs, (pos == ast) ? typeargs : pos,
    typeparams, typeargs, true, opt);
}

bool check_alias_ref_constraints(pass_opt_t* opt, ast_t* ast)
{
  if(is_generic_lambda_type_def(opt->check.frame->type))
    return true;

  return check_alias_ref_constraints_at(opt, ast, ast);
}

static bool check_alias_ref_constraints_at(pass_opt_t* opt, ast_t* ast,
  ast_t* pos)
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

  return check_constraints_at(typeargs, (pos == ast) ? typeargs : pos,
    typeparams, typeargs, true, opt);
}
