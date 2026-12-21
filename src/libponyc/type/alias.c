#include "alias.h"
#include "assemble.h"
#include "cap.h"
#include "compattype.h"
#include "typealias.h"
#include "typeparam.h"
#include "viewpoint.h"
#include "../ast/token.h"
#include "../ast/astbuild.h"
#include "ponyassert.h"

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
  cap_eph_op_t op = keep_ephemeral ? CAP_EPH_ALIAS_KEEP_EPH : CAP_EPH_ALIAS;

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

static ast_t* recover_single(ast_t* type, token_id rcap,
  recovery_t* tuple_elem_recover, ast_t* pos)
{
  token_id tcap = type_cap(type);
  token_id written_rcap = rcap;
  bool rec_eph = false;

  // An aliased type has its alias's capability: trn! is box, and iso! is tag.
  if(type_eph(type) == TK_ALIASED)
  {
    token_id teph = TK_ALIASED;
    cap_aliasing(&tcap, &teph);
  }

  switch(tcap)
  {
    case TK_ISO:
    {
      if(rcap == TK_NONE)
        rcap = TK_ISO;

      // If ephemeral, any rcap is acceptable. Otherwise, only iso or tag is.
      // This is because the iso may have come from outside the recover
      // expression.
      if((type_eph(type) != TK_EPHEMERAL) && (rcap != TK_ISO) &&
        (rcap != TK_TAG))
        return NULL;
      break;
    }

    case TK_TRN:
    case TK_REF:
      // These recover as iso, so any rcap is acceptable. We also set the rcap
      // as ephemeral to allow direct recovery to iso or trn.
      if(rcap == TK_NONE)
        rcap = TK_ISO;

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
      // These recover as val, so mutable rcaps are not acceptable.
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
      // Recovers as tag or is kept as it is.
      if(rcap == TK_NONE)
        rcap = type_cap(type);
      else if((rcap != TK_TAG) && (rcap != tcap))
        return NULL;

      // A kept #alias or #any element can be ref, so it can alias an object
      // that a lifted element holds.
      if((tuple_elem_recover != NULL) && (rcap != TK_TAG) &&
        ((tcap == TK_CAP_ALIAS) || (tcap == TK_CAP_ANY)) &&
        !tuple_elem_add(tuple_elem_recover, RECOVERY_KEPT_MUTABLE))
        return NULL;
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

  return type;
}

// What consuming does with a type that is already ephemeral.
typedef enum
{
  // Keep it ephemeral.
  EPH_KEEP,

  // Reject a type that is `iso^` or `trn^`, or a viewpoint with an `iso^` or
  // `trn^` left side that can be `iso^` or `trn^`.
  EPH_DENY_UNIQUE,

  // Also reject an ephemeral capability set that includes `iso` or `trn`,
  // such as `#send^` or `#any^`, and a viewpoint that is `iso^` or `trn^` for
  // some type arguments.
  EPH_DENY_MAYBE_UNIQUE
} eph_rule_t;

static ast_t* consume_single(ast_t* type, token_id ccap, eph_rule_t rule,
  ast_t* pos)
{
  type = ast_dup(type);
  token_id tcap = type_cap(type);
  token_id teph = type_eph(type);

  if(rule != EPH_KEEP)
  {
    if(cap_series_ends_in_view(type))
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
    if(cap_series_can_track_eph(type))
    {
      cap_eph_op_t op = (ccap == TK_ALIASED) ?
        CAP_EPH_UNALIAS : CAP_EPH_CONSUME;
      type_apply_eph(type, op, (pos != NULL) ? pos : type);
      return type;
    }

    if(teph == TK_NONE)
      type_set_eph(type, TK_EPHEMERAL);
    else if((teph == TK_ALIASED) && (ccap == TK_ALIASED))
      type_set_eph(type, TK_NONE);

    return type;
  }

  if(teph == TK_NONE)
    type_set_eph(type, TK_EPHEMERAL);

  // We're only modifying the cap, not the type, so the bounds are the same.
  if(!is_cap_sub_cap_bound(tcap, type_eph(type), ccap, TK_NONE))
  {
    ast_free_unattached(type);
    return NULL;
  }

  pony_assert(pos != NULL);
  type_convert(type, CAPENTRY_CONSUME, ccap, ccap, TK_NONE, teph, pos);
  return type;
}

static ast_t* alias_impl(ast_t* type, bool keep_ephemeral, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    {
      // Alias each element, returning type unchanged if no element changes.
      ast_t* r_type = NULL;
      ast_t* child = ast_child(type);

      while(child != NULL)
      {
        ast_t* aliased_child = alias_impl(child, keep_ephemeral, opt);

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
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return NULL;

      ast_t* result = alias_impl(unfolded, keep_ephemeral, opt);

      if(result == unfolded)
      {
        ast_free_unattached(unfolded);
        return type;
      }

      ast_free_unattached(unfolded);
      return result;
    }

    case TK_ARROW:
    {
      AST_GET_CHILDREN(type, left, right);

      // For val, box, and tag viewpoints, K->A is self-aliasing for every
      // instantiation of A, so alias(K->A) = K->A and the arrow is returned
      // unchanged. These viewpoints yield only self-aliasing caps: val yields
      // val, tag, or #share; box yields those plus box; tag yields only tag.
      // Aliasing inside the arrow instead gives K->(A!), an over-conservative
      // result: e.g. for val with A=iso, val->(iso!) = val->tag = tag, but the
      // correct (val->iso)! = val! = val.
      if(arrow_mods_empty(type))
      {
        switch(ast_id(left))
        {
          case TK_VAL:
          case TK_BOX:
          case TK_TAG:
            return type;

          default: {}
        }
      }

      // Aliasing applies to the whole viewpoint: (iso->A)! is the alias of an
      // iso, a tag, where iso->(A!) would still be an iso for a ref A.
      if(viewpoint_arrow_takes_whole_eph(type, opt))
      {
        ast_t* whole = ast_dup(type);
        viewpoint_arrow_apply_eph(whole, keep_ephemeral ?
          CAP_EPH_ALIAS_KEEP_EPH : CAP_EPH_ALIAS, type, opt);

        if(arrow_mods_equal(whole, type))
        {
          ast_free_unattached(whole);
          return type;
        }

        return whole;
      }

      // The left side can't be iso or trn. Aliasing the right side instead is
      // exact for a ref left side, and gives tag where the whole viewpoint's
      // alias would be val for a left side that can be val or box.
      ast_t* aliased_right = alias_impl(right, keep_ephemeral, opt);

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

ast_t* alias(ast_t* type, pass_opt_t* opt)
{
  return alias_impl(type, false, opt);
}

ast_t* alias_keep_ephemeral(ast_t* type, pass_opt_t* opt)
{
  return alias_impl(type, true, opt);
}

// `is_compat_type` on an aliased intersection compares each of its members
// with the other argument, not those members with each other.
bool is_isect_compatible(ast_t* isect, bool allow_ephemeral, pass_opt_t* opt)
{
  for(ast_t* a = ast_child(isect); a != NULL; a = ast_sibling(a))
  {
    if(ast_id(a) == TK_TYPEALIASREF)
    {
      ast_t* unfolded = typealias_unfold(a);

      if(unfolded != NULL)
      {
        bool ok = (ast_id(unfolded) != TK_ISECTTYPE) ||
          is_isect_compatible(unfolded, allow_ephemeral, opt);
        ast_free_unattached(unfolded);

        if(!ok)
          return false;
      }
    }

    for(ast_t* b = ast_sibling(a); b != NULL; b = ast_sibling(b))
    {
      if(!is_compat_type(a, b, allow_ephemeral, opt))
        return false;
    }
  }

  return true;
}

ast_t* apply_modifier(ast_t* type, token_id eph, pass_opt_t* opt)
{
  ast_t* r_type;

  switch(eph)
  {
    case TK_EPHEMERAL:
      r_type = consume_type(type, TK_NONE, true, NULL, opt);
      break;

    case TK_ALIASED:
      r_type = alias(type, opt);
      break;

    default:
      return type;
  }

  // NULL when the modifier can't apply, such as `^` on an incompatible
  // intersection. The type is then used without it.
  if(r_type == NULL)
    return type;

  return r_type;
}

static bool cap_can_be_mutable(token_id cap, token_id eph)
{
  cap_aliasing(&cap, &eph);

  token_id members[6];
  int n = cap_set_members(cap, members);

  for(int i = 0; i < n; i++)
  {
    if(cap_mutable(members[i]))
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
      return true;

    case TK_THISTYPE:
      return viewpoint_this_can_be_ref(opt);

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
      if(cap_series_ends_in_view(type))
      {
        token_id caps[CAP_SPLIT_MAX];
        token_id ephs[CAP_SPLIT_MAX];
        int count = 0;

        if(!viewpoint_possible_caps(type, caps, ephs,
          &count, opt) || (count == 0))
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
  *listed = viewpoint_possible_caps(type, caps, ephs,
    &count, opt) && (count > 0);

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
static ast_t* consume_view_target(ast_t* type, token_id cap, ast_t* pos)
{
  switch(ast_id(type))
  {
    case TK_ARROW:
      return consume_view_target(ast_childidx(type, 1), cap, pos);

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    {
      ast_t* r_type = ast_dup(type);
      token_id eph = type_eph(r_type);

      if(eph == TK_NONE)
        type_set_eph(r_type, TK_EPHEMERAL);

      pony_assert(pos != NULL);
      type_convert(r_type, CAPENTRY_CONSUME, cap, cap, TK_NONE, eph, pos);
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

  if(upper == NULL)
    return false;

  bool ok = is_cap_sub_cap_bound(type_cap(upper), type_eph(upper), cap,
    TK_NONE);
  ast_free_unattached(upper);
  return ok;
}

static ast_t* consume_type_rule(ast_t* type, token_id cap, eph_rule_t rule,
  ast_t* pos, pass_opt_t* opt);

// Consume an arrow without whole-type steps: check it against `rule`, then
// record the consume on the whole arrow when its left side can be iso or trn,
// or on its right side otherwise.
static ast_t* consume_unmodified_arrow(ast_t* type, token_id cap,
  eph_rule_t rule, ast_t* pos, pass_opt_t* opt)
{
  bool allow_ephemeral = (rule == EPH_KEEP);
  AST_GET_CHILDREN(type, left, right);

  bool reject = !allow_ephemeral &&
    viewpoint_left_is_ephemeral_isolated(left, NULL, opt) &&
    (viewpoint_arrow_downgrade(type, opt) != VIEWPOINT_DOWNGRADE_ALWAYS) &&
    type_can_be_mutable(right, opt);

#ifndef PONY_NDEBUG
  // TODO(#7989): remove with AST_FLAG_ARROW_EPH_VAL.
  pony_assert(reject == (!allow_ephemeral &&
    !viewpoint_arrow_eph_val_shadow(type) &&
    viewpoint_left_is_ephemeral_isolated(left, NULL, opt) &&
    type_can_be_mutable(right, opt)));
#endif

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
    else if(rule == EPH_DENY_MAYBE_UNIQUE)
    {
      // Judge the viewpoint by the capabilities it can have; if they
      // can't be listed, judge its right side by EPH_DENY_MAYBE_UNIQUE.
      bool listed;

      if(arrow_maybe_unique_ephemeral(type, &listed, opt))
        return NULL;

      right_rule = listed ? EPH_DENY_UNIQUE : EPH_DENY_MAYBE_UNIQUE;
    }
  }

  bool to_cap = (cap != TK_NONE) && (cap != TK_ALIASED);
  ast_t* r_right = consume_type_rule(right, to_cap ? TK_NONE : cap,
    right_rule, pos, opt);

  if(r_right == NULL)
    return NULL;

  if(viewpoint_arrow_takes_whole_eph(type, opt))
  {
    if(r_right != right)
      ast_free_unattached(r_right);

    ast_t* whole = ast_dup(type);
    viewpoint_arrow_apply_eph(whole,
      (cap == TK_ALIASED) ? CAP_EPH_UNALIAS : CAP_EPH_CONSUME,
      (pos != NULL) ? pos : type, opt);
    return whole;
  }

  return ast_from_arrow(type, left, r_right);
}

static ast_t* consume_type_rule(ast_t* type, token_id cap, eph_rule_t rule,
  ast_t* pos, pass_opt_t* opt)
{
  bool allow_ephemeral = (rule == EPH_KEEP);

  switch(ast_id(type))
  {
    case TK_DONTCARETYPE:
      return type;

    case TK_ISECTTYPE:
    {
      if(!is_isect_compatible(type, allow_ephemeral, opt))
        return NULL;
    }
    // fall-through
    case TK_UNIONTYPE:
    case TK_TUPLETYPE:
    {
      // Consume each element.
      ast_t* r_type = ast_from(type, ast_id(type));
      ast_t* child = ast_child(type);

      while(child != NULL)
      {
        ast_t* r_right = consume_type_rule(child, cap, rule, pos, opt);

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
      return consume_single(type, cap, rule, pos);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return NULL;

      ast_t* result = consume_type_rule(unfolded, cap, rule, pos, opt);

      if(result != unfolded)
        ast_free_unattached(unfolded);

      return result;
    }

    case TK_ARROW:
    {
      ast_t* right = ast_childidx(type, 1);
      bool to_cap = (cap != TK_NONE) && (cap != TK_ALIASED);
      ast_t* consumed = NULL;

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
        consumed = consume_unmodified_arrow(type, cap, rule, pos, opt);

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
      return consume_view_target(right, cap, pos);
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

ast_t* consume_type(ast_t* type, token_id cap, bool allow_ephemeral,
  ast_t* pos, pass_opt_t* opt)
{
  return consume_type_rule(type, cap,
    allow_ephemeral ? EPH_KEEP : EPH_DENY_UNIQUE, pos, opt);
}

ast_t* consume_binding_type(ast_t* type, pass_opt_t* opt)
{
  return consume_type_rule(type, TK_NONE, EPH_DENY_MAYBE_UNIQUE, NULL, opt);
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

static ast_t* recover_type_inner(ast_t* type, token_id cap, ast_t* pos,
  pass_opt_t* opt, recovery_t* tuple_elem_recover);

static ast_t* recover_complex(ast_t* type, token_id cap, ast_t* pos,
  pass_opt_t* opt, recovery_t* tuple_elem_recover)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      break;

    default:
      pony_assert(false);
      break;
  }

  // recover each element
  ast_t* r_type = ast_from(type, ast_id(type));
  ast_t* child = ast_child(type);

  while(child != NULL)
  {
    ast_t* r_right = recover_type_inner(child, cap, pos, opt,
      tuple_elem_recover);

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

static ast_t* recover_type_inner(ast_t* type, token_id cap, ast_t* pos,
  pass_opt_t* opt, recovery_t* tuple_elem_recover)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      return recover_complex(type, cap, pos, opt, tuple_elem_recover);

    case TK_TUPLETYPE:
    {
      if(tuple_elem_recover)
        return recover_complex(type, cap, pos, opt, tuple_elem_recover);

      recovery_t elem_recover = RECOVERY_NONE;
      return recover_complex(type, cap, pos, opt, &elem_recover);
    }

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
      return recover_single(type, cap, tuple_elem_recover, pos);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return NULL;

      ast_t* result = recover_type_inner(unfolded, cap, pos, opt,
        tuple_elem_recover);

      if(result != unfolded)
        ast_free_unattached(unfolded);

      return result;
    }

    case TK_ARROW:
    {
      AST_GET_CHILDREN(type, left, right);

      // An arrow with whole-type steps can't be recovered by recovering its
      // right side, which the steps don't apply to. It is recovered as its
      // target with the least upper bound of the capabilities it can have, so
      // the tuple recover rule treats this element as that capability.
      if(!arrow_mods_empty(type))
      {
        ast_t* bound = viewpoint_arrow_lub_target(type, CAPENTRY_NEED,
          (pos != NULL) ? pos : type, opt);

        if(bound == NULL)
          return NULL;

        ast_t* r_bound = recover_type_inner(bound, cap, pos, opt,
          tuple_elem_recover);

        if(r_bound != bound)
          ast_free_unattached(bound);

        // When the bound recovers, a sendable arrow under a bare or iso
        // recover stays as it is: a tag can't become an iso.
        if((r_bound != NULL) && ((cap == TK_NONE) || (cap == TK_ISO)) &&
          sendable(type, opt))
        {
          ast_free_unattached(r_bound);
          return ast_dup(type);
        }

        return r_bound;
      }

      // The value's capability is what the viewpoint gives, not the right
      // side's, so the value can only be recovered if the viewpoint's upper
      // bound can be.
      ast_t* upper = viewpoint_upper(type, opt);

      if(upper == NULL)
        return NULL;

      // Only the bound's capability matters here.
      type_normalize_caps(upper);
      recovery_t state = (tuple_elem_recover != NULL) ?
        *tuple_elem_recover : RECOVERY_NONE;
      ast_t* r_upper = recover_type_inner(upper, cap, pos, opt,
        (tuple_elem_recover != NULL) ? &state : NULL);

      if(r_upper == NULL)
      {
        ast_free_unattached(upper);
        return NULL;
      }

      token_id right_cap = cap;

      // Bare `recover` on `box->(A: String ref)` recovers the upper bound to
      // `val`; recursing with `TK_NONE` would recover the right side to `iso^`
      // (`box->iso^` = `tag`).
      if((cap == TK_NONE) &&
        ((ast_id(r_upper) == TK_NOMINAL) ||
          (ast_id(r_upper) == TK_TYPEPARAMREF)) &&
        (type_cap(r_upper) == TK_VAL))
      {
        right_cap = TK_VAL;
      }

      if(r_upper != upper)
        ast_free_unattached(r_upper);

      ast_free_unattached(upper);

      // A sendable arrow (`iso`, `iso^`, `val`, `tag`) is unchanged under bare
      // `recover` or `recover iso` (for `recover iso`, `val` and `tag` fail
      // the `r_upper` check above). Recursing into `right` would recover the
      // unadapted right side (turning `iso->(box->A #read)` into `val` or
      // `iso->A ref` into `iso^`).
      if(((cap == TK_NONE) || (cap == TK_ISO)) && sendable(type, opt))
        return ast_dup(type);

      // A sendable viewpoint, such as val->T, is safe beside a lifted element,
      // whatever its right side is.
      recovery_t scratch = RECOVERY_NONE;
      recovery_t* right_recover = tuple_elem_recover;

      if((right_recover != NULL) && sendable(type, opt))
        right_recover = &scratch;

      ast_t* r_right = recover_type_inner(right, right_cap, pos, opt,
        right_recover);

      if(r_right == NULL)
        return NULL;

      return ast_from_arrow(type, left, r_right);
    }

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

ast_t* recover_type(ast_t* type, token_id cap, ast_t* pos, pass_opt_t* opt)
{
  return recover_type_inner(type, cap, pos, opt, NULL);
}

static ast_t* alias_twice(ast_t* type, pass_opt_t* opt)
{
  ast_t* once = alias(type, opt);
  ast_t* twice = alias(once, opt);

  if((once != type) && (twice != once))
    ast_free_unattached(once);

  return (twice == type) ? ast_dup(twice) : twice;
}

typedef enum
{
  // The chain keeps the receiver's type. An arrow without whole-type steps
  // chains its right side.
  CHAIN_KEEP,

  // The chain gives the receiver aliased twice.
  CHAIN_ALIAS_TWICE,

  // The chain gives the receiver with the method's receiver capability.
  CHAIN_CONVERT
} chain_rule_t;

// What a chain through a `fun_cap` method gives, from the capabilities the
// receiver can have. Only an iso^ or trn^ receiver can lose its type, and a
// box method keeps a trn^.
static chain_rule_t chain_rule(const token_id* caps, const token_id* ephs,
  int count, token_id fun_cap)
{
  bool has_eph_iso = false;
  bool has_eph_trn = false;

  for(int i = 0; i < count; i++)
  {
    token_id c = caps[i];
    token_id e = ephs[i];
    cap_aliasing(&c, &e);

    if(e == TK_EPHEMERAL)
    {
      if(c == TK_ISO)
        has_eph_iso = true;
      else if(c == TK_TRN)
        has_eph_trn = true;
    }
  }

  if(!has_eph_iso && !(has_eph_trn && (fun_cap != TK_BOX)))
    return CHAIN_KEEP;

  if((has_eph_iso && (fun_cap == TK_ISO)) ||
    (has_eph_trn && (fun_cap == TK_TRN)))
    return CHAIN_ALIAS_TWICE;

  return CHAIN_CONVERT;
}

// `type`, a nominal type or type parameter, with the capability of the method
// a chain went through.
static ast_t* chain_convert(ast_t* type, token_id fun_cap, ast_t* pos)
{
  ast_t* c_type = ast_dup(type);
  type_convert(c_type, CAPENTRY_CHAIN, fun_cap, fun_cap, TK_FALSE,
    type_eph(c_type), pos);
  type_set_eph(c_type, TK_NONE);
  return c_type;
}

// Chain on an arrow, by the capabilities the arrow can have (chain_rule). An
// arrow that keeps its type, or whose capabilities can't be listed, chains its
// right side when it has no whole-type steps. An arrow with steps keeps its
// type, or becomes the target with the method's receiver capability when its
// capabilities can't be listed.
static ast_t* chain_arrow(ast_t* type, token_id fun_cap, bool keep_unique,
  ast_t* pos, pass_opt_t* opt)
{
  if(keep_unique || (fun_cap == TK_TAG))
    return ast_dup(type);

  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;
  bool listed = viewpoint_possible_caps(type, caps, ephs, &count, opt) &&
    (count > 0);
  chain_rule_t rule = CHAIN_CONVERT;

  if(listed)
    rule = chain_rule(caps, ephs, count, fun_cap);
  else if(arrow_mods_empty(type))
    rule = CHAIN_KEEP;

  switch(rule)
  {
    case CHAIN_KEEP:
    {
      if(!arrow_mods_empty(type))
        return ast_dup(type);

      AST_GET_CHILDREN(type, left, right);
      ast_t* c_right = chain_type(right, fun_cap, keep_unique, pos, opt);
      return ast_from_arrow(type, left, c_right);
    }

    case CHAIN_ALIAS_TWICE:
      return alias_twice(type, opt);

    case CHAIN_CONVERT:
    {
      // A viewpoint over a union, an intersection, a tuple or a type alias is
      // distributed over it before it is the type of a value.
      ast_t* target = viewpoint_arrow_target(type);
      pony_assert(target != NULL);
      return chain_convert(target, fun_cap, pos);
    }
  }

  pony_assert(0);
  return NULL;
}

ast_t* chain_type(ast_t* type, token_id fun_cap, bool keep_unique,
  ast_t* pos, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    {
      ast_t* c_type = ast_from(type, ast_id(type));
      ast_t* child = ast_child(type);

      while(child != NULL)
      {
        ast_append(c_type, chain_type(child, fun_cap, keep_unique, pos, opt));
        child = ast_sibling(child);
      }

      return c_type;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return NULL;

      ast_t* result = chain_type(unfolded, fun_cap, keep_unique, pos, opt);

      if(result != unfolded)
        ast_free_unattached(unfolded);

      return result;
    }

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    {
      if(cap_series_ends_in_view(type) && !keep_unique && (fun_cap != TK_TAG))
      {
        token_id caps[CAP_SPLIT_MAX];
        token_id ephs[CAP_SPLIT_MAX];
        int count = 0;

        if(cap_series_possible_caps(type, caps, ephs, &count, false) &&
          (count > 0))
        {
          switch(chain_rule(caps, ephs, count, fun_cap))
          {
            case CHAIN_KEEP:
              break;

            case CHAIN_ALIAS_TWICE:
              return alias_twice(type, opt);

            case CHAIN_CONVERT:
              return chain_convert(type, fun_cap, pos);
          }
        }
      }

      switch(type_cap(type))
      {
        case TK_REF:
        case TK_VAL:
        case TK_BOX:
        case TK_TAG:
        case TK_CAP_READ:
        case TK_CAP_SHARE:
        case TK_CAP_ALIAS:
          // If the receiver type aliases as itself, it stays the same after
          // chaining.
          return ast_dup(type);

        case TK_CAP_ANY:
          // If the receiver is #any, the call is on a tag method and we can
          // chain as #any.
          pony_assert(fun_cap == TK_TAG);
          return ast_dup(type);

        default: {}
      }

      // A chain gives back its receiver. A receiver that isn't ephemeral
      // wasn't consumed, so the expression already had its type, and an
      // aliased receiver aliases as itself.
      if(type_eph(type) != TK_EPHEMERAL)
        return ast_dup(type);

      pony_assert(type_eph(type) == TK_EPHEMERAL);

      if(keep_unique)
        return ast_dup(type);

      switch(type_cap(type))
      {
        case TK_ISO:
        case TK_CAP_SEND:
          switch(fun_cap)
          {
            case TK_TAG:
              return ast_dup(type);

            case TK_ISO:
              return alias_twice(type, opt);

            default: {}
          }
          break;

        case TK_TRN:
          switch(fun_cap)
          {
            case TK_TAG:
            case TK_BOX:
              return ast_dup(type);

            case TK_TRN:
              return alias_twice(type, opt);

            default: {}
          }
          break;

        default:
          pony_assert(false);
          return NULL;
      }

      return chain_convert(type, fun_cap, pos);
    }

    case TK_ARROW:
      return chain_arrow(type, fun_cap, keep_unique, pos, opt);

    case TK_FUNTYPE:
    case TK_INFERTYPE:
    case TK_ERRORTYPE:
      return type;

    default: {}
  }

  pony_assert(0);
  return NULL;
}

bool sendable(ast_t* type, pass_opt_t* opt)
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
        if(!sendable(child, opt))
          return false;

        child = ast_sibling(child);
      }

      return true;
    }

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
      if(!cap_series_ends_in_view(type))
        return cap_sendable(type_cap(type));
      /* fall through */

    case TK_ARROW:
    {
      // Every capability the viewpoint can give has to be sendable. The upper
      // bound isn't enough: box->(A #any) upper-bounds to tag, but is A box
      // when A is ref.
      token_id caps[CAP_SPLIT_MAX];
      token_id ephs[CAP_SPLIT_MAX];
      int count = 0;

      if(!viewpoint_possible_caps(type, caps, ephs,
        &count, opt) || (count == 0))
        return false;

      for(int i = 0; i < count; i++)
      {
        if(!cap_sendable(caps[i]))
          return false;
      }

      return true;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return false;

      bool ok = sendable(unfolded, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_FUNTYPE:
    case TK_INFERTYPE:
    case TK_ERRORTYPE:
      return false;

    default: {}
  }

  pony_assert(0);
  return false;
}

