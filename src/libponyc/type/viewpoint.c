#include "viewpoint.h"
#include "alias.h"
#include "assemble.h"
#include "cap.h"
#include "type_assume.h"
#include "typealias.h"
#include "typeparam.h"
#include "../ast/astbuild.h"
#include "ponyassert.h"

enum
{
  VIEW_UPPER_NO,
  VIEW_UPPER_YES,
  VIEW_UPPER_FORCE
};

// flatten.c's defer_adapted records the types this removes from a reduced
// arrow: it follows how this unfolds alias references, adapts each member of
// a union, intersection or tuple, and keeps nominal types whole. A change to
// any of those needs the same change there.
static ast_t* viewpoint_type_impl(ast_t* l_type, ast_t* r_type,
  pass_opt_t* opt)
{
  int upper = VIEW_UPPER_NO;

  switch(ast_id(r_type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    {
      // Adapt each element.
      ast_t* type = ast_from(r_type, ast_id(r_type));
      ast_t* child = ast_child(r_type);

      while(child != NULL)
      {
        ast_append(type, viewpoint_type(l_type, child, opt));
        child = ast_sibling(child);
      }

      return type;
    }

    case TK_TYPEPARAMREF:
      upper = VIEW_UPPER_NO;
      break;

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(r_type);

      if(unfolded == NULL)
        return NULL;

      ast_t* result = viewpoint_type(l_type, unfolded, opt);
      ast_free_unattached(unfolded);
      return result;
    }

    case TK_NOMINAL:
    {
      switch(type_cap(r_type))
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
      break;
    }

    case TK_ARROW:
      break;

    default:
      pony_assert(0);
      return NULL;
  }

  switch(ast_id(l_type))
  {
    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    {
      switch(type_cap(l_type))
      {
        case TK_REF:
          // ref->T = T
          return ast_dup(r_type);

        case TK_CAP_SEND:
        case TK_CAP_SHARE:
        case TK_CAP_READ:
        case TK_CAP_ALIAS:
        case TK_CAP_ANY:
          // Don't compact through an unknown refcap.
          if(upper == VIEW_UPPER_YES)
            upper = VIEW_UPPER_NO;
          break;

        default: {}
      }
      break;
    }

    case TK_THISTYPE:
      if(upper == VIEW_UPPER_YES)
        upper = VIEW_UPPER_NO;
      break;

    case TK_ISO:
    case TK_TRN:
    case TK_REF:
    case TK_VAL:
    case TK_BOX:
    case TK_TAG:
      break;

    case TK_ARROW:
    {
      // (T1->T2)->T3 --> T1->(T2->T3)
      AST_GET_CHILDREN(l_type, left, right);
      ast_t* r_right = viewpoint_type(right, r_type, opt);
      return viewpoint_type(left, r_right, opt);
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(l_type);

      if(unfolded == NULL)
        return NULL;

      ast_t* result = viewpoint_type(unfolded, r_type, opt);
      ast_free_unattached(unfolded);
      return result;
    }

    default:
      pony_assert(0);
      return NULL;
  }

  BUILD(arrow, l_type,
    NODE(TK_ARROW, TREE(ast_dup(l_type)) TREE(ast_dup(r_type))));

  if(upper != VIEW_UPPER_NO)
  {
    ast_t* arrow_upper = viewpoint_upper(arrow, opt);

    if(arrow_upper == NULL)
      return arrow;

    if(arrow != arrow_upper)
    {
      ast_free_unattached(arrow);
      arrow = arrow_upper;
    }
  }

  return arrow;
}

ast_t* viewpoint_type(ast_t* l_type, ast_t* r_type, pass_opt_t* opt)
{
  // Cycle base case for ASSUME_VIEWPOINT: viewpoint adaptation of a
  // self-reference propagates the rhs identity. ast_dup so callers that
  // re-parent the result via ast_append don't detach r_type from its
  // current parent.
  if(!type_assume_enter(TYPE_ASSUME_VIEWPOINT, l_type, r_type))
    return ast_dup(r_type);

  ast_t* result = viewpoint_type_impl(l_type, r_type, opt);
  type_assume_leave(TYPE_ASSUME_VIEWPOINT);
  return result;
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
    case TK_REF:
    case TK_VAL:
    case TK_BOX:
    case TK_TAG:
    case TK_THISTYPE:
      ok = true;
      break;

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
      ok = (type_eph(left) != TK_EPHEMERAL);
      break;

    default: {}
  }

  if(unfolded != NULL)
    ast_free_unattached(unfolded);

  return ok;
}

