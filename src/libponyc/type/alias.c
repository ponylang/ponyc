#include "alias.h"
#include "assemble.h"
#include "cap.h"
#include "compattype.h"
#include "guard.h"
#include "reify.h"
#include "subtype.h"
#include "type_pairs.h"
#include "typealias.h"
#include "typeparam.h"
#include "union_fold.h"
#include "viewpoint.h"
#include "../ast/token.h"
#include "../ast/astbuild.h"
#include "../pass/expr.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <string.h>

typedef enum recovery_t
{
  RECOVERY_NONE,
  RECOVERY_LIFTED_IMMUTABLE,
  RECOVERY_LIFTED_MUTABLE,
  RECOVERY_KEPT_MUTABLE
} recovery_t;

// Elements of one recovered tuple can share objects. Of the elements that can
// be ref or box, either all are lifted to val, all are kept as they are, or
// there is only one and it is lifted to iso or trn. Sendable elements can sit
// beside any of these.
static bool tuple_elem_add(recovery_t* state, recovery_t elem)
{
  if((*state != RECOVERY_NONE) &&
    ((*state != elem) || (elem == RECOVERY_LIFTED_MUTABLE)))
    return false;

  *state = elem;
  return true;
}

static ast_t* alias_single(ast_t* type, bool keep_ephemeral)
{
  if((ast_id(type) == TK_TYPEPARAMREF) && !cap_series_empty(type) &&
    !cap_series_ends_in_view(type) && cap_series_has_conversion(type))
  {
    token_id orig_cap = cap_series_last_conversion_result(type);
    token_id orig_eph = type_eph(type);
    bool keeps_eph = cap_series_conversion_keeps_eph(type);

    if((orig_cap != TK_NONE) && !is_cap_set(orig_cap) &&
      (!keeps_eph || (orig_eph == TK_EPHEMERAL)))
    {
      token_id c_cap = orig_cap;
      token_id c_eph = orig_eph;

      if(c_eph == TK_EPHEMERAL)
      {
        if(!keep_ephemeral)
          c_eph = TK_NONE;
      } else if((c_cap == TK_ISO) || (c_cap == TK_TRN)) {
        // Defer folding `iso!`/`trn!` on a type alias's own type parameters
        // so forwarding aliases (`type Wrap[Z] is DefaultIsoBang[Z]`) keep the
        // pre-alias capability for bare-type rejection at use sites.
        if(is_alias_typeparam((ast_t*)ast_data(type)) &&
          cap_series_written_result(type, NULL, NULL))
        {
          if(orig_eph == TK_ALIASED)
            return type;

          ast_t* dup = ast_dup(type);
          type_set_eph(dup, TK_ALIASED);
          return dup;
        }

        c_cap = (c_cap == TK_ISO) ? TK_TAG : TK_BOX;
        c_eph = TK_NONE;
      } else if(!keep_ephemeral) {
        c_eph = TK_NONE;
      }

      if((c_cap == orig_cap) && (c_eph == orig_eph))
        return type;

      ast_t* dup = ast_dup(type);

      if((c_cap != orig_cap) || keeps_eph)
        type_convert(dup, CAPENTRY_ALIAS, c_cap, c_cap, TK_NONE, TK_NONE, dup);

      type_set_eph(dup, c_eph);
      typeparam_canonicalize_explicit_cap(dup, dup);
      return dup;
    }
  }

  cap_eph_op_t op = keep_ephemeral ? CAP_EPH_ALIAS_KEEP_EPH : CAP_EPH_ALIAS;

  if(type_must_record_eph(type))
  {
    type = ast_dup(type);
    type_record_eph(type, op, type);
    return type;
  }

  if(cap_series_needs_eph_op(type, op))
  {
    type = ast_dup(type);
    type_apply_eph(type, op, type);
    return type;
  }

  if(cap_series_can_track_eph(type))
    return type;

  switch(type_eph(type))
  {
    case TK_EPHEMERAL:
      if(keep_ephemeral)
        return type;

      type = ast_dup(type);

      if(!type_alias_instance(type))
        type_set_eph(type, TK_NONE);

      return type;

    case TK_NONE:
      if(cap_tracks_eph(type_cap(type)))
      {
        type = ast_dup(type);
        type_set_eph(type, TK_ALIASED);
      }

      return type;

    case TK_ALIASED:
      return type;

    default: {}
  }

  pony_assert(0);
  return NULL;
}

static void refused_cap_clear(refused_cap_t* info)
{
  if(info != NULL)
  {
    info->name = NULL;
    info->undecided_union = false;
  }
}

static ast_t* finalize_converted_typeparamref(ast_t* type, token_id cap,
  ast_t* pos, pass_opt_t* opt, bool check_refused,
  refused_cap_t* refused)
{
  if(!cap_tracks_eph(cap))
    type_set_eph(type, TK_NONE);

  typeparam_canonicalize_explicit_cap(type, pos);

  refused_cap_t why;

  if(check_refused && typeparam_cap_refused(type, type, &why, opt))
  {
    if(refused != NULL)
      *refused = why;

    ast_free_unattached(type);
    return NULL;
  }

  return type;
}

static bool recover_cap_from_lub(token_id lub_cap, token_id lub_eph,
  token_id rcap, token_id* out_cap, token_id* out_eph, recovery_t* lift_kind)
{
  cap_aliasing(&lub_cap, &lub_eph);
  token_id target = rcap;

  switch(lub_cap)
  {
    case TK_REF:
    case TK_TRN:
      if(target == TK_NONE)
        target = TK_ISO;

      switch(target)
      {
        case TK_ISO:
        case TK_TRN:
          *out_cap = target;
          *out_eph = TK_EPHEMERAL;
          *lift_kind = RECOVERY_LIFTED_MUTABLE;
          return true;

        case TK_VAL:
          *out_cap = target;
          *out_eph = TK_NONE;
          *lift_kind = RECOVERY_LIFTED_IMMUTABLE;
          return true;

        case TK_REF:
        case TK_BOX:
        case TK_TAG:
          *out_cap = target;
          *out_eph = TK_NONE;
          *lift_kind = RECOVERY_NONE;
          return true;

        default:
          return false;
      }

    case TK_BOX:
      if(target == TK_NONE)
        target = TK_VAL;

      switch(target)
      {
        case TK_VAL:
          *out_cap = target;
          *out_eph = TK_NONE;
          *lift_kind = RECOVERY_LIFTED_IMMUTABLE;
          return true;

        case TK_BOX:
        case TK_TAG:
          *out_cap = target;
          *out_eph = TK_NONE;
          *lift_kind = RECOVERY_NONE;
          return true;

        default:
          return false;
      }

    case TK_ISO:
      if(target == TK_NONE)
        target = TK_ISO;

      if(lub_eph == TK_EPHEMERAL)
      {
        switch(target)
        {
          case TK_ISO:
          case TK_TRN:
            *out_cap = target;
            *out_eph = TK_EPHEMERAL;
            *lift_kind = RECOVERY_NONE;
            return true;

          case TK_REF:
          case TK_VAL:
          case TK_BOX:
          case TK_TAG:
            *out_cap = target;
            *out_eph = TK_NONE;
            *lift_kind = RECOVERY_NONE;
            return true;

          default:
            return false;
        }
      }

      if((target == TK_ISO) || (target == TK_TAG))
      {
        *out_cap = target;
        *out_eph = TK_NONE;
        *lift_kind = RECOVERY_NONE;
        return true;
      }

      return false;

    case TK_VAL:
      if(target == TK_NONE)
        target = TK_VAL;

      if((target == TK_VAL) || (target == TK_BOX) || (target == TK_TAG))
      {
        *out_cap = target;
        *out_eph = TK_NONE;
        *lift_kind = RECOVERY_NONE;
        return true;
      }

      return false;

    case TK_TAG:
      if(target == TK_NONE)
        target = TK_TAG;

      if(target == TK_TAG)
      {
        *out_cap = target;
        *out_eph = TK_NONE;
        *lift_kind = RECOVERY_NONE;
        return true;
      }

      return false;

    default:
      return false;
  }
}

typedef struct tp_clone_entry_t
{
  ast_t* orig;
  ast_t* clone;
} tp_clone_entry_t;

#define TP_CLONE_INLINE 8

typedef struct tp_clone_map_t
{
  tp_clone_entry_t inline_entries[TP_CLONE_INLINE];
  tp_clone_entry_t* entries;
  size_t count;
  size_t capacity;
} tp_clone_map_t;

static void tp_clone_map_init(tp_clone_map_t* map)
{
  map->entries = map->inline_entries;
  map->count = 0;
  map->capacity = TP_CLONE_INLINE;
}

static void tp_clone_map_free(tp_clone_map_t* map)
{
  for(size_t i = 0; i < map->count; i++)
    ast_free_unattached(map->entries[i].clone);

  if(map->entries != map->inline_entries)
    ponyint_pool_free_size(map->capacity * sizeof(tp_clone_entry_t),
      map->entries);
}

static ast_t* active_sibling_def(ast_t* sib, ast_t* pos, strtable_t* strtab);

static ast_t* resolve_active_tp_def(ast_t* def, ast_t* pos, strtable_t* strtab)
{
  if((def == NULL) || (ast_id(def) != TK_TYPEPARAM) || (pos == NULL))
    return def;

  ast_t* base = unwrap_narrowed_typeparam(def);

  if(base == NULL)
    return def;

  ast_t* act = active_sibling_def(base, pos, strtab);
  return (act == base) ? def : act;
}

static bool tp_constraint_has_narrowed_graph_at(ast_t* node, ast_t* pos,
  strtable_t* strtab, astlist_t** visited);

static bool tp_def_has_narrowed_graph_rec(ast_t* def, ast_t* pos,
  strtable_t* strtab, astlist_t** visited)
{
  if((def == NULL) || (ast_id(def) != TK_TYPEPARAM))
    return false;

  if(astlist_find(*visited, def) != NULL)
    return false;

  *visited = astlist_push(*visited, def);

  ast_t* target = (pos != NULL) ?
    resolve_active_tp_def(def, pos, strtab) : def;

  if(target == NULL)
    return false;

  if((pos != NULL) && (target != viewpoint_declared_typeparam_def(target)))
    return true;

  ast_t* con = ast_childidx(target, 1);

  if((con == NULL) || (ast_id(con) == TK_NONE))
    return false;

  if(con != typeparam_declared_constraint(target))
    return true;

  if((target != def) && (astlist_find(*visited, target) != NULL))
    return false;

  if(target != def)
    *visited = astlist_push(*visited, target);

  return tp_constraint_has_narrowed_graph_at(con, pos, strtab, visited);
}

static bool tp_constraint_has_narrowed_graph_at(ast_t* node, ast_t* pos,
  strtable_t* strtab, astlist_t** visited)
{
  if(node == NULL)
    return false;

  if(ast_id(node) == TK_TYPEPARAMREF)
    return tp_def_has_narrowed_graph_rec((ast_t*)ast_data(node), pos, strtab,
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
          tp_constraint_has_narrowed_graph_at(arg, pos, strtab, visited))
          return true;
      }

      return false;
    }
  }

  for(ast_t* child = ast_child(node); child != NULL; child = ast_sibling(child))
  {
    if(tp_constraint_has_narrowed_graph_at(child, pos, strtab, visited))
      return true;
  }

  return false;
}

static bool tp_def_has_narrowed_graph_at(ast_t* def, ast_t* pos,
  pass_opt_t* opt)
{
  astlist_t* visited = NULL;
  bool found = tp_def_has_narrowed_graph_rec(def, pos,
    (opt != NULL) ? opt->strtab : NULL, &visited);
  astlist_free(visited);
  return found;
}

static bool tp_def_has_narrowed_graph(ast_t* def)
{
  return tp_def_has_narrowed_graph_at(def, NULL, NULL);
}

static void tp_clone_map_push(tp_clone_map_t* map, ast_t* orig, ast_t* clone)
{
  if(map->count == map->capacity)
  {
    size_t new_cap = map->capacity * 2;
    tp_clone_entry_t* next = (tp_clone_entry_t*)ponyint_pool_alloc_size(
      new_cap * sizeof(tp_clone_entry_t));
    memcpy(next, map->entries, map->count * sizeof(tp_clone_entry_t));

    if(map->entries != map->inline_entries)
      ponyint_pool_free_size(map->capacity * sizeof(tp_clone_entry_t),
        map->entries);

    map->entries = next;
    map->capacity = new_cap;
  }

  map->entries[map->count].orig = orig;
  map->entries[map->count].clone = clone;
  map->count++;
}

typedef struct tp_clone_restrict_t
{
  ast_t* target;
  ast_t* target_base;
  ast_t* cap_def;
  token_id cap;
  token_id eph;
} tp_clone_restrict_t;

static ast_t* lookup_bare_cap_def(ast_t* from, ast_t* pos, pass_opt_t* opt)
{
  if((opt == NULL) || (opt->strtab == NULL))
    return NULL;

  ast_t* program = (from != NULL) ? ast_nearest(from, TK_PROGRAM) : NULL;

  if((program == NULL) && (from != NULL))
  {
    ast_t* base = unwrap_narrowed_typeparam(from);

    if((base != NULL) && (base != from))
      program = ast_nearest(base, TK_PROGRAM);
  }

  if((program == NULL) && (pos != NULL))
    program = ast_nearest(pos, TK_PROGRAM);

  if(program == NULL)
    return NULL;

  ast_t* builtin_mod = ast_get(program, stringtab(opt->strtab, "$0"));

  if(builtin_mod == NULL)
    return NULL;

  return ast_get(builtin_mod, stringtab(opt->strtab, BARE_CAP_SET_NAME));
}

static ast_t* make_bare_cap_constraint(ast_t* anchor, ast_t* cap_def,
  token_id cap, token_id eph, pass_opt_t* opt)
{
  if((anchor == NULL) || (cap_def == NULL) || (opt == NULL) ||
    (opt->strtab == NULL))
    return NULL;

  ast_t* node = ast_from(anchor, TK_NOMINAL);
  ast_append(node, ast_from_string(anchor, "$0", opt->strtab));
  ast_append(node, ast_from_string(anchor, BARE_CAP_SET_NAME, opt->strtab));
  ast_append(node, ast_from(anchor, TK_NONE));
  ast_append(node, ast_from(anchor, cap));
  ast_append(node, ast_from(anchor, eph));
  ast_setdata(node, cap_def);
  return node;
}

ast_t* type_bare_cap_set(ast_t* from, token_id cap, pass_opt_t* opt)
{
  return make_bare_cap_constraint(from, lookup_bare_cap_def(from, NULL, opt),
    cap, TK_NONE, opt);
}

static ast_t* clone_tp_graph(ast_t* def, bool declared_only, token_id this_cap,
  bool narrowed_only, tp_clone_restrict_t* cap_restrict, ast_t* pos,
  pass_opt_t* opt, tp_clone_map_t* map);

static void rebind_cloned_tp_refs(ast_t* node, bool declared_only,
  token_id this_cap, bool narrowed_only, tp_clone_restrict_t* cap_restrict,
  ast_t* pos, pass_opt_t* opt, tp_clone_map_t* map)
{
  if(node == NULL)
    return;

  if(ast_id(node) == TK_TYPEPARAMREF)
  {
    ast_t* r_def = (ast_t*)ast_data(node);

    if((r_def != NULL) &&
      (!narrowed_only || tp_def_has_narrowed_graph(r_def)))
    {
      ast_t* r_clone = clone_tp_graph(r_def, declared_only, this_cap,
        narrowed_only, cap_restrict, pos, opt, map);

      if(r_clone != NULL)
        viewpoint_rebind_typeparamref(node, r_clone);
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

      for(ast_t* arg = ast_child(typeargs); arg != NULL; idx++)
      {
        ast_t* next = ast_sibling(arg);

        if(typealias_param_paths(def, idx) != 0)
          rebind_cloned_tp_refs(arg, declared_only, this_cap, narrowed_only,
            cap_restrict, pos, opt, map);

        arg = next;
      }

      return;
    }
  }

  for(ast_t* child = ast_child(node); child != NULL; )
  {
    ast_t* next = ast_sibling(child);
    rebind_cloned_tp_refs(child, declared_only, this_cap, narrowed_only,
      cap_restrict, pos, opt, map);
    child = next;
  }
}

static ast_t* clone_tp_graph(ast_t* def, bool declared_only, token_id this_cap,
  bool narrowed_only, tp_clone_restrict_t* cap_restrict, ast_t* pos,
  pass_opt_t* opt, tp_clone_map_t* map)
{
  strtable_t* strtab = (opt != NULL) ? opt->strtab : NULL;
  ast_t* target = declared_only ?
    viewpoint_declared_typeparam_def(def) :
    resolve_active_tp_def(def, pos, strtab);

  if(target == NULL)
    return NULL;

  if((cap_restrict != NULL) && (target != cap_restrict->target))
  {
    ast_t* target_base = unwrap_narrowed_typeparam(target);

    if((target_base != NULL) && (target_base == cap_restrict->target_base))
      target = cap_restrict->target;
  }

  for(size_t i = 0; i < map->count; i++)
  {
    if(map->entries[i].orig == target)
      return map->entries[i].clone;
  }

  ast_t* con = declared_only ?
    typeparam_declared_constraint(target) : ast_childidx(target, 1);
  ast_t* temp = ast_from(target, TK_TYPEPARAM);

  ast_append(temp, ast_dup(ast_child(target)));
  ast_t* con_copy = NULL;

  if((con != NULL) && (ast_id(con) != TK_NONE))
  {
    if(this_cap != TK_NONE)
    {
      ast_t* with_cap = ast_from(target, this_cap);
      con_copy = viewpoint_replacethis(con, with_cap, true, opt);
      ast_free_unattached(with_cap);
    } else {
      con_copy = ast_dup(con);
    }

    ast_clearflag(con_copy, AST_FLAG_SYNTHESIZED);
  } else {
    con_copy = ast_from(target, TK_NONE);
  }

  if((cap_restrict != NULL) && (target == cap_restrict->target))
  {
    ast_t* cap_node = make_bare_cap_constraint(target, cap_restrict->cap_def,
      cap_restrict->cap, cap_restrict->eph, opt);

    if(cap_node != NULL)
    {
      if((ast_id(con_copy) == TK_NONE) || is_own_constraint(con_copy, target))
      {
        ast_free_unattached(con_copy);
        con_copy = cap_node;
      } else if((ast_id(con_copy) == TK_ISECTTYPE) &&
        !ast_checkflag(con_copy, AST_FLAG_MODIFIED_SUBJECT)) {
        ast_append(con_copy, cap_node);
      } else {
        ast_t* isect = ast_from(target, TK_ISECTTYPE);
        ast_append(isect, con_copy);
        ast_append(isect, cap_node);
        con_copy = isect;
      }
    }
  }

  ast_append(temp, con_copy);
  ast_append(temp, ast_from(target, TK_NONE));
  tp_clone_map_push(map, target, temp);
  rebind_cloned_tp_refs(ast_childidx(temp, 1), declared_only, this_cap,
    narrowed_only, cap_restrict, pos, opt, map);
  return temp;
}

static guard_rel_t typeparam_def_is_unsatisfiable(ast_t* def, ast_t* pos,
  bool already_cloned, pass_opt_t* opt)
{
  if(opt == NULL)
    return GUARD_REL_INDETERMINATE;

  if(def == NULL)
    return GUARD_REL_NO;

  guard_rel_t cap_rel = guard_constraint_capset_unsat(def, opt);

  if(cap_rel == GUARD_REL_YES)
    return GUARD_REL_YES;

  bool indet = (cap_rel == GUARD_REL_INDETERMINATE);
  ast_t* con = ast_childidx(def, 1);

  if((con != NULL) && (ast_id(con) != TK_NONE))
  {
    guard_rel_t con_rel = guard_constraint_unsatisfiable_rel(con, opt);

    if(con_rel == GUARD_REL_YES)
      return GUARD_REL_YES;

    if(con_rel == GUARD_REL_INDETERMINATE)
      indet = true;

    if(!already_cloned && tp_def_has_narrowed_graph_at(def, pos, opt))
    {
      // Clone reachable active narrowed or synthesized TK_TYPEPARAM
      // definitions into temporaries so guard_constraint_capset_unsat
      // evaluates the full narrowed constraint graph instead of unwrapping
      // to declared roots.
      tp_clone_map_t map;
      tp_clone_map_init(&map);
      subtype_temp_typeparam_enter();
      ast_t* temp = clone_tp_graph(def, false, TK_NONE, pos == NULL, NULL,
        pos, opt, &map);
      guard_rel_t n_rel = (temp != NULL) ?
        guard_constraint_capset_unsat(temp, opt) : GUARD_REL_NO;

      subtype_temp_typeparam_leave();
      tp_clone_map_free(&map);

      if(n_rel == GUARD_REL_YES)
        return GUARD_REL_YES;

      if(n_rel == GUARD_REL_INDETERMINATE)
        indet = true;
    }
  }

  return indet ? GUARD_REL_INDETERMINATE : GUARD_REL_NO;
}

static bool typeparam_rejects_tuple_lift(ast_t* type, ast_t* pos,
  pass_opt_t* opt)
{
  if(!type_can_be_tuple(type, opt))
    return false;

  if(type_has_unsatisfiable_typeparam(type, pos, opt) == GUARD_REL_YES)
    return false;

  return true;
}

ast_t* recover_typeparam_ctor(ast_t* type, token_id cap, ast_t* pos,
  pass_opt_t* opt)
{
  pony_assert((type != NULL) && (ast_id(type) == TK_TYPEPARAMREF));
  pony_assert(is_constructable((ast_t*)ast_data(type)));
  pony_assert((cap == TK_ISO) || (cap == TK_TRN) || (cap == TK_VAL));

  ast_t* copy = ast_dup(type);

  if(type_start_cap(copy) == TK_NONE)
    typeparam_set_cap(copy);

  ast_t* use_pos = (pos != NULL) ? pos : copy;
  type_convert(copy, CAPENTRY_RECOVER, cap, cap, TK_NONE, type_eph(copy),
    use_pos);

  if((cap == TK_ISO) || (cap == TK_TRN))
    type_set_eph(copy, TK_EPHEMERAL);

  return finalize_converted_typeparamref(copy, cap, use_pos, opt, true, NULL);
}

static ast_t* recover_single(ast_t* type, token_id rcap,
  recovery_t* tuple_elem_recover, bool check_tuple_target, ast_t* pos,
  pass_opt_t* opt, bool check_refused, refused_cap_t* refused)
{
  token_id tcap = type_cap(type);
  token_id teph = type_eph(type);
  token_id written_rcap = rcap;
  bool rec_eph = false;

  if(teph == TK_ALIASED)
    cap_aliasing(&tcap, &teph);

  switch(tcap)
  {
    case TK_ISO:
      if(rcap == TK_NONE)
        rcap = TK_ISO;

      // Ephemeral iso can recover to any capability; non-ephemeral iso may
      // have come from outside the recover expression so only iso or tag is
      // allowed.
      if((teph != TK_EPHEMERAL) && (rcap != TK_ISO) && (rcap != TK_TAG))
        return NULL;
      break;

    case TK_TRN:
    case TK_REF:
      // These recover as iso, so any rcap is acceptable. Set ephemeral to
      // allow direct recovery to iso or trn.
      if(rcap == TK_NONE)
        rcap = TK_ISO;

      // Lifting `ref` or `trn` to `iso^` or `trn^` on a type parameter that
      // can instantiate to a tuple is unsound because tuple elements may alias
      // each other.
      if(check_tuple_target && (ast_id(type) == TK_TYPEPARAMREF) &&
        ((rcap == TK_ISO) || (rcap == TK_TRN)) &&
        typeparam_rejects_tuple_lift(type, pos, opt))
        return NULL;

      // A trn recovered as trn^ counts as a lift too: another element can
      // hold it.
      if(tuple_elem_recover != NULL)
      {
        switch(rcap)
        {
          case TK_ISO:
          case TK_TRN:
            if(!tuple_elem_add(tuple_elem_recover, RECOVERY_LIFTED_MUTABLE))
              return NULL;
            break;

          case TK_VAL:
            if(!tuple_elem_add(tuple_elem_recover, RECOVERY_LIFTED_IMMUTABLE))
              return NULL;
            break;

          default: {}
        }
      }

      rec_eph = true;
      break;

    case TK_VAL:
    case TK_BOX:
    case TK_CAP_READ:
      if(rcap == TK_NONE)
        rcap = TK_VAL;

      switch(rcap)
      {
        case TK_ISO:
        case TK_TRN:
        case TK_REF:
        case TK_CAP_READ:
        case TK_CAP_SEND:
        case TK_CAP_ALIAS:
        case TK_CAP_ANY:
          return NULL;

        case TK_VAL:
          if((tuple_elem_recover != NULL) &&
            ((tcap != TK_VAL) || cap_series_can_track_eph(type)) &&
            !tuple_elem_add(tuple_elem_recover, RECOVERY_LIFTED_IMMUTABLE))
            return NULL;
          break;

        case TK_BOX:
        case TK_TAG:
        case TK_CAP_SHARE:
          break;

        default:
          pony_assert(0);
          return NULL;
      }
      break;

    case TK_TAG:
    case TK_CAP_SEND:
    case TK_CAP_SHARE:
    case TK_CAP_ALIAS:
    case TK_CAP_ANY:
    case TK_CAP_SEND_STAR:
    case TK_CAP_ANY_STAR:
      // Recovers as tag or is kept as it is.
      if(rcap == TK_NONE)
        rcap = type_cap(type);
      else if((rcap != TK_TAG) && (rcap != tcap))
        return NULL;

      // A kept #alias or #any element can be ref, so it can alias an object
      // that a lifted element holds.
      if((tuple_elem_recover != NULL) && (rcap != TK_TAG) &&
        ((tcap == TK_CAP_ALIAS) || (tcap == TK_CAP_ANY) ||
        (tcap == TK_CAP_ANY_STAR)) &&
        !tuple_elem_add(tuple_elem_recover, RECOVERY_KEPT_MUTABLE))
        return NULL;

      // A recorded conversion to #send* or #any* would lose which member the
      // type argument is.
      if(is_cap_star(rcap))
        return ast_dup(type);
      break;

    default:
      pony_assert(0);
      return NULL;
  }

  type = ast_dup(type);

  type_convert(type, CAPENTRY_RECOVER, rcap, written_rcap,
    (tuple_elem_recover != NULL) ? TK_TUPLETYPE : TK_NONE, type_eph(type),
    pos);

  if(rec_eph)
    type_set_eph(type, TK_EPHEMERAL);

  if(ast_id(type) == TK_TYPEPARAMREF)
    return finalize_converted_typeparamref(type, rcap, pos, opt, check_refused,
      refused);

  return type;
}

// What consuming does with a type that is already ephemeral.
typedef enum
{
  // Keep it ephemeral.
  EPH_KEEP,

  // Keep it ephemeral. Also change the members of an intersection that no value
  // can have, such as `(A iso & A ref)`. The other rules reject one.
  EPH_KEEP_ANY_ISECT,

  // Reject a type that is `iso^` or `trn^`, or a viewpoint with an `iso^` or
  // `trn^` left side that can be `iso^` or `trn^`.
  EPH_DENY_UNIQUE,

  // Also reject an ephemeral capability set that includes `iso` or `trn`,
  // such as `#send^` or `#any^`, and a viewpoint that is `iso^` or `trn^` for
  // some type arguments.
  EPH_DENY_MAYBE_UNIQUE
} eph_rule_t;

static bool rule_keeps_eph(eph_rule_t rule)
{
  return (rule == EPH_KEEP) || (rule == EPH_KEEP_ANY_ISECT);
}

// Make `type` ephemeral, before a `consume` with a capability converts it.
// Unlike type_change_eph, this keeps a `!` in type_eph, and it doesn't record a
// change after a view, unless the type starts as #send* or #any*: then a `^`
// can only be a recorded change.
static void consume_before_convert(ast_t* type, ast_t* pos)
{
  if(cap_series_owns_eph(type) &&
    (!cap_series_ends_in_view(type) || is_cap_star(type_start_cap(type))))
    type_apply_eph(type, CAP_EPH_CONSUME, (pos != NULL) ? pos : type);
  else if(type_eph(type) == TK_NONE)
    type_set_eph(type, TK_EPHEMERAL);
}

