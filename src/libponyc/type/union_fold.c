#include "union_fold.h"
#include "alias.h"
#include "assemble.h"
#include "cap.h"
#include "member_graph.h"
#include "reify.h"
#include "subtype.h"
#include "typealias.h"
#include "viewpoint.h"
#include "../pass/expr.h"
#include "../../libponyrt/ds/fun.h"
#include "../../libponyrt/ds/hash.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <string.h>

// What a type is folded for.
typedef enum
{
  // A use of a value of the type (fold_value).
  FOLD_VALUE,

  // A place that can't have an ephemeral type (fold_as_held).
  FOLD_HELD,

  // The same for a new value that a step such as an alias makes
  // (fold_as_held_step).
  FOLD_HELD_STEP,

  // A type that an expression without a type of its own gets one from
  // (fold_as_expected).
  FOLD_EXPECTED,

  // Nothing changes. This only finds out how the members of a union compare as
  // values (value_all_hold).
  FOLD_NOTHING
} fold_use_t;

static bool is_held(fold_use_t use)
{
  return (use == FOLD_HELD) || (use == FOLD_HELD_STEP);
}

bool has_viewpoint_of_members(ast_t* type)
{
  bool viewed = false;

  while(ast_id(type) == TK_ARROW)
  {
    viewed = true;
    type = ast_childidx(type, 1);
  }

  if((ast_id(type) != TK_UNIONTYPE) && (ast_id(type) != TK_ISECTTYPE) &&
    (ast_id(type) != TK_TUPLETYPE))
    return false;

  if(viewed)
    return true;

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    if(has_viewpoint_of_members(child))
      return true;
  }

  return false;
}

// Whether `type` is an alias, or a viewpoint that can stand for another type
// (viewpoint_open). `this->A` is one type here.
static bool can_open(ast_t* type)
{
  return (ast_id(type) == TK_TYPEALIASREF) || viewpoint_can_open(type);
}

// The type that `ref`, for which can_open is true, stands for. The aliases in
// it stay. NULL if it can't be opened. The caller frees the result.
static ast_t* open_ref(ast_t* ref, pass_opt_t* opt)
{
  return (ast_id(ref) == TK_ARROW) ? viewpoint_open(ref, opt) :
    typealias_unfold_nested(ref);
}

// `type` without the capability, the `!` and the `^` at its top, on its
// elements and on its members, and without the viewpoints there. Two types have
// the same base structure if they only differ in what code can do with a value.
// The caller frees the result.
static ast_t* base_structure(ast_t* type)
{
  while(ast_id(type) == TK_ARROW)
    type = ast_childidx(type, 1);

  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    {
      ast_t* result = ast_from(type, ast_id(type));

      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
        ast_append(result, base_structure(c));

      return result;
    }

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
    {
      ast_t* result = ast_dup(type);
      type_clear_changes(result);
      type_replace_cap_eph(result, TK_VAL, TK_NONE);
      return result;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* result = ast_dup(type);
      ast_setid(ast_childidx(result, 2), TK_NONE);
      ast_setid(ast_childidx(result, 3), TK_NONE);
      return result;
    }

    default:
      return ast_dup(type);
  }
}

// Whether no type arguments fit the type parameters that decide what
// capability `type`, a type parameter or a viewpoint, has. The type arguments
// of a nominal type don't.
static guard_rel_t has_no_instance(ast_t* type, pass_opt_t* opt)
{
  guard_rel_t result = GUARD_REL_NO;

  while(ast_id(type) == TK_ARROW)
  {
    result = guard_rel_or(result,
      has_no_instance(ast_child(type), opt));
    type = ast_childidx(type, 1);
  }

  if(ast_id(type) == TK_TYPEPARAMREF)
    result = guard_rel_or(result,
      type_has_unsatisfiable_typeparam(type, NULL, opt));

  return result;
}

// Whether `type` is an iso^ or a trn^, or has one as an element or a member,
// for all type arguments. For no type arguments at all, it isn't. A type that
// has one for all type arguments, but not always in the same place, counts as
// one that doesn't: then a union only keeps a member that it doesn't need.
static guard_rel_t always_ephemeral(ast_t* type, alias_memo_t** answers,
  pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
      if(!cap_series_ends_in_view(type))
      {
        token_id cap = type_cap(type);
        token_id eph = type_eph(type);
        cap_aliasing(&cap, &eph);
        return (eph == TK_EPHEMERAL) ? GUARD_REL_YES : GUARD_REL_NO;
      }
      /* fall through */

    case TK_TYPEPARAMREF:
    case TK_ARROW:
    {
      if(can_open(type))
        break;

      token_id caps[CAP_SPLIT_MAX];
      token_id ephs[CAP_SPLIT_MAX];
      int count = 0;

      if(!viewpoint_possible_caps(type, caps, ephs, &count, opt))
        return GUARD_REL_INDETERMINATE;

      for(int i = 0; i < count; i++)
      {
        cap_aliasing(&caps[i], &ephs[i]);

        if(ephs[i] != TK_EPHEMERAL)
          return GUARD_REL_NO;
      }

      if(count == 0)
        return GUARD_REL_NO;

      return guard_rel_not(has_no_instance(type, opt));
    }

    case TK_TYPEALIASREF:
      break;

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    {
      guard_rel_t result = GUARD_REL_NO;

      for(ast_t* c = ast_child(type); (c != NULL) &&
        (result != GUARD_REL_YES); c = ast_sibling(c))
        result = guard_rel_or(result, always_ephemeral(c, answers, opt));

      return result;
    }

    default:
      return GUARD_REL_NO;
  }

  guard_rel_t result;

  const void* known;

  if(alias_memo_get(*answers, type, &known))
    return (guard_rel_t)(uintptr_t)known;

  ast_t* opened = open_ref(type, opt);
  result = (opened != NULL) ? always_ephemeral(opened, answers, opt) :
    GUARD_REL_INDETERMINATE;
  ast_free_unattached(opened);
  alias_memo_add(answers, type, (const void*)(uintptr_t)result);
  return result;
}

// Whether a union that is folded for `use` can drop `type` if another member
// makes it redundant.
static guard_rel_t can_drop(ast_t* type, fold_use_t use, pass_opt_t* opt)
{
  if(!is_held(use))
    return GUARD_REL_YES;

  alias_memo_t* answers = NULL;
  guard_rel_t result = always_ephemeral(type, &answers, opt);
  alias_memo_free(answers);
  return result;
}

// What folding a type found out.
typedef struct found_t
{
  // The type changed.
  bool changed;

  // A union in it has members that this can't decide on.
  bool undecided;

  // A union in it has two members that are the same type, two equivalent
  // tuples, or a member that is a strict subtype of another one. That can be so
  // if nothing changed: see member_graph_dropped.
  bool related;

  // A union in it has two members for which one of these is undecided. The fold
  // can still decide which members to keep.
  bool may_be_related;
} found_t;

// One of the types that a union is made of once its aliases are open. No two
// members of a union are the same type.
typedef struct member_t
{
  // The unions in the elements and the members of this are folded.
  ast_t* type;

  // The definition of `type` if it's a nominal type, and otherwise NULL.
  ast_t* def;

  // Whether folding can drop this if another member makes it redundant.
  guard_rel_t droppable;

  // Folding the elements and the members of `type` was undecided.
  bool undecided;

  // Whether this is a strict subtype of a recursive alias in the union, as a
  // whole (members_cover).
  guard_rel_t covered;
} member_t;

// How two members of a union compare.
typedef struct relation_t
{
  // Whether the first one is a strict subtype of the second one.
  uint8_t strict;

  // Whether they can still be the same type.
  uint8_t undecided_same;
} relation_t;

struct members_t;

// A part of a union as it's written.
typedef struct part_t
{
  // The type as written.
  ast_t* written;

  // If `written` is an alias or a viewpoint, the members of what it stands for,
  // and which members of the union those are. If two parts have the same type,
  // the union has one member for both.
  const struct members_t* opened;
  size_t* index_of;

  // The size of `index_of`. The end of a fold can free `opened` before this.
  size_t index_count;

  // Otherwise, which member of the union this is.
  size_t member;
} part_t;

// What a union is made of, or a type that isn't a union, which is its own only
// member.
typedef struct members_t
{
  size_t part_count;
  part_t* parts;
  size_t count;

  // The space for members, from before it's known which ones are the same type.
  size_t space;
  member_t* list;

  // The relation of members i and j is at (i * space) + j. NULL for as long as
  // no two members are related.
  relation_t* relations;

  // Two parts have the same type, or part of it.
  bool repeats;

  // Folding changed a part by itself. This isn't about members, because two
  // parts can have the same member although only one of them changed.
  bool changed;

  // See found_t.
  bool related;
  bool may_be_related;
} members_t;

