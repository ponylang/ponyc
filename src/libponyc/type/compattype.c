#include "compattype.h"
#include "cap.h"
#include "typealias.h"
#include "viewpoint.h"
#include "ponyassert.h"

static bool is_nominal_compat_nominal(ast_t* a, ast_t* b, bool allow_ephemeral)
{
  // k1 ~ k2
  // ---
  // N1 k1 ~ N2 k2
  AST_GET_CHILDREN(a, a_pkg, a_id, a_typeparams);
  token_id a_cap = type_cap(a);
  token_id a_eph = type_eph(a);
  AST_GET_CHILDREN(b, b_pkg, b_id, b_typeparams);
  token_id b_cap = type_cap(b);
  token_id b_eph = type_eph(b);

  return is_cap_compat_cap(a_cap, a_eph,
    b_cap, b_eph, allow_ephemeral);
}

static bool is_nominal_compat_typeparam(ast_t* a, ast_t* b,
  bool allow_ephemeral)
{
  // k1 ~ k2
  // ---
  // N1 k1 ~ A2 k2
  AST_GET_CHILDREN(a, a_pkg, a_id, a_typeparams);
  token_id a_cap = type_cap(a);
  token_id a_eph = type_eph(a);
  AST_GET_CHILDREN(b, b_id);
  token_id b_cap = type_cap(b);
  token_id b_eph = type_eph(b);

  return is_cap_compat_cap(a_cap, a_eph,
    b_cap, b_eph, allow_ephemeral);
}

static bool is_typeparam_compat_typeparam(ast_t* a, ast_t* b,
  bool allow_ephemeral)
{
  // k1 ~ k2
  // ---
  // A1 k1 ~ A2 k2
  AST_GET_CHILDREN(a, a_id);
  token_id a_cap = type_cap(a);
  token_id a_eph = type_eph(a);
  AST_GET_CHILDREN(b, b_id);
  token_id b_cap = type_cap(b);
  token_id b_eph = type_eph(b);

  return is_cap_compat_cap(a_cap, a_eph,
    b_cap, b_eph, allow_ephemeral);
}

// Grammar for arrow compatibility rules below:
// S = this | A {#read, #send, #share, #alias, #any}
// K = N k | A {iso, trn, ref, val, box, tag} | K->K | (empty)
// L = S | K
// T = N k | A k | L->T

static bool is_arrow_compat_nominal(ast_t* a, ast_t* b, bool allow_ephemeral,
  pass_opt_t* opt)
{
  // Generic viewpoints must be case-split before falling back to lowerbound:
  // lowerbound can be ephemeral (e.g. trn->#read gives trn^, which falsely
  // rejects box when !allow_ephemeral and falsely accepts trn when
  // allow_ephemeral despite val !~ trn) or absent (e.g. this->A trn).
  //
  // forall K' in S . T1->T2 {S |-> K'} ~ N k
  // ---
  // T1->T2 ~ N k
  ast_t* r_a = viewpoint_reifyarrow(a, opt);

  if(r_a != NULL)
  {
    bool ok = true;

    for(ast_t* child = ast_child(r_a);
      child != NULL;
      child = ast_sibling(child))
    {
      if(!is_compat_type(child, b, allow_ephemeral, opt))
      {
        ok = false;
        break;
      }
    }

    ast_free_unattached(r_a);
    return ok;
  }

  // No elements need reification.
  //
  // lowerbound(T1->T2) ~ N k
  // ---
  // T1->T2 ~ N k
  ast_t* a_lower = viewpoint_lower(a, opt);

  if(a_lower == NULL)
    return false;

  bool ok = is_compat_type(a_lower, b, allow_ephemeral, opt);
  ast_free_unattached(a_lower);
  return ok;
}

static bool is_arrow_compat_typeparam(ast_t* a, ast_t* b, bool allow_ephemeral,
  pass_opt_t* opt)
{
  // forall k' in k . T1->T2 {A k |-> A k'} ~ A k'
  // ---
  // T1->T2 ~ A k
  ast_t* r_a = viewpoint_reifytypeparam(a, b, opt);

  if(r_a != NULL)
  {
    ast_t* r_b = viewpoint_reifytypeparam(b, b, opt);
    bool ok = is_compat_type(r_a, r_b, allow_ephemeral, opt);
    ast_free_unattached(r_a);
    ast_free_unattached(r_b);
    return ok;
  }

  // b has a concrete capability, so check it as a nominal.
  return is_arrow_compat_nominal(a, b, allow_ephemeral, opt);
}