static ast_t* consume_single(ast_t* type, token_id ccap, eph_rule_t rule,
  ast_t* pos, pass_opt_t* opt, refused_cap_t* refused)
{
  type = ast_dup(type);
  token_id tcap = type_cap(type);
  token_id teph = type_eph(type);

  if(!rule_keeps_eph(rule))
  {
    if(cap_series_owns_eph(type))
    {
      token_id caps[CAP_SPLIT_MAX];
      token_id ephs[CAP_SPLIT_MAX];
      int count = 0;

      if(!cap_series_possible_caps(type, caps, ephs, &count, false) ||
        (count == 0))
      {
        ast_free_unattached(type);
        return NULL;
      }

      for(int i = 0; i < count; i++)
      {
        token_id c = caps[i];
        token_id e = ephs[i];
        cap_aliasing(&c, &e);

        if((e == TK_EPHEMERAL) && ((c == TK_ISO) || (c == TK_TRN)))
        {
          ast_free_unattached(type);
          return NULL;
        }
      }
    }
    else
    {
      token_id c = tcap;
      token_id e = teph;

      if(rule == EPH_DENY_MAYBE_UNIQUE)
        cap_aliasing(&c, &e);

      if((e == TK_EPHEMERAL) &&
        ((c == TK_ISO) || (c == TK_TRN) || (rule == EPH_DENY_MAYBE_UNIQUE)))
      {
        ast_free_unattached(type);
        return NULL;
      }
    }
  }

  if((ccap == TK_NONE) || (ccap == TK_ALIASED))
  {
    cap_eph_op_t op = (ccap == TK_ALIASED) ?
      CAP_EPH_UNALIAS : CAP_EPH_CONSUME;

    if(type_must_record_eph(type))
    {
      type_record_eph(type, op, (pos != NULL) ? pos : type);
      return type;
    }

    if(cap_series_can_track_eph(type))
    {
      type_apply_eph(type, op, (pos != NULL) ? pos : type);
      return type;
    }

    // A `^` changes none of the capabilities that this type can have. If it has
    // only `!` and `^` changes, or starts as #send* or #any*, it stays as it
    // is: type_set_eph can't give it a `^`.
    if(cap_series_eph_only(type) ||
      (cap_series_owns_eph(type) && is_cap_star(type_start_cap(type))))
      return type;

    if(teph == TK_NONE)
    {
      if(!type_is_non_tracking_eph_leaf(type))
        type_set_eph(type, TK_EPHEMERAL);
    } else if((teph == TK_ALIASED) && (ccap == TK_ALIASED)) {
      type_set_eph(type, TK_NONE);
    }

    return type;
  }

  consume_before_convert(type, pos);
  tcap = type_cap(type);

  // We're only modifying the cap, not the type, so the bounds are the same.
  if(!is_cap_sub_cap_bound(tcap, type_eph(type), ccap, TK_NONE))
  {
    ast_free_unattached(type);
    return NULL;
  }

  pony_assert(pos != NULL);
  type_convert(type, CAPENTRY_CONSUME, ccap, ccap, TK_NONE, teph, pos);

  if(ast_id(type) == TK_TYPEPARAMREF)
    return finalize_converted_typeparamref(type, ccap, pos, opt, true,
      refused);

  return type;
}

// What a type alias that is an element of a tuple becomes when alias() or
// consume_type() changes the tuple.
typedef enum
{
  // The same reference, because nothing in it changes.
  ELEMENT_UNCHANGED,

  // The expansion, after alias() or consume_type().
  ELEMENT_EXPANDS,

  // A reference to the same type alias: without `^` or `!`, with `^`, and with
  // `!`.
  ELEMENT_PLAIN,
  ELEMENT_EPHEMERAL,
  ELEMENT_ALIASED
} element_form_t;

// The type aliases that are elements of tuples, for one call of alias() or
// consume_type(). A member of a union that is an alias counts too, because
// `(P | None)` can be an element, and because `(P | (P, B))` uses `P` twice. So
// does an alias for a union in an intersection.
// consume_type() puts the expansion of each of these aliases in the result, and
// alias() does so for each one that changes, unless they repeat often
// (alias_repeats_often). The size of the result would then double with each
// level of aliases that use the level below twice. In that case, a second walk
// puts a reference to the alias in the result, if there is one that unfolds to
// the type that the alias becomes. Types with few repeats get the expansion,
// because code that compares types as written tells an alias in a tuple apart
// from its expansion (type_written_same).
typedef struct elements_t
{
  // Whether this walk keeps references.
  bool keep;

  // Whether the first walk stopped because aliases repeat often. Its result is
  // NULL then.
  bool often;

  // Whether this call started the second walk.
  bool restarted;

  // How many elements the first walk came to, and how many different ones.
  size_t visits;
  size_t count;

  // In the first walk, the different elements counted. In the second walk, what
  // each different element became, as an element_form_t.
  alias_memo_t* found;

  // Whether to run merge_same_members on a union with a member that changed.
  // That checks subtypes, so it's false for a walk that a subtype check can
  // start.
  bool merges;

  // The pairs that is_compat_type_with has come to. If the two types in a pair
  // aren't compatible, the call gives NULL.
  alias_memo_t* compatible;
} elements_t;

// Whether a second walk is in progress on this thread. An unfold in that walk
// that applies a `^` or `!` also has to keep references, even to aliases that
// don't repeat often. Otherwise its result has an expansion where the walk has
// a reference, and find_element_form doesn't find a match.
static __pony_thread_local bool keeping_elements;

bool alias_keeping_elements()
{
  return keeping_elements;
}

static elements_t elements_start()
{
  unfold_scope_begin();
  elements_t elements =
    {keeping_elements, false, false, 0, 0, NULL, false, NULL};
  return elements;
}

// After a walk, returns true if the caller has to walk again. The second walk
// keeps references until elements_finish.
static bool elements_restart(elements_t* elements)
{
  if(!elements->often)
    return false;

  alias_memo_free(elements->found);
  elements->found = NULL;
  elements->often = false;
  elements->keep = true;
  elements->restarted = true;
  keeping_elements = true;
  return true;
}

static void elements_finish(elements_t* elements)
{
  alias_memo_free(elements->found);
  alias_memo_free(elements->compatible);
  unfold_scope_end();

  if(elements->restarted)
    keeping_elements = false;
}

// Whether a part of `type` can be an iso or a trn. `seen` has the aliases in
// which none can.
static bool has_iso_or_trn(ast_t* type, alias_memo_t** seen)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      {
        if(has_iso_or_trn(c, seen))
          return true;
      }

      return false;

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
      return !cap_series_empty(type) || cap_has_iso_or_trn(type_cap(type));

    case TK_TYPEALIASREF:
    {
      const void* ignored;

      if(alias_memo_get(*seen, type, &ignored))
        return false;

      // A recursive alias comes back to itself.
      alias_memo_add(seen, type, NULL);
      ast_t* unfolded = typealias_unfold_nested(type);
      bool has = (unfolded == NULL) || has_iso_or_trn(unfolded, seen);
      ast_free_unattached(unfolded);
      return has;
    }

    default:
      return true;
  }
}

static bool keeps_capabilities(ast_t* before, ast_t* after,
  alias_memo_t** seen);

// Whether keeps_capabilities holds for each child of `before` and the child of
// `after` in the same place. If not, `stopped` is the first child of `before`
// for which it doesn't, or NULL if `after` has more children.
static bool children_keep_capabilities(ast_t* before, ast_t* after,
  ast_t** stopped, alias_memo_t** seen)
{
  ast_t* b = ast_child(before);
  ast_t* a = ast_child(after);

  while((b != NULL) && (a != NULL) && keeps_capabilities(b, a, seen))
  {
    b = ast_sibling(b);
    a = ast_sibling(a);
  }

  *stopped = b;
  return (b == NULL) && (a == NULL);
}

// Whether a conversion that made `after` from `before` changed no capability in
// it. A `^` only makes a difference for an iso and a trn. An alias is a name
// for its members, so putting those in its place changes nothing. `seen` has
// the aliases in which the conversion changed no capability. It does the same
// to each use of an alias.
static bool keeps_capabilities(ast_t* before, ast_t* after,
  alias_memo_t** seen)
{
  if(ast_id(before) == TK_TYPEALIASREF)
  {
    const void* ignored;

    if(alias_memo_get(*seen, before, &ignored) ||
      type_written_same(before, after))
      return true;

    bool keeps;

    if(ast_id(after) == TK_TYPEALIASREF)
    {
      // The walk kept the alias, with another `^` or `!`.
      alias_memo_t* plain = NULL;
      keeps = !has_iso_or_trn(before, &plain);
      alias_memo_free(plain);
    } else {
      ast_t* unfolded = typealias_unfold(before);
      keeps = (unfolded != NULL) && keeps_capabilities(unfolded, after, seen);
      ast_free_unattached(unfolded);
    }

    if(keeps)
      alias_memo_add(seen, before, NULL);

    return keeps;
  }

  if(ast_id(before) != ast_id(after))
    return false;

  switch(ast_id(before))
  {
    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
      if(cap_series_empty(before) && cap_series_empty(after) &&
        (type_cap(before) == type_cap(after)) &&
        !cap_has_iso_or_trn(type_cap(before)))
        return true;

      return type_written_same(before, after);

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    {
      ast_t* stopped;

      if(children_keep_capabilities(before, after, &stopped, seen))
        return true;

      // The members of an alias for the same kind of type can be in its place.
      // Any other difference is a change.
      if((stopped == NULL) || (ast_id(stopped) != TK_TYPEALIASREF) ||
        (ast_id(before) == TK_TUPLETYPE))
        return false;

      ast_t* flat = typealias_flatten(before);
      bool keeps = (flat != NULL) &&
        children_keep_capabilities(flat, after, &stopped, seen);
      ast_free_unattached(flat);
      return keeps;
    }

    default:
      return type_written_same(before, after);
  }
}

// merge_same_members for `*astp`, if it's a union that a walk made from
// `before` and that has a member with another capability.
static void merge_changed_union(ast_t* before, ast_t** astp, pass_opt_t* opt)
{
  if(ast_id(*astp) != TK_UNIONTYPE)
    return;

  alias_memo_t* seen = NULL;
  bool keeps = keeps_capabilities(before, *astp, &seen);
  alias_memo_free(seen);

  if(keeps)
    return;

  // The subtype checks aren't part of the walk.
  bool keeping = keeping_elements;
  keeping_elements = false;
  merge_same_members(astp, NULL, opt);
  keeping_elements = keeping;
}

void merge_converted_unions(ast_t* before, ast_t** astp, pass_opt_t* opt)
{
  ast_t* after = *astp;

  switch(ast_id(after))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      break;

    default:
      return;
  }

  unfold_scope_begin();
  ast_t* unfolded = (ast_id(before) == TK_TYPEALIASREF) ?
    typealias_unfold(before) : NULL;
  ast_t* from = (unfolded != NULL) ? unfolded : before;

  if((ast_id(from) == ast_id(after)) &&
    (ast_childcount(from) == ast_childcount(after)))
  {
    ast_t* b = ast_child(from);

    for(ast_t* a = ast_child(after); a != NULL; a = ast_sibling(a))
    {
      merge_converted_unions(b, &a, opt);
      b = ast_sibling(b);
    }
  }

  merge_changed_union(from, astp, opt);
  ast_free_unattached(unfolded);
  unfold_scope_end();
}

static ast_t* element_reference(ast_t* ref, element_form_t form)
{
  ast_t* r_type = ast_dup(ref);

  switch(form)
  {
    case ELEMENT_EPHEMERAL: type_set_eph(r_type, TK_EPHEMERAL); break;
    case ELEMENT_ALIASED: type_set_eph(r_type, TK_ALIASED); break;
    default: type_set_eph(r_type, TK_NONE); break;
  }

  return r_type;
}

// The form of an element that is the reference `ref` and becomes `changed`: the
// first of `ref` with a `^`, with no modifier and with a `!` that unfolds to
// `changed`. One that unfolds to exactly the same tree goes before one that
// differs by a `^` on a val, box or tag, which is still the same type. If none
// does, it's ELEMENT_EXPANDS. With `type P is (A iso, B ref)`, that happens in
// a consume of `P!`, which gives `(A iso!, B ref^)`.
//
// A recursive alias always expands. With `type Tree is (None | Array[Tree])`,
// type argument inference tells `Tree` and `(None | Array[Tree])` apart. Its
// expansion refers to it again only in type arguments, which stay as they are.
//
// An unfold doesn't merge members, because a subtype check can start it. If
// `merges`, `changed` has its members merged, so this does the same to what it
// compares with that. Code that uses a value of the type merges them again.
static element_form_t find_element_form(ast_t* ref, ast_t* changed,
  bool merges, pass_opt_t* opt)
{
  static const element_form_t forms[] =
    {ELEMENT_EPHEMERAL, ELEMENT_PLAIN, ELEMENT_ALIASED};
  element_form_t form = ELEMENT_EXPANDS;

  if(typealias_is_recursive((ast_t*)ast_data(ref)))
    return form;

  for(size_t i = 0; i < (sizeof(forms) / sizeof(forms[0])); i++)
  {
    ast_t* r_type = element_reference(ref, forms[i]);
    ast_t* unfolded = typealias_unfold(r_type);
    ast_free_unattached(r_type);

    if(unfolded == NULL)
      continue;

    if(merges)
      merge_converted_unions(ref, &unfolded, opt);

    bool exact = type_same_tree(unfolded, changed);

    if(exact || ((form == ELEMENT_EXPANDS) &&
      type_written_same(unfolded, changed)))
      form = forms[i];

    ast_free_unattached(unfolded);

    if(exact)
      break;
  }

  return form;
}

// Returns false if the caller has to compute what the element `type` becomes.
// Otherwise returns true, and `*r_type` is what it becomes: `type` itself, a
// new type, or NULL if the walk has to stop because aliases repeat often.
static bool find_element(elements_t* elements, ast_t* type, ast_t** r_type)
{
  if(ast_id(type) != TK_TYPEALIASREF)
    return false;

  *r_type = NULL;

  if(elements->often)
    return true;

  const void* found;

  if(!elements->keep)
  {
    elements->visits++;

    if(!alias_memo_get(elements->found, type, &found))
    {
      elements->count++;
      alias_memo_add(&elements->found, type, NULL);
    }

    elements->often = alias_repeats_often(elements->visits, elements->count);
    return elements->often;
  }

  if(!alias_memo_get(elements->found, type, &found))
    return false;

  element_form_t form = (element_form_t)(uintptr_t)found;

  switch(form)
  {
    case ELEMENT_EXPANDS: return false;
    case ELEMENT_UNCHANGED: *r_type = type; return true;
    default: *r_type = element_reference(type, form); return true;
  }
}

// Whether an alias for `member` that is a member of `whole`, a union or an
// intersection, can stay as a reference, like an element of a tuple. In an
// intersection, only an alias for a union can. The members of any other alias
// become members of the intersection.
static bool counts_as_element(ast_t* member, ast_t* whole)
{
  return (ast_id(whole) == TK_UNIONTYPE) || (ast_id(member) == TK_UNIONTYPE);
}

// In a second walk, records the form of the element `type`. `changed` is what
// it became, or NULL if it fails, which ends the walk. Returns the type to use
// for the element. If that's a reference in place of `changed`, frees
// `changed`.
static ast_t* record_element(elements_t* elements, ast_t* type, ast_t* changed,
  pass_opt_t* opt)
{
  const void* found;

  if((changed == NULL) || !elements->keep ||
    (ast_id(type) != TK_TYPEALIASREF) ||
    alias_memo_get(elements->found, type, &found))
    return changed;

  element_form_t form;

  if(changed == type)
    form = ELEMENT_UNCHANGED;
  else
    form = find_element_form(type, changed, elements->merges, opt);

  alias_memo_add(&elements->found, type, (const void*)(uintptr_t)form);

  if((form == ELEMENT_UNCHANGED) || (form == ELEMENT_EXPANDS))
    return changed;

  ast_free_unattached(changed);
  return element_reference(type, form);
}

static ast_t* alias_impl(ast_t* type, bool keep_ephemeral,
  elements_t* elements, pass_opt_t* opt);

// `seen` in alias_members has the address of this for an alias whose members
// changed.
static const char members_changed = 0;

// Aliases each member of the union or intersection `type` and appends it to
// `r_type`, which is the same kind of type. `last` is the last member of
// `r_type`, or NULL. A nested type of that kind, or an alias to one, adds its
// own members instead if any of them changes, except when a second walk keeps
// the alias (elements_t). Sets `changed` if any member changes. Returns false
// if a type alias can't be unfolded, or if the walk has to stop because aliases
// repeat often.
// `seen` records, for each alias to a nested type of that kind that isn't kept,
// whether its members changed. If the alias repeats, changed members aren't
// added again, and an unchanged alias is added again as it is.
static bool alias_members(ast_t* type, ast_t* r_type, ast_t** last,
  alias_memo_t* seen, bool keep_ephemeral, bool* changed,
  elements_t* elements, pass_opt_t* opt)
{
  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    ast_t* member = child;

    // A member that waits gets its own step, as in alias_impl.
    if((ast_id(child) == TK_TYPEALIASREF) &&
      !viewpoint_waits_for_aliases(child))
    {
      const void* found;

      if(alias_memo_get(seen, child, &found))
      {
        if(found == &members_changed)
          *changed = true;
        else
          ast_list_append(r_type, last, child);

        continue;
      }

      member = typealias_unfold(child);

      if(member == NULL)
        return false;
    }

    bool ok = true;
    bool nests = ast_id(member) == ast_id(r_type);
    bool counts = (member != child) && counts_as_element(member, r_type);
    ast_t* aliased = NULL;

    if(nests && !(counts && elements->keep))
    {
      if(counts && find_element(elements, child, &aliased))
      {
        ast_free_unattached(member);
        return false;
      }

      aliased = ast_from(type, ast_id(type));
      ast_t* nested_last = NULL;
      bool nested_changed = false;
      ok = alias_members(member, aliased, &nested_last, seen, keep_ephemeral,
        &nested_changed, elements, opt);

      if(!ok || !nested_changed)
      {
        ast_free_unattached(aliased);
        aliased = ok ? child : NULL;
      }
    } else if(!counts || !find_element(elements, child, &aliased)) {
      aliased = alias_impl(member, keep_ephemeral, elements, opt);

      if(aliased == member)
        aliased = child;

      if(counts)
        aliased = record_element(elements, child, aliased, opt);
    }

    ok = aliased != NULL;
    bool member_changed = ok && (aliased != child);

    if(member_changed)
      *changed = true;

    // A kept reference can repeat, so that a union never has only one member.
    bool kept = counts && elements->keep && ok &&
      (ast_id(aliased) == TK_TYPEALIASREF);

    if(member_changed && nests && (ast_id(aliased) == ast_id(r_type)))
    {
      for(ast_t* m = ast_pop(aliased); m != NULL; m = ast_pop(aliased))
        ast_list_append(r_type, last, m);

      ast_free_unattached(aliased);
    } else if(ok) {
      ast_list_append(r_type, last, aliased);
    }

    if(ok && nests && (member != child) && !kept)
      alias_memo_put(seen, child, member_changed ? &members_changed : NULL);

    if(member != child)
      ast_free_unattached(member);

    if(!ok)
      return false;
  }

  return true;
}

// A copy of `arrow`, which can't be reduced yet, that records the step `op`.
static ast_t* add_waiting_step(ast_t* arrow, cap_eph_op_t op)
{
  ast_t* whole = ast_dup(arrow);
  arrow_mods_append(whole, op, arrow);
  return whole;
}

// `ref` with the step `op`, where `ref` is a reference to an alias that can't
// be opened yet (viewpoint_waits_for_aliases). The alias can lead to types that
// have no capability yet, or to more default type arguments, without end.
static ast_t* add_waiting_alias_step(ast_t* ref, cap_eph_op_t op)
{
  if((op == CAP_EPH_ALIAS) || (op == CAP_EPH_CONSUME))
  {
    ast_t* modified = typealias_defer_modifier(ref,
      (op == CAP_EPH_ALIAS) ? TK_ALIASED : TK_EPHEMERAL);

    if(modified != NULL)
      return modified;
  }

  // The reference can't hold another step, but a viewpoint can. `ref->T` is the
  // same type as T. viewpoint_only_steps takes the viewpoint away again.
  // TREE takes the node that it gets, and the caller still uses `ref`.
  BUILD(arrow, ref, NODE(TK_ARROW, NODE(TK_REF) TREE(ast_dup(ref))));
  arrow_mods_append(arrow, op, ref);
  ast_setflag(arrow, AST_FLAG_RECORDED_STEPS);
  return arrow;
}

ast_t* viewpoint_recorded_type(ast_t* arrow)
{
  pony_assert(ast_id(arrow) == TK_ARROW);
  return ast_checkflag(arrow, AST_FLAG_RECORDED_STEPS) ?
    ast_childidx(arrow, 1) : NULL;
}

static ast_t* alias_whole_type(ast_t* type, bool keep_ephemeral, bool merges,
  pass_opt_t* opt);

static ast_t* consume_whole_type(ast_t* type, token_id cap, eph_rule_t rule,
  ast_t* pos, pass_opt_t* opt, refused_cap_t* refused);

// `type` after consume_type with `cap`, which is TK_NONE or TK_ALIASED. The
// result can be `type`. consume_type gives NULL for an intersection that no
// value can have. This changes its members, so that the check of the
// intersection can report it.
static ast_t* consume_step(ast_t* type, token_id cap, pass_opt_t* opt)
{
  ast_t* consumed = consume_whole_type(type, cap, EPH_KEEP_ANY_ISECT, NULL,
    opt, NULL);
  return (consumed != NULL) ? consumed : type;
}

// `type` with the step `op`. The result can be `type`. An alias that can't be
// unfolded stays as it is.
static ast_t* with_step(ast_t* type, cap_eph_op_t op, pass_opt_t* opt)
{
  switch(op)
  {
    case CAP_EPH_ALIAS:
    {
      // A subtype check can apply a step, and merging members checks subtypes.
      ast_t* aliased = alias_whole_type(type, false, false, opt);
      return (aliased != NULL) ? aliased : type;
    }

    case CAP_EPH_CONSUME:
      return consume_step(type, TK_NONE, opt);

    case CAP_EPH_UNALIAS:
      return consume_step(type, TK_ALIASED, opt);

    // Each of these two is two steps: `!` then `^`, and `^` then `!`.
    case CAP_EPH_ALIAS_KEEP_EPH:
    case CAP_EPH_STRIP:
    {
      bool alias_first = (op == CAP_EPH_ALIAS_KEEP_EPH);
      ast_t* first = with_step(type,
        alias_first ? CAP_EPH_ALIAS : CAP_EPH_CONSUME, opt);
      ast_t* second = with_step(first,
        alias_first ? CAP_EPH_CONSUME : CAP_EPH_ALIAS, opt);

      if((first != type) && (first != second))
        ast_free_unattached(first);

      return second;
    }
  }

  pony_assert(0);
  return type;
}

ast_t* add_step(ast_t* type, cap_eph_op_t op, pass_opt_t* opt)
{
  ast_t* result = with_step(type, op, opt);

  if(result != type)
    ast_free_unattached(type);

  return result;
}

ast_t* add_steps(ast_t* type, const cap_eph_op_t* ops, size_t count,
  pass_opt_t* opt)
{
  ast_t* result = ast_dup(type);

  for(size_t i = 0; i < count; i++)
    result = add_step(result, ops[i], opt);

  return result;
}

ast_t* viewpoint_only_steps(ast_t* arrow, pass_opt_t* opt)
{
  pony_assert(ast_id(arrow) == TK_ARROW);

  if((viewpoint_recorded_type(arrow) == NULL) ||
    (ast_id(ast_child(arrow)) != TK_REF) ||
    viewpoint_waits_for_aliases(arrow))
    return NULL;

  cap_eph_op_t ops[2];
  size_t count = arrow_mods_ops(arrow, ops);
  return (count == 0) ? NULL :
    add_steps(ast_childidx(arrow, 1), ops, count, opt);
}

static ast_t* alias_impl(ast_t* type, bool keep_ephemeral,
  elements_t* elements, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      ast_t* r_type = ast_from(type, ast_id(type));
      alias_memo_t* seen = alias_memo_create();
      ast_t* last = NULL;
      bool changed = false;
      bool ok = alias_members(type, r_type, &last, seen, keep_ephemeral,
        &changed, elements, opt);
      alias_memo_free(seen);

      if(ok && changed)
      {
        if(elements->merges)
          merge_changed_union(type, &r_type, opt);

        return r_type;
      }

      ast_free_unattached(r_type);
      return ok ? type : NULL;
    }

    case TK_TUPLETYPE:
    {
      // Alias each element, returning type unchanged if no element changes.
      ast_t* r_type = NULL;
      ast_t* child = ast_child(type);

      while(child != NULL)
      {
        ast_t* aliased_child;

        if(!find_element(elements, child, &aliased_child))
          aliased_child = record_element(elements, child,
            alias_impl(child, keep_ephemeral, elements, opt), opt);

        if(aliased_child == NULL)
        {
          ast_free_unattached(r_type);
          return NULL;
        }

        if((r_type == NULL) && (aliased_child != child))
        {
          r_type = ast_from(type, ast_id(type));

          for(ast_t* prev = ast_child(type); prev != child;
            prev = ast_sibling(prev))
            ast_append(r_type, ast_dup(prev));
        }

        if(r_type != NULL)
        {
          ast_append(r_type,
            (aliased_child == child) ? ast_dup(child) : aliased_child);
        }

        child = ast_sibling(child);
      }

      return (r_type != NULL) ? r_type : type;
    }

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
      return alias_single(type, keep_ephemeral);

    case TK_TYPEALIASREF:
    {
      if(viewpoint_waits_for_aliases(type))
        return add_waiting_alias_step(type,
          keep_ephemeral ? CAP_EPH_ALIAS_KEEP_EPH : CAP_EPH_ALIAS);

      unfold_scope_begin();
      ast_t* unfolded = typealias_unfold(type);
      ast_t* result = (unfolded != NULL) ?
        alias_impl(unfolded, keep_ephemeral, elements, opt) : NULL;

      if((result != NULL) && (result == unfolded))
      {
        // Unfolding to a single type parameter is strictly simpler and drops
        // the alias wrapper so recursive-alias step resolution sees the
        // underlying parameter.
        if(ast_id(unfolded) == TK_TYPEPARAMREF)
        {
          unfold_scope_end();
          return unfolded;
        }

        result = type;
      }

      ast_free_unattached(unfolded);
      unfold_scope_end();
      return result;
    }

    case TK_ARROW:
    {
      AST_GET_CHILDREN(type, left, right);
      cap_eph_op_t op = keep_ephemeral ? CAP_EPH_ALIAS_KEEP_EPH : CAP_EPH_ALIAS;

      // As for an alias. The flatten pass applies the step to what the
      // viewpoint reduces to.
      if(viewpoint_waits_for_aliases(type))
        return add_waiting_step(type, op);

      // A left side that can only be val, box or tag gives only val, box and
      // tag for every right side, and each of those is its own alias. Aliasing
      // the right side instead would be wrong: val->(iso!) is val->tag, a tag,
      // but (val->iso)! is a val.
      if(arrow_mods_empty(type) &&
        !viewpoint_arrow_left_can_pass_mutable(type, opt))
        return type;

      // Aliasing applies to the whole viewpoint: (iso->A)! is the alias of an
      // iso, a tag, where iso->(A!) would still be an iso for a ref A.
      if(viewpoint_arrow_takes_whole_eph(type, op, opt))
      {
        ast_t* whole = ast_dup(type);
        viewpoint_arrow_apply_eph(whole, op, type, opt);

        if(arrow_mods_equal(whole, type))
        {
          ast_free_unattached(whole);
          return type;
        }

        return whole;
      }

      // Aliasing the right side gives the same result here.
      ast_t* aliased_right = alias_impl(right, keep_ephemeral, elements, opt);

      if(aliased_right == NULL)
        return NULL;

      if(aliased_right == right)
        return type;

      return ast_from_arrow(type, left, aliased_right);
    }

    case TK_LAMBDATYPE:
    case TK_BARELAMBDATYPE:
    case TK_FUNTYPE:
    case TK_INFERTYPE:
    case TK_ERRORTYPE:
    case TK_DONTCARETYPE:
      return type;

    default: {}
  }

  pony_assert(0);
  return NULL;
}

