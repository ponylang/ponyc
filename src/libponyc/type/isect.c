#include "isect.h"
#include "../pass/expr.h"
#include "../pkg/program.h"
#include "cap.h"
#include "guard.h"
#include "reify.h"
#include "subtype.h"
#include "typealias.h"
#include "typeparam.h"
#include "viewpoint.h"
#include "union_fold.h"
#include "../../libponyrt/ds/fun.h"
#include "../../libponyrt/ds/hash.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <string.h>

// What to check of the members of an intersection outside nominal types. Inside
// them it's always everything.
typedef enum
{
  RULES_ALL,

  // Only what kind of type each member is; RULES_ALL follows after the
  // viewpoint, capability override, or modifier (or at each use of the alias
  // when defer_alias_params holds and the arrow mentions an alias type
  // parameter). A union that can fold into one type under that change isn't
  // an error yet.
  RULES_KINDS_BEFORE_VIEW,

  RULES_COUNT
} isect_rules_t;

enum
{
  REL_TYPE = 0,
  REL_CON = 1,
  REL_MODES = 2
};

typedef struct rel_mode_t
{
  bool has_isect;
  bool* relevant;
  bool* param_under_arrow;
  bool* param_arrow_lhs;
} rel_mode_t;

typedef struct rel_def_t
{
  ast_t* def;
  size_t param_count;
  bool has_top_isect;
  rel_mode_t modes[REL_MODES];
  bool* param_used;
  bool* param_in_type;
  bool* param_outside_nominal;
} rel_def_t;

static size_t rel_def_hash(rel_def_t* d)
{
  return ponyint_hash_ptr(d->def);
}

static bool rel_def_cmp(rel_def_t* a, rel_def_t* b)
{
  return a->def == b->def;
}

static void rel_def_free(rel_def_t* d)
{
  if(d->param_count > 0)
  {
    size_t sz = d->param_count * sizeof(bool);
    ponyint_pool_free_size(sz, d->modes[REL_TYPE].relevant);
    ponyint_pool_free_size(sz, d->modes[REL_TYPE].param_under_arrow);
    ponyint_pool_free_size(sz, d->modes[REL_TYPE].param_arrow_lhs);

    if(d->modes[REL_CON].relevant != NULL)
      ponyint_pool_free_size(sz, d->modes[REL_CON].relevant);

    if(d->modes[REL_CON].param_under_arrow != NULL)
      ponyint_pool_free_size(sz, d->modes[REL_CON].param_under_arrow);

    if(d->modes[REL_CON].param_arrow_lhs != NULL)
      ponyint_pool_free_size(sz, d->modes[REL_CON].param_arrow_lhs);

    if(d->param_used != NULL)
      ponyint_pool_free_size(sz, d->param_used);

    if(d->param_in_type != NULL)
      ponyint_pool_free_size(sz, d->param_in_type);

    if(d->param_outside_nominal != NULL)
      ponyint_pool_free_size(sz, d->param_outside_nominal);
  }

  POOL_FREE(rel_def_t, d);
}

DECLARE_HASHMAP(rel_map, rel_map_t, rel_def_t);
DEFINE_HASHMAP(rel_map, rel_map_t, rel_def_t, rel_def_hash, rel_def_cmp,
  rel_def_free);

typedef struct lambda_bfs_t lambda_bfs_t;
struct lambda_state_map_t;

typedef struct walk_mode_t
{
  isect_rules_t rules;

  // Don't check the type arguments of nominal types.
  bool skip_typeargs;

  // The walk is in a type as it's written, and not in what an alias stands for.
  // An `&` or an alias that is written inside a nominal type (unless
  // check_written_nominals is set) or on the left side of a viewpoint is
  // checked on its own.
  bool written;
} walk_mode_t;

typedef struct isect_check_t
{
  pass_opt_t* opt;

  // Where to report an error, or NULL to report none.
  ast_t* at;

  walk_mode_t mode;

  // Skip primitive `this`-as-`ref` type-argument checks on intersection
  // members.
  bool skip_ref_this;

  // Defer post-viewpoint checking of any arrow that mentions an alias type
  // parameter (including lifted alias-lambda parameters) to each use of the
  // alias. A constraint isn't part of a use.
  bool defer_alias_params;

  // Walk nominal type arguments written on the right side of a reduced viewed
  // arrow even when `mode.written` is true, because flatten stamped the
  // reduced result with AST_FLAG_ISECT_CHECKED.
  bool check_written_nominals;

  // Static intersection-relevance summaries for reachable aliases and
  // alias-lambdas.
  rel_map_t rel_map;
  bool rel_map_inited;

  // Active BFS for the enclosing outermost alias-lambda occurrence, or NULL.
  lambda_bfs_t* bfs;

  // Alias-lambda states (`fresh_count == 0`) with a cached BFS outcome
  // (verified or cutoff) for this check, or NULL.
  struct lambda_state_map_t* checked_roots;

  // Folds the unions in intersections. NULL until the check comes to one.
  value_folder_t* folder;

  // Copies of method type parameters and reified temporary default parameters.
  // The memos of the check hold references to them, so they live until its end.
  astlist_t* typeparams;

  // TK_TYPEPARAMS lists holding temporary default parameters (owned either by
  // `typeparams` or by the caller). Arrows mentioning only these parameters
  // are not deferred as enclosing alias parameters.
  astlist_t* owned_temp_lists;

  // Set when an alias-lambda BFS hits the cutoff while reporting errors.
  bool too_complex;
} isect_check_t;

// Per-occurrence BFS cutoffs for alias-lambda expansion, enforced only at
// level boundaries so outcomes are independent of member and branch order.
#define ISECT_LAMBDA_MAX_STATES 1024
#define ISECT_LAMBDA_MAX_STATE_KEY_NODES 4096
#define ISECT_LAMBDA_MAX_KEY_NODES 65536

static isect_check_t new_check(pass_opt_t* opt, ast_t* at)
{
  isect_check_t check;
  memset(&check, 0, sizeof(check));
  check.opt = opt;
  check.at = at;
  return check;
}

// Whether `def` is the interface of a lambda type whose intersection types are
// checked at each use of the lambda type.
static bool isects_checked_at_uses(ast_t* def, pass_opt_t* opt)
{
  return is_alias_lambda_type(def, opt) || is_generic_lambda_type_def(def);
}

static bool is_owned_temp_typeparam(const isect_check_t* check, ast_t* tp)
{
  if((check->owned_temp_lists == NULL) || (tp == NULL))
    return false;

  ast_t* parent = ast_parent(tp);
  return (parent != NULL) && (ast_id(parent) == TK_TYPEPARAMS) &&
    (astlist_find(check->owned_temp_lists, parent) != NULL);
}

typedef struct alias_param_walk_t
{
  const isect_check_t* check;
  ast_t* owned_temps;
  astlist_t* seen;
  bool found;
} alias_param_walk_t;

static bool alias_param_walk_node(alias_param_walk_t* w, ast_t* node)
{
  if((node == NULL) || w->found)
    return w->found;

  if(ast_id(node) == TK_TYPEPARAMREF)
  {
    ast_t* tp = (ast_t*)ast_data(node);

    if(tp == NULL)
      return false;

    bool is_owned = (w->check != NULL) ?
      is_owned_temp_typeparam(w->check, tp) :
      ((w->owned_temps != NULL) && (ast_parent(tp) == w->owned_temps));

    if(is_owned)
    {
      if(astlist_find(w->seen, tp) != NULL)
        return false;

      w->seen = astlist_push(w->seen, tp);
      return alias_param_walk_node(w, ast_childidx(tp, 1));
    }

    if(typealias_param_or_lifted_in(node))
    {
      w->found = true;
      return true;
    }

    return false;
  }

  for(ast_t* c = ast_child(node); c != NULL; c = ast_sibling(c))
  {
    if(alias_param_walk_node(w, c))
      return true;
  }

  return false;
}

static bool has_deferred_alias_param(const isect_check_t* check, ast_t* node)
{
  alias_param_walk_t w;
  w.check = check;
  w.owned_temps = NULL;
  w.seen = NULL;
  w.found = false;
  bool found = alias_param_walk_node(&w, node);
  astlist_free(w.seen);
  return found;
}

bool isect_precheck_mentions_enclosing_alias_param(ast_t* node,
  ast_t* owned_temps)
{
  alias_param_walk_t w;
  w.check = NULL;
  w.owned_temps = owned_temps;
  w.seen = NULL;
  w.found = false;
  bool found = alias_param_walk_node(&w, node);
  astlist_free(w.seen);
  return found;
}

static ast_t* alias_outside_nominal(ast_t* type);
static ast_t* unchecked_alias_outside_nominal(ast_t* type);

// Finds what an `&` at the position of `ast` means. Returns false if types at
// that position are checked elsewhere: a type alias's definition and defaults
// are checked where the alias is used; its type arguments are checked where
// the alias is used unless `for_reduced_arrow` is true (an arrow inside a used
// alias type argument is being reduced in place, so it must be checked from
// the unreduced arrow). A constraint copied from an iftype condition or a
// method guard is always checked where written.
static bool amp_at_impl(ast_t* ast, bool for_reduced_arrow, isect_amp_t* amp)
{
  *amp = ISECT_AMP_TYPE;
  bool direct_member = true;
  bool top_constraint = true;
  ast_t* child = ast;

  for(ast_t* parent = ast_parent(ast); parent != NULL;
    child = parent, parent = ast_parent(parent))
  {
    switch(ast_id(parent))
    {
      case TK_ISECTTYPE:
        if(direct_member && (*amp == ISECT_AMP_TYPE))
          *amp = ISECT_AMP_MEMBER;
        break;

      case TK_UNIONTYPE:
      case TK_TUPLETYPE:
        direct_member = false;
        break;

      case TK_ARROW:
        if(child != ast_childidx(parent, 1))
        {
          direct_member = false;
          top_constraint = false;
        }
        break;

      case TK_TYPEALIASREF:
        if(!for_reduced_arrow)
          return false;
        break;

      case TK_TYPEREF:
      {
        // An alias used as an expression. Its own type is checked too.
        ast_t* def = (ast_t*)ast_data(parent);
        return for_reduced_arrow || (ast_id(child) != TK_TYPEARGS) ||
          (def == NULL) || (ast_id(def) != TK_TYPE);
      }

      case TK_TYPEARGS:
      {
        direct_member = false;
        alias_paths_t paths;

        if(for_reduced_arrow &&
          typealias_typearg_paths(parent, child, &paths, NULL))
        {
          if(paths == 0)
            return false;

          if(alias_paths_enter_type(paths))
            top_constraint = false;
        } else {
          top_constraint = false;
        }
        break;
      }

      case TK_NOMINAL:
        direct_member = false;
        top_constraint = false;
        break;

      case TK_PROVIDES:
      {
        ast_t* def = ast_parent(parent);

        if((def != NULL) && (ast_id(def) == TK_TYPE))
          return false;

        if(top_constraint)
          *amp = ISECT_AMP_CONSTRAINT;

        return true;
      }

      case TK_TYPEPARAM:
        if(typeparam_origin(parent) != NULL)
          return false;

        if((ast_childidx(parent, 2) == child) &&
          (ast_id(ast_parent(ast_parent(parent))) == TK_TYPE))
          return false;

        if(top_constraint && (ast_childidx(parent, 1) == child))
          *amp = ISECT_AMP_CONSTRAINT;

        return true;

      case TK_IFTYPE:
      case TK_IFTYPEGUARD:
      {
        ast_t* right = ast_childidx(parent, 1);
        ast_t* written = iftype_written_right(parent);

        // The check of the written alias covers the tuple in its place.
        if((written != NULL) && (child == right))
          return false;

        if(top_constraint && ((child == right) || (child == written)))
          *amp = ISECT_AMP_CONSTRAINT;

        return true;
      }

      default:
        return true;
    }
  }

  return true;
}

static bool amp_at(ast_t* ast, isect_amp_t* amp)
{
  return amp_at_impl(ast, false, amp);
}

static bool typearg_is_unmodified(ast_t* typeargs, ast_t* arg,
  ast_t** owner_out)
{
  if(owner_out != NULL)
    *owner_out = NULL;

  bool ref_modified = false;
  alias_paths_t paths;

  if(!typealias_typearg_paths(typeargs, arg, &paths, &ref_modified))
    return true;

  alias_paths_t unmod = alias_paths_without(paths, ALIAS_PATH_MODIFIED);

  if(unmod == 0)
    return false;

  if(alias_paths_enter_type(unmod))
    return true;

  if(ref_modified)
    return false;

  ast_t* owner = ast_parent(typeargs);

  if(owner == NULL)
    return false;

  if(owner_out != NULL)
    *owner_out = owner;

  ast_t* child = owner;

  for(ast_t* p = ast_parent(child); p != NULL;
    child = p, p = ast_parent(child))
  {
    if(ast_id(p) == TK_TYPEARGS)
    {
      bool outer_ref_mod = false;
      alias_paths_t outer_paths;

      if(!typealias_typearg_paths(p, child, &outer_paths, &outer_ref_mod))
        return true;

      if(outer_paths == 0)
        return false;

      typealias_arrow_defer_t defer = typealias_typearg_arrow_defer(
        outer_paths, outer_ref_mod);

      if(defer == TYPEALIAS_ARROW_DEFER)
        return false;

      if(defer == TYPEALIAS_ARROW_RESET)
        return true;
    } else if(ast_id(p) == TK_ARROW) {
      return child != ast_childidx(p, 1);
    } else if(!viewpoint_defers_arrow_container(p)) {
      break;
    }
  }

  return true;
}

bool isect_typearg_checked_unmodified(ast_t* typeargs, ast_t* arg)
{
  ast_t* owner = NULL;

  if(!typearg_is_unmodified(typeargs, arg, &owner))
    return false;

  if(owner == NULL)
    return true;

  isect_amp_t owner_amp;
  return amp_at_impl(owner, true, &owner_amp) &&
    (owner_amp != ISECT_AMP_CONSTRAINT);
}

typealias_precheck_amp_t isect_precheck_amp_kind(ast_t* ast)
{
  ast_t* child = ast;

  for(ast_t* parent = ast_parent(ast); parent != NULL;
    child = parent, parent = ast_parent(parent))
  {
    switch(ast_id(parent))
    {
      case TK_NOMINAL:
        return TYPEALIAS_PRECHECK_TYPE;

      case TK_ARROW:
        if(child != ast_childidx(parent, 1))
          return TYPEALIAS_PRECHECK_TYPE;
        break;

      case TK_TYPEARGS:
      {
        alias_paths_t paths;

        if(typealias_typearg_paths(parent, child, &paths, NULL) &&
          alias_paths_enter_type(paths))
          return TYPEALIAS_PRECHECK_TYPE;
        break;
      }

      case TK_TYPEPARAM:
        return (child == ast_childidx(parent, 1)) ?
          TYPEALIAS_PRECHECK_CONSTRAINT : TYPEALIAS_PRECHECK_TYPE;

      default:
        break;
    }
  }

  return TYPEALIAS_PRECHECK_INHERIT;
}

