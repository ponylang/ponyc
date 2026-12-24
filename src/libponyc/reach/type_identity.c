#include "type_identity.h"
#include "../codegen/genname.h"
#include "../type/cap.h"
#include "../type/reify.h"
#include "../type/subtype.h"
#include "../type/typealias.h"
#include "../../libponyrt/ds/hash.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <string.h>

// A type that has `type` as its reach type. A reach type can have several,
// because its name doesn't have a ^ in it: G[String iso] and G[String iso^]
// have one name, and the type checker treats them as different.
typedef struct added_type_t
{
  reach_type_t* type;
  ast_t* ast;
  const char* written_name;

  // The next one that `type` can be the same as, and the next one of `type`.
  struct added_type_t* next;
  struct added_type_t* next_of_type;
} added_type_t;

// The types that a type can be the same as: those with one definition, or the
// tuples with one number of elements.
typedef struct candidates_t
{
  ast_t* def;
  size_t tuple_count;
  added_type_t* first;
} candidates_t;

static size_t candidates_hash(candidates_t* c)
{
  return (c->def != NULL) ? ponyint_hash_ptr(c->def) :
    ponyint_hash_size(c->tuple_count);
}

static bool candidates_cmp(candidates_t* a, candidates_t* b)
{
  return (a->def == b->def) && (a->tuple_count == b->tuple_count);
}

static void candidates_free(candidates_t* c)
{
  added_type_t* added = c->first;

  while(added != NULL)
  {
    added_type_t* next = added->next;
    ast_free_unattached(added->ast);
    POOL_FREE(added_type_t, added);
    added = next;
  }

  POOL_FREE(candidates_t, c);
}

DECLARE_HASHMAP(candidate_map, candidate_map_t, candidates_t);
DEFINE_HASHMAP(candidate_map, candidate_map_t, candidates_t, candidates_hash,
  candidates_cmp, candidates_free);

// The types that have `type` as their reach type.
typedef struct added_of_type_t
{
  reach_type_t* type;
  added_type_t* first;
} added_of_type_t;

static size_t added_of_type_hash(added_of_type_t* a)
{
  return ponyint_hash_ptr(a->type);
}

static bool added_of_type_cmp(added_of_type_t* a, added_of_type_t* b)
{
  return a->type == b->type;
}

static void added_of_type_free(added_of_type_t* a)
{
  POOL_FREE(added_of_type_t, a);
}

DECLARE_HASHMAP(type_map, type_map_t, added_of_type_t);
DEFINE_HASHMAP(type_map, type_map_t, added_of_type_t, added_of_type_hash,
  added_of_type_cmp, added_of_type_free);

// Two types, by name, that are being compared or have been. `same` is false if
// they're known to be different. It's true if they're known to be the same, or
// if they're assumed to be until the comparison ends: a recursive alias gets
// back to the pair it started from. An assumption can only make more types the
// same, so a difference that is found under one is final.
typedef struct type_pair_t
{
  const char* a;
  const char* b;
  bool same;
  struct type_pair_t* prev;
} type_pair_t;

static size_t pair_hash(type_pair_t* p)
{
  return ponyint_hash_ptr(p->a) ^ (ponyint_hash_ptr(p->b) * 31);
}

static bool pair_cmp(type_pair_t* a, type_pair_t* b)
{
  return (a->a == b->a) && (a->b == b->b);
}

static void pair_free(type_pair_t* p)
{
  POOL_FREE(type_pair_t, p);
}

DECLARE_HASHMAP(pairs, pairs_t, type_pair_t);
DEFINE_HASHMAP(pairs, pairs_t, type_pair_t, pair_hash, pair_cmp, pair_free);

struct type_identities_t
{
  candidate_map_t candidates;
  type_map_t by_type;
  pairs_t pairs;

  // The pairs assumed in the current comparison, newest first.
  type_pair_t* assumed;
};

type_identities_t* type_identities_new()
{
  type_identities_t* ids = POOL_ALLOC(type_identities_t);
  candidate_map_init(&ids->candidates, 64);
  type_map_init(&ids->by_type, 64);
  pairs_init(&ids->pairs, 64);
  ids->assumed = NULL;
  return ids;
}

