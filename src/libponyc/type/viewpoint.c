#include "viewpoint.h"
#include "alias.h"
#include "assemble.h"
#include "cap.h"
#include "guard.h"
#include "reify.h"
#include "subtype.h"
#include "type_assume.h"
#include "typealias.h"
#include "typeparam.h"
#include "written_type.h"
#include "../ast/astbuild.h"
#include "../pass/expr.h"
#include "../pass/names.h"
#include "../pass/traits.h"
#include "../pkg/program.h"
#include "../../libponyrt/ds/fun.h"
#include "../../libponyrt/ds/hash.h"
#include "ponyassert.h"
#include "../../libponyrt/mem/pool.h"
#include <string.h>

typedef enum
{
  THIS_BINDING_OWN = 0,
  THIS_BINDING_ENCLOSING = 1,
  THIS_BINDING_COUNT = 2
} this_binding_t;

enum
{
  THIS_MASK_OWN = 1u << THIS_BINDING_OWN,
  THIS_MASK_ENCLOSING = 1u << THIS_BINDING_ENCLOSING,
  THIS_MASK_BOTH = THIS_MASK_OWN | THIS_MASK_ENCLOSING
};

static bool thistype_is_enclosing(ast_t* node)
{
  return (ast_id(node) == TK_THISTYPE) &&
    ast_checkflag(node, AST_FLAG_ENCLOSING_THIS);
}

bool viewpoint_this_binding_can_be_ref(bool is_enclosing, pass_opt_t* opt)
{
  if((opt == NULL) || opt->check.in_isect_norm)
    return true;

  if(is_enclosing)
  {
    ast_t* entity = (opt->check.frame != NULL) ? opt->check.frame->type : NULL;
    return (entity == NULL) || (ast_id(entity) != TK_PRIMITIVE) ||
      method_written_in_trait(entity, opt->check.frame->method);
  }

  return viewpoint_this_can_be_ref(opt);
}

bool viewpoint_this_node_can_be_ref(ast_t* node, pass_opt_t* opt)
{
  return viewpoint_this_binding_can_be_ref(thistype_is_enclosing(node), opt);
}

static bool is_plain_cap_token(ast_t* node)
{
  switch(ast_id(node))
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

enum
{
  VIEW_UPPER_NO,
  VIEW_UPPER_YES,
  VIEW_UPPER_FORCE
};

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
    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
      return !ast_arrow_has_unbuilt_left(arrow);

    case TK_TYPEALIASREF:
    {
      if(ast_arrow_has_unbuilt_left(arrow) && written_type_has_arrow(left))
        return false;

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
      case TK_DISPATCHTHIS:
      case TK_DISPATCHTHIS_KEPT:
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
// new ones to `work`. With `!follow_arrow_left`, follows only the right side
// of `TK_ARROW` nodes.
static bool names_recursive_alias(ast_t* type, alias_defs_t* seen,
  astlist_t** work, bool follow_arrow_left)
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

    case TK_ARROW:
      if(!follow_arrow_left)
        return names_recursive_alias(ast_childidx(type, 1), seen, work, false);
      break;

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    case TK_TYPEARGS:
    case TK_PROVIDES:
      break;

    default:
      return false;
  }

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    if(names_recursive_alias(child, seen, work, follow_arrow_left))
      return true;
  }

  return false;
}

bool leads_to_recursive_alias(ast_t* type, bool follow_arrow_left)
{
  alias_defs_t seen;
  alias_defs_init(&seen, 8);
  astlist_t* work = NULL;
  bool leads = names_recursive_alias(type, &seen, &work, follow_arrow_left);

  // A chain of aliases can be too long for a function that calls itself.
  while(!leads && (work != NULL))
  {
    ast_t* def;
    work = astlist_pop(work, &def);
    leads = names_recursive_alias(ast_childidx(def, 3), &seen, &work,
      follow_arrow_left);
  }

  astlist_free(work);
  alias_defs_destroy(&seen);
  return leads;
}

// Whether `type` has an alias that can't be opened yet. With `any`, that's each
// alias until PASS_TYPEALIAS_RECURSION has accepted all of them. With
// `!allow_unfolding`, an alias whose own unfold is in progress also counts.
static bool has_closed_alias(ast_t* type, bool any, bool allow_unfolding)
{
  switch(ast_id(type))
  {
    case TK_TYPEALIASREF:
    {
      // Unfolding it again, while its unfold is in progress, would never end.
      if(!allow_unfolding && typealias_unfolding(type))
        return true;

      ast_t* def = (ast_t*)ast_data(type);

      if(program_aliases_checked(def))
        return false;

      // An alias that doesn't lead to a recursive one always expands to an end.
      return any || !program_aliases_resolved(def) ||
        leads_to_recursive_alias(type, true);
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    case TK_ARROW:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(has_closed_alias(child, any, allow_unfolding))
          return true;
      }

      return false;

    default:
      return false;
  }
}

// Worklist state for leads_to_unfolding_alias: non-recursive aliases go to
// `seen`/`work`, and recursive or unresolved aliases (plus definitions reached
// from them) go to `seen_rec`/`work_rec`, so a definition first visited as
// non-recursive can still be revisited in recursive mode.
typedef struct unfolding_search_t
{
  alias_defs_t seen;
  alias_defs_t seen_rec;
  astlist_t* work;
  astlist_t* work_rec;
} unfolding_search_t;

static bool names_unfolding_alias(ast_t* type, unfolding_search_t* search,
  bool in_def_body, bool from_recursive)
{
  switch(ast_id(type))
  {
    case TK_TYPEALIASREF:
    {
      if(typealias_unfolding(type))
        return true;

      ast_t* def = (ast_t*)ast_data(type);

      if(def != NULL)
      {
        bool rec = from_recursive || !program_aliases_resolved(def) ||
          typealias_is_recursive(def);

        if(rec && typealias_def_unfolding(def))
          return true;

        size_t index_rec = HASHMAP_UNKNOWN;

        if(rec)
        {
          if(alias_defs_get(&search->seen_rec, def, &index_rec) == NULL)
          {
            alias_defs_put(&search->seen_rec, def);
            search->work_rec = astlist_push(search->work_rec, def);
          }
        } else if(alias_defs_get(&search->seen_rec, def, &index_rec) == NULL) {
          size_t index = HASHMAP_UNKNOWN;

          if(alias_defs_get(&search->seen, def, &index) == NULL)
          {
            alias_defs_put(&search->seen, def);
            search->work = astlist_push(search->work, def);
          }
        }
      }
      break;
    }

    case TK_NOMINAL:
      if(!in_def_body)
        return false;
      break;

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
    if(names_unfolding_alias(child, search, in_def_body, from_recursive))
      return true;
  }

  return false;
}

// Whether `type` reaches an alias whose unfold is currently in progress
// (directly or through alias bodies, including inside nominal type arguments
// of those bodies).
static bool leads_to_unfolding_alias(ast_t* type)
{
  if(!typealias_unfolding_any())
    return false;

  unfolding_search_t search = { .work = NULL, .work_rec = NULL };
  alias_defs_init(&search.seen, 8);
  alias_defs_init(&search.seen_rec, 8);
  bool leads = names_unfolding_alias(type, &search, false, false);

  while(!leads && ((search.work != NULL) || (search.work_rec != NULL)))
  {
    ast_t* def;
    bool rec = (search.work_rec != NULL);

    if(rec)
      search.work_rec = astlist_pop(search.work_rec, &def);
    else
      search.work = astlist_pop(search.work, &def);

    leads = names_unfolding_alias(ast_childidx(def, 3), &search, true, rec);
  }

  astlist_free(search.work);
  astlist_free(search.work_rec);
  alias_defs_destroy(&search.seen);
  alias_defs_destroy(&search.seen_rec);
  return leads;
}

static bool arrow_caps_and_names_ready(ast_t* arrow)
{
  return ((viewpoint_recorded_type(arrow) != NULL) ||
    viewpoint_typeparams_have_caps(arrow)) && names_resolved(arrow);
}

bool viewpoint_waits_for_aliases(ast_t* type)
{
  return has_closed_alias(type, false, false);
}

bool viewpoint_can_reduce_arrow_in(ast_t* arrow, bool in_typeargs)
{
  pony_assert(ast_id(arrow) == TK_ARROW);

  // PASS_TYPEALIAS_RECURSION opens aliases whose definitions can still have
  // viewpoints with recorded steps. If each unfold reduced those too, its time
  // would double with each alias in a chain.
  return arrow_caps_and_names_ready(arrow) &&
    !has_closed_alias(arrow, true, in_typeargs);
}

bool viewpoint_can_reduce_arrow(ast_t* arrow)
{
  return viewpoint_can_reduce_arrow_in(arrow, false);
}

typedef struct type_visit_t
{
  ast_t* key;
  const struct type_visit_t* prev;
} type_visit_t;

static bool type_visit_contains_node(const type_visit_t* visited, ast_t* key)
{
  for(const type_visit_t* v = visited; v != NULL; v = v->prev)
  {
    if(v->key == key)
      return true;
  }

  return false;
}

static bool type_visit_contains_type(const type_visit_t* visited, ast_t* type)
{
  for(const type_visit_t* v = visited; v != NULL; v = v->prev)
  {
    if((ast_id(v->key) == ast_id(type)) &&
      type_assume_same(v->key, type, true))
      return true;
  }

  return false;
}

static bool type_visit_contains_alias(const type_visit_t* visited,
  ast_t* alias_ref)
{
  pony_assert(ast_id(alias_ref) == TK_TYPEALIASREF);
  return type_visit_contains_type(visited, alias_ref);
}

typedef struct cap_pair_t
{
  token_id cap;
  token_id eph;
} cap_pair_t;

static const void* cap_pair_pack(cap_pair_t pair)
{
  pony_assert((pair.eph == TK_NONE) ||
    ((pair.eph == TK_EPHEMERAL) &&
      ((pair.cap == TK_ISO) || (pair.cap == TK_TRN))));
  return (const void*)(uintptr_t)(((uint32_t)pair.cap << 1) |
    ((pair.eph == TK_EPHEMERAL) ? 1u : 0u));
}

static cap_pair_t cap_pair_unpack(const void* packed)
{
  uintptr_t v = (uintptr_t)packed;
  cap_pair_t pair = { (token_id)(v >> 1),
    (v & 1u) ? TK_EPHEMERAL : TK_NONE };
  return pair;
}

static bool view_is_ref(ast_t* l_type, pass_opt_t* opt);
static cap_pair_t nominal_concrete_cap(ast_t* l_type, pass_opt_t* opt);
static void normalize_deferred_arrows(ast_t** astp, pass_opt_t* opt);
static bool declared_caps(ast_t* type, token_id* caps, token_id* ephs,
  int* count, pass_opt_t* opt);
static bool view_compacts(ast_t* l_type, ast_t* r_type, pass_opt_t* opt);
static bool views_through_ref(ast_t* l_type, pass_opt_t* opt);
static ast_t* viewpoint_reduce_impl(ast_t* arrow, ast_t* left, bool in_typeargs,
  bool resolve_steps, pass_opt_t* opt);
static void finish_resolved_steps(ast_t** resolvedp, bool in_typeargs,
  pass_opt_t* opt);

static void hoist_same_kind_tree(ast_t* ast)
{
  switch(ast_id(ast))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    {
      ast_t* child = ast_child(ast);

      while(child != NULL)
      {
        hoist_same_kind_tree(child);
        child = typeexpr_hoist_same_kind_child(child);
        child = ast_sibling(child);
      }

      break;
    }

    default: {}
  }
}

static bool alias_open_blocked(ast_t* type)
{
  return viewpoint_waits_for_aliases(type) || leads_to_unfolding_alias(type);
}

// Returns false to keep `l_type` as an opaque arrow leaf; returns true with
// `*opened_out` set to the opened or compacted type (or NULL if opening
// failed).
static bool open_left_arrow(ast_t* l_type, const type_visit_t* visited,
  pass_opt_t* opt, ast_t** opened_out)
{
  if(alias_open_blocked(l_type) || type_visit_contains_type(visited, l_type))
    return false;

  if(viewpoint_can_open(l_type))
  {
    *opened_out = viewpoint_open(l_type, opt);
    return true;
  }

  ast_t* right = ast_childidx(l_type, 1);

  if((ast_id(right) != TK_NOMINAL) || !arrow_mods_empty(l_type) ||
    (viewpoint_recorded_type(l_type) != NULL) ||
    (ast_arrow_view_ctx(l_type) != NULL) ||
    !viewpoint_can_reduce_arrow(l_type) ||
    !view_compacts(ast_child(l_type), right, opt))
    return false;

  ast_t* upper = viewpoint_upper(l_type, opt);

  if(upper == NULL)
    return false;

  *opened_out = upper;
  return true;
}

// Normalized bare readable concrete capability (including `iso^` and `trn^`)
// for a left-side origin, or `{ TK_NONE, TK_NONE }`. Excludes TK_TYPEPARAMREF:
// type-parameter viewpoints keep their parameter origin (only declared-`ref`
// parameters strip in `view_is_ref`), and normalizing or stripping an
// iftype-narrowed parameter would change the type leaving the branch.
static cap_pair_t uniform_nominal_concrete_cap_rec(ast_t* l_type,
  const type_visit_t* visited, alias_memo_t** memo, pass_opt_t* opt)
{
  cap_pair_t none = { TK_NONE, TK_NONE };

  switch(ast_id(l_type))
  {
    case TK_ISO:
    case TK_TRN:
    case TK_REF:
    case TK_VAL:
    case TK_BOX:
    {
      cap_pair_t pair = { ast_id(l_type), ast_bare_cap_eph(l_type) };
      return pair;
    }

    case TK_NOMINAL:
      return nominal_concrete_cap(l_type, opt);

    case TK_TYPEALIASREF:
    {
      const void* cached;

      if(alias_memo_get(*memo, l_type, &cached))
        return cap_pair_unpack(cached);

      if(alias_open_blocked(l_type) ||
        type_visit_contains_alias(visited, l_type))
        return none;

      ast_t* unfolded = typealias_unfold(l_type);

      if(unfolded == NULL)
        return none;

      type_visit_t next = { l_type, visited };
      cap_pair_t pair = uniform_nominal_concrete_cap_rec(unfolded, &next, memo,
        opt);
      ast_free_unattached(unfolded);

      if(pair.cap != TK_NONE)
        alias_memo_add(memo, l_type, cap_pair_pack(pair));

      return pair;
    }

    case TK_ARROW:
    {
      const void* cached;

      if(alias_memo_get(*memo, l_type, &cached))
        return cap_pair_unpack(cached);

      ast_t* opened = NULL;
      cap_pair_t pair = none;

      if(views_through_ref(l_type, opt))
      {
        pair = uniform_nominal_concrete_cap_rec(ast_child(l_type), visited,
          memo, opt);
      } else if(open_left_arrow(l_type, visited, opt, &opened)) {
        if(opened != NULL)
        {
          type_visit_t next = { l_type, visited };
          pair = uniform_nominal_concrete_cap_rec(opened, &next, memo, opt);
          ast_free_unattached(opened);
        }
      }

      if(pair.cap != TK_NONE)
        alias_memo_add(memo, l_type, cap_pair_pack(pair));

      return pair;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      cap_pair_t single = none;

      for(ast_t* child = ast_child(l_type); child != NULL;
        child = ast_sibling(child))
      {
        cap_pair_t c = uniform_nominal_concrete_cap_rec(child, visited, memo,
          opt);

        if(c.cap == TK_NONE)
          return none;

        if(single.cap == TK_NONE)
          single = c;
        else if((c.cap != single.cap) || (c.eph != single.eph))
          return none;
      }

      return single;
    }

    default:
      return none;
  }
}

static cap_pair_t uniform_nominal_concrete_cap(ast_t* l_type,
  const type_visit_t* visited, pass_opt_t* opt)
{
  alias_memo_t* memo = NULL;
  cap_pair_t pair = uniform_nominal_concrete_cap_rec(l_type, visited, &memo,
    opt);
  alias_memo_free(memo);
  return pair;
}

static ast_t* open_deferred_left(ast_t* left, pass_opt_t* opt,
  cap_pair_t* nom_cap_out)
{
  ast_t* opened = alias_open_blocked(left) ? NULL :
    viewpoint_or_alias_open(left, opt);
  *nom_cap_out = uniform_nominal_concrete_cap(
    (opened != NULL) ? opened : left, NULL, opt);
  return opened;
}

static bool deferred_left_is_ref(ast_t* left, ast_t* opened, cap_pair_t nom_cap,
  pass_opt_t* opt)
{
  if(nom_cap.cap == TK_REF)
    return true;

  ast_t* origin = (opened != NULL) ? opened : left;
  return !alias_open_blocked(origin) && view_is_ref(origin, opt);
}

static void normalize_arrow_left_cap(ast_t* arrow, ast_t* pos, cap_pair_t cap)
{
  ast_t* old_left = ast_child(arrow);

  if((ast_id(old_left) != cap.cap) ||
    (ast_bare_cap_eph(old_left) != cap.eph))
    ast_replace(&old_left, ast_from_bare_cap(pos, cap.cap, cap.eph));

  ast_clearflag(arrow, AST_FLAG_ARROW_BUILT);

  if(cap.eph == TK_NONE)
  {
    ast_t* ctx = ast_arrow_view_ctx(arrow);

    if(ctx != NULL)
      ast_remove(ctx);
  }
}

static void normalize_deferred_ctx_type(ast_t** typep, void* env)
{
  normalize_deferred_arrows(typep, (pass_opt_t*)env);
}

typedef enum deferred_arrow_mode_t
{
  DEFERRED_NORMALIZE,
  DEFERRED_REDUCE,
  DEFERRED_REDUCE_RESOLVE_STEPS
} deferred_arrow_mode_t;

static void apply_deferred_arrow_left(ast_t* arrow, ast_t* pos,
  cap_pair_t nom_cap, ast_t* opened, ast_t* explicit_left, pass_opt_t* opt)
{
  if(nom_cap.cap != TK_NONE)
  {
    normalize_arrow_left_cap(arrow, pos, nom_cap);

    if(nom_cap.eph == TK_EPHEMERAL)
      viewpoint_ctx_each_type(arrow, normalize_deferred_ctx_type, opt);

    return;
  }

  ast_t* replacement = NULL;

  // Unwrap only leaf TK_TYPEPARAMREF results from `opened`; splicing compound
  // or nominal alias bodies into a deferred arrow's left side would duplicate
  // alias DAGs into exponential ASTs.
  if((opened != NULL) && (ast_id(opened) == TK_TYPEPARAMREF))
    replacement = opened;
  else if(explicit_left != NULL)
    replacement = explicit_left;

  if(replacement != NULL)
  {
    ast_t* old_left = ast_child(arrow);
    ast_replace(&old_left, ast_dup(replacement));

    if(explicit_left != NULL)
      ast_arrow_mark_provenance(arrow);
  }

  viewpoint_ctx_each_type(arrow, normalize_deferred_ctx_type, opt);
}

// `can_reduce_verified` holds when an enclosing non-recorded TK_ARROW already
// passed `viewpoint_can_reduce_arrow_in(..., in_typeargs)` and traversal has
// not crossed into `TK_TYPEARGS` (which `has_closed_alias` does not descend
// into) or descended below a recorded-steps arrow (for which
// `viewpoint_can_reduce_arrow_in` skips `viewpoint_typeparams_have_caps`).
// In DEFERRED_NORMALIZE mode, right-hand sides stay uncompacted and aliases
// stay unexpanded.
static void walk_deferred_arrows(ast_t** astp, deferred_arrow_mode_t mode,
  bool in_typeargs, bool can_reduce_verified, pass_opt_t* opt)
{
  ast_t* ast = *astp;

  if(ast_id(ast) == TK_ARROW)
  {
    if(!can_reduce_verified && !viewpoint_can_reduce_arrow_in(ast, in_typeargs))
    {
      if(in_typeargs && arrow_caps_and_names_ready(ast))
      {
        ast_t* left = ast_child(ast);
        walk_deferred_arrows(&left, DEFERRED_NORMALIZE, true, false, opt);
        ast_t* right = ast_childidx(ast, 1);
        walk_deferred_arrows(&right, DEFERRED_NORMALIZE, true, false, opt);
      }

      return;
    }

    if(viewpoint_recorded_type(ast) != NULL)
    {
      if(mode == DEFERRED_NORMALIZE)
      {
        ast_t* right = ast_childidx(ast, 1);
        walk_deferred_arrows(&right, mode, in_typeargs, false, opt);
        return;
      }

      ast_t* r_type = viewpoint_reduce_impl(ast, ast_child(ast), in_typeargs,
        mode == DEFERRED_REDUCE_RESOLVE_STEPS, opt);

      if(r_type != NULL)
        ast_replace(astp, r_type);

      return;
    }

    if(mode == DEFERRED_NORMALIZE)
    {
      ast_t* left = ast_child(ast);
      walk_deferred_arrows(&left, DEFERRED_REDUCE, in_typeargs, true, opt);

      ast_t* right = ast_childidx(ast, 1);
      walk_deferred_arrows(&right, DEFERRED_NORMALIZE, in_typeargs, true, opt);

      cap_pair_t nom_cap = { TK_NONE, TK_NONE };
      ast_t* opened = open_deferred_left(left, opt, &nom_cap);

      if(arrow_mods_empty(ast) &&
        deferred_left_is_ref(left, opened, nom_cap, opt))
      {
        ast_free_unattached(opened);
        ast_t* inner = ast_take(right);
        ast_replace(astp, inner);
        return;
      }

      apply_deferred_arrow_left(ast, left, nom_cap, opened, NULL, opt);
      ast_free_unattached(opened);
      return;
    }

    ast_t* left = ast_child(ast);
    walk_deferred_arrows(&left, mode, in_typeargs, true, opt);
    ast_t* r_type = viewpoint_reduce_impl(ast, left, in_typeargs,
      mode == DEFERRED_REDUCE_RESOLVE_STEPS, opt);

    if(r_type != NULL)
      ast_replace(astp, r_type);

    return;
  }

  if(!viewpoint_defers_arrow_container(ast))
    return;

  if(ast_id(ast) == TK_TYPEARGS)
  {
    in_typeargs = true;
    can_reduce_verified = false;
  }

  ast_t* child = ast_child(ast);

  while(child != NULL)
  {
    bool was_arrow = (ast_id(child) == TK_ARROW);
    walk_deferred_arrows(&child, mode, in_typeargs, can_reduce_verified, opt);

    if(was_arrow)
      child = typeexpr_hoist_same_kind_child(child);

    child = ast_sibling(child);
  }
}

void viewpoint_reduce_deferred_arrows(ast_t** astp, bool in_typeargs,
  pass_opt_t* opt)
{
  walk_deferred_arrows(astp, DEFERRED_REDUCE, in_typeargs, false, opt);
}

static void normalize_deferred_arrows(ast_t** astp, pass_opt_t* opt)
{
  walk_deferred_arrows(astp, DEFERRED_NORMALIZE, true, false, opt);
}

static void finish_resolved_steps(ast_t** resolvedp, bool in_typeargs,
  pass_opt_t* opt)
{
  ast_t* resolved = *resolvedp;

  // Use DEFERRED_REDUCE (not DEFERRED_REDUCE_RESOLVE_STEPS) so any recursive
  // recorded-steps arrow returned by add_steps stays deferred and cannot loop.
  if((ast_id(resolved) != TK_ARROW) ||
    (viewpoint_recorded_type(resolved) == NULL))
    walk_deferred_arrows(resolvedp, DEFERRED_REDUCE, in_typeargs, false, opt);

  hoist_same_kind_tree(*resolvedp);
}

static ast_t* reduce_recursive_alias_arrow(ast_t* arrow, ast_t* left,
  bool resolve_steps, pass_opt_t* opt)
{
  pony_assert(viewpoint_recorded_type(arrow) == NULL);

  ast_t* cur = arrow;
  ast_t* cur_left = left;
  bool next_can_reduce_verified = false;
  cap_pair_t nom_cap = { TK_NONE, TK_NONE };
  ast_t* opened = NULL;

  while(true)
  {
    opened = open_deferred_left(cur_left, opt, &nom_cap);

    if(!arrow_mods_empty(cur) ||
      !deferred_left_is_ref(cur_left, opened, nom_cap, opt))
      break;

    ast_free_unattached(opened);
    opened = NULL;

    ast_t* next = ast_childidx(cur, 1);

    if((ast_id(next) == TK_ARROW) &&
      (viewpoint_recorded_type(next) == NULL) &&
      arrow_mods_empty(next) &&
      (ast_id(ast_child(next)) != TK_ARROW) &&
      !viewpoint_defers_arrow_container(ast_child(next)) &&
      (next_can_reduce_verified || viewpoint_can_reduce_arrow_in(next, true)))
    {
      next_can_reduce_verified = true;
      cur = next;
      cur_left = ast_child(next);
      continue;
    }

    ast_t* res = ast_dup(next);
    walk_deferred_arrows(&res,
      resolve_steps ? DEFERRED_REDUCE_RESOLVE_STEPS : DEFERRED_REDUCE,
      true, false, opt);
    return res;
  }

  ast_t* result = ast_dup(cur);
  ast_t* explicit_left = (cur_left != ast_child(cur)) ? cur_left : NULL;
  apply_deferred_arrow_left(result, cur_left, nom_cap, opened, explicit_left,
    opt);
  ast_free_unattached(opened);

  ast_t* new_right = ast_childidx(result, 1);
  normalize_deferred_arrows(&new_right, opt);
  return result;
}

static ast_t* viewpoint_reduce_impl(ast_t* arrow, ast_t* left, bool in_typeargs,
  bool resolve_steps, pass_opt_t* opt)
{
  pony_assert(ast_id(arrow) == TK_ARROW);
  ast_t* right = ast_childidx(arrow, 1);

  if(viewpoint_recorded_type(arrow) != NULL)
  {
    if(!resolve_steps && in_typeargs &&
      (leads_to_recursive_alias(right, false) ||
        leads_to_unfolding_alias(right)))
    {
      pony_assert(ast_id(ast_child(arrow)) == TK_REF);
      ast_t* deferred = ast_dup(arrow);
      ast_t* new_right = ast_childidx(deferred, 1);
      normalize_deferred_arrows(&new_right, opt);
      return deferred;
    }

    ast_t* copy = ast_dup(arrow);
    ast_t* copy_right = ast_childidx(copy, 1);
    walk_deferred_arrows(&copy_right,
      resolve_steps ? DEFERRED_REDUCE_RESOLVE_STEPS : DEFERRED_REDUCE,
      in_typeargs, false, opt);
    ast_t* resolved = viewpoint_only_steps(copy, opt);

    if(resolved != NULL)
    {
      ast_free_unattached(copy);
      finish_resolved_steps(&resolved, in_typeargs, opt);
      return resolved;
    }

    if(in_typeargs && (leads_to_recursive_alias(copy_right, false) ||
      leads_to_unfolding_alias(copy_right)))
      return copy;

    ast_free_unattached(copy);
    return NULL;
  }

  if(in_typeargs && (leads_to_recursive_alias(right, false) ||
    leads_to_unfolding_alias(left) || leads_to_unfolding_alias(right)))
    return reduce_recursive_alias_arrow(arrow, left, resolve_steps, opt);

  ast_t* result = viewpoint_rebuild_arrow(arrow, left, right, opt);

  if((result == NULL) && in_typeargs &&
    (leads_to_recursive_alias(left, true) ||
      leads_to_recursive_alias(right, true)))
    return reduce_recursive_alias_arrow(arrow, left, resolve_steps, opt);

  if(result != NULL)
    hoist_same_kind_tree(result);

  return result;
}

ast_t* viewpoint_reduce(ast_t* arrow, ast_t* left, bool in_typeargs,
  pass_opt_t* opt)
{
  return viewpoint_reduce_impl(arrow, left, in_typeargs, false, opt);
}

ast_t* viewpoint_reduce_resolve_steps(ast_t* arrow, bool in_typeargs,
  pass_opt_t* opt)
{
  return viewpoint_reduce_impl(arrow, ast_child(arrow), in_typeargs, true, opt);
}

static bool arrow_can_open_node(ast_t* type)
{
  ast_t* cur = type;

  while(ast_id(cur) == TK_ARROW)
  {
    AST_GET_CHILDREN(cur, left, right);

    switch(ast_id(left))
    {
      case TK_TYPEALIASREF:
      case TK_UNIONTYPE:
      case TK_ISECTTYPE:
        return true;

      case TK_TUPLETYPE:
        return false;

      case TK_ARROW:
        if(arrow_can_open_node(left))
          return true;
        break;

      default: {}
    }

    cur = right;
  }

  switch(ast_id(cur))
  {
    case TK_TYPEALIASREF:
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      return true;

    default:
      return false;
  }
}

bool viewpoint_can_open(ast_t* type)
{
  if(ast_id(type) != TK_ARROW)
    return false;

  return arrow_can_open_node(type) &&
    viewpoint_typeparams_have_caps(type) && names_resolved(type);
}

ast_t* viewpoint_open(ast_t* type, pass_opt_t* opt)
{
  if(!viewpoint_can_open(type))
    return NULL;

  AST_GET_CHILDREN(type, left, right);
  ast_t* result = viewpoint_rebuild_arrow(type, left, right, opt);

  if((result != NULL) && type_same_tree(result, type))
  {
    ast_free_unattached(result);
    return NULL;
  }

  return result;
}

static bool arrow_spine_has_alias(ast_t* arrow)
{
  while(ast_id(arrow) == TK_ARROW)
  {
    AST_GET_CHILDREN(arrow, left, right);

    if((ast_id(left) == TK_TYPEALIASREF) ||
      ((ast_id(left) == TK_ARROW) && arrow_spine_has_alias(left)))
      return true;

    arrow = right;
  }

  return ast_id(arrow) == TK_TYPEALIASREF;
}

static ast_t* unfold_arrow_spine_aliases(ast_t* arrow, pass_opt_t* opt);

static ast_t* unfold_arrow_spine_lefts(ast_t* node, bool* failed,
  pass_opt_t* opt)
{
  if(ast_id(node) != TK_ARROW)
    return NULL;

  AST_GET_CHILDREN(node, left, right);
  ast_t* new_left = NULL;

  if((ast_id(left) == TK_ARROW) && arrow_spine_has_alias(left))
  {
    new_left = unfold_arrow_spine_aliases(left, opt);

    if(new_left == NULL)
    {
      *failed = true;
      return NULL;
    }
  }

  ast_t* new_right = unfold_arrow_spine_lefts(right, failed, opt);

  if(*failed)
  {
    ast_free_unattached(new_left);
    return NULL;
  }

  if((new_left == NULL) && (new_right == NULL))
    return NULL;

  // Duplicate arrow nodes so flags, mods, and view contexts stay intact.
  ast_t* copy = ast_dup(node);

  if(new_left != NULL)
  {
    ast_t* copy_left = ast_child(copy);
    ast_replace(&copy_left, new_left);
  }

  if(new_right != NULL)
  {
    ast_t* copy_right = ast_childidx(copy, 1);
    ast_replace(&copy_right, new_right);
  }

  return copy;
}

static ast_t* unfold_arrow_spine_aliases(ast_t* arrow, pass_opt_t* opt)
{
  pony_assert(ast_id(arrow) == TK_ARROW);

  if(!viewpoint_can_reduce_arrow(arrow))
    return NULL;

  if(viewpoint_recorded_type(arrow) != NULL)
    return viewpoint_only_steps(arrow, opt);

  bool failed = false;
  ast_t* prepared = unfold_arrow_spine_lefts(arrow, &failed, opt);

  if(failed)
    return NULL;

  ast_t* src = (prepared != NULL) ? prepared : arrow;
  AST_GET_CHILDREN(src, left, right);
  ast_t* rebuilt = viewpoint_rebuild_arrow(src, left, right, opt);
  ast_free_unattached(prepared);
  return rebuilt;
}

ast_t* viewpoint_unfold_spine_aliases(ast_t* arrow, pass_opt_t* opt)
{
  if((ast_id(arrow) != TK_ARROW) || !arrow_spine_has_alias(arrow))
    return NULL;

  ast_t* rebuilt = unfold_arrow_spine_aliases(arrow, opt);

  if((rebuilt == NULL) || type_same_tree(rebuilt, arrow))
  {
    ast_free_unattached(rebuilt);
    return NULL;
  }

  return rebuilt;
}

bool viewpoint_left_is_known(ast_t* arrow)
{
  pony_assert(ast_id(arrow) == TK_ARROW);
  return is_plain_cap_token(ast_child(arrow));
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

static void open_members(ast_t** astp, bool* changed, pass_opt_t* opt)
{
  if(!has_viewpoint_to_open(*astp))
    return;

  if(ast_id(*astp) == TK_ARROW)
  {
    ast_t* opened = viewpoint_open(*astp, opt);

    if(opened != NULL)
    {
      ast_replace(astp, opened);
      *changed = true;
    }

    return;
  }

  ast_t* child = ast_child(*astp);

  while(child != NULL)
  {
    bool was_arrow = (ast_id(child) == TK_ARROW);
    open_members(&child, changed, opt);

    if(was_arrow)
      child = typeexpr_hoist_same_kind_child(child);

    child = ast_sibling(child);
  }
}

ast_t* viewpoint_open_members(ast_t* type, pass_opt_t* opt)
{
  if(!has_viewpoint_to_open(type))
    return NULL;

  ast_t* result = ast_dup(type);
  bool changed = false;
  open_members(&result, &changed, opt);

  if(!changed)
  {
    ast_free_unattached(result);
    return NULL;
  }

  return result;
}

ast_t* viewpoint_or_alias_open(ast_t* type, pass_opt_t* opt)
{
  return (ast_id(type) == TK_TYPEALIASREF) ? typealias_unfold(type) :
    viewpoint_open(type, opt);
}

typedef struct leaf_visit_t
{
  ast_t* alias_ref;
  unsigned int tuple_depth;
  bool cycled_in_tuple;
  struct leaf_visit_t* prev;
} leaf_visit_t;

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

static bool is_varying_downgrade(viewpoint_downgrade_t downgrade)
{
  return (downgrade == VIEWPOINT_DOWNGRADE_VARIES) ||
    (downgrade == VIEWPOINT_DOWNGRADE_EXCEPT_ISO);
}

// Replaces `iso^`/`trn^` with `val` only for ALWAYS; valid only for checks
// where adding `val` for VARIES or EXCEPT_ISO cannot change the result.
static void downgrade_always_left_caps(viewpoint_downgrade_t downgrade,
  token_id* caps, token_id* ephs, int* count)
{
  if(downgrade != VIEWPOINT_DOWNGRADE_ALWAYS)
    return;

  // Rewrite in place: each pair is read before any write can reach it, and the
  // output has at most `n` pairs so add_cap_pair cannot overflow CAP_SPLIT_MAX.
  int n = *count;
  pony_assert(n <= CAP_SPLIT_MAX);
  *count = 0;

  for(int i = 0; i < n; i++)
  {
    token_id cap = caps[i];
    token_id eph = ephs[i];
    apply_eph_val_cap(true, &cap, &eph);

    bool ok = add_cap_pair(cap, eph, caps, ephs, count);
    pony_assert(ok);
    (void)ok;
  }
}

static void arrow_always_downgrade_left_caps(ast_t* arrow, token_id* caps,
  token_id* ephs, int* count, pass_opt_t* opt)
{
  if(!caps_have_pair_ephemeral_isolated(caps, ephs, *count))
    return;

  downgrade_always_left_caps(viewpoint_arrow_downgrade(arrow, opt), caps, ephs,
    count);
}

static bool add_combined_pair(ast_t* arrow, token_id lc, token_id le,
  token_id rc, token_id re, bool apply_mods, bool skip_unreadable,
  token_id* caps, token_id* ephs, int* count)
{
  if(!cap_view_upper(lc, le, &rc, &re))
    return skip_unreadable;

  // A whole-type `!` or `^` applies to each adapted capability before any
  // caller joins them: (iso^)! is iso, which isn't below val, although iso^ is.
  if(apply_mods)
    arrow_mods_apply_pair(arrow, &rc, &re);

  return add_cap_pair(rc, re, caps, ephs, count);
}

static bool combine_arrow_caps(ast_t* arrow, viewpoint_downgrade_t downgrade,
  const token_id* l_caps, const token_id* l_ephs, int l_count,
  const token_id* r_caps, const token_id* r_ephs, int r_count,
  bool with_mods, bool skip_unreadable, token_id* caps, token_id* ephs,
  int* count)
{
  bool apply_mods = with_mods && !arrow_mods_empty(arrow);
  bool val_done = false;

  for(int i = 0; i < l_count; i++)
  {
    token_id lc = l_caps[i];
    token_id le = l_ephs[i];
    bool eph_iso = pair_is_ephemeral_isolated(lc, le);

    if(eph_iso && (downgrade == VIEWPOINT_DOWNGRADE_ALWAYS))
    {
      lc = TK_VAL;
      le = TK_NONE;
      eph_iso = false;
    }

    bool is_val = (lc == TK_VAL) && (le == TK_NONE);

    if(is_val && val_done)
      continue;

    bool add_val = eph_iso && (downgrade == VIEWPOINT_DOWNGRADE_VARIES) &&
      !val_done;

    for(int j = 0; j < r_count; j++)
    {
      token_id rc = r_caps[j];
      token_id re = r_ephs[j];
      pony_assert(!is_cap_set(rc));

      if(eph_iso && (downgrade == VIEWPOINT_DOWNGRADE_EXCEPT_ISO))
      {
        token_id norm_rc = rc;
        token_id norm_re = re;
        cap_aliasing(&norm_rc, &norm_re);

        token_id eff_lc = (norm_rc == TK_ISO) ? lc : TK_VAL;
        token_id eff_le = (norm_rc == TK_ISO) ? le : TK_NONE;

        if(!add_combined_pair(arrow, eff_lc, eff_le, rc, re, apply_mods,
          skip_unreadable, caps, ephs, count))
          return false;
      } else {
        if(!add_combined_pair(arrow, lc, le, rc, re, apply_mods,
          skip_unreadable, caps, ephs, count))
          return false;

        if(add_val)
        {
          if(!add_combined_pair(arrow, TK_VAL, TK_NONE, rc, re, apply_mods,
            skip_unreadable, caps, ephs, count))
            return false;
        }
      }
    }

    if(is_val || add_val)
      val_done = true;
  }

  return true;
}

bool viewpoint_arrow_combine_caps_downgrade(ast_t* arrow,
  viewpoint_downgrade_t downgrade,
  const token_id* l_caps, const token_id* l_ephs, int l_count,
  const token_id* r_caps, const token_id* r_ephs, int r_count,
  token_id* caps, token_id* ephs, int* count)
{
  pony_assert(ast_id(arrow) == TK_ARROW);
  return combine_arrow_caps(arrow, downgrade, l_caps, l_ephs, l_count,
    r_caps, r_ephs, r_count, true, true, caps, ephs, count);
}

bool viewpoint_arrow_combine_caps(ast_t* arrow,
  const token_id* l_caps, const token_id* l_ephs, int l_count,
  const token_id* r_caps, const token_id* r_ephs, int r_count,
  token_id* caps, token_id* ephs, int* count, pass_opt_t* opt)
{
  pony_assert(ast_id(arrow) == TK_ARROW);

  viewpoint_downgrade_t downgrade =
    caps_have_pair_ephemeral_isolated(l_caps, l_ephs, l_count) ?
    viewpoint_ephemeral_arrow_downgrade(arrow, opt) :
    VIEWPOINT_DOWNGRADE_NEVER;

  return combine_arrow_caps(arrow, downgrade, l_caps, l_ephs, l_count,
    r_caps, r_ephs, r_count, true, true, caps, ephs, count);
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
    case TK_ISO:
    case TK_TRN:
      if(ast_bare_cap_eph(l_type) != TK_EPHEMERAL)
        return false;

      if(is_concrete != NULL)
        *is_concrete = true;
      return true;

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

      // viewpoint_arrow_downgrade would look at `left` a second time, which
      // takes time exponential in the number of nested viewpoints.
      if(viewpoint_left_is_ephemeral_isolated_impl(right, NULL, visited, opt) ||
        (viewpoint_left_is_ephemeral_isolated_impl(left, NULL, visited, opt) &&
        (viewpoint_ephemeral_arrow_downgrade(l_type, opt) !=
          VIEWPOINT_DOWNGRADE_ALWAYS)))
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

static void ctx_visit_slot(ast_t* slot, viewpoint_ctx_visit_t visit,
  void* env)
{
  if(ast_id(slot) == TK_NONE)
    return;

  ast_t* parent = ast_parent(slot);
  visit(&slot, env);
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
  ctx_visit_slot(leaf, visit, env);

  for(; seg != NULL; seg = ast_sibling(seg))
  {
    ast_t* gate = ast_child(seg);
    ast_t* sibs = ast_sibling(gate);
    ctx_visit_slot(gate, visit, env);

    if(ast_id(sibs) != TK_VIEWSIBS)
      continue;

    for(ast_t* sib = ast_child(sibs); sib != NULL; sib = ast_sibling(sib))
    {
      ast_t* c = sib;
      visit(&c, env);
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

static bool ctx_sibs_within(ast_t* a, ast_t* b, viewpoint_same_type_t same,
  void* env)
{
  for(ast_t* a_sib = ast_child(a); a_sib != NULL; a_sib = ast_sibling(a_sib))
  {
    ast_t* b_sib = ast_child(b);

    while((b_sib != NULL) && !same(a_sib, b_sib, env))
      b_sib = ast_sibling(b_sib);

    if(b_sib == NULL)
      return false;
  }

  return true;
}

// Whether `a` and `b` list the same siblings. Their order means nothing: the
// downgrade depends on whether any of them is non-sendable.
static bool ctx_sibs_same(ast_t* a, ast_t* b, viewpoint_same_type_t same,
  void* env)
{
  // One tuple gives its siblings in one order, so try that first.
  ast_t* a_sib = ast_child(a);
  ast_t* b_sib = ast_child(b);

  while((a_sib != NULL) && (b_sib != NULL) && same(a_sib, b_sib, env))
  {
    a_sib = ast_sibling(a_sib);
    b_sib = ast_sibling(b_sib);
  }

  return ((a_sib == NULL) && (b_sib == NULL)) ||
    (ctx_sibs_within(a, b, same, env) && ctx_sibs_within(b, a, same, env));
}

// Whether two view contexts, either of which can be NULL, have the same
// segments.
static bool ctx_segs_same(ast_t* a, ast_t* b, viewpoint_same_type_t same,
  void* env)
{
  ast_t* a_seg = (a != NULL) ? ast_childidx(a, 1) : NULL;
  ast_t* b_seg = (b != NULL) ? ast_childidx(b, 1) : NULL;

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

    if(!ctx_sibs_same(a_sibs, b_sibs, same, env))
      return false;
  }

  return (a_seg == NULL) && (b_seg == NULL);
}

// Whether each segment of the view context `a` has one in `b` with the same
// gate and at least its siblings.
static bool ctx_segs_within(ast_t* a, ast_t* b, viewpoint_same_type_t same,
  void* env)
{
  for(ast_t* a_seg = ast_childidx(a, 1); a_seg != NULL;
    a_seg = ast_sibling(a_seg))
  {
    ast_t* a_gate = ast_child(a_seg);
    ast_t* a_sibs = ast_sibling(a_gate);
    ast_t* b_seg = ast_childidx(b, 1);

    for(; b_seg != NULL; b_seg = ast_sibling(b_seg))
    {
      ast_t* b_gate = ast_child(b_seg);
      ast_t* b_sibs = ast_sibling(b_gate);

      if(ctx_slot_same(a_gate, b_gate, same, env) &&
        ((ast_id(b_sibs) == TK_VIEWFORCED) ||
          ((ast_id(a_sibs) == TK_VIEWSIBS) &&
            ctx_sibs_within(a_sibs, b_sibs, same, env))))
        break;
    }

    if(b_seg == NULL)
      return false;
  }

  return true;
}

static bool ctx_same(ast_t* a, ast_t* b, viewpoint_same_type_t same, void* env)
{
  if((a == NULL) || (b == NULL))
    return a == b;

  return ctx_slot_same(ast_child(a), ast_child(b), same, env) &&
    ctx_segs_same(a, b, same, env);
}

bool viewpoint_arrow_same_marks(ast_t* a, ast_t* b, viewpoint_same_type_t same,
  void* env)
{
  pony_assert(ast_id(a) == TK_ARROW);
  pony_assert(ast_id(b) == TK_ARROW);

  return arrow_mods_equal(a, b) &&
    ctx_same(ast_arrow_view_ctx(a), ast_arrow_view_ctx(b), same, env);
}

static bool same_ctx_type(ast_t* a, ast_t* b, void* env)
{
  (void)env;
  return type_assume_same(a, b, true);
}

// Whether an arrow is a view through ref, val or box and nothing else.
static bool arrow_is_plain_view(ast_t* arrow)
{
  if(ast_id(arrow) != TK_ARROW)
    return false;

  token_id left = ast_id(ast_child(arrow));

  return ((left == TK_REF) || (left == TK_VAL) || (left == TK_BOX)) &&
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
      if(ast_bare_cap_eph(left) == TK_EPHEMERAL)
        return downgrade != VIEWPOINT_DOWNGRADE_ALWAYS;
      return true;

    case TK_REF:
      return true;

    case TK_THISTYPE:
      return viewpoint_this_node_can_be_ref(left, opt);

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
    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
    {
      token_id caps[CAP_SPLIT_MAX];
      token_id ephs[CAP_SPLIT_MAX];
      int count = 0;

      if(!viewpoint_possible_caps(left, caps, ephs, &count, opt) ||
        (count == 0))
        return true;

      downgrade_always_left_caps(downgrade, caps, ephs, &count);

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
  return arrow_left_can_pass_mutable_impl(ast_child(arrow), d, NULL, opt);
}

// Whether every instantiation of `left` is `val` or `tag`, which forces every
// leaf adapted through `left->` to be sendable. An iso^ or a trn^ counts as
// itself here, although a downgrade can make it adapt as `val`.
static bool arrow_left_forces_sendable(ast_t* left,
  const type_visit_t* visited, pass_opt_t* opt)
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
      bool ok = arrow_left_forces_sendable(unfolded, &next, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(left); child != NULL;
        child = ast_sibling(child))
      {
        if(!arrow_left_forces_sendable(child, visited, opt))
          return false;
      }
      return ast_child(left) != NULL;

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    case TK_ARROW:
    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
    {
      token_id caps[CAP_SPLIT_MAX];
      token_id ephs[CAP_SPLIT_MAX];
      int count = 0;

      if(!viewpoint_possible_caps(left, caps, ephs, &count, opt) ||
        (count == 0))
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

#define TUPLE_MEMO_FALSE ((const void*)(uintptr_t)1)
#define TUPLE_MEMO_TRUE  ((const void*)(uintptr_t)2)

static bool type_contains_tuple_impl(ast_t* type, const type_visit_t* visited,
  alias_memo_t** memo, bool* hit_cycle)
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
        if(type_contains_tuple_impl(child, visited, memo, hit_cycle))
          return true;
      }
      return false;

    case TK_TYPEALIASREF:
    {
      if(type_visit_contains_alias(visited, type))
      {
        *hit_cycle = true;
        return false;
      }

      const void* cached = NULL;

      if((memo != NULL) && alias_memo_get(*memo, type, &cached))
        return cached == TUPLE_MEMO_TRUE;

      ast_t* unfolded = typealias_unfold_nested(type);

      if(unfolded == NULL)
        return false;

      type_visit_t next = { type, visited };
      bool sub_cycle = false;
      bool has = type_contains_tuple_impl(unfolded, &next, memo, &sub_cycle);
      ast_free_unattached(unfolded);

      if(sub_cycle)
        *hit_cycle = true;
      else if(memo != NULL)
        alias_memo_add(memo, type, has ? TUPLE_MEMO_TRUE : TUPLE_MEMO_FALSE);

      return has;
    }

    case TK_ARROW:
      return type_contains_tuple_impl(ast_childidx(type, 1), visited, memo,
        hit_cycle);

    default:
      return false;
  }
}

static bool type_contains_tuple(ast_t* type)
{
  alias_memo_t* memo = NULL;
  bool hit_cycle = false;
  bool has = type_contains_tuple_impl(type, NULL, &memo, &hit_cycle);
  alias_memo_free(memo);
  return has;
}

typedef struct tuple_memo_t
{
  astlist_t* active_tps;
  size_t tp_depth;
  astlist_t* done_true_tps;
  astlist_t* done_false_tps;
  alias_memo_t* done_aliases;
  alias_memo_t* done_contains_tuple;
} tuple_memo_t;

static size_t tuple_active_tp_depth(astlist_t* active, size_t depth,
  ast_t* def)
{
  size_t d = depth;

  for(astlist_t* p = active; p != NULL; p = astlist_next(p))
  {
    d--;

    if(astlist_data(p) == def)
      return d;
  }

  return SIZE_MAX;
}

static bool type_can_be_tuple_rec(ast_t* type, const type_visit_t* visited,
  tuple_memo_t* memo, size_t* min_tp_cycle, bool* hit_alias_cycle,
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

      // The type parameters in `visited` are roots.
      if(type_visit_contains_node(visited, root))
      {
        *min_tp_cycle = 0;
        return true;
      }

      size_t active_d = tuple_active_tp_depth(memo->active_tps, memo->tp_depth,
        def);

      if(active_d != SIZE_MAX)
      {
        if(active_d < *min_tp_cycle)
          *min_tp_cycle = active_d;

        return true;
      }

      if(astlist_find(memo->done_true_tps, def) != NULL)
        return true;

      if(astlist_find(memo->done_false_tps, def) != NULL)
        return false;

      size_t my_depth = memo->tp_depth;
      memo->active_tps = astlist_push(memo->active_tps, def);
      memo->tp_depth++;
      size_t sub_min = SIZE_MAX;
      bool sub_alias = false;
      bool can = type_can_be_tuple_rec(constraint, visited, memo, &sub_min,
        &sub_alias, opt);
      ast_t* popped = NULL;
      memo->active_tps = astlist_pop(memo->active_tps, &popped);
      memo->tp_depth--;

      if(!sub_alias && (sub_min >= my_depth))
      {
        if(can)
          memo->done_true_tps = astlist_push(memo->done_true_tps, def);
        else
          memo->done_false_tps = astlist_push(memo->done_false_tps, def);
      } else {
        if(sub_alias)
          *hit_alias_cycle = true;

        if(sub_min < *min_tp_cycle)
          *min_tp_cycle = sub_min;
      }

      return can;
    }

    case TK_TYPEALIASREF:
    {
      if(type_visit_contains_alias(visited, type))
      {
        *hit_alias_cycle = true;
        return false;
      }

      const void* cached = NULL;

      if(alias_memo_get(memo->done_aliases, type, &cached))
        return cached == TUPLE_MEMO_TRUE;

      ast_t* unfolded = typealias_unfold_nested(type);

      if(unfolded == NULL)
        return true;

      type_visit_t next = { type, visited };
      size_t sub_min = SIZE_MAX;
      bool sub_alias = false;
      bool can = type_can_be_tuple_rec(unfolded, &next, memo, &sub_min,
        &sub_alias, opt);
      ast_free_unattached(unfolded);

      if(!sub_alias && (sub_min == SIZE_MAX))
      {
        alias_memo_add(&memo->done_aliases, type,
          can ? TUPLE_MEMO_TRUE : TUPLE_MEMO_FALSE);
      } else {
        if(sub_alias)
          *hit_alias_cycle = true;

        if(sub_min < *min_tp_cycle)
          *min_tp_cycle = sub_min;
      }

      return can;
    }

    case TK_ARROW:
      return type_can_be_tuple_rec(ast_childidx(type, 1), visited, memo,
        min_tp_cycle, hit_alias_cycle, opt);

    case TK_UNIONTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(type_can_be_tuple_rec(child, visited, memo, min_tp_cycle,
          hit_alias_cycle, opt))
          return true;
      }
      return false;

    case TK_ISECTTYPE:
    {
      bool all_can = true;

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        bool ct_cycle = false;

        if(type_contains_tuple_impl(child, NULL, &memo->done_contains_tuple,
          &ct_cycle))
          return true;

        if(all_can &&
          !type_can_be_tuple_rec(child, visited, memo, min_tp_cycle,
            hit_alias_cycle, opt))
          all_can = false;
      }

      return all_can;
    }

    default:
      return false;
  }
}

static bool type_can_be_tuple_visited(ast_t* type, const type_visit_t* visited,
  pass_opt_t* opt)
{
  tuple_memo_t memo = { NULL, 0, NULL, NULL, NULL, NULL };
  size_t min_tp_cycle = SIZE_MAX;
  bool hit_alias_cycle = false;
  bool can = type_can_be_tuple_rec(type, visited, &memo, &min_tp_cycle,
    &hit_alias_cycle, opt);
  pony_assert(memo.active_tps == NULL);
  pony_assert(memo.tp_depth == 0);
  astlist_free(memo.done_true_tps);
  astlist_free(memo.done_false_tps);
  alias_memo_free(memo.done_aliases);
  alias_memo_free(memo.done_contains_tuple);
  return can;
}

bool type_can_be_tuple(ast_t* type, pass_opt_t* opt)
{
  return type_can_be_tuple_visited(type, NULL, opt);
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

      ast_t* unfolded = typealias_unfold(type);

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

// The largest number of non-sendable leaves that a view can have when what it
// adapts has two or more, and its left side has one of these capabilities. 2
// means two or more. An `iso` or `val` left side gives only sendable leaves. A
// `trn^` adapts as itself where one leaf isn't sendable, and as `val` where two
// aren't.
static unsigned int caps_max_non_sendable(const token_id* caps,
  const token_id* ephs, int count)
{
  unsigned int max = (count > 0) ? 0 : 2;

  for(int i = 0; i < count; i++)
  {
    token_id cap = caps[i];
    token_id eph = ephs[i];
    cap_aliasing(&cap, &eph);

    if((cap == TK_ISO) || (cap == TK_VAL))
      continue;

    if((cap != TK_TRN) || (eph != TK_EPHEMERAL))
      return 2;

    max = 1;
  }

  return max;
}

static unsigned int left_max_non_sendable(ast_t* left, pass_opt_t* opt)
{
  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;

  if(!viewpoint_possible_caps(left, caps, ephs, &count, opt))
    return 2;

  return caps_max_non_sendable(caps, ephs, count);
}

// The left sides that a leaf is adapted through, innermost first.
typedef struct view_lefts_t
{
  ast_t* arrow;
  const struct view_lefts_t* outer;
} view_lefts_t;

static bool leaf_may_be_non_sendable(ast_t* leaf, const view_lefts_t* lefts,
  pass_opt_t* opt);

// Whether some leaf of `type`, adapted through each arrow in `lefts`, can be
// non-sendable. Each arrow has at most one non-sendable leaf in its right side.
// True when the capabilities can't be listed.
static bool view_may_be_non_sendable(ast_t* type, const view_lefts_t* lefts,
  pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_TUPLETYPE:
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(view_may_be_non_sendable(child, lefts, opt))
          return true;
      }

      return false;

    case TK_TYPEALIASREF:
    {
      // An alias can refer to itself only in a class's type arguments, which
      // this doesn't look at.
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return true;

      bool ok = view_may_be_non_sendable(unfolded, lefts, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_ARROW:
    {
      view_lefts_t next = { type, lefts };
      return view_may_be_non_sendable(ast_childidx(type, 1), &next, opt);
    }

    default: {}
  }

  return leaf_may_be_non_sendable(type, lefts, opt);
}

// count_non_sendable_leaves_impl for the intersection type, whose members
// collect_isect_members gave.
static unsigned int count_isect_non_sendable_leaves(ast_t* type,
  astlist_t* members, leaf_visit_t* visited, unsigned int tuple_depth,
  pass_opt_t* opt)
{
  unsigned int result = 0;
  bool any_contains_tuple = false;

  for(astlist_t* p = members; p != NULL; p = astlist_next(p))
  {
    if(type_contains_tuple(astlist_data(p)))
    {
      any_contains_tuple = true;
      break;
    }
  }

  if(!any_contains_tuple)
  {
    // Every member describes the same value, so none adds leaves to another.
    for(astlist_t* p = members; (p != NULL) && (result < 2);
      p = astlist_next(p))
    {
      unsigned int c = count_non_sendable_leaves_impl(astlist_data(p),
        visited, tuple_depth, opt);

      if(c > result)
        result = c;
    }

    return result;
  }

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
  return type_can_be_tuple_visited(type, visited, opt) ? 2 : 1;
}

static unsigned int narrowed_non_sendable_leaves(ast_t* def,
  const type_visit_t* visited, pass_opt_t* opt);

// The largest number of potentially non-sendable leaves, saturating at 2, of
// a type argument that fits `bound`: a constraint or a condition of a type
// parameter, or a part of one.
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

    case TK_TUPLETYPE:
    {
      // Only a condition has one. Each element of the type argument fits the
      // same element here.
      unsigned int total = 0;

      for(ast_t* child = ast_child(bound); child != NULL;
        child = ast_sibling(child))
        total += bound_non_sendable_leaves(child, visited, opt);

      return (total < 2) ? total : 2;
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
      unsigned int declared = bound_non_sendable_leaves(constraint, &next, opt);

      if(declared == 0)
        return 0;

      // A condition only takes type arguments away.
      unsigned int narrowed = narrowed_non_sendable_leaves(
        (ast_t*)ast_data(bound), &next, opt);
      return (narrowed < declared) ? narrowed : declared;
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

// bound_non_sendable_leaves for the constraint that holds for the narrowing
// `def`, with the conditions in it. 2 if no iftype or guard narrows `def`, or
// if this can't be determined. `visited` has the root of `def`.
static unsigned int narrowed_non_sendable_leaves(ast_t* def,
  const type_visit_t* visited, pass_opt_t* opt)
{
  ast_t* constraint = ast_childidx(def, 1);

  if((def == typeparam_root(def)) || is_own_constraint(constraint, def) ||
    (typeparam_modified_narrowing(def) != NULL))
    return 2;

  ast_t* alts = type_condition_alts(opt, constraint, COND_PARAMS_CONSTRAINT,
    NULL);

  if(alts == NULL)
    return 2;

  unsigned int count = bound_non_sendable_leaves(alts, visited, opt);
  ast_free_unattached(alts);
  return count;
}

// The largest number of potentially non-sendable leaves, saturating at 2, of
// a value of a type parameter that isn't sendable.
static unsigned int count_typeparam_non_sendable_leaves(ast_t* type,
  pass_opt_t* opt)
{
  unsigned int whole = whole_bound_non_sendable_leaves(type, NULL, opt);

  ast_t* def = (ast_t*)ast_data(type);
  ast_t* root = typeparam_root(def);
  ast_t* constraint = ast_childidx(root, 1);

  // A recorded capability change can give the value a capability that isn't
  // one its type argument has.
  if((ast_id(constraint) == TK_NONE) || !cap_series_empty(type))
    return whole;

  // Each of these is an upper bound, so the lowest one is too. A narrowing only
  // takes type arguments away, so the count from the declared constraint holds
  // under every narrowing, including one on A! or A^.
  type_visit_t visit = { root, NULL };
  unsigned int counts[] = {
    whole,
    bound_non_sendable_leaves(constraint, &visit, opt),
    narrowed_non_sendable_leaves(def, &visit, opt)
  };
  unsigned int least = counts[0];

  for(size_t i = 1; i < (sizeof(counts) / sizeof(counts[0])); i++)
  {
    if(counts[i] < least)
      least = counts[i];
  }

  return least;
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

      ast_t* unfolded = typealias_unfold(type);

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
      unsigned int r_count = count_non_sendable_leaves_impl(right, visited,
        tuple_depth, opt);

      if(r_count == 0)
        return 0;

      // This ignores the view context of the arrow. It can only make a leaf a
      // val, so the count can be too high but never too low.
      // A call to viewpoint_arrow_downgrade would count the right side again,
      // and so on at each level of a nested viewpoint.
      if(arrow_left_forces_sendable(left, NULL, opt))
        return 0;

      if(r_count >= 2)
        return left_max_non_sendable(left, opt);

      if((ast_id(right) == TK_NOMINAL) || (ast_id(right) == TK_TYPEPARAMREF))
        return is_type_sendable(type, opt) ? 0 : 1;

      // The right side has at most one non-sendable leaf, so the viewpoint
      // can't alias two. Check whether it can give a leaf that isn't sendable:
      // `iso->(String ref, U64)` and `iso->MyStr` can't.
      return view_may_be_non_sendable(type, NULL, opt) ? 1 : 0;
    }

    default:
      return 1;
  }
}

static unsigned int count_non_sendable_leaves(ast_t* type, pass_opt_t* opt)
{
  return count_non_sendable_leaves_impl(type, NULL, 0, opt);
}

// Whether the leaf counts of `type` are the same at every instantiation: it
// has no type parameter and no `this`. The type arguments of a nominal type
// don't change its count.
static bool leaf_count_is_fixed(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_TYPEPARAMREF:
    case TK_THISTYPE:
      return false;

    case TK_NOMINAL:
      return true;

    default: {}
  }

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if(!leaf_count_is_fixed(child))
      return false;
  }

  return true;
}

// Whether every capability in a list is non-sendable.
static bool caps_all_non_sendable(const token_id* caps, int count)
{
  for(int i = 0; i < count; i++)
  {
    if(cap_sendable(caps[i]))
      return false;
  }

  return count > 0;
}

// Whether `left` adapts each capability that `elem` can have to a
// non-sendable one, where an `iso^` or `trn^` left side adapts as itself.
static bool left_keeps_non_sendable(ast_t* left, ast_t* elem, pass_opt_t* opt)
{
  token_id l_caps[CAP_SPLIT_MAX];
  token_id l_ephs[CAP_SPLIT_MAX];
  token_id r_caps[CAP_SPLIT_MAX];
  token_id r_ephs[CAP_SPLIT_MAX];
  int l_count = 0;
  int r_count = 0;

  if(!viewpoint_possible_caps(left, l_caps, l_ephs, &l_count, opt) ||
    !viewpoint_possible_caps(elem, r_caps, r_ephs, &r_count, opt))
    return false;

  for(int i = 0; i < l_count; i++)
  {
    for(int j = 0; j < r_count; j++)
    {
      token_id cap = r_caps[j];
      token_id eph = r_ephs[j];

      if(!cap_view_upper(l_caps[i], l_ephs[i], &cap, &eph) ||
        cap_sendable(cap))
        return false;
    }
  }

  return (l_count > 0) && (r_count > 0);
}

static bool always_non_sendable_impl(ast_t* left, ast_t* type,
  const type_visit_t* visited, pass_opt_t* opt);

// always_non_sendable_impl for the members of a tuple, a union or an
// intersection: one that always has a potentially non-sendable leaf is enough.
// A union counts as its largest member.
static bool some_always_non_sendable(ast_t* left, ast_t* type,
  const type_visit_t* visited, pass_opt_t* opt)
{
  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if(always_non_sendable_impl(left, child, visited, opt))
      return true;
  }

  return false;
}

// Whether `type`, or `left->type` when `left` isn't NULL, has a potentially
// non-sendable leaf at every instantiation. False when that can't be shown.
static bool always_non_sendable_impl(ast_t* left, ast_t* type,
  const type_visit_t* visited, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_TUPLETYPE:
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      return some_always_non_sendable(left, type, visited, opt);

    case TK_TYPEALIASREF:
    {
      if(type_visit_contains_alias(visited, type))
        return false;

      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return false;

      type_visit_t next = { type, visited };
      bool ok = always_non_sendable_impl(left, unfolded, &next, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_ARROW:
    {
      AST_GET_CHILDREN(type, inner_left, inner_right);

      // A view of a sendable leaf is sendable. This is also much faster to
      // check than the capabilities of a nested viewpoint.
      if(!always_non_sendable_impl(NULL, inner_right, visited, opt))
        return false;

      if((left == NULL) && arrow_mods_empty(type) &&
        (ast_arrow_view_ctx(type) == NULL) &&
        (ast_id(inner_right) != TK_ARROW))
      {
        // A trn^ adapts two non-sendable leaves as val.
        if(viewpoint_left_is_ephemeral_isolated(inner_left, NULL, opt) &&
          (count_non_sendable_leaves(inner_right, opt) >= 2))
          return false;

        return always_non_sendable_impl(inner_left, inner_right, visited, opt);
      }
    }
    // fall-through

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    {
      if(left != NULL)
        return left_keeps_non_sendable(left, type, opt);

      token_id caps[CAP_SPLIT_MAX];
      token_id ephs[CAP_SPLIT_MAX];
      int count = 0;
      return viewpoint_possible_caps(type, caps, ephs, &count, opt) &&
        caps_all_non_sendable(caps, count);
    }

    default:
      return false;
  }
}

// Whether `type` has a potentially non-sendable leaf at every instantiation.
// `max` is what count_non_sendable_leaves gives for `type`. The answer is
// exact for a type whose counts are fixed, so the downgrade of a type with no
// type parameter left never varies.
static bool always_non_sendable(ast_t* type, unsigned int max, pass_opt_t* opt)
{
  if(max == 0)
    return false;

  return leaf_count_is_fixed(type) ||
    always_non_sendable_impl(NULL, type, NULL, opt);
}

// Whether `left` adapts each non-sendable capability to a non-sendable one, as
// a `box` or a `trn` does. An `iso^` or a `trn^` can adapt one as `val`. An
// iftype doesn't change the answer.
static bool left_keeps_any_non_sendable(ast_t* left, pass_opt_t* opt)
{
  static const cap_member_t members[] = {{TK_TRN, TK_NONE},
    {TK_TRN, TK_EPHEMERAL}, {TK_REF, TK_NONE}, {TK_BOX, TK_NONE}};
  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;

  if(viewpoint_left_is_ephemeral_isolated(left, NULL, opt) ||
    !declared_caps(left, caps, ephs, &count, opt))
    return false;

  for(int i = 0; i < count; i++)
  {
    for(size_t j = 0; j < (sizeof(members) / sizeof(members[0])); j++)
    {
      token_id cap = members[j].cap;
      token_id eph = members[j].eph;

      if(!cap_view_upper(caps[i], ephs[i], &cap, &eph) || cap_sendable(cap))
        return false;
    }
  }

  return count > 0;
}

// The capabilities that a type can have. `listed` is false if they can't be
// listed.
typedef struct cap_list_t
{
  bool listed;
  int count;
  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
} cap_list_t;

static void cap_list_of(cap_list_t* list, ast_t* type, pass_opt_t* opt)
{
  list->count = 0;
  list->listed = viewpoint_possible_caps(type, list->caps, list->ephs,
    &list->count, opt);

  for(int i = 0; i < list->count; i++)
    cap_aliasing(&list->caps[i], &list->ephs[i]);
}

// Whether a type whose capabilities are `list` can hold an `iso`, which stays
// `iso^` inside a downgraded tuple. True when there is no list.
//
// This also covers a type parameter whose type argument is a tuple of mixed
// capabilities, such as (String iso, String ref): a tuple meets a constraint
// only if each of its elements does, so the type parameter's capabilities
// include each element's.
static bool caps_may_hold_iso(const cap_list_t* list)
{
  for(int i = 0; i < list->count; i++)
  {
    if(list->caps[i] == TK_ISO)
      return true;
  }

  return !list->listed;
}

// caps_may_hold_iso for a leaf. An intersection has one capability, so it can
// hold an `iso` only when every member can.
static bool leaf_may_hold_iso(ast_t* leaf, pass_opt_t* opt)
{
  if(ast_id(leaf) == TK_ISECTTYPE)
  {
    for(ast_t* child = ast_child(leaf); child != NULL;
      child = ast_sibling(child))
    {
      if(!leaf_may_hold_iso(child, opt))
        return false;
    }

    return true;
  }

  cap_list_t list;
  cap_list_of(&list, leaf, opt);
  return caps_may_hold_iso(&list);
}

// Whether `iso^` and `val` can adapt some capability in `list` differently.
// They adapt `val`, `box` and `tag` alike. True when there is no list.
static bool downgrade_can_matter(const cap_list_t* list)
{
  for(int i = 0; i < list->count; i++)
  {
    if(cap_mutable(list->caps[i]))
      return true;
  }

  return !list->listed;
}

// Replace the capabilities in `list` by what the viewpoint `arrow` gives for
// them when it doesn't downgrade. False if they can't be listed.
static bool cap_list_view(cap_list_t* list, ast_t* arrow, pass_opt_t* opt)
{
  cap_list_t left;
  cap_list_of(&left, ast_child(arrow), opt);

  if(!left.listed || !list->listed)
    return false;

  cap_list_t next = { true, 0, {TK_NONE}, {TK_NONE} };

  for(int i = 0; i < left.count; i++)
  {
    for(int j = 0; j < list->count; j++)
    {
      token_id cap = list->caps[j];
      token_id eph = list->ephs[j];

      if(!cap_view_upper(left.caps[i], left.ephs[i], &cap, &eph))
        return false;

      arrow_mods_apply_pair(arrow, &cap, &eph);
      cap_aliasing(&cap, &eph);

      if(!add_cap_pair(cap, eph, next.caps, next.ephs, &next.count))
        return false;
    }
  }

  *list = next;
  return true;
}

static bool leaf_may_be_non_sendable(ast_t* leaf, const view_lefts_t* lefts,
  pass_opt_t* opt)
{
  cap_list_t cur;
  cap_list_of(&cur, leaf, opt);

  if(!cur.listed)
    return true;

  for(const view_lefts_t* l = lefts; l != NULL; l = l->outer)
  {
    if(!cap_list_view(&cur, l->arrow, opt))
      return true;
  }

  for(int i = 0; i < cur.count; i++)
  {
    if(!cap_sendable(cur.caps[i]))
      return true;
  }

  return cur.count == 0;
}

// The leaf that the downgrade of an arrow counts: the one that its view
// context `ctx` holds, or the arrow's right side.
static ast_t* view_ctx_leaf(ast_t* ctx, ast_t* right)
{
  if(ctx == NULL)
    return right;

  ast_t* leaf = ast_child(ctx);
  return (ast_id(leaf) == TK_NONE) ? right : leaf;
}

static bool leaf_is_single_type_impl(ast_t* leaf, const type_visit_t* visited)
{
  switch(ast_id(leaf))
  {
    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
      return true;

    case TK_TYPEALIASREF:
    {
      if(type_visit_contains_alias(visited, leaf))
        return false;

      ast_t* unfolded = typealias_unfold(leaf);

      if(unfolded == NULL)
        return false;

      type_visit_t next = { leaf, visited };
      bool ok = leaf_is_single_type_impl(unfolded, &next);
      ast_free_unattached(unfolded);
      return ok;
    }

    default:
      return false;
  }
}

static bool leaf_is_single_type(ast_t* leaf)
{
  return leaf_is_single_type_impl(leaf, NULL);
}

// The siblings in `ctx`: a TK_VIEWSIBS, or a TK_VIEWFORCED. NULL if it has
// none.
static ast_t* view_ctx_sibs(ast_t* ctx)
{
  ast_t* seg = (ctx != NULL) ? ast_childidx(ctx, 1) : NULL;
  return (seg != NULL) ? ast_childidx(seg, 1) : NULL;
}

// The capabilities of `type`, a type parameter seen through any number of
// viewpoints, where the type parameter is `start` and no viewpoint downgrades.
static bool cap_list_from_start(cap_list_t* list, ast_t* type,
  cap_member_t start, pass_opt_t* opt)
{
  if(ast_id(type) == TK_ARROW)
    return cap_list_from_start(list, ast_childidx(type, 1), start, opt) &&
      cap_list_view(list, type, opt);

  // A `!` or a `^` before any recorded change is part of where a type starts.
  token_id start_eph = type_start_eph(type);

  if(start_eph == TK_ALIASED)
    start.eph = cap_apply_eph(start.cap, start.eph, CAP_EPH_ALIAS);
  else if(start_eph == TK_EPHEMERAL)
    start.eph = cap_apply_eph(start.cap, start.eph, CAP_EPH_CONSUME);

  list->count = 0;
  list->listed = cap_series_replay_split(type, start, list->caps, list->ephs,
    &list->count);

  for(int i = 0; i < list->count; i++)
    cap_aliasing(&list->caps[i], &list->ephs[i]);

  return list->listed;
}

static bool sibs_have(ast_t* sibs, ast_t* type);
static ast_t* counted_form(ast_t* type, pass_opt_t* opt);
static void settle_ctx(ast_t* arrow, pass_opt_t* opt);

// Whether each viewpoint in `sib`, a sibling of a leaf with the siblings
// `sibs`, is known to downgrade only where the leaf does. A viewpoint in `sib`
// downgrades where one of its own siblings is non-sendable. If that one is in
// `sibs` too, the leaf also downgrades there. A TK_VIEWFORCED doesn't say which
// siblings it stands for, so this is false for one.
static bool sib_downgrades_with_leaf(ast_t* sib, ast_t* sibs, pass_opt_t* opt)
{
  for(; ast_id(sib) == TK_ARROW; sib = ast_childidx(sib, 1))
  {
    ast_t* ctx = ast_arrow_view_ctx(sib);

    if((ctx == NULL) ||
      !viewpoint_left_is_ephemeral_isolated(ast_child(sib), NULL, opt))
      continue;

    ast_t* own = view_ctx_sibs(ctx);

    if((ast_id(ast_child(ctx)) != TK_NONE) ||
      ((own != NULL) && (ast_id(own) == TK_VIEWFORCED)))
      return false;

    for(ast_t* s = (own != NULL) ? ast_child(own) : NULL; s != NULL;
      s = ast_sibling(s))
    {
      if(!sibs_have(sibs, s))
        return false;
    }
  }

  return true;
}

// Whether no type argument for `def`, a TK_TYPEPARAM, can have a sendable part.
static bool typeparam_never_sendable(ast_t* def)
{
  capset_t set = typeparam_capset(def);
  return (set != CAPSET_NONE) && ((set & CAPSET_SEND_STAR) == 0);
}

// Whether `sib` or another one of `sibs`, the siblings of `leaf`, is
// non-sendable at every instantiation where `leaf` is and doesn't downgrade by
// itself. Where `sib` is a val because of its own sibling, that one is in
// `sibs`.
//
// Both have to be views of one type parameter. This compares them for each
// non-sendable capability that it can have. That is enough for a type argument
// that is a union, which is non-sendable if one of its members is, and for a
// tuple. One with two non-sendable elements downgrades `leaf` by itself.
//
// A conversion, as an `A trn` has, can make a sendable element non-sendable.
// Then a type argument with one non-sendable element can give a `leaf` or a
// `sib` with two, which a trn^-> makes sendable. So this returns false for a
// conversion unless the constraint allows no sendable element. The capability
// of `leaf` doesn't show that: where the compiler compares one capability at a
// time, `leaf` is an `A ref` for a (C ref, C val) too.
//
// This returns false for a type parameter whose constraint is the leaf's type
// parameter: with B: A, A can be a (C1 ref | C2 val) where B is a C2 val.
static bool non_sendable_with(ast_t* leaf, ast_t* sib, ast_t* sibs,
  const type_visit_t* visited, pass_opt_t* opt)
{
  switch(ast_id(sib))
  {
    case TK_TYPEALIASREF:
    {
      if(type_visit_contains_alias(visited, sib))
        return false;

      ast_t* unfolded = typealias_unfold(sib);

      if(unfolded == NULL)
        return false;

      type_visit_t next = { sib, visited };
      bool ok = non_sendable_with(leaf, unfolded, sibs, &next, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_TUPLETYPE:
    case TK_UNIONTYPE:
      for(ast_t* child = ast_child(sib); child != NULL;
        child = ast_sibling(child))
      {
        if(non_sendable_with(leaf, child, sibs, visited, opt))
          return true;
      }

      return false;

    case TK_TYPEPARAMREF:
    case TK_ARROW:
      break;

    default:
      return false;
  }

  ast_t* a = viewpoint_right_end(leaf);
  ast_t* b = viewpoint_right_end(sib);

  if((ast_id(a) != TK_TYPEPARAMREF) || (ast_id(b) != TK_TYPEPARAMREF) ||
    (typeparam_root((ast_t*)ast_data(a)) !=
      typeparam_root((ast_t*)ast_data(b))) ||
    (type_start_cap(a) != type_start_cap(b)) ||
    !sib_downgrades_with_leaf(sib, sibs, opt))
    return false;

  cap_member_t starts[CAP_SPLIT_MAX];
  int start_count = 0;

  if(cap_series_has_conversion(a) || cap_series_has_conversion(b))
  {
    ast_t* def = (ast_t*)ast_data(b);

    if(!typeparam_never_sendable(def))
      return false;

    start_count = capset_members(typeparam_capset(def), starts);
  } else {
    ast_t* plain = counted_form(a, opt);
    cap_list_t list;
    cap_list_of(&list, plain, opt);
    ast_free_unattached(plain);

    if(!list.listed)
      return false;

    for(; start_count < list.count; start_count++)
    {
      starts[start_count].cap = list.caps[start_count];
      starts[start_count].eph = list.ephs[start_count];
    }
  }

  for(int i = 0; i < start_count; i++)
  {
    cap_member_t start = starts[i];

    if(cap_sendable(start.cap))
      continue;

    cap_list_t list;
    bool leaf_sendable = cap_list_from_start(&list, leaf, start, opt);

    for(int j = 0; (j < list.count) && leaf_sendable; j++)
      leaf_sendable = cap_sendable(list.caps[j]);

    if(leaf_sendable)
      continue;

    if(!cap_list_from_start(&list, sib, start, opt))
      return false;

    for(int j = 0; j < list.count; j++)
    {
      if(cap_sendable(list.caps[j]))
        return false;
    }
  }

  return true;
}

// How an `iso^` or `trn^` left side adapts `right`, whose view context is
// `ctx`, or NULL. It adapts as `val` in two cases: the leaf of the context can
// be a tuple with two or more non-sendable parts, or the leaf is non-sendable
// and has a non-sendable sibling in a tuple around it. ALWAYS can also mean
// that the left side and a `val` give the same type.
//
// `right_caps` has the capabilities of `right` if the caller has listed them,
// or is NULL. Listing them again at each level of a nested viewpoint would take
// time exponential in the number of levels.
static viewpoint_downgrade_t ctx_downgrade(ast_t* right, ast_t* ctx,
  const cap_list_t* right_caps, pass_opt_t* opt)
{
  ast_t* leaf = view_ctx_leaf(ctx, right);
  unsigned int leaf_max = count_non_sendable_leaves(leaf, opt);

  if(leaf_max == 0)
  {
    if(ast_id(right) != TK_ARROW)
      return VIEWPOINT_DOWNGRADE_NEVER;

    // A view that gives only a val, a box or a tag is the same type through a
    // val. It is written that way, so that equal views have one form.
    cap_list_t caps;

    if(right_caps == NULL)
    {
      cap_list_of(&caps, right, opt);
      right_caps = &caps;
    }

    return downgrade_can_matter(right_caps) ? VIEWPOINT_DOWNGRADE_NEVER :
      VIEWPOINT_DOWNGRADE_ALWAYS;
  }

  bool leaf_fixed = ((ast_id(leaf) == TK_NOMINAL) ||
    (ast_id(leaf) == TK_ISECTTYPE)) && leaf_count_is_fixed(leaf);
  bool sometimes = leaf_max >= 2;
  bool always = leaf_fixed && sometimes;

  // Whether a sibling is non-sendable wherever the leaf is.
  bool beside_always = false;
  ast_t* sibs = always ? NULL : view_ctx_sibs(ctx);

  if(sibs != NULL)
  {
    bool sibling = ast_id(sibs) == TK_VIEWFORCED;
    beside_always = sibling;

    if(!sibling && (ast_id(leaf) != TK_TYPEPARAMREF))
    {
      // A sibling with the form of the leaf is non-sendable where the leaf is.
      ast_t* same = counted_form(leaf, opt);
      beside_always = sibling = sibs_have(sibs, same);
      ast_free_unattached(same);
    }

    // The answer matters only where the leaf is non-sendable. A tuple with many
    // elements makes this loop quadratic. So once one sibling is found, this
    // counts only a type whose count is fixed: that count can set
    // beside_always.
    for(ast_t* sib = ast_child(sibs); (sib != NULL) && !beside_always;
      sib = ast_sibling(sib))
    {
      bool fixed = leaf_count_is_fixed(sib);

      if(!sibling || fixed)
      {
        if(count_non_sendable_leaves(sib, opt) == 0)
          continue;

        sibling = true;
      }

      beside_always = fixed || non_sendable_with(leaf, sib, sibs, NULL, opt) ||
        always_non_sendable_impl(NULL, sib, NULL, opt);
    }

    sometimes = sometimes || sibling;
    always = beside_always;
  }

  if(!sometimes)
    return VIEWPOINT_DOWNGRADE_NEVER;

  cap_list_t listed;

  if(right_caps == NULL)
  {
    cap_list_of(&listed, right, opt);
    right_caps = &listed;
  }

  bool right_may_hold_iso = caps_may_hold_iso(right_caps);

  bool single_leaf = (leaf == right) && leaf_is_single_type(leaf);

  // The list for `right` answers for the leaf too when they are the same type.
  // An intersection is looked at member by member.
  if(always && !leaf_fixed)
    always = !(((leaf == right) && (ast_id(leaf) != TK_ISECTTYPE)) ?
      right_may_hold_iso : leaf_may_hold_iso(leaf, opt));

  // Where the leaf is sendable, `iso^` and `val` adapt it alike unless it is an
  // iso. The same holds for the element beside a sibling, which is `right`.
  if(always || (beside_always && !right_may_hold_iso))
    return VIEWPOINT_DOWNGRADE_ALWAYS;

  // Only when `leaf` is `right` and a single type does an `iso` `right`
  // guarantee a sendable leaf (so `iso` stays `iso^` while every other
  // capability downgrades).
  if(single_leaf && beside_always)
    return VIEWPOINT_DOWNGRADE_EXCEPT_ISO;

  return downgrade_can_matter(right_caps) ? VIEWPOINT_DOWNGRADE_VARIES :
    VIEWPOINT_DOWNGRADE_ALWAYS;
}

viewpoint_downgrade_t viewpoint_ephemeral_arrow_downgrade(ast_t* arrow,
  pass_opt_t* opt)
{
  pony_assert(ast_id(arrow) == TK_ARROW);
  return ctx_downgrade(ast_childidx(arrow, 1), ast_arrow_view_ctx(arrow), NULL,
    opt);
}

viewpoint_downgrade_t viewpoint_arrow_downgrade(ast_t* arrow, pass_opt_t* opt)
{
  pony_assert(ast_id(arrow) == TK_ARROW);

  return viewpoint_left_is_ephemeral_isolated(ast_child(arrow), NULL, opt) ?
    viewpoint_ephemeral_arrow_downgrade(arrow, opt) : VIEWPOINT_DOWNGRADE_NEVER;
}

static ast_t* view_ctx_create(ast_t* pos)
{
  ast_t* ctx = ast_from(pos, TK_VIEWCTX);
  ast_append(ctx, ast_from(pos, TK_NONE));
  return ctx;
}

static ast_t* counted_form_owned(ast_t* r, pass_opt_t* opt);
static bool append_adapted(ast_t* type, ast_t* member);

// view_ctx_sibs, with a new empty TK_VIEWSIBS if `ctx` has none.
static ast_t* view_ctx_sibs_create(ast_t* ctx)
{
  ast_t* sibs = view_ctx_sibs(ctx);

  if(sibs != NULL)
    return sibs;

  ast_t* seg = ast_from(ctx, TK_VIEWSEG);
  ast_append(seg, ast_from(ctx, TK_NONE));
  ast_append(seg, ast_from(ctx, TK_VIEWSIBS));
  ast_append(ctx, seg);
  return ast_childidx(seg, 1);
}

static void view_ctx_force(ast_t* ctx)
{
  ast_t* sibs = view_ctx_sibs_create(ctx);

  if(ast_id(sibs) != TK_VIEWFORCED)
    ast_replace(&sibs, ast_from(ctx, TK_VIEWFORCED));
}

// In place of the index of an element: several elements, or none.
#define VIEW_ELEM_SEVERAL SIZE_MAX
#define VIEW_ELEM_NONE (SIZE_MAX - 1)

// Each type in a tuple that decides whether an element is non-sendable. An
// element that is a tuple, a union or an alias is non-sendable where some part
// of it is, so its parts are listed and not the element.
typedef struct view_part_t
{
  ast_t* type;

  // The one element that has this type, or VIEW_ELEM_SEVERAL.
  size_t elem;
} view_part_t;

typedef struct view_parts_t
{
  view_part_t* parts;
  size_t count;
  size_t alloc;

  // How many elements are always non-sendable, and one of them.
  size_t always;
  size_t always_elem;
} view_parts_t;

static void view_parts_free(view_parts_t* p)
{
  for(size_t i = 0; i < p->count; i++)
    ast_free_unattached(p->parts[i].type);

  if(p->alloc > 0)
    ponyint_pool_free_size(p->alloc * sizeof(view_part_t), p->parts);
}

// Whether each capability that the declared constraints allow for `left` is in
// `members`.
static bool left_is_one_of(ast_t* left, const cap_member_t* members,
  size_t member_count, pass_opt_t* opt)
{
  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;

  if(!declared_caps(left, caps, ephs, &count, opt))
    return false;

  for(int i = 0; i < count; i++)
  {
    bool found = false;

    for(size_t j = 0; (j < member_count) && !found; j++)
      found = (caps[i] == members[j].cap) && (ephs[i] == members[j].eph);

    if(!found)
      return false;
  }

  return count > 0;
}

// Whether `left->(inner->A)` is known to have as many non-sendable leaves as
// `left->A`.
//
// A trn-> or a trn^-> can make a ref a trn. Each left side makes both sendable
// or neither. A trn^-> also makes a box sendable, and both of a pair, so then
// `left` has to be one that leaves nothing non-sendable in a box or a pair.
static bool inner_view_keeps_count(ast_t* left, ast_t* inner, pass_opt_t* opt)
{
  static const cap_member_t ref_or_trn[] = {{TK_REF, TK_NONE},
    {TK_TRN, TK_NONE}};
  static const cap_member_t or_trn_eph[] = {{TK_REF, TK_NONE},
    {TK_TRN, TK_NONE}, {TK_TRN, TK_EPHEMERAL}};

  if(left_is_one_of(inner, ref_or_trn, 2, opt))
    return true;

  if(!left_is_one_of(inner, or_trn_eph, 3, opt))
    return false;

  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;
  return declared_caps(left, caps, ephs, &count, opt) &&
    (caps_max_non_sendable(caps, ephs, count) < 2);
}

// A copy of `type` in a simpler form. Two types with the same form have the
// same number of non-sendable leaves, so an ephemeral downgrade has one answer
// for both. Types with different forms can have the same number too. The form
// is A for A!, A^ and (box->A)!, and for a view of A through a ref, a trn or a
// box.
//
// Inside an iso^-> or a trn^->, the form of A! is A only if A is never an iso
// or a trn: trn^->trn is a trn^, and trn^->trn! is a val. Directly inside, a
// ref->A, a trn->A or a trn^->A has the form of A where inner_view_keeps_count
// allows it. A C trn or a C trn^ has the form of a C ref. An A^ has the form of
// A, unless the `^` is a recorded change, as it is on a #any* or a #send*.
static ast_t* counted_form(ast_t* type, pass_opt_t* opt)
{
  return counted_form_owned(ast_dup(type), opt);
}

// counted_form, in place of `r`, which has no parent.
static ast_t* counted_form_owned(ast_t* r, pass_opt_t* opt)
{
  ast_t* end = r;
  bool isolated = false;

  while(ast_id(end) == TK_ARROW)
  {
    if(!arrow_mods_empty(end))
      ast_remove(arrow_mods(end));

    if(viewpoint_left_is_ephemeral_isolated(ast_child(end), NULL, opt))
    {
      isolated = true;
      break;
    }

    end = ast_childidx(end, 1);
  }

  ast_t* view = isolated ? end : NULL;
  bool directly_inside = false;
  bool shorter = false;

  if(isolated)
  {
    ast_t* inner = ast_childidx(end, 1);

    while((ast_id(inner) == TK_ARROW) && arrow_mods_empty(inner) &&
      (ast_arrow_view_ctx(inner) == NULL) &&
      inner_view_keeps_count(ast_child(end), ast_child(inner), opt))
    {
      ast_t* right = ast_dup(ast_childidx(inner, 1));
      ast_replace(&inner, right);
      shorter = true;
    }

    // What is left can have siblings that make one of `end` redundant. Without
    // this, the form of the form would be another one.
    if(shorter)
      settle_ctx(end, opt);

    directly_inside = ast_id(ast_childidx(end, 1)) != TK_ARROW;
  }

  end = viewpoint_right_end(end);
  ast_t* before = ast_dup(end);

  // Where A can only be a trn, an `A trn` is an A. A later pass writes it that
  // way, and the form must not depend on whether it has.
  if((ast_id(end) == TK_TYPEPARAMREF) && cap_series_has_conversion(end))
  {
    ast_t* canon = typeparam_explicit_cap_canon_root(end);
    int aliases = 0;
    bool consumed = false;
    bool base_eph = false;

    if((canon != NULL) && typeparam_explicit_cap_canon_plan(end,
      typeparam_capset(canon), &aliases, &consumed, &base_eph))
      type_set_canonical_eph(end, aliases, consumed, base_eph, end);
  }

  // Directly inside, a trn^ counts like a trn, and an iso^ like an iso.
  if((ast_id(end) == TK_TYPEPARAMREF) && !cap_series_has_conversion(end) &&
    (!isolated || !cap_has_iso_or_trn(type_start_cap(end)) ||
    (directly_inside && cap_series_empty(end) &&
    (type_eph(end) == TK_EPHEMERAL))))
  {
    token_id start = type_start_cap(end);
    bool pending = type_starts_with_pending_capset(end);
    type_clear_changes(end);

    // A `^` on a #any* or a #send* counts as one of its changes, so remove it
    // before setting the capability.
    type_set_eph(end, TK_NONE);
    type_set_start_cap(end, start);

    if(pending && is_cap_set(start))
      ast_setflag(ast_childidx(end, 1), AST_FLAG_WRITTEN_CAP);
  }
  else if((ast_id(end) == TK_NOMINAL) && !is_cap_set(type_cap(end)))
  {
    // How a single capability came about doesn't change what it counts as.
    token_id cap = type_cap(end);
    token_id eph = (isolated && cap_has_iso_or_trn(cap)) ?
      type_eph(end) : TK_NONE;

    if(directly_inside && (cap == TK_TRN) && (eph != TK_ALIASED))
    {
      cap = TK_REF;
      eph = TK_NONE;
    }

    type_clear_changes(end);
    type_replace_cap_eph(end, cap, eph);
  }

  // A view can downgrade wherever its leaf isn't an iso. Then what it gives is
  // always sendable, and it counts like a view through a val. The simpler leaf
  // can show this where the type doesn't. An evaluated type can still have an
  // innermost view like this: it stays a view because it keeps an iso as iso^.
  bool changed = shorter || !type_same_tree(before, end);
  ast_free_unattached(before);

  for(; (view != NULL) && (ast_id(view) == TK_ARROW);
    view = ast_childidx(view, 1))
  {
    bool ephemeral = false;
    bool innermost = ast_id(ast_childidx(view, 1)) != TK_ARROW;

    if((!changed && !innermost) || (ast_arrow_view_ctx(view) == NULL) ||
      !viewpoint_left_is_ephemeral_isolated(ast_child(view), &ephemeral, opt) ||
      !ephemeral)
      continue;

    viewpoint_downgrade_t d = viewpoint_ephemeral_arrow_downgrade(view, opt);

    if((d == VIEWPOINT_DOWNGRADE_ALWAYS) ||
      (d == VIEWPOINT_DOWNGRADE_EXCEPT_ISO))
    {
      ast_t* left = ast_child(view);
      ast_t* val_cap = ast_from(left, TK_VAL);
      ast_replace(&left, val_cap);
      ast_remove(ast_arrow_view_ctx(view));
    }
  }

  normalize_deferred_arrows(&r, opt);

  ast_t* seen = r;

  // A view through one of these left sides is sendable exactly where the type
  // that it adapts is.
  while((ast_id(seen) == TK_ARROW) &&
    left_keeps_any_non_sendable(ast_child(seen), opt))
    seen = ast_childidx(seen, 1);

  if(seen == r)
    return r;

  ast_t* plain = ast_dup(seen);
  ast_free_unattached(r);
  return plain;
}

// Add the parts of `type`, in element `elem`. One that is never non-sendable is
// left out, and one that always is makes its element so: no later narrowing or
// substitution changes either.
static void view_parts_add(view_parts_t* p, ast_t* type, size_t elem,
  const type_visit_t* visited, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_TUPLETYPE:
    case TK_UNIONTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
        view_parts_add(p, child, elem, visited, opt);

      return;

    case TK_TYPEALIASREF:
    {
      if(type_visit_contains_alias(visited, type))
        return;

      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        break;

      type_visit_t next = { type, visited };
      view_parts_add(p, unfolded, elem, &next, opt);
      ast_free_unattached(unfolded);
      return;
    }

    default: {}
  }

  // The form can show what `type` doesn't: that it's never non-sendable, or
  // that it always is.
  ast_t* part = counted_form(type, opt);
  unsigned int max = count_non_sendable_leaves(part, opt);

  if(max == 0)
  {
    ast_free_unattached(part);
    return;
  }

  if(always_non_sendable(part, max, opt))
  {
    if((p->always == 0) || (p->always_elem != elem))
      p->always++;

    p->always_elem = elem;
    ast_free_unattached(part);
    return;
  }

  for(size_t i = 0; i < p->count; i++)
  {
    if(type_same_tree(p->parts[i].type, part))
    {
      if(p->parts[i].elem != elem)
        p->parts[i].elem = VIEW_ELEM_SEVERAL;

      ast_free_unattached(part);
      return;
    }
  }

  if(p->count == p->alloc)
  {
    size_t alloc = (p->alloc == 0) ? 8 : (p->alloc * 2);
    view_part_t* parts = (view_part_t*)ponyint_pool_alloc_size(
      alloc * sizeof(view_part_t));

    if(p->alloc > 0)
    {
      memcpy(parts, p->parts, p->count * sizeof(view_part_t));
      ponyint_pool_free_size(p->alloc * sizeof(view_part_t), p->parts);
    }

    p->parts = parts;
    p->alloc = alloc;
  }

  p->parts[p->count].type = part;
  p->parts[p->count].elem = elem;
  p->count++;
}

static bool sibs_have(ast_t* sibs, ast_t* type)
{
  for(ast_t* s = ast_child(sibs); s != NULL; s = ast_sibling(s))
  {
    if(type_same_tree(s, type))
      return true;
  }

  return false;
}

// The arrow that `type` is, or the first one if it is an intersection that one
// viewpoint adapted member by member. NULL otherwise.
static ast_t* view_arrow_of(ast_t* type)
{
  if(ast_id(type) == TK_ARROW)
    return type;

  if(ast_id(type) != TK_ISECTTYPE)
    return NULL;

  ast_t* first = ast_child(type);

  for(ast_t* child = first; child != NULL; child = ast_sibling(child))
  {
    if((ast_id(child) != TK_ARROW) ||
      !type_same_tree(ast_child(child), ast_child(first)))
      return NULL;
  }

  return first;
}

// A copy of what the viewpoint that view_arrow_of finds in `type` adapts.
static ast_t* view_rights_of(ast_t* type)
{
  if(ast_id(type) == TK_ARROW)
    return ast_dup(ast_childidx(type, 1));

  ast_t* r = ast_from(type, TK_ISECTTYPE);

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
    ast_append(r, ast_childidx(child, 1));

  return r;
}

// Whether `right` is known to be sendable through `left` wherever all of `sibs`
// are sendable. It has the form of one of them, by itself or seen through
// `left`.
static bool sibs_have_view(ast_t* sibs, ast_t* left, ast_t* right,
  pass_opt_t* opt)
{
  // The form of the type without `left` is enough if it's there, and it takes
  // less time.
  ast_t* form = counted_form(right, opt);
  bool found = sibs_have(sibs, form);
  ast_free_unattached(form);

  if(found)
    return true;

  BUILD(view, left, NODE(TK_ARROW, TREE(ast_dup(left)) TREE(ast_dup(right))));
  view = counted_form_owned(view, opt);

  for(ast_t* s = ast_child(sibs); (s != NULL) && !found; s = ast_sibling(s))
  {
    BUILD(other, left, NODE(TK_ARROW, TREE(ast_dup(left)) TREE(ast_dup(s))));
    other = counted_form_owned(other, opt);
    found = type_same_tree(view, other);
    ast_free_unattached(other);
  }

  ast_free_unattached(view);
  return found;
}

// `sib`, a sibling of `leaf`, as simple as it can be and still be non-sendable
// at the same instantiations as `sib` where `leaf` is non-sendable. NULL if it
// is never non-sendable there.
//
// This matters when both come from one tuple that an inner arrow adapted:
// T^->(A, B) is a T^->A beside B and a T^->B beside A. Where T^ is an iso^ or a
// trn^ and T^->A isn't sendable, T^->A didn't downgrade. So B is sendable, and
// so is T^->B. Where T^ is neither, T^->B doesn't downgrade. In both cases its
// own siblings don't matter. If each type listed the siblings of every other
// one, and so on inward, a view context would grow very fast with the depth of
// a nested viewpoint.
static ast_t* sibling_beside(ast_t* leaf, ast_t* sib, pass_opt_t* opt)
{
  bool always_ephemeral = false;
  ast_t* leaf_arrow = view_arrow_of(leaf);
  ast_t* sib_arrow = view_arrow_of(sib);

  if((leaf_arrow == NULL) || (sib_arrow == NULL) ||
    !type_same_tree(ast_child(leaf_arrow), ast_child(sib_arrow)) ||
    !viewpoint_left_is_ephemeral_isolated(ast_child(sib_arrow),
      &always_ephemeral, opt))
    return ast_dup(sib);

  ast_t* beside = view_ctx_sibs(ast_arrow_view_ctx(leaf_arrow));
  ast_t* leaf_right = view_rights_of(leaf);
  ast_t* sib_right = view_rights_of(sib);
  ast_t* right = sibling_beside(leaf_right, sib_right, opt);
  ast_free_unattached(leaf_right);
  ast_free_unattached(sib_right);
  bool sendable = right == NULL;

  if(!sendable && (beside != NULL))
    sendable = sibs_have_view(beside, ast_child(sib_arrow), right, opt);

  ast_free_unattached(right);

  if(!sendable)
    return ast_dup(sib);

  if(always_ephemeral)
    return NULL;

  // The siblings don't matter, so a TK_VIEWFORCED takes their place. Then two
  // types that differ only in those siblings have one form.
  ast_t* r = ast_dup(sib);

  for(ast_t* arrow = view_arrow_of(r); arrow != NULL;
    arrow = (arrow == r) ? NULL : ast_sibling(arrow))
  {
    if(ast_arrow_view_ctx(arrow) != NULL)
      ast_remove(ast_arrow_view_ctx(arrow));

    ast_t* ctx = view_ctx_create(arrow);
    view_ctx_force(ctx);
    ast_arrow_set_view_ctx(arrow, ctx);
  }

  return r;
}

// Add the parts of a tuple around `leaf`, except those of `elem`, the element
// with the leaf, to the siblings in `ctx`.
static void view_ctx_add_parts(ast_t* ctx, ast_t* leaf, const view_parts_t* p,
  size_t elem, pass_opt_t* opt)
{
  bool own_always = (p->always == 1) && (p->always_elem == elem);

  if((p->always > 0) && !own_always)
  {
    view_ctx_force(ctx);
    return;
  }

  ast_t* sibs = NULL;
  ast_t* last = NULL;

  for(size_t i = 0; i < p->count; i++)
  {
    if(p->parts[i].elem == elem)
      continue;

    ast_t* sib = sibling_beside(leaf, p->parts[i].type, opt);

    if(sib == NULL)
      continue;

    if(sibs == NULL)
    {
      sibs = view_ctx_sibs_create(ctx);

      if(ast_id(sibs) == TK_VIEWFORCED)
      {
        ast_free_unattached(sib);
        return;
      }

      last = ast_childlast(sibs);
    }

    if(sibs_have(sibs, sib))
      ast_free_unattached(sib);
    else
      ast_list_append(sibs, &last, sib);
  }
}

// A copy of `type` with each viewpoint in it evaluated. An outer viewpoint
// adapts the types that the inner ones give, so this comes first. What stays an
// arrow depends on a type parameter or on `this`. An alias stays as it is:
// typealias_unfold evaluates the viewpoints in its body. NULL if one can't be
// evaluated.
static ast_t* evaluate_views(ast_t* type, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_TUPLETYPE:
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      bool saved_isect = (opt != NULL) && opt->check.in_isect_norm;

      if((opt != NULL) && (ast_id(type) == TK_ISECTTYPE))
        opt->check.in_isect_norm = true;

      ast_t* r = ast_from(type, ast_id(type));

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(!append_adapted(r, evaluate_views(child, opt)))
        {
          r = NULL;
          break;
        }
      }

      if(opt != NULL)
        opt->check.in_isect_norm = saved_isect;

      return r;
    }

    case TK_ARROW:
      return viewpoint_rebuild_arrow(type, ast_child(type),
        ast_childidx(type, 1), opt);

    default:
      return ast_dup(type);
  }
}

// Add the siblings of `stored`, a view context made for the same leaf before
// one of its types changed, to those of `ctx`. `leaf` is what the leaf is now.
static void view_ctx_add_stored(ast_t* ctx, ast_t* leaf, ast_t* stored,
  pass_opt_t* opt)
{
  ast_t* sibs = view_ctx_sibs(stored);

  if(sibs == NULL)
    return;

  if(ast_id(sibs) == TK_VIEWFORCED)
  {
    view_ctx_force(ctx);
    return;
  }

  view_parts_t parts = { NULL, 0, 0, 0, 0 };

  for(ast_t* sib = ast_child(sibs); sib != NULL; sib = ast_sibling(sib))
  {
    // A changed type can have left a viewpoint that now gives a tuple.
    ast_t* now = evaluate_views(sib, opt);

    // Keep a sibling that can't be evaluated. Without it, an element that
    // downgrades could stay an iso^.
    view_parts_add(&parts, (now != NULL) ? now : sib, 0, NULL, opt);
    ast_free_unattached(now);
  }

  view_ctx_add_parts(ctx, leaf, &parts, VIEW_ELEM_NONE, opt);
  view_parts_free(&parts);
}

// Whether the capability of `type`, a side of an arrow, comes from a view. A
// bound of that side can then be one capability that stands for several.
static bool side_is_view(ast_t* type)
{
  return (ast_id(type) == TK_ARROW) || ast_is_dispatch_this(type) ||
    (((ast_id(type) == TK_NOMINAL) || (ast_id(type) == TK_TYPEPARAMREF)) &&
    cap_series_ends_in_view(type));
}

static cap_pair_t readable_concrete_cap(token_id cap, token_id eph)
{
  cap_pair_t none = { TK_NONE, TK_NONE };

  if((cap == TK_NONE) || is_cap_set(cap))
    return none;

  cap_aliasing(&cap, &eph);

  if(cap == TK_TAG)
    return none;

  if((eph != TK_NONE) &&
    !((eph == TK_EPHEMERAL) && ((cap == TK_ISO) || (cap == TK_TRN))))
    return none;

  cap_pair_t pair = { cap, eph };
  return pair;
}

static cap_pair_t declared_uniform_concrete_cap(ast_t* type, pass_opt_t* opt)
{
  cap_pair_t none = { TK_NONE, TK_NONE };
  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;

  if(!declared_caps(type, caps, ephs, &count, opt) || (count <= 0))
    return none;

  cap_pair_t single = none;

  for(int i = 0; i < count; i++)
  {
    cap_pair_t pair = readable_concrete_cap(caps[i], ephs[i]);

    if(pair.cap == TK_NONE)
      return none;

    if(single.cap == TK_NONE)
      single = pair;
    else if((pair.cap != single.cap) || (pair.eph != single.eph))
      return none;
  }

  return single;
}

static bool viewpoint_origin_simplify_unsatisfiable(ast_t* l_type,
  pass_opt_t* opt);

static bool declared_single_ref(ast_t* type, pass_opt_t* opt)
{
  cap_pair_t pair = declared_uniform_concrete_cap(type, opt);
  return (pair.cap == TK_REF) && (pair.eph == TK_NONE) &&
    !viewpoint_origin_simplify_unsatisfiable(type, opt);
}

// Whether `l_type` is an arrow T1->ref that has the capability of T1, so that
// l_type->T3 is T1->T3. That requires an arrow without whole-type `!` or `^`
// steps that never adapts an iso^ or trn^ T1 as val. `l_type` must also have
// no unsatisfiable or undecided type parameter (outside nominal type
// arguments) and no uninstantiated type-alias parameter (or parameter
// depending on one). A ref that comes from a view can stand for several
// capabilities.
//
// For any other T2, (T1->T2)->T3 isn't T1->(T2->T3), because viewpoints adapt
// left to right: (trn->trn^)->box is box, but trn->(trn^->box) is val.
static bool views_through_ref(ast_t* l_type, pass_opt_t* opt)
{
  if((ast_id(l_type) != TK_ARROW) || !arrow_mods_empty(l_type))
    return false;

  ast_t* right = ast_childidx(l_type, 1);

  if(((ast_id(right) != TK_NOMINAL) && (ast_id(right) != TK_TYPEPARAMREF)) ||
    (type_cap(right) != TK_REF) || cap_series_ends_in_view(right))
    return false;

  if(ast_id(right) == TK_TYPEPARAMREF)
  {
    cap_pair_t pair = declared_uniform_concrete_cap(right, opt);

    if((pair.cap != TK_REF) || (pair.eph != TK_NONE))
      return false;
  }

  bool ok = (viewpoint_ephemeral_arrow_downgrade(l_type, opt) ==
    VIEWPOINT_DOWNGRADE_NEVER);

  if(!ok)
  {
    ast_t* left = ast_child(l_type);
    ok = !alias_open_blocked(left) &&
      !viewpoint_left_is_ephemeral_isolated(left, NULL, opt);
  }

  return ok && !viewpoint_origin_simplify_unsatisfiable(l_type, opt);
}

// Whether `l_type->r_type`, whose right side is a nominal type, reduces to its
// upper bound.
static bool view_compacts(ast_t* l_type, ast_t* r_type, pass_opt_t* opt)
{
  int upper = VIEW_UPPER_NO;

  if(cap_series_ends_in_view(r_type))
  {
    token_id caps[CAP_SPLIT_MAX];
    token_id ephs[CAP_SPLIT_MAX];
    int count = 0;

    if(!declared_caps(r_type, caps, ephs, &count, opt) || (count == 0))
      return false;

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
  } else {
    token_id r_cap = type_cap(r_type);
    token_id r_eph = type_eph(r_type);
    cap_aliasing(&r_cap, &r_eph);

    switch(r_cap)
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
  }

  if(upper == VIEW_UPPER_NO)
    return false;

  if(upper == VIEW_UPPER_FORCE)
    return !viewpoint_origin_simplify_unsatisfiable(l_type, opt);

  switch(ast_id(l_type))
  {
    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    case TK_ARROW:
    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
      if(side_is_view(l_type) || is_cap_set(type_cap(l_type)))
      {
        token_id caps[CAP_SPLIT_MAX];
        token_id ephs[CAP_SPLIT_MAX];
        int count = 0;

        if(!declared_caps(l_type, caps, ephs, &count, opt) || (count != 1))
          return false;
      }

      return !viewpoint_origin_simplify_unsatisfiable(l_type, opt);

    case TK_ISO:
    case TK_TRN:
    case TK_REF:
    case TK_VAL:
    case TK_BOX:
    case TK_TAG:
      return true;

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TYPEALIASREF:
    case TK_THISTYPE:
    case TK_TUPLETYPE:
    default:
      return false;
  }
}

// Whether every declared capability of `l_type` is `ref` (ignoring iftype
// narrowing) and, for a type-parameter or view origin, its declared
// constraints are known to be satisfiable and do not depend on an
// uninstantiated type-alias parameter: ref->T = T.
static bool view_is_ref(ast_t* l_type, pass_opt_t* opt)
{
  if(ast_id(l_type) == TK_REF)
    return true;

  if(!side_is_view(l_type) && (ast_id(l_type) != TK_TYPEPARAMREF))
    return (ast_id(l_type) == TK_NOMINAL) && (type_cap(l_type) == TK_REF);

  return declared_single_ref(l_type, opt);
}

// Single readable concrete cap (including `iso^` and `trn^`) of a TK_NOMINAL
// origin (after aliasing), or `{ TK_NONE, TK_NONE }`.
static cap_pair_t nominal_concrete_cap(ast_t* l_type, pass_opt_t* opt)
{
  cap_pair_t none = { TK_NONE, TK_NONE };

  if(ast_id(l_type) != TK_NOMINAL)
    return none;

  if(!cap_series_ends_in_view(l_type))
    return readable_concrete_cap(type_cap(l_type), type_eph(l_type));

  return declared_uniform_concrete_cap(l_type, opt);
}

static ast_t* view_arrow_create_left(ast_t* pos, ast_t* owned_left,
  ast_t* r_type)
{
  BUILD(arrow, pos,
    NODE(TK_ARROW, TREE(owned_left) TREE(ast_dup(r_type))));
  ast_arrow_mark_provenance(arrow);
  return arrow;
}

static ast_t* view_arrow_create_origin(ast_t* l_type, ast_t* r_type,
  cap_pair_t nom_cap)
{
  return view_arrow_create_left(l_type,
    (nom_cap.cap != TK_NONE) ?
      ast_from_bare_cap(l_type, nom_cap.cap, nom_cap.eph) :
      ast_dup(l_type),
    r_type);
}

static bool view_is_identity(ast_t* l_type, ast_t* r_type, pass_opt_t* opt);

static ast_t* view_try_compact_single_cap(ast_t* arrow, ast_t* scope,
  pass_opt_t* opt);

static bool is_active_default_temp(ast_t* def);
static ast_t* view_simplify_nested_arrow(ast_t* l_type, ast_t* r_type,
  ast_t* arrow, bool l_has_this, pass_opt_t* opt);

// `l_type->r_type` for a left side that isn't an alias, a union or an
// intersection, and a right side that is a nominal type, a type parameter or an
// arrow that is already adapted. An `iso^` or `trn^` left side adapts as
// itself.
static ast_t* view_leaf(ast_t* l_type, ast_t* r_type, pass_opt_t* opt)
{
  switch(ast_id(l_type))
  {
    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    case TK_THISTYPE:
    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
    case TK_ARROW:
    case TK_ISO:
    case TK_TRN:
    case TK_REF:
    case TK_VAL:
    case TK_BOX:
    case TK_TAG:
      break;

    default:
      pony_assert(0);
      return NULL;
  }

  cap_pair_t nom_cap = { TK_NONE, TK_NONE };

  if(ast_id(l_type) == TK_NOMINAL)
  {
    nom_cap = nominal_concrete_cap(l_type, opt);

    if(nom_cap.cap == TK_REF)
      return ast_dup(r_type);
  } else if(view_is_ref(l_type, opt)) {
    return ast_dup(r_type);
  }

  if(ast_id(r_type) == TK_TYPEPARAMREF)
  {
    if((viewpoint_spine_contains_any_this(l_type) ||
      viewpoint_spine_contains_any_this(r_type)) &&
      view_is_identity(l_type, r_type, opt))
      return ast_dup(r_type);

    return view_arrow_create_origin(l_type, r_type, nom_cap);
  }

  ast_t* arrow = view_arrow_create_origin(l_type, r_type, nom_cap);
  ast_t* scope = ast_scope_parent(arrow);
  ast_t* left = ast_child(arrow);

  if(ast_id(r_type) == TK_ARROW)
  {
    bool l_has_this = viewpoint_spine_contains_any_this(left);

    if(l_has_this || ast_is_dispatch_this(left) ||
      viewpoint_spine_contains_any_this(r_type) ||
      ((ast_id(left) == TK_TYPEPARAMREF) &&
        is_active_default_temp((ast_t*)ast_data(left))))
      return view_simplify_nested_arrow(left, r_type, arrow, l_has_this, opt);

    return arrow;
  }

  if(ast_id(r_type) != TK_NOMINAL)
    return arrow;

  if((ast_id(left) != TK_THISTYPE) &&
    viewpoint_spine_contains_any_this(left))
  {
    ast_t* compacted = view_try_compact_single_cap(arrow, scope, opt);
    return (compacted != NULL) ? compacted : arrow;
  }

  if(view_compacts(left, r_type, opt))
  {
    ast_t* upper = viewpoint_upper(arrow, opt);

    if((upper != NULL) && (ast_id(upper) == TK_NOMINAL))
    {
      if(ast_parent(upper) == NULL)
        ast_set_scope(upper, scope);

      ast_free_unattached(arrow);
      return upper;
    }

    ast_free_unattached(upper);
  }

  return arrow;
}

// Append `member`, a new member of `type`, or free `type` if it is NULL.
static bool append_adapted(ast_t* type, ast_t* member)
{
  if(member == NULL)
  {
    ast_free_unattached(type);
    return false;
  }

  member = ast_append(type, member);
  typeexpr_hoist_same_kind_child(member);
  return true;
}

typedef ast_t* (*view_left_fn)(ast_t* l_type, ast_t* r_type, void* env,
  const type_visit_t* visited, pass_opt_t* opt);

// Sets `*handled = true` and returns the result (or NULL on failure); sets
// `*handled = false` when the caller must adapt `l_type` directly.
static ast_t* dispatch_view_left(ast_t* l_type, ast_t* r_type,
  view_left_fn fn, void* env, const type_visit_t* visited, pass_opt_t* opt,
  bool* handled)
{
  *handled = true;

  switch(ast_id(l_type))
  {
    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(l_type);

      if(unfolded == NULL)
        return NULL;

      ast_t* result = fn(unfolded, r_type, env, visited, opt);

      if((result != NULL) && (ast_parent(result) == NULL))
        ast_set_scope(result, ast_scope_parent(l_type));

      ast_free_unattached(unfolded);
      return result;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      cap_pair_t nom_cap = uniform_nominal_concrete_cap(l_type, visited, opt);

      if(nom_cap.cap != TK_NONE)
      {
        ast_t* cap = ast_from_bare_cap(l_type, nom_cap.cap, nom_cap.eph);
        ast_t* result = fn(cap, r_type, env, visited, opt);
        ast_free_unattached(cap);
        return result;
      }

      // Distribute union and intersection left viewpoints (such as when
      // reifying T^->... with T = (Pair iso | Pair val)) across their members.
      bool isect = ast_id(l_type) == TK_ISECTTYPE;
      bool saved_isect = (opt != NULL) && opt->check.in_isect_norm;

      if((opt != NULL) && isect)
        opt->check.in_isect_norm = true;

      ast_t* type = ast_from(l_type, ast_id(l_type));

      for(ast_t* child = ast_child(l_type); child != NULL;
        child = ast_sibling(child))
      {
        if(!append_adapted(type, fn(child, r_type, env, visited, opt)))
        {
          type = NULL;
          break;
        }
      }

      if(opt != NULL)
        opt->check.in_isect_norm = saved_isect;

      return type;
    }

    case TK_ARROW:
    {
      if(views_through_ref(l_type, opt))
        return fn(ast_child(l_type), r_type, env, visited, opt);

      ast_t* opened = NULL;

      if(open_left_arrow(l_type, visited, opt, &opened))
      {
        if(opened == NULL)
          return NULL;

        type_visit_t next = { l_type, visited };
        ast_t* result = fn(opened, r_type, env, &next, opt);
        ast_free_unattached(opened);
        return result;
      }

      break;
    }

    // Nothing can be read through a tuple. A condition or a type argument can
    // put one here before the flatten pass has checked it, so leave the arrow
    // for that check.
    case TK_TUPLETYPE:
    {
      BUILD(arrow, l_type,
        NODE(TK_ARROW, TREE(ast_dup(l_type)) TREE(ast_dup(r_type))));
      return arrow;
    }

    default: {}
  }

  *handled = false;
  return NULL;
}

typedef struct view_adapted_env_t
{
  ast_t* leaf;
  ast_t* ctx;
} view_adapted_env_t;

static ast_t* view_adapted(ast_t* l_type, ast_t* r_type, ast_t* leaf,
  ast_t* ctx, const type_visit_t* visited, pass_opt_t* opt);

static ast_t* view_adapted_left(ast_t* l_type, ast_t* r_type, void* env,
  const type_visit_t* visited, pass_opt_t* opt)
{
  view_adapted_env_t* a = (view_adapted_env_t*)env;
  return view_adapted(l_type, r_type, a->leaf, a->ctx, visited, opt);
}

// `l_type->r_type`, where the viewpoints in `r_type` are evaluated. The
// downgrade counts `leaf`, and `ctx` holds its siblings. `leaf` is `r_type`, an
// intersection that `r_type` is a member of, or a type that `r_type` has taken
// the place of.
static ast_t* view_adapted(ast_t* l_type, ast_t* r_type, ast_t* leaf,
  ast_t* ctx, const type_visit_t* visited, pass_opt_t* opt)
{
  bool handled = false;
  view_adapted_env_t env = { leaf, ctx };
  ast_t* dispatched = dispatch_view_left(l_type, r_type, view_adapted_left,
    &env, visited, opt, &handled);

  if(handled)
    return dispatched;

  switch(ast_id(r_type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    {
      bool isect = ast_id(r_type) == TK_ISECTTYPE;
      bool saved_isect = (opt != NULL) && opt->check.in_isect_norm;

      if((opt != NULL) && isect)
        opt->check.in_isect_norm = true;

      ast_t* type = ast_from(r_type, ast_id(r_type));

      for(ast_t* child = ast_child(r_type); child != NULL;
        child = ast_sibling(child))
      {
        if(!append_adapted(type, view_adapted(l_type, child, leaf, ctx,
          visited, opt)))
        {
          type = NULL;
          break;
        }
      }

      if(opt != NULL)
        opt->check.in_isect_norm = saved_isect;

      return type;
    }

    default: {}
  }

  bool ephemeral = false;
  viewpoint_downgrade_t d = VIEWPOINT_DOWNGRADE_NEVER;
  ast_t* own = NULL;

  if(viewpoint_left_is_ephemeral_isolated(l_type, &ephemeral, opt))
  {
    own = ast_dup(ctx);

    if(!type_same_tree(leaf, r_type))
    {
      ast_t* slot = ast_child(own);
      ast_replace(&slot, ast_dup(leaf));
    }

    d = ctx_downgrade(r_type, own, NULL, opt);
  }

  ast_t* result = NULL;

  if(d == VIEWPOINT_DOWNGRADE_NEVER)
  {
    result = view_leaf(l_type, r_type, opt);
  } else if((d == VIEWPOINT_DOWNGRADE_ALWAYS) && ephemeral &&
    !viewpoint_origin_simplify_unsatisfiable(l_type, opt)) {
    ast_t* val_cap = ast_from(l_type, TK_VAL);
    result = view_leaf(val_cap, r_type, opt);
    ast_free_unattached(val_cap);
  } else {
    // The downgrade of a type without type parameters never varies. If it did,
    // the type would stay a viewpoint, which code generation can't handle.
    pony_assert(!is_varying_downgrade(d) ||
      !leaf_count_is_fixed(leaf) || !leaf_count_is_fixed(own) ||
      !leaf_count_is_fixed(l_type));

    cap_pair_t nom_cap = nominal_concrete_cap(l_type, opt);
    result = view_arrow_create_origin(l_type, r_type, nom_cap);

    if(!ast_view_ctx_is_empty(own))
    {
      ast_arrow_set_view_ctx(result, own);
      own = NULL;
    }

    if((ast_id(viewpoint_right_end(result)) == TK_NOMINAL) &&
      viewpoint_spine_contains_any_this(result))
    {
      ast_t* compacted = view_try_compact_single_cap(result,
        ast_scope_parent(result), opt);

      if(compacted != NULL)
        result = compacted;
    }
  }

  ast_free_unattached(own);
  return result;
}

// The way from a leaf out to the type being adapted: each tuple element or
// intersection that the leaf is in.
typedef struct view_path_t
{
  const struct view_path_t* outer;

  // An intersection, which has one capability, so its members share the
  // downgrade of the whole. NULL for an element of a tuple.
  ast_t* isect;

  // For an element: the parts of its tuple, and its position.
  const view_parts_t* parts;
  size_t elem;
} view_path_t;

// Adapt `leaf` through `l_type`. `stored` is the view context of the arrow that
// this replaces, or NULL.
static ast_t* view_from_leaf(ast_t* l_type, ast_t* leaf,
  const view_path_t* path, ast_t* stored, pass_opt_t* opt)
{
  ast_t* counted = leaf;
  ast_t* ctx = view_ctx_create(leaf);

  for(const view_path_t* p = path; p != NULL; p = p->outer)
  {
    if(p->isect == NULL)
    {
      view_ctx_add_parts(ctx, counted, p->parts, p->elem, opt);
    } else {
      counted = p->isect;
      ast_free_unattached(ctx);
      ctx = view_ctx_create(leaf);
    }
  }

  view_ctx_add_stored(ctx, counted, stored, opt);
  ast_t* result = view_adapted(l_type, leaf, counted, ctx, NULL, opt);
  ast_free_unattached(ctx);
  return result;
}

// Adapt the type `r_type`, at `path` in the type being adapted, through
// `l_type`, which can be `iso^` or `trn^`: each leaf by itself. The viewpoints
// in `r_type` are evaluated, so one that is still an arrow is a leaf. Those in
// the body of an alias are evaluated when this unfolds it.
// defer_adapted and defer_arrow_left (pass/flatten.c) must follow the same
// steps.
static ast_t* view_down(ast_t* l_type, ast_t* r_type, const view_path_t* path,
  ast_t* stored, const type_visit_t* visited, pass_opt_t* opt)
{
  switch(ast_id(r_type))
  {
    case TK_TUPLETYPE:
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      // Only one union member holds at run time, so the others are no
      // siblings.
      bool isect = ast_id(r_type) == TK_ISECTTYPE;
      bool tuple = ast_id(r_type) == TK_TUPLETYPE;
      bool saved_isect = (opt != NULL) && opt->check.in_isect_norm;

      if((opt != NULL) && isect)
        opt->check.in_isect_norm = true;

      view_parts_t parts = { NULL, 0, 0, 0, 0 };
      view_path_t inside = { path, isect ? r_type : NULL, &parts, 0 };
      size_t elem = 0;

      for(ast_t* child = tuple ? ast_child(r_type) : NULL; child != NULL;
        child = ast_sibling(child))
        view_parts_add(&parts, child, elem++, NULL, opt);

      ast_t* type = ast_from(r_type, ast_id(r_type));

      for(ast_t* child = ast_child(r_type); child != NULL;
        child = ast_sibling(child))
      {
        if(!append_adapted(type, view_down(l_type, child,
          (isect || tuple) ? &inside : path, stored, visited, opt)))
        {
          type = NULL;
          break;
        }

        inside.elem++;
      }

      if(opt != NULL)
        opt->check.in_isect_norm = saved_isect;

      view_parts_free(&parts);
      return type;
    }

    case TK_TYPEALIASREF:
    {
      if(type_visit_contains_alias(visited, r_type))
        return ast_dup(r_type);

      // This evaluates the viewpoints in the body.
      // typealias_unfold_defer_arrows would leave them for `l_type` to adapt
      // first.
      unfold_scope_begin();
      ast_t* unfolded = typealias_unfold(r_type);
      type_visit_t next = { r_type, visited };
      ast_t* result = (unfolded != NULL) ?
        view_down(l_type, unfolded, path, stored, &next, opt) : NULL;

      if((result != NULL) && (ast_parent(result) == NULL))
        ast_set_scope(result, ast_scope_parent(r_type));

      ast_free_unattached(unfolded);
      unfold_scope_end();
      return result;
    }

    case TK_ARROW:
    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
      return view_from_leaf(l_type, r_type, path, stored, opt);

    default: {}
  }

  pony_assert(0);
  return NULL;
}

static ast_t* viewpoint_type_impl(ast_t* l_type, ast_t* r_type,
  ast_t* stored, const type_visit_t* visited, pass_opt_t* opt);

static ast_t* viewpoint_type_left(ast_t* l_type, ast_t* r_type, void* env,
  const type_visit_t* visited, pass_opt_t* opt)
{
  return viewpoint_type_impl(l_type, r_type, (ast_t*)env, visited, opt);
}

// flatten.c's defer_adapted and defer_arrow_left record the types this
// removes from a reduced arrow: they follow how this unfolds alias references,
// adapts each member of a union, intersection or tuple, adapts inner arrows
// (deferring eliminated left origins and adapting the right side), and keeps
// nominal RHS types whole. For an iso^ or trn^ left side, evaluate_views adapts
// the inner arrows and view_down does the other steps. A change to one of these
// functions needs the same change in defer_adapted and defer_arrow_left.
static ast_t* viewpoint_type_impl(ast_t* l_type, ast_t* r_type,
  ast_t* stored, const type_visit_t* visited, pass_opt_t* opt)
{
  bool handled = false;
  ast_t* dispatched = dispatch_view_left(l_type, r_type, viewpoint_type_left,
    stored, visited, opt, &handled);

  if(handled)
    return dispatched;

  if(viewpoint_left_is_ephemeral_isolated(l_type, NULL, opt))
  {
    ast_t* leaf = view_ctx_leaf(stored, r_type);
    ast_t* reduced = evaluate_views(r_type, opt);

    if(reduced == NULL)
      return NULL;

    ast_t* result;

    if((leaf == r_type) || ((ast_id(leaf) != TK_NOMINAL) &&
      (ast_id(leaf) != TK_TYPEPARAMREF) && (ast_id(leaf) != TK_ISECTTYPE) &&
      (ast_id(leaf) != TK_ARROW)))
    {
      // Where the arrow has no leaf of its own, or its leaf has become a tuple,
      // a union or an alias, each part of `reduced` is a leaf.
      result = view_down(l_type, reduced, NULL, stored, NULL, opt);
    } else {
      // The leaf is an intersection that `r_type` is a member of, or a type
      // that `r_type` has taken the place of. It still says how many values
      // `r_type` was.
      ast_t* ctx = view_ctx_create(leaf);
      view_ctx_add_stored(ctx, leaf, stored, opt);
      result = view_adapted(l_type, reduced, leaf, ctx, NULL, opt);
      ast_free_unattached(ctx);
    }

    if((result != NULL) && (ast_parent(result) == NULL))
      ast_set_scope(result, ast_scope_parent(r_type));

    ast_free_unattached(reduced);
    return result;
  }

  // A left side that can't be `iso^` or `trn^` never downgrades, so the view
  // context has no effect.
  switch(ast_id(r_type))
  {
    case TK_TUPLETYPE:
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      bool isect = ast_id(r_type) == TK_ISECTTYPE;
      bool saved_isect = (opt != NULL) && opt->check.in_isect_norm;

      if((opt != NULL) && isect)
        opt->check.in_isect_norm = true;

      ast_t* type = ast_from(r_type, ast_id(r_type));

      for(ast_t* child = ast_child(r_type); child != NULL;
        child = ast_sibling(child))
      {
        if(!append_adapted(type, viewpoint_type(l_type, child, opt)))
        {
          type = NULL;
          break;
        }
      }

      if(opt != NULL)
        opt->check.in_isect_norm = saved_isect;

      return type;
    }

    case TK_TYPEALIASREF:
    {
      unfold_scope_begin();
      ast_t* unfolded = typealias_unfold(r_type);
      ast_t* result = (unfolded != NULL) ?
        viewpoint_type(l_type, unfolded, opt) : NULL;

      // A recursive alias isn't the same type as what it names when types merge
      // (see guard_types_merge), so it stays if the viewpoint changes nothing.
      if((result != NULL) &&
        typealias_is_recursive((ast_t*)ast_data(r_type)) &&
        type_same_tree(result, unfolded))
      {
        ast_free_unattached(result);
        result = ast_dup(r_type);
      }

      if((result != NULL) && (ast_parent(result) == NULL))
        ast_set_scope(result, ast_scope_parent(r_type));

      ast_free_unattached(unfolded);
      unfold_scope_end();
      return result;
    }

    case TK_ARROW:
    {
      ast_t* reduced = viewpoint_rebuild_arrow(r_type, ast_child(r_type),
        ast_childidx(r_type, 1), opt);

      if(reduced == NULL)
        return NULL;

      ast_t* result = (ast_id(reduced) == TK_ARROW) ?
        view_leaf(l_type, reduced, opt) :
        viewpoint_type(l_type, reduced, opt);

      if((result != NULL) && (ast_parent(result) == NULL))
        ast_set_scope(result, ast_scope_parent(r_type));

      ast_free_unattached(reduced);
      return result;
    }

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
      return view_leaf(l_type, r_type, opt);

    default: {}
  }

  pony_assert(0);
  return NULL;
}

ast_t* viewpoint_type(ast_t* l_type, ast_t* r_type, pass_opt_t* opt)
{
  // Cycle base case for ASSUME_VIEWPOINT: viewpoint adaptation of a
  // self-reference propagates the rhs identity. ast_dup so callers that
  // re-parent the result via ast_append don't detach r_type from its
  // current parent.
  if(type_assume_enter_tagged(TYPE_ASSUME_VIEWPOINT, l_type, r_type,
    0, NULL, false, 0, 0, NULL) != -1)
    return ast_dup(r_type);

  ast_t* result = viewpoint_type_impl(l_type, r_type, NULL, NULL, opt);
  type_assume_leave(TYPE_ASSUME_VIEWPOINT);
  return result;
}

ast_t* viewpoint_rebuild_arrow(ast_t* orig, ast_t* l_type, ast_t* r_type,
  pass_opt_t* opt)
{
  pony_assert(ast_id(orig) == TK_ARROW);
  ast_t* stored = ast_arrow_view_ctx(orig);
  ast_t* result = (stored == NULL) ?
    viewpoint_type(l_type, r_type, opt) :
    viewpoint_type_impl(l_type, r_type, stored, NULL, opt);

  // The whole-type steps of `orig` apply to whatever the new sides adapt to:
  // a record on an arrow, a recorded change on a nominal type or a type
  // parameter, or each member of a union or tuple.
  cap_eph_op_t ops[2];
  size_t count = arrow_mods_ops(orig, ops);

  if(result == NULL)
    return NULL;

  for(size_t i = 0; i < count; i++)
    result = add_step(result, ops[i], opt);

  if((result != NULL) && (ast_parent(result) == NULL))
    ast_set_scope(result, ast_scope_parent(orig));

  return result;
}

static ast_t* arrow_leaf(ast_t* arrow)
{
  return view_ctx_leaf(ast_arrow_view_ctx(arrow), ast_childidx(arrow, 1));
}

// viewpoint_rebuild_arrow with `new_right` in place of the right side of
// `orig`. `new_right` is that side with another type in place of the type
// parameter at its right end, adapted through any inner arrows. If
// `sendable_end` isn't NULL, it's that other type, and it's sendable. If it's
// NULL, the downgrade depends on the type parameter.
static ast_t* rebuild_with_end(ast_t* orig, ast_t* new_right,
  ast_t* sendable_end, pass_opt_t* opt)
{
  pony_assert(ast_id(orig) == TK_ARROW);
  AST_GET_CHILDREN(orig, left, right);

  if((ast_id(viewpoint_right_end(orig)) != TK_TYPEPARAMREF) ||
    !viewpoint_left_is_ephemeral_isolated(left, NULL, opt))
    return viewpoint_rebuild_arrow(orig, left, new_right, opt);

  // Store the leaf, which is otherwise the right side.
  ast_t* counted = ast_dup(orig);
  ast_t* ctx = ast_arrow_view_ctx(counted);
  bool create = ctx == NULL;

  if(create)
    ctx = view_ctx_create(right);

  ast_t* slot = ast_child(ctx);
  ast_t* leaf = (ast_id(slot) == TK_NONE) ? right : slot;

  // A value that fits an iso is an iso, which never downgrades, and a downgrade
  // doesn't change the view of a val or a tag. So nothing is left to count in a
  // value that fits a sendable type. The exception is a leaf that is an
  // intersection: a type parameter in it downgrades when another member does.
  if((sendable_end != NULL) &&
    (ast_id(viewpoint_right_end(leaf)) == TK_TYPEPARAMREF))
    leaf = sendable_end;

  if(leaf != slot)
    ast_replace(&slot, ast_dup(leaf));

  if(create)
    ast_arrow_set_view_ctx(counted, ctx);

  ast_t* result = viewpoint_rebuild_arrow(counted, left, new_right, opt);
  ast_free_unattached(counted);
  return result;
}

ast_t* viewpoint_rebuild_with_bound(ast_t* orig, ast_t* bound,
  pass_opt_t* opt)
{
  return rebuild_with_end(orig, bound, NULL, opt);
}

static ast_t* view_as(ast_t* type, ast_t* right_end, ast_t* sendable_end,
  pass_opt_t* opt)
{
  if(ast_id(type) != TK_ARROW)
    return ast_dup(right_end);

  ast_t* right = view_as(ast_childidx(type, 1), right_end, sendable_end, opt);

  if(right == NULL)
    return NULL;

  ast_t* view = rebuild_with_end(type, right, sendable_end, opt);
  ast_free_unattached(right);
  return view;
}

ast_t* viewpoint_view_as(ast_t* type, ast_t* right_end, pass_opt_t* opt)
{
  if(ast_id(type) != TK_ARROW)
    return ast_dup(right_end);

  // Whether a value downgrades depends on the member that it fits, so view each
  // member on its own.
  if(ast_id(right_end) == TK_UNIONTYPE)
  {
    ast_t* result = ast_from(right_end, TK_UNIONTYPE);

    for(ast_t* child = ast_child(right_end); child != NULL;
      child = ast_sibling(child))
    {
      if(!append_adapted(result, viewpoint_view_as(type, child, opt)))
        return NULL;
    }

    ast_set_scope(result, ast_scope_parent(type));
    return result;
  }

  bool sendable = count_non_sendable_leaves(right_end, opt) == 0;
  return view_as(type, right_end, sendable ? right_end : NULL, opt);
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
      ok = (ast_bare_cap_eph(left) == TK_NONE);
      break;

    case TK_REF:
    case TK_VAL:
    case TK_BOX:
    case TK_TAG:
    case TK_THISTYPE:
    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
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

// Whether every left side in `type` is simple and non-ephemeral, and its
// rightmost type is `iso` or `#send`.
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

static ast_t* extract_preserve_wrap(ast_t* preserve_origin, ast_t* adapted,
  pass_opt_t* opt)
{
  if((preserve_origin == NULL) || (adapted == NULL))
    return adapted;

  ast_t* wrapped = viewpoint_type(preserve_origin, adapted, opt);
  ast_free_unattached(adapted);
  return wrapped;
}

static ast_t* viewpoint_extract_isolated(token_id l_cap, ast_t* r_type,
  ast_t* preserve_origin, pass_opt_t* opt)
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
        if(!append_adapted(res, viewpoint_extract_isolated(l_cap, child,
          preserve_origin, opt)))
          return NULL;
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

      ast_t* res = viewpoint_extract_isolated(l_cap, unfolded, preserve_origin,
        opt);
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
                return extract_preserve_wrap(preserve_origin, ast_dup(r_type),
                  opt);

              return extract_preserve_wrap(preserve_origin,
                viewpoint_extract_with_cap(TK_VAL, r_type, opt), opt);
            }

            return extract_preserve_wrap(preserve_origin,
              consume_type_owned(r_type, opt), opt);
          }
          else if(!has_iso && !has_ref_or_box)
          {
            return extract_preserve_wrap(preserve_origin,
              viewpoint_extract_with_cap(TK_VAL, r_type, opt), opt);
          }
        }

        return extract_preserve_wrap(preserve_origin,
          viewpoint_extract_iso_box(l_cap, r_type, opt), opt);
      }

      token_id r_cap = type_cap(r_type);
      token_id r_eph = type_eph(r_type);
      cap_aliasing(&r_cap, &r_eph);

      switch(r_cap)
      {
        case TK_ISO:
        case TK_CAP_SEND:
        case TK_CAP_SEND_STAR:
          return extract_preserve_wrap(preserve_origin,
            consume_type_owned(r_type, opt), opt);

        case TK_VAL:
        case TK_TAG:
        case TK_CAP_SHARE:
          if(type_eph(r_type) == TK_NONE)
            return extract_preserve_wrap(preserve_origin, ast_dup(r_type), opt);

          // Adapt modified capabilities (`iso!`, `#send!`, `val^`) through
          // `val->` so `!` adapts as `tag`/`#share` and `^` drops.
          return extract_preserve_wrap(preserve_origin,
            viewpoint_extract_with_cap(TK_VAL, r_type, opt), opt);

        case TK_TRN:
          // `iso ▷ trn` and `trn ▷ trn` both yield `val`.
          return extract_preserve_wrap(preserve_origin,
            viewpoint_extract_with_cap(TK_VAL, r_type, opt), opt);

        case TK_REF:
        case TK_BOX:
        case TK_CAP_READ:
        case TK_CAP_ALIAS:
        case TK_CAP_ANY:
        case TK_CAP_ANY_STAR:
          return extract_preserve_wrap(preserve_origin,
            viewpoint_extract_iso_box(l_cap, r_type, opt), opt);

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
            return extract_preserve_wrap(preserve_origin, ast_dup(r_type), opt);

          if(arrow_rightmost_is_iso_or_send(r_type))
            return extract_preserve_wrap(preserve_origin,
              consume_type_owned(r_type, opt), opt);
        }
        else if(!has_iso && !has_ref_or_box)
        {
          return extract_preserve_wrap(preserve_origin,
            viewpoint_extract_with_cap(TK_VAL, r_type, opt), opt);
        }
      }

      return extract_preserve_wrap(preserve_origin,
        viewpoint_extract_iso_box(l_cap, r_type, opt), opt);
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

static ast_t* viewpoint_extract_by_caps(ast_t* l_type, ast_t* r_type,
  pass_opt_t* opt)
{
  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;

  if(!viewpoint_possible_caps(l_type, caps, ephs, &count, opt) ||
    (count == 0))
  {
    count = 0;

    if(!viewpoint_written_caps(l_type, caps, ephs, &count, opt) ||
      (count == 0))
      return NULL;
  }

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
  {
    if(viewpoint_origin_simplify_unsatisfiable(l_type, opt))
      return NULL;

    return consume_type_owned(r_type, opt);
  }

  if(all_non_eph_iso_trn)
  {
    ast_t* preserve = viewpoint_origin_simplify_unsatisfiable(l_type, opt) ?
      l_type : NULL;
    return viewpoint_extract_isolated(any_iso ? TK_ISO : TK_TRN, r_type,
      preserve, opt);
  }

  return NULL;
}

typedef struct view_opt_scope_t
{
  bool pushed;
  pass_opt_t* saved;
} view_opt_scope_t;

static view_opt_scope_t view_opt_scope_begin(pass_opt_t* opt)
{
  view_opt_scope_t scope = {false, NULL};

  if((opt != NULL) && (pass_active_opt() != opt))
  {
    scope.pushed = true;
    scope.saved = pass_active_opt_push(opt);
  }

  return scope;
}

static void view_opt_scope_end(view_opt_scope_t scope)
{
  if(scope.pushed)
    pass_active_opt_pop(scope.saved);
}

static ast_t* viewpoint_extract_impl(ast_t* l_type, ast_t* r_type,
  pass_opt_t* opt)
{
  switch(ast_id(l_type))
  {
    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(l_type);

      if(unfolded == NULL)
        return NULL;

      ast_t* result = viewpoint_extract_impl(unfolded, r_type, opt);
      ast_free_unattached(unfolded);
      return result;
    }

    case TK_UNIONTYPE:
    {
      ast_t* result = NULL;

      for(ast_t* child = ast_child(l_type); child != NULL;
        child = ast_sibling(child))
      {
        ast_t* part = viewpoint_extract_impl(child, r_type, opt);

        if(part == NULL)
        {
          ast_free_unattached(result);
          return NULL;
        }

        result = (result == NULL) ? part : type_union_owned(opt, result, part);
      }

      return result;
    }

    case TK_ISO:
    case TK_TRN:
      if(ast_bare_cap_eph(l_type) == TK_NONE)
        return viewpoint_extract_isolated(ast_id(l_type), r_type, NULL, opt);
      break;

    case TK_REF:
      return consume_type_owned(r_type, opt);

    case TK_ARROW:
    case TK_ISECTTYPE:
    {
      ast_t* res = viewpoint_extract_by_caps(l_type, r_type, opt);

      if(res != NULL)
        return res;
      break;
    }

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    {
      if(cap_series_ends_in_view(l_type))
      {
        ast_t* res = viewpoint_extract_by_caps(l_type, r_type, opt);

        if(res != NULL)
          return res;
        break;
      }

      token_id l_cap = type_cap(l_type);
      token_id l_eph = type_eph(l_type);
      cap_aliasing(&l_cap, &l_eph);

      if(((l_cap == TK_ISO) || (l_cap == TK_TRN)) && (l_eph == TK_NONE))
      {
        ast_t* preserve = viewpoint_origin_simplify_unsatisfiable(l_type, opt) ?
          l_type : NULL;
        return viewpoint_extract_isolated(l_cap, r_type, preserve, opt);
      }

      if(l_cap == TK_REF)
      {
        if(viewpoint_origin_simplify_unsatisfiable(l_type, opt))
          break;

        return consume_type_owned(r_type, opt);
      }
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

ast_t* viewpoint_extract(ast_t* l_type, ast_t* r_type, pass_opt_t* opt)
{
  view_opt_scope_t opt_scope = view_opt_scope_begin(opt);
  ast_t* res = viewpoint_extract_impl(l_type, r_type, opt);
  view_opt_scope_end(opt_scope);
  return res;
}

typedef enum
{
  // A type parameter has each capability in the set that is written on it.
  POSSIBLE_CAPS_WRITTEN,

  // A type parameter has only the capabilities that its constraint and each
  // enclosing iftype leave it. The capability written on it can be a wider set.
  POSSIBLE_CAPS_EXACT,

  // As POSSIBLE_CAPS_EXACT, but a left side that can't be read through, such as
  // a tag, adds nothing. In the other modes, the capabilities can't be listed
  // then.
  POSSIBLE_CAPS_SKIP_UNREADABLE,

  // As POSSIBLE_CAPS_EXACT, but without the iftypes and guards that narrow a
  // type parameter: the capabilities that its declared constraint allows, with
  // `this` always {ref, val, box}.
  POSSIBLE_CAPS_DECLARED,

  // Like POSSIBLE_CAPS_DECLARED for type parameters, but uses the active
  // `this` capability range (such as {val, box} in a primitive method body).
  POSSIBLE_CAPS_DECLARED_SIMPLIFY
} possible_caps_mode_t;

typedef struct this_caps_t
{
  token_id cap[THIS_BINDING_COUNT];
} this_caps_t;

typedef struct possible_caps_cache_t
{
  token_id initial_this_cap;
  bool used;
  // Indexed by [with_mods ? 1 : 0][own_slot][enc_slot], where each slot is:
  // 0 = initial_this_cap, 1 = TK_REF, 2 = TK_VAL, 3 = TK_BOX.
  alias_memo_t* slots[2][4][4];
  // Indexed by [position][own_slot][enc_slot] for cap_dispatch_mask_eval.
  cap_dispatch_memo_t dispatch_slots[CAP_DISPATCH_POS_COUNT][4][4];
} possible_caps_cache_t;

static void possible_caps_cache_free(possible_caps_cache_t* cache)
{
  if(!cache->used)
    return;

  for(int o = 0; o < 4; o++)
  {
    for(int e = 0; e < 4; e++)
    {
      for(int m = 0; m < 2; m++)
      {
        if(cache->slots[m][o][e] != NULL)
          alias_memo_free(cache->slots[m][o][e]);
      }

      for(int p = 0; p < CAP_DISPATCH_POS_COUNT; p++)
        cap_dispatch_memo_free(&cache->dispatch_slots[p][o][e]);
    }
  }
}

static cap_dispatch_status_t arrow_possible_caps(ast_t* arrow,
  this_caps_t this_caps, const cap_member_t* start, bool with_mods,
  possible_caps_mode_t mode, const viewpoint_case_t* vcase, token_id* caps,
  token_id* ephs, int* count, int* split_budget,
  possible_caps_cache_t* cache, pass_opt_t* opt);

static cap_dispatch_status_t possible_caps_rec(ast_t* type,
  this_caps_t this_caps, const cap_member_t* start, bool with_mods,
  possible_caps_mode_t mode, const viewpoint_case_t* vcase, token_id* caps,
  token_id* ephs, int* count, int* split_budget,
  possible_caps_cache_t* cache, pass_opt_t* opt);

static bool possible_caps_impl(ast_t* type, token_id this_cap,
  const cap_member_t* start, bool with_mods, possible_caps_mode_t mode,
  const viewpoint_case_t* vcase, token_id* caps, token_id* ephs, int* count,
  pass_opt_t* opt);

static bool typeparam_can_be_union(ast_t* ref, possible_caps_mode_t mode);

static ast_t* dispatch_this_identity_origin(ast_t* norm, bool kept,
  possible_caps_mode_t mode, pass_opt_t* opt);

static cap_dispatch_status_t dispatch_this_possible_caps_mask_top(
  ast_t* recv, bool kept, possible_caps_mode_t mode, uint8_t* out_mask,
  pass_opt_t* opt);

static ast_t* type_with_declared_refs(ast_t* type);

static bool type_simplify_unsatisfiable(ast_t* a, ast_t* b, bool exact_mode,
  pass_opt_t* opt);

static bool arrow_mods_are_identity(ast_t* arrow, possible_caps_mode_t mode,
  pass_opt_t* opt);

// How many varying arrows one case can fix. Each doubles the number of cases.
#define VIEW_CASE_MAX 4

struct viewpoint_case_t
{
  int count;
  ast_t* arrow[VIEW_CASE_MAX];
  viewpoint_downgrade_t downgrade[VIEW_CASE_MAX];
};

// Whether the leaves of two arrows are known to have the same number of
// non-sendable leaves at every instantiation.
static bool same_leaf(ast_t* a, ast_t* b, pass_opt_t* opt)
{
  a = arrow_leaf(a);
  b = arrow_leaf(b);

  if(leaf_count_is_fixed(a) && leaf_count_is_fixed(b))
    return count_non_sendable_leaves(a, opt) ==
      count_non_sendable_leaves(b, opt);

  ast_t* a_leaf = counted_form(a, opt);
  ast_t* b_leaf = counted_form(b, opt);
  bool same = type_assume_same(a_leaf, b_leaf, true);
  ast_free_unattached(a_leaf);
  ast_free_unattached(b_leaf);
  return same;
}

// A new context with the siblings of `arrow` and no leaf. It leaves out a
// sibling that an iftype has narrowed to be always sendable. It has a
// TK_VIEWFORCED if one is now always non-sendable.
static ast_t* live_ctx(ast_t* arrow, pass_opt_t* opt)
{
  ast_t* ctx = view_ctx_create(arrow);
  view_ctx_add_stored(ctx, arrow_leaf(arrow), ast_arrow_view_ctx(arrow), opt);
  return ctx;
}

// Whether two arrows are known to have the same downgrade at every
// instantiation. It depends on the leaf and the siblings alone.
static bool same_downgrade(ast_t* a, ast_t* b, pass_opt_t* opt)
{
  ast_t* a_ctx = ast_arrow_view_ctx(a);
  ast_t* b_ctx = ast_arrow_view_ctx(b);

  if(!same_leaf(a, b, opt))
    return false;

  if(ctx_segs_same(a_ctx, b_ctx, same_ctx_type, NULL))
    return true;

  ast_t* a_live = live_ctx(a, opt);
  ast_t* b_live = live_ctx(b, opt);
  bool same = ctx_segs_same(a_live, b_live, same_ctx_type, NULL);
  ast_free_unattached(a_live);
  ast_free_unattached(b_live);
  return same;
}

// Whether `a` is known to downgrade wherever `b` does: same_leaf is true for
// them, and `a` has at least the siblings of `b`. So one element of a pair
// downgrades wherever its type does by itself.
static bool downgrades_with(ast_t* a, ast_t* b, pass_opt_t* opt)
{
  if(!same_leaf(a, b, opt))
    return false;

  ast_t* a_live = live_ctx(a, opt);
  ast_t* b_live = live_ctx(b, opt);
  bool within = ctx_segs_within(b_live, a_live, same_ctx_type, NULL);
  ast_free_unattached(a_live);
  ast_free_unattached(b_live);
  return within;
}

// Whether an instantiation can have the answers of `vcase`.
static bool case_is_possible(const viewpoint_case_t* vcase, pass_opt_t* opt)
{
  for(int i = 0; i < vcase->count; i++)
  {
    if(vcase->downgrade[i] != VIEWPOINT_DOWNGRADE_NEVER)
      continue;

    for(int j = 0; j < vcase->count; j++)
    {
      if((vcase->downgrade[j] == VIEWPOINT_DOWNGRADE_ALWAYS) &&
        downgrades_with(vcase->arrow[i], vcase->arrow[j], opt))
        return false;
    }
  }

  return true;
}

// `d`, the downgrade of `arrow`, in `vcase`, which can be NULL. Returns `d`
// unchanged when `d` isn't VARIES or `vcase` doesn't fix `arrow`.
static viewpoint_downgrade_t downgrade_in_case(viewpoint_downgrade_t d,
  ast_t* arrow, const viewpoint_case_t* vcase, pass_opt_t* opt)
{
  if((d != VIEWPOINT_DOWNGRADE_VARIES) || (vcase == NULL))
    return d;

  for(int i = 0; i < vcase->count; i++)
  {
    if((vcase->arrow[i] == arrow) ||
      same_downgrade(vcase->arrow[i], arrow, opt))
      return vcase->downgrade[i];
  }

  return d;
}

static bool case_lookup_arrow(ast_t* arrow, const viewpoint_case_t* vcase,
  viewpoint_downgrade_t* out)
{
  if(vcase == NULL)
    return false;

  for(int i = 0; i < vcase->count; i++)
  {
    if(vcase->arrow[i] == arrow)
    {
      *out = vcase->downgrade[i];
      return true;
    }
  }

  return false;
}

static viewpoint_downgrade_t case_downgrade(ast_t* arrow,
  const viewpoint_case_t* vcase, pass_opt_t* opt)
{
  viewpoint_downgrade_t d;

  if(case_lookup_arrow(arrow, vcase, &d))
    return d;

  return downgrade_in_case(viewpoint_arrow_downgrade(arrow, opt), arrow, vcase,
    opt);
}

// Whether the capability of `type` depends on a downgrade that `vcase` doesn't
// fix: `type` is an arrow that varies, or has one in a side, an element or a
// member at any depth. Type arguments don't count.
static bool varies_in(ast_t* type, const viewpoint_case_t* vcase,
  const type_visit_t* visited, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_ARROW:
      if(is_varying_downgrade(case_downgrade(type, vcase, opt)))
        return true;
      // fall-through
    case TK_TUPLETYPE:
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if((ast_id(child) != TK_VIEWMODS) && (ast_id(child) != TK_VIEWCTX) &&
          varies_in(child, vcase, visited, opt))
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
      bool r = varies_in(unfolded, vcase, &next, opt);
      ast_free_unattached(unfolded);
      return r;
    }

    default: {}
  }

  return false;
}

bool viewpoint_varies(ast_t* type, pass_opt_t* opt)
{
  return varies_in(type, NULL, NULL, opt);
}

bool viewpoint_varies_in(ast_t* type, const viewpoint_case_t* vcase,
  pass_opt_t* opt)
{
  return varies_in(type, vcase, NULL, opt);
}

// Replace the view context of `arrow` with what it says while the types in it
// keep their constraints: without the siblings that can't be non-sendable, and
// with TK_VIEWFORCED where one always is.
static void settle_ctx(ast_t* arrow, pass_opt_t* opt)
{
  ast_t* stored = ast_arrow_view_ctx(arrow);

  if(stored == NULL)
    return;

  ast_t* ctx = live_ctx(arrow, opt);
  ast_t* leaf = ast_child(stored);

  if(ast_id(leaf) != TK_NONE)
  {
    ast_t* slot = ast_child(ctx);
    ast_replace(&slot, ast_dup(leaf));
  }

  ast_remove(stored);

  if(!ast_view_ctx_is_empty(ctx))
    ast_arrow_set_view_ctx(arrow, ctx);
  else
    ast_free_unattached(ctx);
}

static ast_t* settle_arrows(ast_t* arrow, bool open, bool* rebuilt,
  pass_opt_t* opt);

static ast_t* settle_dispatch_recv(ast_t* recv, bool* rebuilt, pass_opt_t* opt)
{
  if(recv == NULL)
    return NULL;

  switch(ast_id(recv))
  {
    case TK_ARROW:
    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
      return settle_arrows(recv, true, rebuilt, opt);

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      bool any_rebuilt = false;
      ast_t* res = ast_from(recv, ast_id(recv));

      for(ast_t* c = ast_child(recv); c != NULL; c = ast_sibling(c))
      {
        ast_t* sc = settle_dispatch_recv(c, &any_rebuilt, opt);

        if(sc == NULL)
        {
          ast_free_unattached(res);
          return NULL;
        }

        ast_append(res, sc);
      }

      if(any_rebuilt)
      {
        *rebuilt = true;
        return res;
      }

      ast_free_unattached(res);
      return ast_dup(recv);
    }

    default:
      return ast_dup(recv);
  }
}

static void force_ctx(ast_t* arrow)
{
  ast_t* stored = ast_arrow_view_ctx(arrow);
  ast_t* ctx = view_ctx_create(arrow);
  view_ctx_force(ctx);

  if(stored != NULL)
  {
    ast_t* leaf = ast_child(stored);

    if(ast_id(leaf) != TK_NONE)
    {
      ast_t* slot = ast_child(ctx);
      ast_replace(&slot, ast_dup(leaf));
    }

    ast_remove(stored);
  }

  ast_arrow_set_view_ctx(arrow, ctx);
}

// Sets `*rebuilt` only when re-adapting an arrow (which can replace an
// iftype-narrowed left type parameter with its capability), not when
// normalizing a recursive-alias arrow in place.
static ast_t* settle_arrows(ast_t* arrow, bool open, bool* rebuilt,
  pass_opt_t* opt)
{
  if(ast_is_dispatch_this(arrow))
  {
    uint8_t mask = CAP_DISPATCH_MASK_NONE;
    bool kept = ast_dispatch_this_kept(arrow);

    if(!viewpoint_origin_simplify_unsatisfiable(ast_child(arrow), opt) &&
      (dispatch_this_possible_caps_mask_top(ast_child(arrow), kept,
      POSSIBLE_CAPS_EXACT, &mask, opt) == CAP_DISPATCH_OK))
    {
      token_id single = cap_dispatch_mask_single(mask);

      if(single != TK_NONE)
      {
        *rebuilt = true;
        return ast_from(arrow, single);
      }
    }

    bool child_rebuilt = false;
    ast_t* settled_recv = settle_dispatch_recv(ast_child(arrow),
      &child_rebuilt, opt);

    if(settled_recv == NULL)
      return NULL;

    if(child_rebuilt)
    {
      *rebuilt = true;
      ast_t* d = viewpoint_dispatch_this(settled_recv, kept, arrow, opt);
      ast_free_unattached(settled_recv);
      return (d != NULL) ? d : ast_dup(arrow);
    }

    ast_free_unattached(settled_recv);
    return ast_dup(arrow);
  }

  if(ast_id(arrow) != TK_ARROW)
    return ast_dup(arrow);

  AST_GET_CHILDREN(arrow, left, right);
  viewpoint_downgrade_t d = viewpoint_arrow_downgrade(arrow, opt);
  bool varies = is_varying_downgrade(d);
  bool unsat_origin = varies && !open &&
    viewpoint_origin_simplify_unsatisfiable(left, opt);
  bool force_unsat = unsat_origin ||
    ((d == VIEWPOINT_DOWNGRADE_ALWAYS) &&
      viewpoint_origin_simplify_unsatisfiable(left, opt));
  bool closes = varies && !open && !unsat_origin;
  bool changed = closes || force_unsat || (d == VIEWPOINT_DOWNGRADE_ALWAYS);
  ast_t* l = closes ? ast_from(left, TK_VAL) :
    settle_arrows(left, true, &changed, opt);
  ast_t* r = settle_arrows(right, open, &changed, opt);

  if((l == NULL) || (r == NULL))
  {
    ast_free_unattached(l);
    ast_free_unattached(r);
    return NULL;
  }

  ast_t* result = ast_dup(arrow);

  // A `!` on a value that is always a val or a tag here has no effect. The type
  // arguments are the same outside, but the constraint that says so isn't.
  if(!arrow_mods_empty(result) &&
    arrow_mods_are_identity(result, POSSIBLE_CAPS_WRITTEN, opt))
    ast_remove(arrow_mods(result));

  ast_t* ctx = ast_arrow_view_ctx(result);

  if(force_unsat)
    force_ctx(result);
  else if(varies)
    settle_ctx(result, opt);
  else if((d == VIEWPOINT_DOWNGRADE_NEVER) && (ctx != NULL))
    ast_remove(ctx);

  cap_pair_t norm_cap = { TK_NONE, TK_NONE };

  if(!changed && (viewpoint_recorded_type(result) == NULL) &&
    (ast_id(l) != TK_ISO) && (ast_id(l) != TK_TRN) &&
    (ast_id(l) != TK_VAL) && (ast_id(l) != TK_BOX))
  {
    norm_cap = uniform_nominal_concrete_cap(l, NULL, opt);

    if((norm_cap.cap != TK_NONE) && !leads_to_recursive_alias(r, false))
      changed = true;
  }

  if(changed)
  {
    *rebuilt = true;
    ast_t* built = viewpoint_rebuild_arrow(result, l, r, opt);

    if((built != NULL) && (ast_parent(built) == NULL))
      ast_set_scope(built, ast_scope_parent(arrow));

    ast_free_unattached(result);
    ast_free_unattached(l);
    ast_free_unattached(r);
    return built;
  }

  ast_t* old_left = ast_child(result);
  ast_replace(&old_left, l);
  ast_t* old_right = ast_childidx(result, 1);
  ast_replace(&old_right, r);

  if(norm_cap.cap != TK_NONE)
  {
    if((norm_cap.cap == TK_REF) && arrow_mods_empty(result))
    {
      ast_t* inner = ast_take(old_right);
      ast_free_unattached(result);
      return inner;
    }

    normalize_arrow_left_cap(result, old_left, norm_cap);
  }

  return result;
}

ast_t* viewpoint_settle(ast_t* arrow, bool open, bool* changed,
  pass_opt_t* opt)
{
  pony_assert(ast_id(arrow) == TK_ARROW);
  *changed = false;
  return settle_arrows(arrow, open, changed, opt);
}

// Add each VIEWPOINT_DOWNGRADE_VARIES arrow in `type` to `vcase`, except one
// with the same downgrade as an arrow already in it. Leaves out EXCEPT_ISO
// arrows, arrows inside an alias, and arrows that don't fit.
static void collect_varying(ast_t* type, viewpoint_case_t* vcase,
  pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_ARROW:
      if((vcase->count < VIEW_CASE_MAX) &&
        (case_downgrade(type, vcase, opt) == VIEWPOINT_DOWNGRADE_VARIES))
      {
        vcase->arrow[vcase->count] = type;
        vcase->downgrade[vcase->count] = VIEWPOINT_DOWNGRADE_NEVER;
        vcase->count++;
      }

      collect_varying(ast_child(type), vcase, opt);
      collect_varying(ast_childidx(type, 1), vcase, opt);
      return;

    case TK_TUPLETYPE:
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
        collect_varying(child, vcase, opt);

      return;

    default: {}
  }
}

static bool every_case_impl(ast_t* a, ast_t* b, viewpoint_case_fn* fn,
  void* env, bool require_split, bool only_possible, pass_opt_t* opt)
{
  viewpoint_case_t vcase;
  memset(&vcase, 0, sizeof(viewpoint_case_t));
  collect_varying(a, &vcase, opt);

  if(b != NULL)
    collect_varying(b, &vcase, opt);

  if(require_split && (vcase.count == 0))
    return false;

  for(int bits = 0; bits < (1 << vcase.count); bits++)
  {
    for(int i = 0; i < vcase.count; i++)
      vcase.downgrade[i] = ((bits & (1 << i)) != 0) ?
        VIEWPOINT_DOWNGRADE_ALWAYS : VIEWPOINT_DOWNGRADE_NEVER;

    if(only_possible && (vcase.count > 0) && !case_is_possible(&vcase, opt))
      continue;

    // Few cases fail, so check whether the case can happen only then.
    if(!fn(a, b, &vcase, env) && case_is_possible(&vcase, opt))
      return false;
  }

  return true;
}

bool viewpoint_every_case(ast_t* a, ast_t* b, viewpoint_case_fn* fn, void* env,
  pass_opt_t* opt)
{
  return every_case_impl(a, b, fn, env, false, false, opt);
}

bool viewpoint_each_possible_case(ast_t* type, viewpoint_case_fn* fn,
  void* env, pass_opt_t* opt)
{
  return every_case_impl(type, NULL, fn, env, false, true, opt);
}

bool viewpoint_split_cases_hold(ast_t* a, ast_t* b, viewpoint_case_fn* fn,
  void* env, pass_opt_t* opt)
{
  return every_case_impl(a, b, fn, env, true, false, opt);
}

static ast_t* join_target(ast_t* arrow, const token_id* caps,
  const token_id* ephs, int count, bool upper, viewpoint_cap_map_t* map,
  capentry_kind_t kind, ast_t* pos, bool* changed);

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

// The innermost target of `arrow` with the least upper bound (`upper`) or the
// greatest lower bound of the capabilities it can have in `vcase`. NULL when
// they can't be listed or have no such bound.
static ast_t* listed_join(ast_t* arrow, bool upper,
  const viewpoint_case_t* vcase, pass_opt_t* opt)
{
  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;

  if(!possible_caps_impl(arrow, TK_CAP_READ, NULL, true, POSSIBLE_CAPS_EXACT,
    vcase, caps, ephs, &count, opt))
    return NULL;

  return join_target(arrow, caps, ephs, count, upper, NULL, CAPENTRY_NEED,
    arrow, NULL);
}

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
  cap_member_t start, const viewpoint_case_t* vcase, pass_opt_t* opt)
{
  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;

  if(!possible_caps_impl(arrow, TK_CAP_READ, &start, true,
    POSSIBLE_CAPS_EXACT, vcase, caps, ephs, &count, opt))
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
  const viewpoint_case_t* vcase, pass_opt_t* opt)
{
  if(!side_is_view(ast_child(arrow)) && !side_is_view(ast_childidx(arrow, 1)))
    return bound;

  pony_assert((bound == NULL) || (ast_id(bound) == TK_NOMINAL) ||
    (ast_id(bound) == TK_TYPEPARAMREF));

  ast_t* target = viewpoint_arrow_target(arrow);

  if(target == NULL)
    return bound;

  cap_member_t starts[CAP_MEMBERS_MAX];
  int start_count = cap_members(type_start_cap(target), TK_NONE, starts);
  bool bounds_all = (bound != NULL) && !cap_series_has_conversion(bound);

  for(int i = 0; bounds_all && (i < start_count); i++)
  {
    bounds_all = bounds_from_start(arrow, bound, upper,
      start_of(target, starts[i]), vcase, opt);
  }

  if(bounds_all)
    return bound;

  ast_free_unattached(bound);
  return listed_join(arrow, upper, vcase, opt);
}

// Remove from `members`, the capabilities in the set that `typeparamref` starts
// from, those that its constraint (and, unless `declared_only` is true, each
// enclosing iftype) rules out, and return how many are left. If that is 0,
// `members` doesn't change.
static int only_allowed_caps(ast_t* typeparamref, cap_member_t* members,
  int count, bool declared_only)
{
  ast_t* def = (ast_t*)ast_data(typeparamref);
  pony_assert(count <= CAP_MEMBERS_MAX);

  if(def == NULL)
    return count;

  capset_t allowed = declared_only ?
    typeparam_canon_or_permitted_capset(def, true) :
    typeparam_capset(def);

  // Only #send* and #any* have a member that is ephemeral. In the other sets,
  // the member without the `^` stands for both.
  if(!is_cap_star(type_start_cap(typeparamref)))
  {
    if((allowed & CAPSET_ISO_EPH) != 0)
      allowed |= CAPSET_ISO;

    if((allowed & CAPSET_TRN_EPH) != 0)
      allowed |= CAPSET_TRN;
  }

  cap_member_t kept[CAP_MEMBERS_MAX];
  int kept_count = 0;

  for(int i = 0; i < count; i++)
  {
    if((allowed & capset_of(members[i].cap, members[i].eph)) != 0)
      kept[kept_count++] = members[i];
  }

  if(!declared_only)
    kept_count = typeparam_keep_permitted_caps(typeparamref, kept, kept_count,
      is_cap_star(type_start_cap(typeparamref)));

  memcpy(members, kept, (size_t)kept_count * sizeof(cap_member_t));
  return kept_count;
}

// Like only_allowed_caps, except that if none are left, this keeps them all:
// nothing can have such a type, and an error about it is clearer with every
// capability in it.
static int keep_allowed_caps(ast_t* typeparamref, cap_member_t* members,
  int count, bool declared_only)
{
  int allowed_count = only_allowed_caps(typeparamref, members, count,
    declared_only);
  return (allowed_count == 0) ? count : allowed_count;
}

bool viewpoint_no_typearg_fits(ast_t* type)
{
  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    cap_member_t members[CAP_MEMBERS_MAX];
    int count = cap_members(type_start_cap(type), TK_NONE, members);
    return (count > 0) && (only_allowed_caps(type, members, count, false) == 0);
  }

  return (ast_id(type) == TK_ARROW) &&
    (viewpoint_no_typearg_fits(ast_child(type)) ||
    viewpoint_no_typearg_fits(ast_childidx(type, 1)));
}

// Whether the bounds of `arrow` in `vcase` must come from the capabilities of
// the whole arrow. If so, `*bound` is the upper or the lower bound, or NULL
// when there is none.
//
// The other way to get a bound takes the bound of one side and adapts it
// through the other. That is wrong when a downgrade inside `arrow` varies,
// because adaptation doesn't keep the order of capabilities: iso^ is below val,
// but box->iso^ is tag and box->val is val. A whole-type step doesn't keep it
// either (mods_need_listed_bound).
static bool bound_is_listed(ast_t* arrow, bool upper,
  const viewpoint_case_t* vcase, ast_t** bound, pass_opt_t* opt)
{
  bool varies = varies_in(arrow, vcase, NULL, opt);

  if(!varies && !mods_need_listed_bound(arrow))
    return false;

  // A left side with one capability can be replaced by it. Then the bound keeps
  // the link to the target's type arguments.
  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;
  ast_t* left = ast_child(arrow);

  if(!varies && viewpoint_possible_caps(left, caps, ephs, &count, opt) &&
    (count == 1) && (ephs[0] == TK_NONE) && !is_cap_set(caps[0]))
  {
    ast_t* single = ast_dup(arrow);
    ast_t* single_left = ast_child(single);
    ast_replace(&single_left, ast_from(left, caps[0]));
    *bound = upper ? viewpoint_upper_in(single, vcase, opt) :
      viewpoint_lower_in(single, vcase, opt);
    ast_free_unattached(single);
    return true;
  }

  *bound = listed_join(arrow, upper, vcase, opt);
  return true;
}

static bool can_be_read_in(ast_t* type, const viewpoint_case_t* vcase,
  pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      {
        if(!can_be_read_in(c, vcase, opt))
          return false;
      }

      return true;

    case TK_ARROW:
    {
      ast_t* upper = viewpoint_upper_in(type, vcase, opt);

      if(upper == NULL)
        return false;

      ast_free_unattached(upper);
      return true;
    }

    default:
      return true;
  }
}

static ast_t* check_readable_bound(ast_t* result,
  const viewpoint_case_t* vcase, pass_opt_t* opt)
{
  if((result != NULL) && !can_be_read_in(result, vcase, opt))
  {
    ast_free_unattached(result);
    return NULL;
  }

  return result;
}

static ast_t* finish_expanded_bound(ast_t* type, ast_t* result, bool upper,
  const viewpoint_case_t* vcase, pass_opt_t* opt)
{
  if(result == NULL)
    return NULL;

  if(ast_id(result) == TK_ARROW)
  {
    if(type_same_tree(result, type))
    {
      ast_free_unattached(result);
      return NULL;
    }

    ast_t* bound = upper ? viewpoint_upper_in(result, vcase, opt) :
      viewpoint_lower_in(result, vcase, opt);
    ast_free_unattached(result);
    return bound;
  }

  return check_readable_bound(result, vcase, opt);
}

static ast_t* expand_bound_sides(ast_t* type, bool upper,
  const viewpoint_case_t* vcase, bool* expanded, pass_opt_t* opt)
{
  AST_GET_CHILDREN(type, left, right);
  *expanded = true;

  switch(ast_id(left))
  {
    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(left);

      if(unfolded == NULL)
        return NULL;

      ast_t* result = viewpoint_rebuild_arrow(type, unfolded, right, opt);
      ast_free_unattached(unfolded);
      return finish_expanded_bound(type, result, upper, vcase, opt);
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      return finish_expanded_bound(type,
        viewpoint_rebuild_arrow(type, left, right, opt), upper, vcase, opt);

    case TK_TUPLETYPE:
      return NULL;

    default: {}
  }

  switch(ast_id(right))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      return finish_expanded_bound(type,
        viewpoint_rebuild_arrow(type, left, right, opt), upper, vcase, opt);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(right);

      if(unfolded == NULL)
        return NULL;

      ast_t* result = viewpoint_rebuild_arrow(type, left, unfolded, opt);
      ast_free_unattached(unfolded);
      return finish_expanded_bound(type, result, upper, vcase, opt);
    }

    default: {}
  }

  *expanded = false;
  return NULL;
}

// An upper bound of an arrow, computed from the bounds of its sides. See
// nested_view_bound for when it is wrong or missing.
static ast_t* upper_from_sides(ast_t* type, const viewpoint_case_t* vcase,
  pass_opt_t* opt)
{
  // T = N | A
  // s = {k}
  // upper(s p'->T k p) = isect[k' in s](T (k'->k) eph(s, p', p))
  // eph(s, p', p) = { unalias(p) if p' = ^, forall k in s . k in {iso, trn}
  //                 { p          otherwise
  // When the arrow's downgrade is VIEWPOINT_DOWNGRADE_ALWAYS, ephemeral
  // iso^/trn^ on the left adapt as non-ephemeral val instead of unaliasing p.
  AST_GET_CHILDREN(type, left, right);
  bool eph_val = case_downgrade(type, vcase, opt) ==
    VIEWPOINT_DOWNGRADE_ALWAYS;
  ast_t* r_right = right;

  switch(ast_id(right))
  {
    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
      break;

    case TK_ARROW:
      r_right = viewpoint_upper_in(right, vcase, opt);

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
      l_eph = ast_bare_cap_eph(left);
      break;

    case TK_THISTYPE:
      l_cap = TK_BOX;
      break;

    case TK_NOMINAL:
      l_cap = type_cap(left);
      l_eph = type_eph(left);
      break;

    case TK_TYPEPARAMREF:
    {
      l_cap = type_cap(left);
      l_eph = type_eph(left);

      // Its constraint or an iftype can leave only one of the capabilities in
      // the set.
      token_id caps[CAP_SPLIT_MAX];
      token_id ephs[CAP_SPLIT_MAX];
      int count = 0;

      if(is_cap_set(l_cap) &&
        viewpoint_possible_caps(left, caps, ephs, &count, opt) && (count == 1))
      {
        l_cap = caps[0];
        l_eph = ephs[0];
      }
      break;
    }

    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
    {
      token_id l_caps[CAP_SPLIT_MAX];
      token_id l_ephs[CAP_SPLIT_MAX];
      int l_count = 0;

      if(!possible_caps_impl(left, TK_CAP_READ, NULL, true,
        POSSIBLE_CAPS_EXACT, vcase, l_caps, l_ephs, &l_count, opt) ||
        (l_count == 0))
      {
        if(r_right != right)
          ast_free_unattached(r_right);

        return NULL;
      }

      if(l_count == 1)
      {
        l_cap = l_caps[0];
        l_eph = l_ephs[0];
      } else {
        l_cap = TK_BOX;
        l_eph = TK_NONE;
      }
      break;
    }

    case TK_ARROW:
    {
      ast_t* l_upper = viewpoint_upper_in(left, vcase, opt);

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

ast_t* viewpoint_upper_in(ast_t* type, const viewpoint_case_t* vcase,
  pass_opt_t* opt)
{
  pony_assert(ast_id(type) == TK_ARROW);
  bool expanded = false;
  ast_t* bound = expand_bound_sides(type, true, vcase, &expanded, opt);

  if(!expanded && !bound_is_listed(type, true, vcase, &bound, opt))
  {
    bound = upper_from_sides(type, vcase, opt);
    bound = nested_view_bound(type, bound, true, vcase, opt);

    // The capability set that is written on the left side can have a tag that
    // its constraint or an iftype rules out.
    if(bound == NULL)
      bound = listed_join(type, true, vcase, opt);
  }

  pony_assert((bound == NULL) || (ast_id(bound) != TK_ARROW));
  return bound;
}

ast_t* viewpoint_upper(ast_t* type, pass_opt_t* opt)
{
  return viewpoint_upper_in(type, NULL, opt);
}

bool viewpoint_can_be_read(ast_t* type, pass_opt_t* opt)
{
  return can_be_read_in(type, NULL, opt);
}

ast_t* viewpoint_full_upper(ast_t* type, pass_opt_t* opt)
{
  return viewpoint_upper(type, opt);
}

bool viewpoint_isolated_to_ref(token_id* cap, token_id* eph)
{
  cap_aliasing(cap, eph);

  if((*cap != TK_ISO) && (*cap != TK_TRN))
    return false;

  *cap = TK_REF;
  *eph = TK_NONE;
  return true;
}

ast_t* viewpoint_receiver_upper(ast_t* arrow, pass_opt_t* opt)
{
  if(!viewpoint_varies(arrow, opt))
    return viewpoint_full_upper(arrow, opt);

  return viewpoint_arrow_join_target(arrow, true, viewpoint_isolated_to_ref,
    CAPENTRY_NEED, arrow, NULL, opt);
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
      bound = viewpoint_receiver_upper(type, opt);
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
static ast_t* lower_from_sides(ast_t* type, const viewpoint_case_t* vcase,
  pass_opt_t* opt)
{
  // T = N | A
  // s = {k}
  // lower(s p'->T k p) = union[k' in s](T (k'->k) eph(s, p', p))
  // eph(s, p', p) = { unalias(p) if p' = ^, exists k in s . k in {iso, trn}
  //                 { p          otherwise
  // When the arrow's downgrade is VIEWPOINT_DOWNGRADE_ALWAYS, ephemeral
  // iso^/trn^ on the left adapt as non-ephemeral val instead of unaliasing p.
  AST_GET_CHILDREN(type, left, right);
  bool eph_val = case_downgrade(type, vcase, opt) ==
    VIEWPOINT_DOWNGRADE_ALWAYS;
  ast_t* r_right = right;

  switch(ast_id(right))
  {
    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
      break;

    case TK_ARROW:
      r_right = viewpoint_lower_in(right, vcase, opt);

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
      l_eph = ast_bare_cap_eph(left);
      break;

    case TK_THISTYPE:
      l_cap = TK_CAP_READ;
      break;

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
      if(!cap_series_ends_in_view(left))
      {
        l_cap = type_cap(left);
        l_eph = type_eph(left);
        break;
      }
      /* fall through */

    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
    case TK_ARROW:
    {
      token_id l_caps[CAP_SPLIT_MAX];
      token_id l_ephs[CAP_SPLIT_MAX];
      int l_count = 0;

      if(!possible_caps_impl(left, TK_CAP_READ, NULL, true,
        POSSIBLE_CAPS_EXACT, vcase, l_caps, l_ephs, &l_count, opt) ||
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

ast_t* viewpoint_lower_in(ast_t* type, const viewpoint_case_t* vcase,
  pass_opt_t* opt)
{
  pony_assert(ast_id(type) == TK_ARROW);
  bool expanded = false;
  ast_t* bound = expand_bound_sides(type, false, vcase, &expanded, opt);

  if(!expanded && !bound_is_listed(type, false, vcase, &bound, opt))
  {
    bound = lower_from_sides(type, vcase, opt);
    bound = nested_view_bound(type, bound, false, vcase, opt);
  }

  pony_assert((bound == NULL) || (ast_id(bound) != TK_ARROW));
  return bound;
}

ast_t* viewpoint_lower(ast_t* type, pass_opt_t* opt)
{
  return viewpoint_lower_in(type, NULL, opt);
}

static bool start_caps_match(token_id a, token_id b)
{
  return (a == b) || (is_cap_set(a) && is_cap_set(b));
}

static void replace_type_impl(ast_t** astp, ast_t* target, ast_t* with,
  bool defer_arrow, bool match_this_polarity, bool* changed, pass_opt_t* opt);

typedef struct replace_env_t
{
  ast_t* target;
  ast_t* with;
  bool match_binding;
  bool* changed;
  pass_opt_t* opt;
} replace_env_t;

// Substitute into a view context's types with arrows deferred, as into the
// arrow's right side.
static void replace_ctx_type(ast_t** typep, void* env)
{
  replace_env_t* e = (replace_env_t*)env;
  replace_type_impl(typep, e->target, e->with, true, e->match_binding,
    e->changed, e->opt);
}

static ast_t* apply_typeparam_member(ast_t* ast, ast_t* with_member,
  ast_t* left_def, ast_t* left_root, pass_opt_t* opt)
{
  token_id eph = type_eph(ast);
  ast_t* a_with = with_member;
  bool has_series = !cap_series_empty(ast);
  bool owns_eph = cap_series_owns_eph(ast);
  bool defer_eph = has_series && (ast_id(with_member) == TK_TYPEPARAMREF);

  if(!defer_eph)
    a_with = apply_modifier(with_member, eph, opt);

  if(a_with == with_member)
    a_with = ast_dup(with_member);

  if((ast_id(a_with) == TK_TYPEPARAMREF) &&
    (typeparam_root((ast_t*)ast_data(a_with)) == left_root))
    ast_setdata(a_with, left_def);

  // The occurrence's recorded changes apply on top of the split. They stay
  // recorded: with A as an iso^, `A!` is an iso, and that isn't the same as A
  // when A is an iso. In `iftype A <: X iso^`, the constraint makes the second
  // one an X iso^.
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

  return a_with;
}

static void replace_type_impl(ast_t** astp, ast_t* target, ast_t* with,
  bool defer_arrow, bool match_binding, bool* changed, pass_opt_t* opt)
{
  ast_t* ast = *astp;
  ast_t* child = ast_child(ast);
  bool child_changed = false;

  if(ast_id(ast) == TK_ARROW)
  {
    ast_t* left = child;
    ast_t* right = ast_sibling(left);
    replace_type_impl(&left, target, with, false, match_binding,
      &child_changed, opt);

    // A left side that this replaced, by substitution or by rebuilding an
    // inner arrow, is the compiler's. A left side copied unchanged stays
    // unmarked, so the flatten pass still checks it. This replaces a type
    // parameter with the same parameter, or `this` with a receiver type or a
    // capability. None of these can make an alias that stands for a type
    // parameter stand for anything else, so an alias left side that this
    // changes in place needs no mark.
    if(left != child)
      ast_arrow_mark_provenance(*astp);

    replace_type_impl(&right, target, with, true, match_binding,
      &child_changed, opt);

    replace_env_t env = { target, with, match_binding, &child_changed, opt };
    viewpoint_ctx_each_type(ast, replace_ctx_type, &env);
  } else {
    bool child_defer = defer_arrow && viewpoint_defers_arrow_container(ast);

    while(child != NULL)
    {
      bool was_arrow = (ast_id(child) == TK_ARROW);
      bool was_tp = (ast_id(child) == TK_TYPEPARAMREF);
      replace_type_impl(&child, target, with, child_defer, match_binding,
        &child_changed, opt);

      if(was_arrow || (was_tp && (ast_id(child) == TK_UNIONTYPE)))
        child = typeexpr_hoist_same_kind_child(child);
      child = ast_sibling(child);
    }
  }

  if(child_changed && (changed != NULL))
    *changed = true;

  ast_t* node_type = ast_type(ast);

  if(node_type != NULL)
    replace_type_impl(&node_type, target, with, false, match_binding, changed,
      opt);

  if(ast_id(ast) == ast_id(target))
  {
    switch(ast_id(target))
    {
      case TK_THISTYPE:
        // Replace `this`.
        if(!match_binding ||
          (thistype_is_enclosing(ast) == thistype_is_enclosing(target)))
        {
          ast_replace(astp, ast_dup(with));

          if(changed != NULL)
            *changed = true;

          return;
        }
        break;

      case TK_DISPATCHTHIS:
      case TK_DISPATCHTHIS_KEPT:
        if(type_assume_same(ast, target, true))
        {
          ast_replace(astp, ast_dup(with));

          if(changed != NULL)
            *changed = true;

          return;
        }
        break;

      case TK_TYPEPARAMREF:
      {
        // Match by start capability and typeparam_root (lambda-copied
        // defs, #2820) so occurrences already split (e.g. T val) stay
        // unchanged.
        ast_t* target_def = (ast_t*)ast_data(target);
        ast_t* left_def = (ast_t*)ast_data(ast);

        if(start_caps_match(type_start_cap(ast), type_start_cap(target)) &&
          (type_starts_with_pending_capset(ast) ==
            type_starts_with_pending_capset(target)))
        {
          ast_t* left_root = typeparam_root(left_def);

          if(typeparam_root(target_def) == left_root)
          {
            if(ast_id(with) == TK_UNIONTYPE)
            {
              ast_t* u = ast_from(ast, TK_UNIONTYPE);

              for(ast_t* m = ast_child(with); m != NULL; m = ast_sibling(m))
              {
                ast_t* adj = apply_typeparam_member(ast, m, left_def,
                  left_root, opt);
                adj = ast_append(u, adj);
                typeexpr_hoist_same_kind_child(adj);
              }

              ast_replace(astp, u);
            } else {
              ast_t* a_with = apply_typeparam_member(ast, with, left_def,
                left_root, opt);
              ast_replace(astp, a_with);
            }

            if(changed != NULL)
              *changed = true;

            return;
          }
        }
        break;
      }

      default:
        pony_assert(0);
    }
  }

  if(ast_is_dispatch_this(ast))
  {
    if(child_changed && viewpoint_reduce_dispatch_this(astp, opt) &&
      (changed != NULL))
      *changed = true;
  } else if((ast_id(ast) == TK_ARROW) && !defer_arrow) {
    bool arrow_in_typeargs = viewpoint_in_typeargs(ast);

    if(viewpoint_can_reduce_arrow_in(ast, arrow_in_typeargs))
    {
      ast_t* r_type = viewpoint_reduce(ast, ast_child(ast), arrow_in_typeargs,
        opt);

      if(r_type != NULL)
      {
        ast_replace(astp, r_type);

        if(changed != NULL)
          *changed = true;
      }
    }
  }
}

static void replace_type(ast_t** astp, ast_t* target, ast_t* with,
  bool match_binding, pass_opt_t* opt)
{
  replace_type_impl(astp, target, with, false, match_binding, NULL, opt);
}

static ast_t* viewpoint_replace(ast_t* ast, ast_t* target, ast_t* with,
  bool duplicate, bool match_binding, pass_opt_t* opt)
{
  // Target is thistype, dispatch_this, or a typeparamref. With is a type (when
  // replacing `this` in a reified method signature) or a single capability
  // (when typechecking arrow types).
  pony_assert(
    (ast_id(target) == TK_THISTYPE) ||
    ast_is_dispatch_this(target) ||
    (ast_id(target) == TK_TYPEPARAMREF));

  ast_t* r_ast;

  if(duplicate)
    r_ast = ast_dup(ast);
  else
    r_ast = ast;

  replace_type(&r_ast, target, with, match_binding, opt);
  return r_ast;
}

ast_t* viewpoint_replacethis(ast_t* ast, ast_t* with, bool duplicate, pass_opt_t* opt)
{
  ast_t* thistype = ast_from(ast, TK_THISTYPE);
  ast_t* r_ast = viewpoint_replace(ast, thistype, with, duplicate, false, opt);
  ast_free_unattached(thistype);
  return r_ast;
}

ast_t* viewpoint_replacethis_binding(ast_t* ast, ast_t* with,
  bool is_enclosing, bool duplicate, pass_opt_t* opt)
{
  ast_t* thistype = ast_from(ast, TK_THISTYPE);

  if(is_enclosing)
    ast_setflag(thistype, AST_FLAG_ENCLOSING_THIS);

  ast_t* r_ast = viewpoint_replace(ast, thistype, with, duplicate, true, opt);
  ast_free_unattached(thistype);
  return r_ast;
}

static ast_t* replace_typeparam(ast_t* type, ast_t* typeparamref,
  pass_opt_t* opt, cap_member_t member)
{
  // The split states only what the type argument is. Each occurrence keeps
  // its own recorded changes and ^/! modifier, which replace_type applies on
  // top.
  ast_t* r_tp = ast_dup(typeparamref);
  type_set_instance(r_tp, member.cap, member.eph);
  ast_t* r_type = viewpoint_replace(type, typeparamref, r_tp, true, false, opt);
  ast_free_unattached(r_tp);
  return r_type;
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
static bool is_this_never_ref(ast_t* ref, pass_opt_t* opt)
{
  if((opt != NULL) && opt->check.in_isect_norm)
    return false;

  ast_t* def = (ast_t*)ast_data(ref);
  return (ast_id(ref) == TK_TYPEPARAMREF) && (def != NULL) &&
    ast_checkflag(def, AST_FLAG_THIS_NEVER_REF);
}

static bool type_contains_dispatch_this(ast_t* type);

static void type_contains_dispatch_ctx(ast_t** typep, void* env)
{
  bool* found = (bool*)env;

  if(!*found && type_contains_dispatch_this(*typep))
    *found = true;
}

static bool type_contains_dispatch_this(ast_t* type)
{
  if(type == NULL)
    return false;

  if(ast_is_dispatch_this(type))
    return true;

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
  {
    if(type_contains_dispatch_this(c))
      return true;
  }

  if((ast_id(type) == TK_ARROW) && (ast_arrow_view_ctx(type) != NULL))
  {
    bool found = false;
    viewpoint_ctx_each_type(type, type_contains_dispatch_ctx, &found);
    return found;
  }

  return false;
}

static bool type_mentions_ref(ast_t* type, ast_t* ref);

typedef struct mention_env_t
{
  ast_t* ref;
  bool found;
} mention_env_t;

static void type_mentions_ref_ctx(ast_t** typep, void* env)
{
  mention_env_t* e = (mention_env_t*)env;

  if(!e->found && type_mentions_ref(*typep, e->ref))
    e->found = true;
}

static bool type_mentions_ref(ast_t* type, ast_t* ref)
{
  if(type == NULL)
    return false;

  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    ast_t* d1 = (ast_t*)ast_data(type);
    ast_t* d2 = (ast_t*)ast_data(ref);
    return (d1 != NULL) && (d2 != NULL) &&
      (typeparam_root(d1) == typeparam_root(d2)) &&
      start_caps_match(type_start_cap(type), type_start_cap(ref));
  }

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
  {
    if(type_mentions_ref(c, ref))
      return true;
  }

  if((ast_id(type) == TK_ARROW) && (ast_arrow_view_ctx(type) != NULL))
  {
    mention_env_t env = { ref, false };
    viewpoint_ctx_each_type(type, type_mentions_ref_ctx, &env);
    return env.found;
  }

  return false;
}

#define DISPATCH_WITNESS_NODES_MAX 16
#define DISPATCH_BOUNDED_PROBE_MAX 4

typedef struct dispatch_collect_t
{
  ast_t* ref;
  ast_t* nodes[DISPATCH_WITNESS_NODES_MAX];
  int count;
  bool overflow;
} dispatch_collect_t;

static void collect_dispatch_nodes_for_ref(ast_t* type, dispatch_collect_t* c);

static void collect_dispatch_nodes_ctx(ast_t** typep, void* env)
{
  collect_dispatch_nodes_for_ref(*typep, (dispatch_collect_t*)env);
}

static void collect_dispatch_nodes_for_ref(ast_t* type, dispatch_collect_t* c)
{
  if((type == NULL) || c->overflow)
    return;

  if(ast_is_dispatch_this(type) && type_mentions_ref(ast_child(type), c->ref))
  {
    bool dup = false;

    for(int i = 0; i < c->count; i++)
    {
      if((ast_id(c->nodes[i]) == ast_id(type)) &&
        type_assume_same(c->nodes[i], type, true))
      {
        dup = true;
        break;
      }
    }

    if(!dup)
    {
      if(c->count >= DISPATCH_WITNESS_NODES_MAX)
      {
        c->overflow = true;
        return;
      }

      c->nodes[c->count] = type;
      c->count++;
    }
  }

  for(ast_t* child = ast_child(type); (child != NULL) && !c->overflow;
    child = ast_sibling(child))
    collect_dispatch_nodes_for_ref(child, c);

  if(!c->overflow && (ast_id(type) == TK_ARROW) &&
    (ast_arrow_view_ctx(type) != NULL))
    viewpoint_ctx_each_type(type, collect_dispatch_nodes_ctx, c);
}

static int bitmask_popcount(uint32_t m)
{
  int n = 0;

  while(m != 0)
  {
    n += (int)(m & 1u);
    m >>= 1;
  }

  return n;
}

// Enumerate all valid non-singleton capability bitmasks (size >= 2) ordered by
// increasing size, failing closed via `*overflow = true` on budget exhaustion.
static int collect_all_witness_subsets(const bool* legal,
  const bool* other_legal, int count,
  const uint8_t masks[][DISPATCH_WITNESS_NODES_MAX], const bool* is_direct,
  int d_count, uint8_t* out_subsets, int max_out, bool* overflow)
{
  bool arm_ok[CAP_MEMBERS_MAX];

  for(int j = 0; j < count; j++)
  {
    bool ok = other_legal[j];

    for(int k = 0; ok && (k < d_count); k++)
    {
      if(is_direct[k] && (masks[j][k] == 0))
        ok = false;
    }

    arm_ok[j] = ok;
  }

  int out_count = 0;
  uint32_t limit = 1u << count;

  for(int sz = 2; sz <= count; sz++)
  {
    for(uint32_t bits = 1; bits < limit; bits++)
    {
      if(bitmask_popcount(bits) != sz)
        continue;

      bool all_ok = true;
      bool has_legal = false;

      for(int j = 0; j < count; j++)
      {
        if((bits & (1u << j)) == 0)
          continue;

        if(!arm_ok[j])
        {
          all_ok = false;
          break;
        }

        if(legal[j])
          has_legal = true;
      }

      if(!all_ok || !has_legal)
        continue;

      if(out_count >= max_out)
      {
        *overflow = true;
        return 0;
      }

      out_subsets[out_count++] = (uint8_t)bits;
    }
  }

  return out_count;
}

static bool dispatch_recv_is_plain_ref(ast_t* recv, ast_t* ref)
{
  if((recv == NULL) || (ast_id(recv) != TK_TYPEPARAMREF))
    return false;

  ast_t* d1 = (ast_t*)ast_data(recv);
  ast_t* d2 = (ast_t*)ast_data(ref);
  return (d1 != NULL) && (d2 != NULL) &&
    (typeparam_root(d1) == typeparam_root(d2)) &&
    start_caps_match(type_start_cap(recv), type_start_cap(ref)) &&
    cap_series_empty(recv) && (type_eph(recv) == TK_NONE);
}

static capset_t ref_caps_given(ast_t* ref, ast_t* other, capset_t given);
static capset_t member_caps(ast_t* ref, cap_member_t member);
static bool same_root(ast_t* a, ast_t* b);

// Adds to `acc` each capability that `this` can have in a call on `cur_recv`.
// Returns false if they aren't all known.
static bool probe_node_with_bounded(ast_t* cur_recv, bool kept, ast_t* ref,
  cap_member_t member, ast_t* const* bounded, int b_idx, int b_count,
  uint8_t* acc, pass_opt_t* opt)
{
  if(b_idx == b_count)
  {
    uint8_t m = CAP_DISPATCH_MASK_NONE;

    if(dispatch_this_possible_caps_mask_top(cur_recv, kept,
      POSSIBLE_CAPS_EXACT, &m, opt) == CAP_DISPATCH_UNKNOWN)
      return false;

    *acc |= m;
    return true;
  }

  ast_t* bref = bounded[b_idx];
  capset_t mapped = ref_caps_given(bref, ref, member_caps(ref, member));
  cap_member_t lm[CAP_MEMBERS_MAX];
  int l_count = capset_members(mapped, lm);

  for(int j = 0; j < l_count; j++)
  {
    ast_t* l_tp = ast_dup(bref);
    type_set_instance(l_tp, lm[j].cap, lm[j].eph);
    ast_t* next_recv = viewpoint_replace(cur_recv, bref, l_tp, true, false,
      opt);
    ast_free_unattached(l_tp);
    bool ok = probe_node_with_bounded(next_recv, kept, ref, member, bounded,
      b_idx + 1, b_count, acc, opt);
    ast_free_unattached(next_recv);

    if(!ok)
      return false;
  }

  return true;
}

static void probe_dispatch_masks(ast_t* ref, astlist_t* later_refs,
  const cap_member_t* members, const bool* probe_legal, int count,
  const dispatch_collect_t* dc,
  uint8_t masks[][DISPATCH_WITNESS_NODES_MAX], bool* is_direct,
  bool* probe_overflow, pass_opt_t* opt)
{
  memset(masks, 0, sizeof(uint8_t) * CAP_MEMBERS_MAX *
    DISPATCH_WITNESS_NODES_MAX);
  *probe_overflow = false;

  if(dc->overflow)
    return;

  for(int k = 0; k < dc->count; k++)
    is_direct[k] = type_mentions_ref(ast_child(dc->nodes[k]), ref);

  for(int i = 0; i < count; i++)
  {
    if(!probe_legal[i])
      continue;

    ast_t* r_tp = NULL;

    for(int k = 0; k < dc->count; k++)
    {
      // Only nodes that name `ref` directly constrain which arms can join.
      if(!is_direct[k])
        continue;

      ast_t* d = dc->nodes[k];
      ast_t* recv = ast_child(d);
      bool kept = ast_dispatch_this_kept(d);

      ast_t* bounded[DISPATCH_BOUNDED_PROBE_MAX];
      int b_count = 0;

      for(astlist_t* nr = later_refs; nr != NULL; nr = astlist_next(nr))
      {
        ast_t* later = astlist_data(nr);

        if(same_root(ref, later) || !viewpoint_typeparam_bounds(ref, later) ||
          !type_mentions_ref(recv, later))
          continue;

        bool seen = false;

        for(int u = 0; u < b_count; u++)
        {
          if(same_root(bounded[u], later))
          {
            seen = true;
            break;
          }
        }

        if(seen)
          continue;

        if(b_count >= DISPATCH_BOUNDED_PROBE_MAX)
        {
          *probe_overflow = true;
          ast_free_unattached(r_tp);
          return;
        }

        bounded[b_count++] = later;
      }

      if((b_count == 0) && dispatch_recv_is_plain_ref(recv, ref))
      {
        masks[i][k] = cap_box_this_mask(members[i].cap, members[i].eph, kept);
        continue;
      }

      if(r_tp == NULL)
      {
        r_tp = ast_dup(ref);
        type_set_instance(r_tp, members[i].cap, members[i].eph);
      }

      ast_t* work_recv = viewpoint_replace(recv, ref, r_tp, true, false, opt);
      uint8_t acc = CAP_DISPATCH_MASK_NONE;
      bool ok = probe_node_with_bounded(work_recv, kept, ref, members[i],
        bounded, 0, b_count, &acc, opt);
      masks[i][k] = acc;
      ast_free_unattached(work_recv);

      if(!ok)
      {
        *probe_overflow = true;
        ast_free_unattached(r_tp);
        return;
      }
    }

    ast_free_unattached(r_tp);
  }
}

static ast_t* detach_reify_defs(ast_t* tuple)
{
  if((tuple == NULL) || (ast_id(tuple) != TK_TUPLETYPE))
    return NULL;

  ast_t* defs = (ast_t*)ast_data(tuple);

  if(defs != NULL)
    ast_setdata(tuple, NULL);

  return defs;
}

void viewpoint_reify_free(ast_t* r_a, ast_t* r_b)
{
  ast_t* defs_a = detach_reify_defs(r_a);
  ast_t* defs_b = detach_reify_defs(r_b);

  ast_free_unattached(r_a);
  ast_free_unattached(r_b);

  if(defs_a != NULL)
  {
    subtype_temp_typeparam_leave();
    ast_free_unattached(defs_a);
  }

  if(defs_b != NULL)
  {
    subtype_temp_typeparam_leave();
    ast_free_unattached(defs_b);
  }
}

static ast_t* make_witness_arm_ref(ast_t* arm_def, ast_t* ref,
  cap_member_t member)
{
  ast_t* arm_ref = ast_dup(ref);
  ast_setdata(arm_ref, arm_def);
  type_set_instance(arm_ref, member.cap, member.eph);
  return arm_ref;
}

static ast_t* make_witness_arm_def_base(ast_t** witness_defs, ast_t* ref,
  ast_t* con)
{
  ast_t* orig_def = (ast_t*)ast_data(ref);

  if(*witness_defs == NULL)
  {
    subtype_temp_typeparam_enter();
    *witness_defs = ast_from(ref, TK_TYPEPARAMS);
  }

  ast_t* arm_def = ast_from(orig_def, TK_TYPEPARAM);

  if(ast_checkflag(orig_def, AST_FLAG_THIS_NEVER_REF))
    ast_setflag(arm_def, AST_FLAG_THIS_NEVER_REF);

  ast_append(arm_def, ast_dup(ast_child(orig_def)));
  ast_append(arm_def, con);
  ast_append(arm_def, ast_from(orig_def, TK_NONE));
  ast_setdata(arm_def, arm_def);
  ast_append(*witness_defs, arm_def);
  return arm_def;
}

static ast_t* reifytypeparam_single_witness(ast_t** witness_defs, ast_t* ref,
  const cap_member_t* members, int count, uint8_t subset)
{
  ast_t* u = ast_from(ref, TK_UNIONTYPE);

  for(int j = 0; j < count; j++)
  {
    if((subset & (1u << j)) == 0)
      continue;

    ast_t* con = ast_dup(ref);
    type_set_instance(con, members[j].cap, members[j].eph);
    ast_t* arm_def = make_witness_arm_def_base(witness_defs, ref, con);
    ast_append(u, make_witness_arm_ref(arm_def, ref, members[j]));
  }

  return u;
}

static bool reifytypeparam_pair_single(ast_t* a, ast_t* b, ast_t* typeparamref,
  pass_opt_t* opt, ast_t** r_a, ast_t** r_b)
{
  pony_assert(ast_id(typeparamref) == TK_TYPEPARAMREF);

  if(type_starts_with_pending_capset(typeparamref))
    return NULL;

  // A case split enumerates what the type argument's capability can be,
  // which is the start.
  token_id cap = type_start_cap(typeparamref);

  if(!is_cap_set(cap))
    return false;

  cap_member_t members[CAP_MEMBERS_MAX];
  int count = cap_members(cap, TK_NONE, members);
  count = keep_allowed_caps(typeparamref, members, count, false);
  bool legal[CAP_MEMBERS_MAX];
  memset(legal, 0, sizeof(legal));
  bool any_legal = false;

  ast_t* tuple_a = ast_from(a, TK_TUPLETYPE);
  ast_t* tuple_b = (b != NULL) ? ast_from(b, TK_TUPLETYPE) : NULL;
  ast_t* witness_defs = NULL;

  for(int i = 0; i < count; i++)
  {
    if((cap == TK_CAP_READ) && (members[i].cap == TK_REF) &&
      is_this_never_ref(typeparamref, opt))
      continue;

    legal[i] = true;
    any_legal = true;
    ast_append(tuple_a, replace_typeparam(a, typeparamref, opt, members[i]));

    if(b != NULL)
      ast_append(tuple_b, replace_typeparam(b, typeparamref, opt, members[i]));
  }

  if(any_legal &&
    (type_contains_dispatch_this(a) || type_contains_dispatch_this(b)) &&
    typeparam_can_be_union(typeparamref, POSSIBLE_CAPS_EXACT))
  {
    dispatch_collect_t dc;
    dc.ref = typeparamref;
    dc.count = 0;
    dc.overflow = false;
    collect_dispatch_nodes_for_ref(a, &dc);

    if(b != NULL)
      collect_dispatch_nodes_for_ref(b, &dc);

    if(dc.overflow)
    {
      ast_free_unattached(tuple_a);
      ast_free_unattached(tuple_b);
      return false;
    }

    if(dc.count > 0)
    {
      uint8_t masks[CAP_MEMBERS_MAX][DISPATCH_WITNESS_NODES_MAX];
      bool is_direct[DISPATCH_WITNESS_NODES_MAX];
      bool probe_overflow = false;
      probe_dispatch_masks(typeparamref, NULL, members, legal, count, &dc,
        masks, is_direct, &probe_overflow, opt);
      uint8_t subsets[VIEWPOINT_POSSIBLE_CAPS_SPLIT_MAX];
      bool overflow = probe_overflow;
      int n_sub = 0;

      if(!overflow)
      {
        n_sub = collect_all_witness_subsets(legal, legal, count, masks,
          is_direct, dc.count, subsets, VIEWPOINT_POSSIBLE_CAPS_SPLIT_MAX,
          &overflow);
      }

      if(overflow ||
        ((int)ast_childcount(tuple_a) + n_sub >
          VIEWPOINT_POSSIBLE_CAPS_SPLIT_MAX))
      {
        ast_free_unattached(tuple_a);
        ast_free_unattached(tuple_b);
        return false;
      }

      for(int w = 0; w < n_sub; w++)
      {
        ast_t* u = reifytypeparam_single_witness(&witness_defs, typeparamref,
          members, count, subsets[w]);
        ast_append(tuple_a, viewpoint_replace(a, typeparamref, u, true, false,
          opt));

        if(b != NULL)
          ast_append(tuple_b, viewpoint_replace(b, typeparamref, u, true,
            false, opt));

        ast_free_unattached(u);
      }
    }
  }

  if(witness_defs != NULL)
    ast_setdata(tuple_a, witness_defs);

  *r_a = tuple_a;

  if(r_b != NULL)
    *r_b = tuple_b;

  return true;
}

ast_t* viewpoint_reifytypeparam(ast_t* type, ast_t* typeparamref,
  pass_opt_t* opt)
{
  ast_t* tuple = NULL;

  if(!reifytypeparam_pair_single(type, NULL, typeparamref, opt, &tuple, NULL))
    return NULL;

  return tuple;
}

// The capabilities that a type argument with the constraint `type` can have
// when the one for the type parameter with the root `root` has a capability in
// `given`. CAPSET_NONE if `type` doesn't bound the type argument by that type
// parameter. `seen` holds the definitions already visited.
static capset_t caps_given(ast_t* type, ast_t* root, capset_t given,
  astlist_t** seen);

static capset_t def_caps_given(ast_t* def, ast_t* root, capset_t given,
  astlist_t** seen)
{
  if(typeparam_root(def) == root)
    return given;

  if(astlist_find(*seen, def))
    return CAPSET_NONE;

  *seen = astlist_push(*seen, def);
  return caps_given(ast_childidx(def, 1), root, given, seen);
}

static capset_t caps_given(ast_t* type, ast_t* root, capset_t given,
  astlist_t** seen)
{
  switch(ast_id(type))
  {
    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        capset_t caps = caps_given(child, root, given, seen);

        // With AST_FLAG_MODIFIED_SUBJECT, only the first child says what the
        // type parameter is.
        if((caps != CAPSET_NONE) ||
          ast_checkflag(type, AST_FLAG_MODIFIED_SUBJECT))
          return caps;
      }

      return CAPSET_NONE;

    case TK_TYPEPARAMREF:
    {
      if(type_starts_with_pending_capset(type))
        return CAPSET_NONE;

      cap_member_t starts[CAP_MEMBERS_MAX];
      int count = capset_members(
        def_caps_given((ast_t*)ast_data(type), root, given, seen), starts);
      token_id start_eph = type_start_eph(type);
      capset_t caps = CAPSET_NONE;

      for(int i = 0; i < count; i++)
      {
        token_id r_caps[CAP_SPLIT_MAX];
        token_id r_ephs[CAP_SPLIT_MAX];
        int r_count = 0;

        // A `!` or `^` that isn't a recorded change is part of the start.
        if(start_eph == TK_ALIASED)
          starts[i].eph = cap_apply_eph(starts[i].cap, starts[i].eph,
            CAP_EPH_ALIAS);
        else if(start_eph == TK_EPHEMERAL)
          starts[i].eph = cap_apply_eph(starts[i].cap, starts[i].eph,
            CAP_EPH_CONSUME);

        if(!cap_series_replay_split(type, starts[i], r_caps, r_ephs, &r_count))
          return CAPSET_NONE;

        for(int j = 0; j < r_count; j++)
        {
          cap_aliasing(&r_caps[j], &r_ephs[j]);
          caps |= capset_of(r_caps[j], r_ephs[j]);
        }
      }

      return caps;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return CAPSET_NONE;

      capset_t caps = caps_given(unfolded, root, given, seen);
      ast_free_unattached(unfolded);
      return caps;
    }

    default:
      return CAPSET_NONE;
  }
}

// The capabilities that the type argument for `ref` can have when the one for
// `def` has one in `given`, or CAPSET_NONE if `def` doesn't bound it.
static capset_t def_ref_caps_given(ast_t* ref, ast_t* def, capset_t given)
{
  astlist_t* seen = NULL;
  capset_t caps = def_caps_given((ast_t*)ast_data(ref), typeparam_root(def),
    given, &seen);
  astlist_free(seen);
  return caps;
}

static capset_t ref_caps_given(ast_t* ref, ast_t* other, capset_t given)
{
  return def_ref_caps_given(ref, (ast_t*)ast_data(other), given);
}

bool viewpoint_typeparam_bounds(ast_t* bound, ast_t* ref)
{
  return ref_caps_given(ref, bound, CAPSET_ANY_STAR) != CAPSET_NONE;
}

// The capabilities of a type argument that `member` stands for. Without a `*`,
// an iso or a trn in the set that is written on `ref` stands for the ephemeral
// one too.
static capset_t member_caps(ast_t* ref, cap_member_t member)
{
  capset_t caps = capset_of(member.cap, member.eph);

  if(!is_cap_star(type_start_cap(ref)) && (member.eph == TK_NONE))
    caps |= capset_of(member.cap, TK_EPHEMERAL);

  capset_t allowed = caps & typeparam_capset((ast_t*)ast_data(ref));
  return (allowed != CAPSET_NONE) ? allowed : caps;
}

// Puts the capabilities that `ref` can start from in `members` and returns how
// many there are, or 0 if they aren't known. A single capability on `ref` is
// only known if it's the only one that the type argument can have. A bound or
// an earlier split can give `ref` another one.
static int ref_starts(ast_t* ref, cap_member_t* members)
{
  if(type_starts_with_pending_capset(ref))
    return 0;

  token_id cap = type_start_cap(ref);

  if(is_cap_set(cap))
    return keep_allowed_caps(ref, members, cap_members(cap, TK_NONE, members),
      false);

  cap_member_t allowed[CAP_MEMBERS_MAX];

  if((capset_members(typeparam_capset((ast_t*)ast_data(ref)), allowed) != 1) ||
    (allowed[0].cap != cap))
    return 0;

  members[0] = allowed[0];
  return 1;
}

typedef struct pair_split_t
{
  // The type parameters that are split. Bounds are ordered before bounded
  // parameters so witness unions propagate cleanly to linked dependents.
  astlist_t* refs;

  // The type parameters that the subtype and the supertype end in, or NULL.
  ast_t* sub_end;
  ast_t* super_end;

  // Enforce capability agreement when two refs share a typeparam_root with
  // different start capabilities.
  bool match_same_root;

  // Whether `a` or `b` contains any TK_DISPATCHTHIS* node.
  bool has_dispatch;

  // Maximum number of split steps to take, or 0 for unlimited.
  size_t split_limit;
  size_t split_count;
  bool split_exceeded;

  // Lazily allocated TK_TYPEPARAMS owning synthetic witness arm definitions,
  // created under `subtype_temp_typeparam_enter()` and attached to `r_a`.
  ast_t* witness_defs;

  pass_opt_t* opt;
  ast_t* r_a;
  ast_t* r_b;
} pair_split_t;

// What split_pair has chosen for a type parameter.
typedef struct split_choice_t
{
  ast_t* ref;
  capset_t caps;
  int arm_count;
  ast_t* arm_defs[CAP_MEMBERS_MAX];
  cap_member_t arm_members[CAP_MEMBERS_MAX];
  struct split_choice_t* prev;
} split_choice_t;

// Adds to `defs` the definition of each type parameter that `type` refers to,
// and of each one that bounds it.
static void add_bounds(ast_t* type, astlist_t** defs)
{
  switch(ast_id(type))
  {
    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        add_bounds(child, defs);

        if(ast_checkflag(type, AST_FLAG_MODIFIED_SUBJECT))
          return;
      }
      return;

    case TK_TYPEPARAMREF:
    {
      if(type_starts_with_pending_capset(type))
        return;

      ast_t* def = (ast_t*)ast_data(type);

      if(astlist_find(*defs, def))
        return;

      *defs = astlist_push(*defs, def);
      add_bounds(ast_childidx(def, 1), defs);
      return;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded != NULL)
        add_bounds(unfolded, defs);

      ast_free_unattached(unfolded);
      return;
    }

    default:
      return;
  }
}

static bool same_root(ast_t* a, ast_t* b)
{
  return (a != NULL) && (b != NULL) &&
    (typeparam_root((ast_t*)ast_data(a)) ==
    typeparam_root((ast_t*)ast_data(b)));
}

// Checks whether `a` and `b` are linked (when `!check_fit`), or whether the
// type argument for `a` can have a capability in `a_caps` when the one for `b`
// has one in `b_caps` (when `check_fit`).
//
// With `Y: X`, X's type argument can be a union, and Y's a part of it. Each
// type in Y's has the same capability as the type in X's that it's a part of,
// but X's can have other types too. So the two depend on each other only where
// a Y has to be an X. If X's type argument is always one concrete type, it sets
// the capability of each type parameter that X bounds.
static bool check_refs_link(pair_split_t* s, ast_t* a, capset_t a_caps,
  ast_t* b, capset_t b_caps, bool check_fit)
{
  if(type_starts_with_pending_capset(a) || type_starts_with_pending_capset(b))
    return check_fit;

  if(s->match_same_root && same_root(a, b))
    return !check_fit || ((a_caps & b_caps) != CAPSET_NONE);

  bool linked = false;
  bool ok = true;
  astlist_t* defs = NULL;
  add_bounds(a, &defs);

  for(astlist_t* p = defs; (check_fit || !linked) && (p != NULL);
    p = astlist_next(p))
  {
    ast_t* def = astlist_data(p);

    if(!is_constructable(def) ||
      (def_ref_caps_given(b, def, CAPSET_ANY_STAR) == CAPSET_NONE))
      continue;

    linked = true;

    if(!check_fit)
      break;

    cap_member_t members[CAP_MEMBERS_MAX];
    int count = capset_members(CAPSET_ANY_STAR, members);
    bool found = false;

    for(int i = 0; !found && (i < count); i++)
    {
      capset_t given = capset_of(members[i].cap, members[i].eph);
      found = ((def_ref_caps_given(a, def, given) & a_caps) != CAPSET_NONE) &&
        ((def_ref_caps_given(b, def, given) & b_caps) != CAPSET_NONE);
    }

    ok = ok && found;
  }

  astlist_free(defs);

  if(linked)
    return !check_fit || ok;

  if(same_root(a, s->super_end) && same_root(b, s->sub_end))
  {
    ast_t* ref = a;
    a = b;
    b = ref;
    capset_t caps = a_caps;
    a_caps = b_caps;
    b_caps = caps;
  } else if(!same_root(a, s->sub_end) || !same_root(b, s->super_end)) {
    if(!s->has_dispatch || same_root(a, b))
      return check_fit;

    if(viewpoint_typeparam_bounds(a, b) && !viewpoint_typeparam_bounds(b, a))
    {
      ast_t* ref = a;
      a = b;
      b = ref;
      capset_t caps = a_caps;
      a_caps = b_caps;
      b_caps = caps;
    } else if(!viewpoint_typeparam_bounds(b, a)) {
      return check_fit;
    }
  }

  linked = ref_caps_given(a, b, CAPSET_ANY_STAR) != CAPSET_NONE;

  if(!check_fit)
    return linked;

  return !linked || ((ref_caps_given(a, b, b_caps) & a_caps) != CAPSET_NONE);
}

static bool caps_fit(pair_split_t* s, ast_t* a, capset_t a_caps, ast_t* b,
  capset_t b_caps)
{
  return check_refs_link(s, a, a_caps, b, b_caps, true);
}

static bool ref_list_contains_same(astlist_t* list, ast_t* ref)
{
  for(astlist_t* p = list; p != NULL; p = astlist_next(p))
  {
    ast_t* existing = astlist_data(p);

    if(same_root(existing, ref) &&
      (type_start_cap(existing) == type_start_cap(ref)) &&
      (type_starts_with_pending_capset(existing) ==
        type_starts_with_pending_capset(ref)))
      return true;
  }

  return false;
}

static void ref_list_add_narrowest(astlist_t** list, ast_t* ref)
{
  capset_t new_set = typeparam_capset((ast_t*)ast_data(ref));

  for(astlist_t* p = *list; p != NULL; p = astlist_next(p))
  {
    ast_t* existing = astlist_data(p);

    if(!same_root(existing, ref) ||
      (type_start_cap(existing) != type_start_cap(ref)) ||
      (type_starts_with_pending_capset(existing) !=
        type_starts_with_pending_capset(ref)))
      continue;

    capset_t old_set = typeparam_capset((ast_t*)ast_data(existing));

    if((new_set != old_set) && ((new_set & old_set) == new_set))
    {
      astlist_t* rebuilt = NULL;

      for(astlist_t* q = *list; q != NULL; q = astlist_next(q))
      {
        ast_t* item = astlist_data(q);
        rebuilt = astlist_push(rebuilt, (item == existing) ? ref : item);
      }

      astlist_free(*list);
      *list = rebuilt;
    }

    return;
  }

  *list = astlist_push(*list, ref);
}

static bool refs_linked(pair_split_t* s, ast_t* a, ast_t* b)
{
  return check_refs_link(s, a, CAPSET_NONE, b, CAPSET_NONE, false);
}

static void find_refs(ast_t* type, astlist_t** refs);

static void find_refs_in_ctx(ast_t** typep, void* env)
{
  find_refs(*typep, (astlist_t**)env);
}

// Adds to `*refs` a reference to each type parameter in `type` whose
// capabilities are known.
static void find_refs(ast_t* type, astlist_t** refs)
{
  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    cap_member_t members[CAP_MEMBERS_MAX];

    if((ref_starts(type, members) == 0) || ref_list_contains_same(*refs, type))
      return;

    *refs = astlist_push(*refs, type);
    return;
  }

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
    find_refs(child, refs);

  if(ast_id(type) == TK_ARROW)
    viewpoint_ctx_each_type(type, find_refs_in_ctx, refs);
}

// Adds to s->refs each type parameter in `refs` that is linked to one that is
// already in s->refs.
static void add_linked(pair_split_t* s, astlist_t* refs)
{
  bool again = true;

  while(again)
  {
    again = false;

    for(astlist_t* p = refs; p != NULL; p = astlist_next(p))
    {
      ast_t* ref = astlist_data(p);
      bool known = false;

      if(s->match_same_root)
      {
        known = ref_list_contains_same(s->refs, ref);
      } else {
        for(astlist_t* q = s->refs; !known && (q != NULL); q = astlist_next(q))
        {
          ast_t* existing = astlist_data(q);
          known = same_root(ref, existing) &&
            (type_starts_with_pending_capset(ref) ==
              type_starts_with_pending_capset(existing));
        }
      }

      if(known)
        continue;

      bool linked = false;

      for(astlist_t* q = s->refs; !linked && (q != NULL); q = astlist_next(q))
        linked = refs_linked(s, ref, astlist_data(q));

      if(linked)
      {
        s->refs = astlist_append(s->refs, ref);
        again = true;
      }
    }
  }
}

static void find_cap_refs(ast_t* type, astlist_t** refs);

static void find_cap_refs_in_ctx(ast_t** typep, void* env)
{
  find_cap_refs(*typep, (astlist_t**)env);
}

// Adds to `*refs` each type parameter in capability-affecting positions of
// `type`.
static void find_cap_refs(ast_t* type, astlist_t** refs)
{
  if(type == NULL)
    return;

  switch(ast_id(type))
  {
    case TK_TYPEPARAMREF:
    {
      cap_member_t members[CAP_MEMBERS_MAX];

      if((ref_starts(type, members) == 0) ||
        ref_list_contains_same(*refs, type))
        return;

      *refs = astlist_push(*refs, type);
      return;
    }

    case TK_NOMINAL:
      return;

    case TK_ARROW:
      find_cap_refs(ast_child(type), refs);
      find_cap_refs(ast_childidx(type, 1), refs);
      viewpoint_ctx_each_type(type, find_cap_refs_in_ctx, refs);
      return;

    case TK_TYPEALIASREF:
    case TK_TYPEARGS:
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
        find_cap_refs(child, refs);
      return;

    default:
      return;
  }
}

// Order `*refs` so any parameter `X` that bounds `Y` (`Y: X`, not mutual)
// appears before `Y`, allowing witness unions on `X` to constrain `Y`'s arms.
static void sort_refs_bounds_first(astlist_t** refs)
{
  ast_t* arr[32];
  size_t n = 0;

  for(astlist_t* p = *refs; p != NULL; p = astlist_next(p))
  {
    if(n >= (sizeof(arr) / sizeof(arr[0])))
      return;

    arr[n++] = astlist_data(p);
  }

  if(n < 2)
    return;

  astlist_t* sorted = NULL;
  bool placed[32];
  memset(placed, 0, sizeof(placed));

  for(size_t step = 0; step < n; step++)
  {
    size_t pick = n;

    for(size_t i = 0; i < n; i++)
    {
      if(placed[i])
        continue;

      bool blocked = false;

      for(size_t j = 0; j < n; j++)
      {
        if((i == j) || placed[j])
          continue;

        if(!same_root(arr[j], arr[i]) &&
          viewpoint_typeparam_bounds(arr[j], arr[i]) &&
          !viewpoint_typeparam_bounds(arr[i], arr[j]))
        {
          blocked = true;
          break;
        }
      }

      if(!blocked)
      {
        pick = i;
        break;
      }
    }

    if(pick == n)
    {
      for(size_t i = 0; i < n; i++)
      {
        if(!placed[i])
        {
          pick = i;
          break;
        }
      }
    }

    placed[pick] = true;
    sorted = astlist_append(sorted, arr[pick]);
  }

  astlist_free(*refs);
  *refs = sorted;
}

static bool prev_has_bounding_witness(ast_t* ref, split_choice_t* prev)
{
  for(split_choice_t* p = prev; p != NULL; p = p->prev)
  {
    if((p->arm_count > 0) && !same_root(p->ref, ref) &&
      viewpoint_typeparam_bounds(p->ref, ref))
      return true;
  }

  return false;
}

static ast_t* make_witness_arm_def(pair_split_t* s, ast_t* ref,
  cap_member_t member, split_choice_t* prev)
{
  ast_t* con = ast_dup(ref);
  type_set_instance(con, member.cap, member.eph);
  capset_t m_caps = member_caps(ref, member);

  for(split_choice_t* p = prev; p != NULL; p = p->prev)
  {
    if((p->arm_count == 0) || same_root(p->ref, ref) ||
      !viewpoint_typeparam_bounds(p->ref, ref))
      continue;

    ast_t* bound_match = NULL;

    for(int k = 0; k < p->arm_count; k++)
    {
      capset_t arm_caps = member_caps(p->ref, p->arm_members[k]);

      if(!caps_fit(s, ref, m_caps, p->ref, arm_caps))
        continue;

      ast_t* arm_ref = make_witness_arm_ref(p->arm_defs[k], p->ref, member);

      if(bound_match == NULL)
      {
        bound_match = arm_ref;
      } else {
        if(ast_id(bound_match) != TK_UNIONTYPE)
        {
          ast_t* u = ast_from(ref, TK_UNIONTYPE);
          ast_append(u, bound_match);
          bound_match = u;
        }

        ast_append(bound_match, arm_ref);
      }
    }

    if(bound_match != NULL)
    {
      if(ast_id(con) != TK_ISECTTYPE)
      {
        ast_t* isect = ast_from(ref, TK_ISECTTYPE);
        ast_append(isect, con);
        con = isect;
      }

      ast_append(con, bound_match);
    }
  }

  return make_witness_arm_def_base(&s->witness_defs, ref, con);
}

static bool witness_other_fits_prev(pair_split_t* s, ast_t* ref,
  cap_member_t member, split_choice_t* prev)
{
  capset_t c = member_caps(ref, member);

  for(split_choice_t* p = prev; p != NULL; p = p->prev)
  {
    if(!same_root(ref, p->ref) && viewpoint_typeparam_bounds(ref, p->ref) &&
      !viewpoint_typeparam_bounds(p->ref, ref))
      continue;

    if(!caps_fit(s, ref, c, p->ref, p->caps))
      return false;
  }

  return true;
}

// Appends (a, b) to the result for each combination of capabilities that the
// type parameters in `refs` can have together with the ones in `prev`.
static void split_pair(pair_split_t* s, astlist_t* refs, split_choice_t* prev,
  ast_t* a, ast_t* b)
{
  if(s->split_exceeded)
    return;

  if(refs == NULL)
  {
    ast_append(s->r_a, ast_dup(a));

    if(b != NULL)
      ast_append(s->r_b, ast_dup(b));

    return;
  }

  ast_t* ref = astlist_data(refs);
  cap_member_t members[CAP_MEMBERS_MAX];
  int count = ref_starts(ref, members);
  bool legal[CAP_MEMBERS_MAX];
  memset(legal, 0, sizeof(legal));
  bool any_legal = false;
  bool bound_by_witness = prev_has_bounding_witness(ref, prev);

  for(int i = 0; !s->split_exceeded && (i < count); i++)
  {
    if((type_start_cap(ref) == TK_CAP_READ) && (members[i].cap == TK_REF) &&
      is_this_never_ref(ref, s->opt))
      continue;

    split_choice_t choice;
    memset(&choice, 0, sizeof(choice));
    choice.ref = ref;
    choice.caps = member_caps(ref, members[i]);
    choice.prev = prev;
    bool fits = true;

    for(split_choice_t* p = prev; fits && (p != NULL); p = p->prev)
      fits = caps_fit(s, ref, choice.caps, p->ref, p->caps);

    if(!fits)
      continue;

    legal[i] = true;
    any_legal = true;

    if((s->split_limit > 0) && (s->split_count >= s->split_limit))
    {
      s->split_exceeded = true;
      return;
    }

    s->split_count++;
    ast_t* r_a;
    ast_t* r_b;

    if(bound_by_witness)
    {
      ast_t* arm_def = make_witness_arm_def(s, ref, members[i], prev);
      ast_t* arm_ref = make_witness_arm_ref(arm_def, ref, members[i]);
      choice.arm_count = 1;
      choice.arm_defs[0] = arm_def;
      choice.arm_members[0] = members[i];
      r_a = viewpoint_replace(a, ref, arm_ref, true, false, s->opt);
      r_b = (b != NULL) ?
        viewpoint_replace(b, ref, arm_ref, true, false, s->opt) : NULL;
      ast_free_unattached(arm_ref);
    } else {
      r_a = replace_typeparam(a, ref, s->opt, members[i]);
      r_b = (b != NULL) ? replace_typeparam(b, ref, s->opt, members[i]) : NULL;
    }

    split_pair(s, astlist_next(refs), &choice, r_a, r_b);
    ast_free_unattached(r_a);
    ast_free_unattached(r_b);
  }

  if(s->has_dispatch && any_legal && !s->split_exceeded &&
    typeparam_can_be_union(ref, POSSIBLE_CAPS_EXACT))
  {
    dispatch_collect_t dc;
    dc.ref = ref;
    dc.count = 0;
    dc.overflow = false;
    collect_dispatch_nodes_for_ref(a, &dc);

    if(b != NULL)
      collect_dispatch_nodes_for_ref(b, &dc);

    for(astlist_t* nr = astlist_next(refs); !dc.overflow && (nr != NULL);
      nr = astlist_next(nr))
    {
      ast_t* later = astlist_data(nr);

      if(!same_root(ref, later) && viewpoint_typeparam_bounds(ref, later))
      {
        dc.ref = later;
        collect_dispatch_nodes_for_ref(a, &dc);

        if(b != NULL)
          collect_dispatch_nodes_for_ref(b, &dc);
      }
    }

    dc.ref = ref;

    if(dc.overflow)
    {
      s->split_exceeded = true;
      return;
    }

    if(dc.count > 0)
    {
      bool other_legal[CAP_MEMBERS_MAX];
      bool probe_any[CAP_MEMBERS_MAX];

      for(int i = 0; i < count; i++)
      {
        if((type_start_cap(ref) == TK_CAP_READ) &&
          (members[i].cap == TK_REF) && is_this_never_ref(ref, s->opt))
          other_legal[i] = false;
        else
          other_legal[i] = legal[i] ||
            witness_other_fits_prev(s, ref, members[i], prev);

        probe_any[i] = legal[i] || other_legal[i];
      }

      uint8_t masks[CAP_MEMBERS_MAX][DISPATCH_WITNESS_NODES_MAX];
      bool is_direct[DISPATCH_WITNESS_NODES_MAX];
      bool probe_overflow = false;
      probe_dispatch_masks(ref, astlist_next(refs), members, probe_any, count,
        &dc, masks, is_direct, &probe_overflow, s->opt);
      uint8_t subsets[VIEWPOINT_POSSIBLE_CAPS_SPLIT_MAX];
      bool overflow = probe_overflow;
      int n_sub = 0;

      if(!overflow)
      {
        n_sub = collect_all_witness_subsets(legal, other_legal, count, masks,
          is_direct, dc.count, subsets, VIEWPOINT_POSSIBLE_CAPS_SPLIT_MAX,
          &overflow);
      }

      if(overflow)
      {
        s->split_exceeded = true;
        return;
      }

      for(int w = 0; !s->split_exceeded && (w < n_sub); w++)
      {
        if((s->split_limit > 0) && (s->split_count >= s->split_limit))
        {
          s->split_exceeded = true;
          return;
        }

        s->split_count++;
        split_choice_t choice;
        memset(&choice, 0, sizeof(choice));
        choice.ref = ref;
        choice.prev = prev;
        ast_t* u = ast_from(ref, TK_UNIONTYPE);

        for(int j = 0; j < count; j++)
        {
          if((subsets[w] & (1u << j)) == 0)
            continue;

          ast_t* arm_def = make_witness_arm_def(s, ref, members[j], prev);
          choice.caps |= member_caps(ref, members[j]);
          choice.arm_defs[choice.arm_count] = arm_def;
          choice.arm_members[choice.arm_count] = members[j];
          choice.arm_count++;
          ast_append(u, make_witness_arm_ref(arm_def, ref, members[j]));
        }

        ast_t* r_a = viewpoint_replace(a, ref, u, true, false, s->opt);
        ast_t* r_b = (b != NULL) ?
          viewpoint_replace(b, ref, u, true, false, s->opt) : NULL;
        ast_free_unattached(u);
        split_pair(s, astlist_next(refs), &choice, r_a, r_b);
        ast_free_unattached(r_a);
        ast_free_unattached(r_b);
      }
    }
  }
}

static void attach_reify_defs(pair_split_t* s)
{
  if((s->witness_defs != NULL) && (s->r_a != NULL))
  {
    ast_setdata(s->r_a, s->witness_defs);
    s->witness_defs = NULL;
  }
}

// The type parameter that `type` ends in, or NULL.
static ast_t* end_typeparam(ast_t* type)
{
  while(ast_id(type) == TK_ARROW)
    type = ast_childidx(type, 1);

  return (ast_id(type) == TK_TYPEPARAMREF) ? type : NULL;
}

bool viewpoint_reifytypeparam_pair(ast_t* a, ast_t* b, ast_t* typeparamref,
  ast_t* sub, ast_t** r_a, ast_t** r_b, pass_opt_t* opt)
{
  pony_assert(ast_id(typeparamref) == TK_TYPEPARAMREF);
  pony_assert((b == NULL) == (r_b == NULL));
  pony_assert((sub == NULL) || (b != NULL));
  cap_member_t members[CAP_MEMBERS_MAX];

  if(ref_starts(typeparamref, members) == 0)
    return false;

  pair_split_t s = {
    NULL, NULL, NULL, false, false, 0, 0, false, NULL, opt, NULL, NULL
  };
  s.refs = astlist_push(NULL, typeparamref);

  if(sub != NULL)
  {
    s.sub_end = end_typeparam(sub);
    s.super_end = end_typeparam((sub == a) ? b : a);
  }

  s.has_dispatch = type_contains_dispatch_this(a) ||
    type_contains_dispatch_this(b);

  if(s.has_dispatch)
    s.split_limit = VIEWPOINT_POSSIBLE_CAPS_SPLIT_MAX;

  // An X isn't a subtype of Y with `Y: X`, even if both always have the same
  // type argument. Without the links, an A->X isn't a subtype of Y either. A
  // union of the two would keep both if each was a subtype of the other.
  if(s.has_dispatch || (s.sub_end == NULL) || (s.super_end == NULL) ||
    viewpoint_typeparam_bounds(s.super_end, s.sub_end))
  {
    astlist_t* found = NULL;
    find_refs(a, &found);

    if(b != NULL)
      find_refs(b, &found);

    add_linked(&s, found);
    astlist_free(found);
  }

  bool can_split = false;

  for(astlist_t* p = s.refs; !can_split && (p != NULL); p = astlist_next(p))
    can_split = is_cap_set(type_start_cap(astlist_data(p)));

  if(can_split)
  {
    if(s.has_dispatch)
      sort_refs_bounds_first(&s.refs);

    s.r_a = ast_from(a, TK_TUPLETYPE);
    s.r_b = (b != NULL) ? ast_from(b, TK_TUPLETYPE) : NULL;
    split_pair(&s, s.refs, NULL, a, b);
    attach_reify_defs(&s);

    if(s.split_exceeded)
    {
      viewpoint_reify_free(s.r_a, s.r_b);
      s.r_a = NULL;
      s.r_b = NULL;
      can_split = false;
    } else if(ast_child(s.r_a) == NULL) {
      // No type argument meets all the constraints.
      viewpoint_reify_free(s.r_a, s.r_b);
      s.r_a = NULL;
      s.r_b = NULL;
      can_split = reifytypeparam_pair_single(a, b, typeparamref, opt, &s.r_a,
        (b != NULL) ? &s.r_b : NULL);
    }
  }

  astlist_free(s.refs);

  if(!can_split)
    return false;

  *r_a = s.r_a;

  if(b != NULL)
    *r_b = s.r_b;

  return true;
}

bool viewpoint_this_can_be_ref(pass_opt_t* opt)
{
  // Without a typechecker frame, `this` might be ref.
  if((opt == NULL) || (opt->check.frame == NULL) ||
    opt->check.in_isect_norm || opt->check.comparing_methods)
    return true;

  // A primitive is never ref, so in its own box methods `this` is val or box.
  // A trait-inherited method is checked for any implementing type, which may
  // be ref.
  ast_t* entity = (opt->check.frame != NULL) ? opt->check.frame->type : NULL;
  return (entity == NULL) || (ast_id(entity) != TK_PRIMITIVE) ||
    method_written_in_trait(entity, opt->check.frame->method);
}

bool viewpoint_entity_has_this_never_ref(ast_t* entity)
{
  if(entity == NULL)
    return false;

  ast_t* typeparams = ast_childidx(entity, 1);

  if((typeparams == NULL) || (ast_id(typeparams) != TK_TYPEPARAMS))
    return false;

  for(ast_t* tp = ast_child(typeparams); tp != NULL; tp = ast_sibling(tp))
  {
    if(ast_checkflag(tp, AST_FLAG_THIS_NEVER_REF))
      return true;
  }

  return false;
}

bool viewpoint_entity_has_restricted_this(pass_opt_t* opt)
{
  if((opt == NULL) || (opt->check.frame == NULL) || opt->check.in_isect_norm)
    return false;

  ast_t* entity = opt->check.frame->type;

  if(entity == NULL)
    return false;

  if(ast_id(entity) == TK_PRIMITIVE)
    return !method_written_in_trait(entity, opt->check.frame->method);

  return viewpoint_entity_has_this_never_ref(entity);
}

bool viewpoint_may_simplify_in_scope(pass_opt_t* opt)
{
  if((opt == NULL) || (opt->check.frame == NULL))
    return false;

  if(viewpoint_entity_has_restricted_this(opt) ||
    (opt->check.frame->iftype_body != NULL))
    return true;

  ast_t* method = opt->check.frame->method;
  return (method != NULL) && (ast_id(ast_childidx(method, 5)) != TK_NONE);
}

void mark_enclosing_this(ast_t* type)
{
  if(ast_id(type) == TK_THISTYPE)
    ast_setflag(type, AST_FLAG_ENCLOSING_THIS);

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
    mark_enclosing_this(child);
}

void clear_enclosing_this(ast_t* type)
{
  if(ast_id(type) == TK_THISTYPE)
    ast_clearflag(type, AST_FLAG_ENCLOSING_THIS);

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
    clear_enclosing_this(child);
}

static ast_t* viewpoint_reifythis_impl(ast_t* type, bool match_binding,
  bool is_enclosing, pass_opt_t* opt)
{
  ast_t* tuple = ast_from(type, TK_TUPLETYPE);
  bool can_be_ref = match_binding ?
    viewpoint_this_binding_can_be_ref(is_enclosing, opt) :
    viewpoint_this_can_be_ref(opt);

  if(can_be_ref)
  {
    ast_t* this_ref = ast_from(type, TK_REF);
    ast_t* r = match_binding ?
      viewpoint_replacethis_binding(type, this_ref, is_enclosing, true, opt) :
      viewpoint_replacethis(type, this_ref, true, opt);
    ast_append(tuple, r);
    ast_free_unattached(this_ref);
  }

  ast_t* this_val = ast_from(type, TK_VAL);
  ast_t* v = match_binding ?
    viewpoint_replacethis_binding(type, this_val, is_enclosing, true, opt) :
    viewpoint_replacethis(type, this_val, true, opt);
  ast_append(tuple, v);
  ast_free_unattached(this_val);

  ast_t* this_box = ast_from(type, TK_BOX);
  ast_t* b = match_binding ?
    viewpoint_replacethis_binding(type, this_box, is_enclosing, true, opt) :
    viewpoint_replacethis(type, this_box, true, opt);
  ast_append(tuple, b);
  ast_free_unattached(this_box);

  return tuple;
}

ast_t* viewpoint_reifythis(ast_t* type, pass_opt_t* opt)
{
  return viewpoint_reifythis_impl(type, false, false, opt);
}

ast_t* viewpoint_reifydispatch(ast_t* type, ast_t* dispatch_this,
  pass_opt_t* opt)
{
  pony_assert(ast_is_dispatch_this(dispatch_this));
  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;

  if(!viewpoint_possible_caps(dispatch_this, caps, ephs, &count, opt) ||
    (count == 0))
    return NULL;

  ast_t* tuple = ast_from(type, TK_TUPLETYPE);

  for(int i = 0; i < count; i++)
  {
    ast_t* cap_node = ast_from_bare_cap(dispatch_this, caps[i], ephs[i]);
    ast_append(tuple, viewpoint_replace(type, dispatch_this, cap_node, true,
      false, opt));
    ast_free_unattached(cap_node);
  }

  return tuple;
}

static uint8_t type_contains_thistype_seen(ast_t* type, uint8_t stop_mask,
  alias_memo_t** seen);

typedef struct corr_env_t
{
  ast_t* skip_origin;
  uint8_t this_mask;
  astlist_t* recv_refs;
  pair_split_t* split_ctx;
  bool correlated;
} corr_env_t;

static void check_correlated_outside(ast_t* node, corr_env_t* env);

static void check_correlated_ctx(ast_t** typep, void* env)
{
  check_correlated_outside(*typep, (corr_env_t*)env);
}

static void check_correlated_outside(ast_t* node, corr_env_t* env)
{
  if((node == NULL) || env->correlated)
    return;

  if((ast_id(node) == ast_id(env->skip_origin)) &&
    type_assume_same(node, env->skip_origin, true))
    return;

  if(ast_id(node) == TK_THISTYPE)
  {
    uint8_t bit = thistype_is_enclosing(node) ?
      THIS_MASK_ENCLOSING : THIS_MASK_OWN;

    if((env->this_mask & bit) != 0)
      env->correlated = true;

    return;
  }

  if(ast_id(node) == TK_TYPEPARAMREF)
  {
    for(astlist_t* p = env->recv_refs; p != NULL; p = astlist_next(p))
    {
      ast_t* r = astlist_data(p);

      if(same_root(node, r) || refs_linked(env->split_ctx, node, r) ||
        viewpoint_typeparam_bounds(node, r) ||
        viewpoint_typeparam_bounds(r, node))
      {
        env->correlated = true;
        return;
      }
    }

    return;
  }

  for(ast_t* c = ast_child(node); (c != NULL) && !env->correlated;
    c = ast_sibling(c))
    check_correlated_outside(c, env);

  if(!env->correlated && (ast_id(node) == TK_ARROW) &&
    (ast_arrow_view_ctx(node) != NULL))
    viewpoint_ctx_each_type(node, check_correlated_ctx, env);
}

static bool dispatch_origin_is_correlated(ast_t* origin, ast_t* a, ast_t* b,
  uint8_t* out_this_mask, astlist_t** out_recv_refs, pass_opt_t* opt)
{
  ast_t* recv = ast_child(origin);
  alias_memo_t* seen = NULL;
  uint8_t direct_this_mask = type_contains_thistype_seen(recv, THIS_MASK_BOTH,
    &seen);
  alias_memo_free(seen);

  astlist_t* recv_refs = NULL;
  find_cap_refs(recv, &recv_refs);

  *out_this_mask = direct_this_mask;
  *out_recv_refs = recv_refs;

  if((direct_this_mask == 0) && (recv_refs == NULL))
    return false;

  for(astlist_t* p = recv_refs; p != NULL; p = astlist_next(p))
  {
    ast_t* r1 = astlist_data(p);

    for(astlist_t* q = astlist_next(p); q != NULL; q = astlist_next(q))
    {
      ast_t* r2 = astlist_data(q);

      if(!same_root(r1, r2) &&
        (viewpoint_typeparam_bounds(r1, r2) ||
          viewpoint_typeparam_bounds(r2, r1)))
        return true;
    }
  }

  pair_split_t split_ctx = {
    NULL, NULL, NULL, false, false, 0, 0, false, NULL, opt, NULL, NULL
  };
  corr_env_t env = { origin, direct_this_mask, recv_refs, &split_ctx, false };
  check_correlated_outside(a, &env);

  if(!env.correlated && (b != NULL))
    check_correlated_outside(b, &env);

  return env.correlated;
}

static bool reify_arrow_find(ast_t* test, ast_t* a, ast_t* b, ast_t* sub,
  ast_t** r_a, ast_t** r_b, bool left_only, pass_opt_t* opt)
{
  while(ast_id(test) == TK_ARROW)
  {
    AST_GET_CHILDREN(test, left, right);

    switch(ast_id(left))
    {
      case TK_THISTYPE:
      {
        bool enc = thistype_is_enclosing(left);
        *r_a = viewpoint_reifythis_impl(a, true, enc, opt);
        if(r_b != NULL)
          *r_b = viewpoint_reifythis_impl(b, true, enc, opt);
        return true;
      }

      case TK_DISPATCHTHIS:
      case TK_DISPATCHTHIS_KEPT:
      {
        token_id caps[CAP_SPLIT_MAX];
        token_id ephs[CAP_SPLIT_MAX];
        int count = 0;
        uint8_t this_mask = 0;
        astlist_t* refs = NULL;
        bool have_scan = false;

        if(viewpoint_possible_caps(left, caps, ephs, &count, opt) &&
          (count > 0))
        {
          bool correlated = false;

          if(count > 1)
          {
            correlated = dispatch_origin_is_correlated(left, a, b, &this_mask,
              &refs, opt);
            have_scan = true;
          }

          if((count == 1) || !correlated)
          {
            astlist_free(refs);
            *r_a = ast_from(a, TK_TUPLETYPE);

            if(r_b != NULL)
              *r_b = ast_from(b, TK_TUPLETYPE);

            for(int i = 0; i < count; i++)
            {
              ast_t* cap_node = ast_from_bare_cap(left, caps[i], ephs[i]);
              ast_append(*r_a, viewpoint_replace(a, left, cap_node, true,
                false, opt));

              if(r_b != NULL)
                ast_append(*r_b, viewpoint_replace(b, left, cap_node, true,
                  false, opt));

              ast_free_unattached(cap_node);
            }

            return true;
          }
        }

        if(!have_scan)
        {
          ast_t* recv = ast_child(left);
          alias_memo_t* seen = NULL;
          this_mask = type_contains_thistype_seen(recv, THIS_MASK_BOTH, &seen);
          alias_memo_free(seen);
          find_cap_refs(recv, &refs);
        }

        if(this_mask != 0)
        {
          astlist_free(refs);
          bool enc = (this_mask & THIS_MASK_OWN) == 0;
          *r_a = viewpoint_reifythis_impl(a, true, enc, opt);

          if(r_b != NULL)
            *r_b = viewpoint_reifythis_impl(b, true, enc, opt);

          return true;
        }

        for(int pass = 0; pass < 2; pass++)
        {
          bool want_constructable = (pass == 0);

          for(astlist_t* p = refs; p != NULL; p = astlist_next(p))
          {
            ast_t* ref = astlist_data(p);
            bool is_con = !typeparam_can_be_union(ref, POSSIBLE_CAPS_EXACT);

            if(is_con != want_constructable)
              continue;

            if(viewpoint_reifytypeparam_pair(a, b, ref, sub, r_a, r_b, opt))
            {
              astlist_free(refs);
              return true;
            }
          }
        }

        astlist_free(refs);
        break;
      }

      case TK_TYPEPARAMREF:
      {
        if(viewpoint_reifytypeparam_pair(a, b, left, sub, r_a, r_b, opt))
          return true;

        break;
      }

      case TK_ARROW:
        if(reify_arrow_find(left, a, b, sub, r_a, r_b, false, opt))
          return true;
        break;

      default: {}
    }

    test = right;
  }

  if(!left_only && (ast_id(test) == TK_TYPEPARAMREF))
  {
    return viewpoint_reifytypeparam_pair(a, b, test, sub, r_a, r_b, opt);
  }

  return false;
}

static bool reify_arrow_impl(ast_t* a, ast_t* b, ast_t* sub, ast_t** r_a,
  ast_t** r_b, bool left_only, pass_opt_t* opt)
{
  pony_assert(ast_id(a) == TK_ARROW);
  pony_assert((b == NULL) == (r_b == NULL));
  return reify_arrow_find(a, a, b, sub, r_a, r_b, left_only, opt);
}

ast_t* viewpoint_reifyarrow(ast_t* type, pass_opt_t* opt)
{
  ast_t* r_a = NULL;

  if(!reify_arrow_impl(type, NULL, NULL, &r_a, NULL, false, opt))
    return NULL;

  return r_a;
}

bool viewpoint_reifyarrow_with(ast_t* arrow, ast_t* other, ast_t* sub,
  ast_t** r_arrow, ast_t** r_other, pass_opt_t* opt)
{
  return reify_arrow_impl(arrow, other, sub, r_arrow, r_other, false, opt);
}

bool viewpoint_reifyarrow_left_pair(ast_t* arrow, ast_t* a, ast_t* b,
  ast_t** r_a, ast_t** r_b, pass_opt_t* opt)
{
  pony_assert(ast_id(arrow) == TK_ARROW);
  pony_assert((b == NULL) == (r_b == NULL));
  return reify_arrow_find(arrow, a, b, NULL, r_a, r_b, true, opt);
}

bool viewpoint_reifypair(ast_t* a, ast_t* b, ast_t* sub, ast_t** r_a,
  ast_t** r_b, pass_opt_t* opt)
{
  pony_assert(ast_id(b) == TK_ARROW);
  return reify_arrow_impl(a, b, sub, r_a, r_b, false, opt);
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
  return possible_caps_impl(type, this_cap, NULL, true, POSSIBLE_CAPS_EXACT,
    NULL, caps, ephs, count, opt);
}

bool viewpoint_possible_caps(ast_t* type, token_id* caps, token_id* ephs,
  int* count, pass_opt_t* opt)
{
  return possible_caps_impl(type, TK_CAP_READ, NULL, true,
    POSSIBLE_CAPS_EXACT, NULL, caps, ephs, count, opt);
}

bool viewpoint_written_caps(ast_t* type, token_id* caps, token_id* ephs,
  int* count, pass_opt_t* opt)
{
  return possible_caps_impl(type, TK_CAP_READ, NULL, true,
    POSSIBLE_CAPS_WRITTEN, NULL, caps, ephs, count, opt);
}

bool viewpoint_readable_caps(ast_t* type, token_id* caps, token_id* ephs,
  int* count, pass_opt_t* opt)
{
  return possible_caps_impl(type, TK_CAP_READ, NULL, true,
    POSSIBLE_CAPS_SKIP_UNREADABLE, NULL, caps, ephs, count, opt);
}

bool viewpoint_caps_without_steps(ast_t* a, ast_t* b, token_id* caps,
  token_id* ephs, int* count, pass_opt_t* opt)
{
  pony_assert(ast_id(a) == TK_ARROW);
  pony_assert(ast_id(b) == TK_ARROW);
  AST_GET_CHILDREN(a, a_left, a_right);
  AST_GET_CHILDREN(b, b_left, b_right);

  return ctx_same(ast_arrow_view_ctx(a), ast_arrow_view_ctx(b), same_ctx_type,
      NULL) &&
    type_assume_same(a_left, b_left, true) &&
    type_assume_same(a_right, b_right, true) &&
    possible_caps_impl(a, TK_CAP_READ, NULL, false, POSSIBLE_CAPS_WRITTEN, NULL,
      caps, ephs, count, opt);
}

static uint8_t type_contains_thistype_seen(ast_t* type, uint8_t stop_mask,
  alias_memo_t** seen);

typedef struct this_ctx_env_t
{
  alias_memo_t** seen;
  uint8_t stop_mask;
  uint8_t mask;
} this_ctx_env_t;

static void this_in_ctx(ast_t** typep, void* env)
{
  this_ctx_env_t* e = (this_ctx_env_t*)env;

  if((e->mask & e->stop_mask) != e->stop_mask)
    e->mask |= type_contains_thistype_seen(*typep, e->stop_mask, e->seen);
}

static uint8_t arrow_ctx_contains_thistype_seen(ast_t* arrow,
  uint8_t stop_mask, alias_memo_t** seen)
{
  this_ctx_env_t env = {seen, stop_mask, 0};
  viewpoint_ctx_each_type(arrow, this_in_ctx, &env);
  return env.mask;
}

static uint8_t type_contains_thistype_seen(ast_t* type, uint8_t stop_mask,
  alias_memo_t** seen)
{
  if(type == NULL)
    return 0;

  switch(ast_id(type))
  {
    case TK_THISTYPE:
      return thistype_is_enclosing(type) ? THIS_MASK_ENCLOSING : THIS_MASK_OWN;

    case TK_ARROW:
    {
      AST_GET_CHILDREN(type, left, right);
      uint8_t mask = type_contains_thistype_seen(left, stop_mask, seen);

      if((mask & stop_mask) != stop_mask)
        mask |= type_contains_thistype_seen(right, stop_mask, seen);

      if((mask & stop_mask) != stop_mask)
        mask |= arrow_ctx_contains_thistype_seen(type, stop_mask, seen);

      return mask;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
    {
      uint8_t mask = 0;

      for(ast_t* child = ast_child(type);
        (child != NULL) && ((mask & stop_mask) != stop_mask);
        child = ast_sibling(child))
        mask |= type_contains_thistype_seen(child, stop_mask, seen);

      return mask;
    }

    case TK_TYPEALIASREF:
    {
      const void* cached = NULL;

      if(alias_memo_get(*seen, type, &cached))
        return (uint8_t)(uintptr_t)cached;

      alias_memo_add(seen, type, NULL);
      ast_t* unfolded = typealias_unfold_nested(type);

      if(unfolded == NULL)
        return 0;

      uint8_t mask = type_contains_thistype_seen(unfolded, THIS_MASK_BOTH,
        seen);
      ast_free_unattached(unfolded);

      if(mask != 0)
        alias_memo_put(*seen, type, (const void*)(uintptr_t)mask);

      return mask;
    }

    default:
      return 0;
  }
}

typedef struct spine_any_this_env_t
{
  alias_memo_t** seen;
  bool found;
} spine_any_this_env_t;

static bool type_spine_contains_any_this_seen(ast_t* type, alias_memo_t** seen);

static void spine_any_this_in_ctx(ast_t** typep, void* env)
{
  spine_any_this_env_t* e = (spine_any_this_env_t*)env;

  if(!e->found && type_spine_contains_any_this_seen(*typep, e->seen))
    e->found = true;
}

static bool type_spine_contains_any_this_seen(ast_t* type, alias_memo_t** seen)
{
  if(type == NULL)
    return false;

  switch(ast_id(type))
  {
    case TK_THISTYPE:
      return true;

    case TK_TYPEPARAMREF:
      return ast_is_enclosing_this(type);

    case TK_ARROW:
    {
      AST_GET_CHILDREN(type, left, right);

      if(type_spine_contains_any_this_seen(left, seen) ||
        type_spine_contains_any_this_seen(right, seen))
        return true;

      if(ast_arrow_view_ctx(type) != NULL)
      {
        spine_any_this_env_t env = {seen, false};
        viewpoint_ctx_each_type(type, spine_any_this_in_ctx, &env);
        return env.found;
      }

      return false;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(type_spine_contains_any_this_seen(child, seen))
          return true;
      }

      return false;

    case TK_TYPEALIASREF:
    {
      const void* cached = NULL;

      if(alias_memo_get(*seen, type, &cached))
        return cached != NULL;

      alias_memo_add(seen, type, NULL);
      ast_t* unfolded = typealias_unfold_nested(type);

      if(unfolded == NULL)
        return false;

      bool found = type_spine_contains_any_this_seen(unfolded, seen);
      ast_free_unattached(unfolded);

      if(found)
        alias_memo_put(*seen, type, type);

      return found;
    }

    default:
      return false;
  }
}

bool viewpoint_spine_contains_any_this(ast_t* type)
{
  if(type == NULL)
    return false;

  switch(ast_id(type))
  {
    case TK_THISTYPE:
      return true;

    case TK_TYPEPARAMREF:
      return ast_is_enclosing_this(type);

    case TK_NOMINAL:
    case TK_ISO:
    case TK_TRN:
    case TK_REF:
    case TK_VAL:
    case TK_BOX:
    case TK_TAG:
      return false;

    default: {}
  }

  alias_memo_t* seen = NULL;
  bool found = type_spine_contains_any_this_seen(type, &seen);
  alias_memo_free(seen);
  return found;
}

typedef struct restricted_this_env_t
{
  alias_memo_t** seen;
  astlist_t** seen_defs;
  pass_opt_t* opt;
  bool found;
} restricted_this_env_t;

static bool type_contains_restricted_this_seen(ast_t* type,
  alias_memo_t** seen, astlist_t** seen_defs, pass_opt_t* opt);

static void restricted_this_in_ctx(ast_t** typep, void* env)
{
  restricted_this_env_t* e = (restricted_this_env_t*)env;

  if(!e->found && type_contains_restricted_this_seen(*typep, e->seen,
    e->seen_defs, e->opt))
    e->found = true;
}

static bool type_contains_restricted_this_seen(ast_t* type,
  alias_memo_t** seen, astlist_t** seen_defs, pass_opt_t* opt)
{
  if(type == NULL)
    return false;

  switch(ast_id(type))
  {
    case TK_THISTYPE:
      return !viewpoint_this_node_can_be_ref(type, opt);

    case TK_TYPEPARAMREF:
    {
      if(is_this_never_ref(type, opt))
        return true;

      ast_t* def = (ast_t*)ast_data(type);

      if((def == NULL) || (ast_id(def) != TK_TYPEPARAM) ||
        (astlist_find(*seen_defs, def) != NULL))
        return false;

      *seen_defs = astlist_push(*seen_defs, def);
      return type_contains_restricted_this_seen(ast_childidx(def, 1), seen,
        seen_defs, opt);
    }

    case TK_ARROW:
    {
      AST_GET_CHILDREN(type, left, right);

      if(type_contains_restricted_this_seen(left, seen, seen_defs, opt) ||
        type_contains_restricted_this_seen(right, seen, seen_defs, opt))
        return true;

      if(ast_arrow_view_ctx(type) != NULL)
      {
        restricted_this_env_t env = {seen, seen_defs, opt, false};
        viewpoint_ctx_each_type(type, restricted_this_in_ctx, &env);
        return env.found;
      }

      return false;
    }

    case TK_NOMINAL:
      return type_contains_restricted_this_seen(ast_childidx(type, 2), seen,
        seen_defs, opt);

    case TK_TYPEALIASREF:
    {
      if(type_contains_restricted_this_seen(ast_childidx(type, 1), seen,
        seen_defs, opt))
        return true;

      const void* cached = NULL;

      if(alias_memo_get(*seen, type, &cached))
        return cached != NULL;

      alias_memo_add(seen, type, NULL);
      ast_t* unfolded = typealias_unfold_nested(type);

      if(unfolded == NULL)
        return false;

      bool found = type_contains_restricted_this_seen(unfolded, seen,
        seen_defs, opt);
      ast_free_unattached(unfolded);

      if(found)
        alias_memo_put(*seen, type, type);

      return found;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    case TK_TYPEARGS:
    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(type_contains_restricted_this_seen(child, seen, seen_defs, opt))
          return true;
      }

      return false;

    default:
      return false;
  }
}

bool viewpoint_contains_restricted_this(ast_t* type, pass_opt_t* opt)
{
  if((type == NULL) || !viewpoint_entity_has_restricted_this(opt))
    return false;

  alias_memo_t* seen = NULL;
  astlist_t* seen_defs = NULL;
  bool found = type_contains_restricted_this_seen(type, &seen, &seen_defs,
    opt);
  alias_memo_free(seen);
  astlist_free(seen_defs);
  return found;
}

// Set when a check of the constraints for a viewpoint has no answer.
// view_is_undecided clears it before each run, so it means nothing elsewhere.
static __pony_thread_local bool undecided_view = false;

static ast_t* viewpoint_simplify_in_type_impl(ast_t* type, bool defer_arrow,
  bool in_typeargs, pass_opt_t* opt);

static void check_ctx_has_this(ast_t** typep, void* env)
{
  bool* has = (bool*)env;

  if(!*has && type_contains_any_this(*typep))
    *has = true;
}

typedef struct simplify_ctx_env_t
{
  pass_opt_t* opt;
  bool changed;
} simplify_ctx_env_t;

static void simplify_ctx_type(ast_t** typep, void* env)
{
  simplify_ctx_env_t* e = (simplify_ctx_env_t*)env;
  ast_t* orig = *typep;
  ast_t* simp = viewpoint_simplify_in_type_impl(orig, false, false, e->opt);

  if(simp != orig)
  {
    ast_replace(typep, simp);
    e->changed = true;
  }
}

static ast_t* simplify_typeargs_in_ref(ast_t* type, size_t args_idx,
  pass_opt_t* opt)
{
  ast_t* typeargs = ast_childidx(type, args_idx);

  if(ast_id(typeargs) != TK_TYPEARGS)
    return type;

  ast_t* copy = NULL;
  ast_t* dst = NULL;
  size_t idx = 0;

  for(ast_t* arg = ast_child(typeargs); arg != NULL;
    arg = ast_sibling(arg), idx++)
  {
    ast_t* simp = viewpoint_simplify_in_type_impl(arg, false, true, opt);

    if(simp != arg)
    {
      if(copy == NULL)
      {
        copy = ast_dup(type);
        dst = ast_childidx(ast_childidx(copy, args_idx), idx);
      }

      ast_t* slot = dst;
      ast_replace(&slot, simp);
      dst = ast_sibling(slot);
    } else if(dst != NULL) {
      dst = ast_sibling(dst);
    }
  }

  return (copy != NULL) ? copy : type;
}

static ast_t* simplify_compound_children(ast_t* type, bool child_defer,
  bool in_typeargs, pass_opt_t* opt)
{
  ast_t* copy = NULL;

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    ast_t* simp = viewpoint_simplify_in_type_impl(child, child_defer,
      in_typeargs, opt);

    if((simp != child) && (copy == NULL))
    {
      copy = ast_from(type, ast_id(type));

      for(ast_t* prev = ast_child(type); prev != child;
        prev = ast_sibling(prev))
        ast_append(copy, ast_dup(prev));
    }

    if(copy != NULL)
      ast_append(copy, (simp != child) ? simp : ast_dup(child));
  }

  return (copy != NULL) ? copy : type;
}

static ast_t* viewpoint_simplify_in_type_impl(ast_t* type, bool defer_arrow,
  bool in_typeargs, pass_opt_t* opt)
{
  if(type == NULL)
    return NULL;

  switch(ast_id(type))
  {
    case TK_ISECTTYPE:
    {
      bool saved_isect = (opt != NULL) ? opt->check.in_isect_norm : false;
      bool set_isect = (opt != NULL) && !saved_isect &&
        viewpoint_entity_has_restricted_this(opt);

      if(set_isect)
        opt->check.in_isect_norm = true;

      bool child_defer = defer_arrow && viewpoint_defers_arrow_container(type);
      ast_t* res = simplify_compound_children(type, child_defer, in_typeargs,
        opt);

      if(set_isect)
        opt->check.in_isect_norm = saved_isect;

      return res;
    }

    case TK_ARROW:
    {
      AST_GET_CHILDREN(type, left, right);
      ast_t* s_left = viewpoint_simplify_in_type_impl(left, false, in_typeargs,
        opt);
      ast_t* s_right = viewpoint_simplify_in_type_impl(right, true,
        in_typeargs, opt);
      ast_t* cur = type;

      if((s_left != left) || (s_right != right))
      {
        cur = ast_dup(type);
        ast_t* c_left = ast_child(cur);
        ast_t* c_right = ast_sibling(c_left);

        if(s_left != left)
          ast_replace(&c_left, s_left);

        if(s_right != right)
          ast_replace(&c_right, s_right);
      }

      if(ast_arrow_view_ctx(cur) != NULL)
      {
        bool ctx_has_this = false;
        viewpoint_ctx_each_type(cur, check_ctx_has_this, &ctx_has_this);

        if(ctx_has_this)
        {
          bool duped_for_ctx = (cur == type);

          if(duped_for_ctx)
            cur = ast_dup(type);

          simplify_ctx_env_t ctx_env = {opt, false};
          viewpoint_ctx_each_type(cur, simplify_ctx_type, &ctx_env);

          if(duped_for_ctx && !ctx_env.changed)
          {
            ast_free_unattached(cur);
            cur = type;
          }
        }
      }

      if(defer_arrow)
        return cur;

      if(((cur == type) && !viewpoint_spine_contains_any_this(cur)) ||
        !viewpoint_can_reduce_arrow(cur))
        return cur;

      if((cur == type) && (ast_id(left) == TK_THISTYPE) &&
        arrow_mods_empty(cur) && (ast_arrow_view_ctx(cur) == NULL) &&
        (viewpoint_recorded_type(cur) == NULL))
      {
        if(ast_id(right) == TK_TYPEPARAMREF)
        {
          if(!view_is_identity(left, right, opt))
            return cur;

          ast_t* dup = ast_dup(right);
          ast_set_scope(dup, ast_scope_parent(cur));
          return dup;
        }

        if((ast_id(right) == TK_NOMINAL) && !view_compacts(left, right, opt))
          return cur;
      }

      ast_t* rebuilt = viewpoint_reduce(cur, ast_child(cur), in_typeargs, opt);

      if(rebuilt == NULL)
        return cur;

      if(type_same_tree(rebuilt, cur))
      {
        ast_free_unattached(rebuilt);
        return cur;
      }

      if(cur != type)
        ast_free_unattached(cur);

      return rebuilt;
    }

    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
    {
      ast_t* recv = ast_child(type);
      ast_t* s_recv = viewpoint_simplify_in_type_impl(recv, false,
        in_typeargs, opt);
      ast_t* cur = type;

      if(s_recv != recv)
      {
        cur = ast_dup(type);
        ast_t* c_recv = ast_child(cur);
        ast_replace(&c_recv, s_recv);
      }

      bool kept = ast_dispatch_this_kept(cur);
      uint8_t mask = CAP_DISPATCH_MASK_NONE;

      if(dispatch_this_possible_caps_mask_top(ast_child(cur), kept,
        POSSIBLE_CAPS_EXACT, &mask, opt) == CAP_DISPATCH_OK)
      {
        token_id single = cap_dispatch_mask_single(mask);

        if((single != TK_NONE) &&
          !type_simplify_unsatisfiable(cur, NULL, true, opt))
        {
          ast_t* res = ast_from(cur, single);
          ast_set_scope(res, ast_scope_parent(type));

          if(cur != type)
            ast_free_unattached(cur);

          return res;
        }
      }

      ast_t* id_origin = dispatch_this_identity_origin(ast_child(cur), kept,
        POSSIBLE_CAPS_EXACT, opt);

      if(id_origin != NULL)
      {
        if(!type_simplify_unsatisfiable(cur, NULL, true, opt))
        {
          ast_set_scope(id_origin, ast_scope_parent(type));

          if(cur != type)
            ast_free_unattached(cur);

          return id_origin;
        }

        ast_free_unattached(id_origin);
      }

      if(cur != type)
      {
        ast_t* rebuilt = viewpoint_dispatch_this(ast_child(cur), kept, cur,
          opt);

        if((rebuilt != NULL) && !type_same_tree(rebuilt, cur))
        {
          ast_set_scope(rebuilt, ast_scope_parent(type));
          ast_free_unattached(cur);
          return rebuilt;
        }

        ast_free_unattached(rebuilt);
        ast_set_scope(cur, ast_scope_parent(type));
      }

      return cur;
    }

    case TK_UNIONTYPE:
    case TK_TUPLETYPE:
    case TK_TYPEARGS:
    {
      bool child_defer = defer_arrow && viewpoint_defers_arrow_container(type);
      return simplify_compound_children(type, child_defer, in_typeargs, opt);
    }

    case TK_NOMINAL:
      return simplify_typeargs_in_ref(type, 2, opt);

    case TK_TYPEALIASREF:
    {
      if(ast_id(ast_childidx(type, 1)) != TK_TYPEARGS)
        return type;

      bool saved_isect = (opt != NULL) ? opt->check.in_isect_norm : false;
      bool set_isect = (opt != NULL) && !saved_isect &&
        viewpoint_entity_has_restricted_this(opt) &&
        typealias_contains_isect(type);

      if(set_isect)
        opt->check.in_isect_norm = true;

      // The alias might not use an argument, or change its capability. So an
      // undecided viewpoint counts only in what the alias expands to.
      bool saved_undecided = undecided_view;
      ast_t* res = simplify_typeargs_in_ref(type, 1, opt);
      undecided_view = saved_undecided;

      if(set_isect)
        opt->check.in_isect_norm = saved_isect;

      return res;
    }

    default:
      return type;
  }
}

ast_t* viewpoint_simplify_in_type(ast_t* type, pass_opt_t* opt)
{
  return viewpoint_simplify_in_type_impl(type, false,
    viewpoint_in_typeargs(type), opt);
}

static bool type_has_view_ctx_seen(ast_t* type, alias_memo_t** seen)
{
  if(type == NULL)
    return false;

  switch(ast_id(type))
  {
    case TK_ARROW:
    {
      if(ast_arrow_view_ctx(type) != NULL)
        return true;

      AST_GET_CHILDREN(type, left, right);
      return type_has_view_ctx_seen(left, seen) ||
        type_has_view_ctx_seen(right, seen);
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(type_has_view_ctx_seen(child, seen))
          return true;
      }
      return false;

    case TK_TYPEALIASREF:
    {
      const void* cached = NULL;

      if(alias_memo_get(*seen, type, &cached))
        return cached != NULL;

      alias_memo_add(seen, type, NULL);
      ast_t* unfolded = typealias_unfold_nested(type);

      if(unfolded == NULL)
        return false;

      bool found = type_has_view_ctx_seen(unfolded, seen);
      ast_free_unattached(unfolded);

      if(found)
        alias_memo_add(seen, type, (const void*)1);

      return found;
    }

    default:
      return false;
  }
}

static bool type_has_view_ctx(ast_t* type)
{
  alias_memo_t* seen = NULL;
  bool found = type_has_view_ctx_seen(type, &seen);
  alias_memo_free(seen);
  return found;
}

static bool token_is_simple_non_this(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_ISO:
    case TK_TRN:
    case TK_REF:
    case TK_VAL:
    case TK_BOX:
    case TK_TAG:
    case TK_NOMINAL:
      return true;

    default:
      return false;
  }
}

typedef struct collect_cap_refs_env_t
{
  astlist_t** refs;
  astlist_t** owned;
  alias_memo_t** seen;
} collect_cap_refs_env_t;

static void collect_cap_refs(ast_t* type, astlist_t** refs, astlist_t** owned,
  alias_memo_t** seen);

static void collect_cap_refs_in_ctx(ast_t** typep, void* env)
{
  collect_cap_refs_env_t* e = (collect_cap_refs_env_t*)env;
  collect_cap_refs(*typep, e->refs, e->owned, e->seen);
}

static void collect_cap_refs(ast_t* type, astlist_t** refs, astlist_t** owned,
  alias_memo_t** seen)
{
  if(type == NULL)
    return;

  switch(ast_id(type))
  {
    case TK_TYPEPARAMREF:
    {
      cap_member_t members[CAP_MEMBERS_MAX];

      if(ref_starts(type, members) == 0)
        return;

      ref_list_add_narrowest(refs, type);
      return;
    }

    case TK_ARROW:
    {
      AST_GET_CHILDREN(type, left, right);
      collect_cap_refs(left, refs, owned, seen);
      collect_cap_refs(right, refs, owned, seen);
      collect_cap_refs_env_t env = {refs, owned, seen};
      viewpoint_ctx_each_type(type, collect_cap_refs_in_ctx, &env);
      return;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
        collect_cap_refs(child, refs, owned, seen);
      return;

    case TK_TYPEALIASREF:
    {
      const void* ignored = NULL;

      if(alias_memo_get(*seen, type, &ignored))
        return;

      alias_memo_add(seen, type, NULL);
      ast_t* unfolded = typealias_unfold_nested(type);

      if(unfolded == NULL)
        return;

      *owned = astlist_push(*owned, unfolded);
      collect_cap_refs(unfolded, refs, owned, seen);
      return;
    }

    default:
      return;
  }
}

static void free_owned_asts(astlist_t* owned)
{
  for(astlist_t* p = owned; p != NULL; p = astlist_next(p))
    ast_free_unattached(astlist_data(p));

  astlist_free(owned);
}

static ast_t* arrow_without_outer_mods(ast_t* arrow, bool with_mods)
{
  if(with_mods || arrow_mods_empty(arrow))
    return arrow;

  ast_t* copy = ast_dup(arrow);
  ast_remove(arrow_mods(copy));
  return copy;
}

// The status of a type that has either of two alternatives. Each alternative
// that is OK has already added its capabilities to a shared list. One that is
// CYCLE or EMPTY has none, so CAP_DISPATCH_CYCLE is the status to start from.
// With POSSIBLE_CAPS_SKIP_UNREADABLE, an unreadable one is ignored if the other
// is OK or EMPTY. Any other two that differ give CAP_DISPATCH_UNKNOWN: an
// unreadable alternative can be a false one, or one of several that occur.
static cap_dispatch_status_t either_alternative(cap_dispatch_status_t a,
  cap_dispatch_status_t b, possible_caps_mode_t mode)
{
  if((a == b) || (b == CAP_DISPATCH_CYCLE))
    return a;

  if(a == CAP_DISPATCH_CYCLE)
    return b;

  if(mode == POSSIBLE_CAPS_SKIP_UNREADABLE)
  {
    if((a == CAP_DISPATCH_UNREADABLE) && (b <= CAP_DISPATCH_EMPTY))
      return b;

    if((b == CAP_DISPATCH_UNREADABLE) && (a <= CAP_DISPATCH_EMPTY))
      return a;
  }

  if(a == CAP_DISPATCH_EMPTY)
    return b;

  return (b == CAP_DISPATCH_EMPTY) ? a : CAP_DISPATCH_UNKNOWN;
}

static cap_dispatch_status_t arrow_possible_caps_split_this(ast_t* arrow,
  this_caps_t this_caps, this_binding_t binding, const cap_member_t* start,
  bool with_mods, possible_caps_mode_t mode, const viewpoint_case_t* vcase,
  token_id* caps, token_id* ephs, int* count, int* split_budget,
  possible_caps_cache_t* cache, pass_opt_t* opt)
{
  token_id split_caps[3];
  int split_count = 0;

  if((mode == POSSIBLE_CAPS_DECLARED) || (mode == POSSIBLE_CAPS_WRITTEN) ||
    viewpoint_this_binding_can_be_ref(binding == THIS_BINDING_ENCLOSING, opt))
    split_caps[split_count++] = TK_REF;

  split_caps[split_count++] = TK_VAL;
  split_caps[split_count++] = TK_BOX;

  cap_dispatch_status_t status = CAP_DISPATCH_CYCLE;

  for(int i = 0; i < split_count; i++)
  {
    this_caps_t next_caps = this_caps;
    next_caps.cap[binding] = split_caps[i];

    status = either_alternative(status, arrow_possible_caps(arrow, next_caps,
      start, with_mods, mode, vcase, caps, ephs, count, split_budget, cache,
      opt), mode);

    if(status == CAP_DISPATCH_UNKNOWN)
      break;
  }

  return status;
}

static cap_dispatch_status_t arrow_possible_caps_split_typeparams(ast_t* arrow,
  this_caps_t this_caps, bool with_mods, possible_caps_mode_t mode,
  token_id* caps, token_id* ephs, int* count, int* split_budget,
  possible_caps_cache_t* cache, bool* handled, pass_opt_t* opt)
{
  *handled = false;

  if(*split_budget <= 0)
    return CAP_DISPATCH_UNKNOWN;

  AST_GET_CHILDREN(arrow, left, right);
  bool has_ctx = ast_arrow_view_ctx(arrow) != NULL;

  if(!has_ctx &&
    (token_is_simple_non_this(left) || (ast_id(left) == TK_THISTYPE) ||
    token_is_simple_non_this(right) || (ast_id(right) == TK_THISTYPE)))
    return CAP_DISPATCH_UNKNOWN;

  astlist_t* l_refs = NULL;
  astlist_t* owned = NULL;
  alias_memo_t* l_seen = NULL;
  collect_cap_refs(left, &l_refs, &owned, &l_seen);
  alias_memo_free(l_seen);

  if((l_refs == NULL) && !has_ctx)
  {
    free_owned_asts(owned);
    return CAP_DISPATCH_UNKNOWN;
  }

  astlist_t* r_refs = NULL;
  alias_memo_t* r_seen = NULL;
  collect_cap_refs(right, &r_refs, &owned, &r_seen);
  alias_memo_free(r_seen);

  astlist_t* ctx_refs = NULL;

  if(has_ctx)
  {
    alias_memo_t* ctx_seen = NULL;
    collect_cap_refs_env_t ctx_env = {&ctx_refs, &owned, &ctx_seen};
    viewpoint_ctx_each_type(arrow, collect_cap_refs_in_ctx, &ctx_env);
    alias_memo_free(ctx_seen);
  }

  if(((l_refs == NULL) && ((r_refs == NULL) || (ctx_refs == NULL))) ||
    ((r_refs == NULL) && (ctx_refs == NULL)))
  {
    astlist_free(l_refs);
    astlist_free(r_refs);
    astlist_free(ctx_refs);
    free_owned_asts(owned);
    return CAP_DISPATCH_UNKNOWN;
  }

  astlist_t* all_refs = NULL;

  for(astlist_t* p = l_refs; p != NULL; p = astlist_next(p))
    ref_list_add_narrowest(&all_refs, astlist_data(p));

  for(astlist_t* p = r_refs; p != NULL; p = astlist_next(p))
    ref_list_add_narrowest(&all_refs, astlist_data(p));

  for(astlist_t* p = ctx_refs; p != NULL; p = astlist_next(p))
    ref_list_add_narrowest(&all_refs, astlist_data(p));

  cap_dispatch_status_t status = CAP_DISPATCH_UNKNOWN;
  bool arrow_has_dispatch = type_contains_dispatch_this(arrow);
  astlist_t* visited_seeds = NULL;

  for(astlist_t* seed = all_refs; !*handled && (seed != NULL);
    seed = astlist_next(seed))
  {
    ast_t* seed_ref = astlist_data(seed);

    if(!ref_list_contains_same(l_refs, seed_ref) &&
      !ref_list_contains_same(ctx_refs, seed_ref))
      continue;

    if(ref_list_contains_same(visited_seeds, seed_ref))
      continue;

    pair_split_t s = {
      NULL, NULL, NULL, true, arrow_has_dispatch, (size_t)*split_budget,
      0, false, NULL, opt, NULL, NULL
    };
    s.refs = astlist_push(NULL, seed_ref);
    add_linked(&s, all_refs);

    bool reaches_left = false;
    bool reaches_right = false;
    bool reaches_ctx = false;
    bool can_split = false;

    for(astlist_t* p = s.refs; p != NULL; p = astlist_next(p))
    {
      ast_t* ref = astlist_data(p);
      visited_seeds = astlist_push(visited_seeds, ref);

      if(ref_list_contains_same(l_refs, ref))
        reaches_left = true;

      if(ref_list_contains_same(r_refs, ref))
        reaches_right = true;

      if(ref_list_contains_same(ctx_refs, ref))
        reaches_ctx = true;

      if(is_cap_set(type_start_cap(ref)))
        can_split = true;
    }

    bool bridges = (reaches_left && (reaches_right || reaches_ctx)) ||
      (reaches_right && reaches_ctx);

    if(!bridges || !can_split)
    {
      astlist_free(s.refs);
      continue;
    }

    ast_t* work_arrow = arrow_without_outer_mods(arrow, with_mods);
    s.has_dispatch = type_contains_dispatch_this(work_arrow);

    if(s.has_dispatch)
      sort_refs_bounds_first(&s.refs);

    s.r_a = ast_from(work_arrow, TK_TUPLETYPE);
    split_pair(&s, s.refs, NULL, work_arrow, NULL);
    attach_reify_defs(&s);
    astlist_free(s.refs);

    if(s.split_exceeded)
    {
      viewpoint_reify_free(s.r_a, NULL);

      if(work_arrow != arrow)
        ast_free_unattached(work_arrow);

      *split_budget = 0;
      break;
    }

    if((int)s.split_count >= *split_budget)
      *split_budget = 0;
    else
      *split_budget -= (int)s.split_count;

    if(ast_child(s.r_a) == NULL)
    {
      viewpoint_reify_free(s.r_a, NULL);

      if(work_arrow != arrow)
        ast_free_unattached(work_arrow);

      *handled = true;
      status = CAP_DISPATCH_OK;
      break;
    }

    bool made_progress = true;

    for(ast_t* one = ast_child(s.r_a); one != NULL; one = ast_sibling(one))
    {
      if(type_same_tree(one, work_arrow))
      {
        made_progress = false;
        break;
      }
    }

    if(!made_progress)
    {
      viewpoint_reify_free(s.r_a, NULL);

      if(work_arrow != arrow)
        ast_free_unattached(work_arrow);

      if(*split_budget <= 0)
        break;

      continue;
    }

    *handled = true;
    status = CAP_DISPATCH_CYCLE;
    bool has_temp_defs = ast_data(s.r_a) != NULL;
    possible_caps_cache_t local_cache;
    possible_caps_cache_t* use_cache = cache;

    if(has_temp_defs)
    {
      local_cache.initial_this_cap = (cache != NULL) ?
        cache->initial_this_cap : TK_CAP_READ;
      local_cache.used = false;
      use_cache = &local_cache;
    }

    for(ast_t* one = ast_child(s.r_a);
      (status != CAP_DISPATCH_UNKNOWN) && (one != NULL);
      one = ast_sibling(one))
    {
      // Outer mods were already removed on work_arrow when !with_mods; keep
      // any inner arrow's own mods active.
      status = either_alternative(status, possible_caps_rec(one, this_caps,
        NULL, true, mode, NULL, caps, ephs, count, split_budget, use_cache,
        opt), mode);
    }

    if(has_temp_defs)
      possible_caps_cache_free(&local_cache);

    viewpoint_reify_free(s.r_a, NULL);

    if(work_arrow != arrow)
      ast_free_unattached(work_arrow);
  }

  astlist_free(visited_seeds);
  astlist_free(all_refs);
  astlist_free(l_refs);
  astlist_free(r_refs);
  astlist_free(ctx_refs);
  free_owned_asts(owned);
  return status;
}

static cap_dispatch_status_t arrow_possible_caps(ast_t* arrow,
  this_caps_t this_caps, const cap_member_t* start, bool with_mods,
  possible_caps_mode_t mode, const viewpoint_case_t* vcase, token_id* caps,
  token_id* ephs, int* count, int* split_budget,
  possible_caps_cache_t* cache, pass_opt_t* opt)
{
  AST_GET_CHILDREN(arrow, left, right);

  uint8_t read_mask = 0;

  if(this_caps.cap[THIS_BINDING_OWN] == TK_CAP_READ)
    read_mask |= THIS_MASK_OWN;

  if(this_caps.cap[THIS_BINDING_ENCLOSING] == TK_CAP_READ)
    read_mask |= THIS_MASK_ENCLOSING;

  if(read_mask != 0)
  {
    alias_memo_t* seen = NULL;
    uint8_t l_mask = !token_is_simple_non_this(left) ?
      type_contains_thistype_seen(left, read_mask, &seen) : 0;
    uint8_t c_mask = (ast_arrow_view_ctx(arrow) != NULL) ?
      arrow_ctx_contains_thistype_seen(arrow, read_mask, &seen) : 0;

    for(int p = 0; p < THIS_BINDING_COUNT; p++)
    {
      uint8_t bit = (uint8_t)(1u << p);

      if(((read_mask & bit) != 0) && (((l_mask & c_mask) & bit) != 0))
      {
        alias_memo_free(seen);
        return arrow_possible_caps_split_this(arrow, this_caps,
          (this_binding_t)p, start, with_mods, mode, vcase, caps, ephs, count,
          split_budget, cache, opt);
      }
    }

    uint8_t need_r = (ast_arrow_view_ctx(arrow) != NULL) ? read_mask :
      ((l_mask | c_mask) & read_mask);

    if(need_r != 0)
    {
      uint8_t r_mask = !token_is_simple_non_this(right) ?
        type_contains_thistype_seen(right, need_r, &seen) : 0;

      for(int p = 0; p < THIS_BINDING_COUNT; p++)
      {
        uint8_t bit = (uint8_t)(1u << p);

        if(((need_r & bit) != 0) && ((r_mask & bit) != 0))
        {
          alias_memo_free(seen);
          return arrow_possible_caps_split_this(arrow, this_caps,
            (this_binding_t)p, start, with_mods, mode, vcase, caps, ephs,
            count, split_budget, cache, opt);
        }
      }
    }

    alias_memo_free(seen);
  }

  bool has_concrete[THIS_BINDING_COUNT] = {
    (this_caps.cap[THIS_BINDING_OWN] != TK_NONE) &&
      !is_cap_set(this_caps.cap[THIS_BINDING_OWN]),
    (this_caps.cap[THIS_BINDING_ENCLOSING] != TK_NONE) &&
      !is_cap_set(this_caps.cap[THIS_BINDING_ENCLOSING])
  };
  bool mode_replaces_ctx = (mode == POSSIBLE_CAPS_EXACT) ||
    (mode == POSSIBLE_CAPS_SKIP_UNREADABLE) ||
    (mode == POSSIBLE_CAPS_DECLARED_SIMPLIFY);

  if((start == NULL) && (vcase == NULL) && mode_replaces_ctx &&
    (has_concrete[THIS_BINDING_OWN] ||
      has_concrete[THIS_BINDING_ENCLOSING]) &&
    type_has_view_ctx(arrow))
  {
    uint8_t conc_mask =
      (has_concrete[THIS_BINDING_OWN] ? THIS_MASK_OWN : 0) |
      (has_concrete[THIS_BINDING_ENCLOSING] ? THIS_MASK_ENCLOSING : 0);
    alias_memo_t* seen = NULL;
    uint8_t mask = type_contains_thistype_seen(arrow, conc_mask, &seen);
    alias_memo_free(seen);

    for(int p = 0; p < THIS_BINDING_COUNT; p++)
    {
      if(!has_concrete[p] || ((mask & (uint8_t)(1u << p)) == 0))
        continue;

      ast_t* work_arrow = arrow_without_outer_mods(arrow, with_mods);
      ast_t* cap_ast = ast_from(work_arrow, this_caps.cap[p]);
      ast_t* inst = viewpoint_replacethis_binding(work_arrow, cap_ast,
        p == THIS_BINDING_ENCLOSING, true, opt);
      ast_free_unattached(cap_ast);
      bool changed = !type_same_tree(inst, work_arrow);

      if(work_arrow != arrow)
        ast_free_unattached(work_arrow);

      if(changed)
      {
        // Outer mods were already removed on work_arrow when !with_mods;
        // keep any inner arrow's own mods active.
        cap_dispatch_status_t status = possible_caps_rec(inst, this_caps,
          NULL, true, mode, NULL, caps, ephs, count, split_budget, cache, opt);
        ast_free_unattached(inst);
        return status;
      }

      ast_free_unattached(inst);
    }
  }

  if((start == NULL) && (vcase == NULL) &&
    ((mode == POSSIBLE_CAPS_EXACT) || (mode == POSSIBLE_CAPS_SKIP_UNREADABLE)))
  {
    bool handled = false;
    cap_dispatch_status_t status = arrow_possible_caps_split_typeparams(arrow,
      this_caps, with_mods, mode, caps, ephs, count, split_budget, cache,
      &handled, opt);

    if(handled)
      return status;
  }

  token_id l_caps[CAP_SPLIT_MAX];
  token_id l_ephs[CAP_SPLIT_MAX];
  token_id r_caps[CAP_SPLIT_MAX];
  token_id r_ephs[CAP_SPLIT_MAX];
  int l_count = 0;
  int r_count = 0;

  cap_dispatch_status_t l_status = possible_caps_rec(left, this_caps, NULL,
    true, mode, vcase, l_caps, l_ephs, &l_count, split_budget, cache, opt);
  cap_dispatch_status_t r_status = possible_caps_rec(right, this_caps, start,
    true, mode, vcase, r_caps, r_ephs, &r_count, split_budget, cache, opt);

  if((l_status != CAP_DISPATCH_OK) || (r_status != CAP_DISPATCH_OK))
    return (l_status > r_status) ? l_status : r_status;

  viewpoint_downgrade_t downgrade = VIEWPOINT_DOWNGRADE_NEVER;

  if(caps_have_pair_ephemeral_isolated(l_caps, l_ephs, l_count) &&
    !case_lookup_arrow(arrow, vcase, &downgrade))
  {
    // The downgrade needs every capability of the right side, also when
    // this_caps, `start`, the case or an unreadable left side give fewer here,
    // or when the written sets give more.
    cap_list_t listed;
    bool all = (this_caps.cap[THIS_BINDING_OWN] == TK_CAP_READ) &&
      (this_caps.cap[THIS_BINDING_ENCLOSING] == TK_CAP_READ) &&
      (start == NULL) && (vcase == NULL) && (mode == POSSIBLE_CAPS_EXACT);

    if(all)
    {
      listed.listed = true;
      listed.count = r_count;

      for(int i = 0; i < r_count; i++)
      {
        listed.caps[i] = r_caps[i];
        listed.ephs[i] = r_ephs[i];
        cap_aliasing(&listed.caps[i], &listed.ephs[i]);
      }
    }

    // The left side can be an iso^ or a trn^, so viewpoint_arrow_downgrade
    // would only list its capabilities again. Doing that at each level of a
    // nested viewpoint takes time exponential in the number of levels.
    viewpoint_downgrade_t d = ctx_downgrade(right, ast_arrow_view_ctx(arrow),
      all ? &listed : NULL, opt);
    downgrade = downgrade_in_case(d, arrow, vcase, opt);
  }

  if(combine_arrow_caps(arrow, downgrade, l_caps, l_ephs, l_count,
    r_caps, r_ephs, r_count, with_mods,
    mode == POSSIBLE_CAPS_SKIP_UNREADABLE, caps, ephs, count))
    return CAP_DISPATCH_OK;

  // The list can include a tag that doesn't occur, so the view is only known to
  // be unreadable if there is nothing else in it.
  for(int i = 0; i < l_count; i++)
  {
    cap_aliasing(&l_caps[i], &l_ephs[i]);

    if(l_caps[i] != TK_TAG)
      return CAP_DISPATCH_UNKNOWN;
  }

  return CAP_DISPATCH_UNREADABLE;
}

static bool has_direct_synthesized_guard(ast_t* def)
{
  if((def == NULL) || (ast_id(def) != TK_TYPEPARAM))
    return false;

  if((typeparam_origin(def) != NULL) || typeparam_is_temporary(def))
    return false;

  return (unwrap_narrowed_typeparam(def) == def) &&
    (typeparam_declared_constraint(def) != ast_childidx(def, 1));
}

static bool has_synthesized_guard_constraint_rec(ast_t* def,
  astlist_t** visited);

static bool constraint_has_synthesized_guard(ast_t* node, astlist_t** visited)
{
  if(node == NULL)
    return false;

  if(ast_id(node) == TK_TYPEPARAMREF)
    return has_synthesized_guard_constraint_rec((ast_t*)ast_data(node),
      visited);

  if(ast_id(node) == TK_TYPEALIASREF)
  {
    ast_t* def = (ast_t*)ast_data(node);
    ast_t* typeargs = ast_childidx(node, 1);

    if((def != NULL) && (ast_id(def) == TK_TYPE) &&
      (typeargs != NULL) && (ast_id(typeargs) == TK_TYPEARGS))
    {
      size_t idx = 0;

      for(ast_t* arg = ast_child(typeargs); arg != NULL;
        arg = ast_sibling(arg), idx++)
      {
        if((typealias_param_paths(def, idx) != 0) &&
          constraint_has_synthesized_guard(arg, visited))
          return true;
      }

      return false;
    }
  }

  for(ast_t* child = ast_child(node); child != NULL; child = ast_sibling(child))
  {
    if(constraint_has_synthesized_guard(child, visited))
      return true;
  }

  return false;
}

static bool has_synthesized_guard_constraint_rec(ast_t* def,
  astlist_t** visited)
{
  if((def == NULL) || (ast_id(def) != TK_TYPEPARAM))
    return false;

  if(has_direct_synthesized_guard(def))
    return true;

  if((typeparam_origin(def) != NULL) || typeparam_is_temporary(def))
    return false;

  if(astlist_find(*visited, def) != NULL)
    return false;

  *visited = astlist_push(*visited, def);
  return constraint_has_synthesized_guard(ast_childidx(def, 1), visited);
}

static bool has_synthesized_guard_constraint(ast_t* def)
{
  astlist_t* visited = NULL;
  bool found = has_synthesized_guard_constraint_rec(def, &visited);
  astlist_free(visited);
  return found;
}

static token_id typeparam_default_start_cap(ast_t* ref, ast_t* def)
{
  ast_t* probe = ast_from(ref, TK_TYPEPARAMREF);
  ast_append(probe, ast_dup(ast_child(ref)));
  ast_append(probe, ast_from(ref, TK_NONE));
  ast_append(probe, ast_from(ref, TK_NONE));
  ast_setdata(probe, def);
  typeparam_set_cap(probe);
  token_id default_cap = type_start_cap(probe);
  ast_free_unattached(probe);
  return default_cap;
}

bool viewpoint_typeparam_has_absorbed_star_alias(ast_t* ref)
{
  if((ref == NULL) || (ast_id(ref) != TK_TYPEPARAMREF))
    return false;

  if(cap_series_has_conversion(ref) ||
    ast_checkflag(ast_childidx(ref, 1), AST_FLAG_WRITTEN_CAP))
    return false;

  ast_t* def = (ast_t*)ast_data(ref);

  if((def == NULL) || (ast_id(def) != TK_TYPEPARAM))
    return false;

  token_id orig_start = type_start_cap(ref);
  token_id orig_start_eph = cap_series_empty(ref) ?
    type_eph(ref) : type_start_eph(ref);

  if(orig_start_eph == TK_EPHEMERAL)
    return false;

  token_id default_cap = typeparam_default_start_cap(ref, def);
  return is_cap_star(default_cap) &&
    (orig_start == cap_star_plain(default_cap));
}

static void rebind_typeparamref(ast_t* ref, ast_t* def)
{
  pony_assert((ref != NULL) && (ast_id(ref) == TK_TYPEPARAMREF));
  pony_assert((def != NULL) && (ast_id(def) == TK_TYPEPARAM));

  ast_t* old_def = (ast_t*)ast_data(ref);

  if(old_def == def)
    return;

  // A narrowing gives a reference its capability too. Explicitly written
  // capabilities (including capability sets) and case-split capabilities stay.
  bool has_conv = cap_series_has_conversion(ref);
  bool can_rebind_cap = !type_starts_with_pending_capset(ref) &&
    (!ast_checkflag(ast_childidx(ref, 1), AST_FLAG_WRITTEN_CAP) || has_conv);
  bool rebind_cap = false;
  bool absorbed_star_alias = false;

  if(can_rebind_cap)
  {
    token_id orig_start = type_start_cap(ref);

    if(old_def == NULL)
    {
      rebind_cap = orig_start == TK_NONE;
    } else if(viewpoint_typeparam_has_absorbed_star_alias(ref)) {
      rebind_cap = true;
      absorbed_star_alias = true;
    } else {
      token_id default_cap = typeparam_default_start_cap(ref, old_def);

      if((orig_start == default_cap) ||
        (is_cap_star(default_cap) &&
          (orig_start == cap_star_plain(default_cap))))
        rebind_cap = true;
    }
  }

  ast_setdata(ref, def);

  if(!rebind_cap)
    return;

  if(cap_series_empty(ref))
  {
    token_id orig_eph = type_eph(ref);
    type_set_eph(ref, TK_NONE);
    typeparam_set_cap(ref);

    if(absorbed_star_alias &&
      (is_cap_star(type_cap(ref)) || cap_tracks_eph(type_cap(ref))))
      type_change_eph(ref, CAP_EPH_ALIAS, ref);

    if((orig_eph != TK_NONE) &&
      (is_cap_star(type_cap(ref)) || cap_tracks_eph(type_cap(ref))))
      type_change_eph(ref, cap_eph_op(orig_eph), ref);
  } else if(absorbed_star_alias) {
    ast_t* rebuilt = ast_from(ref, TK_TYPEPARAMREF);
    ast_append(rebuilt, ast_dup(ast_child(ref)));
    ast_append(rebuilt, ast_from(ref, TK_NONE));
    ast_append(rebuilt, ast_from(ref, TK_NONE));
    ast_setdata(rebuilt, def);
    typeparam_set_cap(rebuilt);

    if(is_cap_star(type_cap(rebuilt)) || cap_tracks_eph(type_cap(rebuilt)))
      type_change_eph(rebuilt, CAP_EPH_ALIAS, rebuilt);

    if(cap_series_append(rebuilt, ref))
    {
      ast_t* old_cap = ast_childidx(ref, 1);
      bool written = ast_checkflag(old_cap, AST_FLAG_WRITTEN_CAP);
      ast_t* new_cap = ast_dup(ast_childidx(rebuilt, 1));

      if(written)
        ast_setflag(new_cap, AST_FLAG_WRITTEN_CAP);

      ast_replace(&old_cap, new_cap);
      ast_t* old_eph = ast_childidx(ref, 2);
      ast_replace(&old_eph, ast_dup(ast_childidx(rebuilt, 2)));
    } else {
      typeparam_set_cap(ref);
    }

    ast_free_unattached(rebuilt);
  } else {
    typeparam_set_cap(ref);
  }
}

void viewpoint_rebind_typeparamref(ast_t* ref, ast_t* def)
{
  rebind_typeparamref(ref, def);
}

static ast_t* declared_typeparam_def(ast_t* def)
{
  if(def == NULL)
    return NULL;

  ast_t* decl = (typeparam_origin(def) != NULL) ?
    unwrap_narrowed_typeparam(def) : def;

  if(decl != NULL)
    decl = typeparam_is_temporary(decl) ? decl : typeparam_root(decl);

  return decl;
}

ast_t* viewpoint_declared_typeparam_def(ast_t* def)
{
  return declared_typeparam_def(def);
}

static ast_t* declared_typeparamref(ast_t* ref)
{
  pony_assert((ref != NULL) && (ast_id(ref) == TK_TYPEPARAMREF));
  ast_t* def = (ast_t*)ast_data(ref);
  ast_t* decl = declared_typeparam_def(def);

  if((decl == NULL) || (decl == def))
    return ref;

  ast_t* copy = ast_dup(ref);
  rebind_typeparamref(copy, decl);
  return copy;
}

typedef struct decl_tp_entry_t
{
  ast_t* decl_def;
  ast_t* orig_def;
  ast_t* synth_src;
  bool has_orig;
  bool ambiguous;
} decl_tp_entry_t;

#define DECL_TP_MAP_INLINE 8

typedef struct decl_tp_map_t
{
  decl_tp_entry_t inline_entries[DECL_TP_MAP_INLINE];
  decl_tp_entry_t* entries;
  size_t count;
  size_t capacity;
  astlist_t* synth_defs;
} decl_tp_map_t;

static void decl_tp_map_init(decl_tp_map_t* map)
{
  map->entries = map->inline_entries;
  map->count = 0;
  map->capacity = DECL_TP_MAP_INLINE;
  map->synth_defs = NULL;
}

static void decl_tp_map_free(decl_tp_map_t* map)
{
  if(map->entries != map->inline_entries)
    ponyint_pool_free_size(map->capacity * sizeof(decl_tp_entry_t),
      map->entries);

  for(astlist_t* p = map->synth_defs; p != NULL; p = astlist_next(p))
    ast_free_unattached(astlist_data(p));

  astlist_free(map->synth_defs);
}

static void decl_tp_map_add(decl_tp_map_t* map, ast_t* decl_def,
  ast_t* orig_def, ast_t* synth_src, bool record_orig)
{
  for(size_t i = 0; i < map->count; i++)
  {
    if(map->entries[i].decl_def == decl_def)
    {
      if(record_orig)
      {
        if(!map->entries[i].has_orig)
        {
          map->entries[i].orig_def = orig_def;
          map->entries[i].has_orig = true;
        } else if(map->entries[i].orig_def != orig_def) {
          map->entries[i].ambiguous = true;
        }
      }

      return;
    }
  }

  if(map->count == map->capacity)
  {
    size_t new_cap = map->capacity * 2;
    decl_tp_entry_t* next = (decl_tp_entry_t*)ponyint_pool_alloc_size(
      new_cap * sizeof(decl_tp_entry_t));
    memcpy(next, map->entries, map->count * sizeof(decl_tp_entry_t));

    if(map->entries != map->inline_entries)
      ponyint_pool_free_size(map->capacity * sizeof(decl_tp_entry_t),
        map->entries);

    map->entries = next;
    map->capacity = new_cap;
  }

  map->entries[map->count].decl_def = decl_def;
  map->entries[map->count].orig_def = record_orig ? orig_def : NULL;
  map->entries[map->count].synth_src = synth_src;
  map->entries[map->count].has_orig = record_orig;
  map->entries[map->count].ambiguous = false;
  map->count++;
}

static ast_t* decl_tp_map_find(const decl_tp_map_t* map, ast_t* decl_def,
  bool temps_only)
{
  for(size_t i = 0; i < map->count; i++)
  {
    if(map->entries[i].decl_def == decl_def)
    {
      if(temps_only && (map->entries[i].synth_src == NULL))
        return NULL;

      if(map->entries[i].has_orig && !map->entries[i].ambiguous)
        return map->entries[i].orig_def;

      // Restore synth_src so a returned AST never points to a temporary
      // un-narrowed TK_TYPEPARAM freed by decl_tp_map_free.
      return map->entries[i].synth_src;
    }
  }

  return NULL;
}

static ast_t* decl_tp_map_synth_unwrapped(decl_tp_map_t* map, ast_t* def);

static void rewrite_synth_constraint_refs(ast_t* node, ast_t* owner_def,
  bool match_siblings, decl_tp_map_t* map)
{
  if(node == NULL)
    return;

  if(ast_id(node) == TK_TYPEPARAMREF)
  {
    ast_t* r_def = (ast_t*)ast_data(node);

    // An object literal's declared constraint comes from the enclosing scope;
    // match references to captured sibling parameters on the object literal
    // so unwrapped temps stay linked.
    if(match_siblings && (ast_parent(owner_def) != NULL) &&
      (ast_id(ast_parent(owner_def)) == TK_TYPEPARAMS) &&
      ((r_def == NULL) || (ast_parent(r_def) != ast_parent(owner_def))))
    {
      const char* name = ast_name(ast_child(node));

      for(ast_t* sib = ast_child(ast_parent(owner_def)); sib != NULL;
        sib = ast_sibling(sib))
      {
        if((ast_id(sib) == TK_TYPEPARAM) &&
          (ast_name(ast_child(sib)) == name))
        {
          r_def = sib;
          break;
        }
      }
    }

    if(has_synthesized_guard_constraint(r_def))
    {
      ast_t* r_temp = decl_tp_map_synth_unwrapped(map, r_def);

      if(r_temp != NULL)
        rebind_typeparamref(node, r_temp);
    } else if((r_def != NULL) && (r_def != (ast_t*)ast_data(node))) {
      rebind_typeparamref(node, r_def);
    }

    return;
  }

  if(ast_id(node) == TK_TYPEALIASREF)
  {
    ast_t* def = (ast_t*)ast_data(node);
    ast_t* typeargs = ast_childidx(node, 1);

    if((def != NULL) && (ast_id(def) == TK_TYPE) &&
      (typeargs != NULL) && (ast_id(typeargs) == TK_TYPEARGS))
    {
      size_t idx = 0;

      for(ast_t* arg = ast_child(typeargs); arg != NULL;
        arg = ast_sibling(arg), idx++)
      {
        if(typealias_param_paths(def, idx) != 0)
          rewrite_synth_constraint_refs(arg, owner_def, match_siblings, map);
      }

      return;
    }
  }

  for(ast_t* child = ast_child(node); child != NULL; child = ast_sibling(child))
    rewrite_synth_constraint_refs(child, owner_def, match_siblings, map);
}

// Return a map-owned temporary TK_TYPEPARAM without direct or transitive
// synthesized guard narrowings, reusing an existing entry for `def` if present.
static ast_t* decl_tp_map_synth_unwrapped(decl_tp_map_t* map, ast_t* def)
{
  if(!has_synthesized_guard_constraint(def))
    return NULL;

  for(size_t i = 0; i < map->count; i++)
  {
    if(map->entries[i].synth_src == def)
      return map->entries[i].decl_def;
  }

  bool direct = has_direct_synthesized_guard(def);
  ast_t* decl_con = direct ?
    typeparam_declared_constraint(def) : ast_childidx(def, 1);
  ast_t* temp = ast_from(def, TK_TYPEPARAM);

  if(ast_checkflag(def, AST_FLAG_THIS_NEVER_REF))
    ast_setflag(temp, AST_FLAG_THIS_NEVER_REF);

  ast_append(temp, ast_dup(ast_child(def)));
  ast_t* con_copy = (decl_con != NULL) ?
    ast_dup(decl_con) : ast_from(def, TK_NONE);
  ast_clearflag(con_copy, AST_FLAG_SYNTHESIZED);
  ast_append(temp, con_copy);
  ast_append(temp, ast_from(def, TK_NONE));
  map->synth_defs = astlist_push(map->synth_defs, temp);
  decl_tp_map_add(map, temp, NULL, def, false);
  rewrite_synth_constraint_refs(ast_childidx(temp, 1), def, direct, map);
  return temp;
}

static void rewrite_declared_typeparams(ast_t** nodep, decl_tp_map_t* map,
  viewpoint_typeparam_filter_t filter, void* filter_env)
{
  ast_t* node = *nodep;

  if(node == NULL)
    return;

  if(ast_id(node) == TK_TYPEPARAMREF)
  {
    ast_t* orig_def = (ast_t*)ast_data(node);

    if(orig_def == NULL)
      return;

    ast_t* decl_def = declared_typeparam_def(orig_def);

    if(decl_def == NULL)
      decl_def = orig_def;

    bool needs_synth = has_synthesized_guard_constraint(decl_def);

    if((decl_def == orig_def) && !needs_synth)
    {
      decl_tp_map_add(map, orig_def, orig_def, NULL, true);
      return;
    }

    if((filter != NULL) && !filter(node, filter_env))
      return;

    ast_t* synth_src = NULL;
    ast_t* target_def = decl_def;

    if(needs_synth)
    {
      ast_t* temp = decl_tp_map_synth_unwrapped(map, decl_def);

      if(temp != NULL)
      {
        synth_src = decl_def;
        target_def = temp;
      }
    }

    decl_tp_map_add(map, target_def, orig_def, synth_src, true);

    if(target_def != orig_def)
    {
      ast_t* decl_ref = ast_dup(node);
      rebind_typeparamref(decl_ref, target_def);
      ast_replace(nodep, decl_ref);
    }

    return;
  }

  if(ast_id(node) == TK_TYPEALIASREF)
  {
    ast_t* def = (ast_t*)ast_data(node);
    ast_t* typeargs = ast_childidx(node, 1);

    if((def != NULL) && (ast_id(def) == TK_TYPE) &&
      (typeargs != NULL) && (ast_id(typeargs) == TK_TYPEARGS))
    {
      ast_t* arg = ast_child(typeargs);
      size_t idx = 0;

      while(arg != NULL)
      {
        ast_t* next = ast_sibling(arg);

        if(typealias_param_paths(def, idx) != 0)
          rewrite_declared_typeparams(&arg, map, filter, filter_env);

        arg = next;
        idx++;
      }
    }

    return;
  }

  ast_t* child = ast_child(node);

  while(child != NULL)
  {
    ast_t* next = ast_sibling(child);
    rewrite_declared_typeparams(&child, map, filter, filter_env);
    child = next;
  }
}

static void restore_narrowed_typeparams(ast_t* node, const decl_tp_map_t* map,
  bool temps_only)
{
  if((node == NULL) || (map->count == 0))
    return;

  if(ast_id(node) == TK_TYPEPARAMREF)
  {
    ast_t* orig_def = decl_tp_map_find(map, (ast_t*)ast_data(node),
      temps_only);

    if((orig_def != NULL) && (orig_def != (ast_t*)ast_data(node)))
      rebind_typeparamref(node, orig_def);

    return;
  }

  if(ast_id(node) == TK_TYPEALIASREF)
  {
    ast_t* def = (ast_t*)ast_data(node);
    ast_t* typeargs = ast_childidx(node, 1);

    if((def != NULL) && (ast_id(def) == TK_TYPE) &&
      (typeargs != NULL) && (ast_id(typeargs) == TK_TYPEARGS))
    {
      size_t idx = 0;

      for(ast_t* arg = ast_child(typeargs); arg != NULL;
        arg = ast_sibling(arg), idx++)
      {
        bool arg_temps_only = temps_only ||
          (typealias_param_paths(def, idx) == 0);
        restore_narrowed_typeparams(arg, map, arg_temps_only);
      }

      return;
    }
  }

  for(ast_t* child = ast_child(node); child != NULL; child = ast_sibling(child))
    restore_narrowed_typeparams(child, map, temps_only);
}

ast_t* viewpoint_decl_map_orig(const viewpoint_decl_map_t* map, ast_t* def)
{
  if((map == NULL) || (def == NULL))
    return def;

  ast_t* orig = decl_tp_map_find(map, def, false);
  return (orig != NULL) ? orig : def;
}

typedef struct viewpoint_decl_plain_env_t
{
  viewpoint_declared_type_t fn;
  void* fn_env;
} viewpoint_decl_plain_env_t;

static ast_t* viewpoint_decl_plain_cb(ast_t* decl_type,
  const viewpoint_decl_map_t* map, void* env)
{
  (void)map;
  viewpoint_decl_plain_env_t* p = (viewpoint_decl_plain_env_t*)env;
  return p->fn(decl_type, p->fn_env);
}

ast_t* viewpoint_with_declared_typeparams_ex(ast_t* type,
  viewpoint_typeparam_filter_t filter, void* filter_env,
  viewpoint_declared_type_ex_t fn, void* fn_env)
{
  if((type == NULL) || (fn == NULL))
    return NULL;

  decl_tp_map_t map;
  decl_tp_map_init(&map);
  subtype_temp_typeparam_enter();
  ast_t* decl_copy = ast_dup(type);
  ast_set_scope(decl_copy, ast_scope_parent(type));
  rewrite_declared_typeparams(&decl_copy, &map, filter, filter_env);

  ast_t* res = fn(decl_copy, &map, fn_env);

  if(res != NULL)
  {
    ast_set_scope(res, ast_scope_parent(type));
    restore_narrowed_typeparams(res, &map, false);
  }

  if(res != decl_copy)
    ast_free_unattached(decl_copy);

  subtype_temp_typeparam_leave();
  decl_tp_map_free(&map);
  return res;
}

ast_t* viewpoint_with_declared_typeparams(ast_t* type,
  viewpoint_typeparam_filter_t filter, void* filter_env,
  viewpoint_declared_type_t fn, void* fn_env)
{
  if(fn == NULL)
    return NULL;

  viewpoint_decl_plain_env_t env = {fn, fn_env};
  return viewpoint_with_declared_typeparams_ex(type, filter, filter_env,
    viewpoint_decl_plain_cb, &env);
}

typedef struct tuple_decl_env_t
{
  pass_opt_t* opt;
  bool can_be_tuple;
} tuple_decl_env_t;

static ast_t* tuple_decl_cb(ast_t* decl_type, void* env)
{
  tuple_decl_env_t* tc = (tuple_decl_env_t*)env;
  tc->can_be_tuple = type_can_be_tuple(decl_type, tc->opt);
  return NULL;
}

bool type_can_be_tuple_declared(ast_t* type, pass_opt_t* opt)
{
  tuple_decl_env_t tc = { opt, false };
  viewpoint_with_declared_typeparams(type, NULL, NULL, tuple_decl_cb, &tc);
  return tc.can_be_tuple;
}

typedef struct open_ref_env_t
{
  bool with_this;
  bool found;
} open_ref_env_t;

static bool type_has_open_ref_rec(ast_t* type, open_ref_env_t* env);

static void type_has_open_ref_ctx(ast_t** typep, void* raw_env)
{
  open_ref_env_t* env = (open_ref_env_t*)raw_env;

  if(!env->found && type_has_open_ref_rec(*typep, env))
    env->found = true;
}

static bool type_has_open_ref_rec(ast_t* type, open_ref_env_t* env)
{
  if(type == NULL)
    return false;

  if((ast_id(type) == TK_TYPEPARAMREF) ||
    (env->with_this && (ast_id(type) == TK_THISTYPE)))
    return true;

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if(type_has_open_ref_rec(child, env))
      return true;
  }

  if((ast_id(type) == TK_ARROW) && (ast_arrow_view_ctx(type) != NULL))
  {
    viewpoint_ctx_each_type(type, type_has_open_ref_ctx, env);
    return env->found;
  }

  return false;
}

bool type_has_open_ref(ast_t* type, bool with_this)
{
  open_ref_env_t env = { with_this, false };
  return type_has_open_ref_rec(type, &env);
}

#define CAP_MEMO_BIT_OK ((uintptr_t)1 << 0)
#define CAP_MEMO_ACTIVE ((uintptr_t)1 << 1)
#define CAP_MEMO_PAIR_SHIFT 2

static int cap_token_index(token_id cap)
{
  switch(cap)
  {
    case TK_ISO: return 0;
    case TK_TRN: return 1;
    case TK_REF: return 2;
    case TK_VAL: return 3;
    case TK_BOX: return 4;
    case TK_TAG: return 5;
    default: return -1;
  }
}

static int eph_token_index(token_id eph)
{
  switch(eph)
  {
    case TK_NONE: return 0;
    case TK_EPHEMERAL: return 1;
    case TK_ALIASED: return 2;
    default: return -1;
  }
}

static bool encode_cap_pairs(const token_id* caps, const token_id* ephs,
  int count, uintptr_t* bits)
{
  uintptr_t mask = CAP_MEMO_BIT_OK;

  for(int i = 0; i < count; i++)
  {
    int ci = cap_token_index(caps[i]);
    int ei = eph_token_index(ephs[i]);

    if((ci < 0) || (ei < 0))
      return false;

    mask |= (uintptr_t)1 << (CAP_MEMO_PAIR_SHIFT + (ci * 3) + ei);
  }

  *bits = mask;
  return true;
}

static bool decode_cap_pairs(uintptr_t bits, token_id* caps, token_id* ephs,
  int* count)
{
  if((bits & CAP_MEMO_BIT_OK) == 0)
    return false;

  static const token_id cap_tokens[6] =
    {TK_ISO, TK_TRN, TK_REF, TK_VAL, TK_BOX, TK_TAG};
  static const token_id eph_tokens[3] =
    {TK_NONE, TK_EPHEMERAL, TK_ALIASED};

  for(int ci = 0; ci < 6; ci++)
  {
    for(int ei = 0; ei < 3; ei++)
    {
      uintptr_t bit = (uintptr_t)1 << (CAP_MEMO_PAIR_SHIFT + (ci * 3) + ei);

      if(((bits & bit) != 0) &&
        !add_cap_pair(cap_tokens[ci], eph_tokens[ei], caps, ephs, count))
        return false;
    }
  }

  return true;
}

static int possible_caps_this_slot(token_id cap, token_id initial)
{
  if(cap == initial)
    return 0;

  if(cap == TK_REF)
    return 1;

  if(cap == TK_VAL)
    return 2;

  if(cap == TK_BOX)
    return 3;

  return -1;
}

static void possible_caps_cache_init_slots(possible_caps_cache_t* cache)
{
  if(!cache->used)
  {
    memset(cache->slots, 0, sizeof(cache->slots));
    memset(cache->dispatch_slots, 0, sizeof(cache->dispatch_slots));
    cache->used = true;
  }
}

static alias_memo_t** possible_caps_cache_slot(possible_caps_cache_t* cache,
  this_caps_t this_caps, bool with_mods)
{
  if(cache == NULL)
    return NULL;

  int own_slot = possible_caps_this_slot(this_caps.cap[THIS_BINDING_OWN],
    cache->initial_this_cap);
  int enc_slot = possible_caps_this_slot(
    this_caps.cap[THIS_BINDING_ENCLOSING], cache->initial_this_cap);

  if((own_slot < 0) || (enc_slot < 0))
    return NULL;

  possible_caps_cache_init_slots(cache);
  return &cache->slots[with_mods ? 1 : 0][own_slot][enc_slot];
}

static cap_dispatch_memo_t* dispatch_this_cache_slot(
  possible_caps_cache_t* cache, this_caps_t this_caps, cap_dispatch_pos_t pos)
{
  if(cache == NULL)
    return NULL;

  int own_slot = possible_caps_this_slot(this_caps.cap[THIS_BINDING_OWN],
    cache->initial_this_cap);
  int enc_slot = possible_caps_this_slot(
    this_caps.cap[THIS_BINDING_ENCLOSING], cache->initial_this_cap);

  if((own_slot < 0) || (enc_slot < 0))
    return NULL;

  possible_caps_cache_init_slots(cache);
  return &cache->dispatch_slots[pos][own_slot][enc_slot];
}

bool viewpoint_typeparam_can_be_union(ast_t* ref, bool declared_only)
{
  if((ref == NULL) || (ast_id(ref) != TK_TYPEPARAMREF))
    return false;

  if(ast_is_enclosing_this(ref))
    return false;

  ast_t* def = (ast_t*)ast_data(ref);

  if(declared_only && (def != NULL))
  {
    ast_t* decl = declared_typeparam_def(def);

    if(decl != NULL)
      def = decl;
  }

  if((def == NULL) || (ast_id(def) != TK_TYPEPARAM))
    return true;

  return !is_constructable(def);
}

static bool typeparam_can_be_union(ast_t* ref, possible_caps_mode_t mode)
{
  return viewpoint_typeparam_can_be_union(ref,
    (mode == POSSIBLE_CAPS_DECLARED) ||
    (mode == POSSIBLE_CAPS_DECLARED_SIMPLIFY));
}

static ast_t* find_shared_constructable_ref(ast_t* union_type,
  possible_caps_mode_t mode)
{
  astlist_t* seen_once = NULL;
  ast_t* shared = NULL;

  for(ast_t* c = ast_child(union_type); (c != NULL) && (shared == NULL);
    c = ast_sibling(c))
  {
    astlist_t* child_refs = NULL;
    find_cap_refs(c, &child_refs);

    for(astlist_t* p = child_refs; p != NULL; p = astlist_next(p))
    {
      ast_t* ref = astlist_data(p);

      if(!is_cap_set(type_start_cap(ref)) || typeparam_can_be_union(ref, mode))
        continue;

      if(ref_list_contains_same(seen_once, ref))
      {
        shared = ref;
        break;
      }

      seen_once = astlist_push(seen_once, ref);
    }

    astlist_free(child_refs);
  }

  astlist_free(seen_once);
  return shared;
}

typedef struct vp_dispatch_ctx_t
{
  this_caps_t this_caps;
  possible_caps_mode_t mode;
  const viewpoint_case_t* vcase;
  int* split_budget;
  possible_caps_cache_t* cache;
  uint8_t no_this_mask;
  pass_opt_t* opt;
} vp_dispatch_ctx_t;

static cap_dispatch_status_t vp_dispatch_leaf_caps(ast_t* node, token_id* caps,
  token_id* ephs, int* count, void* ctx)
{
  vp_dispatch_ctx_t* vp = (vp_dispatch_ctx_t*)ctx;
  cap_dispatch_status_t status = possible_caps_rec(node, vp->this_caps, NULL,
    true, vp->mode, vp->vcase, caps, ephs, count, vp->split_budget, vp->cache,
    vp->opt);

  // An empty list can mean that every capability was unreadable and left out.
  if((status == CAP_DISPATCH_OK) && (*count == 0) &&
    (vp->mode == POSSIBLE_CAPS_SKIP_UNREADABLE))
    return CAP_DISPATCH_UNREADABLE;

  return status;
}

static bool vp_dispatch_tp_can_be_union(ast_t* ref, void* ctx)
{
  vp_dispatch_ctx_t* vp = (vp_dispatch_ctx_t*)ctx;
  return typeparam_can_be_union(ref, vp->mode);
}

static bool vp_dispatch_can_be_tuple(ast_t* recv, void* ctx)
{
  vp_dispatch_ctx_t* vp = (vp_dispatch_ctx_t*)ctx;
  return type_can_be_tuple(recv, vp->opt);
}

static cap_dispatch_memo_t* vp_dispatch_memo_slot(cap_dispatch_pos_t pos,
  void* ctx)
{
  vp_dispatch_ctx_t* vp = (vp_dispatch_ctx_t*)ctx;
  return dispatch_this_cache_slot(vp->cache, vp->this_caps, pos);
}

static bool vp_dispatch_try_union_split(ast_t* union_node,
  cap_dispatch_pos_t pos, cap_dispatch_frame_t* active,
  cap_dispatch_status_t* status, cap_combos_t* out, void* ctx);

static cap_dispatch_ops_t vp_dispatch_ops(vp_dispatch_ctx_t* vp)
{
  cap_dispatch_ops_t ops = {
    vp_dispatch_leaf_caps,
    vp_dispatch_tp_can_be_union,
    vp_dispatch_can_be_tuple,
    vp_dispatch_try_union_split,
    vp_dispatch_memo_slot,
    NULL,

    // No cycle can be found below vp_dispatch_leaf_caps. A cycle of aliases goes
    // through a type argument, and type arguments aren't evaluated.
    NULL,
    vp->mode == POSSIBLE_CAPS_SKIP_UNREADABLE,
    true,
    vp
  };
  return ops;
}

// Evaluates one alternative of a union, and adds what it found to `status` and
// `out`.
static void vp_dispatch_alternative(ast_t* union_node, cap_dispatch_pos_t pos,
  cap_dispatch_frame_t* active, vp_dispatch_ctx_t* vp,
  cap_dispatch_status_t* status, cap_combos_t* out)
{
  cap_dispatch_ops_t ops = vp_dispatch_ops(vp);
  cap_combos_t combos;
  cap_dispatch_status_t s = cap_dispatch_combos(union_node, pos, &ops, active,
    &combos);

  if(s == CAP_DISPATCH_OK)
    cap_combos_merge(out, &combos);

  *status = either_alternative(*status, s, vp->mode);
}

static bool vp_dispatch_try_union_split(ast_t* union_node,
  cap_dispatch_pos_t pos, cap_dispatch_frame_t* active,
  cap_dispatch_status_t* status, cap_combos_t* out, void* ctx)
{
  vp_dispatch_ctx_t* vp = (vp_dispatch_ctx_t*)ctx;
  vp_dispatch_ctx_t sub_vp = *vp;
  uint8_t want_this = 0;
  *status = CAP_DISPATCH_CYCLE;

  if((vp->this_caps.cap[THIS_BINDING_OWN] == TK_CAP_READ) &&
    ((vp->no_this_mask & THIS_MASK_OWN) == 0))
    want_this |= THIS_MASK_OWN;

  if((vp->this_caps.cap[THIS_BINDING_ENCLOSING] == TK_CAP_READ) &&
    ((vp->no_this_mask & THIS_MASK_ENCLOSING) == 0))
    want_this |= THIS_MASK_ENCLOSING;

  if(want_this != 0)
  {
    alias_memo_t* seen = NULL;
    uint8_t tmask = type_contains_thistype_seen(union_node, want_this, &seen);
    alias_memo_free(seen);
    sub_vp.no_this_mask |= (uint8_t)(want_this & ~tmask);

    for(int b = 0; b < THIS_BINDING_COUNT; b++)
    {
      uint8_t bit = (b == THIS_BINDING_OWN) ?
        THIS_MASK_OWN : THIS_MASK_ENCLOSING;

      if(((tmask & bit) == 0) || (vp->this_caps.cap[b] != TK_CAP_READ))
        continue;

      bool enc = (b == THIS_BINDING_ENCLOSING);
      bool skip_ref = (vp->mode != POSSIBLE_CAPS_DECLARED) &&
        (vp->mode != POSSIBLE_CAPS_WRITTEN) &&
        !viewpoint_this_binding_can_be_ref(enc, vp->opt);
      static const token_id tcaps[3] = { TK_REF, TK_VAL, TK_BOX };

      for(int i = 0; i < 3; i++)
      {
        if(skip_ref && (tcaps[i] == TK_REF))
          continue;

        sub_vp.this_caps.cap[b] = tcaps[i];
        vp_dispatch_alternative(union_node, pos, active, &sub_vp, status, out);

        if(*status == CAP_DISPATCH_UNKNOWN)
          break;
      }

      return true;
    }
  }

  // The union has no `this` that can be split. Then neither has any union in it,
  // so they don't need to be searched.
  if(sub_vp.no_this_mask != vp->no_this_mask)
  {
    vp_dispatch_alternative(union_node, pos, active, &sub_vp, status, out);
    return true;
  }

  if((vp->mode == POSSIBLE_CAPS_WRITTEN) || (*vp->split_budget <= 0))
    return false;

  ast_t* shared_ref = find_shared_constructable_ref(union_node, vp->mode);

  if(shared_ref == NULL)
    return false;

  cap_member_t members[CAP_MEMBERS_MAX];
  int m_count = cap_members(type_start_cap(shared_ref), TK_NONE, members);
  bool declared_only = (vp->mode == POSSIBLE_CAPS_DECLARED) ||
    (vp->mode == POSSIBLE_CAPS_DECLARED_SIMPLIFY);
  m_count = keep_allowed_caps(shared_ref, members, m_count, declared_only);

  if((m_count <= 1) || (m_count > *vp->split_budget))
    return false;

  *vp->split_budget -= m_count;
  bool skip_never_ref = (vp->mode != POSSIBLE_CAPS_DECLARED) &&
    is_this_never_ref(shared_ref, vp->opt);

  for(int i = 0; i < m_count; i++)
  {
    if(skip_never_ref && (members[i].cap == TK_REF))
      continue;

    ast_t* sub_u = replace_typeparam(union_node, shared_ref, vp->opt,
      members[i]);
    vp_dispatch_alternative(sub_u, pos, active, &sub_vp, status, out);
    ast_free_unattached(sub_u);

    if(*status == CAP_DISPATCH_UNKNOWN)
      break;
  }

  return true;
}

static cap_dispatch_status_t dispatch_this_possible_caps(ast_t* recv,
  bool kept, this_caps_t this_caps, possible_caps_mode_t mode,
  const viewpoint_case_t* vcase, token_id* caps, token_id* ephs, int* count,
  int* split_budget, possible_caps_cache_t* cache, pass_opt_t* opt)
{
  ast_t* work_recv = ((mode == POSSIBLE_CAPS_DECLARED) ||
    (mode == POSSIBLE_CAPS_WRITTEN)) ? type_with_declared_refs(recv) : recv;

  uint8_t mask = CAP_DISPATCH_MASK_NONE;
  vp_dispatch_ctx_t vp = {
    this_caps, mode, vcase, split_budget, cache, 0, opt
  };
  cap_dispatch_ops_t ops = vp_dispatch_ops(&vp);
  cap_dispatch_status_t status = cap_dispatch_mask_eval(work_recv, kept, &ops,
    &mask);

  if(work_recv != recv)
    ast_free_unattached(work_recv);

  if((status == CAP_DISPATCH_UNREADABLE) || (status == CAP_DISPATCH_UNDEFINED))
    return status;

  // The caller can add the capabilities of other members to the same list. A
  // receiver that adds none would then go unnoticed, so its result is unknown.
  if(mask == CAP_DISPATCH_MASK_NONE)
    return CAP_DISPATCH_UNKNOWN;

  if((((mask & CAP_DISPATCH_MASK_REF) != 0) &&
    !add_cap_pair(TK_REF, TK_NONE, caps, ephs, count)) ||
    (((mask & CAP_DISPATCH_MASK_VAL) != 0) &&
    !add_cap_pair(TK_VAL, TK_NONE, caps, ephs, count)) ||
    (((mask & CAP_DISPATCH_MASK_BOX) != 0) &&
    !add_cap_pair(TK_BOX, TK_NONE, caps, ephs, count)))
    return CAP_DISPATCH_UNKNOWN;

  return CAP_DISPATCH_OK;
}

static cap_dispatch_status_t dispatch_this_possible_caps_mask_top(
  ast_t* recv, bool kept, possible_caps_mode_t mode, uint8_t* out_mask,
  pass_opt_t* opt)
{
  ast_t* work_recv = ((mode == POSSIBLE_CAPS_DECLARED) ||
    (mode == POSSIBLE_CAPS_DECLARED_SIMPLIFY) ||
    (mode == POSSIBLE_CAPS_WRITTEN)) ? type_with_declared_refs(recv) : recv;

  int split_budget = VIEWPOINT_POSSIBLE_CAPS_SPLIT_MAX;
  possible_caps_cache_t cache;
  cache.initial_this_cap = TK_CAP_READ;
  cache.used = false;
  this_caps_t this_caps = {{TK_CAP_READ, TK_CAP_READ}};
  vp_dispatch_ctx_t vp = {
    this_caps, mode, NULL, &split_budget, &cache, 0, opt
  };
  cap_dispatch_ops_t ops = vp_dispatch_ops(&vp);
  cap_dispatch_status_t status = cap_dispatch_mask_eval(work_recv, kept, &ops,
    out_mask);
  possible_caps_cache_free(&cache);

  if(work_recv != recv)
    ast_free_unattached(work_recv);

  return status;
}

// Lists the capabilities that `type` can have, or returns CAP_DISPATCH_UNKNOWN,
// CAP_DISPATCH_UNREADABLE or CAP_DISPATCH_UNDEFINED. The list can include
// capabilities that don't occur. If `start` isn't NULL, the target of `type`
// starts from it rather than from each capability that its start can stand for.
static cap_dispatch_status_t possible_caps_rec(ast_t* type,
  this_caps_t this_caps, const cap_member_t* start, bool with_mods,
  possible_caps_mode_t mode, const viewpoint_case_t* vcase, token_id* caps,
  token_id* ephs, int* count, int* split_budget,
  possible_caps_cache_t* cache, pass_opt_t* opt)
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
      return add_cap_pair(ast_id(type), ast_bare_cap_eph(type), caps, ephs,
        count) ? CAP_DISPATCH_OK : CAP_DISPATCH_UNKNOWN;

    case TK_THISTYPE:
    {
      bool enc = thistype_is_enclosing(type);
      this_binding_t binding = enc ? THIS_BINDING_ENCLOSING : THIS_BINDING_OWN;
      token_id tc = this_caps.cap[binding];
      int n = cap_members(tc, TK_NONE, members);
      bool skip_ref = (tc == TK_CAP_READ) &&
        (mode != POSSIBLE_CAPS_DECLARED) && (mode != POSSIBLE_CAPS_WRITTEN) &&
        !viewpoint_this_binding_can_be_ref(enc, opt);

      for(int i = 0; i < n; i++)
      {
        if(skip_ref && (members[i].cap == TK_REF))
          continue;

        if(!add_cap_pair(members[i].cap, members[i].eph, caps, ephs, count))
          return CAP_DISPATCH_UNKNOWN;
      }

      return CAP_DISPATCH_OK;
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
          return CAP_DISPATCH_UNKNOWN;

        for(int i = 0; i < s_count; i++)
        {
          if(!add_cap_pair(s_caps[i], s_ephs[i], caps, ephs, count))
            return CAP_DISPATCH_UNKNOWN;
        }

        return CAP_DISPATCH_OK;
      }

      if((ast_id(type) == TK_TYPEPARAMREF) &&
        type_starts_with_pending_capset(type))
      {
        cap_member_t members[CAP_MEMBERS_MAX];
        int n = 0;

        if(!cap_typeparam_possible_caps(type, members, &n))
          return CAP_DISPATCH_UNKNOWN;

        for(int i = 0; i < n; i++)
        {
          if(!add_cap_pair(members[i].cap, members[i].eph, caps, ephs, count))
            return CAP_DISPATCH_UNKNOWN;
        }

        return CAP_DISPATCH_OK;
      }

      if((mode != POSSIBLE_CAPS_WRITTEN) && (ast_id(type) == TK_TYPEPARAMREF))
      {
        // Each `!` and `^` on the reference applies to a capability that it can
        // start from.
        bool declared_only = (mode == POSSIBLE_CAPS_DECLARED) ||
          (mode == POSSIBLE_CAPS_DECLARED_SIMPLIFY);
        ast_t* orig_def = (ast_t*)ast_data(type);
        ast_t* decl_def = declared_only ?
          declared_typeparam_def(orig_def) : orig_def;

        if(decl_def == NULL)
          decl_def = orig_def;

        bool needs_synth = declared_only &&
          has_synthesized_guard_constraint(decl_def);
        ast_t* ref = type;

        if(declared_only && !needs_synth)
          ref = declared_typeparamref(type);

        // The flatten pass asks before the reference has its capability.
        if(!needs_synth && (type_start_cap(ref) == TK_NONE))
        {
          if(ref == type)
            ref = ast_dup(type);

          typeparam_set_cap(ref);
        }

        cap_member_t starts[CAP_MEMBERS_MAX];
        int start_count = 0;
        token_id start_eph = TK_NONE;

        if(needs_synth)
        {
          decl_tp_map_t map;
          decl_tp_map_init(&map);
          subtype_temp_typeparam_enter();
          ast_t* temp = decl_tp_map_synth_unwrapped(&map, decl_def);
          ref = ast_dup(type);

          if(type_start_cap(ref) == TK_NONE)
            typeparam_set_cap(ref);

          rebind_typeparamref(ref, temp);
          start_count = cap_members(type_start_cap(ref), TK_NONE, starts);
          start_count = keep_allowed_caps(ref, starts, start_count, true);
          start_eph = type_start_eph(ref);
          ast_setdata(ref, decl_def);
          subtype_temp_typeparam_leave();
          decl_tp_map_free(&map);
        } else {
          start_count = cap_members(type_start_cap(ref), TK_NONE, starts);
          start_count = keep_allowed_caps(ref, starts, start_count,
            declared_only);
          start_eph = type_start_eph(ref);
        }

        cap_dispatch_status_t status = CAP_DISPATCH_OK;
        bool skip_never_ref = (mode != POSSIBLE_CAPS_DECLARED) &&
          is_this_never_ref(type, opt);

        for(int i = 0; i < start_count; i++)
        {
          if((start_count > 1) && (starts[i].cap == TK_REF) && skip_never_ref)
            continue;

          if(starts[i].eph == TK_NONE)
            starts[i].eph = start_eph;

          status = possible_caps_rec(ref, this_caps, &starts[i], true, mode,
            vcase, caps, ephs, count, split_budget, cache, opt);

          if(status != CAP_DISPATCH_OK)
            break;
        }

        if(ref != type)
          ast_free_unattached(ref);

        return status;
      }

      if(cap_series_ends_in_view(type))
        return cap_series_possible_caps(type, caps, ephs, count, false) ?
          CAP_DISPATCH_OK : CAP_DISPATCH_UNKNOWN;

      int n = cap_members(type_cap(type), type_eph(type), members);

      for(int i = 0; i < n; i++)
      {
        if(!add_cap_pair(members[i].cap, members[i].eph, caps, ephs, count))
          return CAP_DISPATCH_UNKNOWN;
      }

      return CAP_DISPATCH_OK;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      cap_dispatch_status_t worst = CAP_DISPATCH_OK;

      for(ast_t* child = ast_child(type);
        (child != NULL) && (worst != CAP_DISPATCH_UNDEFINED);
        child = ast_sibling(child))
      {
        cap_dispatch_status_t status = possible_caps_rec(child, this_caps,
          start, true, mode, vcase, caps, ephs, count, split_budget, cache,
          opt);

        if(status > worst)
          worst = status;
      }

      return worst;
    }

    case TK_TYPEALIASREF:
    {
      alias_memo_t** slot = (start == NULL) ?
        possible_caps_cache_slot(cache, this_caps, with_mods) : NULL;

      if(slot != NULL)
      {
        const void* cached = NULL;

        if(alias_memo_get(*slot, type, &cached))
        {
          uintptr_t bits = (uintptr_t)cached;

          if(bits == CAP_MEMO_ACTIVE)
            return CAP_DISPATCH_UNKNOWN;

          if((bits & CAP_MEMO_BIT_OK) == 0)
            return (cap_dispatch_status_t)(bits >> CAP_MEMO_PAIR_SHIFT);

          return decode_cap_pairs(bits, caps, ephs, count) ?
            CAP_DISPATCH_OK : CAP_DISPATCH_UNKNOWN;
        }

        alias_memo_add(slot, type, (const void*)CAP_MEMO_ACTIVE);
        ast_t* unfolded = typealias_unfold_nested(type);
        cap_dispatch_status_t status = CAP_DISPATCH_UNKNOWN;
        token_id local_caps[CAP_SPLIT_MAX];
        token_id local_ephs[CAP_SPLIT_MAX];
        int local_count = 0;

        if(unfolded != NULL)
        {
          status = possible_caps_rec(unfolded, this_caps, NULL, with_mods,
            mode, vcase, local_caps, local_ephs, &local_count, split_budget,
            cache, opt);
          ast_free_unattached(unfolded);
        }

        uintptr_t bits = 0;

        if((status == CAP_DISPATCH_OK) &&
          !encode_cap_pairs(local_caps, local_ephs, local_count, &bits))
        {
          pony_assert(false);
          status = CAP_DISPATCH_UNKNOWN;
        }

        if(status != CAP_DISPATCH_OK)
          bits = (uintptr_t)status << CAP_MEMO_PAIR_SHIFT;

        alias_memo_put(*slot, type, (const void*)bits);

        if(status != CAP_DISPATCH_OK)
          return status;

        for(int i = 0; i < local_count; i++)
        {
          if(!add_cap_pair(local_caps[i], local_ephs[i], caps, ephs, count))
            return CAP_DISPATCH_UNKNOWN;
        }

        return CAP_DISPATCH_OK;
      }

      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return CAP_DISPATCH_UNKNOWN;

      cap_dispatch_status_t status = possible_caps_rec(unfolded, this_caps,
        start, with_mods, mode, vcase, caps, ephs, count, split_budget, cache,
        opt);
      ast_free_unattached(unfolded);
      return status;
    }

    case TK_ARROW:
      return arrow_possible_caps(type, this_caps, start, with_mods,
        mode, vcase, caps, ephs, count, split_budget, cache, opt);

    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
      return dispatch_this_possible_caps(ast_child(type),
        ast_dispatch_this_kept(type), this_caps, mode, vcase, caps, ephs,
        count, split_budget, cache, opt);

    case TK_TUPLETYPE:
      return CAP_DISPATCH_UNDEFINED;

    default: {}
  }

  return CAP_DISPATCH_UNKNOWN;
}

static bool type_has_narrowed_ref(ast_t* type);

static void narrowed_ref_in_ctx(ast_t** typep, void* env)
{
  bool* found = (bool*)env;

  if(!*found && type_has_narrowed_ref(*typep))
    *found = true;
}

static bool type_has_narrowed_ref(ast_t* type)
{
  if(type == NULL)
    return false;

  switch(ast_id(type))
  {
    case TK_TYPEPARAMREF:
    {
      ast_t* def = (ast_t*)ast_data(type);
      return (def != NULL) && (typeparam_root(def) != def);
    }

    case TK_ARROW:
    {
      AST_GET_CHILDREN(type, left, right);

      if(type_has_narrowed_ref(left) || type_has_narrowed_ref(right))
        return true;

      if(ast_arrow_view_ctx(type) != NULL)
      {
        bool found = false;
        viewpoint_ctx_each_type(type, narrowed_ref_in_ctx, &found);
        return found;
      }

      return false;
    }

    case TK_TYPEALIASREF:
      return type_has_narrowed_ref(ast_childidx(type, 1));

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    case TK_TYPEARGS:
    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(type_has_narrowed_ref(child))
          return true;
      }

      return false;

    default:
      return false;
  }
}

static void replace_narrowed_refs_inplace(ast_t** astp);

static void declared_refs_in_ctx(ast_t** typep, void* env)
{
  (void)env;
  replace_narrowed_refs_inplace(typep);
}

static void replace_narrowed_refs_inplace(ast_t** astp)
{
  ast_t* node = *astp;

  if(node == NULL)
    return;

  switch(ast_id(node))
  {
    case TK_TYPEPARAMREF:
    {
      ast_t* decl = declared_typeparamref(node);

      if(decl != node)
      {
        if(ast_parent(node) != NULL)
        {
          ast_replace(astp, decl);
        } else {
          ast_free_unattached(node);
          *astp = decl;
        }
      }
      return;
    }

    case TK_ARROW:
    {
      ast_t* left = ast_child(node);
      ast_t* right = ast_sibling(left);
      replace_narrowed_refs_inplace(&left);
      replace_narrowed_refs_inplace(&right);
      viewpoint_ctx_each_type(node, declared_refs_in_ctx, NULL);
      return;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* typeargs = ast_childidx(node, 1);
      replace_narrowed_refs_inplace(&typeargs);
      return;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    case TK_TYPEARGS:
    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
      for(ast_t* child = ast_child(node); child != NULL;
        child = ast_sibling(child))
      {
        ast_t* c = child;
        replace_narrowed_refs_inplace(&c);
        child = c;
      }
      return;

    default:
      return;
  }
}

static ast_t* type_with_declared_refs(ast_t* type)
{
  if((type == NULL) || !type_has_narrowed_ref(type))
    return type;

  if(ast_id(type) == TK_TYPEPARAMREF)
    return declared_typeparamref(type);

  ast_t* copy = ast_dup(type);
  replace_narrowed_refs_inplace(&copy);
  return copy;
}

static bool possible_caps_impl(ast_t* type, token_id this_cap,
  const cap_member_t* start, bool with_mods, possible_caps_mode_t mode,
  const viewpoint_case_t* vcase, token_id* caps, token_id* ephs, int* count,
  pass_opt_t* opt)
{
  if((vcase != NULL) && (vcase->count == 0))
    vcase = NULL;

  ast_t* work_type = (mode == POSSIBLE_CAPS_DECLARED_SIMPLIFY) ?
    type_with_declared_refs(type) : type;

  int split_budget = VIEWPOINT_POSSIBLE_CAPS_SPLIT_MAX;
  possible_caps_cache_t cache;
  cache.initial_this_cap = this_cap;
  cache.used = false;
  this_caps_t this_caps = {{this_cap, this_cap}};

  bool ok = possible_caps_rec(work_type, this_caps, start, with_mods, mode,
    vcase, caps, ephs, count, &split_budget, &cache, opt) == CAP_DISPATCH_OK;

  if(work_type != type)
    ast_free_unattached(work_type);

  possible_caps_cache_free(&cache);
  return ok;
}

static void add_dispatch_union_member(ast_t* u, ast_t* member, bool kept)
{
  if(ast_id(member) == TK_UNIONTYPE)
  {
    for(ast_t* c = ast_child(member); c != NULL; c = ast_sibling(c))
      add_dispatch_union_member(u, c, kept);
    return;
  }

  if(ast_is_dispatch_this(member) && (ast_dispatch_this_kept(member) == kept))
  {
    add_dispatch_union_member(u, ast_child(member), kept);
    return;
  }

  for(ast_t* existing = ast_child(u); existing != NULL;
    existing = ast_sibling(existing))
  {
    if(type_assume_same(existing, member, true))
      return;
  }

  ast_append(u, ast_dup(member));
}

static ast_t* normalize_dispatch_receiver(ast_t* receiver, bool kept)
{
  if(ast_id(receiver) != TK_UNIONTYPE)
    return receiver;

  ast_t* u = ast_from(receiver, TK_UNIONTYPE);

  for(ast_t* c = ast_child(receiver); c != NULL; c = ast_sibling(c))
    add_dispatch_union_member(u, c, kept);

  if(ast_childcount(u) == 1)
  {
    ast_t* norm = ast_take(ast_child(u));
    ast_free_unattached(u);
    return norm;
  }

  return u;
}

static bool dispatch_origin_all_read_caps(ast_t* origin,
  possible_caps_mode_t mode, token_id* caps, int* count, pass_opt_t* opt)
{
  *count = 0;

  if((ast_id(origin) == TK_THISTYPE) || ast_is_dispatch_this(origin))
  {
    caps[0] = TK_REF;
    caps[1] = TK_VAL;
    caps[2] = TK_BOX;
    *count = 3;
    return true;
  }

  if((ast_id(origin) == TK_TYPEPARAMREF) &&
    !typeparam_can_be_union(origin, mode))
  {
    token_id d_caps[CAP_SPLIT_MAX];
    token_id d_ephs[CAP_SPLIT_MAX];
    int d_count = 0;

    if(!possible_caps_impl(origin, TK_CAP_READ, NULL, true, mode, NULL,
      d_caps, d_ephs, &d_count, opt) || (d_count == 0))
      return false;

    for(int i = 0; i < d_count; i++)
    {
      token_id c = d_caps[i];
      token_id e = d_ephs[i];
      cap_aliasing(&c, &e);

      if((e != TK_NONE) || ((c != TK_REF) && (c != TK_VAL) && (c != TK_BOX)))
        return false;

      caps[(*count)++] = c;
    }

    return *count > 0;
  }

  return false;
}

static ast_t* dispatch_this_identity_origin(ast_t* norm, bool kept,
  possible_caps_mode_t mode, pass_opt_t* opt)
{
  if(ast_id(norm) == TK_TYPEPARAMREF)
  {
    token_id caps[CAP_SPLIT_MAX];
    int count = 0;

    if(dispatch_origin_all_read_caps(norm, mode, caps, &count, opt))
      return ast_dup(norm);

    return NULL;
  }

  if((ast_id(norm) != TK_ARROW) || !arrow_mods_empty(norm) ||
    (ast_arrow_view_ctx(norm) != NULL))
    return NULL;

  AST_GET_CHILDREN(norm, a_left, a_right);
  token_id r_cap = TK_NONE;
  token_id r_eph = TK_NONE;

  if(ast_id(a_right) == TK_NOMINAL)
  {
    if(is_bare_nominal(a_right) || cap_series_ends_in_view(a_right))
      return NULL;

    r_cap = type_cap(a_right);
    r_eph = type_eph(a_right);
    cap_aliasing(&r_cap, &r_eph);

    if((r_cap == TK_NONE) || is_cap_set(r_cap))
      return NULL;
  } else {
    return NULL;
  }

  token_id l_caps[CAP_SPLIT_MAX];
  int l_count = 0;

  if(!dispatch_origin_all_read_caps(a_left, mode, l_caps, &l_count, opt))
    return NULL;

  for(int i = 0; i < l_count; i++)
  {
    token_id c = r_cap;
    token_id e = r_eph;

    if(!cap_view_upper(l_caps[i], TK_NONE, &c, &e))
      return NULL;

    if(cap_box_this(c, e, kept) != l_caps[i])
      return NULL;
  }

  return ast_dup(a_left);
}

ast_t* viewpoint_dispatch_this(ast_t* receiver, bool kept, ast_t* pos,
  pass_opt_t* opt)
{
  if(receiver == NULL)
    return NULL;

  if(ast_is_dispatch_this(receiver))
    return ast_dup(receiver);

  if(pos == NULL)
    pos = receiver;

  if((ast_id(receiver) == TK_ARROW) && arrow_mods_empty(receiver) &&
    (ast_arrow_view_ctx(receiver) == NULL))
  {
    AST_GET_CHILDREN(receiver, a_left, a_right);

    if((ast_id(a_left) == TK_THISTYPE) && (ast_id(a_right) == TK_NOMINAL) &&
      !is_bare_nominal(a_right) && !cap_series_ends_in_view(a_right))
    {
      token_id r_cap = type_cap(a_right);
      token_id r_eph = type_eph(a_right);
      cap_aliasing(&r_cap, &r_eph);

      if(r_cap == TK_REF)
        return ast_dup(a_left);

      if(r_cap == TK_VAL)
        return ast_from(pos, TK_VAL);
    }
  }

  switch(cap_dispatch_this(receiver, kept))
  {
    case DISPATCH_THIS_REF: return ast_from(pos, TK_REF);
    case DISPATCH_THIS_VAL: return ast_from(pos, TK_VAL);
    case DISPATCH_THIS_BOX: return ast_from(pos, TK_BOX);
    case DISPATCH_THIS_UNDEFINED: return NULL;
    case DISPATCH_THIS_OPEN: break;
  }

  ast_t* norm = normalize_dispatch_receiver(receiver, kept);

  if(ast_is_dispatch_this(norm))
    return (norm == receiver) ? ast_dup(norm) : norm;

  uint8_t mask = CAP_DISPATCH_MASK_NONE;

  if(!viewpoint_origin_simplify_unsatisfiable(norm, opt) &&
    (dispatch_this_possible_caps_mask_top(norm, kept,
    POSSIBLE_CAPS_DECLARED_SIMPLIFY, &mask, opt) == CAP_DISPATCH_OK))
  {
    token_id fixed = cap_dispatch_mask_single(mask);

    if(fixed != TK_NONE)
    {
      if(norm != receiver)
        ast_free_unattached(norm);

      return ast_from(pos, fixed);
    }
  }

  ast_t* id_origin = dispatch_this_identity_origin(norm, kept,
    POSSIBLE_CAPS_DECLARED, opt);

  if(id_origin != NULL)
  {
    if(norm != receiver)
      ast_free_unattached(norm);

    return id_origin;
  }

  if(norm == receiver)
    norm = ast_dup(receiver);

  BUILD(d, pos,
    NODE(kept ? TK_DISPATCHTHIS_KEPT : TK_DISPATCHTHIS, TREE(norm)));
  return d;
}

bool viewpoint_reduce_dispatch_this(ast_t** astp, pass_opt_t* opt)
{
  ast_t* ast = *astp;
  pony_assert(ast_is_dispatch_this(ast));

  if((ast_nearest(ast, TK_ARROW) == NULL) &&
    cap_dispatch_is_all_tag(ast_child(ast)))
  {
    ast_replace(astp, ast_from(ast, TK_TAG));
    return true;
  }

  ast_t* r = viewpoint_dispatch_this(ast_child(ast),
    ast_dispatch_this_kept(ast), ast, opt);
  bool at_reach = (opt != NULL) && (opt->program_pass >= PASS_REACH);
  bool closed_unreduced = at_reach && (r != NULL) &&
    ast_is_dispatch_this(r) && !type_has_open_ref(ast_child(r), true);

  if((r == NULL) || closed_unreduced)
  {
    ast_free_unattached(r);

    if(at_reach)
    {
      ast_replace(astp, ast_from(ast, TK_BOX));
      return true;
    }

    return false;
  }

  if(!type_same_tree(r, ast))
  {
    ast_replace(astp, r);
    return true;
  }

  ast_free_unattached(r);
  return false;
}

// True while a guard-solver unsatisfiability check is active; nested checks
// treat guard-dependent constraints as indeterminate so callers preserve them
// conservatively and `guard_*` calls into `viewpoint_type` do not mutually
// recurse.
static __pony_thread_local bool in_view_unsat_check = false;
static __pony_thread_local viewpoint_default_temps_t* active_default_temps =
  NULL;

void viewpoint_default_temps_push(viewpoint_default_temps_t* frame,
  ast_t* const* temps, size_t pos, size_t count)
{
  frame->temps = temps;
  frame->pos = pos;
  frame->count = count;
  frame->prev = active_default_temps;
  active_default_temps = frame;
}

void viewpoint_default_temps_pop(viewpoint_default_temps_t* frame)
{
  pony_assert(active_default_temps == frame);
  active_default_temps = frame->prev;
}

static bool is_active_default_temp(ast_t* def)
{
  if((def == NULL) || (active_default_temps == NULL))
    return false;

  for(viewpoint_default_temps_t* f = active_default_temps; f != NULL;
    f = f->prev)
  {
    for(size_t j = f->pos; j < f->count; j++)
    {
      if(f->temps[j] == def)
        return true;
    }
  }

  return false;
}

bool viewpoint_in_unsat_check(void)
{
  return in_view_unsat_check;
}

typedef struct view_guard_state_t
{
  pass_opt_t* opt;
  subtype_isolated_state_t subtype;
  type_assume_saved_t viewpoint_assume;
  bool saved_undecided;
  bool saved_undecided_view;
} view_guard_state_t;

static view_guard_state_t view_guard_begin(pass_opt_t* opt)
{
  pony_assert(!in_view_unsat_check);
  view_guard_state_t s;
  s.opt = opt;
  in_view_unsat_check = true;
  s.saved_undecided = opt->check.undecided_caps;
  s.saved_undecided_view = undecided_view;
  s.subtype = subtype_isolate_begin(opt);
  opt->check.comparing_methods = s.subtype.comparing_methods;
  opt->check.in_isect_norm = s.subtype.in_isect_norm;
  s.viewpoint_assume = type_assume_swap_state(TYPE_ASSUME_VIEWPOINT);
  return s;
}

static void view_guard_end(view_guard_state_t s)
{
  type_assume_restore_state(TYPE_ASSUME_VIEWPOINT, s.viewpoint_assume);
  subtype_isolate_end(s.subtype, s.opt);
  s.opt->check.undecided_caps = s.saved_undecided;
  undecided_view = s.saved_undecided_view;
  in_view_unsat_check = false;
}

// Guard queries read PASS_TRAITS results across the program, and a deferred
// anonymous type can still be below PASS_TRAITS after the program finishes
// PASS_TRAITS.
bool viewpoint_can_query_guard(pass_opt_t* opt)
{
  if((opt == NULL) || (opt->traits_phase == TRAITS_PHASE_VISIT))
    return false;

  if(opt->check.frame != NULL)
  {
    ast_t* entity = opt->check.frame->type;

    if((entity != NULL) &&
      ((pass_id)ast_checkflag(entity, AST_FLAG_PASS_MASK) < PASS_TRAITS))
      return false;

    ast_t* module = opt->check.frame->module;

    if(module != NULL)
    {
      if((pass_id)ast_checkflag(module, AST_FLAG_PASS_MASK) < PASS_TRAITS)
        return false;

      ast_t* program = ast_nearest(module, TK_PROGRAM);

      if((program == NULL) ||
        ((pass_id)ast_checkflag(program, AST_FLAG_PASS_MASK) < PASS_TRAITS))
        return false;

      return true;
    }
  }

  return opt->program_pass >= PASS_TRAITS;
}

// Temporary copies created during default resolution carry
// AST_FLAG_ALIAS_TYPEPARAM but represent omitted parameters being resolved at
// an instantiation site, not uninstantiated alias definitions.
static bool is_uninstantiated_alias_tp(ast_t* def)
{
  return is_alias_typeparam(def) && !typeparam_is_temporary(def);
}

static bool declared_constraint_is_simple_satisfiable(ast_t* root)
{
  astlist_t* visited = NULL;
  ast_t* cur = root;
  bool ok = false;

  while(cur != NULL)
  {
    if((typeparam_origin(cur) != NULL) || is_uninstantiated_alias_tp(cur))
      break;

    if(typeparam_permitted_capset(cur) == CAPSET_NONE)
      break;

    ast_t* con = ast_childidx(cur, 1);

    if(!typeparam_is_temporary(cur) &&
      (con != typeparam_declared_constraint(cur)))
      break;

    if((con == NULL) || (ast_id(con) == TK_NONE) || is_own_constraint(con, cur))
    {
      ok = true;
      break;
    }

    if(ast_id(con) == TK_NOMINAL)
    {
      ok = (type_cap(con) != TK_NONE) && !is_bare_nominal(con) &&
        !cap_series_ends_in_view(con) &&
        !type_has_typeparamref(ast_childidx(con, 2));
      break;
    }

    if(!is_plain_typeparamref(con))
      break;

    ast_t* next = (ast_t*)ast_data(con);

    if((next == NULL) || (astlist_find(visited, next) != NULL))
      break;

    visited = astlist_push(visited, cur);
    cur = next;
  }

  astlist_free(visited);
  return ok;
}

typedef struct exact_diff_env_t
{
  alias_memo_t** seen;
  bool has_tp;
  bool found;
} exact_diff_env_t;

static bool type_can_differ_in_exact_seen(ast_t* type, bool* has_tp,
  alias_memo_t** seen);

static void exact_diff_in_ctx(ast_t** typep, void* env)
{
  exact_diff_env_t* e = (exact_diff_env_t*)env;

  if(e->found)
    return;

  bool tp = false;

  if(type_can_differ_in_exact_seen(*typep, &tp, e->seen))
    e->found = true;

  if(tp)
    e->has_tp = true;
}

// Whether POSSIBLE_CAPS_EXACT can produce a different capability set from
// POSSIBLE_CAPS_DECLARED_SIMPLIFY: either a type parameter has a narrowed
// definition (typeparam_root(def) != def), or a TK_ARROW has type parameters
// in at least two of (left, right, view_ctx) where
// arrow_possible_caps_split_typeparams runs in EXACT (not DECLARED_SIMPLIFY).
static bool type_can_differ_in_exact_seen(ast_t* type, bool* has_tp,
  alias_memo_t** seen)
{
  if(type == NULL)
    return false;

  switch(ast_id(type))
  {
    case TK_TYPEPARAMREF:
    {
      *has_tp = true;
      ast_t* def = (ast_t*)ast_data(type);
      return (def != NULL) && (typeparam_root(def) != def);
    }

    case TK_ARROW:
    {
      AST_GET_CHILDREN(type, left, right);
      bool l_tp = false;
      bool r_tp = false;
      bool c_tp = false;

      if(type_can_differ_in_exact_seen(left, &l_tp, seen) ||
        type_can_differ_in_exact_seen(right, &r_tp, seen))
      {
        *has_tp = true;
        return true;
      }

      if(ast_arrow_view_ctx(type) != NULL)
      {
        exact_diff_env_t env = {seen, false, false};
        viewpoint_ctx_each_type(type, exact_diff_in_ctx, &env);

        if(env.found)
        {
          *has_tp = true;
          return true;
        }

        c_tp = env.has_tp;
      }

      int sides = (l_tp ? 1 : 0) + (r_tp ? 1 : 0) + (c_tp ? 1 : 0);

      if(sides > 0)
        *has_tp = true;

      return sides >= 2;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(type_can_differ_in_exact_seen(child, has_tp, seen))
          return true;
      }

      return false;

    case TK_TYPEALIASREF:
    {
      const void* ignored = NULL;

      if(alias_memo_get(*seen, type, &ignored))
        return false;

      alias_memo_add(seen, type, NULL);
      ast_t* unfolded = typealias_unfold_nested(type);

      if(unfolded == NULL)
        return false;

      bool found = type_can_differ_in_exact_seen(unfolded, has_tp, seen);
      ast_free_unattached(unfolded);
      return found;
    }

    default:
      return false;
  }
}

static bool type_can_differ_in_exact_mode(ast_t* a, ast_t* b)
{
  alias_memo_t* seen = NULL;
  bool has_tp = false;
  bool found = type_can_differ_in_exact_seen(a, &has_tp, &seen);

  if(!found && (b != NULL))
    found = type_can_differ_in_exact_seen(b, &has_tp, &seen);

  alias_memo_free(seen);
  return found;
}

typedef struct view_active_def_t
{
  ast_t* def;
  struct view_active_def_t* prev;
} view_active_def_t;

// Bound total nesting and per-definition expansion depth for non-regular
// recursive aliases and lambdas before falling back conservatively.
enum
{
  VIEW_ACTIVE_DEPTH_LIMIT = 32,
  VIEW_ACTIVE_PER_DEF_MAX = 8
};

static bool active_def_at_limit(const view_active_def_t* active, ast_t* def,
  ast_t* def_tps, size_t depth)
{
  // Only a recursive alias can expand without end.
  if((ast_id(def) == TK_TYPE) && !typealias_is_recursive(def))
    return false;

  if(depth >= VIEW_ACTIVE_DEPTH_LIMIT)
    return true;

  size_t max_per_def = ((def_tps != NULL) &&
    (ast_id(def_tps) == TK_TYPEPARAMS)) ? (ast_childcount(def_tps) + 1) : 2;

  if(max_per_def > VIEW_ACTIVE_PER_DEF_MAX)
    max_per_def = VIEW_ACTIVE_PER_DEF_MAX;

  size_t count = 0;

  for(const view_active_def_t* f = active; f != NULL; f = f->prev)
  {
    if((f->def == def) && (++count >= max_per_def))
      return true;
  }

  return false;
}

static bool is_lambda_method_typeparam(ast_t* tp)
{
  if((tp == NULL) || (ast_id(tp) != TK_TYPEPARAM))
    return false;

  ast_t* tps = ast_parent(tp);
  ast_t* fun = ((tps != NULL) && (ast_id(tps) == TK_TYPEPARAMS)) ?
    ast_parent(tps) : NULL;
  ast_t* members = ((fun != NULL) && (ast_id(fun) == TK_FUN)) ?
    ast_parent(fun) : NULL;
  ast_t* iface = ((members != NULL) && (ast_id(members) == TK_MEMBERS)) ?
    ast_parent(members) : NULL;
  return is_lambda_type_def(iface);
}

static bool is_lambda_interface_typeparam(ast_t* tp)
{
  if((tp == NULL) || (ast_id(tp) != TK_TYPEPARAM))
    return false;

  ast_t* tps = ast_parent(tp);
  ast_t* iface = ((tps != NULL) && (ast_id(tps) == TK_TYPEPARAMS)) ?
    ast_parent(tps) : NULL;
  return is_lambda_type_def(iface);
}

typedef struct unsat_walk_t
{
  alias_memo_t* seen;
  astlist_t* defs;
  view_active_def_t* active_defs;
  size_t active_depth;
  bool has_any_tp;
  bool has_narrowed_tp;
  bool has_unresolved;
  bool include_nominal_typeargs;
} unsat_walk_t;

static void walk_type_for_unsat(ast_t* type, unsat_walk_t* w);

static void walk_ctx_for_unsat(ast_t** typep, void* env)
{
  walk_type_for_unsat(*typep, (unsat_walk_t*)env);
}

static void walk_type_for_unsat(ast_t* type, unsat_walk_t* w)
{
  if(type == NULL)
    return;

  switch(ast_id(type))
  {
    case TK_TYPEPARAMREF:
    {
      w->has_any_tp = true;
      ast_t* def = (ast_t*)ast_data(type);

      if(def == NULL)
      {
        w->has_unresolved = true;
        return;
      }

      if(typeparam_origin(def) != NULL)
        w->has_narrowed_tp = true;

      if(astlist_find(w->defs, def) == NULL)
        w->defs = astlist_push(w->defs, def);
      return;
    }

    case TK_ARROW:
    {
      AST_GET_CHILDREN(type, left, right);
      walk_type_for_unsat(left, w);
      walk_type_for_unsat(right, w);
      viewpoint_ctx_each_type(type, walk_ctx_for_unsat, w);
      return;
    }

    case TK_NOMINAL:
      if(w->include_nominal_typeargs)
        walk_type_for_unsat(ast_childidx(type, 2), w);
      return;

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    case TK_TYPEARGS:
    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
        walk_type_for_unsat(child, w);
      return;

    case TK_TYPEALIASREF:
    {
      ast_t* typeargs = ast_childidx(type, 1);

      if((typeargs == NULL) || (ast_id(typeargs) != TK_TYPEARGS) ||
        !type_has_typeparamref(typeargs))
        return;

      if(w->include_nominal_typeargs)
        walk_type_for_unsat(typeargs, w);

      ast_t* def = (ast_t*)ast_data(type);

      if((def == NULL) || (ast_id(def) != TK_TYPE) ||
        active_def_at_limit(w->active_defs, def, ast_childidx(def, 1),
          w->active_depth))
      {
        w->has_any_tp = true;
        w->has_unresolved = true;
        return;
      }

      const void* ignored = NULL;

      if(alias_memo_get(w->seen, type, &ignored))
        return;

      alias_memo_add(&w->seen, type, NULL);
      ast_t* unfolded = typealias_unfold_nested(type);

      if(unfolded == NULL)
      {
        w->has_any_tp = true;
        w->has_unresolved = true;
        return;
      }

      view_active_def_t frame = {def, w->active_defs};
      w->active_defs = &frame;
      w->active_depth++;
      walk_type_for_unsat(unfolded, w);
      w->active_depth--;
      w->active_defs = frame.prev;
      ast_free_unattached(unfolded);
      return;
    }

    default:
      return;
  }
}

static bool type_depends_on_alias_tp_walk(ast_t* type, astlist_t** visited);

static bool typeparam_depends_on_alias_tp_walk(ast_t* target,
  astlist_t** visited)
{
  if(target == NULL)
    return false;

  if(is_uninstantiated_alias_tp(target))
    return true;

  if(astlist_find(*visited, target) != NULL)
    return false;

  *visited = astlist_push(*visited, target);
  ast_t* con = typeparam_is_temporary(target) ?
    ast_childidx(target, 1) : typeparam_declared_constraint(target);

  if((con == NULL) || (ast_id(con) == TK_NONE) ||
    is_own_constraint(con, target))
    return false;

  return type_depends_on_alias_tp_walk(con, visited);
}

static bool type_depends_on_alias_tp_walk(ast_t* type, astlist_t** visited)
{
  if(type == NULL)
    return false;

  switch(ast_id(type))
  {
    case TK_TYPEPARAMREF:
    {
      ast_t* target = declared_typeparam_def((ast_t*)ast_data(type));
      return typeparam_depends_on_alias_tp_walk(target, visited);
    }

    case TK_ARROW:
      return type_depends_on_alias_tp_walk(ast_child(type), visited) ||
        type_depends_on_alias_tp_walk(ast_childidx(type, 1), visited);

    case TK_NOMINAL:
    {
      ast_t* def = (ast_t*)ast_data(type);

      if(is_lambda_type_def(def))
        return type_depends_on_alias_tp_walk(ast_childidx(type, 2), visited);

      return false;
    }

    case TK_TYPEALIASREF:
      return type_depends_on_alias_tp_walk(ast_childidx(type, 1), visited);

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    case TK_TYPEARGS:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(type_depends_on_alias_tp_walk(child, visited))
          return true;
      }

      return false;

    default:
      return false;
  }
}

static bool typeparam_depends_on_alias_tp(ast_t* target)
{
  if(target == NULL)
    return false;

  if(is_uninstantiated_alias_tp(target))
    return true;

  if(!typeparam_is_temporary(target) && !is_lambda_method_typeparam(target) &&
    !is_lambda_interface_typeparam(target))
    return false;

  ast_t* con = typeparam_is_temporary(target) ?
    ast_childidx(target, 1) : typeparam_declared_constraint(target);

  if((con == NULL) || (ast_id(con) == TK_NONE) ||
    is_own_constraint(con, target) || !type_has_typeparamref(con))
    return false;

  astlist_t* visited = NULL;
  bool found = typeparam_depends_on_alias_tp_walk(target, &visited);
  astlist_free(visited);
  return found;
}

static bool resolve_declared_unsat_target(ast_t* def, ast_t** out_target,
  bool* out_is_temp, ast_t** out_con, ast_t** out_decl)
{
  ast_t* target = declared_typeparam_def(def);

  if(target == NULL)
    return false;

  bool is_temp = typeparam_is_temporary(target);
  ast_t* con = ast_childidx(target, 1);
  ast_t* decl = is_temp ? con : typeparam_declared_constraint(target);

  *out_target = target;

  if(out_is_temp != NULL)
    *out_is_temp = is_temp;

  if(out_con != NULL)
    *out_con = con;

  if(out_decl != NULL)
    *out_decl = decl;

  return true;
}

static void ensure_unfold_open(bool* unfold_open)
{
  if((unfold_open != NULL) && !(*unfold_open))
  {
    unfold_scope_begin();
    *unfold_open = true;
  }
}

static guard_rel_t single_declared_tp_unsat_rel_in(ast_t* def,
  bool preserve_alias_tp, bool* guard_open, view_guard_state_t* guard_state,
  bool* unfold_open, pass_opt_t* opt)
{
  if(is_active_default_temp(def))
    return GUARD_REL_NO;

  if(opt == NULL)
    opt = pass_active_opt();

  ast_t* target = NULL;
  bool is_temp = false;
  ast_t* con = NULL;
  ast_t* decl = NULL;

  if(!resolve_declared_unsat_target(def, &target, &is_temp, &con, &decl))
    return GUARD_REL_INDETERMINATE;

  // Preserve uninstantiated alias parameters (and parameters constrained by
  // them) because a later instantiation may bind them to an unsatisfiable type.
  if(preserve_alias_tp && typeparam_depends_on_alias_tp(target))
    return GUARD_REL_YES;

  uint8_t cs = 0;
  bool cap_ok = false;

  if(!is_temp && program_get_typeparam_canon(target, &cs))
  {
    if(program_typeparam_canon_status(target).sat_undecided)
      return GUARD_REL_INDETERMINATE;

    if(cs == CAPSET_NONE)
      return GUARD_REL_YES;

    cap_ok = true;
  }

  if(!cap_ok && (con == decl) &&
    declared_constraint_is_simple_satisfiable(target))
    return GUARD_REL_NO;

  if(!cap_ok)
  {
    if(!(*guard_open))
    {
      if(in_view_unsat_check || !viewpoint_can_query_guard(opt))
        return GUARD_REL_INDETERMINATE;

      ensure_unfold_open(unfold_open);
      *guard_state = view_guard_begin(opt);
      *guard_open = true;
    }

    guard_rel_t rel = guard_constraint_capset_unsat(target, opt);

    if(rel != GUARD_REL_NO)
      return rel;
  }

  if((con == decl) || (con == NULL) || (ast_id(con) == TK_NONE) ||
    is_own_constraint(con, target))
    return GUARD_REL_NO;

  if(!(*guard_open))
  {
    if(in_view_unsat_check || !viewpoint_can_query_guard(opt))
      return GUARD_REL_INDETERMINATE;

    ensure_unfold_open(unfold_open);
    *guard_state = view_guard_begin(opt);
    *guard_open = true;
  }

  bool indet = false;
  bool unsat = guard_constraint_unsatisfiable_ex(con, &indet, opt);

  if(unsat)
    return GUARD_REL_YES;

  return indet ? GUARD_REL_INDETERMINATE : GUARD_REL_NO;
}

static guard_rel_t single_declared_tp_unsat_rel(ast_t* def,
  bool preserve_alias_tp, bool* unfold_open, pass_opt_t* opt)
{
  bool guard_open = false;
  view_guard_state_t guard_state;
  guard_rel_t rel = single_declared_tp_unsat_rel_in(def, preserve_alias_tp,
    &guard_open, &guard_state, unfold_open, opt);

  if(guard_open)
    view_guard_end(guard_state);

  return rel;
}

static bool single_declared_tp_simplify_unsat(ast_t* def, pass_opt_t* opt)
{
  return single_declared_tp_unsat_rel(def, true, NULL, opt) != GUARD_REL_NO;
}

// Whether the declared constraints on the type parameters in a type can't be
// met. One that can't be met is enough. A viewpoint simplifies only for
// GUARD_REL_NO.
static guard_rel_t declared_unsat_from_walk(const unsat_walk_t* w,
  bool preserve_alias_tp, pass_opt_t* opt)
{
  if(opt == NULL)
    opt = pass_active_opt();

  guard_rel_t unsat = w->has_unresolved ? GUARD_REL_INDETERMINATE :
    GUARD_REL_NO;
  bool guard_open = false;
  view_guard_state_t guard_state;

  for(astlist_t* p = w->defs; (p != NULL) && (unsat != GUARD_REL_YES);
    p = astlist_next(p))
  {
    unsat = guard_rel_or(unsat, single_declared_tp_unsat_rel_in(
      astlist_data(p), preserve_alias_tp, &guard_open, &guard_state, NULL,
      opt));
  }

  if(guard_open)
    view_guard_end(guard_state);

  return unsat;
}

// Whether the active declared constraints or iftype/method-guard narrowings for
// (a, b) can't be met.
static guard_rel_t narrowing_unsat_from_walk(const unsat_walk_t* w, ast_t* a,
  ast_t* b, pass_opt_t* opt)
{
  if(opt == NULL)
    opt = pass_active_opt();

  ast_t* check_at = ((opt != NULL) && (opt->check.frame != NULL)) ?
    opt->check.frame->iftype_body : NULL;

  // Outside a guarded method's own guard (typeparams, params, or return type),
  // iftype_body is NULL; use the method's params node so guard_never_runs_rel
  // checks the method guard on the connected component of (a, b).
  if((check_at == NULL) && (opt != NULL) && (opt->check.frame != NULL) &&
    (opt->check.frame->method != NULL) &&
    (opt->check.frame->method_guard == NULL))
  {
    ast_t* method = opt->check.frame->method;

    if(ast_id(ast_childidx(method, 5)) != TK_NONE)
      check_at = ast_childidx(method, 3);
  }

  if(!w->has_narrowed_tp && (check_at == NULL))
    return GUARD_REL_NO;

  if(in_view_unsat_check || !viewpoint_can_query_guard(opt))
    return GUARD_REL_INDETERMINATE;

  guard_rel_t unsat = GUARD_REL_NO;
  astlist_t* origin_anchors = NULL;
  view_guard_state_t s = view_guard_begin(opt);

  for(astlist_t* p = w->defs; (p != NULL) && (unsat != GUARD_REL_YES);
    p = astlist_next(p))
  {
    ast_t* def = astlist_data(p);
    ast_t* origin = typeparam_origin(def);

    if(origin != NULL)
    {
      ast_t* con = ast_childidx(def, 1);

      if((con != NULL) && (ast_id(con) != TK_NONE))
        unsat = guard_rel_or(unsat,
          guard_constraint_unsatisfiable_rel(con, opt));

      if(unsat != GUARD_REL_YES)
      {
        ast_t* anchor = NULL;

        if(ast_id(origin) == TK_IFTYPE)
        {
          anchor = ast_childidx(origin, 2);
        } else if(ast_id(origin) == TK_IFTYPEGUARD) {
          ast_t* origin_method = ast_parent(origin);

          while((origin_method != NULL) &&
            ((ast_id(origin_method) == TK_IFTYPEGUARD_AND) ||
              (ast_id(origin_method) == TK_IFTYPEGUARD_OR)))
            origin_method = ast_parent(origin_method);

          bool is_method = (origin_method != NULL) &&
            ((ast_id(origin_method) == TK_FUN) ||
              (ast_id(origin_method) == TK_BE) ||
              (ast_id(origin_method) == TK_NEW));
          bool in_own_guard = (opt->check.frame != NULL) &&
            (opt->check.frame->method == origin_method) &&
            (opt->check.frame->method_guard != NULL);

          // A guard can't be the reason that a viewpoint in it simplifies. Such
          // a viewpoint stays, without an error. So this is YES, even if the
          // constraints can be met.
          if(in_own_guard)
            unsat = GUARD_REL_YES;
          else if(is_method)
            anchor = ast_childidx(origin_method, 3);
        }

        if((anchor != NULL) && (anchor != check_at) &&
          (astlist_find(origin_anchors, anchor) == NULL))
          origin_anchors = astlist_push(origin_anchors, anchor);
      }
    }
  }

  if((unsat != GUARD_REL_YES) && (check_at != NULL))
    unsat = guard_rel_or(unsat, guard_never_runs_rel(check_at, a, b, opt));

  for(astlist_t* p = origin_anchors;
    (p != NULL) && (unsat != GUARD_REL_YES); p = astlist_next(p))
    unsat = guard_rel_or(unsat,
      guard_never_runs_rel(astlist_data(p), a, b, opt));

  view_guard_end(s);
  astlist_free(origin_anchors);
  return unsat;
}

static bool type_simplify_unsatisfiable(ast_t* a, ast_t* b,
  bool check_narrowing, pass_opt_t* opt)
{
  view_opt_scope_t opt_scope = view_opt_scope_begin(opt);
  unsat_walk_t w = {NULL, NULL, NULL, 0, false, false, false, true};
  walk_type_for_unsat(a, &w);

  if(b != NULL)
    walk_type_for_unsat(b, &w);

  alias_memo_free(w.seen);

  if(!w.has_any_tp)
  {
    astlist_free(w.defs);
    view_opt_scope_end(opt_scope);
    return false;
  }

  bool only_default_temps = !w.has_unresolved && (active_default_temps != NULL);

  for(astlist_t* p = w.defs; only_default_temps && (p != NULL);
    p = astlist_next(p))
  {
    if(!is_active_default_temp(astlist_data(p)))
      only_default_temps = false;
  }

  if(only_default_temps)
  {
    astlist_free(w.defs);
    view_opt_scope_end(opt_scope);
    return false;
  }

  guard_rel_t unsat = declared_unsat_from_walk(&w, true, opt);

  if((unsat != GUARD_REL_YES) && check_narrowing)
    unsat = guard_rel_or(unsat, narrowing_unsat_from_walk(&w, a, b, opt));

  if(unsat == GUARD_REL_INDETERMINATE)
    undecided_view = true;

  astlist_free(w.defs);
  view_opt_scope_end(opt_scope);
  return unsat != GUARD_REL_NO;
}

static bool viewpoint_origin_simplify_unsatisfiable(ast_t* l_type,
  pass_opt_t* opt)
{
  if(l_type == NULL)
    return false;

  switch(ast_id(l_type))
  {
    case TK_NOMINAL:
    case TK_THISTYPE:
    case TK_ISO:
    case TK_TRN:
    case TK_REF:
    case TK_VAL:
    case TK_BOX:
    case TK_TAG:
    case TK_NONE:
      return false;

    case TK_TYPEPARAMREF:
      return single_declared_tp_simplify_unsat((ast_t*)ast_data(l_type), opt);

    default:
      break;
  }

  view_opt_scope_t opt_scope = view_opt_scope_begin(opt);
  unsat_walk_t w = {NULL, NULL, NULL, 0, false, false, false, false};
  walk_type_for_unsat(l_type, &w);
  alias_memo_free(w.seen);

  if(!w.has_any_tp)
  {
    astlist_free(w.defs);
    view_opt_scope_end(opt_scope);
    return false;
  }

  bool only_default_temps = !w.has_unresolved && (active_default_temps != NULL);

  for(astlist_t* p = w.defs; only_default_temps && (p != NULL);
    p = astlist_next(p))
  {
    if(!is_active_default_temp(astlist_data(p)))
      only_default_temps = false;
  }

  if(only_default_temps)
  {
    astlist_free(w.defs);
    view_opt_scope_end(opt_scope);
    return false;
  }

  guard_rel_t unsat = declared_unsat_from_walk(&w, true, opt);

  if(unsat == GUARD_REL_INDETERMINATE)
    undecided_view = true;

  astlist_free(w.defs);
  view_opt_scope_end(opt_scope);
  return unsat != GUARD_REL_NO;
}

static bool list_caps_in_mode(ast_t* type, possible_caps_mode_t mode,
  token_id* caps, token_id* ephs, int* count, pass_opt_t* opt)
{
  token_id raw_caps[CAP_SPLIT_MAX];
  token_id raw_ephs[CAP_SPLIT_MAX];
  int raw_count = 0;

  if(!possible_caps_impl(type, TK_CAP_READ, NULL, true, mode, NULL,
    raw_caps, raw_ephs, &raw_count, opt) || (raw_count == 0))
    return false;

  *count = 0;

  for(int i = 0; i < raw_count; i++)
  {
    token_id c = raw_caps[i];
    token_id e = raw_ephs[i];
    cap_aliasing(&c, &e);

    if(!add_cap_pair(c, e, caps, ephs, count))
      return false;
  }

  return *count > 0;
}

static bool origin_readable_in_mode(ast_t* l_type, possible_caps_mode_t mode,
  token_id* caps, token_id* ephs, int* count, pass_opt_t* opt)
{
  if(!list_caps_in_mode(l_type, mode, caps, ephs, count, opt))
    return false;

  for(int i = 0; i < *count; i++)
  {
    if(caps[i] == TK_TAG)
      return false;
  }

  return true;
}

static bool arrow_single_cap_in_mode(ast_t* arrow, possible_caps_mode_t mode,
  token_id* out_cap, token_id* out_eph, pass_opt_t* opt)
{
  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;

  if(!list_caps_in_mode(arrow, mode, caps, ephs, &count, opt) || (count != 1))
    return false;

  *out_cap = caps[0];
  *out_eph = ephs[0];
  return true;
}

// Two-step invariance check (design/language/viewpoints-and-recovery.md,
// "When `this->` simplifies away"): Step 1 simplifies under declared
// constraints even in an unsatisfiable iftype branch; Step 2 uses narrowed
// constraints only when the branch is satisfiable. Check invariance before
// satisfiability so non-simplifying viewpoints skip the guard solver.
static bool view_possible_single_cap(ast_t* arrow, token_id* out_cap,
  token_id* out_eph, pass_opt_t* opt)
{
  if(arrow_single_cap_in_mode(arrow, POSSIBLE_CAPS_DECLARED_SIMPLIFY, out_cap,
    out_eph, opt))
    return !type_simplify_unsatisfiable(arrow, NULL, false, opt);

  if(type_can_differ_in_exact_mode(arrow, NULL) &&
    arrow_single_cap_in_mode(arrow, POSSIBLE_CAPS_EXACT, out_cap, out_eph, opt))
    return !type_simplify_unsatisfiable(arrow, NULL, true, opt);

  return false;
}

static bool view_is_identity_caps(const token_id* l_caps,
  const token_id* l_ephs, int l_count, const token_id* r_caps,
  const token_id* r_ephs, int r_count)
{
  for(int i = 0; i < l_count; i++)
  {
    for(int j = 0; j < r_count; j++)
    {
      token_id ac = r_caps[j];
      token_id ae = r_ephs[j];

      if(!cap_view_upper(l_caps[i], l_ephs[i], &ac, &ae))
        return false;

      cap_aliasing(&ac, &ae);

      if((ac != r_caps[j]) || (ae != r_ephs[j]))
        return false;
    }
  }

  return true;
}

static bool view_is_identity_in_mode(ast_t* l_type, ast_t* r_type,
  possible_caps_mode_t mode, pass_opt_t* opt)
{
  token_id l_caps[CAP_SPLIT_MAX];
  token_id l_ephs[CAP_SPLIT_MAX];
  token_id r_caps[CAP_SPLIT_MAX];
  token_id r_ephs[CAP_SPLIT_MAX];
  int l_count = 0;
  int r_count = 0;

  if(!origin_readable_in_mode(l_type, mode, l_caps, l_ephs, &l_count, opt) ||
    !list_caps_in_mode(r_type, mode, r_caps, r_ephs, &r_count, opt))
    return false;

  return view_is_identity_caps(l_caps, l_ephs, l_count, r_caps, r_ephs,
    r_count);
}

static bool view_is_identity(ast_t* l_type, ast_t* r_type, pass_opt_t* opt)
{
  if(view_is_identity_in_mode(l_type, r_type, POSSIBLE_CAPS_DECLARED_SIMPLIFY,
    opt))
    return !type_simplify_unsatisfiable(l_type, r_type, false, opt);

  if(type_can_differ_in_exact_mode(l_type, r_type) &&
    view_is_identity_in_mode(l_type, r_type, POSSIBLE_CAPS_EXACT, opt))
    return !type_simplify_unsatisfiable(l_type, r_type, true, opt);

  return false;
}

ast_t* viewpoint_drop_identity_origin(ast_t* arrow, pass_opt_t* opt)
{
  pony_assert(ast_id(arrow) == TK_ARROW);
  AST_GET_CHILDREN(arrow, left, right);

  if(((ast_id(right) != TK_TYPEPARAMREF) && (ast_id(right) != TK_ARROW)) ||
    (viewpoint_arrow_downgrade(arrow, opt) != VIEWPOINT_DOWNGRADE_NEVER) ||
    !view_is_identity(left, right, opt))
    return NULL;

  cap_eph_op_t ops[2];
  size_t count = arrow_mods_ops(arrow, ops);
  ast_t* result = add_steps(right, ops, count, opt);
  ast_set_scope(result, ast_scope_parent(arrow));
  return result;
}

static bool is_single_concrete_cap(token_id cap)
{
  return (cap != TK_NONE) && !is_cap_set(cap);
}

// Whether `a` evaluates to one fixed concrete capability at every runtime
// instantiation, so L->(L->R) is idempotent. A type parameter without a single
// concrete cap must be constructable (so its type argument cannot be a union
// whose members have different capabilities) or be a propagated enclosing
// `this` parameter (which always binds to a single runtime capability).
static bool origin_is_single_runtime_cap(ast_t* a)
{
  switch(ast_id(a))
  {
    case TK_ISO:
    case TK_TRN:
    case TK_REF:
    case TK_VAL:
    case TK_BOX:
    case TK_THISTYPE:
    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
      return true;

    case TK_NOMINAL:
      return is_single_concrete_cap(type_cap(a)) && !cap_series_ends_in_view(a);

    case TK_TYPEPARAMREF:
      return !cap_series_ends_in_view(a) &&
        (is_single_concrete_cap(type_cap(a)) ||
          ast_is_enclosing_this(a) ||
          ((ast_data(a) != NULL) && is_constructable((ast_t*)ast_data(a))));

    case TK_ARROW:
      return origin_is_single_runtime_cap(ast_child(a)) &&
        origin_is_single_runtime_cap(ast_childidx(a, 1));

    default:
      return false;
  }
}

static bool same_viewpoint_origin(ast_t* a, ast_t* b)
{
  if(!origin_is_single_runtime_cap(a))
    return false;

  if(ast_is_dispatch_this(a) && (ast_id(a) == ast_id(b)))
    return type_assume_same(a, b, true);

  return type_same_tree(a, b);
}

static bool view_origin_readable_any_step(ast_t* l_type, pass_opt_t* opt)
{
  switch(ast_id(l_type))
  {
    case TK_THISTYPE:
    case TK_ISO:
    case TK_TRN:
    case TK_REF:
    case TK_VAL:
    case TK_BOX:
      return true;

    default: {}
  }

  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;

  if(origin_readable_in_mode(l_type, POSSIBLE_CAPS_DECLARED_SIMPLIFY, caps,
    ephs, &count, opt))
    return !type_simplify_unsatisfiable(l_type, NULL, false, opt);

  if(type_can_differ_in_exact_mode(l_type, NULL) &&
    origin_readable_in_mode(l_type, POSSIBLE_CAPS_EXACT, caps, ephs, &count,
      opt))
    return !type_simplify_unsatisfiable(l_type, NULL, true, opt);

  return false;
}

static ast_t* view_compact_to_cap(ast_t* arrow, token_id cap, token_id eph)
{
  return join_target(arrow, &cap, &eph, 1, true, NULL, CAPENTRY_NEED, arrow,
    NULL);
}

static ast_t* view_try_compact_single_cap(ast_t* arrow, ast_t* scope,
  pass_opt_t* opt)
{
  token_id cap = TK_NONE;
  token_id eph = TK_NONE;

  if(!view_possible_single_cap(arrow, &cap, &eph, opt))
    return NULL;

  ast_t* compacted = view_compact_to_cap(arrow, cap, eph);

  if(compacted == NULL)
    return NULL;

  if(ast_parent(compacted) == NULL)
    ast_set_scope(compacted, scope);

  ast_free_unattached(arrow);
  return compacted;
}

static bool check_invariant_inner_caps(const token_id* l_caps,
  const token_id* l_ephs, int l_count, ast_t* r_left, ast_t* r_right,
  possible_caps_mode_t mode, bool* out_equal_direct, bool* out_single_non_eph,
  token_id* out_single_cap, pass_opt_t* opt)
{
  token_id m_caps[CAP_SPLIT_MAX];
  token_id m_ephs[CAP_SPLIT_MAX];
  token_id r_caps[CAP_SPLIT_MAX];
  token_id r_ephs[CAP_SPLIT_MAX];
  int m_count = 0;
  int r_count = 0;

  if(!origin_readable_in_mode(r_left, mode, m_caps, m_ephs, &m_count, opt) ||
    !list_caps_in_mode(r_right, mode, r_caps, r_ephs, &r_count, opt))
    return false;

  bool all_equal_direct = true;

  for(int i = 0; i < l_count; i++)
  {
    for(int j = 0; j < r_count; j++)
    {
      token_id first_c = TK_NONE;
      token_id first_e = TK_NONE;

      for(int k = 0; k < m_count; k++)
      {
        token_id c = r_caps[j];
        token_id e = r_ephs[j];

        if(!cap_view_upper(m_caps[k], m_ephs[k], &c, &e) ||
          !cap_view_upper(l_caps[i], l_ephs[i], &c, &e))
          return false;

        cap_aliasing(&c, &e);

        if(k == 0)
        {
          first_c = c;
          first_e = e;
        } else if((c != first_c) || (e != first_e)) {
          return false;
        }
      }

      if(all_equal_direct)
      {
        token_id dc = r_caps[j];
        token_id de = r_ephs[j];

        if(!cap_view_upper(l_caps[i], l_ephs[i], &dc, &de))
        {
          all_equal_direct = false;
        } else {
          cap_aliasing(&dc, &de);

          if((dc != first_c) || (de != first_e))
            all_equal_direct = false;
        }
      }
    }
  }

  *out_equal_direct = all_equal_direct;
  *out_single_non_eph = false;
  *out_single_cap = TK_NONE;

  // Prefer TK_VAL (then any other sendable non-ephemeral cap) over
  // non-sendable caps so replacing the inner origin avoids introducing a
  // non-sendable inner target.
  for(int k = 0; k < m_count; k++)
  {
    if(m_ephs[k] != TK_NONE)
      continue;

    if(m_caps[k] == TK_VAL)
    {
      *out_single_non_eph = true;
      *out_single_cap = TK_VAL;
      break;
    }

    if(!*out_single_non_eph || (m_caps[k] == TK_ISO))
    {
      *out_single_non_eph = true;
      *out_single_cap = m_caps[k];
    }
  }

  return true;
}

static ast_t* adapt_reduced_right(ast_t* l_type, ast_t* r_right,
  pass_opt_t* opt)
{
  if((ast_id(r_right) == TK_NOMINAL) || (ast_id(r_right) == TK_TYPEPARAMREF) ||
    ((ast_id(r_right) == TK_ARROW) && arrow_mods_empty(r_right) &&
      (ast_arrow_view_ctx(r_right) == NULL)))
  {
    if(!viewpoint_left_is_ephemeral_isolated(l_type, NULL, opt) &&
      !views_through_ref(l_type, opt) &&
      (ast_id(l_type) != TK_TYPEALIASREF) &&
      (ast_id(l_type) != TK_UNIONTYPE) &&
      (ast_id(l_type) != TK_ISECTTYPE) &&
      (ast_id(l_type) != TK_TUPLETYPE))
      return view_leaf(l_type, r_right, opt);
  }

  return viewpoint_type(l_type, r_right, opt);
}

static bool ensure_exact_origin_caps(ast_t* l_type, bool l_decl_ok,
  const token_id* l_decl_caps, const token_id* l_decl_ephs, int l_decl_count,
  bool* computed, bool* exact_ok, token_id* exact_caps, token_id* exact_ephs,
  int* exact_count, pass_opt_t* opt)
{
  if(*computed)
    return *exact_ok;

  *computed = true;

  if(type_can_differ_in_exact_mode(l_type, NULL))
  {
    *exact_ok = origin_readable_in_mode(l_type, POSSIBLE_CAPS_EXACT,
      exact_caps, exact_ephs, exact_count, opt);
    return *exact_ok;
  }

  *exact_ok = l_decl_ok;

  if(l_decl_ok)
  {
    memcpy(exact_caps, l_decl_caps, (size_t)l_decl_count * sizeof(token_id));
    memcpy(exact_ephs, l_decl_ephs, (size_t)l_decl_count * sizeof(token_id));
    *exact_count = l_decl_count;
  }

  return *exact_ok;
}

static ast_t* view_simplify_nested_arrow(ast_t* l_type, ast_t* r_type,
  ast_t* arrow, bool l_has_this, pass_opt_t* opt)
{
  ast_t* scope = ast_scope_parent(arrow);

  if(ast_id(viewpoint_right_end(r_type)) == TK_NOMINAL)
  {
    ast_t* compacted = view_try_compact_single_cap(arrow, scope, opt);

    if(compacted != NULL)
      return compacted;
  }

  bool r_plain_arrow = arrow_mods_empty(r_type) &&
    (ast_arrow_view_ctx(r_type) == NULL);
  bool r_no_downgrade = r_plain_arrow &&
    (viewpoint_arrow_downgrade(r_type, opt) == VIEWPOINT_DOWNGRADE_NEVER);
  AST_GET_CHILDREN(r_type, r_left, r_right);

  if((l_has_this || ast_is_dispatch_this(l_type)) && r_no_downgrade &&
    same_viewpoint_origin(l_type, r_left) &&
    view_origin_readable_any_step(l_type, opt))
  {
    ast_t* dup = ast_dup(r_type);
    ast_set_scope(dup, scope);
    ast_free_unattached(arrow);
    return dup;
  }

  if(!l_has_this && !r_no_downgrade)
    return arrow;

  token_id l_decl_caps[CAP_SPLIT_MAX];
  token_id l_decl_ephs[CAP_SPLIT_MAX];
  int l_decl_count = 0;
  bool l_decl_ok = origin_readable_in_mode(l_type,
    POSSIBLE_CAPS_DECLARED_SIMPLIFY, l_decl_caps, l_decl_ephs, &l_decl_count,
    opt);

  token_id l_exact_caps[CAP_SPLIT_MAX];
  token_id l_exact_ephs[CAP_SPLIT_MAX];
  int l_exact_count = 0;
  bool l_exact_computed = false;
  bool l_exact_ok = false;

  bool l_default_temp = (active_default_temps != NULL) && !l_has_this &&
    r_no_downgrade && (ast_id(l_type) == TK_TYPEPARAMREF) &&
    is_active_default_temp((ast_t*)ast_data(l_type));

  if(l_has_this || l_default_temp)
  {
    token_id r_caps[CAP_SPLIT_MAX];
    token_id r_ephs[CAP_SPLIT_MAX];
    int r_count = 0;
    bool is_id = false;

    if(l_decl_ok && list_caps_in_mode(r_type, POSSIBLE_CAPS_DECLARED_SIMPLIFY,
      r_caps, r_ephs, &r_count, opt) &&
      view_is_identity_caps(l_decl_caps, l_decl_ephs, l_decl_count, r_caps,
        r_ephs, r_count))
    {
      is_id = l_default_temp ||
        !type_simplify_unsatisfiable(l_type, r_type, false, opt);
    } else if(l_has_this && type_can_differ_in_exact_mode(l_type, r_type) &&
      ensure_exact_origin_caps(l_type, l_decl_ok, l_decl_caps, l_decl_ephs,
        l_decl_count, &l_exact_computed, &l_exact_ok, l_exact_caps,
        l_exact_ephs, &l_exact_count, opt) &&
      list_caps_in_mode(r_type, POSSIBLE_CAPS_EXACT, r_caps, r_ephs, &r_count,
        opt) &&
      view_is_identity_caps(l_exact_caps, l_exact_ephs, l_exact_count,
        r_caps, r_ephs, r_count)) {
      is_id = !type_simplify_unsatisfiable(l_type, r_type, true, opt);
    }

    if(is_id)
    {
      ast_t* dup = ast_dup(r_type);
      ast_set_scope(dup, scope);
      ast_free_unattached(arrow);
      return dup;
    }
  }

  if(!r_no_downgrade)
    return arrow;

  bool equal_direct = false;
  bool rep_non_eph = false;
  token_id rep_cap = TK_NONE;
  bool check_narrowing = false;

  if(!l_decl_ok || !check_invariant_inner_caps(l_decl_caps, l_decl_ephs,
    l_decl_count, r_left, r_right, POSSIBLE_CAPS_DECLARED_SIMPLIFY,
    &equal_direct, &rep_non_eph, &rep_cap, opt))
  {
    if((!type_can_differ_in_exact_mode(l_type, r_left) &&
      !type_can_differ_in_exact_mode(r_right, NULL)) ||
      !ensure_exact_origin_caps(l_type, l_decl_ok, l_decl_caps, l_decl_ephs,
        l_decl_count, &l_exact_computed, &l_exact_ok, l_exact_caps,
        l_exact_ephs, &l_exact_count, opt) ||
      !check_invariant_inner_caps(l_exact_caps, l_exact_ephs, l_exact_count,
        r_left, r_right, POSSIBLE_CAPS_EXACT, &equal_direct, &rep_non_eph,
        &rep_cap, opt))
      return arrow;

    check_narrowing = true;
  }

  // A viewpoint that stays whether or not the constraints can be met must not
  // get as far as their check, because that check might have no answer.
  if(!equal_direct &&
    !(rep_non_eph && viewpoint_spine_contains_any_this(r_left)))
    return arrow;

  if(type_simplify_unsatisfiable(arrow, NULL, check_narrowing, opt))
    return arrow;

  if(equal_direct)
  {
    ast_t* res = adapt_reduced_right(l_type, r_right, opt);

    if(res != NULL)
    {
      if(ast_parent(res) == NULL)
        ast_set_scope(res, scope);

      ast_free_unattached(arrow);
      return res;
    }

    return arrow;
  }

  ast_t* cap_ast = ast_from(r_left, rep_cap);
  ast_t* new_right = adapt_reduced_right(cap_ast, r_right, opt);
  ast_free_unattached(cap_ast);

  if((new_right != NULL) && !type_same_tree(new_right, r_type))
  {
    ast_t* res = adapt_reduced_right(l_type, new_right, opt);
    ast_free_unattached(new_right);

    if(res != NULL)
    {
      if(ast_parent(res) == NULL)
        ast_set_scope(res, scope);

      ast_free_unattached(arrow);
      return res;
    }

    return arrow;
  }

  ast_free_unattached(new_right);
  return arrow;
}

// Whether an arrow's recorded steps leave every capability that the arrow
// without them can have unchanged. `mode` says which capabilities those are.
// False when they can't be listed.
static bool arrow_mods_are_identity(ast_t* arrow, possible_caps_mode_t mode,
  pass_opt_t* opt)
{
  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;

  if(!possible_caps_impl(arrow, TK_CAP_READ, NULL, false, mode, NULL, caps,
    ephs, &count, opt))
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

// A copy of the first arrow in `type` whose downgrade varies, or NULL.
static ast_t* copy_varying_arrow(ast_t* type, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_ARROW:
      if(is_varying_downgrade(viewpoint_arrow_downgrade(type, opt)))
        return ast_dup(type);

      // In iso->T^->A, it is T^->A that varies.
      return viewpoint_arrow_left_can_pass_mutable(type, opt) ?
        copy_varying_arrow(ast_childidx(type, 1), opt) : NULL;

    case TK_TUPLETYPE:
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        ast_t* found = copy_varying_arrow(child, opt);

        if(found != NULL)
          return found;
      }

      return NULL;

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return NULL;

      ast_t* found = copy_varying_arrow(unfolded, opt);
      ast_free_unattached(unfolded);
      return found;
    }

    default: {}
  }

  return NULL;
}

// `cap`->R for the arrow L->R.
static ast_t* written_view(ast_t* arrow, token_id cap)
{
  ast_t* written = ast_from(arrow, TK_ARROW);
  ast_append(written, ast_from(arrow, cap));
  ast_append(written, ast_dup(ast_childidx(arrow, 1)));
  return written;
}

static void clear_typeparam_caps(ast_t* type)
{
  if(ast_id(type) == TK_ARROW)
  {
    clear_typeparam_caps(ast_child(type));
    clear_typeparam_caps(ast_childidx(type, 1));
  } else if((ast_id(type) == TK_TYPEPARAMREF) &&
    !cap_series_has_conversion(type)) {
    type_set_start_cap(type, TK_NONE);
  }
}

// The text for a viewpoint, as a program writes it: a type parameter there has
// no capability. The type can be from a check of one capability of a type
// parameter, and then the text must not name that one.
static const char* written_view_text(ast_t* written, pass_opt_t* opt)
{
  ast_t* copy = ast_dup(written);
  clear_typeparam_caps(copy);
  const char* text = ast_print_type(copy, opt->strtab);
  ast_free_unattached(copy);
  return text;
}

void viewpoint_binding_note(errorframe_t* errorf, ast_t* pos, ast_t* type,
  pass_opt_t* opt)
{
  ast_t* arrow = copy_varying_arrow(type, opt);

  if(arrow == NULL)
    return;

  // An alias of the arrow can't be iso^ or trn^, but the value has the type
  // without the `!`.
  if(!arrow_mods_empty(arrow))
    ast_remove(arrow_mods(arrow));

  viewpoint_downgrade_t d = viewpoint_arrow_downgrade(arrow, opt);
  bool all_eph = false;
  viewpoint_left_is_ephemeral_isolated(ast_child(arrow), &all_eph, opt);
  const char* kept = ((d == VIEWPOINT_DOWNGRADE_EXCEPT_ISO) && all_eph) ?
    "iso^" : "iso^ or trn^";
  ast_t* written = written_view(arrow, TK_VAL);
  ast_error_frame(errorf, pos,
    "%s can be %s for some type arguments and val for others. A binding can't "
    "have a type that can be %s. The type %s fits the value for every type "
    "argument",
    ast_print_type(arrow, opt->strtab), kept, kept,
    written_view_text(written, opt));
  ast_free_unattached(written);
  ast_free_unattached(arrow);
}

void viewpoint_returned_note(errorframe_t* errorf, ast_t* pos,
  const char* name, ast_t* type, pass_opt_t* opt)
{
  if(ast_id(type) != TK_ARROW)
    return;

  viewpoint_downgrade_t d = viewpoint_arrow_downgrade(type, opt);

  if(!is_varying_downgrade(d))
    return;

  bool all_eph = false;
  viewpoint_left_is_ephemeral_isolated(ast_child(type), &all_eph, opt);
  const char* kept = ((d == VIEWPOINT_DOWNGRADE_EXCEPT_ISO) && all_eph) ?
    "iso" : "iso or trn";
  ast_t* written = written_view(type, TK_VAL);
  ast_error_frame(errorf, pos,
    "'%s' can be %s for some type arguments and val for others. If you declare "
    "it with the type %s, returning it doesn't consume it", name, kept,
    written_view_text(written, opt));
  ast_free_unattached(written);
}

// Text in every note of one kind, which has_note looks for.
static const char* const alias_note_text = "is an alias of a value of type";
static const char* const siblings_note_text =
  "is an element of a tuple. Another element is non-sendable where";

// Whether the error already has a note with `text`. A check against a union, a
// type alias or each instantiation of a type parameter checks the parts again,
// and one note of each kind for an error is enough.
static bool has_note(errorframe_t* errorf, const char* text)
{
  for(errormsg_t* f = *errorf; f != NULL; f = f->frame)
  {
    if(strstr(f->msg, text) != NULL)
      return true;
  }

  return false;
}

void viewpoint_siblings_note(errorframe_t* errorf, ast_t* pos, ast_t* arrow,
  pass_opt_t* opt)
{
  ast_t* ctx = ast_arrow_view_ctx(arrow);

  if((errorf == NULL) || (ctx == NULL) ||
    !is_varying_downgrade(viewpoint_arrow_downgrade(arrow, opt)))
    return;

  if(has_note(errorf, siblings_note_text))
    return;

  ast_t* element = ast_dup(arrow);

  if(!arrow_mods_empty(element))
    ast_remove(arrow_mods(element));

  for(ast_t* seg = ast_childidx(ctx, 1); seg != NULL; seg = ast_sibling(seg))
  {
    for(ast_t* sib = ast_child(ast_childidx(seg, 1)); sib != NULL;
      sib = ast_sibling(sib))
      ast_error_frame(errorf, pos,
        "%s %s %s is. Where %s is non-sendable too, an iso^-> or a trn^-> "
        "makes it a val",
        ast_print_type(element, opt->strtab), siblings_note_text,
        ast_print_type(sib, opt->strtab),
        ast_print_type(ast_childidx(element, 1), opt->strtab));
  }

  ast_free_unattached(element);
}

ast_t* viewpoint_alias_value_note(errorframe_t* errorf, ast_t* type,
  pass_opt_t* opt)
{
  if((errorf == NULL) || (ast_id(type) != TK_ARROW) || arrow_mods_empty(type))
    return NULL;

  // Only a record that ends in an alias needs a note: a value of the
  // consumed viewpoint fits a binding written as L->R.
  if(!arrow_mods_may_end_aliased(type))
    return NULL;

  if(has_note(errorf, alias_note_text))
    return NULL;

  // The value aliased is the arrow with every step but the last.
  cap_eph_op_t ops[2];
  size_t count = arrow_mods_ops(type, ops);
  ast_t* bare = ast_dup(type);
  ast_remove(arrow_mods(bare));

  for(size_t i = 0; (i + 1) < count; i++)
    arrow_mods_append(bare, ops[i], type);

  ast_error_frame(errorf, type,
    "%s %s %s. Pony has no syntax for `!` directly on a viewpoint",
    ast_print_type(type, opt->strtab), alias_note_text,
    ast_print_type(bare, opt->strtab));
  return bare;
}

void viewpoint_alias_target_note(errorframe_t* errorf, ast_t* sub,
  ast_t* super, pass_opt_t* opt)
{
  ast_t* written = viewpoint_alias_value_note(errorf, super, opt);

  if(written == NULL)
    return;

  // The viewpoint with the alias on its right side, L->R!, can be written.
  if(arrow_mods_empty(written))
  {
    ast_t* end = viewpoint_right_end(written);
    ast_t* aliased = alias(end, opt);

    if((aliased != NULL) && (aliased != end))
      ast_replace(&end, aliased);

    if((aliased != NULL) && is_subtype(sub, written, NULL, opt) &&
      is_subtype(super, written, NULL, opt))
    {
      ast_error_frame(errorf, super, "if the compiler inferred %s for a type "
        "argument or a local, write %s there instead",
        ast_print_type(super, opt->strtab), written_view_text(written, opt));
    }
  }

  ast_free_unattached(written);
}

void viewpoint_alias_note(errorframe_t* errorf, ast_t* sub, ast_t* super,
  pass_opt_t* opt)
{
  ast_t* bare = viewpoint_alias_value_note(errorf, sub, opt);

  if(bare == NULL)
    return;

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
  // it is bound to, not its alias. An alias of an alias has two bindings, and
  // the first one, which has the value itself, is the one to change.
  ast_t* value = ast_dup(sub);
  ast_remove(arrow_mods(value));
  const token_id lefts[] = {TK_VAL, TK_BOX};

  for(size_t i = 0; i < sizeof(lefts) / sizeof(lefts[0]); i++)
  {
    ast_t* written = written_view(sub, lefts[i]);
    bool holds = is_subtype(value, written, NULL, opt) &&
      is_subtype(written, super, NULL, opt);

    if(holds)
    {
      ast_error_frame(errorf, sub,
        "binding the value with the written type %s gives a type that fits "
        "here", written_view_text(written, opt));
    }

    ast_free_unattached(written);

    if(holds)
      break;
  }

  if(consumed != sub)
    ast_free_unattached(consumed);

  ast_free_unattached(value);
  ast_free_unattached(bare);
}

bool viewpoint_possible_caps_in(ast_t* type, const viewpoint_case_t* vcase,
  token_id* caps, token_id* ephs, int* count, pass_opt_t* opt)
{
  return possible_caps_impl(type, TK_CAP_READ, NULL, true, POSSIBLE_CAPS_EXACT,
    vcase, caps, ephs, count, opt);
}

bool viewpoint_one_cap_in(ast_t* type, const viewpoint_case_t* vcase,
  token_id* cap, token_id* eph, pass_opt_t* opt)
{
  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;

  if(!viewpoint_possible_caps_in(type, vcase, caps, ephs, &count, opt) ||
    (count == 0))
    return false;

  // Two names for one capability, such as val and val^, are one.
  for(int i = 0; i < count; i++)
  {
    cap_aliasing(&caps[i], &ephs[i]);

    if((caps[i] != caps[0]) || (ephs[i] != ephs[0]))
      return false;
  }

  *cap = caps[0];
  *eph = ephs[0];
  return true;
}

ast_t* viewpoint_right_end(ast_t* type)
{
  while(ast_id(type) == TK_ARROW)
    type = ast_childidx(type, 1);

  return type;
}

ast_t* viewpoint_arrow_target(ast_t* arrow)
{
  ast_t* target = viewpoint_right_end(arrow);

  if((ast_id(target) != TK_NOMINAL) && (ast_id(target) != TK_TYPEPARAMREF))
    return NULL;

  return target;
}

static ast_t* viewpoint_arrow_target_unfolded(ast_t* arrow, ast_t** owned)
{
  *owned = NULL;
  ast_t* cur = arrow;

  while(cur != NULL)
  {
    if(ast_id(cur) == TK_TYPEALIASREF)
    {
      ast_t* unfolded = typealias_unfold(cur);
      ast_free_unattached(*owned);
      *owned = unfolded;
      cur = unfolded;
      continue;
    }

    if(ast_id(cur) == TK_ARROW)
    {
      cur = ast_childidx(cur, 1);
      continue;
    }

    break;
  }

  if((cur != NULL) &&
    ((ast_id(cur) == TK_NOMINAL) || (ast_id(cur) == TK_TYPEPARAMREF)))
    return cur;

  ast_free_unattached(*owned);
  *owned = NULL;
  return NULL;
}

bool viewpoint_join_caps(const token_id* caps, const token_id* ephs, int count,
  bool upper, viewpoint_cap_map_t* map, token_id* out_cap, token_id* out_eph,
  bool* changed)
{
  if(changed != NULL)
    *changed = false;

  if(count == 0)
    return false;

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
      return false;
    }
  }

  *out_cap = cap;
  *out_eph = eph;
  return true;
}

// The innermost target of `arrow` with the bound of the capabilities in the
// list, as viewpoint_arrow_join_target gives it.
static ast_t* join_target(ast_t* arrow, const token_id* caps,
  const token_id* ephs, int count, bool upper, viewpoint_cap_map_t* map,
  capentry_kind_t kind, ast_t* pos, bool* changed)
{
  if(count == 0)
    return NULL;

  ast_t* owned = NULL;
  ast_t* target = viewpoint_arrow_target_unfolded(arrow, &owned);

  if(target == NULL)
    return NULL;

  token_id cap = TK_NONE;
  token_id eph = TK_NONE;

  if(!viewpoint_join_caps(caps, ephs, count, upper, map, &cap, &eph, changed))
  {
    ast_free_unattached(owned);
    return NULL;
  }

  ast_t* result = (kind == CAPENTRY_UNISOLATED) ?
    type_unisolated(target, cap, eph, pos) :
    convert_cap_and_ephemeral(target, cap, eph, kind, pos);
  ast_free_unattached(owned);
  return result;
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

  if(!viewpoint_possible_caps(arrow, caps, ephs, &count, opt))
    return NULL;

  return join_target(arrow, caps, ephs, count, upper, map, kind, pos, changed);
}

ast_t* viewpoint_arrow_lub_target(ast_t* arrow, capentry_kind_t kind,
  ast_t* pos, pass_opt_t* opt)
{
  return viewpoint_arrow_join_target(arrow, true, NULL, kind, pos, NULL, opt);
}

// The capabilities that the declared constraints allow. An iftype doesn't
// change the answer, so a type has the same steps recorded inside it and
// outside it.
static bool declared_caps(ast_t* type, token_id* caps, token_id* ephs,
  int* count, pass_opt_t* opt)
{
  return possible_caps_impl(type, TK_CAP_READ, NULL, true,
    POSSIBLE_CAPS_DECLARED, NULL, caps, ephs, count, opt);
}

// Whether `op`, an alias, gives the same capability on `right` as on the whole
// viewpoint. Compares them for each capability in `l_caps`, those of the left
// side, with each one that `right` can have. False when those of `right` aren't
// known. If the left side can be val and `right` can be iso, the two differ:
// (val->iso)! is a val, and val->(iso!) is a tag.
static bool arrow_right_takes_alias(const token_id* l_caps,
  const token_id* l_ephs, int l_count, ast_t* right, cap_eph_op_t op,
  pass_opt_t* opt)
{
  token_id r_caps[CAP_SPLIT_MAX];
  token_id r_ephs[CAP_SPLIT_MAX];
  int r_count = 0;

  if(!declared_caps(right, r_caps, r_ephs, &r_count, opt))
    return false;

  for(int i = 0; i < l_count; i++)
  {
    for(int j = 0; j < r_count; j++)
    {
      token_id whole_cap = r_caps[j];
      token_id whole_eph = r_ephs[j];
      token_id right_cap = r_caps[j];
      token_id right_eph = cap_apply_eph(r_caps[j], r_ephs[j], op);

      // A left side that can't be read through gives no value.
      if(!cap_view_upper(l_caps[i], l_ephs[i], &whole_cap, &whole_eph) ||
        !cap_view_upper(l_caps[i], l_ephs[i], &right_cap, &right_eph))
        continue;

      whole_eph = cap_apply_eph(whole_cap, whole_eph, op);
      cap_aliasing(&whole_cap, &whole_eph);
      cap_aliasing(&right_cap, &right_eph);

      if((whole_cap != right_cap) || (whole_eph != right_eph))
        return false;
    }
  }

  return true;
}

bool viewpoint_arrow_takes_whole_eph(ast_t* arrow, cap_eph_op_t op,
  pass_opt_t* opt)
{
  pony_assert(ast_id(arrow) == TK_ARROW);

  if(!arrow_mods_empty(arrow))
    return true;

  AST_GET_CHILDREN(arrow, left, right);
  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;

  if(!declared_caps(left, caps, ephs, &count, opt))
    return true;

  arrow_always_downgrade_left_caps(arrow, caps, ephs, &count, opt);

  for(int i = 0; i < count; i++)
  {
    token_id cap = caps[i];
    token_id eph = ephs[i];
    cap_aliasing(&cap, &eph);

    if((cap == TK_ISO) || (cap == TK_TRN))
      return true;
  }

  // For any other left side, consuming the right side gives the same result as
  // consuming the whole viewpoint. An unalias goes to the right side too, where
  // it undoes a `!`.
  return ((op == CAP_EPH_ALIAS) || (op == CAP_EPH_ALIAS_KEEP_EPH)) &&
    !arrow_right_takes_alias(caps, ephs, count, right, op, opt);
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
  if(!viewpoint_arrow_takes_whole_eph(arrow, op, opt))
    return VIEWPOINT_EPH_NOT_APPLICABLE;

  token_id before_caps[CAP_SPLIT_MAX];
  token_id before_ephs[CAP_SPLIT_MAX];
  int before_count = 0;
  bool before_listed = declared_caps(arrow, before_caps, before_ephs,
    &before_count, opt);
  ast_t* before = arrow_mods_empty(arrow) ? NULL : ast_dup(arrow_mods(arrow));

  arrow_mods_append(arrow, op, pos);

  token_id after_caps[CAP_SPLIT_MAX];
  token_id after_ephs[CAP_SPLIT_MAX];
  int after_count = 0;
  bool unchanged = before_listed &&
    declared_caps(arrow, after_caps, after_ephs, &after_count, opt) &&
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
  } else if(!arrow_mods_empty(arrow) &&
    arrow_mods_are_identity(arrow, POSSIBLE_CAPS_DECLARED, opt)) {
    ast_remove(arrow_mods(arrow));
  }

  ast_free_unattached(before);
  return unchanged ? VIEWPOINT_EPH_IDENTITY : (arrow_mods_empty(arrow) ?
    VIEWPOINT_EPH_IDENTITY : VIEWPOINT_EPH_RECORDED);
}

typedef struct view_unsat_origins_t
{
  astlist_t* all;
  astlist_t* top;
  bool has_opaque;
} view_unsat_origins_t;

typedef struct view_decl_unsat_state_t
{
  alias_memo_t* alias_seen[4];
  alias_memo_t* lambda_seen;
  const struct view_decl_unsat_state_t* outer;
  view_active_def_t* active_defs;
  size_t active_depth;
  astlist_t** lambda_con_seen;
  astlist_t** lambda_vp_yes;
  astlist_t** lambda_vp_no;
  astlist_t* rebound_tps;
  view_unsat_origins_t* origins;
  astlist_t** checked_ok;
  astlist_t** checked_unsat;
  bool* unfold_open;
  bool* saw_indet;
  bool preserve_alias_tp;
  pass_opt_t* opt;
} view_decl_unsat_state_t;

static bool type_cannot_have_declared_unsat(ast_t* type)
{
  if(type == NULL)
    return true;

  switch(ast_id(type))
  {
    case TK_NOMINAL:
    {
      ast_t* def = (ast_t*)ast_data(type);

      if(is_lambda_type_def(def))
        return false;

      ast_t* typeargs = ast_childidx(type, 2);
      return (typeargs == NULL) || (ast_id(typeargs) != TK_TYPEARGS);
    }

    case TK_TYPEPARAMREF:
      return !cap_series_ends_in_view(type);

    case TK_NONE:
    case TK_THISTYPE:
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
    case TK_CAP_SEND_STAR:
    case TK_CAP_ANY_STAR:
      return true;

    default:
      return false;
  }
}

static void view_unsat_origins_free(view_unsat_origins_t* o)
{
  astlist_free(o->all);
  astlist_free(o->top);
  o->all = NULL;
  o->top = NULL;
  o->has_opaque = false;
}

static bool view_unsat_origins_is_empty(const view_unsat_origins_t* o)
{
  return (o->all == NULL) && !o->has_opaque;
}

static bool alias_seen_contains(const view_decl_unsat_state_t* st, int slot,
  ast_t* type)
{
  for(const view_decl_unsat_state_t* cur = st; cur != NULL; cur = cur->outer)
  {
    const void* ignored = NULL;

    if(alias_memo_get(cur->alias_seen[slot], type, &ignored))
      return true;
  }

  return false;
}

static bool lambda_seen_contains(const view_decl_unsat_state_t* st,
  ast_t* type)
{
  for(const view_decl_unsat_state_t* cur = st; cur != NULL; cur = cur->outer)
  {
    const void* ignored = NULL;

    if(alias_memo_get(cur->lambda_seen, type, &ignored))
      return true;
  }

  return false;
}

typedef struct view_decl_unsat_ctx_t
{
  view_decl_unsat_state_t* st;
  bool in_nominal_typearg;
  bool check_nominal_typeargs;
  bool found;
} view_decl_unsat_ctx_t;

static void view_decl_unsat_state_free(view_decl_unsat_state_t* st)
{
  for(int i = 0; i < 4; i++)
    alias_memo_free(st->alias_seen[i]);

  alias_memo_free(st->lambda_seen);
}

static bool is_rebound_lambda_tp(astlist_t* rebound_tps, ast_t* def)
{
  if((def == NULL) || (rebound_tps == NULL))
    return false;

  ast_t* parent = ast_parent(def);

  if((parent == NULL) || (ast_id(parent) != TK_TYPEPARAMS))
    return false;

  return astlist_find(rebound_tps, parent) != NULL;
}

static bool type_has_viewpoint_declared_unsat_walk(ast_t* type,
  bool in_viewpoint, bool in_nominal_typearg, bool check_nominal_typeargs,
  view_decl_unsat_state_t* st);

static void view_decl_unsat_in_ctx(ast_t** typep, void* env)
{
  view_decl_unsat_ctx_t* ctx = (view_decl_unsat_ctx_t*)env;

  if(((ctx->st->origins != NULL) || !ctx->found) &&
    type_has_viewpoint_declared_unsat_walk(*typep, true,
      ctx->in_nominal_typearg, ctx->check_nominal_typeargs, ctx->st))
    ctx->found = true;
}

static bool type_may_have_viewpoint_rec(ast_t* type, ast_t** first_lambda,
  astlist_t** extra_lambdas, view_decl_unsat_state_t* st);

static bool lambda_apply_may_have_viewpoint_rec(ast_t* def,
  ast_t** first_lambda, astlist_t** extra_lambdas,
  view_decl_unsat_state_t* st)
{
  if(!is_lambda_type_def(def))
    return false;

  if((st->lambda_vp_yes != NULL) &&
    (astlist_find(*st->lambda_vp_yes, def) != NULL))
    return true;

  if((st->lambda_vp_no != NULL) &&
    (astlist_find(*st->lambda_vp_no, def) != NULL))
    return false;

  if(*first_lambda == def)
    return false;

  if(*first_lambda == NULL)
  {
    *first_lambda = def;
  } else {
    if(astlist_find(*extra_lambdas, def) != NULL)
      return false;

    *extra_lambdas = astlist_push(*extra_lambdas, def);
  }

  ast_t* members = ast_childidx(def, 4);
  ast_t* apply = (members != NULL) ? ast_child(members) : NULL;

  if((apply == NULL) || (ast_id(apply) != TK_FUN))
    return false;

  for(ast_t* tp = ast_child(ast_childidx(apply, 2)); tp != NULL;
    tp = ast_sibling(tp))
  {
    if(type_may_have_viewpoint_rec(ast_childidx(tp, 1), first_lambda,
        extra_lambdas, st) ||
      type_may_have_viewpoint_rec(ast_childidx(tp, 2), first_lambda,
        extra_lambdas, st))
      return true;
  }

  for(ast_t* p = ast_child(ast_childidx(apply, 3)); p != NULL;
    p = ast_sibling(p))
  {
    if(type_may_have_viewpoint_rec(ast_childidx(p, 1), first_lambda,
        extra_lambdas, st))
      return true;
  }

  return type_may_have_viewpoint_rec(ast_childidx(apply, 4), first_lambda,
    extra_lambdas, st);
}

static bool type_may_have_viewpoint_rec(ast_t* type, ast_t** first_lambda,
  astlist_t** extra_lambdas, view_decl_unsat_state_t* st)
{
  if(type == NULL)
    return false;

  switch(ast_id(type))
  {
    case TK_ARROW:
      return true;

    case TK_TYPEALIASREF:
    {
      ast_t* def = (ast_t*)ast_data(type);

      if((def == NULL) || (ast_id(def) != TK_TYPE))
        return false;

      return typealias_body_has_arrow(def) ||
        type_may_have_viewpoint_rec(ast_childidx(type, 1), first_lambda,
          extra_lambdas, st);
    }

    case TK_TYPEPARAMREF:
      return cap_series_ends_in_view(type);

    case TK_NOMINAL:
    {
      ast_t* def = (ast_t*)ast_data(type);

      if(lambda_apply_may_have_viewpoint_rec(def, first_lambda, extra_lambdas,
        st))
        return true;

      return type_may_have_viewpoint_rec(ast_childidx(type, 2), first_lambda,
        extra_lambdas, st);
    }

    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
      return type_may_have_viewpoint_rec(ast_child(type), first_lambda,
        extra_lambdas, st);

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    case TK_TYPEARGS:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(type_may_have_viewpoint_rec(child, first_lambda, extra_lambdas, st))
          return true;
      }

      return false;

    default:
      return false;
  }
}

static bool type_may_have_viewpoint(ast_t* type, view_decl_unsat_state_t* st)
{
  ast_t* first_lambda = NULL;
  astlist_t* extra_lambdas = NULL;
  bool found = type_may_have_viewpoint_rec(type, &first_lambda,
    &extra_lambdas, st);
  astlist_free(extra_lambdas);
  return found;
}

static bool lambda_apply_may_have_viewpoint_cached(ast_t* def,
  view_decl_unsat_state_t* st)
{
  if((st->lambda_vp_yes != NULL) &&
    (astlist_find(*st->lambda_vp_yes, def) != NULL))
    return true;

  if((st->lambda_vp_no != NULL) &&
    (astlist_find(*st->lambda_vp_no, def) != NULL))
    return false;

  ast_t* first_lambda = NULL;
  astlist_t* extra_lambdas = NULL;
  bool found = lambda_apply_may_have_viewpoint_rec(def, &first_lambda,
    &extra_lambdas, st);
  astlist_free(extra_lambdas);

  if(found && (st->lambda_vp_yes != NULL))
    *st->lambda_vp_yes = astlist_push(*st->lambda_vp_yes, def);
  else if(!found && (st->lambda_vp_no != NULL))
    *st->lambda_vp_no = astlist_push(*st->lambda_vp_no, def);

  return found;
}

static bool type_has_lambda_or_lambda_alias(ast_t* type)
{
  if(type == NULL)
    return false;

  switch(ast_id(type))
  {
    case TK_NOMINAL:
    {
      ast_t* def = (ast_t*)ast_data(type);

      if(is_lambda_type_def(def))
        return true;

      return type_has_lambda_or_lambda_alias(ast_childidx(type, 2));
    }

    case TK_TYPEALIASREF:
    {
      ast_t* def = (ast_t*)ast_data(type);

      if((def != NULL) && (ast_id(def) == TK_TYPE) &&
        typealias_body_has_lambda(def))
        return true;

      return type_has_lambda_or_lambda_alias(ast_childidx(type, 1));
    }

    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
      return type_has_lambda_or_lambda_alias(ast_child(type));

    case TK_ARROW:
      return type_has_lambda_or_lambda_alias(ast_child(type)) ||
        type_has_lambda_or_lambda_alias(ast_childidx(type, 1));

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    case TK_TYPEARGS:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(type_has_lambda_or_lambda_alias(child))
          return true;
      }

      return false;

    default:
      return false;
  }
}

static bool type_has_isect_or_isect_alias(ast_t* type)
{
  if(type == NULL)
    return false;

  switch(ast_id(type))
  {
    case TK_ISECTTYPE:
      return true;

    case TK_TYPEALIASREF:
      return typealias_contains_isect(type) ||
        type_has_isect_or_isect_alias(ast_childidx(type, 1));

    case TK_NOMINAL:
      return type_has_isect_or_isect_alias(ast_childidx(type, 2));

    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
      return type_has_isect_or_isect_alias(ast_child(type));

    case TK_ARROW:
      return type_has_isect_or_isect_alias(ast_child(type)) ||
        type_has_isect_or_isect_alias(ast_childidx(type, 1));

    case TK_UNIONTYPE:
    case TK_TUPLETYPE:
    case TK_TYPEARGS:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(type_has_isect_or_isect_alias(child))
          return true;
      }

      return false;

    default:
      return false;
  }
}

static bool typeargs_may_carry_unsat_origin(bool has_args, ast_t* typeargs)
{
  return has_args &&
    (type_has_typeparamref(typeargs) ||
      type_has_lambda_or_lambda_alias(typeargs) ||
      type_has_isect_or_isect_alias(typeargs));
}

static bool unsat_mark_opaque_or_indet(view_decl_unsat_state_t* st)
{
  if(st->origins != NULL)
  {
    st->origins->has_opaque = true;
    return true;
  }

  if(st->saw_indet != NULL)
  {
    *st->saw_indet = true;
    return false;
  }

  return true;
}

static void record_declared_unsat_origin(ast_t* origin_key,
  bool in_nominal_typearg, view_decl_unsat_state_t* st)
{
  if((origin_key == NULL) || (st->origins == NULL))
    return;

  if(astlist_find(st->origins->all, origin_key) == NULL)
    st->origins->all = astlist_push(st->origins->all, origin_key);

  if(!in_nominal_typearg &&
    (astlist_find(st->origins->top, origin_key) == NULL))
    st->origins->top = astlist_push(st->origins->top, origin_key);
}

static bool type_has_viewpoint_declared_unsat_walk(ast_t* type,
  bool in_viewpoint, bool in_nominal_typearg, bool check_nominal_typeargs,
  view_decl_unsat_state_t* st)
{
  if(type == NULL)
    return false;

  switch(ast_id(type))
  {
    case TK_TYPEPARAMREF:
    {
      if(!(in_viewpoint || cap_series_ends_in_view(type)))
        return false;

      ast_t* def = (ast_t*)ast_data(type);
      bool is_rebound = is_rebound_lambda_tp(st->rebound_tps, def);
      ast_t* persist_def = def;

      if(!is_rebound)
      {
        ast_t* canon = declared_typeparam_def(def);

        if(canon != NULL)
          def = canon;

        persist_def = def;
      }

      bool is_lambda_local = is_rebound ||
        is_lambda_method_typeparam(persist_def);

      if(!is_rebound && (persist_def != NULL) && (st->checked_ok != NULL) &&
        (astlist_find(*st->checked_ok, persist_def) != NULL))
        return false;

      bool cached_unsat = !is_rebound && (persist_def != NULL) &&
        (st->saw_indet == NULL) && (st->checked_unsat != NULL) &&
        (astlist_find(*st->checked_unsat, persist_def) != NULL);

      if(!cached_unsat)
      {
        guard_rel_t rel = single_declared_tp_unsat_rel(def,
          st->preserve_alias_tp, st->unfold_open, st->opt);

        if(rel == GUARD_REL_NO)
        {
          if(!is_rebound && (persist_def != NULL) && (st->checked_ok != NULL))
            *st->checked_ok = astlist_push(*st->checked_ok, persist_def);

          return false;
        }

        if((rel == GUARD_REL_INDETERMINATE) && (st->saw_indet != NULL))
        {
          *st->saw_indet = true;

          if(!is_rebound && (persist_def != NULL) && (st->checked_ok != NULL) &&
            (st->origins == NULL))
            *st->checked_ok = astlist_push(*st->checked_ok, persist_def);

          return false;
        }

        if(!is_rebound && (persist_def != NULL) && (st->saw_indet == NULL) &&
          (st->checked_unsat != NULL))
          *st->checked_unsat = astlist_push(*st->checked_unsat, persist_def);
      }

      if(st->origins != NULL)
      {
        if(persist_def == NULL)
        {
          st->origins->has_opaque = true;
        } else if(is_lambda_local) {
          if((def != NULL) && (st->lambda_con_seen != NULL) &&
            (astlist_find(*st->lambda_con_seen, def) == NULL))
          {
            ast_t* popped = NULL;
            *st->lambda_con_seen = astlist_push(*st->lambda_con_seen, def);
            type_has_viewpoint_declared_unsat_walk(ast_childidx(def, 1), true,
              true, true, st);
            *st->lambda_con_seen = astlist_pop(*st->lambda_con_seen, &popped);
          }

          if(is_rebound)
            st->origins->has_opaque = true;
          else
            record_declared_unsat_origin(persist_def, in_nominal_typearg, st);
        } else {
          record_declared_unsat_origin(persist_def, in_nominal_typearg, st);
        }
      }

      return true;
    }

    case TK_ARROW:
    {
      AST_GET_CHILDREN(type, left, right);
      bool found = type_has_viewpoint_declared_unsat_walk(left, true,
        in_nominal_typearg, check_nominal_typeargs, st);

      if(found && (st->origins == NULL))
        return true;

      if(type_has_viewpoint_declared_unsat_walk(right, true,
        in_nominal_typearg, check_nominal_typeargs, st))
      {
        found = true;

        if(st->origins == NULL)
          return true;
      }

      view_decl_unsat_ctx_t ctx = {
        st, in_nominal_typearg, check_nominal_typeargs, found
      };
      viewpoint_ctx_each_type(type, view_decl_unsat_in_ctx, &ctx);
      return ctx.found;
    }

    case TK_NOMINAL:
    {
      if(!check_nominal_typeargs)
        return false;

      ast_t* def = (ast_t*)ast_data(type);
      ast_t* typeargs = ast_childidx(type, 2);
      bool has_args = (typeargs != NULL) && (ast_id(typeargs) == TK_TYPEARGS);
      bool found = false;

      if(!is_lambda_type_def(def))
      {
        if(has_args)
        {
          for(ast_t* child = ast_child(typeargs); child != NULL;
            child = ast_sibling(child))
          {
            if(type_has_viewpoint_declared_unsat_walk(child, false, true, true,
              st))
            {
              found = true;

              if(st->origins == NULL)
                return true;
            }
          }
        }

        return found;
      }

      if(lambda_seen_contains(st, type))
        return false;

      ast_t* members = ast_childidx(def, 4);
      ast_t* apply = (members != NULL) ? ast_child(members) : NULL;

      if((apply == NULL) || (ast_id(apply) != TK_FUN))
        return false;

      ast_t* def_tps = ast_childidx(def, 1);
      bool lambda_has_m_tps = (ast_child(ast_childidx(apply, 2)) != NULL);

      if(active_def_at_limit(st->active_defs, def, def_tps, st->active_depth))
      {
        if(typeargs_may_carry_unsat_origin(has_args, typeargs) ||
          ((!has_args || lambda_has_m_tps) &&
            lambda_apply_may_have_viewpoint_cached(def, st)))
          return unsat_mark_opaque_or_indet(st);

        return false;
      }

      if(!lambda_apply_may_have_viewpoint_cached(def, st) &&
        (!has_args || !type_may_have_viewpoint(typeargs, st)))
        return false;

      alias_memo_add(&st->lambda_seen, type, NULL);
      ast_t* reified = NULL;
      ast_t* sig = apply;
      ast_t* reified_m_tps = NULL;
      bool pushed_rebound = false;

      if((def_tps != NULL) && (ast_id(def_tps) == TK_TYPEPARAMS) && has_args)
      {
        ensure_unfold_open(st->unfold_open);
        reified = reify_defer_arrows(apply, def_tps, typeargs, st->opt, true);
        sig = reified;

        if(reified != NULL)
        {
          ast_t* orig_m_tps = ast_childidx(apply, 2);
          reified_m_tps = ast_childidx(reified, 2);

          if((orig_m_tps != NULL) && (ast_id(orig_m_tps) == TK_TYPEPARAMS) &&
            (ast_child(orig_m_tps) != NULL) && (reified_m_tps != NULL) &&
            (ast_id(reified_m_tps) == TK_TYPEPARAMS))
          {
            subtype_temp_typeparam_enter();
            guard_rebind_method_typeparams(reified, orig_m_tps, reified_m_tps);
            pushed_rebound = true;
          }
        }
      }

      if(sig == NULL)
      {
        if(typeargs_may_carry_unsat_origin(has_args, typeargs) ||
          ((!has_args || lambda_has_m_tps) &&
            lambda_apply_may_have_viewpoint_cached(def, st)))
          return unsat_mark_opaque_or_indet(st);

        return false;
      }

      {
        view_active_def_t active_frame = {def, st->active_defs};
        astlist_t* local_rebound = pushed_rebound ?
          astlist_push(st->rebound_tps, reified_m_tps) : st->rebound_tps;
        view_decl_unsat_state_t local_st = {
          {NULL, NULL, NULL, NULL}, NULL, st, &active_frame,
          st->active_depth + 1, st->lambda_con_seen, st->lambda_vp_yes,
          st->lambda_vp_no, local_rebound, st->origins, st->checked_ok,
          st->checked_unsat, st->unfold_open, st->saw_indet,
          st->preserve_alias_tp, st->opt
        };
        view_decl_unsat_state_t* walk_st = st;

        if(pushed_rebound)
        {
          walk_st = &local_st;
        } else {
          st->active_defs = &active_frame;
          st->active_depth++;
        }

        ast_t* m_tps = ast_childidx(sig, 2);

        for(ast_t* tp = ast_child(m_tps); tp != NULL; tp = ast_sibling(tp))
        {
          if(type_has_viewpoint_declared_unsat_walk(ast_childidx(tp, 1), false,
            true, true, walk_st))
            found = true;

          if((!found || (walk_st->origins != NULL)) &&
            type_has_viewpoint_declared_unsat_walk(ast_childidx(tp, 2), false,
            true, true, walk_st))
            found = true;

          if(found && (walk_st->origins == NULL))
            break;
        }

        if(!found || (walk_st->origins != NULL))
        {
          ast_t* params = ast_childidx(sig, 3);

          for(ast_t* p = ast_child(params); p != NULL; p = ast_sibling(p))
          {
            if(type_has_viewpoint_declared_unsat_walk(ast_childidx(p, 1),
              false, true, true, walk_st))
            {
              found = true;

              if(walk_st->origins == NULL)
                break;
            }
          }
        }

        if((!found || (walk_st->origins != NULL)) &&
          type_has_viewpoint_declared_unsat_walk(ast_childidx(sig, 4), false,
          true, true, walk_st))
          found = true;

        if(pushed_rebound)
        {
          ast_t* popped = NULL;
          local_rebound = astlist_pop(local_rebound, &popped);
          view_decl_unsat_state_free(&local_st);
          subtype_temp_typeparam_leave();
        } else {
          st->active_depth--;
          st->active_defs = active_frame.prev;
        }

        ast_free_unattached(reified);
      }

      return found;
    }

    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
      return type_has_viewpoint_declared_unsat_walk(ast_child(type),
        in_viewpoint, in_nominal_typearg, check_nominal_typeargs, st);

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    {
      bool found = false;

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(type_has_viewpoint_declared_unsat_walk(child, in_viewpoint,
          in_nominal_typearg, check_nominal_typeargs, st))
        {
          found = true;

          if(st->origins == NULL)
            return true;
        }
      }

      return found;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* def = (ast_t*)ast_data(type);

      if((def == NULL) || (ast_id(def) != TK_TYPE))
        return false;

      bool body_has_arrow = check_nominal_typeargs ?
        typealias_body_has_arrow(def) :
        typealias_body_has_cap_reachable_arrow(def);
      ast_t* typeargs = ast_childidx(type, 1);
      bool has_args = (typeargs != NULL) && (ast_id(typeargs) == TK_TYPEARGS);

      if(!body_has_arrow && !has_args)
        return false;

      bool has_lambda = check_nominal_typeargs &&
        typealias_body_has_lambda(def);

      // Parameterless, lambda-free aliases have no type parameters to inspect.
      if(body_has_arrow && !has_args && !has_lambda)
        return false;

      bool must_unfold = body_has_arrow;

      if(must_unfold && has_args && !has_lambda &&
        (ast_childcount(typeargs) == ast_childcount(ast_childidx(def, 1))) &&
        !type_has_typeparamref(typeargs) &&
        !type_has_lambda_or_lambda_alias(typeargs))
        return false;

      if(!must_unfold)
      {
        token_id cap = ast_id(ast_childidx(type, 2));
        bool needs_unfold_if_vp = (cap != TK_NONE) ||
          typealias_has_body_cap(def) || has_lambda;

        if(needs_unfold_if_vp)
        {
          must_unfold = type_may_have_viewpoint(typeargs, st);

          if(!must_unfold && !in_viewpoint)
            return false;
        }
      }

      bool hit_limit = false;

      if(must_unfold)
      {
        int slot = (in_viewpoint ? 2 : 0) | (in_nominal_typearg ? 1 : 0);

        if(alias_seen_contains(st, slot, type))
          return false;

        if(!active_def_at_limit(st->active_defs, def, ast_childidx(def, 1),
          st->active_depth))
        {
          alias_memo_add(&st->alias_seen[slot], type, NULL);
          ensure_unfold_open(st->unfold_open);
          ast_t* unfolded = typealias_unfold_nested(type);

          if(unfolded != NULL)
          {
            view_active_def_t active_frame = {def, st->active_defs};
            st->active_defs = &active_frame;
            st->active_depth++;
            bool found = type_has_viewpoint_declared_unsat_walk(unfolded,
              in_viewpoint, in_nominal_typearg, check_nominal_typeargs, st);
            st->active_depth--;
            st->active_defs = active_frame.prev;
            ast_free_unattached(unfolded);
            return found;
          }
        }

        hit_limit = true;

        if(typeargs_may_carry_unsat_origin(has_args, typeargs) ||
          (!has_args && has_lambda && body_has_arrow))
        {
          if(unsat_mark_opaque_or_indet(st) && (st->origins == NULL))
            return true;
        }
      }

      bool found = hit_limit && (st->origins != NULL) &&
        st->origins->has_opaque;

      if(!has_args)
        return found;
      size_t idx = 0;

      for(ast_t* arg = ast_child(typeargs); arg != NULL;
        arg = ast_sibling(arg), idx++)
      {
        alias_paths_t paths = typealias_param_paths(def, idx);

        if(paths == 0)
          continue;

        alias_paths_t check_paths = check_nominal_typeargs ?
          paths : alias_paths_without(paths, ALIAS_PATH_NOMINAL);

        if(check_paths == 0)
          continue;

        bool has_top_path =
          (alias_paths_without(paths, ALIAS_PATH_NOMINAL) != 0);
        bool arg_in_nom = has_top_path ? in_nominal_typearg : true;
        bool arg_in_view = (has_top_path && in_viewpoint) ||
          (hit_limit && body_has_arrow) ||
          (alias_paths_with(check_paths, ALIAS_PATH_ARROW_LEFT) != 0);

        if(type_has_viewpoint_declared_unsat_walk(arg, arg_in_view, arg_in_nom,
          has_top_path ? check_nominal_typeargs : true, st))
        {
          found = true;

          if(st->origins == NULL)
            return true;
        }
      }

      return found;
    }

    default:
      return false;
  }
}

typedef struct view_unsat_session_t
{
  view_opt_scope_t opt_scope;
  astlist_t* lambda_con_seen;
  astlist_t* checked_ok;
  astlist_t* checked_unsat;
  astlist_t* lambda_vp_yes;
  astlist_t* lambda_vp_no;
  bool unfold_open;
  pass_opt_t* opt;
} view_unsat_session_t;

static view_unsat_session_t view_unsat_session_begin(pass_opt_t* opt)
{
  view_unsat_session_t sess = {
    view_opt_scope_begin(opt), NULL, NULL, NULL, NULL, NULL, false, opt
  };
  return sess;
}

static void view_unsat_session_end(view_unsat_session_t* sess)
{
  if(sess->unfold_open)
    unfold_scope_end();

  view_opt_scope_end(sess->opt_scope);
  astlist_free(sess->lambda_con_seen);
  astlist_free(sess->checked_ok);
  astlist_free(sess->checked_unsat);
  astlist_free(sess->lambda_vp_yes);
  astlist_free(sess->lambda_vp_no);
}

bool viewpoint_type_has_declared_unsat_ex(ast_t* type,
  bool check_nominal_typeargs, bool* saw_indet, pass_opt_t* opt)
{
  if(saw_indet != NULL)
    *saw_indet = false;

  if(type_cannot_have_declared_unsat(type))
    return false;

  view_unsat_session_t sess = view_unsat_session_begin(opt);
  view_decl_unsat_state_t st = {
    {NULL, NULL, NULL, NULL}, NULL, NULL, NULL, 0, &sess.lambda_con_seen,
    &sess.lambda_vp_yes, &sess.lambda_vp_no, NULL, NULL, &sess.checked_ok,
    (saw_indet == NULL) ? &sess.checked_unsat : NULL, &sess.unfold_open,
    saw_indet, false, sess.opt
  };
  bool found = type_has_viewpoint_declared_unsat_walk(type, false, false,
    check_nominal_typeargs, &st);
  view_decl_unsat_state_free(&st);
  view_unsat_session_end(&sess);
  return found;
}

bool viewpoint_type_has_declared_unsat(ast_t* type,
  bool check_nominal_typeargs, pass_opt_t* opt)
{
  return viewpoint_type_has_declared_unsat_ex(type, check_nominal_typeargs,
    NULL, opt);
}

bool viewpoint_arrow_origin_has_declared_unsat(ast_t* arrow, pass_opt_t* opt)
{
  if((arrow == NULL) || (ast_id(arrow) != TK_ARROW))
    return false;

  return viewpoint_origin_simplify_unsatisfiable(ast_child(arrow), opt);
}

static bool origins_missing(astlist_t* before, astlist_t* after)
{
  for(astlist_t* p = before; p != NULL; p = astlist_next(p))
  {
    if(astlist_find(after, astlist_data(p)) == NULL)
      return true;
  }

  return false;
}

static bool unsat_origins_missing(const view_unsat_origins_t* before,
  const view_unsat_origins_t* after)
{
  return before->has_opaque || origins_missing(before->all, after->all) ||
    origins_missing(before->top, after->top);
}

static void collect_declared_unsat_origins(ast_t* type,
  view_unsat_origins_t* out, view_unsat_session_t* sess)
{
  if(type_cannot_have_declared_unsat(type))
    return;

  view_decl_unsat_state_t st = {
    {NULL, NULL, NULL, NULL}, NULL, NULL, NULL, 0, &sess->lambda_con_seen,
    &sess->lambda_vp_yes, &sess->lambda_vp_no, NULL, out, &sess->checked_ok,
    &sess->checked_unsat, &sess->unfold_open, NULL, true, sess->opt
  };
  type_has_viewpoint_declared_unsat_walk(type, false, false, true, &st);
  view_decl_unsat_state_free(&st);
}

bool viewpoint_erases_declared_unsat_origin(ast_t* before_type,
  ast_t* after_type, pass_opt_t* opt)
{
  if((before_type == after_type) ||
    type_cannot_have_declared_unsat(before_type))
    return false;

  view_unsat_session_t sess = view_unsat_session_begin(opt);
  view_unsat_origins_t before = {NULL, NULL, false};
  view_unsat_origins_t after = {NULL, NULL, false};

  collect_declared_unsat_origins(before_type, &before, &sess);

  bool erased = false;

  if(!view_unsat_origins_is_empty(&before) &&
    !type_same_tree(before_type, after_type))
  {
    if(before.has_opaque)
    {
      erased = true;
    } else {
      collect_declared_unsat_origins(after_type, &after, &sess);
      erased = unsat_origins_missing(&before, &after);
    }
  }

  view_unsat_origins_free(&before);
  view_unsat_origins_free(&after);
  view_unsat_session_end(&sess);
  return erased;
}

guard_rel_t viewpoint_same_declared_unsat_origins(ast_t* a, ast_t* b,
  pass_opt_t* opt)
{
  if((a == b) ||
    (type_cannot_have_declared_unsat(a) &&
      type_cannot_have_declared_unsat(b)) ||
    type_same_tree(a, b))
    return GUARD_REL_YES;

  view_unsat_session_t sess = view_unsat_session_begin(opt);
  view_unsat_origins_t a_orig = {NULL, NULL, false};
  view_unsat_origins_t b_orig = {NULL, NULL, false};

  collect_declared_unsat_origins(a, &a_orig, &sess);
  collect_declared_unsat_origins(b, &b_orig, &sess);

  guard_rel_t same = GUARD_REL_YES;

  if(a_orig.has_opaque || b_orig.has_opaque)
    same = GUARD_REL_INDETERMINATE;
  else if(unsat_origins_missing(&a_orig, &b_orig) ||
    unsat_origins_missing(&b_orig, &a_orig))
    same = GUARD_REL_NO;

  view_unsat_origins_free(&a_orig);
  view_unsat_origins_free(&b_orig);
  view_unsat_session_end(&sess);
  return same;
}

static void collect_arrow_spine_origins(ast_t* node, unsat_walk_t* w)
{
  if(node == NULL)
    return;

  switch(ast_id(node))
  {
    case TK_ARROW:
      walk_type_for_unsat(ast_child(node), w);
      collect_arrow_spine_origins(ast_childidx(node, 1), w);
      break;

    case TK_TYPEALIASREF:
    {
      ast_t* def = (ast_t*)ast_data(node);
      ast_t* typeargs = ast_childidx(node, 1);

      if((def != NULL) && (ast_id(def) == TK_TYPE) &&
        typealias_body_has_cap_reachable_arrow(def) &&
        (typeargs != NULL) && (ast_id(typeargs) == TK_TYPEARGS) &&
        type_has_typeparamref(typeargs))
        walk_type_for_unsat(node, w);

      collect_arrow_spine_origins(typeargs, w);
      break;
    }

    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
      collect_arrow_spine_origins(ast_child(node), w);
      break;

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    case TK_TYPEARGS:
      for(ast_t* child = ast_child(node); child != NULL;
        child = ast_sibling(child))
        collect_arrow_spine_origins(child, w);
      break;

    default:
      break;
  }
}

bool viewpoint_arrow_origin_deferred_in_flatten(ast_t* arrow)
{
  unsat_walk_t w = {NULL, NULL, NULL, 0, false, false, false, false};
  collect_arrow_spine_origins(arrow, &w);
  alias_memo_free(w.seen);

  if(!w.has_any_tp)
  {
    astlist_free(w.defs);
    return false;
  }

  bool deferred = w.has_unresolved;

  for(astlist_t* p = w.defs; !deferred && (p != NULL); p = astlist_next(p))
  {
    ast_t* target = NULL;
    ast_t* con = NULL;
    ast_t* decl = NULL;

    if(!resolve_declared_unsat_target(astlist_data(p), &target, NULL, &con,
      &decl) || (con != decl) ||
      !declared_constraint_is_simple_satisfiable(target))
      deferred = true;
  }

  astlist_free(w.defs);
  return deferred;
}

// Whether `type` has a viewpoint through `this` that the compiler can't decide
// on. Doesn't look into the aliases in it, or at their type arguments.
static bool view_is_undecided(ast_t* type, pass_opt_t* opt)
{
  undecided_view = false;
  ast_t* simplified = viewpoint_simplify_in_type(type, opt);

  if(simplified != type)
    ast_free_unattached(simplified);

  return undecided_view;
}

// A recursive alias can expand to itself with its arguments in every order, so
// the number of types to look at can be the factorial of the number of
// arguments. A type that needs more than this many of them is an error.
#define MAX_UNDECIDED_UNFOLDS 8192

typedef struct undecided_walk_t
{
  alias_memo_t* seen;
  // What the aliases expand to. `seen` uses these.
  astlist_t* unfolded;
  size_t unfold_count;
  bool over_limit;
} undecided_walk_t;

// Whether an alias in `type` expands to a type that has an undecided viewpoint
// through `this`. Also returns true, and sets `over_limit`, if there are too
// many types to look at.
static bool alias_is_undecided(ast_t* type, undecided_walk_t* w,
  pass_opt_t* opt)
{
  // The body of an alias can't name `this`.
  if(!type_contains_any_this(type))
    return false;

  if(ast_id(type) != TK_TYPEALIASREF)
  {
    for(ast_t* child = ast_child(type); child != NULL;
      child = ast_sibling(child))
    {
      if(alias_is_undecided(child, w, opt))
        return true;
    }

    return false;
  }

  const void* ignored;

  if(alias_memo_get(w->seen, type, &ignored))
    return false;

  alias_memo_add(&w->seen, type, NULL);

  if(w->unfold_count == MAX_UNDECIDED_UNFOLDS)
  {
    w->over_limit = true;
    return true;
  }

  ast_t* unfolded = typealias_unfold_nested(type);

  if(unfolded == NULL)
    return false;

  w->unfold_count++;
  w->unfolded = astlist_push(w->unfolded, unfolded);
  return view_is_undecided(unfolded, opt) ||
    alias_is_undecided(unfolded, w, opt);
}

bool viewpoint_report_undecided(pass_opt_t* opt, ast_t* pos, ast_t* type)
{
  if((type == NULL) || opt->check.ignore_undecided_views)
    return false;

  if(ast_id(type) == TK_FUNTYPE)
  {
    AST_GET_CHILDREN(type, cap, typeparams, params, result);

    for(ast_t* typeparam = ast_child(typeparams); typeparam != NULL;
      typeparam = ast_sibling(typeparam))
    {
      if(viewpoint_report_undecided(opt, pos, ast_childidx(typeparam, 1)))
        return true;
    }

    for(ast_t* param = ast_child(params); param != NULL;
      param = ast_sibling(param))
    {
      ast_t* p_type = (ast_id(param) == TK_PARAM) ? ast_childidx(param, 1) :
        param;

      if(viewpoint_report_undecided(opt, pos, p_type))
        return true;
    }

    return viewpoint_report_undecided(opt, pos, result);
  }

  if(!type_contains_any_this(type))
    return false;

  // A viewpoint in `type` has no other type parameters than `type` does. So if
  // all the constraints can be met, there is no need to look at each viewpoint.
  if(!type_simplify_unsatisfiable(type, NULL, true, opt))
    return false;

  bool undecided = view_is_undecided(type, opt);
  undecided_walk_t w = {NULL, NULL, 0, false};

  if(!undecided)
  {
    undecided = alias_is_undecided(type, &w, opt);
    alias_memo_free(w.seen);

    for(astlist_t* p = w.unfolded; p != NULL; p = astlist_next(p))
      ast_free_unattached(astlist_data(p));

    astlist_free(w.unfolded);
  }

  if(undecided)
  {
    // An arrow can have the position of its `->`.
    while(ast_id(pos) == TK_ARROW)
      pos = ast_child(pos);

    ast_error(opt->check.errors, pos,
      "can't determine whether 'this->' can be removed from the type %s",
      ast_print_type(type, opt->strtab));

    if(w.over_limit)
    {
      ast_error_continue(opt->check.errors, pos,
        "the type aliases in it expand to more than %d types",
        MAX_UNDECIDED_UNFOLDS);
    } else {
      ast_error_continue(opt->check.errors, pos,
        "a check of the constraints on its type parameters stopped before it "
        "decided. If an iftype applies here, its condition is one of those "
        "constraints");
    }
  }

  return undecided;
}
