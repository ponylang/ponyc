#include "typeparam.h"
#include "assemble.h"
#include "cap.h"
#include "subtype.h"
#include "matchtype.h"
#include "typealias.h"
#include "reify.h"
#include "../ast/astbuild.h"
#include "../ast/token.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <string.h>

static token_id cap_union_constraint(token_id a, token_id b)
{
  // Decide a capability for a type parameter that is constrained by a union.
  if(a == b)
    return a;

  // If one side is empty (TK_NONE), return the other side.
  // Empty is the identity element for union.
  if(a == TK_NONE)
    return b;

  if(b == TK_NONE)
    return a;

  // Return the smallest cap-set that contains both a and b. The reachable
  // cap-sets and their members are:
  //   #read  = ref | val | box
  //   #send  = iso | val | tag
  //   #share = val | tag                 (a subset of both #send and #alias)
  //   #alias = ref | val | box | tag     (a superset of #read and #share)
  //   #any   = everything
  // The result falls through to #any when no narrower set contains both. The
  // function is applied as a left fold over a union's members, so the table
  // must handle a previous union's result as `a`.
  switch(a)
  {
    case TK_ISO:
      switch(b)
      {
        case TK_VAL:
        case TK_TAG:
        case TK_CAP_SEND:
        case TK_CAP_SHARE:
          return TK_CAP_SEND;

        default: {}
      }
      break;

    case TK_REF:
      switch(b)
      {
        case TK_VAL:
        case TK_BOX:
        case TK_CAP_READ:
          return TK_CAP_READ;

        case TK_TAG:
        case TK_CAP_SHARE:
        case TK_CAP_ALIAS:
          return TK_CAP_ALIAS;

        default: {}
      }
      break;

    case TK_VAL:
      switch(b)
      {
        case TK_REF:
        case TK_BOX:
        case TK_CAP_READ:
          return TK_CAP_READ;

        case TK_TAG:
        case TK_CAP_SHARE:
          return TK_CAP_SHARE;

        case TK_ISO:
        case TK_CAP_SEND:
          return TK_CAP_SEND;

        case TK_CAP_ALIAS:
          return TK_CAP_ALIAS;

        default: {}
      }
      break;

    case TK_BOX:
      switch(b)
      {
        case TK_REF:
        case TK_VAL:
        case TK_CAP_READ:
          return TK_CAP_READ;

        case TK_TAG:
        case TK_CAP_SHARE:
        case TK_CAP_ALIAS:
          return TK_CAP_ALIAS;

        default: {}
      }
      break;

    case TK_TAG:
      switch(b)
      {
        case TK_VAL:
        case TK_CAP_SHARE:
          return TK_CAP_SHARE;

        case TK_ISO:
        case TK_CAP_SEND:
          return TK_CAP_SEND;

        case TK_REF:
        case TK_BOX:
        case TK_CAP_READ:
        case TK_CAP_ALIAS:
          return TK_CAP_ALIAS;

        default: {}
      }
      break;

    case TK_CAP_READ:
      switch(b)
      {
        case TK_REF:
        case TK_VAL:
        case TK_BOX:
          return TK_CAP_READ;

        case TK_TAG:
        case TK_CAP_SHARE:
        case TK_CAP_ALIAS:
          return TK_CAP_ALIAS;

        default: {}
      }
      break;

    case TK_CAP_SEND:
      switch(b)
      {
        case TK_ISO:
        case TK_VAL:
        case TK_TAG:
        case TK_CAP_SHARE:
          return TK_CAP_SEND;

        default: {}
      }
      break;

    case TK_CAP_SHARE:
      switch(b)
      {
        case TK_VAL:
        case TK_TAG:
          return TK_CAP_SHARE;

        case TK_ISO:
        case TK_CAP_SEND:
          return TK_CAP_SEND;

        case TK_REF:
        case TK_BOX:
        case TK_CAP_READ:
        case TK_CAP_ALIAS:
          return TK_CAP_ALIAS;

        default: {}
      }
      break;

    case TK_CAP_ALIAS:
      switch(b)
      {
        case TK_REF:
        case TK_VAL:
        case TK_BOX:
        case TK_TAG:
        case TK_CAP_READ:
        case TK_CAP_SHARE:
          return TK_CAP_ALIAS;

        default: {}
      }
      break;

    default: {}
  }

  return TK_CAP_ANY;
}

