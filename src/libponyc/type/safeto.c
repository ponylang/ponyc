#include "safeto.h"
#include "alias.h"
#include "cap.h"
#include "../type/assemble.h"
#include "typealias.h"
#include "typeparam.h"
#include "union_fold.h"
#include "viewpoint.h"
#include "ponyassert.h"

// Whether the capability on `type`, a nominal type or a type parameter, is the
// only one that it can have. If not, viewpoint_possible_caps lists them. The
// capability set of a type parameter can have more than its constraint allows:
// it's #any for `A: (X trn | X ref)`.
static bool has_one_cap(ast_t* type)
{
  return !cap_series_ends_in_view(type) &&
    ((ast_id(type) != TK_TYPEPARAMREF) || !is_cap_set(type_cap(type)));
}

typedef struct safe_move_t
{
  // The capability of the receiver.
  token_id cap;
  direction direction;
} safe_move_t;

// A value_test_t: whether `type` is safe to move into or out of a field.
static guard_rel_t is_safe_move(ast_t* type, void* env, pass_opt_t* opt)
{
  safe_move_t* move = (safe_move_t*)env;

  switch(ast_id(type))
  {
    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    case TK_ARROW:
      break;

    default:
      pony_assert(0);
      return GUARD_REL_NO;
  }

  if((ast_id(type) != TK_ARROW) && has_one_cap(type))
    return cap_safetomove(move->cap, cap_single(type), move->direction) ?
      GUARD_REL_YES : GUARD_REL_NO;

  // Safe to move only if every capability the type can have is safe to move. A
  // single bound isn't enough: box->(A #any) lower-bounds to A val, but is A
  // box when A is ref.
  token_id caps[CAP_SPLIT_MAX];
  token_id ephs[CAP_SPLIT_MAX];
  int count = 0;

  if(!viewpoint_possible_caps(type, caps, ephs, &count, opt) || (count == 0))
    return GUARD_REL_NO;

  for(int i = 0; i < count; i++)
  {
    cap_aliasing(&caps[i], &ephs[i]);

    if(!cap_safetomove(move->cap, caps[i], move->direction))
      return GUARD_REL_NO;
  }

  return GUARD_REL_YES;
}

// Whether a value of `type` is safe to move into or out of a field, through a
// receiver with the capability `cap`.
static guard_rel_t safe_field_move_3val(token_id cap, ast_t* type,
  direction direction, pass_opt_t* opt)
{
  safe_move_t move = {cap, direction};
  return value_all_hold(type, is_safe_move, &move, opt);
}

static bool safe_field_move(token_id cap, ast_t* type, direction direction,
  pass_opt_t* opt)
{
  return safe_field_move_3val(cap, type, direction, opt) == GUARD_REL_YES;
}

// The capability of a receiver of type `type`, or TK_NONE if no field can be
// written through it whatever its capability is, as with an arrow or a type
// parameter.
static token_id field_receiver_cap(ast_t* type)
{
  ast_t* unfolded = NULL;

  if(ast_id(type) == TK_TYPEALIASREF)
  {
    unfolded = typealias_unfold(type);

    if(unfolded != NULL)
      type = unfolded;
  }

  token_id cap = (ast_id(type) == TK_NOMINAL) ? cap_single(type) : TK_NONE;
  ast_free_unattached(unfolded);
  return cap;
}

bool safe_to_move_field(ast_t* receiver_type, ast_t* field_type, ast_t* type,
  direction direction, pass_opt_t* opt)
{
  token_id cap = field_receiver_cap(receiver_type);

  if(cap == TK_NONE)
    return false;

  // If the field type (without adaptation) is safe, then it's ok as well. So
  // iso.tag = ref should be allowed.
  if(safe_field_move(cap, field_type, direction, opt))
    return true;

  if(type == NULL)
    return false;

  ast_t* moved = (direction == WRITE) ? alias_held(type, opt) : type;
  bool ok = (moved != NULL) && safe_field_move(cap, moved, direction, opt);

  if(moved != type)
    ast_free_unattached(moved);

  return ok;
}

