#include "assemble.h"
#include "isect.h"
#include "typealias.h"
#include "guard.h"
#include "overlap.h"
#include "subtype.h"
#include "viewpoint.h"
#include "cap.h"
#include "../ast/token.h"
#include "../ast/astbuild.h"
#include "../expr/literal.h"
#include "../pass/names.h"
#include "typeparam.h"
#include "union_fold.h"
#include "../pass/flatten.h"
#include "../pass/expr.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"

// Whether `t` drops `member` for `other`, neither of which is itself a `t`.
// With `narrower`, `member` is already known to be a subtype of `other`, or in
// an intersection, `other` to be a subtype of `member`. When `indeterminate` is
// non-NULL, initializes `*indeterminate` to false and sets `*indeterminate` to
// true if a subtype check stopped before deciding.
static bool drops_one_member(token_id t, ast_t* member, ast_t* other,
  bool narrower, bool* indeterminate, pass_opt_t* opt)
{
  if(indeterminate != NULL)
    *indeterminate = false;

  if(type_same_tree(member, other))
    return true;

  // A union drops the narrower type, and an intersection drops the wider one.
  bool is_union = t == TK_UNIONTYPE;
  ast_t* sub = is_union ? member : other;
  ast_t* super = is_union ? other : member;

  if(!narrower)
  {
    bool stopped = false;

    if(!is_subtype_exact_dontcare_noting_guard(sub, super, &stopped, opt))
    {
      if(stopped && (indeterminate != NULL))
        *indeterminate = true;

      return false;
    }
  }

  bool rev_stopped = false;

  if(is_subtype_exact_dontcare_noting_guard(super, sub, &rev_stopped, opt))
    return guard_equivalent_types_merge(sub, super, opt);

  if(rev_stopped)
  {
    if(indeterminate != NULL)
      *indeterminate = true;

    return false;
  }

  return !viewpoint_erases_declared_unsat_origin(member, other, opt);
}

bool typeexpr_drops_member_noting_indeterminate(token_id t, ast_t* member,
  ast_t* other, bool* indeterminate, pass_opt_t* opt)
{
  pony_assert((t == TK_UNIONTYPE) || (t == TK_ISECTTYPE));

  if(indeterminate != NULL)
    *indeterminate = false;

  // If every member is dropped, then the whole type is a subtype of `other`, or
  // a supertype in an intersection. So the members of a type that fails this
  // check don't have to be collected.
  bool is_union = t == TK_UNIONTYPE;
  bool stopped = false;

  if(!is_subtype_exact_dontcare_noting_guard(is_union ? member : other,
    is_union ? other : member, &stopped, opt))
  {
    if(stopped && (indeterminate != NULL))
      *indeterminate = true;

    return false;
  }

  astlist_t* members = NULL;
  astlist_t* others = NULL;
  astlist_t* owned = NULL;
  guard_typeexpr_members(member, t, &members, &owned);
  guard_typeexpr_members(other, t, &others, &owned);
  bool definite_false = false;
  bool any_indet = false;

  for(astlist_t* m = members; !definite_false && (m != NULL);
    m = astlist_next(m))
  {
    bool m_drops = false;
    bool m_indet = false;

    for(astlist_t* o = others; !m_drops && (o != NULL); o = astlist_next(o))
    {
      bool whole = (astlist_data(m) == member) && (astlist_data(o) == other);
      bool o_indet = false;
      m_drops = drops_one_member(t, astlist_data(m), astlist_data(o), whole,
        &o_indet, opt);

      if(o_indet)
        m_indet = true;
    }

    if(!m_drops)
    {
      if(m_indet)
        any_indet = true;
      else
        definite_false = true;
    }
  }

  astlist_free(members);
  astlist_free(others);

  for(astlist_t* o = owned; o != NULL; o = astlist_next(o))
    ast_free_unattached(astlist_data(o));

  astlist_free(owned);

  if(!definite_false && any_indet)
  {
    if(indeterminate != NULL)
      *indeterminate = true;

    return false;
  }

  return !definite_false;
}

bool typeexpr_drops_member(token_id t, ast_t* member, ast_t* other,
  pass_opt_t* opt)
{
  return typeexpr_drops_member_noting_indeterminate(t, member, other, NULL,
    opt);
}

bool types_are_equivalent(ast_t* a, ast_t* b, pass_opt_t* opt)
{
  return is_subtype_exact_dontcare(a, b, opt) &&
    is_subtype_exact_dontcare(b, a, opt);
}

static void append_one_to_typeexpr(pass_opt_t* opt, ast_t* ast, ast_t* append,
  bool is_union, join_t* join);

// Adds the members of `type`, one of two types in an element of a joined tuple,
// to the union `to`. Doesn't open an alias: aliases for tuples of aliases can
// stand for a number of types that doubles at each level. fold_as_value opens
// it when code uses the element as a value. With `exact`, also adds the
// members that a value doesn't need.
static void append_element(pass_opt_t* opt, bool exact, ast_t* to, ast_t* type,
  join_t* join)
{
  if(ast_id(type) == TK_UNIONTYPE)
  {
    for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      append_element(opt, exact, to, c, join);
  } else if(exact) {
    ast_append(to, ast_dup(type));
  } else {
    append_one_to_typeexpr(opt, to, type, true, join);
  }
}

// The union of `a` and `b` for an element of a joined tuple, or NULL if it
// can't be a union.
static ast_t* union_of_elements(pass_opt_t* opt, bool exact, ast_t* a, ast_t* b)
{
  ast_t* both = ast_from(a, TK_UNIONTYPE);
  join_t join = {false, false};
  append_element(opt, exact, both, a, &join);
  append_element(opt, exact, both, b, &join);

  if(join.conflict)
  {
    ast_free_unattached(both);
    return NULL;
  }

  if(ast_childcount(both) == 1)
  {
    ast_t* only = ast_pop(both);
    ast_free_unattached(both);
    return only;
  }

  // No part of the source states this union.
  if(exact)
  {
    merge_same_members(&both, opt);

    if(ast_id(both) != TK_UNIONTYPE)
      return both;
  }

  union_member_t kind;

  if(typeexpr_forbidden_member(both, opt, &kind, NULL) != NULL)
  {
    ast_free_unattached(both);
    return NULL;
  }

  return both;
}

// The element that join_tuples makes from `a` and `b`, or NULL if there is
// none.
static ast_t* join_elements(pass_opt_t* opt, token_id t, bool is_param,
  bool exact, ast_t* a, ast_t* b)
{
  // If the elements are too large to compare, type_join compares their members.
  bool undecided = false;

  if((t != TK_UNIONTYPE) || type_same_tree(a, b) ||
    guard_type_is_more_specific(a, b, &undecided, opt) ||
    guard_type_is_more_specific(b, a, &undecided, opt) || undecided)
    return type_join(opt, t, is_param, a, b);

  ast_t* joined = union_of_elements(opt, exact, a, b);

  // One struct or bare type can be written in two ways, and only becomes one
  // member without `exact`.
  if((joined == NULL) && exact)
    joined = union_of_elements(opt, false, a, b);

  return joined;
}

// type_join for two tuples with as many elements: a tuple with the union or the
// intersection of each two elements. For a union, the tuples have to be
// equivalent. Code can't use an element of a union of tuples. With `exact`, for
// a union, an element has the members of both, also those that a value doesn't
// need. The caller folds it.
static ast_t* join_tuples(pass_opt_t* opt, token_id t, bool is_param,
  bool exact, ast_t* a, ast_t* b)
{
  ast_t* tuple = ast_from(a, TK_TUPLETYPE);
  ast_t* b_elem = ast_child(b);

  for(ast_t* elem = ast_child(a); elem != NULL; elem = ast_sibling(elem))
  {
    ast_t* joined = join_elements(opt, t, is_param, exact, elem, b_elem);

    if(joined == NULL)
    {
      ast_free_unattached(tuple);
      return NULL;
    }

    ast_append(tuple, joined);
    b_elem = ast_sibling(b_elem);
  }

  return tuple;
}

void type_unfold_members(token_id t, ast_t* type, astlist_t** members,
  astlist_t** owned)
{
  if(ast_id(type) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(type);

    if(unfolded != NULL)
    {
      *owned = astlist_push(*owned, unfolded);
      type = unfolded;
    }
  }

  if(ast_id(type) == t)
  {
    for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      type_unfold_members(t, c, members, owned);
  } else {
    *members = astlist_append(*members, type);
  }
}

void type_split_members(ast_t* type, astlist_t** members, astlist_t** owned)
{
  astlist_t* folded = NULL;
  guard_typeexpr_members(type, TK_UNIONTYPE, &folded, owned);

  for(astlist_t* m = folded; m != NULL; m = astlist_next(m))
    type_unfold_members(TK_UNIONTYPE, astlist_data(m), members, owned);

  astlist_free(folded);
}

// Sets `*members` to the types of the union `type`, or to `type`, without
// opening an alias.
static void written_members(ast_t* type, astlist_t** members)
{
  if(ast_id(type) != TK_UNIONTYPE)
  {
    *members = astlist_append(*members, type);
    return;
  }

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
    written_members(c, members);
}

// Whether `a` and `b` are two equivalent tuples that aren't the same.
static bool are_equivalent_tuples(ast_t* a, ast_t* b, pass_opt_t* opt)
{
  return (ast_id(a) == TK_TUPLETYPE) && (ast_id(b) == TK_TUPLETYPE) &&
    (ast_childcount(a) == ast_childcount(b)) && !type_same_tree(a, b) &&
    types_are_equivalent(a, b, opt) && !guard_equivalent_types_merge(a, b, opt);
}