bool isect_viewed_arrow_amp(ast_t* arrow, isect_amp_t* amp)
{
  pony_assert(ast_id(arrow) == TK_ARROW);
  *amp = ISECT_AMP_TYPE;

  if(unchecked_alias_outside_nominal(arrow) == NULL)
    return false;

  return amp_at_impl(arrow, true, amp);
}

static bool same_cap_eph_in(ast_t* a, ast_t* b, const viewpoint_case_t* vcase,
  void* env)
{
  pass_opt_t* opt = (pass_opt_t*)env;
  token_id a_cap, a_eph, b_cap, b_eph;

  return viewpoint_one_cap_in(a, vcase, &a_cap, &a_eph, opt) &&
    viewpoint_one_cap_in(b, vcase, &b_cap, &b_eph, opt) &&
    (a_cap == b_cap) && (a_eph == b_eph);
}

// Whether `a` and `b` have the same capability and ephemerality, for every
// capability that their viewpoints can have.
static bool same_cap_eph(ast_t* a, ast_t* b, pass_opt_t* opt)
{
  ast_t* r_a = NULL;
  ast_t* r_b = NULL;
  bool split = false;

  if(ast_id(a) == TK_ARROW)
    split = viewpoint_reifyarrow_with(a, b, NULL, &r_a, &r_b, opt);
  else if(ast_id(b) == TK_ARROW)
    split = viewpoint_reifyarrow_with(b, a, NULL, &r_b, &r_a, opt);

  if(split)
  {
    bool ok = true;
    ast_t* c_b = ast_child(r_b);

    for(ast_t* c_a = ast_child(r_a); ok && (c_a != NULL);
      c_a = ast_sibling(c_a), c_b = ast_sibling(c_b))
      ok = same_cap_eph(c_a, c_b, opt);

    viewpoint_reify_free(r_a, r_b);
    return ok;
  }

  // Members read through one iso^ or trn^ are downgraded to val together.
  if((ast_id(a) == TK_ARROW) || (ast_id(b) == TK_ARROW))
    return viewpoint_every_case(a, b, same_cap_eph_in, opt, opt);

  token_id a_cap = type_cap(a);
  token_id a_eph = type_eph(a);
  token_id b_cap = type_cap(b);
  token_id b_eph = type_eph(b);
  cap_aliasing(&a_cap, &a_eph);
  cap_aliasing(&b_cap, &b_eph);
  return (a_cap == b_cap) && (a_eph == b_eph);
}

// What `member` is, if it can't be a member of an intersection type. NULL if
// it is a trait or an interface.
static const char* forbidden_kind(ast_t* member)
{
  while(ast_id(member) == TK_ARROW)
    member = ast_childidx(member, 1);

  switch(ast_id(member))
  {
    case TK_NOMINAL:
    {
      ast_t* def = (ast_t*)ast_data(member);
      pony_assert(def != NULL);

      switch(ast_id(def))
      {
        case TK_CLASS: return "a class";
        case TK_ACTOR: return "an actor";
        case TK_PRIMITIVE: return "a primitive";
        case TK_STRUCT: return "a struct";
        default: return NULL;
      }
    }

    case TK_TYPEPARAMREF: return "a type parameter";
    case TK_UNIONTYPE: return "a union type";
    case TK_TUPLETYPE: return "a tuple type";
    default: return NULL;
  }
}

static ast_t* find_outside_nominal(ast_t* type, bool include_isect,
  bool skip_checked)
{
  if(type == NULL)
    return NULL;

  switch(ast_id(type))
  {
    case TK_TYPEALIASREF:
      if(skip_checked && ast_checkflag(type, AST_FLAG_ISECT_CHECKED))
        return NULL;
      return type;

    case TK_ISECTTYPE:
      if(include_isect)
      {
        if(skip_checked && ast_checkflag(type, AST_FLAG_ISECT_CHECKED))
          return NULL;
        return type;
      }
      // fallthrough
    case TK_UNIONTYPE:
    case TK_TUPLETYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        ast_t* found = find_outside_nominal(child, include_isect,
          skip_checked);

        if(found != NULL)
          return found;
      }

      return NULL;

    case TK_ARROW:
      return find_outside_nominal(ast_childidx(type, 1), include_isect,
        skip_checked);

    default:
      return NULL;
  }
}

// The first alias in `type` that isn't inside a nominal type or on the left
// side of a viewpoint, or NULL.
static ast_t* alias_outside_nominal(ast_t* type)
{
  return find_outside_nominal(type, false, false);
}

static ast_t* unchecked_alias_outside_nominal(ast_t* type)
{
  return find_outside_nominal(type, false, true);
}

static ast_t* alias_or_isect_outside_nominal(ast_t* type, bool skip_checked)
{
  return find_outside_nominal(type, true, skip_checked);
}

bool isect_has_alias_isect_or_arrow(ast_t* type)
{
  if(type == NULL)
    return false;

  switch(ast_id(type))
  {
    case TK_TYPEALIASREF:
    case TK_ISECTTYPE:
    case TK_ARROW:
      return true;

    default:
      break;
  }

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    if(isect_has_alias_isect_or_arrow(child))
      return true;
  }

  return false;
}

// forbidden_kind for a type before a viewpoint or capability override. A union
// can fold into one member that is a supertype of every other member once
// capabilities align (e.g., `(I2 iso | I1 ref)` -> `I1 val` when `I2 <: I1`).
// Returns NULL if such a member is a trait or interface, that member's kind if
// only a forbidden kind covers all members, or "a union type" otherwise.
static const char* forbidden_written_kind_impl(ast_t* member,
  alias_memo_t** seen, pass_opt_t* opt)
{
  ast_t* type = member;
  ast_t* owned = NULL;

  while(true)
  {
    while(ast_id(type) == TK_ARROW)
      type = ast_childidx(type, 1);

    if(ast_id(type) != TK_TYPEALIASREF)
      break;

    const void* ignored;

    if(alias_memo_get(*seen, type, &ignored))
    {
      ast_free_unattached(owned);
      return NULL;
    }

    alias_memo_add(seen, type, NULL);
    ast_t* unfolded = typealias_unfold_keep_isects(type);
    ast_free_unattached(owned);

    if(unfolded == NULL)
      return NULL;

    owned = unfolded;
    type = unfolded;
  }

  if(ast_id(type) != TK_UNIONTYPE)
  {
    const char* kind = forbidden_kind(type);
    ast_free_unattached(owned);
    return kind;
  }

  ast_t* members = type_union_members(type);
  ast_free_unattached(owned);
  ast_t* first = ast_child(members);
  ast_t* cand = first;
  const char* cand_kind = forbidden_written_kind_impl(first, seen, opt);

  // If any member can be a trait or interface, leave union folding to the
  // post-viewpoint check.
  if(cand_kind == NULL)
  {
    ast_free_unattached(members);
    return NULL;
  }

  for(ast_t* m = ast_sibling(first); m != NULL; m = ast_sibling(m))
  {
    const char* m_kind = forbidden_written_kind_impl(m, seen, opt);

    if(m_kind == NULL)
    {
      ast_free_unattached(members);
      return NULL;
    }

    if(is_subtype_ignore_cap(cand, m, NULL, opt))
    {
      cand = m;
      cand_kind = m_kind;
    }
  }

  bool covers_all = true;

  for(ast_t* m = first; covers_all && (m != NULL); m = ast_sibling(m))
    covers_all = (m == cand) || is_subtype_ignore_cap(m, cand, NULL, opt);

  const char* kind = covers_all ? cand_kind : "a union type";
  ast_free_unattached(members);
  return kind;
}

static const char* forbidden_written_kind(ast_t* member, pass_opt_t* opt)
{
  alias_memo_t* seen = NULL;
  const char* kind = forbidden_written_kind_impl(member, &seen, opt);
  alias_memo_free(seen);
  return kind;
}

// Appends the members of `isect` to `members`, with the members of nested
// intersections and of aliases to intersections in place of them.
static void collect_members(isect_check_t* check, ast_t* isect, ast_t* members,
  ast_t** last, alias_memo_t* seen)
{
  pass_opt_t* opt = check->opt;

  for(ast_t* child = ast_child(isect); child != NULL;
    child = ast_sibling(child))
  {
    ast_t* member = child;
    bool skipped = false;

    while(true)
    {
      if(ast_id(member) == TK_TYPEALIASREF)
      {
        const void* ignored;

        if(alias_memo_get(seen, member, &ignored))
        {
          skipped = true;
          break;
        }

        alias_memo_put(seen, member, NULL);
        ast_t* unfolded = typealias_unfold_keep_isects(member);

        if(unfolded == NULL)
        {
          skipped = true;
          break;
        }

        if(member != child)
          ast_free_unattached(member);

        member = unfolded;
      } else if((ast_id(member) == TK_ARROW) &&
        viewpoint_can_reduce_arrow(member)) {
        ast_t* reduced = typealias_view_keep_isects(member, opt);

        if(reduced == NULL)
          break;

        if(member != child)
          ast_free_unattached(member);

        member = reduced;

        if(ast_id(member) == TK_ARROW)
          break;
      } else if(ast_id(member) == TK_UNIONTYPE) {
        ast_t* to_fold = member;

        if(reify_has_any_arrow(member))
        {
          to_fold = ast_dup(member);
          typealias_reduce_all_arrows_keep_isects(&to_fold, false, opt);
        }

        // A member is a value, so `(C ref | C box)` is `C box` here.
        if(check->folder == NULL)
          check->folder = value_folder_make(opt);

        ast_t* folded = value_folder_fold(check->folder, to_fold);

        if(folded == to_fold)
        {
          if(to_fold != member)
            ast_free_unattached(to_fold);
          break;
        }

        if(to_fold != member)
          ast_free_unattached(to_fold);

        if(member != child)
          ast_free_unattached(member);

        member = folded;

        if(ast_id(member) == TK_UNIONTYPE)
          break;
      } else {
        break;
      }
    }

    if(skipped)
    {
      if(member != child)
        ast_free_unattached(member);
      continue;
    }

    if(ast_id(member) == TK_ISECTTYPE)
      collect_members(check, member, members, last, seen);
    else
      ast_list_append(members, last, member);

    if(member != child)
      ast_free_unattached(member);
  }
}

// Writes each view through `this->String ref` in `type` as `this->`. A lambda
// type gets that type argument to stand for the `this` around it (see the sugar
// pass), and it means the same.
static void restore_this_views(ast_t* type)
{
  if(ast_id(type) == TK_ARROW)
  {
    ast_t* left = ast_child(type);

    if((ast_id(left) == TK_ARROW) &&
      (ast_id(ast_child(left)) == TK_THISTYPE) &&
      is_literal(ast_childidx(left, 1), "String") &&
      (cap_single(ast_childidx(left, 1)) == TK_REF))
      ast_replace(&left, ast_dup(ast_child(left)));
  }

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
    restore_this_views(child);
}

// `advice` can be NULL.
static bool isect_error(isect_check_t* check, ast_t* isect, const char* fmt,
  ast_t* a, const char* text, const char* advice)
{
  if(check->at == NULL)
    return false;

  ast_t* shown = ast_dup(a);
  restore_this_views(shown);
  errorframe_t frame = NULL;
  ast_error_frame(&frame, check->at, fmt,
    ast_print_type(shown, check->opt->strtab), text);
  ast_free_unattached(shown);

  if(check->at != isect)
    ast_error_frame(&frame, isect, "the intersection type is here");

  if(advice != NULL)
    ast_error_frame(&frame, check->at, "%s", advice);

  errorframe_report(&frame, check->opt->check.errors);
  return false;
}

// Whether the type arguments of `ref`, a nominal type or an alias reference,
// fit their constraints. With `this_can_be_ref`, any `{val, box}`-restricted
// `this` binding (own in a primitive or enclosing from a primitive) can be a
// ref.
static bool typeargs_fit(ast_t* ref, bool this_can_be_ref, pass_opt_t* opt)
{
  ast_t* typeparams = ast_childidx((ast_t*)ast_data(ref), 1);
  ast_t* typeargs = ast_childidx(ref, (ast_id(ref) == TK_NOMINAL) ? 2 : 1);
  bool saved = opt->check.in_isect_norm;
  opt->check.in_isect_norm = this_can_be_ref;
  bool ok = check_constraints(NULL, typeparams, typeargs, false, opt);
  opt->check.in_isect_norm = saved;
  return ok;
}

// Finds a type in `type`, a member of an intersection type with a
// `{val, box}`-restricted `this` binding, that has a type argument outside its
// constraint only if `this` is a ref. Returns NULL if there is none. An
// intersection type inside `type` is checked on its own.
static ast_t* fails_for_ref_this_rec(ast_t* type, astlist_t** seen,
  pass_opt_t* opt)
{
  if(ast_id(type) == TK_ISECTTYPE)
    return NULL;

  if(((ast_id(type) == TK_NOMINAL) || (ast_id(type) == TK_TYPEALIASREF)) &&
    typeargs_fit(type, false, opt) && !typeargs_fit(type, true, opt))
    return type;

  if(ast_id(type) == TK_NOMINAL)
  {
    ast_t* def = (ast_t*)ast_data(type);

    if(viewpoint_entity_has_this_never_ref(def) &&
      (astlist_find(*seen, def) == NULL))
    {
      *seen = astlist_push(*seen, def);
      ast_t* found = fails_for_ref_this_rec(ast_childidx(def, 1), seen, opt);

      if(found != NULL)
        return found;

      ast_t* members = ast_childidx(def, 4);

      for(ast_t* m = ast_child(members); m != NULL; m = ast_sibling(m))
      {
        if((ast_id(m) == TK_FUN) || (ast_id(m) == TK_BE) ||
          (ast_id(m) == TK_NEW))
        {
          found = fails_for_ref_this_rec(ast_childidx(m, 2), seen, opt);

          if(found != NULL)
            return found;

          found = fails_for_ref_this_rec(ast_childidx(m, 3), seen, opt);

          if(found != NULL)
            return found;

          found = fails_for_ref_this_rec(ast_childidx(m, 4), seen, opt);

          if(found != NULL)
            return found;
        }
      }
    }
  }

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    ast_t* found = fails_for_ref_this_rec(child, seen, opt);

    if(found != NULL)
      return found;
  }

  return NULL;
}

static ast_t* fails_for_ref_this(ast_t* type, pass_opt_t* opt)
{
  astlist_t* seen = NULL;
  ast_t* found = fails_for_ref_this_rec(type, &seen, opt);
  astlist_free(seen);
  return found;
}

