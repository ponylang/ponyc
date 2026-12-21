#include "safeto.h"
#include "cap.h"
#include "../type/assemble.h"
#include "typealias.h"
#include "viewpoint.h"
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

static bool safe_field_move(token_id cap, ast_t* type, direction direction,
  bool alias_type, pass_opt_t* opt)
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
        if(!safe_field_move(cap, child, direction, alias_type, opt))
          return false;

        child = ast_sibling(child);
      }

      return true;
    }

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    {
      if(!cap_series_ends_in_view(type))
      {
        token_id c = alias_type ? alias_cap(type_cap(type), type_eph(type)) :
          cap_single(type);
        return cap_safetomove(cap, c, direction);
      }
    }
    /* fall through */

    case TK_ARROW:
    {
      // Safe to move only if every capability the viewpoint can give is safe
      // to move. A single bound isn't enough: box->(A #any) lower-bounds to
      // A val, but is A box when A is ref.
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
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return false;

      bool ok = safe_field_move(cap, unfolded, direction, alias_type, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    default: {}
  }

  pony_assert(0);
  return false;
}

bool safe_to_move(ast_t* ast, ast_t* type, direction direction, pass_opt_t* opt)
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
      AST_GET_CHILDREN(ast, left, right);
      ast_t* l_type = ast_type(left);

      // For an alias-typed receiver, ast_type carries the
      // TK_TYPEALIASREF; unfold to the concrete head so the
      // TK_NOMINAL check below works.
      ast_t* unfolded = NULL;
      if(ast_id(l_type) == TK_TYPEALIASREF)
      {
        unfolded = typealias_unfold(l_type);
        if(unfolded != NULL)
          l_type = unfolded;
      }

      // Any viewpoint adapted type will not be safe to write to.
      if(ast_id(l_type) != TK_NOMINAL)
      {
        if(unfolded != NULL)
          ast_free_unattached(unfolded);
        return false;
      }

      token_id l_cap = cap_single(l_type);

      if(safe_field_move(l_cap, type, direction, direction == WRITE, opt))
      {
        if(unfolded != NULL)
          ast_free_unattached(unfolded);
        return true;
      }

      // If the field type (without adaptation) is safe, then it's ok as
      // well. So iso.tag = ref should be allowed.
      ast_t* r_type = ast_type(right);
      bool ok = safe_field_move(l_cap, r_type, direction, false, opt);
      if(unfolded != NULL)
        ast_free_unattached(unfolded);
      return ok;
    }

    case TK_TUPLE:
    {
      size_t arity = ast_childcount(ast);
      pony_assert(type_destructure_check(type, arity) == TK_TUPLETYPE);
      size_t i = 0;

      for(ast_t* child = ast_child(ast); child != NULL;
        child = ast_sibling(child), i++)
      {
        ast_t* elem_type = type_destructure_elem(opt, type, i);
        bool ok = safe_to_move(child, elem_type, direction, opt);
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
      return safe_to_move(ast_child(ast), type, direction, opt);
    }

    default: {}
  }

  pony_assert(0);
  return false;
}

bool safe_to_autorecover(ast_t* receiver_type, ast_t* type, direction direction,
  bool alias_type, pass_opt_t* opt)
{
  pony_assert(!alias_type || (direction == WRITE));

  switch(ast_id(receiver_type))
  {
    case TK_ISECTTYPE:
    {
      ast_t* child = ast_child(receiver_type);

      while(child != NULL)
      {
        if(safe_to_autorecover(child, type, direction, alias_type, opt))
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
        if(!safe_to_autorecover(child, type, direction, alias_type, opt))
          return false;

        child = ast_sibling(child);
      }

      return true;
    }

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
      if(!cap_series_ends_in_view(receiver_type))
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

        if(!safe_field_move(c, type, direction, alias_type, opt))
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

      bool ok = safe_to_autorecover(unfolded, type, direction, alias_type, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    default: {}
  }

  pony_assert(0);
  return false;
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

      // For an alias-typed receiver, ast_type carries the
      // TK_TYPEALIASREF; unfold to the concrete head so the
      // TK_NOMINAL check below works.
      ast_t* unfolded = NULL;
      if(ast_id(l_type) == TK_TYPEALIASREF)
      {
        unfolded = typealias_unfold(l_type);
        if(unfolded != NULL)
          l_type = unfolded;
      }

      // Any viewpoint adapted type will not be safe to write to.
      if(ast_id(l_type) != TK_NOMINAL)
      {
        if(unfolded != NULL)
          ast_free_unattached(unfolded);
        return false;
      }

      token_id l_cap = cap_single(l_type);
      bool ok = cap_mutable(l_cap);
      if(unfolded != NULL)
        ast_free_unattached(unfolded);
      return ok;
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
