#include "assemble.h"
#include "alias.h"
#include "isect.h"
#include "typealias.h"
#include "guard.h"
#include "overlap.h"
#include "subtype.h"
#include "type_assume.h"
#include "viewpoint.h"
#include "cap.h"
#include "../ast/token.h"
#include "../ast/astbuild.h"
#include "../ast/printbuf.h"
#include "../expr/literal.h"
#include "../pass/names.h"
#include "typeparam.h"
#include "union_fold.h"
#include "../pass/flatten.h"
#include "../pass/expr.h"
#include "../pkg/package.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <stdlib.h>
#include <string.h>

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

// The state of a type_join.
typedef struct join_t
{
  // The types are those of parameters.
  bool is_param;

  // No type joins two parts of the types, or they are too large to find out
  // whether one is more specific.
  bool conflict;
} join_t;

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

// Adds `type`, or what it names if it's an alias, to `members`. `t` is
// TK_UNIONTYPE or TK_ISECTTYPE. If the type is a `t`, adds its members instead,
// also nested ones. `owned` gets the unfolded aliases, which the caller frees
// when it's done with `members`. This ends for a recursive alias, because that
// has itself only in type arguments.
static void unfold_members(token_id t, ast_t* type, astlist_t** members,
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
      unfold_members(t, c, members, owned);
  } else {
    *members = astlist_append(*members, type);
  }
}