static bool is_arrow_compat_arrow(ast_t* a, ast_t* b, bool allow_ephemeral,
  pass_opt_t* opt)
{
  // forall K' in S . T1 {S |-> K'} ~ T2 {S |-> K'}
  // ---
  // T1 ~ T2
  ast_t* r_a;
  ast_t* r_b;

  if(viewpoint_reifypair(a, b, &r_a, &r_b, opt))
  {
    bool ok = is_compat_type(r_a, r_b, allow_ephemeral, opt);
    ast_free_unattached(r_a);
    ast_free_unattached(r_b);
    return ok;
  }

  // viewpoint_reifypair scans only a, so b may still need reification.
  //
  // lowerbound(T1->T2) ~ T3->T4
  // ---
  // T1->T2 ~ T3->T4
  r_a = viewpoint_lower(a, opt);

  if(r_a == NULL)
    return false;

  bool ok = is_compat_type(r_a, b, allow_ephemeral, opt);
  ast_free_unattached(r_a);
  return ok;
}

static bool is_union_compat_x(ast_t* a, ast_t* b, bool allow_ephemeral,
  pass_opt_t* opt)
{
  // T1 ~ T3
  // T2 ~ T3
  // ---
  // (T1 | T2) ~ T3
  for(ast_t* child = ast_child(a);
    child != NULL;
    child = ast_sibling(child))
  {
    if(!is_compat_type(child, b, allow_ephemeral, opt))
      return false;
  }

  return true;
}

static bool is_isect_compat_x(ast_t* a, ast_t* b, bool allow_ephemeral,
  pass_opt_t* opt)
{
  // T1 ~ T3
  // T2 ~ T3
  // ---
  // (T1 & T2) ~ T3
  for(ast_t* child = ast_child(a);
    child != NULL;
    child = ast_sibling(child))
  {
    if(!is_compat_type(child, b, allow_ephemeral, opt))
      return false;
  }

  return true;
}

static bool is_tuple_compat_tuple(ast_t* a, ast_t* b, bool allow_ephemeral,
  pass_opt_t* opt)
{
  // T1 ~ T3
  // T2 ~ T4
  // ---
  // (T1, T2) ~ (T3, T4)
  ast_t* a_child = ast_child(a);
  ast_t* b_child = ast_child(b);

  while((a_child != NULL) && (b_child != NULL))
  {
    if(!is_compat_type(a_child, b_child, allow_ephemeral, opt))
      return false;

    a_child = ast_sibling(a_child);
    b_child = ast_sibling(b_child);
  }

  return (a_child == NULL) && (b_child == NULL);
}

// A tuple has no capability of its own, so it is compatible with a type that
// isn't a tuple when each of its elements is.
static bool is_tuple_elements_compat_x(ast_t* a, ast_t* b,
  bool allow_ephemeral, pass_opt_t* opt)
{
  // T1 ~ T3
  // T2 ~ T3
  // ---
  // (T1, T2) ~ T3
  for(ast_t* child = ast_child(a); child != NULL; child = ast_sibling(child))
  {
    if(!is_compat_type(child, b, allow_ephemeral, opt))
      return false;
  }

  return true;
}