// `merges` is the field of elements_t.
static ast_t* alias_whole_type(ast_t* type, bool keep_ephemeral, bool merges,
  pass_opt_t* opt)
{
  elements_t elements = elements_start();
  elements.merges = merges;
  ast_t* aliased = alias_impl(type, keep_ephemeral, &elements, opt);

  if(elements_restart(&elements))
    aliased = alias_impl(type, keep_ephemeral, &elements, opt);

  elements_finish(&elements);
  return aliased;
}

ast_t* alias(ast_t* type, pass_opt_t* opt)
{
  return alias_whole_type(type, false, true, opt);
}

ast_t* alias_held(ast_t* type, pass_opt_t* opt)
{
  ast_t* held = fold_as_held_step(type, opt);
  ast_t* aliased = alias(held, opt);

  if((held != type) && (held != aliased))
    ast_free_unattached(held);

  return aliased;
}

ast_t* alias_keep_ephemeral(ast_t* type, pass_opt_t* opt)
{
  return alias_whole_type(type, true, true, opt);
}

// Adds each distinct member of `isect` to `members`. A nested intersection, or
// an alias to one, adds its own members instead. Returns false if a member
// isn't compatible with one already in `members`, or if an alias can't be
// unfolded. `seen` has the aliases to intersections that were already added.
// Other aliases aren't in it, because a member that repeats must be compatible
// with itself.
static bool add_compatible_members(ast_t* isect, ast_t* members,
  alias_memo_t* seen, bool allow_ephemeral, alias_memo_t** pairs,
  pass_opt_t* opt)
{
  for(ast_t* child = ast_child(isect); child != NULL;
    child = ast_sibling(child))
  {
    ast_t* member = child;

    if(ast_id(child) == TK_TYPEALIASREF)
    {
      const void* ignored;

      if(alias_memo_get(seen, child, &ignored))
        continue;

      member = typealias_unfold(child);

      if(member == NULL)
        return false;

      if(ast_id(member) == TK_ISECTTYPE)
        alias_memo_put(seen, child, NULL);
    }

    bool ok = true;

    if(ast_id(member) == TK_ISECTTYPE)
    {
      ok = add_compatible_members(member, members, seen, allow_ephemeral,
        pairs, opt);
    } else {
      bool found = false;

      for(ast_t* m = ast_child(members); ok && (m != NULL);
        m = ast_sibling(m))
      {
        ok = is_compat_type_with(m, member, allow_ephemeral, pairs, opt);
        found = found || type_same_tree(m, member);
      }

      if(ok && !found)
        ast_append(members, member);
    }

    if(member != child)
      ast_free_unattached(member);

    if(!ok)
      return false;
  }

  return true;
}

// As is_isect_compatible. `*pairs` is for is_compat_type_with.
static bool is_isect_compatible_with(ast_t* isect, bool allow_ephemeral,
  alias_memo_t** pairs, pass_opt_t* opt)
{
  // With `type B is (A & A)`, `type C is (B & B)` and so on, each level doubles
  // the number of members, so expand each alias to an intersection only once.
  ast_t* members = ast_from(isect, TK_ISECTTYPE);
  alias_memo_t* seen = alias_memo_create();
  unfold_scope_begin();
  bool ok = add_compatible_members(isect, members, seen, allow_ephemeral,
    pairs, opt);
  unfold_scope_end();
  alias_memo_free(seen);
  ast_free_unattached(members);
  return ok;
}

bool is_isect_compatible(ast_t* isect, bool allow_ephemeral, pass_opt_t* opt)
{
  alias_memo_t* pairs = NULL;
  bool ok = is_isect_compatible_with(isect, allow_ephemeral, &pairs, opt);
  alias_memo_free(pairs);
  return ok;
}

ast_t* apply_modifier(ast_t* type, token_id eph, pass_opt_t* opt)
{
  switch(eph)
  {
    case TK_EPHEMERAL:
      return with_step(type, CAP_EPH_CONSUME, opt);

    case TK_ALIASED:
      return with_step(type, CAP_EPH_ALIAS, opt);

    default:
      return type;
  }
}

static bool cap_can_be_mutable(token_id cap, token_id eph)
{
  cap_aliasing(&cap, &eph);

  cap_member_t members[CAP_MEMBERS_MAX];
  int n = cap_members(cap, eph, members);

  for(int i = 0; i < n; i++)
  {
    if(cap_mutable(members[i].cap))
      return true;
  }

  return false;
}

static bool type_can_be_mutable(ast_t* type, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_ISO:
    case TK_TRN:
    case TK_REF:
    case TK_THISTYPE:
      return true;

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
      if((ast_id(type) == TK_TYPEPARAMREF) || ast_is_dispatch_this(type) ||
        cap_series_ends_in_view(type))
      {
        token_id caps[CAP_SPLIT_MAX];
        token_id ephs[CAP_SPLIT_MAX];
        int count = 0;

        if(!viewpoint_possible_caps(type, caps, ephs, &count, opt) ||
          (count == 0))
          return true;

        for(int i = 0; i < count; i++)
        {
          if(cap_can_be_mutable(caps[i], ephs[i]))
            return true;
        }

        return false;
      }

      return cap_can_be_mutable(type_cap(type), type_eph(type));

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return false;

      bool ok = type_can_be_mutable(unfolded, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(type_can_be_mutable(child, opt))
          return true;
      }
      return false;

    case TK_ARROW:
    {
      token_id caps[CAP_SPLIT_MAX];
      token_id ephs[CAP_SPLIT_MAX];
      int count = 0;

      if(viewpoint_possible_caps(type, caps, ephs, &count, opt) && (count > 0))
      {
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

      ast_t* right = ast_childidx(type, 1);
      return viewpoint_arrow_left_can_pass_mutable(type, opt) &&
        type_can_be_mutable(right, opt);
    }

    default:
      return false;
  }
}

// Whether some instantiation of the viewpoint `type` is `iso^` or `trn^`. Sets
// `listed` to false, and returns false, if its capabilities can't be listed or
// the list is empty.
static bool arrow_maybe_unique_ephemeral(ast_t* type,
  bool* listed, pass_opt_t* opt)
{
  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;
  *listed = viewpoint_possible_caps(type, caps, ephs, &count, opt) &&
    (count > 0);

  if(!*listed)
    return false;

  for(int i = 0; i < count; i++)
  {
    token_id c = caps[i];
    token_id e = ephs[i];
    cap_aliasing(&c, &e);

    if(e == TK_EPHEMERAL)
      return true;
  }

  return false;
}

// `type`, the right side of a viewpoint, with `cap` recorded as a consume and
// every arrow dropped. Doesn't check that the value can be consumed to `cap`:
// the caller must check that against the whole viewpoint.
static ast_t* consume_view_target(ast_t* type, token_id cap, ast_t* pos,
  pass_opt_t* opt, refused_cap_t* refused)
{
  switch(ast_id(type))
  {
    case TK_ARROW:
      return consume_view_target(ast_childidx(type, 1), cap, pos, opt,
        refused);

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    {
      ast_t* r_type = ast_dup(type);
      token_id eph = type_eph(r_type);
      pony_assert(pos != NULL);
      consume_before_convert(r_type, pos);
      type_convert(r_type, CAPENTRY_CONSUME, cap, cap, TK_NONE, eph, pos);

      if(ast_id(r_type) == TK_TYPEPARAMREF)
      {
        if(cap_tracks_eph(cap) && !is_cap_set(cap))
          type_set_eph(r_type, TK_EPHEMERAL);

        return finalize_converted_typeparamref(r_type, cap, pos, opt, true,
          refused);
      }

      if(!cap_tracks_eph(cap))
        type_set_eph(r_type, TK_NONE);

      return r_type;
    }

    default: {}
  }

  // A viewpoint over a union, an intersection, a tuple or a type alias is
  // distributed over it before it is the type of a value.
  pony_assert(0);
  return NULL;
}

// Whether some capability an arrow with whole-type steps can have is iso^ or
// trn^. When the capabilities can't be listed, whether the steps can leave the
// value ephemeral.
static bool modified_arrow_maybe_unique_ephemeral(ast_t* type, pass_opt_t* opt)
{
  bool listed;

  if(arrow_maybe_unique_ephemeral(type, &listed, opt))
    return true;

  return !listed && arrow_mods_may_leave_ephemeral(type);
}

// Whether every capability that `consumed`, a consumed viewpoint, can have
// is one it can be consumed to `cap` from. When the capabilities can't be
// listed, judges the viewpoint's upper bound.
static bool arrow_caps_consume_to(ast_t* consumed, token_id cap,
  pass_opt_t* opt)
{
  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;

  if(viewpoint_possible_caps(consumed, caps, ephs, &count, opt) && (count > 0))
  {
    for(int i = 0; i < count; i++)
    {
      if(!is_cap_sub_cap_bound(caps[i], ephs[i], cap, TK_NONE))
        return false;
    }

    return true;
  }

  ast_t* upper = viewpoint_upper(consumed, opt);

  if((upper == NULL) || ((ast_id(upper) != TK_NOMINAL) &&
    (ast_id(upper) != TK_TYPEPARAMREF)))
  {
    ast_free_unattached(upper);
    return false;
  }

  bool ok = is_cap_sub_cap_bound(type_cap(upper), type_eph(upper), cap,
    TK_NONE);
  ast_free_unattached(upper);
  return ok;
}

static ast_t* consume_type_rule(ast_t* type, token_id cap, eph_rule_t rule,
  elements_t* elements, ast_t* pos, pass_opt_t* opt,
  refused_cap_t* refused);

// Consume an arrow without whole-type steps: check it against `rule`, then
// record the consume on the whole arrow when its left side can be iso or trn,
// or on its right side otherwise.
static ast_t* consume_unmodified_arrow(ast_t* type, token_id cap,
  eph_rule_t rule, elements_t* elements, ast_t* pos, pass_opt_t* opt,
  refused_cap_t* refused)
{
  bool allow_ephemeral = rule_keeps_eph(rule);
  AST_GET_CHILDREN(type, left, right);

  bool reject = !allow_ephemeral &&
    viewpoint_left_is_ephemeral_isolated(left, NULL, opt) &&
    (viewpoint_arrow_downgrade(type, opt) != VIEWPOINT_DOWNGRADE_ALWAYS) &&
    type_can_be_mutable(right, opt);

  if(reject)
    return NULL;

  // A viewpoint is `iso^` or `trn^` only if its left side can be `iso`,
  // `trn`, or `ref`: `box->A^` is never `iso^` even when `A^` is or can
  // be.
  eph_rule_t right_rule = rule;

  if(!allow_ephemeral)
  {
    if(!viewpoint_arrow_left_can_pass_mutable(type, opt))
    {
      right_rule = EPH_KEEP;
    }
    else
    {
      // Judge the viewpoint by the capabilities it can have. If none is `iso^`
      // or `trn^`, accept it, although its right side can be: `iso->trn^` is
      // `iso`. If one is, EPH_DENY_MAYBE_UNIQUE rejects it. Otherwise, or if
      // the capabilities can't be listed, judge the right side by `rule`.
      bool listed;
      bool maybe_unique = arrow_maybe_unique_ephemeral(type, &listed, opt);

      if(maybe_unique && (rule == EPH_DENY_MAYBE_UNIQUE))
        return NULL;

      if(listed && !maybe_unique)
        right_rule = EPH_KEEP;
    }
  }

  bool to_cap = (cap != TK_NONE) && (cap != TK_ALIASED);

  // `right` can have another rule or capability, so the same reference can
  // become something else there. In a first walk, `count` can then include a
  // reference once for each arrow. The second walk then starts later or not at
  // all, which costs time but doesn't change the type.
  alias_memo_t* found = elements->found;
  elements->found = NULL;
  ast_t* r_right = consume_type_rule(right, to_cap ? TK_NONE : cap,
    right_rule, elements, pos, opt, refused);
  alias_memo_free(elements->found);
  elements->found = found;

  if(r_right == NULL)
    return NULL;

  cap_eph_op_t op = (cap == TK_ALIASED) ? CAP_EPH_UNALIAS : CAP_EPH_CONSUME;

  if(viewpoint_arrow_takes_whole_eph(type, op, opt))
  {
    if(r_right != right)
      ast_free_unattached(r_right);

    ast_t* whole = ast_dup(type);
    viewpoint_arrow_apply_eph(whole, op, (pos != NULL) ? pos : type, opt);
    return whole;
  }

  return ast_from_arrow(type, left, r_right);
}

bool add_member_copy(alias_memo_t** added, ast_t* member, token_id kind,
  ast_t* last)
{
  bool one = (kind == TK_UNIONTYPE) && (last != NULL) &&
    (ast_child(ast_parent(last)) != last);
  const void* copies = NULL;
  alias_memo_get(*added, member, &copies);

  if((uintptr_t)copies >= (one ? 1 : 2))
    return false;

  alias_memo_add(added, member, (const void*)((uintptr_t)copies + 1));
  return true;
}

// Consumes each member of the union or intersection `type` and appends it to
// `r_type`, which is the same kind of type. `last` is the last member of
// `r_type`, or NULL. A nested type of that kind, or an alias to one, adds its
// own members instead, except when a second walk keeps the alias (elements_t).
// Returns false if a member can't be consumed, if a type alias can't be
// unfolded, or if the walk has to stop because aliases repeat often.
// `seen` has the aliases to nested types of that kind that aren't kept. They
// add nothing when they repeat. `added` has the members that those aliases
// add, for add_member_copy, which limits the copies only of members that come
// from such an alias. `in_alias` is whether `type` was reached through one.
static bool consume_members(ast_t* type, ast_t* r_type, ast_t** last,
  alias_memo_t* seen, alias_memo_t** added, bool in_alias, token_id cap,
  eph_rule_t rule, elements_t* elements, ast_t* pos, pass_opt_t* opt,
  refused_cap_t* refused)
{
  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    ast_t* member = child;

    // A member that waits gets its own step, as in alias_impl.
    if((ast_id(child) == TK_TYPEALIASREF) &&
      !viewpoint_waits_for_aliases(child))
    {
      const void* ignored;

      if(alias_memo_get(seen, child, &ignored))
        continue;

      member = typealias_unfold(child);

      if(member == NULL)
        return false;
    }

    bool ok = true;
    bool nests = ast_id(member) == ast_id(r_type);
    bool counts = (member != child) && counts_as_element(member, r_type);
    ast_t* consumed = NULL;

    if(nests && (member != child) && !(counts && elements->keep))
      alias_memo_put(seen, child, NULL);

    if(counts && find_element(elements, child, &consumed))
    {
      ok = consumed != NULL;

      if(ok)
        ast_list_append(r_type, last, consumed);
    } else if(nests && !(counts && elements->keep)) {
      ok = consume_members(member, r_type, last, seen, added,
        in_alias || (member != child), cap, rule, elements, pos, opt,
        refused);
    } else if(nests || !in_alias || add_member_copy(added, member,
      ast_id(r_type), *last))
    {
      consumed = consume_type_rule(member, cap, rule, elements, pos, opt,
        refused);

      // If `consumed` is `member`, the code below adds it to `r_type` or frees
      // it, so don't free it again.
      if(consumed == member)
        member = child;

      if(counts)
        consumed = record_element(elements, child, consumed, opt);

      ok = consumed != NULL;

      // A kept reference can repeat, so that a union never has only one member.
      // An alias that expands adds its members once, and add_member_copy limits
      // how often each of them repeats.
      if(ok && nests && (ast_id(consumed) == ast_id(r_type)))
      {
        alias_memo_put(seen, child, NULL);

        for(ast_t* m = ast_pop(consumed); m != NULL; m = ast_pop(consumed))
        {
          if(add_member_copy(added, m, ast_id(r_type), *last))
            ast_list_append(r_type, last, m);
          else
            ast_free_unattached(m);
        }

        ast_free_unattached(consumed);
      } else if(ok) {
        ast_list_append(r_type, last, consumed);
      }
    }

    if(member != child)
      ast_free_unattached(member);

    if(!ok)
      return false;
  }

  return true;
}

static ast_t* consume_type_rule(ast_t* type, token_id cap, eph_rule_t rule,
  elements_t* elements, ast_t* pos, pass_opt_t* opt,
  refused_cap_t* refused)
{
  bool allow_ephemeral = rule_keeps_eph(rule);

  switch(ast_id(type))
  {
    case TK_DONTCARETYPE:
      return type;

    case TK_ISECTTYPE:
    {
      if((rule != EPH_KEEP_ANY_ISECT) &&
        !is_isect_compatible_with(type, allow_ephemeral, &elements->compatible,
          opt))
        return NULL;
    }
    // fall-through
    case TK_UNIONTYPE:
    {
      ast_t* r_type = ast_from(type, ast_id(type));
      alias_memo_t* seen = alias_memo_create();
      alias_memo_t* added = NULL;
      ast_t* last = NULL;
      bool ok = consume_members(type, r_type, &last, seen, &added, false, cap,
        rule, elements, pos, opt, refused);
      alias_memo_free(seen);
      alias_memo_free(added);

      if(!ok)
      {
        ast_free_unattached(r_type);
        return NULL;
      }

      if(elements->merges)
        merge_changed_union(type, &r_type, opt);

      return r_type;
    }

    case TK_TUPLETYPE:
    {
      // Consume each element.
      ast_t* r_type = ast_from(type, ast_id(type));
      ast_t* child = ast_child(type);

      while(child != NULL)
      {
        ast_t* r_right;

        if(!find_element(elements, child, &r_right))
          r_right = record_element(elements, child,
            consume_type_rule(child, cap, rule, elements, pos, opt,
              refused), opt);

        if(r_right == NULL)
        {
          ast_free_unattached(r_type);
          return NULL;
        }

        ast_append(r_type, r_right);
        child = ast_sibling(child);
      }

      return r_type;
    }

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
      return consume_single(type, cap, rule, pos, opt, refused);

    case TK_TYPEALIASREF:
    {
      // As in alias_impl.
      if(allow_ephemeral && ((cap == TK_NONE) || (cap == TK_ALIASED)) &&
        viewpoint_waits_for_aliases(type))
        return add_waiting_alias_step(type,
          (cap == TK_ALIASED) ? CAP_EPH_UNALIAS : CAP_EPH_CONSUME);

      unfold_scope_begin();
      ast_t* unfolded = typealias_unfold(type);
      ast_t* result = (unfolded != NULL) ?
        consume_type_rule(unfolded, cap, rule, elements, pos, opt,
          refused) : NULL;

      if(result != unfolded)
        ast_free_unattached(unfolded);

      unfold_scope_end();
      return result;
    }

    case TK_ARROW:
    {
      ast_t* right = ast_childidx(type, 1);
      bool to_cap = (cap != TK_NONE) && (cap != TK_ALIASED);
      ast_t* consumed = NULL;

      // As in alias_impl.
      if(allow_ephemeral && !to_cap && viewpoint_waits_for_aliases(type))
        return add_waiting_step(type,
          (cap == TK_ALIASED) ? CAP_EPH_UNALIAS : CAP_EPH_CONSUME);

      if(!arrow_mods_empty(type))
      {
        // Judge an arrow with whole-type steps by the capabilities it can
        // have, which include the steps.
        if(!allow_ephemeral && modified_arrow_maybe_unique_ephemeral(type, opt))
          return NULL;

        consumed = ast_dup(type);
        viewpoint_arrow_apply_eph(consumed,
          (cap == TK_ALIASED) ? CAP_EPH_UNALIAS : CAP_EPH_CONSUME,
          (pos != NULL) ? pos : type, opt);
      } else {
        consumed = consume_unmodified_arrow(type, cap, rule, elements, pos,
          opt, refused);

        if(consumed == NULL)
          return NULL;
      }

      if(!to_cap)
        return consumed;

      // The value's capability is what the consumed viewpoint gives at each
      // instantiation, not the right side's. A name whose type is a viewpoint
      // without whole-type steps owns its value: a value goes into such a
      // binding only as the consumed viewpoint, and an untyped binding of a
      // viewpoint gets the alias of the whole viewpoint.
      bool ok = arrow_caps_consume_to(consumed, cap, opt);
      ast_free_unattached(consumed);

      if(!ok)
        return NULL;

      // A value consumed to a fixed capability doesn't depend on the
      // viewpoint: T->String ref consumed to box is String box for every T.
      return consume_view_target(right, cap, pos, opt, refused);
    }

    case TK_FUNTYPE:
    case TK_INFERTYPE:
    case TK_ERRORTYPE:
      return type;

    default: {}
  }

  pony_assert(0);
  return NULL;
}

// Whether `type` is a recursive alias, or a union, a tuple or another alias with
// one that isn't inside a type argument. `seen` has the aliases without one.
static bool has_recursive_alias_rec(ast_t* type, alias_memo_t** seen)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_TUPLETYPE:
      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      {
        if(has_recursive_alias_rec(c, seen))
          return true;
      }

      return false;

    case TK_TYPEALIASREF:
    {
      if(typealias_is_recursive((ast_t*)ast_data(type)))
        return true;

      const void* ignored;

      if(alias_memo_get(*seen, type, &ignored))
        return false;

      ast_t* unfolded = typealias_unfold_nested_keep_recursive(type);
      bool found = (unfolded != NULL) &&
        has_recursive_alias_rec(unfolded, seen);
      ast_free_unattached(unfolded);
      alias_memo_add(seen, type, NULL);
      return found;
    }

    default:
      return false;
  }
}

static bool has_recursive_alias(ast_t* type)
{
  alias_memo_t* seen = NULL;
  bool found = has_recursive_alias_rec(type, &seen);
  alias_memo_free(seen);
  return found;
}

// Whether mark_consumed can take `type`.
static bool can_mark_consumed(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      {
        if(!can_mark_consumed(c))
          return false;
      }

      return true;

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    case TK_TYPEALIASREF:
      return cap_series_empty(type) && (type_eph(type) == TK_NONE);

    default:
      return false;
  }
}

// Puts a `^` on each part of `type`.
static void mark_consumed(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
        mark_consumed(c);
      break;

    default:
      type_set_eph(type, TK_EPHEMERAL);
  }
}

// Whether an alias of a value of `type` has the same type.
static bool is_own_alias(ast_t* type, pass_opt_t* opt)
{
  ast_t* aliased = alias_whole_type(type, false, false, opt);
  bool own = aliased == type;

  if(!own)
    ast_free_unattached(aliased);

  return own;
}

static bool isects_compatible_rec(ast_t* type, alias_memo_t** seen,
  alias_memo_t** pairs, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_ISECTTYPE:
      if(!is_isect_compatible_with(type, false, pairs, opt))
        return false;
      /* fall through */

    case TK_UNIONTYPE:
    case TK_TUPLETYPE:
      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      {
        if(!isects_compatible_rec(c, seen, pairs, opt))
          return false;
      }

      return true;

    case TK_TYPEALIASREF:
    {
      const void* ignored;

      if(alias_memo_get(*seen, type, &ignored))
        return true;

      alias_memo_add(seen, type, NULL);
      ast_t* unfolded = typealias_unfold(type);
      bool ok = (unfolded != NULL) &&
        isects_compatible_rec(unfolded, seen, pairs, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    default:
      return true;
  }
}

// Whether is_isect_compatible, with allow_ephemeral false, holds for each
// intersection in `type`.
static bool isects_compatible(ast_t* type, pass_opt_t* opt)
{
  alias_memo_t* seen = NULL;
  alias_memo_t* pairs = NULL;
  unfold_scope_begin();
  bool ok = isects_compatible_rec(type, &seen, &pairs, opt);
  unfold_scope_end();
  alias_memo_free(seen);
  alias_memo_free(pairs);
  return ok;
}

static ast_t* consume_whole_type(ast_t* type, token_id cap, eph_rule_t rule,
  ast_t* pos, pass_opt_t* opt, refused_cap_t* refused)
{
  // Each step below unfolds the same aliases.
  unfold_scope_begin();

  // A recursive alias isn't the same type as what it names when types merge (see
  // guard_types_merge), so it stays if there is nothing to change. That is so if
  // an alias of the value has the same type: a `^` only matters for what can be
  // iso or trn. Callers free the result for a union, a tuple or an alias, so
  // this gives them a copy.
  if(((cap == TK_NONE) || (cap == TK_ALIASED)) && has_recursive_alias(type) &&
    is_own_alias(type, opt))
  {
    unfold_scope_end();
    return ast_dup(type);
  }

  // A plain consume keeps the members that the source states. If aliases add
  // the same member more than once, consume_members limits how many of them.
  elements_t elements = elements_start();
  elements.merges = (cap != TK_NONE) && (cap != TK_ALIASED);
  ast_t* consumed = consume_type_rule(type, cap, rule, &elements, pos, opt,
    refused);

  if(elements_restart(&elements))
  {
    refused_cap_clear(refused);

    // Aliases repeat often, so even with references, it can take long to build
    // the type. If nothing in it can be an iso or a trn, a consume only adds a
    // `^` to each part.
    if((cap == TK_NONE) && !rule_keeps_eph(rule) && can_mark_consumed(type) &&
      is_own_alias(type, opt) && isects_compatible(type, opt))
    {
      consumed = ast_dup(type);
      mark_consumed(consumed);
    }
    else
      consumed = consume_type_rule(type, cap, rule, &elements, pos, opt,
        refused);
  }

  elements_finish(&elements);
  unfold_scope_end();
  return consumed;
}

// consume_whole_type for a type that has to hold a value.
static ast_t* consume_value_type(ast_t* type, token_id cap, eph_rule_t rule,
  ast_t* pos, pass_opt_t* opt, refused_cap_t* refused)
{
  refused_cap_t local_refused = REFUSED_CAP_NONE;
  refused_cap_t* out = (refused != NULL) ? refused :
    &local_refused;

  // Folding compares every two members of a union, and it's needed only when a
  // member can't hold a value.
  ast_t* consumed = consume_whole_type(type, cap, rule, pos, opt, out);

  if(consumed != NULL)
    return consumed;

  if(out->name != NULL)
    return NULL;

  ast_t* folded = fold_as_held(type, NULL, opt);

  if(folded == type)
    return NULL;

  consumed = consume_whole_type(folded, cap, rule, pos, opt, out);

  if(consumed != folded)
    ast_free_unattached(folded);

  return consumed;
}

ast_t* consume_type_checked(ast_t* type, token_id cap, bool allow_ephemeral,
  ast_t* pos, pass_opt_t* opt, refused_cap_t* refused)
{
  refused_cap_clear(refused);

  if(allow_ephemeral)
    return consume_whole_type(type, cap, EPH_KEEP, pos, opt, refused);

  return consume_value_type(type, cap, EPH_DENY_UNIQUE, pos, opt,
    refused);
}

ast_t* consume_type(ast_t* type, token_id cap, bool allow_ephemeral,
  ast_t* pos, pass_opt_t* opt)
{
  return consume_type_checked(type, cap, allow_ephemeral, pos, opt, NULL);
}

ast_t* consume_binding_type(ast_t* type, pass_opt_t* opt)
{
  return consume_value_type(type, TK_NONE, EPH_DENY_MAYBE_UNIQUE, NULL, opt,
    NULL);
}

static void note_star_typeparam_walk(errorframe_t* frame, ast_t* pos,
  ast_t* type, alias_memo_t** seen)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    case TK_ARROW:
    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
        note_star_typeparam_walk(frame, pos, child, seen);

      return;

    case TK_TYPEPARAMREF:
    case TK_TYPEALIASREF:
      break;

    default:
      return;
  }

  const void* known;

  if(alias_memo_get(*seen, type, &known))
    return;

  alias_memo_add(seen, type, NULL);

  if(ast_id(type) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold_nested(type);

    if(unfolded != NULL)
    {
      note_star_typeparam_walk(frame, pos, unfolded, seen);
      ast_free_unattached(unfolded);
    }

    return;
  }

  // For the `^` of an `A!`, writing `A!` isn't the answer.
  if(!is_ephemeral_star(type) || (type_modifier_text(type, 1) != NULL))
    return;

  const char* name = ast_nice_name(ast_child(type));
  ast_error_frame(frame, pos, "%s has the capability %s, so it can be "
    "ephemeral. Use %s! in place of %s", name,
    cap_print(type_start_cap(type)), name, name);
}

