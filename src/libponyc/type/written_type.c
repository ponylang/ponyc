#include "written_type.h"
#include "alias.h"
#include "cap.h"
#include "reify.h"
#include "subtype.h"
#include "typealias.h"
#include "typeparam.h"
#include "../pkg/program.h"
#include "../../libponyrt/ds/fun.h"
#include "../../libponyrt/ds/hash.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <string.h>

// What a type is, as far as the rules for written types need it. Each fact is
// about the type itself and its parts, through unions, intersections, tuples,
// the right side of a viewpoint, and aliases. The type arguments of a class and
// the signature of a lambda type aren't parts of the type. FACT_NOT_STRUCT and
// the FACT_HEAD_ facts are only about the type itself, through viewpoints and
// aliases.
typedef uint16_t facts_t;

// The most entries that one check can make for one definition. An alias with
// many type parameters can otherwise need one for each mix of their facts.
// Entries that earlier checks made don't count, so near the limit it can depend
// on the order of the checks whether a type is over it.
enum { ENTRY_LIMIT = 16384 };

enum
{
  FACT_ARROW = 1 << 0,
  // A `^` that no capability or `!` around it takes away.
  FACT_HAT = 1 << 1,
  FACT_TUPLE = 1 << 2,
  // The type itself is a tuple, or a viewpoint of one.
  FACT_HEAD_TUPLE = 1 << 3,
  // A type parameter that isn't an alias's, or one of an alias's in the
  // constraint of another one.
  FACT_OPEN = 1 << 4,
  // A bare type.
  FACT_BARE = 1 << 5,
  // The type itself is a struct, or a viewpoint of one.
  FACT_HEAD_STRUCT = 1 << 6,
  // The type itself is a bare type, or a viewpoint of one.
  FACT_HEAD_BARE = 1 << 7,
  // The type itself isn't a struct or a viewpoint of one. The type parameter of
  // an alias has neither this nor FACT_HEAD_STRUCT until it has a type
  // argument. Only a written_types_t with has_not_struct has this fact.
  FACT_NOT_STRUCT = 1 << 8
};

// The facts that a member doesn't give to the union, intersection or tuple that
// it is in.
#define HEAD_FACTS (FACT_HEAD_TUPLE | FACT_HEAD_STRUCT | FACT_HEAD_BARE)

// What the constraint of a type parameter can't have.
#define NOT_IN_CONSTRAINT (FACT_TUPLE | FACT_HAT | FACT_ARROW)

// The parts of a definition that are checked at each use of it. PART_DEFAULT
// plus an index is the default of that type parameter.
enum
{
  PART_BODY,
  PART_LAMBDA,
  PART_DEFAULT
};

typedef enum
{
  RESULT_UNKNOWN,
  RESULT_OK,
  RESULT_ERROR
} result_t;

typedef struct entry_t entry_t;

typedef struct reader_t
{
  entry_t* entry;
  struct reader_t* next;
} reader_t;

// A part of a definition with the facts of its type arguments.
struct entry_t
{
  ast_t* def;
  size_t part;
  size_t count;
  facts_t* args;

  // For the body and a default, the facts of it and the entries that depend on
  // them.
  facts_t facts;
  reader_t* readers;
  entry_t* next_queued;
  bool queued;

  result_t result;
  written_error_t error;
  // If the error isn't in the definition itself, the entry that it's in or that
  // leads to it, and the reference to that one in this definition.
  entry_t* inner;
  ast_t* inner_ref;
  // Whether the definition has the error whatever its type arguments are.
  // RESULT_UNKNOWN if nothing needed to know that yet.
  result_t as_declared;

  // The walk that visited this last, the entry that it came from, and the
  // reference to `def` there.
  size_t walk;
  entry_t* from;
  ast_t* ref;
  entry_t* next_visited;
};

static size_t entry_hash(entry_t* e)
{
  size_t h = ponyint_hash_ptr(e->def) ^ (e->part * 31);

  if(e->count > 0)
    h ^= ponyint_hash_block(e->args, e->count * sizeof(facts_t));

  return h;
}

static bool entry_cmp(entry_t* a, entry_t* b)
{
  return (a->def == b->def) && (a->part == b->part) &&
    (a->count == b->count) &&
    ((a->count == 0) ||
      (memcmp(a->args, b->args, a->count * sizeof(facts_t)) == 0));
}

static facts_t* args_alloc(size_t count)
{
  return (count == 0) ? NULL :
    (facts_t*)ponyint_pool_alloc_size(count * sizeof(facts_t));
}

static void args_free(facts_t* args, size_t count)
{
  if(count > 0)
    ponyint_pool_free_size(count * sizeof(facts_t), args);
}

static void entry_free(entry_t* e)
{
  while(e->readers != NULL)
  {
    reader_t* next = e->readers->next;
    POOL_FREE(reader_t, e->readers);
    e->readers = next;
  }

  args_free(e->args, e->count);
  POOL_FREE(entry_t, e);
}

DECLARE_HASHMAP(entry_map, entry_map_t, entry_t);
DEFINE_HASHMAP(entry_map, entry_map_t, entry_t, entry_hash, entry_cmp,
  entry_free);

// How many entries the walk with the number `walk` made for a definition.
typedef struct use_count_t
{
  ast_t* def;
  size_t walk;
  size_t count;
} use_count_t;

static size_t use_count_hash(use_count_t* u)
{
  return ponyint_hash_ptr(u->def);
}

static bool use_count_cmp(use_count_t* a, use_count_t* b)
{
  return a->def == b->def;
}