static token_id cap_isect_constraint(token_id a, token_id b)
{
  // Decide a capability for a type parameter that is constrained by an isect.
  if(a == b)
    return a;

  // If one side is #any, always use the other side.
  if(a == TK_CAP_ANY)
    return b;

  if(b == TK_CAP_ANY)
    return a;

  // If one side is empty (TK_NONE), the intersection stays empty.
  if(a == TK_NONE || b == TK_NONE)
    return TK_NONE;

  // If we're in a set, extract us from the set. Otherwise, return TK_NONE
  // (empty intersection — no capability is in both sets).
  switch(a)
  {
    case TK_ISO:
      switch(b)
      {
        case TK_TAG:
        case TK_CAP_SEND:
          return TK_ISO;

        default: {}
      }
      break;

    case TK_TRN:
      switch(b)
      {
        case TK_BOX:
        case TK_TAG:
          return TK_TRN;

        default: {}
      }
      break;

    case TK_REF:
      switch(b)
      {
        case TK_BOX:
        case TK_TAG:
        case TK_CAP_READ:
        case TK_CAP_ALIAS:
          return TK_REF;

        default: {}
      }
      break;

    case TK_VAL:
      switch(b)
      {
        case TK_BOX:
        case TK_TAG:
        case TK_CAP_READ:
        case TK_CAP_SEND:
        case TK_CAP_SHARE:
        case TK_CAP_ALIAS:
          return TK_VAL;

        default: {}
      }
      break;

    case TK_BOX:
      switch(b)
      {
        case TK_TRN:
        case TK_REF:
        case TK_VAL:
          return b;

        case TK_TAG:
        case TK_CAP_READ:
        case TK_CAP_ALIAS:
          return TK_BOX;

        default: {}
      }
      break;

    case TK_TAG:
      switch(b)
      {
        case TK_ISO:
        case TK_TRN:
        case TK_REF:
        case TK_VAL:
        case TK_BOX:
          return b;

        case TK_CAP_READ:
          return TK_CAP_READ;

        case TK_CAP_SEND:
          return TK_CAP_SEND;

        case TK_CAP_SHARE:
          return TK_CAP_SHARE;

        case TK_CAP_ALIAS:
          return TK_CAP_ALIAS;

        default: {}
      }
      break;

    case TK_CAP_READ:
      switch(b)
      {
        case TK_REF:
        case TK_VAL:
        case TK_BOX:
          return b;

        case TK_TAG:
        case TK_CAP_ALIAS:
          return TK_CAP_READ;

        case TK_CAP_SEND:
        case TK_CAP_SHARE:
          return TK_VAL;

        default: {}
      }
      break;

    case TK_CAP_SEND:
      switch(b)
      {
        case TK_ISO:
        case TK_VAL:
          return b;

        case TK_TAG:
          return TK_CAP_SEND;

        case TK_CAP_READ:
          return TK_VAL;

        case TK_CAP_SHARE:
        case TK_CAP_ALIAS:
          return TK_CAP_SHARE;

        default: {}
      }
      break;

    case TK_CAP_SHARE:
      switch(b)
      {
        case TK_VAL:
          return b;

        case TK_TAG:
          return TK_CAP_SHARE;

        case TK_CAP_READ:
          return TK_VAL;

        case TK_CAP_SEND:
        case TK_CAP_ALIAS:
          return TK_CAP_SHARE;

        default: {}
      }
      break;

    case TK_CAP_ALIAS:
      switch(b)
      {
        case TK_REF:
        case TK_VAL:
        case TK_BOX:
          return b;

        case TK_TAG:
          return TK_CAP_ALIAS;

        case TK_CAP_READ:
          return TK_CAP_READ;

        case TK_CAP_SEND:
        case TK_CAP_SHARE:
          return TK_CAP_SHARE;

        default: {}
      }
      break;

    default: {}
  }

  return TK_NONE;
}

static token_id cap_from_constraint_walk(ast_t* type, alias_memo_t* memo)
{
  if(type == NULL)
    return TK_CAP_ANY;

  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    {
      ast_t* child = ast_child(type);
      token_id cap = cap_from_constraint_walk(child, memo);
      child = ast_sibling(child);

      while(child != NULL)
      {
        cap = cap_union_constraint(cap, cap_from_constraint_walk(child, memo));
        child = ast_sibling(child);
      }

      return cap;
    }

    case TK_ISECTTYPE:
    {
      ast_t* child = ast_child(type);
      token_id cap = cap_from_constraint_walk(child, memo);
      child = ast_sibling(child);

      while(child != NULL)
      {
        cap = cap_isect_constraint(cap, cap_from_constraint_walk(child, memo));
        child = ast_sibling(child);
      }

      return cap;
    }

    case TK_TYPEPARAMREF:
    case TK_NOMINAL:
      return cap_single(type);

    case TK_TYPEALIASREF:
    {
      // The result for an alias reference depends only on the reference.
      const void* known;

      if(alias_memo_get(memo, type, &known))
        return (token_id)(uintptr_t)known;

      ast_t* unfolded = typealias_unfold(type);
      token_id result = TK_NONE;

      if(unfolded != NULL)
      {
        result = cap_from_constraint_walk(unfolded, memo);
        ast_free_unattached(unfolded);
      }

      alias_memo_put(memo, type, (const void*)(uintptr_t)result);
      return result;
    }

    case TK_TUPLETYPE:
      // Tuples can't be used as constraints. Return a placeholder cap and let
      // the constraint_contains check in the flatten pass report the error.
      return TK_CAP_ANY;

    default: {}
  }

  // Tuples and arrows can't be used as constraints.
  pony_assert(0);
  return TK_NONE;
}

static token_id cap_from_constraint(ast_t* type)
{
  alias_memo_t* memo = alias_memo_create();
  token_id cap = cap_from_constraint_walk(type, memo);
  alias_memo_free(memo);
  return cap;
}

// Whether every capability `cap` can stand for is one `set` can stand for.
static bool cap_within(token_id cap, token_id set)
{
  token_id caps[6];
  int count = cap_set_members(cap, caps);

  for(int i = 0; i < count; i++)
  {
    token_id members[6];
    int m_count = cap_set_members(set, members);
    bool found = false;

    for(int j = 0; j < m_count; j++)
    {
      if(members[j] == caps[i])
      {
        found = true;
        break;
      }
    }

    if(!found)
      return false;
  }

  return true;
}

static void combine_member_eph(ast_t* type, token_id teph)
{
  switch(type_eph(type))
  {
    case TK_EPHEMERAL:
      if(teph == TK_ALIASED)
        type_set_eph(type, TK_NONE);
      break;

    case TK_NONE:
      type_set_eph(type, teph);
      break;

    case TK_ALIASED:
      if(teph == TK_EPHEMERAL)
        type_set_eph(type, TK_NONE);
      break;

    default: {}
  }
}

