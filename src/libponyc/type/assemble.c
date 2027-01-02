#include "assemble.h"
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
#include "../expr/literal.h"
#include "../pass/names.h"
#include "typeparam.h"
#include "union_fold.h"
#include "../pass/flatten.h"
#include "../pass/expr.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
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

// type_join for two tuples with as many elements, for an intersection: a tuple
// with the intersection of each two elements, or NULL if two of them have none.
static ast_t* intersect_tuples(pass_opt_t* opt, bool is_param, ast_t* a,
  ast_t* b)
{
  ast_t* tuple = ast_from(a, TK_TUPLETYPE);
  ast_t* b_elem = ast_child(b);

  for(ast_t* elem = ast_child(a); elem != NULL; elem = ast_sibling(elem))
  {
    ast_t* joined = type_join(opt, TK_ISECTTYPE, is_param, elem, b_elem);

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

static bool is_exact_join(join_use_t use)
{
  return (use == JOIN_EXACT) || (use == JOIN_ARGUMENT);
}

static bool opens_recursive(join_use_t use)
{
  return (use == JOIN_VALUE) || (use == JOIN_ARGUMENT);
}

// Whether `type` is a recursive alias that stays as it is in a join for `use`.
// A recursive alias isn't the same type as what it names (see
// guard_types_merge).
static bool keeps_recursive(ast_t* type, join_use_t use, pass_opt_t* opt)
{
  return !opens_recursive(use) && (ast_id(type) == TK_TYPEALIASREF) &&
    typealias_is_recursive((ast_t*)ast_data(type)) &&
    !typealias_needs_open(type, opt);
}

// Whether more types can follow in `type`, so that the tuples in it aren't
// joined yet (type_union_complete, type_join_complete).
static bool is_gathered(ast_t* type)
{
  return (ast_id(type) == TK_UNIONTYPE) &&
    ast_checkflag(type, AST_FLAG_GATHERED_UNION);
}

static void mark_gathered(ast_t* type)
{
  if(ast_id(type) == TK_UNIONTYPE)
    ast_setflag(type, AST_FLAG_GATHERED_UNION);
}

// Equivalent tuples both stay. The caller joins them when it has added all
// members (type_join_added_tuples).
static void append_one_to_union(pass_opt_t* opt, ast_t* ast, ast_t* append,
  join_t* join)
{
  ast_t* child = ast_child(ast);
  bool saw_indet = false;

  while(child != NULL)
  {
    ast_t* next = ast_sibling(child);
    bool indet_ac = false;
    bool indet_ca = false;

    if(typeexpr_drops_member_noting_indeterminate(TK_UNIONTYPE, append, child,
      (join != NULL) ? &indet_ac : NULL, opt))
      return;

    if(typeexpr_drops_member_noting_indeterminate(TK_UNIONTYPE, child, append,
      (join != NULL) ? &indet_ca : NULL, opt))
      ast_remove(child);
    else if(indet_ac || indet_ca)
      saw_indet = true;

    child = next;
  }

  if((join != NULL) && saw_indet)
    join->conflict = true;

  // Always dup `append`: see type_typeexpr's input-preservation invariant.
  ast_append(ast, ast_dup(append));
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
        ast_t* joined = intersect_tuples(opt,
          (join != NULL) && join->is_param, child, append);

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
  // equivalent to one in `ast`. With `join`, a recursive one stays too.
  if((ast_id(append) == TK_TYPEALIASREF) && has_tuple(append) &&
    !keeps_recursive(append, (join != NULL) ? JOIN_SIGNATURE : JOIN_VALUE, opt))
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
//
// If `keep_tuples`, equivalent tuples in a union stay apart.
static ast_t* type_typeexpr(pass_opt_t* opt, token_id t, bool keep_tuples,
  ast_t* l_type, ast_t* r_type)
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

  // If ponyc can't tell whether two tuples are equivalent, both stay.
  if(is_union && !keep_tuples)
    type_join_added_tuples(opt, type, NULL);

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

// Sets `*members` as type_split_members does, for a join of the tuples in them.
// A recursive alias stays if it has no tuple, or if keeps_recursive.
static void split_tuple_members(ast_t* type, join_use_t use,
  astlist_t** members, astlist_t** owned, pass_opt_t* opt)
{
  // An alias can name some of the tuples that are equivalent to each other. Its
  // folded body has those joined, without the others.
  bool saved = typealias_use_written_bodies(true);
  astlist_t* folded = NULL;
  guard_typeexpr_members(type, TK_UNIONTYPE, &folded, owned);

  for(astlist_t* m = folded; m != NULL; m = astlist_next(m))
  {
    ast_t* member = astlist_data(m);

    // An alias can name a recursive one.
    if(!opens_recursive(use) && (ast_id(member) == TK_TYPEALIASREF) &&
      !typealias_is_recursive((ast_t*)ast_data(member)))
    {
      member = typealias_unfold_keep_recursive(member);
      *owned = astlist_push(*owned, member);
    }

    if(has_tuple(member) && !keeps_recursive(member, use, opt))
      type_unfold_members(TK_UNIONTYPE, member, members, owned);
    else
      *members = astlist_append(*members, astlist_data(m));
  }

  astlist_free(folded);
  typealias_use_written_bodies(saved);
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

// A type parameter that the tuples in a union name.
typedef struct domain_t
{
  ast_t* def;
  typeparam_domain_t domain;

  // For TYPEPARAM_DECLARED, the definition without the conditions of the
  // iftypes. Otherwise NULL.
  ast_t* declared;
  struct domain_t* next;
} domain_t;

static domain_t* find_domain(domain_t* domains, ast_t* def)
{
  while((domains != NULL) && (domains->def != def))
    domains = domains->next;

  return domains;
}

// Adds each type parameter in `type` to `domains`.
static void add_domains(pass_opt_t* opt, domain_t** domains, ast_t* type)
{
  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(type);

    if(find_domain(*domains, def) != NULL)
      return;

    domain_t* d = POOL_ALLOC(domain_t);
    d->def = def;
    d->domain = guard_typeparam_domain(def, opt);
    d->declared = NULL;
    d->next = *domains;
    *domains = d;

    if(d->domain != TYPEPARAM_DECLARED)
      return;

    ast_t* declared = def;

    while((typeparam_origin(declared) != NULL) &&
      (ast_id(typeparam_origin(declared)) == TK_IFTYPE))
      declared = typeparam_parent(declared);

    d->declared = (declared != def) ? declared : NULL;
    return;
  }

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
    add_domains(opt, domains, c);
}

static void free_domains(domain_t* domains)
{
  while(domains != NULL)
  {
    domain_t* next = domains->next;
    POOL_FREE(domain_t, domains);
    domains = next;
  }
}

// Makes the type parameters in `type` have only their declared constraints if
// `declare`, for those that `domains` says so for. Otherwise, undoes that.
static void bind_domains(domain_t* domains, ast_t* type, bool declare)
{
  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(type);

    for(domain_t* d = domains; d != NULL; d = d->next)
    {
      if((d->declared != NULL) && ((declare ? d->def : d->declared) == def))
      {
        viewpoint_rebind_typeparamref(type, declare ? d->declared : d->def);
        return;
      }
    }

    return;
  }

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
    bind_domains(domains, c, declare);
}

// What the type parameters in `type` mean for a comparison: TYPEPARAM_NONE or
// TYPEPARAM_UNDECIDED if that holds for one of them, and otherwise
// TYPEPARAM_ACTIVE.
static typeparam_domain_t type_domain(domain_t* domains, ast_t* type)
{
  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    domain_t* d = find_domain(domains, (ast_t*)ast_data(type));
    return ((d == NULL) || (d->domain == TYPEPARAM_DECLARED)) ?
      TYPEPARAM_ACTIVE : d->domain;
  }

  typeparam_domain_t result = TYPEPARAM_ACTIVE;

  for(ast_t* c = ast_child(type); (c != NULL) && (result != TYPEPARAM_NONE);
    c = ast_sibling(c))
  {
    typeparam_domain_t domain = type_domain(domains, c);

    if(domain != TYPEPARAM_ACTIVE)
      result = domain;
  }

  return result;
}

static guard_rel_t check_rel(subtype_check_t* check, ast_t* sub, ast_t* super,
  pass_opt_t* opt)
{
  bool stopped = false;

  if(check(sub, super, &stopped, opt))
    return GUARD_REL_YES;

  return stopped ? GUARD_REL_INDETERMINATE : GUARD_REL_NO;
}

// The unions whose tuples are being joined, the innermost one first.
typedef struct running_join_t
{
  ast_t* type;

  // What type_has_running_join gave for the aliases that it has seen, and
  // join_of for the types.
  alias_memo_t* aliases;
  alias_memo_t* types;
  struct running_join_t* outer;
} running_join_t;

static __pony_thread_local running_join_t* running_joins = NULL;

// A tuple in a union whose tuples are joined.
typedef struct joined_tuple_t
{
  // The tuple with the constraints that count for its type parameters
  // (guard_typeparam_domain).
  ast_t* type;
  typeparam_domain_t domain;

  // Which child of the union it comes from.
  size_t origin;

  // The index of the first tuple that is equivalent to it.
  size_t first;

  // Whether an alias that stays as it's written has this tuple.
  bool held;

  // For the first one, the tuple that replaces all of them. NULL if they stay.
  ast_t* joined;
} joined_tuple_t;

// Whether two tuples are equivalent. For JOIN_EXACT, each of them also has to
// admit the same types as a constraint.
static guard_rel_t compare_tuples(pass_opt_t* opt, join_use_t use,
  joined_tuple_t* a_tuple, joined_tuple_t* b_tuple)
{
  ast_t* a = a_tuple->type;
  ast_t* b = b_tuple->type;

  if(type_same_tree(a, b))
    return GUARD_REL_YES;

  // If nothing can satisfy a constraint, each comparison would hold.
  bool none = (a_tuple->domain == TYPEPARAM_NONE) ||
    (b_tuple->domain == TYPEPARAM_NONE);

  if(none && !guard_equivalent_types_merge(a, b, opt))
    return GUARD_REL_NO;

  subtype_check_t* const checks[] = {is_subtype_exact_dontcare_noting_guard,
    is_subtype_constraint_noting_guard};
  size_t count = is_exact_join(use) ? 2 : 1;
  guard_rel_t result = GUARD_REL_YES;

  for(size_t i = 0; (i < count) && (result != GUARD_REL_NO); i++)
  {
    result = guard_rel_and(result, check_rel(checks[i], a, b, opt));

    if(result != GUARD_REL_NO)
      result = guard_rel_and(result, check_rel(checks[i], b, a, opt));
  }

  if((result == GUARD_REL_YES) && !none &&
    ((a_tuple->domain == TYPEPARAM_UNDECIDED) ||
    (b_tuple->domain == TYPEPARAM_UNDECIDED)) &&
    !guard_equivalent_types_merge(a, b, opt))
    return GUARD_REL_INDETERMINATE;

  return result;
}


static guard_rel_t tuples_equivalent(pass_opt_t* opt, join_use_t use,
  joined_tuple_t* a_tuple, joined_tuple_t* b_tuple)
{
  subtype_work_limit_t limit = subtype_work_limit();
  guard_rel_t result = compare_tuples(opt, use, a_tuple, b_tuple);
  return subtype_unlimit_work(limit) ? GUARD_REL_INDETERMINATE : result;
}

// Sets `first` for each of the tuples. All tuples with the same `first` are
// equivalent, so an answer for two of them is an answer for all. That makes the
// result the same in each order, also if some comparisons have no answer.
// Returns false if ponyc can't tell whether some tuples are equivalent.
static bool find_tuple_classes(pass_opt_t* opt, join_use_t use,
  joined_tuple_t* tuples, size_t count)
{
  size_t size = count * count * sizeof(guard_rel_t);
  guard_rel_t* rels = (guard_rel_t*)ponyint_pool_alloc_size(size);

  for(size_t i = 0; i < count; i++)
  {
    tuples[i].first = i;

    for(size_t c = 0; c < i; c++)
    {
      rels[(c * count) + i] = GUARD_REL_INDETERMINATE;

      if(tuples[c].first != c)
        continue;

      guard_rel_t rel = (ast_childcount(tuples[c].type) ==
        ast_childcount(tuples[i].type)) ? GUARD_REL_INDETERMINATE :
        GUARD_REL_NO;

      for(size_t j = c; (rel == GUARD_REL_INDETERMINATE) && (j < i); j++)
      {
        if(tuples[j].first == c)
          rel = tuples_equivalent(opt, use, &tuples[j], &tuples[i]);
      }

      rels[(c * count) + i] = rel;

      if(rel != GUARD_REL_YES)
        continue;

      if(tuples[i].first == i)
      {
        tuples[i].first = c;
        continue;
      }

      // This tuple shows that two classes are one.
      for(size_t j = c; j < i; j++)
      {
        if(tuples[j].first == c)
          tuples[j].first = tuples[i].first;
      }
    }
  }

  // Each tuple was compared with each class before it, until there was an
  // answer. So if there is one for two classes, it's in `rels`. Move it to the
  // place for the first tuples of the two.
  for(size_t i = 0; i < count; i++)
  {
    for(size_t c = 0; c < i; c++)
    {
      size_t a = tuples[c].first;
      size_t b = tuples[i].first;

      if((a != b) && (rels[(c * count) + i] == GUARD_REL_NO))
        rels[(a < b) ? ((a * count) + b) : ((b * count) + a)] = GUARD_REL_NO;
    }
  }

  bool decided = true;

  for(size_t b = 0; decided && (b < count); b++)
  {
    for(size_t a = 0; decided && (a < b); a++)
      decided = (tuples[a].first != a) || (tuples[b].first != b) ||
        (rels[(a * count) + b] == GUARD_REL_NO);
  }

  ponyint_pool_free_size(size, rels);
  return decided;
}

// Whether all members of the class of tuples with `first` have the same type at
// `index`, or as a whole if `index` is the number of elements. The joined tuple
// gets one of the elements, so for those, a recursive alias isn't the same type
// as what it names.
static guard_rel_t tuples_agree(pass_opt_t* opt, joined_tuple_t* tuples,
  size_t count, size_t first, size_t index)
{
  bool whole = index == ast_childcount(tuples[first].type);
  ast_t* a = whole ? tuples[first].type :
    ast_childidx(tuples[first].type, index);
  guard_rel_t result = GUARD_REL_YES;

  for(size_t i = first + 1; (i < count) && (result != GUARD_REL_NO); i++)
  {
    if(tuples[i].first != first)
      continue;

    ast_t* b = whole ? tuples[i].type : ast_childidx(tuples[i].type, index);

    if(type_same_tree(a, b))
      continue;

    guard_rel_t rel;

    if(!whole)
    {
      rel = is_same_written_type(a, b, opt);
    } else {
      rel = guard_equivalent_types_agree_3val(a, b, opt);

      // Two types that are the same can still have to stay apart.
      if((rel == GUARD_REL_YES) && !guard_equivalent_types_merge(a, b, opt))
        rel = GUARD_REL_NO;
    }

    result = guard_rel_and(result, rel);
  }

  return result;
}

// Keeps one of the members of the union `*astp` that agree, also if they're
// written in different ways. Which one doesn't depend on their order.
static void merge_agreeing_members(pass_opt_t* opt, ast_t** astp)
{
  for(ast_t* a = ast_child(*astp); a != NULL; a = ast_sibling(a))
  {
    ast_t* next;

    for(ast_t* b = ast_sibling(a); b != NULL; b = next)
    {
      next = ast_sibling(b);

      if(!guard_equivalent_types_merge(a, b, opt) ||
        !types_are_equivalent(a, b, opt))
        continue;

      bool keep_b = strcmp(ast_print_type(b, opt->strtab),
        ast_print_type(a, opt->strtab)) < 0;

      if(keep_b)
        ast_replace(&a, ast_dup(b));

      ast_remove(b);
    }
  }

  if(ast_childcount(*astp) == 1)
    ast_replace(astp, ast_pop(*astp));
}

static bool is_valid_element(ast_t* type, pass_opt_t* opt)
{
  union_member_t kind;
  return (ast_id(type) != TK_UNIONTYPE) ||
    (typeexpr_forbidden_member(type, opt, &kind, NULL) == NULL);
}

// The type of the element at `index` of the tuple that the class with `first`
// becomes, or NULL if there is no such type. If ponyc can't tell which type it
// is, sets `undecided`, and the result isn't meaningful unless it's NULL.
static ast_t* join_elements(pass_opt_t* opt, join_use_t use,
  joined_tuple_t* tuples, size_t count, size_t first, size_t index,
  bool* undecided)
{
  guard_rel_t agree = tuples_agree(opt, tuples, count, first, index);

  if(agree == GUARD_REL_YES)
    return ast_dup(ast_childidx(tuples[first].type, index));

  // This keeps the aliases: aliases for tuples of aliases can stand for a
  // number of types that doubles at each level. fold_as_value opens them when
  // code uses the element as a value. But each element is a type of its own, so
  // the tuples in it are joined before it's a part of this union.
  ast_t* type = ast_from(tuples[first].type, TK_UNIONTYPE);

  for(size_t i = first; i < count; i++)
  {
    if(tuples[i].first != first)
      continue;

    ast_t* element = ast_childidx(tuples[i].type, index);
    ast_t* joined = type_join_own_tuples(opt, use, element, undecided);
    ast_append(type, (joined != NULL) ? joined : ast_dup(element));
  }

  drop_replaced_members(type, !is_exact_join(use), undecided, opt);
  merge_same_members(&type, undecided, opt);

  // One struct or bare type can be written in two ways. For a value, it doesn't
  // matter how any type is written.
  if((ast_id(type) == TK_UNIONTYPE) && (!is_exact_join(use) ||
    !is_valid_element(type, opt)))
    merge_agreeing_members(opt, &type);

  if(ast_id(type) == TK_UNIONTYPE)
  {
    ast_t* joined = NULL;

    if(type_join_equivalent_tuples(opt, use, true, type, &joined) ==
      GUARD_REL_INDETERMINATE)
      *undecided = true;

    if(joined != NULL)
    {
      ast_free_unattached(type);
      type = joined;

      if(ast_childcount(type) == 1)
        ast_replace(&type, ast_pop(type));
    }
  }

  if(!is_valid_element(type, opt))
  {
    ast_free_unattached(type);
    return NULL;
  }

  return type;
}

// The tuple that the class with `first` becomes, or NULL if an element can't
// have one type for all of its tuples, or if ponyc can't tell. Only the latter
// sets `undecided`.
static ast_t* join_tuple_class(pass_opt_t* opt, join_use_t use,
  joined_tuple_t* tuples, size_t count, size_t first, bool* undecided)
{
  ast_t* tuple = ast_from(tuples[first].type, TK_TUPLETYPE);
  size_t elements = ast_childcount(tuples[first].type);
  bool stopped = false;

  for(size_t i = 0; i < elements; i++)
  {
    ast_t* type = join_elements(opt, use, tuples, count, first, i, &stopped);

    if(type == NULL)
    {
      ast_free_unattached(tuple);
      return NULL;
    }

    ast_append(tuple, type);
  }

  if(!stopped)
    return tuple;

  *undecided = true;
  ast_free_unattached(tuple);
  return NULL;
}

static void add_tuple(joined_tuple_t* tuples, size_t* count, ast_t* type,
  size_t origin, bool held)
{
  joined_tuple_t* tuple = &tuples[*count];
  tuple->type = type;
  tuple->domain = TYPEPARAM_ACTIVE;
  tuple->origin = origin;
  tuple->first = *count;
  tuple->held = held;
  tuple->joined = NULL;
  (*count)++;
}

// Give each tuple the constraints that count for its type parameters. Returns
// whether that needed copies of the tuples, which it adds to `*owned`. The
// caller frees `*domains`.
static bool use_tuple_domains(pass_opt_t* opt, joined_tuple_t* tuples,
  size_t count, domain_t** domains, astlist_t** owned)
{
  *domains = NULL;

  for(size_t i = 0; (count > 1) && (i < count); i++)
    add_domains(opt, domains, tuples[i].type);

  bool copies = false;

  for(domain_t* d = *domains; d != NULL; d = d->next)
    copies = copies || (d->declared != NULL);

  for(size_t i = 0; i < count; i++)
  {
    tuples[i].domain = type_domain(*domains, tuples[i].type);

    if(!copies)
      continue;

    tuples[i].type = ast_dup(tuples[i].type);
    *owned = astlist_push(*owned, tuples[i].type);
    bind_domains(*domains, tuples[i].type, true);
  }

  return copies;
}

// Whether two tuples of the class with `first` come from one child of the
// union.
static bool class_shares_child(joined_tuple_t* tuples, size_t count,
  size_t first)
{
  size_t last = first;

  // The tuples are in the order of the children that they come from.
  for(size_t i = first + 1; i < count; i++)
  {
    if(tuples[i].first != first)
      continue;

    if(tuples[i].origin == tuples[last].origin)
      return true;

    last = i;
  }

  return false;
}

// Whether the tuples of the class with `first` come from more than one child of
// the union. If not, that child is an alias or a union whose own tuples are
// joined where it's used.
static bool class_is_split(joined_tuple_t* tuples, size_t count, size_t first)
{
  for(size_t i = first + 1; i < count; i++)
  {
    if((tuples[i].first == first) && (tuples[i].origin != tuples[first].origin))
      return true;
  }

  return false;
}

// Whether an alias that stays as it's written has a tuple of the class with
// `first`.
static bool class_is_held(joined_tuple_t* tuples, size_t count, size_t first)
{
  for(size_t i = first; i < count; i++)
  {
    if((tuples[i].first == first) && tuples[i].held)
      return true;
  }

  return false;
}

// Whether a tuple from one child of the union `type` can be equivalent to one
// from another child. If not, there is nothing to join. An alias can have many
// tuples, and so can each alias in it. One check with all tuples of a child
// takes much less time than one with each.
static bool children_can_join(pass_opt_t* opt, ast_t* type,
  joined_tuple_t* tuples, size_t count)
{
  // The tuples are in the order of the children. This goes through each two
  // groups from different children, and looks for each tuple of the smaller one
  // in the other child.
  for(size_t a = 0, a_end; a < count; a = a_end)
  {
    for(a_end = a; (a_end < count) && (tuples[a_end].origin ==
      tuples[a].origin); a_end++) {}

    for(size_t b = a_end, b_end; b < count; b = b_end)
    {
      for(b_end = b; (b_end < count) && (tuples[b_end].origin ==
        tuples[b].origin); b_end++) {}

      bool a_first = (a_end - a) <= (b_end - b);
      size_t from = a_first ? a : b;
      size_t to = a_first ? a_end : b_end;
      ast_t* other = ast_childidx(type, tuples[a_first ? b : a].origin);

      for(size_t i = from; i < to; i++)
      {
        if(check_rel(is_subtype_exact_dontcare_noting_guard, tuples[i].type,
          other, opt) != GUARD_REL_NO)
          return true;
      }
    }
  }

  return false;
}

// Whether the tuples in the union `type` have to stay until the alias that it
// belongs to is used. In the body of an alias, a type argument can add tuples
// to the union, or make more of them equivalent. A type argument of an alias
// can be a part of a union in the body. The join is only right for all tuples
// together. That doesn't matter for an error: a union that the program writes
// has to be one that ponyc can compare.
static bool waits_for_alias(ast_t* type)
{
  ast_t* whole = type;

  while((ast_parent(whole) != NULL) &&
    (ast_id(ast_parent(whole)) == TK_UNIONTYPE))
    whole = ast_parent(whole);

  return typealias_has_typearg(whole) || type_names_alias_typeparam(whole);
}

// Whether each member of the union `a` is one of the union `b`, apart from
// capabilities. A check of a parameter's type has a `^` on each part of it.
static bool has_members_of(ast_t* a, ast_t* b)
{
  // Two unions that are the same are nearly always in the same order.
  ast_t* next = ast_child(b);

  for(ast_t* m = ast_child(a); m != NULL; m = ast_sibling(m))
  {
    bool found = (next != NULL) && type_assume_same(m, next, false);
    next = (next != NULL) ? ast_sibling(next) : NULL;

    for(ast_t* o = ast_child(b); !found && (o != NULL); o = ast_sibling(o))
      found = type_assume_same(m, o, false);

    if(!found)
      return false;
  }

  return true;
}

// The running join of `type`, a union or an alias. NULL if there is none.
static const running_join_t* join_of(ast_t* type)
{
  const void* known = NULL;

  if(alias_memo_get(running_joins->types, type, &known))
    return (const running_join_t*)known;

  ast_t* opened = (ast_id(type) == TK_TYPEALIASREF) ? typealias_unfold(type) :
    NULL;
  ast_t* whole = (opened != NULL) ? opened : type;
  running_join_t* r = (ast_id(whole) == TK_UNIONTYPE) ? running_joins : NULL;

  while((r != NULL) && (!has_members_of(whole, r->type) ||
    !has_members_of(r->type, whole)))
    r = r->outer;

  ast_free_unattached(opened);
  alias_memo_add(&running_joins->types, type, r);
  return r;
}

bool type_join_decides(ast_t* sub, ast_t* super)
{
  return (running_joins != NULL) && can_have_tuple(sub) &&
    can_have_tuple(super) && ((join_of(sub) != NULL) ||
    (join_of(super) != NULL));
}

bool type_join_is_of_both(ast_t* sub, ast_t* super)
{
  const running_join_t* join = join_of(sub);
  return (join != NULL) && (join == join_of(super));
}

bool type_join_is_running(void)
{
  return running_joins != NULL;
}

bool type_has_running_join(ast_t* type)
{
  if(running_joins == NULL)
    return false;

  if(ast_id(type) == TK_TYPEALIASREF)
  {
    const void* known = NULL;

    if(alias_memo_get(running_joins->aliases, type, &known))
      return known != NULL;

    // A recursive alias is the same type as itself, whatever becomes of the
    // tuples in its body.
    ast_t* opened = typealias_is_recursive((ast_t*)ast_data(type)) ? NULL :
      typealias_unfold_keep_recursive(type);
    bool found = type_has_running_join((opened != NULL) ? opened :
      ast_childidx(type, 1));
    ast_free_unattached(opened);
    alias_memo_add(&running_joins->aliases, type, found ? type : NULL);
    return found;
  }

  if((ast_id(type) == TK_UNIONTYPE) && (join_of(type) != NULL))
    return true;

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
  {
    if(type_has_running_join(c))
      return true;
  }

  return false;
}

guard_rel_t type_join_equivalent_tuples(pass_opt_t* opt, join_use_t use,
  bool keep_aliases, ast_t* type, ast_t** result)
{
  pony_assert(ast_id(type) == TK_UNIONTYPE);
  *result = NULL;
  size_t count = 0;

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
  {
    // The subtype check can't compare such a viewpoint.
    if(has_viewpoint_of_members(c))
      return GUARD_REL_NO;

    count += (may_have_tuple(c) &&
      (!keep_aliases || (ast_id(c) != TK_TYPEALIASREF))) ? 1 : 0;
  }

  if(count < 2)
    return GUARD_REL_NO;

  astlist_t* members = NULL;
  astlist_t* owned = NULL;
  size_t children = ast_childcount(type);
  size_t ends_size = children * sizeof(size_t);
  size_t* ends = (size_t*)ponyint_pool_alloc_size(ends_size);
  size_t child = 0;

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c), child++)
  {
    if(keep_aliases)
      written_members(c, &members);
    else
      split_tuple_members(c, use, &members, &owned, opt);

    ends[child] = astlist_length(members);
  }

  // A class is only joined as a whole. So if an alias that stays has a part of
  // it, this has to find out, and leaves all of it for the place that opens the
  // alias. A recursive alias isn't the same type as what it names.
  astlist_t* held = NULL;

  for(astlist_t* m = members; keep_aliases && (m != NULL); m = astlist_next(m))
  {
    ast_t* member = astlist_data(m);

    if((ast_id(member) == TK_TYPEALIASREF) && can_have_tuple(member) &&
      !typealias_is_recursive((ast_t*)ast_data(member)))
      split_tuple_members(member, use, &held, &owned, opt);
  }

  size_t total = astlist_length(members) + astlist_length(held);
  size_t size = total * sizeof(joined_tuple_t);
  joined_tuple_t* tuples = (joined_tuple_t*)ponyint_pool_alloc_size(size);
  size_t index = 0;
  count = 0;
  child = 0;

  for(astlist_t* m = members; m != NULL; m = astlist_next(m), index++)
  {
    while(index >= ends[child])
      child++;

    ast_t* member = astlist_data(m);

    if(ast_id(member) != TK_TUPLETYPE)
      continue;

    add_tuple(tuples, &count, member, child, false);
  }

  size_t direct = count;

  for(astlist_t* h = held; h != NULL; h = astlist_next(h))
  {
    if(ast_id(astlist_data(h)) == TK_TUPLETYPE)
      add_tuple(tuples, &count, astlist_data(h), children, true);
  }

  astlist_free(held);

  domain_t* domains;
  bool copies = use_tuple_domains(opt, tuples, count, &domains, &owned);

  // With other constraints than the active ones, the check of a whole child
  // would say nothing.
  bool can_join = (count > 1) && (copies || (direct < count) ||
    (count == children) || children_can_join(opt, type, tuples, count));
  running_join_t running = {type, NULL, NULL, running_joins};
  running_joins = &running;
  bool undecided = can_join && !find_tuple_classes(opt, use, tuples, count);
  subtype_work_limit_t limit = subtype_work_limit();
  bool joins = false;

  can_join = can_join && !waits_for_alias(type);

  for(size_t i = 0; can_join && (i < count); i++)
  {
    if((tuples[i].first != i) || class_is_held(tuples, count, i) ||
      !class_is_split(tuples, count, i))
      continue;

    bool agree = tuples_agree(opt, tuples, count, i,
      ast_childcount(tuples[i].type)) == GUARD_REL_YES;

    if(!agree)
      tuples[i].joined = join_tuple_class(opt, use, tuples, count, i,
        &undecided);

    if(subtype_unlimit_work(limit))
      undecided = true;

    if(agree)
      continue;

    // If these tuples stay, an alias can't stay for two of them, because its
    // folded body has those joined.
    joins = joins || (tuples[i].joined != NULL) ||
      class_shares_child(tuples, count, i);

    if(copies && (tuples[i].joined != NULL))
      bind_domains(domains, tuples[i].joined, false);
  }

  running_joins = running.outer;
  alias_memo_free(running.aliases);
  alias_memo_free(running.types);
  free_domains(domains);

  if(joins && !undecided)
  {
    *result = ast_from(type, TK_UNIONTYPE);
    size_t t = 0;

    for(astlist_t* m = members; m != NULL; m = astlist_next(m))
    {
      ast_t* member = astlist_data(m);

      if(ast_id(member) != TK_TUPLETYPE)
      {
        ast_append(*result, ast_dup(member));
        continue;
      }

      size_t first = tuples[t].first;

      if(tuples[first].joined == NULL)
        ast_append(*result, ast_dup(member));
      else if(first == t)
        ast_append(*result, ast_dup(tuples[t].joined));

      t++;
    }
  }

  for(size_t i = 0; i < count; i++)
    ast_free_unattached(tuples[i].joined);

  ponyint_pool_free_size(size, tuples);
  ponyint_pool_free_size(ends_size, ends);
  astlist_free(members);

  for(astlist_t* o = owned; o != NULL; o = astlist_next(o))
    ast_free_unattached(astlist_data(o));

  astlist_free(owned);

  if(undecided)
    return GUARD_REL_INDETERMINATE;

  return (*result != NULL) ? GUARD_REL_YES : GUARD_REL_NO;
}