static void use_count_free(use_count_t* u)
{
  POOL_FREE(use_count_t, u);
}

DECLARE_HASHMAP(use_counts, use_counts_t, use_count_t);
DEFINE_HASHMAP(use_counts, use_counts_t, use_count_t, use_count_hash,
  use_count_cmp, use_count_free);

struct written_types_t
{
  entry_map_t entries;
  use_counts_t counts;
  // The entries that wait, first in, first out. An entry often waits together
  // with the ones that it depends on, and this order evaluates it fewer times
  // than last in, first out.
  entry_t* queue;
  entry_t* queue_tail;
  size_t walks;
  // An entry is missing, so the facts can be incomplete.
  bool over_limit;
  // A check with these entries went over the limit. Only whole_type_facts and
  // written_type_can_be_constraint_live read this, and never for the entries
  // of with_not_struct.
  bool has_limit_error;
  // Whether types have FACT_NOT_STRUCT. Almost every type has that fact, but an
  // alias's type parameter without a type argument doesn't. So with it, a
  // recursive alias can need an entry for each mix of the two.
  bool has_not_struct;
  // For the checks that need FACT_NOT_STRUCT. NULL if there was none yet.
  written_types_t* with_not_struct;
  // Use live definitions when program_written_def has not been saved yet.
  bool use_live_defs;
};

// The type parameters of the definition that a type is in, and the facts of
// their arguments. In a type that isn't reached through a reference, `params`
// is NULL and an alias's type parameters have the facts in `declared`.
typedef struct env_t
{
  ast_t* params;
  const facts_t* args;
  size_t count;
  facts_t declared;
  // If this isn't NULL, only this reference to a type parameter has FACT_OPEN.
  ast_t* only_open;
} env_t;

written_types_t* written_types_create()
{
  written_types_t* types = POOL_ALLOC(written_types_t);
  entry_map_init(&types->entries, 64);
  use_counts_init(&types->counts, 64);
  types->queue = NULL;
  types->queue_tail = NULL;
  types->walks = 0;
  types->over_limit = false;
  types->has_limit_error = false;
  types->has_not_struct = false;
  types->with_not_struct = NULL;
  types->use_live_defs = false;
  return types;
}

void written_types_free(written_types_t* types)
{
  if(types == NULL)
    return;

  written_types_free(types->with_not_struct);
  entry_map_destroy(&types->entries);
  use_counts_destroy(&types->counts);
  POOL_FREE(written_types_t, types);
}

// Forget everything after a check that went over the limit, so that the next
// one has complete facts again.
static void start_over(written_types_t* types)
{
  if(!types->over_limit)
    return;

  entry_map_destroy(&types->entries);
  entry_map_init(&types->entries, 64);
  types->queue = NULL;
  types->queue_tail = NULL;
  types->over_limit = false;
  types->has_limit_error = true;
}

static written_types_t* with_not_struct(written_types_t* types)
{
  if(types->with_not_struct == NULL)
  {
    types->with_not_struct = written_types_create();
    types->with_not_struct->has_not_struct = true;
  }

  return types->with_not_struct;
}

static facts_t not_struct(const written_types_t* types)
{
  return types->has_not_struct ? FACT_NOT_STRUCT : 0;
}

static bool within_limit(written_types_t* types, ast_t* def)
{
  use_count_t key = {def, 0, 0};
  size_t index = HASHMAP_UNKNOWN;
  use_count_t* u = use_counts_get(&types->counts, &key, &index);

  if(u == NULL)
  {
    u = POOL_ALLOC(use_count_t);
    u->def = def;
    u->walk = types->walks;
    u->count = 0;
    use_counts_putindex(&types->counts, u, index);
  }

  if(u->walk != types->walks)
  {
    u->walk = types->walks;
    u->count = 0;
  }

  if(u->count >= ENTRY_LIMIT)
    return false;

  u->count++;
  return true;
}

static void enqueue(written_types_t* types, entry_t* e)
{
  if(e->queued)
    return;

  e->queued = true;
  e->next_queued = NULL;

  if(types->queue == NULL)
    types->queue = e;
  else
    types->queue_tail->next_queued = e;

  types->queue_tail = e;
}

// The entry for a part of `def`. This takes ownership of `args`. Returns NULL
// over the limit.
static entry_t* get_entry(written_types_t* types, ast_t* def, size_t part,
  facts_t* args, size_t count)
{
  entry_t key;
  memset(&key, 0, sizeof(entry_t));
  key.def = def;
  key.part = part;
  key.args = args;
  key.count = count;
  size_t index = HASHMAP_UNKNOWN;
  entry_t* e = entry_map_get(&types->entries, &key, &index);

  if(e != NULL)
  {
    args_free(args, count);
    return e;
  }

  if(!within_limit(types, def))
  {
    types->over_limit = true;
    args_free(args, count);
    return NULL;
  }

  e = POOL_ALLOC(entry_t);
  memcpy(e, &key, sizeof(entry_t));
  entry_map_putindex(&types->entries, e, index);

  if((part == PART_BODY) || (part >= PART_DEFAULT))
    enqueue(types, e);

  return e;
}

static facts_t* args_dup(const facts_t* args, size_t count)
{
  facts_t* copy = args_alloc(count);

  if(count > 0)
    memcpy(copy, args, count * sizeof(facts_t));

  return copy;
}

static ast_t* written_def_of(written_types_t* types, ast_t* def)
{
  ast_t* written = program_written_def(def);
  return (written != NULL) ? written : (types->use_live_defs ? def : NULL);
}

