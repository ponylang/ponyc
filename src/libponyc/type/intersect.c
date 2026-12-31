#include "intersect.h"
#include "alias.h"
#include "assemble.h"
#include "cap.h"
#include "guard.h"
#include "isect.h"
#include "overlap.h"
#include "subtype.h"
#include "type_assume.h"
#include "typealias.h"
#include "viewpoint.h"
#include "../ast/printbuf.h"
#include "../ast/stringtab.h"
#include "../ast/token.h"
#include "../pkg/package.h"
#include "../../libponyrt/mem/pool.h"
#include <stdlib.h>
#include <string.h>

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
  type_unfold_members(TK_ISECTTYPE, branch, &members, &owned);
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
    type_split_members(type, &split->members, &owned);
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
      type_append_members(opt, all, one, true, &join);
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