static bool apply_cap_to_single(ast_t* type, token_id tcap, token_id teph)
{
  // A concrete member's identity is its capability after its recorded
  // changes, such as the capability an alias in a constraint gives it. Narrow
  // it from that capability, as if it had been written there.
  if((ast_id(type) == TK_NOMINAL) && !cap_series_empty(type))
  {
    token_id replayed = type_cap(type);
    type_clear_changes(type);
    type_set_start_cap(type, replayed);
  }

  // A type parameter member with recorded changes came from a type argument.
  // Keep or drop it by the capability its changes give. Only its
  // ephemerality is combined.
  if(!cap_series_empty(type))
  {
    if(!cap_within(type_cap(type), tcap))
      return false;

    combine_member_eph(type, teph);
    return true;
  }

  token_id cap = type_start_cap(type);
  token_id eph = type_eph(type);

  // Return false if the tcap is not a possible reification of the cap.
  switch(cap)
  {
    case TK_CAP_SEND:
      switch(tcap)
      {
        case TK_ISO:
        case TK_VAL:
        case TK_TAG:
        case TK_CAP_SEND:
        case TK_CAP_SHARE:
          break;

        default:
          return false;
      }
      break;

    case TK_CAP_SHARE:
      switch(tcap)
      {
        case TK_VAL:
        case TK_TAG:
        case TK_CAP_SHARE:
          break;

        default:
          return false;
      }
      break;

    case TK_CAP_READ:
      switch(tcap)
      {
        case TK_REF:
        case TK_VAL:
        case TK_BOX:
        case TK_CAP_READ:
          break;

        default:
          return false;
      }
      break;

    case TK_CAP_ALIAS:
      switch(tcap)
      {
        case TK_REF:
        case TK_VAL:
        case TK_BOX:
        case TK_TAG:
        case TK_CAP_SHARE:
        case TK_CAP_READ:
        case TK_CAP_ALIAS:
          break;

        default:
          return false;
      }
      break;

    case TK_CAP_ANY:
      break;

    default:
    {
      // When tcap is a generic cap, keep members whose concrete cap is a
      // valid reification. Return early to preserve the concrete cap rather
      // than overwriting it with the generic at ast_setid below.
      switch(tcap)
      {
        case TK_CAP_READ:
          switch(cap)
          {
            case TK_REF: case TK_VAL: case TK_BOX: return true;
            default: return false;
          }

        case TK_CAP_SEND:
          switch(cap)
          {
            case TK_ISO: case TK_VAL: case TK_TAG: return true;
            default: return false;
          }

        case TK_CAP_SHARE:
          switch(cap)
          {
            case TK_VAL: case TK_TAG: return true;
            default: return false;
          }

        case TK_CAP_ALIAS:
          switch(cap)
          {
            case TK_REF: case TK_VAL: case TK_BOX: case TK_TAG:
              return true;
            default: return false;
          }

        case TK_CAP_ANY:
          return true;

        default:
          if(cap != tcap)
            return false;
          break;
      }
      break;
    }
  }

  // Set the capability.
  type_set_start_cap(type, tcap);

  // Apply the ephemerality.
  pony_assert((eph == TK_EPHEMERAL) || (eph == TK_NONE) ||
    (eph == TK_ALIASED));
  combine_member_eph(type, teph);
  return true;
}

static bool apply_cap(ast_t* type, token_id tcap, token_id teph)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      ast_t* child = ast_child(type);

      while(child != NULL)
      {
        ast_t* next = ast_sibling(child);

        if(!apply_cap(child, tcap, teph))
          ast_remove(child);

        child = next;
      }

      return ast_childcount(type) > 0;
    }

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
      return apply_cap_to_single(type, tcap, teph);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return false;

      bool ok = apply_cap(unfolded, tcap, teph);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_TUPLETYPE:
      // Tuples can't be used as constraints. Return false and let the
      // constraint_contains check in the flatten pass report the error.
      return false;

    default: {}
  }

  pony_assert(0);
  return false;
}

static token_id combine_ephemerals(token_id a, token_id b)
{
  if(a == TK_NONE)
    return b;

  if(b == TK_NONE)
    return a;

  if(a == b)
    return a;

  // TK_EPHEMERAL + TK_ALIASED cancel out (and vice versa).
  return TK_NONE;
}

static ast_t* typeparam_constraint_with_eph(ast_t* typeparamref,
  token_id* chain_eph)
{
  pony_assert(ast_id(typeparamref) == TK_TYPEPARAMREF);
  ast_t* def = (ast_t*)ast_data(typeparamref);
  ast_t* constraint = ast_childidx(def, 1);
  token_id accumulated_eph = TK_NONE;
  astlist_t* def_list = astlist_push(NULL, def);

  // A constraint that is a type parameter with recorded changes came from a
  // type argument. Its bounds come from its own changes, so the walk stops
  // there.
  while((ast_id(constraint) == TK_TYPEPARAMREF) &&
    cap_series_empty(constraint))
  {
    ast_t* constraint_def = (ast_t*)ast_data(constraint);

    if(astlist_find(def_list, constraint_def))
    {
      constraint = NULL;
      break;
    }

    // When a constraint is written as Y!, the ! must be applied to the
    // terminal constraint's capability.
    ast_t* c_eph = ast_childidx(constraint, 2);
    accumulated_eph = combine_ephemerals(accumulated_eph, ast_id(c_eph));

    def_list = astlist_push(def_list, constraint_def);
    constraint = ast_childidx(constraint_def, 1);
  }

  astlist_free(def_list);

  if(chain_eph != NULL)
    *chain_eph = accumulated_eph;

  return constraint;
}

static ast_t* constraint_cap(ast_t* typeparamref)
{
  token_id chain_eph = TK_NONE;
  ast_t* constraint = typeparam_constraint_with_eph(typeparamref, &chain_eph);

  if(constraint == NULL)
    return NULL;

  token_id tcap = type_start_cap(typeparamref);
  token_id teph = combine_ephemerals(type_eph(typeparamref), chain_eph);

  ast_t* r_constraint;

  // Unfold type aliases so apply_cap can distribute into compound types.
  if(ast_id(constraint) == TK_TYPEALIASREF)
    r_constraint = typealias_unfold(constraint);
  else
    r_constraint = ast_dup(constraint);

  if(r_constraint == NULL)
    return NULL;

  if(!apply_cap(r_constraint, tcap, teph))
  {
    ast_free_unattached(r_constraint);
    return NULL;
  }

  // The constraint, filtered by what is known about the type argument, then
  // changed as the value was changed.
  if(!cap_series_empty(typeparamref))
  {
    ast_t* converted = typeparam_apply_series(r_constraint, typeparamref);
    ast_free_unattached(r_constraint);
    r_constraint = converted;
  }

  return r_constraint;
}

