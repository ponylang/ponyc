#include "matchtype.h"
#include "cap.h"
#include "assemble.h"
#include "reify.h"
#include "subtype.h"
#include "typealias.h"
#include "typeparam.h"
#include "viewpoint.h"
#include "ponyassert.h"
#include "alias.h"
#include "../ast/astbuild.h"
#include "../../libponyrt/mem/pool.h"
#include "../../libponyrt/ds/hash.h"
#include <string.h>

// Substitution tracked across a single match_typeargs_pairwise walk. When
// the same type parameter appears in more than one position of the two
// typeargs lists being compared, every occurrence must reify to the same
// type; without tracking, Pair[A, A] vs Pair[String, U8] would accept each
// position independently even though no reification of A is both String
// and U8.
//
// The typeparam_root(def) canonicalization keys each binding. The bound
// type is a raw pointer into the AST tree being walked. When a recursive
// call unfolds a type alias — typealias_unfold returns a freshly allocated
// tree — subtrees of that unfolded tree may be bound; the tree therefore
// has to outlive the walk, so subst_keep parks it on the substitution and
// subst_free releases it at the end.
typedef struct
{
  ast_t* def;
  ast_t* type;
} subst_entry_t;

typedef struct
{
  subst_entry_t* entries;
  size_t len;
  size_t cap;
  ast_t** keep;
  size_t keep_len;
  size_t keep_cap;
} subst_t;

static void subst_init(subst_t* s)
{
  s->entries = NULL;
  s->len = 0;
  s->cap = 0;
  s->keep = NULL;
  s->keep_len = 0;
  s->keep_cap = 0;
}

static void subst_free(subst_t* s)
{
  if(s->entries != NULL)
  {
    ponyint_pool_free_size(s->cap * sizeof(subst_entry_t), s->entries);
    s->entries = NULL;
    s->len = 0;
    s->cap = 0;
  }

  if(s->keep != NULL)
  {
    for(size_t i = 0; i < s->keep_len; i++)
      ast_free_unattached(s->keep[i]);

    ponyint_pool_free_size(s->keep_cap * sizeof(ast_t*), s->keep);
    s->keep = NULL;
    s->keep_len = 0;
    s->keep_cap = 0;
  }
}

static ast_t* subst_lookup(subst_t* s, ast_t* def)
{
  if(s == NULL)
    return NULL;

  for(size_t i = 0; i < s->len; i++)
  {
    if(s->entries[i].def == def)
      return s->entries[i].type;
  }

  return NULL;
}

static void subst_bind(subst_t* s, ast_t* def, ast_t* type)
{
  if(s == NULL)
    return;

  // Invariant: callers look up first and only bind on a miss.
  pony_assert(subst_lookup(s, def) == NULL);

  if(s->len == s->cap)
  {
    size_t new_cap = (s->cap == 0) ? 4 : (s->cap * 2);
    size_t old_size = s->cap * sizeof(subst_entry_t);
    size_t new_size = new_cap * sizeof(subst_entry_t);
    s->entries = (subst_entry_t*)ponyint_pool_realloc_size(old_size, new_size,
      s->entries);
    s->cap = new_cap;
  }

  s->entries[s->len].def = def;
  s->entries[s->len].type = type;
  s->len++;
}

static void subst_keep(subst_t* s, ast_t* ast)
{
  if(s == NULL)
  {
    ast_free_unattached(ast);
    return;
  }

  if(s->keep_len == s->keep_cap)
  {
    size_t new_cap = (s->keep_cap == 0) ? 4 : (s->keep_cap * 2);
    size_t old_size = s->keep_cap * sizeof(ast_t*);
    size_t new_size = new_cap * sizeof(ast_t*);
    s->keep = (ast_t**)ponyint_pool_realloc_size(old_size, new_size, s->keep);
    s->keep_cap = new_cap;
  }

  s->keep[s->keep_len++] = ast;
}

// Save/restore checkpoint. Used by compound arm-covering to make each arm
// attempt's bindings transient: one arm's bind must not leak to sibling
// arms (which would spuriously reject `(P | A)` vs `(Q | A)`, where A can
// reify to (P | Q)), and no arm's transient bind persists past the compound
// branch. Restore truncates entries AND frees the extra keep trees; the
// entries added since the checkpoint are the only references to those trees.
typedef struct
{
  size_t entries_len;
  size_t keep_len;
} subst_checkpoint_t;

static subst_checkpoint_t subst_save(subst_t* s)
{
  subst_checkpoint_t cp;

  if(s == NULL)
  {
    cp.entries_len = 0;
    cp.keep_len = 0;
  } else {
    cp.entries_len = s->len;
    cp.keep_len = s->keep_len;
  }

  return cp;
}

static void subst_restore(subst_t* s, subst_checkpoint_t cp)
{
  if(s == NULL)
    return;

  for(size_t i = cp.keep_len; i < s->keep_len; i++)
    ast_free_unattached(s->keep[i]);

  s->keep_len = cp.keep_len;
  s->len = cp.entries_len;
}

static matchtype_t is_x_match_x(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt);

static matchtype_t is_union_match_x(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  matchtype_t ok = MATCHTYPE_REJECT;

  for(ast_t* child = ast_child(operand);
    child != NULL;
    child = ast_sibling(child))
  {
    switch(is_x_match_x(child, pattern, NULL, false, opt))
    {
      case MATCHTYPE_ACCEPT:
        // If any type in the operand union accepts a match, then the entire
        // operand union accepts a match.
        ok = MATCHTYPE_ACCEPT;
        break;

      case MATCHTYPE_REJECT:
        break;

      // If any type in the operand union denies a match, then the entire
      // operand union is denied a match.
      case MATCHTYPE_DENY_CAP:
        ok = MATCHTYPE_DENY_CAP;
        break;

      case MATCHTYPE_DENY_NODESC:
        ok = MATCHTYPE_DENY_NODESC;
        break;
    }

    if((ok == MATCHTYPE_DENY_CAP) || (ok == MATCHTYPE_DENY_NODESC))
      break;
  }

  if((ok != MATCHTYPE_ACCEPT) && (errorf != NULL))
  {
    if((ok == MATCHTYPE_DENY_CAP) || (ok == MATCHTYPE_DENY_NODESC))
      report_reject = false;

    for(ast_t* child = ast_child(operand);
      child != NULL;
      child = ast_sibling(child))
    {
      is_x_match_x(child, pattern, errorf, report_reject, opt);
    }

    if(ok == MATCHTYPE_DENY_CAP)
    {
      ast_error_frame(errorf, pattern,
        "matching %s with %s could violate capabilities",
        ast_print_type(operand, opt->strtab), ast_print_type(pattern, opt->strtab));
    } else if(ok == MATCHTYPE_DENY_NODESC) {
      ast_error_frame(errorf, pattern,
        "matching %s with %s is not possible, since a struct lacks a type descriptor",
        ast_print_type(operand, opt->strtab), ast_print_type(pattern, opt->strtab));
    } else if(report_reject) {
      ast_error_frame(errorf, pattern, "no element of %s can match %s",
        ast_print_type(operand, opt->strtab), ast_print_type(pattern, opt->strtab));
    }
  }

  return ok;
}

static matchtype_t is_isect_match_x(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  matchtype_t ok = MATCHTYPE_ACCEPT;

  for(ast_t* child = ast_child(operand);
    child != NULL;
    child = ast_sibling(child))
  {
    switch(is_x_match_x(child, pattern, NULL, false, opt))
    {
      case MATCHTYPE_ACCEPT:
        break;

      case MATCHTYPE_REJECT:
        // If any type in the operand isect rejects a match, then the entire
        // operand isect rejects match.
        ok = MATCHTYPE_REJECT;
        break;

      case MATCHTYPE_DENY_CAP:
        // If any type in the operand isect denies a match, then the entire
        // operand isect is denied a match.
        ok = MATCHTYPE_DENY_CAP;
        break;

      case MATCHTYPE_DENY_NODESC:
        ok = MATCHTYPE_DENY_NODESC;
        break;
    }

    if((ok == MATCHTYPE_DENY_CAP) || (ok == MATCHTYPE_DENY_NODESC))
      break;
  }

  if((ok != MATCHTYPE_ACCEPT) && (errorf != NULL))
  {
    if((ok == MATCHTYPE_DENY_CAP) || (ok == MATCHTYPE_DENY_NODESC))
      report_reject = false;

    for(ast_t* child = ast_child(operand);
      child != NULL;
      child = ast_sibling(child))
    {
      is_x_match_x(child, pattern, errorf, report_reject, opt);
    }

    if(ok == MATCHTYPE_DENY_CAP)
    {
      ast_error_frame(errorf, pattern,
        "matching %s with %s could violate capabilities",
        ast_print_type(operand, opt->strtab), ast_print_type(pattern, opt->strtab));
    } else if(ok == MATCHTYPE_DENY_NODESC) {
      ast_error_frame(errorf, pattern,
        "matching %s with %s is not possible, since a struct lacks a type descriptor",
        ast_print_type(operand, opt->strtab), ast_print_type(pattern, opt->strtab));
    } else if(report_reject) {
      ast_error_frame(errorf, pattern, "not every element of %s can match %s",
        ast_print_type(operand, opt->strtab), ast_print_type(pattern, opt->strtab));
    }
  }

  return ok;
}

static bool contains_typeparam(ast_t* ast);

typedef matchtype_t (*match_fn_t)(ast_t* operand, ast_t* pattern,
  pass_opt_t* opt);

static matchtype_t is_x_match_x_quiet(ast_t* operand, ast_t* pattern,
  pass_opt_t* opt)
{
  return is_x_match_x(operand, pattern, NULL, false, opt);
}

// Replaces each leaf of `type` that can't match the empty interface `top`,
// such as a \nosupertype\ class, a struct or a bare type, with a copy of
// `top`. A leaf is an element that isn't a tuple or a union, reached through
// tuples and unions. This is the design's `_` substitution for an empty
// interface (Union-member coverage): every element of a tuple that `top`
// holds matches `top`, so a leaf replaced by `top` instead of `_` gives the
// same overlap with `top`.
static void replace_unmatchable_leaves(ast_t* type, ast_t* top, pass_opt_t* opt)
{
  ast_t* child = ast_child(type);

  while(child != NULL)
  {
    ast_t* next = ast_sibling(child);

    switch(ast_id(child))
    {
      case TK_TUPLETYPE:
      case TK_UNIONTYPE:
        replace_unmatchable_leaves(child, top, opt);
        break;

      case TK_DONTCARETYPE:
        break;

      default:
        if(is_x_match_x(child, top, NULL, false, opt) == MATCHTYPE_REJECT)
          ast_replace(&child, ast_dup(top));
        break;
    }

    child = next;
  }
}

// Whether `type` is an empty interface, a union or tuple that may hold one
// among its members or elements, an intersection whose members all may be
// one, or an arrow whose right side may be one. A type alias or a type
// parameter may be one.
static bool may_hold_top_type(ast_t* type, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_TUPLETYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(may_hold_top_type(child, opt))
          return true;
      }

      return false;

    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(!may_hold_top_type(child, opt))
          return false;
      }

      return true;

    case TK_ARROW:
      return may_hold_top_type(ast_childidx(type, 1), opt);

    case TK_TYPEALIASREF:
    case TK_TYPEPARAMREF:
      return true;

    default: {}
  }

  return is_top_type(type, true, opt);
}

// Returns true only when every value of `operand` that matches `member` also
// matches `coverer`, ignoring capabilities as a runtime type check does.
//
// That holds when every runtime type that matches `operand` matches `coverer`,
// or when every runtime type that matches `member` matches `coverer`. A
// runtime match on a tuple taken out of an empty interface checks it element
// by element, so a value can match the leading elements of a tuple `member`
// whose later leaf can't match the interface, and the design reads that leaf
// as `_`. For a tuple or union `member`, the second check is therefore made
// only when `operand` can't hold an empty interface (see may_hold_top_type).
// When `operand` is an empty interface, each leaf of `member` that can't
// match it is replaced by `operand` first (see replace_unmatchable_leaves),
// and the result must be within both `operand` and `coverer`. Otherwise the
// check fails. Splitting a union operand (see match_union_pattern) then checks
// an empty interface member on its own, but one inside a tuple isn't split
// out.
//
// With capabilities ignored, a type parameter as a supertype is compared with
// its constraint, and a type within the constraint need not be within every
// type the parameter can be bound to. A `this` viewpoint is matched by its
// upper bound in the same way. So no check here that ignores capabilities has
// a coverer with a type parameter or a `this` viewpoint as its supertype. A
// viewpoint on an empty-interface `operand` changes only its capability, so a
// check against `operand` stays exact. A `member` with a type parameter can be
// bound to a union or a tuple, so it is checked as one would be, except that
// with an empty-interface `operand` it doesn't count as covered.
static bool covers(ast_t* operand, ast_t* member, ast_t* coverer,
  pass_opt_t* opt)
{
  if(is_subtype(operand, coverer, NULL, opt))
    return true;

  if(contains_typeparam(coverer) || type_contains_thistype(coverer))
    return false;

  if(is_subtype_ignore_cap(operand, coverer, NULL, opt))
    return true;

  ast_t* shape = member;

  if(ast_id(member) == TK_TYPEALIASREF)
  {
    shape = typealias_unfold(member);

    if(shape == NULL)
      return false;
  }

  bool ok;
  bool shaped = (ast_id(shape) == TK_TUPLETYPE) ||
    (ast_id(shape) == TK_UNIONTYPE);
  bool generic = contains_typeparam(shape);

  if((!shaped && !generic) || !may_hold_top_type(operand, opt))
  {
    ok = is_subtype_ignore_cap(shape, coverer, NULL, opt);
  } else if(!generic && is_top_type(operand, true, opt)) {
    ast_t* overlap = ast_dup(shape);
    replace_unmatchable_leaves(overlap, operand, opt);
    ok = is_subtype_ignore_cap(overlap, operand, NULL, opt) &&
      is_subtype_ignore_cap(overlap, coverer, NULL, opt);
    ast_free_unattached(overlap);
  } else {
    ok = false;
  }

  if(shape != member)
    ast_free_unattached(shape);

  return ok;
}

// The result of matching `operand` against the member at `index` of a union
// pattern. With `results`, each member is matched once: an entry below 0 isn't
// known yet.
static matchtype_t member_result(int* results, size_t index, ast_t* operand,
  ast_t* member, match_fn_t match, pass_opt_t* opt)
{
  if(results == NULL)
    return match(operand, member, opt);

  if(results[index] < 0)
    results[index] = (int)match(operand, member, opt);

  return (matchtype_t)results[index];
}

// Whether another member of the union `pattern` covers `member` for `operand`:
// `operand` matches that member under `match`, and that member covers `member`
// (see covers). A value bound through the union then holds what the covering
// member allows, and a later match on it checks every member of the union, the
// covering one included. `results` is NULL or as member_result takes it.
static bool union_member_covered(ast_t* operand, ast_t* pattern,
  ast_t* member, match_fn_t match, int* results, pass_opt_t* opt)
{
  size_t i = 0;

  for(ast_t* coverer = ast_child(pattern); coverer != NULL;
    coverer = ast_sibling(coverer), i++)
  {
    if((member_result(results, i, operand, coverer, match, opt) ==
      MATCHTYPE_ACCEPT) && covers(operand, member, coverer, opt))
      return true;
  }

  return false;
}

// Whether a capability denial on `member` of the union `pattern` doesn't
// count, because another member covers it.
static bool deny_is_covered(matchtype_t r, ast_t* operand, ast_t* pattern,
  ast_t* member, match_fn_t match, int* results, pass_opt_t* opt)
{
  return (r == MATCHTYPE_DENY_CAP) &&
    union_member_covered(operand, pattern, member, match, results, opt);
}