// The definition of a type alias reference, or NULL if there's no copy of it as
// written (unless live-definition mode is enabled).
static ast_t* alias_def(written_types_t* types, ast_t* ref)
{
  ast_t* def = (ast_t*)ast_data(ref);

  if((def == NULL) || (ast_id(def) != TK_TYPE) ||
    (written_def_of(types, def) == NULL))
    return NULL;

  return def;
}

// The definition of a nominal type, if it's the interface of a lambda type that
// has an alias's type parameters. Otherwise NULL.
static ast_t* alias_lambda_def(ast_t* nominal)
{
  ast_t* def = (ast_t*)ast_data(nominal);
  return typealias_has_alias_typeparam(def) &&
    (program_written_def(def) != NULL) ? def : NULL;
}

// The capability written on a reference to an alias or a type parameter, or
// TK_NONE.
static token_id written_cap(ast_t* ref)
{
  if(ast_id(ref) == TK_TYPEALIASREF)
    return ast_id(ast_childidx(ref, 2));

  if(!ast_checkflag(ast_childidx(ref, 1), AST_FLAG_WRITTEN_CAP))
    return TK_NONE;

  // The names pass records a written capability as a change, but it keeps a
  // written capability set as the start capability.
  return cap_series_has_conversion(ref) ?
    cap_series_last_conversion_result(ref) : type_start_cap(ref);
}

static bool has_written_hat(ast_t* type)
{
  ast_t* eph = type_eph_node(type);
  return (ast_id(eph) == TK_EPHEMERAL) ||
    ast_checkflag(eph, AST_FLAG_WRITTEN_EPHEMERAL);
}

// `facts` after the capability and the `^` or `!` that are written on `ref`.
static facts_t with_modifiers(ast_t* ref, facts_t facts)
{
  bool built = (ast_id(ref) == TK_TYPEALIASREF) &&
    ast_checkflag(ref, AST_FLAG_DEFERRED_MODIFIER);

  if(!built && has_written_hat(ref))
    return facts | FACT_HAT;

  if((written_cap(ref) != TK_NONE) || (!built && (type_eph(ref) == TK_ALIASED)))
    return facts & (facts_t)~FACT_HAT;

  return facts;
}

static facts_t facts_of(written_types_t* types, ast_t* type, const env_t* env,
  entry_t* reader);

static void settle(written_types_t* types);

// The facts of the body or of a default of `def`. With a `reader`, they can be
// incomplete, and the reader is evaluated again when they grow. Without one,
// this completes them first. This takes ownership of `args`.
static facts_t facts_of_part(written_types_t* types, ast_t* def, size_t part,
  facts_t* args, size_t count, entry_t* reader)
{
  entry_t* e = get_entry(types, def, part, args, count);

  if(e == NULL)
    return 0;

  if((reader != NULL) &&
    ((e->readers == NULL) || (e->readers->entry != reader)))
  {
    reader_t* r = POOL_ALLOC(reader_t);
    r->entry = reader;
    r->next = e->readers;
    e->readers = r;
  }

  if(reader == NULL)
    settle(types);

  return e->facts;
}

// The type arguments that the default of type parameter `i` can substitute
// directly: the ones before it. Any reference to itself or a later parameter
// is eliminated during default resolution (on a viewpoint's left side or in
// an unused type argument of a renaming alias) and does not contribute to the
// result's written constraint facts.
static facts_t* args_before(const facts_t* args, size_t count, size_t i)
{
  facts_t* before = args_dup(args, count);
  memset(before + i, 0, (count - i) * sizeof(facts_t));
  return before;
}

// The facts of each type argument of a reference to `def`. A valid default
// depends only on the type parameters before it; references to itself or later
// parameters are eliminated during resolution. `reader` is as for
// facts_of_part.
static facts_t* args_of(written_types_t* types, ast_t* def, ast_t* typeargs,
  const env_t* env, entry_t* reader, size_t* count)
{
  ast_t* written = ast_childidx(written_def_of(types, def), 1);
  *count = ast_childcount(written);
  facts_t* args = args_alloc(*count);

  if(*count == 0)
    return args;

  memset(args, 0, *count * sizeof(facts_t));
  ast_t* param = ast_child(written);
  ast_t* arg = (typeargs != NULL) ? ast_child(typeargs) : NULL;

  for(size_t i = 0; param != NULL; i++, param = ast_sibling(param))
  {
    if((arg != NULL) && !ast_checkflag(arg, AST_FLAG_DEFAULT_TYPEARG))
      args[i] = facts_of(types, arg, env, reader);
    else if(ast_id(ast_childidx(param, 2)) != TK_NONE)
      args[i] = facts_of_part(types, def, PART_DEFAULT + i,
        args_before(args, *count, i), *count, reader);

    if(arg != NULL)
      arg = ast_sibling(arg);
  }

  return args;
}

// The facts of the type parameter that `ref` names, without what is written on
// `ref`.
static facts_t param_facts(const written_types_t* types, ast_t* ref,
  const env_t* env)
{
  ast_t* root = typeparam_root((ast_t*)ast_data(ref));

  if(root == NULL)
    return 0;

  ast_t* params = ast_parent(root);

  if((env->params != NULL) && (params == env->params))
  {
    size_t i = ast_index(root);

    if(i >= env->count)
      return 0;

    return env->args[i];
  }

  if(ast_checkflag(root, AST_FLAG_ALIAS_TYPEPARAM))
    return 0;

  if((env->only_open != NULL) && (env->only_open != ref))
    return 0;

  return is_alias_typeparam(root) ? env->declared :
    (FACT_OPEN | not_struct(types));
}

