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

typedef struct compat_env_t
{
  bool allow_ephemeral;
  bool varies_checked;
  bool varies;
  bool same_tree;
  pass_opt_t* opt;

  // What a single arrow is checked against. NULL for a pair of arrows.
  ast_t* other;
} compat_env_t;

static bool arrow_is_single_member(ast_t* type)
{
  while(ast_id(type) == TK_ARROW)
  {
    AST_GET_CHILDREN(type, left, right);

    switch(ast_id(left))
    {
      case TK_ARROW:
        if(!arrow_is_single_member(left))
          return false;
        break;

      case TK_ISO:
      case TK_TRN:
      case TK_REF:
      case TK_VAL:
      case TK_BOX:
      case TK_TAG:
      case TK_THISTYPE:
      case TK_DISPATCHTHIS:
      case TK_DISPATCHTHIS_KEPT:
      case TK_NOMINAL:
      case TK_TYPEPARAMREF:
        break;

      default:
        return false;
    }

    type = right;
  }

  return (ast_id(type) == TK_NOMINAL) || (ast_id(type) == TK_TYPEPARAMREF);
}

static bool arrow_compat_in(ast_t* a, ast_t* b, const viewpoint_case_t* vcase,
  void* env)
{
  compat_env_t* e = (compat_env_t*)env;

  // Every viewpoint_every_case iteration fixes the same arrows, so whether
  // either side still varies is invariant.
  if(!e->varies_checked)
  {
    e->varies_checked = true;
    e->varies = viewpoint_varies_in(a, vcase, e->opt) ||
      ((b != NULL) && viewpoint_varies_in(b, vcase, e->opt));
    e->same_tree = e->varies && (b != NULL) && type_same_tree(a, b) &&
      arrow_is_single_member(a);
  }

  // An arrow that still varies in `vcase` can have a lower bound it never
  // takes (such as `iso^` for `iso` and `val`), so compare possible
  // `(cap, eph)` pairs directly.
  if(e->varies)
  {
    token_id a_caps[CAP_SPLIT_MAX];
    token_id a_ephs[CAP_SPLIT_MAX];
    int a_count = 0;

    if(!viewpoint_possible_caps_in(a, vcase, a_caps, a_ephs, &a_count,
        e->opt) ||
      (a_count == 0))
      return false;

    if(e->same_tree)
    {
      for(int i = 0; i < a_count; i++)
      {
        if(!is_cap_compat_cap(a_caps[i], a_ephs[i], a_caps[i], a_ephs[i],
          e->allow_ephemeral))
          return false;
      }

      return true;
    }

    ast_t* other = (b != NULL) ? b : e->other;
    token_id b_caps[CAP_SPLIT_MAX];
    token_id b_ephs[CAP_SPLIT_MAX];
    int b_count = 0;

    if(!viewpoint_possible_caps_in(other, vcase, b_caps, b_ephs, &b_count,
        e->opt) ||
      (b_count == 0))
      return false;

    for(int i = 0; i < a_count; i++)
    {
      for(int j = 0; j < b_count; j++)
      {
        if(!is_cap_compat_cap(a_caps[i], a_ephs[i], b_caps[j], b_ephs[j],
          e->allow_ephemeral))
          return false;
      }
    }

    return true;
  }

  ast_t* a_lower = viewpoint_lower_in(a, vcase, e->opt);

  if(a_lower == NULL)
    return false;

  ast_t* b_lower = (b != NULL) ? viewpoint_lower_in(b, vcase, e->opt) : NULL;
  bool ok = ((b == NULL) || (b_lower != NULL)) &&
    is_compat_type(a_lower, (b != NULL) ? b_lower : e->other,
      e->allow_ephemeral, e->opt);
  ast_free_unattached(a_lower);
  ast_free_unattached(b_lower);
  return ok;
}