// Whether the pairwise alias check on the references taken out of the empty
// interface `operand` skips `member` of the union `type`. It skips a tuple
// member when `operand` is a subtype of a member that isn't a tuple: every
// value then binds through that member, and code that later takes a tuple out
// of the binding is checked again.
static bool is_omitted_tuple_member(ast_t* operand, ast_t* type,
  ast_t* member, pass_opt_t* opt)
{
  if((ast_id(type) != TK_UNIONTYPE) || (ast_id(member) != TK_TUPLETYPE))
    return false;

  for(ast_t* coverer = ast_child(type); coverer != NULL;
    coverer = ast_sibling(coverer))
  {
    if((ast_id(coverer) != TK_TUPLETYPE) &&
      is_subtype(operand, coverer, NULL, opt))
      return true;
  }

  return false;
}

// The first element of the tuple `type`, searching nested tuples, that is a
// type alias or, unless `alias_only`, a union; NULL if there is none.
static ast_t* first_element_to_split(ast_t* type, bool alias_only)
{
  for(ast_t* elem = ast_child(type); elem != NULL; elem = ast_sibling(elem))
  {
    switch(ast_id(elem))
    {
      case TK_UNIONTYPE:
        if(!alias_only)
          return elem;
        break;

      case TK_TYPEALIASREF:
        return elem;

      case TK_TUPLETYPE:
      {
        ast_t* found = first_element_to_split(elem, alias_only);

        if(found != NULL)
          return found;
        break;
      }

      default: {}
    }
  }

  return NULL;
}

// Whether match_union_alternatives can split or unfold `operand`: a union, a
// type alias, or a tuple with such an element.
static bool has_alternatives(ast_t* operand)
{
  switch(ast_id(operand))
  {
    case TK_UNIONTYPE:
    case TK_TYPEALIASREF:
      return true;

    case TK_TUPLETYPE:
      return first_element_to_split(operand, false) != NULL;

    default: {}
  }

  return false;
}

// Matches `operand` against each member of the union `pattern`. A capability
// denial on a member that another member covers doesn't count.
static matchtype_t match_union_members(ast_t* operand, ast_t* pattern,
  match_fn_t match, pass_opt_t* opt)
{
  size_t count = ast_childcount(pattern);
  int* results = (int*)ponyint_pool_alloc_size(count * sizeof(int));

  for(size_t i = 0; i < count; i++)
    results[i] = -1;

  matchtype_t ok = MATCHTYPE_REJECT;
  size_t i = 0;

  for(ast_t* child = ast_child(pattern);
    child != NULL;
    child = ast_sibling(child), i++)
  {
    matchtype_t r = member_result(results, i, operand, child, match, opt);

    if(deny_is_covered(r, operand, pattern, child, match, results, opt))
      r = MATCHTYPE_REJECT;

    if((r == MATCHTYPE_DENY_CAP) || (r == MATCHTYPE_DENY_NODESC))
    {
      ok = r;
      break;
    }

    if(r == MATCHTYPE_ACCEPT)
      ok = MATCHTYPE_ACCEPT;
  }

  ponyint_pool_free_size(count * sizeof(int), results);
  return ok;
}

// A tuple of many element unions has as many alternatives as the product of
// their sizes, and nested type aliases can unfold to a tuple of exponential
// size. Past this many alternatives and unfolded aliases together, the denial
// for the whole operand stands.
#define MAX_OPERAND_SPLIT_STEPS 256

// Matches each type that a value of `operand` can have against the union
// `pattern`, splitting unions, unfolding type aliases and distributing tuples
// over the unions in their elements: ((A | B), C) gives (A, C) and (B, C). The
// first denial ends the walk and is the result. Otherwise, an acceptance from
// any alternative accepts.
// `budget` counts down the alternatives left to match and the aliases left to
// unfold. If `denied` is not NULL and points to NULL, it gets a copy of the
// alternative that was denied.
static matchtype_t match_union_alternatives(ast_t* operand, ast_t* pattern,
  match_fn_t match, size_t* budget, ast_t** denied, pass_opt_t* opt)
{
  switch(ast_id(operand))
  {
    case TK_UNIONTYPE:
    {
      matchtype_t ok = MATCHTYPE_REJECT;

      for(ast_t* m = ast_child(operand); m != NULL; m = ast_sibling(m))
      {
        matchtype_t r = match_union_alternatives(m, pattern, match, budget,
          denied, opt);

        if((r == MATCHTYPE_DENY_CAP) || (r == MATCHTYPE_DENY_NODESC))
          return r;

        if(r == MATCHTYPE_ACCEPT)
          ok = MATCHTYPE_ACCEPT;
      }

      return ok;
    }

    case TK_TYPEALIASREF:
    {
      if(*budget == 0)
        return MATCHTYPE_DENY_CAP;

      (*budget)--;
      ast_t* unfolded = typealias_unfold(operand);

      if(unfolded == NULL)
        return MATCHTYPE_DENY_CAP;

      matchtype_t r = match_union_alternatives(unfolded, pattern, match,
        budget, denied, opt);
      ast_free_unattached(unfolded);
      return r;
    }

    case TK_TUPLETYPE:
    {
      ast_t* elem = first_element_to_split(operand, false);

      if(elem == NULL)
        break;

      ast_t* copy = ast_dup(operand);
      matchtype_t ok = MATCHTYPE_REJECT;

      if(first_element_to_split(operand, true) != NULL)
      {
        // Unfold every alias element before splitting any union, so that each
        // alias element is unfolded once and not once per alternative.
        ast_t* slot;

        while((slot = first_element_to_split(copy, true)) != NULL)
        {
          ast_t* unfolded = NULL;

          if(*budget > 0)
          {
            (*budget)--;
            unfolded = typealias_unfold(slot);
          }

          if(unfolded == NULL)
          {
            ast_free_unattached(copy);
            return MATCHTYPE_DENY_CAP;
          }

          ast_replace(&slot, unfolded);
        }

        ok = match_union_alternatives(copy, pattern, match, budget, denied,
          opt);
      } else {
        // The copy has the same shape, so its first element to split is the
        // one to replace.
        ast_t* slot = first_element_to_split(copy, false);

        for(ast_t* m = ast_child(elem); m != NULL; m = ast_sibling(m))
        {
          ast_replace(&slot, m);
          matchtype_t r = match_union_alternatives(copy, pattern, match,
            budget, denied, opt);

          if((r == MATCHTYPE_DENY_CAP) || (r == MATCHTYPE_DENY_NODESC))
          {
            ok = r;
            break;
          }

          if(r == MATCHTYPE_ACCEPT)
            ok = MATCHTYPE_ACCEPT;
        }
      }

      ast_free_unattached(copy);
      return ok;
    }

    default: {}
  }

  if(*budget == 0)
    return MATCHTYPE_DENY_CAP;

  (*budget)--;
  matchtype_t r = match_union_members(operand, pattern, match, opt);

  if(((r == MATCHTYPE_DENY_CAP) || (r == MATCHTYPE_DENY_NODESC)) &&
    (denied != NULL) && (*denied == NULL))
    *denied = ast_dup(operand);

  return r;
}

static __pony_thread_local bool in_extractable = false;

// Defaults to false so non-tuple matches keep using TK_EPHEMERAL (see #7012).
// When true, trait and interface capability checks use operand ephemerality.
static __pony_thread_local bool check_operand_eph = false;

// A result of match_union_pattern. The operand is a copy, compared with
// type_same_tree. A pattern in the tree of the outermost match's pattern is
// compared as that node, because that tree can be large and each alternative
// of a split operand is matched against it. Any other pattern is a copy,
// compared with type_same_tree. A key for a lookup holds the call's own nodes
// in place of the copies.
typedef struct union_memo_entry_t
{
  ast_t* operand;
  ast_t* pattern_node;
  ast_t* pattern_copy;
  size_t hash;
  int mode;
  matchtype_t result;
} union_memo_entry_t;

static size_t union_memo_hash(union_memo_entry_t* e)
{
  return e->hash;
}

static bool union_memo_cmp(union_memo_entry_t* a, union_memo_entry_t* b)
{
  if((a->hash != b->hash) || (a->mode != b->mode) ||
    (a->pattern_node != b->pattern_node))
    return false;

  if((a->pattern_node == NULL) &&
    !type_same_tree(a->pattern_copy, b->pattern_copy))
    return false;

  return type_same_tree(a->operand, b->operand);
}

static void union_memo_free(union_memo_entry_t* e)
{
  ast_free(e->operand);

  if(e->pattern_copy != NULL)
    ast_free(e->pattern_copy);

  POOL_FREE(union_memo_entry_t, e);
}

DECLARE_HASHMAP(union_memo, union_memo_t, union_memo_entry_t);
DEFINE_HASHMAP(union_memo, union_memo_t, union_memo_entry_t,
  union_memo_hash, union_memo_cmp, union_memo_free);

#define UNION_MEMO_EXTRACTABLE 1
#define UNION_MEMO_IN_EXTRACTABLE 2
#define UNION_MEMO_OPERAND_EPH 4

// The outermost union-pattern match in progress on this thread. Its results
// are kept until it ends: the alternatives of a split operand share most of
// their elements, and the matcher matches those elements against each nested
// union pattern, at each level of the pattern. union_memo_root is the match's
// pattern, or NULL when no match is in progress. union_memo holds the recorded
// results, or NULL before the first is recorded.
static __pony_thread_local ast_t* union_memo_root = NULL;
static __pony_thread_local union_memo_t* union_memo = NULL;

static __pony_thread_local size_t union_match_count = 0;

#ifndef PONY_NDEBUG
static __pony_thread_local bool union_memo_checking = false;
#endif

// Starts a scope for union-pattern results unless one is in progress. Returns
// whether this call started it.
static bool union_memo_begin(ast_t* pattern)
{
  if(union_memo_root != NULL)
    return false;

  union_memo_root = pattern;
  return true;
}

static void union_memo_end(bool owner)
{
  if(!owner)
    return;

  if(union_memo != NULL)
  {
    union_memo_destroy(union_memo);
    POOL_FREE(union_memo_t, union_memo);
    union_memo = NULL;
  }

  union_memo_root = NULL;
}

// Whether `pattern` is in the tree of the scope's root pattern. The code that
// started the scope holds the root until the scope ends, and the matcher
// doesn't change a pattern, so a node of that tree is the same type for the
// whole scope. A node outside it, such as an unfolded alias, can be freed
// during the scope and its memory used for another node.
static bool in_union_memo_root(ast_t* pattern)
{
  for(ast_t* p = pattern; p != NULL; p = ast_parent(p))
  {
    if(p == union_memo_root)
      return true;
  }

  return false;
}

static matchtype_t match_union_pattern_impl(ast_t* operand, ast_t* pattern,
  match_fn_t match, ast_t** denied, pass_opt_t* opt);

// Matches `operand` against the union `pattern`. A member can cover another
// for some types the operand can have and not for others, so when a member is
// denied for the whole operand, each of those types is matched on its own.
// `denied` is as match_union_alternatives takes it.
static matchtype_t match_union_pattern(ast_t* operand, ast_t* pattern,
  match_fn_t match, ast_t** denied, pass_opt_t* opt)
{
  bool owner = union_memo_begin(pattern);

  // Within a scope, only the match that starts it uses the root pattern, so a
  // result for that pattern would never be reused. The error report needs the
  // denied alternative, which isn't recorded.
  if((pattern == union_memo_root) || (denied != NULL))
  {
    matchtype_t ok = match_union_pattern_impl(operand, pattern, match, denied,
      opt);
    union_memo_end(owner);
    return ok;
  }

  // A scope starts with its root pattern, so this call doesn't end it.
  pony_assert(!owner);

  bool in_root = in_union_memo_root(pattern);

  // A recorded result must be what match_union_pattern_impl would compute
  // again. The key holds each input that can differ between two calls in one
  // scope: the operand, the pattern, the match function and the matcher's
  // per-thread flags. Other state that the computation reads, such as
  // opt->check.frame, is the same for the whole scope. An input that can
  // change within a scope must be added to the key.
  pony_assert((match == is_extractable) || (match == is_x_match_x_quiet));
  union_memo_entry_t key;
  key.operand = operand;
  key.pattern_node = in_root ? pattern : NULL;
  key.pattern_copy = in_root ? NULL : pattern;
  key.mode = ((match == is_extractable) ? UNION_MEMO_EXTRACTABLE : 0) |
    (in_extractable ? UNION_MEMO_IN_EXTRACTABLE : 0) |
    (check_operand_eph ? UNION_MEMO_OPERAND_EPH : 0);
  key.hash = (type_tree_hash(operand) * 31) +
    (in_root ? ponyint_hash_ptr(pattern) : type_tree_hash(pattern)) +
    (size_t)key.mode;

  union_memo_entry_t* e = NULL;

  if(union_memo != NULL)
  {
    size_t index = HASHMAP_UNKNOWN;
    e = union_memo_get(union_memo, &key, &index);
  }

  if(e != NULL)
  {
    matchtype_t recorded = e->result;

#ifndef PONY_NDEBUG
    // Compute the result again to find an input missing from the key. Results
    // for nested union patterns are reused inside this computation without a
    // check, so each check costs about one computation. It finds a missing
    // input only where the input changes this call's result outside its
    // nested union patterns. Its matches don't add to union_match_count.
    if(!union_memo_checking)
    {
      size_t count = union_match_count;
      union_memo_checking = true;
      matchtype_t fresh = match_union_pattern_impl(operand, pattern, match,
        NULL, opt);
      union_memo_checking = false;
      union_match_count = count;
      pony_assert(fresh == recorded);
    }
#endif

    return recorded;
  }

  matchtype_t ok = match_union_pattern_impl(operand, pattern, match, NULL, opt);

  if(union_memo == NULL)
  {
    union_memo = POOL_ALLOC(union_memo_t);
    union_memo_init(union_memo, 8);
  }

  e = POOL_ALLOC(union_memo_entry_t);
  e->operand = ast_dup(operand);
  e->pattern_node = key.pattern_node;
  e->pattern_copy = in_root ? NULL : ast_dup(pattern);
  e->hash = key.hash;
  e->mode = key.mode;
  e->result = ok;
  union_memo_put(union_memo, e);
  return ok;
}

size_t matchtype_union_match_count(void)
{
  return union_match_count;
}

static matchtype_t match_union_pattern_impl(ast_t* operand, ast_t* pattern,
  match_fn_t match, ast_t** denied, pass_opt_t* opt)
{
  union_match_count++;
  matchtype_t ok = match_union_members(operand, pattern, match, opt);

  // A type parameter can be bound to a union, which code generation splits
  // into alternatives that the generic operand doesn't contain, and past
  // MAX_OPERAND_SPLIT_STEPS that split is denied. gen_match in genmatch.c
  // runs this check again on the reified types and drops a case whose result
  // isn't MATCHTYPE_ACCEPT, so the result there must not be worse than here,
  // and an operand with a type parameter isn't split.
  if((ok != MATCHTYPE_DENY_CAP) || !has_alternatives(operand) ||
    contains_typeparam(operand))
    return ok;

  size_t budget = MAX_OPERAND_SPLIT_STEPS;
  return match_union_alternatives(operand, pattern, match, &budget, denied,
    opt);
}