static bool check_isect(isect_check_t* check, ast_t* isect)
{
  pass_opt_t* opt = check->opt;
  unfold_scope_begin();
  ast_t* members = ast_from(isect, TK_ISECTTYPE);
  ast_t* last = NULL;
  alias_memo_t* seen = alias_memo_create();
  bool saved_collect_isect = opt->check.in_isect_norm;
  opt->check.in_isect_norm = true;
  collect_members(check, isect, members, &last, seen);
  opt->check.in_isect_norm = saved_collect_isect;
  alias_memo_free(seen);

  bool ok = true;
  ast_t* first = ast_child(members);

  for(ast_t* m = first; ok && (m != NULL); m = ast_sibling(m))
  {
    const char* kind = (check->mode.rules == RULES_KINDS_BEFORE_VIEW) ?
      forbidden_written_kind(m, opt) : forbidden_kind(m);

    if(kind != NULL)
    {
      ok = isect_error(check, isect, "%s is %s, so it can't be a member of an "
        "intersection type: only traits and interfaces can", m, kind,
        (ast_id(m) == TK_TYPEPARAMREF) ? "combine the types in the "
          "constraint of a type parameter instead" : NULL);
      break;
    }

    // An intersection type is normalized for each capability of `this`,
    // including `ref` for `{val, box}`-restricted `this` bindings (own in a
    // primitive or enclosing from a primitive). So its members must be valid
    // with a ref.
    if(!check->skip_ref_this &&
      (viewpoint_contains_restricted_this(m, opt) ||
        viewpoint_entity_has_this_never_ref(opt->check.frame->type)))
    {
      ast_t* fails = fails_for_ref_this(m, opt);

      if((fails != NULL) &&
        ((check->at == NULL) || !guard_never_runs(check->at, fails, NULL, opt)))
      {
        ok = isect_error(check, isect, "%s can't be in an intersection type: "
          "its type argument is outside its constraint if %s is a ref", fails,
          "this", "in an intersection type, this can be a ref in a primitive "
          "too");
        break;
      }
    }

    if(check->mode.rules != RULES_ALL)
      continue;

    token_id caps[CAP_SPLIT_MAX];
    token_id ephs[CAP_SPLIT_MAX];
    int count = 0;
    bool saved_isect = opt->check.in_isect_norm;
    opt->check.in_isect_norm = true;

    if((ast_id(m) == TK_ARROW) &&
      !viewpoint_possible_caps(m, caps, ephs, &count, opt))
    {
      opt->check.in_isect_norm = saved_isect;
      ok = isect_error(check, isect, "%s can't be a member of an intersection "
        "type: its viewpoint can be tag, which can't read %s", m,
        ast_print_type(ast_childidx(m, 1), opt->strtab), NULL);
      break;
    }

    // Having the same capability is transitive, so comparing each member with
    // the first is enough.
    if((m != first) && !same_cap_eph(first, m, opt))
      ok = isect_error(check, isect, "%s and %s can't be members of the same "
        "intersection type: every member must have the same capability and "
        "ephemerality", first, ast_print_type(m, opt->strtab), NULL);

    opt->check.in_isect_norm = saved_isect;
  }

  ast_free_unattached(members);
  unfold_scope_end();
  return ok;
}

static rel_def_t* rel_map_lookup(isect_check_t* check, ast_t* def)
{
  if(!check->rel_map_inited)
    return NULL;

  rel_def_t key;
  memset(&key, 0, sizeof(key));
  key.def = def;
  size_t index = HASHMAP_UNKNOWN;
  return rel_map_get(&check->rel_map, &key, &index);
}

static rel_def_t* rel_ensure(isect_check_t* check, ast_t* def,
  rel_def_t*** list, size_t* count, size_t* cap)
{
  if(!check->rel_map_inited)
  {
    rel_map_init(&check->rel_map, 8);
    check->rel_map_inited = true;
  }

  rel_def_t key;
  memset(&key, 0, sizeof(key));
  key.def = def;
  size_t index = HASHMAP_UNKNOWN;
  rel_def_t* d = rel_map_get(&check->rel_map, &key, &index);

  if(d != NULL)
    return d;

  d = POOL_ALLOC(rel_def_t);
  memset(d, 0, sizeof(rel_def_t));
  d->def = def;
  ast_t* typeparams = ast_childidx(def, 1);

  if((typeparams != NULL) && (ast_id(typeparams) == TK_TYPEPARAMS))
  {
    d->param_count = ast_childcount(typeparams);

    if(d->param_count > 0)
    {
      size_t sz = d->param_count * sizeof(bool);
      d->modes[REL_TYPE].relevant = (bool*)ponyint_pool_alloc_size(sz);
      d->modes[REL_TYPE].param_under_arrow = (bool*)ponyint_pool_alloc_size(sz);
      d->modes[REL_TYPE].param_arrow_lhs = (bool*)ponyint_pool_alloc_size(sz);
      memset(d->modes[REL_TYPE].relevant, 0, sz);
      memset(d->modes[REL_TYPE].param_under_arrow, 0, sz);
      memset(d->modes[REL_TYPE].param_arrow_lhs, 0, sz);

      if(ast_id(def) == TK_TYPE)
      {
        d->modes[REL_CON].relevant = (bool*)ponyint_pool_alloc_size(sz);
        d->modes[REL_CON].param_under_arrow =
          (bool*)ponyint_pool_alloc_size(sz);
        d->modes[REL_CON].param_arrow_lhs = (bool*)ponyint_pool_alloc_size(sz);
        d->param_used = (bool*)ponyint_pool_alloc_size(sz);
        d->param_in_type = (bool*)ponyint_pool_alloc_size(sz);
        d->param_outside_nominal = (bool*)ponyint_pool_alloc_size(sz);
        memset(d->modes[REL_CON].relevant, 0, sz);
        memset(d->modes[REL_CON].param_under_arrow, 0, sz);
        memset(d->modes[REL_CON].param_arrow_lhs, 0, sz);
        memset(d->param_used, 0, sz);
        memset(d->param_in_type, 0, sz);
        memset(d->param_outside_nominal, 0, sz);
      }
    }
  }

  rel_map_putindex(&check->rel_map, d, index);

  if(*count == *cap)
  {
    size_t new_cap = (*cap == 0) ? 8 : (*cap * 2);
    *list = (*cap == 0) ?
      (rel_def_t**)ponyint_pool_alloc_size(new_cap * sizeof(rel_def_t*)) :
      (rel_def_t**)ponyint_pool_realloc_size(*cap * sizeof(rel_def_t*),
        new_cap * sizeof(rel_def_t*), *list);
    *cap = new_cap;
  }

  (*list)[(*count)++] = d;
  return d;
}

static void rel_discover_ast(isect_check_t* check, ast_t* node,
  rel_def_t*** list, size_t* count, size_t* cap)
{
  if(node == NULL)
    return;

  switch(ast_id(node))
  {
    case TK_TYPEALIASREF:
    {
      ast_t* target = (ast_t*)ast_data(node);

      if((target != NULL) && (ast_id(target) == TK_TYPE))
        rel_ensure(check, target, list, count, cap);
      break;
    }

    case TK_NOMINAL:
    {
      ast_t* target = (ast_t*)ast_data(node);

      if((target != NULL) && isects_checked_at_uses(target, check->opt))
        rel_ensure(check, target, list, count, cap);
      break;
    }

    default: {}
  }

  // Recurse into children even when `target` is already in `rel_map` so
  // aliases and alias-lambdas inside type arguments are always discovered.
  for(ast_t* c = ast_child(node); c != NULL; c = ast_sibling(c))
    rel_discover_ast(check, c, list, count, cap);
}

typedef struct rel_walk_ctx_t
{
  isect_check_t* check;
  rel_def_t* def;
  ast_t* typeparams;
  ast_t* m_typeparams;
  size_t m_count;
  bool* m_relevant;
  bool* m_arrow_lhs;
  size_t mode;
  bool* changed;
  bool* m_changed;
} rel_walk_ctx_t;

typedef struct rel_walk_state_t
{
  bool in_rel;
  bool under_arrow;
  bool in_arrow_lhs;
  bool in_nominal;
  bool mark_used;
  isect_amp_t amp;
} rel_walk_state_t;

static bool rel_walk_ast(rel_walk_ctx_t* ctx, ast_t* node,
  rel_walk_state_t st);

static rel_walk_state_t rel_ref_arg_state(rel_walk_state_t st, bool is_alias,
  bool con_ref, const rel_def_t* t, const rel_mode_t* tm, size_t idx,
  bool force_rel, bool* out_exposes_top)
{
  bool has_param = (t != NULL) && (idx < t->param_count);
  bool callee_rel = (tm != NULL) && has_param && tm->relevant[idx];
  bool callee_under_arrow = (tm != NULL) && has_param &&
    tm->param_under_arrow[idx];
  bool callee_arrow_lhs = (tm != NULL) && has_param &&
    tm->param_arrow_lhs[idx];
  rel_walk_state_t child = st;
  child.in_rel = force_rel || st.in_rel || callee_rel;
  child.mark_used = st.mark_used;

  if(con_ref)
  {
    bool arg_in_type = has_param && t->param_in_type[idx];
    bool arg_exposes_lhs = (t == NULL) || (has_param &&
      (t->param_outside_nominal[idx] ||
        t->modes[REL_TYPE].param_arrow_lhs[idx]));
    child.under_arrow = callee_under_arrow;
    child.in_arrow_lhs = (st.in_arrow_lhs && arg_exposes_lhs) ||
      callee_arrow_lhs;
    child.in_nominal = st.in_nominal || arg_in_type;
    child.amp = arg_in_type ? ISECT_AMP_TYPE : ISECT_AMP_CONSTRAINT;

    if(out_exposes_top != NULL)
      *out_exposes_top = false;
  } else {
    bool arg_out = is_alias &&
      ((t == NULL) || (has_param && t->param_outside_nominal[idx]));
    bool arg_exposes_top = arg_out || (is_alias && callee_arrow_lhs);
    child.under_arrow = (st.under_arrow && arg_exposes_top) ||
      callee_under_arrow;
    child.in_arrow_lhs = (st.in_arrow_lhs && arg_exposes_top) ||
      callee_arrow_lhs;
    child.in_nominal = st.in_nominal || !arg_out;
    child.amp = ISECT_AMP_TYPE;

    if(out_exposes_top != NULL)
      *out_exposes_top = arg_exposes_top;
  }

  return child;
}

static bool rel_propagate_ref(rel_walk_ctx_t* ctx, ast_t* node, bool is_alias,
  rel_walk_state_t st)
{
  ast_t* target = (ast_t*)ast_data(node);
  bool match = (target != NULL) && (is_alias ? (ast_id(target) == TK_TYPE) :
    isects_checked_at_uses(target, ctx->check->opt));
  rel_def_t* t = match ? rel_map_lookup(ctx->check, target) : NULL;
  rel_def_t* d = ctx->def;
  rel_mode_t* dm = &d->modes[ctx->mode];
  ast_t* args = ast_childidx(node, is_alias ? 1 : 2);
  bool con_ref = is_alias && (st.amp == ISECT_AMP_CONSTRAINT);
  const rel_mode_t* tm = (t != NULL) ?
    &t->modes[con_ref ? REL_CON : REL_TYPE] : NULL;

  if(tm != NULL)
  {
    if(tm->has_isect && !dm->has_isect)
    {
      dm->has_isect = true;
      *ctx->changed = true;
    }

    if(!con_ref && is_alias && t->has_top_isect && (ctx->mode == REL_TYPE) &&
      !st.in_nominal && !d->has_top_isect)
    {
      d->has_top_isect = true;
      *ctx->changed = true;
    }
  }

  bool top_isect = !con_ref && is_alias && (t != NULL) && t->has_top_isect;
  bool any_rhs_arg_top = false;
  bool any_lhs_arg_top = false;
  size_t j = 0;

  for(ast_t* arg = ast_child(args); arg != NULL; arg = ast_sibling(arg), j++)
  {
    bool arg_used = !is_alias || (t == NULL) ||
      (!con_ref && st.in_rel &&
        viewpoint_entity_has_restricted_this(ctx->check->opt)) ||
      ((j < t->param_count) && t->param_used[j]);

    if(!arg_used)
      continue;

    bool arg_exposes_top = false;
    rel_walk_state_t child = rel_ref_arg_state(st, is_alias, con_ref, t, tm, j,
      false, &arg_exposes_top);
    bool arg_top = rel_walk_ast(ctx, arg, child);

    if(arg_exposes_top && arg_top)
      top_isect = true;

    if(arg_top && (tm != NULL) && (j < t->param_count))
    {
      if(tm->param_under_arrow[j])
        any_rhs_arg_top = true;

      if(tm->param_arrow_lhs[j])
        any_lhs_arg_top = true;
    }
  }

  if((tm != NULL) && (any_rhs_arg_top || any_lhs_arg_top))
  {
    size_t k = 0;

    for(ast_t* arg = ast_child(args); (arg != NULL) && (k < t->param_count);
      arg = ast_sibling(arg), k++)
    {
      bool promote = (any_rhs_arg_top && tm->param_arrow_lhs[k]) ||
        (any_lhs_arg_top && tm->param_under_arrow[k]);

      if(!promote || st.in_rel || tm->relevant[k])
        continue;

      bool arg_used = !is_alias ||
        (!con_ref && viewpoint_entity_has_restricted_this(ctx->check->opt)) ||
        t->param_used[k];

      if(!arg_used)
        continue;

      rel_walk_state_t child = rel_ref_arg_state(st, is_alias, con_ref, t, tm,
        k, true, NULL);
      rel_walk_ast(ctx, arg, child);
    }
  }

  if(!con_ref && is_alias && top_isect && (ctx->mode == REL_TYPE) &&
    !st.in_nominal && !d->has_top_isect)
  {
    d->has_top_isect = true;
    *ctx->changed = true;
  }

  return !con_ref && is_alias && top_isect;
}