// What is known about an alias or a viewpoint. A fold makes one record for each
// of them. Each union that names it copies the relations from the record. So in
// a chain of aliases that each name the one below, a level only compares its
// own members with those of the levels below.
typedef struct opened_ref_t
{
  ast_t* ref;
  size_t hash;

  // What `ref` stands for, and its members.
  ast_t* body;
  members_t members;

  // If `is_folded`, what folding `body` found out, and the result if that isn't
  // the same as `body`.
  bool is_folded;
  found_t found;
  ast_t* folded;
} opened_ref_t;

static void members_free(members_t* members)
{
  size_t space = members->space;

  for(size_t i = 0; i < members->count; i++)
    ast_free_unattached(members->list[i].type);

  for(size_t i = 0; i < members->part_count; i++)
  {
    part_t* part = &members->parts[i];

    if(part->index_of != NULL)
      ponyint_pool_free_size(part->index_count * sizeof(size_t),
        part->index_of);
  }

  ponyint_pool_free_size(space * sizeof(member_t), members->list);

  if(members->relations != NULL)
    ponyint_pool_free_size(space * space * sizeof(relation_t),
      members->relations);

  ponyint_pool_free_size(members->part_count * sizeof(part_t),
    members->parts);
}

static size_t opened_ref_hash(opened_ref_t* r)
{
  return r->hash;
}

static bool opened_ref_cmp(opened_ref_t* a, opened_ref_t* b)
{
  return (a->hash == b->hash) && type_same_tree(a->ref, b->ref);
}

static void opened_ref_free(opened_ref_t* r)
{
  members_free(&r->members);
  ast_free(r->ref);
  ast_free_unattached(r->body);
  ast_free_unattached(r->folded);
  POOL_FREE(opened_ref_t, r);
}

DECLARE_HASHMAP(opened_refs, opened_refs_t, opened_ref_t);
DEFINE_HASHMAP(opened_refs, opened_refs_t, opened_ref_t, opened_ref_hash,
  opened_ref_cmp, opened_ref_free);

typedef struct fold_t
{
  fold_use_t use;
  opened_refs_t opened;

  // The caller doesn't need to know whether the result is undecided.
  bool ignores_undecided;

  // Equivalent tuples stay apart.
  bool keeps_tuples;

  // The type in progress has what an alias stands for in place of the alias,
  // and typealias_unfold makes that alias flat.
  bool replaced_flat;
  pass_opt_t* opt;
} fold_t;

static void fold_start(fold_t* fold, fold_use_t use, pass_opt_t* opt)
{
  unfold_scope_begin();
  opened_refs_init(&fold->opened, 0);
  fold->use = use;
  fold->ignores_undecided = false;
  fold->keeps_tuples = false;
  fold->replaced_flat = false;
  fold->opt = opt;
}

static void fold_end(fold_t* fold)
{
  opened_refs_destroy(&fold->opened);
  unfold_scope_end();
}

static void fold_type(fold_t* fold, ast_t** astp, found_t* found);

static void members_make(members_t* members, fold_t* fold, ast_t* type,
  bool unrelated);

static bool has_nothing_to_fold(fold_t* fold, ast_t* ref);

static void members_cover(members_t* members, fold_t* fold);

// The record for `ref`, for which can_open is true, or NULL if it can't be
// opened.
static opened_ref_t* get_opened(fold_t* fold, ast_t* ref)
{
  opened_ref_t key;
  memset(&key, 0, sizeof(opened_ref_t));
  key.ref = ref;
  key.hash = type_tree_hash(ref);
  size_t index = HASHMAP_UNKNOWN;
  opened_ref_t* known = opened_refs_get(&fold->opened, &key, &index);

  if(known != NULL)
    return known;

  ast_t* body = open_ref(ref, fold->opt);

  if(body == NULL)
    return NULL;

  known = POOL_ALLOC(opened_ref_t);
  *known = key;
  known->ref = ast_dup(ref);
  known->body = body;
  bool outer = fold->replaced_flat;
  members_make(&known->members, fold, body, has_nothing_to_fold(fold, ref));
  fold->replaced_flat = outer;
  opened_refs_put(&fold->opened, known);
  return known;
}

bool defs_are_unrelated(ast_t* def, ast_t* other)
{
  return (def != NULL) && (other != NULL) && (def != other) &&
    (ast_id(other) != TK_TRAIT) && (ast_id(other) != TK_INTERFACE);
}

// Whether `sub` is a subtype of `super`, two members of one union.
static guard_rel_t member_is_subtype(member_t* sub, member_t* super,
  pass_opt_t* opt)
{
  if(defs_are_unrelated(sub->def, super->def))
    return GUARD_REL_NO;

  return guard_is_exact_subtype_3val(sub->type, super->type, opt);
}

// Compares `a` and `b`. Returns whether they are the same type. If they aren't,
// sets `ab` and `ba`, the relations in both directions.
static bool compare_members(fold_t* fold, member_t* a, member_t* b,
  relation_t* ab, relation_t* ba)
{
  pass_opt_t* opt = fold->opt;
  memset(ab, 0, sizeof(relation_t));
  memset(ba, 0, sizeof(relation_t));

  if(type_same_tree(a->type, b->type))
    return true;

  // What a member that stays is a subtype of makes no difference. The subtype
  // check can't compare a viewpoint of a tuple, a union or an intersection.
  if(((a->droppable == GUARD_REL_NO) && (b->droppable == GUARD_REL_NO)) ||
    has_viewpoint_of_members(a->type) || has_viewpoint_of_members(b->type))
    return false;

  // An expected type only leaves out a member for another one with the same
  // base structure. Find that out first: an undecided subtype check between two
  // members that don't have it makes no difference.
  guard_rel_t comparable = GUARD_REL_YES;

  if(fold->use == FOLD_EXPECTED)
  {
    // Each lambda type in the source has its own definition.
    if((a->def != b->def) && (a->def != NULL) && (b->def != NULL) &&
      (!is_lambda_type_def(a->def) || !is_lambda_type_def(b->def)))
      return false;

    ast_t* a_base = base_structure(a->type);
    ast_t* b_base = base_structure(b->type);
    comparable = guard_equivalent_types_merge_as_written_3val(a_base, b_base,
      opt);
    ast_free_unattached(a_base);
    ast_free_unattached(b_base);

    if(comparable == GUARD_REL_NO)
      return false;
  }

  guard_rel_t a_sub = member_is_subtype(a, b, opt);
  guard_rel_t b_sub = member_is_subtype(b, a, opt);
  ab->strict = (uint8_t)guard_rel_and(comparable,
    guard_rel_and(a_sub, guard_rel_not(b_sub)));
  ba->strict = (uint8_t)guard_rel_and(comparable,
    guard_rel_and(b_sub, guard_rel_not(a_sub)));

  // A viewpoint through a type parameter that no type argument can fit, or for
  // which that isn't known, has to stay, so that it can be checked.
  if((ab->strict != GUARD_REL_NO) &&
    viewpoint_erases_declared_unsat_origin(a->type, b->type, opt))
    ab->strict = GUARD_REL_NO;

  if((ba->strict != GUARD_REL_NO) &&
    viewpoint_erases_declared_unsat_origin(b->type, a->type, opt))
    ba->strict = GUARD_REL_NO;

  guard_rel_t same = guard_rel_and(a_sub, b_sub);

  if(same != GUARD_REL_NO)
    same = guard_rel_and(same, guard_equivalent_types_merge_as_written_3val(
      a->type, b->type, opt));

  ab->undecided_same = ba->undecided_same = same == GUARD_REL_INDETERMINATE;
  return same == GUARD_REL_YES;
}

// Sets how members i and j of `members` compare, in both directions.
static void members_relate(members_t* members, size_t i, size_t j,
  relation_t ij, relation_t ji)
{
  if((ij.strict == GUARD_REL_NO) && (ji.strict == GUARD_REL_NO) &&
    (ij.undecided_same == 0))
    return;

  size_t space = members->space;

  if(members->relations == NULL)
  {
    size_t size = space * space * sizeof(relation_t);
    members->relations = (relation_t*)ponyint_pool_alloc_size(size);
    memset(members->relations, 0, size);
  }

  members->relations[(i * space) + j] = ij;
  members->relations[(j * space) + i] = ji;

  if((ij.strict == GUARD_REL_YES) || (ji.strict == GUARD_REL_YES))
    members->related = true;
  else
    members->may_be_related = true;
}

