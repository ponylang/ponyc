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

// The cases of several viewpoints multiply. With more than this, it's an error.
#define INTERSECT_MAX_CAP_CASES 1024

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
    stands = guard_is_exact_subtype_3val(a, b, opt);

    if((stands != GUARD_REL_NO) && !guard_types_merge(a, b, opt))
      stands = guard_rel_and(stands,
        guard_rel_not(guard_is_exact_subtype_3val(b, a, opt)));
  }

  if((stands != GUARD_REL_NO) &&
    viewpoint_erases_declared_unsat_origin(b, a, opt))
    return GUARD_REL_NO;

  return ((stands == GUARD_REL_NO) && undecided) ? GUARD_REL_INDETERMINATE :
    stands;
}

// Narrows `*cap` and `*eph` to the capability of a value that also has `other`
// and `other_eph`. Returns false if there is none, and `*cap` has no meaning
// then. Both must come from cap_aliasing. An iso^ or a trn^ counts as going
// only with itself, although its value also fits other capabilities.
static bool cap_meet(token_id* cap, token_id* eph, token_id other,
  token_id other_eph)
{
  if((*cap == other) && (*eph == other_eph))
    return true;

  if((*eph != TK_NONE) || (other_eph != TK_NONE))
    return false;

  if((other == TK_TAG) || ((other == TK_BOX) &&
    ((*cap == TK_TRN) || (*cap == TK_REF) || (*cap == TK_VAL))))
    return true;

  token_id first = *cap;
  *cap = other;
  return (first == TK_TAG) || ((first == TK_BOX) &&
    ((other == TK_TRN) || (other == TK_REF) || (other == TK_VAL)));
}

// The capabilities of several types together. A viewpoint origin can have
// several capabilities, but has the same one in all the types. So each case
// fixes the capability of every origin.
typedef struct cap_cases_t
{
  // The cases, the ones in which no value has all types, and the ones in which
  // ponyc can't tell.
  size_t cases;
  size_t dead;
  size_t undecided;

  // Whether a value with all types has `cap` and `eph` in each case that is
  // neither dead nor undecided.
  bool fixed;
  token_id cap;
  token_id eph;

  // For each type, whether a value with all of them always has its capability.
  bool* always;
  size_t count;

  // The capability of each type in one case, and whether it's known.
  token_id* caps;
  token_id* ephs;
  bool* known;

  // If not NULL, the types are from several positions of tuples, and this is
  // what has to have a value for the tuples to have one (see position_shape).
  // Then `dead` counts the cases in which the tuples have no value, and
  // `undecided`, `fixed`, `cap`, `eph` and `always` have no meaning.
  ast_t* shape;

  // Whether there are too many cases, whether there are none, because the type
  // parameter of a viewpoint can't have a type argument, and whether ponyc
  // can't tell that.
  bool too_many;
  bool none;
  bool maybe_none;

  pass_opt_t* opt;
} cap_cases_t;

// Whether `type` has a capability itself. In a tuple, each element has its own,
// and in a union, each member.
static bool has_own_cap(ast_t* type)
{
  ast_t* end = viewpoint_right_end(type);
  return (ast_id(end) == TK_NOMINAL) || (ast_id(end) == TK_TYPEPARAMREF);
}

// Counts a case, and reads the capability of each of `types` in it. Returns
// false if there are too many cases.
static bool read_cap_case(cap_cases_t* c, ast_t* types,
  const viewpoint_case_t* vcase)
{
  if(c->cases == INTERSECT_MAX_CAP_CASES)
  {
    c->too_many = true;
    return false;
  }

  c->cases++;
  size_t i = 0;

  for(ast_t* type = ast_child(types); type != NULL; type = ast_sibling(type))
  {
    c->known[i] = viewpoint_one_cap_in(type, vcase, &c->caps[i], &c->ephs[i],
      c->opt);
    i++;
  }

  return true;
}

// Narrows `*cap` and `*eph` to the capability of a value that also has the type
// at `i`. `*cap` must be TK_NONE for the first type. Returns false if there is
// no such value in this case. A capability that isn't known changes nothing.
static bool meet_type(cap_cases_t* c, size_t i, token_id* cap, token_id* eph)
{
  if(!c->known[i])
    return true;

  if(*cap != TK_NONE)
    return cap_meet(cap, eph, c->caps[i], c->ephs[i]);

  *cap = c->caps[i];
  *eph = c->ephs[i];
  return true;
}

