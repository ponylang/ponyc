#include "safeto.h"
#include "cap.h"
#include "../type/assemble.h"
#include "typealias.h"
#include "typeparam.h"
#include "viewpoint.h"
#include "../pass/expr.h"
#include "ponyassert.h"

static token_id alias_cap(token_id cap, token_id eph)
{
  if(eph == TK_EPHEMERAL)
    eph = TK_NONE;
  else if(eph == TK_NONE)
    eph = TK_ALIASED;

  cap_aliasing(&cap, &eph);
  return cap;
}

// Whether the capability on `type`, a nominal type or a type parameter, is the
// only one that it can have. If not, viewpoint_possible_caps lists them. The
// capability set of a type parameter can have more than its constraint allows:
// it's #any for `A: (X trn | X ref)`.
static bool has_one_cap(ast_t* type)
{
  return !cap_series_ends_in_view(type) &&
    ((ast_id(type) != TK_TYPEPARAMREF) || !is_cap_set(type_cap(type)));
}

// `safe` has the aliases found safe to move so far.
static bool all_safe_to_move(token_id cap, ast_t* type, direction direction,
  bool alias_type, alias_memo_t** safe, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    {
      // Safe to write if every component is safe to write.
      ast_t* child = ast_child(type);

      while(child != NULL)
      {
        if(!all_safe_to_move(cap, child, direction, alias_type, safe, opt))
          return false;

        child = ast_sibling(child);
      }

      return true;
    }

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    {
      if(has_one_cap(type))
      {
        token_id c = alias_type ? alias_cap(type_cap(type), type_eph(type)) :
          cap_single(type);
        return cap_safetomove(cap, c, direction);
      }
    }
    /* fall through */

    case TK_ARROW:
    {
      // Safe to move only if every capability the type can have is safe to
      // move. A single bound isn't enough: box->(A #any) lower-bounds to A val,
      // but is A box when A is ref.
      token_id caps[CAP_SPLIT_MAX];
      token_id ephs[CAP_SPLIT_MAX];
      int count = 0;

      if(!viewpoint_possible_caps(type, caps, ephs,
        &count, opt) || (count == 0))
        return false;

      for(int i = 0; i < count; i++)
      {
        token_id c = caps[i];
        token_id e = ephs[i];

        if(alias_type)
          c = alias_cap(c, e);
        else
          cap_aliasing(&c, &e);

        if(!cap_safetomove(cap, c, direction))
          return false;
      }

      return true;
    }

    case TK_TYPEALIASREF:
    {
      const void* found;

      if(alias_memo_get(*safe, type, &found))
        return true;

      ast_t* unfolded = typealias_unfold(type);
      bool ok = (unfolded != NULL) &&
        all_safe_to_move(cap, unfolded, direction, alias_type, safe, opt);
      ast_free_unattached(unfolded);

      if(ok)
        alias_memo_add(safe, type, NULL);

      return ok;
    }

    default: {}
  }

  pony_assert(0);
  return false;
}

static bool safe_field_move(token_id cap, ast_t* type, direction direction,
  bool alias_type, pass_opt_t* opt)
{
  alias_memo_t* safe = NULL;
  bool ok = all_safe_to_move(cap, type, direction, alias_type, &safe, opt);
  alias_memo_free(safe);
  return ok;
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

  ast_t* value = (type != NULL) ? fold_as_value(type, opt) : NULL;
  ast_t* field_value = fold_as_value(field_type, opt);

  // If the field type (without adaptation) is safe, then it's ok as well. So
  // iso.tag = ref should be allowed.
  bool ok = ((value != NULL) &&
    safe_field_move(cap, value, direction, direction == WRITE, opt)) ||
    safe_field_move(cap, field_value, direction, false, opt);

  if(value != type)
    ast_free_unattached(value);

  if(field_value != field_type)
    ast_free_unattached(field_value);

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
        (type_destructure_check(type, arity) == TK_TUPLETYPE);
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
static bool recovery_allows_move(token_id cap, ast_t* type,
  direction direction, bool alias_type, pass_opt_t* opt)
{
  return ((cap != TK_ISO) && (cap != TK_TRN)) ||
    safe_field_move(cap, type, direction, alias_type, opt);
}

static bool receiver_allows_move(ast_t* receiver_type, ast_t* type,
  direction direction, bool alias_type, pass_opt_t* opt)
{
  pony_assert(!alias_type || (direction == WRITE));

  switch(ast_id(receiver_type))
  {
    case TK_ISECTTYPE:
    {
      ast_t* child = ast_child(receiver_type);

      while(child != NULL)
      {
        if(receiver_allows_move(child, type, direction, alias_type, opt))
          return true;

        child = ast_sibling(child);
      }

      return false;
    }

    case TK_UNIONTYPE:
    {
      ast_t* child = ast_child(receiver_type);

      while(child != NULL)
      {
        if(!receiver_allows_move(child, type, direction, alias_type, opt))
          return false;

        child = ast_sibling(child);
      }

      return true;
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

        for(int i = 0; i < count; i++)
        {
          if(!recovery_allows_move(members[i].cap, type, direction, alias_type,
            opt))
            return false;
        }

        return count > 0;
      }

      if(has_one_cap(receiver_type))
        return safe_field_move(cap_single(receiver_type), type, direction,
          alias_type, opt);
      /* fall through */

    case TK_ARROW:
    {
      token_id caps[CAP_SPLIT_MAX];
      token_id ephs[CAP_SPLIT_MAX];
      int count = 0;

      if(!viewpoint_possible_caps(receiver_type, caps, ephs, &count, opt) ||
        (count == 0))
        return false;

      for(int i = 0; i < count; i++)
      {
        token_id c = caps[i];
        token_id e = ephs[i];
        cap_aliasing(&c, &e);

        if(!recovery_allows_move(c, type, direction, alias_type, opt))
          return false;
      }

      return true;
    }

    case TK_TUPLETYPE:
      // A tuple has no methods.
      return false;

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(receiver_type);

      if(unfolded == NULL)
        return false;

      bool ok = receiver_allows_move(unfolded, type, direction, alias_type,
        opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    default: {}
  }

  pony_assert(0);
  return false;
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

bool safe_to_autorecover(ast_t* receiver_type, ast_t* type, direction direction,
  bool alias_type, pass_opt_t* opt)
{
  ast_t* folded = fold_as_value(type, opt);
  bool ok = receiver_allows_move(receiver_type, folded, direction, alias_type,
    opt);

  if(folded != type)
    ast_free_unattached(folded);

  return ok;
}

bool safe_to_write_cap(token_id cap, ast_t* type, pass_opt_t* opt)
{
  ast_t* folded = fold_as_value(type, opt);
  bool ok = safe_field_move(cap, folded, WRITE, true, opt);

  if(folded != type)
    ast_free_unattached(folded);

  return ok;
}