// Whether `type` is a tuple, or a union or an intersection with one as a
// member, also through aliases.
static bool has_tuple(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_TUPLETYPE:
      return true;

    case TK_TYPEALIASREF:
    {
      if(!can_have_tuple(type))
        return false;

      ast_t* unfolded = typealias_unfold(type);
      bool found = (unfolded != NULL) && has_tuple(unfolded);
      ast_free_unattached(unfolded);
      return found;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(has_tuple(child))
          return true;
      }

      return false;

    default:
      return false;
  }
}

static void append_one_to_union(pass_opt_t* opt, ast_t* ast, ast_t* append,
  join_t* join)
{
  // A tuple joined from `append` and members of `ast`, or NULL.
  ast_t* joined = NULL;
  ast_t* child = ast_child(ast);
  bool saw_indet = false;

  while(child != NULL)
  {
    ast_t* next = ast_sibling(child);
    bool indet_ac = false;
    bool indet_ca = false;

    if(typeexpr_drops_member_noting_indeterminate(TK_UNIONTYPE, append, child,
      (join != NULL) ? &indet_ac : NULL, opt))
    {
      ast_free_unattached(joined);
      return;
    }

    if(typeexpr_drops_member_noting_indeterminate(TK_UNIONTYPE, child, append,
      (join != NULL) ? &indet_ca : NULL, opt))
    {
      ast_remove(child);
    } else {
      if(are_equivalent_tuples(child, append, opt))
      {
        // Code can't use an element of a union of tuples. One tuple has the
        // values of both, unless an element can't be in a union.
        ast_t* both = join_tuples(opt, TK_UNIONTYPE, false, false, child,
          append);

        if(both != NULL)
        {
          // Start again: `both` can be joined with a member that `append`
          // couldn't be joined with.
          ast_free_unattached(joined);
          joined = both;
          append = both;
          ast_remove(child);
          next = ast_child(ast);
          saw_indet = false;
          child = next;
          continue;
        }
      }

      if(indet_ac || indet_ca)
        saw_indet = true;
    }

    child = next;
  }

  if((join != NULL) && saw_indet)
    join->conflict = true;

  // Dup `append` unless this made it: see type_typeexpr's input-preservation
  // invariant.
  ast_append(ast, (joined != NULL) ? joined : ast_dup(append));
}

static void append_one_to_isect(pass_opt_t* opt, ast_t* ast, ast_t* append,
  join_t* join)
{
  ast_t* child = ast_child(ast);
  bool saw_indet = false;

  while(child != NULL)
  {
    ast_t* next = ast_sibling(child);
    bool indet_ac = false;
    bool indet_ca = false;

    if(typeexpr_drops_member_noting_indeterminate(TK_ISECTTYPE, append, child,
      (join != NULL) ? &indet_ac : NULL, opt))
      return;

    if(typeexpr_drops_member_noting_indeterminate(TK_ISECTTYPE, child, append,
      (join != NULL) ? &indet_ca : NULL, opt))
    {
      ast_remove(child);
    } else {
      if(are_equivalent_tuples(child, append, opt))
      {
        ast_t* joined = join_tuples(opt, TK_ISECTTYPE,
          (join != NULL) && join->is_param, false, child, append);

        if(joined != NULL)
          ast_replace(&child, joined);
        else if(join != NULL)
          join->conflict = true;

        if((join != NULL) && saw_indet)
          join->conflict = true;

        return;
      }

      if(indet_ac || indet_ca)
        saw_indet = true;
    }

    child = next;
  }

  if((join != NULL) && saw_indet)
    join->conflict = true;

  // Always dup `append`: see type_typeexpr's input-preservation invariant.
  ast_append(ast, ast_dup(append));
}

// Adds `append` to `ast`, a union or an intersection. If `join` isn't NULL,
// this is for type_join: a member goes if another one is more specific (see
// guard_type_is_more_specific). join->conflict is set when that can't be
// decided for a member, or when member subsumption stops as indeterminate,
// unless another member is more specific than or drops `append`. For an
// intersection, it is also set when `append` has a tuple that is equivalent to
// one in `ast` and can't be joined with it. The one in `ast` stays then.
static void append_one_to_typeexpr(pass_opt_t* opt, ast_t* ast, ast_t* append,
  bool is_union, join_t* join)
{
  if(join != NULL)
  {
    ast_t* child = ast_child(ast);
    bool undecided = false;

    while(child != NULL)
    {
      if(guard_type_is_more_specific(child, append, &undecided, opt))
        return;

      ast_t* next = ast_sibling(child);

      if(guard_type_is_more_specific(append, child, &undecided, opt))
        ast_remove(child);

      child = next;
    }

    if(undecided)
      join->conflict = true;
  }

  if(is_union)
    append_one_to_union(opt, ast, append, join);
  else
    append_one_to_isect(opt, ast, append, join);
}

void type_append_members(pass_opt_t* opt, ast_t* ast, ast_t* append,
  bool is_union, join_t* join)
{
  // An alias stays, unless its type has a tuple, because that tuple can be
  // equivalent to one in `ast`.
  if((ast_id(append) == TK_TYPEALIASREF) && has_tuple(append))
  {
    ast_t* unfolded = typealias_unfold(append);
    type_append_members(opt, ast, unfolded, is_union, join);
    ast_free_unattached(unfolded);
    return;
  }

  if(ast_id(ast) == ast_id(append))
  {
    // Add each element of the typeexpr to the new typeexpr.
    ast_t* child = ast_child(append);

    while(child != NULL)
    {
      type_append_members(opt, ast, child, is_union, join);
      child = ast_sibling(child);
    }
  } else {
    append_one_to_typeexpr(opt, ast, append, is_union, join);
  }
}

// Combine two type expressions into a single tree.
//
// Input-preservation invariant: this function never mutates or frees
// its inputs (`l_type`, `r_type`). Callers retain full ownership and can
// free orphan inputs afterwards with `ast_free_unattached`. The
// invariant is enforced by `append_one_to_union` and
// `append_one_to_isect`, which never hand an input to `ast_append` without a
// dup; without that dup, `ast_append` would reparent an orphan
// input directly into the freshly-built root, consuming it. The single-
// element collapse path below frees its locally-built `type` and its
// dup'd children only — no input is reachable from that free.
//
// The return value is one of: `l_type` or `r_type` unchanged (from an
// early-return branch below), a freshly-built union/isect tree whose
// children are dup'd copies of the input children or tuples joined from
// them, or — when a single-element collapse fires — one such child.
// In all three cases the returned tree is independent of the inputs'
// root nodes, so callers that need to reclaim orphan inputs can
// compare the return value against each input and call
// `ast_free_unattached` on any mismatch.
static ast_t* type_typeexpr(pass_opt_t* opt, token_id t, ast_t* l_type,
  ast_t* r_type)
{
  bool is_union = t == TK_UNIONTYPE;

  if(l_type == NULL)
    return r_type;

  if(r_type == NULL)
    return l_type;

  // Two equivalent tuples can become a third one.
  if(!has_tuple(l_type) || !has_tuple(r_type) ||
    type_same_tree(l_type, r_type))
  {
    if(typeexpr_drops_member(t, l_type, r_type, opt))
      return r_type;

    if(typeexpr_drops_member(t, r_type, l_type, opt))
      return l_type;
  }

  ast_t* type = ast_from(l_type, t);
  type_append_members(opt, type, l_type, is_union, NULL);
  type_append_members(opt, type, r_type, is_union, NULL);

  // If there's only one element, remove the type expression node.
  ast_t* child = ast_child(type);

  if(ast_sibling(child) == NULL)
  {
    child = ast_dup(child);
    ast_free_unattached(type);
    type = child;
  }

  return type;
}

// The tuple with the union of the elements of `a` and `b` at each position, or
// NULL if they aren't equivalent tuples or there is no such tuple. With
// `exact`, each of them also has to admit the same types as a constraint.
static ast_t* union_of_tuples(pass_opt_t* opt, bool exact, ast_t* a, ast_t* b)
{
  if(!are_equivalent_tuples(a, b, opt) || (exact &&
    (!is_subtype_constraint(a, b, NULL, opt) ||
    !is_subtype_constraint(b, a, NULL, opt))))
    return NULL;

  return join_tuples(opt, TK_UNIONTYPE, false, exact, a, b);
}

// Joins each tuple in `type`, a union, with the later ones that it can be
// joined with.
static void join_later_tuples(pass_opt_t* opt, bool exact, ast_t* type)
{
  for(ast_t* a = ast_child(type); a != NULL; a = ast_sibling(a))
  {
    ast_t* b = ast_sibling(a);

    while(b != NULL)
    {
      ast_t* next = ast_sibling(b);
      ast_t* joined = union_of_tuples(opt, exact, a, b);

      if(joined != NULL)
      {
        ast_remove(b);
        ast_replace(&a, joined);
      }

      b = next;
    }
  }
}