ast_t* type_join_own_tuples(pass_opt_t* opt, join_use_t use, ast_t* type,
  bool* undecided)
{
  if(((ast_id(type) != TK_UNIONTYPE) && (ast_id(type) != TK_TYPEALIASREF)) ||
    !can_have_tuple(type) || ((ast_id(type) == TK_TYPEALIASREF) &&
    typealias_is_recursive((ast_t*)ast_data(type))))
    return NULL;

  // In one flat union, the tuples from one alias are joined too.
  astlist_t* members = NULL;
  astlist_t* owned = NULL;
  split_tuple_members(type, use, &members, &owned, opt);
  ast_t* joined = NULL;

  if(astlist_length(members) > 1)
  {
    ast_t* flat = ast_from(type, TK_UNIONTYPE);

    for(astlist_t* m = members; m != NULL; m = astlist_next(m))
      ast_append(flat, ast_dup(astlist_data(m)));

    if(type_join_equivalent_tuples(opt, use, true, flat, &joined) ==
      GUARD_REL_INDETERMINATE)
      *undecided = true;

    ast_free_unattached(flat);
  }

  astlist_free(members);

  for(astlist_t* o = owned; o != NULL; o = astlist_next(o))
    ast_free_unattached(astlist_data(o));

  astlist_free(owned);

  if((joined != NULL) && (ast_childcount(joined) == 1))
  {
    ast_t* only = ast_pop(joined);
    ast_free_unattached(joined);
    joined = only;
  }

  return joined;
}