ast_t* typeparam_apply_series(ast_t* type, ast_t* from)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    {
      ast_t* r_type = ast_from(type, ast_id(type));

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
        ast_append(r_type, typeparam_apply_series(child, from));

      return r_type;
    }

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    {
      ast_t* r_type = ast_dup(type);
      cap_series_append(r_type, from);

      if(!cap_series_ends_in_view(from))
        return r_type;

      // When the last change is a view, each member gets the ephemerality
      // that the view gives for its own capability.
      token_id start = type_start_cap(r_type);
      token_id r_cap;
      token_id r_eph;

      if(cap_series_replay(r_type, start, type_eph(type), &r_cap, &r_eph))
      {
        type_set_eph(r_type, r_eph);
        return r_type;
      }

      // A view recorded on a capability set can give no result from this
      // member's capability, such as #read viewing trn. Then the member is
      // each capability that a member of the viewing set gives it.
      token_id caps[CAP_SPLIT_MAX];
      token_id ephs[CAP_SPLIT_MAX];
      int count = 0;

      if((start == TK_NONE) ||
        !cap_series_replay_split(r_type, start, type_eph(type), caps, ephs,
          &count))
        return r_type;

      ast_t* u_type = ast_from(type, TK_UNIONTYPE);

      for(int i = 0; i < count; i++)
      {
        ast_t* member = ast_dup(type);
        type_clear_changes(member);
        type_set_start_cap(member, caps[i]);
        type_set_eph(member, ephs[i]);
        ast_append(u_type, member);
      }

      ast_free_unattached(r_type);

      if(count == 1)
      {
        ast_t* only = ast_pop(u_type);
        ast_free_unattached(u_type);
        return only;
      }

      return u_type;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return ast_dup(type);

      ast_t* r_type = typeparam_apply_series(unfolded, from);
      ast_free_unattached(unfolded);
      return r_type;
    }

    case TK_ARROW:
    {
      // A conversion gives a fixed capability, so after one the viewpoint no
      // longer matters. Views alone apply on top of the viewpoint.
      AST_GET_CHILDREN(type, left, right);

      if(cap_series_has_conversion(from))
        return typeparam_apply_series(right, from);

      ast_t* r_type = ast_from(type, TK_ARROW);
      ast_append(r_type, ast_dup(left));
      ast_append(r_type, typeparam_apply_series(right, from));
      return r_type;
    }

    default: {}
  }

  return ast_dup(type);
}

ast_t* typeparam_constraint(ast_t* typeparamref)
{
  return typeparam_constraint_with_eph(typeparamref, NULL);
}

ast_t* typeparam_root(ast_t* def)
{
  while((def != NULL) && (ast_data(def) != NULL) &&
    ((ast_t*)ast_data(def) != def))
    def = (ast_t*)ast_data(def);

  return def;
}

ast_t* typeparam_narrowing_store(ast_t* ast)
{
  switch(ast_id(ast))
  {
    case TK_IFTYPE: return ast_childidx(ast, 3);
    case TK_IFTYPEGUARD: return ast_childidx(ast, 2);
    default: return NULL;
  }
}

ast_t* typeparam_origin(ast_t* def)
{
  if((def == NULL) || (ast_id(def) != TK_TYPEPARAM))
    return NULL;

  ast_t* store = ast_parent(def);
  ast_t* owner = (store != NULL) ? ast_parent(store) : NULL;

  if((owner == NULL) || (typeparam_narrowing_store(owner) != store))
    return NULL;

  return owner;
}

ast_t* typeparam_upper(ast_t* typeparamref)
{
  pony_assert(ast_id(typeparamref) == TK_TYPEPARAMREF);
  return constraint_cap(typeparamref);
}

ast_t* typeparam_lower(ast_t* typeparamref)
{
  pony_assert(ast_id(typeparamref) == TK_TYPEPARAMREF);
  ast_t* constraint = typeparam_constraint(typeparamref);

  // A constraint must be a final type (primitive, struct, class, actor) in
  // order to have a lower bound.
  if(!is_known(constraint))
    return NULL;

  return constraint_cap(typeparamref);
}

void typeparam_set_cap(ast_t* typeparamref)
{
  pony_assert(ast_id(typeparamref) == TK_TYPEPARAMREF);
  token_id chain_eph = TK_NONE;
  ast_t* constraint = typeparam_constraint_with_eph(typeparamref, &chain_eph);
  token_id tcap = cap_from_constraint(constraint);

  // When a constraint is written as Y! (aliased), the effective capability
  // must reflect that aliasing — e.g. iso aliased becomes tag.
  cap_aliasing(&tcap, &chain_eph);

  type_set_start_cap(typeparamref, tcap);
}

bool typeparam_narrow(ast_t* type, ast_t* typeparam_store)
{
  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(type);
    ast_t* root = typeparam_root(def);

    ast_t* tp = ast_child(typeparam_store);
    while(tp != NULL)
    {
      if(typeparam_root(tp) == root)
      {
        ast_setdata(type, tp);
        typeparam_set_cap(type);
        return true;
      }
      tp = ast_sibling(tp);
    }
    return false;
  }

  bool changed = false;
  ast_t* child = ast_child(type);
  while(child != NULL)
  {
    if(typeparam_narrow(child, typeparam_store))
      changed = true;
    child = ast_sibling(child);
  }
  return changed;
}

static bool is_method(ast_t* ast)
{
  token_id id = ast_id(ast);
  return (id == TK_FUN) || (id == TK_BE) || (id == TK_NEW);
}

// The first narrowing of `root` in an iftype's or guard's store, or NULL.
static ast_t* narrowing_of(ast_t* owner, ast_t* root)
{
  ast_t* store = typeparam_narrowing_store(owner);

  for(ast_t* n = (store != NULL) ? ast_child(store) : NULL; n != NULL;
    n = ast_sibling(n))
  {
    if(typeparam_root(n) == root)
      return n;
  }

  return NULL;
}

// The last narrowing of `root` that a method guard's clauses make before
// `stop`, a clause of that guard, or in all of them if `stop` is NULL. An
// `or` guard keeps its one narrowing on its first clause.
static ast_t* guard_narrowing_of(ast_t* guard, ast_t* root, ast_t* stop)
{
  switch(ast_id(guard))
  {
    case TK_IFTYPEGUARD:
      return (guard == stop) ? NULL : narrowing_of(guard, root);

    case TK_IFTYPEGUARD_AND:
    {
      ast_t* found = NULL;

      for(ast_t* clause = ast_child(guard);
        (clause != NULL) && (clause != stop); clause = ast_sibling(clause))
      {
        ast_t* n = narrowing_of(clause, root);
        if(n != NULL)
          found = n;
      }

      return found;
    }

    case TK_IFTYPEGUARD_OR:
    {
      ast_t* first = ast_child(guard);
      return (first == stop) ? NULL : narrowing_of(first, root);
    }

    default:
      return NULL;
  }
}