bool safe_to_move(ast_t* ast, ast_t* declared, ast_t* type,
  direction direction, pass_opt_t* opt)
{
  switch(ast_id(ast))
  {
    case TK_VAR:
    case TK_LET:
    case TK_VARREF:
    case TK_DONTCARE:
    case TK_DONTCAREREF:
      return true;

    case TK_TUPLEELEMREF:
      return true; // this isn't actually allowed, but it will be caught later.

    case TK_FVARREF:
    case TK_FLETREF:
    case TK_EMBEDREF:
    {
      // If the ast is x.f, we need the type of x, which will be a nominal
      // type or an arrow type, since we were able to lookup a field on it.
      return safe_to_move_field(ast_type(ast_child(ast)), declared, type,
        direction, opt);
    }

    case TK_TUPLE:
    {
      size_t arity = ast_childcount(ast);
      pony_assert(ast_id(declared) == TK_TUPLETYPE);
      ast_t* child_declared = ast_child(declared);
      // An intersection of tuples has an error already and doesn't destructure.
      bool destructures = (type != NULL) &&
        (type_destructure_check(opt, type, arity) == TK_TUPLETYPE);
      size_t i = 0;

      for(ast_t* child = ast_child(ast); child != NULL;
        child = ast_sibling(child), i++)
      {
        ast_t* elem_type = destructures ?
          type_destructure_elem(opt, type, i) : NULL;
        bool ok = safe_to_move(child, child_declared, elem_type, direction,
          opt);
        child_declared = ast_sibling(child_declared);
        ast_free_unattached(elem_type);

        if(!ok)
          return false;
      }

      return true;
    }

    case TK_SEQ:
    {
      // Occurs when there is a tuple on the left. Each child of the tuple will
      // be a sequence, but only sequences with a single writeable child are
      // valid. Other types won't appear here.
      return safe_to_move(ast_child(ast), declared, type, direction, opt);
    }

    default: {}
  }

  pony_assert(0);
  return false;
}

// receiver_allows_move for `cap`, one of several capabilities that the receiver
// can have. Only an iso or trn is recovered. A receiver with any other
// capability is used as it is, so it doesn't matter what moves.
static guard_rel_t recovery_allows_move(token_id cap, ast_t* type,
  direction direction, pass_opt_t* opt)
{
  return ((cap != TK_ISO) && (cap != TK_TRN)) ? GUARD_REL_YES :
    safe_field_move_3val(cap, type, direction, opt);
}