static bool add_cap_case(ast_t* types, ast_t* none,
  const viewpoint_case_t* vcase, void* env)
{
  (void)none;
  cap_cases_t* c = (cap_cases_t*)env;
  token_id cap = TK_NONE;
  token_id eph = TK_NONE;
  bool undecided = false;

  if(!read_cap_case(c, types, vcase))
    return false;

  for(size_t i = 0; i < c->count; i++)
  {
    undecided = undecided || !c->known[i];

    if(!meet_type(c, i, &cap, &eph))
    {
      c->dead++;
      return true;
    }
  }

  if(undecided)
  {
    c->undecided++;
    return true;
  }

  if(c->cases == (c->dead + 1))
  {
    c->cap = cap;
    c->eph = eph;
  } else if((c->cap != cap) || (c->eph != eph)) {
    c->fixed = false;
  }

  for(size_t i = 0; i < c->count; i++)
    c->always[i] = c->always[i] && (c->caps[i] == cap) && (c->ephs[i] == eph);

  return true;
}

// Whether `shape` has no value in this case. A union, the combinations of a
// position, has none if all of them have none. A combination has none if its
// capabilities exclude each other or a position of a tuple in it has none.
static bool shape_dead(cap_cases_t* c, ast_t* shape)
{
  bool all = ast_id(shape) == TK_UNIONTYPE;
  token_id cap = TK_NONE;
  token_id eph = TK_NONE;

  for(ast_t* part = ast_child(shape); part != NULL; part = ast_sibling(part))
  {
    bool dead = (ast_id(part) == TK_INT) ?
      !meet_type(c, (size_t)ast_int(part)->low, &cap, &eph) :
      shape_dead(c, part);

    if(dead != all)
      return dead;
  }

  return all;
}

// Counts a case for types from several positions of tuples. It's dead if
// `c->shape` has no value in it.
static bool add_shape_case(ast_t* types, ast_t* none,
  const viewpoint_case_t* vcase, void* env)
{
  (void)none;
  cap_cases_t* c = (cap_cases_t*)env;

  if(!read_cap_case(c, types, vcase))
    return false;

  if(shape_dead(c, c->shape))
    c->dead++;

  return true;
}

// Adds the cases of `types`, a tuple. That keeps each type at its position.
static void add_cap_cases(cap_cases_t* c, ast_t* types)
{
  ast_t* split = NULL;

  for(ast_t* type = ast_child(types); (split == NULL) && (type != NULL);
    type = ast_sibling(type))
  {
    if((ast_id(type) == TK_ARROW) &&
      viewpoint_reifyarrow_left_pair(type, types, NULL, &split, NULL, c->opt))
      break;

    ast_t* end = viewpoint_right_end(type);

    if((ast_id(end) == TK_TYPEPARAMREF) && is_cap_set(type_start_cap(end)))
      viewpoint_reifytypeparam_pair(types, NULL, end, NULL, &split, NULL,
        c->opt);
  }

  if(split == NULL)
  {
    viewpoint_each_possible_case(types,
      (c->shape != NULL) ? add_shape_case : add_cap_case, c, c->opt);
    return;
  }

  for(ast_t* one = ast_child(split); !c->too_many && (one != NULL);
    one = ast_sibling(one))
    add_cap_cases(c, one);

  viewpoint_reify_free(split, NULL);
}

// Sets `c` to the cases of `members`. has_own_cap must be true for each.
// `shape` can be NULL. Free it with cap_cases_free.
static void cap_cases_init(cap_cases_t* c, astlist_t* members, ast_t* shape,
  pass_opt_t* opt)
{
  memset(c, 0, sizeof(cap_cases_t));
  c->shape = shape;
  c->fixed = true;
  c->count = astlist_length(members);
  c->always = (bool*)ponyint_pool_alloc_size(c->count * sizeof(bool));
  c->caps = (token_id*)ponyint_pool_alloc_size(c->count * sizeof(token_id));
  c->ephs = (token_id*)ponyint_pool_alloc_size(c->count * sizeof(token_id));
  c->known = (bool*)ponyint_pool_alloc_size(c->count * sizeof(bool));
  c->opt = opt;
  ast_t* types = ast_from(astlist_data(members), TK_TUPLETYPE);
  size_t i = 0;

  for(astlist_t* m = members; m != NULL; m = astlist_next(m))
  {
    c->always[i++] = true;
    bool undecided;
    c->none = viewpoint_type_has_declared_unsat(astlist_data(m), false,
      &undecided, opt) || viewpoint_no_typearg_fits(astlist_data(m)) || c->none;
    c->maybe_none = c->maybe_none || undecided;
    ast_append(types, ast_dup(astlist_data(m)));
  }

  if(!c->none && !c->maybe_none)
    add_cap_cases(c, types);

  ast_free_unattached(types);
}