// Walks `node` updating `ctx->def`'s relevance summary, and returns whether
// `node` statically produces an intersection type outside any nominal type
// (reachable by an enclosing viewpoint).
static bool rel_walk_ast(rel_walk_ctx_t* ctx, ast_t* node,
  rel_walk_state_t st)
{
  if(node == NULL)
    return false;

  rel_def_t* d = ctx->def;
  rel_mode_t* dm = &d->modes[ctx->mode];
  bool top_isect = false;

  switch(ast_id(node))
  {
    case TK_ISECTTYPE:
      if(st.amp == ISECT_AMP_TYPE)
      {
        if(!dm->has_isect)
        {
          dm->has_isect = true;
          *ctx->changed = true;
        }

        if((ctx->mode == REL_TYPE) && !st.in_nominal && !d->has_top_isect)
        {
          d->has_top_isect = true;
          *ctx->changed = true;
        }

        st.in_rel = true;
        st.amp = ISECT_AMP_MEMBER;
        top_isect = true;
      } else if(st.amp == ISECT_AMP_MEMBER) {
        st.in_rel = true;
        top_isect = true;
      }
      break;

    case TK_TYPEPARAMREF:
    {
      size_t idx = ((ctx->typeparams != NULL) &&
        (ast_id(ctx->typeparams) == TK_TYPEPARAMS)) ?
        typealias_typeparam_index(ctx->typeparams, node) : SIZE_MAX;

      if(idx < d->param_count)
      {
        if(st.in_rel && (dm->relevant != NULL) && !dm->relevant[idx])
        {
          dm->relevant[idx] = true;
          *ctx->changed = true;
        }

        if(st.under_arrow && (dm->param_under_arrow != NULL) &&
          !dm->param_under_arrow[idx])
        {
          dm->param_under_arrow[idx] = true;
          *ctx->changed = true;
        }

        if(st.in_arrow_lhs && (dm->param_arrow_lhs != NULL) &&
          !dm->param_arrow_lhs[idx])
        {
          dm->param_arrow_lhs[idx] = true;
          *ctx->changed = true;
        }
      }

      if((st.in_rel || st.in_arrow_lhs) &&
        (ctx->m_typeparams != NULL) &&
        (ast_id(ctx->m_typeparams) == TK_TYPEPARAMS))
      {
        size_t m_idx = typealias_typeparam_index(ctx->m_typeparams, node);

        if(m_idx < ctx->m_count)
        {
          if(st.in_rel && !ctx->m_relevant[m_idx])
          {
            ctx->m_relevant[m_idx] = true;

            if(ctx->m_changed != NULL)
              *ctx->m_changed = true;
          }

          if(st.in_arrow_lhs && (ctx->m_arrow_lhs != NULL) &&
            !ctx->m_arrow_lhs[m_idx])
          {
            ctx->m_arrow_lhs[m_idx] = true;

            if(ctx->m_changed != NULL)
              *ctx->m_changed = true;
          }
        }
      }

      if(st.mark_used && (ctx->mode == REL_TYPE) && (idx < d->param_count) &&
        (d->param_used != NULL) && !d->param_used[idx])
      {
        d->param_used[idx] = true;
        *ctx->changed = true;
      }

      if((ctx->mode == REL_CON) && (st.amp != ISECT_AMP_CONSTRAINT) &&
        (idx < d->param_count) && (d->param_in_type != NULL) &&
        !d->param_in_type[idx])
      {
        d->param_in_type[idx] = true;
        *ctx->changed = true;
      }

      if((ctx->mode == REL_TYPE) && !st.in_nominal && (idx < d->param_count) &&
        (d->param_outside_nominal != NULL) && !d->param_outside_nominal[idx])
      {
        d->param_outside_nominal[idx] = true;
        *ctx->changed = true;
      }

      return false;
    }

    case TK_ARROW:
    {
      AST_GET_CHILDREN(node, left, right);
      bool active_arrow = (st.amp != ISECT_AMP_CONSTRAINT);
      rel_walk_state_t rhs = st;
      rhs.under_arrow = active_arrow;
      bool right_top = rel_walk_ast(ctx, right, rhs);

      rel_walk_state_t lhs = {st.in_rel || right_top, st.under_arrow,
        st.in_arrow_lhs || active_arrow, true, st.mark_used, ISECT_AMP_TYPE};
      bool left_top = rel_walk_ast(ctx, left, lhs);

      if(left_top && active_arrow)
      {
        if((ctx->mode == REL_TYPE) && !st.in_nominal && !d->has_top_isect)
        {
          d->has_top_isect = true;
          *ctx->changed = true;
        }

        rel_walk_state_t rhs_rel = rhs;
        rhs_rel.in_rel = true;
        rel_walk_ast(ctx, right, rhs_rel);
      }

      for(ast_t* mark = ast_sibling(right); mark != NULL;
        mark = ast_sibling(mark))
        rel_walk_ast(ctx, mark, lhs);

      return right_top || left_top;
    }

    case TK_TYPEALIASREF:
    case TK_NOMINAL:
      return rel_propagate_ref(ctx, node, ast_id(node) == TK_TYPEALIASREF, st);

    default: {}
  }

  for(ast_t* c = ast_child(node); c != NULL; c = ast_sibling(c))
  {
    if(rel_walk_ast(ctx, c, st))
      top_isect = true;
  }

  return top_isect;
}

static ast_t* alias_isect_body(ast_t* def)
{
  ast_t* written = program_alias_written_body(def);
  return (written != NULL) ? written : typealias_body(def);
}

static rel_def_t* relevance_for(isect_check_t* check, ast_t* def)
{
  rel_def_t* existing = rel_map_lookup(check, def);

  if(existing != NULL)
    return existing;

  rel_def_t** list = NULL;
  size_t count = 0;
  size_t cap = 0;
  rel_def_t* root = rel_ensure(check, def, &list, &count, &cap);

  for(size_t i = 0; i < count; i++)
  {
    ast_t* d = list[i]->def;

    if(ast_id(d) == TK_TYPE)
    {
      ast_t* body = alias_isect_body(d);

      if(body != NULL)
        rel_discover_ast(check, body, &list, &count, &cap);

      for(const alias_step_precheck_t* p = program_alias_step_prechecks(d);
        p != NULL; p = p->next)
      {
        rel_discover_ast(check, p->type, &list, &count, &cap);

        if(p->owned_temps != NULL)
          rel_discover_ast(check, p->owned_temps, &list, &count, &cap);
      }
    } else {
      for(ast_t* m = ast_child(ast_childidx(d, 4)); m != NULL;
        m = ast_sibling(m))
      {
        AST_GET_CHILDREN(m, m_cap, m_id, m_typeparams, params, result);
        rel_discover_ast(check, m_typeparams, &list, &count, &cap);
        rel_discover_ast(check, params, &list, &count, &cap);
        rel_discover_ast(check, result, &list, &count, &cap);
      }

      for(const alias_step_precheck_t* p = program_alias_step_prechecks(d);
        p != NULL; p = p->next)
      {
        rel_discover_ast(check, p->type, &list, &count, &cap);

        if(p->owned_temps != NULL)
          rel_discover_ast(check, p->owned_temps, &list, &count, &cap);
      }
    }
  }

  bool changed = true;

  while(changed)
  {
    changed = false;

    for(size_t i = count; i-- > 0; )
    {
      rel_def_t* rd = list[i];
      ast_t* d = rd->def;
      ast_t* typeparams = ast_childidx(d, 1);

      if(ast_id(d) == TK_TYPE)
      {
        ast_t* body = alias_isect_body(d);

        if(body != NULL)
        {
          rel_walk_ctx_t ctx = {check, rd, typeparams, NULL, 0, NULL, NULL,
            REL_TYPE, &changed, NULL};
          rel_walk_state_t type_st = {false, false, false, false, true,
            ISECT_AMP_TYPE};
          rel_walk_ast(&ctx, body, type_st);

          ctx.mode = REL_CON;
          rel_walk_state_t con_st = {false, false, false, false, false,
            ISECT_AMP_CONSTRAINT};
          rel_walk_ast(&ctx, body, con_st);
        }

        for(const alias_step_precheck_t* p = program_alias_step_prechecks(d);
          p != NULL; p = p->next)
        {
          bool only_in_nominal =
            (alias_paths_without(p->paths, ALIAS_PATH_NOMINAL) == 0);
          bool enters_type = alias_paths_enter_type(p->paths);
          rel_walk_ctx_t ctx = {check, rd, typeparams, NULL, 0, NULL, NULL,
            REL_TYPE, &changed, NULL};
          rel_walk_state_t type_st = {false, false, false, only_in_nominal,
            true, ISECT_AMP_TYPE};
          rel_walk_ast(&ctx, p->type, type_st);

          if(p->owned_temps != NULL)
          {
            rel_walk_state_t tp_st = {true, false, true, true, true,
              ISECT_AMP_CONSTRAINT};
            rel_walk_ast(&ctx, p->owned_temps, tp_st);
          }

          ctx.mode = REL_CON;
          rel_walk_state_t con_st = {false, false, false, only_in_nominal,
            false, enters_type ? ISECT_AMP_TYPE : ISECT_AMP_CONSTRAINT};
          rel_walk_ast(&ctx, p->type, con_st);

          if(p->owned_temps != NULL)
          {
            rel_walk_state_t tp_con_st = {true, false, true, true, false,
              ISECT_AMP_CONSTRAINT};
            rel_walk_ast(&ctx, p->owned_temps, tp_con_st);
          }
        }
      } else {
        const alias_step_precheck_t* step_prechecks =
          program_alias_step_prechecks(d);
        ast_t* first_m = ast_child(ast_childidx(d, 4));

        for(ast_t* m = first_m; m != NULL; m = ast_sibling(m))
        {
          AST_GET_CHILDREN(m, m_cap, m_id, m_typeparams, params, result);
          size_t m_count = (ast_id(m_typeparams) == TK_TYPEPARAMS) ?
            ast_childcount(m_typeparams) : 0;
          bool* m_relevant = NULL;
          bool* m_done = NULL;
          bool* m_arrow_lhs = NULL;
          bool* m_lhs_done = NULL;

          if(m_count > 0)
          {
            size_t m_sz = m_count * sizeof(bool);
            m_relevant = (bool*)ponyint_pool_alloc_size(m_sz);
            m_done = (bool*)ponyint_pool_alloc_size(m_sz);
            m_arrow_lhs = (bool*)ponyint_pool_alloc_size(m_sz);
            m_lhs_done = (bool*)ponyint_pool_alloc_size(m_sz);
            memset(m_relevant, 0, m_sz);
            memset(m_done, 0, m_sz);
            memset(m_arrow_lhs, 0, m_sz);
            memset(m_lhs_done, 0, m_sz);
          }

          rel_walk_ctx_t ctx = {check, rd, typeparams, m_typeparams, m_count,
            m_relevant, m_arrow_lhs, REL_TYPE, &changed, NULL};
          rel_walk_state_t type_st = {false, false, false, false, false,
            ISECT_AMP_TYPE};
          rel_walk_state_t con_st = {false, false, false, false, false,
            ISECT_AMP_CONSTRAINT};

          if(m_count > 0)
          {
            for(ast_t* tp = ast_child(m_typeparams); tp != NULL;
              tp = ast_sibling(tp))
            {
              AST_GET_CHILDREN(tp, tp_id, constraint, defarg);
              rel_walk_ast(&ctx, constraint, con_st);
              rel_walk_ast(&ctx, defarg, type_st);
            }
          }

          rel_walk_ast(&ctx, params, type_st);
          rel_walk_ast(&ctx, result, type_st);

          for(const alias_step_precheck_t* p = step_prechecks;
            p != NULL; p = p->next)
          {
            if((p->method == m) || ((p->method == NULL) && (m == first_m)))
            {
              bool enters_type = alias_paths_enter_type(p->paths);
              rel_walk_ast(&ctx, p->type,
                (p->in_constraint && !enters_type) ? con_st : type_st);

              if(p->owned_temps != NULL)
              {
                rel_walk_state_t tp_st = {true, false, true, true, false,
                  ISECT_AMP_CONSTRAINT};
                rel_walk_ast(&ctx, p->owned_temps, tp_st);
              }
            }
          }

          if(m_count > 0)
          {
            bool m_changed = true;
            ctx.m_changed = &m_changed;
            rel_walk_state_t rel_con_st = {true, false, false, false, false,
              ISECT_AMP_CONSTRAINT};
            rel_walk_state_t lhs_con_st = {false, false, true, false, false,
              ISECT_AMP_CONSTRAINT};

            while(m_changed)
            {
              m_changed = false;
              size_t k = 0;

              for(ast_t* tp = ast_child(m_typeparams); tp != NULL;
                tp = ast_sibling(tp), k++)
              {
                if(m_relevant[k] && !m_done[k])
                {
                  m_done[k] = true;
                  rel_walk_ast(&ctx, ast_childidx(tp, 1), rel_con_st);
                }

                if(m_arrow_lhs[k] && !m_lhs_done[k])
                {
                  m_lhs_done[k] = true;
                  rel_walk_ast(&ctx, ast_childidx(tp, 1), lhs_con_st);
                }
              }
            }

            size_t m_sz = m_count * sizeof(bool);
            ponyint_pool_free_size(m_sz, m_relevant);
            ponyint_pool_free_size(m_sz, m_done);
            ponyint_pool_free_size(m_sz, m_arrow_lhs);
            ponyint_pool_free_size(m_sz, m_lhs_done);
          }
        }
      }
    }
  }

  if(cap > 0)
    ponyint_pool_free_size(cap * sizeof(rel_def_t*), list);

  return root;
}

static bool typeargs_can_have_isect(isect_check_t* check, ast_t* node)
{
  if(node == NULL)
    return false;

  switch(ast_id(node))
  {
    case TK_ISECTTYPE:
      return true;

    case TK_TYPEALIASREF:
    {
      ast_t* target = (ast_t*)ast_data(node);

      if((target != NULL) && (ast_id(target) == TK_TYPE) &&
        relevance_for(check, target)->modes[REL_TYPE].has_isect)
        return true;
      break;
    }

    case TK_NOMINAL:
    {
      ast_t* target = (ast_t*)ast_data(node);

      if((target != NULL) && isects_checked_at_uses(target, check->opt) &&
        relevance_for(check, target)->modes[REL_TYPE].has_isect)
        return true;
      break;
    }

    default: {}
  }

  for(ast_t* c = ast_child(node); c != NULL; c = ast_sibling(c))
  {
    if(typeargs_can_have_isect(check, c))
      return true;
  }

  return false;
}

// Returns whether `node` can expose an intersection type outside any nominal
// type (reachable by a viewpoint on either its right or left side).
static bool typearg_has_top_isect(isect_check_t* check, ast_t* node)
{
  if(node == NULL)
    return false;

  switch(ast_id(node))
  {
    case TK_ISECTTYPE:
      return true;

    case TK_NOMINAL:
      return false;

    case TK_TYPEALIASREF:
    {
      ast_t* target = (ast_t*)ast_data(node);

      if((target == NULL) || (ast_id(target) != TK_TYPE))
        return true;

      rel_def_t* rel = relevance_for(check, target);

      if(rel->has_top_isect)
        return true;

      ast_t* args = ast_childidx(node, 1);
      size_t j = 0;

      for(ast_t* arg = ast_child(args);
        (arg != NULL) && (j < rel->param_count);
        arg = ast_sibling(arg), j++)
      {
        if((rel->param_outside_nominal[j] ||
            rel->modes[REL_TYPE].param_arrow_lhs[j]) &&
          typearg_has_top_isect(check, arg))
          return true;
      }

      return false;
    }

    case TK_ARROW:
    {
      AST_GET_CHILDREN(node, left, right);
      return typearg_has_top_isect(check, left) ||
        typearg_has_top_isect(check, right);
    }

    case TK_UNIONTYPE:
    case TK_TUPLETYPE:
    case TK_TYPEARGS:
      for(ast_t* c = ast_child(node); c != NULL; c = ast_sibling(c))
      {
        if(typearg_has_top_isect(check, c))
          return true;
      }
      return false;

    default:
      return false;
  }
}

#define ACTIVE_PARAM_STACK_CAP 16