static matchtype_t is_x_match_union(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  // The error report below matches the members again, in the same scope, so
  // it reuses the results of this match.
  bool owner = union_memo_begin(pattern);
  ast_t* denied = NULL;
  matchtype_t ok = match_union_pattern(operand, pattern, is_x_match_x_quiet,
    (errorf != NULL) ? &denied : NULL, opt);

  if((ok != MATCHTYPE_ACCEPT) && (errorf != NULL))
  {
    if((ok == MATCHTYPE_DENY_CAP) || (ok == MATCHTYPE_DENY_NODESC))
      report_reject = false;

    // When the split found a denied alternative, report the members that fail
    // for that alternative, not for the whole operand.
    ast_t* blamed = (denied != NULL) ? denied : operand;

    for(ast_t* child = ast_child(pattern);
      child != NULL;
      child = ast_sibling(child))
    {
      matchtype_t r = is_x_match_x(blamed, child, NULL, false, opt);

      if(!deny_is_covered(r, blamed, pattern, child, is_x_match_x_quiet, NULL,
        opt))
        is_x_match_x(blamed, child, errorf, report_reject, opt);
    }

    if(ok == MATCHTYPE_DENY_CAP)
    {
      ast_error_frame(errorf, pattern,
        "matching %s with %s could violate capabilities",
        ast_print_type(operand, opt->strtab), ast_print_type(pattern, opt->strtab));
    } else if(ok == MATCHTYPE_DENY_NODESC) {
      ast_error_frame(errorf, pattern,
        "matching %s with %s is not possible, since a struct lacks a type descriptor",
        ast_print_type(operand, opt->strtab), ast_print_type(pattern, opt->strtab));
    } else if(report_reject) {
      ast_error_frame(errorf, pattern, "%s cannot match any element of %s",
        ast_print_type(operand, opt->strtab), ast_print_type(pattern, opt->strtab));
    }
  }

  if(denied != NULL)
    ast_free_unattached(denied);

  union_memo_end(owner);
  return ok;
}

static matchtype_t is_x_match_isect(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  matchtype_t ok = MATCHTYPE_ACCEPT;

  for(ast_t* child = ast_child(pattern);
    child != NULL;
    child = ast_sibling(child))
  {
    switch(is_x_match_x(operand, child, NULL, false, opt))
    {
      case MATCHTYPE_ACCEPT:
        break;

      case MATCHTYPE_REJECT:
        // If any type in the pattern isect rejects a match, the entire pattern
        // isect rejects a match.
        ok = MATCHTYPE_REJECT;
        break;

      case MATCHTYPE_DENY_CAP:
        // If any type in the pattern isect denies a match, the entire pattern
        // isect denies a match.
        ok = MATCHTYPE_DENY_CAP;
        break;

      case MATCHTYPE_DENY_NODESC:
        ok = MATCHTYPE_DENY_NODESC;
        break;
    }

    if((ok == MATCHTYPE_DENY_CAP) || (ok == MATCHTYPE_DENY_NODESC))
      break;
  }

  if((ok != MATCHTYPE_ACCEPT) && (errorf != NULL))
  {
    if((ok == MATCHTYPE_DENY_CAP) || (ok == MATCHTYPE_DENY_NODESC))
      report_reject = false;

    for(ast_t* child = ast_child(pattern);
      child != NULL;
      child = ast_sibling(child))
    {
      is_x_match_x(operand, child, errorf, report_reject, opt);
    }

    if(ok == MATCHTYPE_DENY_CAP)
    {
      ast_error_frame(errorf, pattern,
        "matching %s with %s could violate capabilities",
        ast_print_type(operand, opt->strtab), ast_print_type(pattern, opt->strtab));
    } else if(ok == MATCHTYPE_DENY_NODESC) {
      ast_error_frame(errorf, pattern,
        "matching %s with %s is not possible, since a struct lacks a type descriptor",
        ast_print_type(operand, opt->strtab), ast_print_type(pattern, opt->strtab));
    } else if(report_reject) {
      ast_error_frame(errorf, pattern, "%s cannot match every element of %s",
        ast_print_type(operand, opt->strtab), ast_print_type(pattern, opt->strtab));
    }
  }

  return ok;
}

static matchtype_t is_tuple_match_tuple(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  // Must be a pairwise match.
  if(ast_childcount(operand) != ast_childcount(pattern))
  {
    if((errorf != NULL) && report_reject)
    {
      ast_error_frame(errorf, pattern,
        "%s cannot match %s: they have a different number of elements",
        ast_print_type(operand, opt->strtab), ast_print_type(pattern, opt->strtab));
    }

    return MATCHTYPE_REJECT;
  }

  ast_t* operand_child = ast_child(operand);
  ast_t* pattern_child = ast_child(pattern);
  matchtype_t ok = MATCHTYPE_ACCEPT;

  while(operand_child != NULL)
  {
    switch(is_x_match_x(operand_child, pattern_child, NULL, false, opt))
    {
      case MATCHTYPE_ACCEPT:
        break;

      case MATCHTYPE_REJECT:
        ok = MATCHTYPE_REJECT;
        break;

      case MATCHTYPE_DENY_CAP:
        ok = MATCHTYPE_DENY_CAP;
        break;

      case MATCHTYPE_DENY_NODESC:
        ok = MATCHTYPE_DENY_NODESC;
        break;
    }

    if(ok != MATCHTYPE_ACCEPT)
      break;

    operand_child = ast_sibling(operand_child);
    pattern_child = ast_sibling(pattern_child);
  }

  if((ok != MATCHTYPE_ACCEPT) && (errorf != NULL))
  {
    if((ok == MATCHTYPE_DENY_CAP) || (ok == MATCHTYPE_DENY_NODESC))
      report_reject = false;

    operand_child = ast_child(operand);
    pattern_child = ast_child(pattern);

    while(operand_child != NULL)
    {
      is_x_match_x(operand_child, pattern_child, errorf, report_reject, opt);

      operand_child = ast_sibling(operand_child);
      pattern_child = ast_sibling(pattern_child);
    }

    if(ok == MATCHTYPE_DENY_CAP)
    {
      ast_error_frame(errorf, pattern,
        "matching %s with %s could violate capabilities",
        ast_print_type(operand, opt->strtab), ast_print_type(pattern, opt->strtab));
    } else if(ok == MATCHTYPE_DENY_NODESC) {
      ast_error_frame(errorf, pattern,
        "matching %s with %s is not possible, since a struct lacks a type descriptor",
        ast_print_type(operand, opt->strtab), ast_print_type(pattern, opt->strtab));
    } else if(report_reject) {
      ast_error_frame(errorf, pattern, "%s cannot pairwise match %s",
        ast_print_type(operand, opt->strtab), ast_print_type(pattern, opt->strtab));
    }
  }

  return ok;
}

// Whether the capability of `type`, after resolving `!`, can be tag.
static bool cap_can_be_tag(ast_t* type)
{
  token_id cap = type_cap(type);
  token_id eph = type_eph(type);
  cap_aliasing(&cap, &eph);

  token_id members[6];
  int count = cap_set_members(cap, members);

  for(int i = 0; i < count; i++)
  {
    if(members[i] == TK_TAG)
      return true;
  }

  return false;
}

// Capabilities of a fully instantiated leaf type, after resolving `!` and
// stripping `^`. Returns false if they can't be listed.
static bool leaf_caps(ast_t* type, token_id* caps, int* count, pass_opt_t* opt)
{
  token_id ephs[CAP_SPLIT_MAX];
  *count = 0;

  if(!viewpoint_possible_caps(type, caps, ephs, count, opt))
    return false;

  for(int i = 0; i < *count; i++)
    cap_aliasing(&caps[i], &ephs[i]);

  return true;
}

static ast_t* find_cap_set_typeparam(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_TYPEPARAMREF:
    {
      switch(type_start_cap(type))
      {
        case TK_CAP_SEND:
        case TK_CAP_SHARE:
        case TK_CAP_READ:
        case TK_CAP_ALIAS:
        case TK_CAP_ANY:
          return type;

        default:
          return NULL;
      }
    }

    case TK_NOMINAL:
      // Type arguments don't change the nominal's own capability.
      return NULL;

    default:
      break;
  }

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    ast_t* found = find_cap_set_typeparam(child);

    if(found != NULL)
      return found;
  }

  return NULL;
}

// `pair` is the two-element tuple type (a, b).
static bool pair_alias_compat(ast_t* pair, pass_opt_t* opt)
{
  ast_t* typeparam = find_cap_set_typeparam(pair);
  ast_t* split = NULL;

  if(typeparam != NULL)
    split = viewpoint_reifytypeparam(pair, typeparam, opt);
  else if(type_contains_thistype(pair))
    split = viewpoint_reifythis(pair, opt);

  if(split != NULL)
  {
    bool ok = true;

    for(ast_t* inst = ast_child(split); ok && (inst != NULL);
      inst = ast_sibling(inst))
      ok = pair_alias_compat(inst, opt);

    ast_free_unattached(split);
    return ok;
  }

  token_id a_caps[CAP_SPLIT_MAX];
  token_id b_caps[CAP_SPLIT_MAX];
  int a_count;
  int b_count;

  // A capability that can't be listed is treated as incompatible.
  if(!leaf_caps(ast_child(pair), a_caps, &a_count, opt) ||
    !leaf_caps(ast_childidx(pair, 1), b_caps, &b_count, opt))
    return false;

  for(int i = 0; i < a_count; i++)
  {
    for(int j = 0; j < b_count; j++)
    {
      if(!is_cap_alias_compat_cap(a_caps[i], b_caps[j]))
        return false;
    }
  }

  return true;
}

bool is_alias_compat_type(ast_t* a, ast_t* b, pass_opt_t* opt)
{
  // Copies, so that a type with no parent isn't adopted and freed here.
  ast_t* pair = ast_from(a, TK_TUPLETYPE);
  ast_append(pair, ast_dup(a));
  ast_append(pair, ast_dup(b));
  bool ok = pair_alias_compat(pair, opt);
  ast_free_unattached(pair);
  return ok;
}

// #send and #any contain iso or trn, but they also contain tag, so
// cap_can_be_tag rejects them before the caller reaches this check. Check the
// raw capability without resolving `!`: is_trait_match_trait treats trn! as
// ephemeral, so trn! still needs pairwise alias checking here.
static bool cap_is_unique(ast_t* type)
{
  switch(type_cap(type))
  {
    case TK_ISO:
    case TK_TRN:
      return true;

    default:
      return false;
  }
}

// Whether every reference that `a` holds can alias every reference that `b`
// holds, when both are taken out of the empty interface `operand`. A tuple
// holds each of its elements, and a union one of its members, so each is
// compared part by part; a union's tuple members are left out when
// is_omitted_tuple_member returns true. An untyped `_` holds nothing. On
// failure, sets `bad_a` and `bad_b` to the first two parts that can't alias.
static bool parts_alias_compat(ast_t* operand, ast_t* a, ast_t* b,
  ast_t** bad_a, ast_t** bad_b, pass_opt_t* opt)
{
  switch(ast_id(a))
  {
    case TK_DONTCARETYPE:
      return true;

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(a);

      if(unfolded == NULL)
        break;

      bool ok = parts_alias_compat(operand, unfolded, b, bad_a, bad_b, opt);

      // A failing part inside the unfolded copy is freed below, so report
      // the alias instead.
      if(!ok)
        *bad_a = a;

      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_TUPLETYPE:
    case TK_UNIONTYPE:
    {
      for(ast_t* c = ast_child(a); c != NULL; c = ast_sibling(c))
      {
        if(is_omitted_tuple_member(operand, a, c, opt))
          continue;

        if(!parts_alias_compat(operand, c, b, bad_a, bad_b, opt))
          return false;
      }

      return true;
    }

    default:
      break;
  }

  switch(ast_id(b))
  {
    case TK_DONTCARETYPE:
      return true;

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(b);

      if(unfolded == NULL)
        break;

      bool ok = parts_alias_compat(operand, a, unfolded, bad_a, bad_b, opt);

      if(!ok)
        *bad_b = b;

      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_TUPLETYPE:
    case TK_UNIONTYPE:
    {
      for(ast_t* c = ast_child(b); c != NULL; c = ast_sibling(c))
      {
        if(is_omitted_tuple_member(operand, b, c, opt))
          continue;

        if(!parts_alias_compat(operand, a, c, bad_a, bad_b, opt))
          return false;
      }

      return true;
    }

    default:
      break;
  }

  if(is_alias_compat_type(a, b, opt))
    return true;

  *bad_a = a;
  *bad_b = b;
  return false;
}

// Whether the references that one value of `type` holds at once can alias one
// another: the elements of a tuple, at every nesting depth. A union holds one
// member at a time, so its members aren't compared with each other.
static bool parts_self_compat(ast_t* operand, ast_t* type, ast_t** bad_a,
  ast_t** bad_b, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_TUPLETYPE:
      for(ast_t* a = ast_child(type); a != NULL; a = ast_sibling(a))
      {
        if(!parts_self_compat(operand, a, bad_a, bad_b, opt))
          return false;

        for(ast_t* b = ast_sibling(a); b != NULL; b = ast_sibling(b))
        {
          if(!parts_alias_compat(operand, a, b, bad_a, bad_b, opt))
            return false;
        }
      }

      return true;

    case TK_UNIONTYPE:
    {
      for(ast_t* m = ast_child(type); m != NULL; m = ast_sibling(m))
      {
        if(is_omitted_tuple_member(operand, type, m, opt))
          continue;

        if(!parts_self_compat(operand, m, bad_a, bad_b, opt))
          return false;
      }

      return true;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return true;

      bool ok = parts_self_compat(operand, unfolded, bad_a, bad_b, opt);

      if(!ok)
      {
        *bad_a = type;
        *bad_b = type;
      }

      ast_free_unattached(unfolded);
      return ok;
    }

    default:
      return true;
  }
}

// Two elements of a tuple held as iso or trn can be the same object, so every
// two references that a pattern takes out of the tuple must be able to refer
// to one object.
static bool tuple_leaves_alias_compat(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, pass_opt_t* opt)
{
  ast_t* bad_a = NULL;
  ast_t* bad_b = NULL;

  if(parts_self_compat(operand, pattern, &bad_a, &bad_b, opt))
    return true;

  if(errorf != NULL)
  {
    ast_error_frame(errorf, pattern,
      "%s can't be matched against %s: two elements of a tuple held as %s can "
      "be the same object, and %s and %s can't refer to the same object",
      ast_print_type(operand, opt->strtab),
      ast_print_type(pattern, opt->strtab),
      ast_print_type(operand, opt->strtab),
      ast_print_type(bad_a, opt->strtab), ast_print_type(bad_b, opt->strtab));
  }

  return false;
}