static ast_t* unfold_or_open_arrow(ast_t* arrow, pass_opt_t* opt)
{
  ast_t* next = viewpoint_unfold_spine_aliases(arrow, opt);

  if((next == NULL) && viewpoint_can_open(arrow))
  {
    next = viewpoint_open(arrow, opt);

    if((next != NULL) && type_same_tree(next, arrow))
    {
      ast_free_unattached(next);
      next = NULL;
    }
  }

  return next;
}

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

    viewpoint_reify_free(r_a, NULL);
    return ok;
  }

  ast_t* u_a = unfold_or_open_arrow(a, opt);

  if(u_a != NULL)
  {
    bool ok = is_compat_type(u_a, b, allow_ephemeral, opt);
    ast_free_unattached(u_a);
    return ok;
  }

  // No elements need reification.
  compat_env_t env = {allow_ephemeral, false, false, false, opt, b};
  return viewpoint_every_case(a, NULL, arrow_compat_in, &env, opt);
}

static bool is_arrow_compat_typeparam(ast_t* a, ast_t* b, bool allow_ephemeral,
  pass_opt_t* opt)
{
  // forall k' in k . T1->T2 {A k |-> A k'} ~ A k'
  // ---
  // T1->T2 ~ A k
  ast_t* r_a;
  ast_t* r_b;

  if(viewpoint_reifytypeparam_pair(a, b, b, NULL, &r_a, &r_b, opt))
  {
    bool ok = is_compat_type(r_a, r_b, allow_ephemeral, opt);
    viewpoint_reify_free(r_a, r_b);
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

  if(viewpoint_reifypair(a, b, NULL, &r_a, &r_b, opt))
  {
    bool ok = is_compat_type(r_a, r_b, allow_ephemeral, opt);
    viewpoint_reify_free(r_a, r_b);
    return ok;
  }

  // viewpoint_reifypair scans only its first type.
  if(viewpoint_reifypair(b, a, NULL, &r_b, &r_a, opt))
  {
    bool ok = is_compat_type(r_a, r_b, allow_ephemeral, opt);
    viewpoint_reify_free(r_a, r_b);
    return ok;
  }

  ast_t* u_a = unfold_or_open_arrow(a, opt);
  ast_t* u_b = unfold_or_open_arrow(b, opt);

  if((u_a != NULL) || (u_b != NULL))
  {
    bool ok = is_compat_type((u_a != NULL) ? u_a : a,
      (u_b != NULL) ? u_b : b, allow_ephemeral, opt);
    ast_free_unattached(u_a);
    ast_free_unattached(u_b);
    return ok;
  }

  compat_env_t env = {allow_ephemeral, false, false, false, opt, NULL};
  return viewpoint_every_case(a, b, arrow_compat_in, &env, opt);
}

// One call of is_compat_type_with.
typedef struct compat_t
{
  bool allow_ephemeral;

  // The pairs of an alias and another type that the check has come to. If one
  // of them isn't compatible, the check ends with false, so a pair that repeats
  // doesn't need another look.
  alias_memo_t** pairs;

  pass_opt_t* opt;
} compat_t;

static bool compat_type(ast_t* a, ast_t* b, compat_t* compat);

// Whether the check has come to `a` and `b` before. If not, adds them.
static bool is_known_compat(ast_t* a, ast_t* b, compat_t* compat)
{
  ast_t* pair = ast_from(a, TK_TUPLETYPE);
  ast_append(pair, ast_dup(a));
  ast_append(pair, ast_dup(b));
  const void* ignored;
  bool known = alias_memo_get(*compat->pairs, pair, &ignored);

  if(!known)
    alias_memo_add(compat->pairs, pair, NULL);

  ast_free_unattached(pair);
  return known;
}

static bool is_union_compat_x(ast_t* a, ast_t* b, compat_t* compat)
{
  // T1 ~ T3
  // T2 ~ T3
  // ---
  // (T1 | T2) ~ T3
  for(ast_t* child = ast_child(a);
    child != NULL;
    child = ast_sibling(child))
  {
    if(!compat_type(child, b, compat))
      return false;
  }

  return true;
}

static bool is_isect_compat_x(ast_t* a, ast_t* b, compat_t* compat)
{
  // T1 ~ T3
  // T2 ~ T3
  // ---
  // (T1 & T2) ~ T3
  for(ast_t* child = ast_child(a);
    child != NULL;
    child = ast_sibling(child))
  {
    if(!compat_type(child, b, compat))
      return false;
  }

  return true;
}

static bool is_tuple_compat_tuple(ast_t* a, ast_t* b, compat_t* compat)
{
  // T1 ~ T3
  // T2 ~ T4
  // ---
  // (T1, T2) ~ (T3, T4)
  ast_t* a_child = ast_child(a);
  ast_t* b_child = ast_child(b);

  while((a_child != NULL) && (b_child != NULL))
  {
    if(!compat_type(a_child, b_child, compat))
      return false;

    a_child = ast_sibling(a_child);
    b_child = ast_sibling(b_child);
  }

  return (a_child == NULL) && (b_child == NULL);
}

// A tuple has no capability of its own, so it is compatible with a type that
// isn't a tuple when each of its elements is.
static bool is_tuple_elements_compat_x(ast_t* a, ast_t* b, compat_t* compat)
{
  // T1 ~ T3
  // T2 ~ T3
  // ---
  // (T1, T2) ~ T3
  for(ast_t* child = ast_child(a); child != NULL; child = ast_sibling(child))
  {
    if(!compat_type(child, b, compat))
      return false;
  }

  return true;
}

static bool is_tuple_compat_x(ast_t* a, ast_t* b, compat_t* compat)
{
  switch(ast_id(b))
  {
    case TK_UNIONTYPE:
      return is_union_compat_x(b, a, compat);

    case TK_ISECTTYPE:
      return is_isect_compat_x(b, a, compat);

    case TK_TUPLETYPE:
      return is_tuple_compat_tuple(b, a, compat);

    case TK_NOMINAL:
      // No value is both a tuple and a struct.
      if(ast_id((ast_t*)ast_data(b)) == TK_STRUCT)
        return false;

      return is_tuple_elements_compat_x(a, b, compat);

    case TK_TYPEPARAMREF:
    case TK_ARROW:
      return is_tuple_elements_compat_x(a, b, compat);

    case TK_TYPEALIASREF:
    {
      if(is_known_compat(a, b, compat))
        return true;

      ast_t* unfolded = typealias_unfold(b);
      if(unfolded == NULL)
        return false;
      bool ok = is_tuple_compat_x(a, unfolded, compat);
      ast_free_unattached(unfolded);
      return ok;
    }

    default: {}
  }

  pony_assert(0);
  return false;
}

static bool is_nominal_compat_x(ast_t* a, ast_t* b, compat_t* compat)
{
  switch(ast_id(b))
  {
    case TK_UNIONTYPE:
      return is_union_compat_x(b, a, compat);

    case TK_ISECTTYPE:
      return is_isect_compat_x(b, a, compat);

    case TK_TUPLETYPE:
      return is_tuple_compat_x(b, a, compat);

    case TK_NOMINAL:
      return is_nominal_compat_nominal(a, b, compat->allow_ephemeral);

    case TK_TYPEPARAMREF:
      return is_nominal_compat_typeparam(a, b, compat->allow_ephemeral);

    case TK_TYPEALIASREF:
    {
      if(is_known_compat(a, b, compat))
        return true;

      ast_t* unfolded = typealias_unfold(b);
      if(unfolded == NULL)
        return false;
      bool ok = is_nominal_compat_x(a, unfolded, compat);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_ARROW:
      return is_arrow_compat_nominal(b, a, compat->allow_ephemeral,
        compat->opt);

    default: {}
  }

  pony_assert(0);
  return false;
}

static bool is_typeparam_compat_x(ast_t* a, ast_t* b, compat_t* compat)
{
  switch(ast_id(b))
  {
    case TK_UNIONTYPE:
      return is_union_compat_x(b, a, compat);

    case TK_ISECTTYPE:
      return is_isect_compat_x(b, a, compat);

    case TK_TUPLETYPE:
      return is_tuple_compat_x(b, a, compat);

    case TK_NOMINAL:
      return is_nominal_compat_typeparam(b, a, compat->allow_ephemeral);

    case TK_TYPEPARAMREF:
      return is_typeparam_compat_typeparam(a, b, compat->allow_ephemeral);

    case TK_TYPEALIASREF:
    {
      if(is_known_compat(a, b, compat))
        return true;

      ast_t* unfolded = typealias_unfold(b);
      if(unfolded == NULL)
        return false;
      bool ok = is_typeparam_compat_x(a, unfolded, compat);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_ARROW:
      return is_arrow_compat_typeparam(b, a, compat->allow_ephemeral,
        compat->opt);

    default: {}
  }

  pony_assert(0);
  return false;
}

static bool is_arrow_compat_x(ast_t* a, ast_t* b, compat_t* compat)
{
  switch(ast_id(b))
  {
    case TK_UNIONTYPE:
      return is_union_compat_x(b, a, compat);

    case TK_ISECTTYPE:
      return is_isect_compat_x(b, a, compat);

    case TK_TUPLETYPE:
      return is_tuple_compat_x(b, a, compat);

    case TK_NOMINAL:
      return is_arrow_compat_nominal(a, b, compat->allow_ephemeral,
        compat->opt);

    case TK_TYPEPARAMREF:
      return is_arrow_compat_typeparam(a, b, compat->allow_ephemeral,
        compat->opt);

    case TK_TYPEALIASREF:
    {
      if(is_known_compat(a, b, compat))
        return true;

      ast_t* unfolded = typealias_unfold(b);
      if(unfolded == NULL)
        return false;
      bool ok = is_arrow_compat_x(a, unfolded, compat);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_ARROW:
      return is_arrow_compat_arrow(a, b, compat->allow_ephemeral,
        compat->opt);

    default: {}
  }

  pony_assert(0);
  return false;
}

static bool compat_type(ast_t* a, ast_t* b, compat_t* compat)
{
  switch(ast_id(a))
  {
    case TK_UNIONTYPE:
      return is_union_compat_x(a, b, compat);

    case TK_ISECTTYPE:
      return is_isect_compat_x(a, b, compat);

    case TK_TUPLETYPE:
      return is_tuple_compat_x(a, b, compat);

    case TK_NOMINAL:
      return is_nominal_compat_x(a, b, compat);

    case TK_TYPEPARAMREF:
      return is_typeparam_compat_x(a, b, compat);

    case TK_TYPEALIASREF:
    {
      if(is_known_compat(a, b, compat))
        return true;

      ast_t* unfolded = typealias_unfold(a);
      if(unfolded == NULL)
        return false;

      bool ok = compat_type(unfolded, b, compat);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_ARROW:
      return is_arrow_compat_x(a, b, compat);

    default:
      pony_assert(0);
      return false;
  }
}

bool is_compat_type(ast_t* a, ast_t* b, bool allow_ephemeral, pass_opt_t* opt)
{
  alias_memo_t* pairs = NULL;
  bool ok = is_compat_type_with(a, b, allow_ephemeral, &pairs, opt);
  alias_memo_free(pairs);
  return ok;
}

bool is_compat_type_with(ast_t* a, ast_t* b, bool allow_ephemeral,
  alias_memo_t** pairs, pass_opt_t* opt)
{
  compat_t compat = {allow_ephemeral, pairs, opt};
  return compat_type(a, b, &compat);
}
