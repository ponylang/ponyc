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
// because its name can leave out a ^. G[String iso] and G[String iso^] have one
// name, unless G's type parameter has #send* or #any*, and the type checker
// treats them as different.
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

// Whether two types are the same. It's SAME_UNKNOWN if a subtype check that the
// answer depends on has no answer.
typedef enum
{
  SAME_NO,
  SAME_UNKNOWN,
  SAME_YES
} same_t;

// Both have to hold, so a definite difference in one settles it.
static same_t same_both(same_t a, same_t b)
{
  return (a < b) ? a : b;
}

static same_t same_either(same_t a, same_t b)
{
  return (a > b) ? a : b;
}

// Two types, by name, that are being compared or have been. `same` is SAME_YES
// also if they're assumed to be the same until the comparison ends: a recursive
// alias gets back to the pair it started from. An assumption can only make more
// types the same, so a SAME_NO that is found under one is final. The other
// results aren't until the comparisons that they were found in have ended.
typedef struct type_pair_t
{
  const char* a;
  const char* b;
  same_t same;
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

// Two reach types that same_identity has no answer for.
typedef struct undecided_t
{
  reach_type_t* a;
  reach_type_t* b;
  struct undecided_t* next;
} undecided_t;

struct type_identities_t
{
  candidate_map_t candidates;
  type_map_t by_type;
  pairs_t pairs;

  // The pairs of the current comparison whose result can still change, newest
  // first.
  type_pair_t* assumed;

  undecided_t* undecided;
};

type_identities_t* type_identities_new()
{
  type_identities_t* ids = POOL_ALLOC(type_identities_t);
  candidate_map_init(&ids->candidates, 64);
  type_map_init(&ids->by_type, 64);
  pairs_init(&ids->pairs, 64);
  ids->assumed = NULL;
  ids->undecided = NULL;
  return ids;
}

void type_identities_free(type_identities_t* ids)
{
  if(ids == NULL)
    return;

  type_map_destroy(&ids->by_type);
  candidate_map_destroy(&ids->candidates);
  pairs_destroy(&ids->pairs);

  while(ids->undecided != NULL)
  {
    undecided_t* next = ids->undecided->next;
    POOL_FREE(undecided_t, ids->undecided);
    ids->undecided = next;
  }

  POOL_FREE(type_identities_t, ids);
}

static void drop_newest_assumed(type_identities_t* ids)
{
  type_pair_t* p = ids->assumed;
  ids->assumed = p->prev;
  pairs_remove(&ids->pairs, p);
  pair_free(p);
}

static same_t same_type(type_identities_t* ids, ast_t* a, ast_t* b,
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

static same_t satisfies_unfolded(ast_t* a, ast_t* b, pass_opt_t* opt)
{
  bool stopped = false;

  if(is_subtype_constraint_noting_guard(a, b, &stopped, opt))
    return SAME_YES;

  return stopped ? SAME_UNKNOWN : SAME_NO;
}

// Whether `a` is an exact match for the constraint `b` in the type checker, and
// with `both`, whether `b` is one for `a` too. The type checker treats X iso!
// as X tag, and X trn! as X box, so this is SAME_NO if one of those is in
// either type, unless it's the capability that both have.
//
// The comparison uses the types without their aliases. If the result depended
// on how a type is written, it would also depend on which way of writing the
// type reach finds first.
static same_t satisfies(ast_t* a, ast_t* b, bool both, pass_opt_t* opt)
{
  bool nominals = (ast_id(a) == TK_NOMINAL) && (ast_id(b) == TK_NOMINAL);
  bool same_cap = nominals && (type_cap(a) == type_cap(b));
  ast_t* a_copy = unfold_all(ast_dup(a), NULL, opt);
  ast_t* b_copy = unfold_all(ast_dup(b), NULL, opt);
  same_t result = SAME_NO;

  if(!has_aliased_iso_or_trn(same_cap ? ast_childidx(a_copy, 2) : a_copy) &&
    !has_aliased_iso_or_trn(same_cap ? ast_childidx(b_copy, 2) : b_copy))
  {
    result = satisfies_unfolded(a_copy, b_copy, opt);

    if(both && (result != SAME_NO))
      result = same_both(result, satisfies_unfolded(b_copy, a_copy, opt));
  }

  ast_free_unattached(a_copy);
  ast_free_unattached(b_copy);
  return result;
}

static same_t same_elements(type_identities_t* ids, ast_t* a, ast_t* b,
  pass_opt_t* opt)
{
  ast_t* ac = ast_child(a);
  ast_t* bc = ast_child(b);
  same_t result = SAME_YES;

  while((ac != NULL) && (bc != NULL))
  {
    result = same_both(result, same_type(ids, ac, bc, opt));

    if(result == SAME_NO)
      return SAME_NO;

    ac = ast_sibling(ac);
    bc = ast_sibling(bc);
  }

  return ((ac == NULL) && (bc == NULL)) ? result : SAME_NO;
}

static same_t has_members(type_identities_t* ids, ast_t* in, ast_t* members,
  pass_opt_t* opt);

// Whether each element of the tuple `in` has the members of the element of the
// tuple `member` at the same position.
static same_t has_elements(type_identities_t* ids, ast_t* in, ast_t* member,
  pass_opt_t* opt)
{
  if(ast_childcount(in) != ast_childcount(member))
    return SAME_NO;

  same_t result = SAME_YES;
  ast_t* m = ast_child(member);

  for(ast_t* c = ast_child(in); (c != NULL) && (result != SAME_NO);
    c = ast_sibling(c))
  {
    result = same_both(result, has_members(ids, c, m, opt));
    m = ast_sibling(m);
  }

  return result;
}

// Whether a member of the type `in` is the same type as `member`, or includes
// it: an abstract type that `member` matches with its exact capability, or a
// tuple with elements that include those of `member`. `in` is a union, or a
// type that is compared with one.
static same_t has_member(type_identities_t* ids, ast_t* in, ast_t* member,
  pass_opt_t* opt)
{
  if(ast_id(in) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = unfold(in);
    same_t found = has_member(ids, unfolded, member, opt);
    ast_free_unattached(unfolded);
    return found;
  }

  if(ast_id(in) == TK_UNIONTYPE)
  {
    same_t result = SAME_NO;

    for(ast_t* c = ast_child(in); (c != NULL) && (result != SAME_YES);
      c = ast_sibling(c))
      result = same_either(result, has_member(ids, c, member, opt));

    return result;
  }

  if((ast_id(in) == TK_TUPLETYPE) && (ast_id(member) == TK_TUPLETYPE))
    return has_elements(ids, in, member, opt);

  same_t result = same_type(ids, member, in, opt);

  if((result != SAME_YES) && is_abstract(in))
    result = same_either(result, satisfies(member, in, false, opt));

  return result;
}

static same_t has_members(type_identities_t* ids, ast_t* in, ast_t* members,
  pass_opt_t* opt)
{
  if(ast_id(members) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = unfold(members);
    same_t all = has_members(ids, in, unfolded, opt);
    ast_free_unattached(unfolded);
    return all;
  }

  if(ast_id(members) == TK_UNIONTYPE)
  {
    same_t result = SAME_YES;

    for(ast_t* c = ast_child(members); (c != NULL) && (result != SAME_NO);
      c = ast_sibling(c))
      result = same_both(result, has_members(ids, in, c, opt));

    return result;
  }

  return has_member(ids, in, members, opt);
}

// Whether each member of the intersection `members` is the same type as a
// member of the intersection `in`.
static same_t has_same_members(type_identities_t* ids, ast_t* in,
  ast_t* members, pass_opt_t* opt)
{
  same_t result = SAME_YES;

  for(ast_t* m = ast_child(members); (m != NULL) && (result != SAME_NO);
    m = ast_sibling(m))
  {
    same_t found = SAME_NO;

    for(ast_t* c = ast_child(in); (c != NULL) && (found != SAME_YES);
      c = ast_sibling(c))
      found = same_either(found, same_type(ids, m, c, opt));

    result = same_both(result, found);
  }

  return result;
}

// Whether `type`, which isn't an alias, is a machine word or None, or a union
// of only one of those.
static bool is_one_word_or_none(ast_t* type)
{
  ast_t* word = type_one_word_or_none(type);
  ast_free_unattached(word);
  return (word != NULL) || is_word_or_none(type);
}

// Compare two types that aren't aliases.
static same_t same_unfolded(type_identities_t* ids, ast_t* a, ast_t* b,
  pass_opt_t* opt)
{
  bool a_union = ast_id(a) == TK_UNIONTYPE;
  bool b_union = ast_id(b) == TK_UNIONTYPE;

  // A union can be the same type as a tuple, and then it's stored in the same
  // way (type_use_storage).
  if(!a_union && !b_union &&
    ((ast_id(a) == TK_TUPLETYPE) || (ast_id(b) == TK_TUPLETYPE)))
    return (ast_id(a) == ast_id(b)) ? same_elements(ids, a, b, opt) : SAME_NO;

  // If both are unions, comparing their members compares this too.
  if(!(a_union && b_union) &&
    (is_one_word_or_none(a) != is_one_word_or_none(b)))
    return SAME_NO;

  if(a_union || b_union)
  {
    same_t members = has_members(ids, b, a, opt);
    return (members == SAME_NO) ? SAME_NO :
      same_both(members, has_members(ids, a, b, opt));
  }

  same_t result = SAME_NO;

  if((ast_id(a) == TK_NOMINAL) && (ast_id(b) == TK_NOMINAL) &&
    (ast_data(a) == ast_data(b)) && (type_cap(a) == type_cap(b)) &&
    (is_aliased_iso_or_trn(a) == is_aliased_iso_or_trn(b)))
    result = same_elements(ids, ast_childidx(a, 2), ast_childidx(b, 2), opt);

  if((ast_id(a) == TK_ISECTTYPE) && (ast_id(b) == TK_ISECTTYPE))
  {
    result = has_same_members(ids, b, a, opt);

    if(result != SAME_NO)
      result = same_both(result, has_same_members(ids, a, b, opt));
  }

  if((result != SAME_YES) && is_abstract(a) && is_abstract(b))
    result = same_either(result, satisfies(a, b, true, opt));

  return result;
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

static same_t same_type(type_identities_t* ids, ast_t* a, ast_t* b,
  pass_opt_t* opt)
{
  if(obviously_different(a, b))
    return SAME_NO;

  type_pair_t key;
  key.a = genname_written_type(a, opt->strtab);
  key.b = genname_written_type(b, opt->strtab);

  if(key.a == key.b)
    return SAME_YES;

  size_t index = HASHMAP_UNKNOWN;
  type_pair_t* pair = pairs_get(&ids->pairs, &key, &index);

  if(pair != NULL)
    return pair->same;

  pair = POOL_ALLOC(type_pair_t);
  pair->a = key.a;
  pair->b = key.b;
  pair->same = SAME_YES;
  pair->prev = ids->assumed;
  pairs_put(&ids->pairs, pair);
  ids->assumed = pair;

  ast_t* a_type = (ast_id(a) == TK_TYPEALIASREF) ? unfold(a) : a;
  ast_t* b_type = (ast_id(b) == TK_TYPEALIASREF) ? unfold(b) : b;
  same_t same = same_unfolded(ids, a_type, b_type, opt);

  if(a_type != a)
    ast_free_unattached(a_type);

  if(b_type != b)
    ast_free_unattached(b_type);

  if(same != SAME_YES)
  {
    // The pairs after this one can rest on it. If it has no answer, those that
    // have none either keep that result.
    type_pair_t* kept = NULL;

    while(ids->assumed != pair)
    {
      type_pair_t* p = ids->assumed;

      if((same == SAME_UNKNOWN) && (p->same == SAME_UNKNOWN))
      {
        ids->assumed = p->prev;
        p->prev = kept;
        kept = p;
      } else {
        drop_newest_assumed(ids);
      }
    }

    pair->same = same;

    if(same == SAME_NO)
      ids->assumed = pair->prev;

    while(kept != NULL)
    {
      type_pair_t* p = kept;
      kept = p->prev;
      p->prev = ids->assumed;
      ids->assumed = p;
    }
  }

  // This pair doesn't rest on an unfinished comparison, so its result is final,
  // and so are those of the pairs after it.
  if(pair->prev == NULL)
    ids->assumed = NULL;

  return same;
}

// The type arguments of a nominal type, or a tuple.
static ast_t* elements_of(ast_t* type)
{
  return (ast_id(type) == TK_TUPLETYPE) ? type : ast_childidx(type, 2);
}

static same_t compare_elements(ast_t* a, ast_t* b, pass_opt_t* opt)
{
  ast_t* ac = ast_child(elements_of(a));
  ast_t* bc = ast_child(elements_of(b));
  same_t result = SAME_YES;

  while((ac != NULL) && (bc != NULL))
  {
    bool stopped = false;

    if(!is_eqtype_exact_noting_guard(ac, bc, &stopped, opt))
    {
      if(!stopped)
        return SAME_NO;

      result = SAME_UNKNOWN;
    }

    ac = ast_sibling(ac);
    bc = ast_sibling(bc);
  }

  return ((ac == NULL) && (bc == NULL)) ? result : SAME_NO;
}

bool equivalent_elements(ast_t* a, ast_t* b, pass_opt_t* opt)
{
  return compare_elements(a, b, opt) == SAME_YES;
}

// Whether `a` and `b`, which have one definition or are tuples with one number
// of elements, are the same type apart from their own capability.
static same_t same_identity(type_identities_t* ids, ast_t* a, ast_t* b,
  pass_opt_t* opt)
{
  pony_assert(ids->assumed == NULL);

  if(obviously_different(a, b))
    return SAME_NO;

  same_t same = same_elements(ids, elements_of(a), elements_of(b), opt);

  // same_type keeps no assumptions once it has compared an element.
  pony_assert(ids->assumed == NULL);
  return (same == SAME_NO) ? SAME_NO :
    same_both(same, compare_elements(a, b, opt));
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
    if(reach_same_type(t, added->type))
      continue;

    same_t same = same_identity(ids, type, added->ast, opt);

    if(same == SAME_YES)
      return added->type;

    // Two tuples match if their elements do, and reach finds the types of the
    // elements too.
    if((same == SAME_UNKNOWN) && (ast_id(type) == TK_NOMINAL))
    {
      undecided_t* undecided = POOL_ALLOC(undecided_t);
      undecided->a = t;
      undecided->b = added->type;
      undecided->next = ids->undecided;
      ids->undecided = undecided;
    }
  }

  return NULL;
}

void type_identities_undecided(type_identities_t* ids,
  void (*fn)(reach_type_t* a, reach_type_t* b, void* arg), void* arg)
{
  for(undecided_t* u = ids->undecided; u != NULL; u = u->next)
  {
    if(!reach_same_type(u->a, u->b))
      fn(u->a, u->b, arg);
  }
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
  // A type with no reach type is only itself.
  added_type_t only_a = {0};
  only_a.ast = *a_type;
  added_type_t only_b = {0};
  only_b.ast = *b_type;

  for(added_type_t* in_a = (a != NULL) ? first_of_type(ids, a) : &only_a;
    in_a != NULL; in_a = in_a->next_of_type)
  {
    for(added_type_t* in_b = (b != NULL) ? first_of_type(ids, b) : &only_b;
      in_b != NULL;
      in_b = in_b->next_of_type)
    {
      if(compare_elements(in_a->ast, in_b->ast, opt) != SAME_NO)
      {
        // Keep the caller's node for the same type: errors use its place.
        if((in_a != &only_a) &&
          (genname_written_type(*a_type, opt->strtab) != in_a->written_name))
          *a_type = in_a->ast;

        if((in_b != &only_b) &&
          (genname_written_type(*b_type, opt->strtab) != in_b->written_name))
          *b_type = in_b->ast;

        return true;
      }
    }
  }

  return false;
}