static matchtype_t is_nominal_match_tuple(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  if(!is_top_type(operand, true, opt))
  {
    if((errorf != NULL) && report_reject)
    {
      ast_t* operand_def = (ast_t*)ast_data(operand);

      ast_error_frame(errorf, pattern,
        "%s cannot match %s: the pattern type is a tuple",
        ast_print_type(operand, opt->strtab), ast_print_type(pattern, opt->strtab));
      ast_error_frame(errorf, operand_def, "this might be possible if the "
        "match type were an empty interface, such as the Any type");
    }

    return MATCHTYPE_REJECT;
  }

  // A capability or descriptor denial must beat a rejecting element (such as a
  // \nosupertype\ class): in a union operand like (Any box | (Foo ref, NoSup)),
  // returning MATCHTYPE_REJECT would let the tuple member accept the whole
  // match, and codegen evaluates elements left to right — running earlier
  // elements against the top-type member before the rejecting element fails at
  // runtime.
  matchtype_t deny = MATCHTYPE_ACCEPT;
  ast_t* deny_child = NULL;
  ast_t* reject_child = NULL;

  for(ast_t* child = ast_child(pattern); child != NULL;
    child = ast_sibling(child))
  {
    matchtype_t r = is_x_match_x(operand, child, NULL, false, opt);

    if((r == MATCHTYPE_DENY_CAP) || (r == MATCHTYPE_DENY_NODESC))
    {
      if((deny == MATCHTYPE_ACCEPT) ||
        ((r == MATCHTYPE_DENY_NODESC) && (deny != MATCHTYPE_DENY_NODESC)))
      {
        deny = r;
        deny_child = child;
      }
    } else if((r == MATCHTYPE_REJECT) && (reject_child == NULL)) {
      reject_child = child;
    }
  }

  // Callers of is_extractable pass `_` for sibling tuple elements. When
  // matching ((U32, Any tag) | (String, (U32, NoSup iso))) against
  // (_, (_, NoSup iso)), is_extractable compares Any tag against
  // (_, NoSup iso); returning DENY_CAP below would override ACCEPT on the
  // other union member.
  if(in_extractable && (deny == MATCHTYPE_ACCEPT) &&
    (reject_child != NULL))
    return MATCHTYPE_REJECT;

  // A tag is opaque. The garbage collector keeps a tuple's elements alive
  // through a tag but traces them as opaque, so their fields aren't safe to
  // read and the elements can't be read out of the tag. This holds even when an
  // element rejects, because codegen still reads tuple elements to check them.
  // An element without a type descriptor can't match whatever the capability
  // is, so it wins.
  if((deny != MATCHTYPE_DENY_NODESC) && cap_can_be_tag(operand))
  {
    if(errorf != NULL)
    {
      ast_error_frame(errorf, pattern,
        "%s can't be matched against a tuple: its capability can be tag, and "
        "a tuple's elements can't be read through a tag",
        ast_print_type(operand, opt->strtab));
    }

    return MATCHTYPE_DENY_CAP;
  }

  if(deny != MATCHTYPE_ACCEPT)
  {
    if(errorf != NULL)
    {
      is_x_match_x(operand, deny_child, errorf, false, opt);

      if(deny == MATCHTYPE_DENY_CAP)
      {
        ast_error_frame(errorf, pattern,
          "matching %s with %s could violate capabilities",
          ast_print_type(operand, opt->strtab), ast_print_type(pattern, opt->strtab));
      } else {
        ast_error_frame(errorf, pattern,
          "matching %s with %s is not possible, since a struct lacks a type descriptor",
          ast_print_type(operand, opt->strtab), ast_print_type(pattern, opt->strtab));
      }
    }

    return deny;
  }

  // Check pairwise alias compatibility even when an element rejects: earlier
  // elements can still run against the iso/trn top type before the rejecting
  // element fails at runtime. is_extractable probes one element at a time, so
  // it skips this check.
  if(!in_extractable && cap_is_unique(operand) &&
    !tuple_leaves_alias_compat(operand, pattern, errorf, opt))
    return MATCHTYPE_DENY_CAP;

  if(reject_child != NULL)
  {
    if((errorf != NULL) && report_reject)
    {
      ast_error_frame(errorf, pattern,
        "%s cannot match %s: the element %s is not a subtype of %s",
        ast_print_type(operand, opt->strtab),
        ast_print_type(pattern, opt->strtab),
        ast_print_type(reject_child, opt->strtab),
        ast_print_type(operand, opt->strtab));
      is_x_match_x(operand, reject_child, errorf, true, opt);
    }

    return MATCHTYPE_REJECT;
  }

  return MATCHTYPE_ACCEPT;
}

static matchtype_t is_typeparam_match_typeparam(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  (void)opt;
  ast_t* operand_def = (ast_t*)ast_data(operand);
  ast_t* pattern_def = (ast_t*)ast_data(pattern);

  // Dig through defs if there are multiple layers of directly-bound
  // type params (created through the collect_type_params function).
  operand_def = typeparam_root(operand_def);
  pattern_def = typeparam_root(pattern_def);

  token_id o_cap = type_cap(operand);
  token_id o_eph = type_eph(operand);
  token_id p_cap = type_cap(pattern);
  token_id p_eph = type_eph(pattern);

  matchtype_t r = MATCHTYPE_REJECT;

  if(operand_def == pattern_def)
  {
    if(cap_series_empty(operand) && cap_series_empty(pattern))
    {
      token_id check_eph = cap_match_operand_eph(o_eph);
      r = is_cap_sub_cap_bound(o_cap, check_eph, p_cap, p_eph) ?
        MATCHTYPE_ACCEPT : MATCHTYPE_DENY_CAP;
    } else {
      // Both stand for the same type argument. For each capability it can
      // have, replay both sides' recorded changes and compare the results.
      cap_series_failure_t fail;

      if(cap_series_compare(operand, pattern, is_cap_sub_cap_bound, true,
        &fail))
      {
        r = MATCHTYPE_ACCEPT;
      } else {
        r = MATCHTYPE_DENY_CAP;

        if(errorf != NULL)
        {
          if(fail.k == TK_NONE)
            ast_error_frame(errorf, pattern,
              "matching %s with %s could violate capabilities: no type "
              "argument has both capabilities",
              ast_print_type(operand, opt->strtab),
              ast_print_type(pattern, opt->strtab));
          else
            ast_error_frame(errorf, pattern,
              "matching %s with %s could violate capabilities: when the "
              "type argument is %s, %s%s isn't a bound subcap of %s%s",
              ast_print_type(operand, opt->strtab),
              ast_print_type(pattern, opt->strtab), cap_print(fail.k),
              cap_print(fail.sub_cap), cap_print(fail.sub_eph),
              cap_print(fail.super_cap), cap_print(fail.super_eph));

          return r;
        }
      }
    }
  }

  if((r != MATCHTYPE_ACCEPT) && (errorf != NULL))
  {
    if(r == MATCHTYPE_DENY_CAP)
    {
      ast_error_frame(errorf, pattern,
        "matching %s with %s could violate capabilities: "
        "%s%s isn't a bound subcap of %s%s",
        ast_print_type(operand, opt->strtab), ast_print_type(pattern, opt->strtab),
        cap_print(o_cap), cap_print(o_eph), cap_print(p_cap),
        cap_print(p_eph));
    } else if (r == MATCHTYPE_DENY_NODESC) {
      ast_error_frame(errorf, pattern,
        "matching %s with %s is not possible, since a struct lacks a type descriptor",
        ast_print_type(operand, opt->strtab), ast_print_type(pattern, opt->strtab));
    } else if(report_reject) {
      ast_error_frame(errorf, pattern,
        "%s cannot match %s: they are different type parameters",
        ast_print_type(operand, opt->strtab), ast_print_type(pattern, opt->strtab));
    }
  }

  return r;
}

static matchtype_t is_typeparam_match_x(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  if(ast_id(pattern) == TK_TYPEPARAMREF)
  {
    matchtype_t ok = is_typeparam_match_typeparam(operand, pattern, errorf,
      false, opt);

    if(ok != MATCHTYPE_REJECT)
      return ok;
  }

  ast_t* operand_upper = typeparam_upper(operand, opt);

  // An unconstrained typeparam could match anything.
  if(operand_upper == NULL)
    return MATCHTYPE_ACCEPT;

  // Check if the constraint can match the pattern.
  matchtype_t ok = is_x_match_x(operand_upper, pattern, errorf, report_reject,
    opt);
  ast_free_unattached(operand_upper);
  return ok;
}

static bool arrow_leftmost_is_thistype(ast_t* arrow)
{
  ast_t* left = ast_child(arrow);

  while((left != NULL) && (ast_id(left) == TK_ARROW))
    left = ast_child(left);

  return (left != NULL) && (ast_id(left) == TK_THISTYPE);
}

static matchtype_t is_arrow_match_x(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  // upperbound(this->T1) match T2
  // upperbound((T1->T2)->T3) match T4
  // ---
  // (this->T1) match T2
  // ((T1->T2)->T3) match T4

  // lowerbound(T1->T2) match T3   (T1 not `this` and not an arrow)
  // ---
  // (T1->T2) match T3

  ast_t* operand_view;

  AST_GET_CHILDREN(operand, left, right);

  // An arrow with whole-type steps uses its upper bound too. Its lower bound
  // can be more than any one instantiation gives: the greatest lower bound of
  // iso and val is iso^.
  bool use_upper = arrow_leftmost_is_thistype(operand) ||
    (ast_id(left) == TK_ARROW) || !arrow_mods_empty(operand);

  if(use_upper)
    operand_view = viewpoint_upper(operand, opt);
  else
    operand_view = viewpoint_lower(operand, opt);

  if(operand_view == NULL)
  {
    if(errorf != NULL)
    {
      // Direct `this->X` always has an upper bound.
      pony_assert(ast_id(left) != TK_THISTYPE);

      ast_error_frame(errorf, pattern,
        "matching %s with %s could violate capabilities: "
        "the match type has no %s",
        ast_print_type(operand, opt->strtab),
        ast_print_type(pattern, opt->strtab),
        use_upper ? "upper bounds" : "lower bounds");
    }

    return MATCHTYPE_DENY_CAP;
  }

  matchtype_t ok = is_x_match_x(operand_view, pattern, errorf, report_reject,
    opt);
  ast_free_unattached(operand_view);
  return ok;
}

static matchtype_t is_x_match_tuple(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  switch(ast_id(operand))
  {
    case TK_UNIONTYPE:
      return is_union_match_x(operand, pattern, errorf, report_reject, opt);

    case TK_ISECTTYPE:
      return is_isect_match_x(operand, pattern, errorf, report_reject, opt);

    case TK_TUPLETYPE:
      return is_tuple_match_tuple(operand, pattern, errorf, report_reject, opt);

    case TK_NOMINAL:
      return is_nominal_match_tuple(operand, pattern, errorf, report_reject,
        opt);

    case TK_TYPEPARAMREF:
      return is_typeparam_match_x(operand, pattern, errorf, report_reject, opt);

    case TK_ARROW:
      return is_arrow_match_x(operand, pattern, errorf, report_reject, opt);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(operand);
      if(unfolded == NULL)
        return MATCHTYPE_REJECT;
      matchtype_t ok = is_x_match_tuple(unfolded, pattern, errorf,
        report_reject, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    default: {}
  }

  pony_assert(0);
  return MATCHTYPE_DENY_CAP;
}

static bool contains_typeparam_walk(ast_t* ast, alias_memo_t** visited)
{
  if(ast_id(ast) == TK_TYPEPARAMREF)
    return true;

  if(ast_id(ast) == TK_TYPEALIASREF)
  {
    // An alias body names only the alias's own type parameters, so without
    // one in the type arguments, the expanded alias has none.
    if(!type_has_typeparamref(ast_childidx(ast, 1)))
      return false;

    if(*visited == NULL)
      *visited = alias_memo_create();

    const void* known;

    if(alias_memo_get(*visited, ast, &known))
      return false;

    // The walk returns whether any reachable expansion holds a type parameter,
    // so each distinct reference needs one visit. Recording it before the
    // walk also ends the walk where a reference recurs into itself.
    alias_memo_put(*visited, ast, NULL);
    ast_t* unfolded = typealias_unfold(ast);

    if(unfolded == NULL)
      return false;

    bool r = contains_typeparam_walk(unfolded, visited);
    ast_free_unattached(unfolded);
    return r;
  }

  for(ast_t* child = ast_child(ast); child != NULL;
    child = ast_sibling(child))
  {
    if(contains_typeparam_walk(child, visited))
      return true;
  }

  return false;
}

static bool contains_typeparam(ast_t* ast)
{
  alias_memo_t* visited = NULL;
  bool r = contains_typeparam_walk(ast, &visited);

  if(visited != NULL)
    alias_memo_free(visited);

  return r;
}

// The bindings the walk has already looked through, one byte per subst
// entry: bit 1 for a walk with under_wrapper false, bit 2 for true. subst can
// share a binding between several type parameters, and walking it again finds
// nothing new, because the walk returns as soon as it finds tp_def. A walk
// with under_wrapper true finds everything one with false would, so it covers
// both.
typedef struct
{
  uint8_t* seen;
  size_t len;
} occurs_visited_t;

static bool occurs_seen(occurs_visited_t* v, size_t index, bool under_wrapper)
{
  uint8_t bit = under_wrapper ? 2 : 1;

  if((v->seen[index] & (bit | 2)) != 0)
    return true;

  v->seen[index] |= bit;
  return false;
}

static bool typeparam_occurs_in_walk(subst_t* subst, occurs_visited_t* v,
  ast_t* tp_def, ast_t* other, bool under_wrapper)
{
  if(ast_id(other) == TK_TYPEPARAMREF)
  {
    ast_t* other_def = typeparam_root((ast_t*)ast_data(other));

    if(other_def == tp_def)
      return under_wrapper;

    if(subst == NULL)
      return false;

    for(size_t i = 0; i < subst->len; i++)
    {
      if(subst->entries[i].def != other_def)
        continue;

      if(occurs_seen(v, i, under_wrapper))
        return false;

      return typeparam_occurs_in_walk(subst, v, tp_def,
        subst->entries[i].type, under_wrapper);
    }

    return false;
  }

  if(ast_id(other) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(other);
    if(unfolded == NULL)
      return false;

    bool r = typeparam_occurs_in_walk(subst, v, tp_def, unfolded,
      under_wrapper);
    if(unfolded != other)
      ast_free_unattached(unfolded);
    return r;
  }

  token_id id = ast_id(other);
  bool descend_wrapped = under_wrapper
    || (id == TK_NOMINAL) || (id == TK_TUPLETYPE) || (id == TK_ARROW);

  ast_t* child = ast_child(other);
  while(child != NULL)
  {
    if(typeparam_occurs_in_walk(subst, v, tp_def, child, descend_wrapped))
      return true;

    child = ast_sibling(child);
  }

  return false;
}

// Does the type parameter identified by tp_def appear anywhere inside
// other's structure, under a generative type constructor (a nominal,
// a tuple, or an arrow)?
//
// A pair like A vs Wrap[A] cannot unify: no substitution for A satisfies
// A = Wrap[A] without an infinite type. Direct occurrences in a union or
// intersection arm do NOT count — A vs (A | U8) is satisfied by any
// reification with U8 ⊆ A (e.g. A = (U8 | I32) makes (A | U8) = A).
// under_wrapper becomes true when the walk descends into a generative
// constructor. Canonicalizes each typeparamref def through typeparam_root
// — a raw def pointer may be one layer in a chain built by
// collect_type_params. A type parameter that subst already binds is looked
// through to its binding, so A vs Bar[B] with B bound to Bar[A] also counts.
// The lookup through bindings ends because subst never holds a cycle:
// typeargs_could_unify doesn't bind a type parameter that this walk, started
// with under_wrapper set, finds anywhere in the other side.
static bool typeparam_occurs_in(subst_t* subst, ast_t* tp_def, ast_t* other,
  bool under_wrapper)
{
  occurs_visited_t visited;
  visited.len = (subst != NULL) ? subst->len : 0;
  visited.seen = NULL;

  if(visited.len > 0)
  {
    visited.seen = (uint8_t*)ponyint_pool_alloc_size(visited.len);
    memset(visited.seen, 0, visited.len);
  }

  bool r = typeparam_occurs_in_walk(subst, &visited, tp_def, other,
    under_wrapper);

  if(visited.seen != NULL)
    ponyint_pool_free_size(visited.len, visited.seen);

  return r;
}

static bool typeargs_could_unify(subst_t* subst, ast_t* a, ast_t* b,
  pass_opt_t* opt);

// A concrete entity — class, primitive, actor, or struct — has no user-
// visible subtype other than itself: Pony has no class-extends-class
// inheritance. Two distinct concrete entities therefore share no common
// inhabitant, which lets constraints_could_overlap reject that pair
// precisely instead of over-approximating.
static bool nominal_is_concrete_entity(ast_t* nominal)
{
  if(ast_id(nominal) != TK_NOMINAL)
    return false;

  ast_t* def = (ast_t*)ast_data(nominal);
  switch(ast_id(def))
  {
    case TK_CLASS:
    case TK_PRIMITIVE:
    case TK_ACTOR:
    case TK_STRUCT:
      return true;

    default:
      return false;
  }
}

// Do two typeparam constraints share any common inhabitant? Used by the
// two-typeparam branch of typeargs_could_unify to decide whether some
// concrete reification could satisfy both constraints simultaneously.
//
//   - The subtype fast path in either direction accepts.
//   - A union on either side distributes: (X | Y) shares an inhabitant
//     with Z iff X shares one with Z or Y does.
//   - After distribution reaches two nominals, only two distinct concrete
//     entities can be proved disjoint. Any other pair — trait or
//     interface on either side, intersection constraint, type alias
//     reference, arrow, tuple, typeparamref — is over-approximated to
//     accept.
//
// Over-approximation trade-off: two disjoint traits with no common
// implementer in the program accept unconditionally. Precise trait
// inhabitation would require walking every class in the program, which is
// not cheap and not available at this pass.
static bool constraints_could_overlap(ast_t* a, ast_t* b, pass_opt_t* opt)
{
  if(is_subtype_ignore_cap(a, b, NULL, opt))
    return true;

  if(is_subtype_ignore_cap(b, a, NULL, opt))
    return true;

  if(ast_id(a) == TK_UNIONTYPE)
  {
    ast_t* arm = ast_child(a);
    while(arm != NULL)
    {
      if(constraints_could_overlap(arm, b, opt))
        return true;

      arm = ast_sibling(arm);
    }

    return false;
  }

  if(ast_id(b) == TK_UNIONTYPE)
  {
    ast_t* arm = ast_child(b);
    while(arm != NULL)
    {
      if(constraints_could_overlap(a, arm, opt))
        return true;

      arm = ast_sibling(arm);
    }

    return false;
  }

  if(nominal_is_concrete_entity(a) && nominal_is_concrete_entity(b))
    return false;

  return true;
}

static bool could_be_subtype_ignore_cap(ast_t* sub, ast_t* super,
  pass_opt_t* opt);

// Could some reification of the type parameters in the nominal type sub make
// it a subtype of super, ignoring capabilities?
//   - An interface: true. Whether sub provides it can depend on how its type
//     parameters reify.
//   - The same entity with type arguments: true if each pair of type
//     arguments could unify.
//   - A trait with type arguments: true if a trait that sub's entity
//     provides, reified with sub's type arguments, could be a subtype of it.
//   - Another entity with type arguments: false.
//   - A union needs one member that could, and an intersection needs every
//     member.
//   - A type alias is unfolded first, and a type parameter is replaced by its
//     constraint. An unconstrained type parameter: true.
// The same-entity case unifies in a fresh subst, so bindings made at other
// type-argument positions don't constrain it.
// Any other super, such as a class or trait with no type arguments, gets the
// plain subtype check.
static bool nominal_with_typeparams_could_be_subtype_impl(ast_t* sub,
  ast_t* super, pass_opt_t* opt);

// A self-referential constraint, such as X: Node[Node[X]], can make the
// same-entity case recurse through typeargs_could_unify without end, and an
// intersection of such constraints multiplies the work at each level. Past a
// fixed depth, or a fixed number of calls for one outermost query, the answer
// is true, which leaves the decision to the runtime check.
#define COULD_BE_SUBTYPE_DEPTH_LIMIT 32
#define COULD_BE_SUBTYPE_CALL_LIMIT 1024
static __pony_thread_local size_t could_be_subtype_depth = 0;
static __pony_thread_local size_t could_be_subtype_calls = 0;

static bool nominal_with_typeparams_could_be_subtype(ast_t* sub,
  ast_t* super, pass_opt_t* opt)
{
  if(could_be_subtype_depth == 0)
    could_be_subtype_calls = 0;

  if((could_be_subtype_depth >= COULD_BE_SUBTYPE_DEPTH_LIMIT) ||
    (could_be_subtype_calls >= COULD_BE_SUBTYPE_CALL_LIMIT))
    return true;

  could_be_subtype_depth++;
  could_be_subtype_calls++;
  bool r = nominal_with_typeparams_could_be_subtype_impl(sub, super, opt);
  could_be_subtype_depth--;
  return r;
}

static bool nominal_with_typeparams_could_be_subtype_impl(ast_t* sub,
  ast_t* super, pass_opt_t* opt)
{
  switch(ast_id(super))
  {
    case TK_NOMINAL:
    {
      ast_t* sub_def = (ast_t*)ast_data(sub);
      ast_t* def = (ast_t*)ast_data(super);
      ast_t* typeargs = ast_childidx(super, 2);

      if((def == NULL) || (sub_def == NULL))
        break;

      if(ast_id(def) == TK_INTERFACE)
        return true;

      if(ast_id(typeargs) == TK_NONE)
        break;

      if(sub_def != def)
      {
        if(ast_id(def) != TK_TRAIT)
          return false;

        // Reify each trait sub's entity provides with sub's type arguments,
        // and check that trait against super.
        AST_GET_CHILDREN(sub_def, sub_id, sub_typeparams, sub_cap,
          sub_provides);
        ast_t* sub_typeargs = ast_childidx(sub, 2);

        for(ast_t* p = ast_child(sub_provides); p != NULL;
          p = ast_sibling(p))
        {
          if(ast_id(p) != TK_NOMINAL)
            continue;

          ast_t* r = reify(p, sub_typeparams, sub_typeargs, opt, true);
          if(r == NULL)
            continue;

          bool ok = nominal_with_typeparams_could_be_subtype(r, super, opt);
          if(r != p)
            ast_free_unattached(r);

          if(ok)
            return true;
        }

        return false;
      }

      subst_t subst;
      subst_init(&subst);
      bool ok = true;
      ast_t* a = ast_child(ast_childidx(sub, 2));
      ast_t* b = ast_child(typeargs);

      while(ok && (a != NULL) && (b != NULL))
      {
        ok = typeargs_could_unify(&subst, a, b, opt);
        a = ast_sibling(a);
        b = ast_sibling(b);
      }

      subst_free(&subst);
      return ok;
    }

    case TK_UNIONTYPE:
      for(ast_t* member = ast_child(super);
        member != NULL;
        member = ast_sibling(member))
      {
        if(nominal_with_typeparams_could_be_subtype(sub, member, opt))
          return true;
      }

      return false;

    case TK_ISECTTYPE:
      for(ast_t* member = ast_child(super);
        member != NULL;
        member = ast_sibling(member))
      {
        if(!nominal_with_typeparams_could_be_subtype(sub, member, opt))
          return false;
      }

      return true;

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(super);
      if(unfolded == NULL)
        return false;

      bool r = nominal_with_typeparams_could_be_subtype(sub, unfolded, opt);
      if(unfolded != super)
        ast_free_unattached(unfolded);
      return r;
    }

    case TK_TYPEPARAMREF:
    {
      ast_t* upper = typeparam_upper(super, opt);
      if(upper == NULL)
        return true;

      bool r = nominal_with_typeparams_could_be_subtype(sub, upper, opt);
      ast_free_unattached(upper);
      return r;
    }

    default: {}
  }

  return is_subtype_ignore_cap(sub, super, NULL, opt);
}