// Sets `*members` as type_split_members does, for a join of the tuples in them.
// A recursive alias isn't the same type as what it names (see
// guard_types_merge), so one without a tuple stays as it is.
static void split_tuple_members(ast_t* type, astlist_t** members,
  astlist_t** owned)
{
  astlist_t* folded = NULL;
  guard_typeexpr_members(type, TK_UNIONTYPE, &folded, owned);

  for(astlist_t* m = folded; m != NULL; m = astlist_next(m))
  {
    ast_t* member = astlist_data(m);

    if(has_tuple(member))
      type_unfold_members(TK_UNIONTYPE, member, members, owned);
    else
      *members = astlist_append(*members, member);
  }

  astlist_free(folded);
}

// Whether a tuple of `as`, the members of `a`, can be joined with one of `bs`,
// the members of `b`.
static bool any_tuples_join(pass_opt_t* opt, bool exact, ast_t* a,
  astlist_t* as, ast_t* b, astlist_t* bs)
{
  if(astlist_length(as) > astlist_length(bs))
    return any_tuples_join(opt, exact, b, bs, a, as);

  for(astlist_t* m = as; m != NULL; m = astlist_next(m))
  {
    ast_t* tuple = astlist_data(m);

    // One check with all of `bs` takes much less time than one with each.
    if((ast_id(tuple) != TK_TUPLETYPE) ||
      !is_subtype_exact_dontcare(tuple, b, opt))
      continue;

    for(astlist_t* n = bs; n != NULL; n = astlist_next(n))
    {
      ast_t* joined = union_of_tuples(opt, exact, tuple, astlist_data(n));

      if(joined != NULL)
      {
        ast_free_unattached(joined);
        return true;
      }
    }
  }

  return false;
}

// Whether `type`, a member of a union, is a tuple, or a union or an alias that
// can have one.
static bool may_have_tuple(ast_t* type)
{
  return ((ast_id(type) == TK_TUPLETYPE) || (ast_id(type) == TK_UNIONTYPE) ||
    (ast_id(type) == TK_TYPEALIASREF)) && can_have_tuple(type);
}

bool type_join_keeps_aliases(ast_t* type)
{
  ast_t* parent = ast_parent(type);

  while((parent != NULL) && ((ast_id(parent) == TK_UNIONTYPE) ||
    (ast_id(parent) == TK_ISECTTYPE) || (ast_id(parent) == TK_ARROW)))
    parent = ast_parent(parent);

  return (parent != NULL) && ((ast_id(parent) == TK_TUPLETYPE) ||
    (ast_id(parent) == TK_TYPEARGS));
}

ast_t* type_join_equivalent_tuples(pass_opt_t* opt, bool exact,
  bool keep_aliases, ast_t* type)
{
  pony_assert(ast_id(type) == TK_UNIONTYPE);
  size_t count = 0;

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
    count += (may_have_tuple(c) &&
      (!keep_aliases || (ast_id(c) != TK_TYPEALIASREF))) ? 1 : 0;

  if(count < 2)
    return NULL;

  count = ast_childcount(type);
  size_t size = count * sizeof(astlist_t*);
  astlist_t** members = (astlist_t**)ponyint_pool_alloc_size(size);
  astlist_t* owned = NULL;
  bool joins = false;

  for(size_t i = 0; i < count; i++)
  {
    members[i] = NULL;
    ast_t* child = ast_childidx(type, i);

    if(keep_aliases)
      written_members(child, &members[i]);
    else
      split_tuple_members(child, &members[i], &owned);

    for(size_t j = 0; !joins && (j < i); j++)
      joins = any_tuples_join(opt, exact, ast_childidx(type, j), members[j],
        child, members[i]);
  }

  ast_t* result = joins ? ast_from(type, TK_UNIONTYPE) : NULL;

  for(size_t i = 0; i < count; i++)
  {
    for(astlist_t* m = members[i]; joins && (m != NULL); m = astlist_next(m))
      ast_append(result, ast_dup(astlist_data(m)));

    astlist_free(members[i]);
  }

  ponyint_pool_free_size(size, members);

  for(astlist_t* o = owned; o != NULL; o = astlist_next(o))
    ast_free_unattached(astlist_data(o));

  astlist_free(owned);

  if(result != NULL)
    join_later_tuples(opt, exact, result);

  return result;
}

static ast_t* type_base(ast_t* from, const char* module, const char* name,
  ast_t* typeargs, pass_opt_t* opt)
{
  if(typeargs == NULL)
    typeargs = ast_from(from, TK_NONE);

  BUILD(ast, from,
    NODE(TK_NOMINAL,
      ID(module)
      ID(name)
      TREE(typeargs)
      NONE
      NONE));

  return ast;
}

ast_t* type_builtin(pass_opt_t* opt, ast_t* from, const char* name)
{
  return type_builtin_args(opt, from, name, NULL);
}

ast_t* type_builtin_args(pass_opt_t* opt, ast_t* from, const char* name,
  ast_t* typeargs)
{
  ast_t* ast = type_base(from, NULL, name, typeargs, opt);

  if(!names_nominal(opt, from, &ast, false))
  {
    ast_error(opt->check.errors, from, "unable to validate '%s'", name);
    ast_free(ast);
    return NULL;
  }

  return ast;
}

ast_t* type_pointer_to(pass_opt_t* opt, ast_t* to)
{
  BUILD(pointer, to,
    NODE(TK_NOMINAL,
      NONE // Module
      ID("Pointer")
      NODE(TK_TYPEARGS,
        TREE(to)
        )
      NONE // Capability
      NONE // Ephemeral
      ));

  if(!names_nominal(opt, to, &pointer, false))
  {
    ast_error(opt->check.errors, to, "unable to create Pointer[%s]",
      ast_print_type(to, opt->strtab));
    ast_free(pointer);
    return NULL;
  }

  return pointer;
}

ast_t* type_sugar(ast_t* from, const char* module, const char* name, pass_opt_t* opt)
{
  return type_base(from, module, name, NULL, opt);
}

ast_t* type_sugar_args(ast_t* from, const char* module, const char* name,
  ast_t* typeargs, pass_opt_t* opt)
{
  return type_base(from, module, name, typeargs, opt);
}

ast_t* control_type_add_branch(pass_opt_t* opt, ast_t* control_type,
  ast_t* branch)
{
  pony_assert(branch != NULL);

  ast_t* branch_type = ast_type(branch);

  if(is_typecheck_error(branch_type))
  {
    ast_free_unattached(control_type);
    return branch_type;
  }

  if(is_type_literal(branch_type))
  {
    // The new branch is a literal
    if(control_type == NULL)
      control_type = ast_from(branch, TK_LITERAL);

    if(ast_id(control_type) != TK_LITERAL)
    {
      // The current control type is not a literal, fix that
      ast_t* old_control = control_type;
      control_type = ast_from(branch, TK_LITERAL);
      ast_settype(control_type, old_control);
    }

    pony_assert(ast_id(control_type) == TK_LITERAL);

    // Add a literal branch reference to the new branch
    ast_t* member = ast_from(branch, TK_LITERALBRANCH);
    ast_setdata(member, (void*)branch);
    ast_append(control_type, member);

    ast_t* branch_non_lit = ast_type(branch_type);

    if(branch_non_lit != NULL)
    {
      // The branch's literal type has a non-literal component
      ast_t* non_literal_type = ast_type(control_type);
      ast_settype(control_type, type_union_unstated(opt, non_literal_type,
        branch_non_lit));
    }

    return control_type;
  }

  return control_type_add_type(opt, control_type, branch_type);
}

ast_t* control_type_add_type(pass_opt_t* opt, ast_t* control_type,
  ast_t* type)
{
  if(control_type != NULL && ast_id(control_type) == TK_LITERAL)
  {
    // New branch is not literal, but the control structure is
    // Add new branch type to the control structure's non-literal aspect
    ast_t* non_literal_type = ast_type(control_type);
    non_literal_type = type_union_unstated(opt, non_literal_type, type);
    ast_settype(control_type, non_literal_type);
    ast_free_unattached(type);
    return control_type;
  }

  ast_t* joined = type_union_unstated(opt, control_type, type);

  if(joined != control_type)
    ast_free_unattached(control_type);

  if(joined != type)
    ast_free_unattached(type);

  return joined;
}

ast_t* type_union_unstated(pass_opt_t* opt, ast_t* l_type, ast_t* r_type)
{
  if(l_type == NULL)
    return r_type;

  if(r_type == NULL)
    return l_type;

  guard_rel_t same = is_same_written_type(l_type, r_type, opt);

  // If one of them is undecided, the result is too, whatever the order.
  if(same == GUARD_REL_YES)
    return type_union_is_undecided(r_type) ? r_type : l_type;

  // This also keeps only one of a recursive alias and what it names. The
  // compiler can have put one in place of the other.
  ast_t* united = type_union(opt, l_type, r_type);
  ast_t* joined = ast_dup(united);

  if((united != l_type) && (united != r_type))
    ast_free_unattached(united);

  bool undecided = false;
  fold_value(&joined, &undecided, opt);

  // If one type is left, it doesn't matter whether both were the same.
  if((undecided || ((same == GUARD_REL_INDETERMINATE) &&
    (ast_id(joined) == TK_UNIONTYPE))) &&
    ((ast_id(joined) == TK_UNIONTYPE) || (ast_id(joined) == TK_TUPLETYPE)))
    ast_setflag(joined, AST_FLAG_UNDECIDED_UNION);

  return joined;
}

bool type_union_is_undecided(ast_t* type)
{
  return ((ast_id(type) == TK_UNIONTYPE) || (ast_id(type) == TK_TUPLETYPE)) &&
    ast_checkflag(type, AST_FLAG_UNDECIDED_UNION);
}