static bool is_tuple_compat_x(ast_t* a, ast_t* b, bool allow_ephemeral,
  pass_opt_t* opt)
{
  switch(ast_id(b))
  {
    case TK_UNIONTYPE:
      return is_union_compat_x(b, a, allow_ephemeral, opt);

    case TK_ISECTTYPE:
      return is_isect_compat_x(b, a, allow_ephemeral, opt);

    case TK_TUPLETYPE:
      return is_tuple_compat_tuple(b, a, allow_ephemeral, opt);

    case TK_NOMINAL:
      // No value is both a tuple and a struct.
      if(ast_id((ast_t*)ast_data(b)) == TK_STRUCT)
        return false;

      return is_tuple_elements_compat_x(a, b, allow_ephemeral, opt);

    case TK_TYPEPARAMREF:
    case TK_ARROW:
      return is_tuple_elements_compat_x(a, b, allow_ephemeral, opt);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(b);
      if(unfolded == NULL)
        return false;
      bool ok = is_tuple_compat_x(a, unfolded, allow_ephemeral, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    default: {}
  }

  pony_assert(0);
  return false;
}

static bool is_nominal_compat_x(ast_t* a, ast_t* b, bool allow_ephemeral,
  pass_opt_t* opt)
{
  switch(ast_id(b))
  {
    case TK_UNIONTYPE:
      return is_union_compat_x(b, a, allow_ephemeral, opt);

    case TK_ISECTTYPE:
      return is_isect_compat_x(b, a, allow_ephemeral, opt);

    case TK_TUPLETYPE:
      return is_tuple_compat_x(b, a, allow_ephemeral, opt);

    case TK_NOMINAL:
      return is_nominal_compat_nominal(a, b, allow_ephemeral);

    case TK_TYPEPARAMREF:
      return is_nominal_compat_typeparam(a, b, allow_ephemeral);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(b);
      if(unfolded == NULL)
        return false;
      bool ok = is_nominal_compat_x(a, unfolded, allow_ephemeral, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_ARROW:
      return is_arrow_compat_nominal(b, a, allow_ephemeral, opt);

    default: {}
  }

  pony_assert(0);
  return false;
}

static bool is_typeparam_compat_x(ast_t* a, ast_t* b, bool allow_ephemeral,
  pass_opt_t* opt)
{
  switch(ast_id(b))
  {
    case TK_UNIONTYPE:
      return is_union_compat_x(b, a, allow_ephemeral, opt);

    case TK_ISECTTYPE:
      return is_isect_compat_x(b, a, allow_ephemeral, opt);

    case TK_TUPLETYPE:
      return is_tuple_compat_x(b, a, allow_ephemeral, opt);

    case TK_NOMINAL:
      return is_nominal_compat_typeparam(b, a, allow_ephemeral);

    case TK_TYPEPARAMREF:
      return is_typeparam_compat_typeparam(a, b, allow_ephemeral);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(b);
      if(unfolded == NULL)
        return false;
      bool ok = is_typeparam_compat_x(a, unfolded, allow_ephemeral, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_ARROW:
      return is_arrow_compat_typeparam(b, a, allow_ephemeral, opt);

    default: {}
  }

  pony_assert(0);
  return false;
}

static bool is_arrow_compat_x(ast_t* a, ast_t* b, bool allow_ephemeral,
  pass_opt_t* opt)
{
  switch(ast_id(b))
  {
    case TK_UNIONTYPE:
      return is_union_compat_x(b, a, allow_ephemeral, opt);

    case TK_ISECTTYPE:
      return is_isect_compat_x(b, a, allow_ephemeral, opt);

    case TK_TUPLETYPE:
      return is_tuple_compat_x(b, a, allow_ephemeral, opt);

    case TK_NOMINAL:
      return is_arrow_compat_nominal(a, b, allow_ephemeral, opt);

    case TK_TYPEPARAMREF:
      return is_arrow_compat_typeparam(a, b, allow_ephemeral, opt);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(b);
      if(unfolded == NULL)
        return false;
      bool ok = is_arrow_compat_x(a, unfolded, allow_ephemeral, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_ARROW:
      return is_arrow_compat_arrow(a, b, allow_ephemeral, opt);

    default: {}
  }

  pony_assert(0);
  return false;
}

bool is_compat_type(ast_t* a, ast_t* b, bool allow_ephemeral, pass_opt_t* opt)
{
  switch(ast_id(a))
  {
    case TK_UNIONTYPE:
      return is_union_compat_x(a, b, allow_ephemeral, opt);

    case TK_ISECTTYPE:
      return is_isect_compat_x(a, b, allow_ephemeral, opt);

    case TK_TUPLETYPE:
      return is_tuple_compat_x(a, b, allow_ephemeral, opt);

    case TK_NOMINAL:
      return is_nominal_compat_x(a, b, allow_ephemeral, opt);

    case TK_TYPEPARAMREF:
      return is_typeparam_compat_x(a, b, allow_ephemeral, opt);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(a);
      if(unfolded == NULL)
        return false;

      bool ok = is_compat_type(unfolded, b, allow_ephemeral, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_ARROW:
      return is_arrow_compat_x(a, b, allow_ephemeral, opt);

    default:
      pony_assert(0);
      return false;
  }
}