// Adds `m`, and takes its type, to `members`, unless that has the same type
// already. Returns its index. If `m` is member `from_index` of `from`,
// `from_member` has the index in `from` of each member of `members` that is in
// both, or SIZE_MAX. What is known in `from` isn't compared again. `same` has
// the index of each member that has been added. If it isn't NULL, no two
// members are related, and only the same type can be in `members` twice.
static size_t members_add(members_t* members, fold_t* fold, member_t* m,
  const members_t* from, size_t from_index, const size_t* from_member,
  alias_memo_t* same)
{
  size_t index = members->count;

  if(same != NULL)
  {
    const void* found;

    if(alias_memo_get(same, m->type, &found))
    {
      ast_free_unattached(m->type);
      members->repeats = true;
      members->related = true;
      return (size_t)(uintptr_t)found;
    }

    alias_memo_put(same, m->type, (const void*)(uintptr_t)index);
    members->list[index] = *m;
    members->count++;
    return index;
  }

  // Compare `m` with every member first. If it's one of them, it has no
  // relations of its own.
  size_t size = (index + 1) * 2 * sizeof(relation_t);
  relation_t* pairs = (relation_t*)ponyint_pool_alloc_size(size);
  memset(pairs, 0, size);
  size_t found = index;

  for(size_t i = 0; (found == index) && (i < index); i++)
  {
    relation_t* to = &pairs[i * 2];
    relation_t* back = &pairs[(i * 2) + 1];
    size_t known = (from != NULL) ? from_member[i] : SIZE_MAX;

    if(known == SIZE_MAX)
    {
      if(compare_members(fold, m, &members->list[i], to, back))
        found = i;
    }
    else if(from->relations != NULL)
    {
      *to = from->relations[(from_index * from->space) + known];
      *back = from->relations[(known * from->space) + from_index];
    }
  }

  if(found == index)
  {
    for(size_t i = 0; i < index; i++)
      members_relate(members, index, i, pairs[i * 2], pairs[(i * 2) + 1]);

    members->list[index] = *m;
    members->count++;
  } else {
    ast_free_unattached(m->type);
    members->repeats = true;
    members->related = true;
  }

  ponyint_pool_free_size(size, pairs);
  return found;
}

static void members_add_part(members_t* members, fold_t* fold, part_t* part,
  alias_memo_t* same)
{
  if(part->opened == NULL)
  {
    member_t m;
    memset(&m, 0, sizeof(member_t));
    m.type = ast_dup(part->written);
    found_t inside = {false, false, false, false};

    if(!can_open(m.type) && (fold->use != FOLD_NOTHING))
      fold_type(fold, &m.type, &inside);

    if(ast_id(m.type) == TK_NOMINAL)
      m.def = (ast_t*)ast_data(m.type);

    m.droppable = can_drop(m.type, fold->use, fold->opt);
    m.undecided = inside.undecided;
    members->changed = members->changed || inside.changed;
    members->related = members->related || inside.related;
    members->may_be_related = members->may_be_related || inside.may_be_related;
    part->member = members_add(members, fold, &m, NULL, 0, NULL, same);
    return;
  }

  const members_t* opened = part->opened;
  size_t size = members->space * sizeof(size_t);
  size_t* from_member = (size_t*)ponyint_pool_alloc_size(size);
  size_t* index_of = (size_t*)ponyint_pool_alloc_size(
    opened->count * sizeof(size_t));

  for(size_t i = 0; i < members->space; i++)
    from_member[i] = SIZE_MAX;

  for(size_t i = 0; i < opened->count; i++)
  {
    member_t m = opened->list[i];
    m.type = ast_dup(m.type);
    index_of[i] = members_add(members, fold, &m, opened, i, from_member, same);
    from_member[index_of[i]] = i;
  }

  ponyint_pool_free_size(size, from_member);
  part->index_of = index_of;
  part->index_count = opened->count;
  members->repeats = members->repeats || opened->repeats;
  members->changed = members->changed || opened->changed;
  members->related = members->related || opened->related;
  members->may_be_related = members->may_be_related ||
    opened->may_be_related;
}

// How many parts `type`, a member of a union or a union, has.
static size_t count_parts(ast_t* type)
{
  if(ast_id(type) != TK_UNIONTYPE)
    return 1;

  size_t count = 0;

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
    count += count_parts(c);

  return count;
}

static void find_parts(members_t* members, fold_t* fold, ast_t* type)
{
  if(ast_id(type) == TK_UNIONTYPE)
  {
    for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      find_parts(members, fold, c);

    return;
  }

  part_t* part = &members->parts[members->part_count++];
  memset(part, 0, sizeof(part_t));
  part->written = type;

  if(can_open(type))
  {
    opened_ref_t* opened = get_opened(fold, type);

    if(opened != NULL)
      part->opened = &opened->members;
  }

  members->space += (part->opened != NULL) ? part->opened->count : 1;
}

// Finds out what `type` is made of. `type` has to stay as long as `members`. If
// `unrelated`, no two of the members are related.
static void members_make(members_t* members, fold_t* fold, ast_t* type,
  bool unrelated)
{
  memset(members, 0, sizeof(members_t));
  members->parts = (part_t*)ponyint_pool_alloc_size(
    count_parts(type) * sizeof(part_t));
  find_parts(members, fold, type);
  size_t space = members->space;
  members->list = (member_t*)ponyint_pool_alloc_size(space * sizeof(member_t));
  alias_memo_t* same = unrelated ? alias_memo_create() : NULL;

  for(size_t i = 0; i < members->part_count; i++)
    members_add_part(members, fold, &members->parts[i], same);

  alias_memo_free(same);

  if(!unrelated && ((fold->use == FOLD_VALUE) || (fold->use == FOLD_NOTHING)))
    members_cover(members, fold);
}

// Whether a member can be a strict subtype of another one.
static bool may_drop(members_t* members)
{
  return (members->relations != NULL) &&
    (members->related || members->may_be_related);
}

static member_graph_t* members_graph(members_t* members)
{
  member_graph_t* graph = member_graph_make(members->count);

  for(size_t i = 0; i < members->count; i++)
  {
    // Without a relation, a covered member makes no difference for the others.
    bool covered = members->list[i].covered == GUARD_REL_YES;
    member_graph_set_droppable(graph, i, members->list[i].droppable);

    for(size_t j = 0; j < members->count; j++)
    {
      if((i != j) && !covered && (members->list[j].covered != GUARD_REL_YES))
        member_graph_set_strict(graph, i, j, (guard_rel_t)
          members->relations[(i * members->space) + j].strict);
    }
  }

  return graph;
}

// Sets `dropped` for each member that the union doesn't need, and returns
// whether this can't decide on one.
static bool members_drop(members_t* members, bool merges, bool* dropped)
{
  bool undecided = false;
  member_graph_t* graph = may_drop(members) ? members_graph(members) : NULL;

  for(size_t i = 0; i < members->count; i++)
  {
    guard_rel_t rel = members->list[i].covered;

    if((graph != NULL) && (rel != GUARD_REL_YES))
      rel = guard_rel_or(rel, member_graph_dropped(graph, i));

    dropped[i] = rel == GUARD_REL_YES;
    undecided = undecided || (rel == GUARD_REL_INDETERMINATE) ||
      (!dropped[i] && members->list[i].undecided);
  }

  if(graph == NULL)
    return undecided;

  member_graph_free(graph);

  // Without `merges`, both members stay whether they're the same type or not.
  if(!merges)
    return undecided;

  for(size_t i = 0; i < members->count; i++)
  {
    for(size_t j = i + 1; !dropped[i] && (j < members->count); j++)
    {
      if(!dropped[j] && (members->relations[(i * members->space) + j]
        .undecided_same != 0))
        undecided = true;
    }
  }

  return undecided;
}

// A part of the result. At first the parts of the union itself. An alias in
// which something changes is replaced by its own parts.
typedef struct result_part_t
{
  const part_t* part;

  // If `part` is open, the index in the union of each of its members, and
  // otherwise that of the one member.
  size_t* index_of;
  size_t member;
  struct result_part_t* next;
} result_part_t;

// Makes the parts of `from` into parts of the result, before `next`. `index_of`
// has the index in the union for each member of `from`, or NULL if `from` is
// what the union is made of. `seen` has the aliases that are parts of the
// result already. Such an alias adds nothing again, unless `keep_repeats`.
static result_part_t* result_parts(const members_t* from,
  const size_t* index_of, bool keep_repeats, alias_memo_t** seen,
  result_part_t* next)
{
  result_part_t* first = next;
  result_part_t** tail = &first;

  for(size_t i = 0; i < from->part_count; i++)
  {
    const part_t* part = &from->parts[i];
    const void* ignored;

    if(part->opened != NULL)
    {
      if(!keep_repeats && alias_memo_get(*seen, part->written, &ignored))
        continue;

      alias_memo_add(seen, part->written, NULL);
    }

    result_part_t* r = POOL_ALLOC(result_part_t);
    memset(r, 0, sizeof(result_part_t));
    r->part = part;

    if(part->opened != NULL)
    {
      size_t count = part->opened->count;
      r->index_of = (size_t*)ponyint_pool_alloc_size(count * sizeof(size_t));

      for(size_t j = 0; j < count; j++)
      {
        size_t index = part->index_of[j];
        r->index_of[j] = (index_of != NULL) ? index_of[index] : index;
      }
    } else {
      r->member = (index_of != NULL) ? index_of[part->member] : part->member;
    }

    r->next = next;
    *tail = r;
    tail = &r->next;
  }

  return first;
}