// Could some reification of the type parameters in sub make sub a subtype of
// super, ignoring capabilities? A wrong true answer only leaves the decision
// to the runtime check, so the cases below over-approximate.
//
//   - A type parameter could if its constraint can share an inhabitant with
//     super (see constraints_could_overlap). An unconstrained type parameter
//     always could.
//   - A union could only if each of its members could.
//   - A nominal type that contains a type parameter: see
//     nominal_with_typeparams_could_be_subtype.
//   - An intersection or arrow that contains a type parameter anywhere
//     could. The function returns true without checking its other members.
//   - A tuple could be a subtype of a union if it could be a subtype of one of
//     its members, and of a top type only if each of its elements could.
//   - A type alias is unfolded first.
//
// A tuple against any other super gets a plain subtype check, even when its
// elements contain type parameters. That check can return false for a type
// that some reification would make a subtype.
static bool could_be_subtype_ignore_cap(ast_t* sub, ast_t* super,
  pass_opt_t* opt)
{
  switch(ast_id(sub))
  {
    case TK_TYPEPARAMREF:
    {
      ast_t* upper = typeparam_upper(sub, opt);
      if(upper == NULL)
        return true;

      bool r = constraints_could_overlap(upper, super, opt);
      ast_free_unattached(upper);
      return r;
    }

    case TK_UNIONTYPE:
    {
      for(ast_t* child = ast_child(sub);
        child != NULL;
        child = ast_sibling(child))
      {
        if(!could_be_subtype_ignore_cap(child, super, opt))
          return false;
      }

      return true;
    }

    case TK_NOMINAL:
      if(contains_typeparam(sub))
        return nominal_with_typeparams_could_be_subtype(sub, super, opt);
      break;

    case TK_ISECTTYPE:
    case TK_ARROW:
      if(contains_typeparam(sub))
        return true;
      break;

    case TK_TUPLETYPE:
    {
      if(ast_id(super) == TK_UNIONTYPE)
      {
        for(ast_t* member = ast_child(super);
          member != NULL;
          member = ast_sibling(member))
        {
          if(could_be_subtype_ignore_cap(sub, member, opt))
            return true;
        }

        break;
      }

      if(!is_top_type(super, true, opt))
        break;

      for(ast_t* child = ast_child(sub);
        child != NULL;
        child = ast_sibling(child))
      {
        if(!could_be_subtype_ignore_cap(child, super, opt))
          return false;
      }

      return true;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(sub);
      if(unfolded == NULL)
        return false;

      bool r = could_be_subtype_ignore_cap(unfolded, super, opt);
      if(unfolded != sub)
        ast_free_unattached(unfolded);
      return r;
    }

    default: {}
  }

  return is_subtype_ignore_cap(sub, super, NULL, opt);
}

// True if any arm of `compound` could unify with `other`. Each arm attempt
// snapshots subst on entry and restores on exit — bindings added by a
// failed attempt must not leak to the next attempt, and bindings from a
// successful attempt must not leak past the compound to the outer walk
// (a bind of A→P from one arm attempt would then block a sibling arm from
// binding A→Q that would otherwise succeed). Lookups still see outer
// bindings, so a typeparam already bound by an earlier position is honored
// inside the arm attempts.
static bool any_arm_could_unify(subst_t* subst, ast_t* compound, ast_t* other,
  pass_opt_t* opt)
{
  ast_t* arm = ast_child(compound);
  while(arm != NULL)
  {
    subst_checkpoint_t cp = subst_save(subst);
    bool r = typeargs_could_unify(subst, arm, other, opt);
    subst_restore(subst, cp);

    if(r)
      return true;

    arm = ast_sibling(arm);
  }

  return false;
}

// True if every arm of `compound` could unify with `other`. Same
// snapshot/restore discipline as any_arm_could_unify — bindings from one
// arm are transient. This is safe because compound-arm consistency is not
// enforced across arms here; outer bindings are still visible via lookup.
static bool every_arm_could_unify(subst_t* subst, ast_t* compound, ast_t* other,
  pass_opt_t* opt)
{
  ast_t* arm = ast_child(compound);
  while(arm != NULL)
  {
    subst_checkpoint_t cp = subst_save(subst);
    bool r = typeargs_could_unify(subst, arm, other, opt);
    subst_restore(subst, cp);

    if(!r)
      return false;

    arm = ast_sibling(arm);
  }

  return true;
}

// Could `other` satisfy the constraint of the type parameter tp? An
// unconstrained tp admits every type.
static bool could_satisfy_constraint(ast_t* other, ast_t* tp, pass_opt_t* opt)
{
  ast_t* upper = typeparam_upper(tp, opt);
  if(upper == NULL)
    return true;

  bool ok = could_be_subtype_ignore_cap(other, upper, opt);
  ast_free_unattached(upper);
  return ok;
}

// True if `other` could inhabit every arm of the intersection `compound`, so
// the intersection could reify to `other`.
static bool other_could_inhabit_every_arm(ast_t* compound, ast_t* other,
  pass_opt_t* opt)
{
  ast_t* arm = ast_child(compound);
  while(arm != NULL)
  {
    if(ast_id(arm) == TK_TYPEPARAMREF)
    {
      if(!could_satisfy_constraint(other, arm, opt))
        return false;
    } else if(!could_be_subtype_ignore_cap(other, arm, opt)) {
      return false;
    }

    arm = ast_sibling(arm);
  }

  return true;
}

// Could two type-argument positions reify to equal types when at least one
// side is a union or intersection literal? Callers must have already ruled
// out the type-parameter branches — a bare type parameter on either side
// is handled by typeargs_could_unify's earlier branches, whose occurs
// check would otherwise be bypassed.
//
// `subst` is looked up but effectively read-only through this branch:
// any_arm_could_unify and every_arm_could_unify snapshot on each arm
// attempt and restore on exit. Outer bindings from an earlier position
// are honored inside arm attempts (so `Pair[A, (A | U8)]` vs
// `Pair[String val, (I32 | U8)]` rejects — position 1 sees A bound to
// String and no arm of the pattern matches). Bindings added inside an
// arm attempt don't leak — required for `(P | A)` vs `(Q | A)` to accept,
// which needs each arm to be tried with a fresh A.
//
// Rules:
//   - Same kind (both union or both intersection): each arm on either side
//     must have some arm on the other side that could unify.
//   - Mixed kinds (union vs intersection): any arm-vs-arm pair that could
//     unify accepts. A common subtype of both sides supplies a valid
//     reification.
//   - Union vs non-compound: every arm on the union side must could-unify
//     with the non-compound side. `(X | Y | ...) = W` requires every arm
//     to reify equal to W (union collapse).
//   - Intersection vs non-compound: `(X & Y & ...) = W` requires W to be
//     a subtype of every arm (so W inhabits the intersection). A
//     typeparam arm accepts W if W could satisfy the arm's constraint
//     (see other_could_inhabit_every_arm).
//
// Residual gap: a typeparam bound inside a compound arm doesn't constrain
// positions outside the compound. Fully closing that requires backtracking
// across arm pairings, which is combinatorial.
static bool compound_types_could_unify(subst_t* subst, ast_t* a, ast_t* b,
  pass_opt_t* opt)
{
  bool a_union = ast_id(a) == TK_UNIONTYPE;
  bool a_isect = ast_id(a) == TK_ISECTTYPE;
  bool b_union = ast_id(b) == TK_UNIONTYPE;
  bool b_isect = ast_id(b) == TK_ISECTTYPE;
  bool a_compound = a_union || a_isect;
  bool b_compound = b_union || b_isect;

  pony_assert(a_compound || b_compound);

  if((a_union && b_union) || (a_isect && b_isect))
  {
    ast_t* arm = ast_child(a);
    while(arm != NULL)
    {
      if(!any_arm_could_unify(subst, b, arm, opt))
        return false;

      arm = ast_sibling(arm);
    }

    arm = ast_child(b);
    while(arm != NULL)
    {
      if(!any_arm_could_unify(subst, a, arm, opt))
        return false;

      arm = ast_sibling(arm);
    }

    return true;
  }

  if(a_compound && b_compound)
  {
    ast_t* a_arm = ast_child(a);
    while(a_arm != NULL)
    {
      if(any_arm_could_unify(subst, b, a_arm, opt))
        return true;

      a_arm = ast_sibling(a_arm);
    }

    return false;
  }

  ast_t* compound = a_compound ? a : b;
  ast_t* other = a_compound ? b : a;

  if(ast_id(compound) == TK_UNIONTYPE)
    return every_arm_could_unify(subst, compound, other, opt);

  return other_could_inhabit_every_arm(compound, other, opt);
}