void report_undecided_union(pass_opt_t* opt, ast_t* pos, const char* what,
  const char* fix, ast_t* type)
{
  ast_error(opt->check.errors, pos, "can't find the %s: ponyc can't tell "
    "whether %s%s has a member that is a subtype of another one", what,
    (ast_id(type) == TK_TUPLETYPE) ? "a union in " : "",
    ast_print_type(type, opt->strtab));
  ast_error_continue(opt->check.errors, pos, "%s", fix);
}

ast_t* type_union(pass_opt_t* opt, ast_t* l_type, ast_t* r_type)
{
  return type_typeexpr(opt, TK_UNIONTYPE, l_type, r_type);
}

ast_t* type_union_owned(pass_opt_t* opt, ast_t* l_type, ast_t* r_type)
{
  ast_t* type = type_union(opt, l_type, r_type);

  if(type != l_type)
    ast_free_unattached(l_type);

  if(type != r_type)
    ast_free_unattached(r_type);

  return type;
}

ast_t* type_isect(pass_opt_t* opt, ast_t* l_type, ast_t* r_type)
{
  return type_typeexpr(opt, TK_ISECTTYPE, l_type, r_type);
}

// Adds each of `types` that isn't equivalent to one of `others`, and that is a
// subtype of `other`, which has those, to `result`, a union.
static void add_unmatched(pass_opt_t* opt, ast_t* result, astlist_t* types,
  astlist_t* others, ast_t* other, join_t* join)
{
  for(astlist_t* m = types; m != NULL; m = astlist_next(m))
  {
    ast_t* type = astlist_data(m);
    bool matched = false;

    for(astlist_t* o = others; !matched && (o != NULL); o = astlist_next(o))
      matched = types_are_equivalent(type, astlist_data(o), opt);

    if(!matched && is_subtype_exact_dontcare(type, other, opt))
      append_one_to_union(opt, result, type, join);
  }
}

// The intersection of `a` and `b`, at least one of which is a union: the union
// of the intersections of each two members that are equivalent or can overlap.
// NULL if two of those have no valid one, such as Array[I1] and Array[I2] in
// (Array[I1] | Array[I2]) and (Array[I1] | None), even if the other members
// include them. For parameters, such members don't count if the others make up
// the whole type. That's enough to check an argument that has a type. One that
// takes its type from the parameter uses type_intersect_all.
static ast_t* intersect_unions(pass_opt_t* opt, bool is_param, ast_t* a,
  ast_t* b)
{
  // Two members of one union can have no intersection, such as Array[I1] and
  // Array[I2]. That isn't a conflict if both unions are the same type.
  if(types_are_equivalent(a, b, opt) && guard_types_merge(a, b, opt) &&
    !viewpoint_erases_declared_unsat_origin(b, a, opt))
    return ast_dup(a);

  astlist_t* a_members = NULL;
  astlist_t* b_members = NULL;
  astlist_t* owned = NULL;
  guard_typeexpr_members(a, TK_UNIONTYPE, &a_members, &owned);
  guard_typeexpr_members(b, TK_UNIONTYPE, &b_members, &owned);
  ast_t* result = ast_from(a, TK_UNIONTYPE);
  join_t join = {is_param, false};

  // If one type includes the other, two members that aren't equivalent add
  // nothing.
  bool related = is_subtype_exact_dontcare(a, b, opt) ||
    is_subtype_exact_dontcare(b, a, opt);

  for(astlist_t* m = a_members; m != NULL; m = astlist_next(m))
  {
    for(astlist_t* o = b_members; o != NULL; o = astlist_next(o))
    {
      if(!types_are_equivalent(astlist_data(m), astlist_data(o), opt) &&
        (related || (could_overlap(astlist_data(m), astlist_data(o), opt) ==
          OVERLAP_NO)))
        continue;

      ast_t* joined = type_join(opt, TK_ISECTTYPE, is_param, astlist_data(m),
        astlist_data(o));

      if(joined == NULL)
      {
        join.conflict = true;
        continue;
      }

      type_append_members(opt, result, joined, true, &join);
      ast_free_unattached(joined);
    }
  }

  add_unmatched(opt, result, a_members, b_members, b, &join);
  add_unmatched(opt, result, b_members, a_members, a, &join);
  bool conflict = join.conflict && !(is_param &&
    is_subtype_exact_dontcare(a, result, opt) &&
    is_subtype_exact_dontcare(b, result, opt));
  conflict = conflict || (ast_child(result) == NULL);

  astlist_free(a_members);
  astlist_free(b_members);

  for(astlist_t* o = owned; o != NULL; o = astlist_next(o))
    ast_free_unattached(astlist_data(o));

  astlist_free(owned);

  if(conflict)
  {
    ast_free_unattached(result);
    return NULL;
  }

  return result;
}

// type_join for two types that aren't aliases, and that aren't the same.
static ast_t* join_unfolded(pass_opt_t* opt, token_id t, bool is_param,
  ast_t* a, ast_t* b)
{
  bool is_union = t == TK_UNIONTYPE;

  if(!is_union && (ast_id(a) == TK_TUPLETYPE) && (ast_id(b) == TK_TUPLETYPE) &&
    (ast_childcount(a) == ast_childcount(b)))
  {
    bool indet_ab = false;
    bool indet_ba = false;
    bool drops_ab = typeexpr_drops_member_noting_indeterminate(t, a, b,
      &indet_ab, opt);
    bool drops_ba = !drops_ab && typeexpr_drops_member_noting_indeterminate(t,
      b, a, &indet_ba, opt);

    if(!drops_ab && !drops_ba)
    {
      if(indet_ab || indet_ba)
        return NULL;

      return join_tuples(opt, t, is_param, false, a, b);
    }
  }

  // Two equivalent tuples can become a third one.
  if(!has_tuple(a) || !has_tuple(b))
  {
    bool indet_ba = false;

    if(typeexpr_drops_member_noting_indeterminate(t, b, a, &indet_ba, opt))
      return ast_dup(a);

    bool indet_ab = false;

    if(typeexpr_drops_member_noting_indeterminate(t, a, b, &indet_ab, opt))
      return ast_dup(b);

    if(indet_ba || indet_ab)
      return NULL;
  }

  ast_t* joined;
  join_t join = {is_param, false};

  if(!is_union &&
    ((ast_id(a) == TK_UNIONTYPE) || (ast_id(b) == TK_UNIONTYPE)))
  {
    joined = intersect_unions(opt, is_param, a, b);

    if(joined == NULL)
      return NULL;
  } else {
    // The members of `a` don't have to be compared with each other again,
    // unless an alias can be for a union with a tuple.
    if((ast_id(a) == t) && !has_tuple(a))
    {
      joined = ast_dup(a);
    } else {
      joined = ast_from(a, t);
      type_append_members(opt, joined, a, is_union, &join);
    }

    type_append_members(opt, joined, b, is_union, &join);
  }

  if(ast_childcount(joined) == 1)
  {
    ast_t* child = ast_pop(joined);
    ast_free_unattached(joined);
    joined = child;
  }

  // A union can't have a struct or a bare type as one of several members.
  union_member_t kind;

  if(is_union && (ast_id(joined) == TK_UNIONTYPE) &&
    (typeexpr_forbidden_member(joined, opt, &kind, NULL) != NULL))
    join.conflict = true;

  // isect_types_valid leaves bare types to check_forbidden_members (flatten.c).
  if(join.conflict || (!is_union && (!isect_types_valid(joined, opt) ||
    ((ast_id(joined) == TK_ISECTTYPE) && is_bare(joined, opt)))))
  {
    ast_free_unattached(joined);
    return NULL;
  }

  return joined;
}

ast_t* type_join(pass_opt_t* opt, token_id t, bool is_param, ast_t* a, ast_t* b)
{
  pony_assert((t == TK_UNIONTYPE) || (t == TK_ISECTTYPE));

  // If this can't be decided for the whole types, it's decided for their
  // members (append_one_to_typeexpr).
  if(type_same_tree(a, b) || guard_type_is_more_specific(a, b, NULL, opt))
    return ast_dup(a);

  if(guard_type_is_more_specific(b, a, NULL, opt))
    return ast_dup(b);

  ast_t* a_type = (ast_id(a) == TK_TYPEALIASREF) ? typealias_unfold(a) : a;
  ast_t* b_type = (ast_id(b) == TK_TYPEALIASREF) ? typealias_unfold(b) : b;
  ast_t* joined = NULL;

  if((a_type != NULL) && (b_type != NULL))
    joined = join_unfolded(opt, t, is_param, a_type, b_type);

  if(a_type != a)
    ast_free_unattached(a_type);

  if(b_type != b)
    ast_free_unattached(b_type);

  return joined;
}