// Whether all `count` tuples are equivalent to each other, and some of them
// aren't the same type. One pair of tuples that aren't equivalent settles it,
// also if ponyc can't tell for others.
static guard_rel_t is_one_class(pass_opt_t* opt, joined_tuple_t* tuples,
  size_t count)
{
  guard_rel_t result = GUARD_REL_YES;

  for(size_t i = 0; (i < count) && (result != GUARD_REL_NO); i++)
  {
    for(size_t j = 0; (j < i) && (result != GUARD_REL_NO); j++)
      result = guard_rel_and(result, tuples_equivalent(opt, JOIN_ARGUMENT,
        &tuples[j], &tuples[i]));
  }

  if(result == GUARD_REL_NO)
    return GUARD_REL_NO;

  for(size_t i = 0; i < count; i++)
    tuples[i].first = 0;

  guard_rel_t same = tuples_agree(opt, tuples, count, 0,
    ast_childcount(tuples[0].type));

  if(same == GUARD_REL_YES)
    return GUARD_REL_NO;

  return guard_rel_and(result, (same == GUARD_REL_NO) ?
    GUARD_REL_YES : GUARD_REL_INDETERMINATE);
}

guard_rel_t type_tuples_for_param(pass_opt_t* opt, ast_t* type, size_t elements,
  ast_t** result)
{
  pony_assert(ast_id(type) == TK_UNIONTYPE);
  *result = NULL;
  astlist_t* members = NULL;
  astlist_t* owned = NULL;
  split_tuple_members(type, JOIN_ARGUMENT, &members, &owned, opt);
  size_t count = 0;
  bool all = true;

  for(astlist_t* m = members; m != NULL; m = astlist_next(m), count++)
  {
    all = all && (ast_id(astlist_data(m)) == TK_TUPLETYPE) &&
      (ast_childcount(astlist_data(m)) == elements);
  }

  guard_rel_t rel = GUARD_REL_NO;

  if(all && (count > 1))
  {
    size_t size = count * sizeof(joined_tuple_t);
    joined_tuple_t* tuples = (joined_tuple_t*)ponyint_pool_alloc_size(size);
    ast_t* flat = ast_from(type, TK_UNIONTYPE);
    count = 0;

    for(astlist_t* m = members; m != NULL; m = astlist_next(m))
    {
      ast_append(flat, ast_dup(astlist_data(m)));
      add_tuple(tuples, &count, astlist_data(m), count, false);
    }

    domain_t* domains;
    use_tuple_domains(opt, tuples, count, &domains, &owned);
    rel = is_one_class(opt, tuples, count);
    free_domains(domains);
    ponyint_pool_free_size(size, tuples);

    if(rel == GUARD_REL_YES)
    {
      // If an element can't have one type for all of them, the tuples stay.
      if(type_join_equivalent_tuples(opt, JOIN_ARGUMENT, false, flat, result) ==
        GUARD_REL_INDETERMINATE)
      {
        rel = GUARD_REL_INDETERMINATE;
      } else if(*result == NULL) {
        *result = flat;
        flat = NULL;
      }
    }

    ast_free_unattached(flat);
  }

  astlist_free(members);

  for(astlist_t* o = owned; o != NULL; o = astlist_next(o))
    ast_free_unattached(astlist_data(o));

  astlist_free(owned);
  return rel;
}