static void cap_cases_free(cap_cases_t* c)
{
  ponyint_pool_free_size(c->count * sizeof(bool), c->always);
  ponyint_pool_free_size(c->count * sizeof(token_id), c->caps);
  ponyint_pool_free_size(c->count * sizeof(token_id), c->ephs);
  ponyint_pool_free_size(c->count * sizeof(bool), c->known);
}

// Whether no value has the capabilities of both `a` and `b`, such as ref and
// val, in any case.
static bool caps_exclude(ast_t* a, ast_t* b, pass_opt_t* opt)
{
  if((ast_id(a) == TK_NOMINAL) && (ast_id(b) == TK_NOMINAL))
  {
    token_id cap = type_cap(a);
    token_id eph = type_eph(a);
    token_id other = type_cap(b);
    token_id other_eph = type_eph(b);

    if(!is_cap_set(cap) && !is_cap_set(other))
    {
      cap_aliasing(&cap, &eph);
      cap_aliasing(&other, &other_eph);
      return !cap_meet(&cap, &eph, other, other_eph);
    }
  }

  astlist_t* all = NULL;
  astlist_t* members = NULL;
  astlist_t* owned = NULL;
  type_unfold_members(TK_ISECTTYPE, a, &all, &owned);
  type_unfold_members(TK_ISECTTYPE, b, &all, &owned);

  for(astlist_t* m = all; m != NULL; m = astlist_next(m))
  {
    if(has_own_cap(astlist_data(m)))
      members = astlist_append(members, astlist_data(m));
  }

  bool exclude = false;

  if(members != NULL)
  {
    cap_cases_t c;
    cap_cases_init(&c, members, NULL, opt);
    exclude = !c.too_many && (c.cases > 0) && (c.dead == c.cases);
    cap_cases_free(&c);
  }

  astlist_free(members);
  astlist_free(all);

  for(astlist_t* o = owned; o != NULL; o = astlist_next(o))
    ast_free_unattached(astlist_data(o));

  astlist_free(owned);
  return exclude;
}