ast_t* typeparam_parent(ast_t* def)
{
  ast_t* origin = typeparam_origin(def);

  if(origin == NULL)
    return NULL;

  ast_t* root = typeparam_root(def);

  if(ast_id(origin) == TK_IFTYPEGUARD)
  {
    ast_t* guard = origin;

    if((ast_id(ast_parent(guard)) == TK_IFTYPEGUARD_AND) ||
      (ast_id(ast_parent(guard)) == TK_IFTYPEGUARD_OR))
      guard = ast_parent(guard);

    ast_t* n = guard_narrowing_of(guard, root, origin);
    return (n != NULL) ? n : root;
  }

  ast_t* child = origin;

  for(ast_t* p = ast_parent(origin); p != NULL;
    child = p, p = ast_parent(p))
  {
    if((ast_id(p) == TK_IFTYPE) && (child == ast_childidx(p, 2)))
    {
      ast_t* n = narrowing_of(p, root);
      if(n != NULL)
        return n;
    }

    // pass_scope scopes a guarded method's guard before its parameters and
    // body, so make_iftype_typeparam builds a narrowing in a default or the
    // body from the guard's narrowing.
    if(is_method(p))
    {
      if(!ast_under_method_guard(p, origin))
        return root;

      ast_t* n = guard_narrowing_of(ast_childidx(p, 5), root, NULL);
      return (n != NULL) ? n : root;
    }
  }

  return root;
}

// Whether `def` is a narrowing that the iftype `owner` makes.
static bool narrowed_by(ast_t* def, ast_t* owner)
{
  pony_assert(ast_id(owner) == TK_IFTYPE);
  return typeparam_origin(def) == owner;
}

// Whether `type` names a narrowing that the iftype `owner` makes, anywhere in
// it.
static bool names_narrowing_of(ast_t* type, ast_t* owner);

// A reference to the parent of the narrowing that `ref` names, keeping the
// reference's capability and recorded changes.
static ast_t* parent_ref(ast_t* ref)
{
  ast_t* p = ast_dup(ref);
  ast_setdata(p, typeparam_parent((ast_t*)ast_data(ref)));
  return p;
}

// Replace each reference to a narrowing that `owner` makes, anywhere in the
// type at `astp`, with its parent.
static void narrowings_to_parents(ast_t** astp, ast_t* owner)
{
  ast_t* ast = *astp;

  if((ast_id(ast) == TK_TYPEPARAMREF) &&
    narrowed_by((ast_t*)ast_data(ast), owner))
  {
    ast_replace(astp, parent_ref(ast));
    return;
  }

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    ast_t* c = child;
    narrowings_to_parents(&c, owner);
    child = c;
  }
}

// The element of the condition's supertype, in the iftype `owner`, that
// matches the subject element naming the narrowed parameter `name`, or NULL.
static ast_t* condition_super_for(ast_t* owner, const char* name)
{
  ast_t* sub = ast_child(owner);
  ast_t* super = ast_sibling(sub);

  if(ast_id(sub) != TK_TUPLETYPE)
    return (ast_name(ast_child(sub)) == name) ? super : NULL;

  for(ast_t* s = ast_child(sub), *t = ast_child(super);
    (s != NULL) && (t != NULL); s = ast_sibling(s), t = ast_sibling(t))
  {
    if(ast_name(ast_child(s)) == name)
      return t;
  }

  return NULL;
}

// The concrete capability a value of a narrowing has, given the narrowing's
// capability, which can be a set.
static token_id written_cap(token_id cap)
{
  switch(cap)
  {
    case TK_CAP_READ: return TK_BOX;
    case TK_CAP_SEND:
    case TK_CAP_SHARE:
    case TK_CAP_ALIAS:
    case TK_CAP_ANY: return TK_TAG;
    default: return cap;
  }
}

// Gives each type parameter reference in `type` without a capability, as in
// a sanitised type, the one its constraint gives, so constraints can be
// checked against it.
static void set_missing_caps(ast_t* type)
{
  if((ast_id(type) == TK_TYPEPARAMREF) &&
    (ast_id(ast_childidx(type, 1)) == TK_NONE))
    typeparam_set_cap(type);

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
    set_missing_caps(c);
}

// Whether the type arguments `typeargs` meet the constraints `typeparams`.
static bool typeargs_meet(ast_t* typeparams, ast_t* typeargs,
  pass_opt_t* opt)
{
  ast_t* capped = ast_dup(typeargs);
  set_missing_caps(capped);
  bool ok = check_constraints(NULL, typeparams, capped, false, opt);
  ast_free_unattached(capped);
  return ok;
}

// Whether each nominal type in `type`, at any depth, has type arguments that
// meet its definition's constraints.
static bool constraints_hold(ast_t* type, pass_opt_t* opt)
{
  if(ast_id(type) == TK_NOMINAL)
  {
    ast_t* def = (ast_t*)ast_data(type);
    ast_t* typeargs = ast_childidx(type, 2);

    if((def != NULL) && (ast_id(typeargs) != TK_NONE) &&
      !typeargs_meet(ast_childidx(def, 1), typeargs, opt))
      return false;
  }

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if(!constraints_hold(child, opt))
      return false;
  }

  return true;
}

// The condition's supertype for the narrowing that `ref` names, with the
// capability and ephemerality of `ref`, a capability set made concrete, and
// with the iftype's own narrowings replaced by their parents. NULL if the
// supertype breaks a constraint once they are.
static ast_t* narrowing_written_type(ast_t* ref, ast_t* owner,
  pass_opt_t* opt)
{
  ast_t* def = (ast_t*)ast_data(ref);
  ast_t* t = condition_super_for(owner, ast_name(ast_child(def)));
  pony_assert(t != NULL);
  ast_t* super = ast_dup(t);
  narrowings_to_parents(&super, owner);

  if(!constraints_hold(super, opt))
  {
    ast_free_unattached(super);
    return NULL;
  }

  // A reference in a literal's text can have no capability yet, whether the
  // text named the parameter or a pass resolved it. It gets the one its
  // constraint gives, as the names pass would.
  ast_t* capped = ref;

  if(ast_id(ast_childidx(ref, 1)) == TK_NONE)
  {
    capped = ast_dup(ref);
    typeparam_set_cap(capped);
  }

  ast_t* typed = set_start_cap_and_ephemeral(super,
    written_cap(type_cap(capped)), type_eph(capped));

  if(capped != ref)
    ast_free_unattached(capped);

  ast_free_unattached(super);
  return typed;
}