// Computes which parameters of `rel` are active for this instantiation's
// `typeargs`, writing `rel->param_count` booleans into `active`. Returns
// whether any parameter under an arrow or on an arrow's left side received a
// type argument with a top-level intersection.
static bool compute_active_params(isect_check_t* check, rel_def_t* rel,
  ast_t* typeargs, bool* active)
{
  const rel_mode_t* rm = &rel->modes[REL_TYPE];
  size_t n = rel->param_count;

  if(n == 0)
    return false;

  bool arg_top_buf[ACTIVE_PARAM_STACK_CAP];
  bool* arg_top = (n <= ACTIVE_PARAM_STACK_CAP) ? arg_top_buf :
    (bool*)ponyint_pool_alloc_size(n * sizeof(bool));
  bool any_rhs_top = false;
  bool any_lhs_top = false;
  size_t i = 0;

  for(ast_t* arg = ast_child(typeargs); (arg != NULL) && (i < n);
    arg = ast_sibling(arg), i++)
  {
    bool check_top = rm->param_under_arrow[i] || rm->param_arrow_lhs[i];
    arg_top[i] = check_top && typearg_has_top_isect(check, arg);

    if(rm->param_under_arrow[i] && arg_top[i])
      any_rhs_top = true;

    if(rm->param_arrow_lhs[i] && arg_top[i])
      any_lhs_top = true;
  }

  for(; i < n; i++)
    arg_top[i] = false;

  for(size_t k = 0; k < n; k++)
  {
    active[k] = rm->relevant[k] ||
      (rm->param_under_arrow[k] && (any_lhs_top || arg_top[k])) ||
      (rm->param_arrow_lhs[k] && (any_rhs_top || arg_top[k]));
  }

  if(n > ACTIVE_PARAM_STACK_CAP)
    ponyint_pool_free_size(n * sizeof(bool), arg_top);

  return any_rhs_top || any_lhs_top;
}

#define FRESH_TP_CONSTRUCTABLE 1U
#define FRESH_TP_CONSTRUCTABLE_CON 2U
#define FRESH_TP_FLAGS_READY 4U

typedef struct fresh_tp_t
{
  ast_t* tp;
  uint8_t flags;
} fresh_tp_t;

static size_t fresh_tp_hash(fresh_tp_t* e)
{
  return ponyint_hash_ptr(e->tp);
}

static bool fresh_tp_cmp(fresh_tp_t* a, fresh_tp_t* b)
{
  return a->tp == b->tp;
}

static void fresh_tp_free(fresh_tp_t* e)
{
  POOL_FREE(fresh_tp_t, e);
}

DECLARE_HASHMAP(fresh_tp_map, fresh_tp_map_t, fresh_tp_t);
DEFINE_HASHMAP(fresh_tp_map, fresh_tp_map_t, fresh_tp_t, fresh_tp_hash,
  fresh_tp_cmp, fresh_tp_free);

typedef struct lambda_state_t
{
  ast_t* def;
  rel_def_t* rel;
  ast_t* typeargs;
  const bool* active;
  ast_t** fresh_tps;
  uint8_t* fresh_flags;
  size_t fresh_count;
  size_t key_nodes;
  size_t hash;

  // True on heap entries (owns `typeargs` with TK_NONE placeholders for
  // inactive slots, or TK_NONE when no slot is active); false on stack lookup
  // keys (borrows unprojected `typeargs` and `active`).
  bool projected;

  // Used in `checked_roots` to record a cutoff hit with no definite error.
  bool overflow;
  struct lambda_state_t* next;
} lambda_state_t;

typedef struct alpha_hash_env_t
{
  ast_t** fresh_tps;
  size_t fresh_count;
  const type_tree_hook_t* self;
} alpha_hash_env_t;

typedef struct alpha_same_env_t
{
  const lambda_state_t* a;
  const lambda_state_t* b;
  const type_tree_hook_t* self;
} alpha_same_env_t;

static size_t find_fresh_index(ast_t* const* fresh_tps, size_t fresh_count,
  ast_t* tp)
{
  for(size_t i = 0; i < fresh_count; i++)
  {
    if(fresh_tps[i] == tp)
      return i;
  }

  return SIZE_MAX;
}

static bool alpha_hash_ref(ast_t* ref, size_t* result, void* env)
{
  alpha_hash_env_t* e = (alpha_hash_env_t*)env;
  size_t idx = find_fresh_index(e->fresh_tps, e->fresh_count,
    (ast_t*)ast_data(ref));

  if(idx == SIZE_MAX)
    return false;

  ast_t* cap_node = ast_childidx(ref, 1);
  size_t h = ponyint_hash_size(idx + 1);

  if((cap_node != NULL) && ast_checkflag(cap_node, AST_FLAG_WRITTEN_CAP))
    h ^= 0x9e3779b9U;

  // Skip child 0 (the parameter name); hash cap (with cap_series) and eph.
  for(ast_t* c = ast_sibling(ast_child(ref)); c != NULL; c = ast_sibling(c))
    h = (h * 31) + type_tree_hash_hooked(c, e->self);

  *result = h;
  return true;
}

static bool alpha_same_ref(ast_t* a, ast_t* b, bool* result, void* env)
{
  alpha_same_env_t* e = (alpha_same_env_t*)env;
  size_t ia = find_fresh_index(e->a->fresh_tps, e->a->fresh_count,
    (ast_t*)ast_data(a));
  size_t ib = find_fresh_index(e->b->fresh_tps, e->b->fresh_count,
    (ast_t*)ast_data(b));

  if((ia == SIZE_MAX) && (ib == SIZE_MAX))
    return false;

  if((ia == SIZE_MAX) || (ib == SIZE_MAX) || (ia != ib))
  {
    *result = false;
    return true;
  }

  ast_t* cap_a = ast_childidx(a, 1);
  ast_t* cap_b = ast_childidx(b, 1);

  if(((cap_a != NULL) && ast_checkflag(cap_a, AST_FLAG_WRITTEN_CAP)) !=
    ((cap_b != NULL) && ast_checkflag(cap_b, AST_FLAG_WRITTEN_CAP)))
  {
    *result = false;
    return true;
  }

  ast_t* ca = ast_sibling(ast_child(a));
  ast_t* cb = ast_sibling(ast_child(b));

  while((ca != NULL) && (cb != NULL))
  {
    if(!type_same_tree_hooked(ca, cb, e->self))
    {
      *result = false;
      return true;
    }

    ca = ast_sibling(ca);
    cb = ast_sibling(cb);
  }

  *result = (ca == NULL) && (cb == NULL);
  return true;
}

static ast_t* next_slot_arg(const lambda_state_t* s, ast_t** argp, size_t idx)
{
  if(*argp == NULL)
    return NULL;

  ast_t* cur = *argp;
  *argp = ast_sibling(cur);

  if(s->projected)
    return (ast_id(cur) == TK_NONE) ? NULL : cur;

  return s->active[idx] ? cur : NULL;
}

static size_t lambda_state_hash(lambda_state_t* s)
{
  return s->hash;
}

static bool lambda_state_cmp(lambda_state_t* a, lambda_state_t* b)
{
  if((a->hash != b->hash) || (a->def != b->def) ||
    (a->fresh_count != b->fresh_count))
    return false;

  type_tree_hook_t hook = {alpha_same_ref, NULL, NULL};
  alpha_same_env_t env = {a, b, &hook};
  hook.env = &env;
  const type_tree_hook_t* active_hook = (a->fresh_count > 0) ? &hook : NULL;

  ast_t* cur_a = ast_child(a->typeargs);
  ast_t* cur_b = ast_child(b->typeargs);
  size_t n = a->rel->param_count;

  for(size_t i = 0; i < n; i++)
  {
    ast_t* arg_a = next_slot_arg(a, &cur_a, i);
    ast_t* arg_b = next_slot_arg(b, &cur_b, i);

    if((arg_a == NULL) != (arg_b == NULL))
      return false;

    if((arg_a != NULL) && !type_same_tree_hooked(arg_a, arg_b, active_hook))
      return false;
  }

  for(size_t k = 0; k < a->fresh_count; k++)
  {
    if((a->fresh_flags[k] != b->fresh_flags[k]) ||
      !type_same_tree_hooked(ast_childidx(a->fresh_tps[k], 1),
        ast_childidx(b->fresh_tps[k], 1), active_hook))
      return false;
  }

  return true;
}

static void lambda_state_free(lambda_state_t* s)
{
  pony_assert(s->projected);
  ast_free_unattached(s->typeargs);

  if(s->fresh_count > 0)
  {
    ponyint_pool_free_size(s->fresh_count * sizeof(ast_t*), s->fresh_tps);
    ponyint_pool_free_size(s->fresh_count * sizeof(uint8_t), s->fresh_flags);
  }

  POOL_FREE(lambda_state_t, s);
}

DECLARE_HASHMAP(lambda_state_map, lambda_state_map_t, lambda_state_t);
DEFINE_HASHMAP(lambda_state_map, lambda_state_map_t, lambda_state_t,
  lambda_state_hash, lambda_state_cmp, lambda_state_free);

typedef struct walk_item_t
{
  ast_t* owned;
  ast_t* type;
  walk_mode_t mode;
  isect_amp_t amp;
  struct walk_item_t* next;
} walk_item_t;

typedef struct walk_queue_t
{
  alias_memo_t* (*walked)[ISECT_AMP_MEANINGS][2][2];
  walk_item_t* work_head;
  walk_item_t* work_tail;
  walk_item_t* view_head;
  walk_item_t* view_tail;
} walk_queue_t;

struct lambda_bfs_t
{
  lambda_state_map_t visited;
  alias_memo_t* walked[RULES_COUNT][ISECT_AMP_MEANINGS][2][2];
  fresh_tp_map_t fresh_tps;
  size_t level;
  size_t total_states;
  size_t expanded_key_nodes;
  size_t root_key_nodes;
  lambda_state_t* next_head;
  lambda_state_t* next_tail;
  size_t next_count;
  size_t next_key_nodes;
  bool next_level_overflow;
};

static bool walk_drain(isect_check_t* check, walk_queue_t* q);
static bool walk_alias_lambda(isect_check_t* check, ast_t* type);

static void free_walked_table(
  alias_memo_t* walked[RULES_COUNT][ISECT_AMP_MEANINGS][2][2])
{
  for(int r = 0; r < RULES_COUNT; r++)
  {
    for(int a = 0; a < ISECT_AMP_MEANINGS; a++)
    {
      for(int s = 0; s < 2; s++)
      {
        for(int w = 0; w < 2; w++)
          alias_memo_free(walked[r][a][s][w]);
      }
    }
  }
}

static fresh_tp_t* fresh_tp_lookup(lambda_bfs_t* bfs, ast_t* tp)
{
  if((tp == NULL) || (fresh_tp_map_size(&bfs->fresh_tps) == 0))
    return NULL;

  fresh_tp_t key = {tp, 0};
  size_t index = HASHMAP_UNKNOWN;
  return fresh_tp_map_get(&bfs->fresh_tps, &key, &index);
}

static bool collect_key_nodes(lambda_bfs_t* bfs, ast_t* node,
  ast_t*** tmp_tps, size_t* tmp_count, size_t* tmp_cap, size_t* key_nodes,
  size_t node_cap)
{
  if(node == NULL)
    return true;

  if(++(*key_nodes) > node_cap)
    return false;

  if(ast_id(node) == TK_TYPEPARAMREF)
  {
    ast_t* tp = (ast_t*)ast_data(node);

    if((fresh_tp_lookup(bfs, tp) != NULL) &&
      (find_fresh_index(*tmp_tps, *tmp_count, tp) == SIZE_MAX))
    {
      if(*tmp_count == *tmp_cap)
      {
        size_t new_cap = (*tmp_cap == 0) ? 4 : (*tmp_cap * 2);
        *tmp_tps = (*tmp_cap == 0) ?
          (ast_t**)ponyint_pool_alloc_size(new_cap * sizeof(ast_t*)) :
          (ast_t**)ponyint_pool_realloc_size(*tmp_cap * sizeof(ast_t*),
            new_cap * sizeof(ast_t*), *tmp_tps);
        *tmp_cap = new_cap;
      }

      (*tmp_tps)[(*tmp_count)++] = tp;
    }
  }

  for(ast_t* c = ast_child(node); c != NULL; c = ast_sibling(c))
  {
    if(!collect_key_nodes(bfs, c, tmp_tps, tmp_count, tmp_cap, key_nodes,
      node_cap))
      return false;
  }

  return true;
}

static size_t compute_state_hash(ast_t* def, rel_def_t* rel,
  ast_t* raw_typeargs, const bool* active, ast_t** fresh_tps,
  const uint8_t* fresh_flags, size_t fresh_count)
{
  type_tree_hook_t hook = {NULL, alpha_hash_ref, NULL};
  alpha_hash_env_t env = {fresh_tps, fresh_count, &hook};
  hook.env = &env;
  const type_tree_hook_t* active_hook = (fresh_count > 0) ? &hook : NULL;

  size_t h = ponyint_hash_ptr(def);
  size_t i = 0;

  for(ast_t* arg = ast_child(raw_typeargs);
    (arg != NULL) && (i < rel->param_count);
    arg = ast_sibling(arg), i++)
  {
    h = (h * 31) + (active[i] ? type_tree_hash_hooked(arg, active_hook) : 0);
  }

  for(; i < rel->param_count; i++)
    h = (h * 31);

  h = (h * 31) + ponyint_hash_size(fresh_count);

  for(size_t k = 0; k < fresh_count; k++)
  {
    ast_t* con = ast_childidx(fresh_tps[k], 1);
    h = (h * 31) + ponyint_hash_size(fresh_flags[k]);
    h = (h * 31) + type_tree_hash_hooked(con, active_hook);
  }

  return h;
}

static ast_t* build_projected_typeargs(ast_t* typeargs, rel_def_t* rel,
  const bool* active)
{
  bool any = false;

  for(size_t k = 0; k < rel->param_count; k++)
  {
    if(active[k])
    {
      any = true;
      break;
    }
  }

  if(!any)
    return ast_from(typeargs, TK_NONE);

  ast_t* out = ast_from(typeargs, TK_TYPEARGS);
  ast_t* last = NULL;
  size_t i = 0;

  for(ast_t* arg = ast_child(typeargs);
    (arg != NULL) && (i < rel->param_count);
    arg = ast_sibling(arg), i++)
  {
    ast_list_append(out, &last,
      active[i] ? ast_dup(arg) : ast_from(arg, TK_NONE));
  }

  return out;
}

static void build_active_reify_lists(ast_t* typeparams, ast_t* state_typeargs,
  ast_t** out_params, ast_t** out_args)
{
  if((ast_id(typeparams) != TK_TYPEPARAMS) ||
    (ast_id(state_typeargs) != TK_TYPEARGS))
  {
    *out_params = ast_from(typeparams, TK_NONE);
    *out_args = ast_from(state_typeargs, TK_NONE);
    return;
  }

  ast_t* p_out = NULL;
  ast_t* p_last = NULL;
  ast_t* a_out = NULL;
  ast_t* a_last = NULL;
  ast_t* tp = ast_child(typeparams);
  ast_t* arg = ast_child(state_typeargs);

  for(; (tp != NULL) && (arg != NULL);
    tp = ast_sibling(tp), arg = ast_sibling(arg))
  {
    if(ast_id(arg) == TK_NONE)
      continue;

    if(p_out == NULL)
    {
      p_out = ast_from(typeparams, TK_TYPEPARAMS);
      a_out = ast_from(state_typeargs, TK_TYPEARGS);
    }

    ast_t* dup = ast_dup(tp);
    // Preserve the original typeparam identity so reify matches references
    // to `tp`.
    ast_setdata(dup, (ast_data(tp) != NULL) ? ast_data(tp) : tp);
    ast_list_append(p_out, &p_last, dup);
    ast_list_append(a_out, &a_last, ast_dup(arg));
  }

  *out_params = (p_out != NULL) ? p_out : ast_from(typeparams, TK_NONE);
  *out_args = (a_out != NULL) ? a_out : ast_from(state_typeargs, TK_NONE);
}

