#include "reach.h"
#include "type_identity.h"
#include "reach_subtype.h"
#include "../ast/astbuild.h"
#include "../codegen/gencall.h"
#include "../codegen/genname.h"
#include "../codegen/genopt.h"
#include "../expr/call.h"
#include "../expr/control.h"
#include "../expr/match.h"
#include "../pass/expr.h"
#include "../pass/pass.h"
#include "../pass/sugar.h"
#include "../pass/timing.h"
#include "../pass/traits.h"
#include "../pkg/ifdef.h"
#include "../pkg/package.h"
#include "../type/alias.h"
#include "../type/assemble.h"
#include "../type/cap.h"
#include "../type/lookup.h"
#include "../type/overlap.h"
#include "../type/reify.h"
#include "../type/safeto.h"
#include "../type/subtype.h"
#include "../type/subtype_cache.h"
#include "../type/typealias.h"
#include "../type/typeforms.h"
#include "../type/typeparam.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <stdio.h>
#include <string.h>

#ifdef USE_REACH_INSTRUMENT
// File-scope statics: safe because compilation is single-threaded.
static size_t reach_ct_add_types_to_trait_calls = 0;
static size_t reach_ct_add_traits_to_type_calls = 0;
static size_t reach_ct_scan_candidates = 0;
static size_t reach_ct_scan_batches = 0;
// is_subtype + is_eqtype from the scan sites
static size_t reach_ct_subtype_check_calls = 0;
// Cap-variant fan-out entries (each queues 2-3 rmethods).
static size_t reach_ct_cap_variant_batches_box = 0;
static size_t reach_ct_cap_variant_batches_tag = 0;
static size_t reach_ct_cap_variant_batches_prim = 0;

static void reach_instrument_reset(void)
{
  reach_ct_add_types_to_trait_calls = 0;
  reach_ct_add_traits_to_type_calls = 0;
  reach_ct_scan_candidates = 0;
  reach_ct_scan_batches = 0;
  reach_ct_subtype_check_calls = 0;
  reach_ct_cap_variant_batches_box = 0;
  reach_ct_cap_variant_batches_tag = 0;
  reach_ct_cap_variant_batches_prim = 0;
}

static void reach_instrument_report(reach_t* r)
{
  size_t types = reach_types_size(&r->types);

  if(types == 0 && reach_ct_scan_batches == 0)
    return;

  double mean_scan = reach_ct_scan_batches
    ? (double)reach_ct_scan_candidates / (double)reach_ct_scan_batches
    : 0.0;

  fprintf(stderr, "reach-instrument:\n");
  fprintf(stderr, "  reach_types_size:               %zu\n", types);
  fprintf(stderr, "  concretes_bucket_size:          %zu\n",
    reach_type_cache_size(&r->concretes));
  fprintf(stderr, "  traits_bucket_size:             %zu\n",
    reach_type_cache_size(&r->traits));
  fprintf(stderr, "  add_types_to_trait_calls:       %zu\n",
    reach_ct_add_types_to_trait_calls);
  fprintf(stderr, "  add_traits_to_type_calls:       %zu\n",
    reach_ct_add_traits_to_type_calls);
  fprintf(stderr, "  scan_batches:                   %zu\n",
    reach_ct_scan_batches);
  fprintf(stderr, "  scan_candidates_total:          %zu\n",
    reach_ct_scan_candidates);
  fprintf(stderr, "  scan_candidates_mean_per_batch: %.2f\n", mean_scan);
  fprintf(stderr, "  subtype_check_calls_from_scans: %zu\n",
    reach_ct_subtype_check_calls);
  fprintf(stderr, "  cap_variant_batches_box_origin: %zu\n",
    reach_ct_cap_variant_batches_box);
  fprintf(stderr, "  cap_variant_batches_tag_origin: %zu\n",
    reach_ct_cap_variant_batches_tag);
  fprintf(stderr, "  cap_variant_batches_primitive:  %zu\n",
    reach_ct_cap_variant_batches_prim);
}
#endif

DEFINE_STACK(reach_method_stack, reach_method_stack_t, reach_method_t);
DEFINE_STACK(reach_literal_stack, reach_literal_stack_t, reach_type_t);

static reach_method_t* add_rmethod(reach_t* r, reach_type_t* t,
  reach_method_name_t* n, token_id cap, ast_t* typeargs, pass_opt_t* opt,
  bool internal);

static reach_type_t* add_type(reach_t* r, ast_t* type, pass_opt_t* opt);
static reach_type_t* add_stored_type(reach_t* r, ast_t* type,
  pass_opt_t* opt);

static reach_type_t* add_unused_type(reach_t* r, ast_t* type,
  pass_opt_t* opt);

static bool use_specialization(deferred_reification_t* fun, pass_opt_t* opt);

static const char* make_type_mangle(ast_t* type, pass_opt_t* opt);

static reach_type_t* reachable_method(reach_t* r, deferred_reification_t* reify,
  ast_t* type, const char* name, ast_t* typeargs, pass_opt_t* opt);

static void reachable_expr(reach_t* r, reach_method_t* m,
  ast_t* ast, pass_opt_t* opt);

// Infinitely recursive generic instantiation — a generic function or type that
// instantiates itself with an ever-growing type argument, e.g.
// Foo[Bar[Bar[...]]] (deepens one level per step) or Foo[(A, A)] (doubles in
// size per step) — is undecidable in general, so rather than diverging until we
// exhaust memory we bound each instantiated type and report a useful error.
//
// We bound on two axes, because each catches a shape the other misses cheaply:
//
//  * Nesting DEPTH (REACH_TYPE_DEPTH_LIMIT). "Linear" recursion adds one type
//    level per step with ~constant nodes per level. Each individual type stays
//    small, but the chain of O(depth) intermediate types costs O(depth^2)
//    cumulatively, so we must stop it at a shallow depth — the depth cap trips
//    at 128 (real generic nesting is a handful of levels), keeping the
//    cumulative cost tiny.
//
//  * Node-count SIZE (REACH_TYPE_SIZE_LIMIT). A "branching" type argument like
//    (A, A) doubles in node count each step while its nesting depth grows by
//    only one, so the depth cap would let it reach ~2^128 nodes — a single,
//    shallow, astronomically large type. The size cap bounds that directly,
//    catching any branching factor at a small depth. The whole standard library
//    plus its test suite never builds a type bigger than ~130 nodes, so 2048 is
//    generous headroom.
//
//    A type can double in what its aliases expand to and not in how it's
//    written. REACH_EXPANDED_SIZE_LIMIT catches that. It's higher, because a
//    program can use an alias to write a big type that doesn't grow: with `type
//    Row[X] is (X, X, X, X, X, X, X, X)`, Row[Row[A]] has A in it 64 times.
//
// (Both are a different axis from GENNAME_MAX_ALIAS_DEPTH, which bounds how
// many nested aliases a type's name unfolds.)
#define REACH_TYPE_DEPTH_LIMIT 128
#define REACH_TYPE_SIZE_LIMIT 2048
#define REACH_EXPANDED_SIZE_LIMIT 8192

// How many levels of nesting a generic alias counts as. The type checker
// unfolds the aliases in a type again each time that it compares the type, so a
// chain of types with nested aliases has to stop sooner than one without them.
#define REACH_ALIAS_DEPTH 4

// The body of a generic alias that is being measured, and the reference to the
// alias. `outer` is the body that has the reference in it, or NULL if it isn't
// in one.
typedef struct alias_body_t
{
  ast_t* alias;
  struct alias_body_t* outer;
} alias_body_t;

static ast_t* alias_typearg(ast_t* alias, ast_t* typeparamref)
{
  AST_GET_CHILDREN((ast_t*)ast_data(alias), id, typeparams);
  ast_t* typearg = ast_child(ast_childidx(alias, 1));

  for(ast_t* p = ast_child(typeparams); (p != NULL) && (typearg != NULL);
    p = ast_sibling(p))
  {
    if(ast_name(ast_child(p)) == ast_name(ast_child(typeparamref)))
      return typearg;

    typearg = ast_sibling(typearg);
  }

  return NULL;
}

// Accumulate the AST node count of a type subtree into *count, stopping the
// descent as soon as it exceeds the limit so the walk stays O(limit) even on a
// pathologically large (e.g. exponentially branching) input.
static void reach_written_size_acc(ast_t* type, size_t* count)
{
  if(*count > REACH_TYPE_SIZE_LIMIT)
    return;

  (*count)++;

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
    reach_written_size_acc(child, count);
}

// As reach_written_size_acc, but the type arguments of an alias count once for
// each use of the type parameter in what the alias expands to: with `type T[X]
// is (X, X)`, T[T[A]] has one more alias than T[A] and is twice as big. Of the
// alias's body, only the aliases in it count, because the rest doesn't grow.
// `body` is the body that has `type` in it, or NULL. A recursive alias isn't
// expanded again inside its own body.
static void reach_expanded_size_acc(ast_t* type, alias_body_t* body,
  size_t* count)
{
  if(*count > REACH_EXPANDED_SIZE_LIMIT)
    return;

  if((body != NULL) && (ast_id(type) == TK_TYPEPARAMREF))
  {
    ast_t* typearg = alias_typearg(body->alias, type);

    if(typearg != NULL)
      reach_expanded_size_acc(typearg, body->outer, count);

    return;
  }

  bool alias = ast_id(type) == TK_TYPEALIASREF;

  if((body == NULL) || alias)
    (*count)++;

  if(alias && (ast_id(ast_childidx(type, 1)) != TK_NONE))
  {
    ast_t* def = (ast_t*)ast_data(type);
    alias_body_t* b = body;

    while((b != NULL) && ((ast_t*)ast_data(b->alias) != def))
      b = b->outer;

    if(b == NULL)
    {
      alias_body_t inner = {type, body};
      reach_expanded_size_acc(ast_childidx(def, 3), &inner, count);
      return;
    }
  }

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
    reach_expanded_size_acc(child, body, count);
}

// Whether a type is over a size limit, as it's written or as its aliases
// expand. Neither covers the other, because an alias can leave out a type
// argument that grows: with `type Keep[X, Y] is Array[X]`, Keep[A, (A, A)]
// expands to Array[A]. Used to detect branching runaway generic instantiation
// in add_nominal and add_rmethod.
static bool reach_type_too_big(ast_t* type)
{
  size_t written = 0;
  reach_written_size_acc(type, &written);

  if(written > REACH_TYPE_SIZE_LIMIT)
    return true;

  size_t expanded = 0;
  reach_expanded_size_acc(type, NULL, &expanded);
  return expanded > REACH_EXPANDED_SIZE_LIMIT;
}

static size_t reach_type_depth(ast_t* type);

// Greatest reach_type_depth over a sibling list — the type arguments of a
// nominal, or the elements of a union/intersection/tuple. `first` is the first
// sibling (NULL for an empty list, which is depth 0). Stops climbing once the
// running max exceeds the limit so the walk stays cheap.
static size_t reach_siblings_max_depth(ast_t* first)
{
  size_t max = 0;

  for(ast_t* p = first; p != NULL; p = ast_sibling(p))
  {
    size_t d = reach_type_depth(p);

    if(d > max)
      max = d;

    if(max > REACH_TYPE_DEPTH_LIMIT)
      break;
  }

  return max;
}

// Structural nesting depth of a type AST: a non-generic nominal is 1, a generic
// nominal is 1 + the deepest of its type arguments, and unions/intersections/
// tuples are 1 + the deepest of their elements. Used to detect linear runaway
// generic instantiation in add_nominal and add_rmethod. Only ever called on
// types that already passed the size check, so it is bounded by that.
//
// A generic alias is REACH_ALIAS_DEPTH + the deepest of its type arguments: a
// class that instantiates itself with Alias[A] grows by one alias per step. An
// alias isn't unfolded, because a recursive one (e.g. `type Tree is (None |
// Array[Tree])`) would unfold forever.
static size_t reach_type_depth(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
      // typeargs is the third child; ast_child of a non-generic nominal's
      // TK_NONE typeargs is NULL, giving depth 1.
      return 1 + reach_siblings_max_depth(ast_child(ast_childidx(type, 2)));

    case TK_TYPEALIASREF:
    {
      ast_t* typearg = ast_child(ast_childidx(type, 1));

      if(typearg == NULL)
        return 1;

      return REACH_ALIAS_DEPTH + reach_siblings_max_depth(typearg);
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      return 1 + reach_siblings_max_depth(ast_child(type));

    default:
      return 1;
  }
}

bool reach_type_over_limit(ast_t* type)
{
  return reach_type_too_big(type) ||
    (reach_type_depth(type) > REACH_TYPE_DEPTH_LIMIT);
}

bool reach_typeargs_over_limit(ast_t* typeargs)
{
  return reach_type_too_big(typeargs) ||
    (reach_siblings_max_depth(ast_child(typeargs)) > REACH_TYPE_DEPTH_LIMIT);
}

// Report a runaway generic instantiation and flag the run as failed. The two
// reporters share the emit-once guard (the same flag) so a run reports at most
// one limit error regardless of how many over-limit types or methods we hit;
// the genexe / codegen_gen_test drivers check reach_limit_exceeded after
// reach_finish() and fail the build (see reach_limit_exceeded). `ast` should
// be the user's generic definition so the error lands on their source.
static void report_type_size_exceeded(reach_t* r, ast_t* ast, pass_opt_t* opt)
{
  if(r->limit_exceeded)
    return;

  r->limit_exceeded = true;
  ast_error(opt->check.errors, ast,
    "a generic instantiation produced a type argument that grew too large "
    "during reachability analysis. This usually means a generic function or "
    "type instantiates itself with an ever-growing type argument; infinitely "
    "recursive generic types are not supported. The type arguments of a type "
    "alias count once for each time that the alias uses them");
}

static void report_type_depth_exceeded(reach_t* r, ast_t* ast, pass_opt_t* opt)
{
  if(r->limit_exceeded)
    return;

  r->limit_exceeded = true;
  ast_error(opt->check.errors, ast,
    "reached the maximum type instantiation depth of %d during reachability "
    "analysis. This usually means a generic function or type instantiates "
    "itself with an ever-growing type argument; infinitely recursive generic "
    "types are not supported. A generic type alias counts as %d levels",
    REACH_TYPE_DEPTH_LIMIT, REACH_ALIAS_DEPTH);
}

static size_t reach_method_hash(reach_method_t* m)
{
  return ponyint_hash_str(m->name);
}

static bool reach_method_cmp(reach_method_t* a, reach_method_t* b)
{
  return a->name == b->name;
}

DEFINE_HASHMAP(reach_methods, reach_methods_t, reach_method_t,
  reach_method_hash, reach_method_cmp, NULL);

static size_t reach_mangled_hash(reach_method_t* m)
{
  return ponyint_hash_str(m->mangled_name);
}

static bool reach_mangled_cmp(reach_method_t* a, reach_method_t* b)
{
  return a->mangled_name == b->mangled_name;
}

static void bare_member_cache_free(struct bare_member_cache_t* cache);

static void reach_mangled_free(reach_method_t* m)
{
  while(m->gc_callees != NULL)
  {
    reach_callee_t* next = m->gc_callees->next;
    POOL_FREE(reach_callee_t, m->gc_callees);
    m->gc_callees = next;
  }

  bare_member_cache_free(m->bare_members);

  if(m->present != NULL)
    ponyint_pool_free_size(m->param_count * sizeof(size_t), m->present);

  if(m->default_args != NULL)
    ponyint_pool_free_size(m->param_count * sizeof(reach_method_t*),
      m->default_args);

  if(m->param_count > 0)
    ponyint_pool_free_size(m->param_count * sizeof(reach_param_t), m->params);

  if(m->c_method != NULL)
    m->c_method->free_fn(m->c_method);

  // If m->fun exists, it owns the typeargs.
  if(m->fun == NULL)
    ast_free_unattached(m->typeargs);

  ast_free_unattached(m->combined_result);
  deferred_reify_free(m->fun);

  POOL_FREE(reach_method_t, m);
}

DEFINE_HASHMAP(reach_mangled, reach_mangled_t, reach_method_t,
  reach_mangled_hash, reach_mangled_cmp, reach_mangled_free);

static size_t reach_method_name_hash(reach_method_name_t* n)
{
  return ponyint_hash_str(n->name);
}

static bool reach_method_name_cmp(reach_method_name_t* a,
  reach_method_name_t* b)
{
  return a->name == b->name;
}

static void reach_method_name_free(reach_method_name_t* n)
{
  // Bare intersection anchors are stored only in r_methods, not r_mangled.
  size_t i = HASHMAP_BEGIN;
  reach_method_t* m;

  while((m = reach_methods_next(&n->r_methods, &i)) != NULL)
  {
    if(m->bare_isect_anchor)
    {
      pony_assert(m->mangled_name == NULL);
      reach_mangled_free(m);
    }
  }

  reach_methods_destroy(&n->r_methods);
  reach_mangled_destroy(&n->r_mangled);
  POOL_FREE(reach_method_name_t, n);
}

DEFINE_HASHMAP(reach_method_names, reach_method_names_t,
  reach_method_name_t, reach_method_name_hash, reach_method_name_cmp,
  reach_method_name_free);

static size_t reach_type_hash(reach_type_t* t)
{
  return ponyint_hash_str(t->name);
}

static bool reach_type_cmp(reach_type_t* a, reach_type_t* b)
{
  return a->name == b->name;
}

static void reach_type_free(reach_type_t* t)
{
  ast_free(t->ast);
  ast_free(t->ast_cap);

  while(t->spellings != NULL)
  {
    reach_spelling_t* next = t->spellings->next;
    ast_free(t->spellings->ast);
    POOL_FREE(reach_spelling_t, t->spellings);
    t->spellings = next;
  }
  reach_method_names_destroy(&t->methods);
  reach_type_cache_destroy(&t->subtypes);
  reach_type_cache_destroy(&t->match_supertypes);
  ponyint_list_free(t->nested_literals, NULL);

  if(t->field_count > 0)
  {
    for(uint32_t i = 0; i < t->field_count; i++)
      ast_free(t->fields[i].ast);

    ponyint_pool_free_size(t->field_count * sizeof(reach_field_t), t->fields);
    t->field_count = 0;
    t->fields = NULL;
  }

  if(t->c_type != NULL)
    t->c_type->free_fn(t->c_type);

  POOL_FREE(reach_type_t, t);
}

DEFINE_HASHMAP(reach_types, reach_types_t, reach_type_t,
  reach_type_hash, reach_type_cmp, reach_type_free);

DEFINE_HASHMAP(reach_type_cache, reach_type_cache_t, reach_type_t,
  reach_type_hash, reach_type_cmp, NULL);

static reach_method_t* reach_rmethod(reach_method_name_t* n, const char* name)
{
  reach_method_t k;
  k.name = name;
  size_t index = HASHMAP_UNKNOWN;
  return reach_methods_get(&n->r_methods, &k, &index);
}

// The capability in the key of the entry that a call on a receiver with
// capability `cap` uses. Only a box or tag function has more than one entry. A
// call can come through a supertype whose method has another capability than
// n's, such as an interface's `fun iso` for a `fun tag`, or its `fun box` for a
// `be`.
static token_id method_cap_for_entry(token_id id, token_id method_cap,
  token_id cap)
{
  if((id != TK_FUN) || ((method_cap != TK_BOX) && (method_cap != TK_TAG)))
    return method_cap;

  switch(cap)
  {
    case TK_ISO:
    case TK_TRN:
    case TK_REF:
    case TK_VAL:
    case TK_BOX:
      return cap_box_this(cap);

    default:
      return method_cap;
  }
}

static token_id method_entry_cap(reach_method_name_t* n, token_id cap)
{
  return method_cap_for_entry(n->id, n->cap, cap);
}

static void incompatible_method_error(reach_type_t* t, const char* name,
  pass_opt_t* opt)
{
  ast_error(opt->check.errors, t->ast,
    "can't find a compatible '%s' method on type '%s'",
    name, ast_print_type(t->ast, opt->strtab));
}

// Whether a type has members whose methods can differ. It can have no method
// for a receiver capability although the type checker accepts a call for
// another one. A constraint that uses `this->` can reject the type arguments
// for only some receiver capabilities.
static bool can_lack_method(reach_type_t* t)
{
  return (t->underlying == TK_UNIONTYPE) || has_isect(t->ast);
}

// Whether t is a union with a member whose method `name` is a box function.
static bool has_box_method(reach_type_t* t, const char* name, pass_opt_t* opt)
{
  if(t->underlying != TK_UNIONTYPE)
    return false;

  found_method_t* list = lookup_methods(opt, NULL, t->ast, name, NULL, 0);
  bool found = false;

  for(found_method_t* m = list; !found && (m != NULL); m = m->next)
  {
    found = (ast_id(m->method) == TK_FUN) &&
      (ast_id(ast_child(m->method)) == TK_BOX);
  }

  found_method_free(list);
  return found;
}

static reach_method_name_t* add_method_name(reach_type_t* t, const char* name,
  bool internal, pass_opt_t* opt)
{
  reach_method_name_t* n = reach_method_name(t, name);

  if(n == NULL)
  {
    n = POOL_ALLOC(reach_method_name_t);
    n->name = name;
    reach_methods_init(&n->r_methods, 0);
    reach_mangled_init(&n->r_mangled, 0);
    reach_method_names_put(&t->methods, n);

    if(internal)
    {
      n->id = TK_FUN;
      n->cap = TK_BOX;
      n->internal = true;
    } else {
      deferred_reification_t* fun = lookup_try(opt, NULL, t->ast, name,
        true);

      bool isect = has_isect(t->ast);

      if((fun == NULL) && !can_lack_method(t))
      {
        incompatible_method_error(t, name, opt);

        reach_method_names_remove(&t->methods, n);
        reach_methods_destroy(&n->r_methods);
        reach_mangled_destroy(&n->r_mangled);
        POOL_FREE(reach_method_name_t, n);
        return NULL;
      }

      // The lookup can fail on a union when a call doesn't. Without the call,
      // it doesn't leave out the methods that the receiver, the arguments or
      // the type arguments rule out, and the others may not combine with those.
      // Treat an ordinary method as a box function then, which has an entry for
      // each of ref, val and box.
      n->id = (fun != NULL) ? ast_id(fun->ast) : TK_FUN;
      n->cap = (fun != NULL) ? ast_id(ast_child(fun->ast)) :
        (lookup_is_bare(t->ast, name) ? TK_AT : TK_BOX);

      // Which member's method a call on an intersection is checked against
      // depends on the receiver's capability, so give the method the ref, val
      // and box entries of a box function. A union needs them when a member has
      // a box function, even if lookup gives another member's method, such as
      // a `fun val`. Otherwise the call would run the val entry of the box
      // function for every receiver.
      if((n->id == TK_FUN) && (n->cap != TK_BOX) && (n->cap != TK_TAG) &&
        (n->cap != TK_AT) && (isect || has_box_method(t, name, opt)))
        n->cap = TK_BOX;

      n->internal = false;
      deferred_reify_free(fun);
    }
  }

  return n;
}

static void set_param_type(reach_t* r, reach_param_t* param, ast_t* type,
  bool used, pass_opt_t* opt)
{
  // A type that is combined from several methods can be a new union.
  type_use_storage(&type, opt);
  ast_set_scope(type, NULL);
  param->ast = type;
  param->type = used ? add_type(r, type, opt) : add_unused_type(r, type, opt);
  param->cap = TK_REF;

  // Unfold to get the concrete type's cap.
  ast_t* unfolded = (ast_id(type) == TK_TYPEALIASREF) ?
    typealias_unfold(type) : type;

  if((unfolded != NULL) && ((ast_id(unfolded) == TK_NOMINAL) ||
    (ast_id(unfolded) == TK_TYPEPARAMREF)))
    param->cap = type_cap(unfolded);

  if(unfolded != type)
    ast_free_unattached(unfolded);
}

// `t` is the type that has the method.
static void set_method_types(reach_t* r, reach_type_t* t, reach_method_t* m,
  pass_opt_t* opt)
{
  // A bare lambda type has its method even if nothing calls it. A call uses the
  // types of its arguments and its result, and a bare lambda uses the types of
  // its own method.
  bool used = (m->cap != TK_AT) || (t->underlying != TK_INTERFACE);

  ast_t* params = ast_childidx(m->fun->ast, 3);
  ast_t* result = ast_sibling(params);

  m->partial = ast_id(ast_childidx(m->fun->ast, 6)) == TK_QUESTION;
  m->param_count = ast_childcount(params);

  if(m->param_count > 0)
  {
    m->params = (reach_param_t*)ponyint_pool_alloc_size(
      m->param_count * sizeof(reach_param_t));

    size_t i = 0;

    for(ast_t* param = ast_child(params); param != NULL;
      param = ast_sibling(param))
    {
      m->params[i].name = ast_name(ast_child(param));
      set_param_type(r, &m->params[i],
        deferred_reify(m->fun, ast_type(param), opt), used, opt);
      ++i;
    }
  }

  ast_t* r_result = deferred_reify(m->fun, result, opt);
  m->result = used ? add_type(r, r_result, opt) :
    add_unused_type(r, r_result, opt);
  ast_free_unattached(r_result);
}

// A method that a call can be checked against.
typedef struct callable_t
{
  deferred_reification_t* fun;
  ast_t* signature;
  // Whether `signature` combines those of a union's members. `fun` is then the
  // method of one of them.
  bool combined;
  // Whether no call can run a method with a combined signature.
  bool conflict;
  // When this is the method of a union's member, whether a call on the union
  // can be checked against it, and whether an earlier method in the union has
  // the same signature.
  bool use;
  bool repeated;
  struct callable_t* next;
} callable_t;

static void callables_free(callable_t* list)
{
  while(list != NULL)
  {
    callable_t* next = list->next;
    deferred_reify_free(list->fun);
    ast_free_unattached(list->signature);
    POOL_FREE(callable_t, list);
    list = next;
  }
}

// A callable_t for `fun`, which this takes ownership of. Returns NULL when
// `fun` isn't a function or a behavior, has another number of type parameters
// than `typeargs`, or has a constraint that `typeargs` don't meet. Also returns
// NULL when only one of `fun` and the call is bare.
static callable_t* new_callable(deferred_reification_t* fun, bool bare,
  ast_t* typeargs, bool specialize, pass_opt_t* opt)
{
  ast_t* typeparams = ast_childidx(fun->ast, 2);
  bool ok = ((ast_id(fun->ast) == TK_FUN) || (ast_id(fun->ast) == TK_BE)) &&
    ((ast_id(ast_child(fun->ast)) == TK_AT) == bare);

  if((ast_id(typeparams) == TK_NONE) || (typeargs == NULL))
  {
    ok = ok && (ast_id(typeparams) == TK_NONE) && (typeargs == NULL);
  } else {
    ok = ok && (ast_childcount(typeparams) == ast_childcount(typeargs));

    if(ok)
    {
      deferred_reify_add_method_typeparams(fun, typeparams, typeargs, opt);
      ast_t* r_typeparams = deferred_reify(fun, typeparams, opt);

      // A member of an intersection whose method needs a concrete type argument
      // still counts: the object's own method accepts `typeargs`, because
      // another member's does, and it's a subtype of both.
      ok = typeargs_meet_constraints(r_typeparams, typeargs, opt);
      ast_free_unattached(r_typeparams);
    }
  }

  if(!ok)
  {
    deferred_reify_free(fun);
    return NULL;
  }

  if(specialize)
    use_specialization(fun, opt);

  callable_t* c = POOL_ALLOC(callable_t);
  c->fun = fun;
  c->signature = deferred_reify_method_def(fun, fun->ast, opt);
  c->combined = false;
  c->conflict = false;
  c->use = true;
  c->repeated = false;
  c->next = NULL;
  return c;
}

// The methods named `name` of `type`, which isn't a union or an intersection,
// that a call with the method type arguments `typeargs` can be checked against.
// There's more than one only without `specialize`, when a specialization's
// guard holds: generic code is checked before the guard is decided, so the
// call can have been checked against the default method and not the
// specialization. The types in the reifications are scoped to `scope`.
static callable_t* callable_method(ast_t* type, ast_t* scope, token_id cap,
  const char* name, ast_t* typeargs, bool specialize, pass_opt_t* opt)
{
  // A member's method can use `this->`, which has no meaning on a tag receiver,
  // so look it up on a box instead. TK_AT isn't a receiver's capability, so do
  // the same for a bare method.
  bool bare = cap == TK_AT;
  ast_t* r_type = replace_cap_and_ephemeral(type,
    ((cap == TK_TAG) || bare) ? TK_BOX : cap, TK_NONE);
  deferred_reification_t* funs[2] = {
    lookup_try(opt, NULL, r_type, name, true), NULL};

  if((funs[0] != NULL) && !specialize)
  {
    funs[1] = lookup_try_default(opt, NULL, r_type, name, true);

    if((funs[1] != NULL) && (funs[1]->ast == funs[0]->ast))
    {
      deferred_reify_free(funs[1]);
      funs[1] = NULL;
    }
  }

  callable_t* list = NULL;
  callable_t** end = &list;

  for(int i = 0; i < 2; i++)
  {
    if(funs[i] == NULL)
      continue;

    if(funs[i]->type_typeargs != NULL)
      ast_set_scope(funs[i]->type_typeargs, scope);

    ast_set_scope(funs[i]->thistype, scope);
    *end = new_callable(funs[i], bare, typeargs, specialize, opt);

    if(*end != NULL)
      end = &(*end)->next;
  }

  ast_free_unattached(r_type);
  return list;
}

static bool any_is_subtype(callable_t* list, callable_t* super, pass_opt_t* opt)
{
  for(callable_t* c = list; c != NULL; c = c->next)
  {
    if((c == super) ||
      is_subtype_fun_for_call(c->signature, super->signature, NULL, opt))
      return true;
  }

  return false;
}

static bool every_member_has_subtype(callable_t** members, size_t count,
  callable_t* super, pass_opt_t* opt)
{
  for(size_t i = 0; i < count; i++)
  {
    if(!any_is_subtype(members[i], super, opt))
      return false;
  }

  return true;
}

// Whether a method before `c`, which is in the list members[i], has the same
// signature. `c` then adds nothing. Most members of a big union have the same
// signature, and this compares each one with only the different ones.
static bool is_repeated(callable_t** members, size_t i, callable_t* c,
  pass_opt_t* opt)
{
  for(size_t j = 0; j <= i; j++)
  {
    for(callable_t* d = members[j]; (d != NULL) && (d != c); d = d->next)
    {
      if(!d->repeated && (ast_id(d->fun->ast) == ast_id(c->fun->ast)) &&
        is_subtype_fun_for_call(c->signature, d->signature, NULL, opt) &&
        is_subtype_fun_for_call(d->signature, c->signature, NULL, opt))
      {
        c->repeated = true;
        return true;
      }
    }
  }

  return false;
}

static callable_t* union_callable(callable_t** members, size_t count,
  pass_opt_t* opt);

// The methods that a call on `type` can be checked against, in the order of the
// members. For an intersection, those are the methods of each member. For a
// union, a member's method counts only if every member has a method that is a
// subtype of it, and equal signatures are listed once. If no method
// counts, the list has one method that combines the members'. The call can
// have been checked against a supertype of the union, or for another receiver
// capability. The method of an object that satisfies `type` is a subtype of all
// the methods in the list, except that a combined method's parameters can have
// weaker capabilities. The list has only bare methods when `cap` is TK_AT,
// and only ordinary ones otherwise.
static callable_t* callable_methods(ast_t* type, ast_t* scope, token_id cap,
  const char* name, ast_t* typeargs, bool specialize, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return NULL;

      callable_t* list = callable_methods(unfolded, scope, cap, name, typeargs,
        specialize, opt);
      ast_free_unattached(unfolded);
      return list;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      break;

    default:
      return callable_method(type, scope, cap, name, typeargs, specialize, opt);
  }

  size_t count = ast_childcount(type);
  size_t size = count * sizeof(callable_t*);
  callable_t** members = (callable_t**)ponyint_pool_alloc_size(size);
  ast_t* child = ast_child(type);

  for(size_t i = 0; i < count; i++)
  {
    members[i] = callable_methods(child, scope, cap, name, typeargs, specialize,
      opt);
    child = ast_sibling(child);
  }

  callable_t* list = NULL;
  callable_t** end = &list;

  // any_is_subtype reads the members' lists, so decide for every method before
  // moving any.
  if(ast_id(type) == TK_UNIONTYPE)
  {
    bool any = false;

    for(size_t i = 0; i < count; i++)
    {
      for(callable_t* c = members[i]; c != NULL; c = c->next)
      {
        c->use = !is_repeated(members, i, c, opt) &&
          every_member_has_subtype(members, count, c, opt);
        any = any || c->use;
      }
    }

    if(!any)
      list = union_callable(members, count, opt);
  }

  for(size_t i = 0; i < count; i++)
  {
    callable_t* next;

    for(callable_t* c = members[i]; c != NULL; c = next)
    {
      next = c->next;
      c->next = NULL;

      if(c->use)
      {
        *end = c;
        end = &c->next;
      } else {
        callables_free(c);
      }
    }
  }

  ponyint_pool_free_size(size, members);
  return list;
}

// The capability of a type that isn't a union or a tuple, and its ephemerality.
static void single_cap(ast_t* type, token_id* cap, token_id* eph)
{
  switch(ast_id(type))
  {
    case TK_ISECTTYPE:
      single_cap(ast_child(type), cap, eph);
      return;

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);
      pony_assert(unfolded != NULL);
      single_cap(unfolded, cap, eph);
      ast_free_unattached(unfolded);
      return;
    }

    default:
      *cap = type_cap(type);
      *eph = type_eph(type);
  }
}

// `type` with the greatest capability that is a subtype of its own and of
// other's. A value with another capability could be traced with the wrong mode.
static ast_t* meet_caps(ast_t* type, ast_t* other)
{
  token_id cap, eph, other_cap, other_eph;
  single_cap(type, &cap, &eph);
  single_cap(other, &other_cap, &other_eph);

  if(!cap_glb(&cap, &eph, other_cap, other_eph))
    return ast_dup(type);

  return replace_cap_and_ephemeral(type, cap, eph);
}

typedef struct meet_ctx_t meet_ctx_t;
typedef ast_t* (*meet_leaf_fn)(ast_t* a, ast_t* b, meet_ctx_t* ctx);

static ast_t* unfold_owned(ast_t* type);
static const char* storage_type_repr(ast_t* type, bool* is_bare_none,
  pass_opt_t* opt);

static ast_t* unfold_borrowed(ast_t* type, ast_t** owned)
{
  if(ast_id(type) == TK_TYPEALIASREF)
  {
    *owned = unfold_owned(ast_dup(type));
    return *owned;
  }

  *owned = NULL;
  return type;
}

// Higher rank wins between mutual subtypes in call narrowing.
typedef enum
{
  MEET_EQUIV_COMPOUND = 1,
  MEET_EQUIV_BOXED_NOMINAL = 2,
  MEET_EQUIV_UNBOXED_OR_VOID = 3
} meet_equiv_rank_t;

static meet_equiv_rank_t meet_equiv_rank(ast_t* type, pass_opt_t* opt)
{
  ast_t* owned = NULL;
  ast_t* u = unfold_borrowed(type, &owned);
  bool bare_none = false;
  const char* mangle = storage_type_repr(u, &bare_none, opt);
  meet_equiv_rank_t rank = MEET_EQUIV_COMPOUND;

  if(bare_none || (strcmp(mangle, "o") != 0))
    rank = MEET_EQUIV_UNBOXED_OR_VOID;
  else if(ast_id(u) == TK_NOMINAL)
    rank = MEET_EQUIV_BOXED_NOMINAL;

  ast_free_unattached(owned);
  return rank;
}

struct meet_ctx_t
{
  meet_leaf_fn leaf;
  bool call_narrowing;
  size_t max_arms;
  size_t budget;
  bool overflow;
  pass_opt_t* opt;
};