void type_identities_free(type_identities_t* ids)
{
  if(ids == NULL)
    return;

  type_map_destroy(&ids->by_type);
  candidate_map_destroy(&ids->candidates);
  pairs_destroy(&ids->pairs);
  POOL_FREE(type_identities_t, ids);
}

static void drop_newest_assumed(type_identities_t* ids)
{
  type_pair_t* p = ids->assumed;
  ids->assumed = p->prev;
  pairs_remove(&ids->pairs, p);
  pair_free(p);
}

static bool same_type(type_identities_t* ids, ast_t* a, ast_t* b,
  pass_opt_t* opt);

static bool is_abstract(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_ISECTTYPE:
      return true;

    case TK_NOMINAL:
    {
      token_id def = ast_id((ast_t*)ast_data(type));
      return (def == TK_TRAIT) || (def == TK_INTERFACE);
    }

    default:
      return false;
  }
}

static ast_t* unfold(ast_t* alias)
{
  ast_t* unfolded = typealias_unfold(alias);
  pony_assert(unfolded != NULL);
  return unfolded;
}

static bool is_aliased_iso_or_trn(ast_t* nominal)
{
  return cap_is_aliased_iso_or_trn(type_cap(nominal), type_eph(nominal));
}

// The aliases that unfold_all is unfolding, by written name.
typedef struct unfolding_t
{
  const char* name;
  struct unfolding_t* outer;
} unfolding_t;

// Replaces each alias in `type` with what it stands for, and returns `type`, or
// what replaced it. A recursive alias gets back to itself, and that reference
// stays.
static ast_t* unfold_all(ast_t* type, unfolding_t* outer, pass_opt_t* opt)
{
  if(ast_id(type) == TK_TYPEALIASREF)
  {
    unfolding_t alias;
    alias.name = genname_written_type(type, opt->strtab);
    alias.outer = outer;

    for(unfolding_t* u = outer; u != NULL; u = u->outer)
    {
      if(u->name == alias.name)
        return type;
    }

    ast_t* unfolded = unfold(type);
    ast_replace(&type, unfolded);
    return unfold_all(type, &alias, opt);
  }

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
    c = unfold_all(c, outer, opt);

  return type;
}

// Whether X iso! or X trn! is anywhere in `type`, which has no aliases except
// those that unfold_all leaves.
static bool has_aliased_iso_or_trn(ast_t* type)
{
  if((ast_id(type) == TK_NOMINAL) && is_aliased_iso_or_trn(type))
    return true;

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
  {
    if(has_aliased_iso_or_trn(c))
      return true;
  }

  return false;
}

// Whether `a` is an exact match for the constraint `b` in the type checker, and
// with `both`, whether `b` is one for `a` too. The type checker treats X iso!
// as X tag, and X trn! as X box, so this is false if one of those is in either
// type, unless it's the capability that both have.
//
// The comparison uses the types without their aliases. If the result depended
// on how a type is written, it would also depend on which way of writing the
// type reach finds first.
static bool satisfies(ast_t* a, ast_t* b, bool both, pass_opt_t* opt)
{
  bool nominals = (ast_id(a) == TK_NOMINAL) && (ast_id(b) == TK_NOMINAL);
  bool same_cap = nominals && (type_cap(a) == type_cap(b));
  ast_t* a_copy = unfold_all(ast_dup(a), NULL, opt);
  ast_t* b_copy = unfold_all(ast_dup(b), NULL, opt);
  bool ok = false;

  if(!has_aliased_iso_or_trn(same_cap ? ast_childidx(a_copy, 2) : a_copy) &&
    !has_aliased_iso_or_trn(same_cap ? ast_childidx(b_copy, 2) : b_copy))
  {
    ok = is_subtype_constraint(a_copy, b_copy, NULL, opt) &&
      (!both || is_subtype_constraint(b_copy, a_copy, NULL, opt));
  }

  ast_free_unattached(a_copy);
  ast_free_unattached(b_copy);
  return ok;
}