// Two single-method interfaces with different def pointers can still be
// structurally equivalent — lambda types desugared at different source
// positions, or a user-defined interface vs a lambda. When
// typeargs_could_unify encounters two such nominals, it compares the
// interfaces structurally rather than by identity.
static bool single_method_interfaces_could_unify(subst_t* subst,
  ast_t* a, ast_t* a_def, ast_t* b, ast_t* b_def, pass_opt_t* opt)
{
  if(ast_id(a_def) != TK_INTERFACE || ast_id(b_def) != TK_INTERFACE)
    return false;

  // Both must have exactly one member.
  ast_t* a_members = ast_childidx(a_def, 4);
  ast_t* b_members = ast_childidx(b_def, 4);
  ast_t* a_method = ast_child(a_members);
  ast_t* b_method = ast_child(b_members);

  if(a_method == NULL || b_method == NULL)
    return false;

  if(ast_sibling(a_method) != NULL || ast_sibling(b_method) != NULL)
    return false;

  // Reify both methods with their class-level type arguments.
  ast_t* a_typeparams = ast_childidx(a_def, 1);
  ast_t* a_typeargs = ast_childidx(a, 2);
  ast_t* b_typeparams = ast_childidx(b_def, 1);
  ast_t* b_typeargs = ast_childidx(b, 2);

  ast_t* r_a = reify_method_def(a_method, a_typeparams, a_typeargs, opt);
  if(r_a == NULL) return false;

  ast_t* r_b = reify_method_def(b_method, b_typeparams, b_typeargs, opt);
  if(r_b == NULL)
  {
    if(r_a != a_method) ast_free_unattached(r_a);
    return false;
  }

  bool result = false;
  ast_t* rr_a = r_a;

  // Structural shape checks.
  token_id t_a = ast_id(r_a);
  token_id t_b = ast_id(r_b);

  if(((t_a == TK_NEW) || (t_b == TK_NEW)) && (t_a != t_b))
    goto cleanup;

  AST_GET_CHILDREN(r_a, a_cap, a_id, a_tps, a_params, a_result, a_guard,
    a_throws);
  AST_GET_CHILDREN(r_b, b_cap, b_id, b_tps, b_params, b_result, b_guard,
    b_throws);

  (void)a_guard;
  (void)b_guard;

  if(ast_name(a_id) != ast_name(b_id))
    goto cleanup;

  if((ast_id(a_cap) == TK_AT) != (ast_id(b_cap) == TK_AT))
    goto cleanup;

  if(ast_childcount(a_tps) != ast_childcount(b_tps))
    goto cleanup;

  if(ast_childcount(a_params) != ast_childcount(b_params))
    goto cleanup;

  // If method-level type params exist, reify a's method with b's type params
  // so both are in the same variable space (mirrors structural_could_match_pattern).
  if(ast_id(b_tps) != TK_NONE)
  {
    ast_t* typeargs = typeargs_naming_typeparams(b_tps);

    rr_a = reify_method_def(r_a, a_tps, typeargs, opt);
    ast_free_unattached(typeargs);

    a_result = ast_childidx(rr_a, 4);
    a_throws = ast_childidx(rr_a, 6);
    a_params = ast_childidx(rr_a, 3);
  }

  // Throws must match for unification.
  if((ast_id(a_throws) == TK_QUESTION) != (ast_id(b_throws) == TK_QUESTION))
    goto cleanup_rr;

  // Result types must be unifiable.
  if(!typeargs_could_unify(subst, a_result, b_result, opt))
    goto cleanup_rr;

  // Parameters.
  {
    ast_t* ap = ast_child(a_params);
    ast_t* bp = ast_child(b_params);
    while(ap != NULL && bp != NULL)
    {
      ast_t* a_type = ast_childidx(ap, 1);
      ast_t* b_type = ast_childidx(bp, 1);

      if(!typeargs_could_unify(subst, a_type, b_type, opt))
        goto cleanup_rr;

      ap = ast_sibling(ap);
      bp = ast_sibling(bp);
    }
  }

  result = true;

cleanup_rr:
  if(rr_a != r_a)
    subst_keep(subst, rr_a);

cleanup:
  if(r_a != a_method) subst_keep(subst, r_a);
  if(r_b != b_method) subst_keep(subst, r_b);
  return result;
}

// Could two type-argument positions reify to equal types for some
// substitution of the type parameters they contain?
//
// The is_eqtype fast path is cap-aware. The type-parameter fallback
// deliberately ignores capabilities: the outer entity descriptor identity
// check at runtime discriminates on the fully reified type arguments'
// caps, so a compile-time cap check on the pair itself would spuriously
// reject matches the runtime would accept.
//
// `subst` threads a substitution through the recursion so repeated
// occurrences of the same type parameter across positions must reify to
// the same type. Compound branches thread subst too, but each arm attempt
// snapshots and restores it (see any_arm_could_unify) so within-compound
// bindings are transient.
//
//   - eqtype pairs unify.
//   - a bare type parameter unifies with a type that, under some
//     reification, could satisfy the parameter's constraint, ignoring caps
//     (see could_be_subtype_ignore_cap); an unconstrained parameter unifies
//     with anything. The parameter's def must not appear inside a generative
//     constructor on the other side, looking through bindings already in
//     subst (occurs check): no reification satisfies A = f(A) without an
//     infinite type. Occurrences in a union or intersection arm are not
//     generative — A vs (A | U8) can unify. If the parameter is already bound
//     in subst, the recorded binding must in turn unify with the other side.
//     On a miss we record the binding, unless the parameter appears anywhere
//     in the other side through subst; then we accept without binding, so
//     subst never holds a cycle.
//   - two type parameters unify when either side is bound in subst and its
//     binding unifies with the other side, or when neither side is bound
//     and their constraints share any common inhabitant (see
//     constraints_could_overlap for the check and its over-approximation
//     trade-offs). The two-typeparam case doesn't add its own binding —
//     that would require unifying two unification variables — but honors
//     bindings recorded by earlier positions.
//   - a union or intersection literal on either side (with neither side a
//     bare type parameter) distributes over the arms (see
//     compound_types_could_unify).
//   - an arrow type (viewpoint adaptation) on either side: when both
//     sides are arrows with the same left-hand side and the same marks
//     (viewpoint_arrow_same_marks), the viewpoint is deterministic so the
//     arrows unify iff the right-hand sides do.
//     Otherwise, each arrow is reduced to its viewpoint bound
//     (viewpoint_upper when the leftmost viewpoint is `this`, viewpoint_lower
//     otherwise), falling back to the arrow's right-hand side if that bound
//     is NULL, and the results are compared recursively.
//   - two same-definition nominals unify when every pair of type arguments
//     recursively unifies.
//   - two tuples unify when they have the same arity and every element
//     pair recursively unifies.
//   - a type alias reference is unfolded and re-tried.
//   - anything else does not unify.
static bool typeargs_could_unify(subst_t* subst, ast_t* a, ast_t* b,
  pass_opt_t* opt)
{
  if(is_eqtype(a, b, NULL, opt))
    return true;

  if(ast_id(a) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(a);
    if(unfolded == NULL)
      return false;

    bool r = typeargs_could_unify(subst, unfolded, b, opt);
    if(unfolded != a)
      subst_keep(subst, unfolded);
    return r;
  }

  if(ast_id(b) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(b);
    if(unfolded == NULL)
      return false;

    bool r = typeargs_could_unify(subst, a, unfolded, opt);
    if(unfolded != b)
      subst_keep(subst, unfolded);
    return r;
  }

  bool a_tp = ast_id(a) == TK_TYPEPARAMREF;
  bool b_tp = ast_id(b) == TK_TYPEPARAMREF;

  if(a_tp && b_tp)
  {
    ast_t* a_def = typeparam_root((ast_t*)ast_data(a));
    ast_t* b_def = typeparam_root((ast_t*)ast_data(b));

    // If either side is bound in subst, recurse through the binding — a
    // later position that pairs an already-bound typeparam with another
    // typeparam must check the bound value, not just constraint overlap.
    ast_t* a_bound = subst_lookup(subst, a_def);
    ast_t* b_bound = subst_lookup(subst, b_def);
    if(a_bound != NULL && b_bound != NULL)
      return typeargs_could_unify(subst, a_bound, b_bound, opt);
    if(a_bound != NULL)
      return typeargs_could_unify(subst, a_bound, b, opt);
    if(b_bound != NULL)
      return typeargs_could_unify(subst, a, b_bound, opt);

    ast_t* a_up = typeparam_upper(a, opt);
    ast_t* b_up = typeparam_upper(b, opt);
    bool r;

    if((a_up == NULL) || (b_up == NULL))
      r = true;
    else
      r = constraints_could_overlap(a_up, b_up, opt);

    if(a_up != NULL) ast_free_unattached(a_up);
    if(b_up != NULL) ast_free_unattached(b_up);
    return r;
  }

  if(a_tp || b_tp)
  {
    ast_t* tp = a_tp ? a : b;
    ast_t* other = a_tp ? b : a;

    ast_t* tp_def = typeparam_root((ast_t*)ast_data(tp));
    if(typeparam_occurs_in(subst, tp_def, other, false))
      return false;

    ast_t* bound = subst_lookup(subst, tp_def);
    if(bound != NULL)
      return typeargs_could_unify(subst, bound, other, opt);

    if(!could_satisfy_constraint(other, tp, opt))
      return false;

    // Binding tp to a type that reaches tp through a union or intersection
    // would put a cycle in subst, so leave it unbound and accept.
    if(typeparam_occurs_in(subst, tp_def, other, true))
      return true;

    subst_bind(subst, tp_def, other);
    return true;
  }

  if((ast_id(a) == TK_UNIONTYPE) || (ast_id(a) == TK_ISECTTYPE)
    || (ast_id(b) == TK_UNIONTYPE) || (ast_id(b) == TK_ISECTTYPE))
  {
    return compound_types_could_unify(subst, a, b, opt);
  }

  if(ast_id(a) == TK_ARROW || ast_id(b) == TK_ARROW)
  {
    if((ast_id(a) == TK_ARROW) && (ast_id(b) == TK_ARROW) &&
      viewpoint_arrow_same_marks(a, b))
    {
      ast_t* a_left = ast_child(a);
      ast_t* b_left = ast_child(b);

      bool same_lhs = false;

      if(ast_id(a_left) == ast_id(b_left))
      {
        switch(ast_id(a_left))
        {
          case TK_THISTYPE:
            same_lhs = true;
            break;

          case TK_TYPEPARAMREF:
            same_lhs = typeparam_root((ast_t*)ast_data(a_left)) ==
                        typeparam_root((ast_t*)ast_data(b_left));
            break;

          // A refcap is not a type, so is_eqtype can't compare it. Equal
          // refcaps are the same viewpoint.
          case TK_ISO:
          case TK_TRN:
          case TK_REF:
          case TK_VAL:
          case TK_BOX:
          case TK_TAG:
            same_lhs = true;
            break;

          default:
            same_lhs = is_eqtype(a_left, b_left, NULL, opt);
            break;
        }
      }

      if(same_lhs)
      {
        ast_t* a_right = ast_sibling(a_left);
        ast_t* b_right = ast_sibling(b_left);
        return typeargs_could_unify(subst, a_right, b_right, opt);
      }
    }

    ast_t* r_a = a;
    ast_t* r_b = b;
    bool a_owned = false;
    bool b_owned = false;

    if(ast_id(a) == TK_ARROW)
    {
      AST_GET_CHILDREN(a, a_left, a_right);
      if(arrow_leftmost_is_thistype(a))
        r_a = viewpoint_upper(a, opt);
      else
        r_a = viewpoint_lower(a, opt);

      if(r_a != NULL)
        a_owned = true;
      else
        r_a = a_right;
    }

    if(ast_id(b) == TK_ARROW)
    {
      AST_GET_CHILDREN(b, b_left, b_right);
      if(arrow_leftmost_is_thistype(b))
        r_b = viewpoint_upper(b, opt);
      else
        r_b = viewpoint_lower(b, opt);

      if(r_b != NULL)
        b_owned = true;
      else
        r_b = b_right;
    }

    bool result = typeargs_could_unify(subst, r_a, r_b, opt);

    if(a_owned) subst_keep(subst, r_a);
    if(b_owned) subst_keep(subst, r_b);

    return result;
  }

  if((ast_id(a) == TK_NOMINAL) && (ast_id(b) == TK_NOMINAL))
  {
    ast_t* a_def = (ast_t*)ast_data(a);
    ast_t* b_def = (ast_t*)ast_data(b);

    if(a_def != b_def)
      return single_method_interfaces_could_unify(subst, a, a_def, b, b_def,
        opt);

    ast_t* a_typeargs = ast_childidx(a, 2);
    ast_t* b_typeargs = ast_childidx(b, 2);

    ast_t* a_arg = ast_child(a_typeargs);
    ast_t* b_arg = ast_child(b_typeargs);

    while((a_arg != NULL) && (b_arg != NULL))
    {
      if(!typeargs_could_unify(subst, a_arg, b_arg, opt))
        return false;

      a_arg = ast_sibling(a_arg);
      b_arg = ast_sibling(b_arg);
    }

    return (a_arg == NULL) && (b_arg == NULL);
  }

  if((ast_id(a) == TK_TUPLETYPE) && (ast_id(b) == TK_TUPLETYPE))
  {
    ast_t* a_elem = ast_child(a);
    ast_t* b_elem = ast_child(b);

    while((a_elem != NULL) && (b_elem != NULL))
    {
      if(!typeargs_could_unify(subst, a_elem, b_elem, opt))
        return false;

      a_elem = ast_sibling(a_elem);
      b_elem = ast_sibling(b_elem);
    }

    return (a_elem == NULL) && (b_elem == NULL);
  }

  return false;
}

// Pairwise match of two type-argument lists for same-definition nominals.
//
// For each pair:
//   - is_eqtype: the pair matches.
//   - both sides fully concrete but not eqtype: reject.
//   - a type parameter appears in either side:
//       - struct_pattern: deny_nodesc. A struct has no runtime descriptor,
//         so the type argument cannot be checked; the runtime would treat
//         any match as unconditional.
//       - otherwise: check whether the pair could unify under some
//         reification of the type parameters.
//
// A deny_nodesc from any pair propagates; a single failing pair otherwise
// rejects the whole list.
static matchtype_t match_typeargs_pairwise(ast_t* o_typeargs, ast_t* p_typeargs,
  bool struct_pattern, pass_opt_t* opt)
{
  ast_t* o_arg = ast_child(o_typeargs);
  ast_t* p_arg = ast_child(p_typeargs);

  matchtype_t ok = MATCHTYPE_ACCEPT;
  subst_t subst;
  subst_init(&subst);

  while((o_arg != NULL) && (p_arg != NULL))
  {
    matchtype_t pair;

    if(is_eqtype(o_arg, p_arg, NULL, opt))
      pair = MATCHTYPE_ACCEPT;
    else if(!contains_typeparam(o_arg) && !contains_typeparam(p_arg))
      pair = MATCHTYPE_REJECT;
    else if(struct_pattern)
      pair = MATCHTYPE_DENY_NODESC;
    else if(typeargs_could_unify(&subst, o_arg, p_arg, opt))
      pair = MATCHTYPE_ACCEPT;
    else
      pair = MATCHTYPE_REJECT;

    if(pair == MATCHTYPE_DENY_NODESC)
    {
      subst_free(&subst);
      return MATCHTYPE_DENY_NODESC;
    }

    if((pair == MATCHTYPE_REJECT) && (ok == MATCHTYPE_ACCEPT))
      ok = MATCHTYPE_REJECT;

    o_arg = ast_sibling(o_arg);
    p_arg = ast_sibling(p_arg);
  }

  subst_free(&subst);
  return ok;
}