void note_star_typeparam(errorframe_t* frame, ast_t* pos, ast_t* type)
{
  alias_memo_t* seen = NULL;
  note_star_typeparam_walk(frame, pos, type, &seen);
  alias_memo_free(seen);
}

bool is_binding_type_maybe_unique_only(ast_t* type, pass_opt_t* opt)
{
  ast_t* strict = consume_binding_type(type, opt);

  if(strict != NULL)
  {
    if(strict != type)
      ast_free_unattached(strict);

    return false;
  }

  ast_t* plain = consume_type(type, TK_NONE, false, NULL, opt);

  if(plain == NULL)
    return false;

  if(plain != type)
    ast_free_unattached(plain);

  return true;
}

enum
{
  RECOVER_CHECK_TUPLE = 1 << 0,
  RECOVER_CHECK_ISECT_VP = 1 << 1,
  RECOVER_CHECK_REFUSED = 1 << 2,

  // The type is a result of fold_as_value, or a member of one.
  RECOVER_COLLAPSED = 1 << 3
};

static ast_t* recover_type_inner(ast_t* type, token_id cap, ast_t* pos,
  pass_opt_t* opt, recovery_t* tuple_elem_recover, unsigned flags,
  refused_cap_t* refused);

typedef struct unsat_walk_t
{
  alias_memo_t* seen;
  astlist_t* checked_defs;
  ast_t* visited_refs;
  ast_t* pos;
  bool collect_refs;
  bool indeterminate;
  pass_opt_t* opt;
} unsat_walk_t;

typedef struct unsat_ctx_t
{
  unsat_walk_t* state;
  bool found;
} unsat_ctx_t;

static bool type_has_unsatisfiable_component_walk(ast_t* type,
  unsat_walk_t* state);

static void unsat_in_ctx(ast_t** typep, void* env)
{
  unsat_ctx_t* ctx = (unsat_ctx_t*)env;

  if(!ctx->found && type_has_unsatisfiable_component_walk(*typep, ctx->state))
    ctx->found = true;
}

static bool ast_references_typeparam(ast_t* node, ast_t* target)
{
  if(node == NULL)
    return false;

  if(ast_id(node) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(node);
    return (def != NULL) && (unwrap_narrowed_typeparam(def) == target);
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
        if((typealias_param_paths(def, idx) != 0) &&
          ast_references_typeparam(arg, target))
          return true;
      }

      return false;
    }
  }

  for(ast_t* child = ast_child(node); child != NULL; child = ast_sibling(child))
  {
    if(ast_references_typeparam(child, target))
      return true;
  }

  return false;
}

static ast_t* enclosing_method_of(ast_t* node)
{
  for(ast_t* cur = node; cur != NULL; cur = ast_parent(cur))
  {
    token_id id = ast_id(cur);

    if((id == TK_FUN) || (id == TK_BE) || (id == TK_NEW))
      return cur;
  }

  return NULL;
}

// The type declaration that `node` is or is in. This includes a type alias.
static ast_t* enclosing_entity_of(ast_t* node)
{
  for(ast_t* cur = node; cur != NULL; cur = ast_parent(cur))
  {
    switch(ast_id(cur))
    {
      case TK_CLASS:
      case TK_ACTOR:
      case TK_PRIMITIVE:
      case TK_STRUCT:
      case TK_TRAIT:
      case TK_INTERFACE:
      case TK_TYPE:
        return cur;

      default:
        break;
    }
  }

  return NULL;
}

#define CONNECTED_SIBS_INLINE 16

static ast_t* active_sibling_def(ast_t* sib, ast_t* pos, strtable_t* strtab)
{
  if(pos == NULL)
    return sib;

  const char* name = ast_name(ast_child(sib));
  const char* rkey = NULL;

  for(ast_t* cursor = pos; cursor != NULL; cursor = ast_scope_parent(cursor))
  {
    token_id cid = ast_id(cursor);

    if(cid == TK_MODULE)
      break;

    if((cid != TK_IFTYPE) &&
      !(((cid == TK_FUN) || (cid == TK_BE) || (cid == TK_NEW)) &&
        (ast_id(ast_childidx(cursor, 5)) != TK_NONE)))
      continue;

    if(!ast_has_scope(cursor))
      continue;

    ast_t* found = ast_get_own(cursor, name);

    if((found != NULL) && (ast_id(found) == TK_TYPEPARAM) &&
      (unwrap_narrowed_typeparam(found) == sib))
      return found;

    if(strtab != NULL)
    {
      if(rkey == NULL)
        rkey = typeparam_receiver_key(strtab, name);

      found = ast_get_own(cursor, rkey);

      if((found != NULL) && (ast_id(found) == TK_TYPEPARAM) &&
        (unwrap_narrowed_typeparam(found) == sib))
        return found;
    }
  }

  return sib;
}

typedef struct connected_sibs_t
{
  ast_t* inline_sibs[CONNECTED_SIBS_INLINE];
  ast_t* inline_active[CONNECTED_SIBS_INLINE];
  bool inline_in_comp[CONNECTED_SIBS_INLINE];
  bool inline_reaches_base[CONNECTED_SIBS_INLINE];
  ast_t** sibs;
  ast_t** active_sibs;
  bool* in_comp;
  bool* reaches_base;
  ast_t* base;
  size_t base_idx;
  size_t count;
  bool has_reverse_sib;
} connected_sibs_t;

static void connected_sibs_free(connected_sibs_t* cs)
{
  if((cs->sibs != NULL) && (cs->sibs != cs->inline_sibs))
  {
    ponyint_pool_free_size(cs->count * sizeof(ast_t*), cs->sibs);
    ponyint_pool_free_size(cs->count * sizeof(ast_t*), cs->active_sibs);
    ponyint_pool_free_size(cs->count * sizeof(bool), cs->in_comp);

    if(cs->reaches_base != NULL)
      ponyint_pool_free_size(cs->count * sizeof(bool), cs->reaches_base);
  }
}

// Find the type parameters whose constraints lead to the base.
static void connected_sibs_find_reverse(connected_sibs_t* cs)
{
  size_t inline_queue[CONNECTED_SIBS_INLINE];
  size_t* queue = (cs->count <= CONNECTED_SIBS_INLINE) ? inline_queue :
    (size_t*)ponyint_pool_alloc_size(cs->count * sizeof(size_t));
  size_t head = 0;
  size_t tail = 0;
  queue[tail++] = cs->base_idx;

  while(head < tail)
  {
    size_t i = queue[head++];

    for(size_t j = 0; j < cs->count; j++)
    {
      if(cs->reaches_base[j] || !cs->in_comp[j])
        continue;

      ast_t* con_j = ast_childidx(cs->active_sibs[j], 1);

      if(ast_references_typeparam(con_j, cs->sibs[i]))
      {
        cs->reaches_base[j] = true;
        queue[tail++] = j;

        if(j != cs->base_idx)
          cs->has_reverse_sib = true;
      }
    }
  }

  if(queue != inline_queue)
    ponyint_pool_free_size(cs->count * sizeof(size_t), queue);
}

// Add to the component each type parameter that a constraint in it names.
// Unless `forward_only`, also add each one whose constraint names one in it.
// Returns whether that added any.
static bool connected_sibs_close(connected_sibs_t* cs, bool forward_only)
{
  bool added = false;
  bool changed = true;

  while(changed)
  {
    changed = false;

    for(size_t i = 0; i < cs->count; i++)
    {
      if(!cs->in_comp[i])
        continue;

      ast_t* con_i = ast_childidx(cs->active_sibs[i], 1);

      for(size_t j = 0; j < cs->count; j++)
      {
        if(cs->in_comp[j])
          continue;

        ast_t* con_j = ast_childidx(cs->active_sibs[j], 1);

        if(ast_references_typeparam(con_i, cs->sibs[j]) ||
          (!forward_only && ast_references_typeparam(con_j, cs->sibs[i])))
        {
          cs->in_comp[j] = true;
          changed = true;
          added = true;
        }
      }
    }
  }

  return added;
}

// Fill `cs` with the type parameters that are connected to `def` at `pos`.
// Returns false if `def` isn't a type parameter of an entity or a method, or if
// it's the only type parameter there and `or_alone` is false.
static bool connected_sibs_collect(ast_t* def, ast_t* pos, strtable_t* strtab,
  bool compute_reverse, bool or_alone, connected_sibs_t* cs)
{
  memset(cs, 0, sizeof(*cs));
  ast_t* base = unwrap_narrowed_typeparam(def);

  if(base == NULL)
    return false;

  ast_t* tps = ast_parent(base);

  if((tps == NULL) || (ast_id(tps) != TK_TYPEPARAMS))
    return false;

  ast_t* owner = ast_parent(tps);

  if(owner == NULL)
    return false;

  ast_t* entity = NULL;
  ast_t* method = NULL;
  token_id owner_id = ast_id(owner);

  if((owner_id == TK_FUN) || (owner_id == TK_BE) || (owner_id == TK_NEW))
  {
    method = owner;
    entity = enclosing_entity_of(ast_parent(method));
  } else {
    entity = owner;
    ast_t* pos_method = enclosing_method_of(pos);

    if((pos_method != NULL) &&
      (enclosing_entity_of(ast_parent(pos_method)) == entity))
      method = pos_method;
  }

  if((entity == NULL) || (enclosing_entity_of(entity) != entity))
    return false;

  ast_t* entity_tps = ast_childidx(entity, 1);

  if((entity_tps != NULL) && (ast_id(entity_tps) != TK_TYPEPARAMS))
    entity_tps = NULL;

  ast_t* method_tps = (method != NULL) ? ast_childidx(method, 2) : NULL;

  if((method_tps != NULL) && (ast_id(method_tps) != TK_TYPEPARAMS))
    method_tps = NULL;

  size_t count = ((entity_tps != NULL) ? ast_childcount(entity_tps) : 0) +
    ((method_tps != NULL) ? ast_childcount(method_tps) : 0);

  if((count == 0) || ((count == 1) && !or_alone))
    return false;

  cs->sibs = (count <= CONNECTED_SIBS_INLINE) ? cs->inline_sibs :
    (ast_t**)ponyint_pool_alloc_size(count * sizeof(ast_t*));
  cs->active_sibs = (count <= CONNECTED_SIBS_INLINE) ? cs->inline_active :
    (ast_t**)ponyint_pool_alloc_size(count * sizeof(ast_t*));
  cs->in_comp = (count <= CONNECTED_SIBS_INLINE) ? cs->inline_in_comp :
    (bool*)ponyint_pool_alloc_size(count * sizeof(bool));

  if(compute_reverse)
    cs->reaches_base = (count <= CONNECTED_SIBS_INLINE) ?
      cs->inline_reaches_base :
      (bool*)ponyint_pool_alloc_size(count * sizeof(bool));

  cs->base = base;
  cs->base_idx = 0;
  cs->count = count;

  size_t idx = 0;

  if(entity_tps != NULL)
  {
    for(ast_t* sib = ast_child(entity_tps); sib != NULL;
      sib = ast_sibling(sib), idx++)
    {
      ast_t* act = active_sibling_def(sib, pos, strtab);

      if((sib == base) && (act == base))
        act = def;

      if(sib == base)
        cs->base_idx = idx;

      cs->sibs[idx] = sib;
      cs->active_sibs[idx] = act;
      cs->in_comp[idx] = (sib == base);

      if(compute_reverse)
        cs->reaches_base[idx] = (sib == base);
    }
  }

  if(method_tps != NULL)
  {
    for(ast_t* sib = ast_child(method_tps); sib != NULL;
      sib = ast_sibling(sib), idx++)
    {
      ast_t* act = active_sibling_def(sib, pos, strtab);

      if((sib == base) && (act == base))
        act = def;

      if(sib == base)
        cs->base_idx = idx;

      cs->sibs[idx] = sib;
      cs->active_sibs[idx] = act;
      cs->in_comp[idx] = (sib == base);

      if(compute_reverse)
        cs->reaches_base[idx] = (sib == base);
    }
  }

  connected_sibs_close(cs, false);

  if(compute_reverse)
    connected_sibs_find_reverse(cs);

  return true;
}

static bool connected_sibs_check_unsat(const connected_sibs_t* cs,
  unsat_walk_t* state)
{
  for(size_t i = 0; i < cs->count; i++)
  {
    if(!cs->in_comp[i] || (cs->sibs[i] == cs->base))
      continue;

    ast_t* target = cs->active_sibs[i];

    if(astlist_find(state->checked_defs, target) != NULL)
      continue;

    state->checked_defs = astlist_push(state->checked_defs, target);
    guard_rel_t rel = typeparam_def_is_unsatisfiable(target, state->pos,
      false, state->opt);

    if(rel == GUARD_REL_YES)
      return true;

    if(rel == GUARD_REL_INDETERMINATE)
      state->indeterminate = true;
  }

  return false;
}

static bool connected_siblings_unsat(ast_t* def, unsat_walk_t* state)
{
  strtable_t* strtab = (state->opt != NULL) ? state->opt->strtab : NULL;
  connected_sibs_t cs;

  if(!connected_sibs_collect(def, state->pos, strtab, false, false, &cs))
    return false;

  bool found = connected_sibs_check_unsat(&cs, state);
  connected_sibs_free(&cs);
  return found;
}

static bool type_has_unsatisfiable_component_walk(ast_t* type,
  unsat_walk_t* state)
{
  if(type == NULL)
    return false;

  switch(ast_id(type))
  {
    case TK_TYPEPARAMREF:
    {
      ast_t* def = (ast_t*)ast_data(type);

      if(def == NULL)
        return false;

      if(astlist_find(state->checked_defs, def) != NULL)
        return false;

      state->checked_defs = astlist_push(state->checked_defs, def);

      if(state->collect_refs)
      {
        if(state->visited_refs == NULL)
          state->visited_refs = ast_from(type, TK_TUPLETYPE);

        ast_append(state->visited_refs, ast_dup(type));
      }

      guard_rel_t rel = typeparam_def_is_unsatisfiable(def, state->pos,
        false, state->opt);

      if(rel == GUARD_REL_YES)
        return true;

      if(rel == GUARD_REL_INDETERMINATE)
        state->indeterminate = true;

      return connected_siblings_unsat(def, state);
    }

    case TK_NOMINAL:
    {
      ast_t* typeargs = ast_childidx(type, 2);

      if((typeargs != NULL) && (ast_id(typeargs) == TK_TYPEARGS))
      {
        for(ast_t* child = ast_child(typeargs); child != NULL;
          child = ast_sibling(child))
        {
          if(type_has_unsatisfiable_component_walk(child, state))
            return true;
        }
      }

      return false;
    }

    case TK_ARROW:
    {
      AST_GET_CHILDREN(type, left, right);

      if(type_has_unsatisfiable_component_walk(left, state) ||
        type_has_unsatisfiable_component_walk(right, state))
        return true;

      unsat_ctx_t ctx = {state, false};
      viewpoint_ctx_each_type(type, unsat_in_ctx, &ctx);
      return ctx.found;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(type_has_unsatisfiable_component_walk(child, state))
          return true;
      }

      return false;

    case TK_TYPEALIASREF:
    {
      const void* ignored;

      if(alias_memo_get(state->seen, type, &ignored))
        return false;

      alias_memo_add(&state->seen, type, NULL);

      // Inspect used alias type arguments before unfolding, because unfolding
      // can compact a viewpoint and erase its origin type parameter.
      ast_t* def = (ast_t*)ast_data(type);
      ast_t* typeargs = ast_childidx(type, 1);

      if((def != NULL) && (ast_id(def) == TK_TYPE) &&
        (typeargs != NULL) && (ast_id(typeargs) == TK_TYPEARGS))
      {
        size_t idx = 0;

        for(ast_t* arg = ast_child(typeargs); arg != NULL;
          arg = ast_sibling(arg), idx++)
        {
          if((typealias_param_paths(def, idx) != 0) &&
            type_has_unsatisfiable_component_walk(arg, state))
            return true;
        }
      }

      ast_t* unfolded = typealias_unfold_nested(type);

      if(unfolded == NULL)
        return false;

      bool found = type_has_unsatisfiable_component_walk(unfolded, state);
      ast_free_unattached(unfolded);
      return found;
    }

    default:
      return false;
  }
}

guard_rel_t type_has_unsatisfiable_typeparam(ast_t* type, ast_t* pos,
  pass_opt_t* opt)
{
  if(opt == NULL)
    return GUARD_REL_INDETERMINATE;

  bool saved_undecided = opt->check.undecided_caps;
  opt->check.undecided_caps = false;

  unsat_walk_t state = {NULL, NULL, NULL, pos, pos != NULL, false, opt};
  bool found = type_has_unsatisfiable_component_walk(type, &state);

  if(!found && (pos != NULL) && (state.visited_refs != NULL))
  {
    guard_rel_t grel = guard_never_runs_rel(pos, state.visited_refs, NULL,
      opt);

    if(grel == GUARD_REL_YES)
      found = true;
    else if(grel == GUARD_REL_INDETERMINATE)
      state.indeterminate = true;
  }

  guard_rel_t res = GUARD_REL_NO;

  if(found)
    res = GUARD_REL_YES;
  else if(state.indeterminate || opt->check.undecided_caps)
    res = GUARD_REL_INDETERMINATE;

  opt->check.undecided_caps = saved_undecided;
  alias_memo_free(state.seen);
  astlist_free(state.checked_defs);
  ast_free_unattached(state.visited_refs);
  return res;
}

static void tp_graph_scan_this_node(ast_t* node, bool declared_only,
  ast_t* pos, strtable_t* strtab, bool* has_this, astlist_t** visited);

static void tp_graph_scan_this_def(ast_t* def, bool declared_only, ast_t* pos,
  strtable_t* strtab, bool* has_this, astlist_t** visited)
{
  if((def == NULL) || *has_this)
    return;

  if(astlist_find(*visited, def) != NULL)
    return;

  *visited = astlist_push(*visited, def);

  ast_t* target = declared_only ?
    viewpoint_declared_typeparam_def(def) :
    resolve_active_tp_def(def, pos, strtab);

  if(target == NULL)
    return;

  if(target != def)
  {
    if(astlist_find(*visited, target) != NULL)
      return;

    *visited = astlist_push(*visited, target);
  }

  ast_t* con = declared_only ?
    typeparam_declared_constraint(target) : ast_childidx(target, 1);

  if((con == NULL) || (ast_id(con) == TK_NONE))
    return;

  tp_graph_scan_this_node(con, declared_only, pos, strtab, has_this,
    visited);
}

static void tp_graph_scan_this_node(ast_t* node, bool declared_only,
  ast_t* pos, strtable_t* strtab, bool* has_this, astlist_t** visited)
{
  if((node == NULL) || *has_this)
    return;

  if(ast_id(node) == TK_THISTYPE)
  {
    *has_this = true;
    return;
  }

  if(ast_id(node) == TK_TYPEPARAMREF)
  {
    tp_graph_scan_this_def((ast_t*)ast_data(node), declared_only, pos, strtab,
      has_this, visited);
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
        {
          tp_graph_scan_this_node(arg, declared_only, pos, strtab, has_this,
            visited);

          if(*has_this)
            return;
        }
      }

      return;
    }
  }

  for(ast_t* child = ast_child(node); child != NULL; child = ast_sibling(child))
  {
    tp_graph_scan_this_node(child, declared_only, pos, strtab, has_this,
      visited);

    if(*has_this)
      return;
  }
}

#define BASE_CAP_MASK_ALL ((1u << 6) - 1u)
#define BASE_CAP_MASK_LIFTING \
  (base_cap_bit(TK_ISO) | base_cap_bit(TK_TRN) | base_cap_bit(TK_VAL))

static unsigned int base_cap_bit(token_id cap)
{
  switch(cap)
  {
    case TK_ISO: return 1u << 0;
    case TK_TRN: return 1u << 1;
    case TK_REF: return 1u << 2;
    case TK_VAL: return 1u << 3;
    case TK_BOX: return 1u << 4;
    case TK_TAG: return 1u << 5;
    default: return 0;
  }
}

static bool base_mask_rules_out_all_lifting(unsigned int mask)
{
  if((mask & ~BASE_CAP_MASK_LIFTING) != 0)
    return true;

  return (mask != 0) && ((mask & (mask - 1u)) != 0);
}

// Replays a capset through a TK_TYPEPARAMREF's cap series. Keep absorbed_alias,
// start_eph, keeps_eph, and outer_eph handling aligned with
// replay_typeparam_start_cap and guard_leaf_possible_caps in guard.c.
static capset_t replay_capset_to_capset(ast_t* ref, capset_t cs)
{
  if(cs == CAPSET_NONE)
    return CAPSET_NONE;

  cap_member_t members[CAP_MEMBERS_MAX];
  int m_count = capset_members(cs, members);
  capset_t out = CAPSET_NONE;
  bool absorbed_alias = viewpoint_typeparam_has_absorbed_star_alias(ref);

  if(cap_series_empty(ref))
  {
    token_id ref_eph = type_eph(ref);

    for(int i = 0; i < m_count; i++)
    {
      token_id c = members[i].cap;
      token_id e = members[i].eph;

      if(absorbed_alias)
        e = cap_apply_eph(c, e, CAP_EPH_ALIAS);

      if(ref_eph != TK_NONE)
        e = cap_apply_eph(c, e, cap_eph_op(ref_eph));

      cap_aliasing(&c, &e);
      out |= capset_of(c, e);
    }

    return out;
  }

  token_id start_eph = type_start_eph(ref);
  token_id outer_eph = type_eph(ref);
  bool has_conv = cap_series_has_conversion(ref);
  bool keeps_eph = has_conv && cap_series_conversion_keeps_eph(ref);

  for(int i = 0; i < m_count; i++)
  {
    token_id c = members[i].cap;
    token_id e = members[i].eph;

    if(absorbed_alias)
      e = cap_apply_eph(c, e, CAP_EPH_ALIAS);

    if(start_eph != TK_NONE)
      e = cap_apply_eph(c, e, cap_eph_op(start_eph));

    token_id r_caps[CAP_SPLIT_MAX];
    token_id r_ephs[CAP_SPLIT_MAX];
    int r_count = 0;

    if(!cap_series_replay_split(ref, (cap_member_t){c, e}, r_caps, r_ephs,
      &r_count) || (r_count == 0))
      return CAPSET_ANY_STAR;

    for(int j = 0; j < r_count; j++)
    {
      token_id rc = r_caps[j];
      token_id re = r_ephs[j];

      if(keeps_eph && ((rc == TK_ISO) || (rc == TK_TRN)))
      {
        re = e;

        if(outer_eph != TK_NONE)
          re = cap_apply_eph(rc, re, cap_eph_op(outer_eph));
      }

      cap_aliasing(&rc, &re);
      out |= capset_of(rc, re);
    }
  }

  return out;
}

static unsigned int capset_to_base_mask(capset_t cs)
{
  if(cs == CAPSET_NONE)
    return 0;

  cap_member_t members[CAP_MEMBERS_MAX];
  int count = capset_members(cs, members);
  unsigned int mask = 0;

  for(int i = 0; i < count; i++)
    mask |= base_cap_bit(members[i].cap);

  return mask;
}

static unsigned int replay_capset_to_base_mask(ast_t* ref, capset_t cs)
{
  return capset_to_base_mask(replay_capset_to_capset(ref, cs));
}

static void accum_capset_bounds(capset_t exact_i, capset_t possible_i,
  bool sat_i, capset_t* all_exact, capset_t* all_undecided,
  bool* any_sat_yes, bool* any_sat_indet)
{
  capset_t undec_i = possible_i & (capset_t)~exact_i;

  if(!sat_i)
  {
    *all_exact = (capset_t)(*all_exact | exact_i);
    *all_undecided = (capset_t)(*all_undecided | undec_i);

    if(exact_i != CAPSET_NONE)
      *any_sat_yes = true;
    else if(undec_i != CAPSET_NONE)
      *any_sat_indet = true;
  } else {
    *all_undecided = (capset_t)(*all_undecided | possible_i);
    *any_sat_indet = true;
  }
}

static bool connected_sibs_unsat_in_map(const connected_sibs_t* cs,
  token_id this_cap, ast_t* pos, tp_clone_restrict_t* cap_restrict,
  bool reverse_only, size_t* probe_budget, tp_clone_map_t* map, bool* indet,
  pass_opt_t* opt)
{
  const bool* mask = reverse_only ? cs->reaches_base : cs->in_comp;

  for(size_t i = 0; i < cs->count; i++)
  {
    if(!mask[i] || (i == cs->base_idx))
      continue;

    if(probe_budget != NULL)
    {
      if(*probe_budget == 0)
      {
        *indet = true;
        return false;
      }

      (*probe_budget)--;
    }

    ast_t* sib_temp = clone_tp_graph(cs->active_sibs[i], false, this_cap, false,
      cap_restrict, pos, opt, map);

    if(sib_temp == NULL)
      continue;

    guard_rel_t rel = typeparam_def_is_unsatisfiable(sib_temp, NULL, true,
      opt);

    if(rel == GUARD_REL_YES)
      return true;

    if(rel == GUARD_REL_INDETERMINATE)
      *indet = true;
  }

  return false;
}

// Maximum reverse-sibling unsatisfiability checks per recovery target.
// Exhausting the budget leaves unchecked capabilities undecided, which can
// return GUARD_REL_INDETERMINATE rather than lifting unsoundly.
#define REVERSE_SIB_PROBE_LIMIT 64

static void refine_capset_with_connected_sibs(ast_t* ref,
  const connected_sibs_t* cs, ast_t* cap_def, token_id this_cap,
  ast_t* pos, capset_t exact_in, capset_t possible_in, bool exact_known,
  capset_t prior_exact, size_t* probe_budget, capset_t* out_exact,
  capset_t* out_possible, pass_opt_t* opt)
{
  ast_t* active_def = cs->active_sibs[cs->base_idx];

  if(active_def == NULL)
  {
    *out_exact = exact_in;
    *out_possible = possible_in;
    return;
  }

  if((cap_def == NULL) || ((probe_budget != NULL) && (*probe_budget == 0)))
  {
    *out_exact = CAPSET_NONE;
    *out_possible = possible_in;
    return;
  }

  cap_member_t members[CAP_MEMBERS_MAX];
  int m_count = capset_members(possible_in, members);

  if(exact_known && (m_count > 1))
  {
    int next_front = 0;

    for(int i = 0; i < m_count; i++)
    {
      capset_t bit = capset_of(members[i].cap, members[i].eph);

      if(((exact_in & bit) != 0) &&
        ((replay_capset_to_base_mask(ref, bit) & ~BASE_CAP_MASK_LIFTING) != 0))
      {
        cap_member_t tmp = members[next_front];
        members[next_front] = members[i];
        members[i] = tmp;
        next_front++;
      }
    }
  }

  capset_t refined_exact = CAPSET_NONE;
  capset_t refined_possible = CAPSET_NONE;

  for(int i = 0; i < m_count; i++)
  {
    capset_t bit = capset_of(members[i].cap, members[i].eph);

    if((probe_budget != NULL) && (*probe_budget == 0))
    {
      refined_possible |= bit;
      continue;
    }

    bool sib_indet = false;
    tp_clone_map_t map;
    tp_clone_map_init(&map);
    subtype_temp_typeparam_enter();
    tp_clone_restrict_t cap_restrict = {
      active_def, cs->base, cap_def, members[i].cap, members[i].eph
    };
    clone_tp_graph(active_def, false, this_cap, false, &cap_restrict, pos, opt,
      &map);
    bool sib_unsat = connected_sibs_unsat_in_map(cs, this_cap, pos,
      &cap_restrict, true, probe_budget, &map, &sib_indet, opt);
    subtype_temp_typeparam_leave();
    tp_clone_map_free(&map);

    if(sib_unsat)
      continue;

    refined_possible |= bit;

    if(!sib_indet && ((exact_in & bit) != 0))
    {
      refined_exact |= bit;

      if(exact_known && base_mask_rules_out_all_lifting(
        replay_capset_to_base_mask(ref,
          (capset_t)(prior_exact | refined_exact))))
        break;
    }
  }

  *out_exact = refined_exact;
  *out_possible = refined_possible;
}