static bool same_elements(type_identities_t* ids, ast_t* a, ast_t* b,
  pass_opt_t* opt)
{
  ast_t* ac = ast_child(a);
  ast_t* bc = ast_child(b);

  while((ac != NULL) && (bc != NULL))
  {
    if(!same_type(ids, ac, bc, opt))
      return false;

    ac = ast_sibling(ac);
    bc = ast_sibling(bc);
  }

  return (ac == NULL) && (bc == NULL);
}

// Whether a member of the type `in` is the same type as `member`, or is an
// abstract type that `member` matches with its exact capability. `in` is a
// union, or a type that is compared with one.
static bool has_member(type_identities_t* ids, ast_t* in, ast_t* member,
  pass_opt_t* opt)
{
  if(ast_id(in) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = unfold(in);
    bool found = has_member(ids, unfolded, member, opt);
    ast_free_unattached(unfolded);
    return found;
  }

  if(ast_id(in) == TK_UNIONTYPE)
  {
    for(ast_t* c = ast_child(in); c != NULL; c = ast_sibling(c))
    {
      if(has_member(ids, c, member, opt))
        return true;
    }

    return false;
  }

  return same_type(ids, member, in, opt) ||
    (is_abstract(in) && satisfies(member, in, false, opt));
}

static bool has_members(type_identities_t* ids, ast_t* in, ast_t* members,
  pass_opt_t* opt)
{
  if(ast_id(members) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = unfold(members);
    bool all = has_members(ids, in, unfolded, opt);
    ast_free_unattached(unfolded);
    return all;
  }

  if(ast_id(members) == TK_UNIONTYPE)
  {
    for(ast_t* c = ast_child(members); c != NULL; c = ast_sibling(c))
    {
      if(!has_members(ids, in, c, opt))
        return false;
    }

    return true;
  }

  return has_member(ids, in, members, opt);
}

// Whether each member of the intersection `members` is the same type as a
// member of the intersection `in`.
static bool has_same_members(type_identities_t* ids, ast_t* in, ast_t* members,
  pass_opt_t* opt)
{
  for(ast_t* m = ast_child(members); m != NULL; m = ast_sibling(m))
  {
    ast_t* c = ast_child(in);

    while((c != NULL) && !same_type(ids, m, c, opt))
      c = ast_sibling(c);

    if(c == NULL)
      return false;
  }

  return true;
}

// Whether `type`, which isn't an alias, is a machine word or a union of only
// one.
static bool is_one_word(ast_t* type)
{
  ast_t* word = type_one_word(type);
  ast_free_unattached(word);
  return (word != NULL) || is_machine_word(type);
}

// Compare two types that aren't aliases.
static bool same_unfolded(type_identities_t* ids, ast_t* a, ast_t* b,
  pass_opt_t* opt)
{
  // A tuple and a machine word are each stored in their own way.
  if((ast_id(a) == TK_TUPLETYPE) || (ast_id(b) == TK_TUPLETYPE))
    return (ast_id(a) == ast_id(b)) && same_elements(ids, a, b, opt);

  bool a_union = ast_id(a) == TK_UNIONTYPE;
  bool b_union = ast_id(b) == TK_UNIONTYPE;

  // If both are unions, comparing their members compares this too.
  if(!(a_union && b_union) && (is_one_word(a) != is_one_word(b)))
    return false;

  if(a_union || b_union)
    return has_members(ids, b, a, opt) && has_members(ids, a, b, opt);

  if((ast_id(a) == TK_NOMINAL) && (ast_id(b) == TK_NOMINAL) &&
    (ast_data(a) == ast_data(b)))
  {
    if((type_cap(a) == type_cap(b)) &&
      (is_aliased_iso_or_trn(a) == is_aliased_iso_or_trn(b)) &&
      same_elements(ids, ast_childidx(a, 2), ast_childidx(b, 2), opt))
      return true;
  }

  if((ast_id(a) == TK_ISECTTYPE) && (ast_id(b) == TK_ISECTTYPE) &&
    has_same_members(ids, b, a, opt) && has_same_members(ids, a, b, opt))
    return true;

  return is_abstract(a) && is_abstract(b) && satisfies(a, b, true, opt);
}