static void result_part_free(result_part_t* r)
{
  if(r->index_of != NULL)
    ponyint_pool_free_size(r->part->opened->count * sizeof(size_t),
      r->index_of);

  POOL_FREE(result_part_t, r);
}

// Records that what `ref` stands for takes its place in a folded type.
static void note_replaced(fold_t* fold, ast_t* ref)
{
  if((ast_id(ref) == TK_TYPEALIASREF) && typealias_unfolds_flat(ref))
    fold->replaced_flat = true;
}

// Whether `ref`, an alias or a viewpoint, is a recursive alias or a viewpoint
// of one. Any other one is only a name for its members.
static bool is_recursive_ref(ast_t* ref)
{
  ast_t* end = viewpoint_right_end(ref);
  return (ast_id(end) == TK_TYPEALIASREF) &&
    typealias_is_recursive((ast_t*)ast_data(end));
}

// Adds one to `count` for each member of each alias in the list `parts`. If
// `recursive`, only counts recursive aliases, and looks for those in the other
// ones too. Frees `parts` then.
static void count_aliases(result_part_t* parts, bool recursive, size_t* count,
  alias_memo_t** seen)
{
  while(parts != NULL)
  {
    result_part_t* r = parts;
    result_part_t* next = r->next;

    if(r->index_of != NULL)
    {
      if(!recursive || is_recursive_ref(r->part->written))
      {
        for(size_t i = 0; i < r->part->opened->count; i++)
          count[r->index_of[i]]++;
      } else {
        next = result_parts(r->part->opened, r->index_of, false, seen, next);
      }
    }

    if(recursive)
      result_part_free(r);

    parts = next;
  }
}

// Appends what is left of the union to `result`. An alias stays if nothing in
// it changed. If `merges`, a type stays only once. If two recursive aliases
// have it, neither of them stays an alias, so that their order doesn't matter.
static void members_append(fold_t* fold, members_t* members,
  const bool* dropped, bool merges, ast_t* result)
{
  size_t count = members->count;
  size_t size = count * sizeof(size_t);
  size_t* recursive = (size_t*)ponyint_pool_alloc_size(size);
  size_t* aliases = (size_t*)ponyint_pool_alloc_size(size);
  memset(recursive, 0, size);
  alias_memo_t* seen = NULL;

  if(merges)
  {
    count_aliases(result_parts(members, NULL, false, &seen, NULL), true,
      recursive, &seen);
    alias_memo_free(seen);
    seen = NULL;
  }

  // An alias that repeats in the union itself stays if the union keeps members
  // that are the same type. In what an alias stands for, it could double the
  // size of the type with each level of aliases.
  result_part_t* parts = result_parts(members, NULL, !merges, &seen, NULL);
  bool again = true;

  while(again)
  {
    // Decide on all aliases before opening one.
    memset(aliases, 0, size);
    count_aliases(parts, false, aliases, NULL);
    again = false;

    for(result_part_t** p = &parts; *p != NULL; )
    {
      result_part_t* r = *p;
      bool opens = false;

      if(r->index_of != NULL)
      {
        const members_t* opened = r->part->opened;
        bool is_name = !is_recursive_ref(r->part->written);
        opens = opened->changed || (merges && opened->repeats);

        for(size_t i = 0; !opens && (i < opened->count); i++)
        {
          size_t index = r->index_of[i];
          opens = dropped[index] ||
            (merges && ((recursive[index] > 1) ||
            (is_name && (aliases[index] > 1))));
        }
      }

      if(!opens)
      {
        p = &r->next;
        continue;
      }

      note_replaced(fold, r->part->written);
      *p = result_parts(r->part->opened, r->index_of, false, &seen, r->next);

      // The new parts wait for the next round.
      while(*p != r->next)
        p = &(*p)->next;

      result_part_free(r);
      again = true;
    }
  }

  // A member that an alias in the result has doesn't have to be there again.
  while(parts != NULL)
  {
    result_part_t* r = parts;

    if(r->index_of != NULL)
    {
      ast_append(result, ast_dup(r->part->written));
    }
    else if(!dropped[r->member] && (!merges || (aliases[r->member] == 0)))
    {
      ast_append(result, ast_dup(members->list[r->member].type));
      aliases[r->member] = 1;
    }

    parts = r->next;
    result_part_free(r);
  }

  alias_memo_free(seen);
  ponyint_pool_free_size(size, recursive);
  ponyint_pool_free_size(size, aliases);
}

// Sets `covered` for each member. A recursive alias counts as one type here.
// With `type Rec is (I1 | Box[Rec])`, an I2 that is equivalent to I1 is a strict
// subtype of Rec, but not of a member of it. The members of the recursive alias
// itself aren't covered: they are what it stands for.
static void members_cover(members_t* members, fold_t* fold)
{
  alias_memo_t* seen = NULL;
  result_part_t* parts = result_parts(members, NULL, false, &seen, NULL);
  result_part_t* recursive = NULL;

  while(parts != NULL)
  {
    result_part_t* r = parts;
    parts = r->next;

    if((r->index_of != NULL) && is_recursive_ref(r->part->written))
    {
      r->next = recursive;
      recursive = r;
      continue;
    }

    if(r->index_of != NULL)
      parts = result_parts(r->part->opened, r->index_of, false, &seen, parts);

    result_part_free(r);
  }

  alias_memo_free(seen);

  if(recursive == NULL)
    return;

  size_t size = members->count * sizeof(bool);
  bool* added = (bool*)ponyint_pool_alloc_size(size);
  memset(added, 0, size);

  for(result_part_t* r = recursive; r != NULL; r = r->next)
  {
    for(size_t i = 0; i < r->part->opened->count; i++)
      added[r->index_of[i]] = true;
  }

  while(recursive != NULL)
  {
    result_part_t* r = recursive;
    const members_t* opened = r->part->opened;
    member_t whole = {r->part->written, NULL, GUARD_REL_YES, false,
      GUARD_REL_NO};

    for(size_t i = 0; i < members->count; i++)
    {
      member_t* m = &members->list[i];
      bool related = false;

      if(added[i] || (m->covered == GUARD_REL_YES))
        continue;

      for(size_t j = 0; !related && (j < opened->count); j++)
        related = !defs_are_unrelated(m->def, opened->list[j].def);

      relation_t to_whole;
      relation_t from_whole;

      if(!related || compare_members(fold, m, &whole, &to_whole, &from_whole))
        continue;

      m->covered = guard_rel_or(m->covered, (guard_rel_t)to_whole.strict);

      if(m->covered == GUARD_REL_YES)
        members->related = true;
      else if(m->covered == GUARD_REL_INDETERMINATE)
        members->may_be_related = true;
    }

    recursive = r->next;
    result_part_free(r);
  }

  ponyint_pool_free_size(size, added);
}

// Leaves the members out of `ast`, a union, that it doesn't need. It can have a
// single member afterwards.
static void drop_members(fold_t* fold, ast_t* ast, found_t* found)
{
  // A value needs only one of the members that are the same type. A place that
  // holds a value keeps all of them.
  bool merges = !is_held(fold->use);
  members_t members;
  members_make(&members, fold, ast, false);
  bool* dropped = (bool*)ponyint_pool_alloc_size(members.count * sizeof(bool));
  found->undecided = members_drop(&members, merges, dropped);

  found->related = members.related;
  found->may_be_related = members.may_be_related;
  found->changed = members.changed || (merges && members.repeats);

  for(size_t i = 0; i < members.count; i++)
    found->changed = found->changed || dropped[i];

  ast_t* result = NULL;

  if(found->changed)
  {
    result = ast_from(ast, TK_UNIONTYPE);
    members_append(fold, &members, dropped, merges, result);
  }

  // `members` points into `ast`, so free it before `ast` changes.
  ponyint_pool_free_size(members.count * sizeof(bool), dropped);
  members_free(&members);

  if(result == NULL)
    return;

  // Keep `ast` itself, which can have flags.
  while(ast_child(ast) != NULL)
    ast_remove(ast_child(ast));

  for(ast_t* c = ast_pop(result); c != NULL; c = ast_pop(result))
    ast_append(ast, c);

  ast_free_unattached(result);
}

// The union `ast` with equivalent tuples joined, or NULL if there are none. The
// caller frees the result.
static ast_t* join_tuples_in(fold_t* fold, ast_t* ast, found_t* found)
{
  if((fold->use == FOLD_EXPECTED) || fold->keeps_tuples)
    return NULL;

  bool exact = is_held(fold->use);
  ast_t* joined;

  if(type_join_equivalent_tuples(fold->opt,
    exact ? JOIN_EXACT : JOIN_VALUE,
    type_join_keeps_aliases(ast), ast, &joined) == GUARD_REL_INDETERMINATE)
    found->undecided = true;

  if((joined != NULL) && exact)
  {
    ast_t* next;

    for(ast_t* c = ast_child(joined); c != NULL; c = next)
    {
      next = ast_sibling(c);

      if(ast_id(c) == TK_TUPLETYPE)
        fold_unions(&c, fold->opt);
    }
  }

  return joined;
}