// Sets `*members` to the types of the union `type`, or to `type`. They aren't
// aliases, so that a tuple counts as one.
static void split_members(ast_t* type, astlist_t** members, astlist_t** owned)
{
  astlist_t* folded = NULL;
  guard_typeexpr_members(type, TK_UNIONTYPE, &folded, owned);

  for(astlist_t* m = folded; m != NULL; m = astlist_next(m))
    unfold_members(TK_UNIONTYPE, astlist_data(m), members, owned);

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

static void append_to_typeexpr(pass_opt_t* opt, ast_t* ast, ast_t* append,
  bool is_union, join_t* join)
{
  // An alias stays, unless its type has a tuple, because that tuple can be
  // equivalent to one in `ast`.
  if((ast_id(append) == TK_TYPEALIASREF) && has_tuple(append))
  {
    ast_t* unfolded = typealias_unfold(append);
    append_to_typeexpr(opt, ast, unfolded, is_union, join);
    ast_free_unattached(unfolded);
    return;
  }

  if(ast_id(ast) == ast_id(append))
  {
    // Add each element of the typeexpr to the new typeexpr.
    ast_t* child = ast_child(append);

    while(child != NULL)
    {
      append_to_typeexpr(opt, ast, child, is_union, join);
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
  append_to_typeexpr(opt, type, l_type, is_union, NULL);
  append_to_typeexpr(opt, type, r_type, is_union, NULL);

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

// Sets `*members` as split_members does, for a join of the tuples in them. A
// recursive alias isn't the same type as what it names (see guard_types_merge),
// so one without a tuple stays as it is.
static void split_tuple_members(ast_t* type, astlist_t** members,
  astlist_t** owned)
{
  astlist_t* folded = NULL;
  guard_typeexpr_members(type, TK_UNIONTYPE, &folded, owned);

  for(astlist_t* m = folded; m != NULL; m = astlist_next(m))
  {
    ast_t* member = astlist_data(m);

    if(has_tuple(member))
      unfold_members(TK_UNIONTYPE, member, members, owned);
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

      append_to_typeexpr(opt, result, joined, true, &join);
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
      append_to_typeexpr(opt, joined, a, is_union, &join);
    }

    append_to_typeexpr(opt, joined, b, is_union, &join);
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

// The time that an intersection takes grows with the square of its branches.
// With more than this, it's an error.
#define INTERSECT_MAX_BRANCHES 1024

bool takes_fewer(ast_t* sub, ast_t* super, pass_opt_t* opt)
{
  ast_t* c_sub = consume_type(sub, TK_NONE, false, NULL, opt);
  ast_t* c_super = consume_type(super, TK_NONE, false, NULL, opt);
  bool fewer = (c_sub != NULL) && (c_super != NULL) &&
    is_subtype(c_sub, super, NULL, opt) && !is_subtype(c_super, sub, NULL, opt);
  ast_free_unattached(c_sub);
  ast_free_unattached(c_super);
  return fewer;
}

// Whether `a` stands for `b` too in an intersection. For parameters, so does
// one that takes fewer arguments. For those of eq methods, equivalent types
// count as one.
static bool stands_for(ast_t* a, ast_t* b, isect_use_t use, pass_opt_t* opt)
{
  if(type_same_tree(a, b) || guard_type_is_more_specific(a, b, NULL, opt))
    return true;

  bool stands;

  if(use != ISECT_OF_RESULTS)
    stands = takes_fewer(a, b, opt) || ((use == ISECT_OF_EQ_PARAMS) ?
      types_are_equivalent(a, b, opt) : guard_types_merge(a, b, opt));
  else
    stands = is_subtype_exact_dontcare(a, b, opt) &&
      (!is_subtype_exact_dontcare(b, a, opt) ||
        guard_types_merge(a, b, opt));

  return stands && !viewpoint_erases_declared_unsat_origin(b, a, opt);
}

// The capability of `type`, if it is a single one and not an iso^ or a trn^. If
// not, TK_NONE. A `^` changes nothing for the others, and a trn! is a box.
static token_id single_cap(ast_t* type)
{
  if((ast_id(type) != TK_NOMINAL) && (ast_id(type) != TK_TYPEPARAMREF))
    return TK_NONE;

  token_id cap = type_cap(type);
  token_id eph = type_eph(type);

  if((cap == TK_NONE) || is_cap_set(cap))
    return TK_NONE;

  cap_aliasing(&cap, &eph);
  return (eph == TK_NONE) ? cap : TK_NONE;
}

// Whether no value has the capabilities of both `a` and `b`, such as ref and
// val. A consumed iso fits both, but ephemeral types don't count for the rule
// of a match.
static bool caps_exclude(ast_t* a, ast_t* b)
{
  if(ast_id(a) == TK_ISECTTYPE)
  {
    for(ast_t* c = ast_child(a); c != NULL; c = ast_sibling(c))
    {
      if(caps_exclude(c, b))
        return true;
    }

    return false;
  }

  if(ast_id(b) == TK_ISECTTYPE)
    return caps_exclude(b, a);

  token_id cap = single_cap(a);
  token_id other = single_cap(b);
  token_id eph = TK_NONE;

  return (cap != TK_NONE) && (other != TK_NONE) &&
    cap_glb(&cap, &eph, other, TK_NONE) && (eph != TK_NONE);
}

// The nominal type that `type` is, directly or below viewpoints. NULL if it's
// something else, if its capability is an iso^, a trn^ or not a single one, if
// a viewpoint has a `!` or a `^`, or if its capability depends on a tuple
// around it.
static ast_t* nominal_below_views(ast_t* type)
{
  while(ast_id(type) == TK_ARROW)
  {
    if(!arrow_mods_empty(type) || (ast_arrow_view_ctx(type) != NULL))
      return NULL;

    type = ast_childidx(type, 1);
  }

  return ((ast_id(type) == TK_NOMINAL) && (single_cap(type) != TK_NONE)) ?
    type : NULL;
}

// `nominal` with the viewpoints and the capability of `type`. The caller frees
// it.
static ast_t* with_cap_of(ast_t* type, ast_t* nominal)
{
  if(ast_id(type) == TK_ARROW)
    return ast_from_arrow(type, ast_child(type),
      with_cap_of(ast_childidx(type, 1), nominal));

  ast_t* copy = ast_dup(nominal);
  type_clear_changes(copy);
  type_set_eph(copy, TK_NONE);
  type_set_start_cap(copy, single_cap(type));
  return copy;
}

// Whether `a` and `b`, two viewpoint origins, give each type read through them
// the same capability. For a nominal type, only its capability counts.
static bool same_origin(ast_t* a, ast_t* b)
{
  if((ast_id(a) == TK_ARROW) && (ast_id(b) == TK_ARROW) &&
    arrow_mods_empty(a) && arrow_mods_empty(b))
    return same_origin(ast_child(a), ast_child(b)) &&
      same_origin(ast_childidx(a, 1), ast_childidx(b, 1));

  if((ast_id(a) == TK_NOMINAL) && (ast_id(b) == TK_NOMINAL))
    return (type_cap(a) == type_cap(b)) && (type_eph(a) == type_eph(b));

  if(ast_is_dispatch_this(a) && (ast_id(a) == ast_id(b)))
    return type_assume_same(a, b, true);

  return type_same_tree(a, b);
}

// Whether `a` and `b` are below the same viewpoints.
static bool same_views(ast_t* a, ast_t* b)
{
  while((ast_id(a) == TK_ARROW) && (ast_id(b) == TK_ARROW))
  {
    if(!same_origin(ast_child(a), ast_child(b)))
      return false;

    a = ast_childidx(a, 1);
    b = ast_childidx(b, 1);
  }

  return (ast_id(a) != TK_ARROW) && (ast_id(b) != TK_ARROW);
}

// Whether a value that has all of `members` has the capability of `type`, one
// of them. `concrete` is the class of the value, or NULL if it isn't known.
static bool decides_cap(ast_t* type, astlist_t* members, ast_t* concrete,
  pass_opt_t* opt)
{
  for(astlist_t* m = members; m != NULL; m = astlist_next(m))
  {
    ast_t* member = astlist_data(m);
    ast_t* narrow = with_cap_of(type,
      (concrete != NULL) ? concrete : nominal_below_views(member));
    bool fits = is_subtype(narrow, member, NULL, opt) &&
      !viewpoint_erases_declared_unsat_origin(member, narrow, opt);
    ast_free_unattached(narrow);

    if(!fits)
      return false;
  }

  return true;
}

// Whether `a` and `b`, nominal types with single capabilities, are one type if
// they have the same capability.
static bool same_class(ast_t* a, ast_t* b, pass_opt_t* opt)
{
  ast_t* other = with_cap_of(a, b);
  bool same = guard_types_merge(a, other, opt);
  ast_free_unattached(other);
  return same;
}

// The member of `members` that has the capability of a value with all of them.
// For an I1 val and an I2 box, that's the I1 val. NULL if there is none, if all
// have the same one, if nominal_below_views gives NULL for a member, if two are
// classes that same_class is false for, or if several members with different
// viewpoints have that capability. If the result isn't NULL, sets `*concrete`
// to the class among them, or to NULL if there is none.
static ast_t* member_that_decides_cap(astlist_t* members, ast_t** concrete,
  pass_opt_t* opt)
{
  *concrete = NULL;
  ast_t* first = astlist_data(members);
  bool differ = false;

  for(astlist_t* m = members; m != NULL; m = astlist_next(m))
  {
    ast_t* nominal = nominal_below_views(astlist_data(m));

    if(nominal == NULL)
      return NULL;

    differ = differ || !same_views(first, astlist_data(m)) ||
      (single_cap(nominal_below_views(first)) != single_cap(nominal));

    if(!is_concrete(nominal))
      continue;

    if(*concrete == NULL)
      *concrete = nominal;
    else if(!same_class(*concrete, nominal, opt))
      return NULL;
  }

  if(!differ)
    return NULL;

  ast_t* decides = NULL;
  bool ambiguous = false;

  for(astlist_t* m = members; m != NULL; m = astlist_next(m))
  {
    ast_t* member = astlist_data(m);

    if(!decides_cap(member, members, *concrete, opt))
      continue;

    // All types that decide have one capability, so one without a viewpoint
    // says which.
    if((decides == NULL) ||
      ((ast_id(decides) == TK_ARROW) && (ast_id(member) != TK_ARROW)))
    {
      decides = member;
      ambiguous = false;
      continue;
    }

    if(ast_id(decides) != TK_ARROW)
      continue;

    // Below one viewpoint, it's the narrower one of the two capabilities.
    token_id cap = single_cap(nominal_below_views(decides));
    token_id other = single_cap(nominal_below_views(member));
    token_id eph = TK_NONE;

    if(!same_views(decides, member) || !cap_glb(&cap, &eph, other, TK_NONE) ||
      (eph != TK_NONE))
      ambiguous = true;
    else if(cap == other)
      decides = member;
  }

  return ambiguous ? NULL : decides;
}

// `type`, a member of an intersection, with the viewpoints and the capability
// of `decides`. The caller frees it.
static ast_t* narrow_member(ast_t* type, ast_t* decides)
{
  if(ast_id(type) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(type);
    ast_t* narrow = narrow_member(unfolded, decides);
    ast_free_unattached(unfolded);
    return narrow;
  }

  if(ast_id(type) != TK_ISECTTYPE)
    return with_cap_of(decides, nominal_below_views(type));

  ast_t* narrow = ast_from(type, TK_ISECTTYPE);

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
    ast_append(narrow, narrow_member(c, decides));

  return narrow;
}

// Adds `type` to `branch`, an intersection. Leaves out a type that another one
// stands for. Returns false if no value is in the branch. For a result, that
// doesn't count if it's only because of capabilities.
static bool add_to_branch(ast_t* branch, ast_t* type, isect_use_t use,
  pass_opt_t* opt)
{
  ast_t* child = ast_child(branch);

  while(child != NULL)
  {
    ast_t* next = ast_sibling(child);

    if(stands_for(child, type, use, opt))
      return true;

    if(stands_for(type, child, use, opt))
      ast_remove(child);
    else if(!types_are_equivalent(child, type, opt) &&
      ((could_overlap(child, type, opt) == OVERLAP_NO) ||
      ((use != ISECT_OF_RESULTS) && caps_exclude(child, type))))
      return false;

    child = next;
  }

  ast_append(branch, ast_dup(type));
  return true;
}

// Whether each type of the branch `a` is also in the branch `b`.
static bool branch_has_types(ast_t* b, ast_t* a)
{
  for(ast_t* m = ast_child(a); m != NULL; m = ast_sibling(m))
  {
    ast_t* o = ast_child(b);

    while((o != NULL) && !type_same_tree(m, o))
      o = ast_sibling(o);

    if(o == NULL)
      return false;
  }

  return true;
}

// Adds each branch that `branch` gives with a member of `members` to `added`,
// which has `*count` of them. Returns false if there are too many.
static bool split_branch(ast_t* branch, astlist_t* members, ast_t** added,
  size_t* count, isect_use_t use, pass_opt_t* opt)
{
  for(astlist_t* m = members; m != NULL; m = astlist_next(m))
  {
    ast_t* one = ast_dup(branch);
    bool keep = add_to_branch(one, astlist_data(m), use, opt);

    for(size_t j = 0; keep && (j < *count); j++)
      keep = !branch_has_types(added[j], one) ||
        !branch_has_types(one, added[j]);

    if(!keep)
    {
      ast_free_unattached(one);
      continue;
    }

    if(*count == INTERSECT_MAX_BRANCHES)
    {
      ast_free_unattached(one);
      return false;
    }

    added[(*count)++] = one;
  }

  return true;
}

static void free_branches(ast_t** branches, size_t count)
{
  for(size_t j = 0; j < count; j++)
    ast_free_unattached(branches[j]);
}

typedef enum isect_t
{
  ISECT_TYPE,
  // No value has all the types. In a union, such a branch doesn't count.
  ISECT_NO_VALUE,
  // The types have no intersection, or too many branches.
  ISECT_CONFLICT
} isect_t;

static isect_t intersect_types(pass_opt_t* opt, isect_use_t use, ast_t** types,
  size_t count, ast_t** result);

// Sets `*result` to the intersection of the `count` types in `types`: a tuple
// with the intersection of the elements at each position. The first
// `tuple_count` types are tuples. The others are part of the intersection at
// each position.
static isect_t intersect_tuples(pass_opt_t* opt, isect_use_t use,
  ast_t** types, size_t tuple_count, size_t count, ast_t** result)
{
  *result = NULL;
  size_t slots = ast_childcount(types[0]);

  for(size_t t = 1; t < tuple_count; t++)
  {
    if(ast_childcount(types[t]) != slots)
      return ISECT_NO_VALUE;
  }

  size_t size = count * sizeof(ast_t*);
  ast_t** elems = (ast_t**)ponyint_pool_alloc_size(size);
  ast_t* tuple = ast_from(types[0], TK_TUPLETYPE);
  isect_t found = ISECT_TYPE;

  // An element without a value counts more than a conflict in another one.
  for(size_t i = 0; (found != ISECT_NO_VALUE) && (i < slots); i++)
  {
    for(size_t t = 0; t < count; t++)
      elems[t] = (t < tuple_count) ? ast_childidx(types[t], i) : types[t];

    ast_t* elem;
    isect_t r = intersect_types(opt, use, elems, count, &elem);

    if(r == ISECT_TYPE)
      ast_append(tuple, elem);
    else
      found = r;
  }

  ponyint_pool_free_size(size, elems);

  if(found == ISECT_TYPE)
    *result = tuple;
  else
    ast_free_unattached(tuple);

  return found;
}

// Replaces the tuples in `branch`, and the interfaces without methods next to
// them, with their intersection. An Any val, for example, goes into the
// intersection of each element. This takes all of them at once: an element
// such as (C ref | U8) has no intersection with an Any val, but the
// intersection of that element across all tuples can have one.
static isect_t intersect_tuples_of_branch(pass_opt_t* opt, isect_use_t use,
  ast_t* branch)
{
  size_t size = ast_childcount(branch) * sizeof(ast_t*);
  ast_t** types = (ast_t**)ponyint_pool_alloc_size(size);
  size_t count = 0;

  for(ast_t* c = ast_child(branch); c != NULL; c = ast_sibling(c))
  {
    if(ast_id(c) == TK_TUPLETYPE)
      types[count++] = c;
  }

  size_t tuple_count = count;

  for(ast_t* c = ast_child(branch); (tuple_count > 0) && (c != NULL);
    c = ast_sibling(c))
  {
    if(is_top_type(c, true, opt))
      types[count++] = c;
  }

  isect_t found = ISECT_TYPE;

  if(count > 1)
  {
    ast_t* tuple;
    found = intersect_tuples(opt, use, types, tuple_count, count, &tuple);

    if(found == ISECT_TYPE)
    {
      for(size_t t = 0; t < count; t++)
        ast_remove(types[t]);

      if(!add_to_branch(branch, tuple, use, opt))
        found = ISECT_NO_VALUE;

      ast_free_unattached(tuple);
    }
  }

  ponyint_pool_free_size(size, types);
  return found;
}

// The types of `branch` with the capability of a value that has all of them,
// because an intersection can't have members with different ones. For an I1 val
// and an I2 box, that's val. If one of the types is a class, it's the only one
// that's left: an Array[U8] ref for a Seq[U8] ref and an Array[U8] box. NULL if
// member_that_decides_cap is, or if the narrowed types have no value together.
// The caller frees the result.
static ast_t* narrow_caps(pass_opt_t* opt, isect_use_t use, ast_t* branch)
{
  astlist_t* members = NULL;
  astlist_t* owned = NULL;
  unfold_members(TK_ISECTTYPE, branch, &members, &owned);
  ast_t* concrete;
  ast_t* decides = member_that_decides_cap(members, &concrete, opt);
  ast_t* narrow = NULL;

  if(decides != NULL)
    narrow = ast_from(branch, TK_ISECTTYPE);

  if((decides != NULL) && (concrete != NULL))
  {
    ast_append(narrow, with_cap_of(decides, concrete));
  } else if(decides != NULL) {
    // A type can stand for another one now that both have one capability. A
    // nested intersection stays whole, because it can stand for a type that
    // none of its members stands for.
    bool ok = true;

    for(ast_t* c = ast_child(branch); ok && (c != NULL); c = ast_sibling(c))
    {
      ast_t* member = narrow_member(c, decides);
      ok = add_to_branch(narrow, member, use, opt);
      ast_free_unattached(member);
    }

    if(!ok)
    {
      ast_free_unattached(narrow);
      narrow = NULL;
    }
  }

  astlist_free(members);

  for(astlist_t* o = owned; o != NULL; o = astlist_next(o))
    ast_free_unattached(astlist_data(o));

  astlist_free(owned);
  return narrow;
}

// Sets `*result` to the intersection of the types in `branch`.
static isect_t intersect_branch(pass_opt_t* opt, isect_use_t use,
  ast_t* branch, ast_t** result)
{
  *result = NULL;
  isect_t found = intersect_tuples_of_branch(opt, use, branch);

  if(found != ISECT_TYPE)
    return found;

  ast_t* narrow = (ast_childcount(branch) > 1) ?
    narrow_caps(opt, use, branch) : NULL;

  if(narrow != NULL)
    branch = narrow;

  ast_t* joined = ast_dup(ast_child(branch));

  for(ast_t* c = ast_childidx(branch, 1); (joined != NULL) && (c != NULL);
    c = ast_sibling(c))
  {
    ast_t* both = type_join(opt, TK_ISECTTYPE, false, joined, c);
    ast_free_unattached(joined);
    joined = both;
  }

  ast_free_unattached(narrow);
  *result = joined;
  return (joined != NULL) ? ISECT_TYPE : ISECT_CONFLICT;
}

typedef struct split_type_t
{
  astlist_t* members;
  size_t count;
  const char* name;
} split_type_t;

static int compare_split_types(const void* a, const void* b)
{
  const split_type_t* x = (const split_type_t*)a;
  const split_type_t* y = (const split_type_t*)b;

  if(x->count != y->count)
    return (x->count < y->count) ? -1 : 1;

  return strcmp(x->name, y->name);
}

static int compare_names(const void* a, const void* b)
{
  return strcmp(*(const char* const*)a, *(const char* const*)b);
}

// Adds the package of each nominal type in `type` to `buf`. Types in different
// packages can have the same name.
static void print_packages(printbuf_t* buf, ast_t* type)
{
  if(ast_id(type) == TK_NOMINAL)
    printbuf(buf, "@%s", module_name((ast_t*)ast_data(type)));

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
    print_packages(buf, c);
}

// A name for the union of the `count` types in `members` that doesn't depend on
// their order.
static const char* name_of_members(astlist_t* members, size_t count,
  pass_opt_t* opt)
{
  size_t size = count * sizeof(const char*);
  const char** names = (const char**)ponyint_pool_alloc_size(size);
  size_t n = 0;

  for(astlist_t* m = members; m != NULL; m = astlist_next(m))
  {
    printbuf_t* one = printbuf_new();
    ast_print_type_to(one, astlist_data(m));
    print_packages(one, astlist_data(m));
    names[n++] = stringtab(opt->strtab, one->m);
    printbuf_free(one);
  }

  qsort(names, count, sizeof(const char*), compare_names);
  printbuf_t* buf = printbuf_new();

  for(size_t i = 0; i < count; i++)
    printbuf(buf, "%s|", names[i]);

  const char* name = stringtab(opt->strtab, buf->m);
  printbuf_free(buf);
  ponyint_pool_free_size(size, names);
  return name;
}

// Splits `whole`, an intersection, into branches, and sets `*result` to the
// union of the types that they give.
static isect_t intersect_branches(pass_opt_t* opt, isect_use_t use,
  ast_t* whole, ast_t** result)
{
  size_t type_count = ast_childcount(whole);
  size_t types_size = type_count * sizeof(split_type_t);
  split_type_t* types = (split_type_t*)ponyint_pool_alloc_size(types_size);
  astlist_t* owned = NULL;
  size_t n = 0;

  for(ast_t* type = ast_child(whole); type != NULL; type = ast_sibling(type))
  {
    split_type_t* split = &types[n++];
    split->members = NULL;
    split_members(type, &split->members, &owned);
    split->count = astlist_length(split->members);
    split->name = "";
  }

  // The number of branches on the way depends on the order of the types. So
  // take them in one that doesn't depend on how the program writes them.
  if(type_count > 2)
  {
    for(size_t i = 0; i < type_count; i++)
      types[i].name = name_of_members(types[i].members, types[i].count, opt);

    qsort(types, type_count, sizeof(split_type_t), compare_split_types);
  }

  size_t size = INTERSECT_MAX_BRANCHES * sizeof(ast_t*);
  ast_t** from = (ast_t**)ponyint_pool_alloc_size(size);
  ast_t** to = (ast_t**)ponyint_pool_alloc_size(size);
  size_t left = 1;
  bool ok = true;
  from[0] = ast_from(whole, TK_ISECTTYPE);

  for(size_t i = 0; ok && (i < type_count); i++)
  {
    size_t added = 0;

    for(size_t j = 0; ok && (j < left); j++)
      ok = split_branch(from[j], types[i].members, to, &added, use,
        opt);

    free_branches(from, left);
    ast_t** last = from;
    from = to;
    to = last;
    left = added;
  }

  ast_t* all = ast_from(whole, TK_UNIONTYPE);

  for(size_t j = 0; ok && (j < left); j++)
  {
    ast_t* one;
    isect_t r = intersect_branch(opt, use, from[j], &one);

    if(r == ISECT_TYPE)
    {
      join_t join = {false, false};
      append_to_typeexpr(opt, all, one, true, &join);
      ast_free_unattached(one);
      ok = !join.conflict;
    } else {
      ok = r == ISECT_NO_VALUE;
    }
  }

  isect_t found = ISECT_TYPE;

  if(!ok)
    found = ISECT_CONFLICT;
  else if(ast_child(all) == NULL)
    found = ISECT_NO_VALUE;

  if((found == ISECT_TYPE) && (ast_childcount(all) == 1))
  {
    ast_t* child = ast_pop(all);
    ast_free_unattached(all);
    all = child;
  }

  if((found == ISECT_TYPE) && !isect_types_valid(all, opt))
    found = ISECT_CONFLICT;

  if(found == ISECT_TYPE)
    *result = all;
  else
    ast_free_unattached(all);

  free_branches(from, left);
  ponyint_pool_free_size(size, from);
  ponyint_pool_free_size(size, to);

  for(size_t i = 0; i < type_count; i++)
    astlist_free(types[i].members);

  ponyint_pool_free_size(types_size, types);

  for(astlist_t* o = owned; o != NULL; o = astlist_next(o))
    ast_free_unattached(astlist_data(o));

  astlist_free(owned);
  return found;
}

// Sets `*result` to the intersection of the `count` types in `types`.
static isect_t intersect_types(pass_opt_t* opt, isect_use_t use, ast_t** types,
  size_t count, ast_t** result)
{
  *result = NULL;
  ast_t* whole = ast_from(types[0], TK_ISECTTYPE);

  // A type that another one stands for doesn't count, also if it has a member
  // that has no intersection with a member of the other one.
  for(size_t i = 0; i < count; i++)
  {
    bool add = true;
    ast_t* child = ast_child(whole);

    while(add && (child != NULL))
    {
      ast_t* next = ast_sibling(child);

      if(stands_for(child, types[i], use, opt))
        add = false;
      else if(stands_for(types[i], child, use, opt))
        ast_remove(child);

      child = next;
    }

    if(add)
      ast_append(whole, ast_dup(types[i]));
  }

  isect_t found = ISECT_TYPE;

  if(ast_childcount(whole) == 1)
    *result = ast_dup(ast_child(whole));
  else
    found = intersect_branches(opt, use, whole, result);

  ast_free_unattached(whole);

  // Copies have the scope of the node that they were copied from. That's a part
  // of `whole` here.
  if(*result != NULL)
    ast_set_scope(*result, ast_parent(types[0]));

  return found;
}

ast_t* type_intersect_all(pass_opt_t* opt, isect_use_t use, ast_t** types,
  size_t count)
{
  ast_t* result;
  intersect_types(opt, use, types, count, &result);
  return result;
}

// Append the members of `type` to `members`, as a destructuring assignment
// sees them: type aliases expanded and nested unions flattened. `seen` has the
// aliases already expanded, which add nothing when they repeat.
static void destructure_members(ast_t* type, ast_t* members,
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
        destructure_members(unfolded, members, seen);
        ast_free_unattached(unfolded);
      } else {
        ast_append(members, ast_dup(type));
      }
      return;
    }

    case TK_UNIONTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
        destructure_members(child, members, seen);
      return;

    default:
      // A copy: `type` can be a type with no parent, such as an expression's
      // type, which appending would take over.
      ast_append(members, ast_dup(type));
      return;
  }
}

static ast_t* destructure_member_list(ast_t* type)
{
  ast_t* members = ast_blank(TK_NONE);
  alias_memo_t* seen = alias_memo_create();
  destructure_members(type, members, seen);
  alias_memo_free(seen);
  return members;
}

token_id type_destructure_check(ast_t* type, size_t arity)
{
  ast_t* members = destructure_member_list(type);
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
  ast_t* members = destructure_member_list(type);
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