// Returns NULL for an empty meet, or sets `ctx->overflow` and returns NULL
// when call narrowing exhausts `ctx->budget`, fails to unfold an alias,
// exceeds `ctx->max_arms`, or hits a fail-closed leaf check.
static ast_t* meet_types_ex(ast_t* a, ast_t* b, meet_ctx_t* ctx)
{
  if(ctx->overflow)
    return NULL;

  if(ctx->call_narrowing)
  {
    if(ctx->budget == 0)
    {
      ctx->overflow = true;
      return NULL;
    }

    ctx->budget--;
  }

  if(type_same_tree(a, b))
    return ast_dup(a);

  pass_opt_t* opt = ctx->opt;

  if(is_subtype(a, b, NULL, opt))
  {
    if(ctx->call_narrowing && is_subtype(b, a, NULL, opt))
    {
      ast_t* ua_owned = NULL;
      ast_t* ub_owned = NULL;
      ast_t* ua = unfold_borrowed(a, &ua_owned);
      ast_t* ub = unfold_borrowed(b, &ub_owned);
      bool both_tuples = (ast_id(ua) == TK_TUPLETYPE) &&
        (ast_id(ub) == TK_TUPLETYPE) &&
        (ast_childcount(ua) == ast_childcount(ub));
      ast_free_unattached(ua_owned);
      ast_free_unattached(ub_owned);

      if(!both_tuples)
        return (meet_equiv_rank(b, opt) > meet_equiv_rank(a, opt)) ?
          ast_dup(b) : ast_dup(a);
    } else {
      return ast_dup(a);
    }
  } else if(is_subtype(b, a, NULL, opt)) {
    return ast_dup(b);
  }

  if((ast_id(a) != TK_TYPEALIASREF) && (ast_id(b) == TK_TYPEALIASREF))
  {
    ast_t* tmp = a;
    a = b;
    b = tmp;
  }

  if(ast_id(a) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(a);

    if(unfolded == NULL)
    {
      if(ctx->call_narrowing)
        ctx->overflow = true;

      return NULL;
    }

    ast_t* r = meet_types_ex(unfolded, b, ctx);
    ast_free_unattached(unfolded);
    return r;
  }

  if((ast_id(a) != TK_UNIONTYPE) && (ast_id(b) == TK_UNIONTYPE))
  {
    ast_t* tmp = a;
    a = b;
    b = tmp;
  }

  if(ast_id(a) == TK_UNIONTYPE)
  {
    if(ctx->call_narrowing)
    {
      size_t a_arms = ast_childcount(a);
      size_t b_arms = (ast_id(b) == TK_UNIONTYPE) ? ast_childcount(b) : 1;

      if((b_arms > 0) && (a_arms > (ctx->budget + 1) / b_arms))
      {
        ctx->overflow = true;
        return NULL;
      }
    }

    ast_t* r = NULL;

    for(ast_t* child = ast_child(a); child != NULL; child = ast_sibling(child))
    {
      ast_t* arm = meet_types_ex(child, b, ctx);

      if(ctx->overflow)
      {
        ast_free_unattached(arm);
        ast_free_unattached(r);
        return NULL;
      }

      if(arm != NULL)
      {
        r = (r == NULL) ? arm : type_union_owned(opt, r, arm);

        if((ctx->max_arms > 0) && (ast_id(r) == TK_UNIONTYPE) &&
          (ast_childcount(r) > ctx->max_arms))
        {
          ctx->overflow = true;
          ast_free_unattached(r);
          return NULL;
        }
      }
    }

    return r;
  }

  if((ast_id(a) == TK_TUPLETYPE) && (ast_id(b) == TK_TUPLETYPE))
  {
    if(ast_childcount(a) != ast_childcount(b))
      return NULL;

    ast_t* tuple = ast_from(a, TK_TUPLETYPE);

    for(ast_t* a_child = ast_child(a), *b_child = ast_child(b); a_child != NULL;
      a_child = ast_sibling(a_child), b_child = ast_sibling(b_child))
    {
      ast_t* element = meet_types_ex(a_child, b_child, ctx);

      if(element == NULL)
      {
        ast_free_unattached(tuple);
        return NULL;
      }

      ast_append(tuple, element);
    }

    return tuple;
  }

  if((ast_id(a) != TK_TUPLETYPE) && (ast_id(b) == TK_TUPLETYPE))
  {
    ast_t* tmp = a;
    a = b;
    b = tmp;
  }

  if(ast_id(a) == TK_TUPLETYPE)
  {
    // During call narrowing, a tuple whose union element contains a struct or
    // \nosupertype\ arm is not a subtype of a top type (`Any val` or an empty
    // interface), yet still overlaps it on the union's remaining arms.
    if(!(ctx->call_narrowing && is_top_type(b, true, opt)) &&
      !is_subtype_ignore_cap(a, b, NULL, opt))
      return NULL;

    ast_t* tuple = ast_from(a, TK_TUPLETYPE);

    for(ast_t* child = ast_child(a); child != NULL; child = ast_sibling(child))
    {
      ast_t* element = meet_types_ex(child, b, ctx);

      if(element == NULL)
      {
        ast_free_unattached(tuple);
        return NULL;
      }

      ast_append(tuple, element);
    }

    return tuple;
  }

  return ctx->leaf(a, b, ctx);
}

static ast_t* meet_types_leaf(ast_t* a, ast_t* b, meet_ctx_t* ctx)
{
  pass_opt_t* opt = ctx->opt;

  if(is_subtype_ignore_cap(a, b, NULL, opt))
    return meet_caps(a, b);

  if(is_subtype_ignore_cap(b, a, NULL, opt))
    return meet_caps(b, a);

  if(is_machine_word(a) || is_machine_word(b))
    return NULL;

  if(is_concrete(a) && is_concrete(b))
  {
    ast_t* a_type = concrete_type(a);
    ast_t* b_type = concrete_type(b);
    bool same_def = ast_data(a_type) == ast_data(b_type);
    ast_free_unattached(a_type);
    ast_free_unattached(b_type);

    if(!same_def)
      return NULL;
  }

  return is_concrete(b) ? meet_caps(b, a) : meet_caps(a, b);
}

// A type that can hold every value that is both an `a` and a `b`, or NULL when
// it's certain that there are none. A subtype check on recursive generic types
// can fail for a type that is a subtype. So when both are passed as a pointer,
// they only have nothing in common if they're different concrete types.
static ast_t* meet_types(ast_t* a, ast_t* b, pass_opt_t* opt)
{
  meet_ctx_t ctx = {meet_types_leaf, false, 0, 0, false, opt};
  return meet_types_ex(a, b, &ctx);
}

// The type that an alias stands for, or the type itself. This takes ownership
// of `type`.
static ast_t* unfold_owned(ast_t* type)
{
  while(ast_id(type) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(type);
    pony_assert(unfolded != NULL);
    ast_free_unattached(type);
    type = unfolded;
  }

  return type;
}

// Whether values of the type have no descriptor. The type checker doesn't allow
// such a type as a member of a union.
static bool has_no_descriptor(ast_t* type, pass_opt_t* opt)
{
  if(ast_id(type) == TK_TYPEALIASREF)
  {
    ast_t* unfolded = typealias_unfold(type);

    if(unfolded == NULL)
      return false;

    bool r = has_no_descriptor(unfolded, opt);
    ast_free_unattached(unfolded);
    return r;
  }

  return (ast_id(type) == TK_NOMINAL) &&
    ((ast_id((ast_t*)ast_data(type)) == TK_STRUCT) || is_pointer(type) ||
      is_nullable_pointer(type) || is_bare(type, opt));
}

// A type that can hold every `a` and every `b`, both of which this takes
// ownership of. Sets *conflict when there's no such type.
static ast_t* join_types(ast_t* a, ast_t* b, bool* conflict, pass_opt_t* opt)
{
  bool a_raw = has_no_descriptor(a, opt);
  bool b_raw = has_no_descriptor(b, opt);

  if(!a_raw && !b_raw)
    return type_union_owned(opt, a, b);

  if((a_raw != b_raw) || is_subtype(b, a, NULL, opt))
  {
    *conflict = *conflict || (a_raw != b_raw);
    ast_free_unattached(b);
    return a;
  }

  if(is_subtype(a, b, NULL, opt))
  {
    ast_free_unattached(a);
    return b;
  }

  ast_t* a_type = unfold_owned(a);
  ast_t* b_type = unfold_owned(b);

  if(is_concrete(a_type) && is_concrete(b_type) &&
    (ast_data(a_type) != ast_data(b_type)))
    *conflict = true;

  // An argument is ephemeral when the method gets it, and so is a result when
  // the caller gets it. So a val can hold an iso.
  token_id cap, eph, b_cap, b_eph;
  single_cap(a_type, &cap, &eph);
  single_cap(b_type, &b_cap, &b_eph);
  eph = TK_EPHEMERAL;
  cap_lub(&cap, &eph, b_cap, TK_EPHEMERAL);
  ast_t* r = replace_cap_and_ephemeral(a_type, cap, TK_NONE);
  ast_free_unattached(a_type);
  ast_free_unattached(b_type);
  return r;
}

// When `join` is true, replaces `type` with a type that can hold every value of
// `type` and every value of `other`. Otherwise, replaces it with a type that
// can hold every value that is in both. Sets *conflict if there's no such type.
static void combine_type(ast_t* type, ast_t* other, bool join, bool* conflict,
  pass_opt_t* opt)
{
  ast_t* r = join ?
    join_types(ast_dup(type), ast_dup(other), conflict, opt) :
    meet_types(type, other, opt);

  if(r != NULL)
    ast_replace(&type, r);
  else
    *conflict = true;
}

// Combines `other` into `signature`. When `isect` is true, the method that runs
// is a subtype of both. So take what either takes, return what both return, and
// raise an error only when both can. Otherwise, the method that runs is a
// subtype of one of them, and it isn't known which. So take what both take,
// return what either returns, and raise an error when either can.
static void combine_signature(ast_t* signature, ast_t* other, bool isect,
  bool* conflict, pass_opt_t* opt)
{
  AST_GET_CHILDREN(signature, cap, id, typeparams, params, result, guard,
    can_error);
  AST_GET_CHILDREN(other, o_cap, o_id, o_typeparams, o_params, o_result,
    o_guard, o_can_error);

  if(ast_childcount(params) != ast_childcount(o_params))
  {
    *conflict = true;
    return;
  }

  ast_t* param = ast_child(params);
  ast_t* o_param = ast_child(o_params);

  while(param != NULL)
  {
    combine_type(ast_childidx(param, 1), ast_childidx(o_param, 1), isect,
      conflict, opt);
    param = ast_sibling(param);
    o_param = ast_sibling(o_param);
  }

  combine_type(result, o_result, !isect, conflict, opt);

  if((ast_id(o_can_error) == TK_QUESTION) != isect)
    ast_setid(can_error, isect ? TK_NONE : TK_QUESTION);
}

// The signature for a call that is checked against one of the methods in
// `list`. The one that runs is a subtype of them all. The signature doesn't
// depend on which one the call was checked against. Sets *conflict when they
// have no such signature. No call can run then.
static ast_t* list_signature(callable_t* list, bool* conflict, pass_opt_t* opt)
{
  ast_t* signature = ast_dup(list->signature);
  *conflict = *conflict || list->conflict;

  for(callable_t* c = list->next; c != NULL; c = c->next)
  {
    *conflict = *conflict || c->conflict;
    combine_signature(signature, c->signature, true, conflict, opt);
  }

  return signature;
}

// A method of a union that combines its members' methods. members[i] is the
// list for one member. Returns NULL if a member has no method that the call can
// use.
//
// The capability of a parameter can be weaker than that of the argument. If one
// member takes an iso and another takes a val, the combined method takes a val.
// So a message can't be traced with these types. The actor's own method sends
// it.
static callable_t* union_callable(callable_t** members, size_t count,
  pass_opt_t* opt)
{
  for(size_t i = 0; i < count; i++)
  {
    if(members[i] == NULL)
      return NULL;
  }

  callable_t* c = POOL_ALLOC(callable_t);
  memset(c, 0, sizeof(callable_t));
  c->combined = true;
  c->use = true;

  bool has_objects = false;

  for(size_t i = 0; i < count; i++)
  {
    // No call can run the method of a member whose methods conflict, but objects
    // can satisfy the other members of the union.
    bool no_object = false;
    ast_t* signature = list_signature(members[i], &no_object, opt);

    if(!has_objects)
    {
      deferred_reify_free(c->fun);
      ast_free_unattached(c->signature);
      c->fun = deferred_reify_dup(members[i]->fun);
      c->signature = signature;
      has_objects = !no_object;
      continue;
    }

    if(!no_object)
      combine_signature(c->signature, signature, false, &c->conflict, opt);

    ast_free_unattached(signature);
  }

  c->conflict = c->conflict || !has_objects;
  return c;
}

ast_t* reach_declared_result(reach_method_t* m, pass_opt_t* opt)
{
  pony_assert(!m->bare_isect_anchor);
  return (m->combined_result != NULL) ? ast_dup(m->combined_result) :
    deferred_reify_for_check(m->fun, ast_childidx(m->fun->ast, 4), opt);
}

// Gives m the parameters, result and partiality of the methods in `list`.
static void set_combined_types(reach_t* r, reach_method_t* m, callable_t* list,
  pass_opt_t* opt)
{
  ast_t* signature = list_signature(list, &m->conflict, opt);
  AST_GET_CHILDREN(signature, cap, id, typeparams, params, result, guard,
    can_error);

  m->partial = ast_id(can_error) == TK_QUESTION;
  m->param_count = ast_childcount(params);

  if(m->param_count > 0)
  {
    m->params = (reach_param_t*)ponyint_pool_alloc_size(
      m->param_count * sizeof(reach_param_t));
    ast_t* param = ast_child(params);

    for(size_t i = 0; i < m->param_count; i++)
    {
      m->params[i].name = ast_name(ast_child(param));
      set_param_type(r, &m->params[i], ast_dup(ast_childidx(param, 1)), true,
        opt);
      param = ast_sibling(param);
    }
  }

  m->combined_result = ast_dup(result);
  ast_set_scope(m->combined_result, NULL);
  m->result = add_type(r, m->combined_result, opt);
  ast_free_unattached(signature);
}

// No type mangle may start with a character written here. make_mangled_name
// says why.
static void trace_kind_append(printbuf_t* buf, ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
    {
      ast_t* def = (ast_t*)ast_data(type);

      switch(ast_id(def))
      {
        case TK_ACTOR:
          printbuf(buf, "t");
          return;

        case TK_PRIMITIVE:
          printbuf(buf, "p");
          return;

        default:
          switch(type_cap(type))
          {
            case TK_VAL: printbuf(buf, "a"); return;
            case TK_TAG: printbuf(buf, "t"); return;
            default:     printbuf(buf, "m"); return;
          }
      }
    }

    case TK_TYPEALIASREF:
    {
      // The recursive descent through 'unfolded' terminates because
      // PASS_TYPEALIAS_RECURSION (pass/typealias_recursion.c) rejects
      // any alias whose recursive arm lives outside a TK_NOMINAL
      // typearg, and this function does not descend into typeargs.
      // The body produced by typealias_unfold has its recursive arm
      // behind a nominal, so the next visit hits a TK_NOMINAL case
      // and returns without re-entering this branch.
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded != NULL)
      {
        trace_kind_append(buf, unfolded);
        ast_free_unattached(unfolded);
      }
      else
      {
        printbuf(buf, "x");
      }

      return;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    {
      ast_t* child = ast_child(type);

      while(child != NULL)
      {
        trace_kind_append(buf, child);
        child = ast_sibling(child);
      }

      return;
    }

    default:
      printbuf(buf, "x");
      return;
  }
}

// Sets m's mangled name and representation name.
static void make_mangled_name(reach_method_t* m, pass_opt_t* opt)
{
  pony_assert(!m->bare_isect_anchor);

  // Generate the mangled name.
  // cap_name[__Arg1_Arg2]_<args><result>[_p|_v][.<tuple1>.][.<tuple2>.]...
  //
  // For a call that omits arguments, m's name ends in '$$p' and the positions
  // of the arguments that the call has. The name of the method that evaluates a
  // default argument ends in '$$d' and its position. No other name can look
  // like these. A type argument from another package can put a '$' or a '$$' in
  // a name too, but the name of a type comes right after it, and that never
  // starts with 'p' or 'd'. The suffix has two '$', because with one, the
  // symbol could be an exported name (see genname_export).
  //
  // Each arg is its type mangle. In a behavior or constructor, its trace kinds
  // come first. The names of the types of tuple parameters are at the end.
  //
  // The painter gives every method with one mangled name the same vtable slot.
  // Methods whose parameters or results are passed differently must get
  // different names, and so must methods of one type with different names. So a
  // name must split into its parts in only one way:
  // - genname_fun separates the method's name from its type arguments.
  // - No trace kind or type mangle contains '_', so the '_' before them ends
  //   the method's name and type arguments. With '_' after a tuple's element
  //   count, send(): (A, B) and send_2(a: A): B would have one name.
  // - Every type mangle except a tuple's is one character, and a tuple's
  //   element count ends in 'T', so mangles need nothing between them. Without
  //   the 'T', 22 could be two counts of 2.
  // - A type mangle never starts with a trace kind character, so the trace
  //   kinds of a parameter end where its mangle starts.
  //
  // Types that are passed the same way can share a mangle, as any two classes
  // do. In each type that needs one, methods with one name share one forwarding
  // method, built from the types of one of them. It must convert the arguments
  // and results of all of them correctly. forward_value unboxes a tuple by its
  // descriptor, and a number as the type it goes to: an argument goes to the
  // type in the type's own method, and the mangle gives a result's type. A
  // tuple passed by value has no descriptor. If the forwarding method boxes it,
  // it gets the descriptor of the forwarding method's own parameter type, and a
  // match reads the types of the elements from that. So the name ends with the
  // name of each tuple parameter's type, between two '.'. Nothing else in a
  // name contains '.', and the part before the first one says which parameters
  // are tuples. That part is the representation name.
  //
  // A forwarding method's dispatch case traces a message as that method's
  // parameter types. Another method with the same name can need another trace.
  // actor_handles_message compares the two, and if they differ, the send calls
  // the sender in the actor's vtable.
  //
  // Trace kind characters are only included for behaviors and constructors,
  // since those are the only methods where a trace-kind mismatch between
  // sender and receiver can cause ORCA GC problems. Functions don't have
  // dispatch cases, and their symbol names may be hard-coded in the runtime
  // (e.g. Main_runtime_override_defaults).
  //
  // Partiality IS included (as "_p" at the end of the representation name): the
  // painter assigns vtable indices by mangled name, so partial and non-partial
  // methods that would otherwise match here are kept in separate vtable slots.
  // This matters because partiality is part of a method's calling convention —
  // a partial function returns `{T, i1}` while a non-partial one returns `T`.
  // Keeping them in distinct slots means the slot's calling convention is never
  // ambiguous. A non-partial concrete reached through a partial interface still
  // gets a wrapper, but via the forwarding mechanism (genfun_forward), which
  // lands the wrapper in the partial-only slot.
  //
  // The representation name of a bare method that returns a value ends in "_v"
  // for the same reason. A bare method whose result is None returns void, but
  // None has the same result mangle as a type such as (U64 | None). The marker
  // is on the methods that return a value because the runtime
  // (libponyrt/sched/start.c) calls Main_runtime_override_defaults_oo, whose
  // result is None, by that symbol name.
  //
  // The markers are collision-free by construction, decided by the FINAL
  // character of the representation name. For a non-internal method the result
  // type's mangle is appended last, and every type mangle ends in a character
  // from the fixed set {o, c, s, i, w, q, l, z, C, S, I, W, Q, L, Z, f, d, b}
  // (see primitive_mangles and type_mangle_append; a tuple's mangle ends in its
  // last field's mangle, recursively in that same set). 'p' is not in the set,
  // so a non-partial method's mangle never ends in 'p', while a partial
  // method's always ends in 'p' (the marker). The two are disjoint, so no
  // partial method can ever share a mangled name — hence a vtable slot — with
  // a non-partial one. 'v' isn't in the set either, so the same holds for the
  // bare methods that return a value. A bare method is never partial, so no
  // method has both markers.
  //
  // 'p' does appear EARLIER in some mangles: trace_kind_append emits 'p' for a
  // primitive parameter. That is harmless, because trace-kind characters are
  // only ever emitted just before a parameter's own type mangle, never as the
  // final character. Only the terminal character matters here. Internal
  // methods omit the result mangle, but they are never partial and never bare,
  // so they carry neither marker.
  //
  // Do NOT change a marker to a letter that IS a type mangle character (e.g.
  // 'q'), and do NOT add a type mangle ending in 'p' or 'v', or this
  // guarantee is lost. There is a reciprocal note at primitive_mangles.
  bool include_trace_kind = false;
  bool is_partial = false;

  if(m->fun != NULL)
  {
    token_id fun_id = ast_id(m->fun->ast);
    include_trace_kind = (fun_id == TK_BE) || (fun_id == TK_NEW);

    is_partial = reach_method_is_partial(m);
  }

  printbuf_t* buf = printbuf_new();
  printbuf(buf, "%s_", m->name);

  for(size_t i = 0; i < m->param_count; i++)
  {
    if(include_trace_kind)
      trace_kind_append(buf, m->params[i].ast);

    printbuf(buf, "%s", m->params[i].type->mangle);
  }

  if(!m->internal)
    printbuf(buf, "%s", m->result->mangle);

  if(is_partial)
    printbuf(buf, "_p");
  else if((m->cap == TK_AT) && !reach_method_is_bare_void(m))
    printbuf(buf, "_v");

  m->representation_name = stringtab(opt->strtab, buf->m);

  for(size_t i = 0; i < m->param_count; i++)
  {
    reach_type_t* type = m->params[i].type;

    if(type->underlying == TK_TUPLETYPE)
      printbuf(buf, ".%s.", type->name);
  }

  m->mangled_name = stringtab(opt->strtab, buf->m);
  printbuf_free(buf);
}

static bool is_abstract(reach_type_t* t)
{
  switch(t->underlying)
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_INTERFACE:
    case TK_TRAIT:
      return true;

    default:
      return false;
  }
}

// A copy of one member if `type` is a union of equal concrete types, such as
// (W[(A | B)] | W[(B | A)]), or NULL. The caller frees it.
static ast_t* equal_union_member(ast_t* type, pass_opt_t* opt)
{
  ast_t* unfolded = (ast_id(type) == TK_TYPEALIASREF) ?
    typealias_unfold(type) : NULL;
  ast_t* u = (unfolded != NULL) ? unfolded : type;
  ast_t* member = NULL;

  if(ast_id(u) == TK_UNIONTYPE)
  {
    ast_t* first = ast_child(u);
    bool equal = is_concrete(first);

    for(ast_t* m = ast_sibling(first); equal && (m != NULL);
      m = ast_sibling(m))
      equal = is_eqtype(first, m, NULL, opt);

    if(equal)
      member = ast_dup(first);
  }

  ast_free_unattached(unfolded);
  return member;
}

// Whether one of `typeparams` needs a concrete type argument where `typeargs`
// has another type. A generic call on an intersection can have a member with
// such a method: another member's method takes the type arguments, and this one
// has no part in the call. Its body isn't valid for them, because it can call
// a constructor on the type argument. A union of equal types is only one type,
// so it is valid.
static bool needs_concrete_typearg(ast_t* typeparams, ast_t* typeargs,
  pass_opt_t* opt)
{
  if(typeargs == NULL)
    return false;

  ast_t* typeparam = ast_child(typeparams);
  ast_t* typearg = ast_child(typeargs);

  while((typeparam != NULL) && (typearg != NULL))
  {
    if(is_constructable(typeparam) && !is_concrete(typearg))
    {
      ast_t* member = equal_union_member(typearg, opt);

      if(member == NULL)
        return true;

      ast_free_unattached(member);
    }

    typeparam = ast_sibling(typeparam);
    typearg = ast_sibling(typearg);
  }

  return false;
}

// Whether `type` is or has in it a class, or another type that isn't abstract,
// with another type where a type argument has to be concrete. The type checker
// rejects a type like that, but the signature of an intersection member's
// method can still have one. No program can create an object of such a class,
// or of a class with one in its type arguments, and their methods can be
// invalid.
static bool has_invalid_class(ast_t* type, pass_opt_t* opt)
{
  ast_t* members = type;

  switch(ast_id(type))
  {
    case TK_NOMINAL:
    {
      ast_t* def = (ast_t*)ast_data(type);
      members = ast_childidx(type, 2);

      if(is_concrete(type) &&
        needs_concrete_typearg(ast_childidx(def, 1), members, opt))
        return true;

      break;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      break;

    case TK_TYPEALIASREF:
    {
      // What the alias stands for is valid for every type argument that the
      // alias takes. It can contain the alias again, so don't unfold it.
      ast_t* def = (ast_t*)ast_data(type);
      members = ast_childidx(type, 1);

      if(needs_concrete_typearg(ast_childidx(def, 1), members, opt))
        return true;

      break;
    }

    default:
      return false;
  }

  for(ast_t* member = ast_child(members); member != NULL;
    member = ast_sibling(member))
  {
    if(has_invalid_class(member, opt))
      return true;
  }

  return false;
}

static bool has_abstract_typearg(ast_t* typeargs)
{
  for(ast_t* typearg = (typeargs != NULL) ? ast_child(typeargs) : NULL;
    typearg != NULL; typearg = ast_sibling(typearg))
  {
    if(!is_concrete(typearg))
      return true;
  }

  return false;
}

#define TYPE_WALK_BUDGET 256

typedef struct alias_path_t
{
  ast_t* type;
  bool is_typearg;
  const struct alias_path_t* outer;
} alias_path_t;

// See depends_on_ephemeral. `path` has the aliases that this is inside of.
static bool depends_on_ephemeral_in(ast_t* type, bool is_typearg,
  const alias_path_t* path, size_t* budget)
{
  if(*budget == 0)
    return true;

  (*budget)--;

  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    case TK_TYPEARGS:
      break;

    case TK_NOMINAL:
      if(is_typearg && cap_has_iso_or_trn(ast_id(ast_childidx(type, 3))))
        return true;

      is_typearg = true;
      type = ast_childidx(type, 2);
      break;

    case TK_TYPEALIASREF:
    {
      // A recursive alias has the same types again inside itself.
      for(const alias_path_t* p = path; p != NULL; p = p->outer)
      {
        if((p->is_typearg == is_typearg) && type_same_tree(p->type, type))
          return false;
      }

      alias_path_t inner = {type, is_typearg, path};
      ast_t* unfolded = typealias_unfold(type);
      bool depends = (unfolded == NULL) ||
        depends_on_ephemeral_in(unfolded, is_typearg, &inner, budget);
      ast_free_unattached(unfolded);
      return depends;
    }

    default:
      return true;
  }

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    if(depends_on_ephemeral_in(child, is_typearg, path, budget))
      return true;
  }

  return false;
}

// False only if a `^` can't change the result of a subtype check of `type` that
// ignores the capability of `type` itself. A type argument that reach has as
// `String iso` can be `String iso^` in the call (#8005), and the signatures
// that the check compares can have a `^` too. So this looks for type arguments
// that can be iso or trn, not for a `^`.
//
// Aliases that use other aliases more than once can stand for a type that is
// exponentially larger than their definitions. So this gives up, with true,
// after `budget` types.
static bool depends_on_ephemeral(ast_t* type, bool is_typearg, size_t* budget)
{
  return depends_on_ephemeral_in(type, is_typearg, NULL, budget);
}

bool reach_subtype_never_related(ast_t* sub, ast_t* super, pass_opt_t* opt)
{
  // Far more than the types in ordinary code need.
  size_t budget = TYPE_WALK_BUDGET;

  if(depends_on_ephemeral(sub, false, &budget) ||
    depends_on_ephemeral(super, false, &budget))
    return false;

  bool stopped = false;
  return subtype_never_related(sub, super,
    is_subtype_ignore_cap_noting_guard, &stopped, opt);
}

// Whether each capability of `type` itself is tag. It ignores those in its type
// arguments.
static bool is_all_tag(ast_t* type, size_t* budget)
{
  if(*budget == 0)
    return false;

  (*budget)--;

  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      break;

    case TK_NOMINAL:
      return ast_id(ast_childidx(type, 3)) == TK_TAG;

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);
      bool all = (unfolded != NULL) && is_all_tag(unfolded, budget);
      ast_free_unattached(unfolded);
      return all;
    }

    default:
      return false;
  }

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    if(!is_all_tag(child, budget))
      return false;
  }

  return true;
}

// Whether `typearg` certainly doesn't meet `constraint`. This is false when the
// check can't decide. Without `exact`, it's also false when a `^` could change
// the result.
//
// With `exact`, it checks the capability of `typearg` itself too, but only if
// that is tag. The type checker accepts some others that fail an exact check
// here. When `A` is an `iso^`, `A!` is an iso here and `val->A!` is a val, but
// a generic method can use both for a `tag` constraint.
static bool fails_constraint(ast_t* typearg, ast_t* constraint, bool exact,
  pass_opt_t* opt)
{
  if(!exact)
    return reach_subtype_never_related(typearg, constraint, opt);

  size_t budget = TYPE_WALK_BUDGET;
  bool stopped = false;
  return subtype_never_related(typearg, constraint,
    is_all_tag(typearg, &budget) ? is_subtype_constraint_noting_guard :
    is_subtype_ignore_cap_noting_guard,
    &stopped, opt);
}

// The method of `type` with n's name, or NULL if there is none or the name is a
// field's.
static deferred_reification_t* lookup_method(ast_t* type,
  reach_method_name_t* n, pass_opt_t* opt)
{
  deferred_reification_t* fun = lookup_try(opt, NULL, type, n->name, true);

  if(fun == NULL)
    return NULL;

  token_id id = ast_id(fun->ast);

  if((id == TK_FUN) || (id == TK_BE) || (id == TK_NEW))
    return fun;

  deferred_reify_free(fun);
  return NULL;
}

// The most iso and trn types that rejects_typeargs tries with and without `^`.
#define EPHEMERAL_CHOICES_MAX 4

// Puts each type in `type` that can be iso or trn in `found`, also those in the
// type arguments of others. Replaces the aliases that have such types with what
// they stand for. False if there are too many, or if this can't find them all.
static bool find_ephemeral_choices(ast_t* type, ast_t** found, size_t* count)
{
  // A type without type arguments has a TK_NONE for them.
  if(ast_id(type) == TK_NONE)
    return true;

  size_t budget = TYPE_WALK_BUDGET;

  if(!depends_on_ephemeral(type, true, &budget))
    return true;

  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    case TK_TYPEARGS:
      break;

    case TK_NOMINAL:
      if(cap_has_iso_or_trn(ast_id(ast_childidx(type, 3))))
      {
        if((*count == EPHEMERAL_CHOICES_MAX) ||
          (ast_id(ast_childidx(type, 4)) == TK_ALIASED))
          return false;

        found[(*count)++] = type;
      }

      type = ast_childidx(type, 2);
      break;

    case TK_TYPEALIASREF:
    {
      if(typealias_is_recursive((ast_t*)ast_data(type)))
        return false;

      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return false;

      ast_replace(&type, unfolded);
      return find_ephemeral_choices(type, found, count);
    }

    default:
      return false;
  }

  for(ast_t* child = ast_child(type); child != NULL;)
  {
    // The call can replace `child`.
    ast_t* next = ast_sibling(child);

    if(!find_ephemeral_choices(child, found, count))
      return false;

    child = next;
  }

  return true;
}

// Whether `type`, a TK_NOMINAL, certainly has no method with n's name that can
// take `typeargs`. `exact` is as for fails_constraint.
static bool nominal_rejects_typeargs(ast_t* type, reach_method_name_t* n,
  ast_t* typeargs, bool exact, pass_opt_t* opt)
{
  deferred_reification_t* fun = lookup_method(type, n, opt);

  if(fun == NULL)
    return true;

  ast_t* typeparams = ast_childidx(fun->ast, 2);
  bool rejects = ast_childcount(typeparams) != ast_childcount(typeargs);

  if(!rejects)
  {
    deferred_reify_add_method_typeparams(fun, typeparams, typeargs, opt);
    ast_t* r_typeparams = deferred_reify(fun, typeparams, opt);
    ast_t* typearg = ast_child(typeargs);

    for(ast_t* typeparam = ast_child(r_typeparams);
      !rejects && (typeparam != NULL); typeparam = ast_sibling(typeparam))
    {
      rejects = fails_constraint(typearg, ast_childidx(typeparam, 1), exact,
        opt);
      typearg = ast_sibling(typearg);
    }

    ast_free_unattached(r_typeparams);
  }

  deferred_reify_free(fun);
  return rejects;
}

// Whether `type` certainly has no method with n's name that can take m's type
// arguments. This is false when it can't be decided, and when m has no type
// arguments.
//
// Reach doesn't keep whether an iso or trn type argument had a `^` in the call
// (#8005). So if that matters for a constraint, the method has to reject the
// type arguments with and without it.
//
// `this` is a ref here, but in the call it can have another capability. A wrong
// answer because of that doesn't lose a method that runs. A constraint with
// `this` is on a box function, and the object's method is also added for the
// intersection itself, which doesn't ask this. That isn't so for a bare
// function, but its constraints can't have `this`.
static bool rejects_typeargs(ast_t* type, reach_method_name_t* n,
  reach_method_t* m, pass_opt_t* opt)
{
  if(m->typeargs == NULL)
    return false;

  if(ast_id(type) == TK_ISECTTYPE)
  {
    for(ast_t* child = ast_child(type); child != NULL;
      child = ast_sibling(child))
    {
      if(!rejects_typeargs(child, n, m, opt))
        return false;
    }

    return true;
  }

  if(ast_id(type) != TK_NOMINAL)
    return false;

  if(nominal_rejects_typeargs(type, n, m->typeargs, false, opt))
    return true;

  ast_t* r_type = ast_dup(type);
  ast_t* typeargs = ast_dup(m->typeargs);
  ast_t* choices[EPHEMERAL_CHOICES_MAX];
  size_t count = 0;
  bool rejects = find_ephemeral_choices(ast_childidx(r_type, 2), choices,
    &count) && find_ephemeral_choices(typeargs, choices, &count);

  for(size_t set = 0; rejects && (set < ((size_t)1 << count)); set++)
  {
    for(size_t i = 0; i < count; i++)
      ast_setid(ast_childidx(choices[i], 4),
        ((set & ((size_t)1 << i)) != 0) ? TK_EPHEMERAL : TK_NONE);

    rejects = nominal_rejects_typeargs(r_type, n, typeargs, true, opt);
  }

  ast_free_unattached(r_type);
  ast_free_unattached(typeargs);
  return rejects;
}

// A forwarding method with m's name, capability and partiality. The caller sets
// its parameters, result, and mangled, representation and full names.
static reach_method_t* new_forwarding_method(reach_method_t* m)
{
  reach_method_t* f = POOL_ALLOC(reach_method_t);
  memset(f, 0, sizeof(reach_method_t));
  f->c_callback_index = UINT32_MAX;
  f->void_callback_index = UINT32_MAX;
  f->name = m->name;
  f->cap = m->cap;
  f->partial = m->partial;
  f->fun = deferred_reify_dup(m->fun);

  if(f->fun != NULL)
    f->typeargs = f->fun->method_typeargs;
  else
    f->typeargs = ast_dup(m->typeargs);

  f->forwarding = true;
  return f;
}

// Copies m's parameters, and their positions in the whole method, to `f`, a
// method that forwards for `m`.
static void copy_params(reach_method_t* f, reach_method_t* m)
{
  f->param_count = m->param_count;
  f->omits = m->omits;

  if(m->param_count == 0)
    return;

  size_t size = m->param_count * sizeof(reach_param_t);
  f->params = (reach_param_t*)ponyint_pool_alloc_size(size);
  memcpy(f->params, m->params, size);

  if(m->present != NULL)
  {
    size = m->param_count * sizeof(size_t);
    f->present = (size_t*)ponyint_pool_alloc_size(size);
    memcpy(f->present, m->present, size);
  }
}

static ast_t* omitted_default(reach_method_t* own, size_t index)
{
  ast_t* param = ast_childidx(ast_childidx(own->fun->ast, 3), index);
  return (param_default_kind(param) == DEFAULT_CALLEE) ?
    ast_childidx(param, 2) : NULL;
}

// The AST of the method that evaluates the default argument at `index` of the
// method `ast`. The program is frozen, so it isn't one of the type's members.
// They are its scope, and ast_parent gives NULL for it.
static ast_t* default_arg_method_ast(reach_t* r, ast_t* ast, size_t index)
{
  AST_GET_CHILDREN(ast_childidx(ast_childidx(ast, 3), index), id, type,
    def_arg);

  for(reach_default_arg_ast_t* d = r->default_arg_asts; d != NULL; d = d->next)
  {
    if(d->def_arg == def_arg)
      return d->method;
  }

  ast_t* body = ast_dup_closed(def_arg);
  ast_clearflag(body, AST_FLAG_PRESERVE);

  BUILD(method, def_arg,
    NODE(TK_FUN,
      NODE(TK_BOX)
      TREE(ast_dup(ast_childidx(ast, 1)))
      NONE
      NONE
      TREE(ast_dup(type))
      NONE
      NONE
      TREE(body)
      NONE));

  // The compiler writes this method, so its result gets no mutation. The
  // default argument in it keeps its own mutations.
  ast_setflag(method, AST_FLAG_SYNTHESIZED);
  ast_exclude_mutations(method, ast_mutation_exclusions(def_arg));

  if(ast_checkflag(ast, AST_FLAG_OBJECT_LITERAL))
    ast_setflag(method, AST_FLAG_OBJECT_LITERAL);

  ast_setdata(method, ast_data(ast));
  ast_set_scope(method, ast_childidx(method_entity(ast), 4));
  ast_freeze(method);

  reach_default_arg_ast_t* d = POOL_ALLOC(reach_default_arg_ast_t);
  d->def_arg = def_arg;
  d->method = method;
  d->next = r->default_arg_asts;
  r->default_arg_asts = d;
  return method;
}

// Reports that a call omits the argument at `index` of `own`, the method that
// runs, and `own` has no default argument for it. That happens when the program
// uses `t`, the receiver's type or a supertype of it, and another type that
// differs from `t` only in a '^' in a type argument. They have one reach type,
// but the type checker can select another specialization for each. Reach can
// come to one method many times, so this reports nothing if there is an error
// already. TODO(#8005): remove this when the two have a descriptor each.
static void report_shared_default(reach_type_t* t, reach_method_t* own,
  size_t index, pass_opt_t* opt)
{
  if(errors_get_count(opt->check.errors) > 0)
    return;

  ast_t* param = ast_childidx(ast_childidx(own->fun->ast, 3), index);
  ast_error(opt->check.errors, param, "can't compile a call that omits this "
    "argument: the program uses two types that differ only in a '^', and only "
    "one of them has a default argument here");
  ast_error_continue(opt->check.errors, param, "one of the types is %s",
    ast_print_type(t->ast, opt->strtab));
  ast_error_continue(opt->check.errors, param, "use the same type argument in "
    "both types to fix it");
}