// Whether a receiver of type `receiver_type` can recover if `type` moves into
// or out of it.
static guard_rel_t receiver_allows_move(ast_t* receiver_type, ast_t* type,
  direction direction, pass_opt_t* opt)
{
  switch(ast_id(receiver_type))
  {
    case TK_ISECTTYPE:
    {
      guard_rel_t ok = GUARD_REL_NO;

      for(ast_t* child = ast_child(receiver_type);
        (child != NULL) && (ok != GUARD_REL_YES); child = ast_sibling(child))
        ok = guard_rel_or(ok, receiver_allows_move(child, type, direction,
          opt));

      return ok;
    }

    case TK_UNIONTYPE:
    {
      guard_rel_t ok = GUARD_REL_YES;

      for(ast_t* child = ast_child(receiver_type);
        (child != NULL) && (ok != GUARD_REL_NO); child = ast_sibling(child))
        ok = guard_rel_and(ok, receiver_allows_move(child, type, direction,
          opt));

      return ok;
    }

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
      if(is_cap_star(type_cap(receiver_type)) &&
        (ast_id(receiver_type) == TK_TYPEPARAMREF) &&
        cap_series_only_modifiers(receiver_type))
      {
        // In `iftype A <: X iso^`, A still has the whole set, but the type
        // argument is an iso^.
        cap_member_t members[CAP_MEMBERS_MAX];
        int count = cap_members(type_cap(receiver_type), TK_NONE, members);
        count = typeparam_keep_permitted_caps(receiver_type, members, count,
          true);

        guard_rel_t ok = (count > 0) ? GUARD_REL_YES : GUARD_REL_NO;

        for(int i = 0; (i < count) && (ok != GUARD_REL_NO); i++)
          ok = guard_rel_and(ok, recovery_allows_move(members[i].cap, type,
            direction, opt));

        return ok;
      }

      if(has_one_cap(receiver_type))
        return safe_field_move_3val(cap_single(receiver_type), type, direction,
          opt);
      /* fall through */

    case TK_ARROW:
    {
      token_id caps[CAP_SPLIT_MAX];
      token_id ephs[CAP_SPLIT_MAX];
      int count = 0;

      if(!viewpoint_possible_caps(receiver_type, caps, ephs, &count, opt) ||
        (count == 0))
        return GUARD_REL_NO;

      guard_rel_t ok = GUARD_REL_YES;

      for(int i = 0; (i < count) && (ok != GUARD_REL_NO); i++)
      {
        token_id c = caps[i];
        token_id e = ephs[i];
        cap_aliasing(&c, &e);
        ok = guard_rel_and(ok, recovery_allows_move(c, type, direction, opt));
      }

      return ok;
    }

    case TK_TUPLETYPE:
      // A tuple has no methods.
      return GUARD_REL_NO;

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(receiver_type);

      if(unfolded == NULL)
        return GUARD_REL_NO;

      guard_rel_t ok = receiver_allows_move(unfolded, type, direction, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    default: {}
  }

  pony_assert(0);
  return GUARD_REL_NO;
}

bool receiver_type_mutable(ast_t* type)
{
  token_id cap = field_receiver_cap(type);
  return (cap != TK_NONE) && cap_mutable(cap);
}

bool safe_to_mutate(ast_t* ast)
{
  switch (ast_id(ast))
  {
    case TK_VAR:
    case TK_LET:
    case TK_VARREF:
    case TK_DONTCARE:
    case TK_DONTCAREREF:
      return true;

    case TK_TUPLEELEMREF:
      return true; // this isn't actually allowed, but it will be caught later.

    case TK_FVARREF:
    case TK_FLETREF:
    case TK_EMBEDREF:
    {
      // If the ast is x.f, we need the type of x, which will be a nominal
      // type or an arrow type, since we were able to lookup a field on it.
      AST_GET_CHILDREN(ast, left, right);
      ast_t* l_type = ast_type(left);

      return receiver_type_mutable(l_type);
    }

    case TK_TUPLE:
    {
      ast_t* child = ast_child(ast);

      while(child != NULL)
      {
        if(!safe_to_mutate(child))
          return false;

        child = ast_sibling(child);
      }
      return true;
    }

    case TK_SEQ:
    {
      // Occurs when there is a tuple on the left. Each child of the tuple will
      // be a sequence, but only sequences with a single writeable child are
      // valid. Other types won't appear here.
      return safe_to_mutate(ast_child(ast));
    }

    default: {}
  }

  pony_assert(0);
  return false;
}

guard_rel_t safe_to_autorecover_3val(ast_t* receiver_type, ast_t* type,
  direction direction, bool alias_type, pass_opt_t* opt)
{
  pony_assert(!alias_type || (direction == WRITE));

  ast_t* moved = alias_type ? alias_held(type, opt) : type;
  guard_rel_t ok = (moved != NULL) ?
    receiver_allows_move(receiver_type, moved, direction, opt) : GUARD_REL_NO;

  if(moved != type)
    ast_free_unattached(moved);

  return ok;
}

bool safe_to_autorecover(ast_t* receiver_type, ast_t* type, direction direction,
  bool alias_type, pass_opt_t* opt)
{
  return safe_to_autorecover_3val(receiver_type, type, direction, alias_type,
    opt) == GUARD_REL_YES;
}

guard_rel_t safe_to_write_cap(token_id cap, ast_t* type, pass_opt_t* opt)
{
  ast_t* moved = alias_held(type, opt);
  guard_rel_t ok = (moved != NULL) ?
    safe_field_move_3val(cap, moved, WRITE, opt) : GUARD_REL_NO;

  if(moved != type)
    ast_free_unattached(moved);

  return ok;
}