guard_rel_t type_join_added_tuples(pass_opt_t* opt, ast_t* ast, join_t* join)
{
  ast_t* joined;
  guard_rel_t rel = type_join_equivalent_tuples(opt,
    (join != NULL) ? JOIN_SIGNATURE : JOIN_VALUE, false, ast, &joined);

  if(joined == NULL)
    return rel;

  while(ast_child(ast) != NULL)
    ast_remove(ast_child(ast));

  // A joined tuple can make another member redundant.
  for(ast_t* c = ast_child(joined); c != NULL; c = ast_sibling(c))
    append_one_to_union(opt, ast, c, join);

  ast_free_unattached(joined);
  return rel;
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
      ast_settype(control_type, type_union_gather(opt, non_literal_type,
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
    non_literal_type = type_union_gather(opt, non_literal_type, type);
    ast_settype(control_type, non_literal_type);
    ast_free_unattached(type);
    return control_type;
  }

  ast_t* joined = type_union_gather(opt, control_type, type);

  if(joined != control_type)
    ast_free_unattached(control_type);

  if(joined != type)
    ast_free_unattached(type);

  return joined;
}

// Makes type_union_is_undecided hold for `type` if it's a union, or a tuple
// that can have one.
static void mark_undecided(ast_t* type)
{
  if((ast_id(type) == TK_UNIONTYPE) || (ast_id(type) == TK_TUPLETYPE))
    ast_setflag(type, AST_FLAG_UNDECIDED_UNION);
}

ast_t* type_union_gather(pass_opt_t* opt, ast_t* l_type, ast_t* r_type)
{
  if(l_type == NULL)
    return r_type;

  if(r_type == NULL)
    return l_type;

  guard_rel_t same = is_same_written_type(l_type, r_type, opt);

  // If one of them is undecided or was gathered, so is the result, whatever the
  // order.
  if(same == GUARD_REL_YES)
    return (type_union_is_undecided(r_type) || (is_gathered(r_type) &&
      !type_union_is_undecided(l_type))) ? r_type : l_type;

  // This also keeps only one of a recursive alias and what it names. The
  // compiler can have put one in place of the other.
  ast_t* united = type_typeexpr(opt, TK_UNIONTYPE, true, l_type, r_type);
  ast_t* joined = ast_dup(united);

  if((united != l_type) && (united != r_type))
    ast_free_unattached(united);

  bool undecided = false;
  fold_value_keep_tuples(&joined, &undecided, opt);

  // For a union, type_union_complete finds out. Another type can still settle
  // it. If one type is left, it doesn't matter whether both were the same.
  if(ast_id(joined) == TK_UNIONTYPE)
    mark_gathered(joined);
  else if(undecided)
    mark_undecided(joined);

  return joined;
}

ast_t* type_union_complete(pass_opt_t* opt, ast_t* type)
{
  if((type == NULL) || !is_gathered(type))
    return type;

  bool undecided = type_union_is_undecided(type);
  ast_t* joined = ast_dup(type);
  ast_clearflag(joined, AST_FLAG_GATHERED_UNION);
  bool stopped = false;
  fold_value(&joined, &stopped, opt);

  if(undecided || stopped)
    mark_undecided(joined);

  ast_free_unattached(type);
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
  return type_typeexpr(opt, TK_UNIONTYPE, false, l_type, r_type);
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
  return type_typeexpr(opt, TK_ISECTTYPE, false, l_type, r_type);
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

  if(type_join_added_tuples(opt, result, &join) == GUARD_REL_INDETERMINATE)
    join.conflict = true;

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

// type_join for two types that aren't aliases, and that aren't the same. If
// `keep_tuples`, equivalent tuples in a union stay apart.
static ast_t* join_unfolded(pass_opt_t* opt, token_id t, bool is_param,
  bool keep_tuples, ast_t* a, ast_t* b)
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

      return intersect_tuples(opt, is_param, a, b);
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

    if(is_union && !keep_tuples && (type_join_added_tuples(opt, joined,
      &join) == GUARD_REL_INDETERMINATE))
      join.conflict = true;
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

static ast_t* join_types(pass_opt_t* opt, token_id t, bool is_param,
  bool keep_tuples, ast_t* a, ast_t* b)
{
  pony_assert((t == TK_UNIONTYPE) || (t == TK_ISECTTYPE));

  ast_t* one = NULL;

  // If this can't be decided for the whole types, it's decided for their
  // members (append_one_to_typeexpr).
  if(type_same_tree(a, b) || guard_type_is_more_specific(a, b, NULL, opt))
    one = ast_dup(a);
  else if(guard_type_is_more_specific(b, a, NULL, opt))
    one = ast_dup(b);

  // The source states that type, unless one of the two was gathered before.
  if(one != NULL)
  {
    if(keep_tuples && (is_gathered(a) || is_gathered(b)))
      mark_gathered(one);

    return one;
  }

  ast_t* a_type = (ast_id(a) == TK_TYPEALIASREF) ? typealias_unfold(a) : a;
  ast_t* b_type = (ast_id(b) == TK_TYPEALIASREF) ? typealias_unfold(b) : b;
  ast_t* joined = NULL;

  if((a_type != NULL) && (b_type != NULL))
    joined = join_unfolded(opt, t, is_param, keep_tuples, a_type, b_type);

  if(a_type != a)
    ast_free_unattached(a_type);

  if(b_type != b)
    ast_free_unattached(b_type);

  // Also if the members of one make those of the other redundant, so that the
  // order makes no difference.
  if(keep_tuples && (joined != NULL))
    mark_gathered(joined);

  return joined;
}

ast_t* type_join(pass_opt_t* opt, token_id t, bool is_param, ast_t* a, ast_t* b)
{
  return join_types(opt, t, is_param, false, a, b);
}

ast_t* type_join_gather(pass_opt_t* opt, ast_t* a, ast_t* b)
{
  return join_types(opt, TK_UNIONTYPE, false, true, a, b);
}

ast_t* type_join_complete(pass_opt_t* opt, ast_t* type, bool* undecided)
{
  if((type == NULL) || !is_gathered(type))
    return type;

  join_t join = {false, false};
  ast_t* joined = ast_dup(type);
  ast_clearflag(joined, AST_FLAG_GATHERED_UNION);

  if((type_join_added_tuples(opt, joined, &join) == GUARD_REL_INDETERMINATE) ||
    join.conflict)
  {
    *undecided = true;
    ast_free_unattached(joined);
    ast_clearflag(type, AST_FLAG_GATHERED_UNION);
    return type;
  }

  ast_free_unattached(type);

  if(ast_childcount(joined) == 1)
  {
    ast_t* only = ast_pop(joined);
    ast_free_unattached(joined);
    joined = only;
  }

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

bool has_bare_cap_set(ast_t* type)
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

// `elem`, an element of a tuple that the type parameter in `view` stands for,
// seen through the viewpoint `view`. Each element of a tuple in it is seen on
// its own, because only the ones that can be non-sendable can be a val where
// two parts are non-sendable. `beside` is whether a part of the tuple outside
// of `elem` is never sendable. NULL if it can't be seen through `view`.
static ast_t* view_element(pass_opt_t* opt, ast_t* view, ast_t* elem,
  bool beside)
{
  if(ast_id(elem) != TK_TUPLETYPE)
    return viewpoint_view_as_element(view, elem, beside, opt);

  // How many elements are never sendable, and the last one of them.
  size_t never = 0;
  ast_t* last = NULL;

  for(ast_t* child = ast_child(elem); child != NULL;
    child = ast_sibling(child))
  {
    if(viewpoint_never_sendable(child, opt))
    {
      never++;
      last = child;
    }
  }

  ast_t* viewed = ast_from(elem, TK_TUPLETYPE);

  for(ast_t* child = ast_child(elem); child != NULL;
    child = ast_sibling(child))
  {
    ast_t* v = view_element(opt, view, child,
      beside || (never > 1) || ((never == 1) && (last != child)));

    if(v == NULL)
    {
      ast_free_unattached(viewed);
      return NULL;
    }

    ast_append(viewed, v);
  }

  return viewed;
}

ast_t* type_view_tuples(pass_opt_t* opt, ast_t* view, ast_t* bound)
{
  if(ast_id(bound) == TK_TUPLETYPE)
    return view_element(opt, view, bound, false);

  if(ast_id(bound) != TK_UNIONTYPE)
    return viewpoint_view_as(view, bound, opt);

  ast_t* viewed = ast_from(bound, TK_UNIONTYPE);

  for(ast_t* child = ast_child(bound); child != NULL;
    child = ast_sibling(child))
  {
    ast_t* v = type_view_tuples(opt, view, child);

    if(v == NULL)
    {
      ast_free_unattached(viewed);
      return NULL;
    }

    ast_append(viewed, v);
  }

  return viewed;
}

// The tuples that `type` stands for, as a union, or NULL if it can be something
// else. In a viewpoint `T->A`, each element keeps the `T->` and the `!` or `^`
// around it, unless the `T->` can't go to the elements. Then they are from the
// upper bound of the viewpoint.
static ast_t* tuple_alts(pass_opt_t* opt, ast_t* type)
{
  if(ast_id(type) == TK_ARROW)
  {
    ast_t* alts = tuple_alts(opt, viewpoint_right_end(type));

    if(alts == NULL)
      return NULL;

    ast_t* viewed = type_view_tuples(opt, type, alts);
    ast_free_unattached(alts);

    if(viewed != NULL)
      return viewed;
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

// Whether a type in `type`, outside of type arguments, has a capability set
// that stands for more than one capability.
static bool has_several_caps(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(has_several_caps(child))
          return true;
      }

      return false;

    case TK_NOMINAL:
      return is_cap_set(type_cap(type));

    default:
      return false;
  }
}

// The element to look for: the one that the indexes lead to, or any element if
// `any` is true.
typedef struct
{
  const size_t* path;
  size_t depth;
  bool any;
} elem_query_t;

static elem_query_t next_elem(elem_query_t query)
{
  elem_query_t next = {query.path + 1, query.depth - 1, query.any};
  return next;
}

// The tuples that `bound` can be, as a union that can have only one member. Of
// tuples that are the same type, one is left, and equivalent ones are joined if
// they can be. NULL if `bound` can be something else. The caller frees it.
static ast_t* joined_alts(pass_opt_t* opt, ast_t* bound)
{
  ast_t* alts = maybe_only_tuples(bound) ?
    type_condition_alts(opt, bound, COND_PARAMS_BOUND, NULL) : NULL;

  if(alts == NULL)
    return NULL;

  ast_t* joined = NULL;

  if(type_join_equivalent_tuples(opt, JOIN_EXACT, false, alts, &joined) ==
    GUARD_REL_YES)
  {
    ast_free_unattached(alts);
    alts = joined;
  }

  // Combining conditions can give the same tuple more than once, also written
  // in two ways. The join leaves those as they are.
  merge_same_members(&alts, NULL, opt);

  if(ast_id(alts) == TK_UNIONTYPE)
    merge_agreeing_members(opt, &alts);

  if(ast_id(alts) == TK_UNIONTYPE)
    return alts;

  ast_t* only = ast_from(alts, TK_UNIONTYPE);
  ast_append(only, alts);
  return only;
}

// Whether the viewpoint gives a val for each part that isn't sendable in each
// of the tuples `alts`.
static bool all_downgrade(pass_opt_t* opt, ast_t* alts)
{
  for(ast_t* alt = ast_child(alts); alt != NULL; alt = ast_sibling(alt))
  {
    if(!viewpoint_always_downgrades(alt, opt))
      return false;
  }

  return true;
}

// type_elem_needs_match for `bound`, which the type parameter behind an
// ephemeral viewpoint stands for, or an element of that. `several` is whether
// there is more than one tuple around `bound`, and `varies` whether the
// viewpoint downgrades for some type arguments only.
static bool bound_elem_needs_match(pass_opt_t* opt, ast_t* bound, bool several,
  bool varies, elem_query_t query)
{
  if((query.depth == 0) && !query.any)
    return several && (varies || has_several_caps(bound));

  ast_t* alts = joined_alts(opt, bound);

  if(alts == NULL)
    return false;

  several = several || (ast_childcount(alts) > 1);
  bool needs = false;

  if(query.any)
  {
    needs = several && (varies || has_several_caps(alts));
  } else {
    ast_t* elems = ast_from(bound, TK_UNIONTYPE);

    for(ast_t* alt = ast_child(alts); alt != NULL; alt = ast_sibling(alt))
    {
      ast_t* elem = (ast_id(alt) == TK_TUPLETYPE) ?
        ast_childidx(alt, query.path[0]) : NULL;

      if(elem != NULL)
        ast_append(elems, ast_dup(elem));
    }

    needs = (ast_child(elems) != NULL) &&
      bound_elem_needs_match(opt, elems, several, varies, next_elem(query));
    ast_free_unattached(elems);
  }

  ast_free_unattached(alts);
  return needs;
}

// type_elem_needs_match. `seen` has the aliases that are already opened, one
// memo for each number of indexes that are left, because an alias can occur
// again with other indexes.
static bool elem_needs_match(pass_opt_t* opt, ast_t* type, elem_query_t query,
  alias_memo_t** seen)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(elem_needs_match(opt, child, query, seen))
          return true;
      }

      return false;

    case TK_TUPLETYPE:
    {
      if(query.depth == 0)
        return false;

      ast_t* elem = ast_childidx(type, query.path[0]);

      return (elem != NULL) &&
        elem_needs_match(opt, elem, next_elem(query), seen);
    }

    case TK_TYPEALIASREF:
    {
      const void* ignored;

      if(alias_memo_get(seen[query.depth], type, &ignored))
        return false;

      alias_memo_put(seen[query.depth], type, NULL);
      ast_t* unfolded = typealias_unfold_nested(type);
      bool needs = (unfolded != NULL) &&
        elem_needs_match(opt, unfolded, query, seen);
      ast_free_unattached(unfolded);
      return needs;
    }

    case TK_ARROW:
    {
      ast_t* end = viewpoint_right_end(type);

      if(!maybe_only_tuples(end))
        return false;

      bool ephemeral = false;

      for(ast_t* a = type; !ephemeral && (ast_id(a) == TK_ARROW);
        a = ast_childidx(a, 1))
        ephemeral = viewpoint_left_is_ephemeral_isolated(ast_child(a), NULL,
          opt);

      if(!ephemeral)
        return false;

      // This combines the conditions, which `end` has one by one.
      ast_t* alts = joined_alts(opt, end);
      bool downgrades = (alts != NULL) && all_downgrade(opt, alts);
      ast_free_unattached(alts);

      if(downgrades)
        return false;

      return bound_elem_needs_match(opt, end, false,
        viewpoint_varies(type, opt), query);
    }

    default:
      return false;
  }
}

