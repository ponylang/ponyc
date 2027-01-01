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

static guard_rel_t takes_fewer_3val(ast_t* sub, ast_t* super, pass_opt_t* opt)
{
  ast_t* c_sub = consume_type(sub, TK_NONE, false, NULL, opt);
  ast_t* c_super = consume_type(super, TK_NONE, false, NULL, opt);
  guard_rel_t fewer = GUARD_REL_NO;

  if((c_sub != NULL) && (c_super != NULL))
  {
    fewer = guard_is_subtype_3val(c_sub, super, opt);

    if(fewer != GUARD_REL_NO)
      fewer = guard_rel_and(fewer,
        guard_rel_not(guard_is_subtype_3val(c_super, sub, opt)));
  }

  ast_free_unattached(c_sub);
  ast_free_unattached(c_super);
  return fewer;
}

bool takes_fewer(ast_t* sub, ast_t* super, pass_opt_t* opt)
{
  return takes_fewer_3val(sub, super, opt) == GUARD_REL_YES;
}

static guard_rel_t is_exact_subtype(ast_t* sub, ast_t* super, pass_opt_t* opt)
{
  bool stopped = false;

  if(is_subtype_exact_dontcare_noting_guard(sub, super, &stopped, opt))
    return GUARD_REL_YES;

  return stopped ? GUARD_REL_INDETERMINATE : GUARD_REL_NO;
}