// Adds the method that evaluates the default argument at `index` of `own`, the
// own method of the concrete type `t`.
static void add_default_arg_method(reach_t* r, reach_type_t* t,
  reach_method_t* own, size_t index, pass_opt_t* opt)
{
  if(omitted_default(own, index) == NULL)
  {
    report_shared_default(t, own, index, opt);
    return;
  }

  if(own->default_args == NULL)
  {
    size_t size = own->param_count * sizeof(reach_method_t*);
    own->default_args = (reach_method_t**)ponyint_pool_alloc_size(size);
    memset(own->default_args, 0, size);
  }

  if((own->default_args[index] != NULL) || r->limit_exceeded)
    return;

  reach_method_t* m = POOL_ALLOC(reach_method_t);
  memset(m, 0, sizeof(reach_method_t));
  m->is_default_arg = true;
  m->cap = TK_BOX;
  m->vtable_index = (uint32_t)-1;
  m->c_callback_index = UINT32_MAX;
  m->fun = deferred_reify_dup(own->fun);
  m->fun->ast = default_arg_method_ast(r, own->fun->ast, index);
  m->typeargs = m->fun->method_typeargs;
  m->result = own->params[index].type;

  printbuf_t* buf = printbuf_new();
  printbuf(buf, "%s$$d" __zu, own->name, index);
  m->name = stringtab(opt->strtab, buf->m);
  printbuf_free(buf);
  make_mangled_name(m, opt);
  m->full_name = genname_method(t->name, m->mangled_name, opt->strtab);

  // This isn't a method that a lookup finds, so it has a name of its own.
  reach_method_name_t* n = POOL_ALLOC(reach_method_name_t);
  memset(n, 0, sizeof(reach_method_name_t));
  n->id = TK_FUN;
  n->cap = TK_BOX;
  n->name = m->name;
  reach_methods_init(&n->r_methods, 0);
  reach_mangled_init(&n->r_mangled, 0);
  pony_assert(reach_method_name(t, n->name) == NULL);
  reach_method_names_put(&t->methods, n);
  reach_methods_put(&n->r_methods, m);
  reach_mangled_put(&n->r_mangled, m);

  own->default_args[index] = m;
  r->method_stack = reach_method_stack_push(r->method_stack, m);
}

size_t reach_present_index(reach_method_t* m, size_t index)
{
  pony_assert(m->omits);

  for(size_t i = 0; (i < m->param_count) && (m->present[i] <= index); i++)
  {
    if(m->present[i] == index)
      return i;
  }

  return REACH_OMITTED;
}

// Whether `own`, a concrete type's own method or NULL, has a body in this build
// that a method for a call can run.
static bool own_can_run(reach_method_t* own, pass_opt_t* opt)
{
  return (own != NULL) && !own->bare_isect_anchor && (own->fun != NULL) &&
    !ifdef_excludes_method(own->fun->ast, opt);
}

// The first parameter of `own` that `m` omits and that has no default argument.
// REACH_OMITTED if there is none.
static size_t missing_default(reach_method_t* own, reach_method_t* m)
{
  for(size_t i = 0; i < own->param_count; i++)
  {
    if((reach_present_index(m, i) == REACH_OMITTED) &&
      (omitted_default(own, i) == NULL))
      return i;
  }

  return REACH_OMITTED;
}

bool reach_fills_omitted(reach_method_t* own, reach_method_t* m,
  pass_opt_t* opt)
{
  pony_assert(m->omits);

  return own_can_run(own, opt) && (missing_default(own, m) == REACH_OMITTED) &&
    ((m->param_count == 0) ||
      (m->present[m->param_count - 1] < own->param_count));
}

bool reach_has_omitted_defaults(reach_method_t* own, reach_method_t* m,
  pass_opt_t* opt)
{
  if(!reach_fills_omitted(own, m, opt))
    return false;

  for(size_t i = 0; i < own->param_count; i++)
  {
    if((reach_present_index(m, i) == REACH_OMITTED) &&
      ((own->default_args == NULL) || (own->default_args[i] == NULL)))
      return false;
  }

  return true;
}

// Records that the default argument at `index` of `own` runs for a call in a
// `\noalloc\` method, or in a default argument that runs for one. Reach has
// added the method that evaluates it.
static void default_arg_in_noalloc(reach_t* r, reach_method_t* own,
  size_t index)
{
  reach_method_t* m = (own->default_args != NULL) ? own->default_args[index] :
    NULL;

  if((m == NULL) || m->called_from_noalloc)
    return;

  // Reach may have been through the calls in it already.
  m->called_from_noalloc = true;
  r->method_stack = reach_method_stack_push(r->method_stack, m);
}

// Adds the methods that evaluate the default arguments of `own`, the own method
// of the concrete type `t`, that running it for `m` needs. `noalloc` is whether
// a `\noalloc\` method makes the call.
static void add_omitted_defaults(reach_t* r, reach_type_t* t,
  reach_method_t* own, reach_method_t* m, bool noalloc, pass_opt_t* opt)
{
  // With an intersection, `m` also gets to types that satisfy only one of its
  // members. No call for `m` can have an object of such a type.
  if(is_abstract(t) || !reach_fills_omitted(own, m, opt))
    return;

  for(size_t i = 0; i < own->param_count; i++)
  {
    if(reach_present_index(m, i) != REACH_OMITTED)
      continue;

    add_default_arg_method(r, t, own, i, opt);

    if(noalloc)
      default_arg_in_noalloc(r, own, i);
  }
}

// Whether to leave out t's own method, because it can't take m's type arguments
// and no call that needs m runs it. `member_rejects` is whether the type that t
// gets m through certainly has no method that can take them. For a member of an
// intersection, that type is the member itself.
//
// In a generic call on an intersection, only one member's method has to take
// the type arguments. The body of another member's method, or of the method of
// a type that implements only that member, can be invalid for them. t's method
// stays when the member's method can take them, even if the check of t's own
// method fails, because t can then be the receiver.
static bool leaves_out_own_method(reach_type_t* t, reach_method_name_t* n,
  reach_method_t* m, bool member_rejects, pass_opt_t* opt)
{
  // This doesn't use `member_rejects`, which is false when the check of the
  // member's constraints can't decide. This check always can. It skips
  // abstract types, because their subtypes can include the receiver.
  if(!is_abstract(t) && has_abstract_typearg(m->typeargs))
  {
    deferred_reification_t* own = lookup_method(t->ast, n, opt);

    if(own != NULL)
    {
      bool needs_concrete = needs_concrete_typearg(ast_childidx(own->ast, 2),
        m->typeargs, opt);
      deferred_reify_free(own);

      if(needs_concrete)
        return true;
    }
  }

  return member_rejects && rejects_typeargs(t->ast, n, m, opt);
}

// Whether forward_value in codegen/genfun.c can't allocate when it converts a
// value with mangle `x` to mangle `y`.
static bool mangle_converts_without_box(const char* x, const char* y,
  pass_opt_t* opt)
{
  if(x == y)
    return true;

  // gentagged_box in codegen/gentagged.c puts a number of up to 32 bits in the
  // pointer. gentagged_is_taggable decides when, and this has to allow no other
  // number. Otherwise a method that allocates is marked `noalloc`, and a
  // release build rejects it.
  const char* tagged = NULL;

  for(; (*x != '\0') && (*y != '\0'); x++, y++)
  {
    if(*x == *y)
      continue;

    // Taking a number out of a box doesn't allocate. Taking a tuple out can,
    // because an element can need a box of its own. A tuple's mangle starts
    // with a digit.
    if((*x == 'o') && ((*y < '0') || (*y > '9')))
      continue;

    if(*y != 'o')
      return false;

    if(tagged == NULL)
    {
      if(target_is_llp64(opt->triple))
        tagged = "bcCsSiIflL";
      else if(target_is_lp64(opt->triple))
        tagged = "bcCsSiIf";
      else
        tagged = "";
    }

    if(strchr(tagged, *x) == NULL)
      return false;
  }

  return *x == *y;
}

static bool converts_without_box(reach_type_t* from, reach_type_t* to,
  pass_opt_t* opt)
{
  return mangle_converts_without_box(from->mangle, to->mangle, opt);
}

// Whether a method that forwards for m to `own` converts the parameters and the
// result without allocating.
static bool forwards_without_box(reach_method_t* m, reach_method_t* own,
  pass_opt_t* opt)
{
  if(m->param_count != own->param_count)
    return false;

  for(size_t i = 0; i < m->param_count; i++)
  {
    if(!converts_without_box(m->params[i].type, own->params[i].type, opt))
      return false;
  }

  return converts_without_box(own->result, m->result, opt);
}

// Whether evaluating `expr` certainly doesn't allocate, and neither does
// converting its value to the type `to`, or to its own type if `to` is NULL.
static bool cant_allocate(deferred_reification_t* reify, ast_t* expr,
  reach_type_t* to, pass_opt_t* opt)
{
  while((ast_id(expr) == TK_SEQ) && (ast_childcount(expr) == 1))
    expr = ast_child(expr);

  switch(ast_id(expr))
  {
    case TK_TRUE:
    case TK_FALSE:
    case TK_INT:
    case TK_FLOAT:
    case TK_STRING:
      break;

    case TK_CALL:
    {
      AST_GET_CHILDREN(expr, postfix, positional, named);
      ast_t* receiver = ast_child(postfix);

      if(gencall_creates_primitive(opt, expr))
        break;

      // Such as U64(5). In builtin, it returns its argument.
      bool number = (ast_id(postfix) == TK_NEWREF) &&
        (ast_id(receiver) == TK_TYPEREF) && is_machine_word(ast_type(expr)) &&
        (ast_name(ast_childidx(postfix, 1)) ==
          stringtab(opt->strtab, "create"));

      if(!number && (!gencall_is_inline(opt, reify, expr) ||
        !cant_allocate(reify, receiver, NULL, opt)))
        return false;

      for(ast_t* arg = ast_child(positional); arg != NULL;
        arg = ast_sibling(arg))
      {
        if(!cant_allocate(reify, arg, NULL, opt))
          return false;
      }

      break;
    }

    default:
      return false;
  }

  if(to == NULL)
    return true;

  ast_t* type = deferred_reify(reify, ast_type(expr), opt);
  bool ok = mangle_converts_without_box(make_type_mangle(type, opt),
    to->mangle, opt);
  ast_free_unattached(type);
  return ok;
}

// Whether t's method that runs `own` for m, which omits arguments, certainly
// doesn't allocate outside of `own`.
static bool fills_without_allocating(reach_method_t* own, reach_method_t* m,
  pass_opt_t* opt)
{
  for(size_t i = 0; i < own->param_count; i++)
  {
    size_t index = reach_present_index(m, i);

    if(index != REACH_OMITTED)
    {
      if(!converts_without_box(m->params[index].type, own->params[i].type, opt))
        return false;
    }
    else if(!cant_allocate(own->fun, omitted_default(own, i),
      own->params[i].type, opt))
    {
      return false;
    }
  }

  return converts_without_box(own->result, m->result, opt);
}

static void add_rmethod_to_subtypes(reach_t* r, reach_type_t* t,
  reach_method_name_t* n, reach_method_t* m, pass_opt_t* opt);

// See leaves_out_own_method for `member_rejects`. `real_subtype` is false
// when forwarding from an intersection to an individual member, whose subtypes
// may not implement the intersection's other members.
static void add_rmethod_to_subtype(reach_t* r, reach_type_t* t,
  reach_method_name_t* n, reach_method_t* m, bool member_rejects,
  bool real_subtype, pass_opt_t* opt)
{
  pony_assert(!m->bare_isect_anchor);

  // Add the method to the type if it isn't already there.
  reach_method_name_t* n2 = add_method_name(t, n->name, false, opt);

  if(n2 == NULL)
    return;

  // Don't return when t's own method is left out, because t still needs the
  // forwarding method below. In a concrete type, that method is a trap. An
  // abstract type passes it on to its subtypes, and one of them can be the
  // receiver. When forwarding from an intersection to an abstract member
  // (`!real_subtype`), leave out t's own method so an uncalled `\noalloc\`
  // member does not propagate `noalloc` to subtypes.
  bool left_out = (is_abstract(t) && !real_subtype) ||
    leaves_out_own_method(t, n, m, member_rejects, opt);

  reach_method_t* own = NULL;

  if(!left_out)
    own = add_rmethod(r, t, n2, m->cap, m->typeargs, opt, false);

  // Another path can have added t's method for m without t's own method, so
  // this comes before the check for it.
  if(m->omits)
    add_omitted_defaults(r, t, own, m,
      real_subtype && m->called_from_noalloc, opt);

  // Only a supertype's own method or a call-specific method created on it
  // (`combined_result != NULL`) passes `noalloc` along a real subtype edge;
  // a method forwarded from another supertype does not.
  bool noalloc = real_subtype && m->noalloc &&
    (!m->forwarding || (m->combined_result != NULL));

  // An `addressof` method on a nominal type's method takes `noalloc` from t's
  // method for converts_like when arriving on a real subtype edge.
  if(real_subtype && (m->converts_like != NULL))
  {
    add_rmethod_to_subtype(r, t, n, m->converts_like, member_rejects,
      real_subtype, opt);

    size_t like_index = HASHMAP_UNKNOWN;
    reach_method_t* like = reach_mangled_get(&n2->r_mangled, m->converts_like,
      &like_index);
    pony_assert(like != NULL);
    noalloc = noalloc || like->noalloc;
  }

  // t's method for m converts values and calls t's own method. If the own
  // method is `noalloc` and no conversion allocates, t's method for m doesn't
  // allocate either. If m omits arguments, t's method also evaluates default
  // arguments. Then it's `noalloc` if they can't allocate, or if a `\noalloc\`
  // method makes the call, so that the check when linking looks at them. If the
  // call sends a message, make_prototype in codegen/genfun.c doesn't mark the
  // function.
  if((own != NULL) && !own->bare_isect_anchor && own->noalloc)
  {
    if(!m->omits)
      noalloc = noalloc || forwards_without_box(m, own, opt);
    else if(reach_fills_omitted(own, m, opt))
      noalloc = (real_subtype && m->called_from_noalloc) ||
        fills_without_allocating(own, m, opt);
  }

  // Add this mangling to the type if it isn't already there.
  size_t index = HASHMAP_UNKNOWN;
  reach_method_t* mangled = reach_mangled_get(&n2->r_mangled, m, &index);

  if(mangled != NULL)
  {
    if(real_subtype && m->called_from_noalloc)
      mangled->called_from_noalloc = true;

    if(mangled->forwarding && noalloc)
      mangled->noalloc = true;

    return;
  }

  mangled = new_forwarding_method(m);
  mangled->mangled_name = m->mangled_name;
  mangled->representation_name = m->representation_name;
  mangled->full_name = genname_method(t->name, mangled->mangled_name,
    opt->strtab);
  mangled->noalloc = noalloc;

  copy_params(mangled, m);
  mangled->result = m->result;
  mangled->called_from_noalloc = real_subtype && m->called_from_noalloc;

  // Add to the mangled table only.
  // didn't find it in the map but index is where we can put the
  // new one without another search
  reach_mangled_putindex(&n2->r_mangled, mangled, index);

  // Propagate `mangled` when add_rmethod did not propagate `own` to t's
  // subtypes.
  if(left_out || (own == NULL) || own->bare_isect_anchor)
    add_rmethod_to_subtypes(r, t, n2, mangled, opt);
}

// Adding a method can add types and methods to the maps in reach_t and
// reach_type_t, and an insertion can move an item to a place that a loop over
// the map has already passed. So a loop whose body can add to its own map goes
// over an array of the items that are in the map when the loop starts. Free the
// array with free_items.
static reach_type_t** types_in(reach_type_cache_t* map, size_t* count)
{
  *count = reach_type_cache_size(map);

  if(*count == 0)
    return NULL;

  reach_type_t** items = (reach_type_t**)ponyint_pool_alloc_size(
    *count * sizeof(reach_type_t*));
  size_t i = HASHMAP_BEGIN;

  for(size_t n = 0; n < *count; n++)
    items[n] = reach_type_cache_next(map, &i);

  return items;
}

static reach_method_name_t** method_names_in(reach_method_names_t* map,
  size_t* count)
{
  *count = reach_method_names_size(map);

  if(*count == 0)
    return NULL;

  reach_method_name_t** items = (reach_method_name_t**)ponyint_pool_alloc_size(
    *count * sizeof(reach_method_name_t*));
  size_t i = HASHMAP_BEGIN;

  for(size_t n = 0; n < *count; n++)
    items[n] = reach_method_names_next(map, &i);

  return items;
}

static void free_items(void* items, size_t count)
{
  if(items != NULL)
    ponyint_pool_free_size(count * sizeof(void*), items);
}

// Whether t has m only because of a call on an intersection, and t's own method
// certainly can't take m's type arguments. If m isn't a forwarding method, it's
// t's own. Then there can be a call on t itself, and every subtype of t can
// take that call.
static bool member_rejects_typeargs(reach_type_t* t, reach_method_name_t* n,
  reach_method_t* m, pass_opt_t* opt)
{
  return m->forwarding && rejects_typeargs(t->ast, n, m, opt);
}

// See leaves_out_own_method for `member_rejects`.
static void add_rmethod_to_cached_subtypes(reach_t* r, reach_type_t* t,
  reach_method_name_t* n, reach_method_t* m, bool member_rejects,
  pass_opt_t* opt)
{
  pony_assert(is_abstract(t));

  // add_subtype_edge gives m to each type that this loop adds to t->subtypes.
  size_t count;
  reach_type_t** subtypes = types_in(&t->subtypes, &count);

  for(size_t i = 0; i < count; i++)
    add_rmethod_to_subtype(r, subtypes[i], n, m, member_rejects, true, opt);

  free_items(subtypes, count);
}

static void add_rmethod_to_subtypes(reach_t* r, reach_type_t* t,
  reach_method_name_t* n, reach_method_t* m, pass_opt_t* opt)
{
  pony_assert(!m->internal);

  // No type has a method that could run.
  if(m->conflict)
    return;

  switch(t->underlying)
  {
    case TK_UNIONTYPE:
    case TK_INTERFACE:
    case TK_TRAIT:
      add_rmethod_to_cached_subtypes(r, t, n, m,
        member_rejects_typeargs(t, n, m, opt), opt);
      break;

    case TK_ISECTTYPE:
    {
      add_rmethod_to_cached_subtypes(r, t, n, m,
        member_rejects_typeargs(t, n, m, opt), opt);

      // A subtype check can fail for a type that satisfies the intersection,
      // such as one with an iso^ type argument that has the same name as one
      // with an iso. So give m to the subtypes of each member too. They include
      // types that don't satisfy the other members, where genfun_forward makes
      // a trap if it can't forward m; real_subtype is false so abstract
      // members leave out their own method and subtypes do not inherit
      // `noalloc` through an uncalled member.
      for(ast_t* child = ast_child(t->ast_cap); child != NULL;
        child = ast_sibling(child))
      {
        // Pass from=NULL so lookup skips its private-access checks (which are
        // gated on from != NULL && opt != NULL). Reachability must not enforce
        // access control, which is why this historically passed a NULL opt; but
        // opt is now needed so the subtype machinery (is_bare) can intern into
        // this compilation's table when child is a union or intersection.
        deferred_reification_t* find = lookup_try(opt, NULL, child, n->name,
          false);

        if(find == NULL)
          continue;

        deferred_reify_free(find);

        reach_type_t* member = add_unused_type(r, child, opt);
        bool member_rejects = rejects_typeargs(member->ast, n, m, opt);
        add_rmethod_to_subtype(r, member, n, m, member_rejects, false, opt);
      }

      break;
    }

    default: {}
  }
}

// Whether `sub` is a subtype of `super` in an iftype condition. If the check
// has no answer, the result is false and `*undecided` is set to `sub`, unless
// something is there already.
static bool iftype_holds(deferred_reification_t* fun, ast_t* sub, ast_t* super,
  ast_t** undecided, pass_opt_t* opt)
{
  ast_t* r_sub = deferred_reify_keep_isects(fun, sub, opt);
  ast_t* r_super = deferred_reify_keep_isects(fun, super, opt);
  bool stopped = false;
  bool holds = is_subtype_constraint_noting_guard(r_sub, r_super, &stopped,
    opt);

  if(stopped && (*undecided == NULL))
    *undecided = sub;

  ast_free_unattached(r_sub);
  ast_free_unattached(r_super);
  return holds;
}

// Reports an iftype condition without an answer. Each answer would run
// different code. Reach can come to one condition many times, so this is only
// for the first error.
static void report_undecided_iftype(deferred_reification_t* fun, ast_t* sub,
  pass_opt_t* opt)
{
  if(errors_get_count(opt->check.errors) > 0)
    return;

  ast_t* r_sub = deferred_reify_keep_isects(fun, sub, opt);
  ast_t* r_super = deferred_reify_keep_isects(fun, ast_sibling(sub), opt);
  ast_error(opt->check.errors, sub,
    "cannot decide whether %s is a subtype of %s in this iftype condition",
    ast_print_type(r_sub, opt->strtab), ast_print_type(r_super, opt->strtab));
  ast_error_continue(opt->check.errors, sub,
    "the comparison never ends, takes too many steps, or depends on its own "
    "result, or ponyc can't tell whether a method of the one and a method of "
    "the other are ever chosen for the same types");
  ast_free_unattached(r_sub);
  ast_free_unattached(r_super);
}

// Whether a guard holds. If it has no answer, the result is false and
// `*undecided` is set to the subject of a clause without an answer. Otherwise,
// `*undecided` doesn't change.
static bool evaluate_guard(deferred_reification_t* fun, ast_t* guard,
  ast_t** undecided, pass_opt_t* opt)
{
  switch(ast_id(guard))
  {
    case TK_IFTYPEGUARD:
    {
      AST_GET_CHILDREN(guard, subtype, supertype);
      return iftype_holds(fun, subtype, supertype, undecided, opt);
    }

    case TK_IFTYPEGUARD_AND:
    case TK_IFTYPEGUARD_OR:
    {
      // One clause that fails decides an `and`, and one that holds an `or`,
      // whatever the others are.
      bool decisive = ast_id(guard) == TK_IFTYPEGUARD_OR;
      ast_t* first = NULL;

      for(ast_t* child = ast_child(guard); child != NULL;
        child = ast_sibling(child))
      {
        ast_t* child_undecided = NULL;
        bool holds = evaluate_guard(fun, child, &child_undecided, opt);

        if(child_undecided == NULL)
        {
          if(holds == decisive)
            return decisive;
        } else if(first == NULL) {
          first = child_undecided;
        }
      }

      if(first == NULL)
        return !decisive;

      if(*undecided == NULL)
        *undecided = first;

      return false;
    }

    default:
      pony_assert(0);
      return false;
  }
}

static ast_t* select_specialization(deferred_reification_t* fun,
  bool report_undecided, bool* undecided_out, pass_opt_t* opt)
{
  ast_t* method = fun->ast;
  ast_t* parent = ast_parent(method);

  if((parent == NULL) || (ast_id(parent) != TK_METHODGROUP))
    return NULL;

  ast_t* spec = ast_sibling(ast_child(parent));

  while(spec != NULL)
  {
    ast_t* guard = ast_childidx(spec, 5);
    ast_t* spec_typeparams = ast_childidx(spec, 2);
    ast_t* undecided = NULL;
    bool matches;

    if((fun->method_typeargs != NULL) &&
      (ast_id(spec_typeparams) != TK_NONE))
    {
      // The specialization may name its type parameters differently from the
      // default. Rebind using the specialization's own type parameter list so
      // the guard's references resolve to the concrete type arguments.
      deferred_reification_t* spec_fun = deferred_reify_dup_for(fun,
        spec_typeparams, fun->method_typeargs, opt);
      matches = evaluate_guard(spec_fun, guard, &undecided, opt);

      if(undecided != NULL)
      {
        if(report_undecided)
          report_undecided_iftype(spec_fun, undecided, opt);
        else if(undecided_out != NULL)
          *undecided_out = true;
      }

      deferred_reify_free(spec_fun);
    }
    else
    {
      matches = evaluate_guard(fun, guard, &undecided, opt);

      if(undecided != NULL)
      {
        if(report_undecided)
          report_undecided_iftype(fun, undecided, opt);
        else if(undecided_out != NULL)
          *undecided_out = true;
      }
    }

    if(matches)
      return spec;

    spec = ast_sibling(spec);
  }

  return NULL;
}

// Makes `fun` the specialization that its type arguments select. Returns false
// if there isn't one. When `report_undecided` is false, undecided guards set
// `*undecided_out` without reporting compile errors.
static bool use_specialization_ex(deferred_reification_t* fun,
  bool report_undecided, bool* undecided_out, pass_opt_t* opt)
{
  ast_t* spec = select_specialization(fun, report_undecided, undecided_out,
    opt);

  if(spec == NULL)
    return false;

  fun->ast = spec;

  // The specialization may name its type parameters differently from the
  // default (e.g. B instead of A). Rebind so that deferred_reify on the
  // specialization's param/result types substitutes correctly.
  if(fun->method_typeparams != NULL)
  {
    ast_t* spec_typeparams = ast_childidx(spec, 2);
    ast_t* old_typeargs = fun->method_typeargs;
    fun->method_typeargs = NULL;
    ast_free_unattached(fun->method_typeparams);
    fun->method_typeparams = NULL;
    deferred_reify_add_method_typeparams(fun, spec_typeparams, old_typeargs,
      opt);
    ast_free_unattached(old_typeargs);
  }

  return true;
}

static bool use_specialization(deferred_reification_t* fun, pass_opt_t* opt)
{
  return use_specialization_ex(fun, true, NULL, opt);
}

// The method `name` of `type` for a receiver with the capability `cap`, which
// is the capability of `this` in the method's types. The types in the
// reification are scoped to `type`. When `default_only` is true, returns the
// unguarded default method without running `iftype` specialization.
static deferred_reification_t* lookup_for_cap_ex(ast_t* type, token_id cap,
  const char* name, bool default_only, pass_opt_t* opt)
{
  ast_t* r_type = replace_cap_and_ephemeral(type, cap, TK_NONE);
  deferred_reification_t* fun = default_only ?
    lookup_try_default(opt, NULL, r_type, name, false) :
    lookup_try(opt, NULL, r_type, name, false);

  if(fun != NULL)
  {
    if(fun->type_typeargs != NULL)
      ast_set_scope(fun->type_typeargs, type);

    ast_set_scope(fun->thistype, type);
  }

  ast_free_unattached(r_type);
  return fun;
}

static deferred_reification_t* lookup_for_cap(ast_t* type, token_id cap,
  const char* name, pass_opt_t* opt)
{
  return lookup_for_cap_ex(type, cap, name, false, opt);
}

static deferred_reification_t* lookup_default_for_cap(ast_t* type,
  token_id cap, const char* name, pass_opt_t* opt)
{
  return lookup_for_cap_ex(type, cap, name, true, opt);
}

deferred_reification_t* reach_selected_method(ast_t* type, token_id cap,
  const char* name, pass_opt_t* opt)
{
  deferred_reification_t* fun = lookup_for_cap(type, cap, name, opt);

  if(fun != NULL)
    use_specialization(fun, opt);

  return fun;
}

// Whether `fun` has as many type parameters as there are in `typeargs`, which
// is NULL when there are none.
static bool takes_typearg_count(deferred_reification_t* fun, ast_t* typeargs)
{
  return ast_childcount(ast_childidx(fun->ast, 2)) ==
    ((typeargs != NULL) ? ast_childcount(typeargs) : 0);
}

// Whether m's type arguments meet the constraints of m->fun.
static bool meets_constraints(reach_method_t* m, pass_opt_t* opt)
{
  if(m->typeargs == NULL)
    return true;

  ast_t* r_typeparams = deferred_reify(m->fun, ast_childidx(m->fun->ast, 2),
    opt);
  bool ok = typeargs_meet_constraints(r_typeparams, m->typeargs, opt);
  ast_free_unattached(r_typeparams);
  return ok;
}

static bool method_group_has_noalloc(ast_t* method, strtable_t* strtab)
{
  if(ast_has_annotation(method, "noalloc", strtab))
    return true;

  ast_t* parent = ast_parent(method);

  if((parent == NULL) || (ast_id(parent) != TK_METHODGROUP))
    return false;

  for(ast_t* child = ast_child(parent); child != NULL;
    child = ast_sibling(child))
  {
    if(ast_has_annotation(child, "noalloc", strtab))
      return true;
  }

  return false;
}

static bool bind_member_typeargs(deferred_reification_t* fun,
  ast_t* typeargs, pass_opt_t* opt)
{
  if(typeargs == NULL)
    return true;

  ast_t* typeparams = ast_childidx(fun->ast, 2);
  ast_t* r_typeparams = deferred_reify_for_check(fun, typeparams, opt);
  bool ok = typeargs_meet_constraints(r_typeparams, typeargs, opt);

  if(ok)
  {
    ast_t* tp = ast_child(r_typeparams);
    ast_t* ta = ast_child(typeargs);

    while((tp != NULL) && (ta != NULL))
    {
      if(!typearg_concrete_if_required(tp, ta, opt))
      {
        ok = false;
        break;
      }

      tp = ast_sibling(tp);
      ta = ast_sibling(ta);
    }
  }

  ast_free_unattached(r_typeparams);

  if(ok)
    deferred_reify_add_method_typeparams(fun, typeparams, typeargs, opt);

  return ok;
}

typedef enum
{
  MEMBER_SPEC_BIND_FAILED,
  MEMBER_SPEC_UNDECIDED,
  MEMBER_SPEC_OK
} member_spec_t;

// Fails silently on constraint failure or undecided `iftype` guards so callers
// can probe intersection members without emitting errors.
static member_spec_t bind_and_specialize_member_fun(
  deferred_reification_t* fun, ast_t* typeargs, pass_opt_t* opt)
{
  if(!bind_member_typeargs(fun, typeargs, opt))
    return MEMBER_SPEC_BIND_FAILED;

  bool undecided = false;
  use_specialization_ex(fun, false, &undecided, opt);
  return undecided ? MEMBER_SPEC_UNDECIDED : MEMBER_SPEC_OK;
}

// Whether `type` or `typeargs` has an inner iso/trn type argument whose
// ephemerality reach merges in `reach_type_t` or `genname_fun` spellings.
static bool member_depends_on_ephemeral(ast_t* type, ast_t* typeargs)
{
  size_t budget = TYPE_WALK_BUDGET;
  return depends_on_ephemeral(type, false, &budget) ||
    ((typeargs != NULL) && depends_on_ephemeral(typeargs, false, &budget));
}

// Whether every type parameter in `typeparams` is unconstrained or constrained
// to a nominal top type (`Any` or an empty interface), so constraint checking
// does not depend on inner ephemerality of reach-merged type arguments.
static bool typeparams_have_top_constraints(ast_t* typeparams, pass_opt_t* opt)
{
  for(ast_t* tp = ast_child(typeparams); tp != NULL; tp = ast_sibling(tp))
  {
    ast_t* constraint = ast_childidx(tp, 1);

    if((ast_id(constraint) == TK_TYPEPARAMREF) &&
      (ast_data(constraint) == tp) &&
      (ast_id(ast_childidx(constraint, 1)) == TK_CAP_ANY) &&
      (ast_id(ast_childidx(constraint, 2)) == TK_NONE))
      continue;

    if((ast_id(constraint) == TK_NOMINAL) &&
      is_top_type(constraint, true, opt))
      continue;

    return false;
  }

  return true;
}

// Whether reach-merged inner ephemerality makes `fun_ast`'s specializations or
// type-parameter constraints unsafe to evaluate.
static bool member_ephem_blocks_specialization(ast_t* fun_ast, ast_t* typeargs,
  pass_opt_t* opt)
{
  ast_t* parent = ast_parent(fun_ast);

  if((parent != NULL) && (ast_id(parent) == TK_METHODGROUP))
    return true;

  return (typeargs != NULL) &&
    !typeparams_have_top_constraints(ast_childidx(fun_ast, 2), opt);
}

// Mutates `fun` in place with bound `typeargs`, and selects a specialization
// when `type` and `typeargs` do not depend on ephemerality.
static bool member_fun_is_noalloc(ast_t* type, deferred_reification_t* fun,
  bool bare, ast_t* typeargs, pass_opt_t* opt)
{
  if((fun == NULL) || (ast_id(fun->ast) != TK_FUN) ||
    ((ast_id(ast_child(fun->ast)) == TK_AT) != bare) ||
    !takes_typearg_count(fun, typeargs) ||
    !method_group_has_noalloc(fun->ast, opt->strtab))
    return false;

  if(member_depends_on_ephemeral(type, typeargs))
  {
    // A `TK_METHODGROUP` specialization can narrow the default's return type
    // so forwarding wrappers box even when the default is `\noalloc\`.
    if(member_ephem_blocks_specialization(fun->ast, typeargs, opt) ||
      !ast_has_annotation(fun->ast, "noalloc", opt->strtab))
      return false;

    return (typeargs == NULL) || bind_member_typeargs(fun, typeargs, opt);
  }

  if(bind_and_specialize_member_fun(fun, typeargs, opt) != MEMBER_SPEC_OK)
    return false;

  return ast_has_annotation(fun->ast, "noalloc", opt->strtab);
}

static bool uses_member_noalloc(reach_type_t* t)
{
  return (t->underlying == TK_UNIONTYPE) || (t->underlying == TK_ISECTTYPE);
}

typedef struct noalloc_call_site_t
{
  ast_t* const* arg_types;
  ast_t* const* checked_types;
  ast_t* args;
  deferred_reification_t* reify;
  bool is_call;
} noalloc_call_site_t;

typedef struct noalloc_query_t
{
  ast_t* root_type;
  reach_method_t* m;
  reach_method_name_t* n;
  const noalloc_call_site_t* call;
  pass_opt_t* opt;
} noalloc_query_t;

typedef enum
{
  PARAM_FIT_NOT_CALLABLE,
  PARAM_FIT_YES,
  PARAM_FIT_NO,
  PARAM_FIT_OVERFLOW
} param_fit_t;

static ast_t* param_c_type(deferred_reification_t* fun, ast_t* param,
  pass_opt_t* opt)
{
  ast_t* p_type = deferred_reify_for_check(fun, ast_type(param), opt);
  ast_t* c_param = consume_type(p_type, TK_NONE, false, NULL, opt);

  if(c_param != p_type)
    ast_free_unattached(p_type);

  return c_param;
}

static param_fit_t receiver_nominal_cap_fits(const noalloc_query_t* q,
  ast_t* type, token_id lookup_cap, size_t param_idx, ast_t* c_param)
{
  deferred_reification_t* fun = lookup_default_for_cap(type, lookup_cap,
    q->n->name, q->opt);

  if((fun == NULL) || !takes_typearg_count(fun, q->m->typeargs) ||
    (ast_childcount(ast_childidx(fun->ast, 3)) != q->m->param_count))
  {
    deferred_reify_free(fun);
    return PARAM_FIT_NOT_CALLABLE;
  }

  ast_t* params = ast_childidx(fun->ast, 3);

  if(member_depends_on_ephemeral(type, q->m->typeargs) &&
    (member_ephem_blocks_specialization(fun->ast, q->m->typeargs, q->opt) ||
      type_has_typeparamref(ast_type(ast_childidx(params, param_idx)))))
  {
    deferred_reify_free(fun);
    return PARAM_FIT_NO;
  }

  member_spec_t spec = bind_and_specialize_member_fun(fun, q->m->typeargs,
    q->opt);

  if(spec != MEMBER_SPEC_OK)
  {
    deferred_reify_free(fun);
    return (spec == MEMBER_SPEC_BIND_FAILED) ?
      PARAM_FIT_NOT_CALLABLE : PARAM_FIT_NO;
  }

  params = ast_childidx(fun->ast, 3);
  pony_assert(ast_childcount(params) == q->m->param_count);

  ast_t* c_member = param_c_type(fun, ast_childidx(params, param_idx), q->opt);
  bool fits = (c_member != NULL) && is_subtype(c_member, c_param, NULL, q->opt);

  ast_free_unattached(c_member);
  deferred_reify_free(fun);
  return fits ? PARAM_FIT_YES : PARAM_FIT_NO;
}