// What a type argument is if it meets both `a` and `b`, parts of a condition or
// a constraint that are neither unions, intersections, tuples nor aliases, or
// `a` from an earlier call. NULL if nothing meets both. If the two can't be
// combined into one type, this is the one that says more, so the result can
// allow more than both do, and never less. The caller frees it.
static ast_t* meet_two(pass_opt_t* opt, ast_t* a, ast_t* b)
{
  if(is_subtype_constraint(a, b, NULL, opt))
    return ast_dup(a);

  if(is_subtype_constraint(b, a, NULL, opt))
    return ast_dup(b);

  // Nothing is of two classes.
  if((ast_id(a) == TK_NOMINAL) && (ast_id(b) == TK_NOMINAL) &&
    !is_bare_cap_set(a) && !is_bare_cap_set(b) &&
    (ast_data(a) != ast_data(b)) && is_concrete(a) && is_concrete(b))
    return NULL;

  ast_t* both = ast_from(a, TK_ISECTTYPE);
  ast_append(both, ast_dup(a));
  ast_append(both, ast_dup(b));
  ast_t* limited = NULL;

  switch(typeparam_combine_constraint_caps(both, &limited))
  {
    case COMBINE_CAPS_IMPOSSIBLE:
      ast_free_unattached(both);
      return NULL;

    case COMBINE_CAPS_CHANGED:
      ast_free_unattached(both);
      both = limited;
      break;

    case COMBINE_CAPS_SAME:
    case COMBINE_CAPS_TOO_LARGE:
      break;
  }

  // With the capabilities that both allow, one can say all that the other does.
  // In `(C #read & Any val)`, that's the `C val`.
  ast_t* met = NULL;

  if((ast_id(both) == TK_ISECTTYPE) && (ast_childcount(both) == 2))
  {
    AST_GET_CHILDREN(both, x, y);

    if(is_bare_cap_set(y) || is_subtype_constraint(x, y, NULL, opt))
      met = ast_dup(x);
    else if(is_bare_cap_set(x) || is_subtype_constraint(y, x, NULL, opt))
      met = ast_dup(y);
    else
      met = type_isect(opt, x, y);

    if(met == NULL)
      met = ast_dup(is_top_type(x, true, opt) ? y : x);
    else if(ast_parent(met) != NULL)
      met = ast_dup(met);
  } else {
    met = ast_dup(both);
  }

  ast_free_unattached(both);
  return met;
}

// Limits the work of type_condition_alts.
typedef struct combine_t
{
  pass_opt_t* opt;

  // The combinations so far, with those of elements of tuples.
  size_t work;

  // Set to the reason if something is over a limit.
  const char* limit;
} combine_t;

static ast_t* condition_alts(combine_t* combine, ast_t* type,
  cond_params_t params);

// Appends to `all` the combinations of parts that meet `type`, a condition or a
// constraint: each one is a TK_ISECTTYPE with parts that are neither unions,
// intersections nor aliases. `params` says which type parameters and viewpoints
// stand for other types. `replaced` has the type parameters whose constraints
// are around `type`. `lookups` is how many more constraints it can look at.
// Without that limit, type parameters that share their constraints would double
// the work with each level. Returns false if there are more than
// CONDITION_COMBINATIONS_MAX. This counts the combinations that nothing meets
// too, so the limit doesn't depend on the order of the parts.
static bool add_combinations(pass_opt_t* opt, ast_t* type, cond_params_t params,
  astlist_t* replaced, size_t* lookups, ast_t* all)
{
  ast_t* unfolded = NULL;

  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
      for(ast_t* m = ast_child(type); m != NULL; m = ast_sibling(m))
      {
        if(!add_combinations(opt, m, params, replaced, lookups, all))
          return false;
      }

      return true;

    case TK_ISECTTYPE:
    {
      ast_t* found = ast_from(type, TK_UNIONTYPE);
      ast_append(found, ast_from(type, TK_ISECTTYPE));
      bool ok = true;

      for(ast_t* m = ast_child(type); ok && (m != NULL); m = ast_sibling(m))
      {
        ast_t* part = ast_from(type, TK_UNIONTYPE);
        ast_t* next = ast_from(type, TK_UNIONTYPE);
        ok = add_combinations(opt, m, params, replaced, lookups, part) &&
          ((ast_childcount(found) * ast_childcount(part)) <=
            CONDITION_COMBINATIONS_MAX);

        for(ast_t* x = ast_child(found); ok && (x != NULL); x = ast_sibling(x))
        {
          for(ast_t* y = ast_child(part); y != NULL; y = ast_sibling(y))
          {
            ast_t* both = ast_dup(x);

            for(ast_t* c = ast_child(y); c != NULL; c = ast_sibling(c))
              ast_append(both, ast_dup(c));

            ast_append(next, both);
          }
        }

        ast_free_unattached(part);
        ast_free_unattached(found);
        found = next;
      }

      for(ast_t* x = ast_child(found); ok && (x != NULL); x = ast_sibling(x))
        ast_append(all, ast_dup(x));

      ast_free_unattached(found);
      return ok && (ast_childcount(all) <= CONDITION_COMBINATIONS_MAX);
    }

    case TK_TYPEALIASREF:
      unfolded = typealias_unfold(type);
      break;

    case TK_TYPEPARAMREF:
    {
      if(params == COND_PARAMS_BOUND)
        unfolded = typeparam_upper(type, opt);

      ast_t* def = (ast_t*)ast_data(type);
      ast_t* root = typeparam_root(def);

      if(((params != COND_PARAMS_CONSTRAINT) && (params != COND_PARAMS_KEEP)) ||
        !is_plain_typeparamref(type) ||
        (astlist_find(replaced, root) != NULL))
        break;

      ast_t* constraint = ast_childidx(def, 1);

      if((ast_id(constraint) == TK_NONE) ||
        is_own_constraint(constraint, def) ||
        ((ast_id(constraint) == TK_ISECTTYPE) &&
          ast_checkflag(constraint, AST_FLAG_MODIFIED_SUBJECT)))
        break;

      if(*lookups == 0)
        return false;

      (*lookups)--;
      ast_t* last = ast_childlast(all);
      replaced = astlist_push(replaced, root);
      bool ok = add_combinations(opt, constraint, COND_PARAMS_CONSTRAINT,
        replaced, lookups, all);
      ast_t* popped;
      astlist_pop(replaced, &popped);

      // `type` says all that the type parameters in its constraint say.
      if(params == COND_PARAMS_KEEP)
      {
        for(ast_t* parts = (last != NULL) ? ast_sibling(last) : ast_child(all);
          parts != NULL; parts = ast_sibling(parts))
          ast_add(parts, ast_dup(type));
      }

      return ok;
    }

    case TK_ARROW:
      unfolded = (params == COND_PARAMS_BOUND) ?
        viewpoint_full_upper(type, opt) : NULL;
      break;

    default:
      break;
  }

  if(unfolded == NULL)
  {
    ast_t* one = ast_from(type, TK_ISECTTYPE);
    ast_append(one, ast_dup(type));
    ast_append(all, one);
    return ast_childcount(all) <= CONDITION_COMBINATIONS_MAX;
  }

  bool ok = add_combinations(opt, unfolded, params, replaced, lookups, all);
  ast_free_unattached(unfolded);
  return ok;
}

// As condition_alts, and gives one type, or NULL if nothing meets `type`. If
// something is over a limit, this returns a copy of `type`.
static ast_t* combine_condition(combine_t* combine, ast_t* type,
  cond_params_t params)
{
  ast_t* alts = condition_alts(combine, type, params);

  if(alts == NULL)
    return ast_dup(type);

  if(ast_childcount(alts) > 1)
    return alts;

  ast_t* only = (ast_child(alts) != NULL) ? ast_dup(ast_child(alts)) : NULL;
  ast_free_unattached(alts);
  return only;
}

// An `&` of the types in `each` and element `index` of each tuple in `parts`.
static ast_t* elements_at(ast_t* parts, ast_t* each, size_t index)
{
  ast_t* elem = ast_dup(each);

  for(ast_t* p = ast_child(parts); p != NULL; p = ast_sibling(p))
  {
    if(ast_id(p) == TK_TUPLETYPE)
      ast_append(elem, ast_dup(ast_childidx(p, index)));
  }

  return elem;
}

// Whether element `index` of each tuple in `parts` could have a tuple in it.
static bool elements_may_have_tuple(ast_t* parts, size_t index)
{
  for(ast_t* p = ast_child(parts); p != NULL; p = ast_sibling(p))
  {
    if((ast_id(p) == TK_TUPLETYPE) &&
      !type_may_have_tuple(ast_childidx(p, index)))
      return false;
  }

  return true;
}

// Whether `type` is an `&`, or has one as a member of a union or as an element
// of a tuple.
static bool needs_combining(ast_t* type)
{
  if(ast_id(type) == TK_ISECTTYPE)
    return true;

  if((ast_id(type) != TK_UNIONTYPE) && (ast_id(type) != TK_TUPLETYPE))
    return false;

  for(ast_t* m = ast_child(type); m != NULL; m = ast_sibling(m))
  {
    if(needs_combining(m))
      return true;
  }

  return false;
}