// The facts of what `ref` names, without what is written on `ref`.
static facts_t operand_facts(written_types_t* types, ast_t* ref,
  const env_t* env, entry_t* reader)
{
  if(ast_id(ref) == TK_TYPEPARAMREF)
    return param_facts(types, ref, env);

  ast_t* def = alias_def(types, ref);

  if(def == NULL)
    return 0;

  size_t count;
  facts_t* args = args_of(types, def, ast_childidx(ref, 1), env, reader,
    &count);
  return facts_of_part(types, def, PART_BODY, args, count, reader);
}

// This must count every part of a type that apply_cap_to_type in typealias.c
// writes a capability to. If it misses one, the compiler accepts a capability
// that can't be there. in_constraint_viewpoint in flatten.c must find each
// viewpoint in a constraint that this finds. If it misses one, the flatten pass
// reduces that viewpoint, and later checks of the constraint don't find it.
static facts_t facts_of(written_types_t* types, ast_t* type, const env_t* env,
  entry_t* reader)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      if((ast_id(type) == TK_ISECTTYPE) &&
        ast_checkflag(type, AST_FLAG_MODIFIED_SUBJECT) &&
        (ast_childcount(type) == 2))
        return facts_of(types, ast_child(type), env, reader);

      facts_t facts = 0;

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
        facts |= facts_of(types, child, env, reader);

      return (facts & (facts_t)~HEAD_FACTS) | not_struct(types);
    }

    case TK_TUPLETYPE:
    {
      facts_t facts = 0;

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
        facts |= facts_of(types, child, env, reader);

      return (facts & (facts_t)~HEAD_FACTS) | FACT_TUPLE | FACT_HEAD_TUPLE |
        not_struct(types);
    }

    case TK_ARROW:
    {
      ast_t* recorded = viewpoint_recorded_type(type);

      if(recorded != NULL)
        return facts_of(types, recorded, env, reader);

      return facts_of(types, ast_childidx(type, 1), env, reader) | FACT_ARROW;
    }

    case TK_NOMINAL:
    {
      facts_t facts = is_bare_nominal(type) ? (FACT_BARE | FACT_HEAD_BARE) : 0;
      ast_t* def = (ast_t*)ast_data(type);

      if(def != NULL)
        facts |= (ast_id(def) == TK_STRUCT) ? FACT_HEAD_STRUCT :
          not_struct(types);

      return has_written_hat(type) ? (facts | FACT_HAT) : facts;
    }

    case TK_TYPEPARAMREF:
    case TK_TYPEALIASREF:
      return with_modifiers(type, operand_facts(types, type, env, reader));

    default:
      return 0;
  }
}

static env_t entry_env(ast_t* def, const facts_t* args, size_t count)
{
  env_t env = {ast_childidx(def, 1), args, count, 0, NULL};
  return env;
}

// The type of an entry for a body or a default, as the program wrote it. It can
// be NULL for a body.
static ast_t* entry_type(written_types_t* types, entry_t* e)
{
  ast_t* written = written_def_of(types, e->def);

  if(written == NULL)
    return NULL;

  if(e->part == PART_BODY)
    return typealias_body(written);

  pony_assert(e->part >= PART_DEFAULT);
  ast_t* typeparam = ast_childidx(ast_childidx(written, 1),
    e->part - PART_DEFAULT);
  return ast_childidx(typeparam, 2);
}

// Finish the facts of every entry that is waiting. The facts of an entry only
// grow, and each one that grows makes its readers wait again.
static void settle(written_types_t* types)
{
  while(types->queue != NULL)
  {
    entry_t* e = types->queue;
    types->queue = e->next_queued;
    e->queued = false;

    if(types->over_limit)
      continue;

    ast_t* type = entry_type(types, e);

    if(type == NULL)
      continue;

    env_t env = entry_env(e->def, e->args, e->count);
    facts_t facts = e->facts | facts_of(types, type, &env, e);

    if(facts == e->facts)
      continue;

    e->facts = facts;

    for(reader_t* r = e->readers; r != NULL; r = r->next)
      enqueue(types, r->entry);
  }
}

static facts_t complete_facts(written_types_t* types, ast_t* type,
  const env_t* env)
{
  return facts_of(types, type, env, NULL);
}

// A reference that a walk still has to follow: the entry that it leads to, and
// the entry that it's in, or NULL if it's in the checked type itself.
typedef struct pending_t
{
  entry_t* entry;
  entry_t* from;
  ast_t* ref;
  struct pending_t* next;
} pending_t;

typedef struct walk_t
{
  written_types_t* types;
  size_t id;
  // In the order of the program, depth first: the references in an entry come
  // before those that follow the reference to that entry. So the first error
  // doesn't depend on what earlier walks have found, unless aliases name each
  // other.
  pending_t* pending;
  // The checked type.
  ast_t* root;
  // The entry that is being checked, or NULL in the checked type itself.
  entry_t* entry;
  // Whether a NullablePointer is right depends on FACT_NOT_STRUCT, which
  // `types` doesn't have.
  bool needs_not_struct;
  written_error_t error;
  // If an earlier walk recorded the error in an entry, that entry and the
  // reference that led to it.
  entry_t* known;
  ast_t* known_ref;
} walk_t;