// Checks whether every call that type-checks against `type` for `q->n->name`
// with `q->m`'s arity and type arguments passes an argument at `param_idx`
// that fits `c_param`. Evaluates `fun box` and `fun tag` viewpoints at
// `check_cap`, or at each leaf's capability in `type` when `check_cap` is
// `TK_NONE`. Returns `PARAM_FIT_NOT_CALLABLE` when `type` cannot be called
// with `q->m`'s arity and type arguments, `PARAM_FIT_YES` when every callable
// signature fits `c_param`, `PARAM_FIT_NO` when one may not, or
// `PARAM_FIT_OVERFLOW` if `budget` runs out.
static param_fit_t receiver_guarantees_param_fits(const noalloc_query_t* q,
  ast_t* type, token_id check_cap, size_t param_idx, ast_t* c_param,
  size_t* budget)
{
  pony_assert(q->m->cap != TK_AT);

  if(*budget == 0)
    return PARAM_FIT_OVERFLOW;

  (*budget)--;

  switch(ast_id(type))
  {
    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return PARAM_FIT_NO;

      param_fit_t r = receiver_guarantees_param_fits(q, unfolded, check_cap,
        param_idx, c_param, budget);
      ast_free_unattached(unfolded);
      return r;
    }

    case TK_UNIONTYPE:
    {
      bool all_callable = true;
      bool any_fits = false;

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        param_fit_t r = receiver_guarantees_param_fits(q, child, check_cap,
          param_idx, c_param, budget);

        if(r == PARAM_FIT_OVERFLOW)
          return PARAM_FIT_OVERFLOW;

        if(r == PARAM_FIT_NOT_CALLABLE)
          all_callable = false;
        else if(r == PARAM_FIT_YES)
          any_fits = true;
      }

      if(!all_callable)
        return PARAM_FIT_NOT_CALLABLE;

      return any_fits ? PARAM_FIT_YES : PARAM_FIT_NO;
    }

    case TK_ISECTTYPE:
    {
      bool any_callable = false;
      bool all_fit = true;

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        param_fit_t r = receiver_guarantees_param_fits(q, child, check_cap,
          param_idx, c_param, budget);

        if(r == PARAM_FIT_OVERFLOW)
          return PARAM_FIT_OVERFLOW;

        if(r != PARAM_FIT_NOT_CALLABLE)
        {
          any_callable = true;

          if(r == PARAM_FIT_NO)
            all_fit = false;
        }
      }

      if(!any_callable)
        return PARAM_FIT_NOT_CALLABLE;

      return all_fit ? PARAM_FIT_YES : PARAM_FIT_NO;
    }

    case TK_TUPLETYPE:
      return PARAM_FIT_NOT_CALLABLE;

    case TK_NOMINAL:
    {
      // Omit capability filtering to match `callable_methods`, which includes
      // every non-bare `fun` and `be` when combining `q->m`'s signature.
      ast_t* member = lookup_member_def((ast_t*)ast_data(type), q->n->name);

      if(member == NULL)
        return PARAM_FIT_NOT_CALLABLE;

      token_id kind = ast_id(member);
      token_id member_cap = ast_id(ast_child(member));

      if(!(((kind == TK_FUN) && (member_cap != TK_AT)) || (kind == TK_BE)))
        return PARAM_FIT_NOT_CALLABLE;

      token_id lookup_cap;

      if(kind == TK_BE)
      {
        lookup_cap = TK_TAG;
      } else {
        token_id this_cap = (check_cap != TK_NONE) ? check_cap :
          cap_single(type);

        if(this_cap == TK_NONE)
          return PARAM_FIT_NO;

        lookup_cap = method_cap_for_entry(TK_FUN, member_cap, this_cap);
      }

      return receiver_nominal_cap_fits(q, type, lookup_cap, param_idx, c_param);
    }

    default:
      return PARAM_FIT_NO;
  }
}

static bool isect_param_fits_call(const noalloc_query_t* q, ast_t* arg_node,
  size_t param_idx, ast_t* c_param)
{
  bool bare = q->m->cap == TK_AT;
  const noalloc_call_site_t* call = q->call;

  if((call->arg_types != NULL) && (call->arg_types[param_idx] != NULL) &&
    value_type_fits(call->arg_types[param_idx], c_param, bare, NULL, q->opt))
    return true;

  if((arg_node != NULL) && (ast_id(arg_node) != TK_OMITTEDARG))
  {
    ast_t* rec = recovered_newref_type(c_param, arg_node, q->opt);

    if(rec != NULL)
    {
      ast_t* r_rec = deferred_reify_for_check(call->reify, rec, q->opt);
      bool fits = value_type_fits(r_rec, c_param, bare, NULL, q->opt);
      ast_free_unattached(r_rec);
      ast_free_unattached(rec);

      if(fits)
        return true;
    }
  }

  ast_t* c_checked = consume_type(call->checked_types[param_idx], TK_NONE,
    false, NULL, q->opt);
  // `Pointer[A]`-to-`Pointer[None]` conversion applies to bare calls, not
  // `addressof`.
  bool fits = (c_checked != NULL) && value_type_fits(c_checked, c_param,
    bare && call->is_call, NULL, q->opt);

  if(c_checked != call->checked_types[param_idx])
    ast_free_unattached(c_checked);

  return fits;
}

static deferred_reification_t* lookup_noalloc_member_fun(
  const noalloc_query_t* q, ast_t* type, token_id lookup_cap, bool in_isect)
{
  bool bare = q->m->cap == TK_AT;
  deferred_reification_t* fun = lookup_default_for_cap(type, lookup_cap,
    q->n->name, q->opt);

  if(!member_fun_is_noalloc(type, fun, bare, q->m->typeargs, q->opt))
  {
    deferred_reify_free(fun);
    return NULL;
  }

  if((in_isect && !q->m->partial &&
      (ast_id(ast_childidx(fun->ast, 6)) == TK_QUESTION)) ||
    (ast_childcount(ast_childidx(fun->ast, 3)) != q->m->param_count))
  {
    deferred_reify_free(fun);
    return NULL;
  }

  return fun;
}

// A `fun box` or `fun tag` method can be checked at the vtable entry's
// dispatch capability (`q->m->cap`) or at each leaf capability of
// `q->root_type` (`TK_NONE`), so both must fit to cover mixed unions like
// `((I ref & T ref) | U val)`.
static bool isect_param_fits_receiver(const noalloc_query_t* q,
  size_t param_idx, ast_t* c_param, ast_t* t_c_param)
{
  pony_assert(q->m->cap != TK_NONE);

  size_t budget = TYPE_WALK_BUDGET;

  if(receiver_guarantees_param_fits(q, q->root_type, q->m->cap, param_idx,
    c_param, &budget) != PARAM_FIT_YES)
    return false;

  budget = TYPE_WALK_BUDGET;
  ast_t* leaf_c_param = (t_c_param != NULL) ? t_c_param : c_param;
  return receiver_guarantees_param_fits(q, q->root_type, TK_NONE, param_idx,
    leaf_c_param, &budget) == PARAM_FIT_YES;
}

static bool member_binds_typeargs_for_cap(const noalloc_query_t* q,
  ast_t* other, token_id lookup_cap)
{
  deferred_reification_t* fun = lookup_default_for_cap(other, lookup_cap,
    q->n->name, q->opt);

  if(fun == NULL)
    return true;

  bool ok = bind_member_typeargs(fun, q->m->typeargs, q->opt);
  deferred_reify_free(fun);
  return ok;
}

typedef enum
{
  MEMBER_CALL_NONE,
  MEMBER_CALL_CALLABLE,
  MEMBER_CALL_UNKNOWN
} member_call_t;

// Classifies whether nominal member `other` of an intersection declares a
// callable `TK_FUN` or `TK_BE` matching `q->n->name`, bareness, arity, and
// `q->m->typeargs`. When returning `MEMBER_CALL_CALLABLE`, stores the looked-up
// member AST in `*member_out` (if non-NULL). Returns `MEMBER_CALL_UNKNOWN` for
// a non-method member of the same name so callers can fail closed.
static member_call_t isect_member_is_callable(const noalloc_query_t* q,
  ast_t* other, ast_t** member_out)
{
  if(member_out != NULL)
    *member_out = NULL;

  bool bare = q->m->cap == TK_AT;
  ast_t* member = lookup_member_def((ast_t*)ast_data(other), q->n->name);

  if(member == NULL)
    return MEMBER_CALL_NONE;

  token_id kind = ast_id(member);

  if((kind != TK_FUN) && (kind != TK_BE))
    return MEMBER_CALL_UNKNOWN;

  token_id other_cap = (kind == TK_BE) ? TK_TAG : ast_id(ast_child(member));

  if((other_cap == TK_AT) != bare)
    return MEMBER_CALL_NONE;

  size_t typearg_count = (q->m->typeargs != NULL) ?
    ast_childcount(q->m->typeargs) : 0;

  if((ast_childcount(ast_childidx(member, 3)) != q->m->param_count) ||
    (ast_childcount(ast_childidx(member, 2)) != typearg_count))
    return MEMBER_CALL_NONE;

  if(member_out != NULL)
    *member_out = member;

  if(q->m->typeargs == NULL)
    return MEMBER_CALL_CALLABLE;

  if(member_depends_on_ephemeral(other, q->m->typeargs) &&
    !typeparams_have_top_constraints(ast_childidx(member, 2), q->opt))
    return MEMBER_CALL_CALLABLE;

  token_id cap1 = (kind == TK_BE) ? TK_TAG :
    (bare ? TK_BOX : method_cap_for_entry(TK_FUN, other_cap, q->m->cap));

  if(member_binds_typeargs_for_cap(q, other, cap1))
    return MEMBER_CALL_CALLABLE;

  if(!bare && (kind == TK_FUN) && (other_cap == TK_BOX))
  {
    token_id cap2 = cap_box_this(cap_single(other));

    if(cap2 == TK_NONE)
      return MEMBER_CALL_CALLABLE;

    if((cap2 != cap1) && member_binds_typeargs_for_cap(q, other, cap2))
      return MEMBER_CALL_CALLABLE;
  }

  if(member_out != NULL)
    *member_out = NULL;

  return MEMBER_CALL_NONE;
}

static bool isect_has_other_callable_member_ex(const noalloc_query_t* q,
  ast_t* type, ast_t* self, bool* skipped_self, size_t* budget)
{
  if(*budget == 0)
    return true;

  (*budget)--;

  switch(ast_id(type))
  {
    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return true;

      bool found = isect_has_other_callable_member_ex(q, unfolded, self,
        skipped_self, budget);
      ast_free_unattached(unfolded);
      return found;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(isect_has_other_callable_member_ex(q, child, self, skipped_self,
          budget))
          return true;
      }

      return false;
    }

    case TK_TUPLETYPE:
      return false;

    case TK_NOMINAL:
    {
      if(!*skipped_self && type_same_tree(type, self))
      {
        *skipped_self = true;
        return false;
      }

      return isect_member_is_callable(q, type, NULL) != MEMBER_CALL_NONE;
    }

    default:
      return true;
  }
}

static bool isect_has_other_callable_member(const noalloc_query_t* q,
  ast_t* enclosing_isect, ast_t* self)
{
  bool skipped_self = false;
  size_t budget = TYPE_WALK_BUDGET;
  return isect_has_other_callable_member_ex(q, enclosing_isect, self,
    &skipped_self, &budget);
}

// Whether every callable member of `type` for `q->n->name` has a member
// capability at least as isolated as `t_cap` and a non-bare method receiver
// capability at least as restrictive as `member_cap`. Requiring both ensures
// no sibling is callable with a looser method capability (for example, `fun
// ref` or `fun box` bypassing `fun iso`/`fun trn` via auto-recovery, or `fun
// tag` bypassing `fun ref`/`fun box` on an unconsumed `iso`/`trn` receiver).
static bool isect_members_cap_at_least_ex(const noalloc_query_t* q,
  ast_t* type, token_id t_cap, token_id member_cap, size_t* budget)
{
  pony_assert(q->m->cap != TK_AT);

  if(*budget == 0)
    return false;

  (*budget)--;

  switch(ast_id(type))
  {
    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);
      bool ok = (unfolded != NULL) &&
        isect_members_cap_at_least_ex(q, unfolded, t_cap, member_cap, budget);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(!isect_members_cap_at_least_ex(q, child, t_cap, member_cap, budget))
          return false;
      }

      return true;
    }

    case TK_TUPLETYPE:
      return true;

    case TK_NOMINAL:
    {
      ast_t* member = NULL;
      member_call_t call = isect_member_is_callable(q, type, &member);

      if(call == MEMBER_CALL_NONE)
        return true;

      if(call != MEMBER_CALL_CALLABLE)
        return false;

      token_id kind = ast_id(member);
      token_id other_cap = (kind == TK_BE) ? TK_TAG : ast_id(ast_child(member));
      pony_assert(other_cap != TK_AT);

      token_id other_recv_cap = cap_single(type);

      if((other_recv_cap == TK_NONE) ||
        !is_cap_sub_cap(other_recv_cap, TK_EPHEMERAL, t_cap, TK_EPHEMERAL))
        return false;

      return is_cap_sub_cap(other_cap, TK_EPHEMERAL, member_cap, TK_EPHEMERAL);
    }

    default:
      return false;
  }
}

static bool isect_members_cap_at_least(const noalloc_query_t* q,
  ast_t* enclosing_isect, token_id t_cap, token_id member_cap)
{
  size_t budget = TYPE_WALK_BUDGET;
  return isect_members_cap_at_least_ex(q, enclosing_isect, t_cap, member_cap,
    &budget);
}

typedef enum
{
  AUTORECOVER_NO,
  AUTORECOVER_UNKNOWN,
  AUTORECOVER_YES
} autorecover_t;

// Checks whether `fun` on `receiver` passes auto-recovery checks: `EXTRACT` on
// its result and, when `check_write` is true (for `addressof`), `WRITE` on
// every parameter. Returns `AUTORECOVER_NO` if any concrete check fails,
// `AUTORECOVER_UNKNOWN` if none fail but `dep_ephem` holds and a checked type
// references a type parameter, or `AUTORECOVER_YES` otherwise.
static autorecover_t fun_autorecovers(ast_t* receiver,
  deferred_reification_t* fun, bool check_write, bool dep_ephem,
  pass_opt_t* opt)
{
  autorecover_t status = AUTORECOVER_YES;
  ast_t* result = ast_childidx(fun->ast, 4);

  if(dep_ephem && type_has_typeparamref(result))
  {
    status = AUTORECOVER_UNKNOWN;
  } else {
    ast_t* r_result = deferred_reify_for_check(fun, result, opt);
    bool ok = safe_to_autorecover(receiver, r_result, EXTRACT, false, opt);
    ast_free_unattached(r_result);

    if(!ok)
      return AUTORECOVER_NO;
  }

  if(!check_write)
    return status;

  for(ast_t* param = ast_child(ast_childidx(fun->ast, 3)); param != NULL;
    param = ast_sibling(param))
  {
    if(dep_ephem && type_has_typeparamref(ast_type(param)))
    {
      status = AUTORECOVER_UNKNOWN;
      continue;
    }

    ast_t* r_param = deferred_reify_for_check(fun, ast_type(param), opt);
    bool ok = safe_to_autorecover(receiver, r_param, WRITE, false, opt);
    ast_free_unattached(r_param);

    if(!ok)
      return AUTORECOVER_NO;
  }

  return status;
}

static bool other_cap_may_autorecover(const noalloc_query_t* q, ast_t* other,
  token_id lookup_cap, bool check_write, bool dep_ephem)
{
  deferred_reification_t* fun = lookup_default_for_cap(other, lookup_cap,
    q->n->name, q->opt);

  if(fun == NULL)
    return true;

  if(dep_ephem &&
    member_ephem_blocks_specialization(fun->ast, q->m->typeargs, q->opt))
  {
    deferred_reify_free(fun);
    return true;
  }

  member_spec_t spec = bind_and_specialize_member_fun(fun, q->m->typeargs,
    q->opt);

  if(spec != MEMBER_SPEC_OK)
  {
    deferred_reify_free(fun);
    return spec != MEMBER_SPEC_BIND_FAILED;
  }

  autorecover_t status = fun_autorecovers(q->root_type, fun, check_write,
    dep_ephem, q->opt);
  deferred_reify_free(fun);
  return status != AUTORECOVER_NO;
}

static bool isect_any_other_autorecovers_ex(const noalloc_query_t* q,
  ast_t* type, ast_t* self, bool check_write, bool* skipped_self,
  size_t* budget)
{
  if(*budget == 0)
    return true;

  (*budget)--;

  switch(ast_id(type))
  {
    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return true;

      bool found = isect_any_other_autorecovers_ex(q, unfolded, self,
        check_write, skipped_self, budget);
      ast_free_unattached(unfolded);
      return found;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(isect_any_other_autorecovers_ex(q, child, self, check_write,
          skipped_self, budget))
          return true;
      }

      return false;
    }

    case TK_TUPLETYPE:
      return false;

    case TK_NOMINAL:
    {
      if(!*skipped_self && type_same_tree(type, self))
      {
        *skipped_self = true;
        return false;
      }

      ast_t* member = NULL;
      member_call_t call = isect_member_is_callable(q, type, &member);

      if(call == MEMBER_CALL_NONE)
        return false;

      if((call != MEMBER_CALL_CALLABLE) || (ast_id(member) != TK_FUN))
        return true;

      token_id other_cap = ast_id(ast_child(member));

      if(!cap_can_recover(other_cap))
        return false;

      token_id lookup_cap = method_cap_for_entry(TK_FUN, other_cap, q->m->cap);
      bool dep_ephem = member_depends_on_ephemeral(type, q->m->typeargs);

      if(other_cap_may_autorecover(q, type, lookup_cap, check_write, dep_ephem))
        return true;

      if(other_cap == TK_BOX)
      {
        token_id t_box_cap = cap_box_this(cap_single(type));

        if((t_box_cap == TK_NONE) ||
          ((t_box_cap != lookup_cap) &&
            other_cap_may_autorecover(q, type, t_box_cap, check_write,
              dep_ephem)))
          return true;
      }

      return false;
    }

    default:
      return true;
  }
}

static bool isect_any_other_autorecovers(const noalloc_query_t* q,
  ast_t* enclosing_isect, ast_t* self, bool check_write)
{
  bool skipped_self = false;
  size_t budget = TYPE_WALK_BUDGET;
  return isect_any_other_autorecovers_ex(q, enclosing_isect, self, check_write,
    &skipped_self, &budget);
}

static bool nominal_params_guarantee_noalloc(const noalloc_query_t* q,
  deferred_reification_t* fun, deferred_reification_t* t_fun, bool has_other,
  bool dep_ephem)
{
  ast_t* param = ast_child(ast_childidx(fun->ast, 3));
  ast_t* t_param = (t_fun != NULL) ? ast_child(ast_childidx(t_fun->ast, 3)) :
    NULL;
  ast_t* arg_node = ((q->call != NULL) && (q->call->args != NULL)) ?
    ast_child(q->call->args) : NULL;

  for(size_t i = 0; i < q->m->param_count; i++)
  {
    if(dep_ephem && type_has_typeparamref(ast_type(param)))
      return false;

    ast_t* p_type = deferred_reify_for_check(fun, ast_type(param), q->opt);
    bool ok = true;

    if(has_other)
    {
      ast_t* c_param = consume_type(p_type, TK_NONE, false, NULL, q->opt);
      ast_t* t_c_param = (t_fun != NULL) ?
        param_c_type(t_fun, t_param, q->opt) : NULL;

      if((c_param == NULL) || ((t_fun != NULL) && (t_c_param == NULL)))
      {
        ok = false;
      } else if(q->call != NULL) {
        ok = isect_param_fits_call(q, arg_node, i, c_param) &&
          ((t_c_param == NULL) ||
            isect_param_fits_call(q, arg_node, i, t_c_param));
      } else {
        pony_assert(q->m->cap != TK_AT);
        ok = isect_param_fits_receiver(q, i, c_param, t_c_param);
      }

      if(c_param != p_type)
        ast_free_unattached(c_param);

      ast_free_unattached(t_c_param);
    }

    if(ok)
    {
      type_use_storage(&p_type, q->opt);
      const char* p_mangle = make_type_mangle(p_type, q->opt);

      if(!mangle_converts_without_box(q->m->params[i].type->mangle, p_mangle,
        q->opt))
        ok = false;
    }

    ast_free_unattached(p_type);

    if(!ok)
      return false;

    param = ast_sibling(param);

    if(t_param != NULL)
      t_param = ast_sibling(t_param);

    if(arg_node != NULL)
      arg_node = ast_sibling(arg_node);
  }

  return true;
}

static bool nominal_guarantees_noalloc(const noalloc_query_t* q, ast_t* type,
  ast_t* enclosing_isect)
{
  bool bare = q->m->cap == TK_AT;
  bool in_isect = enclosing_isect != NULL;
  ast_t* member = lookup_member_def((ast_t*)ast_data(type), q->n->name);

  if((member == NULL) || (ast_id(member) != TK_FUN))
    return false;

  token_id member_cap = ast_id(ast_child(member));

  if(((member_cap == TK_AT) != bare) ||
    (!bare && !is_cap_sub_cap(q->m->cap, TK_NONE, member_cap, TK_NONE)) ||
    !method_group_has_noalloc(member, q->opt->strtab))
    return false;

  bool has_other = in_isect &&
    isect_has_other_callable_member(q, enclosing_isect, type);
  bool needs_recovery = false;
  token_id t_cap = TK_NONE;

  if(in_isect && !bare)
  {
    t_cap = cap_single(type);
    token_id t_eph = ((t_cap == TK_ISO) || (t_cap == TK_TRN)) ?
      TK_EPHEMERAL : TK_NONE;

    if((t_cap == TK_NONE) ||
      !is_cap_sub_cap(t_cap, t_eph, member_cap, TK_EPHEMERAL))
      return false;

    if(has_other && !is_cap_sub_cap(t_cap, TK_NONE, member_cap, TK_EPHEMERAL))
    {
      if(!isect_members_cap_at_least(q, enclosing_isect, t_cap, member_cap))
        return false;

      needs_recovery = cap_can_recover(member_cap);
    }
  }

  token_id lookup_cap = bare ? TK_BOX :
    method_cap_for_entry(TK_FUN, member_cap, q->m->cap);
  deferred_reification_t* fun = lookup_noalloc_member_fun(q, type, lookup_cap,
    in_isect);

  if(fun == NULL)
    return false;

  // `fun` is viewed at the entry's `lookup_cap` for dispatch and mangling. For
  // `fun box` inside an intersection, also validate `t_fun` at the leaf
  // capability's `cap_box_this(t_cap)` so `this->` viewpoints and `iftype`
  // guards match the member's actual receiver capability.
  deferred_reification_t* t_fun = NULL;

  if(in_isect && !bare && (member_cap == TK_BOX))
  {
    token_id t_box_cap = cap_box_this(t_cap);
    pony_assert(t_box_cap != TK_NONE);

    if(t_box_cap != lookup_cap)
    {
      t_fun = lookup_noalloc_member_fun(q, type, t_box_cap, true);

      if(t_fun == NULL)
      {
        deferred_reify_free(fun);
        return false;
      }
    }
  }

  bool dep_ephem = has_other && member_depends_on_ephemeral(type,
    q->m->typeargs);
  bool ok = nominal_params_guarantee_noalloc(q, fun, t_fun, has_other,
    dep_ephem);

  if(ok && needs_recovery)
  {
    bool check_write = (q->call != NULL) && !q->call->is_call;
    bool self_recovers =
      (fun_autorecovers(q->root_type, fun, check_write, dep_ephem, q->opt) ==
        AUTORECOVER_YES) &&
      ((t_fun == NULL) ||
        (fun_autorecovers(q->root_type, t_fun, check_write, dep_ephem,
          q->opt) == AUTORECOVER_YES));

    if(!self_recovers &&
      isect_any_other_autorecovers(q, enclosing_isect, type, check_write))
      ok = false;
  }

  if(ok)
  {
    ast_t* result = ast_childidx(fun->ast, 4);
    ast_t* r_result = deferred_reify(fun, result, q->opt);
    const char* r_mangle = make_type_mangle(r_result, q->opt);
    ast_free_unattached(r_result);

    if(!mangle_converts_without_box(r_mangle, q->m->result->mangle, q->opt))
      ok = false;
  }

  deferred_reify_free(t_fun);
  deferred_reify_free(fun);
  return ok;
}

// Whether every object of `type` implements a `\noalloc\` member `TK_FUN`
// accepting `q->m`'s type arguments and converting parameters and result
// to/from `q->m` without boxing. Inside an intersection
// (`enclosing_isect != NULL`), a non-bare member must also be callable on its
// capability and compatible with `q->m->partial`. If `enclosing_isect` has
// another callable sibling, no sibling can bypass a non-bare member on
// capability or auto-recovery (checking result `EXTRACT`, plus parameter
// `WRITE` for forwarding `addressof`), and when `q->m->param_count > 0`, the
// call's arguments or checked parameter types (when `q->call != NULL`) or
// `q->root_type`'s callable signatures (for a non-bare own method) must fit
// each parameter of the `\noalloc\` member.
static bool members_guarantee_noalloc_ex(const noalloc_query_t* q, ast_t* type,
  ast_t* enclosing_isect, size_t* budget)
{
  if(*budget == 0)
    return false;

  (*budget)--;

  switch(ast_id(type))
  {
    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);
      bool ok = (unfolded != NULL) &&
        members_guarantee_noalloc_ex(q, unfolded, enclosing_isect, budget);
      ast_free_unattached(unfolded);
      return ok;
    }

    case TK_UNIONTYPE:
    {
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(!members_guarantee_noalloc_ex(q, child, enclosing_isect, budget))
          return false;
      }

      return true;
    }

    case TK_ISECTTYPE:
    {
      ast_t* next_isect = (enclosing_isect != NULL) ? enclosing_isect : type;

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(members_guarantee_noalloc_ex(q, child, next_isect, budget))
          return true;
      }

      return false;
    }

    case TK_NOMINAL:
      return nominal_guarantees_noalloc(q, type, enclosing_isect);

    default:
      return false;
  }
}

static bool members_guarantee_noalloc(reach_type_t* t, reach_method_t* m,
  reach_method_name_t* n, const noalloc_call_site_t* call, pass_opt_t* opt)
{
  noalloc_query_t q = {t->ast_cap, m, n, call, opt};
  size_t budget = TYPE_WALK_BUDGET;
  return members_guarantee_noalloc_ex(&q, t->ast_cap, NULL, &budget);
}

static void check_typeargs_limit(reach_t* r, ast_t* fun_ast, ast_t* typeargs,
  pass_opt_t* opt)
{
  if(typeargs == NULL)
    return;

  // Check size before depth: the size walk is O(limit) on any input, and a
  // branching argument that trips it would make the depth walk exponential,
  // so short-circuiting on size keeps the depth walk bounded.
  if(reach_type_too_big(typeargs))
    report_type_size_exceeded(r, fun_ast, opt);
  else if(reach_siblings_max_depth(ast_child(typeargs)) >
    REACH_TYPE_DEPTH_LIMIT)
    report_type_depth_exceeded(r, fun_ast, opt);
}

static reach_method_t* add_rmethod(reach_t* r, reach_type_t* t,
  reach_method_name_t* n, token_id cap, ast_t* typeargs, pass_opt_t* opt,
  bool internal)
{
  cap = method_entry_cap(n, cap);
  const char* name = genname_fun(cap, n->name, typeargs, opt->strtab);
  reach_method_t* m = reach_rmethod(n, name);

  if(m != NULL)
    return m;

  m = POOL_ALLOC(reach_method_t);
  memset(m, 0, sizeof(reach_method_t));
  m->name = name;
  m->cap = cap;
  m->vtable_index = (uint32_t)-1;
  m->c_callback_index = UINT32_MAX;
  m->void_callback_index = UINT32_MAX;
  m->internal = internal;
  m->intrinsic = internal;

  deferred_reification_t* fun = NULL;

  if(!internal && can_lack_method(t))
  {
    bool bare = cap == TK_AT;
    bool specialize = t->underlying != TK_UNIONTYPE;
    callable_t* list = NULL;

    m->conflict = lookup_mixes_kinds(t->ast, n->name);
    // Keep as an anchor in r_methods only so no arbitrary member's signature
    // or `iftype` guard leaks into r_mangled or concrete subtypes.
    m->bare_isect_anchor = bare && has_isect(t->ast) && !m->conflict;

    // The method that lookup gives for a union is a supertype of the other
    // members' methods, or has them in `others`. callable_methods combines
    // those. For a bare method on a type with an intersection, any matching
    // member supplies the anchor's name and type arguments.
    if(bare || !has_isect(t->ast))
    {
      fun = lookup_for_cap_ex(t->ast, cap, n->name, m->bare_isect_anchor, opt);

      if((fun != NULL) &&
        (((ast_id(ast_child(fun->ast)) == TK_AT) != bare) ||
        ((fun->others != NULL) && (t->underlying == TK_UNIONTYPE)) ||
        !takes_typearg_count(fun, typeargs)))
      {
        deferred_reify_free(fun);
        fun = NULL;
      }
    }

    if(fun == NULL)
      list = callable_methods(t->ast, t->ast, cap, n->name, typeargs,
        specialize && !m->bare_isect_anchor, opt);

    // When no method of this kind can take the call's type arguments, the call
    // uses a bare method instead of an ordinary one, or the reverse.
    if((fun == NULL) && (list == NULL) && m->conflict)
      list = callable_methods(t->ast, t->ast, bare ? TK_BOX : TK_AT, n->name,
        typeargs, specialize, opt);

    if(list != NULL)
    {
      m->fun = list->fun;
      m->typeargs = m->fun->method_typeargs;

      if(!m->bare_isect_anchor)
      {
        if(bare && !list->combined)
        {
          set_method_types(r, t, m, opt);

          // m->fun can be ordinary, but then no object has m.
          m->partial = false;
        } else {
          set_combined_types(r, m, list, opt);
        }
      }

      list->fun = NULL;
      callables_free(list);
    }
  }

  if(!internal && (m->fun == NULL))
  {
    if((fun == NULL) && !m->bare_isect_anchor)
      fun = lookup_for_cap(t->ast, cap, n->name, opt);

    if((fun == NULL) && can_lack_method(t))
    {
      POOL_FREE(reach_method_t, m);
      return NULL;
    }

    pony_assert(fun != NULL);

    // A member of an intersection can take another number of type arguments
    // than the member that a call uses.
    if(!takes_typearg_count(fun, typeargs))
    {
      deferred_reify_free(fun);
      POOL_FREE(reach_method_t, m);
      return NULL;
    }

    if(typeargs != NULL)
    {
      deferred_reify_add_method_typeparams(fun, ast_childidx(fun->ast, 2),
        typeargs, opt);
      m->typeargs = fun->method_typeargs;
    }

    // A union keeps the method signature lookup gave it. Each member's reach
    // method selects its own specialization, whose signature satisfies that
    // one, and a call through the union forwards to it. A bare intersection
    // anchor is never called directly, so skip specialization here.
    if((t->underlying != TK_UNIONTYPE) && !m->bare_isect_anchor)
    {
      bool specialized = use_specialization(fun, opt);
      m->typeargs = fun->method_typeargs;

      // In a concrete type, only a specialization with AST_FLAG_CANT_RUN
      // can lack a body. Only a type argument that isn't concrete, or one such
      // as C iso^ (ponylang/ponyc#1931), selects one with
      // AST_FLAG_COVERED_SHARED. Nothing should select one with
      // AST_FLAG_NEVER_HOLDS.
      bool concrete = (t->underlying == TK_PRIMITIVE) ||
        (t->underlying == TK_STRUCT) || (t->underlying == TK_CLASS) ||
        (t->underlying == TK_ACTOR);

      if(specialized && concrete &&
        ast_checkflag(fun->ast, AST_FLAG_CANT_RUN) &&
        (ast_id(ast_childidx(fun->ast, 7)) == TK_NONE) &&
        (errors_get_count(opt->check.errors) == 0))
      {
        ast_error(opt->check.errors, fun->ast,
          "the type arguments of %s select this specialization of '%s', but "
          "its provides list gives this specialization no body, or more than "
          "one", ast_print_type(t->ast, opt->strtab), n->name);
        ast_t* def = (ast_t*)ast_data(t->ast);
        ast_error_continue(opt->check.errors, def,
          "giving %s its own '%s' with the guard of that specialization "
          "resolves this", ast_name(ast_child(def)), n->name);
      }
    }

    m->fun = fun;

    if(!m->bare_isect_anchor)
    {
      if(!uses_member_noalloc(t))
        m->noalloc = (!is_abstract(t) || (ast_id(fun->ast) == TK_FUN)) &&
          ast_has_annotation(fun->ast, "noalloc", opt->strtab);

      set_method_types(r, t, m, opt);
    }
  }

  if(m->bare_isect_anchor)
  {
    reach_methods_put(&n->r_methods, m);
    check_typeargs_limit(r, m->fun->ast, typeargs, opt);
    return m;
  }

  if(!internal && uses_member_noalloc(t))
    m->noalloc = !m->conflict &&
      members_guarantee_noalloc(t, m, n, NULL, opt);

  make_mangled_name(m, opt);
  m->full_name = genname_method(t->name, m->mangled_name, opt->strtab);

  // An abstract member can already hold a forwarding entry from an intersection
  // (added by `add_rmethod_to_subtype`) that `t`'s own method replaces.
  reach_methods_put(&n->r_methods, m);
  reach_method_t* prev = reach_mangled_put(&n->r_mangled, m);

  if(prev != NULL)
  {
    pony_assert(prev->forwarding && (prev->combined_result == NULL));
    m->address_taken = m->address_taken || prev->address_taken;
    m->needs_c_callback = m->needs_c_callback || prev->needs_c_callback;
    reach_mangled_free(prev);
  }

  if(!internal)
  {
    // Bound worklist recursion: a generic method that instantiates itself with
    // an ever-larger type argument (the issue #1544 shape) grows the worklist
    // without bound. m is fully built and in the tables, so callers that link
    // it (e.g. reachable_method's subordinate chaining) stay valid; we just
    // refuse to trace its body or propagate it to subtypes, which is what would
    // queue the next, larger instantiation. We also bail if the flag was set
    // while building m's own types (set_method_types above add_type's the param
    // and result types, which can trip the limit on a result/param that is
    // itself the ever-growing generic).
    check_typeargs_limit(r, m->fun->ast, typeargs, opt);

    if(r->limit_exceeded)
      return m;

    // Put on a stack of reachable methods to trace. The body of an abstract
    // type's method is never generated, so leave out one that isn't valid for
    // the type arguments. For a conflicting bare method of an intersection,
    // that can be the body of a member's method that no call uses.
    if(!is_abstract(t) ||
      (!needs_concrete_typearg(ast_childidx(m->fun->ast, 2), m->typeargs,
        opt) &&
      ((cap != TK_AT) || !has_isect(t->ast) || meets_constraints(m, opt))))
      r->method_stack = reach_method_stack_push(r->method_stack, m);

    // Add the method to any subtypes.
    add_rmethod_to_subtypes(r, t, n, m, opt);

    // A message for a behavior of t can go to an actor of another reach type
    // that is the same type, whose dispatch function has to handle it.
    if(n->id == TK_BE)
    {
      for(reach_type_t* s = t->next_same; s != t; s = s->next_same)
        add_rmethod_to_subtype(r, s, n, m, false, true, opt);
    }
  }

  return m;
}

static void add_methods_to_type(reach_t* r, reach_type_t* from,
  reach_type_t* to, pass_opt_t* opt)
{
  // The loop can add only internal methods to from, and it skips those.
  size_t count;
  reach_method_name_t** names = method_names_in(&from->methods, &count);

  for(size_t i = 0; i < count; i++)
  {
    reach_method_name_t* n = names[i];
    size_t j = HASHMAP_BEGIN;
    reach_method_t* m;
    size_t size = reach_mangled_size(&n->r_mangled);

    while((m = reach_mangled_next(&n->r_mangled, &j)) != NULL)
    {
      if(!m->internal)
      {
        add_rmethod_to_subtype(r, to, n, m,
          member_rejects_typeargs(from, n, m, opt), true, opt);
      }
    }

    pony_assert(reach_mangled_size(&n->r_mangled) == size);
  }

  free_items(names, count);
}

// Adds the reached behaviors of `from` to `to`, an actor that is the same type.
static void add_behaviors_to_same_type(reach_t* r, reach_type_t* from,
  reach_type_t* to, pass_opt_t* opt)
{
  size_t count;
  reach_method_name_t** names = method_names_in(&from->methods, &count);

  for(size_t i = 0; i < count; i++)
  {
    reach_method_name_t* n = names[i];

    if(n->id != TK_BE)
      continue;

    // Adding a behavior to `to` can add it to `from` with the parameter types
    // that `to` has for it.
    size_t m_count = reach_mangled_size(&n->r_mangled);
    size_t size = m_count * sizeof(reach_method_t*);
    reach_method_t** methods = (reach_method_t**)ponyint_pool_alloc_size(size);
    size_t j = HASHMAP_BEGIN;

    for(size_t k = 0; k < m_count; k++)
      methods[k] = reach_mangled_next(&n->r_mangled, &j);

    for(size_t k = 0; k < m_count; k++)
    {
      add_rmethod_to_subtype(r, to, n, methods[k],
        member_rejects_typeargs(from, n, methods[k], opt), true, opt);
    }

    ponyint_pool_free_size(size, methods);
  }

  free_items(names, count);
}

static void add_internal(reach_t* r, reach_type_t* t, const char* name,
  pass_opt_t* opt)
{
  name = stringtab(opt->strtab, name);
  reach_method_name_t* n = add_method_name(t, name, true, opt);
  add_rmethod(r, t, n, TK_BOX, NULL, opt, true);
}

// Precondition: t->underlying is set. A kind with no bucket (nominal STRUCT)
// falls through to no bucket. The default asserts catch a new kind added
// without a case here.
static void reach_index_type(reach_t* r, reach_type_t* t)
{
  switch(ast_id(t->ast))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      reach_type_cache_put(&r->traits, t);
      return;

    case TK_TUPLETYPE:
      reach_type_cache_put(&r->concretes, t);
      return;

    case TK_NOMINAL:
      break;

    default:
      pony_assert(0);
      return;
  }

  switch(t->underlying)
  {
    case TK_PRIMITIVE:
    case TK_CLASS:
    case TK_ACTOR:
      reach_type_cache_put(&r->concretes, t);
      return;

    case TK_INTERFACE:
    case TK_TRAIT:
      reach_type_cache_put(&r->traits, t);
      return;

    case TK_STRUCT:
      // Intentionally unbucketed.
      return;

    default:
      pony_assert(0);
      return;
  }
}