// Adds what folding a part of a type found to what is found for the type.
static void found_add(found_t* found, const found_t* part)
{
  found->changed = found->changed || part->changed;
  found->undecided = found->undecided || part->undecided;
  found->related = found->related || part->related;
  found->may_be_related = found->may_be_related || part->may_be_related;
}

static void fold_ref(fold_t* fold, ast_t** astp, found_t* found);

// Folds each alias that is left in `ast`, a union, and that has more than one
// tuple. No member of it is redundant, but the tuples can be equivalent.
// Returns whether that changed one.
static bool fold_aliases_left(fold_t* fold, ast_t* ast)
{
  bool changed = false;
  ast_t* next;

  for(ast_t* c = ast_child(ast); c != NULL; c = next)
  {
    next = ast_sibling(c);

    if((fold->use == FOLD_EXPECTED) || fold->keeps_tuples || !can_open(c) ||
      has_nothing_to_fold(fold, c))
      continue;

    opened_ref_t* opened = get_opened(fold, c);
    size_t tuples = 0;

    for(size_t i = 0; (opened != NULL) && (i < opened->members.count); i++)
      tuples += (ast_id(opened->members.list[i].type) == TK_TUPLETYPE) ? 1 : 0;

    if(tuples < 2)
      continue;

    found_t found = {false, false, false, false};
    fold_ref(fold, &c, &found);
    changed = changed || found.changed;
  }

  return changed;
}

static void fold_union(fold_t* fold, ast_t** astp, found_t* found)
{
  found_t local = {false, false, false, false};
  drop_members(fold, *astp, &local);

  if((fold->use == FOLD_HELD_STEP) && local.changed &&
    (ast_childcount(*astp) > 1))
  {
    merge_same_members(astp, NULL, fold->opt);

    if(ast_id(*astp) != TK_UNIONTYPE)
    {
      found_add(found, &local);
      return;
    }
  }

  ast_t* joined = join_tuples_in(fold, *astp, &local);

  if(joined != NULL)
    ast_replace(astp, joined);

  if((joined != NULL) || fold_aliases_left(fold, *astp))
  {
    // A joined tuple can make another member redundant.
    fold_type(fold, astp, found);
    found->changed = true;
    found->related = true;
    return;
  }

  ast_t* only = ast_child(*astp);

  if(ast_sibling(only) == NULL)
  {
    ast_setflag(only, AST_FLAG_WRITTEN_AS_UNION);
    ast_replace(astp, ast_pop(*astp));

    if(keeps_not_constructable(*astp))
      ast_setflag(*astp, AST_FLAG_NOT_CONSTRUCTABLE);

    local.changed = true;
  }

  found_add(found, &local);
}

// Whether no two members of a union in what `ref` stands for are related, going
// only by the flags of the alias. AST_FLAG_NEVER_RELATED says so for every
// reference. The other flags only say so for a reference without type
// arguments, a capability, a `!` or a `^`: `type Id[A] is A` can stand for any
// union. With `class C is T`, a type needs both members of `(C val | T ref)`,
// but not once a capability makes them `C box` and `T box`. A held type needs
// both of `(C trn | C val)`, but not of `(C trn^ | C val)`.
static bool has_nothing_to_fold(fold_t* fold, ast_t* ref)
{
  if(ast_id(ref) != TK_TYPEALIASREF)
    return false;

  ast_t* def = (ast_t*)ast_data(ref);

  if(ast_checkflag(def, AST_FLAG_NEVER_RELATED))
    return true;

  // Without an answer, a fold keeps both members. So if the caller doesn't need
  // to know about that, there is nothing to find. A subtype check without an
  // answer can take long.
  return (ast_id(ast_childidx(def, 1)) == TK_NONE) &&
    (ast_id(ast_childidx(ref, 2)) == TK_NONE) &&
    (ast_id(ast_childidx(ref, 3)) == TK_NONE) &&
    !ast_checkflag(def, AST_FLAG_RELATED_MEMBERS) &&
    (fold->ignores_undecided ||
    !ast_checkflag(def, AST_FLAG_UNDECIDED_MEMBERS));
}

// Replaces `*astp`, an alias or a viewpoint for which can_open is true, with
// what it stands for, folded, if folding makes a difference to that. The alias
// itself keeps the members that a type argument needs.
static void fold_ref(fold_t* fold, ast_t** astp, found_t* found)
{
  opened_ref_t* opened = get_opened(fold, *astp);

  if(opened == NULL)
    return;

  if(!opened->is_folded)
  {
    bool outer = fold->replaced_flat;
    fold->replaced_flat = false;
    ast_t* folded = ast_dup(opened->body);
    fold_type(fold, &folded, &opened->found);

    if(fold->replaced_flat && (ast_id(*astp) == TK_TYPEALIASREF))
    {
      // The body now has the whole type of an alias in place of its name, and
      // the size of that could double with each level of aliases.
      ast_t* flat = typealias_unfold(*astp);

      if(flat != NULL)
      {
        ast_free_unattached(folded);
        folded = flat;
        found_t found_flat = {false, false, false, false};
        fold_type(fold, &folded, &found_flat);
        opened->found = found_flat;
      }
    }

    fold->replaced_flat = outer;
    opened->is_folded = true;

    if(opened->found.changed)
      opened->folded = folded;
    else
      ast_free_unattached(folded);
  }

  found_add(found, &opened->found);

  if(opened->folded != NULL)
  {
    note_replaced(fold, *astp);
    ast_replace(astp, ast_dup(opened->folded));
  }
}

// Keeps one of the members of the intersection `*astp` that folding made the
// same type. With `type B is (A & (A | C))` and so on, where the union folds to
// `A`, the type would otherwise double in size at each level.
static void merge_isect_members(ast_t** astp)
{
  ast_t* ast = *astp;
  ast_t* next;

  for(ast_t* c = ast_child(ast); c != NULL; c = next)
  {
    next = ast_sibling(c);
    typeexpr_hoist_same_kind_child(c);
  }

  for(ast_t* a = ast_child(ast); a != NULL; a = ast_sibling(a))
  {
    for(ast_t* b = ast_sibling(a); b != NULL; b = next)
    {
      next = ast_sibling(b);

      if(type_same_tree(a, b))
        ast_remove(b);
    }
  }

  if(ast_childcount(ast) == 1)
    ast_replace(astp, ast_pop(ast));
}

// Folds the union in `*astp`, or the unions in the members and elements that
// it's made of.
static void fold_type(fold_t* fold, ast_t** astp, found_t* found)
{
  switch(ast_id(*astp))
  {
    case TK_UNIONTYPE:
      fold_union(fold, astp, found);
      return;

    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    {
      bool outer_changed = found->changed;
      found->changed = false;
      ast_t* next;

      for(ast_t* child = ast_child(*astp); child != NULL; child = next)
      {
        next = ast_sibling(child);
        fold_type(fold, &child, found);
      }

      if(found->changed && (ast_id(*astp) == TK_ISECTTYPE))
        merge_isect_members(astp);

      found->changed = found->changed || outer_changed;
      return;
    }

    case TK_ARROW:
      if(viewpoint_can_open(*astp))
        fold_ref(fold, astp, found);

      return;

    case TK_TYPEALIASREF:
      if(!has_nothing_to_fold(fold, *astp))
        fold_ref(fold, astp, found);

      return;

    default: {}
  }
}

static found_t fold_for(ast_t** astp, fold_use_t use, bool ignores_undecided,
  bool keeps_tuples, pass_opt_t* opt)
{
  found_t found = {false, false, false, false};
  fold_t fold;
  fold_start(&fold, use, opt);
  fold.ignores_undecided = ignores_undecided;
  fold.keeps_tuples = keeps_tuples;
  fold_type(&fold, astp, &found);
  fold_end(&fold);
  return found;
}

