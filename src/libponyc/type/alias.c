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
  RECOVERY_IMMUTABLE,
  RECOVERY_MUTABLE
} recovery_t;

static ast_t* alias_single(ast_t* type)
{
  switch(type_eph(type))
  {
    case TK_EPHEMERAL:
      type = ast_dup(type);
      type_set_eph(type, TK_NONE);
      return type;

    case TK_NONE:
    {
      switch(type_cap(type))
      {
        case TK_ISO:
        case TK_TRN:
        case TK_CAP_SEND:
        case TK_CAP_ANY:
        case TK_NONE:
          type = ast_dup(type);
          type_set_eph(type, TK_ALIASED);
          break;

        default: {}
      }

      return type;
    }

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

      if((tuple_elem_recover != NULL) && !cap_safetomove(rcap, tcap, WRITE))
      {
        switch(rcap)
        {
          case TK_ISO:
          case TK_TRN:
            if(*tuple_elem_recover != RECOVERY_NONE)
              return NULL;

            *tuple_elem_recover = RECOVERY_MUTABLE;
            break;

          case TK_VAL:
            if(*tuple_elem_recover == RECOVERY_MUTABLE)
              return NULL;

            *tuple_elem_recover = RECOVERY_IMMUTABLE;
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
          if((tuple_elem_recover != NULL) && (tcap != TK_VAL))
          {
            if(*tuple_elem_recover == RECOVERY_MUTABLE)
              return NULL;

            *tuple_elem_recover = RECOVERY_IMMUTABLE;
          }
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
      // Recovers as tag or itself only.
      if(rcap == TK_NONE)
        rcap = tcap;

      if((rcap != TK_TAG) && (rcap != tcap))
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

static ast_t* consume_single(ast_t* type, token_id ccap, bool allow_ephemeral,
  ast_t* pos)
{
  type = ast_dup(type);
  token_id tcap = type_cap(type);
  token_id teph = type_eph(type);

  switch(teph)
  {
    case TK_NONE:
      type_set_eph(type, TK_EPHEMERAL);
      break;

    case TK_ALIASED:
      if(ccap == TK_ALIASED)
        type_set_eph(type, TK_NONE);
      break;

    case TK_EPHEMERAL:
      switch(tcap)
      {
        case TK_ISO:
        case TK_TRN:
          if(!allow_ephemeral)
          {
            ast_free_unattached(type);
            return NULL;
          }

        default: {}
      }

    default: {}
  }

  if((ccap != TK_NONE) && (ccap != TK_ALIASED))
  {
    // We're only modifying the cap, not the type, so the bounds are the same.
    if(!is_cap_sub_cap_bound(tcap, type_eph(type), ccap, TK_NONE))
    {
      ast_free_unattached(type);
      return NULL;
    }

    pony_assert(pos != NULL);
    type_convert(type, CAPENTRY_CONSUME, ccap, ccap, TK_NONE, teph, pos);
  }

  return type;
}

ast_t* alias(ast_t* type, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    {
      // alias each element
      ast_t* r_type = ast_from(type, ast_id(type));
      ast_t* child = ast_child(type);

      while(child != NULL)
      {
        ast_append(r_type, alias(child, opt));
        child = ast_sibling(child);
      }

      return r_type;
    }

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
      return alias_single(type);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return NULL;

      ast_t* result = alias(unfolded, opt);

      if(result != unfolded)
        ast_free_unattached(unfolded);

      return result;
    }

    case TK_ARROW:
    {
      // Alias just the right side. The left side is either 'this' or a type
      // parameter, and stays the same.
      AST_GET_CHILDREN(type, left, right);

      // For val, box, and tag viewpoints, K->A is self-aliasing for every
      // instantiation of A, so alias(K->A) = K->A and the arrow is returned
      // unchanged. These viewpoints yield only self-aliasing caps: val yields
      // val, tag, or #share; box yields those plus box; tag yields only tag.
      // Aliasing inside the arrow instead gives K->(A!), an over-conservative
      // result: e.g. for val with A=iso, val->(iso!) = val->tag = tag, but the
      // correct (val->iso)! = val! = val.
      switch(ast_id(left))
      {
        case TK_VAL:
        case TK_BOX:
        case TK_TAG:
          return type;

        default: {}
      }

      BUILD(r_type, type,
        NODE(TK_ARROW,
          TREE(left)
          TREE(alias(right, opt))));

      return r_type;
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

// Whether an intersection's members have compatible capabilities: every
// pair of members must be compatible, and so must the members of each
// member that is a type alias of an intersection. `is_compat_type` on an
// aliased intersection compares each of its members with the other
// argument, not those members with each other.
static bool isect_compatible(ast_t* isect, bool allow_ephemeral,
  pass_opt_t* opt)
{
  for(ast_t* a = ast_child(isect); a != NULL; a = ast_sibling(a))
  {
    if(ast_id(a) == TK_TYPEALIASREF)
    {
      ast_t* unfolded = typealias_unfold(a);

      if(unfolded != NULL)
      {
        bool ok = (ast_id(unfolded) != TK_ISECTTYPE) ||
          isect_compatible(unfolded, allow_ephemeral, opt);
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
  // A type parameter constrained by `box` or `tag` keeps the modifier as
  // written. The compiler accepts a `trn` type argument for such a
  // constraint (ponylang/ponyc#7421), which aliasing changes, so `!` can't
  // be dropped there.
  //
  // An alias reference without a capability keeps the modifier too: a bare
  // `^` or `!` on it applies to its expansion, which is what this computes.
  // A recursive alias then isn't unfolded inside its own unfold. `!` after
  // `^` has no single modifier, so that case unfolds.
  bool param = (ast_id(type) == TK_TYPEPARAMREF) &&
    ((type_cap(type) == TK_BOX) || (type_cap(type) == TK_TAG) ||
      typealias_keeps_written_modifiers());
  bool bare_ref = (ast_id(type) == TK_TYPEALIASREF) &&
    (ast_id(ast_childidx(type, 2)) == TK_NONE);

  if((param || bare_ref) && ((eph == TK_EPHEMERAL) || (eph == TK_ALIASED)))
  {
    token_id written = type_eph(type);
    token_id combined;
    bool known = true;

    if((written == TK_NONE) || (written == eph))
      combined = eph;
    else if(written == TK_ALIASED)
      combined = TK_ALIASED;
    else if(param)
      combined = TK_NONE;
    else
      known = false;

    if(known)
    {
      if(combined == written)
        return type;

      ast_t* r_type = ast_dup(type);
      type_set_eph(r_type, combined);
      return r_type;
    }
  }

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

ast_t* consume_type(ast_t* type, token_id cap, bool allow_ephemeral,
  ast_t* pos, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_DONTCARETYPE:
      return type;

    case TK_ISECTTYPE:
    {
      if(!isect_compatible(type, allow_ephemeral, opt))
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
        ast_t* r_right = consume_type(child, cap, allow_ephemeral, pos,
          opt);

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
      return consume_single(type, cap, allow_ephemeral, pos);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return NULL;

      ast_t* result = consume_type(unfolded, cap, allow_ephemeral, pos,
        opt);

      if(result != unfolded)
        ast_free_unattached(unfolded);

      return result;
    }

    case TK_ARROW:
    {
      // Consume just the right side. The left side is either 'this' or a type
      // parameter, and stays the same.
      AST_GET_CHILDREN(type, left, right);

      // The value's capability is what the viewpoint gives, not the right
      // side's, so a capability can only be consumed to if the viewpoint's
      // upper bound allows it.
      if((cap != TK_NONE) && (cap != TK_ALIASED))
      {
        ast_t* upper = viewpoint_upper(type, opt);

        if(upper == NULL)
          return NULL;

        // Only the bound's capability matters here. Replace its recorded
        // changes with the capability they give, so the call below doesn't
        // record a conversion after a view, which a type parameter reference
        // can't hold.
        type_normalize_caps(upper);
        ast_t* c_upper = consume_type(upper, cap, allow_ephemeral, pos, opt);

        if(c_upper != upper)
          ast_free_unattached(c_upper);

        ast_free_unattached(upper);

        if(c_upper == NULL)
          return NULL;
      }

      ast_t* r_right = consume_type(right, cap, allow_ephemeral, pos,
        opt);
      if (r_right == NULL)
      {
        return NULL;
      }

      BUILD(r_type, type,
        NODE(TK_ARROW,
        TREE(left)
        TREE(r_right)));

      return r_type;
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
      // recover just the right side. the left side is either 'this' or a type
      // parameter, and stays the same.
      AST_GET_CHILDREN(type, left, right);

      // The value's capability is what the viewpoint gives, not the right
      // side's, so the value can only be recovered if the viewpoint's upper
      // bound can be.
      ast_t* upper = viewpoint_upper(type, opt);

      if(upper == NULL)
        return NULL;

      // Only the bound's capability matters here. Replace its recorded
      // changes with the capability they give, so the call below doesn't
      // record a conversion after a view, which a type parameter reference
      // can't hold.
      type_normalize_caps(upper);
      recovery_t state = (tuple_elem_recover != NULL) ?
        *tuple_elem_recover : RECOVERY_NONE;
      ast_t* r_upper = recover_type_inner(upper, cap, pos, opt,
        (tuple_elem_recover != NULL) ? &state : NULL);

      if((r_upper != NULL) && (r_upper != upper))
        ast_free_unattached(r_upper);

      ast_free_unattached(upper);

      if(r_upper == NULL)
        return NULL;

      ast_t* r_right = recover_type_inner(right, cap, pos, opt,
        tuple_elem_recover);

      if(r_right == NULL)
        return NULL;

      ast_t* r_type = ast_from(type, TK_ARROW);
      ast_add(r_type, r_right);
      ast_add(r_type, left);
      return r_type;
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

ast_t* chain_type(ast_t* type, token_id fun_cap, bool recovered_call,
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
        ast_append(c_type, chain_type(child, fun_cap, recovered_call, pos,
          opt));
        child = ast_sibling(child);
      }

      return c_type;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return NULL;

      ast_t* result = chain_type(unfolded, fun_cap, recovered_call, pos,
        opt);

      if(result != unfolded)
        ast_free_unattached(unfolded);

      return result;
    }

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    {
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

      // If the call was auto-recovered, no alias can exist outside of the
      // object's isolation boundary.
      if(recovered_call)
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
              return alias(alias(type, opt), opt);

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
              return alias(alias(type, opt), opt);

            default: {}
          }
          break;

        default:
          pony_assert(false);
          return NULL;
      }

      ast_t* c_type = ast_dup(type);
      type_convert(c_type, CAPENTRY_CHAIN, fun_cap, fun_cap,
        recovered_call ? TK_TRUE : TK_FALSE, type_eph(c_type), pos);
      type_set_eph(c_type, TK_NONE);
      return c_type;
    }

    case TK_ARROW:
    {
      // Chain just the right side. the left side is either 'this' or a type
      // parameter, and stays the same.
      AST_GET_CHILDREN(type, left, right);
      ast_t* c_right = chain_type(right, fun_cap, recovered_call, pos,
        opt);

      ast_t* c_type = ast_from(type, TK_ARROW);
      ast_add(c_type, c_right);
      ast_add(c_type, left);
      return c_type;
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

    case TK_ARROW:
    {
      AST_GET_CHILDREN(type, left, right);

      // Determine if the left side has a generic cap that needs
      // case-splitting. For generic caps, viewpoint_upper computes a single
      // bound that can incorrectly classify non-sendable types as sendable
      // (e.g. this->(T #any !) with box receiver upper-bounds to tag, which
      // is sendable, but ref->(T #any !) = T #alias which is not).
      //
      // Case-splitting enumerates the concrete capabilities the left side
      // could be and checks sendability for each, as viewpoint_reifythis and
      // viewpoint_reifytypeparam do for subtyping. Unlike viewpoint_reifythis,
      // it keeps ref for `this` in a primitive, because the check of box->T
      // for a generic T is not exact and the ref case covers it.
      token_id concrete_caps[6];
      int num_caps = 0;

      switch(ast_id(left))
      {
        case TK_THISTYPE:
          concrete_caps[0] = TK_REF;
          concrete_caps[1] = TK_VAL;
          concrete_caps[2] = TK_BOX;
          num_caps = 3;
          break;

        case TK_NOMINAL:
        case TK_TYPEPARAMREF:
        case TK_TYPEALIASREF:
        {
          switch(type_cap(left))
          {
            case TK_CAP_READ:
              concrete_caps[0] = TK_REF;
              concrete_caps[1] = TK_VAL;
              concrete_caps[2] = TK_BOX;
              num_caps = 3;
              break;

            case TK_CAP_SEND:
              concrete_caps[0] = TK_ISO;
              concrete_caps[1] = TK_VAL;
              concrete_caps[2] = TK_TAG;
              num_caps = 3;
              break;

            case TK_CAP_SHARE:
              concrete_caps[0] = TK_VAL;
              concrete_caps[1] = TK_TAG;
              num_caps = 2;
              break;

            case TK_CAP_ALIAS:
              concrete_caps[0] = TK_REF;
              concrete_caps[1] = TK_VAL;
              concrete_caps[2] = TK_BOX;
              concrete_caps[3] = TK_TAG;
              num_caps = 4;
              break;

            case TK_CAP_ANY:
              concrete_caps[0] = TK_ISO;
              concrete_caps[1] = TK_TRN;
              concrete_caps[2] = TK_REF;
              concrete_caps[3] = TK_VAL;
              concrete_caps[4] = TK_BOX;
              concrete_caps[5] = TK_TAG;
              num_caps = 6;
              break;

            default:
              break;
          }
          break;
        }

        default:
          break;
      }

      if(num_caps == 0)
      {
        // Single concrete cap: use viewpoint_upper directly.
        ast_t* upper = viewpoint_upper(type, opt);

        if(upper == NULL)
          return false;

        bool ok = sendable(upper, opt);
        ast_free_unattached(upper);
        return ok;
      }

      // Generic cap: check that ALL concrete instantiations are sendable.
      for(int i = 0; i < num_caps; i++)
      {
        ast_t* temp_left = ast_from(left, concrete_caps[i]);

        BUILD(temp_arrow, type,
          NODE(TK_ARROW,
            TREE(temp_left)
            TREE(ast_dup(right))));

        ast_t* upper = viewpoint_upper(temp_arrow, opt);
        ast_free_unattached(temp_arrow);

        if(upper == NULL)
          return false;

        bool ok = sendable(upper, opt);
        ast_free_unattached(upper);

        if(!ok)
          return false;
      }

      return true;
    }

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
      return cap_sendable(type_cap(type));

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