static bool fail(walk_t* w, written_error_kind_t kind, ast_t* node,
  token_id cap)
{
  w->error.kind = kind;
  w->error.at = node;
  w->error.node = node;
  w->error.cap = cap;
  w->error.param = NULL;
  return false;
}

// Check a part of `def` later in this walk. `ref` is the reference to `def`.
// This takes ownership of `args`.
static bool visit(walk_t* w, ast_t* ref, ast_t* def, size_t part, facts_t* args,
  size_t count)
{
  entry_t* e = get_entry(w->types, def, part, args, count);

  // finish_check reports the limit.
  if(e == NULL)
    return false;

  pending_t* p = POOL_ALLOC(pending_t);
  p->entry = e;
  p->from = w->entry;
  p->ref = ref;
  p->next = w->pending;
  w->pending = p;
  return true;
}

// Check the parts of the alias `def` that `ref` uses. The constraints of its
// type parameters are checked only where they are declared.
static bool visit_alias(walk_t* w, ast_t* ref, ast_t* def, ast_t* typeargs,
  const env_t* env)
{
  size_t count;
  facts_t* args = args_of(w->types, def, typeargs, env, NULL, &count);
  bool ok = true;
  ast_t* arg = (typeargs != NULL) ? ast_child(typeargs) : NULL;

  for(size_t i = 0; ok && (i < count); i++)
  {
    if((arg == NULL) || ast_checkflag(arg, AST_FLAG_DEFAULT_TYPEARG))
      ok = visit(w, ref, def, PART_DEFAULT + i, args_before(args, count, i),
        count);

    if(arg != NULL)
      arg = ast_sibling(arg);
  }

  ok = ok && visit(w, ref, def, PART_BODY, args_dup(args, count), count);
  args_free(args, count);
  return ok;
}

// Whether the capability written on `ref` can be there.
static bool check_cap(walk_t* w, ast_t* ref, const env_t* env)
{
  token_id cap = written_cap(ref);

  if(cap == TK_NONE)
    return true;

  facts_t facts = operand_facts(w->types, ref, env, NULL);

  if((facts & FACT_HEAD_TUPLE) != 0)
    return fail(w, WRITTEN_ERROR_TUPLE_CAP, ref, cap);

  if(!is_cap_set(cap))
    return ((facts & FACT_BARE) == 0) || cap_compatible_with_bare(cap) ||
      fail(w, WRITTEN_ERROR_BARE_CAP, ref, cap);

  // A capability set can only be in a constraint or a condition. A viewpoint
  // can't, so check_constraint and finish_narrowings (flatten.c) report it.
  return ((facts & FACT_ARROW) != 0) || ((facts & FACT_OPEN) == 0) ||
    fail(w, WRITTEN_ERROR_SET_ON_PARAM, ref, cap);
}

// The facts that `type` has whatever the type arguments in `env` are.
static facts_t facts_as_declared(written_types_t* types, ast_t* type,
  const env_t* env)
{
  facts_t* none = args_alloc(env->count);

  if(env->count > 0)
    memset(none, 0, env->count * sizeof(facts_t));

  env_t declared = *env;
  declared.args = none;
  facts_t facts = complete_facts(types, type, &declared);
  args_free(none, env->count);
  return facts;
}

// Which of `facts` `type` has because of the type arguments in `env`.
static facts_t facts_from_args(written_types_t* types, ast_t* type,
  const env_t* env, facts_t facts)
{
  facts_t given = 0;

  for(size_t i = 0; i < env->count; i++)
    given |= env->args[i];

  // `facts` are only about the type itself, so `type` can get one from the type
  // arguments only if one of them has it.
  if((given & facts) == 0)
    return 0;

  facts &= complete_facts(types, type, env);

  return (facts == 0) ? 0 :
    (facts & (facts_t)~facts_as_declared(types, type, env));
}

// Whether `type`, a type argument of NullablePointer, is a struct as far as the
// type arguments in `env` decide that. If this can need FACT_NOT_STRUCT and
// doesn't have it, it gives true and sets `needs_not_struct`.
static bool check_nullable_typearg(walk_t* w, ast_t* type, const env_t* env)
{
  if(w->types->has_not_struct)
    return (facts_from_args(w->types, type, env, FACT_NOT_STRUCT) == 0) ||
      fail(w, WRITTEN_ERROR_NOT_STRUCT_TYPEARG, type, TK_NONE);

  if(w->needs_not_struct || (env->count == 0) ||
    ((complete_facts(w->types, type, env) & FACT_HEAD_STRUCT) != 0))
    return true;

  written_types_t* types = with_not_struct(w->types);
  types->walks++;
  facts_t facts = facts_as_declared(types, type, env);

  // Going over the limit takes long. This can be reached many times in a walk,
  // so let the check that needs the fact find that out, instead of doing it
  // again here.
  w->needs_not_struct = types->over_limit || ((facts & FACT_NOT_STRUCT) == 0);
  start_over(types);
  return true;
}