// `consume_type(TK_ARROW)` places `^` on the rightmost leaf, and `alias()`
// only aliases that leaf. Consuming a sendable arrow is therefore sound only
// when every left origin is simple and non-ephemeral and the rightmost leaf
// is `iso` or `#send`; otherwise `alias()` would leave an ephemeral or
// isolated left side unaliased and allow duplicating an `iso`.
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

static ast_t* viewpoint_extract_isolated(token_id l_cap, ast_t* r_type,
  pass_opt_t* opt)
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
        ast_t* elem = viewpoint_extract_isolated(l_cap, child, opt);

        if(elem == NULL)
        {
          ast_free_unattached(res);
          return NULL;
        }

        ast_append(res, elem);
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

      ast_t* res = viewpoint_extract_isolated(l_cap, unfolded, opt);
      ast_free_unattached(unfolded);
      return res;
    }

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    {
      token_id r_cap = type_cap(r_type);
      token_id r_eph = type_eph(r_type);
      cap_aliasing(&r_cap, &r_eph);

      switch(r_cap)
      {
        case TK_ISO:
        case TK_CAP_SEND:
          return consume_type_owned(r_type, opt);

        case TK_VAL:
        case TK_TAG:
        case TK_CAP_SHARE:
          if(type_eph(r_type) == TK_NONE)
            return ast_dup(r_type);

          // Adapt modified capabilities (`iso!`, `#send!`, `val^`) through
          // `val->` so `!` adapts as `tag`/`#share` and `^` drops.
          return viewpoint_extract_with_cap(TK_VAL, r_type, opt);

        case TK_TRN:
          // `iso ▷ trn` and `trn ▷ trn` both yield `val`.
          return viewpoint_extract_with_cap(TK_VAL, r_type, opt);

        case TK_REF:
        case TK_BOX:
        case TK_CAP_READ:
        case TK_CAP_ALIAS:
        case TK_CAP_ANY:
          return viewpoint_extract_iso_box(l_cap, r_type, opt);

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

      if(viewpoint_possible_caps(r_type, caps, ephs, &count) && (count > 0))
      {
        bool has_iso = false;
        bool has_trn = false;
        bool has_ref_or_box = false;

        for(int i = 0; i < count; i++)
        {
          token_id c = caps[i];
          token_id e = ephs[i];
          cap_aliasing(&c, &e);

          switch(c)
          {
            case TK_ISO:
              has_iso = true;
              break;

            case TK_TRN:
              has_trn = true;
              break;

            case TK_REF:
            case TK_BOX:
              has_ref_or_box = true;
              break;

            case TK_VAL:
            case TK_TAG:
              break;

            default:
              has_ref_or_box = true;
              break;
          }
        }

        if(!has_trn && !has_ref_or_box)
        {
          if(!has_iso)
            return ast_dup(r_type);

          if(arrow_rightmost_is_iso_or_send(r_type))
            return consume_type_owned(r_type, opt);
        }
        else if(!has_iso && !has_ref_or_box)
        {
          return viewpoint_extract_with_cap(TK_VAL, r_type, opt);
        }
      }

      return viewpoint_extract_iso_box(l_cap, r_type, opt);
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

ast_t* viewpoint_extract(ast_t* l_type, ast_t* r_type, pass_opt_t* opt)
{
  switch(ast_id(l_type))
  {
    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(l_type);

      if(unfolded == NULL)
        return NULL;

      ast_t* result = viewpoint_extract(unfolded, r_type, opt);
      ast_free_unattached(unfolded);
      return result;
    }

    case TK_ISO:
    case TK_TRN:
      return viewpoint_extract_isolated(ast_id(l_type), r_type, opt);

    case TK_REF:
      return consume_type_owned(r_type, opt);

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    {
      token_id l_cap = type_cap(l_type);
      token_id l_eph = type_eph(l_type);
      cap_aliasing(&l_cap, &l_eph);

      if(((l_cap == TK_ISO) || (l_cap == TK_TRN)) && (l_eph == TK_NONE))
        return viewpoint_extract_isolated(l_cap, r_type, opt);

      if(l_cap == TK_REF)
        return consume_type_owned(r_type, opt);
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

ast_t* viewpoint_upper(ast_t* type, pass_opt_t* opt)
{
  // T = N | A
  // s = {k}
  // upper(s p'->T k p) = isect[k' in s](T (k'->k) eph(s, p', p))
  // eph(s, p', p) = { unalias(p) if p' = ^, forall k in s . k in {iso, trn}
  //                 { p          otherwise
  pony_assert(ast_id(type) == TK_ARROW);
  AST_GET_CHILDREN(type, left, right);
  ast_t* r_right = right;

  switch(ast_id(right))
  {
    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
      break;

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(right);

      if(unfolded == NULL)
        return NULL;

      ast_t* result = viewpoint_type(left, unfolded, opt);
      ast_free_unattached(unfolded);
      return result;
    }

    case TK_ARROW:
      // Arrow types are right associative.
      r_right = viewpoint_upper(right, opt);

      if(r_right == NULL)
        return NULL;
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
      break;

    case TK_THISTYPE:
      l_cap = TK_BOX;
      break;

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    {
      l_cap = type_cap(left);
      l_eph = type_eph(left);
      break;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(left);

      if(unfolded == NULL)
      {
        if(r_right != right)
          ast_free_unattached(r_right);

        return NULL;
      }

      ast_t* result = viewpoint_type(unfolded, r_right, opt);

      if(r_right != right)
        ast_free_unattached(r_right);

      ast_free_unattached(unfolded);
      return result;
    }

    default:
      pony_assert(0);
      return NULL;
  }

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

  if(r_right != right)
    ast_free_unattached(r_right);

  return rr_right;
}

ast_t* viewpoint_lower(ast_t* type, pass_opt_t* opt)
{
  // T = N | A
  // s = {k}
  // upper(s p'->T k p) = union[k' in s](T (k'->k) eph(s, p', p))
  // eph(s, p', p) = { unalias(p) if p' = ^, exists k in s . k in {iso, trn}
  //                 { p          otherwise
  pony_assert(ast_id(type) == TK_ARROW);
  AST_GET_CHILDREN(type, left, right);
  ast_t* r_right = right;

  switch(ast_id(right))
  {
    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
      break;

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(right);

      if(unfolded == NULL)
        return NULL;

      ast_t* result = viewpoint_type(left, unfolded, opt);
      ast_free_unattached(unfolded);
      return result;
    }

    case TK_ARROW:
      // Arrow types are right associative.
      r_right = viewpoint_lower(right, opt);

      if(r_right == NULL)
        return NULL;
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
      break;

    case TK_THISTYPE:
      l_cap = TK_CAP_READ;
      break;

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    {
      l_cap = type_cap(left);
      l_eph = type_eph(left);
      break;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(left);

      if(unfolded == NULL)
      {
        if(r_right != right)
          ast_free_unattached(r_right);

        return NULL;
      }

      ast_t* result = viewpoint_type(unfolded, r_right, opt);

      if(r_right != right)
        ast_free_unattached(r_right);

      ast_free_unattached(unfolded);
      return result;
    }

    default:
      pony_assert(0);
      return NULL;
  }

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

  if(r_right != right)
    ast_free_unattached(r_right);

  return rr_right;
}

static void replace_type(ast_t** astp, ast_t* target, ast_t* with, pass_opt_t* opt)
{
  ast_t* ast = *astp;
  ast_t* child = ast_child(ast);

  while(child != NULL)
  {
    replace_type(&child, target, with, opt);
    child = ast_sibling(child);
  }

  ast_t* node_type = ast_type(ast);

  if(node_type != NULL)
    replace_type(&node_type, target, with, opt);

  if(ast_id(ast) == ast_id(target))
  {
    switch(ast_id(target))
    {
      case TK_THISTYPE:
        // Replace `this`.
        ast_replace(astp, ast_dup(with));
        break;

      case TK_TYPEPARAMREF:
      {
        // Match by start capability and typeparam_root (lambda-copied
        // defs, #2820) so occurrences already split (e.g. T val) stay
        // unchanged.
        ast_t* target_def = (ast_t*)ast_data(target);
        ast_t* left_def = (ast_t*)ast_data(ast);
        token_id eph = type_eph(ast);

        if(type_start_cap(ast) == type_start_cap(target))
        {
          ast_t* left_root = typeparam_root(left_def);

          if(typeparam_root(target_def) == left_root)
          {
            ast_t* a_with = with;

            switch(eph)
            {
              case TK_EPHEMERAL:
              {
                ast_t* c_with = consume_type(with, TK_NONE, true, NULL, opt);
                if (c_with != NULL)
                {
                  a_with = c_with;
                }
                break;
              }

              case TK_ALIASED:
                a_with = alias(with, opt);
                break;

              default: {}
            }

            if(a_with == with)
              a_with = ast_dup(with);

            if((ast_id(a_with) == TK_TYPEPARAMREF) &&
              (typeparam_root((ast_t*)ast_data(a_with)) == left_root))
              ast_setdata(a_with, left_def);

            // The occurrence's recorded changes apply on top of the split.
            if((ast_id(a_with) == TK_TYPEPARAMREF) && !cap_series_empty(ast))
              cap_series_append(a_with, ast);

            ast_replace(astp, a_with);
          }
        }
        break;
      }

      default:
        pony_assert(0);
    }
  } else if(ast_id(ast) == TK_ARROW) {
    // Recalculate all arrow types.
    AST_GET_CHILDREN(ast, left, right);
    ast_t* r_type = viewpoint_type(left, right, opt);
    ast_replace(astp, r_type);
  }
}

static ast_t* viewpoint_replace(ast_t* ast, ast_t* target, ast_t* with,
  bool duplicate, pass_opt_t* opt)
{
  // Target is thistype or a typeparamref. With is a type (when replacing
  // `this` in a reified method signature) or a single capability (when
  // typechecking arrow types).
  pony_assert(
    (ast_id(target) == TK_THISTYPE) ||
    (ast_id(target) == TK_TYPEPARAMREF));

  ast_t* r_ast;

  if(duplicate)
    r_ast = ast_dup(ast);
  else
    r_ast = ast;

  replace_type(&r_ast, target, with, opt);
  return r_ast;
}

ast_t* viewpoint_replacethis(ast_t* ast, ast_t* with, bool duplicate, pass_opt_t* opt)
{
  ast_t* thistype = ast_from(ast, TK_THISTYPE);
  ast_t* r_ast = viewpoint_replace(ast, thistype, with, duplicate, opt);
  ast_free_unattached(thistype);
  return r_ast;
}

static void replace_typeparam(ast_t* tuple, ast_t* type, ast_t* typeparamref,
  pass_opt_t* opt, token_id cap)
{
  // The split states only what the type argument is. Each occurrence keeps
  // its own recorded changes and ^/! modifier, which replace_type applies on
  // top.
  ast_t* r_tp = ast_dup(typeparamref);
  type_clear_changes(r_tp);
  type_set_start_cap(r_tp, cap);
  type_set_eph(r_tp, TK_NONE);
  ast_t* r_type = viewpoint_replace(type, typeparamref, r_tp, true, opt);
  ast_free_unattached(r_tp);
  ast_append(tuple, r_type);
}

ast_t* viewpoint_this_as_receiver(ast_t* type, pass_opt_t* opt)
{
  ast_t* this_cap = ast_from(type, cap_for_this(&opt->check));
  ast_t* r_type = viewpoint_replacethis(type, this_cap, true, opt);
  ast_free_unattached(this_cap);
  return r_type;
}

ast_t* viewpoint_reifytypeparam(ast_t* type, ast_t* typeparamref, pass_opt_t* opt)
{
  pony_assert(ast_id(typeparamref) == TK_TYPEPARAMREF);
  // A case split enumerates what the type argument's capability can be,
  // which is the start.
  switch(type_start_cap(typeparamref))
  {
    case TK_ISO:
    case TK_TRN:
    case TK_REF:
    case TK_VAL:
    case TK_BOX:
    case TK_TAG:
      return NULL;

    case TK_CAP_SEND:
    {
      ast_t* tuple = ast_from(type, TK_TUPLETYPE);
      replace_typeparam(tuple, type, typeparamref, opt, TK_ISO);
      replace_typeparam(tuple, type, typeparamref, opt, TK_VAL);
      replace_typeparam(tuple, type, typeparamref, opt, TK_TAG);
      return tuple;
    }

    case TK_CAP_SHARE:
    {
      ast_t* tuple = ast_from(type, TK_TUPLETYPE);
      replace_typeparam(tuple, type, typeparamref, opt, TK_VAL);
      replace_typeparam(tuple, type, typeparamref, opt, TK_TAG);
      return tuple;
    }

    case TK_CAP_READ:
    {
      ast_t* tuple = ast_from(type, TK_TUPLETYPE);
      replace_typeparam(tuple, type, typeparamref, opt, TK_REF);
      replace_typeparam(tuple, type, typeparamref, opt, TK_VAL);
      replace_typeparam(tuple, type, typeparamref, opt, TK_BOX);
      return tuple;
    }

    case TK_CAP_ALIAS:
    {
      ast_t* tuple = ast_from(type, TK_TUPLETYPE);
      replace_typeparam(tuple, type, typeparamref, opt, TK_REF);
      replace_typeparam(tuple, type, typeparamref, opt, TK_VAL);
      replace_typeparam(tuple, type, typeparamref, opt, TK_BOX);
      replace_typeparam(tuple, type, typeparamref, opt, TK_TAG);
      return tuple;
    }

    case TK_CAP_ANY:
    {
      ast_t* tuple = ast_from(type, TK_TUPLETYPE);
      replace_typeparam(tuple, type, typeparamref, opt, TK_ISO);
      replace_typeparam(tuple, type, typeparamref, opt, TK_TRN);
      replace_typeparam(tuple, type, typeparamref, opt, TK_REF);
      replace_typeparam(tuple, type, typeparamref, opt, TK_VAL);
      replace_typeparam(tuple, type, typeparamref, opt, TK_BOX);
      replace_typeparam(tuple, type, typeparamref, opt, TK_TAG);
      return tuple;
    }

    default: {}
  }

  pony_assert(0);
  return NULL;
}

bool viewpoint_this_can_be_ref(pass_opt_t* opt)
{
  // Without a typechecker frame, `this` might be ref.
  if((opt == NULL) || opt->check.comparing_methods)
    return true;

  // A primitive is never ref, so in its box methods `this` is val or box. An
  // object literal with no fields is also a primitive, but types it takes
  // from the method it is written in, such as type parameter constraints and
  // iftype narrowings, can hold that method's `this`, which can be ref.
  ast_t* entity = opt->check.frame->type;
  return (entity == NULL) || (ast_id(entity) != TK_PRIMITIVE) ||
    ast_checkflag(entity, AST_FLAG_OBJECT_LITERAL);
}

ast_t* viewpoint_reifythis(ast_t* type, pass_opt_t* opt)
{
  ast_t* tuple = ast_from(type, TK_TUPLETYPE);

  if(viewpoint_this_can_be_ref(opt))
  {
    ast_t* this_ref = ast_from(type, TK_REF);
    ast_append(tuple, viewpoint_replacethis(type, this_ref, true, opt));
    ast_free_unattached(this_ref);
  }

  ast_t* this_val = ast_from(type, TK_VAL);
  ast_append(tuple, viewpoint_replacethis(type, this_val, true, opt));
  ast_free_unattached(this_val);

  ast_t* this_box = ast_from(type, TK_BOX);
  ast_append(tuple, viewpoint_replacethis(type, this_box, true, opt));
  ast_free_unattached(this_box);

  return tuple;
}

static bool reify_arrow_impl(ast_t* a, ast_t* b, ast_t** r_a, ast_t** r_b,
  pass_opt_t* opt)
{
  pony_assert(ast_id(a) == TK_ARROW);
  pony_assert((b == NULL) == (r_b == NULL));

  ast_t* test = a;

  while(ast_id(test) == TK_ARROW)
  {
    AST_GET_CHILDREN(test, left, right);

    switch(ast_id(left))
    {
      case TK_THISTYPE:
      {
        *r_a = viewpoint_reifythis(a, opt);
        if(r_b != NULL)
          *r_b = viewpoint_reifythis(b, opt);
        return true;
      }

      case TK_TYPEPARAMREF:
      {
        ast_t* r = viewpoint_reifytypeparam(a, left, opt);

        if(r == NULL)
          break;

        *r_a = r;
        if(r_b != NULL)
          *r_b = viewpoint_reifytypeparam(b, left, opt);
        return true;
      }

      default: {}
    }

    test = right;
  }

  if(ast_id(test) == TK_TYPEPARAMREF)
  {
    ast_t* r = viewpoint_reifytypeparam(a, test, opt);

    if(r == NULL)
      return false;

    *r_a = r;
    if(r_b != NULL)
      *r_b = viewpoint_reifytypeparam(b, test, opt);
    return true;
  }

  return false;
}

ast_t* viewpoint_reifyarrow(ast_t* type, pass_opt_t* opt)
{
  ast_t* r_a = NULL;

  if(!reify_arrow_impl(type, NULL, &r_a, NULL, opt))
    return NULL;

  return r_a;
}

bool viewpoint_reifyarrow_with(ast_t* arrow, ast_t* other, ast_t** r_arrow,
  ast_t** r_other, pass_opt_t* opt)
{
  return reify_arrow_impl(arrow, other, r_arrow, r_other, opt);
}

bool viewpoint_reifypair(ast_t* a, ast_t* b, ast_t** r_a, ast_t** r_b,
  pass_opt_t* opt)
{
  pony_assert(ast_id(b) == TK_ARROW);
  return reify_arrow_impl(a, b, r_a, r_b, opt);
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

bool viewpoint_possible_caps(ast_t* type, token_id* caps, token_id* ephs,
  int* count)
{
  token_id members[6];

  switch(ast_id(type))
  {
    case TK_ISO:
    case TK_TRN:
    case TK_REF:
    case TK_VAL:
    case TK_BOX:
    case TK_TAG:
      return add_cap_pair(ast_id(type), TK_NONE, caps, ephs, count);

    case TK_THISTYPE:
    {
      // `this` is the receiver: ref, val or box, or iso or trn in an iso or
      // trn method. For any right side, iso->R and trn->R are at least as
      // safe to move and as sendable as ref->R, so ref stands in for them.
      int n = cap_set_members(TK_CAP_READ, members);

      for(int i = 0; i < n; i++)
      {
        if(!add_cap_pair(members[i], TK_NONE, caps, ephs, count))
          return false;
      }

      return true;
    }

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    {
      int n = cap_set_members(type_cap(type), members);

      for(int i = 0; i < n; i++)
      {
        if(!add_cap_pair(members[i], type_eph(type), caps, ephs, count))
          return false;
      }

      return true;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(!viewpoint_possible_caps(child, caps, ephs, count))
          return false;
      }

      return true;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return false;

      bool ok = viewpoint_possible_caps(unfolded, caps, ephs, count);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_ARROW:
    {
      AST_GET_CHILDREN(type, left, right);
      token_id l_caps[CAP_SPLIT_MAX];
      token_id l_ephs[CAP_SPLIT_MAX];
      token_id r_caps[CAP_SPLIT_MAX];
      token_id r_ephs[CAP_SPLIT_MAX];
      int l_count = 0;
      int r_count = 0;

      if(!viewpoint_possible_caps(left, l_caps, l_ephs, &l_count) ||
        !viewpoint_possible_caps(right, r_caps, r_ephs, &r_count))
        return false;

      for(int i = 0; i < l_count; i++)
      {
        for(int j = 0; j < r_count; j++)
        {
          token_id cap = r_caps[j];
          token_id eph = r_ephs[j];

          if(!cap_view_upper(l_caps[i], l_ephs[i], &cap, &eph) ||
            !add_cap_pair(cap, eph, caps, ephs, count))
            return false;
        }
      }

      return true;
    }

    default: {}
  }

  return false;
}