// The type of a value of the nominal type `type`, whose type arguments break
// its definition's constraints: the intersection of the types its
// definition provides, with the value's capability. A provided type that
// breaks a constraint is replaced by what it provides in turn, and is left
// out if nothing valid remains. NULL if nothing valid remains at all.
static ast_t* provided_type(ast_t* type, pass_opt_t* opt)
{
  ast_t* def = (ast_t*)ast_data(type);

  if(def == NULL)
    return NULL;

  ast_t* provides = ast_childidx(def, 3);
  ast_t* result = NULL;

  for(ast_t* p = ast_child(provides); p != NULL; p = ast_sibling(p))
  {
    ast_t* r = reify(p, ast_childidx(def, 1), ast_childidx(type, 2), opt,
      true);

    if(r == NULL)
      continue;

    ast_t* w = NULL;

    if(constraints_hold(r, opt))
      w = r;
    else if(ast_id(r) == TK_NOMINAL)
      w = provided_type(r, opt);

    if(w != r)
      ast_free_unattached(r);

    if(w == NULL)
      continue;

    ast_t* both = (result == NULL) ? w : type_isect(opt, result, w);

    if(both != result)
      ast_free_unattached(result);

    if(both != w)
      ast_free_unattached(w);

    result = both;
  }

  if(result == NULL)
    return NULL;

  ast_t* typed = set_start_cap_and_ephemeral(result, type_cap(type),
    type_eph(type));
  ast_free_unattached(result);
  return typed;
}

typedef struct write_ctx_t
{
  ast_t* owner;
  bool provide;
  pass_opt_t* opt;
  bool ok;
} write_ctx_t;

static void write_outside(ast_t** astp, write_ctx_t* ctx, bool top);

static void write_children(ast_t* ast, write_ctx_t* ctx, bool top)
{
  for(ast_t* child = ast_child(ast); child != NULL;
    child = ast_sibling(child))
  {
    ast_t* c = child;
    write_outside(&c, ctx, top);
    child = c;
  }
}

// Writes the type arguments of the nominal type or alias reference `ast`, with
// each narrowing replaced by its parent (typeparam_parent). Returns whether
// they meet the constraints of `ast`'s own definition. A type argument is
// part of the runtime type, so a type in one that breaks its own constraint
// sets `ctx->ok` to false.
static bool write_typeargs(ast_t* ast, ast_t* typeargs, write_ctx_t* ctx)
{
  for(ast_t* child = ast_child(typeargs); child != NULL;
    child = ast_sibling(child))
  {
    ast_t* c = child;
    write_outside(&c, ctx, false);
    child = c;

    if(!constraints_hold(c, ctx->opt))
      ctx->ok = false;
  }

  ast_t* def = (ast_t*)ast_data(ast);

  return (def == NULL) || (ast_id(typeargs) == TK_NONE) ||
    typeargs_meet(ast_childidx(def, 1), typeargs, ctx->opt);
}

// Writes the type at `astp` for use outside the then branch of the iftype
// `ctx->owner`. `top` says whether the type is at the top level of a value's
// type. Sets `ctx->ok` to false if a type the rewrite produces breaks a
// constraint and can't be replaced.
static void write_outside(ast_t** astp, write_ctx_t* ctx, bool top)
{
  ast_t* ast = *astp;

  switch(ast_id(ast))
  {
    case TK_TYPEPARAMREF:
    {
      if(!narrowed_by((ast_t*)ast_data(ast), ctx->owner))
        return;

      ast_t* written = top ?
        narrowing_written_type(ast, ctx->owner, ctx->opt) : NULL;

      if(written == NULL)
        written = parent_ref(ast);

      ast_replace(astp, written);
      return;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      write_children(ast, ctx, top);
      return;

    case TK_ARROW:
    {
      ast_t* left = ast_child(ast);
      ast_t* right = ast_sibling(left);
      write_outside(&left, ctx, false);
      write_outside(&right, ctx, top);
      return;
    }

    case TK_TYPEALIASREF:
    {
      if(!names_narrowing_of(ast, ctx->owner))
        return;

      // At the top level, an alias is written as what it stands for, so the
      // rules for its parts apply. The type alias recursion pass rejects an
      // alias that refers to itself at the top level of what it stands for,
      // so this ends.
      if(top)
      {
        ast_t* unfolded = typealias_unfold(ast);

        if(unfolded != NULL)
        {
          ast_replace(astp, unfolded);
          write_outside(astp, ctx, true);
          return;
        }
      }

      if(!write_typeargs(ast, ast_childidx(ast, 1), ctx))
        ctx->ok = false;

      return;
    }

    case TK_NOMINAL:
    {
      if(!names_narrowing_of(ast, ctx->owner))
        return;

      if(write_typeargs(ast, ast_childidx(ast, 2), ctx) ||
        !ctx->ok)
        return;

      // The type arguments meet the constraints only where the condition
      // holds. A value of the type exists only where the branch ran, so it
      // can be written as what its type provides.
      ast_t* provided = (top && ctx->provide) ?
        provided_type(ast, ctx->opt) : NULL;

      if(provided == NULL)
        ctx->ok = false;
      else
        ast_replace(astp, provided);

      return;
    }

    default:
      write_children(ast, ctx, false);
      return;
  }
}

static bool names_narrowing_of(ast_t* type, ast_t* owner)
{
  if((ast_id(type) == TK_TYPEPARAMREF) &&
    narrowed_by((ast_t*)ast_data(type), owner))
    return true;

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if(names_narrowing_of(child, owner))
      return true;
  }

  return false;
}