// Reduces arrows only in active type arguments (leaving inactive slots as
// TK_NONE placeholders). Returns NULL if no active argument has an arrow.
static ast_t* reduce_active_typeargs(ast_t* typeargs, rel_def_t* rel,
  const bool* active, pass_opt_t* opt)
{
  bool any = false;
  size_t i = 0;

  for(ast_t* arg = ast_child(typeargs);
    (arg != NULL) && (i < rel->param_count);
    arg = ast_sibling(arg), i++)
  {
    if(active[i] && reify_has_any_arrow(arg))
    {
      any = true;
      break;
    }
  }

  if(!any)
    return NULL;

  ast_t* out = ast_from(typeargs, TK_TYPEARGS);
  ast_t* last = NULL;
  bool saved_isect = opt->check.in_isect_norm;
  opt->check.in_isect_norm = true;
  i = 0;

  for(ast_t* arg = ast_child(typeargs);
    (arg != NULL) && (i < rel->param_count);
    arg = ast_sibling(arg), i++)
  {
    if(active[i])
    {
      ast_t* copy = ast_dup(arg);

      if(reify_has_any_arrow(copy))
        typealias_reduce_all_arrows_keep_isects(&copy, true, opt);

      ast_list_append(out, &last, copy);
    } else {
      ast_list_append(out, &last, ast_from(arg, TK_NONE));
    }
  }

  opt->check.in_isect_norm = saved_isect;
  return out;
}

static void bfs_enqueue(lambda_bfs_t* bfs, ast_t* def, rel_def_t* rel,
  ast_t* typeargs, const bool* active, bool already_reduced, pass_opt_t* opt)
{
  if((bfs->level > 0) && bfs->next_level_overflow)
    return;

  ast_t* reduced = already_reduced ? NULL :
    reduce_active_typeargs(typeargs, rel, active, opt);

  if(reduced != NULL)
    typeargs = reduced;

  // Allow revisiting the root state even if its written type arguments exceed
  // ISECT_LAMBDA_MAX_STATE_KEY_NODES, while aborting growing states early.
  size_t state_node_cap = (bfs->level == 0) ? SIZE_MAX :
    ((bfs->root_key_nodes > ISECT_LAMBDA_MAX_STATE_KEY_NODES) ?
      bfs->root_key_nodes : ISECT_LAMBDA_MAX_STATE_KEY_NODES);

  ast_t** tmp_tps = NULL;
  size_t tmp_count = 0;
  size_t tmp_cap = 0;
  size_t key_nodes = 0;
  bool fits = true;
  size_t i = 0;

  for(ast_t* arg = ast_child(typeargs);
    fits && (arg != NULL) && (i < rel->param_count);
    arg = ast_sibling(arg), i++)
  {
    if(active[i])
    {
      fits = collect_key_nodes(bfs, arg, &tmp_tps, &tmp_count, &tmp_cap,
        &key_nodes, state_node_cap);
    }
  }

  for(size_t k = 0; fits && (k < tmp_count); k++)
  {
    fits = collect_key_nodes(bfs, ast_childidx(tmp_tps[k], 1), &tmp_tps,
      &tmp_count, &tmp_cap, &key_nodes, state_node_cap);
  }

  if(!fits)
  {
    if(tmp_cap > 0)
      ponyint_pool_free_size(tmp_cap * sizeof(ast_t*), tmp_tps);

    ast_free_unattached(reduced);
    bfs->next_level_overflow = true;
    return;
  }

  uint8_t* tmp_flags = NULL;

  if(tmp_count > 0)
  {
    tmp_flags = (uint8_t*)ponyint_pool_alloc_size(tmp_count * sizeof(uint8_t));

    for(size_t k = 0; k < tmp_count; k++)
    {
      fresh_tp_t* entry = fresh_tp_lookup(bfs, tmp_tps[k]);
      pony_assert(entry != NULL);

      if((entry->flags & FRESH_TP_FLAGS_READY) == 0)
      {
        ast_t* con = ast_childidx(entry->tp, 1);
        entry->flags = (uint8_t)(FRESH_TP_FLAGS_READY |
          (is_constructable(entry->tp) ? FRESH_TP_CONSTRUCTABLE : 0U) |
          (is_constructable_constraint(con) ? FRESH_TP_CONSTRUCTABLE_CON : 0U));
      }

      tmp_flags[k] = (uint8_t)(entry->flags & ~FRESH_TP_FLAGS_READY);
    }
  }

  lambda_state_t key;
  memset(&key, 0, sizeof(lambda_state_t));
  key.def = def;
  key.rel = rel;
  key.typeargs = typeargs;
  key.active = active;
  key.fresh_tps = tmp_tps;
  key.fresh_flags = tmp_flags;
  key.fresh_count = tmp_count;
  key.key_nodes = key_nodes;
  key.projected = false;
  key.hash = compute_state_hash(def, rel, typeargs, active, tmp_tps, tmp_flags,
    tmp_count);

  size_t index = HASHMAP_UNKNOWN;

  if(lambda_state_map_get(&bfs->visited, &key, &index) != NULL)
  {
    if(tmp_count > 0)
      ponyint_pool_free_size(tmp_count * sizeof(uint8_t), tmp_flags);

    if(tmp_cap > 0)
      ponyint_pool_free_size(tmp_cap * sizeof(ast_t*), tmp_tps);

    ast_free_unattached(reduced);
    return;
  }

  if((bfs->level > 0) &&
    ((bfs->total_states + bfs->next_count + 1 > ISECT_LAMBDA_MAX_STATES) ||
      (bfs->expanded_key_nodes + bfs->next_key_nodes + key_nodes >
        ISECT_LAMBDA_MAX_KEY_NODES)))
  {
    if(tmp_count > 0)
      ponyint_pool_free_size(tmp_count * sizeof(uint8_t), tmp_flags);

    if(tmp_cap > 0)
      ponyint_pool_free_size(tmp_cap * sizeof(ast_t*), tmp_tps);

    ast_free_unattached(reduced);
    bfs->next_level_overflow = true;
    return;
  }

  lambda_state_t* s = POOL_ALLOC(lambda_state_t);
  memset(s, 0, sizeof(lambda_state_t));
  s->def = def;
  s->rel = rel;
  // `reduced` already contains active args and TK_NONE placeholders for
  // inactive slots (from `reduce_active_typeargs`).
  s->typeargs = (reduced != NULL) ? reduced :
    build_projected_typeargs(typeargs, rel, active);
  s->fresh_count = tmp_count;
  s->fresh_flags = tmp_flags;
  s->key_nodes = key_nodes;
  s->hash = key.hash;
  s->projected = true;

  if(tmp_count > 0)
  {
    s->fresh_tps = (ast_t**)ponyint_pool_alloc_size(
      tmp_count * sizeof(ast_t*));
    memcpy(s->fresh_tps, tmp_tps, tmp_count * sizeof(ast_t*));
  }

  if(tmp_cap > 0)
    ponyint_pool_free_size(tmp_cap * sizeof(ast_t*), tmp_tps);

  lambda_state_map_putindex(&bfs->visited, s, index);

  if(bfs->next_tail == NULL)
    bfs->next_head = s;
  else
    bfs->next_tail->next = s;

  bfs->next_tail = s;
  bfs->next_count++;
  bfs->next_key_nodes += key_nodes;
}

// Moves `src->typeargs` into `check->checked_roots` when not already cached.
// Leaves `src` valid only for `bfs.visited` destruction.
static void steal_checked_root(isect_check_t* check, lambda_state_t* src,
  bool overflow)
{
  pony_assert(src->projected && (src->fresh_count == 0));

  if(check->checked_roots == NULL)
  {
    check->checked_roots = POOL_ALLOC(lambda_state_map_t);
    lambda_state_map_init(check->checked_roots, 16);
  }

  size_t index = HASHMAP_UNKNOWN;

  if(lambda_state_map_get(check->checked_roots, src, &index) != NULL)
    return;

  lambda_state_t* copy = POOL_ALLOC(lambda_state_t);
  memset(copy, 0, sizeof(lambda_state_t));
  copy->def = src->def;
  copy->rel = src->rel;
  copy->typeargs = src->typeargs;
  src->typeargs = NULL;
  copy->key_nodes = src->key_nodes;
  copy->hash = src->hash;
  copy->projected = true;
  copy->overflow = overflow;
  lambda_state_map_putindex(check->checked_roots, copy, index);
}

static void walk_enqueue(walk_item_t** head, walk_item_t** tail, ast_t* owned,
  ast_t* type, walk_mode_t mode, isect_amp_t amp)
{
  walk_item_t* item = POOL_ALLOC(walk_item_t);
  item->owned = owned;
  item->type = type;
  item->mode = mode;
  item->amp = amp;
  item->next = NULL;

  if(*tail == NULL)
    *head = item;
  else
    (*tail)->next = item;

  *tail = item;
}

static void enqueue_prechecks(isect_check_t* check, walk_queue_t* q,
  typealias_precheck_t* prechecks, bool skip_typeargs, isect_amp_t amp)
{
  if(prechecks == NULL)
    return;

  size_t skip = skip_typeargs ? 1 : 0;
  typealias_precheck_amp_t kind;
  bool only_in_nominal;
  ast_t* owned_temps = NULL;
  ast_t* type;

  while((type = typealias_precheck_pop(&prechecks, &kind,
    &only_in_nominal, &owned_temps)) != NULL)
  {
    if(skip_typeargs && only_in_nominal)
    {
      ast_free_unattached(type);
      ast_free_unattached(owned_temps);
      continue;
    }

    isect_amp_t pre_amp;

    switch(kind)
    {
      case TYPEALIAS_PRECHECK_TYPE:
        pre_amp = ISECT_AMP_TYPE;
        break;

      case TYPEALIAS_PRECHECK_CONSTRAINT:
        pre_amp = ISECT_AMP_CONSTRAINT;
        break;

      case TYPEALIAS_PRECHECK_INHERIT:
        pre_amp = amp;
        break;

      default:
        pony_assert(0);
        pre_amp = ISECT_AMP_TYPE;
        break;
    }

    const void* ignored;

    if((ast_id(type) == TK_TYPEALIASREF) &&
      alias_memo_get(q->walked[RULES_KINDS_BEFORE_VIEW][pre_amp][skip][0],
        type, &ignored))
    {
      ast_free_unattached(type);
      ast_free_unattached(owned_temps);
      continue;
    }

    if(owned_temps != NULL)
    {
      check->typeparams = astlist_push(check->typeparams, owned_temps);

      if(check->defer_alias_params)
        check->owned_temp_lists = astlist_push(check->owned_temp_lists,
          owned_temps);
    }

    walk_mode_t pre_mode = {RULES_KINDS_BEFORE_VIEW, skip_typeargs, false};
    walk_enqueue(&q->work_head, &q->work_tail, type, type, pre_mode, pre_amp);
  }
}

static bool run_walk_in(isect_check_t* check,
  alias_memo_t* walked[RULES_COUNT][ISECT_AMP_MEANINGS][2][2], ast_t* type,
  isect_amp_t amp)
{
  walk_queue_t q;
  memset(&q, 0, sizeof(q));
  q.walked = walked;
  walk_enqueue(&q.work_head, &q.work_tail, NULL, type, check->mode, amp);
  return walk_drain(check, &q);
}

static bool run_prechecks_in(isect_check_t* check,
  alias_memo_t* walked[RULES_COUNT][ISECT_AMP_MEANINGS][2][2],
  typealias_precheck_t* prechecks)
{
  if(prechecks == NULL)
    return true;

  walk_queue_t q;
  memset(&q, 0, sizeof(q));
  q.walked = walked;
  enqueue_prechecks(check, &q, prechecks, check->mode.skip_typeargs,
    ISECT_AMP_TYPE);
  return walk_drain(check, &q);
}