// False if the type arguments in `env` put a struct or a bare type where it
// can't be, or give NullablePointer another type than a struct. A place that is
// wrong for all type arguments gives true, because that error is reported where
// the type is written. A wrong NullablePointer can also give true, see
// check_nullable_typearg.
static bool check_place(walk_t* w, ast_t* type, const env_t* env)
{
  ast_t* parent = ast_parent(type);
  written_error_kind_t if_struct = WRITTEN_ERROR_STRUCT_MEMBER;
  written_error_kind_t if_bare = WRITTEN_ERROR_BARE_MEMBER;
  facts_t wrong = FACT_HEAD_STRUCT | FACT_HEAD_BARE;

  switch(ast_id(parent))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      break;

    case TK_TYPEARGS:
    {
      ast_t* nominal = ast_parent(parent);
      ast_t* def = (ast_id(nominal) == TK_NOMINAL) ?
        (ast_t*)ast_data(nominal) : NULL;

      if(def == NULL)
        return true;

      if(is_nullable_pointer(nominal))
        return check_nullable_typearg(w, type, env);

      ast_t* typeparam = ast_childidx(ast_childidx(def, 1), ast_index(type));

      if(typeparam == NULL)
        return true;

      if(typeparam_takes(typeparam, UNION_MEMBER_STRUCT))
        wrong &= (facts_t)~FACT_HEAD_STRUCT;

      if(typeparam_takes(typeparam, UNION_MEMBER_BARE))
        wrong &= (facts_t)~FACT_HEAD_BARE;

      if_struct = WRITTEN_ERROR_STRUCT_TYPEARG;
      if_bare = WRITTEN_ERROR_BARE_TYPEARG;
      break;
    }

    default:
      return true;
  }

  facts_t facts = facts_from_args(w->types, type, env, wrong);

  if((facts & FACT_HEAD_STRUCT) != 0)
    return fail(w, if_struct, type, TK_NONE);

  return ((facts & FACT_HEAD_BARE) == 0) || fail(w, if_bare, type, TK_NONE);
}

static bool check_places(walk_t* w, ast_t* parent, const env_t* env)
{
  for(ast_t* child = ast_child(parent); child != NULL;
    child = ast_sibling(child))
  {
    if(!ast_checkflag(child, AST_FLAG_BUILT_TYPE) &&
      !check_place(w, child, env))
      return false;
  }

  return true;
}

// If a type has an error inside it and also can't be where it is, this reports
// the one inside it.
static bool check_type(walk_t* w, ast_t* type, const env_t* env)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(!check_type(w, child, env))
          return false;
      }

      return (ast_id(type) == TK_TUPLETYPE) || check_places(w, type, env);

    case TK_ARROW:
    {
      ast_t* recorded = viewpoint_recorded_type(type);

      if(recorded != NULL)
        return check_type(w, recorded, env);

      return check_type(w, ast_child(type), env) &&
        check_type(w, ast_childidx(type, 1), env);
    }

    case TK_TYPEPARAMREF:
      return check_cap(w, type, env);

    case TK_NOMINAL:
    {
      ast_t* typeargs = ast_childidx(type, 2);

      for(ast_t* arg = ast_child(typeargs); arg != NULL;
        arg = ast_sibling(arg))
      {
        if(!ast_checkflag(arg, AST_FLAG_BUILT_TYPE) &&
          !check_type(w, arg, env))
          return false;
      }

      if(!check_places(w, typeargs, env))
        return false;

      // The body of an alias is checked where it is written, and so is the
      // interface of a lambda type in it.
      ast_t* def = (w->entry != NULL) ? alias_lambda_def(type) : NULL;

      if(def == NULL)
        return true;

      size_t count;
      facts_t* args = args_of(w->types, def, typeargs, env, NULL, &count);
      return visit(w, type, def, PART_LAMBDA, args, count);
    }

    case TK_TYPEALIASREF:
    {
      ast_t* typeargs = ast_childidx(type, 1);

      for(ast_t* arg = ast_child(typeargs); arg != NULL;
        arg = ast_sibling(arg))
      {
        if(!ast_checkflag(arg, AST_FLAG_DEFAULT_TYPEARG) &&
          !check_type(w, arg, env))
          return false;
      }

      if(!check_cap(w, type, env))
        return false;

      ast_t* def = alias_def(w->types, type);
      return (def == NULL) || visit_alias(w, type, def, typeargs, env);
    }

    default:
      return true;
  }
}

// The part of the constraint `type` that is ephemeral: `type` or a member.
static ast_t* ephemeral_member(walk_t* w, ast_t* type, const env_t* env)
{
  if((ast_id(type) != TK_UNIONTYPE) && (ast_id(type) != TK_ISECTTYPE))
    return type;

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if((complete_facts(w->types, child, env) & FACT_HAT) != 0)
      return ephemeral_member(w, child, env);
  }

  return type;
}

// Whether `type` can be a constraint. This doesn't check its type arguments or
// the capabilities in it.
static bool check_constraint(walk_t* w, ast_t* type, const env_t* env)
{
  facts_t facts = complete_facts(w->types, type, env);

  if((facts & NOT_IN_CONSTRAINT) == 0)
    return true;

  if((facts & FACT_TUPLE) != 0)
    return fail(w, WRITTEN_ERROR_TUPLE, type, TK_NONE);

  if((facts & FACT_HAT) != 0)
    return fail(w, WRITTEN_ERROR_EPHEMERAL, ephemeral_member(w, type, env),
      TK_NONE);

  return fail(w, WRITTEN_ERROR_ARROW, type, TK_NONE);
}

// Check a constraint. A type that can't be one gets that error, even if a
// capability on it is wrong too.
static bool check_written_constraint(walk_t* w, ast_t* type, const env_t* env)
{
  return check_constraint(w, type, env) && check_type(w, type, env);
}