static bool has_all_method_names(ast_t* sub_def, ast_t* super_def)
{
  ast_t* super_members = ast_childidx(super_def, 4);
  ast_t* member = ast_child(super_members);

  while(member != NULL)
  {
    ast_t* m = member;

    if(ast_id(m) == TK_METHODGROUP)
      m = ast_child(m);

    ast_t* id = ast_childidx(m, 1);

    if(ast_get(sub_def, ast_name(id)) == NULL)
      return false;

    member = ast_sibling(member);
  }

  return true;
}

typedef struct reach_pending_pair_t
{
  reach_type_t* concrete;
  reach_type_t* abstract;

  // Only the recursion-divergence guard stopped the check of their ASTs.
  bool stopped;

  // Whether that check, or the one of is_subtype_for_calls, has no answer.
  bool undecided;
  bool calls_undecided;

  // The result of is_subtype_for_calls.
  bool calls;
} reach_pending_pair_t;

bool reach_has_subtype(reach_type_t* abstract, reach_type_t* concrete)
{
  size_t index = HASHMAP_UNKNOWN;
  return reach_type_cache_get(&abstract->subtypes, concrete, &index) != NULL;
}

bool reach_matches(reach_type_t* abstract, reach_type_t* concrete)
{
  size_t index = HASHMAP_UNKNOWN;
  return reach_type_cache_get(&concrete->match_supertypes, abstract,
    &index) != NULL;
}

// How an abstract type is a supertype of a concrete one. Each kind includes the
// ones before it.
typedef enum
{
  EDGE_NONE,
  // For calls and traces, and not for a match (match_supertypes in reach.h).
  EDGE_CALLS,
  // Also for a match.
  EDGE_MATCH
} edge_kind_t;

static edge_kind_t edge_kind(reach_type_t* abstract, reach_type_t* concrete)
{
  if(!reach_has_subtype(abstract, concrete))
    return EDGE_NONE;

  return reach_matches(abstract, concrete) ? EDGE_MATCH : EDGE_CALLS;
}

static void add_subtype_edge(reach_t* r, reach_type_t* abstract,
  reach_type_t* concrete, edge_kind_t kind, pass_opt_t* opt)
{
  reach_type_cache_put(&abstract->subtypes, concrete);
  reach_type_cache_put(&concrete->subtypes, abstract);

  if(kind == EDGE_MATCH)
    reach_type_cache_put(&concrete->match_supertypes, abstract);

  add_methods_to_type(r, abstract, concrete, opt);

  if(concrete->underlying == TK_TUPLETYPE)
    add_internal(r, abstract, "__is", opt);

  if(concrete->can_be_boxed)
    add_internal(r, abstract, "__digestof", opt);

  // A match can take an object of another reach type that is the same type as
  // `concrete`, and `concrete` can be used as `abstract`. The type checker can
  // accept one and not the other when its recursion-divergence guard stops it.
  for(reach_type_t* s = concrete->next_same; s != concrete; s = s->next_same)
  {
    if(edge_kind(abstract, s) < kind)
      add_subtype_edge(r, abstract, s, kind, opt);
  }
}

static bool is_concrete_def(void* data)
{
  switch(ast_id((ast_t*)data))
  {
    case TK_CLASS:
    case TK_ACTOR:
    case TK_PRIMITIVE:
    case TK_STRUCT: return true;
    default: return false;
  }
}

// How many type aliases subtype_apart unfolds inside each other. A recursive alias
// has no end.
#define APART_MAX_UNFOLDS 4

static bool subtype_apart(ast_t* sub, ast_t* super, bool caps,
  size_t unfolds);

// An iso! or a trn! is the same in all forms, and never a subtype of an iso or
// a trn.
static bool cap_apart(ast_t* sub, ast_t* super)
{
  token_id sub_cap = type_cap(sub);
  token_id super_cap = type_cap(super);

  return (type_eph(sub) == TK_ALIASED) && (type_eph(super) != TK_ALIASED) &&
    ((sub_cap == TK_ISO) || (sub_cap == TK_TRN)) &&
    ((super_cap == TK_ISO) || (super_cap == TK_TRN));
}

// Whether two nominal types with the same definition have a type argument that
// can't be the same type in any form.
static bool type_args_apart(ast_t* a, ast_t* b, size_t unfolds)
{
  ast_t* a_arg = ast_child(ast_childidx(a, 2));
  ast_t* b_arg = ast_child(ast_childidx(b, 2));

  for(; (a_arg != NULL) && (b_arg != NULL);
    a_arg = ast_sibling(a_arg), b_arg = ast_sibling(b_arg))
  {
    if(subtype_apart(a_arg, b_arg, true, unfolds))
      return true;

    // If both are nominal types with one definition, the first call has
    // compared their type arguments.
    bool same_def = (ast_id(a_arg) == TK_NOMINAL) &&
      (ast_id(b_arg) == TK_NOMINAL) && (ast_data(a_arg) == ast_data(b_arg));

    if(same_def ? cap_apart(b_arg, a_arg) && is_concrete_def(ast_data(a_arg)) :
      subtype_apart(b_arg, a_arg, true, unfolds))
      return true;
  }

  return false;
}

// Whether `sub` can't be a subtype of `super` in any form. This looks only at
// definitions, and with `caps`, at an iso! or a trn!. False says nothing. Reach
// compares each pair of its types, and this makes the full check unnecessary
// for most of them. It also decides some recursive aliases whose forms can't
// all be listed.
static bool subtype_apart(ast_t* sub, ast_t* super, bool caps, size_t unfolds)
{
  bool unfold_sub = ast_id(sub) == TK_TYPEALIASREF;

  if(unfold_sub || (ast_id(super) == TK_TYPEALIASREF))
  {
    ast_t* unfolded = (unfolds == 0) ? NULL :
      typealias_unfold(unfold_sub ? sub : super);

    if(unfolded == NULL)
      return false;

    bool apart = subtype_apart(unfold_sub ? unfolded : sub,
      unfold_sub ? super : unfolded, caps, unfolds - 1);
    ast_free_unattached(unfolded);
    return apart;
  }

  if(ast_id(sub) == TK_UNIONTYPE)
  {
    for(ast_t* m = ast_child(sub); m != NULL; m = ast_sibling(m))
    {
      if(subtype_apart(m, super, caps, unfolds))
        return true;
    }

    return false;
  }

  if(ast_id(sub) != TK_NOMINAL)
    return false;

  if(ast_id(super) == TK_UNIONTYPE)
  {
    for(ast_t* m = ast_child(super); m != NULL; m = ast_sibling(m))
    {
      if(!subtype_apart(sub, m, caps, unfolds))
        return false;
    }

    return true;
  }

  if((ast_id(super) != TK_NOMINAL) || !is_concrete_def(ast_data(super)))
    return false;

  return (ast_data(sub) != ast_data(super)) ||
    (caps && cap_apart(sub, super)) || type_args_apart(sub, super, unfolds);
}

// Whether some form of `sub` is a subtype of some form of `super`, ignoring
// their own capabilities (see typeforms.h). Returns false for types that have
// no other form, without a check. If the result is false because a check has no
// answer, `*undecided` is set to true.
static bool is_subtype_in_any_form(ast_t* sub, ast_t* super, bool* undecided,
  pass_opt_t* opt)
{
  if(subtype_apart(sub, super, false, APART_MAX_UNFOLDS) ||
    (!has_type_forms(sub) && !has_type_forms(super)))
    return false;

  overlap_t r = overlap_any_form_sub(sub, super, opt);

  if(r == OVERLAP_INDETERMINATE)
    *undecided = true;

  return r == OVERLAP_MAYBE;
}

// Whether a type with the reach type `sub` is a subtype of one with the reach
// type `super` in some form, as is_subtype_in_any_form checks it. Each reach
// type stands for all types that differ only in a ^ inside them, such as
// G[String iso] and G[String iso^]. A trait can be a supertype of only one of
// those, and the program can use that one after reach checks the ASTs of the
// two reach types.
static bool is_subtype_for_calls(reach_type_t* sub, reach_type_t* super,
  bool* undecided, pass_opt_t* opt)
{
  return is_subtype_in_any_form(sub->ast, super->ast, undecided, opt);
}

// Whether a type that the program uses with the reach type `sub` is a subtype
// of one that it uses with the reach type `super`. They share a descriptor with
// the others of the same reach type, so the answer is for all of them. If the
// result is false because a check has no answer, `*undecided` is set to true.
static bool is_subtype_as_used(reach_type_t* sub, reach_type_t* super,
  bool* undecided, pass_opt_t* opt)
{
  reach_spelling_t sub_first = {sub->ast, NULL, sub->spellings};
  reach_spelling_t super_first = {super->ast, NULL, super->spellings};
  bool any_undecided = false;

  for(reach_spelling_t* a = &sub_first; a != NULL; a = a->next)
  {
    for(reach_spelling_t* b = &super_first; b != NULL; b = b->next)
    {
      bool this_undecided = false;

      if(is_subtype_noting_guard(a->ast, b->ast, &this_undecided, opt))
        return true;

      any_undecided = any_undecided || this_undecided;
    }
  }

  *undecided = any_undecided;
  return false;
}

static void add_pending_pair(reach_t* r, reach_pending_pair_t pair)
{
  if(r->pending_count == r->pending_size)
  {
    size_t old_size = r->pending_size * sizeof(reach_pending_pair_t);
    size_t new_count = (r->pending_size == 0) ? 8 : (r->pending_size * 2);
    size_t new_size = new_count * sizeof(reach_pending_pair_t);
    r->pending = (reach_pending_pair_t*)ponyint_pool_realloc_size(old_size,
      new_size, r->pending);
    r->pending_size = new_count;
  }

  r->pending[r->pending_count++] = pair;
}

// Two kinds of pairs go on r->pending, for reach_finish. A pair whose check has
// no answer is retried via provides-list transitivity. A match uses the result
// only if the check stopped solely due to the recursion-divergence guard (never
// a non-monotone boundary, an indeterminate iftype guard, or two guarded
// methods that ponyc can't tell apart). If the pair still has no answer, it's
// an error when the program uses both types. A pair that is a subtype only for
// calls has to wait: its methods can name types that the rest of the program
// names with another ^, and the program can use the types that match later. A
// struct is never a subtype of an abstract type, even one it lists after `is`,
// so its pairs don't go there.
static void check_subtype_edge(reach_t* r, reach_type_t* abstract,
  reach_type_t* concrete, pass_opt_t* opt)
{
  reach_pending_pair_t pair = {concrete, abstract, false, false, false, false};
  bool expansive = false;
  bool other = false;

  if(is_subtype_noting_stops(concrete->ast, abstract->ast, &expansive, &other,
    opt))
  {
    add_subtype_edge(r, abstract, concrete, EDGE_MATCH, opt);
    return;
  }

  if(concrete->underlying == TK_STRUCT)
    return;

  bool used_undecided = false;
  pair.stopped = expansive && !other;
  pair.undecided = expansive || other;

  if(is_subtype_as_used(concrete, abstract, &used_undecided, opt))
  {
    add_subtype_edge(r, abstract, concrete, EDGE_MATCH, opt);
  } else {
    pair.undecided = pair.undecided || used_undecided;
    pair.calls = is_subtype_for_calls(concrete, abstract, &pair.calls_undecided,
      opt);
  }

  if(!pair.undecided && !pair.calls && !pair.calls_undecided)
    return;

  add_pending_pair(r, pair);
}

static void add_types_to_trait(reach_t* r, reach_type_t* t,
  pass_opt_t* opt)
{
  size_t i;
  reach_type_t* t2;

  bool nominal_interface = false;
  ast_t* t_def = NULL;
  bool interface = false;
  switch(ast_id(t->ast))
  {
    case TK_NOMINAL:
    {
      t_def = (ast_t*)ast_data(t->ast);
      nominal_interface = ast_id(t_def) == TK_INTERFACE;
      interface = nominal_interface;
      break;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      interface = true;
      break;

    default: {}
  }

#ifdef USE_REACH_INSTRUMENT
  reach_ct_add_types_to_trait_calls++;
  reach_ct_scan_batches++;
  reach_ct_scan_candidates += reach_type_cache_size(&r->concretes);
  if(interface)
    reach_ct_scan_candidates += reach_type_cache_size(&r->traits);
#endif

  // This loop can't add to r->concretes: t is new, so it has only internal
  // methods, and add_methods_to_type skips those.
  size_t size = reach_type_cache_size(&r->concretes);
  i = HASHMAP_BEGIN;
  while((t2 = reach_type_cache_next(&r->concretes, &i)) != NULL)
  {
    switch(ast_id(t2->ast))
    {
      case TK_NOMINAL:
      {
        if(nominal_interface)
        {
          ast_t* t2_def = (ast_t*)ast_data(t2->ast);
          if(!has_all_method_names(t2_def, t_def))
            break;
        }

#ifdef USE_REACH_INSTRUMENT
        reach_ct_subtype_check_calls++;
#endif
        check_subtype_edge(r, t, t2, opt);
        break;
      }

      case TK_TUPLETYPE:
#ifdef USE_REACH_INSTRUMENT
        reach_ct_subtype_check_calls++;
#endif
        check_subtype_edge(r, t, t2, opt);
        break;

      default:
        pony_assert(0);
    }
  }

  pony_assert(reach_type_cache_size(&r->concretes) == size);

  if(!interface)
    return;

  // TK_TRAIT candidates pass through the def2 == TK_INTERFACE guard as a
  // no-op. Without the guard, is_eqtype would run on TRAIT candidates.
  i = HASHMAP_BEGIN;
  while((t2 = reach_type_cache_next(&r->traits, &i)) != NULL)
  {
    switch(ast_id(t2->ast))
    {
      case TK_NOMINAL:
      {
        ast_t* def2 = (ast_t*)ast_data(t2->ast);

        if(ast_id(def2) == TK_INTERFACE)
        {
#ifdef USE_REACH_INSTRUMENT
          reach_ct_subtype_check_calls++;
#endif
          // Use the same typeid.
          if(is_eqtype_short(t->ast, t2->ast, opt))
            t->type_id = t2->type_id;
        }
        break;
      }

      case TK_UNIONTYPE:
      case TK_ISECTTYPE:
#ifdef USE_REACH_INSTRUMENT
        reach_ct_subtype_check_calls++;
#endif
        // Use the same typeid.
        if(is_eqtype_short(t->ast, t2->ast, opt))
          t->type_id = t2->type_id;
        break;

      default:
        pony_assert(0);
    }
  }
}

static void add_traits_to_type(reach_t* r, reach_type_t* t,
  pass_opt_t* opt)
{
  bool t_is_nominal = ast_id(t->ast) == TK_NOMINAL;
  ast_t* t_def = t_is_nominal ? (ast_t*)ast_data(t->ast) : NULL;

#ifdef USE_REACH_INSTRUMENT
  reach_ct_add_traits_to_type_calls++;
  reach_ct_scan_batches++;
  reach_ct_scan_candidates += reach_type_cache_size(&r->traits);
#endif

  // add_types_to_trait compares t with each trait that this loop adds to
  // r->traits.
  size_t count;
  reach_type_t** traits = types_in(&r->traits, &count);

  for(size_t i = 0; i < count; i++)
  {
    reach_type_t* t2 = traits[i];

    if(t_is_nominal && (ast_id(t2->ast) == TK_NOMINAL))
    {
      ast_t* t2_def = (ast_t*)ast_data(t2->ast);
      if(ast_id(t2_def) == TK_INTERFACE)
      {
        if(!has_all_method_names(t_def, t2_def))
          continue;
      }
    }

#ifdef USE_REACH_INSTRUMENT
    reach_ct_subtype_check_calls++;
#endif
    check_subtype_edge(r, t2, t, opt);
  }

  free_items(traits, count);
}

static void add_special(reach_t* r, reach_type_t* t, ast_t* type,
  const char* special, pass_opt_t* opt)
{
  special = stringtab(opt->strtab, special);
  // Pass from=NULL so that lookup skips its private-access checks. Reachability
  // must not enforce access control.
  deferred_reification_t* find = lookup_try(opt, NULL, type, special, false);

  if(find != NULL)
  {
    switch(ast_id(find->ast))
    {
      case TK_NEW:
      case TK_FUN:
      case TK_BE:
      {
        // This isn't a use of the type. Something else in the program has to
        // create the value that the runtime calls the method on, and
        // genprim_reachable_init reaches these methods of a primitive.
        bool used = t->used;

        // t->ast is a ref. The runtime calls these methods of a primitive on a
        // val.
        ast_t* receiver = (t->underlying == TK_PRIMITIVE) ?
          replace_cap_and_ephemeral(t->ast, TK_VAL, TK_NONE) : t->ast;

        reachable_method(r, NULL, receiver, special, NULL, opt);

        if(receiver != t->ast)
          ast_free_unattached(receiver);

        t->used = used;
        break;
      }

      default: {}
    }

    deferred_reify_free(find);
  }
}

static bool embed_has_finaliser(ast_t* ast, const char* str_final)
{
  ast_t* def = typealias_nominal_def(ast);
  pony_assert(def != NULL);

  if(ast_get(def, str_final) != NULL)
    return true;

  ast_t* members = ast_childidx(def, 4);
  ast_t* member = ast_child(members);

  while(member != NULL)
  {
    if((ast_id(member) == TK_EMBED) &&
      embed_has_finaliser(ast_type(member), str_final))
      return true;

    member = ast_sibling(member);
  }

  return false;
}

static void add_fields(reach_t* r, reach_type_t* t, pass_opt_t* opt)
{
  ast_t* def = (ast_t*)ast_data(t->ast);
  ast_t* typeargs = ast_childidx(t->ast, 2);
  ast_t* typeparams = ast_childidx(def, 1);
  ast_t* members = ast_childidx(def, 4);
  ast_t* member = ast_child(members);

  while(member != NULL)
  {
    switch(ast_id(member))
    {
      case TK_FVAR:
      case TK_FLET:
      case TK_EMBED:
      {
        t->field_count++;
        break;
      }

      default: {}
    }

    member = ast_sibling(member);
  }

  if(t->field_count == 0)
    return;

  t->fields = (reach_field_t*)ponyint_pool_alloc_size(
    t->field_count * sizeof(reach_field_t));
  member = ast_child(members);
  size_t index = 0;

  const char* str_final = stringtab(opt->strtab, "_final");
  bool has_finaliser = ast_get(def, str_final) != NULL;
  bool needs_finaliser = false;

  while(member != NULL)
  {
    switch(ast_id(member))
    {
      case TK_FVAR:
      case TK_FLET:
      case TK_EMBED:
      {
        deferred_reification_t* member_lookup = lookup(opt, NULL, t->ast,
          ast_name(ast_child(member)));
        pony_assert(member_lookup != NULL);

        ast_t* r_member = deferred_reify(member_lookup, member_lookup->ast,
          opt);
        deferred_reify_free(member_lookup);

        ast_t* name = ast_pop(r_member);
        ast_t* type = ast_pop(r_member);
        ast_add(r_member, name);
        ast_set_scope(type, member);

        bool embed = t->fields[index].embed = ast_id(member) == TK_EMBED;
        t->fields[index].ast = reify(ast_type(member), typeparams, typeargs,
          opt, true);
        type_use_storage(&t->fields[index].ast, opt);
        ast_setpos(t->fields[index].ast, NULL, ast_line(name), ast_pos(name));
        t->fields[index].type = add_unused_type(r, type, opt);

        if(embed && !has_finaliser && !needs_finaliser)
          needs_finaliser = embed_has_finaliser(type, str_final);

        ast_free_unattached(r_member);

        index++;
        break;
      }

      default: {}
    }

    member = ast_sibling(member);
  }

  if(!has_finaliser && needs_finaliser)
  {
    reach_method_name_t* n = add_method_name(t, stringtab(opt->strtab, "_final"), true, opt);
    add_rmethod(r, t, n, TK_BOX, NULL, opt, true);
  }
}

// Type IDs are assigned as:
// - Object type IDs:  1, 3, 5, 7, 9, ...
// - Numeric type IDs: 0, 4, 8, 12, 16, ...
// - Tuple type IDs:   2, 6, 10, 14, 18, ...
// This allows to quickly check whether a type is unboxed or not.
// Trait IDs use their own incremental numbering.

static uint32_t get_new_trait_id(reach_t* r)
{
  return r->trait_type_count++;
}

static uint32_t get_new_object_id(reach_t* r)
{
  r->total_type_count++;
  return (r->object_type_count++ * 2) + 1;
}

static uint32_t get_new_numeric_id(reach_t* r)
{
  r->total_type_count++;
  return r->numeric_type_count++ * 4;
}

static uint32_t get_new_tuple_id(reach_t* r)
{
  r->total_type_count++;
  return (r->tuple_type_count++ * 4) + 2;
}

typedef struct primitive_mangle_t
{
  const char* name;
  const char* mangle;
} primitive_mangle_t;

// A mangle here must be one character. It can't be '_', 'T', a digit or a
// character from trace_kind_append. make_mangled_name says why.
//
// INVARIANT: no type mangle may end in 'p' or 'v'. make_mangled_name ends the
// representation name of a partial method with "_p", and that of a bare method
// that returns a value with "_v". A type mangle that ends in 'p' would let a
// non-partial method share a vtable slot with a partial one, and the caller
// would use the wrong return type. One that ends in 'v' would let a bare
// method that returns void share a slot with one that returns a value, and the
// caller would read a result that nobody set. See the collision-free note in
// make_mangled_name.
static const primitive_mangle_t primitive_mangles[] =
{
  {"I8", "c"},
  {"I16", "s"},
  {"I32", "i"},
  {"I64", "w"},
  {"I128", "q"},
  {"ILong", "l"},
  {"ISize", "z"},
  {"U8", "C"},
  {"U16", "S"},
  {"U32", "I"},
  {"U64", "W"},
  {"U128", "Q"},
  {"ULong", "L"},
  {"USize", "Z"},
  {"F32", "f"},
  {"F64", "d"},
  {"Bool", "b"},
  {NULL, NULL}
};

static const char* nominal_mangle(ast_t* type)
{
  ast_t* def = (ast_t*)ast_data(type);

  if(ast_id(def) != TK_PRIMITIVE)
    return "o";

  AST_GET_CHILDREN(type, pkg, id);

  if(strcmp(ast_name(pkg), "$0"))
    return "o";

  const char* name = ast_name(id);

  for(const primitive_mangle_t* p = primitive_mangles; p->name != NULL; p++)
  {
    if(!strcmp(name, p->name))
      return p->mangle;
  }

  return "o";
}

static void type_mangle_append(printbuf_t* buf, ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
      printbuf(buf, "%s", nominal_mangle(type));
      return;

    case TK_TUPLETYPE:
    {
      printbuf(buf, "%dT", (uint32_t)ast_childcount(type));

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
        type_mangle_append(buf, child);

      return;
    }

    case TK_TYPEALIASREF:
    {
      // This terminates for the reason given in trace_kind_append.
      ast_t* unfolded = typealias_unfold(type);
      pony_assert(unfolded != NULL);

      type_mangle_append(buf, unfolded);
      ast_free_unattached(unfolded);
      return;
    }

    default:
      printbuf(buf, "o");
      return;
  }
}

// The part of a method's mangled name that stands for a parameter or result
// type: "o" for a pointer, a letter for each number type and Bool, and for a
// tuple its element count and a 'T', followed by the mangles of its elements.
//
// This must use only the AST, not the mangle of another reach type. That type
// would have to be added first, and adding it can add methods that use this
// type. make_mangled_name puts this type's mangle in the names of those
// methods. A number type's own methods can use it too. So the mangle must be
// set before reach adds any other type or any method.
static const char* make_type_mangle(ast_t* type, pass_opt_t* opt)
{
  printbuf_t* buf = printbuf_new();
  type_mangle_append(buf, type);

  const char* mangle = stringtab(opt->strtab, buf->m);
  printbuf_free(buf);
  return mangle;
}

// Removes the unions that type_use_storage recorded for the tuples in `type`.
// Types with one name share a reach type, and the unions can differ.
static void drop_stored_unions(ast_t* type)
{
  if(type_stored_union(type) != NULL)
    ast_settype(type, NULL);

  if(ast_id(type) == TK_NOMINAL)
    return;

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
    drop_stored_unions(child);
}

static reach_type_t* add_reach_type(reach_t* r, ast_t* type, pass_opt_t* opt)
{
  reach_type_t* t = POOL_ALLOC(reach_type_t);
  memset(t, 0, sizeof(reach_type_t));

  t->name = genname_type(type, opt->strtab);
  t->mangle = make_type_mangle(type, opt);
  // Code generation reads only each type's capability, so the recorded
  // changes are dropped.
  t->ast = replace_cap_and_ephemeral(type, TK_REF, TK_NONE);
  drop_stored_unions(t->ast);
  type_normalize_caps(t->ast);
  t->ast_cap = ast_dup(type);
  drop_stored_unions(t->ast_cap);
  type_normalize_caps(t->ast_cap);
  t->type_id = (uint32_t)-1;
  t->next_same = t;

  ast_set_scope(t->ast, NULL);
  ast_set_scope(t->ast_cap, NULL);

  reach_method_names_init(&t->methods, 0);
  reach_type_cache_init(&t->subtypes, 0);
  reach_type_cache_init(&t->match_supertypes, 0);
  reach_types_put(&r->types, t);

  return t;
}

static void add_type_to_reach_type(reach_t* r, reach_type_t* t, ast_t* type,
  pass_opt_t* opt);

static void add_type_with_same_name(reach_t* r, reach_type_t* t, ast_t* type,
  pass_opt_t* opt);

static bool may_be_ephemeral(ast_t* type);

// Whether a type argument of a nominal type inside type, a union, intersection
// or tuple, can be ephemeral, or a member is an alias, which can name such a
// type.
static bool members_may_be_ephemeral(ast_t* type)
{
  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    switch(ast_id(child))
    {
      case TK_NOMINAL:
        if(may_be_ephemeral(ast_childidx(child, 2)))
          return true;
        break;

      case TK_TYPEALIASREF:
        return true;

      case TK_UNIONTYPE:
      case TK_ISECTTYPE:
      case TK_TUPLETYPE:
        if(members_may_be_ephemeral(child))
          return true;
        break;

      default: {}
    }
  }

  return false;
}

// Adds each nominal type and tuple inside type, a union, intersection or tuple,
// to its reach type, unfolding aliases. A reach type's name can leave out a ^,
// so when type's reach type already exists, the types inside type can differ
// from those in that reach type's AST.
static void add_members_to_reach_types(reach_t* r, ast_t* type,
  pass_opt_t* opt)
{
  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    ast_t* unfolded = NULL;
    ast_t* member = child;

    if(ast_id(child) == TK_TYPEALIASREF)
    {
      unfolded = typealias_unfold(child);

      if(unfolded == NULL)
        continue;

      member = unfolded;
    }

    switch(ast_id(member))
    {
      case TK_NOMINAL:
      {
        reach_type_t* t = reach_type(r, member, opt);

        if(t != NULL)
          add_type_to_reach_type(r, t, member, opt);
        break;
      }

      case TK_TUPLETYPE:
      {
        reach_type_t* t = reach_type(r, member, opt);

        if(t != NULL)
          add_type_with_same_name(r, t, member, opt);

        add_members_to_reach_types(r, member, opt);
        break;
      }

      case TK_UNIONTYPE:
      case TK_ISECTTYPE:
        add_members_to_reach_types(r, member, opt);
        break;

      default: {}
    }

    if(unfolded != NULL)
      ast_free_unattached(unfolded);
  }
}

// Whether no value of `type`, a member of a union, exists for our target,
// because it's made of an object literal that an ifdef leaves out.
static bool is_left_out(ast_t* type, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
      return ifdef_excludes_literal((ast_t*)ast_data(type), opt);

    case TK_TUPLETYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(is_left_out(child, opt))
          return true;
      }

      return false;

    default:
      return false;
  }
}

// The type of an ifdef has the literals of every branch. A tuple with a literal
// that is left out has no value either, but its other elements are types that
// the program can match on.
static void add_union_member(reach_t* r, ast_t* type, pass_opt_t* opt)
{
  if(!is_left_out(type, opt))
  {
    add_unused_type(r, type, opt);
  } else if(ast_id(type) == TK_TUPLETYPE) {
    for(ast_t* child = ast_child(type); child != NULL;
      child = ast_sibling(child))
      add_union_member(r, child, opt);
  }
}

static reach_type_t* add_isect_or_union(reach_t* r, ast_t* type,
  pass_opt_t* opt)
{
  reach_type_t* t = reach_type(r, type, opt);

  if(t != NULL)
  {
    if(members_may_be_ephemeral(type) || members_may_be_ephemeral(t->ast))
    {
      add_type_with_same_name(r, t, type, opt);
      add_members_to_reach_types(r, type, opt);
    }

    return t;
  }

  t = add_reach_type(r, type, opt);

  // Stop recursing once a runaway instantiation has been detected (here or on a
  // sibling branch of a fan-out); otherwise the blow-up keeps expanding through
  // nested unions/intersections. The stub is never painted — we fail first.
  if(r->limit_exceeded)
    return t;

  t->underlying = ast_id(t->ast);
  t->is_trait = true;

  if(type_storage_undecided(type, opt))
  {
    ast_error(opt->check.errors, type,
      "can't compile this type: the compiler can't decide whether one of the "
      "tuples in the union includes all the others, and that decides how a "
      "value is stored");
    ast_error_continue(opt->check.errors, type, "the type is %s",
      ast_print_type(type, opt->strtab));
    ast_error_continue(opt->check.errors, type, "if a type in one tuple has "
      "to fit an interface in the other, it can help to list the interface "
      "after 'is' in the type's definition. Otherwise, use a class in place of "
      "one of the tuples");
  }

  reach_index_type(r, t);
  add_types_to_trait(r, t, opt);

  if(t->type_id == (uint32_t)-1)
    t->type_id = get_new_trait_id(r);

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
    add_union_member(r, child, opt);

  return t;
}

static void link_with_same_types(reach_t* r, reach_type_t* t, ast_t* type,
  pass_opt_t* opt);

static reach_type_t* add_tuple(reach_t* r, ast_t* type, pass_opt_t* opt)
{
  if(contains_dontcare(type))
    return NULL;

  reach_type_t* t = reach_type(r, type, opt);

  if(t != NULL)
  {
    if(members_may_be_ephemeral(type) || members_may_be_ephemeral(t->ast))
    {
      add_type_with_same_name(r, t, type, opt);
      add_members_to_reach_types(r, type, opt);
    }

    return t;
  }

  t = add_reach_type(r, type, opt);

  // Stop recursing once a runaway instantiation has been detected; returning
  // before the field allocation below leaves a usable stub with no fields, and
  // we fail before painting/codegen would read them.
  if(r->limit_exceeded)
    return t;

  // make_mangled_name reads this, so set it before anything that can add a
  // method.
  t->underlying = TK_TUPLETYPE;
  t->type_id = get_new_tuple_id(r);
  t->can_be_boxed = true;

  t->field_count = (uint32_t)ast_childcount(t->ast);
  t->fields = (reach_field_t*)ponyint_pool_alloc_size(
      t->field_count * sizeof(reach_field_t));

  reach_index_type(r, t);
  link_with_same_types(r, t, t->ast, opt);
  add_traits_to_type(r, t, opt);
  add_internal(r, t, "__is", opt);
  add_internal(r, t, "__digestof", opt);

  ast_t* child = ast_child(t->ast_cap);
  size_t index = 0;

  while(child != NULL)
  {
    // Unfold type aliases in field ASTs so codegen sees concrete types.
    if(ast_id(child) == TK_TYPEALIASREF)
    {
      ast_t* unfolded = typealias_unfold(child);
      t->fields[index].ast = (unfolded != NULL) ? unfolded : ast_dup(child);
    }
    else
    {
      t->fields[index].ast = ast_dup(child);
    }
    t->fields[index].type = add_unused_type(r, child, opt);
    t->fields[index].embed = false;
    index++;

    child = ast_sibling(child);
  }

  return t;
}

// Whether a node under type is an ephemeral capability or a type alias, which
// can name an ephemeral type.
static bool may_be_ephemeral(ast_t* type)
{
  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if((ast_id(child) == TK_EPHEMERAL) || (ast_id(child) == TK_TYPEALIASREF) ||
      may_be_ephemeral(child))
      return true;
  }

  return false;
}

// Whether the type checker treats each two of the types that are linked with t
// as equivalent. It can treat two of them as different, because its answers
// aren't transitive (type_identity.h).
static bool same_types_are_equivalent(reach_type_t* t, pass_opt_t* opt)
{
  reach_type_t* a = t;

  do
  {
    for(reach_type_t* b = a->next_same; b != t; b = b->next_same)
    {
      if(!equivalent_elements(a->ast, b->ast, opt))
        return false;
    }

    a = a->next_same;
  } while(a != t);

  return true;
}

// The reach types that t is linked with, and t itself. Free the array with
// free_items.
static reach_type_t** linked_types(reach_type_t* t, size_t* count)
{
  *count = 1;

  for(reach_type_t* s = t->next_same; s != t; s = s->next_same)
    (*count)++;

  reach_type_t** items = (reach_type_t**)ponyint_pool_alloc_size(
    *count * sizeof(reach_type_t*));
  reach_type_t* s = t;

  for(size_t i = 0; i < *count; i++)
  {
    items[i] = s;
    s = s->next_same;
  }

  return items;
}

// Makes t and s, and the reach types that they're linked with, one type. Each
// gets the supertypes and reached behaviors of the others.
static void link_same_types(reach_t* r, reach_type_t* t, reach_type_t* s,
  pass_opt_t* opt)
{
  pony_assert(!reach_same_type(t, s));

  size_t t_count;
  size_t s_count;
  reach_type_t** t_types = linked_types(t, &t_count);
  reach_type_t** s_types = linked_types(s, &s_count);

  // This joins the two rings.
  reach_type_t* next = t->next_same;
  t->next_same = s->next_same;
  s->next_same = next;

  reach_type_t* from[2] = {t, s};
  reach_type_t* to[2] = {s, t};

  for(int i = 0; i < 2; i++)
  {
    size_t count;
    reach_type_t** supertypes = types_in(&from[i]->subtypes, &count);

    for(size_t j = 0; j < count; j++)
    {
      edge_kind_t kind = edge_kind(supertypes[j], from[i]);

      if(edge_kind(supertypes[j], to[i]) < kind)
        add_subtype_edge(r, supertypes[j], to[i], kind, opt);
    }

    free_items(supertypes, count);
  }

  // add_subtype_edge gives a supertype to every linked type, but
  // add_behaviors_to_same_type gives a behavior to one type. Adding a behavior
  // can also link another type with these. So this goes over every pair.
  if(t->underlying == TK_ACTOR)
  {
    for(size_t i = 0; i < t_count; i++)
    {
      for(size_t j = 0; j < s_count; j++)
      {
        add_behaviors_to_same_type(r, t_types[i], s_types[j], opt);
        add_behaviors_to_same_type(r, s_types[j], t_types[i], opt);
      }
    }
  }

  free_items(t_types, t_count);
  free_items(s_types, s_count);

  if(!r->any_typeargs_differ && !same_types_are_equivalent(t, opt))
    r->any_typeargs_differ = true;
}

// Links t with the reach types that are the same as type, which has t as its
// reach type.
static void link_with_same_types(reach_t* r, reach_type_t* t, ast_t* type,
  pass_opt_t* opt)
{
  if(!type_identities_add(r->identities, t, type, opt))
    return;

  reach_type_t* s;

  while((s = type_identities_find(r->identities, t, type, opt)) != NULL)
    link_same_types(r, t, s, opt);
}

// Adds the subtypes or supertypes that t has because of a new spelling.
static void add_spelling_edges(reach_t* r, reach_type_t* t, pass_opt_t* opt)
{
  // t->is_trait isn't set yet if t's own subtypes are being added.
  bool abstract_t = is_abstract(t);
  size_t index = HASHMAP_UNKNOWN;

  // A struct isn't in either, and neither is a type that can't have objects.
  // They have no supertypes here.
  if(reach_type_cache_get(abstract_t ? &r->traits : &r->concretes, t,
    &index) == NULL)
    return;

  size_t count;
  reach_type_t** others = types_in(abstract_t ? &r->concretes : &r->traits,
    &count);

  for(size_t i = 0; i < count; i++)
  {
    reach_type_t* abstract = abstract_t ? t : others[i];
    reach_type_t* concrete = abstract_t ? others[i] : t;
    bool undecided = false;

    if(reach_matches(abstract, concrete))
      continue;

    if(is_subtype_as_used(concrete, abstract, &undecided, opt))
    {
      add_subtype_edge(r, abstract, concrete, EDGE_MATCH, opt);
    } else if(undecided) {
      reach_pending_pair_t pair = {concrete, abstract, false, true, false,
        false};
      add_pending_pair(r, pair);
    }
  }

  free_items(others, count);
}