ast_t* typeparam_write_parents(ast_t* type, ast_t* owner)
{
  ast_t* r = ast_dup(type);
  narrowings_to_parents(&r, owner);
  return r;
}

static ast_t* write_outside_from(ast_t* type, ast_t* owner, bool top,
  bool provide, pass_opt_t* opt)
{
  write_ctx_t ctx = {owner, provide, opt, true};
  ast_t* r = ast_dup(type);
  write_outside(&r, &ctx, top);

  if(!ctx.ok)
  {
    ast_free_unattached(r);
    return NULL;
  }

  return r;
}

ast_t* typeparam_write_outside(ast_t* type, ast_t* owner, pass_opt_t* opt)
{
  return write_outside_from(type, owner, true, true, opt);
}

int typeparam_root_index(ast_t* typeparams, ast_t* root)
{
  if(root == NULL)
    return -1;

  int index = 0;
  for(ast_t* p = ast_child(typeparams); p != NULL; p = ast_sibling(p))
  {
    if(typeparam_root(p) == root)
      return index;

    index++;
  }

  return -1;
}

// The position of `def` in its method's type parameter list, or -1 if `def`
// is not one of a method's own type parameters. A narrowing made by a
// specialization guard counts as the method type parameter it narrows. A
// narrowing made by an iftype in a method body does not count: it can appear
// only in the signatures of methods nested in that body, and for them it is a
// type parameter of the enclosing method, not one of their own. An object
// literal's type parameter is the object literal's own, even when it was
// copied from a method's type parameter.
static int typeparam_method_index(ast_t* def)
{
  if((def == NULL) || (ast_id(def) != TK_TYPEPARAM))
    return -1;

  ast_t* store = ast_parent(def);
  ast_t* owner = (store != NULL) ? ast_parent(store) : NULL;

  if(owner == NULL)
    return -1;

  ast_t* origin = typeparam_origin(def);

  if((origin != NULL) && (ast_id(origin) == TK_IFTYPEGUARD))
  {
    ast_t* method = owner;
    while((method != NULL) && !is_method(method))
      method = ast_parent(method);

    if(method == NULL)
      return -1;

    return typeparam_root_index(ast_childidx(method, 2), typeparam_root(def));
  }

  if(!is_method(owner))
    return -1;

  int index = 0;
  for(ast_t* p = ast_child(store); p != def; p = ast_sibling(p))
    index++;

  return index;
}

typeparam_match_t typeparam_method_refs_compare(ast_t* a, ast_t* b)
{
  pony_assert(ast_id(a) == TK_TYPEPARAMREF);
  pony_assert(ast_id(b) == TK_TYPEPARAMREF);

  int index_a = typeparam_method_index((ast_t*)ast_data(a));
  int index_b = typeparam_method_index((ast_t*)ast_data(b));

  if((index_a < 0) && (index_b < 0))
    return TYPEPARAM_MATCH_NEITHER_METHOD;

  return (index_a == index_b) ? TYPEPARAM_MATCH_SAME :
    TYPEPARAM_MATCH_DIFFERENT;
}

const char* typeparam_receiver_key(strtable_t* strtab, const char* name)
{
  const char prefix[] = "$iftype$";
  size_t name_size = strlen(name) + 1;
  size_t size = sizeof(prefix) - 1 + name_size;
  char* key = (char*)ponyint_pool_alloc_size(size);
  memcpy(key, prefix, sizeof(prefix) - 1);
  memcpy(key + sizeof(prefix) - 1, name, name_size);
  return stringtab_consume(strtab, key, size);
}

bool type_has_typeparamref(ast_t* type)
{
  if(ast_id(type) == TK_TYPEPARAMREF)
    return true;

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if(type_has_typeparamref(child))
      return true;
  }

  return false;
}

bool type_cap_depends_on_typeparam(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_TYPEPARAMREF:
      return true;

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    case TK_ARROW:
    {
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(type_cap_depends_on_typeparam(child))
          return true;
      }

      return false;
    }

    case TK_TYPEALIASREF:
    {
      // An alias body names only the alias's own type parameters, so the
      // unfolded type has a type parameter only if a type argument does.
      if(!type_has_typeparamref(ast_childidx(type, 1)))
        return false;

      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return false;

      bool depends = type_cap_depends_on_typeparam(unfolded);
      ast_free_unattached(unfolded);
      return depends;
    }

    default: {}
  }

  return false;
}

ast_t* typeparam_resolve(ast_t* ref, ast_t* scope, strtable_t* strtab)
{
  pony_assert(ast_id(ref) == TK_TYPEPARAMREF);
  ast_t* def = (ast_t*)ast_data(ref);
  const char* name = ast_name(ast_child(ref));
  if(def == NULL)
    return ast_get(scope, name, NULL);

  ast_t* root = typeparam_root(def);
  const char* key = NULL;
  for(ast_t* cursor = scope; cursor != NULL && ast_id(cursor) != TK_PROGRAM;
    cursor = ast_scope_parent(cursor))
  {
    symtab_t* symtab = ast_get_symtab(cursor);
    if(symtab == NULL)
      continue;

    ast_t* visible = symtab_find(symtab, name, NULL);
    if(visible != NULL && ast_id(visible) == TK_TYPEPARAM &&
      typeparam_root(visible) == root)
      return visible;

    if(key == NULL)
      key = typeparam_receiver_key(strtab, name);

    ast_t* narrowed = symtab_find(symtab, key, NULL);
    if(narrowed != NULL && typeparam_root(narrowed) == root)
      return narrowed;
  }

  return def;
}

static void typeparamref_current(ast_t* typeparamref, ast_t* scope,
  strtable_t* strtab)
{
  pony_assert(ast_id(typeparamref) == TK_TYPEPARAMREF);

  ast_t* def = (ast_t*)ast_data(typeparamref);
  ast_t* current_def = typeparam_resolve(typeparamref, scope, strtab);
  if(def != current_def)
  {
    ast_setdata(typeparamref, current_def);
    typeparam_set_cap(typeparamref);
  }
}