static matchtype_t is_nominal_match_entity(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  AST_GET_CHILDREN(operand, o_pkg, o_id, o_typeargs);
  token_id o_cap = type_cap(operand);
  token_id o_eph = type_eph(operand);
  AST_GET_CHILDREN(pattern, p_pkg, p_id, p_typeargs);
  token_id p_cap = type_cap(pattern);
  token_id p_eph = type_eph(pattern);

  // We say the pattern provides the operand if it is a subtype without taking
  // capabilities into account.
  bool provides = is_subtype_ignore_cap(pattern, operand, NULL, opt);

  // If the strict subtype check rejects but the operand and pattern share
  // the same entity definition, the rejection may be caused solely by type
  // arguments that cannot be proved equivalent when a type parameter is
  // involved. Re-check the type arguments pairwise; a type parameter can
  // reify to make the pair equal at runtime, and a same-definition entity
  // pattern is discriminated at runtime by descriptor identity of the fully
  // reified type. See #723.
  if(!provides)
  {
    ast_t* operand_def = (ast_t*)ast_data(operand);
    ast_t* pattern_def = (ast_t*)ast_data(pattern);

    if(operand_def == pattern_def
      && match_typeargs_pairwise(o_typeargs, p_typeargs, false, opt)
        == MATCHTYPE_ACCEPT)
    {
      provides = true;
    }
  }

  // If the pattern doesn't provide the operand, reject the match.
  if(!provides)
  {
    if((errorf != NULL) && report_reject)
    {
      ast_error_frame(errorf, pattern,
        "%s cannot match %s: %s isn't a subtype of %s",
        ast_print_type(operand, opt->strtab), ast_print_type(pattern, opt->strtab),
        ast_print_type_no_cap(pattern, opt->strtab), ast_print_type_no_cap(operand, opt->strtab));
    }

    return MATCHTYPE_REJECT;
  }

  // If the operand does provide the pattern, but the operand refcap can't
  // match the pattern refcap, deny the match.
  if(!is_cap_sub_cap(o_cap, o_eph,
    p_cap, p_eph))
  {
    if(errorf != NULL)
    {
      ast_error_frame(errorf, pattern,
        "matching %s with %s could violate capabilities: "
        "%s%s isn't a subcap of %s%s",
        ast_print_type(operand, opt->strtab), ast_print_type(pattern, opt->strtab),
        cap_print(o_cap), cap_print(o_eph),
        cap_print(p_cap), cap_print(p_eph));

        if(is_cap_sub_cap(o_cap, TK_EPHEMERAL, p_cap,
          p_eph))
          ast_error_frame(errorf, type_cap_pos(operand),
            "this would be possible if the subcap were more ephemeral. "
            "Perhaps you meant to consume this variable");
  }

    return MATCHTYPE_DENY_CAP;
  }

  // Otherwise, accept the match.
  return MATCHTYPE_ACCEPT;
}

static matchtype_t is_nominal_match_struct(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  // A struct pattern can only be used if the operand is the same struct.
  // Otherwise, since there is no type descriptor, there is no way to
  // determine a match at runtime.
  ast_t* operand_def = (ast_t*)ast_data(operand);
  ast_t* pattern_def = (ast_t*)ast_data(pattern);

  // This must be a deny to prevent a union or intersection type that includes
  // the same struct as the pattern from matching.
  if(operand_def != pattern_def)
  {
    if((errorf != NULL) && report_reject)
    {
      ast_error_frame(errorf, pattern,
        "%s cannot match %s: the pattern type is a struct",
        ast_print_type(operand, opt->strtab), ast_print_type(pattern, opt->strtab));
      ast_error_frame(errorf, pattern,
        "since a struct has no type descriptor, pattern matching at runtime "
        "would be impossible");
    }

    return MATCHTYPE_DENY_NODESC;
  }

  // Same-definition struct: a type parameter inside a type argument cannot
  // be discriminated at runtime (a struct has no descriptor), so accepting
  // the pair would make the runtime match unconditional. Deny here; the
  // concrete-argument cases fall through to the entity path, which reports
  // reject or accept as it does for any other same-definition nominal.
  AST_GET_CHILDREN(operand, o_pkg, o_id, o_typeargs);
  AST_GET_CHILDREN(pattern, p_pkg, p_id, p_typeargs);

  if(match_typeargs_pairwise(o_typeargs, p_typeargs, true, opt)
    == MATCHTYPE_DENY_NODESC)
  {
    if(errorf != NULL)
    {
      ast_error_frame(errorf, pattern,
        "matching %s with %s is not possible, since a struct lacks a type "
        "descriptor",
        ast_print_type(operand, opt->strtab),
        ast_print_type(pattern, opt->strtab));
    }

    return MATCHTYPE_DENY_NODESC;
  }

  return is_nominal_match_entity(operand, pattern, errorf, report_reject, opt);
}

// Same-def match in an open-ended provides walk: the operand's declared
// provides list is followed transitively; at any reified provided nominal
// whose def matches the pattern's, the type-argument pair is checked with
// match_typeargs_pairwise, which accepts when a type parameter could reify
// to make the pair equal. See #5859.
//
// Handles nominal provides only. Structural interface satisfaction is
// handled separately in structural_could_match_pattern below.
//
// The walk terminates because Pony rejects cyclic trait/interface provides
// declarations at compile time ("traits and interfaces can't be recursive"),
// so the provides DAG the walk follows is finite.
static bool provides_could_match_pattern(ast_t* operand, ast_t* pattern,
  pass_opt_t* opt)
{
  if(ast_id(operand) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(operand);
    if(unfolded == NULL)
      return false;
    bool r = provides_could_match_pattern(unfolded, pattern, opt);
    if(unfolded != operand)
      ast_free_unattached(unfolded);
    return r;
  }

  if(ast_id(operand) != TK_NOMINAL)
    return false;

  ast_t* operand_def = (ast_t*)ast_data(operand);
  ast_t* pattern_def = (ast_t*)ast_data(pattern);
  ast_t* o_typeargs = ast_childidx(operand, 2);
  ast_t* p_typeargs = ast_childidx(pattern, 2);

  if(operand_def == pattern_def)
  {
    return match_typeargs_pairwise(o_typeargs, p_typeargs, false, opt)
      == MATCHTYPE_ACCEPT;
  }

  AST_GET_CHILDREN(operand_def, o_id, o_typeparams, o_defcap, o_provides);
  ast_t* child = ast_child(o_provides);
  while(child != NULL)
  {
    ast_t* r_child = reify(child, o_typeparams, o_typeargs, opt, true);
    pony_assert(r_child != NULL);

    bool matched = provides_could_match_pattern(r_child, pattern, opt);

    if(r_child != child)
      ast_free_unattached(r_child);

    if(matched)
      return true;

    child = ast_sibling(child);
  }

  return false;
}

// Loose structural match: could the operand entity structurally satisfy the
// pattern interface for some reification of type parameters in their type
// arguments?
//
// Mirrors is_nominal_sub_structural in subtype.c but replaces strict subtype
// checks on method result types and parameter types with
// typeargs_could_unify. This avoids duplicating the four subtype recursion
// sites in is_reified_fun_sub_fun — we only need to know whether a
// reification COULD make the method signatures compatible, not whether they
// ARE compatible right now.
//
// Structural checks that remain strict: method existence, name match,
// fun/be/new kind compatibility, type-parameter count, parameter count,
// bareness, and throws. Receiver capability and type-parameter constraints
// are not checked here; any mismatch is caught by the full structural
// subtype check at runtime, so this is a safe over-approximation.
static bool structural_could_match_pattern(ast_t* operand, ast_t* pattern,
  pass_opt_t* opt)
{
  ast_t* sub_def = (ast_t*)ast_data(operand);
  ast_t* super_def = (ast_t*)ast_data(pattern);

  if(ast_has_annotation(sub_def, "nosupertype", opt->strtab))
    return false;

  if(is_bare(operand, opt) != is_bare(pattern, opt))
    return false;

  ast_t* sub_typeargs = ast_childidx(operand, 2);
  ast_t* sub_typeparams = ast_childidx(sub_def, 1);

  ast_t* super_typeargs = ast_childidx(pattern, 2);
  ast_t* super_typeparams = ast_childidx(super_def, 1);

  ast_t* super_members = ast_childidx(super_def, 4);
  ast_t* super_member = ast_child(super_members);

  subst_t subst;
  subst_init(&subst);

  while(super_member != NULL)
  {
    ast_t* s_member = super_member;

    if(ast_id(s_member) == TK_METHODGROUP)
      s_member = ast_child(s_member);

    ast_t* super_member_id = ast_childidx(s_member, 1);
    ast_t* sub_member = ast_get(sub_def, ast_name(super_member_id), NULL);

    if((sub_member != NULL) && (ast_id(sub_member) == TK_METHODGROUP))
      sub_member = ast_child(sub_member);

    if((sub_member == NULL) || (ast_id(sub_member) != TK_FUN &&
      ast_id(sub_member) != TK_BE && ast_id(sub_member) != TK_NEW))
    {
      subst_free(&subst);
      return false;
    }

    // Reify both methods with their class-level type arguments.
    ast_t* r_sub = reify_method_def(sub_member, sub_typeparams,
      sub_typeargs, opt);
    pony_assert(r_sub != NULL);

    ast_t* r_super = reify_method_def(s_member, super_typeparams,
      super_typeargs, opt);
    pony_assert(r_super != NULL);

    // Structural shape checks (these don't depend on type-arg reification).
    token_id tsub = ast_id(r_sub);
    token_id tsuper = ast_id(r_super);

    // A constructor can only match a constructor.
    if(((tsub == TK_NEW) || (tsuper == TK_NEW)) && (tsub != tsuper))
    {
      if(r_sub != sub_member) ast_free_unattached(r_sub);
      if(r_super != super_member) ast_free_unattached(r_super);
      subst_free(&subst);
      return false;
    }

    AST_GET_CHILDREN(r_sub, sub_cap, sub_id, sub_tps, sub_params,
      sub_result, sub_guard, sub_throws);
    AST_GET_CHILDREN(r_super, super_cap, super_id, super_tps, super_params,
      super_result, super_guard, super_throws);

    (void)sub_guard;
    (void)super_guard;

    // Must have same number of type parameters and parameters.
    if(ast_childcount(sub_tps) != ast_childcount(super_tps)
      || ast_childcount(sub_params) != ast_childcount(super_params))
    {
      if(r_sub != sub_member) ast_free_unattached(r_sub);
      if(r_super != super_member) ast_free_unattached(r_super);
      subst_free(&subst);
      return false;
    }

    // Bareness must match.
    bool sub_bare = ast_id(sub_cap) == TK_AT;
    bool super_bare = ast_id(super_cap) == TK_AT;
    if(sub_bare != super_bare)
    {
      if(r_sub != sub_member) ast_free_unattached(r_sub);
      if(r_super != super_member) ast_free_unattached(r_super);
      subst_free(&subst);
      return false;
    }

    // If the super method has method-level type params, reify the sub method
    // with the super's type params so both are in the same variable space
    // (mirrors is_fun_sub_fun).
    ast_t* rr_sub = r_sub;
    if(ast_id(super_tps) != TK_NONE)
    {
      ast_t* typeargs = typeargs_naming_typeparams(super_tps);

      rr_sub = reify_method_def(r_sub, sub_tps, typeargs, opt);
      ast_free_unattached(typeargs);

      // Re-extract children from the re-reified sub method.
      sub_result = ast_childidx(rr_sub, 4);
      sub_throws = ast_childidx(rr_sub, 6);
      sub_params = ast_childidx(rr_sub, 3);
    }

    // Park reified trees on the substitution so typeargs_could_unify's
    // subst bindings (which point into these trees) stay valid across
    // method iterations. subst_free releases them at the end.
    if(rr_sub != r_sub) subst_keep(&subst, rr_sub);
    if(r_sub != sub_member) subst_keep(&subst, r_sub);
    if(r_super != super_member) subst_keep(&subst, r_super);

    // Covariant result: could the types unify?
    if(!typeargs_could_unify(&subst, sub_result, super_result, opt))
    {
      subst_free(&subst);
      return false;
    }

    // Contravariant parameters: could each pair unify?
    ast_t* sub_param = ast_child(sub_params);
    ast_t* super_param = ast_child(super_params);
    bool params_ok = true;
    while((sub_param != NULL) && (super_param != NULL))
    {
      ast_t* sub_type = ast_childidx(sub_param, 1);
      ast_t* super_type = ast_childidx(super_param, 1);

      if(!typeargs_could_unify(&subst, sub_type, super_type, opt))
      {
        params_ok = false;
        break;
      }

      sub_param = ast_sibling(sub_param);
      super_param = ast_sibling(super_param);
    }

    if(!params_ok)
    {
      subst_free(&subst);
      return false;
    }

    // Covariant throws.
    if((ast_id(sub_throws) == TK_QUESTION) &&
      (ast_id(super_throws) != TK_QUESTION))
    {
      subst_free(&subst);
      return false;
    }

    super_member = ast_sibling(super_member);
  }

  subst_free(&subst);
  return true;
}

static matchtype_t check_nominal_match_trait_cap(ast_t* operand,
  ast_t* pattern, token_id o_cap, token_id o_eph, token_id p_cap,
  token_id p_eph, errorframe_t* errorf, pass_opt_t* opt)
{
  token_id check_eph = check_operand_eph ? o_eph : TK_EPHEMERAL;

  if(!is_cap_sub_cap(o_cap, check_eph, p_cap, p_eph))
  {
    if(errorf != NULL)
    {
      ast_error_frame(errorf, pattern,
        "matching %s with %s could violate capabilities: "
        "%s%s isn't a subcap of %s%s",
        ast_print_type(operand, opt->strtab),
        ast_print_type(pattern, opt->strtab),
        cap_print(o_cap), cap_print(o_eph),
        cap_print(p_cap), cap_print(p_eph));

      if(check_operand_eph &&
        is_cap_sub_cap(o_cap, TK_EPHEMERAL, p_cap, p_eph))
      {
        ast_error_frame(errorf, type_cap_pos(operand),
          "this would be possible if the subcap were more ephemeral. "
          "Perhaps you meant to consume this variable");
      }
    }

    return MATCHTYPE_DENY_CAP;
  }

  return MATCHTYPE_ACCEPT;
}

static matchtype_t is_entity_match_trait(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  AST_GET_CHILDREN(operand, o_pkg, o_id, o_typeargs);
  token_id o_cap = type_cap(operand);
  token_id o_eph = type_eph(operand);
  AST_GET_CHILDREN(pattern, p_pkg, p_id, p_typeargs);
  token_id p_cap = type_cap(pattern);
  token_id p_eph = type_eph(pattern);

  bool provides = is_subtype_ignore_cap(operand, pattern, NULL, opt);

  // If the strict subtype check rejects, the rejection may be caused solely
  // by type arguments that cannot be proved equivalent when a type parameter
  // is involved. Walk the operand's `provides` transitively: at any reified
  // provided type that shares its def with the pattern, a type parameter
  // could reify to make the pair equal at runtime, and the reachable-trait
  // bitmap discriminates on the fully reified type. See #5859.
  //
  // Struct operands are excluded: is_struct_sub_trait denies unconditionally
  // because a struct has no descriptor to discriminate a trait/interface
  // match at runtime, and that denial is load-bearing — accepting here would
  // compile a match with no runtime check and can crash on dispatch.
  if(!provides
    && ast_id((ast_t*)ast_data(operand)) != TK_STRUCT
    && provides_could_match_pattern(operand, pattern, opt))
    provides = true;

  // If the nominal provides walk didn't find a match and the pattern is an
  // interface, the class may still satisfy it structurally (no `is I`
  // declaration). Check whether the entity's methods could match the
  // interface's methods for some reification of the type parameters. See
  // #5863.
  if(!provides
    && ast_id((ast_t*)ast_data(operand)) != TK_STRUCT
    && ast_id((ast_t*)ast_data(pattern)) == TK_INTERFACE
    && structural_could_match_pattern(operand, pattern, opt))
    provides = true;

  // If the operand doesn't provide the pattern (trait or interface), reject
  // the match.
  if(!provides)
  {
    if((errorf != NULL) && report_reject)
    {
      ast_error_frame(errorf, pattern,
        "%s cannot match %s: %s isn't a subtype of %s",
        ast_print_type(operand, opt->strtab), ast_print_type(pattern, opt->strtab),
        ast_print_type_no_cap(operand, opt->strtab), ast_print_type_no_cap(pattern, opt->strtab));
    }

    return MATCHTYPE_REJECT;
  }

  // If the operand does provide the pattern, but the operand refcap can't
  // match the pattern refcap, deny the match.
  return check_nominal_match_trait_cap(operand, pattern, o_cap, o_eph,
    p_cap, p_eph, errorf, opt);
}