// Records that the program uses type, which has the reach type t. Type can
// differ from t->ast only in ephemerality.
static void add_spelling(reach_t* r, reach_type_t* t, ast_t* type,
  pass_opt_t* opt)
{
  const char* written_name = genname_written_type(type, opt->strtab);

  if(written_name == genname_written_type(t->ast, opt->strtab))
    return;

  for(reach_spelling_t* s = t->spellings; s != NULL; s = s->next)
  {
    if(s->written_name == written_name)
      return;
  }

  reach_spelling_t* spelling = POOL_ALLOC(reach_spelling_t);
  spelling->ast = ast_dup(type);
  ast_set_scope(spelling->ast, NULL);
  spelling->written_name = written_name;
  spelling->next = t->spellings;
  t->spellings = spelling;

  add_spelling_edges(r, t, opt);
}

// Records type, and links t with the reach types that are the same as type if t
// is a concrete type. Type has the same name as t->ast and can differ from it
// in ephemerality. The type checker can treat a third type as equivalent to
// type and not to t->ast.
static void add_type_with_same_name(reach_t* r, reach_type_t* t, ast_t* type,
  pass_opt_t* opt)
{
  ast_t* normalized = replace_cap_and_ephemeral(type, TK_REF, TK_NONE);
  type_normalize_caps(normalized);
  add_spelling(r, t, normalized, opt);

  if(!is_abstract(t))
    link_with_same_types(r, t, normalized, opt);

  ast_free_unattached(normalized);
}

// Adds type to the types that have t as their reach type. They have one name,
// so their type arguments can differ only in ephemerality, which an alias can
// hide.
static void add_type_to_reach_type(reach_t* r, reach_type_t* t, ast_t* type,
  pass_opt_t* opt)
{
  if(!may_be_ephemeral(ast_childidx(type, 2)) &&
    !may_be_ephemeral(ast_childidx(t->ast, 2)))
    return;

  if(!t->typeargs_differ)
  {
    if(equivalent_elements(type, t->ast, opt))
      return;

    t->typeargs_differ = true;
    r->any_typeargs_differ = true;
  }

  add_type_with_same_name(r, t, type, opt);
}

static reach_type_t* add_nominal(reach_t* r, ast_t* type, pass_opt_t* opt)
{
  reach_type_t* t = reach_type(r, type, opt);

  if(t != NULL)
  {
    add_type_to_reach_type(r, t, type, opt);
    return t;
  }

  t = add_reach_type(r, type, opt);
  ast_t* def = (ast_t*)ast_data(type);
  t->underlying = ast_id(def);

  // Bound synchronous type-structure recursion. The size/depth checks detect a
  // runaway instantiation; the flag bail then stops ALL further type creation
  // and recursion, not just this chain. That second part is essential for
  // fan-out recursion (a type with several growing fields): the check trips on
  // the first over-limit chain, but without halting we would keep expanding
  // every sibling branch that hasn't yet reached the limit — an exponential
  // blow-up. The flag may also already be set by a sibling branch when we get
  // here. add_reach_type has given t a name, mangle and initialised method/
  // subtype maps and registered it, so returning the stub (no fields/methods)
  // is safe: the build fails before painting/codegen would read those. Size is
  // checked before depth so the (bounded) size walk short-circuits the
  // otherwise-exponential depth walk on a branching argument.
  if(reach_type_too_big(type))
    report_type_size_exceeded(r, def, opt);
  else if(reach_type_depth(type) > REACH_TYPE_DEPTH_LIMIT)
    report_type_depth_exceeded(r, def, opt);

  if(r->limit_exceeded)
    return t;

  // Without objects, no call can run one of its methods. So it isn't a subtype
  // of anything here, and gets no methods and no fields.
  bool no_objects = !is_abstract(t) && has_invalid_class(type, opt);

  if(!no_objects)
    reach_index_type(r, t);

  ast_t* typearg = ast_child(ast_childidx(type, 2));

  while(typearg != NULL)
  {
    add_unused_type(r, typearg, opt);
    typearg = ast_sibling(typearg);
  }

  switch(no_objects ? TK_NONE : t->underlying)
  {
    case TK_INTERFACE:
    case TK_TRAIT:
      add_types_to_trait(r, t, opt);
      t->is_trait = true;
      break;

    case TK_PRIMITIVE:
      link_with_same_types(r, t, t->ast, opt);

      if(is_machine_word(type))
      {
        // A machine word is passed by value, so it can't have the mangle of a
        // pointer. If this fails, primitive_mangles has no entry for the type.
        pony_assert(strcmp(t->mangle, "o") != 0);
        t->can_be_boxed = true;
        add_internal(r, t, "__digestof", opt);
      }

      add_traits_to_type(r, t, opt);
      add_special(r, t, type, "_init", opt);
      add_special(r, t, type, "_final", opt);
      break;

    case TK_STRUCT:
    case TK_CLASS:
      link_with_same_types(r, t, t->ast, opt);
      add_traits_to_type(r, t, opt);
      add_special(r, t, type, "_final", opt);
      add_fields(r, t, opt);
      break;

    case TK_ACTOR:
      link_with_same_types(r, t, t->ast, opt);
      add_traits_to_type(r, t, opt);
      add_special(r, t, type, "_event_notify", opt);
      add_special(r, t, type, "_final", opt);
      add_fields(r, t, opt);
      break;

    default: {}
  }

  bool bare = false;

  if(is_bare(type, opt))
  {
    bare = true;

    ast_t* bare_method = NULL;
    ast_t* member = ast_child(ast_childidx(def, 4));

    while(member != NULL)
    {
      ast_t* m = member;

      if(ast_id(m) == TK_METHODGROUP)
        m = ast_child(m);

      if((ast_id(m) == TK_FUN) && (ast_id(ast_child(m)) == TK_AT))
      {
        // Only one bare method per bare type.
        pony_assert(bare_method == NULL);
        bare_method = m;
#ifdef PONY_NDEBUG
        break;
#endif
      }

      member = ast_sibling(member);
    }

    pony_assert(bare_method != NULL);
    AST_GET_CHILDREN(bare_method, cap, name, typeparams);
    pony_assert(ast_id(typeparams) == TK_NONE);

    reach_method_name_t* n = add_method_name(t, ast_name(name), false, opt);
    t->bare_method = add_rmethod(r, t, n, TK_AT, NULL, opt, false);
  }

  if(t->type_id == (uint32_t)-1)
  {
    if(t->is_trait && !bare)
      t->type_id = get_new_trait_id(r);
    else if(t->can_be_boxed)
      t->type_id = get_new_numeric_id(r);
    else if(t->underlying != TK_STRUCT)
      t->type_id = get_new_object_id(r);
  }

  return t;
}

// Records whether the union of tuples `members` is stored in place, and reports
// an error if one with the same name isn't stored like it. They differ in a ^.
// Reach goes through a method once for all types with one name, so it doesn't
// see each union in the signature of the method.
static void add_union_storage(reach_t* r, ast_t* members, bool in_place,
  pass_opt_t* opt)
{
  const char* name = genname_type(members, opt->strtab);

  for(reach_union_storage_t* u = r->union_storage; u != NULL; u = u->next)
  {
    if(u->name != name)
      continue;

    if(!u->reported && (u->in_place != in_place))
    {
      ast_error(opt->check.errors, members, "can't compile this type: the "
        "program also uses a type that only differs from it in a '^', and that "
        "decides how a value is stored");
      ast_error_continue(opt->check.errors, members, "the type is %s",
        ast_print_type(members, opt->strtab));
      ast_error_continue(opt->check.errors, u->type, "the other type is %s",
        ast_print_type(u->type, opt->strtab));
      ast_error_continue(opt->check.errors, members, "use the same type "
        "argument in both types to fix it");
      u->reported = true;
    }

    return;
  }

  reach_union_storage_t* u = POOL_ALLOC(reach_union_storage_t);
  u->name = name;
  u->type = ast_dup(members);
  u->in_place = in_place;
  u->reported = false;
  u->next = r->union_storage;
  r->union_storage = u;
}

// If a union is stored as `type`, adds that union to the reach_t's
// stored_tuples. Does the same for each tuple type in `type`.
static void add_stored_tuples(reach_t* r, ast_t* type, pass_opt_t* opt)
{
  if(ast_id(type) != TK_TUPLETYPE)
    return;

  ast_t* members = type_stored_union(type);

  if(members != NULL)
  {
    const char* tuple_name = genname_type(type, opt->strtab);
    const char* union_name = genname_written_type(members, opt->strtab);

    for(reach_stored_tuple_t* s = r->stored_tuples; s != NULL; s = s->next)
    {
      if((s->tuple_name == tuple_name) && (s->union_name == union_name))
        return;
    }

    reach_stored_tuple_t* s = POOL_ALLOC(reach_stored_tuple_t);
    s->tuple_name = tuple_name;
    s->union_name = union_name;
    s->members = ast_dup(members);
    ast_set_scope(s->members, NULL);
    s->next = r->stored_tuples;
    r->stored_tuples = s;
  }

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
    add_stored_tuples(r, c, opt);
}

static bool has_only_tuples(ast_t* members)
{
  for(ast_t* m = ast_child(members); m != NULL; m = ast_sibling(m))
  {
    if(ast_id(m) != TK_TUPLETYPE)
      return false;
  }

  return true;
}

// How many aliases inside each other check_union_storage looks into. It can't
// unfold them all, because a recursive alias has no last level.
#define UNION_STORAGE_UNFOLDS 4

// Calls add_union_storage for each union of tuples in `type`, and
// add_stored_tuples for each that is stored in place. It also looks in the type
// arguments of `type`, because reach goes through the methods of only one of
// the types with one name.
static void check_union_storage(reach_t* r, ast_t* type, uint32_t unfolds,
  pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
      type = ast_childidx(type, 2);
      break;

    case TK_TUPLETYPE:
      if(type_stored_union(type) != NULL)
      {
        add_union_storage(r, type_stored_union(type), true, opt);
        add_stored_tuples(r, type, opt);
        type = type_stored_union(type);
      }
      break;

    case TK_UNIONTYPE:
    {
      ast_t* members = type_union_members(type);

      if(has_only_tuples(members))
      {
        ast_t* stored = type_with_storage(members, opt);
        bool in_place = (stored != NULL) &&
          (type_stored_union(stored) != NULL);
        add_union_storage(r, members, in_place, opt);

        if(in_place)
          add_stored_tuples(r, stored, opt);

        ast_free_unattached(stored);
      }

      ast_free_unattached(members);
      break;
    }

    case TK_TYPEALIASREF:
      if(unfolds > 0)
      {
        ast_t* unfolded = typealias_unfold(type);
        pony_assert(unfolded != NULL);
        check_union_storage(r, unfolded, unfolds - 1, opt);
        ast_free_unattached(unfolded);
      }
      return;

    default: {}
  }

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
    check_union_storage(r, c, unfolds, opt);
}

static reach_type_t* add_unused_type(reach_t* r, ast_t* type, pass_opt_t* opt)
{
  // A type from deferred_reify already went through type_use_storage. A type
  // argument, a combined result and the type of a C function didn't.
  ast_t* stored = type_with_storage(type, opt);
  check_union_storage(r, (stored != NULL) ? stored : type,
    UNION_STORAGE_UNFOLDS, opt);
  reach_type_t* t = add_stored_type(r, (stored != NULL) ? stored : type, opt);
  ast_free_unattached(stored);
  return t;
}

static reach_type_t* add_stored_type(reach_t* r, ast_t* type, pass_opt_t* opt)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      return add_isect_or_union(r, type, opt);

    case TK_TUPLETYPE:
      return add_tuple(r, type, opt);

    case TK_NOMINAL:
      return add_nominal(r, type, opt);

    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);
      pony_assert(unfolded != NULL);

      reach_type_t* result = add_unused_type(r, unfolded, opt);
      ast_free_unattached(unfolded);
      return result;
    }

    default:
      pony_assert(0);
  }

  return NULL;
}

static reach_type_t* add_type(reach_t* r, ast_t* type, pass_opt_t* opt)
{
  reach_type_t* t = add_unused_type(r, type, opt);

  if(t != NULL)
    t->used = true;

  return t;
}

// The type that the type checker gave `pattern` in the type of its case
// (make_pattern_type in expr/match.c). The type of a `this` pattern changes to
// the inheriting type in a copy of an inherited body, but this one doesn't.
static ast_t* checked_pattern_type(ast_t* pattern)
{
  ast_t* parent = ast_parent(pattern);

  if(ast_id(parent) == TK_CASE)
    return ast_type(parent);

  ast_t* type = checked_pattern_type(parent);

  // A tuple with one element is only the element.
  if((ast_id(parent) != TK_TUPLE) || (ast_childcount(parent) == 1))
    return type;

  pony_assert(ast_id(type) == TK_TUPLETYPE);
  return ast_childidx(type, ast_index(pattern));
}

ast_t* reach_pattern_eq_type(deferred_reification_t* reify, ast_t* pattern,
  pass_opt_t* opt)
{
  return deferred_reify_for_check(reify, checked_pattern_type(pattern), opt);
}

// A value pattern is compared with the eq method of its type.
static void reachable_value_pattern(reach_t* r, reach_method_t* m,
  ast_t* ast, pass_opt_t* opt)
{
  ast_t* type = ast_type(ast);

  if(ast_id(type) != TK_DONTCARETYPE)
  {
    // type will be reified in reachable_method
    reach_type_t* t = reachable_method(r, m->fun, type,
      stringtab(opt->strtab, "eq"), NULL, opt);

    // Codegen tests the operand for this type.
    ast_t* eq_type = reach_pattern_eq_type(m->fun, ast, opt);
    add_type(r, eq_type, opt);
    ast_free_unattached(eq_type);

    if(!r->limit_exceeded)
    {
      ast_t* r_type = deferred_reify(m->fun, type, opt);
      reach_pattern_eq_method(r, t, cap_dispatch(r_type), m->fun, ast, opt);
      ast_free_unattached(r_type);
    }

    reachable_expr(r, m, ast, opt);
  }
}

static void reachable_pattern(reach_t* r, reach_method_t* m,
  ast_t* ast, pass_opt_t* opt)
{
  deferred_reification_t* reify = m->fun;
  switch(ast_id(ast))
  {
    case TK_NONE:
      break;

    case TK_MATCH_CAPTURE:
    case TK_MATCH_DONTCARE:
    {
      AST_GET_CHILDREN(ast, idseq, type);
      ast_t* r_type = deferred_reify(reify, type, opt);
      add_type(r, r_type, opt);
      ast_free_unattached(r_type);

      // genmatch.c's static_capture and dynamic_capture_* test and bind the
      // capture with its own type, which in a provided method's copy can
      // differ from the written type.
      r_type = deferred_reify(reify, ast_type(ast), opt);
      add_type(r, r_type, opt);
      ast_free_unattached(r_type);
      break;
    }

    case TK_TUPLE:
    {
      ast_t* child = ast_child(ast);

      while(child != NULL)
      {
        reachable_pattern(r, m, child, opt);
        child = ast_sibling(child);
      }
      break;
    }

    case TK_SEQ:
    {
      ast_t* element = pattern_unwrap_seq(ast);

      if(element != ast)
        reachable_pattern(r, m, element, opt);
      else
        reachable_value_pattern(r, m, ast, opt);
      break;
    }

    default:
      reachable_value_pattern(r, m, ast, opt);
      break;
  }
}

static reach_type_t* reachable_fun(reach_t* r, deferred_reification_t* reify,
  ast_t* ast, pass_opt_t* opt, ast_t* address, reach_method_t** callee)
{
  reach_method_ref_t ref = reach_method_ref(reify, ast, opt);
  reach_type_t* t = reachable_method(r, NULL, ref.receiver_type, ref.name,
    ref.typeargs, opt);

  reach_method_t* m = NULL;
  if(((address != NULL) || (callee != NULL)) && !r->limit_exceeded)
    m = reach_method(t, cap_dispatch(ref.receiver_type), ref.name,
      ref.typeargs, opt);

  if((address != NULL) && (m != NULL))
    m = reach_funptr_method(r, t, m, reify, address, opt);
  else if((callee != NULL) && (m != NULL))
    m = reach_bare_call_method(r, t, m, reify, ast_parent(ast), opt);

  if((address != NULL) && (m != NULL) && t->is_trait)
  {
    m->address_taken = true;

    // codegen_c_callback decides for each receiver whether there is a wrapper.
    // The slot must exist for every method that can have one. Without it, C gets
    // the method itself.
    bool ilp32 = target_is_ilp32(opt->triple);

    if(m->cap != TK_AT)
    {
      if(is_none(m->result->ast))
        m->needs_void_callback = true;
      else if((ilp32 && target_is_x86(opt->triple) &&
        is_float(m->result->ast)) || (!ilp32 && target_is_riscv(opt->triple)))
        m->needs_c_callback = true;
    }
  }

  if(callee != NULL)
    *callee = m;

  reach_method_ref_free(&ref);
  return t;
}

static void reachable_addressof(reach_t* r, deferred_reification_t* reify,
  ast_t* ast, pass_opt_t* opt)
{
  ast_t* expr = ast_child(ast);

  switch(ast_id(expr))
  {
    case TK_FUNREF:
    case TK_BEREF:
      reachable_fun(r, reify, expr, opt, ast, NULL);
      break;

    default: {}
  }
}

static void exclude_literal_mutations(reach_type_t* literal,
  uint16_t exclusions)
{
  if((exclusions & ~literal->literal_mutation_exclusions) == 0)
    return;

  // A lowered literal can be shared by several inherited defaults. Every
  // exclusion at a reachable constructor call applies to that implementation.
  reach_literal_stack_t* pending = reach_literal_stack_push(NULL, literal);
  while(pending != NULL)
  {
    pending = reach_literal_stack_pop(pending, &literal);
    if((exclusions & ~literal->literal_mutation_exclusions) == 0)
      continue;

    literal->literal_mutation_exclusions |= exclusions;
    for(list_t* edge = literal->nested_literals; edge != NULL;
      edge = ponyint_list_next(edge))
    {
      reach_type_t* nested = (reach_type_t*)ponyint_list_data(edge);
      pending = reach_literal_stack_push(pending, nested);
    }
  }
}

static void record_callee(reach_method_t* m, ast_t* call, reach_type_t* t,
  reach_method_t* callee, pass_opt_t* opt)
{
  if(!gencall_gc_routable(call, t, callee, opt) ||
    gencall_is_inline(opt, m->fun, call))
    return;

  for(reach_callee_t* e = m->gc_callees; e != NULL; e = e->next)
  {
    if((e->type == t) && (e->method == callee))
      return;
  }

  reach_callee_t* e = POOL_ALLOC(reach_callee_t);
  e->type = t;
  e->method = callee;
  e->next = m->gc_callees;
  m->gc_callees = e;
}

// Whether code generation makes a function from the body of `method`. It makes
// none for a trait's or an interface's method.
static bool has_generated_body(ast_t* method)
{
  ast_t* entity = method_entity(method);
  return (entity == NULL) || ((ast_id(entity) != TK_TRAIT) &&
    (ast_id(entity) != TK_INTERFACE));
}

static void reachable_call(reach_t* r, reach_method_t* m,
  ast_t* ast, pass_opt_t* opt)
{
  deferred_reification_t* reify = m->fun;
  AST_GET_CHILDREN(ast, postfix, positional, named, question);
  reach_method_t* callee = NULL;
  reach_type_t* receiver = reachable_fun(r, reify, postfix, opt, NULL,
    &callee);

  if((callee != NULL) && !r->limit_exceeded)
    callee = reach_call_method(r, receiver, callee, positional, opt);

  // A default argument that runs in a `\noalloc\` method can't allocate either.
  // The body of a trait's method runs only as the copy that a type inherits.
  if((callee != NULL) && ((m->is_default_arg && m->called_from_noalloc) ||
    (ast_has_annotation(reify->ast, "noalloc", opt->strtab) &&
    has_generated_body(reify->ast))))
  {
    if(callee->omits && !callee->called_from_noalloc)
    {
      callee->called_from_noalloc = true;
      add_rmethod_to_subtypes(r, receiver, reach_method_name(receiver,
        ast_name(ast_childidx(callee->fun->ast, 1))), callee, opt);
    }
    else if(!callee->omits && (callee->default_args != NULL))
    {
      size_t i = 0;

      for(ast_t* arg = ast_child(positional); arg != NULL;
        arg = ast_sibling(arg))
      {
        if(ast_id(arg) == TK_OMITTEDARG)
          default_arg_in_noalloc(r, callee, i);

        i++;
      }
    }
  }

  record_callee(m, ast, receiver, callee, opt);

  // gen_call (codegen/gencall.c) converts a used result to the call's own
  // type, which can be wider than the result of the method reached, and needs
  // that type reached.
  if(is_result_needed(ast, opt) && (ast_type(ast) != NULL))
  {
    ast_t* type = deferred_reify(reify, ast_type(ast), opt);
    add_type(r, type, opt);
    ast_free_unattached(type);
  }

  // Short-circuiting Bool and/or codegen unboxes operands using concrete Bool
  // even when the receiver is an uninhabited intersection, so reach Bool here.
  if(ast_has_annotation(ast, SHORT_CIRCUIT_ANNOTATION, opt->strtab))
  {
    ast_t* bool_type = type_builtin(opt, ast, "Bool");

    if(bool_type != NULL)
    {
      add_type(r, bool_type, opt);
      ast_free_unattached(bool_type);
    }
  }

  if(!opt->mutate || m->intrinsic || r->limit_exceeded ||
    !ast_checkflag(ast, AST_FLAG_OBJECT_LITERAL) ||
    (receiver->literal_mutation_exclusions == MUTATE_OP_ALL) ||
    (ast_id(reify->thistype) != TK_NOMINAL))
    return;

  reach_type_t* owner = reach_type(r, reify->thistype, opt);
  pony_assert(owner != NULL);
  if(owner->is_trait)
    return;

  uint16_t exclusions = ast_mutation_exclusions(ast);
  if(ast_checkflag(reify->ast, AST_FLAG_OBJECT_LITERAL))
  {
    exclusions |= owner->literal_mutation_exclusions;
    if(exclusions != MUTATE_OP_ALL)
      owner->nested_literals = ponyint_list_push(owner->nested_literals,
        receiver);
  }

  exclude_literal_mutations(receiver, exclusions);
}

static void reachable_ffi(reach_t* r, deferred_reification_t* reify,
  ast_t* ast, pass_opt_t* opt)
{
  ast_t* decl = (ast_t*)ast_data(ast);
  pony_assert(decl != NULL);

  AST_GET_CHILDREN(decl, decl_name, decl_ret_typeargs, params, named_params,
    decl_error);

  bool reified;
  ast_t* return_typeargs = ast_childidx(ast, 1);
  if(ast_child(return_typeargs) == NULL)
  {
    // We don't have any specified return type at the call site,
    // use the type given by the declaration.
    return_typeargs = decl_ret_typeargs;
    reified = false;
  } else {
    return_typeargs = deferred_reify(reify, return_typeargs, opt);
    reified = true;
  }

  ast_t* arg = ast_child(params);
  ast_t* return_type = ast_child(return_typeargs);
  add_type(r, return_type, opt);
  while(arg != NULL)
  {
    if(ast_id(arg) != TK_ELLIPSIS)
    {
      ast_t* type = ast_type(arg);

      if(type == NULL)
        type = ast_childidx(arg, 1);

      add_type(r, type, opt);
    }

    arg = ast_sibling(arg);
  }

  if(reified)
  {
    ast_free_unattached(return_typeargs);
  }

  if(ffi_is_by_value(decl, opt->strtab))
  {
    // The result type at the call can hide the declared one.
    add_type(r, ast_child(decl_ret_typeargs), opt);

    list_t* found = r->by_value_ffi;

    while((found != NULL) && (ponyint_list_data(found) != decl))
      found = ponyint_list_next(found);

    if(found == NULL)
      r->by_value_ffi = ponyint_list_append(r->by_value_ffi, decl);
  }
}

static void reachable_expr(reach_t* r, reach_method_t* m,
  ast_t* ast, pass_opt_t* opt)
{
  deferred_reification_t* reify = m->fun;
  Stack* stack = NULL;

  while(ast != NULL)
  {
    bool traverse_children = true;

    // If this is a method call, mark the method as reachable.
    switch(ast_id(ast))
    {
      case TK_TRUE:
      case TK_FALSE:
      case TK_INT:
      case TK_FLOAT:
      case TK_STRING:
      {
        ast_t* type = ast_type(ast);

        // type will be reified in reachable_method
        if(type != NULL)
          reachable_method(r, reify, type, stringtab(opt->strtab, "create"), NULL, opt);

        break;
      }

      // Code generation gives the value of a reference or a consume the type of
      // that expression. It can differ from the type of the declaration or of
      // the consumed reference.
      case TK_LET:
      case TK_VAR:
      case TK_LETREF:
      case TK_VARREF:
      case TK_PARAMREF:
      case TK_TUPLEELEMREF:
      case TK_FLETREF:
      case TK_FVARREF:
      case TK_EMBEDREF:
      case TK_TUPLE:
      case TK_CONSUME:
      {
        ast_t* type = deferred_reify(reify, ast_type(ast), opt);
        add_type(r, type, opt);
        ast_free_unattached(type);
        break;
      }

      // The result is the old value, as the type of the assignment expression.
      case TK_ASSIGN:
        if(is_result_needed(ast, opt))
        {
          ast_t* type = deferred_reify(reify, ast_type(ast), opt);
          add_type(r, type, opt);
          ast_free_unattached(type);
        }
        break;

      case TK_CASE:
      {
        AST_GET_CHILDREN(ast, pattern, guard, body);
        reachable_pattern(r, m, pattern, opt);
        (void)guard;
        (void)body;
        break;
      }

      case TK_CALL:
        reachable_call(r, m, ast, opt);
        break;

      case TK_ARGORDER:
        traverse_children = false;
        break;

      case TK_FFICALL:
        reachable_ffi(r, reify, ast, opt);
        break;

      case TK_ADDRESS:
        reachable_addressof(r, reify, ast, opt);
        break;

      case TK_IF:
      {
        AST_GET_CHILDREN(ast, cond, then_clause, else_clause);
        pony_assert(ast_id(cond) == TK_SEQ);
        cond = ast_child(cond);

        if(is_result_needed(ast, opt) && !ast_checkflag(ast, AST_FLAG_JUMPS_AWAY))
        {
          ast_t* type = deferred_reify(reify, ast_type(ast), opt);
          add_type(r, type, opt);
          ast_free_unattached(type);
        }

        if(ast_sibling(cond) == NULL)
        {
          if(ast_id(cond) == TK_TRUE)
          {
            stack = ponyint_stack_push(stack, then_clause);
            traverse_children = false;
            break;
          } else if(ast_id(cond) == TK_FALSE) {
            stack = ponyint_stack_push(stack, else_clause);
            traverse_children = false;
            break;
          }
        }
        break;
      }

      case TK_IFTYPE_SET:
      {
        AST_GET_CHILDREN(ast, left_clause, right);
        AST_GET_CHILDREN(left_clause, sub, super, left);

        if(is_result_needed(ast, opt) && !ast_checkflag(ast, AST_FLAG_JUMPS_AWAY))
        {
          ast_t* type = deferred_reify(reify, ast_type(ast), opt);
          add_type(r, type, opt);
          ast_free_unattached(type);
        }

        ast_t* undecided = NULL;

        if(iftype_holds(reify, sub, super, &undecided, opt))
          stack = ponyint_stack_push(stack, left);
        else
          stack = ponyint_stack_push(stack, right);

        if(undecided != NULL)
          report_undecided_iftype(reify, undecided, opt);

        traverse_children = false;
        break;
      }

      case TK_MATCH:
      case TK_WHILE:
      case TK_REPEAT:
      case TK_TRY:
      case TK_TRY_NO_CHECK:
      case TK_DISPOSING_BLOCK:
      case TK_RECOVER:
      {
        if((ast_id(ast) == TK_WHILE) || (ast_id(ast) == TK_REPEAT))
          m->has_loop = true;

        if(is_result_needed(ast, opt) && !ast_checkflag(ast, AST_FLAG_JUMPS_AWAY))
        {
          ast_t* type = deferred_reify(reify, ast_type(ast), opt);
          add_type(r, type, opt);
          ast_free_unattached(type);
        }

        if(ast_id(ast) == TK_MATCH)
        {
          ast_t* type = deferred_reify(reify, ast_type(ast_child(ast)), opt);
          add_type(r, type, opt);
          ast_free_unattached(type);
        }

        break;
      }

      case TK_IS:
      case TK_ISNT:
      {
        AST_GET_CHILDREN(ast, left, right);

        ast_t* type = deferred_reify(reify, ast_type(left), opt);
        add_type(r, type, opt);
        ast_free_unattached(type);

        type = deferred_reify(reify, ast_type(right), opt);
        add_type(r, type, opt);
        ast_free_unattached(type);

        break;
      }

      case TK_DIGESTOF:
      {
        ast_t* expr = ast_child(ast);
        ast_t* type = deferred_reify(reify, ast_type(expr), opt);
        add_type(r, type, opt);
        ast_free_unattached(type);

        break;
      }

      default: {}
    }

    // Push all child expressions onto the stack for processing.
    if(traverse_children)
    {
      ast_t* child = ast_child(ast);

      while(child != NULL)
      {
        // gen_repeat generates no code for a condition that can't be reached.
        if(!repeat_in_unreached_cond(ast, child))
          stack = ponyint_stack_push(stack, child);

        child = ast_sibling(child);
      }
    }

    // Pop the next node from the stack.
    if(stack != NULL)
      stack = ponyint_stack_pop(stack, (void**)&ast);
    else
      ast = NULL;
  }
}

// Make m2 the next method after m that shares its function. Either can be NULL.
// Returns the last one.
static reach_method_t* add_subordinate(reach_method_t* m, reach_method_t* m2)
{
  if(m2 == NULL)
    return m;

  m2->intrinsic = true;

  if(m != NULL)
    m->subordinate = m2;

  return m2;
}

static reach_type_t* reachable_method(reach_t* r, deferred_reification_t* reify,
  ast_t* type, const char* name, ast_t* typeargs, pass_opt_t* opt)
{
  ast_t* r_type = (reify != NULL) ? deferred_reify(reify, type, opt) : type;
  reach_type_t* t = add_type(r, r_type, opt);
  token_id cap = cap_dispatch(r_type);

  if(r_type != type)
    ast_free_unattached(r_type);

  reach_method_name_t* n = add_method_name(t, name, false, opt);

  if(n == NULL)
    return t;

  // The runtime calls the _init and the _final of a primitive, and the receiver
  // is a val. primitive_call in codegen/genfun.c looks up this version. A trait
  // can have a `fun ref _init`. If an inherited method calls it, the receiver
  // is a ref.
  if((t->underlying == TK_PRIMITIVE) &&
    ((name == stringtab(opt->strtab, "_init")) ||
    (name == stringtab(opt->strtab, "_final"))))
  {
    add_rmethod(r, t, n, TK_VAL, typeargs, opt, false);

    if(method_entry_cap(n, cap) == TK_REF)
      add_rmethod(r, t, n, TK_REF, typeargs, opt, false);

    return t;
  }

  reach_method_t* m = add_rmethod(r, t, n, n->cap, typeargs, opt, false);

  if((n->id == TK_FUN) && ((n->cap == TK_BOX) || (n->cap == TK_TAG)))
  {
    if(name == stringtab(opt->strtab, "_final"))
    {
      // If the method is a finaliser, don't mark the ref and val versions as
      // reachable.
      pony_assert(n->cap == TK_BOX);
      return t;
    }

    // TODO: if it doesn't use this-> in a constructor, we could reuse the
    // function, which means always reuse in a fun tag
    bool subordinate = (n->cap == TK_TAG);
    reach_method_t* m2;

#ifdef USE_REACH_INSTRUMENT
    if(t->underlying == TK_PRIMITIVE)
      reach_ct_cap_variant_batches_prim++;
    else if(subordinate)
      reach_ct_cap_variant_batches_tag++;
    else
      reach_ct_cap_variant_batches_box++;
#endif

    // Without the FFI, no primitive is a ref when the program runs. But a call
    // with such a receiver still has to compile, so add the ref version if this
    // call uses it. Always add it for a fun tag. Its versions share one
    // function through a list that each call of reachable_method builds again,
    // and a version that is left out of the list gets no function.
    if((t->underlying != TK_PRIMITIVE) || subordinate ||
      (method_entry_cap(n, cap) == TK_REF))
    {
      m2 = add_rmethod(r, t, n, TK_REF, typeargs, opt, false);

      if(subordinate)
        m = add_subordinate(m, m2);
    }

    m2 = add_rmethod(r, t, n, TK_VAL, typeargs, opt, false);

    if(subordinate)
      m = add_subordinate(m, m2);

    if(n->cap == TK_TAG)
    {
      m2 = add_rmethod(r, t, n, TK_BOX, typeargs, opt, false);
      m = add_subordinate(m, m2);
    }
  }

  if(can_lack_method(t) && (cap != TK_NONE) && !r->limit_exceeded &&
    (reach_method(t, cap, name, typeargs, opt) == NULL))
    incompatible_method_error(t, name, opt);

  return t;
}

static void handle_method_stack(reach_t* r, pass_opt_t* opt)
{
  while(r->method_stack != NULL)
  {
    // Stop draining once we've decided to fail: tracing more bodies only adds
    // work we're going to throw away when the build fails.
    if(r->limit_exceeded)
      break;

    reach_method_t* m;
    r->method_stack = reach_method_stack_pop(r->method_stack, &m);

    // Codegen doesn't generate this body either (gen_method_body).
    if(ifdef_excludes_method(m->fun->ast, opt))
      continue;

    ast_t* body = ast_childidx(m->fun->ast, 7);
    reachable_expr(r, m, body, opt);
  }
}

reach_t* reach_new()
{
  reach_t* r = POOL_ALLOC(reach_t);
  r->method_stack = NULL;
  r->object_type_count = 0;
  r->numeric_type_count = 0;
  r->tuple_type_count = 0;
  r->total_type_count = 0;
  r->trait_type_count = 0;
  r->limit_exceeded = false;
  r->finished = false;
  r->union_storage = NULL;
  r->stored_tuples = NULL;
  r->default_arg_asts = NULL;
  r->any_typeargs_differ = false;
  r->by_value_ffi = NULL;
  r->identities = type_identities_new();
  r->pending = NULL;
  r->pending_count = 0;
  r->pending_size = 0;
  reach_types_init(&r->types, 64);
  reach_type_cache_init(&r->concretes, 1024);
  reach_type_cache_init(&r->traits, 128);
#ifdef USE_REACH_INSTRUMENT
  reach_instrument_reset();
#endif
  return r;
}

void reach_free(reach_t* r)
{
  if(r == NULL)
    return;

#ifdef USE_REACH_INSTRUMENT
  reach_instrument_report(r);
#endif

  while(r->union_storage != NULL)
  {
    reach_union_storage_t* next = r->union_storage->next;
    ast_free_unattached(r->union_storage->type);
    POOL_FREE(reach_union_storage_t, r->union_storage);
    r->union_storage = next;
  }

  while(r->stored_tuples != NULL)
  {
    reach_stored_tuple_t* next = r->stored_tuples->next;
    ast_free_unattached(r->stored_tuples->members);
    POOL_FREE(reach_stored_tuple_t, r->stored_tuples);
    r->stored_tuples = next;
  }

  subtype_kept_stop();
  type_identities_free(r->identities);
  reach_type_cache_destroy(&r->concretes);
  reach_type_cache_destroy(&r->traits);
  reach_types_destroy(&r->types);
  ponyint_list_free(r->by_value_ffi, NULL);

  while(r->default_arg_asts != NULL)
  {
    reach_default_arg_ast_t* next = r->default_arg_asts->next;
    ast_free(r->default_arg_asts->method);
    POOL_FREE(reach_default_arg_ast_t, r->default_arg_asts);
    r->default_arg_asts = next;
  }

  if(r->pending != NULL)
    ponyint_pool_free_size(r->pending_size * sizeof(reach_pending_pair_t),
      r->pending);

  POOL_FREE(reach_t, r);
}

void reach(reach_t* r, ast_t* type, const char* name, ast_t* typeargs,
  pass_opt_t* opt)
{
  pass_timers_start(opt->timers, PASS_TIMERS_PROGRAM_MOD, pass_name(PASS_REACH));

  // A large program has millions of checks here. Almost all of them end after a
  // few parts, and to find such an answer again is faster than to look it up.
  subtype_kept_start(32);
  reachable_method(r, NULL, type, name, typeargs, opt);
  handle_method_stack(r, opt);
  pass_timers_stop(opt->timers, PASS_TIMERS_PROGRAM_MOD, pass_name(PASS_REACH));
}

reach_type_t* reach_type(reach_t* r, ast_t* type, pass_opt_t* opt)
{
  pony_assert(type != NULL);

  // Use the stored type, as add_type does, and unfold type aliases, so the name
  // matches the reach table entry.
  ast_t* unfolded = type_with_storage(type, opt);

  if(unfolded != NULL)
    type = unfolded;
  else if(ast_id(type) == TK_TYPEALIASREF)
  {
    unfolded = typealias_unfold(type);

    if(unfolded != NULL)
      type = unfolded;
  }

  reach_type_t k;
  k.name = genname_type(type, opt->strtab);

  if(unfolded != NULL)
    ast_free_unattached(unfolded);

  size_t index = HASHMAP_UNKNOWN;
  return reach_types_get(&r->types, &k, &index);
}