// The capabilities that a type parameter can have.
typedef struct tp_caps_t
{
  capset_t certain;
  capset_t undecided;

  // Whether any type arguments satisfy the constraints.
  guard_rel_t satisfiable;
} tp_caps_t;

static tp_caps_t tp_caps_none()
{
  tp_caps_t caps = {CAPSET_NONE, CAPSET_NONE, GUARD_REL_NO};
  return caps;
}

// What `a` or `b` allows.
static tp_caps_t tp_caps_or(tp_caps_t a, tp_caps_t b)
{
  a.certain = (capset_t)(a.certain | b.certain);
  a.undecided = (capset_t)(a.undecided | b.undecided);
  a.satisfiable = guard_rel_or(a.satisfiable, b.satisfiable);
  return a;
}

// Whether `caps` has type arguments, and all of them give `ref` the same
// capability, one that a constructor call can be recovered to.
static guard_rel_t tp_caps_single(ast_t* ref, tp_caps_t caps,
  token_id* out_cap, token_id* out_eph)
{
  capset_t certain = replay_capset_to_capset(ref, caps.certain);
  capset_t undecided = replay_capset_to_capset(ref, caps.undecided);
  unsigned int certain_mask = capset_to_base_mask(certain);
  unsigned int undecided_mask = capset_to_base_mask(undecided);
  static const token_id candidates[3] = {TK_ISO, TK_TRN, TK_VAL};
  guard_rel_t result = GUARD_REL_NO;

  for(int i = 0; i < 3; i++)
  {
    token_id c = candidates[i];
    unsigned int b = base_cap_bit(c);

    if(((certain_mask | undecided_mask) & b) == 0)
      continue;

    guard_rel_t only = GUARD_REL_YES;

    if((certain_mask & ~b) != 0)
      only = GUARD_REL_NO;
    else if((undecided_mask & ~b) != 0)
      only = GUARD_REL_INDETERMINATE;

    only = guard_rel_and(only, caps.satisfiable);

    if(only == GUARD_REL_YES)
    {
      capset_t all = (capset_t)(certain | undecided);
      *out_cap = c;
      *out_eph = (((c == TK_ISO) && ((all & CAPSET_ISO_EPH) != 0)) ||
        ((c == TK_TRN) && ((all & CAPSET_TRN_EPH) != 0))) ?
        TK_EPHEMERAL : TK_NONE;
      return GUARD_REL_YES;
    }

    result = guard_rel_or(result, only);
  }

  return result;
}

// The capabilities that `def` can have. This looks at each type parameter of
// the component on its own. If the capabilities so far rule out a recovery, the
// result can leave out others.
static tp_caps_t tp_caps_of(ast_t* ref, ast_t* def, bool declared_only,
  bool narrowed, ast_t* pos, const connected_sibs_t* cs, bool constructable,
  const guard_rel_t* comp_unsat, pass_opt_t* opt)
{
  if(def == NULL)
    return tp_caps_none();

  strtable_t* strtab = (opt != NULL) ? opt->strtab : NULL;
  bool has_this = false;
  astlist_t* visited = NULL;
  tp_graph_scan_this_def(def, declared_only, pos, strtab, &has_this,
    &visited);

  if(!declared_only && (cs != NULL))
  {
    for(size_t i = 0; i < cs->count; i++)
    {
      if(cs->in_comp[i] && (i != cs->base_idx))
        tp_graph_scan_this_def(cs->active_sibs[i], false, pos, strtab,
          &has_this, &visited);
    }
  }

  astlist_free(visited);

  bool comp_sat_indet = false;

  if(!declared_only && !has_this)
  {
    if(comp_unsat != NULL)
    {
      if(*comp_unsat == GUARD_REL_YES)
        return tp_caps_none();

      if(*comp_unsat == GUARD_REL_INDETERMINATE)
        comp_sat_indet = true;
    } else {
      ast_t* active_def = resolve_active_tp_def(def, pos, strtab);
      ast_t* con = (active_def != NULL) ? ast_childidx(active_def, 1) : NULL;

      if((con != NULL) && (ast_id(con) != TK_NONE))
      {
        guard_rel_t con_rel = guard_constraint_unsatisfiable_rel(con, opt);

        if(con_rel == GUARD_REL_YES)
          return tp_caps_none();

        if(con_rel == GUARD_REL_INDETERMINATE)
          comp_sat_indet = true;
      }

      bool saved_u = opt->check.undecided_caps;
      opt->check.undecided_caps = false;
      unsat_walk_t state = {NULL, NULL, NULL, pos, false, false, opt};
      state.checked_defs = astlist_push(state.checked_defs,
        (active_def != NULL) ? active_def : def);
      bool sib_unsat = (cs != NULL) && connected_sibs_check_unsat(cs, &state);
      guard_rel_t guard_rel = GUARD_REL_NO;

      if(!sib_unsat && (pos != NULL))
      {
        ast_t* probe = ast_dup(ref);
        ast_setdata(probe, (active_def != NULL) ? active_def : def);
        guard_rel = guard_never_runs_rel(pos, probe, NULL, opt);
        ast_free_unattached(probe);
      }

      bool sib_indet = state.indeterminate ||
        (guard_rel == GUARD_REL_INDETERMINATE) || opt->check.undecided_caps;
      opt->check.undecided_caps = saved_u;
      alias_memo_free(state.seen);
      astlist_free(state.checked_defs);

      if(sib_unsat || (guard_rel == GUARD_REL_YES))
        return tp_caps_none();

      if(sib_indet)
        comp_sat_indet = true;
    }
  } else if(!declared_only && (pos != NULL)) {
    ast_t* probe = ast_dup(ref);
    ast_setdata(probe, def);
    guard_rel_t guard_rel = guard_never_runs_rel(pos, probe, NULL, opt);
    ast_free_unattached(probe);

    if(guard_rel == GUARD_REL_YES)
      return tp_caps_none();

    if(guard_rel == GUARD_REL_INDETERMINATE)
      comp_sat_indet = true;
  }

  // Non-constructable type parameters can instantiate to multi-capability
  // unions, so testing one concrete capability at a time is unsound for them.
  bool can_refine_sibs = !declared_only && (cs != NULL) &&
    cs->has_reverse_sib && constructable;
  ast_t* bare_cap_def = (can_refine_sibs &&
    (cs->active_sibs[cs->base_idx] != NULL)) ?
    lookup_bare_cap_def(cs->active_sibs[cs->base_idx], pos, opt) : NULL;
  size_t probe_budget = REVERSE_SIB_PROBE_LIMIT;
  capset_t all_exact = CAPSET_NONE;
  capset_t all_undecided = CAPSET_NONE;
  bool any_sat_yes = false;
  bool any_sat_indet = false;

  if(!has_this)
  {
    capset_t exact_i = CAPSET_NONE;
    capset_t possible_i = CAPSET_NONE;
    bool sat_i = false;

    if(!declared_only && narrowed)
    {
      tp_clone_map_t map;
      tp_clone_map_init(&map);
      subtype_temp_typeparam_enter();
      ast_t* temp = clone_tp_graph(def, false, TK_NONE, false, NULL, pos, opt,
        &map);

      if(temp != NULL)
        guard_constraint_capset_bounds(temp, &exact_i, &possible_i, &sat_i,
          opt);

      subtype_temp_typeparam_leave();
      tp_clone_map_free(&map);
    } else {
      guard_constraint_capset_bounds(def, &exact_i, &possible_i, &sat_i, opt);
    }

    if(can_refine_sibs && (possible_i != CAPSET_NONE) &&
      ((replay_capset_to_base_mask(ref, possible_i) &
        BASE_CAP_MASK_LIFTING) != 0))
      refine_capset_with_connected_sibs(ref, cs, bare_cap_def, TK_NONE, pos,
        exact_i, possible_i, !sat_i, all_exact, &probe_budget, &exact_i,
        &possible_i, opt);

    if(possible_i != CAPSET_NONE)
      accum_capset_bounds(exact_i, possible_i, sat_i, &all_exact,
        &all_undecided, &any_sat_yes, &any_sat_indet);
  } else {
    static const token_id this_all[3] = {TK_REF, TK_VAL, TK_BOX};
    bool ruled_out = false;

    for(int ti = 0; (ti < 3) && !ruled_out; ti++)
    {
      token_id tc = this_all[ti];
      capset_t exact_i = CAPSET_NONE;
      capset_t possible_i = CAPSET_NONE;
      bool sat_i = false;
      bool iter_unsat = false;
      bool iter_indet = false;

      tp_clone_map_t map;
      tp_clone_map_init(&map);
      subtype_temp_typeparam_enter();
      ast_t* temp = clone_tp_graph(def, declared_only, tc, false, NULL, pos,
        opt, &map);

      if((temp != NULL) && !declared_only)
      {
        ast_t* tcon = ast_childidx(temp, 1);

        if((tcon != NULL) && (ast_id(tcon) != TK_NONE))
        {
          guard_rel_t trel = guard_constraint_unsatisfiable_rel(tcon, opt);

          if(trel == GUARD_REL_YES)
            iter_unsat = true;
          else if(trel == GUARD_REL_INDETERMINATE)
            iter_indet = true;
        }

        if(!iter_unsat && (cs != NULL))
          iter_unsat = connected_sibs_unsat_in_map(cs, tc, pos, NULL, false,
            NULL, &map, &iter_indet, opt);
      }

      if((temp != NULL) && !iter_unsat)
        guard_constraint_capset_bounds(temp, &exact_i, &possible_i, &sat_i,
          opt);

      subtype_temp_typeparam_leave();
      tp_clone_map_free(&map);

      if(!iter_unsat && can_refine_sibs && (possible_i != CAPSET_NONE))
      {
        refine_capset_with_connected_sibs(ref, cs, bare_cap_def, tc, pos,
          exact_i, possible_i, !(sat_i || iter_indet), all_exact,
          &probe_budget, &exact_i, &possible_i, opt);

        if(possible_i == CAPSET_NONE)
          iter_unsat = true;
      }

      if(iter_unsat)
        continue;

      accum_capset_bounds(exact_i, possible_i, sat_i || iter_indet,
        &all_exact, &all_undecided, &any_sat_yes, &any_sat_indet);

      if(base_mask_rules_out_all_lifting(
        replay_capset_to_base_mask(ref, all_exact)))
        ruled_out = true;
    }
  }

  tp_caps_t caps = {all_exact, all_undecided, GUARD_REL_NO};

  if(any_sat_yes || any_sat_indet)
    caps.satisfiable = (comp_sat_indet || !any_sat_yes) ?
      GUARD_REL_INDETERMINATE : GUARD_REL_YES;

  return caps;
}

static void rebind_typeparam_refs(ast_t* type, ast_t** from, ast_t** to,
  size_t count)
{
  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    ast_t* root = typeparam_root((ast_t*)ast_data(type));

    for(size_t i = 0; i < count; i++)
    {
      if(typeparam_root(from[i]) == root)
      {
        viewpoint_rebind_typeparamref(type, to[i]);
        return;
      }
    }

    return;
  }

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
    rebind_typeparam_refs(child, from, to, count);
}

// The types that the type parameters of a component have to be. See
// guard_forced_typeargs.
typedef struct forced_typeargs_t
{
  ast_t** defs;
  size_t count;
  ast_t* params;
  ast_t* args;
  size_t* same_as;

  // If it isn't decided whether the types fit the constraints, `params` and
  // `args` only have the type parameters that have to be the same as another
  // one. The other ones are in here. Can be NULL.
  ast_t* undecided_params;
  ast_t* undecided_args;
} forced_typeargs_t;

// The index in `defs` of the type parameter `def`, or `count`.
static size_t typeparam_index(ast_t** defs, size_t count, ast_t* def)
{
  ast_t* root = typeparam_root(def);
  size_t i = 0;

  while((i < count) && (typeparam_root(defs[i]) != root))
    i++;

  return i;
}

// Add the members of the constraint `type` to the intersection `out`. This
// opens each alias of an intersection or of a union.
static void open_constraint(ast_t* type, ast_t* out)
{
  if((ast_id(type) == TK_ISECTTYPE) &&
    !ast_checkflag(type, AST_FLAG_MODIFIED_SUBJECT))
  {
    for(ast_t* m = ast_child(type); m != NULL; m = ast_sibling(m))
      open_constraint(m, out);

    return;
  }

  ast_t* unfolded = (ast_id(type) == TK_TYPEALIASREF) ?
    typealias_unfold(type) : NULL;

  if((unfolded != NULL) && ((ast_id(unfolded) == TK_ISECTTYPE) ||
    (ast_id(unfolded) == TK_UNIONTYPE)))
    open_constraint(unfolded, out);
  else if(ast_id(type) != TK_NONE)
    ast_append(out, ast_dup(type));

  ast_free_unattached(unfolded);
}

// The union `members` without the members that no type can fit together with
// the types in `rest`, or NULL if there are none to leave out. The result has
// no members if none of them fits. The caller frees it.
static ast_t* without_dead_members(ast_t* members, ast_t* rest,
  pass_opt_t* opt)
{
  ast_t* left = ast_from(members, TK_UNIONTYPE);
  bool dead = false;

  for(ast_t* m = ast_child(members); m != NULL; m = ast_sibling(m))
  {
    ast_t* both = ast_dup(rest);
    ast_append(both, ast_dup(m));

    if(guard_constraint_unsatisfiable_rel(both, opt) == GUARD_REL_YES)
      dead = true;
    else
      ast_append(left, ast_dup(m));

    ast_free_unattached(both);
  }

  if(dead)
    return left;

  ast_free_unattached(left);
  return NULL;
}

// Whether a part of `type` can't fit the constraint `constraint`, so that
// `type` isn't a type argument, whatever else is true. If tp_case_without_dead
// left out such a part, the next round would find the same type again, until
// the limit.
static bool has_dead_part(ast_t* type, ast_t* constraint, pass_opt_t* opt)
{
  ast_t* parts = ast_from(type, TK_ISECTTYPE);
  open_constraint(type, parts);
  size_t count = ast_childcount(parts);
  open_constraint(constraint, parts);
  bool dead = false;

  for(size_t i = 0; !dead && (i < count); i++)
  {
    ast_t* rest = ast_dup(parts);
    ast_remove(ast_childidx(rest, i));
    ast_t* part = ast_dup(ast_childidx(parts, i));

    if(ast_id(part) != TK_UNIONTYPE)
    {
      ast_t* members = ast_from(part, TK_UNIONTYPE);
      ast_append(members, part);
      part = members;
    }

    ast_t* left = without_dead_members(part, rest, opt);
    dead = left != NULL;
    ast_free_unattached(left);
    ast_free_unattached(part);
    ast_free_unattached(rest);
  }

  ast_free_unattached(parts);
  return dead;
}

// Whether each type can be the type argument for its type parameter. If the
// type is another type parameter, this doesn't check it: forced_copies gives
// that type parameter both constraints. GUARD_REL_NO means that there are no
// type arguments. A type that depends on a type parameter without a forced type
// or on `this` can fit for some of them, so that is GUARD_REL_INDETERMINATE,
// unless a part of it can't fit at all.
static guard_rel_t forced_typeargs_fit(const forced_typeargs_t* f,
  pass_opt_t* opt)
{
  guard_rel_t result = GUARD_REL_YES;

  for(size_t i = 0; (i < f->count) && (result != GUARD_REL_NO); i++)
  {
    ast_t* def = f->defs[i];
    ast_t* type = guard_forced_typearg(def, f->params, f->args);

    if((type == NULL) || (f->same_as[i] != f->count))
      continue;

    opt->check.undecided_caps = false;
    typearg_fault_t fault = typearg_fault(def, type, f->params, f->args, NULL,
      opt);
    bool undecided = opt->check.undecided_caps ||
      (fault == TYPEARG_UNDECIDED) || (fault == TYPEARG_CONCRETE_UNDECIDED);

    if(!undecided && (fault == TYPEARG_OK))
      continue;

    ast_t* constraint = reify(ast_childidx(def, 1), f->params, f->args, opt,
      true);
    bool closed = guard_is_closed(type) && guard_is_closed(constraint);
    result = ((!undecided && closed) || has_dead_part(type, constraint, opt)) ?
      GUARD_REL_NO : GUARD_REL_INDETERMINATE;
    ast_free_unattached(constraint);
  }

  return result;
}

// Add each member of the constraint `type` to the intersection `out`, unless
// it's there already. A type parameter can't be in its own constraint, so this
// leaves out `def` itself and a union that has it, also with a capability or a
// `!`. That can lose a limit on `def`, as in `K val`. Takes ownership of
// `type`.
static void add_constraint_members(ast_t* out, ast_t* def, ast_t* type)
{
  if((ast_id(type) == TK_TYPEALIASREF) &&
    ast_references_typeparam(type, unwrap_narrowed_typeparam(def)))
  {
    ast_t* unfolded = typealias_unfold(type);

    if((unfolded != NULL) && (ast_id(unfolded) != TK_TYPEALIASREF))
    {
      ast_free_unattached(type);
      type = unfolded;
    } else {
      ast_free_unattached(unfolded);
    }
  }

  bool known = (ast_id(type) == TK_NONE) || is_own_constraint(type, def);

  if((ast_id(type) == TK_ISECTTYPE) &&
    !ast_checkflag(type, AST_FLAG_MODIFIED_SUBJECT))
  {
    for(ast_t* m = ast_child(type); m != NULL; m = ast_sibling(m))
      add_constraint_members(out, def, ast_dup(m));

    known = true;
  }

  if(ast_id(type) == TK_UNIONTYPE)
  {
    for(ast_t* m = ast_child(type); !known && (m != NULL); m = ast_sibling(m))
      known = is_own_constraint(m, def);
  }

  for(ast_t* m = ast_child(out); !known && (m != NULL); m = ast_sibling(m))
    known = type_same_tree(m, type);

  if(known)
    ast_free_unattached(type);
  else
    ast_append(out, type);
}

// The constraint for the copy of f->defs[i]. If f->defs[i] has a forced type,
// it is that type. If not, it is the constraints of f->defs[i] and of each type
// parameter that is the same, with the forced types in place of the type
// parameters. If it isn't decided whether the type that f->defs[i] has to be
// fits, the constraint has that type too.
static ast_t* forced_constraint(const forced_typeargs_t* f, size_t i,
  pass_opt_t* opt)
{
  ast_t* def = f->defs[i];
  ast_t* type = guard_forced_typearg(def, f->params, f->args);

  if(type != NULL)
    return ast_dup(type);

  ast_t* isect = ast_from(def, TK_ISECTTYPE);

  if(f->undecided_params != NULL)
  {
    type = guard_forced_typearg(def, f->undecided_params, f->undecided_args);

    if(type != NULL)
      add_constraint_members(isect, def, ast_dup(type));
  }

  for(size_t j = 0; j < f->count; j++)
  {
    if((j == i) || (f->same_as[j] == i))
      add_constraint_members(isect, def,
        reify(ast_childidx(f->defs[j], 1), f->params, f->args, opt, true));
  }

  ast_t* first = ast_child(isect);

  if((first != NULL) && (ast_sibling(first) != NULL))
    return isect;

  ast_t* only = (first != NULL) ? ast_dup(first) : ast_from(def, TK_NONE);
  ast_free_unattached(isect);
  return only;
}

// The state of leave_out_cycles for each copy.
typedef enum
{
  COPY_NEW,
  COPY_OPEN,
  COPY_DONE
} copy_state_t;

static void leave_out_cycles(ast_t** copies, copy_state_t* states,
  size_t count, size_t i, ast_t* types, pass_opt_t* opt);

// Whether `type` names a copy that leave_out_cycles is still working on. This
// doesn't look into type arguments. It calls leave_out_cycles for the copies in
// `type` that haven't been looked at.
static bool leads_to_open_copy(ast_t* type, ast_t** copies,
  copy_state_t* states, size_t count, ast_t* types, alias_memo_t** seen,
  pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_TYPEPARAMREF:
      for(size_t i = 0; i < count; i++)
      {
        if((ast_t*)ast_data(type) == copies[i])
        {
          if(states[i] == COPY_NEW)
            leave_out_cycles(copies, states, count, i, types, opt);

          return states[i] == COPY_OPEN;
        }
      }

      return false;

    case TK_ARROW:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    case TK_UNIONTYPE:
      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      {
        if(leads_to_open_copy(c, copies, states, count, types, seen, opt))
          return true;
      }

      return false;

    case TK_TYPEALIASREF:
    {
      // An alias can name another one twice, so the number of types can double
      // with each alias. One that this has seen gave false.
      const void* ignored;

      if(!type_has_typeparamref(type) || alias_memo_get(*seen, type, &ignored))
        return false;

      alias_memo_add(seen, type, NULL);
      ast_t* unfolded = typealias_unfold(type);
      bool leads = (unfolded != NULL) &&
        (ast_id(unfolded) != TK_TYPEALIASREF) &&
        leads_to_open_copy(unfolded, copies, states, count, types, seen,
          opt);
      ast_free_unattached(unfolded);
      return leads;
    }

    default:
      return false;
  }
}

// Leave out each part of the constraint of copies[i] that leads back to
// copies[i], and do the same for the copies that it leads to. Type parameters
// that have to be the same can have constraints like that, as in D: A and
// E: (D | None) if A and E are the same. Adds each part that this leaves out to
// `types`, after the type parameter (see tp_cases_t). `types` can be NULL.
static void leave_out_cycles(ast_t** copies, copy_state_t* states,
  size_t count, size_t i, ast_t* types, pass_opt_t* opt)
{
  states[i] = COPY_OPEN;
  ast_t* constraint = ast_childidx(copies[i], 1);
  bool constructable = !ast_checkflag(constraint, AST_FLAG_NOT_CONSTRUCTABLE);
  ast_t* left = ast_from(constraint, TK_ISECTTYPE);
  ast_t* members = ast_from(constraint, TK_ISECTTYPE);
  open_constraint(constraint, members);

  for(ast_t* m = ast_child(members); m != NULL; m = ast_sibling(m))
  {
    alias_memo_t* seen = NULL;

    if(is_own_constraint(m, copies[i]) ||
      !leads_to_open_copy(m, copies, states, count, types, &seen, opt))
    {
      ast_append(left, ast_dup(m));
    } else if(types != NULL) {
      ast_append(types, typeparam_plain_ref(copies[i], opt));
      ast_append(types, ast_dup(m));
    }

    alias_memo_free(seen);
  }

  ast_free_unattached(members);

  // A type parameter without a constraint has itself as its constraint.
  if(ast_child(left) == NULL)
    ast_append(left, typeparam_plain_ref(copies[i], opt));

  if(ast_sibling(ast_child(left)) == NULL)
  {
    ast_t* only = ast_pop(left);
    ast_free_unattached(left);
    left = only;
  }

  if(!constructable)
    ast_setflag(left, AST_FLAG_NOT_CONSTRUCTABLE);

  ast_replace(&constraint, left);
  states[i] = COPY_DONE;
}

// Fill `copies` with a copy of each type parameter. The constraints are from
// forced_constraint.
static void forced_copies(const forced_typeargs_t* f, ast_t** copies,
  pass_opt_t* opt)
{
  for(size_t i = 0; i < f->count; i++)
  {
    ast_t* def = f->defs[i];
    ast_t* constraint = forced_constraint(f, i, opt);

    // A type parameter without a constraint has itself as its constraint.
    if(ast_id(constraint) == TK_NONE)
      ast_replace(&constraint, typeparam_plain_ref(def, opt));

    ast_clearflag(constraint, AST_FLAG_SYNTHESIZED);

    // Only the declared constraint says whether the type argument has to be
    // concrete. This one can also have the condition of an iftype, or a type
    // that the type parameter has to be.
    bool constructable = is_constructable(typeparam_root(def));

    for(size_t j = 0; !constructable && (j < f->count); j++)
      constructable = (f->same_as[j] == i) &&
        is_constructable(typeparam_root(f->defs[j]));

    if(!constructable)
      ast_setflag(constraint, AST_FLAG_NOT_CONSTRUCTABLE);

    copies[i] = ast_from(def, TK_TYPEPARAM);

    ast_append(copies[i], ast_dup(ast_child(def)));
    ast_append(copies[i], constraint);
    ast_append(copies[i], ast_from(def, TK_NONE));
  }

  for(size_t i = 0; i < f->count; i++)
    rebind_typeparam_refs(ast_childidx(copies[i], 1), f->defs, copies,
      f->count);
}

// leave_out_cycles for each copy.
static void leave_out_all_cycles(ast_t** copies, size_t count, ast_t* types,
  pass_opt_t* opt)
{
  size_t size = count * sizeof(copy_state_t);
  copy_state_t* states = (copy_state_t*)ponyint_pool_alloc_size(size);

  for(size_t i = 0; i < count; i++)
    states[i] = COPY_NEW;

  for(size_t i = 0; i < count; i++)
  {
    if(states[i] == COPY_NEW)
      leave_out_cycles(copies, states, count, i, types, opt);
  }

  ponyint_pool_free_size(size, states);
}

// Fill `f` with the types that guard_forced_typeargs finds for the component
// `cs`. The answer is that of guard_forced_typeargs. `base` can be NULL, and
// gets the index in `f` of the base of `cs`. Free `f` with
// forced_typeargs_free, whatever the answer.
static guard_rel_t forced_typeargs_find(const connected_sibs_t* cs,
  forced_typeargs_t* f, size_t* base, pass_opt_t* opt)
{
  f->defs = (ast_t**)ponyint_pool_alloc_size(cs->count * sizeof(ast_t*));
  f->count = 0;
  f->params = ast_from(cs->base, TK_TYPEPARAMS);
  f->args = ast_from(cs->base, TK_TYPEARGS);
  f->same_as = (size_t*)ponyint_pool_alloc_size(cs->count * sizeof(size_t));
  f->undecided_params = NULL;
  f->undecided_args = NULL;

  for(size_t i = 0; i < cs->count; i++)
  {
    if((i == cs->base_idx) && (base != NULL))
      *base = f->count;

    if(cs->in_comp[i])
      f->defs[f->count++] = cs->active_sibs[i];
  }

  return guard_forced_typeargs(f->defs, f->count, f->params, f->args,
    f->same_as, opt);
}

static void forced_typeargs_free(const connected_sibs_t* cs,
  forced_typeargs_t* f)
{
  ast_free_unattached(f->params);
  ast_free_unattached(f->args);
  ast_free_unattached(f->undecided_params);
  ast_free_unattached(f->undecided_args);
  ponyint_pool_free_size(cs->count * sizeof(ast_t*), f->defs);
  ponyint_pool_free_size(cs->count * sizeof(size_t), f->same_as);
}

// The most members of unions that one question tries, over all the
// combinations.
#define TP_CASE_LIMIT 64

// The most times that the search leaves out members of a union in connected
// constraints.
#define TP_DROP_LIMIT 256

// How many more AST nodes than the constraints in the program each_tp_case lets
// constraints have. A type can name a type parameter twice, so the size
// can double with each choice.
#define TP_CASE_GROWTH_LIMIT 4096

// Goes through the cases that the constraints of connected type parameters
// leave (each_tp_case).
typedef struct tp_cases_t
{
  // Look at the case `cs`. If `stopped`, a limit stopped the walk, and `cs` can
  // allow more than the constraints do. Sets `done` if no other case can change
  // the answer.
  void (*look)(struct tp_cases_t* cases, const connected_sibs_t* cs,
    bool stopped);

  ast_t* pos;

  // The types that the question is about, as children of one node, with the type
  // parameters of this case. NULL if there are none. The node can have more
  // children after those, in pairs: a type, and another one that it fits. Such
  // a fact is from a constraint that the case doesn't have any more.
  ast_t* types;

  // How many more members this can try.
  size_t left;

  // The most nodes that all constraints can have.
  size_t max_nodes;

  bool done;

  // Whether this stopped at a limit.
  bool stopped;

  // Whether the constraints together say more in this case than each one on its
  // own: a type parameter has to be another type, or one member of a union is
  // left. If not, a subtype check has already given the answer.
  bool narrowed;

  // Whether this is about a value. A value can leave an iftype, and then it has
  // to fit outside of it. So for a value, this doesn't leave out a member of a
  // union if an iftype narrows a type parameter that is connected to it.
  bool is_value;

  // The type parameter whose constraint is next in the one sweep that leaves
  // out the members of unions that no type argument can fit. SIZE_MAX after the
  // sweep. `drops` is how many more members it can leave out.
  size_t drop_next;
  size_t drops;

  pass_opt_t* opt;
} tp_cases_t;