// Whether fold_as_held can change `type`. That takes a member that can be
// ephemeral, or two tuples in one union. Most types have neither, and code
// reads fields and locals often.
static bool can_fold_as_held(ast_t* type)
{
  size_t tuples = 0;

  switch(ast_id(type))
  {
    case TK_NOMINAL:
    {
      token_id cap = type_cap(type);
      token_id eph = type_eph(type);
      cap_aliasing(&cap, &eph);
      return (eph == TK_EPHEMERAL) || cap_series_ends_in_view(type);
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      {
        tuples += (ast_id(c) == TK_TUPLETYPE) ? 1 : 0;

        if((tuples > 1) || can_fold_as_held(c))
          return true;
      }

      return false;

    default:
      return true;
  }
}

static ast_t* fold_copy(ast_t* type, fold_use_t use, bool* undecided,
  pass_opt_t* opt)
{
  if(undecided != NULL)
    *undecided = false;

  if((ast_id(type) == TK_NOMINAL) || (ast_id(type) == TK_TYPEPARAMREF) ||
    (is_held(use) && !can_fold_as_held(type)))
    return type;

  ast_t* folded = ast_dup(type);
  found_t found = fold_for(&folded, use, undecided == NULL, false, opt);

  if(undecided != NULL)
    *undecided = found.undecided;

  if(found.changed)
    return folded;

  ast_free_unattached(folded);
  return type;
}

struct value_folder_t
{
  fold_t fold;
};

value_folder_t* value_folder_make(pass_opt_t* opt)
{
  value_folder_t* folder = POOL_ALLOC(value_folder_t);
  fold_start(&folder->fold, FOLD_VALUE, opt);
  folder->fold.ignores_undecided = true;
  return folder;
}

ast_t* value_folder_fold(value_folder_t* folder, ast_t* type)
{
  if((ast_id(type) == TK_NOMINAL) || (ast_id(type) == TK_TYPEPARAMREF))
    return type;

  ast_t* folded = ast_dup(type);
  found_t found = {false, false, false, false};
  folder->fold.replaced_flat = false;
  fold_type(&folder->fold, &folded, &found);

  if(found.changed)
    return folded;

  ast_free_unattached(folded);
  return type;
}

void value_folder_free(value_folder_t* folder)
{
  if(folder == NULL)
    return;

  fold_end(&folder->fold);
  POOL_FREE(value_folder_t, folder);
}

bool fold_value(ast_t** astp, bool* undecided, pass_opt_t* opt)
{
  found_t found = fold_for(astp, FOLD_VALUE, undecided == NULL, false, opt);

  if(undecided != NULL)
    *undecided = found.undecided;

  return found.changed;
}

bool fold_value_keep_tuples(ast_t** astp, bool* undecided, pass_opt_t* opt)
{
  found_t found = fold_for(astp, FOLD_VALUE, false, true, opt);
  *undecided = found.undecided;
  return found.changed;
}

// Whether `a` can be a subtype of `b` with some capabilities, or the other way
// around, going only by the definitions of the types and the sizes of the
// tuples.
static bool can_be_related(ast_t* a, ast_t* b)
{
  if((ast_id(a) == TK_NOMINAL) && (ast_id(b) == TK_NOMINAL))
  {
    ast_t* a_def = (ast_t*)ast_data(a);
    ast_t* b_def = (ast_t*)ast_data(b);
    return !defs_are_unrelated(a_def, b_def) ||
      !defs_are_unrelated(b_def, a_def);
  }

  if((ast_id(a) == TK_NOMINAL) && (ast_id(b) == TK_TUPLETYPE))
    return can_be_related(b, a);

  if(ast_id(a) != TK_TUPLETYPE)
    return true;

  // Only an interface can be a supertype of a tuple.
  if(ast_id(b) == TK_NOMINAL)
    return ast_id((ast_t*)ast_data(b)) == TK_INTERFACE;

  if(ast_id(b) != TK_TUPLETYPE)
    return true;

  if(ast_childcount(a) != ast_childcount(b))
    return false;

  ast_t* b_elem = ast_child(b);

  for(ast_t* elem = ast_child(a); elem != NULL; elem = ast_sibling(elem))
  {
    if(!can_be_related(elem, b_elem))
      return false;

    b_elem = ast_sibling(b_elem);
  }

  return true;
}

// Whether a union in `type`, the body of an alias, can have two members of
// which one is a subtype of the other, with some type arguments, or with some
// capability, `!` or `^` on a reference to the alias. This doesn't compare
// types. It goes by definitions, and by AST_FLAG_NEVER_RELATED on the aliases
// in `type`. A true result can be wrong. A false result can't.
static bool can_have_related_members(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
      return false;

    case TK_TYPEALIASREF:
      return !ast_checkflag((ast_t*)ast_data(type), AST_FLAG_NEVER_RELATED);

    // A union can take the place of a type parameter on the left side.
    case TK_ARROW:
      return !viewpoint_left_is_known(type) ||
        can_have_related_members(ast_childidx(type, 1));

    case TK_UNIONTYPE:
      for(ast_t* a = ast_child(type); a != NULL; a = ast_sibling(a))
      {
        for(ast_t* b = ast_sibling(a); b != NULL; b = ast_sibling(b))
        {
          if(can_be_related(a, b))
            return true;
        }
      }
      /* fall through */

    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      {
        if(can_have_related_members(c))
          return true;
      }

      return false;

    // The type argument for a type parameter can be a union.
    default:
      return true;
  }
}

// An alias that needs flags.
typedef struct marked_alias_t
{
  ast_t* def;
  bool ordered;

  // The definitions that the alias names and that the order doesn't have yet.
  astlist_t* names;

  // The alias that names this one, while both are in progress.
  struct marked_alias_t* outer;

  // The next alias in the order.
  struct marked_alias_t* after;
} marked_alias_t;

static size_t marked_alias_hash(marked_alias_t* a)
{
  return ponyint_hash_ptr(a->def);
}

static bool marked_alias_cmp(marked_alias_t* a, marked_alias_t* b)
{
  return a->def == b->def;
}

DECLARE_HASHMAP(marked_aliases, marked_aliases_t, marked_alias_t);
DEFINE_HASHMAP(marked_aliases, marked_aliases_t, marked_alias_t,
  marked_alias_hash, marked_alias_cmp, NULL);

// Adds the definition of each alias that a union in `type` can be made of to
// `names`. The type arguments of a nominal type aren't part of a union.
static void find_alias_names(ast_t* type, astlist_t** names)
{
  if(ast_id(type) == TK_NOMINAL)
    return;

  if(ast_id(type) == TK_TYPEALIASREF)
    *names = astlist_push(*names, (ast_t*)ast_data(type));

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
    find_alias_names(child, names);
}

static void start_alias(marked_alias_t* alias, marked_alias_t** in_progress)
{
  alias->ordered = true;
  find_alias_names(typealias_body(alias->def), &alias->names);
  alias->outer = *in_progress;
  *in_progress = alias;
}

// Links the `count` aliases in `list` through `after`, so that each one comes
// after the ones that a union in it can be made of. Returns the first one. A
// chain of aliases can be long, so this doesn't recurse.
static marked_alias_t* order_aliases(marked_alias_t* list, size_t count)
{
  marked_aliases_t map;
  marked_aliases_init(&map, count);

  for(size_t i = 0; i < count; i++)
    marked_aliases_put(&map, &list[i]);

  marked_alias_t* first = NULL;
  marked_alias_t** end = &first;

  for(size_t i = 0; i < count; i++)
  {
    marked_alias_t* in_progress = NULL;

    if(!list[i].ordered)
      start_alias(&list[i], &in_progress);

    while(in_progress != NULL)
    {
      marked_alias_t* top = in_progress;

      if(top->names == NULL)
      {
        in_progress = top->outer;
        *end = top;
        end = &top->after;
        continue;
      }

      marked_alias_t key;
      memset(&key, 0, sizeof(marked_alias_t));
      top->names = astlist_pop(top->names, &key.def);
      size_t index = HASHMAP_UNKNOWN;
      marked_alias_t* named = marked_aliases_get(&map, &key, &index);

      // An alias that isn't in the list has its flags already.
      if((named != NULL) && !named->ordered)
        start_alias(named, &in_progress);
    }
  }

  marked_aliases_destroy(&map);
  return first;
}

// The `count` aliases in `defs`, in the order of order_aliases. The caller
// frees `*list`, which has them.
static marked_alias_t* order_defs(ast_t** defs, size_t count,
  marked_alias_t** list)
{
  size_t size = count * sizeof(marked_alias_t);
  *list = (marked_alias_t*)ponyint_pool_alloc_size(size);
  memset(*list, 0, size);

  for(size_t i = 0; i < count; i++)
    (*list)[i].def = defs[i];

  return order_aliases(*list, count);
}

bool can_have_tuple(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_TUPLETYPE:
      return true;

    case TK_TYPEALIASREF:
      return !ast_checkflag((ast_t*)ast_data(type), AST_FLAG_NO_TUPLE) ||
        can_have_tuple(ast_childidx(type, 1));

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_ARROW:
    case TK_TYPEARGS:
      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
      {
        if(can_have_tuple(c))
          return true;
      }

      return false;

    default:
      return false;
  }
}