// What a type argument is if it meets each part in `parts`, which is from
// add_combinations. NULL if nothing does.
static ast_t* meet_all(combine_t* combine, ast_t* parts, cond_params_t params)
{
  pass_opt_t* opt = combine->opt;
  ast_t* tuple = NULL;
  size_t tuples = 0;

  for(ast_t* p = ast_child(parts); p != NULL; p = ast_sibling(p))
  {
    if(ast_id(p) != TK_TUPLETYPE)
      continue;

    if(tuple == NULL)
      tuple = p;
    else if(ast_childcount(p) != ast_childcount(tuple))
      return NULL;

    tuples++;
  }

  if(tuple == NULL)
  {
    ast_t* met = ast_dup(ast_child(parts));

    for(ast_t* p = ast_childidx(parts, 1); (met != NULL) && (p != NULL);
      p = ast_sibling(p))
    {
      ast_t* next = meet_two(opt, met, p);
      ast_free_unattached(met);
      met = next;
    }

    return met;
  }

  // A tuple meets an empty interface, such as `Any val`, or a capability set if
  // each element does. It never meets another type that isn't a tuple.
  ast_t* each = ast_from(parts, TK_ISECTTYPE);
  ast_t* kept = ast_from(parts, TK_ISECTTYPE);

  for(ast_t* p = ast_child(parts); p != NULL; p = ast_sibling(p))
  {
    if(ast_id(p) == TK_TUPLETYPE)
      continue;

    if((ast_id(p) == TK_TYPEPARAMREF) || (ast_id(p) == TK_ARROW))
    {
      if((params == COND_PARAMS_KEEP) || (params == COND_PARAMS_STAY))
        ast_append(kept, ast_dup(p));

      continue;
    }

    if(!is_bare_cap_set(p) && !is_top_type(p, true, opt))
    {
      ast_free_unattached(each);
      ast_free_unattached(kept);
      return NULL;
    }

    bool implied = false;

    for(ast_t* t = tuple; !implied && (t != NULL); t = ast_sibling(t))
      implied = (ast_id(t) == TK_TUPLETYPE) &&
        is_subtype_constraint(t, p, NULL, opt);

    if(!implied)
      ast_append(each, ast_dup(p));
  }

  ast_t* met;

  // An element that is in no `&` stays as written.
  bool alone = (tuples == 1) && (ast_child(each) == NULL);

  if(alone && !needs_combining(tuple))
  {
    met = ast_dup(tuple);
  } else {
    // A value of an element has the type parameter as its type, and not the
    // bound of that.
    cond_params_t in_elem = ((params == COND_PARAMS_KEEP) ||
      (params == COND_PARAMS_STAY)) ? COND_PARAMS_STAY : COND_PARAMS_DROP;
    size_t count = ast_childcount(tuple);
    met = ast_dup(tuple);

    // Combining tuples inside an element can take much more work than the other
    // elements. It's not necessary if nothing meets one of those.
    for(int with_tuple = 0; (met != NULL) && (with_tuple < 2); with_tuple++)
    {
      for(size_t i = 0; (met != NULL) && (i < count); i++)
      {
        if((elements_may_have_tuple(parts, i) != (with_tuple == 1)) ||
          (alone && !needs_combining(ast_childidx(tuple, i))))
          continue;

        ast_t* both = elements_at(parts, each, i);
        ast_t* m = combine_condition(combine, both, in_elem);
        ast_free_unattached(both);

        if(m != NULL)
        {
          ast_t* elem = ast_childidx(met, i);
          ast_replace(&elem, m);
        } else {
          ast_free_unattached(met);
          met = NULL;
        }
      }
    }
  }

  if((met != NULL) && (ast_child(kept) != NULL))
  {
    ast_add(kept, met);
    met = kept;
  } else {
    ast_free_unattached(kept);
  }

  ast_free_unattached(each);
  return met;
}

// As type_condition_alts.
static ast_t* condition_alts(combine_t* combine, ast_t* type,
  cond_params_t params)
{
  if(combine->limit != NULL)
    return NULL;

  ast_t* all = ast_from(type, TK_UNIONTYPE);

  size_t lookups = CONSTRAINT_LOOKUPS_MAX;

  if(!add_combinations(combine->opt, type, params, NULL, &lookups, all))
    combine->limit = CONDITION_TOO_MANY;

  combine->work += ast_childcount(all);

  if((combine->limit == NULL) && (combine->work > CONDITION_WORK_MAX))
    combine->limit = CONDITION_TOO_MUCH_WORK;

  ast_t* alts = ast_from(type, TK_UNIONTYPE);

  for(ast_t* parts = ast_child(all);
    (combine->limit == NULL) && (parts != NULL); parts = ast_sibling(parts))
  {
    ast_t* met = meet_all(combine, parts, params);

    if(met != NULL)
      ast_append(alts, met);
  }

  ast_free_unattached(all);

  if(combine->limit == NULL)
    return alts;

  ast_free_unattached(alts);
  return NULL;
}

static bool has_cap(combine_t* combine, ast_t* type);

// Whether something can have a capability that each part in `parts`, which is
// from add_combinations, allows.
static bool parts_have_cap(combine_t* combine, ast_t* parts)
{
  ast_t* tuple = NULL;
  ast_t* each = ast_from(parts, TK_ISECTTYPE);
  bool same_count = true;

  for(ast_t* p = ast_child(parts); p != NULL; p = ast_sibling(p))
  {
    if(ast_id(p) == TK_TUPLETYPE)
    {
      if(tuple == NULL)
        tuple = p;

      same_count = same_count && (ast_childcount(p) == ast_childcount(tuple));
    } else if(ast_id(p) == TK_NOMINAL) {
      ast_append(each, ast_dup(p));
    }
  }

  bool ok = true;

  if(tuple == NULL)
  {
    ok = typeparam_constraint_has_cap(
      (ast_childcount(parts) == 1) ? ast_child(parts) : parts);
  } else if(same_count) {
    size_t count = ast_childcount(tuple);

    for(size_t i = 0; ok && (i < count); i++)
    {
      ast_t* elem = elements_at(parts, each, i);
      ok = has_cap(combine, elem);
      ast_free_unattached(elem);
    }
  }

  ast_free_unattached(each);
  return ok;
}

static bool has_cap(combine_t* combine, ast_t* type)
{
  ast_t* all = ast_from(type, TK_UNIONTYPE);
  size_t lookups = CONSTRAINT_LOOKUPS_MAX;
  bool ok = !add_combinations(combine->opt, type, COND_PARAMS_STAY, NULL,
    &lookups, all);
  combine->work += ast_childcount(all);
  ok = ok || (combine->work > CONDITION_WORK_MAX);

  for(ast_t* parts = ast_child(all); !ok && (parts != NULL);
    parts = ast_sibling(parts))
    ok = parts_have_cap(combine, parts);

  ast_free_unattached(all);
  return ok;
}

bool type_condition_has_cap(pass_opt_t* opt, ast_t* type)
{
  if(!type_may_have_tuple(type))
    return typeparam_constraint_has_cap(type);

  combine_t combine = {opt, 0, NULL};
  return has_cap(&combine, type);
}

ast_t* type_condition_alts(pass_opt_t* opt, ast_t* type, cond_params_t params,
  const char** limit)
{
  combine_t combine = {opt, 0, NULL};
  ast_t* alts = condition_alts(&combine, type, params);

  if((alts == NULL) && (limit != NULL))
    *limit = combine.limit;

  return alts;
}

// Gives each type in `*typep`, an element of a tuple from a condition, one
// capability in place of a set: the least one that covers the set. A value
// can't have a type with a set. A type parameter keeps its own.
static void cover_capsets(pass_opt_t* opt, ast_t** typep)
{
  ast_t* type = *typep;

  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
        cover_capsets(opt, &child);
      return;

    case TK_ARROW:
    {
      // A viewpoint stays, unless its right side has a set.
      ast_t* right = viewpoint_right_end(type);

      if((ast_id(right) != TK_NOMINAL) || is_bare_cap_set(right) ||
        !is_cap_set(type_cap(right)))
        return;

      ast_t* upper = viewpoint_full_upper(type, opt);

      if(upper == NULL)
        return;

      ast_replace(typep, upper);
      cover_capsets(opt, typep);
      return;
    }

    case TK_NOMINAL:
    {
      token_id caps[CAP_SPLIT_MAX];
      token_id ephs[CAP_SPLIT_MAX];
      int count = 0;
      token_id cap;
      token_id eph;

      // has_element_type reports an element without a type.
      if(is_bare_cap_set(type) ||
        !viewpoint_written_caps(type, caps, ephs, &count, opt) ||
        (count < 2) ||
        !viewpoint_join_caps(caps, ephs, count, true, NULL, &cap, &eph, NULL))
        return;

      ast_t* covered = ast_dup(type);
      type_clear_changes(covered);
      type_set_eph(covered, TK_NONE);
      ast_replace(typep, set_start_cap_and_ephemeral(covered, cap, eph));
      ast_free_unattached(covered);
      return;
    }

    default: {}
  }
}

// Whether `type` has a capability set without a type in it, outside of type
// arguments.
static bool has_bare_cap_set(ast_t* type)
{
  if(ast_id(type) == TK_ARROW)
    type = viewpoint_right_end(type);

  if(is_bare_cap_set(type))
    return true;

  if((ast_id(type) != TK_UNIONTYPE) && (ast_id(type) != TK_ISECTTYPE) &&
    (ast_id(type) != TK_TUPLETYPE))
    return false;

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if(has_bare_cap_set(child))
      return true;
  }

  return false;
}

bool has_element_type(pass_opt_t* opt, ast_t* pos, ast_t* elem)
{
  if(!has_bare_cap_set(elem))
    return true;

  ast_error(opt->check.errors, pos,
    "this element has no type, because the condition has only a capability for "
    "it, or for a part of it");
  return false;
}