static void typeparam_current_inner(ast_t* type, ast_t* scope,
  strtable_t* strtab)
{
  switch(ast_id(type))
  {
    case TK_TYPEPARAMREF:
      return typeparamref_current(type, scope, strtab);

    case TK_NOMINAL:
    {
      ast_t* typeargs = ast_childidx(type, 2);
      ast_t* typearg = ast_child(typeargs);

      while(typearg != NULL)
      {
        typeparam_current_inner(typearg, scope, strtab);
        typearg = ast_sibling(typearg);
      }
      break;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* typeargs = ast_childidx(type, 1);
      ast_t* typearg = ast_child(typeargs);

      while(typearg != NULL)
      {
        typeparam_current_inner(typearg, scope, strtab);
        typearg = ast_sibling(typearg);
      }
      break;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    {
      ast_t* child = ast_child(type);

      while(child != NULL)
      {
        typeparam_current_inner(child, scope, strtab);
        child = ast_sibling(child);
      }

      break;
    }

    case TK_ARROW:
    {
      AST_GET_CHILDREN(type, left, right);

      typeparam_current_inner(left, scope, strtab);
      typeparam_current_inner(right, scope, strtab);

      break;
    }

    // These can appear on the left side of a TK_ARROW,
    // but we have no need to do anything with them here.
    case TK_ISO:
    case TK_TRN:
    case TK_REF:
    case TK_VAL:
    case TK_BOX:
    case TK_TAG:
    case TK_THISTYPE:
      break;

    default:
      pony_assert(0);
  }
}

ast_t* typeparam_current(pass_opt_t* opt, ast_t* type, ast_t* scope)
{
  if(opt->check.frame->iftype_body == NULL)
    return type;

  type = ast_dup(type);
  typeparam_current_inner(type, scope, opt->strtab);

  return type;
}

ast_t* typeparam_then_iftype(ast_t* ast, ast_t* stop)
{
  ast_t* child = ast;

  for(ast_t* p = ast_parent(ast); (p != NULL) && (p != stop) && !is_method(p);
    child = p, p = ast_parent(p))
  {
    if((ast_id(p) == TK_IFTYPE) && (child == ast_childidx(p, 2)))
      return p;
  }

  return NULL;
}

bool typeparam_names_enclosing_narrowing(ast_t* type, ast_t* at)
{
  for(ast_t* p = typeparam_then_iftype(at, NULL); p != NULL;
    p = typeparam_then_iftype(p, NULL))
  {
    if(names_narrowing_of(type, p))
      return true;
  }

  return false;
}

ast_t* typeparam_write_parents_leaving(ast_t* type, ast_t* at)
{
  ast_t* r = ast_dup(type);

  for(ast_t* p = typeparam_then_iftype(at, NULL); p != NULL;
    p = typeparam_then_iftype(p, NULL))
    narrowings_to_parents(&r, p);

  return r;
}

static ast_t* write_for_literal(pass_opt_t* opt, ast_t* type, ast_t* scope,
  bool top, bool provide);

ast_t* typeparam_write_for_literal(pass_opt_t* opt, ast_t* type,
  ast_t* scope)
{
  ast_t* current = typeparam_current(opt, type, scope);
  ast_t* r = write_for_literal(opt, current, scope, true, true);

  if(current != type)
    ast_free_unattached(current);

  return r;
}

ast_t* typeparam_write_literal_type(pass_opt_t* opt, ast_t* type,
  ast_t* scope, bool top)
{
  return write_for_literal(opt, type, scope, top, false);
}

static ast_t* write_for_literal(pass_opt_t* opt, ast_t* type, ast_t* scope,
  bool top, bool provide)
{
  ast_t* r = ast_dup(type);

  for(ast_t* p = typeparam_then_iftype(scope, NULL); p != NULL;
    p = typeparam_then_iftype(p, NULL))
  {
    ast_t* outer = write_outside_from(r, p, top, provide, opt);
    ast_free_unattached(r);

    if(outer == NULL)
      return NULL;

    r = outer;
  }

  return r;
}

bool type_mentions_typeparam(ast_t* type)
{
  if(type == NULL)
    return false;

  if(ast_id(type) == TK_TYPEPARAMREF)
    return true;

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    if(type_mentions_typeparam(child))
      return true;
  }

  return false;
}

#ifndef PONY_NDEBUG
static void check_narrowings_in_scope(ast_t* type, ast_t* node,
  pass_opt_t* opt)
{
  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    ast_t* origin = typeparam_origin((ast_t*)ast_data(type));
    ast_t* scope = NULL;

    if(origin != NULL)
    {
      if(ast_id(origin) == TK_IFTYPE)
      {
        scope = ast_childidx(origin, 2);
      } else {
        // A guard selects the method, so its narrowing holds in the
        // method's signature as well as its body.
        scope = origin;

        while((scope != NULL) && !is_method(scope))
          scope = ast_parent(scope);
      }
    }

    if(scope != NULL)
    {
      ast_t* p = node;

      while((p != NULL) && (p != scope))
        p = ast_parent(p);

      if(p == NULL)
      {
        fprintf(stderr,
          "%s:" __zu ":" __zu ": the type %s names a narrowing outside "
          "the scope where it holds\n",
          ast_source(node)->file, ast_line(node), ast_pos(node),
          ast_print_type(ast_type(node), opt->strtab));
        pony_assert(0);
      }
    }
  }

  // A function type's parameters hold their default arguments, which are
  // code that is checked where it is written, not a type.
  if(ast_id(type) == TK_PARAM)
  {
    check_narrowings_in_scope(ast_childidx(type, 1), node, opt);
    return;
  }

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
    check_narrowings_in_scope(child, node, opt);
}

void typeparam_check_narrowings_in_scope(ast_t* ast, pass_opt_t* opt)
{
  ast_t* type = ast_type(ast);

  if(type != NULL)
    check_narrowings_in_scope(type, ast, opt);
}
#endif

void typeparam_strip_guard_narrowings(ast_t* ast)
{
  if(ast_id(ast) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(ast);
    ast_t* owner = typeparam_origin(def);

    if((owner != NULL) && (ast_id(owner) == TK_IFTYPEGUARD))
    {
      ast_t* root = typeparam_root(def);
      if(root != NULL)
      {
        ast_setdata(ast, root);
        typeparam_set_cap(ast);
      }
    }
    return;
  }

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
    typeparam_strip_guard_narrowings(child);
}