// Whether a type argument for type parameter `i` of the component `cs` can be
// taken to be one type, and not a union. That's so if it has to be concrete. If
// not, it's only so if nothing names the type parameter: no constraint, also
// not its own, and none of `types`, the types that the question is about. Then
// each member of the union can take the place of the union. With
// B: (A & (U8 | String)), a (B, B) can be a (U8, String), although it isn't if
// B is one of the two.
static bool typearg_is_one_type(const connected_sibs_t* cs, size_t i,
  ast_t* types)
{
  if(is_constructable(typeparam_root(cs->active_sibs[i])))
    return true;

  if((types != NULL) && ast_references_typeparam(types, cs->sibs[i]))
    return false;

  for(size_t j = 0; j < cs->count; j++)
  {
    if(cs->in_comp[j] && ast_references_typeparam(
      ast_childidx(cs->active_sibs[j], 1), cs->sibs[i]))
      return false;
  }

  return true;
}

// The first child of `ast` with the token `id`, or NULL.
static ast_t* ast_child_of_id(ast_t* ast, token_id id)
{
  ast_t* child = ast_child(ast);

  while((child != NULL) && (ast_id(child) != id))
    child = ast_sibling(child);

  return child;
}

// Find a union in a constraint of the component `cs` of which the type argument
// has to fit one member. Returns the members, and sets `*index` to the type
// parameter and `*rest` to the other members of its constraint. If the union
// has more than `limit` members, the result doesn't have to have them all.
// Returns NULL if there is none. The caller frees both.
static ast_t* find_constraint_choice(const connected_sibs_t* cs, ast_t* types,
  size_t limit, size_t* index, ast_t** rest)
{
  for(size_t i = 0; i < cs->count; i++)
  {
    if(!cs->in_comp[i])
      continue;

    ast_t* def = cs->active_sibs[i];
    ast_t* members = ast_from(def, TK_ISECTTYPE);
    open_constraint(ast_childidx(def, 1), members);

    if(type_has_typeparamref(members) && typearg_is_one_type(cs, i, types))
    {
      for(ast_t* m = ast_child(members); m != NULL; m = ast_sibling(m))
      {
        ast_t* choices = guard_class_choices(m, limit);

        // The choice only says something about a type parameter if there is
        // another type to compare it with.
        if((choices != NULL) && ((ast_childcount(members) > 1) ||
          (ast_child_of_id(choices, TK_ISECTTYPE) != NULL)))
        {
          ast_remove(m);
          *index = i;
          *rest = members;
          return choices;
        }

        ast_free_unattached(choices);
      }
    }

    ast_free_unattached(members);
  }

  return NULL;
}

// The constraint of the type parameter `def`, if it has a union with a member
// that no type argument can fit, because of the parts of the constraint that
// aren't unions. Comparing unions with each other could take long, and a union
// seldom rules out a member of another one. The result is an intersection, and
// its last member is the union without that member. Returns NULL for another
// constraint. The caller frees the result. The type argument can be a union
// itself, and then this is true for each member of it.
static ast_t* without_dead_choice(ast_t* def, pass_opt_t* opt)
{
  ast_t* members = ast_from(def, TK_ISECTTYPE);
  ast_t* always = ast_from(def, TK_ISECTTYPE);
  open_constraint(ast_childidx(def, 1), members);

  for(ast_t* m = ast_child(members); m != NULL; m = ast_sibling(m))
  {
    if(ast_id(m) != TK_UNIONTYPE)
      ast_append(always, ast_dup(m));
  }

  size_t count = (ast_child(always) != NULL) ? ast_childcount(members) : 0;
  ast_t* result = NULL;

  for(size_t i = 0; (result == NULL) && (i < count); i++)
  {
    ast_t* choices = ast_childidx(members, i);

    if((ast_id(choices) != TK_UNIONTYPE) ||
      (ast_childcount(choices) > TP_CASE_LIMIT))
      continue;

    ast_t* left = without_dead_members(choices, always, opt);

    if(left != NULL)
    {
      result = ast_dup(members);
      ast_remove(ast_childidx(result, i));
      ast_append(result, left);
    }
  }

  ast_free_unattached(always);
  ast_free_unattached(members);
  return result;
}

static void tp_case(tp_cases_t* cases, const connected_sibs_t* cs);

static void tp_case_look(tp_cases_t* cases, const connected_sibs_t* cs,
  bool stopped)
{
  cases->stopped = cases->stopped || stopped;
  cases->look(cases, cs, stopped);
}

// tp_case with `chosen` in place of the constraint of type parameter `i`. The
// caller frees `chosen`.
static void tp_case_with(tp_cases_t* cases, const connected_sibs_t* cs,
  size_t i, ast_t* chosen)
{
  bool narrowed = cases->narrowed;
  cases->narrowed = true;
  ast_t* constraint = ast_childidx(cs->active_sibs[i], 1);

  // Only the declared constraint says whether the type argument has to be
  // concrete. One with fewer members can look as if it does.
  if(!is_constructable(typeparam_root(cs->active_sibs[i])))
    ast_setflag(chosen, AST_FLAG_NOT_CONSTRUCTABLE);

  ast_swap(constraint, chosen);
  tp_case(cases, cs);
  ast_swap(chosen, constraint);
  cases->narrowed = narrowed;
}

// Look at the component `cs` without a member of a union that no type argument
// can fit. Returns false if there is none from `cases->drop_next` on. Each case
// of a choice would give almost the same answers, so this is only for the
// constraints before the first choice.
static bool tp_case_without_dead(tp_cases_t* cases, const connected_sibs_t* cs)
{
  for(size_t i = cases->drop_next; i < cs->count; i++)
  {
    ast_t* def = cs->active_sibs[i];
    ast_t* alive = cs->in_comp[i] ? without_dead_choice(def, cases->opt) : NULL;

    if(alive == NULL)
      continue;

    // This type parameter can have another union like that.
    cases->drop_next = i;
    cases->drops--;
    ast_t* choices = ast_childlast(alive);

    // If no member is left, there are no type arguments.
    if(ast_child(choices) != NULL)
    {
      if(ast_sibling(ast_child(choices)) == NULL)
      {
        ast_t* only = ast_pop(choices);
        ast_replace(&choices, only);
      }

      tp_case_with(cases, cs, i, alive);
    }

    ast_free_unattached(alive);
    return true;
  }

  cases->drop_next = SIZE_MAX;
  return false;
}

// Look at each choice between the members of a union in the component `cs` on
// its own, until the limit.
static void tp_case_choose(tp_cases_t* cases, const connected_sibs_t* cs)
{
  if((cases->drops > 0) && tp_case_without_dead(cases, cs))
    return;

  cases->drop_next = SIZE_MAX;

  size_t i = 0;
  ast_t* rest = NULL;
  ast_t* choices = find_constraint_choice(cs, cases->types, cases->left, &i,
    &rest);
  size_t count = (choices != NULL) ? ast_childcount(choices) : 0;

  if((choices == NULL) || (count > cases->left))
  {
    tp_case_look(cases, cs, choices != NULL);
  } else {
    cases->left -= count;

    for(ast_t* choice = ast_child(choices); choice != NULL;
      choice = ast_sibling(choice))
    {
      ast_t* chosen = ast_dup(rest);
      ast_append(chosen, ast_dup(choice));
      tp_case_with(cases, cs, i, chosen);
      ast_free_unattached(chosen);

      if(cases->done)
        break;
    }
  }

  ast_free_unattached(choices);
  ast_free_unattached(rest);
}

// The number of nodes in the constraints of the component `cs`, or `limit` if
// there are more.
static size_t constraint_nodes(const connected_sibs_t* cs, size_t limit)
{
  size_t nodes = 0;

  for(size_t i = 0; (i < cs->count) && (nodes < limit); i++)
  {
    if(cs->in_comp[i])
      nodes += ast_nodecount_bounded(ast_childidx(cs->active_sibs[i], 1),
        limit - nodes);
  }

  return (nodes < limit) ? nodes : limit;
}

// tp_case_choose for copies of the component that have the forced types.
static void tp_case_forced(tp_cases_t* cases, const forced_typeargs_t* f,
  size_t base)
{
  // If the base is the same as another type parameter, use that one. Its copy
  // has the constraints of both.
  if(f->same_as[base] < f->count)
    base = f->same_as[base];

  size_t copies_size = f->count * sizeof(ast_t*);
  size_t bools_size = f->count * sizeof(bool);
  ast_t** copies = (ast_t**)ponyint_pool_alloc_size(copies_size);
  bool* in_comp = (bool*)ponyint_pool_alloc_size(bools_size);
  bool* reaches_base = (bool*)ponyint_pool_alloc_size(bools_size);
  subtype_temp_typeparam_enter();
  forced_copies(f, copies, cases->opt);
  ast_t* types = cases->types;

  if(types != NULL)
  {
    cases->types = ast_dup(types);
    rebind_typeparam_refs(cases->types, f->defs, copies, f->count);
  }

  leave_out_all_cycles(copies, f->count, cases->types, cases->opt);

  // Each one still has to have a type argument, also if nothing connects it to
  // the base any more.
  for(size_t i = 0; i < f->count; i++)
  {
    in_comp[i] = true;
    reaches_base[i] = i == base;
  }

  connected_sibs_t cs;
  memset(&cs, 0, sizeof(cs));
  cs.sibs = copies;
  cs.active_sibs = copies;
  cs.in_comp = in_comp;
  cs.reaches_base = reaches_base;
  cs.base = copies[base];
  cs.base_idx = base;
  cs.count = f->count;
  connected_sibs_find_reverse(&cs);

  if(constraint_nodes(&cs, cases->max_nodes) < cases->max_nodes)
    tp_case_choose(cases, &cs);
  else
    tp_case_look(cases, &cs, true);

  if(types != NULL)
  {
    ast_free_unattached(cases->types);
    cases->types = types;
  }

  subtype_temp_typeparam_leave();

  for(size_t i = 0; i < f->count; i++)
    ast_free_unattached(copies[i]);

  ponyint_pool_free_size(copies_size, copies);
  ponyint_pool_free_size(bools_size, in_comp);
  ponyint_pool_free_size(bools_size, reaches_base);
}

// Whether `type` names a type parameter outside of type arguments. A type alias
// counts if it names one anywhere.
static bool is_limited_by_typeparam(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_TYPEPARAMREF:
      return true;

    case TK_TYPEALIASREF:
      return type_has_typeparamref(type);

    case TK_ARROW:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    case TK_UNIONTYPE:
      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      {
        if(is_limited_by_typeparam(c))
          return true;
      }

      return false;

    default:
      return false;
  }
}

// Add to `types` what is known of each part of `type` because `type` fits the
// union `target`. With D: (A | C val), a U8 fits A if D has to be a U8, because
// it can't be a C.
static void add_facts_of_parts(ast_t* types, ast_t* type, ast_t* target,
  pass_opt_t* opt)
{
  bool is_union = ast_id(type) == TK_UNIONTYPE;

  for(ast_t* part = is_union ? ast_child(type) : type; part != NULL;
    part = is_union ? ast_sibling(part) : NULL)
  {
    ast_t* rest = ast_from(part, TK_ISECTTYPE);
    ast_append(rest, ast_dup(part));
    ast_t* left = without_dead_members(target, rest, opt);
    ast_free_unattached(rest);

    if((left != NULL) && (ast_child(left) != NULL))
    {
      ast_append(types, ast_dup(part));
      ast_append(types, (ast_sibling(ast_child(left)) == NULL) ?
        ast_dup(ast_child(left)) : ast_dup(left));
    }

    ast_free_unattached(left);
  }
}

// Replace `cases->types` by a copy with the types that the type parameters have
// to be. Adds what the constraints of those type parameters say as facts. The
// caller frees the copy.
static void reify_case_types(tp_cases_t* cases, const forced_typeargs_t* f)
{
  cases->types = ast_dup(cases->types);

  // If D: A has to be a U8, then a U8 fits A. The case can lose the constraint
  // that says so.
  for(size_t i = 0; i < f->count; i++)
  {
    ast_t* type = guard_forced_typearg(f->defs[i], f->params, f->args);

    if((type == NULL) || (f->same_as[i] < f->count))
      continue;

    ast_t* members = ast_from(type, TK_ISECTTYPE);
    open_constraint(ast_childidx(f->defs[i], 1), members);

    for(ast_t* m = ast_child(members); m != NULL; m = ast_sibling(m))
    {
      if(is_limited_by_typeparam(m) && !is_own_constraint(m, f->defs[i]))
      {
        ast_append(cases->types, ast_dup(type));
        ast_append(cases->types, ast_dup(m));

        if(ast_id(m) == TK_UNIONTYPE)
          add_facts_of_parts(cases->types, type, m, cases->opt);
      }
    }

    ast_free_unattached(members);
  }

  for(ast_t* type = ast_child(cases->types); type != NULL;
    type = ast_sibling(type))
  {
    ast_t* reified = reify(type, f->params, f->args, cases->opt, true);

    if(reified != type)
      ast_replace(&type, reified);
  }
}

// Look at the component `cs`, after this replaces type parameters by the types
// that guard_forced_typeargs finds for them. Then a constraint that fixes one
// type parameter also counts where another constraint names it.
static void tp_case(tp_cases_t* cases, const connected_sibs_t* cs)
{
  forced_typeargs_t f;
  size_t base = 0;
  guard_rel_t fit = forced_typeargs_find(cs, &f, &base, cases->opt);

  if(fit == GUARD_REL_INDETERMINATE)
  {
    tp_case_look(cases, cs, true);
    forced_typeargs_free(cs, &f);
    return;
  }

  if(fit == GUARD_REL_YES)
    fit = forced_typeargs_fit(&f, cases->opt);

  if(fit != GUARD_REL_NO)
  {
    ast_t* types = cases->types;
    bool narrowed = cases->narrowed;

    if(ast_child(f.params) != NULL)
    {
      cases->narrowed = true;

      if(types != NULL)
        reify_case_types(cases, &f);
    }

    // Whether the types fit can depend on a choice that is still open, or on
    // another type parameter, as with E: D. So the constraints have to stay.
    // That can only give more cases. Type parameters that have to be the same
    // still are.
    if(fit == GUARD_REL_INDETERMINATE)
    {
      f.undecided_params = ast_from(cs->base, TK_TYPEPARAMS);
      f.undecided_args = ast_from(cs->base, TK_TYPEARGS);
      ast_t* param = ast_child(f.params);
      ast_t* arg = ast_child(f.args);

      while(param != NULL)
      {
        ast_t* next_param = ast_sibling(param);
        ast_t* next_arg = ast_sibling(arg);
        size_t i = typeparam_index(f.defs, f.count, param);

        if(f.same_as[i] == f.count)
        {
          ast_append(f.undecided_params, ast_dup(param));
          ast_append(f.undecided_args, ast_dup(arg));
          ast_remove(param);
          ast_remove(arg);
        }

        param = next_param;
        arg = next_arg;
      }
    }

    tp_case_forced(cases, &f, base);
    cases->narrowed = narrowed;

    if(cases->types != types)
    {
      ast_free_unattached(cases->types);
      cases->types = types;
    }
  }

  forced_typeargs_free(cs, &f);
}

// Call `cases->look` for each case that the constraints of the component `cs`
// leave. Each case has one member of each union that find_constraint_choice
// finds, and the types that follow from that. If there is no case, no type
// arguments fit the constraints.
static void each_tp_case(tp_cases_t* cases, const connected_sibs_t* cs)
{
  size_t max_nodes = cases->max_nodes;
  size_t drop_next = cases->drop_next;
  size_t drops = cases->drops;
  cases->max_nodes = constraint_nodes(cs, SIZE_MAX / 2) + TP_CASE_GROWTH_LIMIT;
  cases->drop_next = 0;
  cases->drops = TP_DROP_LIMIT;

  for(size_t i = 0; cases->is_value && (i < cs->count); i++)
  {
    if(cs->in_comp[i] && (cs->active_sibs[i] != cs->sibs[i]))
      cases->drop_next = SIZE_MAX;
  }

  tp_case(cases, cs);
  cases->max_nodes = max_nodes;
  cases->drop_next = drop_next;
  cases->drops = drops;
}

// What tp_caps_together keeps while it goes through the cases.
typedef struct caps_cases_t
{
  tp_cases_t cases;
  ast_t* ref;

  // Whether to stop as soon as there are type arguments.
  bool any;

  // The capabilities from the cases so far.
  tp_caps_t caps;
} caps_cases_t;

// Add the capabilities for the case `cs`. If a limit stopped the walk, there
// can be more of them than the constraints allow. That's still an answer if
// they are all the same.
static void look_at_caps(tp_cases_t* cases, const connected_sibs_t* cs,
  bool stopped)
{
  caps_cases_t* c = (caps_cases_t*)cases;
  ast_t* def = cs->active_sibs[cs->base_idx];
  tp_caps_t caps = tp_caps_of(c->ref, def, false, true, cases->pos, cs,
    is_constructable(def), NULL, cases->opt);

  if(stopped || (caps.satisfiable != GUARD_REL_YES))
  {
    caps.undecided = (capset_t)(caps.undecided | caps.certain);
    caps.certain = CAPSET_NONE;
  }

  c->caps = tp_caps_or(c->caps, caps);
  cases->done = (c->caps.satisfiable == GUARD_REL_YES) && (c->any ||
    base_mask_rules_out_all_lifting(
      replay_capset_to_base_mask(c->ref, c->caps.certain)));
}

// The capabilities that the base of the component `cs` can have, if the
// constraints of all its type parameters count together. `satisfiable` is
// GUARD_REL_NO only if there are no type arguments. If `any`, only that counts,
// and capabilities can be missing. Sets `*stopped` to whether this stopped at a
// limit.
static tp_caps_t tp_caps_together(ast_t* ref, ast_t* pos,
  const connected_sibs_t* cs, bool any, bool* stopped, pass_opt_t* opt)
{
  caps_cases_t c;
  memset(&c, 0, sizeof(c));
  c.cases.look = look_at_caps;
  c.cases.left = TP_CASE_LIMIT;
  c.cases.pos = pos;
  c.cases.opt = opt;
  c.ref = ref;
  c.any = any;
  c.caps = tp_caps_none();
  each_tp_case(&c.cases, cs);
  *stopped = c.cases.stopped;
  return c.caps;
}

// Whether no type arguments fit the declared constraints of the base of `cs`
// and of the type parameters that those lead to. This doesn't count an iftype
// around the code. If a limit stops the search, they count as satisfiable.
static bool declared_constraints_unsatisfiable(ast_t* ref,
  const connected_sibs_t* cs, pass_opt_t* opt)
{
  size_t defs_size = cs->count * sizeof(ast_t*);
  size_t bools_size = cs->count * sizeof(bool);
  connected_sibs_t declared;
  memset(&declared, 0, sizeof(declared));
  declared.sibs = cs->sibs;
  declared.active_sibs = (ast_t**)ponyint_pool_alloc_size(defs_size);
  declared.in_comp = (bool*)ponyint_pool_alloc_size(bools_size);
  declared.base = cs->base;
  declared.base_idx = cs->base_idx;
  declared.count = cs->count;

  for(size_t i = 0; i < cs->count; i++)
  {
    declared.active_sibs[i] = viewpoint_declared_typeparam_def(cs->sibs[i]);
    declared.in_comp[i] = i == cs->base_idx;
  }

  bool stopped = false;
  bool unsatisfiable = connected_sibs_close(&declared, true) &&
    (tp_caps_together(ref, NULL, &declared, true, &stopped,
      opt).satisfiable == GUARD_REL_NO);
  ponyint_pool_free_size(defs_size, declared.active_sibs);
  ponyint_pool_free_size(bools_size, declared.in_comp);
  return unsatisfiable;
}

// Whether the constraints that `def` leads to allow a capability that a
// constructor call can be recovered to.
static bool can_lift_to_typeparam(ast_t* ref, ast_t* def, pass_opt_t* opt)
{
  capset_t certain = CAPSET_NONE;
  capset_t possible = CAPSET_NONE;
  bool undecided = false;
  guard_constraint_capset_bounds(def, &certain, &possible, &undecided, opt);
  return (replay_capset_to_base_mask(ref, possible) &
    BASE_CAP_MASK_LIFTING) != 0;
}

guard_rel_t typeparam_single_cap_target(ast_t* ref, ast_t* orig_def,
  ast_t* pos, const guard_rel_t* comp_unsat, token_id* out_cap,
  token_id* out_eph, pass_opt_t* opt)
{
  if((ref == NULL) || (ast_id(ref) != TK_TYPEPARAMREF) || (orig_def == NULL))
    return GUARD_REL_NO;

  if(opt == NULL)
    return GUARD_REL_INDETERMINATE;

  bool saved_undecided = opt->check.undecided_caps;
  ast_t* decl_def = viewpoint_declared_typeparam_def(orig_def);
  token_id cap = TK_NONE;
  token_id eph = TK_NONE;
  bool narrowed = (orig_def != decl_def) ||
    tp_def_has_narrowed_graph_at(orig_def, pos, opt);
  bool constructable = is_constructable(orig_def);
  connected_sibs_t cs;
  bool has_sibs = connected_sibs_collect(orig_def, pos, opt->strtab,
    constructable, false, &cs);

  guard_rel_t step1 = tp_caps_single(ref, tp_caps_of(ref, decl_def, true,
    false, pos, NULL, false, NULL, opt), &cap, &eph);

  if((step1 == GUARD_REL_YES) && has_sibs &&
    declared_constraints_unsatisfiable(ref, &cs, opt))
    step1 = GUARD_REL_NO;

  guard_rel_t result = step1;

  if(step1 != GUARD_REL_YES)
  {
    guard_rel_t step2 = step1;

    if(narrowed || (constructable && has_sibs && cs.has_reverse_sib))
      step2 = tp_caps_single(ref, tp_caps_of(ref, orig_def, false, narrowed,
        pos, has_sibs ? &cs : NULL, constructable, comp_unsat, opt), &cap,
        &eph);

    result = guard_rel_or(step1, step2);

    if(has_sibs && ((comp_unsat == NULL) || (*comp_unsat != GUARD_REL_YES)) &&
      can_lift_to_typeparam(ref, orig_def, opt))
    {
      bool stopped = false;
      bool found = result == GUARD_REL_YES;
      tp_caps_t together = tp_caps_together(ref, pos, &cs, found, &stopped,
        opt);

      if(together.satisfiable == GUARD_REL_NO)
      {
        result = step1;
      } else if(!found) {
        guard_rel_t single = tp_caps_single(ref, together, &cap, &eph);

        if((single == GUARD_REL_YES) || stopped)
          result = guard_rel_or(result, single);
      }
    }
  }

  if(has_sibs)
    connected_sibs_free(&cs);

  opt->check.undecided_caps = saved_undecided;

  if(result == GUARD_REL_YES)
  {
    if(out_cap != NULL)
      *out_cap = cap;

    if(out_eph != NULL)
      *out_eph = eph;
  }

  return result;
}

static void free_owned_asts(astlist_t* owned)
{
  for(astlist_t* p = owned; p != NULL; p = astlist_next(p))
    ast_free_unattached(astlist_data(p));

  astlist_free(owned);
}

static ast_t* finish_unfolded_recover(ast_t* alias, ast_t* unfolded,
  ast_t* result)
{
  if((result != NULL) && typealias_is_recursive((ast_t*)ast_data(alias)) &&
    type_same_tree(result, unfolded))
  {
    if(result != unfolded)
      ast_free_unattached(result);

    ast_free_unattached(unfolded);
    return ast_dup(alias);
  }

  if(result != unfolded)
    ast_free_unattached(unfolded);

  return result;
}

static ast_t* open_viewpoint_if_needed(ast_t* arrow, pass_opt_t* opt)
{
  ast_t* opened = viewpoint_unfold_spine_aliases(arrow, opt);

  if(opened != NULL)
    return opened;

  if(!viewpoint_can_open(arrow))
    return NULL;

  opened = viewpoint_open(arrow, opt);

  if((opened != NULL) && type_same_tree(opened, arrow))
  {
    ast_free_unattached(opened);
    return NULL;
  }

  return opened;
}

static ast_t* open_isect_viewpoints_walk(ast_t* type, alias_memo_t** seen,
  astlist_t** owned, bool* failed, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_ARROW:
      return open_viewpoint_if_needed(type, opt);

    case TK_ISECTTYPE:
    case TK_UNIONTYPE:
    {
      ast_t* rebuilt = NULL;

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        ast_t* member = open_isect_viewpoints_walk(child, seen, owned, failed,
          opt);

        if(*failed)
        {
          ast_free_unattached(rebuilt);
          return NULL;
        }

        if(member != NULL)
        {
          if(rebuilt == NULL)
          {
            rebuilt = ast_from(type, ast_id(type));

            for(ast_t* prev = ast_child(type); prev != child;
              prev = ast_sibling(prev))
              ast_append(rebuilt, ast_dup(prev));
          }

          ast_append(rebuilt, member);
        } else if(rebuilt != NULL) {
          ast_append(rebuilt, ast_dup(child));
        }
      }

      return rebuilt;
    }

    case TK_TYPEALIASREF:
    {
      const void* cached = NULL;

      if(alias_memo_get(*seen, type, &cached))
        return (cached != NULL) ? ast_dup((ast_t*)cached) : NULL;

      alias_memo_add(seen, type, NULL);
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
      {
        *failed = true;
        return NULL;
      }

      ast_t* opened = open_isect_viewpoints_walk(unfolded, seen, owned, failed,
        opt);
      ast_free_unattached(unfolded);

      if(*failed || (opened == NULL))
        return NULL;

      *owned = astlist_push(*owned, opened);
      alias_memo_add(seen, type, opened);
      return ast_dup(opened);
    }

    default:
      return NULL;
  }
}

static ast_t* open_isect_viewpoints(ast_t* isect, pass_opt_t* opt)
{
  alias_memo_t* seen = NULL;
  astlist_t* owned = NULL;
  bool failed = false;
  ast_t* opened = open_isect_viewpoints_walk(isect, &seen, &owned, &failed,
    opt);
  alias_memo_free(seen);
  free_owned_asts(owned);

  if(failed)
  {
    ast_free_unattached(opened);
    return NULL;
  }

  return opened;
}

static bool isect_has_viewpoint_walk(ast_t* type, alias_memo_t** seen)
{
  switch(ast_id(type))
  {
    case TK_ARROW:
      return true;

    case TK_ISECTTYPE:
    case TK_UNIONTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(isect_has_viewpoint_walk(child, seen))
          return true;
      }

      return false;

    case TK_TYPEALIASREF:
    {
      const void* ignored;

      if(alias_memo_get(*seen, type, &ignored))
        return false;

      alias_memo_add(seen, type, NULL);
      ast_t* unfolded = typealias_unfold_nested(type);

      if(unfolded == NULL)
        return false;

      bool found = isect_has_viewpoint_walk(unfolded, seen);
      ast_free_unattached(unfolded);
      return found;
    }

    default:
      return false;
  }
}

static bool isect_has_viewpoint(ast_t* type)
{
  alias_memo_t* seen = NULL;
  bool found = isect_has_viewpoint_walk(type, &seen);
  alias_memo_free(seen);
  return found;
}

enum
{
  RECOVER_APPLY_IN_TUPLE = 1 << 0,
  RECOVER_APPLY_CHECK_TUPLE = 1 << 1,
  RECOVER_APPLY_MAY_OPEN = 1 << 2
};

typedef struct recover_apply_ctx_t
{
  token_id out_cap;
  token_id out_eph;
  token_id written_rcap;
  // Indexed by (in_tuple ? 2 : 0) | (check_tuple_target ? 1 : 0).
  alias_memo_t* memos[4];
  astlist_t* memo_owned;
  ast_t* pos;
  pass_opt_t* opt;
  bool check_refused;
  refused_cap_t* refused;
} recover_apply_ctx_t;