// False if `type` certainly can be something other than a tuple, going by its
// aliases and the constraints of its type parameters. Otherwise, its
// alternatives say what it is (type_condition_alts). This doesn't write out the
// bound of a type parameter, which can be exponentially larger than its
// constraint, and finds that out first for the many types without tuples.
// `seen` has the type parameters for which this is false, and the ones whose
// constraint is being checked. `tuples` has the ones that always are.
static bool can_be_only_tuples(ast_t* type, astlist_t** seen,
  astlist_t** tuples, alias_memo_t* memo)
{
  switch(ast_id(type))
  {
    case TK_TUPLETYPE:
      return true;

    case TK_UNIONTYPE:
      for(ast_t* m = ast_child(type); m != NULL; m = ast_sibling(m))
      {
        if(!can_be_only_tuples(m, seen, tuples, memo))
          return false;
      }

      return true;

    case TK_ISECTTYPE:
    {
      // Only a tuple is both a `((C, D) | None)` and a `((C, D) | E)`.
      size_t with_tuple = 0;

      for(ast_t* m = ast_child(type); m != NULL; m = ast_sibling(m))
      {
        if(can_be_only_tuples(m, seen, tuples, memo))
          return true;

        if(type_may_have_tuple(m))
          with_tuple++;
      }

      return with_tuple > 1;
    }

    case TK_ARROW:
      return can_be_only_tuples(ast_childidx(type, 1), seen, tuples, memo);

    case TK_TYPEPARAMREF:
    {
      ast_t* def = (ast_t*)ast_data(type);

      if(astlist_find(*tuples, def) != NULL)
        return true;

      if(astlist_find(*seen, def) != NULL)
        return false;

      *seen = astlist_push(*seen, def);

      if(!can_be_only_tuples(ast_childidx(def, 1), seen, tuples, memo))
        return false;

      *tuples = astlist_push(*tuples, def);
      return true;
    }

    case TK_TYPEALIASREF:
    {
      const void* known;

      if(alias_memo_get(memo, type, &known))
        return known != NULL;

      // An alias that leads back to itself doesn't add anything.
      alias_memo_put(memo, type, NULL);
      ast_t* unfolded = typealias_unfold_nested(type);
      bool r = (unfolded != NULL) &&
        can_be_only_tuples(unfolded, seen, tuples, memo);
      ast_free_unattached(unfolded);

      if(r)
        alias_memo_put(memo, type, (const void*)type);

      return r;
    }

    default:
      return false;
  }
}

// The tuples that `type` stands for, as a union, or NULL if it can be something
// else. In a viewpoint `T->A`, each element keeps the `T->`, unless that can't
// go to the elements. Then they are from the upper bound of the viewpoint.
static ast_t* tuple_alts(pass_opt_t* opt, ast_t* type)
{
  if(ast_id(type) == TK_ARROW)
  {
    AST_GET_CHILDREN(type, left, right);
    ast_t* alts = tuple_alts(opt, right);

    if(alts == NULL)
      return NULL;

    ast_t* viewed = ast_from(type, TK_UNIONTYPE);
    bool ok = true;

    for(ast_t* alt = ast_child(alts); ok && (alt != NULL);
      alt = ast_sibling(alt))
    {
      ast_t* v = viewpoint_type(left, alt, opt);
      ok = (v != NULL) && (ast_id(v) == TK_TUPLETYPE);

      if(ok)
        ast_append(viewed, v);
      else if(v != alt)
        ast_free_unattached(v);
    }

    ast_free_unattached(alts);

    if(ok)
      return viewed;

    ast_free_unattached(viewed);
  }

  ast_t* alts = type_condition_alts(opt, type, COND_PARAMS_BOUND, NULL);

  if(alts == NULL)
    return NULL;

  for(ast_t* alt = ast_child(alts); alt != NULL; alt = ast_sibling(alt))
  {
    if(ast_id(alt) != TK_TUPLETYPE)
    {
      ast_free_unattached(alts);
      return NULL;
    }

  }

  return alts;
}

static bool maybe_only_tuples(ast_t* type)
{
  if(!type_may_have_tuple(type))
    return false;

  alias_memo_t* memo = alias_memo_create();
  astlist_t* seen = NULL;
  astlist_t* tuples = NULL;
  bool maybe = can_be_only_tuples(type, &seen, &tuples, memo);
  astlist_free(seen);
  astlist_free(tuples);
  alias_memo_free(memo);
  return maybe;
}

ast_t* type_tuple_alts(pass_opt_t* opt, ast_t* type, size_t count)
{
  ast_t* alts = maybe_only_tuples(type) ? tuple_alts(opt, type) : NULL;
  bool same_count = (alts != NULL) && (ast_child(alts) != NULL);

  for(ast_t* alt = same_count ? ast_child(alts) : NULL; alt != NULL;
    alt = ast_sibling(alt))
    same_count = same_count && (ast_childcount(alt) == count);

  if(same_count)
    return alts;

  ast_free_unattached(alts);
  return NULL;
}

ast_t* type_tuple_bound(pass_opt_t* opt, ast_t* type)
{
  if(!maybe_only_tuples(type))
    return NULL;

  ast_t* alts = tuple_alts(opt, type);

  if(alts == NULL)
    return NULL;

  ast_t* result = NULL;

  for(ast_t* alt = ast_child(alts); alt != NULL; alt = ast_sibling(alt))
  {
    ast_t* prev = result;
    result = type_union(opt, prev, alt);

    if(result != prev)
      ast_free_unattached(prev);
  }

  if((result != NULL) && (ast_parent(result) != NULL))
  {
    result = ast_dup(result);
    ast_set_scope(result, ast_scope_parent(type));
  }

  ast_free_unattached(alts);

  if(result != NULL)
    cover_capsets(opt, &result);

  return result;
}

void explain_no_tuple(pass_opt_t* opt, ast_t* pos, ast_t* type)
{
  if(((ast_id(type) != TK_TYPEPARAMREF) && (ast_id(type) != TK_ARROW)) ||
    !type_may_have_tuple(type))
    return;

  const char* limit = NULL;
  ast_t* alts = type_condition_alts(opt, type, COND_PARAMS_BOUND, &limit);

  if(alts == NULL)
  {
    ast_error_continue(opt->check.errors, pos, "%s", limit);
  } else if(ast_child(alts) == NULL) {
    ast_error_continue(opt->check.errors, pos,
      "no type argument meets both the condition and the constraint of %s",
      ast_print_type(type, opt->strtab));
  } else if(ast_childcount(alts) > 1) {
    bool has_tuple = false;

    for(ast_t* alt = ast_child(alts); alt != NULL; alt = ast_sibling(alt))
      has_tuple = has_tuple || (ast_id(alt) == TK_TUPLETYPE);

    if(has_tuple)
      ast_error_continue(opt->check.errors, pos,
        "%s can be any type in %s, so use a match to find out which one it is",
        ast_print_type(type, opt->strtab), ast_print_type(alts, opt->strtab));
  }

  ast_free_unattached(alts);
}

// Append the members of `type` to `members`, as a destructuring assignment
// sees them: type aliases expanded, nested unions flattened, and a type
// parameter or a viewpoint as its tuples (type_tuple_bound). `seen` has the
// aliases already expanded, which add nothing when they repeat.
static void destructure_members(pass_opt_t* opt, ast_t* type, ast_t* members,
  alias_memo_t* seen)
{
  switch(ast_id(type))
  {
    case TK_TYPEALIASREF:
    {
      const void* ignored;

      if(alias_memo_get(seen, type, &ignored))
        return;

      alias_memo_put(seen, type, NULL);
      ast_t* unfolded = typealias_unfold_nested(type);

      if(unfolded != NULL)
      {
        destructure_members(opt, unfolded, members, seen);
        ast_free_unattached(unfolded);
      } else {
        ast_append(members, ast_dup(type));
      }
      return;
    }

    case TK_UNIONTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
        destructure_members(opt, child, members, seen);
      return;

    case TK_TYPEPARAMREF:
    case TK_ARROW:
    {
      ast_t* bound = type_tuple_bound(opt, type);

      if(bound != NULL)
      {
        destructure_members(opt, bound, members, seen);
        ast_free_unattached(bound);
      } else {
        ast_append(members, ast_dup(type));
      }
      return;
    }

    default:
      // A copy: `type` can be a type with no parent, such as an expression's
      // type, which appending would take over.
      ast_append(members, ast_dup(type));
      return;
  }
}

static ast_t* destructure_member_list(pass_opt_t* opt, ast_t* type)
{
  ast_t* members = ast_blank(TK_NONE);
  alias_memo_t* seen = alias_memo_create();
  destructure_members(opt, type, members, seen);
  alias_memo_free(seen);
  return members;
}

token_id type_destructure_check(pass_opt_t* opt, ast_t* type, size_t arity)
{
  ast_t* members = destructure_member_list(opt, type);
  token_id result = TK_TUPLETYPE;

  if(ast_childcount(members) == 1)
  {
    ast_t* only = ast_child(members);

    if(ast_id(only) != TK_TUPLETYPE)
      result = ast_id(only);
    else if(ast_childcount(only) != arity)
      result = TK_NONE;
  } else {
    for(ast_t* member = ast_child(members); member != NULL;
      member = ast_sibling(member))
    {
      if((ast_id(member) != TK_TUPLETYPE) ||
        (ast_childcount(member) != arity))
      {
        // An intersection member gives TK_ISECTTYPE, the same result as an
        // intersection on its own.
        result = (ast_id(member) == TK_ISECTTYPE) ? TK_ISECTTYPE :
          TK_UNIONTYPE;
        break;
      }
    }
  }

  ast_free(members);
  return result;
}