static bool any_or_elem_needs_match(pass_opt_t* opt, ast_t* type,
  elem_query_t query)
{
  if(!maybe_only_tuples(type))
    return false;

  size_t size = (query.depth + 1) * sizeof(alias_memo_t*);
  alias_memo_t** seen = (alias_memo_t**)ponyint_pool_alloc_size(size);

  for(size_t i = 0; i <= query.depth; i++)
    seen[i] = alias_memo_create();

  bool needs = elem_needs_match(opt, type, query, seen);

  for(size_t i = 0; i <= query.depth; i++)
    alias_memo_free(seen[i]);

  ponyint_pool_free_size(size, seen);
  return needs;
}

bool type_elem_needs_match(pass_opt_t* opt, ast_t* type, const size_t* path,
  size_t depth)
{
  elem_query_t query = {path, depth, false};
  return any_or_elem_needs_match(opt, type, query);
}

bool type_any_elem_needs_match(pass_opt_t* opt, ast_t* type)
{
  elem_query_t query = {NULL, 0, true};
  return any_or_elem_needs_match(opt, type, query);
}

void explain_elem_needs_match(pass_opt_t* opt, ast_t* pos, ast_t* type)
{
  ast_error_continue(opt->check.errors, pos,
    "the type of the value is %s, and what the viewpoint gives can depend on "
    "which tuple it is", ast_print_type(type, opt->strtab));
  ast_error_continue(opt->check.errors, pos,
    "use a match on the value, or a tuple pattern with a `_` for this element");
}

void explain_no_tuple(pass_opt_t* opt, ast_t* pos, ast_t* type)
{
  if(type_any_elem_needs_match(opt, type))
  {
    explain_elem_needs_match(opt, pos, type);
    return;
  }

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

  // The members of `child` don't all come from where `parent` is written.
  if((kind == TK_ISECTTYPE) && !ast_checkflag(child, AST_FLAG_WRITTEN_ISECT) &&
    !type_in_constraint_position(parent))
    ast_clearflag(parent, AST_FLAG_WRITTEN_ISECT);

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