static ast_t* strip_and_apply_recover_cap_inner(ast_t* type, unsigned flags,
  recover_apply_ctx_t* ctx)
{
  bool in_tuple = (flags & RECOVER_APPLY_IN_TUPLE) != 0;
  bool check_tuple_target = (flags & RECOVER_APPLY_CHECK_TUPLE) != 0;
  bool may_open = (flags & RECOVER_APPLY_MAY_OPEN) != 0;
  unsigned child_flags = flags | RECOVER_APPLY_MAY_OPEN;

  switch(ast_id(type))
  {
    case TK_ARROW:
    {
      if(may_open)
      {
        ast_t* opened = open_viewpoint_if_needed(type, ctx->opt);

        if(opened != NULL)
        {
          ast_t* result = strip_and_apply_recover_cap_inner(opened,
            child_flags, ctx);

          if(result != opened)
            ast_free_unattached(opened);

          return result;
        }
      }

      ast_t* target = viewpoint_right_end(type);

      if((target == NULL) || (target == type))
        return NULL;

      return strip_and_apply_recover_cap_inner(target, child_flags, ctx);
    }

    case TK_ISECTTYPE:
    {
      unsigned member_flags = child_flags;

      if(check_tuple_target && !type_can_be_tuple(type, ctx->opt))
        member_flags &= ~(unsigned)RECOVER_APPLY_CHECK_TUPLE;

      ast_t* r_type = ast_from(type, TK_ISECTTYPE);

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        ast_t* member = strip_and_apply_recover_cap_inner(child, member_flags,
          ctx);

        if(member == NULL)
        {
          ast_free_unattached(r_type);
          return NULL;
        }

        ast_append(r_type, member);
      }

      return r_type;
    }

    case TK_TUPLETYPE:
    {
      if(check_tuple_target)
        return NULL;

      unsigned elem_flags = RECOVER_APPLY_IN_TUPLE | RECOVER_APPLY_MAY_OPEN;
      ast_t* r_type = ast_from(type, TK_TUPLETYPE);

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        ast_t* elem = strip_and_apply_recover_cap_inner(child, elem_flags, ctx);

        if(elem == NULL)
        {
          ast_free_unattached(r_type);
          return NULL;
        }

        ast_append(r_type, elem);
      }

      return r_type;
    }

    case TK_UNIONTYPE:
    {
      ast_t* r_type = ast_from(type, TK_UNIONTYPE);

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        ast_t* member = strip_and_apply_recover_cap_inner(child, child_flags,
          ctx);

        if(member == NULL)
        {
          ast_free_unattached(r_type);
          return NULL;
        }

        ast_append(r_type, member);
      }

      return r_type;
    }

    case TK_TYPEALIASREF:
    {
      int key = (in_tuple ? 2 : 0) | (check_tuple_target ? 1 : 0);
      const void* cached = NULL;

      if(alias_memo_get(ctx->memos[key], type, &cached))
        return (cached != NULL) ? ast_dup((ast_t*)cached) : NULL;

      alias_memo_add(&ctx->memos[key], type, NULL);
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return NULL;

      ast_t* result = strip_and_apply_recover_cap_inner(unfolded, child_flags,
        ctx);
      result = finish_unfolded_recover(type, unfolded, result);

      if(result == NULL)
        return NULL;

      ctx->memo_owned = astlist_push(ctx->memo_owned, result);
      alias_memo_add(&ctx->memos[key], type, result);
      return ast_dup(result);
    }

    case TK_NOMINAL:
    {
      if(is_bare_nominal(type) && !cap_compatible_with_bare(ctx->out_cap))
        return NULL;

      ast_t* r_type = ast_dup(type);
      ast_t* use_pos = (ctx->pos != NULL) ? ctx->pos : type;
      type_convert(r_type, CAPENTRY_RECOVER_VIEW, ctx->out_cap,
        ctx->written_rcap, in_tuple ? TK_TUPLETYPE : TK_NONE, TK_NONE,
        use_pos);
      type_set_eph(r_type,
        (is_bare_nominal(r_type) || !cap_tracks_eph(ctx->out_cap)) ? TK_NONE :
        ctx->out_eph);
      return r_type;
    }

    case TK_TYPEPARAMREF:
    {
      if(check_tuple_target &&
        typeparam_rejects_tuple_lift(type, ctx->pos, ctx->opt))
        return NULL;

      ast_t* r_type = ast_dup(type);
      ast_t* use_pos = (ctx->pos != NULL) ? ctx->pos : type;
      type_convert(r_type, CAPENTRY_RECOVER_VIEW, ctx->out_cap,
        ctx->written_rcap, in_tuple ? TK_TUPLETYPE : TK_NONE, TK_NONE,
        use_pos);
      type_set_eph(r_type,
        cap_tracks_eph(ctx->out_cap) ? ctx->out_eph : TK_NONE);
      return finalize_converted_typeparamref(r_type, ctx->out_cap, use_pos,
        ctx->opt, ctx->check_refused, ctx->refused);
    }

    default:
      return NULL;
  }
}

static ast_t* strip_and_apply_recover_cap(ast_t* type, token_id out_cap,
  token_id out_eph, token_id written_rcap, unsigned apply_flags, ast_t* pos,
  pass_opt_t* opt, bool check_refused, refused_cap_t* refused)
{
  recover_apply_ctx_t ctx = {
    out_cap, out_eph, written_rcap,
    {NULL, NULL, NULL, NULL}, NULL,
    pos, opt, check_refused, refused
  };

  unfold_scope_begin();
  ast_t* result = strip_and_apply_recover_cap_inner(type, apply_flags, &ctx);
  unfold_scope_end();

  for(int i = 0; i < 4; i++)
    alias_memo_free(ctx.memos[i]);

  free_owned_asts(ctx.memo_owned);
  return result;
}

static ast_t* recover_viewpoint_group(ast_t* type, token_id cap, ast_t* pos,
  pass_opt_t* opt, recovery_t* tuple_elem_recover, unsigned flags,
  refused_cap_t* refused)
{
  bool check_tuple_target = (flags & RECOVER_CHECK_TUPLE) != 0;
  bool check_refused = (flags & RECOVER_CHECK_REFUSED) != 0;
  ast_t* opened = (ast_id(type) == TK_ARROW) ?
    open_viewpoint_if_needed(type, opt) :
    ((ast_id(type) == TK_ISECTTYPE) ? open_isect_viewpoints(type, opt) : NULL);

  if(opened != NULL)
  {
    ast_t* result = recover_type_inner(opened, cap, pos, opt,
      tuple_elem_recover, flags | RECOVER_CHECK_ISECT_VP, refused);

    if((cap == TK_NONE) && (result != NULL) && type_same_tree(result, opened))
    {
      if(result != opened)
        ast_free_unattached(result);

      ast_free_unattached(opened);
      return ast_dup(type);
    }

    if((cap != TK_NONE) && (result != NULL) && (ast_id(type) == TK_ARROW))
    {
      ast_t* target = viewpoint_right_end(type);

      if((target != NULL) && (ast_id(target) == TK_TYPEALIASREF) &&
        typealias_is_recursive((ast_t*)ast_data(target)))
      {
        ast_t* target_unfolded = typealias_unfold(target);

        if(target_unfolded != NULL)
        {
          bool same = type_same_tree(result, target_unfolded);
          ast_free_unattached(target_unfolded);

          if(same)
          {
            if(result != opened)
              ast_free_unattached(result);

            ast_free_unattached(opened);
            return ast_dup(target);
          }
        }
      }
    }

    if(result != opened)
      ast_free_unattached(opened);

    return result;
  }

  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;
  bool zero_inst = type_has_unsatisfiable_typeparam(type, pos, opt) ==
    GUARD_REL_YES;

  if(!zero_inst)
  {
    if(!viewpoint_possible_caps(type, caps, ephs, &count, opt))
      return NULL;

    if(count == 0)
      zero_inst = true;
  }

  unsigned apply_flags = (tuple_elem_recover != NULL) ?
    RECOVER_APPLY_IN_TUPLE : 0;

  if(zero_inst)
  {
    if(cap == TK_NONE)
      return ast_dup(type);

    token_id out_eph = ((cap == TK_ISO) || (cap == TK_TRN)) ?
      TK_EPHEMERAL : TK_NONE;
    return strip_and_apply_recover_cap(type, cap, out_eph, cap, apply_flags,
      pos, opt, check_refused, refused);
  }

  token_id lub_cap = TK_NONE;
  token_id lub_eph = TK_NONE;
  bool is_sendable = true;

  for(int i = 0; i < count; i++)
  {
    token_id c = caps[i];
    token_id e = ephs[i];
    cap_aliasing(&c, &e);

    if(!cap_sendable(c))
      is_sendable = false;

    if(i == 0)
    {
      lub_cap = c;
      lub_eph = e;
    } else {
      cap_lub(&lub_cap, &lub_eph, c, e);
    }
  }

  if((cap == TK_NONE) && is_sendable)
    return ast_dup(type);

  if((cap == TK_NONE) && !is_sendable && (lub_cap == TK_TAG))
  {
    if((tuple_elem_recover != NULL) &&
      !tuple_elem_add(tuple_elem_recover, RECOVERY_KEPT_MUTABLE))
      return NULL;

    return ast_dup(type);
  }

  token_id out_cap = TK_NONE;
  token_id out_eph = TK_NONE;
  recovery_t lift_kind = RECOVERY_NONE;

  if(!recover_cap_from_lub(lub_cap, lub_eph, cap, &out_cap, &out_eph,
    &lift_kind))
    return NULL;

  if((tuple_elem_recover != NULL) && (lift_kind != RECOVERY_NONE) &&
    !tuple_elem_add(tuple_elem_recover, lift_kind))
    return NULL;

  if(check_tuple_target && ((lub_cap == TK_REF) || (lub_cap == TK_TRN)) &&
    ((out_cap == TK_ISO) || (out_cap == TK_TRN)))
    apply_flags |= RECOVER_APPLY_CHECK_TUPLE;

  return strip_and_apply_recover_cap(type, out_cap, out_eph, cap, apply_flags,
    pos, opt, check_refused, refused);
}

static ast_t* recover_complex(ast_t* type, token_id cap, ast_t* pos,
  pass_opt_t* opt, recovery_t* tuple_elem_recover, unsigned flags,
  refused_cap_t* refused)
{
  pony_assert((ast_id(type) == TK_ISECTTYPE) ||
    (ast_id(type) == TK_TUPLETYPE));

  ast_t* r_type = ast_from(type, ast_id(type));
  ast_t* child = ast_child(type);

  while(child != NULL)
  {
    ast_t* r_right = recover_type_inner(child, cap, pos, opt,
      tuple_elem_recover, flags, refused);

    if(r_right == NULL)
    {
      ast_free_unattached(r_type);
      return NULL;
    }

    ast_append(r_type, r_right);
    child = ast_sibling(child);
  }

  return r_type;
}

// Recovers each member of the union `type`. A value has the type of one of
// them, so for a tuple, the union is one element. It allows only what every
// member allows next to it.
static ast_t* recover_members(ast_t* type, token_id cap, ast_t* pos,
  pass_opt_t* opt, recovery_t* tuple_elem_recover, unsigned flags,
  refused_cap_t* refused)
{
  ast_t* r_type = ast_from(type, TK_UNIONTYPE);
  recovery_t all = RECOVERY_NONE;

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    recovery_t one = RECOVERY_NONE;
    ast_t* member = recover_type_inner(child, cap, pos, opt,
      (tuple_elem_recover != NULL) ? &one : NULL, flags, refused);

    if(member == NULL)
    {
      ast_free_unattached(r_type);
      return NULL;
    }

    ast_append(r_type, member);

    // If two members allow different things, the union allows only sendable
    // elements next to it, as one that was lifted to iso or trn does.
    if(all == RECOVERY_NONE)
      all = one;
    else if((one != RECOVERY_NONE) && (one != all))
      all = RECOVERY_LIFTED_MUTABLE;
  }

  if((all != RECOVERY_NONE) && !tuple_elem_add(tuple_elem_recover, all))
  {
    ast_free_unattached(r_type);
    return NULL;
  }

  merge_changed_union(type, &r_type, opt);
  return r_type;
}

// Recovers the union `type` without a capability in the source. If every value
// of it can be sent, it stays as it is. Otherwise, it loses its redundant
// members first.
static ast_t* recover_value_union(ast_t* type, ast_t* pos, pass_opt_t* opt,
  recovery_t* tuple_elem_recover, unsigned flags, refused_cap_t* refused)
{
  guard_rel_t can_send = sendable_3val(type, opt);

  if(can_send == GUARD_REL_YES)
    return ast_dup(type);

  bool undecided = can_send == GUARD_REL_INDETERMINATE;
  ast_t* folded = undecided ? type : fold_as_value(type, &undecided, opt);
  ast_t* result = NULL;

  if(undecided)
    refused->undecided_union = true;
  else if(ast_id(folded) == TK_UNIONTYPE)
    result = recover_members(folded, TK_NONE, pos, opt, tuple_elem_recover,
      flags | RECOVER_COLLAPSED, refused);
  else
    result = recover_type_inner(folded, TK_NONE, pos, opt, tuple_elem_recover,
      flags | RECOVER_COLLAPSED, refused);

  if((folded != type) && (folded != result))
    ast_free_unattached(folded);

  return result;
}

static ast_t* recover_type_inner(ast_t* type, token_id cap, ast_t* pos,
  pass_opt_t* opt, recovery_t* tuple_elem_recover, unsigned flags,
  refused_cap_t* refused)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
      flags |= RECOVER_CHECK_ISECT_VP;

      if((cap == TK_NONE) && ((flags & RECOVER_COLLAPSED) == 0))
        return recover_value_union(type, pos, opt, tuple_elem_recover, flags,
          refused);

      return recover_members(type, cap, pos, opt, tuple_elem_recover, flags,
        refused);

    case TK_ISECTTYPE:
    {
      if(((flags & RECOVER_CHECK_ISECT_VP) != 0) && isect_has_viewpoint(type))
        return recover_viewpoint_group(type, cap, pos, opt, tuple_elem_recover,
          flags, refused);

      unsigned member_flags = flags & ~(unsigned)RECOVER_CHECK_ISECT_VP;

      if(((flags & RECOVER_CHECK_TUPLE) != 0) && !type_can_be_tuple(type, opt))
        member_flags &= ~(unsigned)RECOVER_CHECK_TUPLE;

      if(tuple_elem_recover == NULL)
        return recover_complex(type, cap, pos, opt, NULL, member_flags,
          refused);

      // Members of one intersection describe a single value, so they share one
      // tuple-element recovery state instead of counting once per member.
      ast_t* r_type = ast_from(type, TK_ISECTTYPE);
      recovery_t isect_recover = RECOVERY_NONE;

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        recovery_t m_recover = RECOVERY_NONE;
        ast_t* r_member = recover_type_inner(child, cap, pos, opt, &m_recover,
          member_flags, refused);

        if(r_member == NULL)
        {
          ast_free_unattached(r_type);
          return NULL;
        }

        if(m_recover != RECOVERY_NONE)
        {
          if(isect_recover == RECOVERY_NONE)
            isect_recover = m_recover;
          else if(isect_recover != m_recover)
          {
            ast_free_unattached(r_member);
            ast_free_unattached(r_type);
            return NULL;
          }
        }

        ast_append(r_type, r_member);
      }

      if((isect_recover != RECOVERY_NONE) &&
        !tuple_elem_add(tuple_elem_recover, isect_recover))
      {
        ast_free_unattached(r_type);
        return NULL;
      }

      return r_type;
    }

    case TK_TUPLETYPE:
    {
      unsigned elem_flags = (flags | RECOVER_CHECK_ISECT_VP) &
        ~(unsigned)RECOVER_COLLAPSED;

      if(tuple_elem_recover)
        return recover_complex(type, cap, pos, opt, tuple_elem_recover,
          elem_flags, refused);

      recovery_t elem_recover = RECOVERY_NONE;
      return recover_complex(type, cap, pos, opt, &elem_recover, elem_flags,
        refused);
    }

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
      return recover_single(type, cap, tuple_elem_recover,
        (flags & RECOVER_CHECK_TUPLE) != 0, pos, opt,
        (flags & RECOVER_CHECK_REFUSED) != 0, refused);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return NULL;

      ast_t* result = recover_type_inner(unfolded, cap, pos, opt,
        tuple_elem_recover, flags, refused);
      return finish_unfolded_recover(type, unfolded, result);
    }

    case TK_ARROW:
      return recover_viewpoint_group(type, cap, pos, opt, tuple_elem_recover,
        flags, refused);

    case TK_FUNTYPE:
    case TK_INFERTYPE:
    case TK_ERRORTYPE:
    case TK_DONTCARETYPE:
      return type;

    default: {}
  }

  pony_assert(0);
  return NULL;
}

ast_t* recover_type_checked(ast_t* type, token_id cap, ast_t* pos,
  pass_opt_t* opt, refused_cap_t* refused)
{
  refused_cap_clear(refused);

  return recover_type_inner(type, cap, pos, opt, NULL,
    RECOVER_CHECK_TUPLE | RECOVER_CHECK_ISECT_VP | RECOVER_CHECK_REFUSED,
    refused);
}

ast_t* recover_type(ast_t* type, token_id cap, ast_t* pos, pass_opt_t* opt)
{
  refused_cap_t refused;
  return recover_type_checked(type, cap, pos, opt, &refused);
}

// What a chain does to a receiver: `cap` and `eph` are the least capability
// that covers everything the receiver can be afterwards. `weakened` is false
// when no method weakens a receiver that is an iso^ or a trn^. `aliased` is
// true when a method can move a receiver that is an iso or a trn out of where
// the call read it. If `weakened` is true, `cap` covers an alias of that
// receiver too.
typedef struct chain_result_t
{
  token_id cap;
  token_id eph;
  bool weakened;
  bool aliased;
} chain_result_t;

// Add one capability that the receiver can have before the chain, and the
// capabilities that the methods can leave it with.
static void chain_result_add(chain_result_t* result, token_id cap,
  token_id eph, const token_id* fun_caps, int fun_count, bool keep_unique)
{
  cap_aliasing(&cap, &eph);
  cap_lub(&result->cap, &result->eph, cap, eph);

  // A receiver that isn't ephemeral wasn't consumed, so no method weakens it.
  if((eph != TK_EPHEMERAL) || ((cap != TK_ISO) && (cap != TK_TRN)))
    return;

  for(int i = 0; i < fun_count; i++)
  {
    token_id after = fun_caps[i];

    switch(after)
    {
      case TK_ISO:
        // The body can send `this` to another actor as an iso, so only a tag is
        // safe. A trn^ can't call an iso method.
        if(cap == TK_TRN)
          continue;

        after = TK_TAG;
        break;

      case TK_TRN:
        // The body can store `this` as a val, so the receiver can't be written
        // to again.
        after = TK_BOX;
        break;

      case TK_REF:
        if(keep_unique)
          continue;
        break;

      case TK_BOX:
        // A trn^ stays writable next to a box.
        if(keep_unique || (cap == TK_TRN))
          continue;
        break;

      case TK_VAL:
        break;

      case TK_TAG:
        continue;

      default:
        pony_assert(0);
    }

    result->weakened = true;
    cap_lub(&result->cap, &result->eph, after, TK_NONE);
  }
}

// Whether a method can move a receiver with this capability out of where the
// call read it.
static bool chain_can_move(token_id cap, token_id eph, chain_keep_t keep)
{
  cap_aliasing(&cap, &eph);

  // An ephemeral receiver isn't there any more.
  return (eph != TK_EPHEMERAL) &&
    (((cap == TK_ISO) && !keep.iso) || ((cap == TK_TRN) && !keep.trn));
}

// Add every capability that a receiver of type `type` can have. Every member of
// an intersection is a type of the same object, so what the chain does to one
// member's capability holds for all of them. That includes a member without the
// method. A valid intersection has one capability for all of its members, so
// adding that member doesn't change the result.
static void chain_result_add_type(chain_result_t* result, ast_t* type,
  const token_id* fun_caps, int fun_count, chain_keep_t keep, pass_opt_t* opt)
{
  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;

  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
        chain_result_add_type(result, child, fun_caps, fun_count, keep, opt);

      return;

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);
      pony_assert(unfolded != NULL);
      chain_result_add_type(result, unfolded, fun_caps, fun_count, keep, opt);
      ast_free_unattached(unfolded);
      return;
    }

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
      if(!cap_series_ends_in_view(type) ||
        !cap_series_possible_caps(type, caps, ephs, &count, false) ||
        (count == 0))
      {
        cap_member_t members[CAP_MEMBERS_MAX];
        count = cap_members(type_cap(type), type_eph(type), members);

        for(int i = 0; i < count; i++)
        {
          caps[i] = members[i].cap;
          ephs[i] = members[i].eph;
        }
      }
      break;

    case TK_ARROW:
      if(!viewpoint_possible_caps(type, caps, ephs, &count, opt) ||
        (count == 0))
      {
        // The arrow's capabilities can't be listed, so assume that it can be
        // an iso^, or an iso that a method can move. A tag method accepts any
        // receiver, so with one of those, assume that it can be a tag too.
        caps[0] = TK_ISO;
        ephs[0] = TK_EPHEMERAL;
        count = 1;

        if(!keep.iso)
          result->aliased = true;

        for(int i = 0; i < fun_count; i++)
        {
          if(fun_caps[i] == TK_TAG)
          {
            caps[1] = TK_TAG;
            ephs[1] = TK_NONE;
            count = 2;
          }
        }
      }
      break;

    case TK_TUPLETYPE:
      // A tuple can't be a member of an intersection type. That error is
      // already reported, and the method that uses the type is still checked. A
      // tuple has no methods, so the other members decide.
      return;

    default:
      pony_assert(0);
      return;
  }

  pony_assert(count > 0);

  for(int i = 0; i < count; i++)
    chain_result_add(result, caps[i], ephs[i], fun_caps, fun_count,
      keep.unique);

  if(keep.iso && keep.trn)
    return;

  // A constraint such as (X trn | X ref), or an iftype, can allow fewer
  // capabilities than the set that a type parameter reference has.
  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    token_id p_caps[CAP_SPLIT_MAX];
    token_id p_ephs[CAP_SPLIT_MAX];
    int p_count = 0;

    if(typeparamref_possible_caps(type, p_caps, p_ephs, &p_count))
    {
      for(int i = 0; i < p_count; i++)
        result->aliased |= chain_can_move(p_caps[i], p_ephs[i], keep);

      return;
    }
  }

  for(int i = 0; i < count; i++)
    result->aliased |= chain_can_move(caps[i], ephs[i], keep);
}

// `type` with the capability `cap` for every member.
static ast_t* chain_convert(ast_t* type, token_id cap, ast_t* pos,
  pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    // A tuple is only here as a member of an intersection type, which is an
    // error that is already reported.
    case TK_TUPLETYPE:
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      ast_t* c_type = ast_from(type, ast_id(type));
      ast_t* last = NULL;

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        ast_t* child_res = chain_convert(child, cap, pos, opt);

        if(child_res == NULL)
        {
          ast_free_unattached(c_type);
          return NULL;
        }

        ast_list_append(c_type, &last, child_res);
      }

      merge_changed_union(type, &c_type, opt);
      return c_type;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);
      pony_assert(unfolded != NULL);
      ast_t* c_type = chain_convert(unfolded, cap, pos, opt);
      ast_free_unattached(unfolded);
      return c_type;
    }

    case TK_ARROW:
    {
      // A viewpoint over a union, an intersection, a tuple or a type alias is
      // distributed over it before it is the type of a value.
      ast_t* target = viewpoint_arrow_target(type);
      pony_assert(target != NULL);
      return chain_convert(target, cap, pos, opt);
    }

    default:
    {
      ast_t* c_type = ast_dup(type);

      if((ast_id(c_type) == TK_TYPEPARAMREF) && cap_tracks_eph(cap))
      {
        type_convert(c_type, CAPENTRY_ALIAS, cap, cap, TK_NONE, TK_NONE, pos);
        type_set_eph(c_type, TK_NONE);
        typeparam_canonicalize_explicit_cap(c_type, pos);
      } else {
        type_convert(c_type, CAPENTRY_CHAIN, cap, TK_NONE, TK_NONE,
          type_eph(c_type), pos);
        type_set_eph(c_type, TK_NONE);
      }

      return c_type;
    }
  }
}

ast_t* chain_type(ast_t* type, const token_id* fun_caps, int fun_count,
  chain_keep_t keep, ast_t* pos, pass_opt_t* opt)
{
  // Every capability covers an iso^.
  chain_result_t result = {TK_ISO, TK_EPHEMERAL, false, false};
  chain_result_add_type(&result, type, fun_caps, fun_count, keep, opt);

  if(!result.weakened)
  {
    ast_t* c_type = ast_dup(type);

    if(!result.aliased)
      return c_type;

    ast_t* aliased = alias_keep_ephemeral(c_type, opt);

    if(aliased != c_type)
      ast_free_unattached(c_type);

    return aliased;
  }

  return chain_convert(type, result.cap, pos, opt);
}

// A value_test_t: whether `type` can be sent to another actor.
static guard_rel_t can_be_sent(ast_t* type, void* env, pass_opt_t* opt)
{
  (void)env;

  switch(ast_id(type))
  {
    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
      if(!cap_series_ends_in_view(type))
        return cap_sendable(type_cap(type)) ? GUARD_REL_YES : GUARD_REL_NO;
      break;

    case TK_ISO:
    case TK_TRN:
    case TK_REF:
    case TK_VAL:
    case TK_BOX:
    case TK_TAG:
      return cap_sendable(ast_id(type)) ? GUARD_REL_YES : GUARD_REL_NO;

    case TK_ARROW:
    case TK_DISPATCHTHIS:
    case TK_DISPATCHTHIS_KEPT:
      break;

    case TK_FUNTYPE:
    case TK_INFERTYPE:
    case TK_ERRORTYPE:
    case TK_DONTCARETYPE:
    case TK_COMPILE_INTRINSIC:
      return GUARD_REL_NO;

    default:
      pony_assert(0);
      return GUARD_REL_NO;
  }

  // Every capability the viewpoint can give has to be sendable. The upper bound
  // isn't enough: box->(A #any) upper-bounds to tag, but is A box when A is
  // ref.
  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;

  if(!viewpoint_possible_caps(type, caps, ephs, &count, opt) || (count == 0))
    return GUARD_REL_NO;

  for(int i = 0; i < count; i++)
  {
    if(!cap_sendable(caps[i]))
      return GUARD_REL_NO;
  }

  return GUARD_REL_YES;
}

// `seen` has the aliases that were already tested. The first type that isn't
// sendable ends the search, so each alias needs one test.
static bool sendable_walk(ast_t* type, alias_memo_t** seen, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    {
      // Test each element.
      ast_t* child = ast_child(type);

      while(child != NULL)
      {
        if(!sendable_walk(child, seen, opt))
          return false;

        child = ast_sibling(child);
      }

      return true;
    }

    case TK_TYPEALIASREF:
    {
      const void* ignored;

      if(alias_memo_get(*seen, type, &ignored))
        return true;

      ast_t* unfolded = typealias_unfold_nested(type);

      if(unfolded == NULL)
        return false;

      alias_memo_add(seen, type, NULL);
      bool ok = sendable_walk(unfolded, seen, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    default:
      return can_be_sent(type, NULL, opt) == GUARD_REL_YES;
  }
}

bool is_type_sendable(ast_t* type, pass_opt_t* opt)
{
  alias_memo_t* seen = NULL;
  bool ok = sendable_walk(type, &seen, opt);
  alias_memo_free(seen);
  return ok;
}

guard_rel_t sendable_3val(ast_t* type, pass_opt_t* opt)
{
  return value_all_hold(type, can_be_sent, NULL, opt);
}

bool sendable(ast_t* type, pass_opt_t* opt)
{
  return sendable_3val(type, opt) == GUARD_REL_YES;
}

ast_t* apply_eph_changes(ast_t* type, ast_t* from, pass_opt_t* opt)
{
  cap_eph_op_t ops[CAP_EPH_OPS_MAX];
  int count = cap_series_eph_ops(from, ops);
  return add_steps(type, ops, (size_t)count, opt);
}

// Whether `type` is or has a literal without a type of its own, or an error.
// The subtype check can't take one.
static bool has_no_type_yet(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_LITERAL:
    case TK_OPERATORLITERAL:
    case TK_ERRORTYPE:
    case TK_INFERTYPE:
      return true;

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      {
        if(has_no_type_yet(c))
          return true;
      }

      return false;

    default:
      return false;
  }
}