ast_t* type_destructure_elem(pass_opt_t* opt, ast_t* type, size_t index)
{
  ast_t* members = destructure_member_list(opt, type);
  ast_t* elem_type = NULL;

  for(ast_t* member = ast_child(members); member != NULL;
    member = ast_sibling(member))
  {
    pony_assert(ast_id(member) == TK_TUPLETYPE);
    ast_t* member_elem = ast_childidx(member, index);
    ast_t* prev = elem_type;
    elem_type = type_union(opt, prev, member_elem);

    if(elem_type != prev)
      ast_free_unattached(prev);
  }

  // The element can be a node of `members`, which is freed here.
  if((elem_type != NULL) && (ast_parent(elem_type) != NULL))
    elem_type = ast_dup(elem_type);

  ast_free(members);
  return elem_type;
}

ast_t* type_for_class(pass_opt_t* opt, ast_t* def, ast_t* ast,
  token_id cap, token_id ephemeral, bool expr)
{
  AST_GET_CHILDREN(def, id, typeparams);

  BUILD(typeargs, ast, NODE(TK_NONE));

  BUILD(type, ast,
    NODE(TK_NOMINAL,
      NODE(TK_NONE)
      TREE(id)
      TREE(typeargs)
      NODE(cap)
      NODE(ephemeral)));

  if(ast_id(typeparams) == TK_TYPEPARAMS)
  {
    ast_setid(typeargs, TK_TYPEARGS);
    ast_t* typeparam = ast_child(typeparams);

    // Once names are resolved, each argument refers to the class's own
    // parameter rather than naming it: at `ast`, a method's type parameter
    // with the same name would hide the class's. Before then (the sugar pass)
    // the names pass resolves the names where the class is written.
    bool by_name = (pass_id)ast_checkflag(def, AST_FLAG_PASS_MASK) <
      PASS_NAME_RESOLUTION;

    while(typeparam != NULL)
    {
      ast_t* typeparam_id = ast_child(typeparam);

      if(by_name)
      {
        ast_t* typearg = type_sugar(ast, NULL, ast_name(typeparam_id), opt);
        ast_set_nice_name(ast_childidx(typearg, 1),
          ast_nice_name(typeparam_id), opt->strtab);
        ast_append(typeargs, typearg);
        typeparam = ast_sibling(typeparam);
        continue;
      }

      BUILD(typearg, ast,
        NODE(TK_TYPEPARAMREF,
          NICE_ID(ast_name(typeparam_id), ast_nice_name(typeparam_id))
          NONE
          NONE));
      ast_setdata(typearg, typeparam);

      // Inside an iftype, refer to the narrowing of the parameter in scope.
      ast_setdata(typearg, typeparam_resolve(typearg, ast, opt->strtab));
      ast_append(typeargs, typearg);

      if(expr)
        flatten_typeparamref(opt, typearg);

      typeparam = ast_sibling(typeparam);
    }
  }

  if(expr)
    names_nominal_def(opt, &type, def, false);

  return type;
}

ast_t* type_for_this(pass_opt_t* opt, ast_t* ast, token_id cap,
  token_id ephemeral)
{
  typecheck_t* t = &opt->check;
  return type_for_class(opt, t->frame->type, ast, cap, ephemeral, false);
}

ast_t* type_for_fun(ast_t* method, ast_t* source)
{
  AST_GET_CHILDREN(method, cap, name, typeparams, params, result);
  token_id fcap = ast_id(cap);

  if(fcap == TK_NONE)
    fcap = TK_TAG;

  // The params may already have types attached. If we build the function type
  // directly from those we'll get nested types which can mess things up. To
  // avoid this make a clean version of the params without types.
  ast_t* clean_params = ast_dup(params);

  for(ast_t* p = ast_child(clean_params); p != NULL; p = ast_sibling(p))
  {
    ast_settype(p, NULL);
    ast_t* def_arg = ast_childidx(p, 2);

    if(ast_id(def_arg) != TK_NONE)
      ast_setdata(def_arg, source);
  }

  BUILD(fun, method,
    NODE(TK_FUNTYPE,
      NODE(fcap) TREE(typeparams) TREE(clean_params) TREE(result)));

  return fun;
}

typedef enum cap_write_t
{
  CAP_WRITE_CONVERT,
  CAP_WRITE_START,
  CAP_WRITE_REPLACE
} cap_write_t;

static ast_t* write_cap_and_ephemeral(ast_t* type, token_id cap,
  token_id ephemeral, cap_write_t write, capentry_kind_t kind, ast_t* pos)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    {
      ast_t* child = ast_child(type);
      type = ast_from(type, ast_id(type));

      while(child != NULL)
      {
        ast_append(type, write_cap_and_ephemeral(child, cap, ephemeral, write,
          kind, pos));
        child = ast_sibling(child);
      }

      return type;
    }

    case TK_TYPEALIASREF:
    {
      // An alias reference holds no recorded changes. A converted or replaced
      // capability is written on the types it unfolds to, so it reaches a
      // viewpoint or a tuple element in the alias body as it would without
      // the alias.
      if(((write == CAP_WRITE_CONVERT) || (write == CAP_WRITE_REPLACE)) &&
        (cap != TK_NONE))
      {
        ast_t* unfolded = typealias_unfold(type);

        if(unfolded != NULL)
        {
          ast_t* r_type = write_cap_and_ephemeral(unfolded, cap, ephemeral,
            write, kind, pos);
          ast_free_unattached(unfolded);
          return r_type;
        }
      }

      type = ast_dup(type);

      if(cap != TK_NONE)
      {
        if(write == CAP_WRITE_REPLACE)
          type_replace_cap(type, cap);
        else
          type_set_start_cap(type, cap);
      }

      type_set_eph(type, ephemeral);
      return type;
    }

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    {
      type = ast_dup(type);

      if(cap != TK_NONE)
      {
        if(type_normalize_bare_cap(type, cap))
          return type;

        switch(write)
        {
          case CAP_WRITE_CONVERT:
            type_convert(type, kind, cap, cap, TK_NONE, type_eph(type), pos);
            break;

          case CAP_WRITE_START:
            type_set_start_cap(type, cap);
            break;

          case CAP_WRITE_REPLACE:
            type_replace_cap(type, cap);
            break;
        }
      }

      type_set_eph(type, ephemeral);
      return type;
    }

    case TK_ARROW:
      // Just use the lhs of the viewpoint type.
      return write_cap_and_ephemeral(ast_childidx(type, 1), cap, ephemeral,
        write, kind, pos);

    default: {}
  }

  pony_assert(0);
  return NULL;
}

ast_t* convert_cap_and_ephemeral(ast_t* type, token_id cap,
  token_id ephemeral, capentry_kind_t kind, ast_t* pos)
{
  pony_assert((kind == CAPENTRY_RECOVER_OUTER) ||
    (kind == CAPENTRY_LOOKUP_RECEIVER) || (kind == CAPENTRY_NEED));

  return write_cap_and_ephemeral(type, cap, ephemeral, CAP_WRITE_CONVERT,
    kind, pos);
}

ast_t* set_start_cap_and_ephemeral(ast_t* type, token_id cap,
  token_id ephemeral)
{
  // Setting the start records no change, so the kind and position are unused.
  return write_cap_and_ephemeral(type, cap, ephemeral, CAP_WRITE_START,
    CAPENTRY_NEED, NULL);
}

ast_t* replace_cap_and_ephemeral(ast_t* type, token_id cap,
  token_id ephemeral)
{
  // Replacing records no change, so the kind and position are unused.
  return write_cap_and_ephemeral(type, cap, ephemeral, CAP_WRITE_REPLACE,
    CAPENTRY_NEED, NULL);
}

bool typeexpr_in_built_constraint(ast_t* ast)
{
  if(!ast_checkflag(ast, AST_FLAG_SYNTHESIZED))
    return false;

  ast_t* parent = ast_parent(ast);

  while((parent != NULL) && ((ast_id(parent) == TK_UNIONTYPE) ||
    (ast_id(parent) == TK_ISECTTYPE)))
    parent = ast_parent(parent);

  return (parent != NULL) && (ast_id(parent) == TK_TYPEPARAM);
}

static bool isect_preserves_nesting(ast_t* node)
{
  return (ast_id(node) == TK_ISECTTYPE) &&
    (ast_checkflag(node, AST_FLAG_MODIFIED_SUBJECT) ||
      typeexpr_in_built_constraint(node));
}

ast_t* typeexpr_hoist_same_kind_child(ast_t* child)
{
  ast_t* parent = ast_parent(child);

  if(parent == NULL)
    return child;

  token_id kind = ast_id(parent);

  if(((kind != TK_UNIONTYPE) && (kind != TK_ISECTTYPE)) ||
    isect_preserves_nesting(parent))
    return child;

  if((ast_id(child) != kind) || isect_preserves_nesting(child))
    return child;

  ast_t* next = ast_sibling(child);
  ast_t* cur = child;
  ast_t* last = NULL;

  while(cur != next)
  {
    if((ast_id(cur) == kind) && !isect_preserves_nesting(cur))
    {
      ast_t* first = ast_pop(cur);
      pony_assert(first != NULL);
      ast_t* ins = cur;
      ast_t* member;

      while((member = ast_pop(cur)) != NULL)
        ins = ast_add_sibling(ins, member);

      ast_replace(&cur, first);
      continue;
    }

    last = cur;
    cur = ast_sibling(cur);
  }

  return last;
}