static bool check_lambda(walk_t* w, ast_t* def, const env_t* env)
{
  for(ast_t* method = ast_child(ast_childidx(def, 4)); method != NULL;
    method = ast_sibling(method))
  {
    AST_GET_CHILDREN(method, cap, id, typeparams, params, result);

    for(ast_t* tp = ast_child(typeparams); tp != NULL; tp = ast_sibling(tp))
    {
      ast_t* constraint = ast_childidx(tp, 1);

      if(!is_own_constraint(constraint, tp) &&
        !check_written_constraint(w, constraint, env))
        return false;

      if(!check_type(w, ast_childidx(tp, 2), env))
        return false;
    }

    for(ast_t* p = ast_child(params); p != NULL; p = ast_sibling(p))
    {
      if(!check_type(w, ast_childidx(p, 1), env))
        return false;
    }

    if(!check_type(w, result, env))
      return false;
  }

  return true;
}

static bool check_part(walk_t* w, entry_t* e)
{
  env_t env = entry_env(e->def, e->args, e->count);

  if(e->part == PART_LAMBDA)
    return check_lambda(w, program_written_def(e->def), &env);

  ast_t* type = entry_type(w->types, e);
  return (type == NULL) || check_type(w, type, &env);
}

// `visit` puts each reference before the earlier ones. Turn the ones before
// `end` around, so that they are in the order of the program.
static void reverse_pending(walk_t* w, pending_t* end)
{
  pending_t* reversed = end;

  while(w->pending != end)
  {
    pending_t* p = w->pending;
    w->pending = p->next;
    p->next = reversed;
    reversed = p;
  }

  w->pending = reversed;
}

static bool check_entry(walk_t* w, pending_t* p)
{
  entry_t* e = p->entry;

  if(e->result == RESULT_ERROR)
  {
    w->entry = p->from;
    w->error = e->error;
    w->known = e;
    w->known_ref = p->ref;
    return false;
  }

  pending_t* after = w->pending;
  w->entry = e;
  bool ok = check_part(w, e);
  reverse_pending(w, after);
  return ok;
}

static void start_walk(walk_t* w, written_types_t* types, ast_t* root)
{
  memset(w, 0, sizeof(walk_t));
  w->types = types;
  w->root = root;
  w->id = ++w->types->walks;
}

// Check the entries that the checked type led to. `ok` is whether the type
// itself is good. An entry is good only if all that it leads to is, and the
// entries can lead to each other. So record that they are good after the whole
// walk.
static bool run_walk(walk_t* w, bool ok)
{
  entry_t* visited = NULL;
  reverse_pending(w, NULL);

  while(ok && (w->pending != NULL) && !w->types->over_limit)
  {
    pending_t* p = w->pending;
    entry_t* e = p->entry;
    w->pending = p->next;

    if((e->result != RESULT_OK) && (e->walk != w->id))
    {
      e->walk = w->id;
      e->from = p->from;
      e->ref = p->ref;
      e->next_visited = visited;
      visited = e;
      ok = check_entry(w, p);
    }

    POOL_FREE(pending_t, p);
  }

  while(w->pending != NULL)
  {
    pending_t* next = w->pending->next;
    POOL_FREE(pending_t, w->pending);
    w->pending = next;
  }

  if(!ok || w->types->over_limit)
    return false;

  // Whether these entries are good isn't known yet.
  if(w->needs_not_struct)
    return true;

  for(entry_t* e = visited; e != NULL; e = e->next_visited)
    e->result = RESULT_OK;

  return true;
}

// The type arguments of `ref`, which refers to an alias or to the interface of
// a lambda type. For an alias in an expression, `ref` is the type arguments, or
// its name if there are none.
static ast_t* ref_typeargs(ast_t* ref)
{
  switch(ast_id(ref))
  {
    case TK_NOMINAL:
      return ast_childidx(ref, 2);

    case TK_TYPEALIASREF:
      return ast_childidx(ref, 1);

    case TK_TYPEARGS:
      return ref;

    default:
      return NULL;
  }
}

// Whether a type has `error` in the environment `env`. If `inner` is NULL, the
// error is in the type itself. Otherwise it's in the entry `inner`, or in one
// that `inner` leads to, and `ref` is the reference to `inner` in the type.
// This looks only at the way to the error.
static bool has_error(written_types_t* types, const written_error_t* error,
  ast_t* ref, entry_t* inner, env_t env)
{
  facts_t* args = NULL;
  size_t count = 0;

  for(entry_t* e = inner; e != NULL; e = e->inner)
  {
    size_t e_count;
    facts_t* e_args = args_of(types, e->def, ref_typeargs(ref), &env, NULL,
      &e_count);

    args_free(args, count);
    args = e_args;
    count = e_count;
    env = entry_env(e->def, args, count);
    ref = e->inner_ref;
  }

  walk_t w;
  memset(&w, 0, sizeof(walk_t));
  w.types = types;
  bool ok;

  switch(error->kind)
  {
    case WRITTEN_ERROR_TUPLE:
    case WRITTEN_ERROR_EPHEMERAL:
    case WRITTEN_ERROR_ARROW:
      ok = check_constraint(&w, error->node, &env);
      break;

    case WRITTEN_ERROR_STRUCT_MEMBER:
    case WRITTEN_ERROR_BARE_MEMBER:
    case WRITTEN_ERROR_STRUCT_TYPEARG:
    case WRITTEN_ERROR_BARE_TYPEARG:
    case WRITTEN_ERROR_NOT_STRUCT_TYPEARG:
      ok = check_place(&w, error->node, &env);
      break;

    default:
      ok = check_cap(&w, error->node, &env);
      break;
  }

  args_free(args, count);
  return !ok && (w.error.kind == error->kind);
}