static bool run_alias_lambda_bfs(isect_check_t* check, ast_t* root_def,
  rel_def_t* root_rel, ast_t* root_typeargs, const bool* root_active,
  bool already_reduced)
{
  walk_mode_t saved_mode = check->mode;
  walk_mode_t bfs_mode = {RULES_ALL, false, false};
  check->mode = bfs_mode;

  lambda_bfs_t bfs;
  memset(&bfs, 0, sizeof(bfs));
  lambda_state_map_init(&bfs.visited, 16);
  fresh_tp_map_init(&bfs.fresh_tps, 8);

  bfs_enqueue(&bfs, root_def, root_rel, root_typeargs, root_active,
    already_reduced, check->opt);
  lambda_state_t* root_state = bfs.next_head;
  lambda_state_t* cur_head = root_state;
  pony_assert(cur_head != NULL);
  bfs.root_key_nodes = cur_head->key_nodes;
  bfs.total_states = 1;
  bfs.expanded_key_nodes = 0;

  check->bfs = &bfs;
  bool ok = true;

  while(ok && (cur_head != NULL))
  {
    bfs.next_head = NULL;
    bfs.next_tail = NULL;
    bfs.next_count = 0;
    bfs.next_key_nodes = 0;
    bfs.next_level_overflow = false;
    bfs.level++;

    for(lambda_state_t* state = cur_head; ok && (state != NULL);
      state = state->next)
    {
      ast_t* def = state->def;
      AST_GET_CHILDREN(def, def_id, typeparams);
      ast_t* rel_typeparams = NULL;
      ast_t* typeargs = NULL;
      build_active_reify_lists(typeparams, state->typeargs, &rel_typeparams,
        &typeargs);

      const alias_step_precheck_t* step_prechecks =
        program_alias_step_prechecks(def);
      ast_t* first_m = ast_child(ast_childidx(def, 4));

      for(ast_t* m = first_m; ok && (m != NULL); m = ast_sibling(m))
      {
        AST_GET_CHILDREN(m, cap, id, m_typeparams, params, result);
        ast_t* r_typeparams = NULL;

        if(ast_id(m_typeparams) == TK_TYPEPARAMS)
        {
          typealias_precheck_t* prechecks = NULL;
          r_typeparams = typealias_reify_keep_isects(m_typeparams,
            rel_typeparams, typeargs, check->opt, &prechecks);

          if(r_typeparams != NULL)
          {
            for(ast_t* p = ast_child(r_typeparams); p != NULL;
              p = ast_sibling(p))
              ast_setdata(p, p);

            guard_rebind_method_typeparams(r_typeparams, m_typeparams,
              r_typeparams);

            ast_t* r_typeparams_check = NULL;

            if(reify_has_any_arrow(r_typeparams))
            {
              r_typeparams_check = ast_dup(r_typeparams);
              typealias_reduce_all_arrows_keep_isects(&r_typeparams, false,
                check->opt);
              guard_refresh_method_typeparam_caps(r_typeparams, r_typeparams);
              guard_refresh_method_typeparam_caps(r_typeparams_check,
                r_typeparams);
            }

            check->typeparams = astlist_push(check->typeparams, r_typeparams);

            for(ast_t* p = ast_child(r_typeparams); p != NULL;
              p = ast_sibling(p))
            {
              fresh_tp_t* entry = POOL_ALLOC(fresh_tp_t);
              entry->tp = p;
              entry->flags = 0;
              fresh_tp_map_put(&bfs.fresh_tps, entry);
            }

            for(typealias_precheck_t* p = prechecks; p != NULL; p = p->next)
              guard_rebind_method_typeparams(p->type, m_typeparams,
                r_typeparams);

            ok = run_prechecks_in(check, bfs.walked, prechecks);

            if(ok)
            {
              ok = run_walk_in(check, bfs.walked,
                (r_typeparams_check != NULL) ? r_typeparams_check :
                  r_typeparams,
                ISECT_AMP_TYPE);
            }

            ast_free_unattached(r_typeparams_check);
          } else {
            typealias_precheck_free(prechecks);
          }
        }

        ast_t* types[] = {params, result};

        for(size_t i = 0; ok && (i < 2); i++)
        {
          typealias_precheck_t* prechecks = NULL;
          ast_t* reified = typealias_reify_keep_isects(types[i],
            rel_typeparams, typeargs, check->opt, &prechecks);

          if(reified == NULL)
          {
            typealias_precheck_free(prechecks);
            continue;
          }

          if(r_typeparams != NULL)
          {
            guard_rebind_method_typeparams(reified, m_typeparams, r_typeparams);

            for(typealias_precheck_t* p = prechecks; p != NULL; p = p->next)
              guard_rebind_method_typeparams(p->type, m_typeparams,
                r_typeparams);
          }

          ok = run_prechecks_in(check, bfs.walked, prechecks);

          if(ok)
            ok = run_walk_in(check, bfs.walked, reified, ISECT_AMP_TYPE);

          ast_free_unattached(reified);
        }

        for(const alias_step_precheck_t* sp = step_prechecks;
          ok && (sp != NULL); sp = sp->next)
        {
          if((sp->method != m) &&
            !((sp->method == NULL) && (m == first_m)))
            continue;

          typealias_precheck_t* prechecks = NULL;
          ast_t* reified = typealias_reify_keep_isects(sp->type,
            rel_typeparams, typeargs, check->opt, &prechecks);

          if(reified == NULL)
          {
            typealias_precheck_free(prechecks);
            continue;
          }

          ast_t* r_temps = NULL;

          if(sp->owned_temps != NULL)
          {
            r_temps = typealias_reify_keep_isects(sp->owned_temps,
              rel_typeparams, typeargs, check->opt, &prechecks);

            if(r_temps != NULL)
            {
              for(ast_t* p = ast_child(r_temps); p != NULL; p = ast_sibling(p))
                ast_setdata(p, p);

              if(r_typeparams != NULL)
                guard_rebind_method_typeparams(r_temps, m_typeparams,
                  r_typeparams);

              guard_rebind_method_typeparams(r_temps, sp->owned_temps,
                r_temps);
              guard_rebind_method_typeparams(reified, sp->owned_temps,
                r_temps);

              for(typealias_precheck_t* p = prechecks; p != NULL; p = p->next)
              {
                guard_rebind_method_typeparams(p->type, sp->owned_temps,
                  r_temps);

                if(p->owned_temps != NULL)
                  guard_rebind_method_typeparams(p->owned_temps,
                    sp->owned_temps, r_temps);
              }

              check->typeparams = astlist_push(check->typeparams, r_temps);

              if(check->defer_alias_params)
                check->owned_temp_lists = astlist_push(check->owned_temp_lists,
                  r_temps);
            }
          }

          if(r_typeparams != NULL)
          {
            guard_rebind_method_typeparams(reified, m_typeparams, r_typeparams);

            for(typealias_precheck_t* p = prechecks; p != NULL; p = p->next)
              guard_rebind_method_typeparams(p->type, m_typeparams,
                r_typeparams);
          }

          bool enters_type = alias_paths_enter_type(sp->paths);
          bool sp_before_view = !enters_type &&
            (alias_paths_without(sp->paths, ALIAS_PATH_MODIFIED) == 0);
          isect_amp_t sp_amp = (sp->in_constraint && !enters_type) ?
            ISECT_AMP_CONSTRAINT : ISECT_AMP_TYPE;

          ok = run_prechecks_in(check, bfs.walked, prechecks);

          if(ok)
          {
            isect_rules_t prev_rules = check->mode.rules;

            if(sp_before_view)
              check->mode.rules = RULES_KINDS_BEFORE_VIEW;

            ok = run_walk_in(check, bfs.walked, reified, sp_amp);
            check->mode.rules = prev_rules;
          }

          ast_free_unattached(reified);
        }
      }

      ast_free_unattached(rel_typeparams);
      ast_free_unattached(typeargs);
    }

    if(!ok)
      break;

    if(bfs.next_level_overflow)
    {
      // Keep `ok = true` so sibling checks in the outer walk still run and
      // any definite intersection error takes precedence over a cutoff.
      if(check->at != NULL)
        check->too_complex = true;
      break;
    }

    bfs.total_states += bfs.next_count;
    bfs.expanded_key_nodes += bfs.next_key_nodes;
    cur_head = bfs.next_head;
  }

  bool moved_visited = false;

  if(ok)
  {
    // Cache non-root states only when the root itself fits within the normal
    // per-state and total key-node budgets so caching stays order-independent.
    if(!bfs.next_level_overflow &&
      (bfs.root_key_nodes <= ISECT_LAMBDA_MAX_STATE_KEY_NODES) &&
      (bfs.root_key_nodes + bfs.expanded_key_nodes <=
        ISECT_LAMBDA_MAX_KEY_NODES))
    {
      if((check->checked_roots == NULL) &&
        (fresh_tp_map_size(&bfs.fresh_tps) == 0))
      {
        check->checked_roots = POOL_ALLOC(lambda_state_map_t);
        *check->checked_roots = bfs.visited;
        memset(&bfs.visited, 0, sizeof(bfs.visited));
        moved_visited = true;
      } else {
        size_t i = HASHMAP_BEGIN;
        lambda_state_t* s;

        while((s = lambda_state_map_next(&bfs.visited, &i)) != NULL)
        {
          if(s->fresh_count == 0)
            steal_checked_root(check, s, false);
        }
      }
    } else {
      steal_checked_root(check, root_state, bfs.next_level_overflow);
    }
  }

  check->bfs = NULL;
  check->mode = saved_mode;

  if(!moved_visited)
    lambda_state_map_destroy(&bfs.visited);
  free_walked_table(bfs.walked);
  fresh_tp_map_destroy(&bfs.fresh_tps);
  return ok;
}

// Checks the intersection types in the signature of `type`, if that is the
// interface for a lambda type in an alias's body.
static bool walk_alias_lambda(isect_check_t* check, ast_t* type)
{
  ast_t* def = (ast_t*)ast_data(type);

  if((def == NULL) || !isects_checked_at_uses(def, check->opt))
    return true;

  rel_def_t* rel = relevance_for(check, def);
  ast_t* typeargs = ast_childidx(type, 2);
  size_t n = rel->param_count;
  bool active_buf[ACTIVE_PARAM_STACK_CAP];
  bool* active = (n <= ACTIVE_PARAM_STACK_CAP) ? active_buf :
    (bool*)ponyint_pool_alloc_size(n * sizeof(bool));
  bool arrow_top_isect = compute_active_params(check, rel, typeargs, active);
  bool ok = true;
  ast_t* reduced = NULL;

  if(rel->modes[REL_TYPE].has_isect || arrow_top_isect)
  {
    if(check->bfs != NULL)
    {
      bfs_enqueue(check->bfs, def, rel, typeargs, active, false, check->opt);
    } else {
      ast_t* key_args = typeargs;
      bool already_reduced = false;
      bool hit_cache = false;

      if(check->checked_roots != NULL)
      {
        reduced = reduce_active_typeargs(typeargs, rel, active, check->opt);
        already_reduced = true;

        if(reduced != NULL)
          key_args = reduced;

        lambda_state_t key;
        memset(&key, 0, sizeof(lambda_state_t));
        key.def = def;
        key.rel = rel;
        key.typeargs = key_args;
        key.active = active;
        key.projected = false;
        key.hash = compute_state_hash(def, rel, key_args, active, NULL, NULL,
          0);
        size_t index = HASHMAP_UNKNOWN;
        lambda_state_t* cached = lambda_state_map_get(check->checked_roots,
          &key, &index);

        if(cached != NULL)
        {
          if(cached->overflow && (check->at != NULL))
            check->too_complex = true;
          hit_cache = true;
        }
      }

      if(!hit_cache)
      {
        ok = run_alias_lambda_bfs(check, def, rel, key_args, active,
          already_reduced);
      }
    }
  }

  ast_free_unattached(reduced);

  if(n > ACTIVE_PARAM_STACK_CAP)
    ponyint_pool_free_size(n * sizeof(bool), active);
  return ok;
}

// The outermost viewpoint that applies to `ref`, or NULL.
static ast_t* viewpoint_around(ast_t* ref)
{
  ast_t* arrow = NULL;
  ast_t* child = ref;

  for(ast_t* parent = ast_parent(ref); parent != NULL;
    child = parent, parent = ast_parent(parent))
  {
    switch(ast_id(parent))
    {
      case TK_UNIONTYPE:
      case TK_ISECTTYPE:
      case TK_TUPLETYPE:
        break;

      case TK_ARROW:
        if(child != ast_childidx(parent, 1))
          return arrow;

        arrow = parent;
        break;

      default:
        return arrow;
    }
  }

  return arrow;
}

static bool walk_node(isect_check_t* check, walk_queue_t* q, ast_t* type,
  isect_amp_t amp);

// Checks a viewpoint whose right or left side has an alias or intersection in
// it. The members of an intersection type need the same capability after the
// viewpoint, and not as they are written; an intersection on the left
// distributes across the right side.
static bool walk_viewed_alias(isect_check_t* check, walk_queue_t* q,
  ast_t* arrow, isect_amp_t amp)
{
  pony_assert(check->mode.rules == RULES_ALL);

  if(!typeargs_can_have_isect(check, arrow))
    return true;

  const void* ignored;
  size_t skip = check->mode.skip_typeargs ? 1 : 0;
  size_t written = check->mode.written ? 1 : 0;
  alias_memo_t** walked = &q->walked[RULES_ALL][amp][skip][written];

  if(alias_memo_get(*walked, arrow, &ignored))
    return true;

  alias_memo_add(walked, arrow, NULL);

  AST_GET_CHILDREN(arrow, left, right);

  if(!check->mode.written)
  {
    if(!walk_node(check, q, left, ISECT_AMP_TYPE))
      return false;
  }

  // This also checks everything inside nominal types.
  check->mode.rules = RULES_KINDS_BEFORE_VIEW;
  bool ok = walk_node(check, q, right, amp);
  check->mode.rules = RULES_ALL;

  if(!ok ||
    (check->defer_alias_params && has_deferred_alias_param(check, arrow)))
    return ok;

  ast_t* viewed = typealias_view_keep_isects(arrow, check->opt);

  if(viewed == NULL)
    return true;

  // What can't be reduced yet is checked once its type parameters have types.
  if(ast_id(viewed) != TK_ARROW)
  {
    walk_mode_t viewed_mode = {RULES_ALL, true, check->mode.written};
    walk_enqueue(&q->view_head, &q->view_tail, viewed, viewed, viewed_mode,
      amp);
  } else {
    ast_free_unattached(viewed);
  }

  return true;
}

// Stamp reduced nodes covered by a deferred pre-reduction arrow check. Must
// match walk_node's `amp` transitions and skip written arrow left sides;
// diverging causes duplicate or missed intersection errors.
static void mark_isects_checked(ast_t* type, isect_amp_t amp)
{
  if(type == NULL)
    return;

  switch(ast_id(type))
  {
    case TK_ISECTTYPE:
    {
      isect_amp_t child_amp = amp;

      if(amp == ISECT_AMP_TYPE)
      {
        ast_setflag(type, AST_FLAG_ISECT_CHECKED);
        child_amp = ISECT_AMP_MEMBER;
      }

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
        mark_isects_checked(child, child_amp);
      break;
    }

    case TK_UNIONTYPE:
    case TK_TUPLETYPE:
      if(amp == ISECT_AMP_MEMBER)
        amp = ISECT_AMP_TYPE;

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
        mark_isects_checked(child, amp);
      break;

    case TK_TYPEARGS:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
        mark_isects_checked(child, ISECT_AMP_TYPE);
      break;

    case TK_TYPEALIASREF:
      if(amp != ISECT_AMP_CONSTRAINT)
        ast_setflag(type, AST_FLAG_ISECT_CHECKED);

      mark_isects_checked(ast_childidx(type, 1), ISECT_AMP_TYPE);
      break;

    case TK_NOMINAL:
      mark_isects_checked(ast_childidx(type, 2), ISECT_AMP_TYPE);
      break;

    case TK_ARROW:
      mark_isects_checked(ast_childidx(type, 1), amp);
      break;

    default:
      break;
  }
}