void mark_aliases_without_tuples(ast_t** defs, size_t count)
{
  if(count == 0)
    return;

  // The answer for an alias depends on the ones that its type is made of, so
  // those come first.
  marked_alias_t* list;

  for(marked_alias_t* a = order_defs(defs, count, &list); a != NULL;
    a = a->after)
  {
    if(!can_have_tuple(typealias_body(a->def)))
      ast_setflag(a->def, AST_FLAG_NO_TUPLE);
  }

  ponyint_pool_free_size(count * sizeof(marked_alias_t), list);
}

void mark_related_aliases(ast_t** defs, size_t count, pass_opt_t* opt)
{
  if(count == 0)
    return;

  // The answer for an alias depends on the flags of the ones that its type is
  // made of, so those come first.
  marked_alias_t* list;
  marked_alias_t* first = order_defs(defs, count, &list);

  for(marked_alias_t* a = first; a != NULL; a = a->after)
  {
    if(!can_have_related_members(typealias_body(a->def)))
      ast_setflag(a->def, AST_FLAG_NEVER_RELATED);
  }

  // AST_FLAG_RELATED_MEMBERS can also change the answer for an alias that has a
  // member with a method that takes the flagged one. So go on until no alias
  // gets that flag.
  bool changed = true;

  while(changed)
  {
    changed = false;
    fold_t fold;
    fold_start(&fold, FOLD_VALUE, opt);

    for(marked_alias_t* a = first; a != NULL; a = a->after)
    {
      // With type parameters, the answer depends on the type arguments.
      ast_t* typeparams = ast_childidx(a->def, 1);

      if(ast_checkflag(a->def,
        AST_FLAG_NEVER_RELATED | AST_FLAG_RELATED_MEMBERS) ||
        (ast_id(typeparams) != TK_NONE))
        continue;

      // A value has the type that a reference to the alias unfolds to. That has
      // no viewpoint of a whole tuple or union, which the body can have.
      ast_t* type = reify(typealias_body(a->def), typeparams, typeparams, opt,
        true);
      found_t found = {false, false, false, false};
      fold_type(&fold, &type, &found);
      ast_free_unattached(type);

      if(found.related)
      {
        ast_setflag(a->def, AST_FLAG_RELATED_MEMBERS);
        changed = true;
      }
      else if(found.may_be_related)
      {
        ast_setflag(a->def, AST_FLAG_UNDECIDED_MEMBERS);
      }
    }

    fold_end(&fold);
  }

  ponyint_pool_free_size(count * sizeof(marked_alias_t), list);
}

ast_t* fold_as_value(ast_t* type, bool* undecided, pass_opt_t* opt)
{
  return fold_copy(type, FOLD_VALUE, undecided, opt);
}

ast_t* fold_as_held(ast_t* type, bool* undecided, pass_opt_t* opt)
{
  return fold_copy(type, FOLD_HELD, undecided, opt);
}

ast_t* fold_as_held_step(ast_t* type, pass_opt_t* opt)
{
  return fold_copy(type, FOLD_HELD_STEP, NULL, opt);
}

ast_t* fold_as_expected(ast_t* type, bool* undecided, pass_opt_t* opt)
{
  return fold_copy(type, FOLD_EXPECTED, undecided, opt);
}

guard_rel_t is_same_written_type(ast_t* a, ast_t* b, pass_opt_t* opt)
{
  if(type_same_tree(a, b))
    return GUARD_REL_YES;

  ast_t* a_def = (ast_id(a) == TK_NOMINAL) ? (ast_t*)ast_data(a) : NULL;
  ast_t* b_def = (ast_id(b) == TK_NOMINAL) ? (ast_t*)ast_data(b) : NULL;

  // Each lambda type in the source has its own definition. The subtype check
  // can't compare a viewpoint of a tuple, a union or an intersection.
  if(((a_def != NULL) && (b_def != NULL) && (a_def != b_def) &&
    (!is_lambda_type_def(a_def) || !is_lambda_type_def(b_def))) ||
    has_viewpoint_of_members(a) || has_viewpoint_of_members(b))
    return GUARD_REL_NO;

  // The subtype checks can take much longer than this.
  guard_rel_t same = guard_equivalent_types_merge_as_written_3val(a, b, opt);

  if(same != GUARD_REL_NO)
    same = guard_rel_and(same, guard_is_subtype_3val(a, b, opt));

  if(same != GUARD_REL_NO)
    same = guard_rel_and(same, guard_is_subtype_3val(b, a, opt));

  return same;
}

// Puts the members of each union in the union `ast` in place of it. A
// conversion that opens an alias can leave its union there.
static void open_nested_unions(ast_t* ast)
{
  ast_t* next;

  for(ast_t* c = ast_child(ast); c != NULL; c = next)
  {
    next = ast_sibling(c);

    if(ast_id(c) != TK_UNIONTYPE)
      continue;

    open_nested_unions(c);
    ast_t* last = c;

    for(ast_t* m = ast_pop(c); m != NULL; m = ast_pop(c))
      last = ast_add_sibling(last, m);

    ast_remove(c);
  }
}

// Removes the members of the union `ast` that are the same type as one before
// them. Sets `undecided`, unless it's NULL, if ponyc can't tell for two of
// them.
static void remove_same_members(ast_t* ast, bool* undecided, pass_opt_t* opt)
{
  ast_t* next;

  for(ast_t* a = ast_child(ast); a != NULL; a = ast_sibling(a))
  {
    for(ast_t* b = ast_sibling(a); b != NULL; b = next)
    {
      next = ast_sibling(b);
      guard_rel_t same = is_same_written_type(a, b, opt);

      if(same == GUARD_REL_YES)
        ast_remove(b);
      else if((same == GUARD_REL_INDETERMINATE) && (undecided != NULL))
        *undecided = true;
    }
  }
}

// The union that `type` stands for if it's an alias for one, or NULL. No member
// of it is an alias for a union, except a recursive one, which counts as one
// type. The caller frees the result.
static ast_t* open_union_name(ast_t* type)
{
  if((ast_id(type) != TK_TYPEALIASREF) || is_recursive_ref(type))
    return NULL;

  ast_t* opened = typealias_unfold_keep_recursive(type);

  if((opened == NULL) || (ast_id(opened) != TK_UNIONTYPE))
  {
    ast_free_unattached(opened);
    return NULL;
  }

  ast_t* next;

  for(ast_t* c = ast_child(opened); c != NULL; c = next)
  {
    next = ast_sibling(c);
    ast_t* nested = open_union_name(c);

    if(nested != NULL)
      ast_replace(&c, nested);
  }

  open_nested_unions(opened);
  return opened;
}

// Whether a member of the union `u` is the same type as `other`, or as a member
// of it if `is_opened`. If the two are one union, a member isn't compared with
// itself.
static bool shares_member(ast_t* u, ast_t* other, bool is_opened,
  pass_opt_t* opt)
{
  for(ast_t* a = ast_child(u); a != NULL; a = ast_sibling(a))
  {
    ast_t* b = (u == other) ? ast_sibling(a) :
      is_opened ? ast_child(other) : other;

    for(; b != NULL; b = is_opened ? ast_sibling(b) : NULL)
    {
      if(is_same_written_type(a, b, opt) == GUARD_REL_YES)
        return true;
    }
  }

  return false;
}

// Puts the members of an alias in the union `ast` in place of the alias if one
// of them is the same type as another member of the union. Returns whether there
// is such an alias.
static bool open_shared_names(ast_t* ast, pass_opt_t* opt)
{
  size_t count = ast_childcount(ast);
  size_t size = count * sizeof(ast_t*);
  ast_t** opened = (ast_t**)ponyint_pool_alloc_size(size);
  size_t i = 0;

  for(ast_t* c = ast_child(ast); c != NULL; c = ast_sibling(c))
    opened[i++] = open_union_name(c);

  bool changed = false;
  ast_t* next;
  i = 0;

  for(ast_t* c = ast_child(ast); c != NULL; c = next, i++)
  {
    next = ast_sibling(c);

    if(opened[i] == NULL)
      continue;

    // An alias before this one can have its members here already.
    bool shares = shares_member(opened[i], opened[i], true, opt);

    for(ast_t* o = ast_child(ast); !shares && (o != NULL); o = ast_sibling(o))
    {
      if(o != c)
        shares = shares_member(opened[i], o, false, opt);
    }

    for(size_t j = i + 1; !shares && (j < count); j++)
      shares = (opened[j] != NULL) &&
        shares_member(opened[i], opened[j], true, opt);

    if(!shares)
      continue;

    ast_t* last = c;

    for(ast_t* m = ast_child(opened[i]); m != NULL; m = ast_sibling(m))
      last = ast_add_sibling(last, m);

    ast_remove(c);
    changed = true;
  }

  for(i = 0; i < count; i++)
    ast_free_unattached(opened[i]);

  ponyint_pool_free_size(size, opened);
  return changed;
}