// Whether the definition of `e` has the error of `e` whatever its type
// arguments are. Facts can only add errors, so check it without any.
static bool has_error_as_declared(written_types_t* types, entry_t* e)
{
  if(e->as_declared == RESULT_UNKNOWN)
  {
    facts_t* args = args_alloc(e->count);

    if(e->count > 0)
      memset(args, 0, e->count * sizeof(facts_t));

    e->as_declared = has_error(types, &e->error, e->inner_ref, e->inner,
      entry_env(e->def, args, e->count)) ? RESULT_ERROR : RESULT_OK;
    args_free(args, e->count);
  }

  return e->as_declared == RESULT_ERROR;
}

// The environment of a type that isn't reached through a reference. In the
// constraint of an alias's type parameter, the alias's type parameters count as
// open, because the rules don't apply to the constraint again at a use. In the
// alias's body and defaults they have no facts, because each use checks those
// with its type arguments.
static env_t declared_env(ast_t* type)
{
  env_t env = {NULL, NULL, 0, 0, NULL};
  env.declared = in_typeparam_constraint(type) ? FACT_OPEN : 0;
  return env;
}

// The reference in `search`, a part of `error->at`, to the type parameter that
// makes a capability set an error, or NULL if there is none. `ref` and `inner`
// are the way from `error->at` to the error, as for has_error.
static ast_t* find_open_param(written_types_t* types,
  const written_error_t* error, ast_t* ref, entry_t* inner, ast_t* search)
{
  if(ast_id(search) == TK_TYPEPARAMREF)
  {
    env_t env = declared_env(error->at);
    env.only_open = search;

    if(has_error(types, error, ref, inner, env))
      return search;
  }

  for(ast_t* child = ast_child(search); child != NULL;
    child = ast_sibling(child))
  {
    ast_t* found = find_open_param(types, error, ref, inner, child);

    if(found != NULL)
      return found;
  }

  return NULL;
}

// Record the error of `w` in each entry that led to it, and set where it is.
static void record_error(walk_t* w)
{
  entry_t* inner = w->known;
  ast_t* ref = w->known_ref;

  for(entry_t* e = w->entry; e != NULL; e = e->from)
  {
    e->result = RESULT_ERROR;
    e->error = w->error;
    e->inner = inner;
    e->inner_ref = ref;
    inner = e;
    ref = e->ref;
  }

  // If a definition always has the error, so has each one that leads to it. The
  // place is in the last one that does.
  while((inner != NULL) && has_error_as_declared(w->types, inner))
  {
    ref = inner->inner_ref;
    inner = inner->inner;
  }

  w->error.at = (inner != NULL) ? ref : w->error.node;

  if(w->error.kind == WRITTEN_ERROR_SET_ON_PARAM)
    w->error.param = find_open_param(w->types, &w->error, ref, inner,
      w->error.at);
}

static bool finish_check(walk_t* w, bool ok, written_error_t* error)
{
  if(run_walk(w, ok))
    return true;

  if(w->types->over_limit)
  {
    fail(w, WRITTEN_ERROR_LIMIT, w->root, TK_NONE);
  } else {
    // Explaining the error can need as many new entries as finding it, so count
    // them as a new walk with its own limit.
    w->types->walks++;
    record_error(w);
  }

  *error = w->error;
  start_over(w->types);
  return false;
}

bool written_type_check(ast_t* type, bool constraint, written_error_t* error)
{
  written_types_t* types = program_written_types(type);
  env_t env = declared_env(type);

  while(true)
  {
    walk_t w;
    start_walk(&w, types, type);
    bool ok = constraint ? check_written_constraint(&w, type, &env) :
      check_type(&w, type, &env);

    if(!finish_check(&w, ok, error))
      return false;

    if(!w.needs_not_struct)
      return true;

    types = with_not_struct(types);
  }
}

bool written_alias_check(ast_t* def, ast_t* typeargs, ast_t* at,
  written_error_t* error)
{
  if(program_written_def(def) == NULL)
    return true;

  written_types_t* types = program_written_types(def);
  env_t env = declared_env(at);

  while(true)
  {
    walk_t w;
    start_walk(&w, types, at);

    if(!finish_check(&w, visit_alias(&w, at, def, typeargs, &env), error))
      return false;

    if(!w.needs_not_struct)
      return true;

    types = with_not_struct(types);
  }
}

static facts_t whole_type_facts(ast_t* type)
{
  written_types_t* types = program_written_types(type);

  // The passes can ask about one type many times, so don't try again.
  if(types->has_limit_error)
    return 0;

  types->walks++;
  env_t env = declared_env(type);
  facts_t facts = complete_facts(types, type, &env);
  start_over(types);
  return facts;
}

bool written_type_has_arrow(ast_t* type)
{
  return (whole_type_facts(type) & FACT_ARROW) != 0;
}

bool written_type_can_be_constraint(ast_t* type)
{
  return (whole_type_facts(type) & NOT_IN_CONSTRAINT) == 0;
}

written_types_t* written_types_create_live()
{
  written_types_t* types = written_types_create();
  types->use_live_defs = true;
  return types;
}

bool written_type_can_be_constraint_live(ast_t* type,
  written_types_t* live_types)
{
  written_types_t* types = (live_types != NULL) ? live_types :
    written_types_create_live();

  if(types->has_limit_error)
    return true;

  types->walks++;
  env_t env = declared_env(type);
  facts_t facts = complete_facts(types, type, &env);
  bool ok = types->over_limit || ((facts & NOT_IN_CONSTRAINT) == 0);

  if(live_types != NULL)
    start_over(types);
  else
    written_types_free(types);

  return ok;
}