// The first type parameter reference in `type` whose type parameter isn't in
// `done`, or NULL.
static ast_t* next_typeparamref(ast_t* type, astlist_t* done)
{
  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(type);
    bool next = (def != NULL) &&
      (astlist_find(done, typeparam_root(def)) == NULL);
    return next ? type : NULL;
  }

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
  {
    ast_t* ref = next_typeparamref(c, done);

    if(ref != NULL)
      return ref;
  }

  return NULL;
}

void add_undecided_value_note(pass_opt_t* opt, errorframe_t* frame, ast_t* ast,
  ast_t* type, const char* super)
{
  ast_error_frame(frame, ast,
    "ponyc can't tell whether every value of %s is a %s",
    ast_print_type(type, opt->strtab), super);
}


// The type that `type` stands for, one level deep, if it is a type alias, or a
// viewpoint of one or of a type with members. NULL for any other type.
static ast_t* type_stands_for(ast_t* type, pass_opt_t* opt)
{
  if((ast_id(type) != TK_TYPEALIASREF) && (ast_id(type) != TK_ARROW))
    return NULL;

  ast_t* end = viewpoint_right_end(type);
  ast_t* result = NULL;

  switch(ast_id(end))
  {
    case TK_TYPEALIASREF:
      result = typealias_unfold(end);
      break;

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      result = ast_dup(end);
      break;

    default: {}
  }

  if((result == NULL) || (end == type))
    return result;

  ast_t* seen = viewpoint_view_as(type, result, opt);

  if(seen != result)
    ast_free_unattached(result);

  return seen;
}

// What is known of the values of a name (is_known_name).
typedef struct known_name_t
{
  ast_t* name;

  // The type that the name stands for, or for a type parameter an intersection
  // of what its constraint and the facts about it say.
  ast_t* bounds;

  // Whether the values fit each part of the target.
  bool* fits;

  struct known_name_t* next;
} known_name_t;

typedef struct known_names_t
{
  const connected_sibs_t* cs;

  // The types in the target that a part of a value's type can have to fit.
  astlist_t* parts;
  size_t part_count;

  // The types that `parts` are in, and the names that stand for them.
  astlist_t* unfolded;
  astlist_t* seen;

  known_name_t* first;
  size_t count;

  // What it means to fit a type.
  subtype_check_t* check;

  // The first of the pairs in `types` of a tp_cases_t, or NULL.
  ast_t* facts;

  // Whether an answer is missing.
  bool undecided;

  pass_opt_t* opt;
} known_names_t;

// Whether `type` is written the same as `plain` with a `^`.
static bool is_ephemeral_of(ast_t* type, ast_t* plain, pass_opt_t* opt)
{
  ast_t* ephemeral = consume_type(plain, TK_NONE, true, NULL, opt);
  bool same = (ephemeral != NULL) && type_written_same(ephemeral, type);
  ast_free_unattached(ephemeral);
  return same;
}

// Whether `fact`, the first type of a pair in known_names_t.facts, says
// something about `type`. One about a type parameter is like a constraint, so
// it also counts for a reference with a `^` or a `!`, and through a viewpoint.
// One about another type also counts for that type with a `^`.
static bool is_fact_about(ast_t* fact, ast_t* type, pass_opt_t* opt)
{
  if(!is_plain_typeparamref(fact))
    return type_written_same(fact, type) || is_ephemeral_of(type, fact, opt);

  ast_t* ref = viewpoint_right_end(type);
  return (ast_id(ref) == TK_TYPEPARAMREF) && (ast_data(ref) == ast_data(fact));
}

// Whether what is known of the values of `type` can come from the constraints
// of `known->cs` or from a fact. That's so for a type parameter of `known->cs`,
// a type alias with a type parameter, a viewpoint of one of these, and a type
// that a fact is about. A viewpoint counts as a whole. What a value fits
// doesn't say what the value fits through a viewpoint: an `iso^` fits a `val`,
// but `box->iso^` is a `tag`.
static bool is_known_name(const known_names_t* known, ast_t* type)
{
  for(ast_t* fact = known->facts; fact != NULL;
    fact = ast_sibling(ast_sibling(fact)))
  {
    if(is_fact_about(fact, type, known->opt))
      return true;
  }

  switch(ast_id(type))
  {
    case TK_TYPEPARAMREF:
      return typeparam_index(known->cs->active_sibs, known->cs->count,
        (ast_t*)ast_data(type)) < known->cs->count;

    case TK_TYPEALIASREF:
      return type_has_typeparamref(type);

    case TK_ARROW:
      return type_has_typeparamref(viewpoint_right_end(type));

    default:
      return false;
  }
}

// Returns the name in the tree after the call.
typedef ast_t* (*known_name_visit_t)(ast_t** namep, void* env);

// Call `visit` for each name in `*astp` (is_known_name). `visit` can replace
// it. A tuple, a union or an intersection can be a name and have names in it.
// This doesn't look into type arguments, because a type argument has to be the
// same and not a subtype.
static void each_known_name(ast_t** astp, const known_names_t* known,
  known_name_visit_t visit, void* env)
{
  ast_t* type = *astp;

  if(is_known_name(known, type))
    type = visit(astp, env);

  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
        each_known_name(&c, known, visit, env);

      return;

    default:
      return;
  }
}

// `ref`, a reference to a type parameter, with `type` in the place of the type
// parameter. This frees `type`. The caller frees the result, which can be NULL.
static ast_t* ref_with_type(ast_t* ref, ast_t* type, pass_opt_t* opt)
{
  ast_t* result = reify_typeparamref_typearg(ref, type, opt);

  if(result != type)
    ast_free_unattached(type);

  return result;
}

// The most names that a search looks at.
#define KNOWN_NAMES_LIMIT 1000

// Add the types in `target` that a part of a value's type can have to fit. This
// looks at each type alias once. A type that fits one member of a union fits
// the union, so the union is enough. A type that fits an intersection fits each
// member, so the members are enough.
static void add_target_parts(known_names_t* known, ast_t* target)
{
  for(astlist_t* s = known->seen; s != NULL; s = astlist_next(s))
  {
    if(type_same_apart_from_copies(astlist_data(s), target))
      return;
  }

  ast_t* type = type_stands_for(target, known->opt);

  if(type != NULL)
  {
    known->unfolded = astlist_push(known->unfolded, type);
    known->seen = astlist_push(known->seen, target);
    add_target_parts(known, type);
  }

  token_id id = ast_id(target);

  if(id == TK_TYPEALIASREF)
    return;

  if(id != TK_ISECTTYPE)
  {
    known->parts = astlist_push(known->parts, target);
    known->part_count++;
  }

  if((id != TK_ISECTTYPE) && (id != TK_TUPLETYPE) && (id != TK_UNIONTYPE))
    return;

  for(ast_t* c = ast_child(target); c != NULL; c = ast_sibling(c))
  {
    switch(ast_id(c))
    {
      case TK_ARROW:
      case TK_ISECTTYPE:
      case TK_TUPLETYPE:
      case TK_TYPEALIASREF:
      case TK_UNIONTYPE:
        add_target_parts(known, c);
        break;

      default:
        if(id != TK_UNIONTYPE)
          add_target_parts(known, c);
    }
  }
}

static known_name_t* known_name_find(known_names_t* known, ast_t* name)
{
  known_name_t* k = known->first;

  while((k != NULL) && !type_same_apart_from_copies(k->name, name))
    k = k->next;

  return k;
}

// Add `bound`, an upper bound of the type parameter at the right end of `name`,
// as it is through the viewpoints in `name`. This frees `bound`.
static void add_name_bound(ast_t* bounds, ast_t* name, ast_t* bound,
  pass_opt_t* opt)
{
  if(bound == NULL)
    return;

  ast_t* seen = viewpoint_view_as(name, bound, opt);

  if(seen != bound)
    ast_free_unattached(bound);

  if(seen != NULL)
    ast_append(bounds, seen);
}

static ast_t* known_name_bounds(known_names_t* known, ast_t* name)
{
  pass_opt_t* opt = known->opt;
  ast_t* type = type_stands_for(name, opt);

  if(type != NULL)
    return type;

  ast_t* bounds = ast_from(name, TK_ISECTTYPE);
  ast_t* ref = viewpoint_right_end(name);

  if(ast_id(ref) == TK_TYPEPARAMREF)
  {
    add_name_bound(bounds, name, typeparam_upper(ref, opt), opt);

    // The bound of a type parameter that has another one as its constraint
    // doesn't name that one.
    ast_t* def = (ast_t*)ast_data(ref);
    ast_t* constraint = ast_childidx(def, 1);

    if(is_plain_typeparamref(constraint) &&
      !is_own_constraint(constraint, def))
      add_name_bound(bounds, name,
        ref_with_type(ref, typeparam_plain_ref((ast_t*)ast_data(constraint),
          opt), opt), opt);
  }

  for(ast_t* fact = known->facts; fact != NULL;
    fact = ast_sibling(ast_sibling(fact)))
  {
    if(!is_fact_about(fact, name, opt))
      continue;

    ast_t* bound = ast_dup(ast_sibling(fact));

    if(is_plain_typeparamref(fact))
    {
      add_name_bound(bounds, name, ref_with_type(ref, bound, opt), opt);
      continue;
    }

    // If T fits M, a T^ fits M^.
    ast_t* ephemeral = is_ephemeral_of(name, fact, opt) ?
      consume_type(bound, TK_NONE, true, NULL, opt) : NULL;

    if((ephemeral != NULL) && (ephemeral != bound))
    {
      ast_free_unattached(bound);
      bound = ephemeral;
    }

    ast_append(bounds, bound);
  }

  return bounds;
}

// Add a name, and the ones in its bounds.
static ast_t* add_known_name(ast_t** namep, void* env)
{
  known_names_t* known = (known_names_t*)env;

  if(known_name_find(known, *namep) != NULL)
    return *namep;

  if(known->count == KNOWN_NAMES_LIMIT)
  {
    known->undecided = true;
    return *namep;
  }

  size_t size = known->part_count * sizeof(bool);
  known_name_t* k = POOL_ALLOC(known_name_t);
  k->name = ast_dup(*namep);
  k->bounds = known_name_bounds(known, *namep);
  k->fits = (bool*)ponyint_pool_alloc_size(size);
  memset(k->fits, 0, size);

  // One that is found later is often in the bounds of this one, so it comes
  // first.
  k->next = known->first;
  known->first = k;
  known->count++;
  each_known_name(&k->bounds, known, add_known_name, known);
  return *namep;
}

// Replace a name by its intersection with the parts of the target that it fits.
// That doesn't change the values that the type has.
static ast_t* put_known_fits(ast_t** namep, void* env)
{
  known_names_t* known = (known_names_t*)env;
  known_name_t* k = known_name_find(known, *namep);

  if(k == NULL)
    return *namep;

  ast_t* isect = ast_from(*namep, TK_ISECTTYPE);
  size_t i = 0;

  for(astlist_t* p = known->parts; p != NULL; p = astlist_next(p))
  {
    if(k->fits[i++])
      ast_append(isect, ast_dup(astlist_data(p)));
  }

  if(ast_child(isect) == NULL)
  {
    ast_free_unattached(isect);
    return *namep;
  }

  ast_add(isect, ast_dup(*namep));
  ast_replace(namep, isect);
  return ast_child(*namep);
}

static guard_rel_t known_type_fits(ast_t* type, ast_t* target,
  subtype_check_t* check, pass_opt_t* opt)
{
  bool stopped = false;

  if(check(type, target, &stopped, opt))
    return GUARD_REL_YES;

  return stopped ? GUARD_REL_INDETERMINATE : GUARD_REL_NO;
}

// Find the parts of the target that each name fits. That can depend on other
// names, so repeat it until it finds no more. Writing out the bounds of the
// bounds instead can take a type that is too large.
static void find_known_fits(known_names_t* known)
{
  bool undecided = known->undecided;
  bool found;

  do
  {
    found = false;
    known->undecided = undecided;

    for(known_name_t* k = known->first; k != NULL; k = k->next)
    {
      ast_t* bounds = ast_dup(k->bounds);
      each_known_name(&bounds, known, put_known_fits, known);
      bool* fits = k->fits;

      for(astlist_t* p = known->parts; p != NULL; p = astlist_next(p), fits++)
      {
        // An intersection of nothing says nothing.
        if(*fits || ((ast_id(bounds) == TK_ISECTTYPE) &&
          (ast_child(bounds) == NULL)))
          continue;

        switch(known_type_fits(bounds, astlist_data(p), known->check,
          known->opt))
        {
          case GUARD_REL_YES:
            *fits = true;
            found = true;
            break;

          case GUARD_REL_INDETERMINATE:
            known->undecided = true;
            break;

          default: {}
        }
      }

      ast_free_unattached(bounds);
    }
  } while(found);
}

// Add to `*type` what the constraints of the type parameters of `cs` say about
// how its values fit `target`. The pairs of a tp_cases_t can follow `target`.
// Returns false if an answer is missing.
static bool add_known_fits(ast_t** type, ast_t* target,
  const connected_sibs_t* cs, subtype_check_t* check, pass_opt_t* opt)
{
  known_names_t known;
  memset(&known, 0, sizeof(known_names_t));
  known.cs = cs;
  known.check = check;
  known.facts = ast_sibling(target);
  known.opt = opt;

  add_target_parts(&known, target);
  each_known_name(type, &known, add_known_name, &known);
  find_known_fits(&known);
  each_known_name(type, &known, put_known_fits, &known);

  while(known.first != NULL)
  {
    known_name_t* k = known.first;
    known.first = k->next;
    ast_free_unattached(k->name);
    ast_free_unattached(k->bounds);
    ponyint_pool_free_size(known.part_count * sizeof(bool), k->fits);
    POOL_FREE(known_name_t, k);
  }

  astlist_free(known.parts);
  astlist_free(known.seen);

  for(astlist_t* u = known.unfolded; u != NULL; u = astlist_next(u))
    ast_free_unattached(astlist_data(u));

  astlist_free(known.unfolded);
  return !known.undecided;
}

// What value_fits_each_case keeps while it goes through the cases. The types of
// a case are the type of the value, and the type that it goes to.
typedef struct value_cases_t
{
  tp_cases_t cases;

  // The type parameters that this has looked at.
  astlist_t* seen;

  // What it means to fit a type.
  subtype_check_t* check;

  // The type parameter that the type is a type argument for. NULL for a value.
  ast_t* typeparam;

  // The types of the question, before the cases change them.
  ast_t* type;
  ast_t* target;

  // Whether there can be type arguments in one of the cases so far.
  bool any;

  // Whether the value fits in all cases so far.
  guard_rel_t fits;

  // Gets the frames that say why it doesn't fit, from the first case in which
  // it doesn't. Can be NULL.
  errorframe_t* errorf;
} value_cases_t;

static void each_value_case(value_cases_t* v);

// Whether `type` fits `target` in the case that `v` is at. A type argument can
// also have to be concrete, and the type parameter has to allow an iso^ or a
// trn^.
static guard_rel_t case_fits(value_cases_t* v, ast_t* type, ast_t* target)
{
  pass_opt_t* opt = v->cases.opt;
  guard_rel_t fits = known_type_fits(type, target, v->check, opt);

  if((v->typeparam == NULL) || (fits == GUARD_REL_NO))
    return fits;

  ast_t* typearg = ast_child(v->cases.types);

  if(!typeparam_allows_ephemerals(v->typeparam, typearg, opt))
    return GUARD_REL_NO;

  return guard_rel_and(fits, typearg_concrete_if_required_3val(v->typeparam,
    typearg, opt));
}

// Add to `v->fits` whether the value fits in the case `cs`. It does if the
// types of this case fit, or if it fits in each case for the type parameters
// that aren't connected to these.
static void look_at_value(tp_cases_t* cases, const connected_sibs_t* cs,
  bool stopped)
{
  value_cases_t* v = (value_cases_t*)cases;
  pass_opt_t* opt = cases->opt;
  ast_t* types = cases->types;
  ast_t* type = ast_child(types);
  ast_t* target = ast_sibling(type);
  guard_rel_t fits = cases->narrowed ? case_fits(v, type, target) :
    GUARD_REL_NO;

  if((fits == GUARD_REL_YES) && cases->is_value)
    return;

  // Checking whether there are type arguments can take long. The first pass
  // doesn't need it for a case with an open choice, because the second pass
  // looks at that again.
  guard_rel_t live = GUARD_REL_YES;

  if(!stopped || (cases->left > 0) || !cases->is_value)
  {
    ast_t* def = cs->active_sibs[cs->base_idx];
    ast_t* ref = typeparam_plain_ref(def, opt);
    live = tp_caps_of(ref, def, false, true, cases->pos, cs,
      is_constructable(def), NULL, opt).satisfiable;
    ast_free_unattached(ref);
  }

  // Without type arguments, there is no value.
  if(live == GUARD_REL_NO)
    return;

  v->any = true;

  if(fits != GUARD_REL_YES)
  {
    if(cases->narrowed)
    {
      ast_t* known = ast_dup(types);
      type = ast_child(known);
      bool found = add_known_fits(&type, ast_sibling(type), cs, v->check,
        opt);
      fits = guard_rel_or(fits, case_fits(v, type, ast_sibling(type)));

      if(!found)
        fits = guard_rel_or(fits, GUARD_REL_INDETERMINATE);

      cases->types = known;
    }

    if(fits != GUARD_REL_YES)
    {
      astlist_t* seen = v->seen;

      for(size_t i = 0; i < cs->count; i++)
      {
        if(cs->in_comp[i])
          v->seen = astlist_push(v->seen, typeparam_root(cs->active_sibs[i]));
      }

      guard_rel_t before = v->fits;
      errorframe_t* errorf = v->errorf;

      // Only an answer of no explains why the value doesn't fit.
      bool explain = !stopped && (live == GUARD_REL_YES) &&
        (fits == GUARD_REL_NO);

      if(!explain)
        v->errorf = NULL;

      v->fits = GUARD_REL_YES;
      each_value_case(v);
      fits = guard_rel_or(fits, v->fits);
      v->fits = before;

      if(!explain)
        v->errorf = errorf;

      while(v->seen != seen)
      {
        ast_t* popped;
        v->seen = astlist_pop(v->seen, &popped);
      }
    }

    if(cases->types != types)
    {
      ast_free_unattached(cases->types);
      cases->types = types;
    }
  }

  if((fits == GUARD_REL_NO) && (stopped || (live != GUARD_REL_YES)))
    fits = GUARD_REL_INDETERMINATE;

  // The frames for the types in the program say more if the case has the same
  // ones.
  if((fits == GUARD_REL_NO) && (v->errorf != NULL) && cases->narrowed &&
    (!type_same_apart_from_copies(ast_child(types), v->type) ||
      !type_same_apart_from_copies(ast_childidx(types, 1), v->target)))
  {
    errorframe_discard(v->errorf);
    is_subtype(ast_child(types), ast_childidx(types, 1), v->errorf, opt);
    v->errorf = NULL;
  }

  v->fits = guard_rel_and(v->fits, fits);
  cases->done = v->fits == GUARD_REL_NO;
}

// Look at the cases for the next type parameter in the types that this hasn't
// looked at, with the ones that are connected to it. If there is none, the
// value doesn't fit. If there are no type arguments, a value fits, and a type
// argument doesn't.
static void each_value_case(value_cases_t* v)
{
  bool any = v->any;
  v->any = false;
  tp_cases_t* cases = &v->cases;
  ast_t* type = ast_child(cases->types);
  astlist_t* before = v->seen;
  bool found = false;

  while(!found)
  {
    ast_t* ref = next_typeparamref(type, v->seen);

    if(ref == NULL)
      ref = next_typeparamref(ast_sibling(type), v->seen);

    if(ref == NULL)
      break;

    ast_t* def = (ast_t*)ast_data(ref);
    v->seen = astlist_push(v->seen, typeparam_root(def));
    connected_sibs_t cs;

    if(connected_sibs_collect(def, cases->pos, cases->opt->strtab, false, true,
      &cs))
    {
      found = true;

      // A value can leave an iftype, and then its type parameters are the ones
      // outside of it. So the condition on one of them can't decide a choice.
      for(size_t i = 0; cases->is_value && (cases->left > 0) && (i < cs.count);
        i++)
      {
        if(ast_references_typeparam(cases->types, cs.sibs[i]))
          cs.active_sibs[i] = cs.sibs[i];
      }

      each_tp_case(cases, &cs);
      connected_sibs_free(&cs);
    }
  }

  if(!found || (!v->any && (v->typeparam != NULL)))
    v->fits = GUARD_REL_NO;

  v->any = any;

  while(v->seen != before)
  {
    ast_t* popped;
    v->seen = astlist_pop(v->seen, &popped);
  }
}

// Whether `v->type` at `pos` fits `v->target` in each case that the constraints
// of the type parameters leave. Fill in `check`, `typeparam`, `type`, `target`
// and `errorf` first.
static guard_rel_t fits_each_case(value_cases_t* v, ast_t* pos,
  pass_opt_t* opt)
{
  v->cases.look = look_at_value;
  v->cases.pos = pos;
  v->cases.opt = opt;
  v->cases.is_value = v->typeparam == NULL;
  v->cases.types = ast_from(v->type, TK_TYPEARGS);
  ast_append(v->cases.types, typeparam_at(v->type, pos, opt->strtab));
  ast_append(v->cases.types, typeparam_at(v->target, pos, opt->strtab));
  v->fits = GUARD_REL_YES;

  // First only put in the types that the type parameters have to be in every
  // case. Often that is enough, and there can be many cases that make no
  // difference. If a choice is left open, this answer is never a no.
  each_value_case(v);

  if((v->fits == GUARD_REL_INDETERMINATE) && v->cases.stopped)
  {
    v->cases.left = TP_CASE_LIMIT;
    v->cases.done = false;
    v->cases.stopped = false;
    v->fits = GUARD_REL_YES;
    each_value_case(v);
  }

  ast_free_unattached(v->cases.types);
  return v->fits;
}

// fits_each_case for a value of `type` at `pos`. If there are no type
// arguments, there is no value, and the answer is yes. `errorf` is as for
// fits_by_constraints.
static guard_rel_t value_fits_each_case(ast_t* type, ast_t* target, ast_t* pos,
  subtype_check_t* check, errorframe_t* errorf, pass_opt_t* opt)
{
  guard_rel_t no_value = guard_rel_or(
    type_has_unsatisfiable_typeparam(type, pos, opt),
    type_has_unsatisfiable_typeparam(target, pos, opt));

  if(no_value == GUARD_REL_YES)
    return GUARD_REL_YES;

  value_cases_t v;
  memset(&v, 0, sizeof(v));
  v.check = check;
  v.type = type;
  v.target = target;
  v.errorf = errorf;
  return guard_rel_or(no_value, fits_each_case(&v, pos, opt));
}

guard_rel_t satisfies_ignore_cap(ast_t* type, ast_t* super, ast_t* pos,
  pass_opt_t* opt)
{
  pony_assert((type == NULL) || (pos != NULL) ||
    (next_typeparamref(type, NULL) == NULL));

  if((type == NULL) || has_no_type_yet(type))
    return GUARD_REL_NO;

  bool stopped = false;

  if(is_subtype_ignore_cap_noting_guard(type, super, &stopped, opt))
    return GUARD_REL_YES;

  guard_rel_t result = stopped ? GUARD_REL_INDETERMINATE : GUARD_REL_NO;

  if(pos == NULL)
    return guard_rel_or(result,
      type_has_unsatisfiable_typeparam(type, NULL, opt));

  bool saved_undecided = opt->check.undecided_caps;
  result = guard_rel_or(result,
    value_fits_each_case(type, super, pos,
      is_subtype_ignore_cap_noting_guard, NULL, opt));
  opt->check.undecided_caps = saved_undecided;
  return result;
}

guard_rel_t fits_by_constraints(ast_t* type, ast_t* target, ast_t* pos,
  errorframe_t* errorf, pass_opt_t* opt)
{
  pony_assert(pos != NULL);

  if((type == NULL) || (target == NULL) || has_no_type_yet(type) ||
    has_no_type_yet(target) ||
    (!type_has_typeparamref(type) && !type_has_typeparamref(target)))
    return GUARD_REL_NO;

  bool saved_undecided = opt->check.undecided_caps;
  guard_rel_t result = value_fits_each_case(type, target, pos,
    is_subtype_noting_guard, errorf, opt);
  opt->check.undecided_caps = saved_undecided;
  return result;
}

guard_rel_t typearg_fits_by_constraints(ast_t* typeparam, ast_t* typearg,
  ast_t* constraint, ast_t* pos, pass_opt_t* opt)
{
  pony_assert(pos != NULL);

  if(!type_has_typeparamref(typearg) && !type_has_typeparamref(constraint))
    return GUARD_REL_NO;

  value_cases_t v;
  memset(&v, 0, sizeof(v));
  v.check = is_subtype_constraint_noting_guard;
  v.typeparam = typeparam;
  v.type = typearg;
  v.target = constraint;
  bool saved_undecided = opt->check.undecided_caps;
  guard_rel_t result = fits_each_case(&v, pos, opt);
  opt->check.undecided_caps = saved_undecided;
  return result;
}

// What type_in_each_case keeps while it goes through the cases.
typedef struct type_cases_t
{
  tp_cases_t cases;

  // The type in the cases so far, or NULL if there was none.
  ast_t* found;

  // Whether two cases have another type.
  bool differs;

  // Whether it isn't known if there is one of the cases so far.
  bool undecided;
} type_cases_t;

static void look_at_type(tp_cases_t* cases, const connected_sibs_t* cs,
  bool stopped)
{
  (void)stopped;
  type_cases_t* t = (type_cases_t*)cases;
  ast_t* def = cs->active_sibs[cs->base_idx];
  ast_t* ref = typeparam_plain_ref(def, cases->opt);
  guard_rel_t live = tp_caps_of(ref, def, false, true, cases->pos, cs,
    is_constructable(def), NULL, cases->opt).satisfiable;
  ast_free_unattached(ref);

  if(live == GUARD_REL_NO)
    return;

  t->undecided = t->undecided || (live != GUARD_REL_YES);
  ast_t* type = ast_child(cases->types);

  // A type parameter of this case is a copy that is gone after it.
  if(type_has_typeparamref(type) ||
    ((t->found != NULL) && !type_same_tree(t->found, type)))
  {
    t->differs = true;
    cases->done = true;
  } else if(t->found == NULL) {
    t->found = ast_dup(type);
  }
}

ast_t* type_in_each_case(ast_t* type, ast_t* pos, pass_opt_t* opt)
{
  ast_t* ref = next_typeparamref(type, NULL);
  connected_sibs_t cs;

  if((pos == NULL) || (ref == NULL) || !connected_sibs_collect(
    (ast_t*)ast_data(ref), pos, opt->strtab, false, true, &cs))
    return NULL;

  type_cases_t t;
  memset(&t, 0, sizeof(t));
  t.cases.look = look_at_type;
  t.cases.pos = pos;
  t.cases.opt = opt;
  t.cases.left = TP_CASE_LIMIT;
  t.cases.types = ast_from(type, TK_TYPEARGS);
  ast_append(t.cases.types, typeparam_at(type, pos, opt->strtab));
  bool saved_undecided = opt->check.undecided_caps;
  each_tp_case(&t.cases, &cs);
  opt->check.undecided_caps = saved_undecided;
  connected_sibs_free(&cs);
  ast_free_unattached(t.cases.types);

  if(!t.differs && !t.undecided && !t.cases.stopped)
    return t.found;

  ast_free_unattached(t.found);
  return NULL;
}