// reach_same_nominal for `a` and `b`, which have one definition. a_type and
// b_type are their reach types, or NULL.
static bool same_nominal(reach_t* r, reach_type_t* a_type, ast_t* a,
  reach_type_t* b_type, ast_t* b, pass_opt_t* opt)
{
  if((a_type != NULL) && (b_type != NULL) && reach_same_type(a_type, b_type))
    return true;

  return equivalent_elements(a, b, opt) ||
    ((b_type != NULL) &&
      type_identities_equivalent(r->identities, b_type, a, opt)) ||
    ((a_type != NULL) &&
      type_identities_equivalent(r->identities, a_type, b, opt));
}

// reach_may_be_same_nominal for `a` and `b`, which have one definition. a_type
// and b_type are their reach types, or NULL. Sets `undecided` as
// reach_next_may_be_same_nominal does.
static bool may_be_same_nominal(reach_t* r, reach_type_t* a_type, ast_t* a,
  reach_type_t* b_type, ast_t* b, reach_undecided_t* undecided,
  pass_opt_t* opt)
{
  undecided->set = false;

  if(same_nominal(r, a_type, a, b_type, b, opt))
    return true;

  undecided->a = a;
  undecided->b = b;
  undecided->set = type_identities_may_be_equivalent(r->identities, a_type,
    b_type, &undecided->a, &undecided->b, opt);
  return undecided->set;
}

bool reach_same_nominal(reach_t* r, ast_t* a, ast_t* b, pass_opt_t* opt)
{
  pony_assert((ast_id(a) == TK_NOMINAL) && (ast_id(b) == TK_NOMINAL));

  if(ast_data(a) != ast_data(b))
    return false;

  // Types with the same name share a reach type, even when is_eqtype says
  // they differ, such as G[String iso] and G[String iso^].
  if(genname_type(a, opt->strtab) == genname_type(b, opt->strtab))
    return true;

  return same_nominal(r, reach_type(r, a, opt), a, reach_type(r, b, opt), b,
    opt);
}

bool reach_may_be_same_nominal(reach_t* r, ast_t* a, ast_t* b,
  pass_opt_t* opt)
{
  pony_assert((ast_id(a) == TK_NOMINAL) && (ast_id(b) == TK_NOMINAL));

  if(ast_data(a) != ast_data(b))
    return false;

  // As in reach_same_nominal.
  if(genname_type(a, opt->strtab) == genname_type(b, opt->strtab))
    return true;

  reach_undecided_t undecided;
  return may_be_same_nominal(r, reach_type(r, a, opt), a,
    reach_type(r, b, opt), b, &undecided, opt);
}

// The next reach type, from the position i, that has the definition of the
// nominal type `type`.
static reach_type_t* next_same_definition(reach_t* r, ast_t* type, size_t* i)
{
  reach_type_t* t;

  while((t = reach_types_next(&r->types, i)) != NULL)
  {
    if((ast_id(t->ast) == TK_NOMINAL) && (ast_data(t->ast) == ast_data(type)))
      return t;
  }

  return NULL;
}

reach_type_t* reach_next_same_nominal(reach_t* r, ast_t* type, size_t* i,
  pass_opt_t* opt)
{
  reach_type_t* type_t = reach_type(r, type, opt);
  reach_type_t* t;

  while((t = next_same_definition(r, type, i)) != NULL)
  {
    if(same_nominal(r, t, t->ast, type_t, type, opt))
      return t;
  }

  return NULL;
}

reach_type_t* reach_next_may_be_same_nominal(reach_t* r, ast_t* type,
  size_t* i, reach_undecided_t* undecided, pass_opt_t* opt)
{
  reach_type_t* type_t = reach_type(r, type, opt);
  reach_type_t* t;

  while((t = next_same_definition(r, type, i)) != NULL)
  {
    if(may_be_same_nominal(r, type_t, type, t, t->ast, undecided, opt))
      return t;
  }

  return NULL;
}

bool reach_same_type(reach_type_t* a, reach_type_t* b)
{
  reach_type_t* s = a;

  do
  {
    if(s == b)
      return true;

    s = s->next_same;
  } while(s != a);

  return false;
}

reach_type_t* reach_instance_type(reach_type_t* t)
{
  reach_type_t* first = t;

  for(reach_type_t* s = t->next_same; s != t; s = s->next_same)
  {
    if(s->type_id < first->type_id)
      first = s;
  }

  return first;
}

reach_type_t* reach_type_name(reach_t* r, const char* name, pass_opt_t* opt)
{
  reach_type_t k;
  k.name = stringtab(opt->strtab, name);
  size_t index = HASHMAP_UNKNOWN;
  return reach_types_get(&r->types, &k, &index);
}

reach_method_t* reach_method(reach_type_t* t, token_id cap,
  const char* name, ast_t* typeargs, pass_opt_t* opt)
{
  reach_method_name_t* n = reach_method_name(t, name);

  if(n == NULL)
    return NULL;

  name = genname_fun(method_entry_cap(n, cap), n->name, typeargs, opt->strtab);
  return reach_rmethod(n, name);
}

// Whether a method that forwards for f converts its parameters and result
// without allocating if one that forwards for m does. If the one for m only
// traps, it converts nothing, so this says nothing about the one for f.
static bool same_conversions(reach_method_t* f, reach_method_t* m,
  pass_opt_t* opt)
{
  // In both directions, so that the two make the same boxes.
  return forwards_without_box(f, m, opt) && forwards_without_box(m, f, opt);
}

typedef enum
{
  BARE_NODE_LEAF,
  BARE_NODE_ISECT,
  BARE_NODE_UNION
} bare_node_kind_t;

typedef struct bare_type_node_t
{
  bare_node_kind_t kind;
  ast_t* type;
  struct bare_type_node_t* child;
  struct bare_type_node_t* next;
} bare_type_node_t;

typedef struct bare_member_node_t
{
  bare_node_kind_t kind;
  deferred_reification_t* fun;
  struct bare_member_node_t* child;
  struct bare_member_node_t* next;
} bare_member_node_t;

typedef struct bare_member_cache_t
{
  size_t param_count;
  bare_type_node_t** param_trees;
  bare_type_node_t* result_tree;
  struct bare_member_cache_t* next;
} bare_member_cache_t;

static void bare_type_tree_free(bare_type_node_t* node)
{
  while(node != NULL)
  {
    bare_type_node_t* next = node->next;
    bare_type_tree_free(node->child);
    ast_free_unattached(node->type);
    POOL_FREE(bare_type_node_t, node);
    node = next;
  }
}

static void bare_member_tree_free(bare_member_node_t* node)
{
  while(node != NULL)
  {
    bare_member_node_t* next = node->next;
    bare_member_tree_free(node->child);
    deferred_reify_free(node->fun);
    POOL_FREE(bare_member_node_t, node);
    node = next;
  }
}

static void bare_member_cache_free(bare_member_cache_t* cache)
{
  while(cache != NULL)
  {
    bare_member_cache_t* next = cache->next;

    if(cache->param_trees != NULL)
    {
      for(size_t i = 0; i < cache->param_count; i++)
        bare_type_tree_free(cache->param_trees[i]);

      ponyint_pool_free_size(cache->param_count * sizeof(bare_type_node_t*),
        cache->param_trees);
    }

    bare_type_tree_free(cache->result_tree);
    POOL_FREE(bare_member_cache_t, cache);
    cache = next;
  }
}

// Re-scopes the returned reification to `scope` so unfolded type aliases can
// be freed by the caller.
static deferred_reification_t* bare_member_fun(ast_t* type, ast_t* scope,
  ast_t* typeargs, const char* name, size_t param_count, pass_opt_t* opt)
{
  ast_t* member = lookup_member_def((ast_t*)ast_data(type), name);

  if((member == NULL) || (ast_id(member) != TK_FUN) ||
    (ast_id(ast_child(member)) != TK_AT))
    return NULL;

  deferred_reification_t* fun = lookup_default_for_cap(type, TK_BOX, name,
    opt);

  if(fun == NULL)
    return NULL;

  if(fun->type_typeargs != NULL)
    ast_set_scope(fun->type_typeargs, scope);

  ast_set_scope(fun->thistype, scope);

  if((ast_id(fun->ast) != TK_FUN) ||
    (ast_id(ast_child(fun->ast)) != TK_AT) ||
    !takes_typearg_count(fun, typeargs) ||
    member_depends_on_ephemeral(type, typeargs) ||
    !bind_and_specialize_member_fun(fun, typeargs, opt) ||
    (ast_childcount(ast_childidx(fun->ast, 3)) != param_count))
  {
    deferred_reify_free(fun);
    return NULL;
  }

  return fun;
}

// Mirrors `type`'s intersections and unions with eligible bare member methods.
// Returns NULL if no member is eligible, if any union arm lacks one, or if
// `budget` runs out (setting `*overflow`).
static bare_member_node_t* bare_member_tree_build(ast_t* type, ast_t* scope,
  ast_t* typeargs, const char* name, size_t param_count, size_t* budget,
  bool* overflow, pass_opt_t* opt)
{
  if(*budget == 0)
  {
    *overflow = true;
    return NULL;
  }

  (*budget)--;

  switch(ast_id(type))
  {
    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return NULL;

      bare_member_node_t* node = bare_member_tree_build(unfolded, scope,
        typeargs, name, param_count, budget, overflow, opt);
      ast_free_unattached(unfolded);
      return node;
    }

    case TK_NOMINAL:
    {
      deferred_reification_t* fun = bare_member_fun(type, scope, typeargs, name,
        param_count, opt);

      if(fun == NULL)
        return NULL;

      bare_member_node_t* node = POOL_ALLOC(bare_member_node_t);
      node->kind = BARE_NODE_LEAF;
      node->fun = fun;
      node->child = NULL;
      node->next = NULL;
      return node;
    }

    case TK_ISECTTYPE:
    case TK_UNIONTYPE:
    {
      bare_node_kind_t kind = (ast_id(type) == TK_ISECTTYPE) ?
        BARE_NODE_ISECT : BARE_NODE_UNION;
      bare_member_node_t* head = NULL;
      bare_member_node_t** tail = &head;

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        bare_member_node_t* sub = bare_member_tree_build(child, scope, typeargs,
          name, param_count, budget, overflow, opt);

        if(*overflow)
        {
          bare_member_tree_free(sub);
          bare_member_tree_free(head);
          return NULL;
        }

        if(sub == NULL)
        {
          if(kind == BARE_NODE_UNION)
          {
            bare_member_tree_free(head);
            return NULL;
          }

          continue;
        }

        if(sub->kind == kind)
        {
          *tail = sub->child;

          while(*tail != NULL)
            tail = &(*tail)->next;

          sub->child = NULL;
          POOL_FREE(bare_member_node_t, sub);
        } else {
          *tail = sub;
          tail = &sub->next;
        }
      }

      if(head == NULL)
        return NULL;

      bare_member_node_t* node = POOL_ALLOC(bare_member_node_t);
      node->kind = kind;
      node->fun = NULL;
      node->child = head;
      node->next = NULL;
      return node;
    }

    default:
      return NULL;
  }
}

static void bare_type_trees_from_member(const bare_member_node_t* node,
  size_t param_count, bare_type_node_t** out_params,
  bare_type_node_t** out_result, pass_opt_t* opt)
{
  switch(node->kind)
  {
    case BARE_NODE_LEAF:
    {
      ast_t* p = ast_child(ast_childidx(node->fun->ast, 3));

      for(size_t i = 0; i < param_count; i++, p = ast_sibling(p))
      {
        bare_type_node_t* t = POOL_ALLOC(bare_type_node_t);
        t->kind = BARE_NODE_LEAF;
        t->type = unfold_owned(deferred_reify_for_check(node->fun,
          ast_type(p), opt));
        t->child = NULL;
        t->next = NULL;
        out_params[i] = t;
      }

      bare_type_node_t* r = POOL_ALLOC(bare_type_node_t);
      r->kind = BARE_NODE_LEAF;
      r->type = unfold_owned(deferred_reify_for_check(node->fun,
        ast_childidx(node->fun->ast, 4), opt));
      r->child = NULL;
      r->next = NULL;
      *out_result = r;
      return;
    }

    case BARE_NODE_ISECT:
    case BARE_NODE_UNION:
    {
      bare_type_node_t* stack_heads[8];
      bare_type_node_t** stack_tails[8];
      bare_type_node_t* stack_subs[8];
      bare_type_node_t** p_heads = (param_count <= 8) ? stack_heads :
        (bare_type_node_t**)ponyint_pool_alloc_size(
          param_count * sizeof(bare_type_node_t*));
      bare_type_node_t*** p_tails = (param_count <= 8) ? stack_tails :
        (bare_type_node_t***)ponyint_pool_alloc_size(
          param_count * sizeof(bare_type_node_t**));
      bare_type_node_t** p_subs = (param_count <= 8) ? stack_subs :
        (bare_type_node_t**)ponyint_pool_alloc_size(
          param_count * sizeof(bare_type_node_t*));

      for(size_t i = 0; i < param_count; i++)
      {
        p_heads[i] = NULL;
        p_tails[i] = &p_heads[i];
      }

      bare_type_node_t* r_head = NULL;
      bare_type_node_t** r_tail = &r_head;

      for(const bare_member_node_t* c = node->child; c != NULL; c = c->next)
      {
        bare_type_node_t* r_sub = NULL;
        bare_type_trees_from_member(c, param_count, p_subs, &r_sub, opt);

        for(size_t i = 0; i < param_count; i++)
        {
          *p_tails[i] = p_subs[i];
          p_tails[i] = &p_subs[i]->next;
        }

        *r_tail = r_sub;
        r_tail = &r_sub->next;
      }

      for(size_t i = 0; i < param_count; i++)
      {
        bare_type_node_t* t = POOL_ALLOC(bare_type_node_t);
        t->kind = node->kind;
        t->type = NULL;
        t->child = p_heads[i];
        t->next = NULL;
        out_params[i] = t;
      }

      bare_type_node_t* r = POOL_ALLOC(bare_type_node_t);
      r->kind = node->kind;
      r->type = NULL;
      r->child = r_head;
      r->next = NULL;
      *out_result = r;

      if(param_count > 8)
      {
        ponyint_pool_free_size(param_count * sizeof(bare_type_node_t*),
          p_heads);
        ponyint_pool_free_size(param_count * sizeof(bare_type_node_t**),
          p_tails);
        ponyint_pool_free_size(param_count * sizeof(bare_type_node_t*),
          p_subs);
      }

      return;
    }

    default:
      pony_assert(0);
      return;
  }
}

static const bare_member_cache_t* bare_member_cache_get(reach_type_t* t,
  reach_method_t* m, const char* name, size_t param_count, pass_opt_t* opt)
{
  pony_assert(m->bare_isect_anchor);

  for(bare_member_cache_t* e = m->bare_members; e != NULL; e = e->next)
  {
    if(e->param_count == param_count)
      return e;
  }

  size_t budget = TYPE_WALK_BUDGET;
  bool overflow = false;
  bare_member_node_t* tree = bare_member_tree_build(t->ast, t->ast,
    m->typeargs, name, param_count, &budget, &overflow, opt);

  if(overflow)
  {
    bare_member_tree_free(tree);
    tree = NULL;
  }

  bare_member_cache_t* e = POOL_ALLOC(bare_member_cache_t);
  e->param_count = param_count;
  e->param_trees = NULL;
  e->result_tree = NULL;

  if(tree != NULL)
  {
    if(param_count > 0)
      e->param_trees = (bare_type_node_t**)ponyint_pool_alloc_size(
        param_count * sizeof(bare_type_node_t*));

    bare_type_trees_from_member(tree, param_count, e->param_trees,
      &e->result_tree, opt);
    bare_member_tree_free(tree);
  }

  e->next = m->bare_members;
  m->bare_members = e;
  return e;
}

typedef enum
{
  CAP_GLB_OK,
  CAP_GLB_INCOMPATIBLE,
  CAP_GLB_UNKNOWN
} cap_glb_status_t;

static cap_glb_status_t isect_cap_glb(ast_t* type, bool* have, token_id* cap,
  token_id* eph, size_t* budget)
{
  if(*budget == 0)
    return CAP_GLB_UNKNOWN;

  (*budget)--;

  switch(ast_id(type))
  {
    case TK_TYPEALIASREF:
    {
      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return CAP_GLB_UNKNOWN;

      cap_glb_status_t r = isect_cap_glb(unfolded, have, cap, eph, budget);
      ast_free_unattached(unfolded);
      return r;
    }

    case TK_NOMINAL:
    {
      token_id c = type_cap(type);
      token_id e = type_eph(type);

      if(!*have)
      {
        cap_aliasing(&c, &e);
        *cap = c;
        *eph = e;
        *have = true;
        return CAP_GLB_OK;
      }

      return cap_glb(cap, eph, c, e) ? CAP_GLB_OK : CAP_GLB_INCOMPATIBLE;
    }

    case TK_ISECTTYPE:
    {
      ast_t* child = ast_child(type);

      if(child == NULL)
        return CAP_GLB_UNKNOWN;

      for(; child != NULL; child = ast_sibling(child))
      {
        cap_glb_status_t r = isect_cap_glb(child, have, cap, eph, budget);

        if(r != CAP_GLB_OK)
          return r;
      }

      return CAP_GLB_OK;
    }

    default:
      return CAP_GLB_UNKNOWN;
  }
}

static bool meet_cap_glb(ast_t* a, ast_t* b, token_id* cap, token_id* eph,
  meet_ctx_t* ctx)
{
  bool have = false;
  size_t budget = TYPE_WALK_BUDGET;
  *cap = TK_NONE;
  *eph = TK_NONE;
  cap_glb_status_t st = isect_cap_glb(a, &have, cap, eph, &budget);

  if(st == CAP_GLB_OK)
    st = isect_cap_glb(b, &have, cap, eph, &budget);

  if(st != CAP_GLB_OK)
  {
    if(st == CAP_GLB_UNKNOWN)
      ctx->overflow = true;

    return false;
  }

  return true;
}

static bool meet_result_disjoint(ast_t* r, ast_t* a, ast_t* b, pass_opt_t* opt)
{
  return (!is_subtype(r, a, NULL, opt) &&
      reach_subtype_never_related(r, a, opt)) ||
    (!is_subtype(r, b, NULL, opt) &&
      reach_subtype_never_related(r, b, opt));
}

// Whether concrete nominal `base` is provably disjoint from `other`.
// Descends into intersections so an ephemeral-dependent sibling does not hide
// a member that is provably disjoint from `base`.
static bool concrete_disjoint_from_other(ast_t* base, ast_t* other,
  size_t* budget, pass_opt_t* opt)
{
  if(*budget == 0)
    return false;

  (*budget)--;

  if(reach_subtype_never_related(base, other, opt))
    return true;

  ast_t* owned = NULL;
  ast_t* u = unfold_borrowed(other, &owned);
  bool disjoint = false;

  if(ast_id(u) == TK_ISECTTYPE)
  {
    for(ast_t* child = ast_child(u); child != NULL; child = ast_sibling(child))
    {
      if(concrete_disjoint_from_other(base, child, budget, opt))
      {
        disjoint = true;
        break;
      }
    }
  }

  ast_free_unattached(owned);
  return disjoint;
}

// Meets concrete nominal `a` with `b` (concrete or abstract). When
// `prune_prim_actor` is true (parameters), drops primitive/actor arms with
// capabilities unconstructible in pure Pony; result narrowing keeps them
// because FFI can forge primitive/actor capabilities.
static ast_t* meet_concrete_with(ast_t* a, ast_t* b, bool prune_prim_actor,
  meet_ctx_t* ctx)
{
  pass_opt_t* opt = ctx->opt;

  if(!is_known(a))
  {
    ctx->overflow = true;
    return NULL;
  }

  ast_t* base = concrete_type(a);

  if(is_concrete(b))
  {
    if(!is_known(b))
    {
      ast_free_unattached(base);
      ctx->overflow = true;
      return NULL;
    }

    ast_t* other_base = concrete_type(b);
    bool sub_ab = is_subtype_ignore_cap(base, other_base, NULL, opt);
    bool sub_ba = is_subtype_ignore_cap(other_base, base, NULL, opt);

    if(!sub_ab && !sub_ba)
    {
      if((ast_data(base) == ast_data(other_base)) &&
        !reach_subtype_never_related(base, other_base, opt) &&
        !reach_subtype_never_related(other_base, base, opt))
        ctx->overflow = true;

      ast_free_unattached(base);
      ast_free_unattached(other_base);
      return NULL;
    }

    // Choose symmetrically between mutually subtype concrete nominals so two
    // equivalent spellings meet to the same AST in either operand order.
    bool pick_other = (!sub_ab && sub_ba) ||
      (sub_ab && sub_ba &&
        (strcmp(genname_written_type(other_base, opt->strtab),
          genname_written_type(base, opt->strtab)) < 0));

    if(pick_other)
    {
      ast_free_unattached(base);
      base = other_base;
    } else {
      ast_free_unattached(other_base);
    }
  } else if(!is_subtype_ignore_cap(base, b, NULL, opt)) {
    size_t budget = TYPE_WALK_BUDGET;

    if(!concrete_disjoint_from_other(base, b, &budget, opt))
      ctx->overflow = true;

    ast_free_unattached(base);
    return NULL;
  }

  token_id cap = TK_NONE;
  token_id eph = TK_NONE;

  if(!meet_cap_glb(a, b, &cap, &eph, ctx))
  {
    ast_free_unattached(base);
    return NULL;
  }

  ast_t* def = (ast_t*)ast_data(base);

  if(prune_prim_actor &&
    ((ast_id(def) == TK_PRIMITIVE) || (ast_id(def) == TK_ACTOR)) &&
    (!reach_can_have_receiver(def, cap) || (eph != TK_NONE)))
  {
    ast_free_unattached(base);
    return NULL;
  }

  ast_t* r = replace_cap_and_ephemeral(base, cap, eph);
  ast_free_unattached(base);

  if(meet_result_disjoint(r, a, b, opt))
  {
    ast_free_unattached(r);
    return NULL;
  }

  return r;
}

static ast_t* meet_call_leaf_ex(ast_t* a, ast_t* b, bool prune_prim_actor,
  meet_ctx_t* ctx)
{
  if(is_concrete(a))
    return meet_concrete_with(a, b, prune_prim_actor, ctx);

  if(is_concrete(b))
    return meet_concrete_with(b, a, prune_prim_actor, ctx);

  token_id cap = TK_NONE;
  token_id eph = TK_NONE;

  if(!meet_cap_glb(a, b, &cap, &eph, ctx))
    return NULL;

  pass_opt_t* opt = ctx->opt;
  ast_t* a_cap = replace_cap_and_ephemeral(a, cap, eph);
  ast_t* b_cap = replace_cap_and_ephemeral(b, cap, eph);
  ast_t* r = type_join(opt, TK_ISECTTYPE, a_cap, b_cap);
  ast_free_unattached(a_cap);
  ast_free_unattached(b_cap);

  if((r != NULL) && meet_result_disjoint(r, a, b, opt))
  {
    ast_free_unattached(r);
    return NULL;
  }

  return r;
}

static ast_t* meet_call_param_leaf(ast_t* a, ast_t* b, meet_ctx_t* ctx)
{
  return meet_call_leaf_ex(a, b, true, ctx);
}

static ast_t* meet_call_result_leaf(ast_t* a, ast_t* b, meet_ctx_t* ctx)
{
  return meet_call_leaf_ex(a, b, false, ctx);
}

#define MEET_MAX_UNION_ARMS 64

static meet_ctx_t make_call_meet_ctx(bool is_param, pass_opt_t* opt)
{
  meet_ctx_t ctx = {
    is_param ? meet_call_param_leaf : meet_call_result_leaf,
    true,
    MEET_MAX_UNION_ARMS,
    (MEET_MAX_UNION_ARMS + 1) * (MEET_MAX_UNION_ARMS + 1),
    false,
    opt
  };
  return ctx;
}

static ast_t* validate_narrowed_type(ast_t* candidate, ast_t* arg,
  ast_t* checked, pass_opt_t* opt)
{
  if((candidate == NULL) ||
    !is_subtype(candidate, checked, NULL, opt) ||
    ((arg != NULL) && !is_subtype(arg, candidate, NULL, opt)))
  {
    ast_free_unattached(candidate);
    return ast_dup(checked);
  }

  return candidate;
}

// Takes ownership of `candidate`.
static ast_t* meet_and_validate_call_type(ast_t* checked, ast_t* candidate,
  ast_t* arg, pass_opt_t* opt)
{
  meet_ctx_t ctx = make_call_meet_ctx(arg != NULL, opt);
  ast_t* narrowed = meet_types_ex(checked, candidate, &ctx);
  ast_free_unattached(candidate);

  if(ctx.overflow)
  {
    ast_free_unattached(narrowed);
    return ast_dup(checked);
  }

  return validate_narrowed_type(narrowed, arg, checked, opt);
}

// Takes ownership of `a` and `b`. Joins matching-arity tuples element-wise so
// a union of intersections keeps an unboxed tuple when every arm narrows to
// the same arity. Sets `*conflict` if `budget` runs out.
static ast_t* join_call_type(ast_t* a, ast_t* b, bool* conflict,
  size_t* budget, pass_opt_t* opt)
{
  if(*budget == 0)
  {
    ast_free_unattached(a);
    ast_free_unattached(b);
    *conflict = true;
    return NULL;
  }

  (*budget)--;

  ast_t* u_a = unfold_owned(a);
  ast_t* u_b = unfold_owned(b);

  if((ast_id(u_a) == TK_TUPLETYPE) && (ast_id(u_b) == TK_TUPLETYPE) &&
    (ast_childcount(u_a) == ast_childcount(u_b)))
  {
    ast_t* tuple = ast_from(u_a, TK_TUPLETYPE);
    size_t count = ast_childcount(u_a);

    for(size_t i = 0; i < count; i++)
    {
      ast_t* elem = join_call_type(ast_pop(u_a), ast_pop(u_b), conflict,
        budget, opt);

      if((elem == NULL) || *conflict)
      {
        ast_free_unattached(elem);
        ast_free_unattached(tuple);
        tuple = NULL;
        break;
      }

      ast_append(tuple, elem);
    }

    ast_free_unattached(u_a);
    ast_free_unattached(u_b);
    return tuple;
  }

  return join_types(u_a, u_b, conflict, opt);
}

static ast_t* project_tuple_type(ast_t* type, size_t arity, size_t index)
{
  ast_t* owned = NULL;
  ast_t* u = unfold_borrowed(type, &owned);
  ast_t* r = ((ast_id(u) == TK_TUPLETYPE) && (ast_childcount(u) == arity)) ?
    unfold_owned(ast_dup(ast_childidx(u, index))) : NULL;
  ast_free_unattached(owned);
  return r;
}

static bare_type_node_t* bare_type_tree_project_tuple(
  const bare_type_node_t* node, size_t arity, size_t index)
{
  if(node == NULL)
    return NULL;

  switch(node->kind)
  {
    case BARE_NODE_LEAF:
    {
      ast_t* elem = project_tuple_type(node->type, arity, index);

      if(elem == NULL)
        return NULL;

      bare_type_node_t* t = POOL_ALLOC(bare_type_node_t);
      t->kind = BARE_NODE_LEAF;
      t->type = elem;
      t->child = NULL;
      t->next = NULL;
      return t;
    }

    case BARE_NODE_ISECT:
    case BARE_NODE_UNION:
    {
      bare_type_node_t* head = NULL;
      bare_type_node_t** tail = &head;

      for(const bare_type_node_t* c = node->child; c != NULL; c = c->next)
      {
        bare_type_node_t* sub = bare_type_tree_project_tuple(c, arity, index);

        if(sub == NULL)
        {
          if(node->kind == BARE_NODE_UNION)
          {
            bare_type_tree_free(head);
            return NULL;
          }

          continue;
        }

        *tail = sub;
        tail = &sub->next;
      }

      if(head == NULL)
        return NULL;

      bare_type_node_t* t = POOL_ALLOC(bare_type_node_t);
      t->kind = node->kind;
      t->type = NULL;
      t->child = head;
      t->next = NULL;
      return t;
    }

    default:
      return NULL;
  }
}

static size_t union_arm_count(ast_t* type)
{
  ast_t* owned = NULL;
  ast_t* u = unfold_borrowed(type, &owned);
  size_t count = (ast_id(u) == TK_UNIONTYPE) ? ast_childcount(u) : 1;
  ast_free_unattached(owned);
  return count;
}

typedef struct narrowed_sort_key_t
{
  size_t arms;
  bool ephem;
  const char* name;
} narrowed_sort_key_t;

static bool narrowed_key_greater(const narrowed_sort_key_t* a,
  const narrowed_sort_key_t* b)
{
  if(a->arms != b->arms)
    return a->arms > b->arms;

  if(a->ephem != b->ephem)
    return a->ephem;

  return strcmp(a->name, b->name) > 0;
}

// Orders intersection constraints by fewest union arms first, non-ephemeral
// types before ephemeral-dependent ones (so provable disjointness prunes
// before indeterminate iso/trn meets), and written type name as a canonical
// tie-breaker independent of intersection member order.
static void sort_narrowed_items(ast_t** items, size_t count, pass_opt_t* opt)
{
  if(count < 2)
    return;

  narrowed_sort_key_t stack_keys[16];
  narrowed_sort_key_t* keys = (count <= 16) ? stack_keys :
    (narrowed_sort_key_t*)ponyint_pool_alloc_size(
      count * sizeof(narrowed_sort_key_t));

  for(size_t i = 0; i < count; i++)
  {
    size_t budget = TYPE_WALK_BUDGET;
    keys[i].arms = union_arm_count(items[i]);
    keys[i].ephem = depends_on_ephemeral(items[i], false, &budget);
    keys[i].name = genname_written_type(items[i], opt->strtab);
  }

  for(size_t i = 1; i < count; i++)
  {
    ast_t* item = items[i];
    narrowed_sort_key_t key = keys[i];
    size_t j = i;

    while((j > 0) && narrowed_key_greater(&keys[j - 1], &key))
    {
      items[j] = items[j - 1];
      keys[j] = keys[j - 1];
      j--;
    }

    items[j] = item;
    keys[j] = key;
  }

  if(count > 16)
    ponyint_pool_free_size(count * sizeof(narrowed_sort_key_t), keys);
}

// Takes ownership of each `members[i]`.
static ast_t* fold_narrowed_isect(ast_t** members, size_t count, ast_t* arg,
  ast_t* checked, pass_opt_t* opt)
{
  size_t total = count + 1;
  ast_t* stack_items[16];
  ast_t** items = (total <= 16) ? stack_items :
    (ast_t**)ponyint_pool_alloc_size(total * sizeof(ast_t*));

  for(size_t i = 0; i < count; i++)
    items[i] = members[i];

  items[count] = ast_dup(checked);
  sort_narrowed_items(items, total, opt);

  ast_t* best = ast_dup(items[0]);
  meet_ctx_t ctx = make_call_meet_ctx(arg != NULL, opt);

  for(size_t i = 1; (i < total) && (best != NULL) && !ctx.overflow; i++)
  {
    ast_t* next = meet_types_ex(best, items[i], &ctx);
    ast_free_unattached(best);
    best = next;
  }

  for(size_t i = 0; i < total; i++)
    ast_free_unattached(items[i]);

  if(total > 16)
    ponyint_pool_free_size(total * sizeof(ast_t*), items);

  if(ctx.overflow)
  {
    ast_free_unattached(best);
    return ast_dup(checked);
  }

  return validate_narrowed_type(best, arg, checked, opt);
}

// Returns NULL when `arg != NULL` and `node` does not accept `arg`.
static ast_t* collect_narrowed_walk(const bare_type_node_t* node, ast_t* arg,
  ast_t* checked, pass_opt_t* opt)
{
  switch(node->kind)
  {
    case BARE_NODE_LEAF:
      if((arg != NULL) && !is_subtype(arg, node->type, NULL, opt))
        return NULL;

      return ast_dup(node->type);

    case BARE_NODE_ISECT:
    {
      size_t n = 0;

      for(const bare_type_node_t* c = node->child; c != NULL; c = c->next)
        n++;

      ast_t* stack_buf[8];
      ast_t** members = (n <= 8) ? stack_buf :
        (ast_t**)ponyint_pool_alloc_size(n * sizeof(ast_t*));
      size_t got = 0;

      for(const bare_type_node_t* c = node->child; c != NULL; c = c->next)
      {
        ast_t* member = collect_narrowed_walk(c, arg, checked, opt);

        if(member != NULL)
          members[got++] = member;
      }

      ast_t* r = (got == 0) ? NULL :
        fold_narrowed_isect(members, got, arg, checked, opt);

      if(n > 8)
        ponyint_pool_free_size(n * sizeof(ast_t*), members);

      return r;
    }

    case BARE_NODE_UNION:
    {
      ast_t* joined = NULL;
      bool conflict = false;
      size_t budget = TYPE_WALK_BUDGET;

      for(const bare_type_node_t* c = node->child; c != NULL; c = c->next)
      {
        ast_t* arm = collect_narrowed_walk(c, arg, checked, opt);

        if(arm == NULL)
        {
          ast_free_unattached(joined);
          return NULL;
        }

        if(joined == NULL)
          joined = arm;
        else if(!conflict)
          joined = join_call_type(joined, arm, &conflict, &budget, opt);
        else
          ast_free_unattached(arm);
      }

      if(conflict || (joined == NULL))
      {
        ast_free_unattached(joined);
        return ast_dup(checked);
      }

      return meet_and_validate_call_type(checked, joined, arg, opt);
    }

    default:
      return ast_dup(checked);
  }
}

static ast_t* collect_narrowed_whole(const bare_type_node_t* node,
  ast_t* u_arg, ast_t* u_checked, pass_opt_t* opt)
{
  ast_t* r = collect_narrowed_walk(node, u_arg, u_checked, opt);

  if(r == NULL)
    return ast_dup(u_checked);

  if(node->kind == BARE_NODE_LEAF)
    return meet_and_validate_call_type(u_checked, r, u_arg, opt);

  return r;
}

// Takes ownership of `whole`. Returns an `arity`-tuple if `whole` is one or a
// union of them, otherwise NULL.
static ast_t* tuple_from_narrowed(ast_t* whole, ast_t* fallback, size_t arity,
  pass_opt_t* opt)
{
  ast_t* u = unfold_owned(whole);

  if((ast_id(u) == TK_TUPLETYPE) && (ast_childcount(u) == arity))
    return u;

  if(ast_id(u) != TK_UNIONTYPE)
  {
    ast_free_unattached(u);
    return NULL;
  }

  for(ast_t* child = ast_child(u); child != NULL; child = ast_sibling(child))
  {
    ast_t* owned = NULL;
    ast_t* arm = unfold_borrowed(child, &owned);
    bool ok = (ast_id(arm) == TK_TUPLETYPE) && (ast_childcount(arm) == arity);
    ast_free_unattached(owned);

    if(!ok)
    {
      ast_free_unattached(u);
      return NULL;
    }
  }

  ast_t* tuple = ast_from(fallback, TK_TUPLETYPE);
  ast_t* fb_child = ast_child(fallback);

  for(size_t i = 0; i < arity; i++, fb_child = ast_sibling(fb_child))
  {
    ast_t* joined = NULL;
    bool conflict = false;
    size_t budget = TYPE_WALK_BUDGET;

    for(ast_t* child = ast_child(u); child != NULL; child = ast_sibling(child))
    {
      ast_t* owned = NULL;
      ast_t* arm = unfold_borrowed(child, &owned);
      ast_t* elem = ast_dup(ast_childidx(arm, i));
      ast_free_unattached(owned);

      if(joined == NULL)
        joined = elem;
      else if(!conflict)
        joined = join_call_type(joined, elem, &conflict, &budget, opt);
      else
        ast_free_unattached(elem);
    }

    if(conflict || (joined == NULL))
    {
      ast_free_unattached(joined);
      joined = ast_dup(fb_child);
    }

    ast_append(tuple, joined);
  }

  ast_free_unattached(u);
  return tuple;
}

static ast_t* collect_narrowed_type_ex(const bare_type_node_t* node,
  ast_t* arg, ast_t* checked, size_t* budget, bool* overflow, pass_opt_t* opt)
{
  if(*budget == 0)
  {
    *overflow = true;
    return NULL;
  }

  (*budget)--;

  if(node == NULL)
    return ast_dup(checked);

  ast_t* u_arg_owned = NULL;
  ast_t* u_checked_owned = NULL;
  ast_t* u_arg = (arg != NULL) ? unfold_borrowed(arg, &u_arg_owned) : NULL;
  ast_t* u_checked = unfold_borrowed(checked, &u_checked_owned);
  ast_t* whole = collect_narrowed_whole(node, u_arg, u_checked, opt);
  ast_t* r = NULL;

  if((ast_id(u_checked) == TK_TUPLETYPE) &&
    ((u_arg == NULL) ||
      ((ast_id(u_arg) == TK_TUPLETYPE) &&
        (ast_childcount(u_arg) == ast_childcount(u_checked)))))
  {
    size_t arity = ast_childcount(u_checked);
    ast_t* refined = tuple_from_narrowed(whole, u_checked, arity, opt);

    if(refined != NULL)
      refined = validate_narrowed_type(refined, u_arg, u_checked, opt);

    ast_t* base = (refined != NULL) ? refined : u_checked;

    if(reach_type_over_limit(base))
    {
      *overflow = true;
    } else {
      r = ast_from(u_checked, TK_TUPLETYPE);
      ast_t* a_child = (u_arg != NULL) ? ast_child(u_arg) : NULL;
      ast_t* c_child = ast_child(base);

      for(size_t i = 0; i < arity; i++, c_child = ast_sibling(c_child))
      {
        bare_type_node_t* proj = bare_type_tree_project_tuple(node, arity, i);
        ast_t* elem = collect_narrowed_type_ex(proj, a_child, c_child, budget,
          overflow, opt);
        bare_type_tree_free(proj);

        if(*overflow)
        {
          ast_free_unattached(elem);
          ast_free_unattached(r);
          r = NULL;
          break;
        }

        ast_append(r, elem);

        if(a_child != NULL)
          a_child = ast_sibling(a_child);
      }
    }

    ast_free_unattached(refined);
  } else {
    r = whole;
  }

  ast_free_unattached(u_arg_owned);
  ast_free_unattached(u_checked_owned);
  return r;
}