// Whether `a` stands for `b` too in an intersection. For parameters, so does
// one that takes fewer arguments. For those of eq methods, equivalent types
// count as one.
static guard_rel_t stands_for(ast_t* a, ast_t* b, isect_use_t use,
  pass_opt_t* opt)
{
  bool undecided = false;

  if(type_same_tree(a, b) || guard_type_is_more_specific(a, b, &undecided, opt))
    return GUARD_REL_YES;

  guard_rel_t stands;

  if(use != ISECT_OF_RESULTS)
  {
    stands = takes_fewer_3val(a, b, opt);

    if((stands != GUARD_REL_YES) && ((use == ISECT_OF_EQ_PARAMS) ?
      types_are_equivalent(a, b, opt) : guard_types_merge(a, b, opt)))
      stands = GUARD_REL_YES;
  } else {
    stands = is_exact_subtype(a, b, opt);

    if((stands != GUARD_REL_NO) && !guard_types_merge(a, b, opt))
      stands = guard_rel_and(stands,
        guard_rel_not(is_exact_subtype(b, a, opt)));
  }

  if((stands != GUARD_REL_NO) &&
    viewpoint_erases_declared_unsat_origin(b, a, opt))
    return GUARD_REL_NO;

  return ((stands == GUARD_REL_NO) && undecided) ? GUARD_REL_INDETERMINATE :
    stands;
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
  if(ast_id(a) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(a);
    bool exclude = (unfolded != NULL) && caps_exclude(unfolded, b);
    ast_free_unattached(unfolded);
    return exclude;
  }

  if(ast_id(a) == TK_ISECTTYPE)
  {
    for(ast_t* c = ast_child(a); c != NULL; c = ast_sibling(c))
    {
      if(caps_exclude(c, b))
        return true;
    }

    return false;
  }

  if((ast_id(b) == TK_ISECTTYPE) || (ast_id(b) == TK_TYPEALIASREF))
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
static guard_rel_t decides_cap(ast_t* type, astlist_t* members,
  ast_t* concrete, pass_opt_t* opt)
{
  guard_rel_t decides = GUARD_REL_YES;

  for(astlist_t* m = members; m != NULL; m = astlist_next(m))
  {
    ast_t* member = astlist_data(m);
    ast_t* narrow = with_cap_of(type,
      (concrete != NULL) ? concrete : nominal_below_views(member));
    guard_rel_t fits = guard_is_subtype_3val(narrow, member, opt);

    if((fits != GUARD_REL_NO) &&
      viewpoint_erases_declared_unsat_origin(member, narrow, opt))
      fits = GUARD_REL_NO;

    ast_free_unattached(narrow);
    decides = guard_rel_and(decides, fits);

    if(decides == GUARD_REL_NO)
      return decides;
  }

  return decides;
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
// `*undecided` is set if ponyc can't tell for a member.
static ast_t* member_that_decides_cap(astlist_t* members, ast_t** concrete,
  bool* undecided, pass_opt_t* opt)
{
  *concrete = NULL;
  *undecided = false;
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

    guard_rel_t rel = decides_cap(member, members, *concrete, opt);

    if(rel != GUARD_REL_YES)
    {
      *undecided = *undecided || (rel == GUARD_REL_INDETERMINATE);
      continue;
    }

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

// What is known of two types.
typedef enum pair_t
{
  PAIR_UNKNOWN,
  PAIR_NO,
  PAIR_YES,
  PAIR_UNDECIDED
} pair_t;

// The types that branches consist of, and what is known of each two of them.
// Each answer is computed once.
typedef struct isect_table_t
{
  ast_t** members;
  size_t count;

  // The first place where the program has each member.
  size_t* places;

  // count * count answers: whether the first type stands for the second one,
  // and whether no value has both.
  uint8_t* stands;
  uint8_t* apart;

  // For each member, the ones that stand for it, or NULL if that isn't known.
  size_t** standers;
  size_t* stander_counts;

  isect_use_t use;
  pass_opt_t* opt;
} isect_table_t;

static pair_t pair_stands(isect_table_t* t, size_t a, size_t b)
{
  uint8_t* answer = &t->stands[(a * t->count) + b];

  if(*answer == PAIR_UNKNOWN)
  {
    switch((a == b) ? GUARD_REL_YES :
      stands_for(t->members[a], t->members[b], t->use, t->opt))
    {
      case GUARD_REL_YES: *answer = PAIR_YES; break;
      case GUARD_REL_NO: *answer = PAIR_NO; break;
      default: *answer = PAIR_UNDECIDED;
    }
  }

  return (pair_t)*answer;
}

// Whether no value has both types. For a result, it doesn't count if that's
// only because of capabilities. Two types can be apart even if ponyc can't tell
// whether one stands for the other.
static pair_t pair_apart(isect_table_t* t, size_t a, size_t b)
{
  if(a > b)
    return pair_apart(t, b, a);

  uint8_t* answer = &t->apart[(a * t->count) + b];

  if(*answer != PAIR_UNKNOWN)
    return (pair_t)*answer;

  ast_t* x = t->members[a];
  ast_t* y = t->members[b];
  *answer = PAIR_NO;

  if((pair_stands(t, a, b) != PAIR_YES) && (pair_stands(t, b, a) != PAIR_YES) &&
    !types_are_equivalent(x, y, t->opt))
  {
    overlap_t overlap = could_overlap(x, y, t->opt);

    if((overlap == OVERLAP_NO) ||
      ((t->use != ISECT_OF_RESULTS) && caps_exclude(x, y)))
      *answer = PAIR_YES;
    else if(overlap == OVERLAP_INDETERMINATE)
      *answer = PAIR_UNDECIDED;
  }

  return (pair_t)*answer;
}

// The members that stand for the one at `m`, which includes itself.
static size_t* pair_standers(isect_table_t* t, size_t m, size_t* count)
{
  if(t->standers[m] == NULL)
  {
    size_t* standers =
      (size_t*)ponyint_pool_alloc_size(t->count * sizeof(size_t));
    size_t n = 0;

    for(size_t x = 0; x < t->count; x++)
    {
      if(pair_stands(t, x, m) == PAIR_YES)
        standers[n++] = x;
    }

    t->standers[m] = standers;
    t->stander_counts[m] = n;
  }

  *count = t->stander_counts[m];
  return t->standers[m];
}

// One type of each union: an intersection, as indexes of a table.
typedef struct isect_branch_t
{
  size_t* members;
  size_t count;
} isect_branch_t;

static bool branch_has(isect_branch_t* branch, size_t m)
{
  for(size_t i = 0; i < branch->count; i++)
  {
    if(branch->members[i] == m)
      return true;
  }

  return false;
}

// Whether the branch has no value because of its members `a` and `b`. Another
// member can stand for one of them, such as a C iso for a C ref and a C val. So
// each member that stands for `a` must have no value with each one that stands
// for `b`. `later` says which types can still come into the branch. It can be
// NULL if none can.
static bool branch_pair_dead(isect_table_t* t, isect_branch_t* branch,
  const bool* later, size_t a, size_t b)
{
  if(pair_apart(t, a, b) != PAIR_YES)
    return false;

  size_t a_count;
  size_t b_count;
  size_t* for_a = pair_standers(t, a, &a_count);
  size_t* for_b = pair_standers(t, b, &b_count);

  for(size_t i = 0; i < a_count; i++)
  {
    size_t x = for_a[i];

    if(((later == NULL) || !later[x]) && !branch_has(branch, x))
      continue;

    for(size_t j = 0; j < b_count; j++)
    {
      size_t y = for_b[j];

      if((((later != NULL) && later[y]) || branch_has(branch, y)) &&
        (pair_apart(t, x, y) != PAIR_YES))
        return false;
    }
  }

  return true;
}

static bool branch_dead(isect_table_t* t, isect_branch_t* branch,
  const bool* later)
{
  for(size_t i = 0; i < branch->count; i++)
  {
    for(size_t j = i + 1; j < branch->count; j++)
    {
      if(branch_pair_dead(t, branch, later, branch->members[i],
        branch->members[j]))
        return true;
    }
  }

  return false;
}

// Adds a member, and leaves out what another member stands for. The members
// stay in the order of the table. Of two that stand for each other, the first
// one in the table stays, so the order in which they are added doesn't matter.
static void branch_add(isect_table_t* t, isect_branch_t* branch, size_t m)
{
  for(size_t i = 0; i < branch->count; i++)
  {
    size_t other = branch->members[i];

    if((pair_stands(t, other, m) == PAIR_YES) &&
      ((other <= m) || (pair_stands(t, m, other) != PAIR_YES)))
      return;
  }

  size_t left = 0;

  for(size_t i = 0; i < branch->count; i++)
  {
    if(pair_stands(t, m, branch->members[i]) != PAIR_YES)
      branch->members[left++] = branch->members[i];
  }

  size_t at = left;

  while((at > 0) && (branch->members[at - 1] > m))
  {
    branch->members[at] = branch->members[at - 1];
    at--;
  }

  branch->members[at] = m;
  branch->count = left + 1;
}

// Whether ponyc can't tell if one of the members stands for another one, or if
// two of them have a value together. It doesn't matter for a tuple and what is
// combined with it, because that goes position by position.
static bool branch_undecided(isect_table_t* t, isect_branch_t* branch)
{
  bool has_tuple = false;

  for(size_t i = 0; i < branch->count; i++)
    has_tuple = has_tuple ||
      (ast_id(t->members[branch->members[i]]) == TK_TUPLETYPE);

  for(size_t i = 0; i < branch->count; i++)
  {
    size_t a = branch->members[i];

    if(has_tuple && ((ast_id(t->members[a]) == TK_TUPLETYPE) ||
      is_top_type(t->members[a], true, t->opt)))
      continue;

    for(size_t j = 0; j < branch->count; j++)
    {
      size_t b = branch->members[j];

      if((pair_stands(t, a, b) == PAIR_UNDECIDED) ||
        (pair_stands(t, b, a) == PAIR_UNDECIDED) ||
        (pair_apart(t, a, b) == PAIR_UNDECIDED))
        return true;
    }
  }

  return false;
}

static bool branch_same(isect_branch_t* a, isect_branch_t* b)
{
  return (a->count == b->count) &&
    (memcmp(a->members, b->members, a->count * sizeof(size_t)) == 0);
}

// The members of `branch` as a type, in the order in which the program has
// them. The caller frees it.
static ast_t* branch_type(isect_table_t* t, isect_branch_t* branch, ast_t* from)
{
  ast_t* type = ast_from(from, TK_ISECTTYPE);
  size_t last = 0;

  for(size_t n = 0; n < branch->count; n++)
  {
    size_t next = branch->count;

    for(size_t i = 0; i < branch->count; i++)
    {
      size_t place = t->places[branch->members[i]];

      if(((n == 0) || (place > last)) && ((next == branch->count) ||
        (place < t->places[branch->members[next]])))
        next = i;
    }

    last = t->places[branch->members[next]];
    ast_append(type, ast_dup(t->members[branch->members[next]]));
  }

  return type;
}

// What a branch gives, or a tuple, if one part of it gives `a` and another part
// gives `b`. A part without a value leaves none for the whole. But if a part
// has too many combinations, that's always an error, so it doesn't depend on
// the order of the parts.
static isect_t isect_in_branch(isect_t a, isect_t b)
{
  return (a > b) ? a : b;
}

// What a union of branches gives, if one gives `a` and another one `b`. A
// branch without a value doesn't count.
static isect_t isect_of_branches(isect_t a, isect_t b)
{
  if((a == ISECT_NO_VALUE) || (b == ISECT_NO_VALUE))
    return (a == ISECT_NO_VALUE) ? b : a;

  return (a > b) ? a : b;
}

static int compare_names(const void* a, const void* b)
{
  return strcmp(*(const char* const*)a, *(const char* const*)b);
}

// Adds the package of each nominal type in `type` to `buf`. Types in different
// packages can have the same name. The name of the package comes first, because
// its id depends on the order of the `use` commands. Two packages can have the
// same name too.
static void print_packages(printbuf_t* buf, ast_t* type, pass_opt_t* opt)
{
  if(ast_id(type) == TK_NOMINAL)
  {
    ast_t* module = ast_nearest((ast_t*)ast_data(type), TK_MODULE);
    printbuf(buf, "@%s:%s", overlap_package_key(module, opt),
      module_name(module));
  }

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
    print_packages(buf, c, opt);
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
    print_packages(one, astlist_data(m), opt);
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

typedef struct named_member_t
{
  ast_t* type;
  const char* name;
  size_t place;
} named_member_t;

static int compare_named_members(const void* a, const void* b)
{
  const named_member_t* x = (const named_member_t*)a;
  const named_member_t* y = (const named_member_t*)b;
  int order = strcmp(x->name, y->name);

  if((order != 0) || (x->place == y->place))
    return order;

  return (x->place < y->place) ? -1 : 1;
}

// Puts each type in `types` in the table once, in an order that doesn't depend
// on how the program writes them. `indexes` gets the index of each one.
static void table_init(isect_table_t* t, astlist_t* types, size_t* indexes,
  isect_use_t use, pass_opt_t* opt)
{
  size_t total = astlist_length(types);
  size_t size = total * sizeof(named_member_t);
  named_member_t* named = (named_member_t*)ponyint_pool_alloc_size(size);
  size_t n = 0;

  for(astlist_t* m = types; m != NULL; m = astlist_next(m))
  {
    astlist_t* one = astlist_push(NULL, astlist_data(m));
    named[n].type = astlist_data(m);
    named[n].name = name_of_members(one, 1, opt);
    named[n].place = n;
    n++;
    astlist_free(one);
  }

  qsort(named, n, sizeof(named_member_t), compare_named_members);
  memset(t, 0, sizeof(isect_table_t));
  t->use = use;
  t->opt = opt;

  // The same types have the same name, so they are next to each other.
  size_t first = 0;

  for(size_t i = 0; i < n; i++)
  {
    if((i > 0) && (named[i].name != named[i - 1].name))
      first = t->count;

    size_t at = first;

    while((at < t->count) && !type_same_tree(named[at].type, named[i].type))
      at++;

    indexes[named[i].place] = at;

    if(at == t->count)
      named[t->count++] = named[i];
  }

  t->members = (ast_t**)ponyint_pool_alloc_size(t->count * sizeof(ast_t*));
  t->places = (size_t*)ponyint_pool_alloc_size(t->count * sizeof(size_t));
  t->standers = (size_t**)ponyint_pool_alloc_size(t->count * sizeof(size_t*));
  t->stander_counts =
    (size_t*)ponyint_pool_alloc_size(t->count * sizeof(size_t));
  t->stands = (uint8_t*)ponyint_pool_alloc_size(t->count * t->count);
  t->apart = (uint8_t*)ponyint_pool_alloc_size(t->count * t->count);
  memset(t->standers, 0, t->count * sizeof(size_t*));
  memset(t->stands, PAIR_UNKNOWN, t->count * t->count);
  memset(t->apart, PAIR_UNKNOWN, t->count * t->count);

  for(size_t i = 0; i < t->count; i++)
  {
    t->members[i] = named[i].type;
    t->places[i] = named[i].place;
  }

  ponyint_pool_free_size(size, named);
}

static void table_free(isect_table_t* t)
{
  for(size_t i = 0; i < t->count; i++)
  {
    if(t->standers[i] != NULL)
      ponyint_pool_free_size(t->count * sizeof(size_t), t->standers[i]);
  }

  ponyint_pool_free_size(t->count * sizeof(ast_t*), t->members);
  ponyint_pool_free_size(t->count * sizeof(size_t), t->places);
  ponyint_pool_free_size(t->count * sizeof(size_t*), t->standers);
  ponyint_pool_free_size(t->count * sizeof(size_t), t->stander_counts);
  ponyint_pool_free_size(t->count * t->count, t->stands);
  ponyint_pool_free_size(t->count * t->count, t->apart);
}

// One of the types that are intersected. An intersection in a union is one
// member. It can stand for a type that none of its own members stands for.
typedef struct split_type_t
{
  // The indexes of its members in the table.
  size_t* members;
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

// Several types, split into the branches of their intersection.
typedef struct isect_split_t
{
  // The types, without those that another one stands for.
  ast_t* whole;

  // What the types in the table are part of.
  astlist_t* owned;

  isect_table_t table;

  // At most INTERSECT_MAX_BRANCHES. NULL if `whole` has a single type.
  isect_branch_t* branches;
  size_t count;

  // The most members that a branch can have.
  size_t width;

  // ISECT_TYPE if there are branches. Each can still turn out to have no value.
  isect_t found;
} isect_split_t;

static void branches_free(isect_split_t* split, isect_branch_t* branches,
  size_t count)
{
  for(size_t j = 0; j < count; j++)
    ponyint_pool_free_size(split->width * sizeof(size_t), branches[j].members);
}

// Adds each branch that `branch` gives with a member of `type` to `to`, which
// has `*count` of them. Returns false if there are too many.
static bool split_branch(isect_split_t* split, isect_branch_t* branch,
  split_type_t* type, const bool* later, isect_branch_t* to, size_t* count)
{
  isect_table_t* t = &split->table;

  for(size_t m = 0; m < type->count; m++)
  {
    isect_branch_t one;
    one.members =
      (size_t*)ponyint_pool_alloc_size(split->width * sizeof(size_t));
    one.count = branch->count;

    for(size_t i = 0; i < branch->count; i++)
      one.members[i] = branch->members[i];

    branch_add(t, &one, type->members[m]);
    bool keep = !branch_dead(t, &one, later);

    for(size_t j = 0; keep && (j < *count); j++)
      keep = !branch_same(&to[j], &one);

    if(!keep || (*count == INTERSECT_MAX_BRANCHES))
    {
      branches_free(split, &one, 1);

      if(keep)
        return false;

      continue;
    }

    to[(*count)++] = one;
  }

  return true;
}

// Splits the types in `split->whole` into branches.
static void split_whole(isect_split_t* split, isect_use_t use, pass_opt_t* opt)
{
  size_t type_count = ast_childcount(split->whole);
  size_t types_size = type_count * sizeof(split_type_t);
  split_type_t* types = (split_type_t*)ponyint_pool_alloc_size(types_size);
  astlist_t* members = NULL;
  size_t total = 0;
  size_t n = 0;

  for(ast_t* type = ast_child(split->whole); type != NULL;
    type = ast_sibling(type))
  {
    astlist_t* own = NULL;
    type_split_members(type, &own, &split->owned);
    types[n].count = astlist_length(own);
    types[n].name = name_of_members(own, types[n].count, opt);
    total += types[n++].count;

    for(astlist_t* m = own; m != NULL; m = astlist_next(m))
      members = astlist_push(members, astlist_data(m));

    astlist_free(own);
  }

  members = astlist_reverse(members);
  size_t indexes_size = total * sizeof(size_t);
  size_t* indexes = (size_t*)ponyint_pool_alloc_size(indexes_size);
  isect_table_t* table = &split->table;
  table_init(table, members, indexes, use, opt);
  astlist_free(members);
  total = 0;

  for(size_t i = 0; i < type_count; i++)
  {
    types[i].members = &indexes[total];
    total += types[i].count;
  }

  // The number of branches on the way depends on the order of the types. So
  // take them in one that doesn't depend on how the program writes them. It
  // doesn't matter for two types.
  if(type_count > 2)
    qsort(types, type_count, sizeof(split_type_t), compare_split_types);

  size_t size = INTERSECT_MAX_BRANCHES * sizeof(isect_branch_t);
  isect_branch_t* from = (isect_branch_t*)ponyint_pool_alloc_size(size);
  isect_branch_t* to = (isect_branch_t*)ponyint_pool_alloc_size(size);
  size_t later_size = table->count * sizeof(bool);
  bool* later = (bool*)ponyint_pool_alloc_size(later_size);
  bool few = true;
  split->width = type_count;
  from[0].members = (size_t*)ponyint_pool_alloc_size(
    split->width * sizeof(size_t));
  from[0].count = 0;
  split->count = 1;

  for(size_t i = 0; few && (i < type_count); i++)
  {
    memset(later, 0, later_size);

    for(size_t k = i + 1; k < type_count; k++)
    {
      for(size_t m = 0; m < types[k].count; m++)
        later[types[k].members[m]] = true;
    }

    size_t added = 0;

    for(size_t j = 0; few && (j < split->count); j++)
      few = split_branch(split, &from[j], &types[i], later, to, &added);

    branches_free(split, from, split->count);
    isect_branch_t* last = from;
    from = to;
    to = last;
    split->count = added;
  }

  if(!few)
    split->found = ISECT_TOO_MANY;
  else
    split->found = (split->count > 0) ? ISECT_TYPE : ISECT_NO_VALUE;

  split->branches = from;
  ponyint_pool_free_size(size, to);
  ponyint_pool_free_size(later_size, later);
  ponyint_pool_free_size(indexes_size, indexes);
  ponyint_pool_free_size(types_size, types);
}

// Splits the intersection of the `count` types in `types` into branches.
static void split_init(isect_split_t* split, isect_use_t use, ast_t** types,
  size_t count, pass_opt_t* opt)
{
  memset(split, 0, sizeof(isect_split_t));
  split->whole = ast_from(types[0], TK_ISECTTYPE);
  split->found = ISECT_TYPE;

  // A type that another one stands for doesn't count, also if it has a member
  // that has no intersection with a member of the other one.
  for(size_t i = 0; i < count; i++)
  {
    bool add = true;
    ast_t* child = ast_child(split->whole);

    while(add && (child != NULL))
    {
      ast_t* next = ast_sibling(child);

      if(stands_for(child, types[i], use, opt) == GUARD_REL_YES)
        add = false;
      else if(stands_for(types[i], child, use, opt) == GUARD_REL_YES)
        ast_remove(child);

      child = next;
    }

    if(add)
      ast_append(split->whole, ast_dup(types[i]));
  }

  if(ast_childcount(split->whole) > 1)
    split_whole(split, use, opt);
}

static void split_free(isect_split_t* split)
{
  if(split->branches != NULL)
  {
    branches_free(split, split->branches, split->count);
    ponyint_pool_free_size(INTERSECT_MAX_BRANCHES * sizeof(isect_branch_t),
      split->branches);
    table_free(&split->table);
  }

  for(astlist_t* o = split->owned; o != NULL; o = astlist_next(o))
    ast_free_unattached(astlist_data(o));

  astlist_free(split->owned);
  ast_free_unattached(split->whole);
}

static isect_t split_type(isect_split_t* split, isect_use_t use, ast_t* scope,
  ast_t** result, pass_opt_t* opt);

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
  size_t splits_size = slots * sizeof(isect_split_t);
  isect_split_t* splits = (isect_split_t*)ponyint_pool_alloc_size(splits_size);
  isect_t found = ISECT_TYPE;

  // Making the types takes much longer than splitting them. So find out first
  // if a position has no value or too many combinations. That doesn't find it
  // inside a tuple at a position.
  for(size_t i = 0; i < slots; i++)
  {
    for(size_t t = 0; t < count; t++)
      elems[t] = (t < tuple_count) ? ast_childidx(types[t], i) : types[t];

    split_init(&splits[i], use, elems, count, opt);
    found = isect_in_branch(found, splits[i].found);
  }

  ast_t* tuple = ast_from(types[0], TK_TUPLETYPE);
  bool make = found < ISECT_NO_VALUE;

  // Go on if a position has no value, because a later one can have too many
  // combinations. If not, the order of the positions would matter.
  for(size_t i = 0; make && (found != ISECT_TOO_MANY) && (i < slots); i++)
  {
    ast_t* elem;
    isect_t r = split_type(&splits[i], use, ast_childidx(types[0], i), &elem,
      opt);

    if(r == ISECT_TYPE)
      ast_append(tuple, elem);

    found = isect_in_branch(found, r);
  }

  for(size_t i = 0; i < slots; i++)
    split_free(&splits[i]);

  ponyint_pool_free_size(splits_size, splits);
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

      for(ast_t* c = ast_child(branch); c != NULL; c = ast_sibling(c))
      {
        if(could_overlap(c, tuple, opt) == OVERLAP_NO)
          found = ISECT_NO_VALUE;
      }

      ast_append(branch, tuple);
    }
  }

  ponyint_pool_free_size(size, types);
  return found;
}

// Sets `*narrow` to the types of `branch` with the capability of a value that
// has all of them, because an intersection can't have members with different
// ones. For an I1 val and an I2 box, that's val. If one of the types is a
// class, it's the only one that's left: an Array[U8] ref for a Seq[U8] ref and
// an Array[U8] box. `*narrow` is NULL if member_that_decides_cap is, or if the
// narrowed types have no value together. The caller frees it. Returns
// ISECT_UNDECIDED if ponyc can't tell.
static isect_t narrow_caps(pass_opt_t* opt, isect_use_t use, ast_t* branch,
  ast_t** narrow)
{
  *narrow = NULL;
  astlist_t* members = NULL;
  astlist_t* owned = NULL;
  type_unfold_members(TK_ISECTTYPE, branch, &members, &owned);
  ast_t* concrete;
  bool undecided;
  ast_t* decides = member_that_decides_cap(members, &concrete, &undecided, opt);
  isect_t found = ISECT_TYPE;

  if((decides != NULL) && (concrete != NULL))
  {
    *narrow = ast_from(branch, TK_ISECTTYPE);
    ast_append(*narrow, with_cap_of(decides, concrete));
  } else if(decides != NULL) {
    // A type can stand for another one now that both have one capability. A
    // nested intersection stays whole, because it can stand for a type that
    // none of its members stands for.
    ast_t* all = ast_from(branch, TK_ISECTTYPE);
    astlist_t* types = NULL;

    for(ast_t* c = ast_child(branch); c != NULL; c = ast_sibling(c))
      ast_append(all, narrow_member(c, decides));

    for(ast_t* c = ast_child(all); c != NULL; c = ast_sibling(c))
      types = astlist_append(types, c);

    size_t size = ast_childcount(all) * sizeof(size_t);
    size_t* indexes = (size_t*)ponyint_pool_alloc_size(size);
    isect_branch_t one = {(size_t*)ponyint_pool_alloc_size(size), 0};
    isect_table_t table;
    table_init(&table, types, indexes, use, opt);

    for(size_t i = 0; i < ast_childcount(all); i++)
      branch_add(&table, &one, indexes[i]);

    if(!branch_dead(&table, &one, NULL))
    {
      *narrow = branch_type(&table, &one, branch);

      if(branch_undecided(&table, &one))
        found = ISECT_UNDECIDED;
    }

    table_free(&table);
    ponyint_pool_free_size(size, one.members);
    ponyint_pool_free_size(size, indexes);
    astlist_free(types);
    ast_free_unattached(all);
  } else if(undecided) {
    found = ISECT_UNDECIDED;
  }

  astlist_free(members);

  for(astlist_t* o = owned; o != NULL; o = astlist_next(o))
    ast_free_unattached(astlist_data(o));

  astlist_free(owned);
  return found;
}

// Sets `*result` to the intersection of the types in `branch`.
static isect_t intersect_branch(pass_opt_t* opt, isect_use_t use,
  ast_t* branch, ast_t** result)
{
  *result = NULL;
  isect_t found = intersect_tuples_of_branch(opt, use, branch);

  if(found != ISECT_TYPE)
    return found;

  ast_t* narrow = NULL;

  if(ast_childcount(branch) > 1)
    found = narrow_caps(opt, use, branch, &narrow);

  if(found != ISECT_TYPE)
  {
    ast_free_unattached(narrow);
    return found;
  }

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

// Sets `*result` to the union of the types that the branches of `split` give.
static isect_t split_type(isect_split_t* split, isect_use_t use, ast_t* scope,
  ast_t** result, pass_opt_t* opt)
{
  *result = NULL;

  if(split->found != ISECT_TYPE)
    return split->found;

  // Copies have the scope of the node that they were copied from. That's a part
  // of `split` here.
  if(split->branches == NULL)
  {
    *result = ast_dup(ast_child(split->whole));
    ast_set_scope(*result, ast_parent(scope));
    return ISECT_TYPE;
  }

  ast_t* all = ast_from(split->whole, TK_UNIONTYPE);
  isect_t found = ISECT_NO_VALUE;

  for(size_t j = 0; j < split->count; j++)
  {
    ast_t* branch = branch_type(&split->table, &split->branches[j],
      split->whole);
    ast_t* one;
    isect_t r = intersect_branch(opt, use, branch, &one);

    if(branch_undecided(&split->table, &split->branches[j]))
      r = isect_in_branch(r, ISECT_UNDECIDED);

    if(r == ISECT_TYPE)
    {
      join_t join = {false, false};
      type_append_members(opt, all, one, true, &join);

      if(join.conflict)
        r = ISECT_CONFLICT;
    }

    // `one` has the scope of `branch`.
    ast_free_unattached(one);
    ast_free_unattached(branch);
    found = isect_of_branches(found, r);
  }

  if((found == ISECT_TYPE) && (ast_childcount(all) == 1))
  {
    ast_t* child = ast_pop(all);
    ast_free_unattached(all);
    all = child;
  }

  if((found == ISECT_TYPE) && !isect_types_valid(all, opt))
    found = ISECT_CONFLICT;

  if(found != ISECT_TYPE)
  {
    ast_free_unattached(all);
    return found;
  }

  ast_set_scope(all, ast_parent(scope));
  *result = all;
  return ISECT_TYPE;
}

isect_t type_intersect_all(pass_opt_t* opt, isect_use_t use, ast_t** types,
  size_t count, ast_t** result)
{
  isect_split_t split;
  split_init(&split, use, types, count, opt);
  isect_t found = split_type(&split, use, types[0], result, opt);
  split_free(&split);
  return found;
}