// `nominal` with `cap` and `eph`, below the viewpoints of `views`, or below
// none if that's NULL. The caller frees it.
static ast_t* with_cap(ast_t* nominal, token_id cap, token_id eph,
  ast_t* views)
{
  ast_t* copy = ast_dup(nominal);
  type_clear_changes(copy);
  type_set_eph(copy, eph);
  type_set_start_cap(copy, cap);

  if((views == NULL) || (ast_id(views) != TK_ARROW))
    return copy;

  ast_t* arrow = ast_dup(views);
  ast_t* end = viewpoint_right_end(arrow);
  ast_replace(&end, copy);
  return arrow;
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

static bool same_view_type(ast_t* a, ast_t* b, void* env)
{
  (void)env;
  return type_assume_same(a, b, true);
}

// Whether `a` and `b` are below the same viewpoints.
static bool same_views(ast_t* a, ast_t* b)
{
  while((ast_id(a) == TK_ARROW) && (ast_id(b) == TK_ARROW))
  {
    if(!viewpoint_arrow_same_marks(a, b, same_view_type, NULL) ||
      !same_origin(ast_child(a), ast_child(b)))
      return false;

    a = ast_childidx(a, 1);
    b = ast_childidx(b, 1);
  }

  return (ast_id(a) != TK_ARROW) && (ast_id(b) != TK_ARROW);
}

// Whether `a` and `b` are nominal types with the same capability below the same
// viewpoints.
static bool same_written_cap(ast_t* a, ast_t* b)
{
  ast_t* x = viewpoint_right_end(a);
  ast_t* y = viewpoint_right_end(b);

  return (ast_id(x) == TK_NOMINAL) && (ast_id(y) == TK_NOMINAL) &&
    (type_cap(x) == type_cap(y)) && (type_eph(x) == type_eph(y)) &&
    same_views(a, b);
}

// Whether `a` and `b`, nominal types, are one type if they have the same
// capability. For eq methods, equivalent types count as one.
static bool same_class(ast_t* a, ast_t* b, isect_use_t use, pass_opt_t* opt)
{
  ast_t* x = with_cap(a, TK_VAL, TK_NONE, NULL);
  ast_t* y = with_cap(b, TK_VAL, TK_NONE, NULL);
  bool same = (use == ISECT_OF_EQ_PARAMS) ? types_are_equivalent(x, y, opt) :
    guard_types_merge(x, y, opt);
  ast_free_unattached(x);
  ast_free_unattached(y);
  return same;
}

// `type`, a member of an intersection, with this capability below these
// viewpoints. The caller frees it.
static ast_t* narrow_member(ast_t* type, token_id cap, token_id eph,
  ast_t* views)
{
  if(ast_id(type) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(type);
    ast_t* narrow = narrow_member(unfolded, cap, eph, views);
    ast_free_unattached(unfolded);
    return narrow;
  }

  if(ast_id(type) != TK_ISECTTYPE)
    return with_cap(viewpoint_right_end(type), cap, eph, views);

  ast_t* narrow = ast_from(type, TK_ISECTTYPE);

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
    ast_append(narrow, narrow_member(c, cap, eph, views));

  return narrow;
}

// What the members of an intersection become: nominal types with `cap` and
// `eph` below the viewpoints of `views`. `concrete` is the class among them, or
// NULL.
typedef struct narrowed_t
{
  // Whether all members stay as they are, because they always have the same
  // capability.
  bool uniform;

  // Whether nothing is narrowed, and type_join decides.
  bool join;

  ast_t* concrete;
  token_id cap;
  token_id eph;
  ast_t* views;
} narrowed_t;

// Whether a value with the narrowed type has each type in `members`.
static isect_t check_narrowed(astlist_t* members, narrowed_t* n,
  pass_opt_t* opt)
{
  guard_rel_t fits = GUARD_REL_YES;

  for(astlist_t* m = members; m != NULL; m = astlist_next(m))
  {
    ast_t* member = astlist_data(m);
    ast_t* narrow = with_cap(
      (n->concrete != NULL) ? n->concrete : viewpoint_right_end(member),
      n->cap, n->eph, n->views);
    fits = guard_rel_and(fits, guard_is_subtype_3val(narrow, member, opt));

    if(viewpoint_erases_declared_unsat_origin(member, narrow, opt))
      fits = GUARD_REL_NO;

    ast_free_unattached(narrow);

    if(fits == GUARD_REL_NO)
      return ISECT_CONFLICT;
  }

  return (fits == GUARD_REL_YES) ? ISECT_TYPE : ISECT_UNDECIDED;
}

// Finds what `members`, which have the cases `c`, become. They must be nominal
// types, directly or below viewpoints. same_written_cap isn't true for all.
static isect_t narrow_to_cases(astlist_t* members, cap_cases_t* c,
  narrowed_t* n, isect_use_t use, pass_opt_t* opt)
{
  bool uniform = true;
  size_t i = 0;

  for(astlist_t* m = members; m != NULL; m = astlist_next(m))
  {
    ast_t* end = viewpoint_right_end(astlist_data(m));
    uniform = uniform && c->always[i++];

    if(!is_concrete(end))
      continue;

    if(n->concrete == NULL)
    {
      n->concrete = end;
    } else if(!same_class(n->concrete, end, use, opt)) {
      n->join = true;
      return ISECT_TYPE;
    }
  }

  // If there is no case, only members that same_written_cap is true for are
  // fine.
  if(c->none)
    return ISECT_CONFLICT;

  if(c->maybe_none)
    return ISECT_UNDECIDED;

  if(c->fixed)
  {
    n->cap = c->cap;
    n->eph = c->eph;
    return check_narrowed(members, n, opt);
  }

  // If all members that always have the capability are below the same
  // viewpoints, the result is too. Its capability below them is the narrowest
  // one of those members.
  bool agree = true;
  i = 0;

  for(astlist_t* m = members; m != NULL; m = astlist_next(m))
  {
    if(!c->always[i++])
      continue;

    ast_t* end = viewpoint_right_end(astlist_data(m));
    token_id cap = type_cap(end);
    token_id eph = type_eph(end);
    cap_aliasing(&cap, &eph);

    if(n->views == NULL)
    {
      n->views = astlist_data(m);
      n->cap = cap;
      n->eph = eph;
    } else if(!same_views(n->views, astlist_data(m)) ||
      !cap_meet(&n->cap, &n->eph, cap, eph)) {
      agree = false;
    }
  }

  if((n->views != NULL) && agree)
    return check_narrowed(members, n, opt);

  // Interfaces and traits can keep different viewpoints that always give the
  // same capability. For one class, nothing says which viewpoint it has.
  n->uniform = uniform && (n->concrete == NULL);
  return n->uniform ? ISECT_TYPE : ISECT_CONFLICT;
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

  // For each member, the first one that same_written_cap is true for. And
  // count * count answers for those: whether no value has both capabilities.
  size_t* cap_groups;
  uint8_t* caps_apart;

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

// Whether no value has the capabilities of both types.
static bool pair_caps_apart(isect_table_t* t, size_t a, size_t b)
{
  a = t->cap_groups[a];
  b = t->cap_groups[b];
  uint8_t* answer = &t->caps_apart[(a * t->count) + b];

  if(*answer == PAIR_UNKNOWN)
    *answer = ((a != b) && caps_exclude(t->members[a], t->members[b],
      t->opt)) ? PAIR_YES : PAIR_NO;

  return *answer == PAIR_YES;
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
      ((t->use != ISECT_OF_RESULTS) && pair_caps_apart(t, a, b)))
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
  t->cap_groups = (size_t*)ponyint_pool_alloc_size(t->count * sizeof(size_t));
  t->caps_apart = (uint8_t*)ponyint_pool_alloc_size(t->count * t->count);
  memset(t->standers, 0, t->count * sizeof(size_t*));
  memset(t->stands, PAIR_UNKNOWN, t->count * t->count);
  memset(t->apart, PAIR_UNKNOWN, t->count * t->count);
  memset(t->caps_apart, PAIR_UNKNOWN, t->count * t->count);

  for(size_t i = 0; i < t->count; i++)
  {
    t->members[i] = named[i].type;
    t->places[i] = named[i].place;
    size_t group = 0;

    while((group < i) && ((t->cap_groups[group] != group) ||
      !same_written_cap(t->members[group], t->members[i])))
      group++;

    t->cap_groups[i] = group;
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
  ponyint_pool_free_size(t->count * sizeof(size_t), t->cap_groups);
  ponyint_pool_free_size(t->count * t->count, t->caps_apart);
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

// Sets `types` to the tuples in `branch`. If it has a tuple, the interfaces
// without methods follow: an Any val, for example, goes into the intersection
// of each element. Sets `*tuple_count` to the number of tuples, and returns the
// number of all types in `types`.
static size_t tuples_of_branch(ast_t* branch, ast_t** types,
  size_t* tuple_count, pass_opt_t* opt)
{
  size_t count = 0;

  for(ast_t* c = ast_child(branch); c != NULL; c = ast_sibling(c))
  {
    if(ast_id(c) == TK_TUPLETYPE)
      types[count++] = c;
  }

  *tuple_count = count;

  for(ast_t* c = ast_child(branch); (*tuple_count > 0) && (c != NULL);
    c = ast_sibling(c))
  {
    if(is_top_type(c, true, opt))
      types[count++] = c;
  }

  return count;
}

// Splits the intersection of the elements at position `i` of `types`, which are
// as for intersect_tuples.
static void split_position(isect_split_t* split, isect_use_t use,
  ast_t** types, size_t tuple_count, size_t count, size_t i, pass_opt_t* opt)
{
  size_t size = count * sizeof(ast_t*);
  ast_t** elems = (ast_t**)ponyint_pool_alloc_size(size);

  for(size_t t = 0; t < count; t++)
    elems[t] = (t < tuple_count) ? ast_childidx(types[t], i) : types[t];

  split_init(split, use, elems, count, opt);
  ponyint_pool_free_size(size, elems);
}

static void add_tuple_shape(ast_t* shape, isect_use_t use, ast_t** types,
  size_t tuple_count, size_t count, pass_opt_t* opt);

// Whether the capability of `type` can rule out a value for a tuple, together
// with those at other positions. For that, it must be the same one at each
// position. The type argument for an A can be a (C ref | C val), and then an
// (A, A) can have a C ref and a C val. But if an A has a constructor, it's
// always one type. That's so for each viewpoint origin.
static bool rules_out_values(ast_t* type, pass_opt_t* opt)
{
  if(!has_own_cap(type))
    return false;

  ast_t* end = viewpoint_right_end(type);

  if((ast_id(end) == TK_TYPEPARAMREF) && is_cap_set(type_start_cap(end)) &&
    !is_constructable((ast_t*)ast_data(end)))
    return false;

  // If ponyc can't tell whether an origin has a type argument, it can't tell
  // anything about the capability.
  bool undecided;
  viewpoint_type_has_declared_unsat(type, false, &undecided, opt);
  return !undecided;
}

static bool same_cap_type(ast_t* a, ast_t* b)
{
  return same_written_cap(a, b) || type_same_tree(a, b);
}

// What has to have a value for a position to have one: a union of its
// combinations. Each is an intersection of types, whose capabilities can
// exclude each other, and of unions, the positions of a tuple in it. NULL if
// the position always has a value.
static ast_t* position_shape(isect_split_t* split, isect_use_t use,
  pass_opt_t* opt)
{
  if(split->branches == NULL)
    return NULL;

  ast_t* shape = ast_from(split->whole, TK_UNIONTYPE);
  bool always = false;

  for(size_t j = 0; !always && (j < split->count); j++)
  {
    ast_t* branch = branch_type(&split->table, &split->branches[j],
      split->whole);
    ast_t* part = ast_from(branch, TK_ISECTTYPE);
    size_t size = ast_childcount(branch) * sizeof(ast_t*);
    ast_t** types = (ast_t**)ponyint_pool_alloc_size(size);
    size_t tuple_count;
    size_t count = tuples_of_branch(branch, types, &tuple_count, opt);

    if(tuple_count > 0)
      add_tuple_shape(part, use, types, tuple_count, count, opt);

    always = ast_child(part) == NULL;
    ast_t* first = NULL;
    astlist_t* members = NULL;
    astlist_t* owned = NULL;
    type_unfold_members(TK_ISECTTYPE, branch, &members, &owned);

    for(astlist_t* m = members; m != NULL; m = astlist_next(m))
    {
      ast_t* type = astlist_data(m);

      // An interface without methods is part of each position of the tuple.
      if(!rules_out_values(type, opt) ||
        ((tuple_count > 0) && is_top_type(type, true, opt)))
        continue;

      if(first == NULL)
        first = type;

      always = always && same_cap_type(first, type);
      ast_append(part, ast_dup(type));
    }

    astlist_free(members);

    for(astlist_t* o = owned; o != NULL; o = astlist_next(o))
      ast_free_unattached(astlist_data(o));

    astlist_free(owned);
    ponyint_pool_free_size(size, types);
    ast_free_unattached(branch);
    ast_append(shape, part);
  }

  if(!always)
    return shape;

  ast_free_unattached(shape);
  return NULL;
}

// Adds the shape of each position of the intersection of `types` to `shape`.
// `types` are as for intersect_tuples.
static void add_tuple_shape(ast_t* shape, isect_use_t use, ast_t** types,
  size_t tuple_count, size_t count, pass_opt_t* opt)
{
  for(size_t i = 0; i < ast_childcount(types[0]); i++)
  {
    isect_split_t split;
    split_position(&split, use, types, tuple_count, count, i, opt);
    ast_t* position = position_shape(&split, use, opt);

    if(position != NULL)
      ast_append(shape, position);

    split_free(&split);
  }
}

// Moves the types in `shape` to `cap_types`, and puts the index of each one in
// its place. Types with the same capability share an index. `scope` is for the
// types, because the nodes that they were copied from are gone.
static void number_types(ast_t* shape, astlist_t** cap_types, ast_t* scope)
{
  ast_t* part = ast_child(shape);

  while(part != NULL)
  {
    ast_t* next = ast_sibling(part);

    if((ast_id(part) == TK_UNIONTYPE) || (ast_id(part) == TK_ISECTTYPE))
    {
      number_types(part, cap_types, scope);
    } else {
      size_t i = 0;
      astlist_t* m = *cap_types;

      while((m != NULL) && !same_cap_type(astlist_data(m), part))
      {
        m = astlist_next(m);
        i++;
      }

      if(m == NULL)
      {
        ast_t* type = ast_dup(part);
        ast_set_scope(type, scope);
        *cap_types = astlist_append(*cap_types, type);
      }

      ast_replace(&part, ast_from_int(part, i));
    }

    part = next;
  }
}

// What a tuple gives if its positions together give `found`, ISECT_CONFLICT or
// ISECT_UNDECIDED. `open` is true for each position that gave no type. Even if
// each of those has a value in some case, there can be no case in which all of
// them have one. For a `T->`, one position can need a ref, and another one a
// val.
static isect_t intersect_open_positions(pass_opt_t* opt, isect_use_t use,
  isect_split_t* splits, const bool* open, size_t slots, ast_t* scope,
  isect_t found)
{
  astlist_t* cap_types = NULL;
  ast_t* shape = ast_from(splits[0].whole, TK_ISECTTYPE);

  for(size_t i = 0; i < slots; i++)
  {
    ast_t* position = open[i] ? position_shape(&splits[i], use, opt) : NULL;

    if(position != NULL)
      ast_append(shape, position);
  }

  number_types(shape, &cap_types, scope);

  if(cap_types != NULL)
  {
    cap_cases_t c;
    cap_cases_init(&c, cap_types, shape, opt);

    if(c.too_many)
      found = ISECT_TOO_MANY;
    else if((c.cases > 0) && (c.dead == c.cases))
      found = ISECT_NO_VALUE;

    cap_cases_free(&c);
  }

  for(astlist_t* m = cap_types; m != NULL; m = astlist_next(m))
    ast_free_unattached(astlist_data(m));

  astlist_free(cap_types);
  ast_free_unattached(shape);
  return found;
}

// Whether ponyc can prove that no value has all of `types`, which are as for
// intersect_tuples. Each position can have a value on its own, but only if a
// type parameter is a String for one position and a U16 for another one. A
// value with all of the types has both types of each pair of them. So this
// compares two tuples with one pair at each position: (A, A, B) and (B, C, C)
// for A, B and C. It misses a conflict that needs three types at one position.
static bool no_common_value(ast_t** types, size_t count, pass_opt_t* opt)
{
  ast_t* firsts = ast_from(types[0], TK_TUPLETYPE);
  ast_t* seconds = ast_from(types[0], TK_TUPLETYPE);

  for(size_t a = 0; a < count; a++)
  {
    for(size_t b = a + 1; b < count; b++)
    {
      ast_append(firsts, ast_dup(types[a]));
      ast_append(seconds, ast_dup(types[b]));
    }
  }

  ast_set_scope(firsts, ast_parent(types[0]));
  ast_set_scope(seconds, ast_parent(types[0]));
  bool none = could_overlap(firsts, seconds, opt) == OVERLAP_NO;
  ast_free_unattached(firsts);
  ast_free_unattached(seconds);
  return none;
}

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

  size_t splits_size = slots * sizeof(isect_split_t);
  isect_split_t* splits = (isect_split_t*)ponyint_pool_alloc_size(splits_size);
  bool* open = (bool*)ponyint_pool_alloc_size(slots * sizeof(bool));
  size_t open_count = 0;
  isect_t found = ISECT_TYPE;

  // Making the types takes much longer than splitting them. So find out first
  // if a position has no value or too many combinations. That doesn't find it
  // inside a tuple at a position.
  for(size_t i = 0; i < slots; i++)
  {
    split_position(&splits[i], use, types, tuple_count, count, i, opt);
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

    open[i] = r != ISECT_TYPE;
    open_count += open[i] ? 1 : 0;
    found = isect_in_branch(found, r);
  }

  // A result only drops a tuple for its types, not for their capabilities.
  if((use != ISECT_OF_RESULTS) && (open_count > 1) &&
    ((found == ISECT_CONFLICT) || (found == ISECT_UNDECIDED)))
    found = intersect_open_positions(opt, use, splits, open, slots,
      ast_parent(types[0]), found);

  // A branch with two tuples that have no value together never gets here.
  if((count > 2) &&
    ((found == ISECT_CONFLICT) || (found == ISECT_UNDECIDED)) &&
    no_common_value(types, count, opt))
    found = ISECT_NO_VALUE;

  for(size_t i = 0; i < slots; i++)
    split_free(&splits[i]);

  ponyint_pool_free_size(splits_size, splits);
  ponyint_pool_free_size(slots * sizeof(bool), open);

  if(found == ISECT_TYPE)
    *result = tuple;
  else
    ast_free_unattached(tuple);

  return found;
}

// Replaces the tuples in `branch`, and the interfaces without methods next to
// them, with their intersection. This takes all of them at once: an element
// such as (C ref | U8) has no intersection with an Any val, but the
// intersection of that element across all tuples can have one.
static isect_t intersect_tuples_of_branch(pass_opt_t* opt, isect_use_t use,
  ast_t* branch)
{
  size_t size = ast_childcount(branch) * sizeof(ast_t*);
  ast_t** types = (ast_t**)ponyint_pool_alloc_size(size);
  size_t tuple_count;
  size_t count = tuples_of_branch(branch, types, &tuple_count, opt);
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
// an Array[U8] box. `*narrow` is NULL if the types have that capability
// already, or if the narrowed types have no value together. The caller frees
// it. Sets `*complete` if `*narrow` is the intersection, so that nothing is
// left to join.
static isect_t narrow_caps(pass_opt_t* opt, isect_use_t use, ast_t* branch,
  ast_t** narrow, bool* complete)
{
  *narrow = NULL;
  *complete = false;
  astlist_t* members = NULL;
  astlist_t* owned = NULL;
  type_unfold_members(TK_ISECTTYPE, branch, &members, &owned);
  isect_t found = ISECT_TYPE;
  narrowed_t n = {false, true, NULL, TK_NONE, TK_NONE, NULL};
  bool own_caps = true;
  bool nominals = true;
  bool same = true;

  for(astlist_t* m = members; m != NULL; m = astlist_next(m))
  {
    own_caps = own_caps && has_own_cap(astlist_data(m));
    nominals = nominals &&
      (ast_id(viewpoint_right_end(astlist_data(m))) == TK_NOMINAL);
    same = same && same_written_cap(astlist_data(members), astlist_data(m));
  }

  if(own_caps && !same)
  {
    cap_cases_t c;
    cap_cases_init(&c, members, NULL, opt);

    if(c.too_many)
    {
      found = ISECT_TOO_MANY;
    } else if((c.cases > 0) && (c.dead == c.cases)) {
      found = (use == ISECT_OF_RESULTS) ? ISECT_CONFLICT : ISECT_NO_VALUE;
    } else if(c.dead > 0) {
      found = ISECT_CONFLICT;
    } else if(nominals) {
      n.join = false;
      found = (c.undecided > 0) ? ISECT_UNDECIDED :
        narrow_to_cases(members, &c, &n, use, opt);
    }

    cap_cases_free(&c);
  }

  if((found != ISECT_TYPE) || n.join)
  {
    // There is nothing to narrow.
  } else if(n.uniform) {
    // Two of them can be equivalent, such as a T->I1 ref and a U->I1 ref with
    // `U: T`. Both stay, because a further type can go with only one of them.
    *narrow = ast_from(branch, TK_ISECTTYPE);
    *complete = true;

    for(astlist_t* m = members; m != NULL; m = astlist_next(m))
      ast_append(*narrow, ast_dup(astlist_data(m)));
  } else if(n.concrete != NULL) {
    *narrow = ast_from(branch, TK_ISECTTYPE);
    ast_append(*narrow, with_cap(n.concrete, n.cap, n.eph, n.views));
  } else {
    // A type can stand for another one now that both have one capability. A
    // nested intersection stays whole, because it can stand for a type that
    // none of its members stands for.
    ast_t* all = ast_from(branch, TK_ISECTTYPE);
    astlist_t* types = NULL;

    for(ast_t* c = ast_child(branch); c != NULL; c = ast_sibling(c))
      ast_append(all, narrow_member(c, n.cap, n.eph, n.views));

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
  bool complete = false;

  if(ast_childcount(branch) > 1)
    found = narrow_caps(opt, use, branch, &narrow, &complete);

  if(found != ISECT_TYPE)
  {
    ast_free_unattached(narrow);
    return found;
  }

  if(complete)
  {
    *result = narrow;
    return ISECT_TYPE;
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

  if(found == ISECT_TYPE)
  {
    join_t join = {false, false};

    if(type_join_added_tuples(opt, all, &join) == GUARD_REL_INDETERMINATE)
      found = ISECT_UNDECIDED;
    else if(join.conflict)
      found = ISECT_CONFLICT;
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