void merge_same_members(ast_t** astp, bool* undecided, pass_opt_t* opt)
{
  pony_assert(ast_id(*astp) == TK_UNIONTYPE);
  open_nested_unions(*astp);
  remove_same_members(*astp, undecided, opt);

  if(open_shared_names(*astp, opt))
    remove_same_members(*astp, undecided, opt);

  if(ast_childcount(*astp) == 1)
    ast_replace(astp, ast_pop(*astp));
}

// Whether `member` is a strict subtype of `other`, going by what a union drops.
static guard_rel_t is_strict_member(ast_t* member, ast_t* other,
  pass_opt_t* opt)
{
  bool stopped = false;

  if(typeexpr_drops_member_noting_indeterminate(TK_UNIONTYPE, member, other,
    &stopped, opt))
    return typeexpr_drops_member(TK_UNIONTYPE, other, member, opt) ?
      GUARD_REL_NO : GUARD_REL_YES;

  return stopped ? GUARD_REL_INDETERMINATE : GUARD_REL_NO;
}

void drop_replaced_members(ast_t* ast, bool as_value, bool* undecided,
  pass_opt_t* opt)
{
  pony_assert(ast_id(ast) == TK_UNIONTYPE);
  open_nested_unions(ast);

  // The members, and those of the aliases for a union among them.
  size_t count = ast_childcount(ast);
  size_t opened_size = count * sizeof(ast_t*);
  ast_t** opened = (ast_t**)ponyint_pool_alloc_size(opened_size);
  size_t total = 0;
  size_t i = 0;

  for(ast_t* c = ast_child(ast); c != NULL; c = ast_sibling(c), i++)
  {
    opened[i] = open_union_name(c);
    total += (opened[i] != NULL) ? ast_childcount(opened[i]) : 1;
  }

  size_t size = total * sizeof(ast_t*);
  ast_t** members = (ast_t**)ponyint_pool_alloc_size(size);
  bool* drop = (bool*)ponyint_pool_alloc_size(total * sizeof(bool));
  size_t n = 0;
  i = 0;

  for(ast_t* c = ast_child(ast); c != NULL; c = ast_sibling(c), i++)
  {
    if(opened[i] == NULL)
    {
      members[n++] = c;
      continue;
    }

    for(ast_t* m = ast_child(opened[i]); m != NULL; m = ast_sibling(m))
      members[n++] = m;
  }

  // Compare each with all the others before any of them goes, so that the order
  // doesn't matter.
  member_graph_t* graph = as_value ? member_graph_make(total) : NULL;

  for(size_t m = 0; m < total; m++)
  {
    bool stopped = false;
    drop[m] = false;

    for(size_t o = 0; o < total; o++)
    {
      if((o == m) || type_same_tree(members[m], members[o]))
        continue;

      // A value can have a member that it doesn't need. So for a value, both
      // stay if this can't tell which one is more specific.
      drop[m] = drop[m] || guard_type_is_more_specific(members[o], members[m],
        as_value ? NULL : &stopped, opt);

      if(graph != NULL)
        member_graph_set_strict(graph, m, o, is_strict_member(members[m],
          members[o], opt));
    }

    *undecided = *undecided || (stopped && !drop[m]);
  }

  for(size_t m = 0; (graph != NULL) && (m < total); m++)
  {
    guard_rel_t dropped = member_graph_dropped(graph, m);
    *undecided = *undecided || (!drop[m] &&
      (dropped == GUARD_REL_INDETERMINATE));
    drop[m] = drop[m] || (dropped == GUARD_REL_YES);
  }

  if(graph != NULL)
    member_graph_free(graph);

  ast_t* next;
  n = 0;
  i = 0;

  for(ast_t* c = ast_child(ast); c != NULL; c = next, i++)
  {
    next = ast_sibling(c);

    if(opened[i] == NULL)
    {
      if(drop[n++])
        ast_remove(c);

      continue;
    }

    size_t first = n;
    bool any = false;
    n += ast_childcount(opened[i]);

    for(size_t m = first; m < n; m++)
      any = any || drop[m];

    // An alias stays as it's written if all of its members do.
    if(!any)
      continue;

    ast_t* last = c;

    for(size_t m = first; m < n; m++)
    {
      if(!drop[m])
        last = ast_add_sibling(last, members[m]);
    }

    ast_remove(c);
  }

  for(i = 0; i < count; i++)
    ast_free_unattached(opened[i]);

  ponyint_pool_free_size(total * sizeof(bool), drop);
  ponyint_pool_free_size(size, members);
  ponyint_pool_free_size(opened_size, opened);
}

typedef struct hold_t
{
  value_test_t* test;
  void* env;

  // Answers for aliases and viewpoints.
  alias_memo_t* answers;

  // For the unions in which the answer depends on which members stay.
  fold_t fold;
} hold_t;

static guard_rel_t all_hold(hold_t* hold, ast_t* type);

// Whether the test holds for each part of `type`.
static guard_rel_t parts_hold(hold_t* hold, ast_t* type)
{
  guard_rel_t result = GUARD_REL_YES;

  for(ast_t* c = ast_child(type); (c != NULL) && (result != GUARD_REL_NO);
    c = ast_sibling(c))
    result = guard_rel_and(result, all_hold(hold, c));

  return result;
}

static guard_rel_t union_holds(hold_t* hold, ast_t* type)
{
  bool all = true;
  bool none = true;

  for(ast_t* c = ast_child(type); (all || none) && (c != NULL);
    c = ast_sibling(c))
  {
    guard_rel_t holds = all_hold(hold, c);
    all = all && (holds == GUARD_REL_YES);

    // The test can fail for each of two aliases and hold for the union of them,
    // because a member of the one can make a member of the other redundant.
    none = none && (holds == GUARD_REL_NO) && !can_open(c) &&
      (ast_id(c) != TK_UNIONTYPE);
  }

  // Then it doesn't matter which members stay. At least one does. An alias can
  // pass because it doesn't need a member that fails. A value of that member is
  // also a value of one that passes, so it still doesn't matter.
  if(all)
    return GUARD_REL_YES;

  if(none)
    return GUARD_REL_NO;

  members_t members;
  members_make(&members, &hold->fold, type, false);
  size_t size = members.count * sizeof(guard_rel_t);
  guard_rel_t* holds = (guard_rel_t*)ponyint_pool_alloc_size(size);
  guard_rel_t result = GUARD_REL_YES;

  for(size_t i = 0; i < members.count; i++)
  {
    holds[i] = all_hold(hold, members.list[i].type);

    // Whether a covered member passes makes no difference.
    if(holds[i] != GUARD_REL_YES)
      holds[i] = guard_rel_or(holds[i], members.list[i].covered);

    result = guard_rel_and(result, holds[i]);
  }

  if(may_drop(&members))
  {
    member_graph_t* graph = members_graph(&members);
    result = member_graph_all_hold(graph, holds);
    member_graph_free(graph);
  }

  ponyint_pool_free_size(size, holds);
  members_free(&members);
  return result;
}

// What `type` stands for passes, or not.
static guard_rel_t opened_holds(hold_t* hold, ast_t* type)
{
  pass_opt_t* opt = hold->fold.opt;
  ast_t* opened = open_ref(type, opt);

  // A viewpoint that gives no other type is one type.
  if(opened == NULL)
    return (ast_id(type) == TK_ARROW) ? hold->test(type, hold->env, opt) :
      GUARD_REL_NO;

  // If no member of the union is redundant, each one has to pass.
  guard_rel_t result = ((ast_id(opened) == TK_UNIONTYPE) &&
    has_nothing_to_fold(&hold->fold, type)) ? parts_hold(hold, opened) :
    all_hold(hold, opened);
  ast_free_unattached(opened);
  return result;
}

static guard_rel_t all_hold(hold_t* hold, ast_t* type)
{
  pass_opt_t* opt = hold->fold.opt;
  bool is_isect = ast_id(type) == TK_ISECTTYPE;
  bool is_tuple = ast_id(type) == TK_TUPLETYPE;

  if(ast_id(type) == TK_UNIONTYPE)
    return union_holds(hold, type);

  if(!is_isect && !is_tuple && !can_open(type))
    return hold->test(type, hold->env, opt);

  // union_holds can look at a member twice.
  const void* known;

  if(alias_memo_get(hold->answers, type, &known))
    return (guard_rel_t)(uintptr_t)known;

  guard_rel_t result;

  if(is_isect || is_tuple)
  {
    result = parts_hold(hold, type);
  } else {
    result = opened_holds(hold, type);
  }

  alias_memo_add(&hold->answers, type, (const void*)(uintptr_t)result);
  return result;
}

guard_rel_t value_all_hold(ast_t* type, value_test_t* test, void* env,
  pass_opt_t* opt)
{
  hold_t hold;
  hold.test = test;
  hold.env = env;
  hold.answers = NULL;
  fold_start(&hold.fold, FOLD_NOTHING, opt);
  guard_rel_t result = all_hold(&hold, type);
  fold_end(&hold.fold);
  alias_memo_free(hold.answers);
  return result;
}