// Whether two types can't be the same type because of the definitions and
// tuples that they're made of. False doesn't mean that they're the same. This
// is cheaper than making the types' names.
static bool obviously_different(ast_t* a, ast_t* b)
{
  token_id a_id = ast_id(a);
  token_id b_id = ast_id(b);

  if(((a_id != TK_NOMINAL) && (a_id != TK_TUPLETYPE)) ||
    ((b_id != TK_NOMINAL) && (b_id != TK_TUPLETYPE)))
    return false;

  if(a_id != b_id)
    return true;

  if(a_id == TK_NOMINAL)
  {
    if(is_abstract(a) && is_abstract(b))
      return false;

    if(ast_data(a) != ast_data(b))
      return true;

    a = ast_childidx(a, 2);
    b = ast_childidx(b, 2);
  }

  ast_t* ac = ast_child(a);
  ast_t* bc = ast_child(b);

  while((ac != NULL) && (bc != NULL))
  {
    if(obviously_different(ac, bc))
      return true;

    ac = ast_sibling(ac);
    bc = ast_sibling(bc);
  }

  return (ac != NULL) || (bc != NULL);
}

static bool same_type(type_identities_t* ids, ast_t* a, ast_t* b,
  pass_opt_t* opt)
{
  if(obviously_different(a, b))
    return false;

  type_pair_t key;
  key.a = genname_written_type(a, opt->strtab);
  key.b = genname_written_type(b, opt->strtab);

  if(key.a == key.b)
    return true;

  size_t index = HASHMAP_UNKNOWN;
  type_pair_t* pair = pairs_get(&ids->pairs, &key, &index);

  if(pair != NULL)
    return pair->same;

  pair = POOL_ALLOC(type_pair_t);
  pair->a = key.a;
  pair->b = key.b;
  pair->same = true;
  pair->prev = ids->assumed;
  pairs_put(&ids->pairs, pair);
  ids->assumed = pair;

  ast_t* a_type = (ast_id(a) == TK_TYPEALIASREF) ? unfold(a) : a;
  ast_t* b_type = (ast_id(b) == TK_TYPEALIASREF) ? unfold(b) : b;
  bool same = same_unfolded(ids, a_type, b_type, opt);

  if(a_type != a)
    ast_free_unattached(a_type);

  if(b_type != b)
    ast_free_unattached(b_type);

  if(!same)
  {
    // The pairs assumed after this one can rest on it.
    while(ids->assumed != pair)
      drop_newest_assumed(ids);

    ids->assumed = pair->prev;
    pair->same = false;
  }
  else if(pair->prev == NULL)
  {
    // This pair doesn't rest on an unfinished comparison, so it and the pairs
    // assumed after it are proven.
    ids->assumed = NULL;
  }

  return same;
}

// The type arguments of a nominal type, or a tuple.
static ast_t* elements_of(ast_t* type)
{
  return (ast_id(type) == TK_TUPLETYPE) ? type : ast_childidx(type, 2);
}

bool equivalent_elements(ast_t* a, ast_t* b, pass_opt_t* opt)
{
  ast_t* ac = ast_child(elements_of(a));
  ast_t* bc = ast_child(elements_of(b));

  while((ac != NULL) && (bc != NULL))
  {
    if(!is_eqtype(ac, bc, NULL, opt))
      return false;

    ac = ast_sibling(ac);
    bc = ast_sibling(bc);
  }

  return (ac == NULL) && (bc == NULL);
}

// As equivalent_elements, but also true if the comparison has no answer.
static bool may_be_equivalent_elements(ast_t* a, ast_t* b, pass_opt_t* opt)
{
  ast_t* ac = ast_child(elements_of(a));
  ast_t* bc = ast_child(elements_of(b));

  while((ac != NULL) && (bc != NULL))
  {
    bool stopped = false;

    if(!is_subtype_noting_guard(ac, bc, &stopped, opt) && !stopped)
      return false;

    stopped = false;

    if(!is_subtype_noting_guard(bc, ac, &stopped, opt) && !stopped)
      return false;

    ac = ast_sibling(ac);
    bc = ast_sibling(bc);
  }

  return (ac == NULL) && (bc == NULL);
}