static matchtype_t is_trait_match_trait(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  if(is_bare(operand, opt) != is_bare(pattern, opt))
  {
    if((errorf != NULL) && report_reject)
    {
      ast_error_frame(errorf, pattern,
        "%s cannot match %s: %s isn't a subtype of %s",
        ast_print_type(operand, opt->strtab),
        ast_print_type(pattern, opt->strtab),
        ast_print_type_no_cap(operand, opt->strtab),
        ast_print_type_no_cap(pattern, opt->strtab));
    }

    return MATCHTYPE_REJECT;
  }

  AST_GET_CHILDREN(operand, o_pkg, o_id, o_typeargs);
  token_id o_cap = type_cap(operand);
  token_id o_eph = type_eph(operand);
  AST_GET_CHILDREN(pattern, p_pkg, p_id, p_typeargs);
  token_id p_cap = type_cap(pattern);
  token_id p_eph = type_eph(pattern);

  // If the operand refcap can't match the pattern refcap, deny the match.
  return check_nominal_match_trait_cap(operand, pattern, o_cap, o_eph,
    p_cap, p_eph, errorf, opt);
}

static matchtype_t is_nominal_match_trait(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  ast_t* operand_def = (ast_t*)ast_data(operand);

  switch(ast_id(operand_def))
  {
    case TK_PRIMITIVE:
    case TK_STRUCT:
    case TK_CLASS:
    case TK_ACTOR:
      return is_entity_match_trait(operand, pattern, errorf, report_reject,
        opt);

    case TK_TRAIT:
    case TK_INTERFACE:
      return is_trait_match_trait(operand, pattern, errorf, report_reject,
        opt);

    default: {}
  }

  pony_assert(0);
  return MATCHTYPE_DENY_CAP;
}

static matchtype_t is_nominal_match_nominal(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  ast_t* pattern_def = (ast_t*)ast_data(pattern);

  switch(ast_id(pattern_def))
  {
    case TK_PRIMITIVE:
    case TK_CLASS:
    case TK_ACTOR:
      return is_nominal_match_entity(operand, pattern, errorf, report_reject,
        opt);

    case TK_STRUCT:
      return is_nominal_match_struct(operand, pattern, errorf, report_reject,
        opt);

    case TK_TRAIT:
    case TK_INTERFACE:
      return is_nominal_match_trait(operand, pattern, errorf, report_reject,
        opt);

    default: {}
  }

  pony_assert(0);
  return MATCHTYPE_DENY_CAP;
}

static matchtype_t is_tuple_match_top_type(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  // A tuple matches an empty interface only when every element does. Unlike
  // matching a tuple pattern, runtime matching tests one whole-tuple
  // descriptor against the empty interface, so a rejecting element (such as a
  // \nosupertype\ class, struct, or bare type) prevents any runtime match and
  // beats a capability denial on another element.
  ast_t* deny_child = NULL;

  for(ast_t* child = ast_child(operand); child != NULL;
    child = ast_sibling(child))
  {
    matchtype_t r = is_x_match_x(child, pattern, NULL, false, opt);

    if(r == MATCHTYPE_REJECT)
    {
      if((errorf != NULL) && report_reject)
      {
        ast_error_frame(errorf, pattern,
          "%s cannot match %s: the element %s cannot match %s",
          ast_print_type(operand, opt->strtab),
          ast_print_type(pattern, opt->strtab),
          ast_print_type(child, opt->strtab),
          ast_print_type(pattern, opt->strtab));
        is_x_match_x(child, pattern, errorf, true, opt);
      }

      return MATCHTYPE_REJECT;
    }

    pony_assert(r != MATCHTYPE_DENY_NODESC);

    if((r == MATCHTYPE_DENY_CAP) && (deny_child == NULL))
      deny_child = child;
  }

  if(deny_child != NULL)
  {
    if(errorf != NULL)
    {
      is_x_match_x(deny_child, pattern, errorf, false, opt);
      ast_error_frame(errorf, pattern,
        "matching %s with %s could violate capabilities",
        ast_print_type(operand, opt->strtab),
        ast_print_type(pattern, opt->strtab));
    }

    return MATCHTYPE_DENY_CAP;
  }

  return MATCHTYPE_ACCEPT;
}

static matchtype_t is_tuple_match_nominal(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  // Prevent a tuple union member from overriding an accepting nominal member
  // with MATCHTYPE_DENY_CAP during extraction.
  if(in_extractable)
    return MATCHTYPE_REJECT;

  if(!is_top_type(pattern, true, opt))
  {
    if((errorf != NULL) && report_reject)
    {
      ast_t* pattern_def = (ast_t*)ast_data(pattern);

      ast_error_frame(errorf, pattern,
        "%s cannot match %s: the match type is a tuple",
        ast_print_type(operand, opt->strtab),
        ast_print_type(pattern, opt->strtab));
      ast_error_frame(errorf, pattern_def, "this might be possible if the "
        "pattern type were an empty interface, such as the Any type");
    }

    return MATCHTYPE_REJECT;
  }

  bool saved = check_operand_eph;
  check_operand_eph = true;
  matchtype_t r = is_tuple_match_top_type(operand, pattern, errorf,
    report_reject, opt);
  check_operand_eph = saved;
  return r;
}

static matchtype_t is_x_match_nominal(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  switch(ast_id(operand))
  {
    case TK_UNIONTYPE:
      return is_union_match_x(operand, pattern, errorf, report_reject, opt);

    case TK_ISECTTYPE:
      return is_isect_match_x(operand, pattern, errorf, report_reject, opt);

    case TK_TUPLETYPE:
      return is_tuple_match_nominal(operand, pattern, errorf, report_reject,
        opt);

    case TK_NOMINAL:
      return is_nominal_match_nominal(operand, pattern, errorf, report_reject,
        opt);

    case TK_TYPEPARAMREF:
      return is_typeparam_match_x(operand, pattern, errorf, report_reject, opt);

    case TK_ARROW:
      return is_arrow_match_x(operand, pattern, errorf, report_reject, opt);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(operand);
      if(unfolded == NULL)
        return MATCHTYPE_REJECT;
      matchtype_t ok = is_x_match_nominal(unfolded, pattern, errorf,
        report_reject, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_FUNTYPE:
      return MATCHTYPE_REJECT;

    default: {}
  }

  pony_assert(0);
  return MATCHTYPE_DENY_CAP;
}

static matchtype_t is_x_match_base_typeparam(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  switch(ast_id(operand))
  {
    case TK_UNIONTYPE:
      return is_union_match_x(operand, pattern, errorf, report_reject, opt);

    case TK_ISECTTYPE:
      return is_isect_match_x(operand, pattern, errorf, report_reject, opt);

    case TK_TUPLETYPE:
    case TK_NOMINAL:
      return MATCHTYPE_REJECT;

    case TK_TYPEPARAMREF:
      return is_typeparam_match_typeparam(operand, pattern, errorf, false, opt);

    case TK_ARROW:
      return is_arrow_match_x(operand, pattern, errorf, report_reject, opt);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(operand);
      if(unfolded == NULL)
        return MATCHTYPE_REJECT;
      matchtype_t ok = is_x_match_base_typeparam(unfolded, pattern, errorf,
        report_reject, opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_FUNTYPE:
      return MATCHTYPE_REJECT;

    default: {}
  }

  pony_assert(0);
  return MATCHTYPE_DENY_CAP;
}

// Matches `operand` against `bound`, the constraint of a type parameter or the
// upper bound of a viewpoint. A union there holds the types the pattern can be
// bound to, not the members of one pattern, so one member doesn't cover
// another: any denial denies.
static matchtype_t is_x_match_bound(ast_t* operand, ast_t* bound,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  if(ast_id(bound) != TK_UNIONTYPE)
    return is_x_match_x(operand, bound, errorf, report_reject, opt);

  matchtype_t ok = MATCHTYPE_REJECT;

  for(ast_t* child = ast_child(bound); child != NULL;
    child = ast_sibling(child))
  {
    matchtype_t r = is_x_match_x(operand, child, NULL, false, opt);

    if((r == MATCHTYPE_DENY_CAP) || (r == MATCHTYPE_DENY_NODESC))
    {
      if(errorf != NULL)
        is_x_match_x(operand, child, errorf, report_reject, opt);

      return r;
    }

    if(r == MATCHTYPE_ACCEPT)
      ok = MATCHTYPE_ACCEPT;
  }

  if((ok == MATCHTYPE_REJECT) && (errorf != NULL) && report_reject)
    is_x_match_x(operand, bound, errorf, report_reject, opt);

  return ok;
}

static matchtype_t is_x_match_typeparam(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  matchtype_t ok = is_x_match_base_typeparam(operand, pattern, errorf,
    report_reject, opt);

  if(ok != MATCHTYPE_REJECT)
    return ok;

  ast_t* pattern_upper = typeparam_upper(pattern, opt);

  // An unconstrained typeparam can match anything.
  if(pattern_upper == NULL)
    return MATCHTYPE_ACCEPT;

  // Otherwise, match the constraint.
  ok = is_x_match_bound(operand, pattern_upper, errorf, report_reject, opt);
  ast_free_unattached(pattern_upper);
  return ok;
}

static matchtype_t is_x_match_arrow(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  // T1 match upperbound(T2->T3)
  // ---
  // T1 match T2->T3
  ast_t* pattern_upper = viewpoint_upper(pattern, opt);

  if(pattern_upper == NULL)
  {
    if((errorf != NULL) && report_reject)
    {
      ast_error_frame(errorf, pattern,
        "%s cannot match %s: the pattern type has no upper bounds",
        ast_print_type(operand, opt->strtab), ast_print_type(pattern, opt->strtab));
    }

    return MATCHTYPE_REJECT;
  }

  matchtype_t ok = is_x_match_bound(operand, pattern_upper, errorf,
    report_reject, opt);
  ast_free_unattached(pattern_upper);
  return ok;
}

// is_extractable copies the combining rules of this function and the
// functions it calls. A change to those rules must change it too.
static matchtype_t is_x_match_x(ast_t* operand, ast_t* pattern,
  errorframe_t* errorf, bool report_reject, pass_opt_t* opt)
{
  if(ast_id(pattern) == TK_DONTCARETYPE)
    return MATCHTYPE_ACCEPT;

  switch(ast_id(pattern))
  {
    case TK_UNIONTYPE:
      return is_x_match_union(operand, pattern, errorf, report_reject, opt);

    case TK_ISECTTYPE:
      return is_x_match_isect(operand, pattern, errorf, report_reject, opt);

    case TK_TUPLETYPE:
      return is_x_match_tuple(operand, pattern, errorf, report_reject, opt);

    case TK_NOMINAL:
      return is_x_match_nominal(operand, pattern, errorf, report_reject, opt);

    case TK_TYPEPARAMREF:
      return is_x_match_typeparam(operand, pattern, errorf, report_reject,
        opt);

    case TK_ARROW:
      return is_x_match_arrow(operand, pattern, errorf, report_reject, opt);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(pattern);
      if(unfolded == NULL)
        return MATCHTYPE_REJECT;

      matchtype_t ok = is_x_match_x(operand, unfolded, errorf, report_reject,
        opt);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_FUNTYPE:
      return MATCHTYPE_DENY_CAP;

    default:
      pony_assert(0);
      return MATCHTYPE_DENY_CAP;
  }
}

matchtype_t is_matchtype(ast_t* operand, ast_t* pattern, errorframe_t* errorf,
  pass_opt_t* opt)
{
  return is_x_match_x(operand, pattern, errorf, true, opt);
}

// The combining rules below mirror is_x_match_x and the functions it calls,
// except for an intersection operand. A change to those rules must change
// these too.
matchtype_t is_extractable(ast_t* operand, ast_t* pattern, pass_opt_t* opt)
{
  // As in is_matchtype, the pattern's unions, intersections and aliases are
  // taken apart before the operand's, so that the intersection rule below
  // applies under them.
  switch(ast_id(pattern))
  {
    case TK_DONTCARETYPE:
      return MATCHTYPE_ACCEPT;

    case TK_UNIONTYPE:
      return match_union_pattern(operand, pattern, is_extractable, NULL, opt);

    case TK_ISECTTYPE:
    {
      matchtype_t ok = MATCHTYPE_ACCEPT;

      for(ast_t* child = ast_child(pattern);
        child != NULL;
        child = ast_sibling(child))
      {
        matchtype_t r = is_extractable(operand, child, opt);

        if((r == MATCHTYPE_DENY_CAP) || (r == MATCHTYPE_DENY_NODESC))
          return r;

        if(r == MATCHTYPE_REJECT)
          ok = MATCHTYPE_REJECT;
      }

      return ok;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(pattern);

      if(unfolded == NULL)
        return MATCHTYPE_REJECT;

      matchtype_t r = is_extractable(operand, unfolded, opt);
      ast_free_unattached(unfolded);
      return r;
    }

    default: {}
  }

  switch(ast_id(operand))
  {
    case TK_UNIONTYPE:
    {
      matchtype_t ok = MATCHTYPE_REJECT;

      for(ast_t* child = ast_child(operand);
        child != NULL;
        child = ast_sibling(child))
      {
        matchtype_t r = is_extractable(child, pattern, opt);

        if((r == MATCHTYPE_DENY_CAP) || (r == MATCHTYPE_DENY_NODESC))
          return r;

        if(r == MATCHTYPE_ACCEPT)
          ok = MATCHTYPE_ACCEPT;
      }

      return ok;
    }

    case TK_ISECTTYPE:
    {
      matchtype_t ok = MATCHTYPE_REJECT;

      for(ast_t* child = ast_child(operand);
        child != NULL;
        child = ast_sibling(child))
      {
        matchtype_t r = is_extractable(child, pattern, opt);

        if(r == MATCHTYPE_ACCEPT)
          return r;

        if(r != MATCHTYPE_REJECT)
          ok = r;
      }

      return ok;
    }

    case TK_TUPLETYPE:
    {
      if((ast_id(pattern) != TK_TUPLETYPE) ||
        (ast_childcount(operand) != ast_childcount(pattern)))
        break;

      ast_t* operand_child = ast_child(operand);
      ast_t* pattern_child = ast_child(pattern);

      while(operand_child != NULL)
      {
        matchtype_t r = is_extractable(operand_child, pattern_child, opt);

        if(r != MATCHTYPE_ACCEPT)
          return r;

        operand_child = ast_sibling(operand_child);
        pattern_child = ast_sibling(pattern_child);
      }

      return MATCHTYPE_ACCEPT;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(operand);

      if(unfolded == NULL)
        break;

      matchtype_t r = is_extractable(unfolded, pattern, opt);
      ast_free_unattached(unfolded);
      return r;
    }

    default: {}
  }

  bool saved = in_extractable;
  in_extractable = true;
  matchtype_t r = is_x_match_x(operand, pattern, NULL, false, opt);
  in_extractable = saved;
  return r;
}

matchtype_t is_matchtype_with_consumed_pattern(ast_t* operand, ast_t* pattern, errorframe_t* errorf,
  pass_opt_t* opt)
{
  ast_t* consumed_pattern = consume_binding_type(pattern, opt);
  if (consumed_pattern == NULL)
  {
    if((errorf != NULL) && is_binding_type_maybe_unique_only(pattern, opt))
    {
      ast_error_frame(errorf, pattern,
        "the pattern type, or an element of it, is iso^ or trn^ for some "
        "type arguments or receiver, and a pattern can't have such a type");
    }

    return MATCHTYPE_REJECT;
  }

  matchtype_t rslt = is_x_match_x(operand, consumed_pattern, errorf, true, opt);

  // TODO discuss with joe
  if (consumed_pattern != pattern)
    ast_free_unattached(consumed_pattern);

  return rslt;
}