// Narrows a bare call's parameter (`arg != NULL`) or result (`arg == NULL`)
// symmetrically across `node`. Runs whole-type narrowing first, then projects
// direct tuple members element-by-element so tuples with disjoint siblings
// still narrow their remaining elements.
static ast_t* collect_narrowed_type(const bare_type_node_t* node, ast_t* arg,
  ast_t* checked, pass_opt_t* opt)
{
  size_t budget = TYPE_WALK_BUDGET;
  bool overflow = false;
  ast_t* r = collect_narrowed_type_ex(node, arg, checked, &budget, &overflow,
    opt);

  if(overflow || (r == NULL))
  {
    ast_free_unattached(r);
    return ast_dup(checked);
  }

  return r;
}

static const char* storage_type_repr(ast_t* type, bool* is_bare_none,
  pass_opt_t* opt)
{
  ast_t* stored = type_with_storage(type, opt);
  ast_t* t = (stored != NULL) ? stored : type;
  const char* mangle = make_type_mangle(t, opt);

  if(is_bare_none != NULL)
    *is_bare_none = is_none(t);

  ast_free_unattached(stored);
  return mangle;
}

static ast_t* reconcile_call_param_ex(ast_t* narrowed, ast_t* checked,
  size_t* budget, bool* overflow, pass_opt_t* opt)
{
  if(*budget == 0)
  {
    *overflow = true;
    return NULL;
  }

  (*budget)--;

  if(type_same_tree(narrowed, checked))
    return ast_dup(checked);

  ast_t* u_narrowed_owned = NULL;
  ast_t* u_checked_owned = NULL;
  ast_t* u_narrowed = unfold_borrowed(narrowed, &u_narrowed_owned);
  ast_t* u_checked = unfold_borrowed(checked, &u_checked_owned);
  ast_t* r = NULL;

  if((ast_id(u_narrowed) == TK_TUPLETYPE) &&
    (ast_id(u_checked) == TK_TUPLETYPE) &&
    (ast_childcount(u_narrowed) == ast_childcount(u_checked)))
  {
    r = ast_from(u_checked, TK_TUPLETYPE);
    ast_t* n_child = ast_child(u_narrowed);
    ast_t* c_child = ast_child(u_checked);

    for(; n_child != NULL;
      n_child = ast_sibling(n_child), c_child = ast_sibling(c_child))
    {
      ast_t* elem = reconcile_call_param_ex(n_child, c_child, budget, overflow,
        opt);

      if(*overflow)
      {
        ast_free_unattached(elem);
        ast_free_unattached(r);
        r = NULL;
        break;
      }

      ast_append(r, elem);
    }
  } else {
    const char* narrowed_mangle = storage_type_repr(u_narrowed, NULL, opt);
    const char* checked_mangle = storage_type_repr(u_checked, NULL, opt);
    r = (narrowed_mangle != checked_mangle) ?
      ast_dup(narrowed) : ast_dup(checked);
  }

  ast_free_unattached(u_narrowed_owned);
  ast_free_unattached(u_checked_owned);
  return r;
}

// Keeps `checked` (or its elements, for matching-arity tuples) whenever
// `narrowed` has the same storage representation, avoiding duplicate parameter
// vtable slots that differ only in tuple element type names.
static ast_t* reconcile_call_param(ast_t* narrowed, ast_t* checked,
  pass_opt_t* opt)
{
  size_t budget = TYPE_WALK_BUDGET;
  bool overflow = false;
  ast_t* r = reconcile_call_param_ex(narrowed, checked, &budget, &overflow,
    opt);

  if(overflow || (r == NULL))
  {
    ast_free_unattached(r);
    return ast_dup(checked);
  }

  return r;
}

// Gives `existing`, t's method with f's mangled name, the result type that a
// call which uses `f` needs. Takes f's combined_result if `existing` has none,
// and returns true then. With `narrow`, a wider one that `existing` has becomes
// narrower. Not for use after reach_finish: code generation assumes that the
// signatures of methods don't change.
static bool share_result(reach_t* r, reach_method_t* existing,
  reach_method_t* f, bool narrow, pass_opt_t* opt)
{
  pony_assert(!r->finished);

  if(!existing->forwarding)
    return false;

  // t can have a forwarding method for a call on a supertype. Without
  // combined_result, codegen takes the result type from `fun`, and that type
  // can have another representation than `result`.
  if(existing->combined_result == NULL)
  {
    existing->combined_result = f->combined_result;
    existing->result = f->result;
    f->combined_result = NULL;
    return true;
  }

  if(!narrow ||
    is_subtype(existing->combined_result, f->combined_result, NULL, opt))
    return false;

  // An earlier `addressof` or supertype-checked call on the same result
  // mangling can leave a wider `combined_result`; refine it (and its reached
  // `result`) to their meet when storage representation and void-None ABI are
  // unchanged.
  ast_t* refined = meet_and_validate_call_type(existing->combined_result,
    ast_dup(f->combined_result), NULL, opt);

  if(is_subtype(refined, f->combined_result, NULL, opt) &&
    !type_same_tree(refined, existing->combined_result) &&
    !reach_type_over_limit(refined))
  {
    bool ex_none = false;
    bool ref_none = false;
    const char* ex_mangle = storage_type_repr(existing->combined_result,
      &ex_none, opt);
    const char* ref_mangle = storage_type_repr(refined, &ref_none, opt);

    if((ex_mangle == ref_mangle) && (ex_none == ref_none))
    {
      ast_set_scope(refined, NULL);
      reach_type_t* ref_type = add_type(r, refined, opt);

      if((ref_type != NULL) && !r->limit_exceeded)
      {
        ast_free_unattached(existing->combined_result);
        existing->combined_result = refined;
        existing->result = ref_type;
        refined = NULL;
      }
    }
  }

  ast_free_unattached(refined);
  return false;
}

static void free_ast_array(ast_t** arr, ast_t** stack, size_t count)
{
  if(arr == NULL)
    return;

  for(size_t i = 0; i < count; i++)
    ast_free_unattached(arr[i]);

  if(arr != stack)
    ponyint_pool_free_size(count * sizeof(ast_t*), arr);
}

// A method of t, not partial, for one call, one value pattern or one `addressof`
// of m. `param` is the first of its `count` parameters. `args` is the
// TK_POSITIONALARGS of a call (in which case `m->bare_isect_anchor` must be
// true), or NULL for a value pattern and for `addressof` (whose C ABI uses exact
// checked types). When `args != NULL`,
// each parameter narrows symmetrically across eligible bare members of
// `t->ast` when doing so changes storage representation (keeping the call's
// checked type otherwise), and the result keeps the narrowed type. Reach adds
// the method to t and its subtypes the first time. Calls and `addressof`s
// whose types give the same mangled name share it.
static reach_method_t* method_with_types(reach_t* r, reach_type_t* t,
  reach_method_t* m, deferred_reification_t* reify, ast_t* args, ast_t* param,
  size_t count, ast_t* result, pass_opt_t* opt)
{
  pony_assert((args == NULL) || m->bare_isect_anchor);

  reach_method_t* f = new_forwarding_method(m);
  f->partial = false;
  f->param_count = count;

  const char* name = ast_name(ast_childidx(f->fun->ast, 1));
  const bare_member_cache_t* cache = (args != NULL) ?
    bare_member_cache_get(t, m, name, count, opt) : NULL;
  bool narrow = (cache != NULL) && (cache->result_tree != NULL);

  if(count > 0)
    f->params = (reach_param_t*)ponyint_pool_alloc_size(
      count * sizeof(reach_param_t));

  enum { STACK_PARAM_COUNT = 8 };
  ast_t* stack_args[STACK_PARAM_COUNT];
  ast_t* stack_checked[STACK_PARAM_COUNT];
  bool need_noalloc_call = !r->finished && !m->conflict &&
    uses_member_noalloc(t) && (count > 0);
  bool need_args = (need_noalloc_call || narrow) && (args != NULL) &&
    (count > 0);
  ast_t** arg_types = NULL;
  ast_t** checked_types = NULL;

  if(need_args)
    arg_types = (count <= STACK_PARAM_COUNT) ? stack_args :
      (ast_t**)ponyint_pool_alloc_size(count * sizeof(ast_t*));

  if(need_noalloc_call)
    checked_types = (count <= STACK_PARAM_COUNT) ? stack_checked :
      (ast_t**)ponyint_pool_alloc_size(count * sizeof(ast_t*));

  ast_t* arg_node = need_args ? ast_child(args) : NULL;

  for(size_t i = 0; i < count; i++)
  {
    ast_t* checked = deferred_reify_for_check(reify, ast_childidx(param, 1),
      opt);
    ast_t* type = checked;

    if(arg_types != NULL)
    {
      pony_assert(arg_node != NULL);

      // An omitted argument has no type to narrow the parameter's with.
      if(ast_id(arg_node) == TK_OMITTEDARG)
        arg_types[i] = NULL;
      else
        arg_types[i] = deferred_reify_for_check(reify, ast_type(arg_node), opt);

      arg_node = ast_sibling(arg_node);
    }

    if(narrow && (arg_types[i] != NULL))
    {
      ast_t* narrowed = collect_narrowed_type(cache->param_trees[i],
        arg_types[i], checked, opt);
      type = reconcile_call_param(narrowed, checked, opt);

      if(reach_type_over_limit(type))
      {
        ast_free_unattached(type);
        type = ast_dup(checked);
      }

      ast_free_unattached(narrowed);

      if(checked_types != NULL)
        checked_types[i] = checked;
      else
        ast_free_unattached(checked);
    } else if(checked_types != NULL) {
      checked_types[i] = ast_dup(checked);
    }

    f->params[i].name = ast_name(ast_child(param));
    set_param_type(r, &f->params[i], type, true, opt);
    param = ast_sibling(param);
  }

  ast_t* checked_result = deferred_reify_for_check(reify, result, opt);

  if(narrow)
  {
    // Result mangling omits nominal/tuple-element type names, so keeping the
    // full narrowed result preserves subtype precision for finish_call_result
    // without creating extra vtable slots.
    ast_t* narrowed = collect_narrowed_type(cache->result_tree, NULL,
      checked_result, opt);

    if(reach_type_over_limit(narrowed))
    {
      ast_free_unattached(narrowed);
      f->combined_result = checked_result;
    } else {
      ast_free_unattached(checked_result);
      f->combined_result = narrowed;
    }
  } else {
    f->combined_result = checked_result;
  }

  ast_set_scope(f->combined_result, NULL);
  f->result = add_type(r, f->combined_result, opt);
  make_mangled_name(f, opt);
  f->full_name = genname_method(t->name, f->mangled_name, opt->strtab);

  reach_method_name_t* n = reach_method_name(t, name);
  size_t index = HASHMAP_UNKNOWN;
  reach_method_t* existing = reach_mangled_get(&n->r_mangled, f, &index);
  bool add = existing == NULL;
  bool promoted = false;

  if(existing == NULL)
  {
    reach_mangled_putindex(&n->r_mangled, f, index);
  } else {
    // Only mutate `existing` during reachability; once reach_finish() has run,
    // codegen assumes reachable types and method signatures are frozen.
    if(!r->finished)
    {
      promoted = share_result(r, existing, f, args != NULL, opt);
    }

    for(size_t i = 0; i < f->param_count; i++)
      ast_free_unattached(f->params[i].ast);

    reach_mangled_free(f);
    f = existing;

    if(r->finished)
    {
      free_ast_array(arg_types, stack_args, count);
      free_ast_array(checked_types, stack_checked, count);
      return f;
    }
  }

  if(f->forwarding)
  {
    if(!f->noalloc && !m->conflict && uses_member_noalloc(t))
    {
      // Re-evaluate `noalloc` for this call site even on an existing
      // forwarding method (when `!add && !promoted`), since a later call site
      // with the same mangling can still prove `noalloc`.
      if(count > 0)
      {
        noalloc_call_site_t call = {arg_types, checked_types, args, reify,
          args != NULL};
        pony_assert(call.checked_types != NULL);
        pony_assert(!call.is_call || (call.arg_types != NULL));
        f->noalloc = members_guarantee_noalloc(t, f, n, &call, opt);
      } else {
        f->noalloc = members_guarantee_noalloc(t, f, n, NULL, opt);
      }

      if(f->noalloc)
        add = true;
    } else if(promoted && f->noalloc) {
      // Setting `combined_result` on an existing forwarding method enables
      // subtype `noalloc` propagation, so re-walk subtypes.
      add = true;
    }
  }

  free_ast_array(arg_types, stack_args, count);
  free_ast_array(checked_types, stack_checked, count);

  // Union and intersection forwarding methods compute `f->noalloc` directly
  // above; skipping `converts_like` keeps `m->noalloc` from overriding a
  // call-site rejection (such as `addressof` `WRITE` auto-recovery).
  if(f->forwarding && !m->bare_isect_anchor && !uses_member_noalloc(t) &&
    m->noalloc && (f->converts_like == NULL) && same_conversions(f, m, opt))
  {
    f->converts_like = m;
    add = true;
  }

  if(add && !r->limit_exceeded)
    add_rmethod_to_subtypes(r, t, n, f, opt);

  return f;
}

reach_method_t* reach_funptr_method(reach_t* r, reach_type_t* t,
  reach_method_t* m, deferred_reification_t* reify, ast_t* address,
  pass_opt_t* opt)
{
  // A bare lambda is the function itself.
  if(m == t->bare_method)
    return m;

  // `m` can be bare when the method that the type checker used isn't, or the
  // other way around, if the members of an intersection differ in that. Then no
  // object satisfies that intersection.
  reach_method_ref_t ref = reach_method_ref(reify, ast_child(address), opt);
  deferred_reification_t* checked = lookup_call(opt, ref.receiver,
    ast_type(ref.receiver), ref.name, method_ref_typeargs(ast_child(address)),
    false, true);
  pony_assert(checked != NULL);
  bool bare = ast_id(ast_child(checked->ast)) == TK_AT;
  deferred_reify_free(checked);
  reach_method_ref_free(&ref);

  if(bare != (m->cap == TK_AT))
  {
    pony_assert(!m->bare_isect_anchor);
    return m;
  }

  // The type of the function pointer is a bare lambda type. If the method isn't
  // bare, the lambda type's first parameter is the receiver.
  ast_t* type = deferred_reify(reify, ast_type(address), opt);
  deferred_reification_t* fun = lookup_try(opt, NULL, type,
    stringtab(opt->strtab, "apply"), true);
  pony_assert(fun != NULL);

  AST_GET_CHILDREN(fun->ast, cap, id, typeparams, params, result);
  size_t receivers = bare ? 0 : 1;
  reach_method_t* f = method_with_types(r, t, m, fun, NULL,
    ast_childidx(params, receivers), ast_childcount(params) - receivers, result,
    opt);
  deferred_reify_free(fun);
  ast_free_unattached(type);
  return f;
}

reach_method_t* reach_bare_call_method(reach_t* r, reach_type_t* t,
  reach_method_t* m, deferred_reification_t* reify, ast_t* call,
  pass_opt_t* opt)
{
  if(!m->bare_isect_anchor)
    return m;

  AST_GET_CHILDREN(ast_type(ast_child(call)), cap, typeparams, params, result);
  size_t count = ast_childcount(params);

  return method_with_types(r, t, m, reify, ast_childidx(call, 1),
    ast_child(params), count, result, opt);
}

static size_t omitted_count(ast_t* positional)
{
  size_t count = 0;

  for(ast_t* arg = ast_child(positional); arg != NULL; arg = ast_sibling(arg))
  {
    if(ast_id(arg) == TK_OMITTEDARG)
      count++;
  }

  return count;
}

// The name of the method that a call of `m` with the arguments `positional`
// uses. Two calls share a method if they have arguments for the same
// parameters. The number of parameters of the methods that run doesn't matter.
static const char* omits_name(reach_method_t* m, ast_t* positional,
  pass_opt_t* opt)
{
  printbuf_t* buf = printbuf_new();
  printbuf(buf, "%s$$p", m->name);
  size_t i = 0;

  for(ast_t* arg = ast_child(positional); arg != NULL; arg = ast_sibling(arg))
  {
    if(ast_id(arg) != TK_OMITTEDARG)
      printbuf(buf, __zu "$", i);

    i++;
  }

  const char* name = stringtab(opt->strtab, buf->m);
  printbuf_free(buf);
  return name;
}

reach_method_t* reach_call_method(reach_t* r, reach_type_t* t,
  reach_method_t* m, ast_t* positional, pass_opt_t* opt)
{
  pony_assert(!m->bare_isect_anchor);
  size_t omitted = omitted_count(positional);

  // If no call can run m, code generation doesn't get to the default arguments.
  if((omitted == 0) || m->conflict)
    return m;

  pony_assert(ast_childcount(positional) == m->param_count);

  if(!is_abstract(t))
  {
    size_t i = 0;

    for(ast_t* arg = ast_child(positional); arg != NULL;
      arg = ast_sibling(arg))
    {
      if((ast_id(arg) == TK_OMITTEDARG) && !r->finished)
        add_default_arg_method(r, t, m, i, opt);

      i++;
    }

    return m;
  }

  reach_method_t* f = new_forwarding_method(m);
  f->name = omits_name(m, positional, opt);
  f->omits = true;
  f->param_count = m->param_count - omitted;

  if(f->param_count > 0)
  {
    f->params = (reach_param_t*)ponyint_pool_alloc_size(
      f->param_count * sizeof(reach_param_t));
    f->present = (size_t*)ponyint_pool_alloc_size(
      f->param_count * sizeof(size_t));
    size_t i = 0;
    size_t next = 0;

    for(ast_t* arg = ast_child(positional); arg != NULL;
      arg = ast_sibling(arg))
    {
      if(ast_id(arg) != TK_OMITTEDARG)
      {
        f->params[next] = m->params[i];
        f->present[next++] = i;
      }

      i++;
    }
  }

  f->result = m->result;
  f->combined_result = reach_declared_result(m, opt);
  ast_set_scope(f->combined_result, NULL);
  make_mangled_name(f, opt);
  f->full_name = genname_method(t->name, f->mangled_name, opt->strtab);

  reach_method_name_t* n = reach_method_name(t,
    ast_name(ast_childidx(f->fun->ast, 1)));
  size_t index = HASHMAP_UNKNOWN;
  reach_method_t* existing = reach_mangled_get(&n->r_mangled, f, &index);

  if(existing == NULL)
  {
    pony_assert(!r->finished);
    reach_mangled_putindex(&n->r_mangled, f, index);
    add_rmethod_to_subtypes(r, t, n, f, opt);
    return f;
  }

  if(!r->finished && share_result(r, existing, f, true, opt))
    add_rmethod_to_subtypes(r, t, n, existing, opt);

  reach_mangled_free(f);
  return existing;
}

reach_method_t* reach_pattern_eq_method(reach_t* r, reach_type_t* t,
  token_id cap, deferred_reification_t* reify, ast_t* pattern, pass_opt_t* opt)
{
  reach_method_t* m = reach_method(t, cap, stringtab(opt->strtab, "eq"), NULL,
    opt);

  if((m == NULL) || !m->bare_isect_anchor)
    return m;

  // The members of the intersection can have different types for the parameter.
  // The pattern was checked with this one.
  BUILD(params, pattern,
    NODE(TK_PARAMS,
      NODE(TK_PARAM,
        ID("that")
        TREE(reach_pattern_eq_type(reify, pattern, opt))
        NONE)));
  ast_t* result = type_builtin(opt, pattern, "Bool");
  reach_method_t* f = method_with_types(r, t, m, reify, NULL,
    ast_child(params), 1, result, opt);
  ast_free_unattached(result);
  ast_free_unattached(params);
  return f;
}

reach_method_ref_t reach_method_ref(deferred_reification_t* reify,
  ast_t* method_ref, pass_opt_t* opt)
{
  ast_t* unqualified = method_ref_unqualified(method_ref);
  AST_GET_CHILDREN(unqualified, receiver, method);

  reach_method_ref_t ref;
  ref.receiver = receiver;
  ref.name = ast_name(method);
  ref.typeargs = NULL;

  if(unqualified != method_ref)
    ref.typeargs = deferred_reify(reify, ast_childidx(method_ref, 1), opt);

  ast_t* type = deferred_reify(reify, ast_type(receiver), opt);

  // In a constructor call on a type parameter, the receiver is the type
  // argument. Code generation can't make an object of a union, so make one of
  // the equal types. The type arguments above keep the union: the caller names
  // the method's types with it.
  if((ast_id(unqualified) == TK_NEWREF) ||
    (ast_id(unqualified) == TK_NEWBEREF))
  {
    ast_t* member = equal_union_member(type, opt);

    if(member != NULL)
    {
      ast_free_unattached(type);
      type = member;
    }
  }

  ref.receiver_type = method_ref_effective_receiver_type(method_ref, type,
    opt);

  if(ref.receiver_type != type)
    ast_free_unattached(type);

  return ref;
}

void reach_method_ref_free(reach_method_ref_t* ref)
{
  ast_free_unattached(ref->receiver_type);
  ast_free_unattached(ref->typeargs);
}

reach_method_name_t* reach_method_name(reach_type_t* t, const char* name)
{
  reach_method_name_t k;
  k.name = name;
  size_t index = HASHMAP_UNKNOWN;
  return reach_method_names_get(&t->methods, &k, &index);
}

uint32_t reach_vtable_index(reach_type_t* t, const char* name, pass_opt_t* opt)
{
  reach_method_t* m = reach_method(t, TK_NONE, name, NULL, opt);

  if(m == NULL)
    return (uint32_t)-1;

  pony_assert(!m->bare_isect_anchor);
  return m->vtable_index;
}

bool reach_method_is_partial(reach_method_t* m)
{
  pony_assert(!m->bare_isect_anchor);
  pony_assert(m->fun != NULL);
  pony_assert(!m->partial || (m->cap != TK_AT));
  return m->partial;
}

bool reach_can_have_receiver(ast_t* def, token_id cap)
{
  switch(ast_id(def))
  {
    case TK_PRIMITIVE:
      return (cap == TK_VAL) || (cap == TK_BOX) || (cap == TK_TAG);

    case TK_ACTOR:
      return (cap == TK_REF) || (cap == TK_BOX) || (cap == TK_TAG);

    default:
      return true;
  }
}

bool reach_method_needs_ffi(reach_type_t* t, reach_method_t* m)
{
  // A bare method has no receiver.
  return (ast_id(t->ast) == TK_NOMINAL) && (m->cap != TK_AT) &&
    !reach_can_have_receiver((ast_t*)ast_data(t->ast), m->cap);
}

reach_method_t* reach_method_for_slot(reach_type_t* t, const char* name,
  reach_method_t* m)
{
  pony_assert(!m->bare_isect_anchor);
  reach_method_name_t* n = reach_method_name(t, name);

  if(n == NULL)
    return NULL;

  size_t index = HASHMAP_UNKNOWN;
  return reach_mangled_get(&n->r_mangled, m, &index);
}

bool reach_params_same_representation(reach_method_t* a, reach_method_t* b)
{
  pony_assert(!a->bare_isect_anchor && !b->bare_isect_anchor);

  if(a->param_count != b->param_count)
    return false;

  for(size_t i = 0; i < a->param_count; i++)
  {
    if(strcmp(a->params[i].type->mangle, b->params[i].type->mangle) != 0)
      return false;
  }

  return true;
}

bool reach_method_is_bare_void(reach_method_t* m)
{
  pony_assert(!m->bare_isect_anchor);
  return (m->cap == TK_AT) && is_none(m->result->ast);
}

// Whether a type that the concrete type lists after `is`, directly or through
// another listed type, is a subtype of the abstract type, alone or together
// with the others. The program may never reach those types: a value can pass
// to the abstract type through a type parameter constrained by one of them,
// or through a trait's default method. With `any_form`, the types can be in any
// of their forms, as is_subtype_in_any_form checks them.
static bool has_provided_sub(ast_t* concrete, ast_t* abstract, bool any_form,
  pass_opt_t* opt)
{
  ast_t* provided = ast_from(concrete, TK_ISECTTYPE);
  subtype_append_provided(concrete, provided, opt);

  for(ast_t* p = ast_child(provided); p != NULL; p = ast_sibling(p))
  {
    ast_t* r_p = replace_cap_and_ephemeral(p, TK_REF, TK_NONE);
    ast_replace(&p, r_p);
  }

  bool ok = false;
  bool undecided = false;

  for(ast_t* p = ast_child(provided); (p != NULL) && !ok; p = ast_sibling(p))
  {
    ok = is_subtype(p, abstract, NULL, opt) ||
      (any_form && is_subtype_in_any_form(p, abstract, &undecided, opt));
  }

  if(!ok && (ast_childcount(provided) > 1))
  {
    ok = is_subtype(provided, abstract, NULL, opt) ||
      (any_form && is_subtype_in_any_form(provided, abstract, &undecided, opt));
  }

  ast_free(provided);
  return ok;
}

// Whether the abstract type is a supertype of the concrete type through a third
// type: one that reach recorded as a supertype of the concrete type, or that it
// lists after `is`, and that is a subtype of the abstract type. Reach's checks
// or the concrete type's declaration establish each of those, so this holds by
// transitivity, even where the direct check ends without an answer.
static bool has_supertype_sub(reach_type_t* concrete, reach_type_t* abstract,
  pass_opt_t* opt)
{
  size_t i = HASHMAP_BEGIN;
  reach_type_t* super;

  while((super = reach_type_cache_next(&concrete->match_supertypes, &i)) !=
    NULL)
  {
    if((super != abstract) && is_subtype(super->ast, abstract->ast, NULL, opt))
      return true;
  }

  return has_provided_sub(concrete->ast, abstract->ast, false, opt);
}

// As has_supertype_sub, but for an edge that a match doesn't use. It also uses
// the supertypes with such an edge, and every form of the types.
static bool has_supertype_sub_for_calls(reach_type_t* concrete,
  reach_type_t* abstract, pass_opt_t* opt)
{
  size_t i = HASHMAP_BEGIN;
  reach_type_t* super;

  while((super = reach_type_cache_next(&concrete->subtypes, &i)) != NULL)
  {
    bool undecided = false;

    if((super != abstract) && (is_subtype(super->ast, abstract->ast, NULL,
      opt) || is_subtype_for_calls(super, abstract, &undecided, opt)))
      return true;
  }

  return has_provided_sub(concrete->ast, abstract->ast, true, opt);
}

// Adds an edge for each pending pair that needs one, and returns whether it
// added any. With `matches`, it adds the edges that a match uses too, and
// otherwise the edges that are only for calls.
static bool add_pending_edges(reach_t* r, bool matches, pass_opt_t* opt)
{
  bool added = false;

  // add_subtype_edge can reach new types, and their checks can append to the
  // list, so the loop reads the count and the pair each time.
  for(size_t i = 0; (i < r->pending_count) && !r->limit_exceeded; i++)
  {
    reach_pending_pair_t pair = r->pending[i];
    edge_kind_t current = edge_kind(pair.abstract, pair.concrete);
    edge_kind_t kind = EDGE_NONE;

    if(matches)
    {
      if(pair.stopped && (current < EDGE_MATCH) &&
        has_supertype_sub(pair.concrete, pair.abstract, opt))
        kind = EDGE_MATCH;
    } else if((current == EDGE_NONE) && (pair.calls ||
      has_supertype_sub_for_calls(pair.concrete, pair.abstract, opt))) {
      kind = EDGE_CALLS;
    }

    if(kind > current)
    {
      add_subtype_edge(r, pair.abstract, pair.concrete, kind, opt);
      added = true;
    }
  }

  return added;
}

static void use_parts(reach_t* r, reach_type_t* t, pass_opt_t* opt);

// Calls use_parts for each tuple in `type`, a union with the capabilities of
// its members. A union in it is only a way to write more members.
static void use_tuples(reach_t* r, ast_t* type, pass_opt_t* opt)
{
  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    ast_t* member = (ast_id(child) == TK_TYPEALIASREF) ?
      typealias_unfold(child) : child;

    if((member != NULL) && (ast_id(member) == TK_UNIONTYPE))
    {
      use_tuples(r, member, opt);
    }
    else if((member != NULL) && (ast_id(member) == TK_TUPLETYPE))
    {
      reach_type_t* m = reach_type(r, member, opt);

      if(m != NULL)
        use_parts(r, m, opt);
    }

    if(member != child)
      ast_free_unattached(member);
  }
}

// Sets `used` for the types of the fields of a used type, and of the elements
// of a used tuple or a tuple in a used union.
static void use_parts(reach_t* r, reach_type_t* t, pass_opt_t* opt)
{
  if(t->parts_used)
    return;

  t->used = true;
  t->parts_used = true;

  for(uint32_t i = 0; i < t->field_count; i++)
  {
    if(t->fields[i].type != NULL)
      use_parts(r, t->fields[i].type, opt);
  }

  // The name of a tuple has the capabilities of its elements, which t->ast
  // doesn't keep.
  if(t->underlying == TK_UNIONTYPE)
    use_tuples(r, t->ast_cap, opt);
}

// The first two used types, by name, that a check without an answer compares. A
// program can have many such pairs for one reason, so reach reports only one.
typedef struct first_pair_t
{
  reach_t* r;
  ast_t* program;
  pass_opt_t* opt;
  bool parts_known;
  reach_type_t* a;
  reach_type_t* b;
} first_pair_t;

static void add_undecided(first_pair_t* first, reach_type_t* a,
  reach_type_t* b)
{
  if(!first->parts_known)
  {
    first->parts_known = true;
    size_t i = HASHMAP_BEGIN;
    reach_type_t* t;

    while((t = reach_types_next(&first->r->types, &i)) != NULL)
    {
      if(t->used)
        use_parts(first->r, t, first->opt);
    }
  }

  if(!a->used || !b->used)
    return;

  if(first->a != NULL)
  {
    int order = strcmp(a->name, first->a->name);

    if(order == 0)
      order = strcmp(b->name, first->b->name);

    if(order >= 0)
      return;
  }

  first->a = a;
  first->b = b;
}

static void add_undecided_identity(reach_type_t* a, reach_type_t* b, void* arg)
{
  if(strcmp(a->name, b->name) > 0)
    add_undecided((first_pair_t*)arg, b, a);
  else
    add_undecided((first_pair_t*)arg, a, b);
}

// Whether the file that ast comes from is under the program's own folder.
static bool in_program_folder(ast_t* ast, ast_t* program)
{
  source_t* source = ast_source(ast);

  if((source == NULL) || (source->file == NULL))
    return false;

  const char* folder = module_path(ast_child(program));
  size_t len = strlen(folder);
  return (strncmp(source->file, folder, len) == 0) &&
    ((source->file[len] == '/') || (source->file[len] == '\\'));
}

// The error is at the first type, unless only the second is in the program's
// own folder. The first use of a type such as U8 is in the standard library.
static void report_undecided(first_pair_t* first, const char* fmt)
{
  pass_opt_t* opt = first->opt;
  const char* a = ast_print_type_no_cap(first->a->ast, opt->strtab);
  const char* b = ast_print_type_no_cap(first->b->ast, opt->strtab);
  bool at_b = !in_program_folder(first->a->ast, first->program) &&
    in_program_folder(first->b->ast, first->program);

  type_forms_t forms;
  type_forms_init(&forms, first->a->ast, first->b->ast);
  bool too_many_forms = forms.incomplete;
  type_forms_done(&forms);

  ast_error(opt->check.errors, at_b ? first->b->ast : first->a->ast, fmt, a, b);
  ast_t* other = at_b ? first->a->ast : first->b->ast;
  const char* other_name = at_b ? a : b;

  if(too_many_forms)
  {
    ast_error_continue(opt->check.errors, other,
      "%s is here. The type arguments of the two types together hold more than "
      "%d iso or trn types, or a type alias that is recursive or nests too "
      "deeply and holds one", other_name, TYPE_FORMS_MAX);
  } else {
    ast_error_continue(opt->check.errors, other,
      "%s is here. The comparison never ends, takes too many steps, or depends "
      "on its own result, or ponyc can't tell whether a method of the one and "
      "a method of the other are ever chosen for the same types", other_name);
  }
}

// Reports a used concrete type that might be a subtype of a used abstract type,
// or two used concrete types that might be one type. Without an answer, a call
// could have no method to run, and a match could take the wrong case.
static void report_undecided_pair(reach_t* r, ast_t* program, pass_opt_t* opt)
{
  first_pair_t first = {r, program, opt, false, NULL, NULL};

  for(size_t i = 0; i < r->pending_count; i++)
  {
    reach_pending_pair_t* pair = &r->pending[i];

    if((pair->undecided && !reach_matches(pair->abstract, pair->concrete)) ||
      (pair->calls_undecided &&
      !reach_has_subtype(pair->abstract, pair->concrete)))
      add_undecided(&first, pair->concrete, pair->abstract);
  }

  if(first.a != NULL)
  {
    report_undecided(&first, "cannot decide whether %s is a subtype of %s, and "
      "the program uses both");
    return;
  }

  type_identities_undecided(r->identities, add_undecided_identity, &first);

  if(first.a != NULL)
    report_undecided(&first, "cannot decide whether %s and %s are the same "
      "type, and the program uses both");
}

// Reports the error of report_shared_default for the calls on the abstract type
// `t`.
static void check_shared_defaults(reach_type_t* t, pass_opt_t* opt)
{
  size_t i = HASHMAP_BEGIN;
  reach_method_name_t* n;

  while((n = reach_method_names_next(&t->methods, &i)) != NULL)
  {
    size_t j = HASHMAP_BEGIN;
    reach_method_t* m;

    while((m = reach_mangled_next(&n->r_mangled, &j)) != NULL)
    {
      // Without a combined_result, m is for calls on another type, such as an
      // intersection that has t as a member. An object of a subtype of t isn't
      // always the receiver of such a call, and then its method only traps.
      if(!m->omits || (m->combined_result == NULL))
        continue;

      size_t k = HASHMAP_BEGIN;
      reach_type_t* sub;

      while((sub = reach_type_cache_next(&t->subtypes, &k)) != NULL)
      {
        // Skip a subtype that a match on t doesn't accept. It's a subtype of t
        // only for type arguments that the program doesn't use.
        if(is_abstract(sub) || !reach_matches(t, sub))
          continue;

        reach_method_t* own = reach_method(sub, m->cap, n->name, m->typeargs,
          opt);

        if(!own_can_run(own, opt))
          continue;

        size_t p = missing_default(own, m);

        if(p != REACH_OMITTED)
        {
          report_shared_default(sub->typeargs_differ ? sub : t, own, p, opt);
          return;
        }
      }
    }
  }
}

void reach_finish(reach_t* r, ast_t* program, pass_opt_t* opt)
{
  pass_timers_start(opt->timers, PASS_TIMERS_PROGRAM_MOD, pass_name(PASS_REACH));

  // The edges for calls come after everything else that the program reaches
  // (check_subtype_edge).
  while(!r->limit_exceeded && (add_pending_edges(r, true, opt) ||
    add_pending_edges(r, false, opt)))
    handle_method_stack(r, opt);

  if(!r->limit_exceeded)
  {
    report_undecided_pair(r, program, opt);

    size_t i = HASHMAP_BEGIN;
    reach_type_t* t;

    while(r->any_typeargs_differ && ((t = reach_types_next(&r->types, &i)) !=
      NULL))
    {
      if(is_abstract(t))
        check_shared_defaults(t, opt);
    }
  }

  r->finished = true;
  subtype_kept_stop();
  pass_timers_stop(opt->timers, PASS_TIMERS_PROGRAM_MOD, pass_name(PASS_REACH));
}

bool reach_limit_exceeded(reach_t* r)
{
  return r->limit_exceeded;
}

void reach_dump(reach_t* r)
{
  printf("REACH\n");

  size_t i = HASHMAP_BEGIN;
  reach_type_t* t;

  while((t = reach_types_next(&r->types, &i)) != NULL)
  {
    printf("  %d: %s, %s\n", t->type_id, t->name, t->mangle);
    size_t j = HASHMAP_BEGIN;
    reach_method_name_t* n;

    printf("    is_trait: %s\n", (t->is_trait)?"true":"false");
    printf("    can_be_boxed: %s\n", (t->can_be_boxed)?"true":"false");

    printf("    vtable: %d\n", t->vtable_size);

    while((n = reach_method_names_next(&t->methods, &j)) != NULL)
    {
      size_t k = HASHMAP_BEGIN;
      reach_method_t* m;

      while((m = reach_mangled_next(&n->r_mangled, &k)) != NULL)
        printf("      %d: %s\n", m->vtable_index, m->mangled_name);
    }

    j = HASHMAP_BEGIN;
    reach_type_t* t2;

    while((t2 = reach_type_cache_next(&t->subtypes, &j)) != NULL)
    {
      printf("    %s\n", t2->name);
    }
  }

  printf("  Total Type Count: %d\n", r->total_type_count);
}