// Checks each intersection type in `type`, which comes from expanding an alias.
// Its `amp` transitions and skipping of written arrow left sides must match
// mark_isects_checked; diverging causes duplicate or missed intersection
// errors.
static bool walk_node(isect_check_t* check, walk_queue_t* q, ast_t* type,
  isect_amp_t amp)
{
  switch(ast_id(type))
  {
    case TK_ISECTTYPE:
      if(amp == ISECT_AMP_TYPE)
      {
        if(((check->at == NULL) ||
            !ast_checkflag(type, AST_FLAG_ISECT_CHECKED)) &&
          !check_isect(check, type))
          return false;

        amp = ISECT_AMP_MEMBER;
      }
      break;

    case TK_UNIONTYPE:
    case TK_TUPLETYPE:
      if(amp == ISECT_AMP_MEMBER)
        amp = ISECT_AMP_TYPE;
      break;

    case TK_ARROW:
    {
      AST_GET_CHILDREN(type, left, right);

      bool skip_checked = (check->at != NULL);

      if((check->mode.rules == RULES_ALL) &&
        ((alias_or_isect_outside_nominal(right, skip_checked) != NULL) ||
          (alias_or_isect_outside_nominal(left, skip_checked) != NULL)) &&
        (viewpoint_can_reduce_arrow(type) ||
          (check->defer_alias_params && has_deferred_alias_param(check, type))))
        return walk_viewed_alias(check, q, type, amp);

      if(!check->mode.written)
      {
        isect_rules_t rules = check->mode.rules;
        check->mode.rules = RULES_ALL;
        bool ok = walk_node(check, q, left, ISECT_AMP_TYPE);
        check->mode.rules = rules;

        if(!ok)
          return false;
      }

      return walk_node(check, q, right, amp);
    }

    case TK_TYPEPARAM:
    {
      // Only the signature of a lambda type has one of these.
      AST_GET_CHILDREN(type, id, constraint, default_typearg);
      return walk_node(check, q, constraint, ISECT_AMP_CONSTRAINT) &&
        walk_node(check, q, default_typearg, ISECT_AMP_TYPE);
    }

    case TK_TYPEALIASREF:
    {
      if((check->at != NULL) && ast_checkflag(type, AST_FLAG_ISECT_CHECKED))
        return true;

      ast_t* def = (ast_t*)ast_data(type);

      if((def != NULL) && (ast_id(def) == TK_TYPE))
      {
        rel_def_t* rel = relevance_for(check, def);
        size_t mode = (amp == ISECT_AMP_CONSTRAINT) ? REL_CON : REL_TYPE;

        if(!rel->modes[mode].has_isect &&
          !typeargs_can_have_isect(check, ast_childidx(type, 1)))
          return true;
      }

      const void* ignored;
      size_t skip = check->mode.skip_typeargs ? 1 : 0;
      alias_memo_t** walked = &q->walked[check->mode.rules][amp][skip][0];

      if(alias_memo_get(*walked, type, &ignored))
        return true;

      alias_memo_add(walked, type, NULL);
      typealias_precheck_t* prechecks = NULL;
      ast_t* unfolded = typealias_unfold_keep_isects_defer_arrows(type,
        &prechecks);
      enqueue_prechecks(check, q, prechecks, check->mode.skip_typeargs, amp);

      if(unfolded == NULL)
        return true;

      walk_mode_t unfold_mode = {check->mode.rules, check->mode.skip_typeargs,
        false};
      walk_enqueue(&q->work_head, &q->work_tail, unfolded, unfolded,
        unfold_mode, amp);
      return true;
    }

    default:
      if(check->mode.skip_typeargs ||
        (check->mode.written && !check->check_written_nominals))
        return true;

      // A viewpoint doesn't change the capabilities inside a nominal type.
      if(check->mode.rules != RULES_ALL)
      {
        isect_rules_t rules = check->mode.rules;
        check->mode.rules = RULES_ALL;
        bool ok = walk_node(check, q, type, ISECT_AMP_TYPE);
        check->mode.rules = rules;
        return ok;
      }

      amp = ISECT_AMP_TYPE;
  }

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if(!walk_node(check, q, child, amp))
      return false;
  }

  // Walk direct type arguments (and enqueue alias type arguments) before
  // entering an alias-lambda signature so irrelevant type arguments are never
  // skipped.
  return (ast_id(type) != TK_NOMINAL) || walk_alias_lambda(check, type);
}

static void free_walk_items(walk_item_t* head)
{
  while(head != NULL)
  {
    walk_item_t* next = head->next;

    if(head->owned != NULL)
      ast_free_unattached(head->owned);

    POOL_FREE(walk_item_t, head);
    head = next;
  }
}

static bool walk_drain(isect_check_t* check, walk_queue_t* q)
{
  walk_mode_t saved_mode = check->mode;
  bool ok = true;

  // Drain all unfolded alias work before post-viewpoint checks so a failure on
  // the pre-viewpoint right-hand side stops before checking the viewed type.
  while(ok && ((q->work_head != NULL) || (q->view_head != NULL)))
  {
    walk_item_t* item;

    if(q->work_head != NULL)
    {
      item = q->work_head;
      q->work_head = item->next;

      if(q->work_head == NULL)
        q->work_tail = NULL;
    } else {
      item = q->view_head;
      q->view_head = item->next;

      if(q->view_head == NULL)
        q->view_tail = NULL;
    }

    check->mode = item->mode;
    ok = walk_node(check, q, item->type, item->amp);

    if(item->owned != NULL)
      ast_free_unattached(item->owned);

    POOL_FREE(walk_item_t, item);
  }

  free_walk_items(q->work_head);
  free_walk_items(q->view_head);
  q->work_head = NULL;
  q->work_tail = NULL;
  q->view_head = NULL;
  q->view_tail = NULL;

  check->mode = saved_mode;
  return ok;
}

static bool walk_with_memos(isect_check_t* check, ast_t* type, isect_amp_t amp)
{
  alias_memo_t* walked[RULES_COUNT][ISECT_AMP_MEANINGS][2][2];
  memset(walked, 0, sizeof(walked));
  subtype_temp_typeparam_enter();
  unfold_scope_begin();
  bool ok = run_walk_in(check, walked, type, amp);
  unfold_scope_end();
  free_walked_table(walked);

  if(ok && check->too_complex)
  {
    ast_error(check->opt->check.errors, check->at,
      "type alias expansion is too complex to check its intersection types");
    ok = false;
  }

  if(check->checked_roots != NULL)
  {
    lambda_state_map_destroy(check->checked_roots);
    POOL_FREE(lambda_state_map_t, check->checked_roots);
    check->checked_roots = NULL;
  }

  value_folder_free(check->folder);
  check->folder = NULL;
  subtype_temp_typeparam_leave();

  astlist_free(check->owned_temp_lists);
  check->owned_temp_lists = NULL;

  while(check->typeparams != NULL)
  {
    ast_t* typeparams;
    check->typeparams = astlist_pop(check->typeparams, &typeparams);
    ast_free_unattached(typeparams);
  }

  if(check->rel_map_inited)
  {
    rel_map_destroy(&check->rel_map);
    check->rel_map_inited = false;
  }

  return ok;
}

static bool walk_all(pass_opt_t* opt, ast_t* type, ast_t* at, isect_amp_t amp)
{
  isect_check_t check = new_check(opt, at);
  return walk_with_memos(&check, type, amp);
}

bool isect_types_valid(ast_t* type, pass_opt_t* opt)
{
  return walk_all(opt, type, NULL, ISECT_AMP_TYPE);
}

bool isect_types_valid_outside_typeargs(ast_t* type, pass_opt_t* opt)
{
  isect_check_t check = new_check(opt, NULL);
  check.mode.skip_typeargs = true;
  check.skip_ref_this = true;
  return walk_with_memos(&check, type, ISECT_AMP_TYPE);
}

static bool isect_viewed_arrow_stamps_result(ast_t* arrow,
  bool in_alias_constraint)
{
  return in_alias_constraint || !typealias_param_or_lifted_in(arrow);
}

void isect_mark_viewed_arrow_result(ast_t* arrow, ast_t* reduced,
  bool in_alias_constraint, isect_amp_t amp)
{
  if(isect_viewed_arrow_stamps_result(arrow, in_alias_constraint))
    mark_isects_checked(reduced, amp);
}

bool check_viewed_alias_isects(pass_opt_t* opt, ast_t* arrow,
  bool in_alias_constraint, isect_amp_t amp)
{
  pony_assert(ast_id(arrow) == TK_ARROW);
  isect_check_t check = new_check(opt, arrow);
  check.mode.written = true;
  check.defer_alias_params = !in_alias_constraint;
  check.check_written_nominals = isect_viewed_arrow_stamps_result(arrow,
    in_alias_constraint);
  return walk_with_memos(&check, arrow, amp);
}

bool isect_default_precheck_context(pass_opt_t* opt, ast_t* arg,
  ast_t* pre_reduce, ast_t* owned_temps, isect_amp_t* amp,
  bool* in_alias_constraint, bool* before_view)
{
  *amp = ISECT_AMP_TYPE;
  *in_alias_constraint = false;
  *before_view = false;

  if(arg == NULL)
    return false;

  if(typealias_in_synthesized_type(arg))
    return false;

  ast_t* entity = typealias_enclosing_entity(arg);

  if((entity == NULL) && (opt != NULL) && (opt->check.frame != NULL))
    entity = opt->check.frame->type;

  if(entity != NULL)
  {
    if(is_addressof_type(entity, opt))
      return false;

    if(isects_checked_at_uses(entity, opt) &&
      isect_precheck_mentions_enclosing_alias_param(pre_reduce, owned_temps))
      return false;
  }

  if(!amp_at_impl(arg, true, amp))
    return false;

  *in_alias_constraint = typealias_in_alias_constraint(arg);
  ast_t* parent = ast_parent(arg);
  *before_view = (parent != NULL) && (ast_id(parent) == TK_TYPEARGS) &&
    !typearg_is_unmodified(parent, arg, NULL);
  return true;
}

bool isect_check_default_precheck(pass_opt_t* opt, ast_t* pre_reduce,
  ast_t* owned_temps, ast_t* at, bool in_alias_constraint, bool before_view,
  isect_amp_t amp)
{
  isect_check_t check = new_check(opt, at);
  check.defer_alias_params = !in_alias_constraint;

  if(before_view)
    check.mode.rules = RULES_KINDS_BEFORE_VIEW;

  if((owned_temps != NULL) && check.defer_alias_params)
    check.owned_temp_lists = astlist_push(NULL, owned_temps);

  return walk_with_memos(&check, pre_reduce, amp);
}

void isect_mark_default_precheck_result(ast_t* reified, isect_amp_t amp)
{
  mark_isects_checked(reified, amp);
}

void isect_stamp_nominal_isects_checked(ast_t* type)
{
  if(type == NULL)
    return;

  if(ast_id(type) == TK_NOMINAL)
  {
    mark_isects_checked(ast_childidx(type, 2), ISECT_AMP_TYPE);
    return;
  }

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
    isect_stamp_nominal_isects_checked(c);
}

bool check_provided_lambda_isects(pass_opt_t* opt, ast_t* type)
{
  pony_assert(ast_id(ast_parent(type)) == TK_PROVIDES);
  ast_t* provider = ast_parent(ast_parent(type));

  // The body of an alias is in a TK_PROVIDES too.
  if((ast_id(provider) == TK_TYPE) ||
    !isects_checked_at_uses((ast_t*)ast_data(type), opt))
    return true;

  isect_check_t check = new_check(opt, provider);
  return walk_with_memos(&check, type, ISECT_AMP_CONSTRAINT);
}

static bool isect_deferral_at(pass_opt_t* opt, ast_t* ast, isect_amp_t* amp_out,
  ast_t** arrow_out, ast_t** first_out)
{
  if((opt != NULL) && (opt->check.frame != NULL) &&
    (opt->check.frame->type != NULL) &&
    (is_addressof_type(opt->check.frame->type, opt) ||
      isects_checked_at_uses(opt->check.frame->type, opt)))
    return true;

  isect_amp_t amp;

  if(!amp_at(ast, &amp))
    return true;

  if(amp_out != NULL)
    *amp_out = amp;

  // One check of a viewpoint covers all aliases in it, and each written `&`
  // that isn't inside a nominal type.
  ast_t* arrow = viewpoint_around(ast);

  if((arrow != NULL) && viewpoint_can_reduce_arrow(arrow))
  {
    ast_t* first = alias_outside_nominal(arrow);

    if(first != NULL)
    {
      if(arrow_out != NULL)
        *arrow_out = arrow;

      if(first_out != NULL)
        *first_out = first;

      return true;
    }
  }

  return false;
}

bool check_lambda_type_isects(pass_opt_t* opt, ast_t* type)
{
  isect_amp_t amp;

  // The check of an alias covers the lambda types in it, and
  // check_provided_lambda_isects checks one in a provides list.
  if(!lambda_type_checked_here(type, opt) ||
    is_alias_lambda_type((ast_t*)ast_data(type), opt) || !amp_at(type, &amp) ||
    ((ast_parent(type) != NULL) &&
      (ast_id(ast_parent(type)) == TK_PROVIDES)))
    return true;

  return walk_all(opt, type, type, ISECT_AMP_TYPE);
}

static bool is_in_typealias_body(ast_t* ast)
{
  ast_t* provides = ast_nearest(ast, TK_PROVIDES);
  return (provides != NULL) && (ast_parent(provides) != NULL) &&
    (ast_id(ast_parent(provides)) == TK_TYPE);
}

bool isect_checks_deferred_at(pass_opt_t* opt, ast_t* ast)
{
  // Alias bodies fold normally; fold_aliases records their pre-fold body via
  // program_set_alias_written_body so intersection checking inspects it later.
  if(is_in_typealias_body(ast))
    return false;

  return isect_deferral_at(opt, ast, NULL, NULL, NULL);
}

// Whether `type` can contain an intersection whose validation is deferred.
// Inside an alias body (`in_alias_body`), the alias's type arguments and
// default type arguments are already checked, so its own type parameters do
// not introduce new intersections.
static bool member_has_deferred_isect_impl(ast_t* type, pass_opt_t* opt,
  bool in_alias_body, astlist_t** visited)
{
  if(type == NULL)
    return false;

  switch(ast_id(type))
  {
    case TK_ISECTTYPE:
      return true;

    case TK_TYPEPARAMREF:
      return !in_alias_body;

    case TK_TYPEALIASREF:
    {
      ast_t* typeargs = ast_childidx(type, 1);

      if(member_has_deferred_isect_impl(typeargs, opt, in_alias_body, visited))
        return true;

      ast_t* def = (ast_t*)ast_data(type);

      if((def == NULL) || (ast_id(def) != TK_TYPE))
        return true;

      for(astlist_t* v = *visited; v != NULL; v = astlist_next(v))
      {
        if(astlist_data(v) == def)
          return false;
      }

      *visited = astlist_push(*visited, def);
      ast_t* typeparams = ast_childidx(def, 1);

      for(ast_t* tp = ast_child(typeparams); tp != NULL; tp = ast_sibling(tp))
      {
        ast_t* defarg = ast_childidx(tp, 2);

        if((ast_id(defarg) != TK_NONE) &&
          member_has_deferred_isect_impl(defarg, opt, true, visited))
          return true;
      }

      return member_has_deferred_isect_impl(alias_isect_body(def), opt, true,
        visited);
    }

    case TK_NOMINAL:
    {
      ast_t* def = (ast_t*)ast_data(type);

      if((def != NULL) && isects_checked_at_uses(def, opt))
        return true;

      break;
    }

    default:
      break;
  }

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    if(member_has_deferred_isect_impl(child, opt, in_alias_body, visited))
      return true;
  }

  return false;
}

bool isect_member_must_keep(ast_t* member, ast_t* other, pass_opt_t* opt)
{
  if((other != NULL) && type_same_tree(member, other))
    return false;

  astlist_t* visited = NULL;
  bool found = member_has_deferred_isect_impl(member, opt, false, &visited);
  astlist_free(visited);
  return found;
}

bool check_isect_types(pass_opt_t* opt, ast_t* ast)
{
  pony_assert((ast_id(ast) == TK_ISECTTYPE) ||
    (ast_id(ast) == TK_TYPEALIASREF));

  if(ast_checkflag(ast, AST_FLAG_ISECT_CHECKED))
    return true;

  isect_amp_t amp;
  ast_t* arrow = NULL;
  ast_t* first = NULL;

  if(isect_deferral_at(opt, ast, &amp, &arrow, &first))
  {
    if((arrow == NULL) || (ast != first) || !amp_at(arrow, &amp))
      return true;

    isect_check_t check = new_check(opt, ast);
    check.mode.written = true;
    return walk_with_memos(&check, arrow, amp);
  }

  if(ast_id(ast) == TK_TYPEALIASREF)
    return walk_all(opt, ast, ast, amp);

  // The types inside a written intersection are in the tree, so they are
  // checked on their own.
  isect_check_t check = new_check(opt, ast);
  bool ok = (amp != ISECT_AMP_TYPE) || check_isect(&check, ast);
  value_folder_free(check.folder);
  return ok;
}