// Whether `a` and `b`, which have one definition or are tuples with one number
// of elements, are the same type apart from their own capability.
static bool same_identity(type_identities_t* ids, ast_t* a, ast_t* b,
  pass_opt_t* opt)
{
  pony_assert(ids->assumed == NULL);

  if(obviously_different(a, b))
    return false;

  bool same = same_elements(ids, elements_of(a), elements_of(b), opt);

  // same_type keeps no assumptions once it has compared an element.
  pony_assert(ids->assumed == NULL);
  return same && equivalent_elements(a, b, opt);
}

static candidates_t* candidates_for(type_identities_t* ids, ast_t* type)
{
  candidates_t key;
  memset(&key, 0, sizeof(candidates_t));

  if(ast_id(type) == TK_TUPLETYPE)
    key.tuple_count = ast_childcount(type);
  else
    key.def = (ast_t*)ast_data(type);

  size_t index = HASHMAP_UNKNOWN;
  candidates_t* c = candidate_map_get(&ids->candidates, &key, &index);

  if(c == NULL)
  {
    c = POOL_ALLOC(candidates_t);
    *c = key;
    candidate_map_put(&ids->candidates, c);
  }

  return c;
}

static added_of_type_t* find_added(type_identities_t* ids, reach_type_t* t)
{
  added_of_type_t k;
  k.type = t;
  size_t index = HASHMAP_UNKNOWN;
  return type_map_get(&ids->by_type, &k, &index);
}

static added_type_t* first_of_type(type_identities_t* ids, reach_type_t* t)
{
  added_of_type_t* of_type = find_added(ids, t);
  return (of_type != NULL) ? of_type->first : NULL;
}

bool type_identities_add(type_identities_t* ids, reach_type_t* t, ast_t* type,
  pass_opt_t* opt)
{
  candidates_t* c = candidates_for(ids, type);
  const char* written_name = genname_written_type(type, opt->strtab);
  added_of_type_t* of_type = find_added(ids, t);

  if(of_type == NULL)
  {
    of_type = POOL_ALLOC(added_of_type_t);
    of_type->type = t;
    of_type->first = NULL;
    type_map_put(&ids->by_type, of_type);
  }

  for(added_type_t* added = of_type->first; added != NULL;
    added = added->next_of_type)
  {
    if(added->written_name == written_name)
      return false;
  }

  added_type_t* added = POOL_ALLOC(added_type_t);
  added->type = t;
  added->ast = ast_dup(type);
  ast_set_scope(added->ast, NULL);
  added->written_name = written_name;
  added->next = c->first;
  added->next_of_type = of_type->first;
  c->first = added;
  of_type->first = added;
  return true;
}

reach_type_t* type_identities_find(type_identities_t* ids, reach_type_t* t,
  ast_t* type, pass_opt_t* opt)
{
  candidates_t* c = candidates_for(ids, type);

  for(added_type_t* added = c->first; added != NULL; added = added->next)
  {
    if(!reach_same_type(t, added->type) &&
      same_identity(ids, type, added->ast, opt))
      return added->type;
  }

  return NULL;
}

bool type_identities_equivalent(type_identities_t* ids, reach_type_t* t,
  ast_t* type, pass_opt_t* opt)
{
  for(added_type_t* added = first_of_type(ids, t); added != NULL;
    added = added->next_of_type)
  {
    if(equivalent_elements(type, added->ast, opt))
      return true;
  }

  return false;
}

bool type_identities_may_be_equivalent(type_identities_t* ids, reach_type_t* a,
  reach_type_t* b, ast_t** a_type, ast_t** b_type, pass_opt_t* opt)
{
  for(added_type_t* in_a = first_of_type(ids, a); in_a != NULL;
    in_a = in_a->next_of_type)
  {
    for(added_type_t* in_b = first_of_type(ids, b); in_b != NULL;
      in_b = in_b->next_of_type)
    {
      if(may_be_equivalent_elements(in_a->ast, in_b->ast, opt))
      {
        // Keep the caller's node for the same type: errors use its place.
        if(genname_written_type(*a_type, opt->strtab) != in_a->written_name)
          *a_type = in_a->ast;

        if(genname_written_type(*b_type, opt->strtab) != in_b->written_name)
          *b_type = in_b->ast;

        return true;
      }
    }
  }

  return false;
}
