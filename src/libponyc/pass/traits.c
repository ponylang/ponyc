#include "traits.h"
#include "flatten.h"
#include "../type/viewpoint.h"
#include "mutation.h"
#include "sugar.h"
#include "names.h"
#include "scope.h"
#include "expr.h"
#include "../expr/lambda.h"
#include "../ast/token.h"
#include "../ast/astbuild.h"
#include "../ast/id.h"
#include "../pkg/package.h"
#include "../pkg/program.h"
#include "../type/alias.h"
#include "../type/assemble.h"
#include "../type/guard.h"
#include "../type/subtype.h"
#include "../type/reify.h"
#include "../type/typeparam.h"
#include "../type/type_pairs.h"
#include "../type/typealias.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include "../type/cap.h"
#include <string.h>


/** The following defines how we determine the signature and body to use for
 * some method M in type T.
 * Note that the flatten pass will already have ensured that provides types
 * contain only traits and interfaces, and converted those to lists.
 *
 * 1. Explicit.
 *    If T provides an explicit definition of M we use that, including the body
 *    defined. If T provides a signature and no body, then T.M has no body,
 *    even if a body is available from some other source.
 * 2. Compatible inheritance.
 *    If T gets an M from either (1) or (2) then we use "compatible"
 *    inheritance.
 *    Each M from T's provides list must be a supertype of T.M.
 *    Any default bodies of M from the provides list are ignored, even if T.M
 *    has no body.
 * 3. Identical inheritance.
 *    If T does NOT get an M from either (1) or (2) then we use "identical"
 *    inheritance.
 *    All Ms from T's provides list must have identical signatures (with type
 *    parameter capability and ephemerality changes agreeing across every
 *    capability permitted by the constraint), and the same annotations except
 *    for nodoc.
 *    Default arguments can differ, but not in whether a parameter has one, or
 *    has `= __loc`.
 *    If all Ms come from the same written method then T.M uses its body, if it
 *    has one.
 *    If they come from different ones and any of them has a body then T.M is
 *    body ambiguous.
 *    If any types in T's provides list are body ambiguous for M then T.M is
 *    body ambiguous.
 *    An iftype specialization with AST_FLAG_CANT_RUN doesn't make one
 *    without that flag body ambiguous.
 * 4. Required body.
 *    If T is a concrete type then M must have a body. It is an error if it has
 *    no body or is body ambiguous. The exceptions are the methods that
 *    can_lack_body accepts.
 *    If T is a trait or interface then it is fine for M to have no body or be
 *    body ambiguous.
 *
 * Throughout the processing of type T each method in T has a method_t struct
 * which is stored in the data field of the method node. Some of the
 * information stored is only used to generate helpful error messages.
 *
 * Once processing of T is finished these are freed and the data field is set
 * to the body donor, ie the type in which the body actually used was defined.
 * This can be used in later passes to determine the source of a method body.
 * For an inherited method with no body, it is set to the type the method's
 * signature is written in, so the signature and its default arguments are
 * checked there. A body ambiguous method takes its signature from the first
 * type that T took it from. For a method that T writes without a body, it is
 * set to T.
 * After the expr pass, a trait or interface also has no body for a method that
 * it takes under two sets of type arguments (attach_body). The data field still
 * has the donor of the body.
 */

typedef struct method_t
{
  ast_t* body_donor;  // Type body was defined in. NULL if we have no body.
  ast_t* written_in;  // Type the signature is written in. NULL if local.
  ast_t* trait_ref;
  bool local_define;
  bool failed;
} method_t;

// A copy of a trait's member, for a type that provides the trait.
typedef struct provided_copy_t
{
  ast_t* method;
  ast_t* member;
} provided_copy_t;


static bool trait_entity(ast_t* entity, pass_opt_t* options);

static void local_types(ast_t* ast);
static ast_t* provided_template(ast_t* member);
static bool is_trait_literal_class(ast_t* entity, pass_opt_t* opt);
static bool is_concrete_entity(ast_t* entity);
static bool add_methodgroup_from_trait(ast_t* entity, ast_t* group,
  ast_t* trait_ref, provided_copy_t* copies, size_t count,
  bool use_semantic_guard_match, pass_opt_t* opt);

// The name of a type as an error message shows it: "an object literal" for a
// type the compiler made from one.
static const char* provider_name(ast_t* entity)
{
  const char* name = ast_name(ast_child(entity));

  if(is_name_internal_test(name))
    return "an object literal";

  return name;
}


// Report whether the given node is a method.
static bool is_method(ast_t* ast)
{
  pony_assert(ast != NULL);

  token_id variety = ast_id(ast);
  return (variety == TK_BE) || (variety == TK_FUN) || (variety == TK_NEW);
}


// The source that decides which written method `entity`'s inherited `method`
// is: the first with a body, or else the first that `entity` took. If the
// method is body ambiguous, no body counts. NULL if the method has no source.
static method_source_t* deciding_source(ast_t* entity, ast_t* method)
{
  method_source_t* first = program_method_sources(entity, method);

  if(!ast_checkflag(method, AST_FLAG_AMBIGUOUS))
  {
    for(method_source_t* s = first; s != NULL; s = s->next)
    {
      if(s->body)
        return s;
    }
  }

  return first;
}


// The written method that `entity`'s `method` is, or NULL if a method has no
// source. If the method is body ambiguous, it's the one that the first source
// leads to.
static ast_t* written_method(ast_t* entity, ast_t* method)
{
  while(ast_data(method) != entity)
  {
    method_source_t* s = deciding_source(entity, method);

    if(s == NULL)
      return NULL;

    entity = (ast_t*)ast_data(s->entry);
    method = s->member;
  }

  return method;
}


// Attach a new method_t structure to the given method.
static method_t* attach_method_t(ast_t* method)
{
  pony_assert(method != NULL);

  method_t* p = POOL_ALLOC(method_t);
  p->body_donor = NULL;
  p->written_in = NULL;
  p->trait_ref = NULL;
  p->local_define = false;
  p->failed = false;

  ast_setdata(method, p);
  return p;
}


// Setup a method_t structure for each method in the given type.
static void setup_one_method(ast_t* entity, ast_t* method)
{
  method_t* info = attach_method_t(method);
  info->local_define = true;

  if(ast_id(ast_childidx(method, 7)) != TK_NONE)
    info->body_donor = entity;
}

// Set up a method_t structure for a method that `entity` takes from the trait
// that `trait_ref` names, and record its source. `member` is the method of the
// trait that `method` is a copy of.
static void setup_inherited_method(ast_t* entity, ast_t* method,
  ast_t* trait_ref, ast_t* member)
{
  ast_t* donor = (ast_t*)ast_data(method);
  method_t* info = attach_method_t(method);
  info->written_in = donor;
  info->trait_ref = trait_ref;
  bool has_body = ast_id(ast_childidx(method, 7)) != TK_NONE;

  if(has_body)
    info->body_donor = donor;

  program_set_method_source(entity, method, trait_ref, member, has_body);

  if(program_method_has_deferred_clash(entity, member))
    program_set_method_deferred_clash(entity, method);
}

static void setup_local_methods(ast_t* ast)
{
  pony_assert(ast != NULL);

  ast_t* members = ast_childidx(ast, 4);
  pony_assert(members != NULL);

  for(ast_t* p = ast_child(members); p != NULL; p = ast_sibling(p))
  {
    if(is_method(p))
    {
      program_set_local_method(ast, p);
      setup_one_method(ast, p);
    }
    else if(ast_id(p) == TK_METHODGROUP)
    {
      for(ast_t* m = ast_child(p); m != NULL; m = ast_sibling(m))
      {
        program_set_local_method(ast, m);
        setup_one_method(ast, m);
      }
    }
  }
}


// Whether a concrete type accepts `method` in a TK_METHODGROUP without a body.
static bool can_lack_body(ast_t* method)
{
  return (ast_checkflag(method, AST_FLAG_OVERRIDDEN_DEFAULT) != 0) ||
    (ast_checkflag(method, AST_FLAG_CANT_RUN) != 0);
}

static bool finish_method(ast_t* entity, ast_t* method, pass_opt_t* opt,
  const mutation_type_policy_t* policy)
{
  method_t* info = (method_t*)ast_data(method);
  pony_assert(info != NULL);
  ast_t* body_donor = info->body_donor;

  // An inherited method with no body has its signature, default arguments
  // included, checked once, where it is written.
  if(body_donor == NULL)
    body_donor = info->written_in;

  POOL_FREE(method_t, info);

  if(body_donor == NULL)
    body_donor = entity;

  ast_setdata(method, body_donor);
  return (policy == NULL) || mutation_resolve_method(opt, policy, method);
}

static bool finish_methods(ast_t* entity, pass_opt_t* opt, bool composed)
{
  pony_assert(entity != NULL);

  ast_t* members = ast_childidx(entity, 4);
  pony_assert(members != NULL);

  mutation_type_policy_t type_policy = mutation_type_policy(entity);
  const mutation_type_policy_t* policy = composed ? &type_policy : NULL;
  bool ok = composed;
  for(ast_t* p = ast_child(members); p != NULL; p = ast_sibling(p))
  {
    if(is_method(p))
    {
      if(!finish_method(entity, p, opt, policy))
        ok = false;
    }
    else if(ast_id(p) == TK_METHODGROUP)
    {
      for(ast_t* m = ast_child(p); m != NULL; m = ast_sibling(m))
      {
        if(!finish_method(entity, m, opt, policy))
          ok = false;
      }
    }
  }

  return ok;
}


typedef enum
{
  COMPARE_EXACT,
  // COMPARE_EXACT, and also how the types are written: a redundant union or an
  // alias's default type argument differs from the type it was reduced to.
  COMPARE_AS_WRITTEN,
  COMPARE_GUARDS,
  COMPARE_INHERITED_SIGNATURE,
  // Like COMPARE_INHERITED_SIGNATURE, but requires exact cap_changes_equal on
  // TK_TYPEPARAMREF (not constraint-dependent cap_param_equal).
  COMPARE_EXACT_CAP_CHANGES
} signature_comparison_t;

static bool compare_nodes(type_pairs_t* pairs, ast_t* sig_a, ast_t* sig_b,
  signature_comparison_t comparison);

typedef struct compare_env_t
{
  type_pairs_t* pairs;
  signature_comparison_t comparison;
} compare_env_t;

static bool compare_type(ast_t* a, ast_t* b, void* env)
{
  compare_env_t* e = (compare_env_t*)env;
  return compare_nodes(e->pairs, a, b, e->comparison);
}

// Whether every child of `a` matches a distinct child of `b`, in any order.
// Taking the first unused matching child is correct only because the
// comparison is an equivalence relation.
static bool compare_unordered_children(type_pairs_t* pairs, ast_t* a,
  ast_t* b, signature_comparison_t comparison)
{
  size_t count = ast_childcount(a);
  if(count != ast_childcount(b))
    return false;

  if(count == 0)
    return true;

  bool* used = (bool*)ponyint_pool_alloc_size(count * sizeof(bool));
  memset(used, 0, count * sizeof(bool));
  bool ok = true;

  for(ast_t* a_child = ast_child(a); ok && (a_child != NULL);
    a_child = ast_sibling(a_child))
  {
    bool found = false;
    size_t i = 0;
    for(ast_t* b_child = ast_child(b); b_child != NULL;
      b_child = ast_sibling(b_child), i++)
    {
      if(!used[i] && compare_nodes(pairs, a_child, b_child, comparison))
      {
        used[i] = true;
        found = true;
        break;
      }
    }

    ok = found;
  }

  ponyint_pool_free_size(count * sizeof(bool), used);
  return ok;
}

// Whether a comparison of guards looks at what `type` stands for.
static bool opens_in_guard(ast_t* type)
{
  return (ast_id(type) == TK_TYPEALIASREF) || viewpoint_can_open(type);
}

// Append to `to` copies of the members of the union or intersection `type`,
// taking the members of a member of the same kind instead of it, including
// one that an alias or a viewpoint gives. A member that is the same tree as one
// already appended is left out.
static void append_guard_members(ast_t* to, ast_t* type)
{
  for(ast_t* m = ast_child(type); m != NULL; m = ast_sibling(m))
  {
    if(ast_id(m) == ast_id(to))
    {
      append_guard_members(to, m);
      continue;
    }

    if(opens_in_guard(m))
    {
      ast_t* unfolded = viewpoint_or_alias_open(m, NULL);

      if((unfolded != NULL) && (ast_id(unfolded) == ast_id(to)))
      {
        append_guard_members(to, unfolded);
        ast_free_unattached(unfolded);
        continue;
      }

      if(unfolded != NULL)
        ast_free_unattached(unfolded);
    }

    bool repeated = false;

    for(ast_t* prev = ast_child(to); !repeated && (prev != NULL);
      prev = ast_sibling(prev))
      repeated = type_same_tree(prev, m);

    if(!repeated)
      ast_append(to, ast_dup(m));
  }
}

// Whether every member of `a` is equal to a member of `b`. With `swap`, `a` is
// from the second of the types that are being compared.
static bool compare_guard_members(type_pairs_t* pairs, ast_t* a, ast_t* b,
  bool swap)
{
  for(ast_t* m = ast_child(a); m != NULL; m = ast_sibling(m))
  {
    bool found = false;

    for(ast_t* n = ast_child(b); !found && (n != NULL); n = ast_sibling(n))
      found = compare_nodes(pairs, swap ? n : m, swap ? m : n, COMPARE_GUARDS);

    if(!found)
      return false;
  }

  return true;
}

// Compare two types in guards, by what they stand for if opens_in_guard holds
// for one, or else by the members of the two unions or intersections. The
// members can be written in any order, and nested in a type of the same kind,
// directly, through an alias or through a viewpoint.
static bool compare_guard_types(type_pairs_t* pairs, ast_t* sig_a,
  ast_t* sig_b)
{
  if(type_same_tree(sig_a, sig_b))
    return true;

  bool equal;

  if(type_pairs_find(pairs, sig_a, sig_b, &equal))
    return equal;

  // A recursive alias can get back to this pair, which is then taken as equal.
  type_pair_t* before = pairs->equal;
  type_pairs_add(pairs, sig_a, sig_b, true);

  bool a_opens = opens_in_guard(sig_a);
  bool b_opens = opens_in_guard(sig_b);
  ast_t* a;
  ast_t* b;
  bool r;

  if(a_opens || b_opens)
  {
    a = a_opens ? viewpoint_or_alias_open(sig_a, NULL) : sig_a;
    b = b_opens ? viewpoint_or_alias_open(sig_b, NULL) : sig_b;
    r = (a != NULL) && (b != NULL) &&
      compare_nodes(pairs, a, b, COMPARE_GUARDS);
  } else {
    a = ast_from(sig_a, ast_id(sig_a));
    b = ast_from(sig_b, ast_id(sig_b));
    append_guard_members(a, sig_a);
    append_guard_members(b, sig_b);
    r = compare_guard_members(pairs, a, b, false) &&
      compare_guard_members(pairs, b, a, true);
  }

  if((a != sig_a) && (a != NULL))
    ast_free_unattached(a);
  if((b != sig_b) && (b != NULL))
    ast_free_unattached(b);

  if(!r)
  {
    type_pairs_drop_equal(pairs, before);
    type_pairs_add(pairs, sig_a, sig_b, false);
  }

  return r;
}

static bool compare_nodes(type_pairs_t* pairs, ast_t* sig_a, ast_t* sig_b,
  signature_comparison_t comparison);

static bool compare_typeparamref_caps(type_pairs_t* pairs, ast_t* sig_a,
  ast_t* sig_b, signature_comparison_t comparison)
{
  // Cached capabilities depend on when enclosing type arguments and guards are
  // applied. COMPARE_INHERITED_SIGNATURE compares constraints separately, so
  // compare parameter changes here.
  if((comparison == COMPARE_INHERITED_SIGNATURE) ||
    (comparison == COMPARE_GUARDS))
    return cap_param_equal(sig_a, sig_b);

  if(comparison == COMPARE_EXACT_CAP_CHANGES)
    return cap_changes_equal(sig_a, sig_b);

  // Two references to one parameter. The name each was written with can differ
  // once a narrowing of it has been substituted.
  return compare_nodes(pairs, ast_childidx(sig_a, 1),
      ast_childidx(sig_b, 1), comparison) &&
    compare_nodes(pairs, ast_childidx(sig_a, 2),
      ast_childidx(sig_b, 2), comparison);
}

static bool compare_nodes(type_pairs_t* pairs, ast_t* sig_a, ast_t* sig_b,
  signature_comparison_t comparison)
{
  if(sig_a == NULL && sig_b == NULL)
    return true;

  if(sig_a == NULL || sig_b == NULL)
    return false;

  // A guard tests types, not how they are spelled: a type alias or a viewpoint
  // in a guard matches the type it stands for. Two references to the same
  // alias first try direct child comparison and fall back to unfolding when
  // capabilities or type arguments differ.
  bool same_alias_guard = (comparison == COMPARE_GUARDS) &&
    (ast_id(sig_a) == TK_TYPEALIASREF) &&
    (ast_id(sig_b) == TK_TYPEALIASREF) &&
    (ast_data(sig_a) == ast_data(sig_b));

  if((comparison == COMPARE_GUARDS) &&
    (opens_in_guard(sig_a) || opens_in_guard(sig_b)) &&
    !same_alias_guard)
    return compare_guard_types(pairs, sig_a, sig_b);

  token_id a_id = ast_id(sig_a);

  if(a_id != ast_id(sig_b))
    return false;

  if((comparison == COMPARE_AS_WRITTEN) &&
    (((ast_checkflag(sig_a, AST_FLAG_WRITTEN_AS_UNION) != 0) !=
      (ast_checkflag(sig_b, AST_FLAG_WRITTEN_AS_UNION) != 0)) ||
    ((ast_checkflag(sig_a, AST_FLAG_DEFAULT_TYPEARG) != 0) !=
      (ast_checkflag(sig_b, AST_FLAG_DEFAULT_TYPEARG) != 0))))
    return false;

  switch(a_id)
  {
    case TK_BE:
    case TK_FUN:
    case TK_NEW:
    {
      // Check children 0-4 (cap, id, typeparams, params, result) and child 6
      // (can_error). Skip child 5 (guard) — it distinguishes specializations,
      // not conforming signatures.
      ast_t* a_child = ast_child(sig_a);
      ast_t* b_child = ast_child(sig_b);

      for(int i = 0; i < 7; i++)
      {
        if(a_child == NULL || b_child == NULL)
          return false;

        if(i != 5 && !compare_nodes(pairs, a_child, b_child, comparison))
          return false;

        a_child = ast_sibling(a_child);
        b_child = ast_sibling(b_child);
      }

      return true;
    }

    case TK_STRING:
    case TK_ID:
    {
      // Can't just use strcmp, string literals may contain \0s.
      size_t a_len = ast_name_len(sig_a);
      size_t b_len = ast_name_len(sig_b);

      if(a_len != b_len)
        return false;

      const char* a_text = ast_name(sig_a);
      const char* b_text = ast_name(sig_b);

      for(size_t i = 0; i < a_len; i++)
      {
        if(a_text[i] != b_text[i])
          return false;
      }

      return true;
    }

    case TK_INT:
    case TK_ARGINDEX: return lexint_cmp(ast_int(sig_a), ast_int(sig_b)) == 0;
    case TK_CAPENTRY: return cap_entry_same(sig_a, sig_b);
    case TK_FLOAT:   return ast_float(sig_a) == ast_float(sig_b);

    case TK_IFTYPEGUARD:
      // The narrowed type parameter bindings are derived from the operands.
      return compare_nodes(pairs, ast_child(sig_a), ast_child(sig_b),
        COMPARE_GUARDS) && compare_nodes(pairs, ast_childidx(sig_a, 1),
        ast_childidx(sig_b, 1), COMPARE_GUARDS);

    case TK_IFTYPEGUARD_AND:
    case TK_IFTYPEGUARD_OR:
      // The clauses of an `and` or an `or` can be written in any order.
      return compare_unordered_children(pairs, sig_a, sig_b, COMPARE_GUARDS);

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      if(comparison == COMPARE_GUARDS)
        return compare_guard_types(pairs, sig_a, sig_b);
      break;

    case TK_PARAM:
      // A call that omits an argument runs the default of the object's own
      // method, so two inherited defaults can differ. A type that combines
      // them only needs to know if there is a default, and if it's `__loc`.
      if((comparison == COMPARE_INHERITED_SIGNATURE) ||
        (comparison == COMPARE_EXACT_CAP_CHANGES))
        return (param_default_kind(sig_a) == param_default_kind(sig_b)) &&
          compare_nodes(pairs, ast_child(sig_a), ast_child(sig_b),
            comparison) &&
          compare_nodes(pairs, ast_childidx(sig_a, 1), ast_childidx(sig_b, 1),
            comparison);

      break;

    case TK_TYPEPARAM:
      // Two methods' own type parameters match by position, whatever their
      // names: compare the constraint and the default only.
      return compare_nodes(pairs, ast_childidx(sig_a, 1),
          ast_childidx(sig_b, 1), comparison) &&
        compare_nodes(pairs, ast_childidx(sig_a, 2),
          ast_childidx(sig_b, 2), comparison);

    case TK_TYPEPARAMREF:
    {
      ast_t* root_a = typeparam_root((ast_t*)ast_data(sig_a));
      ast_t* root_b = typeparam_root((ast_t*)ast_data(sig_b));
      if(((comparison == COMPARE_EXACT) ||
        (comparison == COMPARE_AS_WRITTEN)) && (root_a != root_b))
        return false;

      if((root_a != NULL) && (root_a == root_b))
        return compare_typeparamref_caps(pairs, sig_a, sig_b, comparison);

      if(root_a != root_b)
      {
        // References to the two methods' own type parameters match by
        // position.
        typeparam_match_t match = typeparam_method_refs_compare(sig_a, sig_b);
        if(match != TYPEPARAM_MATCH_NEITHER_METHOD)
        {
          if(match != TYPEPARAM_MATCH_SAME)
            return false;

          return compare_typeparamref_caps(pairs, sig_a, sig_b, comparison);
        }
      }
      break;
    }

    case TK_NOMINAL:
    case TK_TYPEALIASREF:
      if(ast_data(sig_a) != ast_data(sig_b))
        return false;

      if(((comparison == COMPARE_GUARDS) ||
        (comparison == COMPARE_INHERITED_SIGNATURE) ||
        (comparison == COMPARE_EXACT_CAP_CHANGES)) &&
        (a_id == TK_NOMINAL) && (ast_data(sig_a) != NULL) &&
        (ast_id((ast_t*)ast_data(sig_a)) != TK_TYPE))
      {
        // The resolved definition identifies the nominal type. The written
        // module qualifier is only used in diagnostics. A concrete type's
        // capability is the one its recorded changes give. For inherited
        // signatures, match cap_param_equal so concrete reifications agree
        // with generic ones.
        token_id cap_a = type_cap(sig_a);
        token_id eph_a = type_eph(sig_a);
        token_id cap_b = type_cap(sig_b);
        token_id eph_b = type_eph(sig_b);

        if((comparison == COMPARE_INHERITED_SIGNATURE) ||
          (comparison == COMPARE_GUARDS))
        {
          cap_aliasing(&cap_a, &eph_a);
          cap_aliasing(&cap_b, &eph_b);
        }

        return compare_nodes(pairs, ast_childidx(sig_a, 2),
            ast_childidx(sig_b, 2), comparison) &&
          (cap_a == cap_b) &&
          (!cap_tracks_eph(cap_a) || (eph_a == eph_b));
      }

      break;

    case TK_ARROW:
    {
      compare_env_t env = {pairs, comparison};

      if(!viewpoint_arrow_same_marks(sig_a, sig_b, compare_type, &env))
        return false;
      break;
    }

    default:
      break;
  }

  ast_t* a_child = ast_child(sig_a);
  ast_t* b_child = ast_child(sig_b);

  while(a_child != NULL && b_child != NULL)
  {
    if(!compare_nodes(pairs, a_child, b_child, comparison))
      return same_alias_guard ? compare_guard_types(pairs, sig_a, sig_b) :
        false;

    a_child = ast_sibling(a_child);
    b_child = ast_sibling(b_child);
  }

  if(a_child != NULL || b_child != NULL)
    return same_alias_guard ? compare_guard_types(pairs, sig_a, sig_b) : false;

  return true;
}

static bool compare_signature_nodes(ast_t* sig_a, ast_t* sig_b,
  signature_comparison_t comparison)
{
  type_pairs_t pairs;
  memset(&pairs, 0, sizeof(type_pairs_t));
  bool r = compare_nodes(&pairs, sig_a, sig_b, comparison);
  type_pairs_free(&pairs);
  return r;
}


static bool is_receiver_param(ast_t* typeparam, ast_t* scope)
{
  ast_t* members = ast_nearest(scope, TK_MEMBERS);
  ast_t* root_params = ast_parent(typeparam_root(typeparam));
  return members != NULL && root_params != NULL &&
    ast_parent(root_params) == ast_parent(members);
}

static bool narrows_receiver_param(ast_t* typeparam, ast_t* scope)
{
  return typeparam_origin(typeparam) != NULL &&
    is_receiver_param(typeparam, scope);
}

static bool has_structural_constraints(ast_t* ast)
{
  switch(ast_id(ast))
  {
    case TK_ISECTTYPE:
    case TK_UNIONTYPE:
      return true;
    default:
      return false;
  }
}

static void preserve_narrowed_constraint(ast_t** astp, ast_t* donor)
{
  ast_t* ast = *astp;
  if(ast_id(ast) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(ast);
    if(def == NULL || !narrows_receiver_param(def, donor) ||
      typeparam_constraint(ast) == NULL)
      return;

    ast_t* constraint = ast_dup(ast_childidx(def, 1));
    preserve_narrowed_constraint(&constraint, donor);

    // The type parameter has to be first. use_narrowed_typeargs in reify.c uses
    // the first member as the type argument. If the condition came first, code
    // generation would use the wrong type for the value.
    BUILD(intersection, ast,
      NODE(TK_ISECTTYPE,
        TREE(ast_dup(ast))
        TREE(constraint)));
    ast_replace(astp, intersection);
  } else if(has_structural_constraints(ast)) {
    for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
      preserve_narrowed_constraint(&child, donor);
  }
}

static bool preserve_narrowed_constraints(ast_t* ast, ast_t* donor)
{
  ast_t* store = typeparam_narrowing_store(ast);
  ast_t* first = store == NULL ? NULL : ast_child(store);
  bool has_narrowings = first != NULL;
  for(ast_t* narrowed = first;
    narrowed != NULL; narrowed = ast_sibling(narrowed))
  {
    if(!is_receiver_param(narrowed, donor))
      continue;

    // Inheritance can substitute one receiver parameter for several trait
    // parameters. Copy the referenced narrowings before they can become
    // references back to the same parameter.
    ast_t* constraint = ast_childidx(narrowed, 1);
    preserve_narrowed_constraint(&constraint, donor);
  }

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    if(preserve_narrowed_constraints(child, donor))
      has_narrowings = true;
  }
  return has_narrowings;
}

// A checked body's expression types refer to the narrowings its iftypes
// declare. Before the trait's parameters are substituted, make each such
// reference the intersection of the parameter and its narrowed constraint, so
// the substituted type keeps what the narrowing provided.
// Only expression types change: the type nodes written in the code, such as
// an iftype's subject, keep naming the parameter. Within an expression type,
// a reference at the top or in a union or intersection changes; one in a type
// argument does not: changing it would make instantiations grow.
static void preserve_narrowed_types(ast_t* ast, ast_t* donor)
{
  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
    preserve_narrowed_types(child, donor);

  ast_t* type = ast_type(ast);
  if(type != NULL)
    preserve_narrowed_constraint(&type, donor);
}

static void reify_narrowed_params(ast_t* ast, ast_t* typeparams,
  ast_t* typeargs, bool bare_only, pass_opt_t* opt)
{
  ast_t* store = typeparam_narrowing_store(ast);

  for(ast_t* narrowed = store == NULL ? NULL : ast_child(store);
    narrowed != NULL; narrowed = ast_sibling(narrowed))
  {
    ast_t* root = typeparam_root(narrowed);
    ast_t* param = ast_child(typeparams);
    ast_t* arg = ast_child(typeargs);
    for(; param != NULL; param = ast_sibling(param), arg = ast_sibling(arg))
    {
      if(typeparam_root(param) != root || ast_id(arg) != TK_TYPEPARAMREF)
        continue;

      // Rebind a trait parameter's narrowing onto the type parameter in the
      // type argument only if narrowing the argument narrows that type
      // parameter. Narrowing `T ref`, as in `Base[T ref, T]`, doesn't narrow
      // `T`. Narrowing `T!` or `T^` does: see typeparam_narrow_argument. With
      // `bare_only`, those are skipped too. A reference to the narrowing would
      // become `T` without the `!` or `^`.
      if(!cap_series_only_modifiers(arg) ||
        (bare_only && type_has_eph_modifier(arg)))
        continue;

      ast_t* target = typeparam_root((ast_t*)ast_data(arg));
      ast_set_name(ast_child(narrowed), ast_name(ast_child(target)),
        opt->strtab);
      ast_setdata(narrowed, target);
      typeparam_narrow_argument(narrowed, arg, opt);
      break;
    }
  }

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
    reify_narrowed_params(child, typeparams, typeargs, bare_only, opt);
}

// Whether no two type arguments are the same type parameter.
static bool distinct_param_args(ast_t* typeargs)
{
  for(ast_t* a = ast_child(typeargs); a != NULL; a = ast_sibling(a))
  {
    if(ast_id(a) != TK_TYPEPARAMREF)
      continue;

    ast_t* root = typeparam_root((ast_t*)ast_data(a));

    for(ast_t* b = ast_sibling(a); b != NULL; b = ast_sibling(b))
    {
      if((ast_id(b) == TK_TYPEPARAMREF) &&
        (typeparam_root((ast_t*)ast_data(b)) == root))
        return false;
    }
  }

  return true;
}

static void narrow_signature_type(ast_t* type, ast_t* typeparams,
  ast_t* guard)
{
  // One of the method's own type parameters can still have the capability that
  // its constraint has in the trait. This also drops a narrowing of one, so it
  // comes first.
  guard_rebind_method_typeparams(type, typeparams, typeparams);
  guard_narrow_type(type, guard);
}

// Narrow the parameter types and the result of `method` with its guard. The
// constraints of its type parameters stay as they are. In `[X: P]` with the
// guard `P <: X`, a narrowed P in the constraint would be a constraint that
// refers to itself. A default argument stays too, because an iftype in it has
// its own narrowings.
static void narrow_signature(ast_t* method)
{
  ast_t* typeparams = ast_childidx(method, 2);
  ast_t* params = ast_childidx(method, 3);
  ast_t* guard = ast_childidx(method, 5);

  if(ast_id(guard) == TK_NONE)
    return;

  for(ast_t* p = ast_child(params); p != NULL; p = ast_sibling(p))
    narrow_signature_type(ast_childidx(p, 1), typeparams, guard);

  narrow_signature_type(ast_childidx(method, 4), typeparams, guard);
}

// Returns NULL on failure or cycle; caller frees `*owned_out`, not the return
// value.
static ast_t* unfold_arrow_right_end(ast_t* type, ast_t** owned_out)
{
  *owned_out = NULL;
  alias_memo_t* seen = NULL;
  ast_t* base = type;

  while(base != NULL)
  {
    if(ast_id(base) == TK_ARROW)
      base = viewpoint_right_end(base);

    if((base == NULL) || (ast_id(base) != TK_TYPEALIASREF))
      break;

    const void* ignored = NULL;

    if(alias_memo_get(seen, base, &ignored))
    {
      base = NULL;
      break;
    }

    alias_memo_add(&seen, base, NULL);
    ast_t* next = typealias_unfold(base);
    ast_free_unattached(*owned_out);
    *owned_out = next;
    base = next;
  }

  alias_memo_free(seen);
  return base;
}

static bool arrow_right_end_is_none(ast_t* arrow)
{
  ast_t* owned = NULL;
  ast_t* end = unfold_arrow_right_end(arrow, &owned);
  bool ok = (end != NULL) && (ast_id(end) == TK_NOMINAL) && is_none(end);
  ast_free_unattached(owned);
  return ok;
}

static void maybe_sugar_deferred_none_return(ast_t* method, ast_t* reified,
  bool checked, pass_opt_t* opt)
{
  if(checked || (reified == NULL) || (ast_id(method) != TK_FUN) ||
    (ast_id(ast_childidx(reified, 7)) == TK_NONE))
    return;

  ast_t* reified_result = ast_childidx(reified, 4);

  if(ast_id(reified_result) == TK_NOMINAL)
  {
    if(!is_none(reified_result))
      return;
  } else if(ast_id(reified_result) != TK_TYPEALIASREF) {
    return;
  }

  ast_t* orig_result = ast_childidx(method, 4);

  if(!flatten_type_may_have_deferred_arrow(orig_result))
    return;

  bool deferred_arrow_result = false;

  if(ast_id(orig_result) == TK_ARROW)
  {
    deferred_arrow_result = arrow_right_end_is_none(orig_result);
  } else if(ast_id(orig_result) == TK_TYPEALIASREF) {
    ast_t* unfolded = typealias_unfold(orig_result);

    if(unfolded != NULL)
    {
      deferred_arrow_result =
        ((ast_id(unfolded) == TK_NOMINAL) && is_none(unfolded)) ||
        ((ast_id(unfolded) == TK_ARROW) &&
          viewpoint_arrow_origin_deferred_in_flatten(unfolded) &&
          arrow_right_end_is_none(unfolded));
      ast_free_unattached(unfolded);
    }
  }

  if(deferred_arrow_result)
    sugar_fun_body(reified, opt);
}

static ast_t* reify_provides_type(ast_t* entity, ast_t* method,
  ast_t* trait_ref, bool checked, pass_opt_t* opt)
{
  pony_assert(entity != NULL);
  pony_assert(method != NULL);
  pony_assert(trait_ref != NULL);

  // Apply the type args (if any) from the trait reference to the type
  // parameters from the trait definition.
  ast_t* trait_def = (ast_t*)ast_data(trait_ref);
  pony_assert(trait_def != NULL);
  ast_t* type_args = ast_childidx(trait_ref, 2);
  ast_t* type_params = ast_childidx(trait_def, 1);

  if(!reify_defaults(type_params, type_args, true, opt))
    return NULL;

  ast_t* copy = ast_dup_closed(method);

  // Whether a type parameter of the method is constructable doesn't depend on
  // the trait's type arguments.
  for(ast_t* p = ast_child(ast_childidx(copy, 2)); p != NULL;
    p = ast_sibling(p))
  {
    if(ast_type(p) == NULL)
      typeparam_record_written(p, ast_childidx(p, 1));
  }

  // A narrowing of a trait parameter keeps its constraint when the argument is
  // a type parameter, or, for a checked body being attached or a class made
  // from a literal written in a trait's own methods, mentions one: the branch
  // is decided per instantiation, and its checked code relies on the narrowing.
  bool provided = checked || is_trait_literal_class(entity, opt);

  for(ast_t* arg = ast_child(type_args); arg != NULL; arg = ast_sibling(arg))
  {
    if((ast_id(arg) == TK_TYPEPARAMREF) ||
      (provided && type_mentions_typeparam(arg)))
    {
      if(provided)
      {
        // In a provided body, a narrowing of a parameter whose argument is a
        // type parameter Y, with no capability, `!` or `^` on it, becomes Y's
        // narrowing, so its checked types say "Y narrowed" rather than an
        // intersection with Y. When one Y stands for several parameters, their
        // narrowings can't all become Y's, and the intersections stay.
        // deferred_reify replaces them unless Y's type argument is a trait, an
        // interface or an intersection.
        if(distinct_param_args(type_args))
          reify_narrowed_params(copy, type_params, type_args, true, opt);

        preserve_narrowed_types(copy, method);
      }

      bool has_narrowings = preserve_narrowed_constraints(copy, method);
      ast_t* reified = reify(copy, type_params, type_args, opt, false);
      if(has_narrowings)
        reify_narrowed_params(reified, type_params, type_args, false, opt);

      // The type arguments that reify put into the signature aren't narrowed.
      if(provided && (reified != NULL))
        narrow_signature(reified);

      maybe_sugar_deferred_none_return(method, reified, checked, opt);
      return reified;
    }
  }

  ast_t* reified = reify(copy, type_params, type_args, opt, false);
  maybe_sugar_deferred_none_return(method, reified, checked, opt);
  return reified;
}


// Find the method with the specified name in the given entity.
// Find only methods, ignore fields.
// Return the method with the specified name or NULL if not found.
static ast_t* find_method(ast_t* entity, const char* name)
{
  pony_assert(entity != NULL);
  pony_assert(name != NULL);

  ast_t* method = ast_get(entity, name);

  if(method == NULL)
    return NULL;

  if(is_method(method) || (ast_id(method) == TK_METHODGROUP))
    return method;

  return NULL;
}


static bool check_behaviour_allowed(ast_t* entity, ast_t* trait_ref,
  ast_t* basis_method, const char* name, pass_opt_t* opt)
{
  if(ast_id(basis_method) != TK_BE)
    return true;

  const char* kind;

  switch(ast_id(entity))
  {
    case TK_PRIMITIVE:
      kind = "primitive";
      break;

    case TK_STRUCT:
      kind = "struct";
      break;

    case TK_CLASS:
      kind = "class";
      break;

    default:
      return true;
  }

  ast_error(opt->check.errors, trait_ref,
    "cannot add a behaviour (%s) to a %s", name, kind);

  ast_t* guard = ast_childidx(basis_method, 5);

  if(ast_id(guard) != TK_NONE)
    ast_error_continue(opt->check.errors, guard,
      "this iftype specialization can apply, and %s doesn't override it",
      provider_name(entity));

  return false;
}


static ast_t* find_use_alias(ast_t* entity, const char* name, ast_t* module,
  pass_opt_t* opt)
{
  ast_t* file = ast_nearest(entity, TK_FILE);

  if(file == NULL)
    return NULL;

  const char* folded = symtab_name_without_case(name, opt->strtab);

  for(ast_t* p = ast_child(file); p != NULL; p = ast_sibling(p))
  {
    if((ast_id(p) != TK_USE) || ((ast_t*)ast_data(p) != module))
      continue;

    ast_t* alias = ast_child(p);

    if((ast_id(alias) == TK_ID) &&
      (symtab_name_without_case(ast_name(alias), opt->strtab) == folded))
      return alias;
  }

  return NULL;
}


static const char* symtab_clash_name(ast_t* entity, ast_t* clash,
  const char* fallback, ast_t** out_site, pass_opt_t* opt)
{
  if(out_site != NULL)
    *out_site = clash;

  switch(ast_id(clash))
  {
    case TK_FUN:
    case TK_BE:
    case TK_NEW:
      return ast_name(ast_childidx(clash, 1));

    case TK_METHODGROUP:
      return ast_name(ast_childidx(ast_child(clash), 1));

    case TK_FLET:
    case TK_FVAR:
    case TK_EMBED:
      return ast_name(ast_child(clash));

    case TK_MODULE:
    {
      ast_t* alias = find_use_alias(entity, fallback, clash, opt);
      pony_assert(alias != NULL);

      if(alias != NULL)
      {
        if(out_site != NULL)
          *out_site = alias;

        return ast_name(alias);
      }
      return fallback;
    }

    default:
      pony_assert(0);
      return fallback;
  }
}


static bool check_add_method(ast_t* entity, ast_t* trait_ref,
  ast_t* basis_method, const char* name, pass_opt_t* opt)
{
  if(!check_behaviour_allowed(entity, trait_ref, basis_method, name, opt))
    return false;

  ast_t* existing = ast_get(entity, name);

  if(existing != NULL)
  {
    switch(ast_id(existing))
    {
      case TK_FVAR:
      case TK_FLET:
      case TK_EMBED:
        ast_error(opt->check.errors, trait_ref,
          "provided method '%s' clashes with field", name);
        ast_error_continue(opt->check.errors, basis_method,
          "method is defined here");
        return false;

      case TK_MODULE:
      {
        ast_t* alias = find_use_alias(entity, name, existing, opt);
        pony_assert(alias != NULL);

        ast_error(opt->check.errors, trait_ref,
          "provided method '%s' clashes with package alias", name);

        if(alias != NULL)
          ast_error_continue(opt->check.errors, alias,
            "package alias is defined here");

        ast_error_continue(opt->check.errors, basis_method,
          "method is defined here");
        return false;
      }

      default:
        pony_assert(0);
        ast_error(opt->check.errors, trait_ref,
          "provided method '%s' clashes with existing declaration", name);
        ast_error_continue(opt->check.errors, basis_method,
          "method is defined here");
        return false;
    }
  }

  ast_t* case_clash = ast_get_case(entity, name, opt->strtab);

  if(case_clash != NULL)
  {
    ast_t* site = NULL;
    const char* clash_name = symtab_clash_name(entity, case_clash, name,
      &site, opt);

    ast_error(opt->check.errors, trait_ref,
      "provided method '%s' differs only in case from '%s'",
      name, clash_name);

    if((ast_id(case_clash) == TK_MODULE) && (site != case_clash))
      ast_error_continue(opt->check.errors, site,
        "package alias is defined here");

    ast_error_continue(opt->check.errors, basis_method,
      "clashing method is defined here");
    return false;
  }

  return true;
}


// A docstring and a `nodoc` annotation apply only to the method that they are
// written on, so take them off an inherited copy.
static void strip_local_docs(ast_t* method, pass_opt_t* opt)
{
  ast_t* doc = ast_childidx(method, 8);

  if((doc != NULL) && (ast_id(doc) == TK_STRING))
  {
    ast_set_name(doc, "", opt->strtab);
    ast_setid(doc, TK_NONE);
    ast_settype(doc, NULL);
  }

  ast_t* annotations = ast_annotation(method);

  if(annotations == NULL)
    return;

  ast_t* next;

  for(ast_t* a = ast_child(annotations); a != NULL; a = next)
  {
    next = ast_sibling(a);

    if(strcmp(ast_name(a), "nodoc") == 0)
      ast_remove(a);
  }

  if(ast_child(annotations) == NULL)
    ast_setannotation(method, NULL);
}


// Add a new method to the given entity, based on the specified method from
// the specified type.
// The trait_ref is the entry in the provides list that causes this
// method inclusion. Needed for error reporting.
// The basis_method is the reified method in the trait to add, and member is the
// trait's method that it's a copy of.
// Return the newly added method or NULL on error.
static ast_t* add_method(ast_t* entity, ast_t* trait_ref, ast_t* basis_method,
  ast_t* member, pass_opt_t* opt)
{
  pony_assert(entity != NULL);
  pony_assert(trait_ref != NULL);
  pony_assert(basis_method != NULL);

  const char* name = ast_name(ast_childidx(basis_method, 1));

  if(!check_add_method(entity, trait_ref, basis_method, name, opt))
    return NULL;

  strip_local_docs(basis_method, opt);

  ast_t* local = ast_append(ast_childidx(entity, 4), basis_method);
  bool set = ast_set(entity, name, local, SYM_DEFINED, false, opt->strtab);
  (void)set;
  pony_assert(set);
  setup_inherited_method(entity, local, trait_ref, member);
  return local;
}


static void append_inherited_constraint(ast_t* intersection, ast_t* constraint,
  ast_t* root)
{
  if(ast_id(constraint) == TK_NONE || (ast_id(constraint) == TK_TYPEPARAMREF &&
    typeparam_root((ast_t*)ast_data(constraint)) == root))
    return;

  if(ast_id(constraint) == TK_ISECTTYPE)
  {
    for(ast_t* child = ast_child(constraint); child != NULL;
      child = ast_sibling(child))
      append_inherited_constraint(intersection, child, root);
    return;
  }

  for(ast_t* child = ast_child(intersection); child != NULL;
    child = ast_sibling(child))
  {
    if(compare_signature_nodes(child, constraint, COMPARE_EXACT))
      return;
  }

  ast_append(intersection, ast_dup(constraint));
}

static void combine_narrowed_constraints(ast_t* narrowed, ast_t* other)
{
  ast_t* constraint = ast_childidx(narrowed, 1);
  ast_t* other_constraint = ast_childidx(other, 1);
  ast_t* root = typeparam_root(narrowed);

  // Structural subtyping needs the completed trait method tables.
  ast_t* combined = ast_from(constraint, TK_ISECTTYPE);
  append_inherited_constraint(combined, constraint, root);
  append_inherited_constraint(combined, other_constraint, root);
  ast_t* first = ast_child(combined);
  if(first == NULL)
  {
    ast_free_unattached(combined);
    combined = ast_dup(ast_childidx(root, 1));
  } else if(ast_sibling(first) == NULL)
  {
    ast_t* only = ast_pop(combined);
    ast_free_unattached(combined);
    combined = only;
  }

  ast_replace(&constraint, combined);
}

static void rescope_narrowed_params(ast_t* scope, ast_t* store,
  pass_opt_t* opt)
{
  symtab_t* symtab = ast_get_symtab(scope);
  ast_t* narrowed = ast_child(store);
  while(narrowed != NULL)
  {
    ast_t* next = ast_sibling(narrowed);
    if(!narrows_receiver_param(narrowed, scope))
    {
      narrowed = next;
      continue;
    }

    const char* name = ast_name(ast_child(narrowed));
    ast_t* root = typeparam_root(narrowed);
    ast_t* visible = ast_get_case(scope, name, opt->strtab);
    if(visible != NULL && (ast_id(visible) != TK_TYPEPARAM ||
      typeparam_root(visible) != root))
      name = typeparam_receiver_key(opt->strtab, name);

    ast_t* local = symtab_find(symtab, name, NULL);
    if(local != NULL)
    {
      pony_assert(typeparam_root(local) == root);
      combine_narrowed_constraints(local, narrowed);
      guard_replace_typeparam(scope, narrowed, local);
      ast_remove(narrowed);
      narrowed = next;
      continue;
    }

    visible = ast_get(ast_parent(scope), name);
    if(visible == NULL || ast_id(visible) != TK_TYPEPARAM ||
      typeparam_root(visible) != root)
      visible = root;
    combine_narrowed_constraints(narrowed, visible);
    ast_set(scope, name, narrowed, SYM_DEFINED, true, opt->strtab);
    narrowed = next;
  }

  if(ast_child(store) == NULL)
    ast_setid(store, TK_NONE);
}

// In a closed copy, the scopes of an iftype or a guarded method still map the
// names of the trait's narrowed receiver type parameters to the copied
// narrowings themselves. Drop those entries, so that rescope_narrowed_params
// binds each narrowing afresh, under the name of the inheriting type's
// parameter that replaced the trait's and combined with its constraint.
static void drop_receiver_narrowings(ast_t* scope, ast_t* store)
{
  symtab_t* symtab = ast_get_symtab(scope);
  if(symtab == NULL)
    return;

  for(ast_t* narrowed = ast_child(store); narrowed != NULL;
    narrowed = ast_sibling(narrowed))
  {
    if(narrows_receiver_param(narrowed, scope))
      symtab_remove_def(symtab, narrowed);
  }
}

static void rescope_narrowings_in(ast_t* scope, ast_t* store,
  pass_opt_t* opt)
{
  drop_receiver_narrowings(scope, store);
  rescope_narrowed_params(scope, store, opt);
}

static void rescope_guard(ast_t* method, ast_t* guard, pass_opt_t* opt)
{
  if(ast_id(guard) == TK_IFTYPEGUARD)
  {
    rescope_narrowings_in(method, typeparam_narrowing_store(guard), opt);
    return;
  }

  for(ast_t* clause = ast_child(guard); clause != NULL;
    clause = ast_sibling(clause))
    rescope_narrowings_in(method, typeparam_narrowing_store(clause), opt);
}

// Bind the narrowings of the trait's type parameters in a closed copy of an
// inherited method to the inheriting type's parameters that replaced them, and
// give its local declarations their types. Every other type in the copy,
// outside the text of literals, already refers to the copy's own nodes or to
// definitions bound where the method was written. Names used as values, and the
// names in that text, are bound only in default arguments.
static void rescope_copy_narrowings(ast_t* ast, ast_t* entity,
  pass_opt_t* opt)
{
  switch(ast_id(ast))
  {
    case TK_FUN:
    case TK_BE:
    case TK_NEW:
      rescope_guard(ast, ast_childidx(ast, 5), opt);
      break;

    case TK_IFTYPE:
    {
      // The supertype, the body and the narrowed constraints are in the
      // narrowing, as they are where the iftype is written; the subject is
      // not.
      ast_t* store = ast_childidx(ast, 3);
      rescope_narrowings_in(ast, store, opt);
      rescope_copy_narrowings(ast_childidx(ast, 1), entity, opt);
      rescope_copy_narrowings(ast_childidx(ast, 2), entity, opt);

      for(ast_t* tp = ast_child(store); tp != NULL; tp = ast_sibling(tp))
        rescope_copy_narrowings(ast_childidx(tp, 1), entity, opt);
      return;
    }

    case TK_ISECTTYPE:
    case TK_UNIONTYPE:
    {
      // A reference directly in an intersection or union of a narrowed
      // constraint keeps its binding: rebinding it to the narrowing it
      // defines makes a cycle. One inside a type argument is rebound, as an
      // F-bounded constraint needs.
      ast_t* parent = ast_parent(ast);
      while((parent != NULL) && ((ast_id(parent) == TK_ISECTTYPE) ||
        (ast_id(parent) == TK_UNIONTYPE)))
        parent = ast_parent(parent);

      if((parent != NULL) && (ast_id(parent) == TK_TYPEPARAM))
      {
        for(ast_t* child = ast_child(ast); child != NULL;
          child = ast_sibling(child))
        {
          if(ast_id(child) != TK_TYPEPARAMREF)
            rescope_copy_narrowings(child, entity, opt);
        }
        return;
      }
      break;
    }

    case TK_TYPEPARAMS:
    case TK_TYPEPARAM:
      return;

    case TK_LET:
    case TK_VAR:
      // The copy can come from a trait the traits pass has not visited yet,
      // and the traits pass does not visit methods added to the entity it is
      // processing.
      local_types(ast);
      break;

    case TK_TYPEPARAMREF:
    {
      // A trait parameter's narrowing became a narrowing of the inheriting
      // type's parameter that replaced it. A reference to that parameter
      // inside the narrowing refers to the narrowing.
      ast_t* def = (ast_t*)ast_data(ast);
      if((def != NULL) && (ast_parent(def) == ast_childidx(entity, 1)))
      {
        ast_t* narrowed = typeparam_resolve(ast, ast, opt->strtab);
        if((narrowed != NULL) && (narrowed != def))
        {
          ast_setdata(ast, narrowed);
          typeparam_set_cap(ast);
        }
      }
      return;
    }

    default: {}
  }

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
    rescope_copy_narrowings(child, entity, opt);
}

static void rescope_copied_method(ast_t** method, ast_t* entity,
  pass_opt_t* opt)
{
  rescope_copy_narrowings(*method, entity, opt);
}

// Remove a method's symbols for the locals a body declares, when the body is
// dropped from the method.
static void remove_body_symbols(ast_t* method, ast_t* body)
{
  symtab_t* symtab = ast_get_symtab(method);
  if(symtab == NULL)
    return;

  symtab_remove_within(symtab, body);
}

static void remap_method_typeparams_ex(ast_t* ast, ast_t* from_tps,
  ast_t* to_tps, bool include_refs, pass_opt_t* opt)
{
  if((ast == NULL) || (ast_id(from_tps) != TK_TYPEPARAMS) ||
    (ast_id(to_tps) != TK_TYPEPARAMS))
    return;

  token_id id = ast_id(ast);
  ast_t* def = (ast_t*)ast_data(ast);
  bool match = false;

  if((def != NULL) && (def != ast))
  {
    if(include_refs)
    {
      match = ((id == TK_TYPEPARAM) || (id == TK_TYPEPARAMREF) ||
        (id == TK_REFERENCE)) && (ast_id(def) == TK_TYPEPARAM) &&
        ((id == TK_TYPEPARAM) || (typeparam_origin(def) == NULL));
    } else {
      match = (id == TK_TYPEPARAM) ||
        ((id == TK_TYPEPARAMREF) && (ast_parent(def) == from_tps));
    }
  }

  if(match)
  {
    int index = typeparam_root_index(from_tps, typeparam_root(def));

    if(index >= 0)
    {
      ast_t* to_tp = ast_childidx(to_tps, (size_t)index);

      if(to_tp != NULL)
      {
        ast_setdata(ast, to_tp);

        if(id == TK_TYPEPARAMREF)
          ast_set_name(ast_child(ast), ast_name(ast_child(to_tp)),
            opt->strtab);
      }
    }
  }

  ast_t* type = ast_type(ast);

  if((type != NULL) && (type != ast))
    remap_method_typeparams_ex(type, from_tps, to_tps, include_refs, opt);

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
    remap_method_typeparams_ex(child, from_tps, to_tps, include_refs, opt);
}

// A body taken from another trait's method refers to that method's own type
// parameters. Point those references, and the narrowings of those parameters
// that its iftypes declare, at the parameters in the same position of the
// method that receives the body.
static void graft_body_typeparams(ast_t* ast, ast_t* body_typeparams,
  ast_t* sig_typeparams, pass_opt_t* opt)
{
  remap_method_typeparams_ex(ast, body_typeparams, sig_typeparams, false, opt);
}

static bool is_local_methodgroup(ast_t* group)
{
  if((group == NULL) || (ast_id(group) != TK_METHODGROUP))
    return false;

  ast_t* first = ast_child(group);
  ast_t* second = (first != NULL) ? ast_sibling(first) : NULL;

  if((first == NULL) || (second == NULL))
    return false;

  method_t* first_info = (method_t*)ast_data(first);
  method_t* second_info = (method_t*)ast_data(second);
  return (first_info != NULL) && (second_info != NULL) &&
    first_info->local_define && second_info->local_define;
}

static void attach_inherited_method_meta(ast_t* entity, ast_t* method,
  ast_t* trait_ref, ast_t* member, pass_opt_t* opt)
{
  setup_inherited_method(entity, method, trait_ref, member);
  strip_local_docs(method, opt);
  rescope_copied_method(&method, entity, opt);
}

static bool method_is_true_spec(ast_t* method, pass_opt_t* opt)
{
  ast_t* g = ast_childidx(method, 5);
  return (g != NULL) && (ast_id(g) != TK_NONE) &&
    (guard_eval(g, method, opt) == IFTYPE_TRUE);
}

static bool is_undecided_spec(ast_t* method, pass_opt_t* opt)
{
  if(method_is_true_spec(method, opt))
    return false;

  pony_assert(ast_checkflag(method, AST_FLAG_COVERED_SHARED) == 0);
  return true;
}

static bool is_local_method_node(ast_t* method)
{
  method_t* info = (method_t*)ast_data(method);
  return (info != NULL) && info->local_define;
}

static ast_t* find_group_true_spec(ast_t* group, pass_opt_t* opt)
{
  if((group == NULL) || (ast_id(group) != TK_METHODGROUP))
    return NULL;

  ast_t* last = ast_childlast(group);

  if((last != NULL) && (last != ast_child(group)) &&
    !is_local_method_node(last) && method_is_true_spec(last, opt))
    return last;

  return NULL;
}

static void append_spec_to_methodgroup(ast_t* group, ast_t* spec,
  bool use_semantic_guard_match, pass_opt_t* opt)
{
  if(use_semantic_guard_match)
  {
    ast_t* last = ast_childlast(group);

    if((last != NULL) && (last != ast_child(group)) &&
      !is_local_method_node(last) && method_is_true_spec(last, opt) &&
      !method_is_true_spec(spec, opt))
    {
      ast_swap(last, spec);
      ast_add_sibling(spec, last);
      return;
    }
  }

  ast_append(group, spec);
}

static ast_t* find_matching_spec(ast_t* first_spec, size_t limit,
  ast_t* method)
{
  ast_t* m_guard = ast_childidx(method, 5);
  size_t seen = 0;

  for(ast_t* s = first_spec; (s != NULL) && (seen < limit);
    s = ast_sibling(s), seen++)
  {
    if(compare_signature_nodes(ast_childidx(s, 5), m_guard, COMPARE_GUARDS))
      return s;
  }

  return NULL;
}

static ast_t* next_undecided_in_group(ast_t* from, ast_t* existing_true)
{
  for(ast_t* s = from; s != NULL; s = ast_sibling(s))
  {
    if(s != existing_true)
    {
      pony_assert(ast_checkflag(s, AST_FLAG_COVERED_SHARED) == 0);
      return s;
    }
  }

  return NULL;
}

// Append each member of the constraint `written` that `both`, a
// TK_ISECTTYPE, doesn't have yet. A constraint that isn't an intersection is
// its own only member.
static void add_written_members(ast_t* both, ast_t* written)
{
  if((ast_id(written) == TK_ISECTTYPE) &&
    !ast_checkflag(written, AST_FLAG_WRITTEN_AS_UNION))
  {
    for(ast_t* m = ast_child(written); m != NULL; m = ast_sibling(m))
      add_written_members(both, m);

    return;
  }

  for(ast_t* m = ast_child(both); m != NULL; m = ast_sibling(m))
  {
    if(compare_signature_nodes(m, written, COMPARE_AS_WRITTEN))
      return;
  }

  ast_append(both, ast_dup(written));
}

// Two traits can provide one method with constraints written in different ways
// (for example through aliases or defaults). Record each distinct written
// constraint so diagnostics on a valid merge show all of them; merges that
// disagree on constructability are rejected before later passes use them.
static void merge_written_constraints(ast_t* existing_params, ast_t* params)
{
  ast_t* ex = ast_child(existing_params);
  ast_t* p = ast_child(params);

  for(; (ex != NULL) && (p != NULL); ex = ast_sibling(ex), p = ast_sibling(p))
  {
    ast_t* both = ast_from(ex, TK_ISECTTYPE);
    add_written_members(both, typeparam_written_constraint(ex));
    size_t count = ast_childcount(both);

    // The incoming method can be freed, so the record names the existing
    // method's type parameters.
    ast_t* written = ast_dup(typeparam_written_constraint(p));
    guard_rebind_method_typeparams(written, params, existing_params);
    add_written_members(both, written);
    ast_free_unattached(written);

    if(ast_childcount(both) > count)
      typeparam_record_written(ex, both);

    ast_free_unattached(both);
  }
}

// Whether `other` has every argument of `annotation`.
static bool has_annotation_args(ast_t* annotation, ast_t* other)
{
  for(ast_t* a = ast_child(annotation); a != NULL; a = ast_sibling(a))
  {
    bool found = false;

    for(ast_t* b = ast_child(other); !found && (b != NULL); b = ast_sibling(b))
      found = compare_signature_nodes(a, b, COMPARE_EXACT);

    if(!found)
      return false;
  }

  return true;
}


// The name of an annotation on `method` that `other` doesn't have with the same
// arguments, or NULL. Ignores `nodoc` and annotations that the compiler added.
static const char* unmatched_annotation(ast_t* method, ast_t* other)
{
  ast_t* annotations = ast_annotation(method);
  ast_t* others = ast_annotation(other);

  if(annotations == NULL)
    return NULL;

  for(ast_t* a = ast_child(annotations); a != NULL; a = ast_sibling(a))
  {
    const char* name = ast_name(a);

    if((strcmp(name, "nodoc") == 0) ||
      (strncmp(name, "ponyint", strlen("ponyint")) == 0))
      continue;

    bool found = false;

    if(others != NULL)
    {
      for(ast_t* b = ast_child(others); !found && (b != NULL);
        b = ast_sibling(b))
      {
        found = (name == ast_name(b)) && has_annotation_args(a, b) &&
          has_annotation_args(b, a);
      }
    }

    if(!found)
      return name;
  }

  return NULL;
}


// Reduce the viewpoints in `*astp`, a copy of a part of a signature. A trait
// keeps a viewpoint that depends on one of its type parameters. With a type
// argument in its place, it can be a simpler type. `in_view` is whether `*astp`
// is what a viewpoint applies to. A viewpoint there is a part of that one.
static void reduce_viewpoints(ast_t** astp, bool in_view, pass_opt_t* opt)
{
  bool left_visited = false;

  if((ast_id(*astp) == TK_ARROW) && !in_view)
  {
    bool in_typeargs = viewpoint_in_typeargs(*astp);

    if(viewpoint_can_reduce_arrow_in(*astp, in_typeargs))
    {
      ast_t* left = ast_child(*astp);

      if(viewpoint_recorded_type(*astp) == NULL)
      {
        reduce_viewpoints(&left, false, opt);
        left_visited = true;
      }

      ast_t* reduced = viewpoint_reduce(*astp, left, in_typeargs, opt);

      if(reduced != NULL)
      {
        left_visited = left_visited && (ast_id(reduced) == TK_ARROW) &&
          type_same_tree(ast_child(reduced), left);
        ast_replace(astp, reduced);
      }
    }
  }

  ast_t* child = ast_child(*astp);

  switch(ast_id(*astp))
  {
    case TK_ARROW:
      if(!left_visited)
        reduce_viewpoints(&child, false, opt);

      child = ast_sibling(child);
      in_view = true;
      break;

    case TK_PARAM:
      // The default argument isn't a type.
      child = ast_childidx(*astp, 1);
      reduce_viewpoints(&child, false, opt);
      return;

    case TK_NOMINAL:
    case TK_TYPEALIASREF:
      // A viewpoint doesn't change the type arguments.
      in_view = false;
      break;

    default: {}
  }

  while(child != NULL)
  {
    bool was_arrow = (ast_id(child) == TK_ARROW);
    reduce_viewpoints(&child, in_view, opt);

    if(was_arrow)
      child = typeexpr_hoist_same_kind_child(child);

    child = ast_sibling(child);
  }
}

static bool resolve_recorded_step_once(ast_t** astp, pass_opt_t* opt)
{
  if((ast_id(*astp) != TK_ARROW) || (viewpoint_recorded_type(*astp) == NULL))
    return false;

  bool in_typeargs = viewpoint_in_typeargs(*astp);

  if(!viewpoint_can_reduce_arrow_in(*astp, in_typeargs))
    return false;

  ast_t* reduced = viewpoint_reduce_resolve_steps(*astp, in_typeargs, opt);

  if(reduced == NULL)
    return false;

  ast_replace(astp, reduced);
  return true;
}

static bool resolve_mismatched_container_steps(ast_t* container, ast_t* other,
  signature_comparison_t comparison, pass_opt_t* opt)
{
  bool changed = false;
  ast_t* child = ast_child(container);

  while(child != NULL)
  {
    if((ast_id(child) == TK_ARROW) &&
      (viewpoint_recorded_type(child) != NULL))
    {
      ast_t* peer = ast_childidx(other, ast_index(child));

      if(((peer == NULL) ||
          !compare_signature_nodes(peer, child, comparison)) &&
        resolve_recorded_step_once(&child, opt))
      {
        child = typeexpr_hoist_same_kind_child(child);
        changed = true;
      }
    }

    child = ast_sibling(child);
  }

  return changed;
}

// One signature may still hold a deferred recorded-steps viewpoint that
// `flatten_arrow` already resolved once in the other signature. Resolve a
// recorded-steps arrow at most once only where its counterpart is already
// expanded, so a recursive alias whose recorded steps produce another
// recorded-steps viewpoint is never unfolded a second time.
static bool resolve_mismatched_steps(ast_t** ap, ast_t** bp,
  signature_comparison_t comparison, pass_opt_t* opt)
{
  ast_t* a = *ap;
  ast_t* b = *bp;
  bool a_rec = (ast_id(a) == TK_ARROW) && (viewpoint_recorded_type(a) != NULL);
  bool b_rec = (ast_id(b) == TK_ARROW) && (viewpoint_recorded_type(b) != NULL);

  if(a_rec && !b_rec)
    return resolve_recorded_step_once(ap, opt);

  if(b_rec && !a_rec)
    return resolve_recorded_step_once(bp, opt);

  if(ast_id(a) != ast_id(b))
    return false;

  if(ast_id(a) == TK_PARAM)
  {
    ast_t* ta = ast_childidx(a, 1);
    ast_t* tb = ast_childidx(b, 1);
    return resolve_mismatched_steps(&ta, &tb, comparison, opt);
  }

  bool changed = false;

  if(ast_id(a) == TK_UNIONTYPE)
  {
    bool changed_a = resolve_mismatched_container_steps(a, b, comparison, opt);
    bool changed_b = resolve_mismatched_container_steps(b, a, comparison, opt);
    changed = changed_a || changed_b;
  }

  if(ast_childcount(a) != ast_childcount(b))
    return changed;

  ast_t* ca = ast_child(a);
  ast_t* cb = ast_child(b);

  while((ca != NULL) && (cb != NULL))
  {
    if(resolve_mismatched_steps(&ca, &cb, comparison, opt))
      changed = true;

    ca = ast_sibling(ca);
    cb = ast_sibling(cb);
  }

  return changed;
}

typedef enum
{
  TP_CONSTRUCTABLE_MATCH,
  TP_CONSTRUCTABLE_MISMATCH,
  TP_CONSTRUCTABLE_ARITY_MISMATCH
} tp_constructable_match_t;

static tp_constructable_match_t check_typeparams_constructable(ast_t* a_tps,
  ast_t* b_tps)
{
  if((a_tps == NULL) || (b_tps == NULL))
    return (a_tps == b_tps) ? TP_CONSTRUCTABLE_MATCH :
      TP_CONSTRUCTABLE_ARITY_MISMATCH;

  if(ast_id(a_tps) != ast_id(b_tps))
    return TP_CONSTRUCTABLE_ARITY_MISMATCH;

  if(ast_id(a_tps) != TK_TYPEPARAMS)
    return TP_CONSTRUCTABLE_MATCH;

  if(ast_childcount(a_tps) != ast_childcount(b_tps))
    return TP_CONSTRUCTABLE_ARITY_MISMATCH;

  for(ast_t* tp_a = ast_child(a_tps), *tp_b = ast_child(b_tps);
    (tp_a != NULL) && (tp_b != NULL);
    tp_a = ast_sibling(tp_a), tp_b = ast_sibling(tp_b))
  {
    if(is_constructable(tp_a) != is_constructable(tp_b))
      return TP_CONSTRUCTABLE_MISMATCH;
  }

  return TP_CONSTRUCTABLE_MATCH;
}

static bool same_typeparams_constructable(ast_t* a_tps, ast_t* b_tps)
{
  return check_typeparams_constructable(a_tps, b_tps) ==
    TP_CONSTRUCTABLE_MATCH;
}

static bool same_inherited_signature(ast_t* a, ast_t* b,
  signature_comparison_t comparison, bool check_constructable, pass_opt_t* opt)
{
  if(check_constructable &&
    !same_typeparams_constructable(ast_childidx(a, 2), ast_childidx(b, 2)))
    return false;

  if(compare_signature_nodes(a, b, comparison))
    return true;

  if(ast_id(a) != ast_id(b))
    return false;

  // One of them can have a viewpoint that the trait of the other could reduce.
  // Compare the same parts as compare_nodes does for a method.
  for(size_t i = 0; i < 7; i++)
  {
    ast_t* part_a = ast_childidx(a, i);
    ast_t* part_b = ast_childidx(b, i);

    if((i == 5) || compare_signature_nodes(part_a, part_b, comparison))
      continue;

    // The type parameters, the parameters and the result.
    if((i < 2) || (i > 4))
      return false;

    ast_t* parts = ast_from(a, TK_FUN);
    ast_append(parts, ast_dup(part_a));
    ast_append(parts, ast_dup(part_b));
    part_a = ast_child(parts);
    part_b = ast_sibling(part_a);

    // This gives each reference to a type parameter the capability from its
    // constraint, which has the type arguments of the trait now.
    ast_t* tps_a = ast_childidx(a, 2);
    ast_t* tps_b = ast_childidx(b, 2);
    guard_rebind_method_typeparams(part_a, tps_a, tps_a);
    guard_rebind_method_typeparams(part_b, tps_b, tps_b);
    reduce_viewpoints(&part_a, false, opt);
    reduce_viewpoints(&part_b, false, opt);
    bool same = compare_signature_nodes(part_a, part_b, comparison);

    if(!same && resolve_mismatched_steps(&part_a, &part_b, comparison, opt))
      same = compare_signature_nodes(part_a, part_b, comparison);

    ast_free_unattached(parts);

    if(!same)
      return false;
  }

  return true;
}

// The definitions are written in traits. `loc` and `other_loc` are where those
// are provided.
static void report_clashing_definitions(ast_t* loc, ast_t* method,
  ast_t* other_loc, ast_t* other_method, pass_opt_t* opt)
{
  ast_error_continue(opt->check.errors, loc, "provided here");
  ast_error_continue(opt->check.errors, method, "with this definition");
  ast_error_continue(opt->check.errors, other_loc, "and here");
  ast_error_continue(opt->check.errors, other_method, "with this definition");
}

static void report_undecided_signature_clash(ast_t* loc, ast_t* method,
  ast_t* other_loc, ast_t* other_method, pass_opt_t* opt)
{
  ast_error(opt->check.errors, loc,
    "ponyc can't tell whether the provided definitions of method '%s' have the "
    "same signature, local disambiguation required",
    ast_name(ast_childidx(method, 1)));
  report_clashing_definitions(loc, method, other_loc, other_method, opt);
}

static void report_inherited_signature_clash(ast_t* loc, ast_t* method,
  ast_t* other_loc, ast_t* other_method, bool emit_constructable_note,
  pass_opt_t* opt)
{
  ast_error(opt->check.errors, loc,
    "clashing definitions for method '%s' provided, local disambiguation "
    "required", ast_name(ast_childidx(method, 1)));
  report_clashing_definitions(loc, method, other_loc, other_method, opt);

  if(emit_constructable_note)
  {
    ast_error_continue(opt->check.errors, loc,
      "a method type parameter has a constructable constraint in one "
      "definition and not the other");
  }
}

typedef struct entity_frame_t
{
  bool pushed;
  bool pop_mod;
} entity_frame_t;

// Push a module-only frame when `entity` has finished PASS_TRAITS so guard
// queries read module and program pass state.
static entity_frame_t push_entity_frame(ast_t* entity, pass_opt_t* opt)
{
  entity_frame_t f = {false, false};

  if((pass_id)ast_checkflag(entity, AST_FLAG_PASS_MASK) < PASS_TRAITS)
    return f;

  ast_t* mod = ast_nearest(entity, TK_MODULE);
  frame_push(&opt->check, NULL);
  f.pushed = true;
  f.pop_mod = (mod != NULL) && frame_push(&opt->check, mod);
  return f;
}

static void pop_entity_frame(entity_frame_t f, pass_opt_t* opt)
{
  if(!f.pushed)
    return;

  if(f.pop_mod)
    frame_pop(&opt->check);

  frame_pop(&opt->check);
}

// Whether two types are different for sure, without the results of PASS_TRAITS:
// two named types with their own definitions. Each place where a lambda type is
// written has a definition, so two of those can be the same type.
static bool types_surely_differ(ast_t* a, ast_t* b)
{
  return (ast_id(a) == TK_NOMINAL) && (ast_id(b) == TK_NOMINAL) &&
    (ast_data(a) != ast_data(b)) &&
    !(is_lambda_type_def((ast_t*)ast_data(a)) &&
    is_lambda_type_def((ast_t*)ast_data(b)));
}

// Whether the signatures of two inherited methods can be the same. What this
// compares doesn't depend on PASS_TRAITS.
static bool signatures_can_agree(ast_t* a, ast_t* b)
{
  AST_GET_CHILDREN(a, a_cap, a_id, a_tps, a_params, a_result, a_guard,
    a_partial);
  AST_GET_CHILDREN(b, b_cap, b_id, b_tps, b_params, b_result, b_guard,
    b_partial);

  if((ast_id(a) != ast_id(b)) || (ast_id(a_cap) != ast_id(b_cap)) ||
    (ast_id(a_partial) != ast_id(b_partial)) ||
    (ast_childcount(a_tps) != ast_childcount(b_tps)) ||
    (ast_childcount(a_params) != ast_childcount(b_params)) ||
    types_surely_differ(a_result, b_result))
    return false;

  // A call can pass an argument by name, or leave it out.
  for(ast_t* ap = ast_child(a_params), *bp = ast_child(b_params); ap != NULL;
    ap = ast_sibling(ap), bp = ast_sibling(bp))
  {
    if((ast_name(ast_child(ap)) != ast_name(ast_child(bp))) ||
      (param_default_kind(ap) != param_default_kind(bp)) ||
      types_surely_differ(ast_childidx(ap, 1), ast_childidx(bp, 1)))
      return false;
  }

  return true;
}

// Whether two inherited methods have the same signature. `a_tps` and `b_tps`
// are what their types name as the type parameters of the methods. Needs the
// results of PASS_TRAITS.
static guard_rel_t inherited_signatures_agree(ast_t* a, ast_t* a_tps, ast_t* b,
  ast_t* b_tps, bool check_constructable, pass_opt_t* opt)
{
  if(check_constructable &&
    !same_typeparams_constructable(ast_childidx(a, 2), ast_childidx(b, 2)))
    return GUARD_REL_NO;

  // If the trees match, so do the types. This is faster.
  if(compare_signature_nodes(a, b, COMPARE_INHERITED_SIGNATURE))
    return GUARD_REL_YES;

  if(!signatures_can_agree(a, b))
    return GUARD_REL_NO;

  return guard_methods_agree_3val(a, a_tps, b, b_tps, opt);
}

// Whether two inherited methods have the same signature, except that a
// constraint is only constructable in one of them. The parameters are as for
// inherited_signatures_agree.
static bool differ_in_constructability(ast_t* a, ast_t* a_tps, ast_t* b,
  ast_t* b_tps, pass_opt_t* opt)
{
  return (check_typeparams_constructable(ast_childidx(a, 2),
    ast_childidx(b, 2)) == TP_CONSTRUCTABLE_MISMATCH) &&
    (inherited_signatures_agree(a, a_tps, b, b_tps, false, opt) ==
      GUARD_REL_YES);
}

// The provided method must already be reified. `member` is the trait's method
// that it's a copy of.
static bool merge_inherited_method(ast_t* entity, ast_t* existing_method,
  ast_t* method, ast_t* trait_ref, ast_t* member,
  bool use_semantic_guard_match, pass_opt_t* opt)
{
  pony_assert(entity != NULL);
  pony_assert(existing_method != NULL);
  pony_assert(method != NULL);
  pony_assert(trait_ref != NULL);

  AST_GET_CHILDREN(method, cap, id, t_params, params, result, guard, error,
    method_body);

  const char* method_name = ast_name(id);
  method_t* info = (method_t*)ast_data(existing_method);
  pony_assert(info != NULL);

  // Method has already caused an error, do nothing.
  if(info->failed)
    return false;

  if(info->local_define)
    return true;

  // Forward-declared traits and interfaces may not have inherited constructors
  // yet, so check_multisource_agreement compares those after PASS_TRAITS.
  pony_assert(opt->traits_phase != TRAITS_PHASE_NONE);
  bool check_constructable = use_semantic_guard_match;
  bool same_signature = same_inherited_signature(existing_method, method,
    COMPARE_EXACT_CAP_CHANGES, check_constructable, opt);
  const char* annotation = unmatched_annotation(existing_method, method);

  if(annotation == NULL)
    annotation = unmatched_annotation(method, existing_method);

  // PASS_TRAITS can't compare the types. check_multisource_agreement does.
  bool deferred_sig = !same_signature && (annotation == NULL) &&
    signatures_can_agree(existing_method, method);

  if((!same_signature && !deferred_sig) || (annotation != NULL))
  {
    // During pass_traits, defer clashes involving guarded methods or method
    // groups until post-PASS_TRAITS simplification resolves dead defaults.
    if(!use_semantic_guard_match)
    {
      bool involves_guarded =
        (ast_id(guard) != TK_NONE) ||
        (ast_id(ast_childidx(existing_method, 5)) != TK_NONE) ||
        ((ast_parent(existing_method) != NULL) &&
          (ast_id(ast_parent(existing_method)) == TK_METHODGROUP)) ||
        ((ast_parent(method) != NULL) &&
          (ast_id(ast_parent(method)) == TK_METHODGROUP));

      if(involves_guarded)
        return true;
    }

    pony_assert(info->trait_ref != NULL);

    if(!same_signature)
    {
      report_inherited_signature_clash(trait_ref, method, info->trait_ref,
        existing_method, false, opt);
    } else {
      ast_error(opt->check.errors, trait_ref,
        "clashing definitions for method '%s' provided, local disambiguation "
        "required",
        method_name);
      ast_error_continue(opt->check.errors, trait_ref, "provided here");
      ast_error_continue(opt->check.errors, info->trait_ref,
        "and here, where the '%s' annotation is different", annotation);
    }

    info->failed = true;
    return false;
  }

  ast_t* ex_written = written_method(entity, existing_method);
  ast_t* mem_written = written_method((ast_t*)ast_data(trait_ref), member);
  bool same_single_written = (ex_written != NULL) &&
    (ex_written == mem_written) &&
    !program_method_has_deferred_clash(entity, existing_method) &&
    !program_method_has_deferred_clash(entity, member);
  bool deferred_constructable = !check_constructable &&
    (ast_id(t_params) == TK_TYPEPARAMS) && !same_single_written;

  if(deferred_sig || deferred_constructable ||
    program_method_has_deferred_clash(entity, member))
    program_set_method_deferred_clash(entity, existing_method);

  merge_written_constraints(ast_childidx(existing_method, 2), t_params);

  // Resolve bodies, if any. A body and another declaration without one conflict
  // too, because a trait can leave out the body on purpose.
  ast_t* existing_body = ast_childidx(existing_method, 7);
  bool has_body = ast_id(method_body) != TK_NONE;
  bool any_body = has_body || (info->body_donor != NULL);

  bool same_body_source = any_body && (ex_written == mem_written);

  bool multiple_bodies = any_body && !same_body_source;

  // This specialization isn't expected to run, so its body isn't a second
  // candidate.
  if((multiple_bodies || ast_checkflag(method, AST_FLAG_AMBIGUOUS)) &&
    ast_checkflag(method, AST_FLAG_CANT_RUN) &&
    !ast_checkflag(existing_method, AST_FLAG_CANT_RUN))
  {
    if(deferred_sig)
      program_add_method_source(entity, existing_method, trait_ref, member,
        false);

    return true;
  }

  program_add_method_source(entity, existing_method, trait_ref, member,
    has_body);

  if(multiple_bodies ||
    ast_checkflag(existing_method, AST_FLAG_AMBIGUOUS) ||
    ast_checkflag(method, AST_FLAG_AMBIGUOUS))
  {
    // This method body ambiguous, which is not necessarily an error.
    ast_setflag(existing_method, AST_FLAG_AMBIGUOUS);

    if(ast_id(existing_body) != TK_NONE) // Ditch existing body.
    {
      remove_body_symbols(existing_method, existing_body);
      ast_replace(&existing_body, ast_from(existing_method, TK_NONE));
    }

    info->body_donor = NULL;
    return true;
  }

  // They are the same written method. Only an unguarded method that can't run
  // loses its body.
  pony_assert((has_body == (info->body_donor != NULL)) ||
    ast_checkflag(existing_method, AST_FLAG_OVERRIDDEN_DEFAULT) ||
    ast_checkflag(method, AST_FLAG_OVERRIDDEN_DEFAULT));
  return true;
}


static ast_t* group_merge_target(ast_t* existing_group, ast_t* incoming,
  bool use_semantic_guard_match, pass_opt_t* opt)
{
  ast_t* ex_default = ast_child(existing_group);

  if(use_semantic_guard_match &&
    ast_checkflag(ex_default, AST_FLAG_OVERRIDDEN_DEFAULT) &&
    !ast_checkflag(incoming, AST_FLAG_OVERRIDDEN_DEFAULT))
  {
    ast_t* true_spec = find_group_true_spec(existing_group, opt);

    // A covered trailing IFTYPE_TRUE fallback stays only behind child 0, while
    // child 0 remains the effective default signature. Only an uncovered
    // IFTYPE_TRUE fallback stands in as the target for another trait's
    // default.
    if((true_spec != NULL) &&
      !ast_checkflag(true_spec, AST_FLAG_COVERED_SHARED))
      return true_spec;
  }

  return ex_default;
}

static bool add_method_from_trait(ast_t* entity, ast_t* method,
  ast_t* trait_ref, ast_t* member, bool use_semantic_guard_match,
  pass_opt_t* opt)
{
  const char* name = ast_name(ast_childidx(method, 1));
  ast_t* existing = find_method(entity, name);

  // A provider that passed the traits pass gives a guarded method only in a
  // group. A specialization whose guard always holds lost its guard when it
  // replaced the unguarded method, before its template was taken. So this
  // method is unguarded.
  pony_assert(ast_id(ast_childidx(method, 5)) == TK_NONE);

  // A specialization that the type writes joins a default it inherits from a
  // trait: put the default in a group and add that group. The group takes the
  // method itself.
  if((existing != NULL) && (ast_id(existing) != TK_METHODGROUP) &&
    (ast_id(ast_childidx(existing, 5)) != TK_NONE))
  {
    ast_t* group = ast_from(method, TK_METHODGROUP);
    ast_append(group, method);
    provided_copy_t copy = {method, member};
    bool ok = add_methodgroup_from_trait(entity, group, trait_ref, &copy, 1,
      use_semantic_guard_match, opt);

    if(!ok && (ast_parent(group) == NULL))
    {
      // Pop method before freeing group; our caller owns unattached method.
      ast_pop(group);
      ast_free_unattached(group);
      return false;
    }

    pony_assert(ast_parent(group) != NULL);
    return ok;
  }

  if(existing != NULL)
  {
    if(ast_id(existing) == TK_METHODGROUP)
      existing = group_merge_target(existing, method, use_semantic_guard_match,
        opt);

    return merge_inherited_method(entity, existing, method, trait_ref, member,
      use_semantic_guard_match, opt);
  }

  ast_t* local = add_method(entity, trait_ref, method, member, opt);

  if(local == NULL)
    return false;

  rescope_copied_method(&local, entity, opt);
  return true;
}


// `copies` has the methods of `group`, in the same order.
static bool add_methodgroup_from_trait(ast_t* entity, ast_t* group,
  ast_t* trait_ref, provided_copy_t* copies, size_t count,
  bool use_semantic_guard_match, pass_opt_t* opt)
{
  pony_assert(ast_id(group) == TK_METHODGROUP);
  pony_assert(count > 0);
  pony_assert(count == ast_childcount(group));

  ast_t* default_method = copies[0].method;
  pony_assert(default_method == ast_child(group));

  const char* method_name = ast_name(ast_childidx(default_method, 1));
  ast_t* existing = find_method(entity, method_name);

  if((existing != NULL) && (ast_id(existing) == TK_METHODGROUP))
  {
    if(is_local_methodgroup(existing))
      return true;

    ast_t* merge_target = group_merge_target(existing, default_method,
      use_semantic_guard_match, opt);

    if(!merge_inherited_method(entity, merge_target, default_method,
      trait_ref, copies[0].member, use_semantic_guard_match, opt))
      return false;

    // Limit matching to specializations present before this trait's commit so
    // two specializations from the same trait do not merge into each other.
    size_t existing_spec_count = ast_childcount(existing) - 1;
    ast_t* existing_true = use_semantic_guard_match ?
      find_group_true_spec(existing, opt) : NULL;
    ast_t* next_undec = use_semantic_guard_match ?
      next_undecided_in_group(ast_sibling(ast_child(existing)), existing_true) :
      NULL;

    bool ok = true;

    for(size_t i = 1; ok && (i < count); i++)
    {
      ast_t* m = copies[i].method;
      ast_t* match = NULL;
      bool m_is_true = false;

      if(use_semantic_guard_match)
      {
        m_is_true = method_is_true_spec(m, opt);

        if(m_is_true)
        {
          match = existing_true;
        }
        else
        {
          pony_assert(ast_checkflag(m, AST_FLAG_COVERED_SHARED) == 0);
          match = next_undec;
          pony_assert(match != NULL);
          next_undec = next_undecided_in_group(ast_sibling(match),
            existing_true);
        }
      }
      else
      {
        match = find_matching_spec(ast_sibling(ast_child(existing)),
          existing_spec_count, m);
      }

      if(match != NULL)
      {
        if(!merge_inherited_method(entity, match, m, trait_ref,
          copies[i].member, use_semantic_guard_match, opt))
        {
          ok = false;
          break;
        }
      } else {
        ast_t* ph = ast_from(m, TK_NONE);
        ast_swap(m, ph);
        ast_remove(ph);

        append_spec_to_methodgroup(existing, m, use_semantic_guard_match, opt);

        if(m_is_true)
          existing_true = m;

        attach_inherited_method_meta(entity, m, trait_ref, copies[i].member,
          opt);
      }
    }

    return ok;
  }

  // The first of the copies that becomes a method of `entity`.
  size_t first = 0;

  if(existing == NULL)
  {
    if(!check_add_method(entity, trait_ref, default_method, method_name, opt))
      return false;

    ast_append(ast_childidx(entity, 4), group);
    bool set = ast_set(entity, method_name, group, SYM_DEFINED, false,
      opt->strtab);
    (void)set;
    pony_assert(set);
  }
  else if(ast_id(ast_childidx(existing, 5)) == TK_NONE)
  {
    // The type's unguarded method takes the place of the group's.
    if(!merge_inherited_method(entity, existing, default_method, trait_ref,
      copies[0].member, use_semantic_guard_match, opt))
      return false;

    ast_swap(existing, group);
    symtab_replace(ast_get_symtab(entity), method_name, group, opt->strtab);
    ast_swap(default_method, existing);
    ast_free_unattached(default_method);
    first = 1;
  }
  else
  {
    if(!check_behaviour_allowed(entity, trait_ref, default_method, method_name,
      opt))
      return false;

    ast_swap(existing, group);
    symtab_replace(ast_get_symtab(entity), method_name, group, opt->strtab);
    ast_add_sibling(default_method, existing);
  }

  for(size_t i = first; i < count; i++)
    attach_inherited_method_meta(entity, copies[i].method, trait_ref,
      copies[i].member, opt);

  return true;
}

bool is_written_binding(ast_t* def)
{
  switch(ast_id(def))
  {
    case TK_MODULE:
    case TK_INTERFACE:
    case TK_TRAIT:
    case TK_TYPE:
    case TK_TYPEPARAM:
    case TK_PRIMITIVE:
    case TK_STRUCT:
    case TK_CLASS:
    case TK_ACTOR:
      return true;

    default:
      return false;
  }
}

// Binds the names in a template's default argument to their definitions where
// the default is written. Types outside literals are already bound.
//
// A value name that names a type, an alias, a package or a type parameter where
// the default is written is bound to it, so a type parameter with that name in
// a type that provides the method can't capture it. Any other name stays
// unbound.
//
// A literal's own type parameter with the name of a type or a type parameter
// that is in scope where the default is written is bound to that one. The check
// of the default reports such a literal.
//
// No later pass checks this text. Inherited copies of the method, and the types
// of calls to it, keep its bound type names; unbind_unchecked_defaults clears
// the value names. The method's own text stays as written.
static void bind_default_names(ast_t** astp, pass_opt_t* opt)
{
  ast_t* ast = *astp;

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    ast_t* c = child;
    bind_default_names(&c, opt);
    child = c;
  }

  switch(ast_id(ast))
  {
    case TK_REFERENCE:
    {
      ast_t* def = ast_get(ast, ast_name(ast_child(ast)));

      // Don't bind the name of a method: this copy can outlive that method.
      if((def != NULL) && is_written_binding(def))
        ast_setdata(ast, def);

      return;
    }

    case TK_NOMINAL:
    {
      if(ast_data(ast) != NULL)
        return;

      // No type can be built from arguments that aren't resolved.
      if(!names_resolved(ast_childidx(ast, 2)))
      {
        names_record_def(ast);
        return;
      }

      // Drop any error. Either the literal declares the name as a type
      // parameter, or the error is reported when the default is checked where
      // it is written. A type that fails can have its definition set already,
      // with type arguments that don't fit, so leave it as written.
      ast_t* written = ast_dup(ast);
      errors_t* errors = opt->check.errors;
      opt->check.errors = errors_alloc();
      bool ok = names_nominal(opt, ast, astp, false);
      errors_free(opt->check.errors);
      opt->check.errors = errors;

      if(!ok)
      {
        ast_replace(astp, written);
        return;
      }

      ast_free_unattached(written);

      return;
    }

    default: {}
  }
}

// Process the methods provided to the given entity from all traits in its
// provides list.
static bool provided_methods(ast_t* entity, pass_opt_t* opt)
{
  pony_assert(entity != NULL);

  ast_t* provides = ast_childidx(entity, 3);
  bool r = true;

  // Run through our provides list
  for(ast_t* trait_ref = ast_child(provides); trait_ref != NULL;
    trait_ref = ast_sibling(trait_ref))
  {
    ast_t* trait = (ast_t*)ast_data(trait_ref);
    pony_assert(trait != NULL);

    if(!trait_entity(trait, opt))
      return false;

    ast_t* members = ast_childidx(trait, 4);

    // Run through the methods of each provided type.
    for(ast_t* member = ast_child(members); member != NULL;
      member = ast_sibling(member))
    {
      if(ast_id(member) == TK_METHODGROUP)
      {
        // Build a reified copy of the entire group.
        ast_t* reified_group = ast_from(member, TK_METHODGROUP);
        size_t count = ast_childcount(member);
        provided_copy_t stack_copies[16];
        provided_copy_t* copies = (count <= 16) ? stack_copies :
          (provided_copy_t*)ponyint_pool_alloc_size(
            count * sizeof(provided_copy_t));
        size_t idx = 0;
        bool group_ok = true;

        for(ast_t* method = ast_child(member); method != NULL;
          method = ast_sibling(method))
        {
          pony_assert(is_method(method));
          ast_t* reified = reify_provides_type(entity,
            provided_template(method), trait_ref, false, opt);

          if(reified == NULL)
          {
            group_ok = false;
            break;
          }

          copies[idx].method = reified;
          copies[idx].member = method;
          idx++;
          ast_append(reified_group, reified);
        }

        if(group_ok)
        {
          if(!add_methodgroup_from_trait(entity, reified_group, trait_ref,
            copies, idx, false, opt))
            r = false;
        }
        else
        {
          r = false;
        }

        if(copies != stack_copies)
          ponyint_pool_free_size(count * sizeof(provided_copy_t), copies);

        ast_free_unattached(reified_group);
      }
      else
      {
        pony_assert(is_method(member));

        ast_t* reified = reify_provides_type(entity,
          provided_template(member), trait_ref, false, opt);

        if(reified == NULL)
        {
          r = false;
        }
        else
        {
          if(!add_method_from_trait(entity, reified, trait_ref, member, false,
            opt))
            r = false;

          ast_free_unattached(reified);
        }
      }
    }
  }

  return r;
}


static bool is_local_decl(token_id id)
{
  return id == TK_VAR || id == TK_LET || id == TK_PARAM ||
    id == TK_MATCH_CAPTURE;
}

static bool is_entity_method(token_id id)
{
  return id == TK_FUN || id == TK_BE || id == TK_NEW ||
    id == TK_METHODGROUP;
}

static bool is_entity_field(token_id id)
{
  return id == TK_FVAR || id == TK_FLET || id == TK_EMBED;
}

static bool is_shadow_target(token_id id, bool check_fields)
{
  return is_entity_method(id) || (check_fields && is_entity_field(id));
}

bool is_shadow_walk_boundary(ast_t* ast, pass_opt_t* opt)
{
  token_id id = ast_id(ast);

  if((id == TK_OBJECT) || (id == TK_LAMBDA) || (id == TK_BARELAMBDA))
    return true;

  if(ast_has_annotation(ast, LITERAL_FIELDS_ANNOTATION, opt->strtab) ||
    ast_has_annotation(ast, COPIED_DEFAULT_ANNOTATION, opt->strtab) ||
    ast_has_annotation(ast, FIELD_INIT_ANNOTATION, opt->strtab))
    return true;

  return false;
}

static bool check_shadows_in_subtree(ast_t* ast, ast_t* entity,
  bool check_fields, bool is_root, pass_opt_t* opt)
{
  if((ast == NULL) || (!is_root && is_shadow_walk_boundary(ast, opt)))
    return true;

  bool ok = true;

  symtab_t* symtab = ast_get_symtab(ast);
  if(symtab != NULL)
  {
    symtab_t* entity_symtab = ast_get_symtab(entity);
    pony_assert(entity_symtab != NULL);

    size_t i = HASHMAP_BEGIN;
    symbol_t* sym;

    while((sym = symtab_next(symtab, &i)) != NULL)
    {
      if(sym->def == NULL)
        continue;

      if(!is_local_decl(ast_id(sym->def)))
        continue;

      ast_t* member = symtab_find(entity_symtab, sym->name, NULL);

      if(member != NULL && is_shadow_target(ast_id(member), check_fields))
      {
        ast_error(opt->check.errors, sym->def,
          "can't reuse name '%s'", sym->name);
        ast_error_continue(opt->check.errors, member,
          "previous use of '%s'", sym->name);
        ok = false;
      }

      if(member == NULL)
      {
        ast_t* member_nocase = symtab_find_case(entity_symtab, sym->name,
          NULL, opt->strtab);

        if(member_nocase != NULL &&
          is_shadow_target(ast_id(member_nocase), check_fields))
        {
          const char* member_name = symtab_clash_name(entity, member_nocase,
            sym->name, NULL, opt);

          ast_error(opt->check.errors, sym->def,
            "can't reuse name '%s'", sym->name);
          ast_error_continue(opt->check.errors, member_nocase,
            "previous use of '%s' differs only by case", member_name);
          ok = false;
        }
      }
    }
  }

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    if(!check_shadows_in_subtree(child, entity, check_fields, false, opt))
      ok = false;
  }

  return ok;
}

bool check_entity_shadowing(ast_t* ast, ast_t* entity, pass_opt_t* opt)
{
  return check_shadows_in_subtree(ast, entity, true, true, opt);
}

// A method the entity gets from a trait or interface, rather than declaring
// itself, is checked for shadowing in the trait or interface where it's
// written, against that trait's or interface's members.
static bool should_check_method_shadowing(ast_t* entity, ast_t* method)
{
  if(ast_checkflag(method, AST_FLAG_SYNTHESIZED))
    return false;

  return program_is_local_method(entity, method);
}

// Check the methods the entity declares for parameters and locals that shadow
// its members. Called after the entity's member table is complete.
//
// The scope pass suppresses method-vs-local conflicts (is_method_def in
// scope.c) and defers them here. Removing this check causes those conflicts
// to be silently accepted.
static bool check_member_shadowing(ast_t* entity, pass_opt_t* opt)
{
  if(has_generated_names(entity, opt))
    return true;

  ast_t* members = ast_childidx(entity, 4);
  bool ok = true;

  for(ast_t* member = ast_child(members); member != NULL;
    member = ast_sibling(member))
  {
    if(is_method(member))
    {
      if(should_check_method_shadowing(entity, member) &&
        !check_shadows_in_subtree(member, entity, false, true, opt))
        ok = false;
    }
    else if(ast_id(member) == TK_METHODGROUP)
    {
      for(ast_t* m = ast_child(member); m != NULL; m = ast_sibling(m))
      {
        if(should_check_method_shadowing(entity, m) &&
          !check_shadows_in_subtree(m, entity, false, true, opt))
          ok = false;
      }
    }
  }

  return ok;
}


// The written methods that an inherited method comes from.
typedef struct written_methods_t
{
  ast_t* body;         // The first one with a body.
  ast_t* other_body;   // Another one with a body.
  ast_t* no_body;      // The first one without a body.
  astlist_t* all;      // All of them, the last one first.
  astlist_t* seen;     // The members already followed.
} written_methods_t;

static void find_written_methods(ast_t* entity, ast_t* method,
  written_methods_t* found)
{
  for(method_source_t* s = program_method_sources(entity, method); s != NULL;
    s = s->next)
  {
    if(astlist_find(found->seen, s->member) != NULL)
      continue;

    found->seen = astlist_push(found->seen, s->member);
    ast_t* trait = (ast_t*)ast_data(s->entry);

    if(ast_data(s->member) != trait)
    {
      find_written_methods(trait, s->member, found);
      continue;
    }

    found->all = astlist_push(found->all, s->member);

    if(!s->body)
      found->no_body = (found->no_body != NULL) ? found->no_body : s->member;
    else if(found->body == NULL)
      found->body = s->member;
    else
      found->other_body = s->member;
  }
}

static bool check_ambiguous_concrete_body(ast_t* entity, ast_t* method,
  pass_opt_t* opt)
{
  const char* name = ast_name(ast_childidx(method, 1));
  written_methods_t found = {NULL, NULL, NULL, NULL, NULL};
  find_written_methods(entity, method, &found);
  astlist_free(found.seen);
  astlist_free(found.all);

  if((found.body == NULL) || (found.other_body != NULL) ||
    (found.no_body == NULL))
  {
    ast_error(opt->check.errors, entity, "multiple possible bodies for "
      "method %s, local disambiguation required", name);
    return false;
  }

  ast_error(opt->check.errors, entity, "method '%s' is provided both with "
    "and without a body, local disambiguation required", name);
  ast_error_continue(opt->check.errors, found.body, "it has a body here");
  ast_error_continue(opt->check.errors, found.no_body,
    "and it has none here");
  return false;
}

// Report that the concrete type `entity` has no body for `method`, if so.
static bool check_concrete_body(ast_t* entity, ast_t* method, pass_opt_t* opt)
{
  method_t* info = (method_t*)ast_data(method);
  pony_assert(info != NULL);

  if(info->failed || program_method_has_deferred_clash(entity, method))
    return true;

  if(ast_checkflag(method, AST_FLAG_AMBIGUOUS))
    return check_ambiguous_concrete_body(entity, method, opt);

  if(info->body_donor != NULL)
    return true;

  pony_assert(info->trait_ref != NULL);
  ast_error(opt->check.errors, info->trait_ref,
    "no body found for method '%s'", ast_name(ast_childidx(method, 1)));
  return false;
}

static bool check_concrete_bodies_member(ast_t* entity, ast_t* p,
  bool defer_guarded, pass_opt_t* opt)
{
  token_id variety = ast_id(entity);

  if((variety != TK_PRIMITIVE) && (variety != TK_STRUCT) &&
    (variety != TK_CLASS) && (variety != TK_ACTOR))
    return true;

  bool r = true;

  if(is_method(p))
  {
    r = check_concrete_body(entity, p, opt);
  }
  else if(ast_id(p) == TK_METHODGROUP)
  {
    if(defer_guarded && !is_local_methodgroup(p))
      return true;

    for(ast_t* m = ast_child(p); m != NULL; m = ast_sibling(m))
    {
      if(!defer_guarded && can_lack_body(m))
        continue;

      if(!check_concrete_body(entity, m, opt))
        r = false;
    }
  }

  return r;
}

static bool entity_has_deferred_clash(ast_t* entity)
{
  ast_t* members = ast_childidx(entity, 4);

  if(members == NULL)
    return false;

  for(ast_t* p = ast_child(members); p != NULL; p = ast_sibling(p))
  {
    ast_t* m = (ast_id(p) == TK_METHODGROUP) ? ast_child(p) : p;

    for(; m != NULL; m = (ast_id(p) == TK_METHODGROUP) ? ast_sibling(m) : NULL)
    {
      if(is_method(m) && program_method_has_deferred_clash(entity, m))
        return true;
    }
  }

  return false;
}

// Check that the given entity, if concrete, has bodies for all methods.
static bool check_concrete_bodies(ast_t* entity, pass_opt_t* opt)
{
  pony_assert(entity != NULL);

  token_id variety = ast_id(entity);
  if((variety != TK_PRIMITIVE) && (variety != TK_STRUCT) &&
    (variety != TK_CLASS) && (variety != TK_ACTOR))
    return true;

  // When any method on this entity has a deferred signature clash, defer all
  // concrete-body checks on the entity to canonicalize_declared_caps so an
  // earlier body error does not skip deferred signature/body checks.
  if(entity_has_deferred_clash(entity))
  {
    program_set_entity_bodies_deferred(entity);
    return true;
  }

  bool r = true;
  ast_t* members = ast_childidx(entity, 4);
  pony_assert(members != NULL);

  for(ast_t* p = ast_child(members); p != NULL; p = ast_sibling(p))
  {
    if(!check_concrete_bodies_member(entity, p, true, opt))
      r = false;
  }

  return r;
}


bool is_provided_method(ast_t* method, pass_opt_t* opt)
{
  switch(ast_id(method))
  {
    case TK_FUN:
    case TK_BE:
    case TK_NEW:
      return ast_has_annotation(method, PROVIDED_ANNOTATION, opt->strtab);

    default:
      return false;
  }
}

bool method_written_in_trait(ast_t* entity, ast_t* method)
{
  if((entity == NULL) || (method == NULL))
    return false;

  ast_t* donor = (ast_t*)ast_data(method);
  return (donor != NULL) && (donor != entity) &&
    ((ast_id(donor) == TK_TRAIT) || (ast_id(donor) == TK_INTERFACE));
}

// Where `entity` takes a provided method from.
typedef struct written_source_t
{
  // What written_method returns.
  ast_t* member;

  // The types of `member`'s trait, as `entity` provides it. For each, `entries`
  // has the entry in `entity`'s provides list that gives it.
  astlist_t* types;
  astlist_t* entries;
} written_source_t;

static written_source_t find_written_source(ast_t* entity, ast_t* method,
  pass_opt_t* opt);
static void free_written_source(written_source_t* source);

// The provides entry of `entity` through which it takes `method` as written in
// a trait or interface.
static ast_t* provided_through(ast_t* entity, ast_t* method, pass_opt_t* opt)
{
  written_source_t source = find_written_source(entity, method, opt);
  ast_t* at = (source.entries != NULL) ?
    astlist_data(source.entries) : ast_child(ast_childidx(entity, 3));
  free_written_source(&source);
  return at;
}

ast_t* method_entity(ast_t* method)
{
  ast_t* members = ast_parent(method);

  // A method made from a default argument, or by omitting_method_ast, has a
  // scope and no parent.
  if(members == NULL)
    members = ast_scope_parent(method);

  if((members != NULL) && (ast_id(members) == TK_METHODGROUP))
    members = ast_parent(members);

  return (members != NULL) ? ast_parent(members) : NULL;
}

void hold_provided_errors(pass_opt_t* opt)
{
  errors_hold(opt->check.errors);
}

void release_provided_errors(ast_t* entity, ast_t* method, pass_opt_t* opt)
{
  errors_t* errors = opt->check.errors;

  if(errors_any_held(errors) && method_written_in_trait(entity, method))
  {
    ast_t* donor = (ast_t*)ast_data(method);
    ast_t* at = provided_through(entity, method, opt);

    if(at != NULL)
    {
      errors_add_provided_note(errors, ast_source(at), ast_line(at),
        ast_pos(at),
        PROVIDED_NOTE_START "%s" PROVIDED_NOTE_INHERITED "%s from %s",
        ast_name(ast_childidx(method, 1)), provider_name(entity),
        ast_name(ast_child(donor)));
    }
  }

  errors_release(errors);
}

static bool is_trait_literal_class(ast_t* entity, pass_opt_t* opt)
{
  return ast_has_annotation(entity, ANON_TRAIT_ANNOTATION, opt->strtab);
}

static void mark_provided_member(ast_t* entity, ast_t* p, pass_opt_t* opt)
{
  if(is_method(p))
  {
    if((ast_data(p) != entity) &&
      !ast_has_annotation(p, PROVIDED_ANNOTATION, opt->strtab))
      ast_add_internal_annotation(p, PROVIDED_ANNOTATION, opt->strtab);
  }
  else if(ast_id(p) == TK_METHODGROUP)
  {
    for(ast_t* m = ast_child(p); m != NULL; m = ast_sibling(m))
    {
      if((ast_data(m) != entity) &&
        !ast_has_annotation(m, PROVIDED_ANNOTATION, opt->strtab))
        ast_add_internal_annotation(m, PROVIDED_ANNOTATION, opt->strtab);
    }
  }
}

// Mark each of `entity`'s methods that is written in another trait or
// interface: its signature and any body are checked there, and the checked
// method is attached after the expr pass.
static void mark_provided_methods(ast_t* entity, pass_opt_t* opt)
{
  ast_t* members = ast_childidx(entity, 4);

  for(ast_t* p = ast_child(members); p != NULL; p = ast_sibling(p))
    mark_provided_member(entity, p, opt);
}

static void unbind_references(ast_t* ast)
{
  if(ast_id(ast) == TK_REFERENCE)
    ast_setdata(ast, NULL);

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
    unbind_references(child);
}

// A provided method's default is never checked in the provider: a call that
// needs it takes the default checked in the trait it is written in (see
// lookup_nominal). The provider's unchecked copy of a default would keep
// references bound to the template it was copied from; clear them.
static void unbind_unchecked_defaults(ast_t* params)
{
  for(ast_t* p = ast_child(params); p != NULL; p = ast_sibling(p))
  {
    ast_t* def_arg = ast_childidx(p, 2);

    if((ast_id(def_arg) != TK_NONE) && (ast_type(def_arg) == NULL))
      unbind_references(def_arg);
  }
}

static void unbind_provided_member_defaults(ast_t* p, pass_opt_t* opt)
{
  ast_t* m = (ast_id(p) == TK_METHODGROUP) ? ast_child(p) : p;

  for(; m != NULL; m = (ast_id(p) == TK_METHODGROUP) ? ast_sibling(m) : NULL)
  {
    if(is_provided_method(m, opt))
      unbind_unchecked_defaults(ast_childidx(m, 3));
  }
}

// A trait or interface keeps unchecked copies of the methods it is provided
// until the checked ones are attached. A call through it that supplies an
// argument can carry a copy's default in the method's type, with its
// references still bound. Clear them now.
static void unbind_provided_defaults(ast_t* entity, pass_opt_t* opt)
{
  ast_t* members = ast_childidx(entity, 4);

  for(ast_t* p = ast_child(members); p != NULL; p = ast_sibling(p))
    unbind_provided_member_defaults(p, opt);
}

static void strip_provided_member_bodies(ast_t* entity, ast_t* p)
{
  ast_t* m = (ast_id(p) == TK_METHODGROUP) ? ast_child(p) : p;

  for(; m != NULL; m = (ast_id(p) == TK_METHODGROUP) ? ast_sibling(m) : NULL)
  {
    if(!is_method(m) || (ast_data(m) == entity))
      continue;

    ast_t* body = ast_childidx(m, 7);
    if(ast_id(body) != TK_NONE)
    {
      remove_body_symbols(m, body);
      ast_replace(&body, ast_from(body, TK_NONE));
    }

    unbind_unchecked_defaults(ast_childidx(m, 3));
  }
}

// A type holds its provided methods as signatures; their bodies are checked
// where they are written and attached after the expr pass. Drop the bodies
// the traits pass copied.
static void strip_provided_bodies(ast_t* entity)
{
  ast_t* members = ast_childidx(entity, 4);

  for(ast_t* p = ast_child(members); p != NULL; p = ast_sibling(p))
    strip_provided_member_bodies(entity, p);
}

// A copy of `ast`, part of a method of `trait_ref`'s trait, with the trait's
// type parameters replaced by `trait_ref`'s arguments, or NULL when the
// arguments don't fit the parameters.
static ast_t* reify_from_trait(ast_t* ast, ast_t* trait_ref, pass_opt_t* opt)
{
  ast_t* trait = (ast_t*)ast_data(trait_ref);
  ast_t* typeparams = ast_childidx(trait, 1);
  ast_t* typeargs = ast_childidx(trait_ref, 2);

  if(!reify_defaults(typeparams, typeargs, true, opt))
    return NULL;

  // Close the copy so that a reference to a local in it stays paired with the
  // declaration in it.
  return reify(ast_dup_closed(ast), typeparams, typeargs, opt, false);
}

// Whether two provided types of one trait have different type arguments.
static bool typeargs_differ(ast_t* a, ast_t* b, pass_opt_t* opt)
{
  ast_t* a_arg = ast_child(ast_childidx(a, 2));
  ast_t* b_arg = ast_child(ast_childidx(b, 2));

  while((a_arg != NULL) && (b_arg != NULL))
  {
    if(!is_eqtype_exact(a_arg, b_arg, NULL, opt))
      return true;

    a_arg = ast_sibling(a_arg);
    b_arg = ast_sibling(b_arg);
  }

  return (a_arg != NULL) || (b_arg != NULL);
}

// Whether `list` holds a type with the same definition and type arguments as
// `type`.
static bool holds_same_type(astlist_t* list, ast_t* type, pass_opt_t* opt)
{
  for(astlist_t* p = list; p != NULL; p = astlist_next(p))
  {
    ast_t* t = astlist_data(p);

    if((ast_data(t) == ast_data(type)) && !typeargs_differ(t, type, opt))
      return true;
  }

  return false;
}

static void free_types(astlist_t* list)
{
  for(astlist_t* p = list; p != NULL; p = astlist_next(p))
    ast_free_unattached(astlist_data(p));

  astlist_free(list);
}

// Whether `source` is an entry in `entity`'s provides list and a method that
// the entry's trait has.
static bool is_source_of(ast_t* entity, method_source_t* source)
{
  ast_t* entry = ast_child(ast_childidx(entity, 3));

  while((entry != NULL) && (entry != source->entry))
    entry = ast_sibling(entry);

  if(entry == NULL)
    return false;

  ast_t* m = find_method((ast_t*)ast_data(entry),
    ast_name(ast_childidx(source->member, 1)));

  if((m != NULL) && (ast_id(m) == TK_METHODGROUP))
    m = ast_child(m);

  while((m != NULL) && (m != source->member))
    m = ast_sibling(m);

  return m != NULL;
}

// A trait's method that a walk has followed, and the trait's type there.
typedef struct followed_t
{
  ast_t* member;
  ast_t* type;
  struct followed_t* next;
} followed_t;

static bool is_followed(followed_t* list, ast_t* member, ast_t* type,
  pass_opt_t* opt)
{
  for(followed_t* f = list; f != NULL; f = f->next)
  {
    if((f->member == member) && !typeargs_differ(f->type, type, opt))
      return true;
  }

  return false;
}

// Follow each source of `entity`'s inherited `method` that leads to the written
// method `out->member`, and add the types of that method's trait to `out`. A
// copy that has lost its body counts too. Go in the order of the provides list,
// which can differ from the order in which `entity` took its traits: the caller
// uses the first type.
//
// The walk starts at the `entity` of find_written_source. `type` is this
// `entity` as that one provides it, and `entry` is the entry in that one's
// provides list that leads here. Both are NULL at the start.
static void collect_types(ast_t* entity, ast_t* method, ast_t* type,
  ast_t* entry, written_source_t* out, followed_t** followed, pass_opt_t* opt)
{
  method_source_t* sources = program_method_sources(entity, method);

  for(method_source_t* s = sources; s != NULL; s = s->next)
    pony_assert(is_source_of(entity, s));

  for(ast_t* e = ast_child(ast_childidx(entity, 3)); e != NULL;
    e = ast_sibling(e))
  {
    ast_t* trait = (ast_t*)ast_data(e);
    ast_t* from = (entry != NULL) ? entry : e;

    for(method_source_t* s = sources; s != NULL; s = s->next)
    {
      if((s->entry != e) || (written_method(trait, s->member) != out->member))
        continue;

      ast_t* composed = (type == NULL) ? e : reify(e, ast_childidx(entity, 1),
        ast_childidx(type, 2), opt, true);

      if(s->member != out->member)
      {
        // Two traits can both provide a third one, so the number of paths can
        // double with each such pair. Follow each method once per type.
        if(!is_followed(*followed, s->member, composed, opt))
        {
          followed_t* f = POOL_ALLOC(followed_t);
          f->member = s->member;
          f->type = ast_dup(composed);
          f->next = *followed;
          *followed = f;
          collect_types(trait, s->member, composed, from, out, followed, opt);
        }
      }
      else if(!holds_same_type(out->types, composed, opt))
      {
        out->types = astlist_append(out->types, ast_dup(composed));
        out->entries = astlist_append(out->entries, from);
      }

      if(composed != e)
        ast_free_unattached(composed);
    }
  }
}

// Where `entity` takes its inherited `method` from. The caller frees the result
// with free_written_source.
static written_source_t find_written_source(ast_t* entity, ast_t* method,
  pass_opt_t* opt)
{
  written_source_t out = {written_method(entity, method), NULL, NULL};
  followed_t* followed = NULL;

  if(out.member != NULL)
    collect_types(entity, method, NULL, NULL, &out, &followed, opt);

  while(followed != NULL)
  {
    followed_t* next = followed->next;
    ast_free_unattached(followed->type);
    POOL_FREE(followed_t, followed);
    followed = next;
  }

  return out;
}

// A type, and the method that its provides list gives it under two sets of type
// arguments of the trait that wrote the method.
typedef struct two_sets_t
{
  ast_t* provider;
  ast_t* method;
} two_sets_t;

// Find where `entity`'s inherited `method` is under two sets of type arguments:
// in a trait or interface that `entity` takes it through, directly or not, or
// else in `entity`. Returns false if it isn't, and otherwise sets `found` to
// that type and its method. `seen` has the methods already searched.
//
// Compare the sets in each trait's own terms, not with the type arguments that
// it is provided with. Those can make its two sets the same, but the trait
// still has no body for the method.
static bool find_two_sets(ast_t* entity, ast_t* method, astlist_t** seen,
  two_sets_t* found, pass_opt_t* opt)
{
  ast_t* written = written_method(entity, method);

  for(method_source_t* s = program_method_sources(entity, method); s != NULL;
    s = s->next)
  {
    ast_t* provided = (ast_t*)ast_data(s->entry);

    if((s->member == written) || (astlist_find(*seen, s->member) != NULL) ||
      (written_method(provided, s->member) != written))
      continue;

    *seen = astlist_push(*seen, s->member);

    if(find_two_sets(provided, s->member, seen, found, opt))
      return true;
  }

  written_source_t source = find_written_source(entity, method, opt);
  bool two_sets = astlist_length(source.types) > 1;
  free_written_source(&source);

  if(two_sets)
  {
    found->provider = entity;
    found->method = method;
  }

  return two_sets;
}

static bool has_two_sets(ast_t* entity, ast_t* method, two_sets_t* found,
  pass_opt_t* opt)
{
  ast_t* written_in = (ast_t*)ast_data(method);

  if(ast_id(ast_childidx(written_in, 1)) == TK_NONE)
    return false;

  astlist_t* seen = NULL;
  bool two_sets = find_two_sets(entity, method, &seen, found, opt);
  astlist_free(seen);
  return two_sets;
}

// The number of `entity`'s methods other than `method` that also come from
// `trait`, and that `entity` or a trait it provides takes under two sets of
// type arguments.
static size_t more_two_set_methods(ast_t* entity, ast_t* trait,
  ast_t* method, pass_opt_t* opt)
{
  size_t count = 0;

  for(ast_t* p = ast_child(ast_childidx(entity, 4)); p != NULL;
    p = ast_sibling(p))
  {
    ast_t* m = (ast_id(p) == TK_METHODGROUP) ? ast_child(p) : p;

    for(; m != NULL; m = (ast_id(p) == TK_METHODGROUP) ? ast_sibling(m) : NULL)
    {
      if((m == method) || !is_method(m) || (ast_data(m) != trait) ||
        can_lack_body(m) || (ast_id(ast_childidx(m, 7)) != TK_NONE))
        continue;

      two_sets_t found;

      if(has_two_sets(entity, m, &found, opt))
        count++;
    }
  }

  return count;
}

static bool is_single_decl_generic_provided(ast_t* entity, ast_t* method,
  pass_opt_t* opt);
static ast_t* resolve_effective_source(ast_t* entity, ast_t* method,
  pass_opt_t* opt);
static bool find_effective_source_ref(ast_t* entity, ast_t* method,
  ast_t* eff_member, ast_t** out_trait_ref, pass_opt_t* opt);
static void canonicalize_ast_and_types(ast_t* ast, bool* changed);
static void collect_entities_topo(ast_t* ast, ast_t*** out_entities,
  size_t* out_count, size_t* out_cap);

static void free_written_source(written_source_t* source)
{
  free_types(source->types);
  astlist_free(source->entries);
}

// `reported` holds the traits for which `entity` has already had the error for
// a method under two sets of type arguments, so each trait gets one such error
// at `entity`, however many of its methods `entity` takes.
static bool resimplify_inherited_guard(ast_t* method, pass_opt_t* opt)
{
  if(ast_id(ast_childidx(method, 5)) == TK_NONE)
    return true;

  bool keep_true_spec = (ast_parent(method) != NULL) &&
    (ast_id(ast_parent(method)) == TK_METHODGROUP) &&
    (ast_child(ast_parent(method)) != method) &&
    method_is_true_spec(method, opt);

  if(keep_true_spec)
    return true;

  iftype_eval_t e = guard_simplify_on_method(method, opt);

  if(e == IFTYPE_INDETERMINATE)
  {
    ast_error(opt->check.errors, ast_childidx(method, 5),
      "cannot decide iftype specialization guard for inherited method '%s'",
      ast_name(ast_childidx(method, 1)));
    return false;
  }

  // A specialization that isn't in the place of the unguarded method can keep
  // an IFTYPE_FALSE guard. simplify_per_trait_member drops a specialization
  // with a false guard, but it evaluates the guard before the method has the
  // trait's checked constraints, and can get IFTYPE_UNDECIDED. No call
  // selects the specialization, so it can stay.

  // A method in the place of the unguarded method, on its own or first in
  // a group, has a guard here only if it is a specialization that replaced
  // the unguarded method because its guard always holds. The subtype checks
  // read the method as unguarded, so it can't keep the guard.
  ast_t* parent = ast_parent(method);
  bool is_unguarded = (parent == NULL) ||
    (ast_id(parent) != TK_METHODGROUP) || (ast_child(parent) == method);

  // The guard is IFTYPE_UNDECIDED if a trait between has the proof, for its
  // own constraint, but ponyc finds none for the constraint of this type. It
  // is IFTYPE_FALSE only if no type argument fits the method's type
  // parameters here. Then nothing can call the method.
  if(is_unguarded && (e != IFTYPE_TRUE))
    guard_clear_on_method(method, opt);

  return true;
}

static bool attach_body(ast_t* entity, ast_t* method, astlist_t** reported,
  pass_opt_t* opt)
{
  // The method is the one written in the trait it came from, checked there
  // once, with that trait's type arguments as this type provides it.
  ast_t* written_in = (ast_t*)ast_data(method);
  const char* name = ast_name(ast_childidx(method, 1));
  written_source_t source = find_written_source(entity, method, opt);
  bool cant_run = ast_checkflag(method, AST_FLAG_CANT_RUN) != 0;
  ast_t* member = source.member;

  if(member == NULL)
  {
    free_written_source(&source);
    ast_error(opt->check.errors, method,
      "internal error: no source found for provided method '%s'", name);
    return false;
  }

  // The body stays behind if no source has it or if it's ambiguous. A method
  // with AST_FLAG_OVERRIDDEN_DEFAULT can't run, so it needs none.
  bool signature_only = !deciding_source(entity, method)->body ||
    ast_checkflag(method, AST_FLAG_AMBIGUOUS) ||
    ast_checkflag(method, AST_FLAG_OVERRIDDEN_DEFAULT);

  pony_assert(ast_data(member) == ast_data(method));
  pony_assert(signature_only || (ast_id(ast_childidx(member, 7)) != TK_NONE));
  pony_assert(!signature_only || !is_concrete_entity(entity) ||
    can_lack_body(method));

  // The body was checked once, in its trait. Under two different sets of the
  // trait's type arguments it can mean two different things, and taking
  // either would depend on the order of the provides list, so a concrete type
  // has to define the method itself. A trait or interface takes only the
  // signature. So does an entity that takes an abstract method, or one that
  // keeps only its signature. The signature is the same for each set, so use
  // the first.
  two_sets_t found;
  bool two_sets = !signature_only &&
    has_two_sets(entity, method, &found, opt);

  if(two_sets && !cant_run && is_concrete_entity(entity))
  {
    if(astlist_find(*reported, written_in) == NULL)
    {
      *reported = astlist_push(*reported, written_in);

      if(found.provider != entity)
      {
        free_written_source(&source);
        source = find_written_source(found.provider, found.method, opt);
      }

      const char* a = ast_print_type_no_cap(
        astlist_data(source.types), opt->strtab);
      const char* b = ast_print_type_no_cap(
        astlist_data(astlist_next(source.types)), opt->strtab);

      if(found.provider == entity)
        ast_error(opt->check.errors, ast_childidx(entity, 3),
          "%s can't take %s's method '%s' under two sets of type arguments, "
          "%s and %s", provider_name(entity), ast_name(ast_child(written_in)),
          name, a, b);
      else
        ast_error(opt->check.errors, ast_childidx(entity, 3),
          "%s can't take %s's method '%s', because %s provides it under two "
          "sets of type arguments, %s and %s", provider_name(entity),
          ast_name(ast_child(written_in)), name,
          provider_name(found.provider), a, b);

      astlist_t* t = source.types;
      astlist_t* e = source.entries;
      for(size_t i = 0; i < 2; i++)
      {
        ast_error_continue(opt->check.errors, astlist_data(e),
          "%s comes from here",
          ast_print_type_no_cap(astlist_data(t), opt->strtab));
        t = astlist_next(t);
        e = astlist_next(e);
      }

      if(ast_id(ast_childidx(method, 5)) == TK_NONE)
        ast_error_continue(opt->check.errors, member,
          "the method is here; giving %s its own '%s' resolves this",
          provider_name(entity), ast_name(ast_childidx(method, 1)));
      else
        ast_error_continue(opt->check.errors, member,
          "the method is here; giving %s its own '%s' with this guard "
          "resolves this", provider_name(entity),
          ast_name(ast_childidx(method, 1)));

      size_t more = more_two_set_methods(entity, written_in, method, opt);

      if(more > 0)
        ast_error_continue(opt->check.errors, ast_childidx(entity, 3),
          "%s takes %zu more of %s's methods this way, and needs its own "
          "definition of each", provider_name(entity), more,
          ast_name(ast_child(written_in)));
    }

    free_written_source(&source);
    return false;
  }

  ast_t* eff_ref = NULL;
  ast_t* eff_member = resolve_effective_source(entity, method, opt);
  bool single_decl_gen = (eff_member != NULL) &&
    (ast_id(ast_childidx(entity, 1)) != TK_NONE);

  // signature_only strips the checked body from an intermediate trait's
  // overridden default; fall back to the original written member instead.
  if((eff_member != NULL) && (eff_member != member) &&
    ast_checkflag(eff_member, AST_FLAG_OVERRIDDEN_DEFAULT))
    eff_member = NULL;
  ast_t* reify_member = member;
  ast_t* reify_type = astlist_data(source.types);

  if((eff_member != NULL) && (eff_member != member) && !signature_only &&
    !two_sets && (ast_id(ast_childidx(eff_member, 7)) == TK_NONE))
  {
    free_written_source(&source);
    return false;
  }

  if(single_decl_gen)
    program_push_suppress_cap_canon(entity);

  if((eff_member != NULL) && (eff_member != member) &&
    find_effective_source_ref(entity, method, eff_member, &eff_ref, opt) &&
    (eff_ref != NULL))
  {
    reify_member = eff_member;
    reify_type = eff_ref;
  }

  ast_t* reified = reify_provides_type(entity, reify_member, reify_type, true,
    opt);

  if(single_decl_gen)
    program_pop_suppress_cap_canon(entity);
  ast_free_unattached(eff_ref);
  free_written_source(&source);

  if(reified == NULL)
    return false;

  // The signature the traits pass gave the type came from a method that
  // had not been checked. Take the checked method's parameters, result,
  // guard and body into the method node the type's own code already refers
  // to. Code checked against the signature also refers to the method's own
  // type parameters, so those stay, and the checked parts are pointed at
  // them in place of the checked method's.
  static const size_t taken[] = {3, 4, 5, 7};
  signature_only = signature_only || two_sets;
  size_t take_count = signature_only ? 3 :
    (sizeof(taken) / sizeof(taken[0]));

  for(size_t i = 0; i < take_count; i++)
  {
    ast_t* from = ast_childidx(reified, taken[i]);
    ast_t* to = ast_childidx(method, taken[i]);

    pony_assert(!((taken[i] == 5) && (ast_id(from) == TK_NONE) &&
      (ast_id(to) != TK_NONE)));

    graft_body_typeparams(from, ast_childidx(reified, 2),
      ast_childidx(method, 2), opt);

    if(!single_decl_gen)
      canonicalize_ast_and_types(from, NULL);

    ast_swap(from, ast_from(from, TK_NONE));
    ast_replace(&to, from);
  }

  if(signature_only)
  {
    ast_t* reified_body = ast_childidx(reified, 7);

    if(ast_id(reified_body) != TK_NONE)
      remove_body_symbols(reified, reified_body);

    ast_t* method_body = ast_childidx(method, 7);

    if(ast_id(method_body) != TK_NONE)
      ast_replace(&method_body, ast_from(method, TK_NONE));
  }

  unbind_unchecked_defaults(ast_childidx(method, 3));
  ast_clear_local(method);
  symtab_t* symtab = ast_get_symtab(reified);
  size_t i = HASHMAP_BEGIN;
  symbol_t* sym;

  // Copy the checked method's symbols, which name its parameters and
  // locals. A type parameter's symbol names the method's own parameter in
  // the same position, since the method keeps its own. A case-insensitive
  // entry is skipped: adding the name it was made for makes it again.
  while((sym = symtab_next(symtab, &i)) != NULL)
  {
    ast_t* def = sym->def;

    if(def == NULL)
      continue;

    if(ast_id(def) == TK_TYPEPARAM)
    {
      int index = typeparam_root_index(ast_childidx(reified, 2), def);

      if(index >= 0)
      {
        def = ast_childidx(ast_childidx(method, 2), (size_t)index);
      }
      else
      {
        // Keep narrowed TK_TYPEPARAMs whose narrowing store moved into
        // `method`'s child 5; drop any still owned by `reified`.
        ast_t* owner = ast_parent(def);

        while((owner != NULL) && (owner != method) && (owner != reified))
          owner = ast_parent(owner);

        if(owner != method)
          def = NULL;
      }
    }

    if(def != NULL)
      ast_set(method, sym->name, def, sym->status, true, opt->strtab);
  }

  ast_free_unattached(reified);

  // Replacing child 5 above brought in the trait's unsimplified checked guard.
  // Re-simplify it on `method` so checked types and narrowing stores match the
  // simplified signature, except when `method` is a retained IFTYPE_TRUE
  // specialization in a methodgroup whose guard must stay non-TK_NONE.
  return resimplify_inherited_guard(method, opt);
}

// `type`, the trait's type that `this` has in a provided body, with the
// trait replaced by `entity` and the capability, ephemerality and arrow kept.
// NULL when `type` is not the type of a value of the trait.
static ast_t* entity_typed(ast_t* type, ast_t* entity, ast_t* at,
  pass_opt_t* opt)
{
  if(type == NULL)
    return NULL;

  ast_t* nominal = (ast_id(type) == TK_ARROW) ? ast_childidx(type, 1) : type;

  if(ast_id(nominal) != TK_NOMINAL)
    return NULL;

  ast_t* concrete = type_for_class(opt, entity, at,
    type_cap(nominal), type_eph(nominal), true);

  if(nominal == type)
    return concrete;

  ast_t* retyped = ast_dup(type);
  ast_t* inner = ast_childidx(retyped, 1);
  ast_replace(&inner, concrete);
  return retyped;
}

// The call made through `chain`, a chain node whose receiver is the chain's
// value. With type arguments, the chain is the receiver of a second chain
// node that holds them, under the call.
static ast_t* chain_call(ast_t* chain)
{
  ast_t* up = ast_parent(chain);

  if((ast_id(up) == ast_id(chain)) && (ast_child(up) == chain))
    up = ast_parent(up);

  return up;
}

// A sequence whose value is `node`'s, or a chain call whose receiver is
// `node`, has the type `node` had; give it `node`'s new type, and so on up.
// Code generation converts a value by the type of the expression that holds
// it, so a wrapper with the trait's type would box or cast as the trait.
// A local that the source binds to `this` keeps the trait's type: a `var` can
// be assigned any value of the trait, and a `let` has the type a `var` would.
// Returns the outermost of these expressions, or `node` if there's none.
static ast_t* retype_holders(ast_t* node)
{
  for(;;)
  {
    ast_t* parent = ast_parent(node);

    if(parent == NULL)
      return node;

    ast_t* holder = NULL;

    if((ast_id(parent) == TK_SEQ) && (ast_childlast(parent) == node) &&
      (ast_type(parent) != NULL))
    {
      holder = parent;
    } else if(((ast_id(parent) == TK_FUNCHAIN) ||
      (ast_id(parent) == TK_BECHAIN)) && (ast_child(parent) == node)) {
      ast_t* call = chain_call(parent);

      if((call != NULL) && (ast_id(call) == TK_CALL) &&
        (ast_type(call) != NULL))
        holder = call;
    }

    if(holder == NULL)
      return node;

    ast_settype(holder, ast_dup(ast_type(node)));
    node = holder;
  }
}

static void set_entity_type(ast_t* ast, ast_t* entity, pass_opt_t* opt)
{
  ast_t* retyped = entity_typed(ast_type(ast), entity, ast, opt);

  if(retyped != NULL)
    ast_settype(ast, retyped);
}

static void retype_local_refs(ast_t* ast, const char* name, ast_t* entity,
  pass_opt_t* opt)
{
  if((ast_id(ast) == TK_LETREF) && (ast_name(ast_child(ast)) == name))
    set_entity_type(ast, entity, opt);

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
    retype_local_refs(child, name, entity, opt);
}

// If `value`, whose value is `this`, is the iterator of a for loop, give the
// local that holds it the type of `entity` too. The source has no such local,
// so the calls of has_next and next are calls on `this`.
static void retype_for_iterator(ast_t* value, ast_t* entity, pass_opt_t* opt)
{
  ast_t* assign = ast_parent(value);

  if((assign == NULL) || (ast_id(assign) != TK_ASSIGN))
    return;

  AST_GET_CHILDREN(assign, local, right);

  if((right != value) || (ast_id(local) != TK_LET) ||
    !ast_has_annotation(local, FOR_ITERATOR_ANNOTATION, opt->strtab))
    return;

  ast_t* id = ast_child(local);
  set_entity_type(local, entity, opt);
  set_entity_type(id, entity, opt);

  for(ast_t* ast = ast_sibling(assign); ast != NULL; ast = ast_sibling(ast))
    retype_local_refs(ast, ast_name(id), entity, opt);
}

// A provided body was checked with `this` typed as the trait it is written in.
// Once the body belongs to a type that provides the trait, `this` is a value
// of that type: give each `this` node that type, keeping its capability,
// ephemerality and arrow.
static void retype_this(ast_t* ast, ast_t* entity, pass_opt_t* opt)
{
  if(ast_id(ast) == TK_THIS)
  {
    ast_t* retyped = entity_typed(ast_type(ast), entity, ast, opt);

    if(retyped != NULL)
    {
      ast_settype(ast, retyped);
      retype_for_iterator(retype_holders(ast), entity, opt);
    }
  }

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
    retype_this(child, entity, opt);
}

// The trait's method that the provided method `method` is taken from, or NULL
// if there is none. If the result isn't NULL and `trait_ref` isn't NULL,
// `trait_ref` gets the type that the trait has as a provided type, which the
// caller frees.
static ast_t* provided_source_member(ast_t* method, ast_t** trait_ref,
  pass_opt_t* opt)
{
  ast_t* entity = method_entity(method);
  ast_t* written_in = (ast_t*)ast_data(method);

  if((entity == NULL) || (written_in == NULL) || (written_in == entity) ||
    !is_provided_method(method, opt))
    return NULL;

  written_source_t source = find_written_source(entity, method, opt);
  pony_assert((source.member == NULL) ||
    (ast_data(source.member) == written_in));

  if((source.member != NULL) && (trait_ref != NULL))
    *trait_ref = ast_dup(astlist_data(source.types));

  free_written_source(&source);
  return source.member;
}

ast_t* provided_source(ast_t* method, pass_opt_t* opt)
{
  ast_t* source;

  if(!ast_checkflag(method, AST_FLAG_AMBIGUOUS))
  {
    source = provided_source_member(method, NULL, opt);
  }
  else if(ast_checkflag(method, AST_FLAG_CANT_RUN))
  {
    // Conflicting declarations aren't an error then. `method` has no body, but
    // whether a match on a primitive matches its type alone depends on what the
    // body of eq compares. So give the first body. If there are two, the order
    // of the provides list decides which one that is. If type arguments select
    // the specialization after all, add_rmethod in reach.c reports an error.
    written_methods_t found = {NULL, NULL, NULL, NULL, NULL};
    find_written_methods(method_entity(method), method, &found);
    astlist_free(found.seen);
    astlist_free(found.all);
    source = found.body;
  }
  else
  {
    return NULL;
  }

  if((source == NULL) || (ast_id(ast_childidx(source, 7)) == TK_NONE))
    return NULL;

  return source;
}

ast_t* provided_signature_source(ast_t* method, pass_opt_t* opt)
{
  return provided_source_member(method, NULL, opt);
}

astlist_t* provided_signature_sources(ast_t* method, pass_opt_t* opt)
{
  if(provided_signature_source(method, opt) == NULL)
    return NULL;

  written_methods_t found = {NULL, NULL, NULL, NULL, NULL};
  find_written_methods(method_entity(method), method, &found);
  astlist_free(found.seen);
  return found.all;
}

bool take_provided_default(ast_t* method, ast_t* param, pass_opt_t* opt)
{
  ast_t* entity = method_entity(method);
  ast_t* trait_ref = NULL;
  ast_t* member = NULL;

  ast_t* eff_member = (entity != NULL) ?
    resolve_effective_source(entity, method, opt) : NULL;
  bool single_decl_gen = (eff_member != NULL) &&
    (ast_id(ast_childidx(entity, 1)) != TK_NONE);

  if((eff_member != NULL) && (eff_member != written_method(entity, method)))
  {
    if(single_decl_gen)
      program_push_suppress_cap_canon(entity);

    bool found = find_effective_source_ref(entity, method, eff_member,
      &trait_ref, opt);

    if(single_decl_gen)
      program_pop_suppress_cap_canon(entity);

    if(found)
    {
      member = eff_member;
      ast_t* m_param = ast_childidx(ast_childidx(member, 3), ast_index(param));

      if((ast_type(ast_childidx(m_param, 2)) == NULL) &&
        !take_provided_default(member, m_param, opt))
      {
        ast_free_unattached(trait_ref);
        return false;
      }
    }
  } else {
    member = provided_source_member(method, &trait_ref, opt);
  }

  if(member == NULL)
    return false;

  if(single_decl_gen)
    program_push_suppress_cap_canon(entity);

  // The default as the trait checked it, with the trait's method type
  // parameters replaced by the provider method's, by position.
  ast_t* source = ast_childidx(ast_childidx(ast_childidx(member, 3),
    ast_index(param)), 2);
  ast_t* from = reify_from_trait(source, trait_ref, opt);

  if(single_decl_gen)
    program_pop_suppress_cap_canon(entity);
  ast_free_unattached(trait_ref);

  if(from == NULL)
    return false;

  // A default of a specialization can refer to a type parameter as its guard
  // narrows it. That one belongs to the trait's guard, which isn't in the copy.
  guard_drop_narrowed_refs(from, ast_childidx(member, 5));
  graft_body_typeparams(from, ast_childidx(member, 2), ast_childidx(method, 2),
    opt);

  if(!single_decl_gen)
    canonicalize_ast_and_types(from, NULL);

  ast_t* to = ast_childidx(param, 2);
  ast_replace(&to, from);
  return true;
}

// Whether `method_ref` is the method of an `addressof`, with or without type
// arguments.
static bool is_method_address(ast_t* method_ref)
{
  ast_t* parent = ast_parent(method_ref);

  // Type arguments wrap the reference in another one.
  if(((ast_id(parent) == TK_FUNREF) || (ast_id(parent) == TK_BEREF)) &&
    (ast_child(parent) == method_ref))
    parent = ast_parent(parent);

  return ast_id(parent) == TK_ADDRESS;
}

// A struct is not a subtype of the traits it provides, so in a body it is
// provided, a value that is `this` can be used only where a struct value can
// stand in for the trait's: as the receiver of a call, or compared with `is`,
// `isnt` or `digestof`. It can also be the value of a chain that is itself
// used only in those ways. Whether `node`, whose value is `this`, is used only
// in those ways. `addressof this.m` isn't one of them: the function that C gets
// takes the trait's type.
static bool struct_value_ok(ast_t* node, pass_opt_t* opt)
{
  // Parentheses make a sequence. Its value is that of the last expression.
  ast_t* parent = ast_parent(node);

  while((ast_id(parent) == TK_SEQ) && (ast_childlast(parent) == node) &&
    (ast_id(ast_parent(parent)) != TK_FUN) &&
    (ast_id(ast_parent(parent)) != TK_BE) &&
    (ast_id(ast_parent(parent)) != TK_NEW))
  {
    node = parent;
    parent = ast_parent(node);
  }

  switch(ast_id(parent))
  {
    case TK_FUNREF:
    case TK_BEREF:
      return (ast_child(parent) == node) && !is_method_address(parent);

    // A chain's value is its receiver.
    case TK_FUNCHAIN:
    case TK_BECHAIN:
    {
      if(ast_child(parent) != node)
        return false;

      ast_t* call = chain_call(parent);
      return !is_result_needed(call, opt) || struct_value_ok(call, opt);
    }

    case TK_IS:
    case TK_ISNT:
    case TK_DIGESTOF:
      return true;

    default:
      return false;
  }
}

// The first use of `this` in `ast` that struct_value_ok doesn't allow, or
// NULL.
static ast_t* struct_this_as_value(ast_t* ast, pass_opt_t* opt)
{
  if((ast_id(ast) == TK_THIS) && !struct_value_ok(ast, opt))
    return ast;

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    ast_t* found = struct_this_as_value(child, opt);

    if(found != NULL)
      return found;
  }

  return NULL;
}

// Report a struct's provided method that uses `this` as a value, once.
static bool check_struct_this(ast_t* method, ast_t* entity, pass_opt_t* opt)
{
  ast_t* value = struct_this_as_value(ast_childidx(method, 7), opt);

  if(value == NULL)
    return true;

  hold_provided_errors(opt);
  ast_error(opt->check.errors, value,
    "a struct can't inherit a method that uses 'this' as a value");
  release_provided_errors(entity, method, opt);
  ast_error_continue(opt->check.errors, ast_child(entity),
    "giving %s its own '%s' resolves this", ast_name(ast_child(entity)),
    ast_name(ast_childidx(method, 1)));
  return false;
}

static bool attach_type_bodies(ast_t* entity, pass_opt_t* opt)
{
  ast_t* members = ast_childidx(entity, 4);
  astlist_t* reported = NULL;
  bool ok = true;

  for(ast_t* p = ast_child(members); p != NULL; p = ast_sibling(p))
  {
    ast_t* m = (ast_id(p) == TK_METHODGROUP) ? ast_child(p) : p;

    for(; m != NULL; m = (ast_id(p) == TK_METHODGROUP) ? ast_sibling(m) : NULL)
    {
      if(!is_method(m) || (ast_data(m) == entity) ||
        (ast_id(ast_childidx(m, 7)) != TK_NONE))
        continue;

      if(!attach_body(entity, m, &reported, opt))
        ok = false;
      else if((ast_id(entity) == TK_STRUCT) &&
        !check_struct_this(m, entity, opt))
        ok = false;
      else
        retype_this(ast_childidx(m, 7), entity, opt);
    }
  }

  astlist_free(reported);
  return ok;
}

static bool is_concrete_entity(ast_t* entity)
{
  switch(ast_id(entity))
  {
    case TK_CLASS:
    case TK_ACTOR:
    case TK_PRIMITIVE:
    case TK_STRUCT:
      return true;

    default:
      return false;
  }
}

bool attach_provided_bodies(ast_t* program, pass_opt_t* opt)
{
  // A later run on the same program gets the first run's result.
  attach_state_t state = program_attach_state(program);
  if(state != ATTACH_NOT_RUN)
    return state == ATTACH_SUCCEEDED;

  bool ok = true;
  ast_t** entities = NULL;
  size_t count = 0;
  size_t cap = 0;
  collect_entities_topo(program, &entities, &count, &cap);

  for(size_t i = 0; i < count; i++)
  {
    ast_t* entity = entities[i];

    if((ast_id(entity) == TK_TRAIT) || (ast_id(entity) == TK_INTERFACE))
    {
      // A trait kept its unchecked copies of provided methods for the
      // traits pass's checks. Take the checked ones instead.
      strip_provided_bodies(entity);

      if(!attach_type_bodies(entity, opt))
        ok = false;
    } else if(is_concrete_entity(entity) &&
      !attach_type_bodies(entity, opt)) {
      ok = false;
    }
  }

  if(entities != NULL)
    ponyint_pool_free_size(cap * sizeof(ast_t*), entities);

  program_set_attach_state(program, ok ? ATTACH_SUCCEEDED : ATTACH_FAILED);
  return ok;
}

static void make_member_templates(ast_t* entity, ast_t* p, pass_opt_t* opt)
{
  ast_t* m = (ast_id(p) == TK_METHODGROUP) ? ast_child(p) : p;

  for(; m != NULL; m = (ast_id(p) == TK_METHODGROUP) ? ast_sibling(m) : NULL)
  {
    if(!is_method(m))
      continue;

    ast_t* copy = ast_dup_closed(m);

    // A method the entity takes from another trait has its names bound already.
    if(program_is_local_method(entity, m))
    {
      for(ast_t* param = ast_child(ast_childidx(copy, 3)); param != NULL;
        param = ast_sibling(param))
      {
        ast_t* def_arg = ast_childidx(param, 2);
        bind_default_names(&def_arg, opt);
      }
    }

    program_set_template(entity, m, copy);
  }
}

// Keep a closed copy of each method of a trait or interface, taken once its
// methods are complete, before any check of them. Every type that provides the
// trait takes its signatures from these, so each compares the same text.
static void make_templates(ast_t* entity, pass_opt_t* opt)
{
  ast_t* members = ast_childidx(entity, 4);

  for(ast_t* p = ast_child(members); p != NULL; p = ast_sibling(p))
    make_member_templates(entity, p, opt);
}

// The trait method a provided method is copied from: its template, taken
// before any check of it, so every provider compares the same text. A trait
// whose methods are not complete has no templates.
static ast_t* provided_template(ast_t* member)
{
  ast_t* template_method = program_template(member, member);
  return (template_method != NULL) ? template_method : member;
}

// Reports each method of the type that has an `iftype` guard and no unguarded
// declaration in the type, written or inherited. A method with both is in a
// method group, and the first member of the group is the unguarded one.
static bool check_unguarded_declarations(ast_t* entity, pass_opt_t* opt)
{
  bool ok = true;

  for(ast_t* member = ast_child(ast_childidx(entity, 4)); member != NULL;
    member = ast_sibling(member))
  {
    if(!is_method(member) || (ast_id(ast_childidx(member, 5)) == TK_NONE))
      continue;

    // This runs only when every provider passed this check, so an inherited
    // guarded method is always in a group.
    pony_assert(program_is_local_method(entity, member));

    ast_error(opt->check.errors, member,
      "'%s' has an iftype specialization but no default method (without a "
      "guard)", ast_name(ast_childidx(member, 1)));
    ok = false;
  }

  return ok;
}

// Add provided methods to the given entity.
static bool trait_entity(ast_t* entity, pass_opt_t* opt)
{
  pony_assert(entity != NULL);

  int state = ast_checkflag(entity,
    AST_FLAG_RECURSE_1 | AST_FLAG_DONE_1 | AST_FLAG_ERROR_1);

  // A type reached again while in progress is a recursive definition.
  // trait_entity returns false for a type that failed.
  switch(state)
  {
    case 0:
      ast_setflag(entity, AST_FLAG_RECURSE_1);
      break;

    case AST_FLAG_RECURSE_1:
      ast_error(opt->check.errors, entity,
        "traits and interfaces can't be recursive");
      ast_clearflag(entity, AST_FLAG_RECURSE_1);
      ast_setflag(entity, AST_FLAG_ERROR_1);
      return false;

    case AST_FLAG_DONE_1:
      return true;

    case AST_FLAG_ERROR_1:
    case AST_FLAG_ERROR_1 | AST_FLAG_DONE_1:
      return false;

    default:
      pony_assert(0);
      return false;
  }

  setup_local_methods(entity);

  bool r =
    provided_methods(entity, opt) &&
    check_concrete_bodies(entity, opt);

  r = finish_methods(entity, opt, r);

  if(r)
    r = check_unguarded_declarations(entity, opt);

  if(r && ((ast_id(entity) == TK_TRAIT) || (ast_id(entity) == TK_INTERFACE)))
  {
    make_templates(entity, opt);

    // A trait keeps the copies of the methods it is provided until the
    // checked ones are attached: the templates made from its methods above
    // show the types that provide it which methods have a body. Each method
    // is checked once, in the trait it is written in.
    mark_provided_methods(entity, opt);
    unbind_provided_defaults(entity, opt);
  }

  // A concrete type takes its provided methods' signatures now and their
  // bodies, checked once where they are written, after the expr pass. A class
  // made from a literal written in a trait's methods does so even when its
  // traits pass failed: its bodies would report the trait's errors again.
  if(is_trait_literal_class(entity, opt) || (r && is_concrete_entity(entity)))
  {
    mark_provided_methods(entity, opt);
    strip_provided_bodies(entity);
  }

  ast_clearflag(entity, AST_FLAG_RECURSE_1);
  ast_setflag(entity, AST_FLAG_DONE_1);

  // A later trait_entity call on this type returns false, so a type that lists
  // this type stops and takes none of its methods.
  if(!r)
    ast_setflag(entity, AST_FLAG_ERROR_1);

  return r;
}


// Check that embed fields are not recursive.
static bool embed_fields(ast_t* entity, pass_opt_t* opt)
{
  pony_assert(entity != NULL);

  int state = ast_checkflag(entity,
    AST_FLAG_RECURSE_2 | AST_FLAG_DONE_2 | AST_FLAG_ERROR_2);

  // Check for recursive embeds
  switch(state)
  {
    case 0:
      ast_setflag(entity, AST_FLAG_RECURSE_2);
      break;

    case AST_FLAG_RECURSE_2:
      ast_error(opt->check.errors, entity,
        "embedded fields can't be recursive");
      ast_clearflag(entity, AST_FLAG_RECURSE_2);
      ast_setflag(entity, AST_FLAG_ERROR_2);
      return false;

    case AST_FLAG_DONE_2:
      return true;

    case AST_FLAG_ERROR_2:
      return false;

    default:
      pony_assert(0);
      return false;
  }

  AST_GET_CHILDREN(entity, id, typeparams, cap, provides, members);
  ast_t* member = ast_child(members);

  while(member != NULL)
  {
    if(ast_id(member) == TK_EMBED)
    {
      AST_GET_CHILDREN(member, f_id, f_type);
      ast_t* def = typealias_nominal_def(f_type);

      if(def == NULL)
      {
        ast_t* owned = NULL;
        ast_t* base = unfold_arrow_right_end(f_type, &owned);

        if((base != NULL) && (ast_id(base) == TK_NOMINAL))
          def = (ast_t*)ast_data(base);

        ast_free_unattached(owned);

        if((def == NULL) ||
          ((ast_id(def) != TK_CLASS) && (ast_id(def) != TK_STRUCT)))
        {
          member = ast_sibling(member);
          continue;
        }
      }

      if(!embed_fields(def, opt))
        return false;
    }

    member = ast_sibling(member);
  }

  ast_clearflag(entity, AST_FLAG_RECURSE_2);
  ast_setflag(entity, AST_FLAG_DONE_2);
  return true;
}


// Setup the type, or lack thereof, for local variable declarations.
// This is not really anything to do with traits, but must be done before the
// expr pass (to allow initialisation references to the variable type) but
// after the name pass (to get temporal capabilities).
static void local_types(ast_t* ast)
{
  pony_assert(ast != NULL);

  // Setup type or mark as inferred now to allow calling create on a
  // non-inferred local to initialise itself
  AST_GET_CHILDREN(ast, id, type);
  pony_assert(type != NULL);

  if(ast_id(type) == TK_NONE)
  {
    if(is_name_dontcare(ast_name(id)))
      type = ast_from(id, TK_DONTCARETYPE);
    else
      type = ast_from(id, TK_INFERTYPE);
  }

  ast_settype(id, type);
  ast_settype(ast, type);
}


static ast_result_t add_comparable_method(ast_t* ast, ast_t* members,
  ast_t* id, ast_t* typeargs, const char* name, token_id cmp_op,
  pass_opt_t* opt)
{
  if(has_member(members, name, opt))
    return AST_OK;

  const char* name_str = stringtab(opt->strtab, name);
  ast_t* existing = ast_get_case(ast, name_str, opt->strtab);

  if(existing != NULL)
  {
    ast_t* prev_site = NULL;
    const char* prev_name = symtab_clash_name(ast, existing, name_str,
      &prev_site, opt);

    ast_error(opt->check.errors, ast, "can't reuse name '%s'", name_str);

    if(prev_name == name_str)
      ast_error_continue(opt->check.errors, prev_site,
        "previous use of '%s'", name_str);
    else
      ast_error_continue(opt->check.errors, prev_site,
        "previous use of '%s' differs only by case", prev_name);

    return AST_ERROR;
  }

  BUILD(method, ast,
    NODE(TK_FUN, AST_SCOPE
      NODE(TK_BOX)
      ID(name)
      NONE
      NODE(TK_PARAMS,
        NODE(TK_PARAM,
          NICE_ID("$that", "that")
          NODE(TK_NOMINAL, NONE TREE(id) TREE(typeargs) NONE NONE)
          NONE))
      NODE(TK_NOMINAL, NONE ID("Bool") NONE NONE NONE)
      NONE
      NONE
      NODE(TK_SEQ,
        NODE(cmp_op,
          NODE(TK_THIS)
          NODE(TK_REFERENCE, ID("$that"))))
      NONE));

  // Need to set function data field to point to originating type, ie ast.
  // This won't be done when we catch up the passes since we've already
  // processed that type.
  ast_setdata(method, ast);
  ast_setflag(method, AST_FLAG_SYNTHESIZED);
  ast_append(members, method);

  bool ok = ast_set(ast, name_str, method, SYM_DEFINED, false, opt->strtab);
  pony_assert(ok);
  (void)ok;

  if(!ast_passes_subtree(&method, opt, PASS_TRAITS))
    return AST_FATAL;

  return AST_OK;
}


// Add eq() and ne() functions to the given primitive, unless it has
// NO_COMPARABLE_ANNOTATION.
static ast_result_t add_comparable(ast_t* ast, pass_opt_t* opt)
{
  pony_assert(ast != NULL);

  AST_GET_CHILDREN(ast, id, typeparams, defcap, traits, members);
  ast_t* typeargs = ast_from(typeparams, TK_NONE);

  for(ast_t* p = ast_child(typeparams); p != NULL; p = ast_sibling(p))
  {
    ast_t* p_id = ast_child(p);

    BUILD(type, p_id, NODE(TK_NOMINAL, NONE TREE(p_id) NONE NONE NONE));
    ast_append(typeargs, type);
    ast_setid(typeargs, TK_TYPEARGS);
  }

  bool comparable =
    !ast_has_annotation(ast, NO_COMPARABLE_ANNOTATION, opt->strtab);
  ast_result_t eq_res = AST_OK;
  ast_result_t ne_res = AST_OK;

  if(comparable)
    eq_res = add_comparable_method(ast, members, id, typeargs,
      "eq", TK_IS, opt);

  if(comparable && (eq_res != AST_FATAL))
    ne_res = add_comparable_method(ast, members, id, typeargs,
      "ne", TK_ISNT, opt);

  ast_free_unattached(typeargs);

  if((eq_res == AST_FATAL) || (ne_res == AST_FATAL))
    return AST_FATAL;

  return ((eq_res == AST_ERROR) || (ne_res == AST_ERROR)) ?
    AST_ERROR : AST_OK;
}


bool arg_is_omitted(ast_t* arg, strtable_t* strtab)
{
  return (ast_id(arg) == TK_OMITTEDARG) ||
    ast_has_annotation(arg, COPIED_DEFAULT_ANNOTATION, strtab);
}

ast_result_t pass_traits(ast_t** astp, pass_opt_t* options)
{
  ast_t* ast = *astp;

  switch(ast_id(ast))
  {
    case TK_STRUCT:
    case TK_CLASS:
    case TK_ACTOR:
      if(!trait_entity(ast, options))
        return AST_ERROR;

      if(!embed_fields(ast, options))
        return AST_ERROR;
      break;

    case TK_PRIMITIVE:
      if(!trait_entity(ast, options))
        return AST_ERROR;

      return add_comparable(ast, options);

    case TK_INTERFACE:
    case TK_TRAIT:
      if(!trait_entity(ast, options))
        return AST_ERROR;
      break;

    case TK_LET:
    case TK_VAR:
      local_types(ast);
      break;

    default:
      break;
  }

  return AST_OK;
}


typedef struct per_trait_result_t
{
  ast_t* trait_ref;
  provided_copy_t unguarded;  // `method` is NULL if the provider has none
  provided_copy_t* specs;
  size_t spec_count;
  size_t spec_cap;
  bool attached;              // true once ownership moved into entity
} per_trait_result_t;

static void per_trait_free(per_trait_result_t* r)
{
  if(r == NULL)
    return;

  if(!r->attached)
  {
    if(r->unguarded.method != NULL)
      ast_free_unattached(r->unguarded.method);

    for(size_t i = 0; i < r->spec_count; i++)
    {
      if(r->specs[i].method != NULL)
        ast_free_unattached(r->specs[i].method);
    }
  }

  if(r->specs != NULL)
    ponyint_pool_free_size(r->spec_cap * sizeof(provided_copy_t), r->specs);

  memset(r, 0, sizeof(per_trait_result_t));
}

typedef enum
{
  PER_TRAIT_OK,
  PER_TRAIT_INDET,
  PER_TRAIT_ERROR
} per_trait_status_t;

static per_trait_status_t simplify_per_trait_member(ast_t* entity,
  ast_t* trait_ref, ast_t* trait, const char* name, per_trait_result_t* out,
  ast_t** out_indet_node, pass_opt_t* opt)
{
  memset(out, 0, sizeof(per_trait_result_t));
  out->trait_ref = trait_ref;
  *out_indet_node = NULL;

  ast_t* member = find_method(trait, name);

  if(member == NULL)
    return PER_TRAIT_OK;

  // A method on its own is unguarded. A specialization whose guard always
  // holds loses its guard when it replaces the unguarded method.
  if(ast_id(member) != TK_METHODGROUP)
  {
    ast_t* reified = reify_provides_type(entity, provided_template(member),
      trait_ref, false, opt);

    if(reified == NULL)
      return PER_TRAIT_ERROR;

    out->unguarded.method = reified;
    out->unguarded.member = member;
    return PER_TRAIT_OK;
  }

  ast_t* raw_default = ast_child(member);
  ast_t* r_default = reify_provides_type(entity,
    provided_template(raw_default), trait_ref, false, opt);

  if(r_default == NULL)
    return PER_TRAIT_ERROR;

  // The trait's type arguments can differ here, so clear the flag and set it
  // again below only if a trailing IFTYPE_TRUE fallback stays.
  ast_clearflag(r_default, AST_FLAG_OVERRIDDEN_DEFAULT);

  out->unguarded.method = r_default;
  out->unguarded.member = raw_default;
  ast_t* first_spec = ast_sibling(raw_default);
  size_t raw_spec_count = ast_childcount(member) - 1;

  if(raw_spec_count > 0)
  {
    out->spec_cap = raw_spec_count;
    out->specs = (provided_copy_t*)ponyint_pool_alloc_size(
      raw_spec_count * sizeof(provided_copy_t));
    memset(out->specs, 0, raw_spec_count * sizeof(provided_copy_t));
  }

  for(ast_t* m = first_spec; m != NULL; m = ast_sibling(m))
  {
    ast_t* r_spec = reify_provides_type(entity, provided_template(m),
      trait_ref, false, opt);

    if(r_spec == NULL)
    {
      per_trait_free(out);
      return PER_TRAIT_ERROR;
    }

    // The trait's type arguments can differ here, so clear the flags and
    // compare again.
    ast_clearflag(r_spec, AST_FLAG_CANT_RUN);

    ast_t* guard = ast_childidx(r_spec, 5);
    iftype_eval_t e = guard_eval(guard, r_spec, opt);

    if(e == IFTYPE_INDETERMINATE)
    {
      *out_indet_node = ast_childidx(m, 5);
      ast_free_unattached(r_spec);
      per_trait_free(out);
      return PER_TRAIT_INDET;
    }

    if(e == IFTYPE_FALSE)
    {
      ast_free_unattached(r_spec);
      continue;
    }

    // For undecided compound guards, simplify first so dropped false/true
    // clauses are removed before checking shadowing against earlier surviving
    // specializations. For IFTYPE_TRUE, check shadowing before clearing child
    // 5 to TK_NONE.
    if((e == IFTYPE_UNDECIDED) && (ast_id(guard) != TK_IFTYPEGUARD))
    {
      iftype_eval_t simplified = guard_simplify_on_method(r_spec, opt);

      if(simplified == IFTYPE_INDETERMINATE)
      {
        *out_indet_node = ast_childidx(m, 5);
        ast_free_unattached(r_spec);
        per_trait_free(out);
        return PER_TRAIT_INDET;
      }

      guard = ast_childidx(r_spec, 5);
    }

    bool shadowed = false;
    bool shadow_indet = false;
    bool covered = false;

    if(out->spec_count > 0)
    {
      // The earlier specializations together can shadow this one. This must
      // drop the same specializations as simplify_reified_methodgroup
      // (type/subtype.c) under guard_set_shadows_3val; dropping more makes
      // provides checking report missing methods.
      size_t size = out->spec_count * sizeof(ast_t*);
      ast_t** e_methods = (ast_t**)ponyint_pool_alloc_size(size);
      ast_t** e_guards = (ast_t**)ponyint_pool_alloc_size(size);
      ast_t** e_tps = (ast_t**)ponyint_pool_alloc_size(size);

      for(size_t prev = 0; prev < out->spec_count; prev++)
      {
        ast_t* e_method = out->specs[prev].method;
        e_methods[prev] = e_method;
        e_guards[prev] = ast_childidx(e_method, 5);
        e_tps[prev] = ast_childidx(e_method, 2);
      }

      ast_t* r_tps = ast_childidx(r_spec, 2);
      guard_rel_t rel = guard_set_shadows_3val(e_guards, e_methods, e_tps,
        out->spec_count, guard, r_spec, r_tps, NULL, NULL, opt);

      if(rel == GUARD_REL_INDETERMINATE)
      {
        shadow_indet = true;
      }
      else if(rel == GUARD_REL_YES)
      {
        if((e == IFTYPE_TRUE) && (ast_id(ast_childidx(r_spec, 7)) != TK_NONE))
          covered = true;
        else
          shadowed = true;
      }

      ponyint_pool_free_size(size, e_methods);
      ponyint_pool_free_size(size, e_guards);
      ponyint_pool_free_size(size, e_tps);
    }

    if(shadowed)
    {
      ast_free_unattached(r_spec);

      if(e == IFTYPE_TRUE)
        break;

      continue;
    }

    if(shadow_indet)
    {
      *out_indet_node = ast_childidx(m, 5);
      ast_free_unattached(r_spec);
      per_trait_free(out);
      return PER_TRAIT_INDET;
    }

    if((e == IFTYPE_UNDECIDED) && guard_never_holds(r_spec, opt))
      ast_setflag(r_spec, AST_FLAG_NEVER_HOLDS);

    if(e == IFTYPE_TRUE)
    {
      // Promote an uncovered r_spec to child 0 only if every earlier
      // specialization stays compatible with it; otherwise keep
      // out->unguarded.method for its signature only and leave r_spec as the
      // trailing fallback.
      bool can_promote = !covered;
      bool compat_indet = false;

      for(size_t prev = 0; can_promote && (prev < out->spec_count); prev++)
      {
        spec_compat_t compat = guard_spec_compat_with_default(
          out->specs[prev].method, r_spec, false, opt);

        if(compat == SPEC_COMPAT_NO)
        {
          can_promote = false;
          break;
        }

        if(compat == SPEC_COMPAT_INDET)
          compat_indet = true;
      }

      if(can_promote && compat_indet)
      {
        *out_indet_node = ast_childidx(m, 5);
        ast_free_unattached(r_spec);
        per_trait_free(out);
        return PER_TRAIT_INDET;
      }

      if(can_promote)
      {
        guard_clear_on_method(r_spec, opt);

        if(out->unguarded.method != NULL)
          ast_free_unattached(out->unguarded.method);

        out->unguarded.method = r_spec;
        out->unguarded.member = m;
      } else {
        if(covered)
          ast_setflag(r_spec, AST_FLAG_COVERED_SHARED);

        // Keep child 0's template body intact so a narrower subtype that later
        // drops a bodyless covered fallback can restore it. With
        // AST_FLAG_OVERRIDDEN_DEFAULT set, body-requirement checks skip child
        // 0 and attach_body omits its body.
        if(out->unguarded.method != NULL)
          ast_setflag(out->unguarded.method, AST_FLAG_OVERRIDDEN_DEFAULT);

        out->specs[out->spec_count].method = r_spec;
        out->specs[out->spec_count].member = m;
        out->spec_count++;
      }

      break;
    }

    out->specs[out->spec_count].method = r_spec;
    out->specs[out->spec_count].member = m;
    out->spec_count++;
  }

  return PER_TRAIT_OK;
}

static bool is_simplifiable_entity(ast_t* entity)
{
  if(entity == NULL)
    return false;

  switch(ast_id(entity))
  {
    case TK_CLASS:
    case TK_ACTOR:
    case TK_PRIMITIVE:
    case TK_STRUCT:
    case TK_TRAIT:
    case TK_INTERFACE:
      return true;

    default:
      return false;
  }
}

static bool is_purely_local_methodgroup(ast_t* entity, ast_t* member)
{
  if((member == NULL) || (ast_id(member) != TK_METHODGROUP))
    return false;

  for(ast_t* m = ast_child(member); m != NULL; m = ast_sibling(m))
  {
    if(!program_is_local_method(entity, m))
      return false;
  }

  return true;
}

static bool member_is_affected(ast_t* entity, const char* name)
{
  ast_t* cur = find_method(entity, name);

  if(cur != NULL)
  {
    if(ast_id(cur) == TK_METHODGROUP)
      return true;
  }

  ast_t* provides = ast_childidx(entity, 3);

  for(ast_t* trait_ref = ast_child(provides); trait_ref != NULL;
    trait_ref = ast_sibling(trait_ref))
  {
    ast_t* trait = (ast_t*)ast_data(trait_ref);

    if(trait == NULL)
      continue;

    ast_t* tm = find_method(trait, name);

    if((tm != NULL) && (ast_id(tm) == TK_METHODGROUP))
      return true;
  }

  return false;
}

static void stamp_pass_recursive(ast_t* node, pass_id pass)
{
  // After the syntax pass, ast_visit skips what is in a lambda or an object
  // literal. The later passes run on it when the literal becomes a type.
  if((node == NULL) || ast_checkflag(node, AST_FLAG_PRESERVE))
    return;

  // Never downgrade nodes already stamped for a later pass (such as
  // TK_CAPENTRY stamped at pass_prev(PASS_ALL)).
  if((pass_id)ast_checkflag(node, AST_FLAG_PASS_MASK) < pass)
    ast_pass_record(node, pass);

  for(ast_t* c = ast_child(node); c != NULL; c = ast_sibling(c))
    stamp_pass_recursive(c, pass);
}

static void cleanup_old_inherited_method(ast_t* entity, ast_t* m)
{
  program_remove_method_sources(entity, m);
  program_remove_template(entity, m);
}

static bool finish_rebuilt_member(ast_t* entity, ast_t* member,
  pass_opt_t* opt, bool composed)
{
  if(member == NULL)
    return composed;

  mutation_type_policy_t type_policy = mutation_type_policy(entity);
  const mutation_type_policy_t* policy = composed ? &type_policy : NULL;
  bool ok = composed;

  if(is_method(member))
  {
    if(!finish_method(entity, member, opt, policy))
      ok = false;
  }
  else if(ast_id(member) == TK_METHODGROUP)
  {
    for(ast_t* m = ast_child(member); m != NULL; m = ast_sibling(m))
    {
      if(!finish_method(entity, m, opt, policy))
        ok = false;
    }
  }

  return ok;
}

// Merge one pre-simplified per_trait_result_t into `entity` using semantic
// guard matching. Transfers AST ownership of attached methods into `entity`.
static bool merge_per_trait_into_entity(ast_t* entity, per_trait_result_t* r,
  pass_opt_t* opt)
{
  if(r->attached || ((r->unguarded.method == NULL) && (r->spec_count == 0)))
    return true;

  r->attached = true;

  if(r->spec_count == 0)
  {
    ast_t* m = r->unguarded.method;
    r->unguarded.method = NULL;
    bool ok = add_method_from_trait(entity, m, r->trait_ref,
      r->unguarded.member, true, opt);

    if(ast_parent(m) == NULL)
      ast_free_unattached(m);

    return ok;
  }

  ast_t* group = ast_from(r->unguarded.method, TK_METHODGROUP);
  size_t total = 1 + r->spec_count;
  provided_copy_t stack_copies[16];
  provided_copy_t* copies = (total <= 16) ? stack_copies :
    (provided_copy_t*)ponyint_pool_alloc_size(total * sizeof(provided_copy_t));

  ast_append(group, r->unguarded.method);
  copies[0] = r->unguarded;
  r->unguarded.method = NULL;

  for(size_t i = 0; i < r->spec_count; i++)
  {
    ast_append(group, r->specs[i].method);
    copies[1 + i] = r->specs[i];
    r->specs[i].method = NULL;
  }

  bool ok = add_methodgroup_from_trait(entity, group, r->trait_ref, copies,
    total, true, opt);

  if(copies != stack_copies)
    ponyint_pool_free_size(total * sizeof(provided_copy_t), copies);

  ast_free_unattached(group);
  return ok;
}

// Check that `entity` can have the behaviors that it inherits in `member`, a
// method or a group. This waits until guards are simplified and the entity's
// own methods are in place, because a guard can be false for the entity, and
// the entity can override a guarded behavior.
static bool check_inherited_behaviours(ast_t* entity, ast_t* member,
  const char* name, pass_opt_t* opt)
{
  bool group = ast_id(member) == TK_METHODGROUP;
  ast_t* m = group ? ast_child(member) : member;

  for(; m != NULL; m = group ? ast_sibling(m) : NULL)
  {
    method_t* info = (method_t*)ast_data(m);

    if(!info->local_define &&
      !check_behaviour_allowed(entity, info->trait_ref, m, name, opt))
      return false;
  }

  return true;
}

// Install `*local_spec_ptr` in place as soon as a trait introduces a matching
// specialization so merging a later clashing trait checks
// `local_define == true`.
static bool try_install_local_spec_match(ast_t* entity, const char* name,
  ast_t** local_spec_ptr, pass_opt_t* opt)
{
  ast_t* local_spec = *local_spec_ptr;

  if(local_spec == NULL)
    return true;

  ast_t* existing = find_method(entity, name);

  if(existing == NULL)
    return true;

  ast_t* l_guard = ast_childidx(local_spec, 5);
  ast_t* l_tps = ast_childidx(local_spec, 2);

  if(ast_id(existing) == TK_METHODGROUP)
  {
    for(ast_t* s = ast_sibling(ast_child(existing)); s != NULL;
      s = ast_sibling(s))
    {
      // A trailing IFTYPE_TRUE specialization is either an unpromoted
      // effective default or a covered fallback, not an undecided
      // specialization. An inherited specialization with AST_FLAG_NEVER_HOLDS
      // keeps its slot because subtyping does not prove that its guard never
      // holds.
      if(!is_undecided_spec(s, opt))
        continue;

      guard_rel_t rel = guard_same_types_3val(l_guard, local_spec, l_tps,
        ast_childidx(s, 5), s, ast_childidx(s, 2), opt);

      // A match puts the local specialization in this one's place, behind the
      // inherited ones before it. If nothing matches, it goes in front of them
      // all. So which method runs depends on the result, and this is an error
      // even if only the shared-type-argument comparison stops, or only a proof
      // that one guard covers the other is missing.
      if(rel == GUARD_REL_INDETERMINATE)
      {
        ast_error(opt->check.errors, l_guard,
          "cannot decide iftype specialization guard for method '%s'", name);
        return false;
      }

      if(rel == GUARD_REL_YES)
      {
        setup_one_method(entity, local_spec);
        ast_swap(s, local_spec);
        program_remove_method_sources(entity, s);
        POOL_FREE(method_t, ast_data(s));
        ast_free_unattached(s);
        *local_spec_ptr = NULL;
        return true;
      }
    }
  }

  return true;
}

// The next of a provided type's specializations, from `*index`, that has an
// undecided guard, or NULL. Moves `*index` past it. An IFTYPE_TRUE
// specialization is either an unpromoted effective default or a covered
// fallback, not an undecided specialization. One with AST_FLAG_NEVER_HOLDS
// counts, because the same specialization can have that flag in one provided
// type and not in another.
static ast_t* next_undecided_spec(per_trait_result_t* r, size_t* index,
  pass_opt_t* opt)
{
  while(*index < r->spec_count)
  {
    ast_t* spec = r->specs[(*index)++].method;

    if(is_undecided_spec(spec, opt))
      return spec;
  }

  return NULL;
}

static guard_rel_t specs_match_3val(ast_t* a, ast_t* b, ast_t** out_indet_node,
  bool* out_indet_is_constraint, pass_opt_t* opt)
{
  ast_t* a_tps = ast_childidx(a, 2);
  ast_t* b_tps = ast_childidx(b, 2);

  if(!same_typeparams_constructable(a_tps, b_tps))
    return GUARD_REL_NO;

  guard_rel_t res = GUARD_REL_YES;

  for(ast_t* tp_a = ast_child(a_tps), *tp_b = ast_child(b_tps);
    (tp_a != NULL) && (tp_b != NULL) && (res != GUARD_REL_NO);
    tp_a = ast_sibling(tp_a), tp_b = ast_sibling(tp_b))
  {
    guard_rel_t c_rel = guard_types_agree_3val(
      ast_childidx(tp_a, 1), a, a_tps, ast_childidx(tp_b, 1), b, b_tps, opt);

    if((c_rel == GUARD_REL_INDETERMINATE) && (out_indet_node != NULL) &&
      (*out_indet_node == NULL))
    {
      *out_indet_node = ast_childidx(tp_b, 1);

      if(out_indet_is_constraint != NULL)
        *out_indet_is_constraint = true;
    }

    res = guard_rel_and(res, c_rel);
  }

  if(res == GUARD_REL_NO)
    return GUARD_REL_NO;

  guard_rel_t g_rel = guard_matches_3val(ast_childidx(a, 5), a, a_tps,
    ast_childidx(b, 5), b, b_tps, opt);

  if((g_rel == GUARD_REL_INDETERMINATE) && (out_indet_node != NULL) &&
    (*out_indet_node == NULL))
  {
    *out_indet_node = ast_childidx(b, 5);

    if(out_indet_is_constraint != NULL)
      *out_indet_is_constraint = false;
  }

  return guard_rel_and(res, g_rel);
}

// Two provided types that have the same method must have matching undecided
// specializations of it (see next_undecided_spec and specs_match_3val), in the
// same order. Only a local unguarded method with a local specialization
// replaces all of them. Reports any definite count or specialization mismatch
// even if another comparison is indeterminate; otherwise sets `*out_indet`,
// `*out_indet_node`, and `*out_indet_is_constraint` and returns false when a
// comparison is indeterminate.
static bool check_provided_specs_agree(ast_t* entity, const char* name,
  per_trait_result_t* results, size_t count, bool* out_indet,
  ast_t** out_indet_node, bool* out_indet_is_constraint, pass_opt_t* opt)
{
  *out_indet = false;
  *out_indet_node = NULL;
  *out_indet_is_constraint = false;

  bool any_indet = false;
  ast_t* indet_node = NULL;
  bool indet_is_constraint = false;

  for(size_t i = 0; i < count; i++)
  {
    if(results[i].unguarded.method == NULL)
      continue;

    for(size_t j = i + 1; j < count; j++)
    {
      if(results[j].unguarded.method == NULL)
        continue;

      size_t next_a = 0;
      size_t next_b = 0;
      ast_t* a;
      ast_t* b;
      bool agree;

      do
      {
        a = next_undecided_spec(&results[i], &next_a, opt);
        b = next_undecided_spec(&results[j], &next_b, opt);
        agree = (a == NULL) == (b == NULL);

        if((a != NULL) && (b != NULL))
        {
          ast_t* spec_indet_node = NULL;
          bool spec_indet_is_constraint = false;
          guard_rel_t rel = specs_match_3val(a, b, &spec_indet_node,
            &spec_indet_is_constraint, opt);

          if(rel == GUARD_REL_NO)
          {
            agree = false;
          }
          else if(rel == GUARD_REL_INDETERMINATE)
          {
            any_indet = true;

            if(indet_node == NULL)
            {
              indet_node = (spec_indet_node != NULL) ? spec_indet_node :
                ast_childidx(b, 5);
              indet_is_constraint = (spec_indet_node != NULL) &&
                spec_indet_is_constraint;
            }
          }
        }
      } while(agree && (a != NULL));

      if(!agree)
      {
        ast_error(opt->check.errors, entity,
          "provided types have different iftype specializations of method "
          "'%s', local unguarded method and specialization required", name);
        ast_error_continue(opt->check.errors, results[i].trait_ref,
          "provided here");
        ast_error_continue(opt->check.errors, results[j].trait_ref,
          "and here");
        return false;
      }
    }
  }

  if(any_indet)
  {
    *out_indet = true;
    *out_indet_node = indet_node;
    *out_indet_is_constraint = indet_is_constraint;
    return false;
  }

  return true;
}

static bool check_deferred_constructable_clash(ast_t* entity, ast_t* method,
  pass_opt_t* opt)
{
  method_source_t* sources = program_method_sources(entity, method);

  if((sources == NULL) || (sources->next == NULL))
    return true;

  ast_t* first_tpl = provided_template(sources->member);
  ast_t* first_tps = ast_childidx(first_tpl, 2);

  for(method_source_t* s = sources->next; s != NULL; s = s->next)
  {
    ast_t* s_tpl = provided_template(s->member);

    if(!same_typeparams_constructable(first_tps, ast_childidx(s_tpl, 2)))
    {
      entity_frame_t ef = push_entity_frame(entity, opt);
      program_push_suppress_cap_canon(entity);
      ast_t* first_r = reify_provides_type(entity, first_tpl, sources->entry,
        false, opt);
      ast_t* r = (first_r != NULL) ?
        reify_provides_type(entity, s_tpl, s->entry, false, opt) : NULL;
      program_pop_suppress_cap_canon(entity);

      if((first_r != NULL) && (r != NULL))
      {
        bool constructable_only = differ_in_constructability(first_r,
          ast_childidx(first_r, 2), r, ast_childidx(r, 2), opt);
        report_inherited_signature_clash(s->entry, r, sources->entry, first_r,
          constructable_only, opt);
      }

      pop_entity_frame(ef, opt);
      ast_free_unattached(r);
      ast_free_unattached(first_r);
      return false;
    }
  }

  return true;
}

simplify_status_t traits_simplify_member_if_needed(ast_t* entity,
  const char* name, pass_opt_t* opt)
{
  if(!is_simplifiable_entity(entity) || (name == NULL))
    return SIMPLIFY_OK;

  if(ast_checkflag(entity, AST_FLAG_ERROR_1))
    return SIMPLIFY_ERROR;

  if(program_entity_simplified(entity))
    return SIMPLIFY_OK;

  bool cached_ok = false;

  if(program_member_simplify_status(entity, name, &cached_ok))
    return cached_ok ? SIMPLIFY_OK : SIMPLIFY_ERROR;

  if(program_member_simplifying(entity, name))
  {
    program_member_simplify_mark_hit(entity);
    return SIMPLIFY_IN_PROGRESS;
  }

  // A purely local TK_METHODGROUP overrides everything inherited and cannot
  // depend on provides.
  ast_t* cur = find_method(entity, name);

  if(is_purely_local_methodgroup(entity, cur))
  {
    program_set_member_simplify_status(entity, name, true);
    return SIMPLIFY_OK;
  }

  size_t depth_before = program_member_simplify_depth(entity);
  program_member_simplify_begin(entity, name);

  ast_t* provides = ast_childidx(entity, 3);
  size_t prov_count = ast_childcount(provides);

  // The methods of each trait have to be final before `entity` records them as
  // sources, because simplifying them replaces them.
  for(ast_t* trait_ref = ast_child(provides); trait_ref != NULL;
    trait_ref = ast_sibling(trait_ref))
  {
    ast_t* trait = (ast_t*)ast_data(trait_ref);

    if(trait == NULL)
      continue;

    simplify_status_t pst = traits_simplify_member_if_needed(trait, name, opt);

    if(pst == SIMPLIFY_IN_PROGRESS)
    {
      program_member_simplify_end(entity, name);

      if(depth_before > 0)
      {
        program_member_simplify_mark_hit(entity);
        return SIMPLIFY_IN_PROGRESS;
      }

      ast_error(opt->check.errors, trait_ref,
        "cannot decide iftype specialization guard for inherited method '%s'",
        name);
      program_set_member_simplify_status(entity, name, false);
      program_set_simplify_failed(entity, true);
      return SIMPLIFY_ERROR;
    }

    if(pst == SIMPLIFY_ERROR)
    {
      program_member_simplify_end(entity, name);
      program_set_member_simplify_status(entity, name, false);
      program_set_simplify_failed(entity, true);
      return SIMPLIFY_ERROR;
    }
  }

  if((prov_count == 0) || !member_is_affected(entity, name))
  {
    if((prov_count > 0) && (cur != NULL) && is_method(cur) &&
      is_provided_method(cur, opt) &&
      program_method_has_deferred_clash(entity, cur) &&
      !check_deferred_constructable_clash(entity, cur, opt))
    {
      program_member_simplify_end(entity, name);
      program_set_member_simplify_status(entity, name, false);
      program_set_simplify_failed(entity, true);
      return SIMPLIFY_ERROR;
    }

    program_member_simplify_end(entity, name);
    program_set_member_simplify_status(entity, name, true);
    return SIMPLIFY_OK;
  }

  subtype_isolated_state_t saved_iso = subtype_isolate_begin();

  ast_t* local_decl = NULL;
  bool local_is_spec = false;

  if(cur != NULL)
  {
    if(is_method(cur) && program_is_local_method(entity, cur))
    {
      local_decl = cur;
    }
    else if(ast_id(cur) == TK_METHODGROUP)
    {
      for(ast_t* m = ast_child(cur); m != NULL; m = ast_sibling(m))
      {
        if(program_is_local_method(entity, m))
        {
          local_decl = m;
          local_is_spec = (ast_id(ast_childidx(m, 5)) != TK_NONE);
          break;
        }
      }
    }
  }

  per_trait_result_t stack_results[8];
  per_trait_result_t* results = (prov_count <= 8) ? stack_results :
    (per_trait_result_t*)ponyint_pool_alloc_size(
      prov_count * sizeof(per_trait_result_t));
  memset(results, 0, prov_count * sizeof(per_trait_result_t));

  // Finish trait simplification and guard-match checks on unattached copies
  // before mutating `entity`, so error or SIMPLIFY_IN_PROGRESS exits leave
  // `entity` untouched.
  subtype_temp_typeparam_enter();

  bool compute_ok = true;
  bool compute_indet = false;
  ast_t* indet_node = NULL;
  bool indet_is_constraint = false;
  size_t r_idx = 0;

  // Whether a guard always holds, and whether a specialization is shadowed,
  // decide where the local method goes, and so which method runs. So with a
  // local method, it's an error if a proof is missing for one of them.
  bool saved_allow = subtype_allow_recheck(local_decl == NULL);
  entity_frame_t ef = push_entity_frame(entity, opt);

  for(ast_t* trait_ref = ast_child(provides);
    compute_ok && (trait_ref != NULL);
    trait_ref = ast_sibling(trait_ref), r_idx++)
  {
    ast_t* trait = (ast_t*)ast_data(trait_ref);

    if(trait == NULL)
      continue;

    per_trait_status_t st = simplify_per_trait_member(entity, trait_ref, trait,
      name, &results[r_idx], &indet_node, opt);

    if(st == PER_TRAIT_INDET)
    {
      compute_ok = false;
      compute_indet = true;
    }
    else if(st == PER_TRAIT_ERROR)
    {
      compute_ok = false;
    }
  }

  subtype_allow_recheck(saved_allow);

  if(compute_ok &&
    !check_provided_specs_agree(entity, name, results, prov_count,
      &compute_indet, &indet_node, &indet_is_constraint, opt))
    compute_ok = false;

  bool local_spec_undecided = false;

  if(compute_ok && (local_decl != NULL) && local_is_spec)
  {
    ast_t* l_guard = ast_childidx(local_decl, 5);
    ast_t* l_tps = ast_childidx(local_decl, 2);
    bool saved_local_allow = subtype_allow_recheck(false);
    iftype_eval_t le = guard_eval(l_guard, local_decl, opt);
    subtype_allow_recheck(saved_local_allow);

    if(le == IFTYPE_INDETERMINATE)
    {
      compute_ok = false;
      compute_indet = true;
      indet_node = l_guard;
    }
    else if(le == IFTYPE_UNDECIDED)
    {
      local_spec_undecided = true;
      for(size_t i = 0; compute_ok && (i < prov_count); i++)
      {
        for(size_t a = 0; compute_ok && (a < results[i].spec_count); a++)
        {
          ast_t* ma = results[i].specs[a].method;

          if(!is_undecided_spec(ma, opt))
            continue;

          guard_rel_t rel = guard_same_types_3val(l_guard, local_decl, l_tps,
            ast_childidx(ma, 5), ma, ast_childidx(ma, 2), opt);

          if(rel == GUARD_REL_INDETERMINATE)
          {
            compute_ok = false;
            compute_indet = true;
            indet_node = l_guard;
          }
        }
      }
    }
  }

  if(!compute_ok)
  {
    pop_entity_frame(ef, opt);
    subtype_temp_typeparam_leave();
    subtype_isolate_end(saved_iso);
    bool frame_hit_in_progress = program_member_simplify_end(entity, name);
    bool defer_in_progress = compute_indet && (depth_before > 0) &&
      frame_hit_in_progress;

    if(compute_indet && !defer_in_progress)
    {
      ast_error(opt->check.errors, (indet_node != NULL) ? indet_node : entity,
        indet_is_constraint ?
          "cannot decide type parameter constraint for inherited method '%s'" :
          "cannot decide iftype specialization guard for inherited method '%s'",
        name);
    }

    for(size_t i = 0; i < prov_count; i++)
      per_trait_free(&results[i]);

    if(results != stack_results)
      ponyint_pool_free_size(prov_count * sizeof(per_trait_result_t), results);

    if(defer_in_progress)
    {
      program_member_simplify_mark_hit(entity);
      return SIMPLIFY_IN_PROGRESS;
    }

    program_set_member_simplify_status(entity, name, false);
    program_set_simplify_failed(entity, true);
    return SIMPLIFY_ERROR;
  }

  ast_t* local_default = (!local_is_spec) ? local_decl : NULL;
  ast_t* local_spec = local_is_spec ? local_decl : NULL;

  // A local default overrides any inherited trailing IFTYPE_TRUE fallback spec
  // that was not promoted because of an earlier undecided specialization.
  if(local_default != NULL)
  {
    for(size_t i = 0; i < prov_count; i++)
    {
      if(results[i].spec_count > 0)
      {
        size_t last_idx = results[i].spec_count - 1;
        ast_t* last = results[i].specs[last_idx].method;

        if((last != NULL) && method_is_true_spec(last, opt))
        {
          ast_free_unattached(last);
          results[i].specs[last_idx].method = NULL;
          results[i].spec_count--;

          if(results[i].unguarded.method != NULL)
            ast_clearflag(results[i].unguarded.method,
              AST_FLAG_OVERRIDDEN_DEFAULT);
        }
      }
    }
  }

  pop_entity_frame(ef, opt);

  if(cur != NULL)
  {
    if(ast_id(cur) == TK_METHODGROUP)
    {
      ast_t* m = ast_child(cur);

      while(m != NULL)
      {
        ast_t* next = ast_sibling(m);

        if(m == local_decl)
        {
          ast_t* ph = ast_from(m, TK_NONE);
          ast_swap(m, ph);
          ast_remove(ph);
          // The group is freed below.
          ast_set_scope(m, ast_childidx(entity, 4));
        } else {
          cleanup_old_inherited_method(entity, m);
        }

        m = next;
      }

      symtab_remove_def(ast_get_symtab(entity), cur);
      ast_remove(cur);
    }
    else
    {
      symtab_remove_def(ast_get_symtab(entity), cur);

      if(cur == local_decl)
      {
        ast_t* ph = ast_from(cur, TK_NONE);
        ast_swap(cur, ph);
        ast_remove(ph);
      }
      else
      {
        cleanup_old_inherited_method(entity, cur);
        ast_remove(cur);
      }
    }
  }

  bool ok = true;

  if(local_default != NULL)
  {
    setup_one_method(entity, local_default);
    ast_append(ast_childidx(entity, 4), local_default);
    bool set = ast_set(entity, name, local_default, SYM_DEFINED, false,
      opt->strtab);
    (void)set;
    pony_assert(set);
  }

  // Merge overridden-default groups before other defaults (uncovered trailing
  // IFTYPE_TRUE fallbacks first, then covered fallbacks, then normal defaults)
  // so merging produces the same result regardless of provides order.
  enum
  {
    MERGE_UNCOVERED_OVERRIDDEN,
    MERGE_COVERED_OVERRIDDEN,
    MERGE_NORMAL_DEFAULT,
    MERGE_TIER_COUNT
  };

  entity_frame_t ef_merge = push_entity_frame(entity, opt);

  for(int tier = 0; ok && (tier < MERGE_TIER_COUNT); tier++)
  {
    for(size_t i = 0; ok && (i < prov_count); i++)
    {
      ast_t* u = results[i].unguarded.method;

      if(u == NULL)
        continue;

      int r_tier = MERGE_NORMAL_DEFAULT;

      if(ast_checkflag(u, AST_FLAG_OVERRIDDEN_DEFAULT))
      {
        bool covered_true = (results[i].spec_count > 0) &&
          ast_checkflag(results[i].specs[results[i].spec_count - 1].method,
            AST_FLAG_COVERED_SHARED);
        r_tier = covered_true ? MERGE_COVERED_OVERRIDDEN :
          MERGE_UNCOVERED_OVERRIDDEN;
      }

      if(r_tier == tier)
      {
        if(!merge_per_trait_into_entity(entity, &results[i], opt) ||
          (local_spec_undecided &&
            !try_install_local_spec_match(entity, name, &local_spec, opt)))
          ok = false;
      }
    }
  }

  pop_entity_frame(ef_merge, opt);

  // setup_one_method runs only after guard matching succeeds so an unattached
  // local_spec never leaks method_t* on error.
  if(ok && (local_spec != NULL))
  {
    // local_spec came from a group whose default a provider gives. The loops
    // above merged that default, so the type has the method.
    ast_t* existing = find_method(entity, name);
    pony_assert(existing != NULL);

    if(ast_id(existing) == TK_METHODGROUP)
    {
      setup_one_method(entity, local_spec);
      ast_add_sibling(ast_child(existing), local_spec);
      local_spec = NULL;
    }
    else
    {
      setup_one_method(entity, local_spec);
      ast_t* group = ast_from(existing, TK_METHODGROUP);
      ast_swap(existing, group);
      symtab_replace(ast_get_symtab(entity), name, group, opt->strtab);
      ast_append(group, existing);
      ast_append(group, local_spec);
      local_spec = NULL;
    }
  }

  subtype_temp_typeparam_leave();
  subtype_isolate_end(saved_iso);

  // Always run finish_rebuilt_member so no dangling method_t* remains.
  ast_t* rebuilt = find_method(entity, name);

  if(ok && (rebuilt != NULL) &&
    !check_inherited_behaviours(entity, rebuilt, name, opt))
    ok = false;

  if(ok && (rebuilt != NULL) && is_concrete_entity(entity))
  {
    if(program_entity_bodies_deferred(entity) ||
      entity_has_deferred_clash(entity))
      program_set_entity_bodies_deferred(entity);
    else if(!check_concrete_bodies_member(entity, rebuilt, false, opt))
      ok = false;
  }

  ok = finish_rebuilt_member(entity, rebuilt, opt, ok);

  if(local_spec != NULL)
  {
    program_remove_template(entity, local_spec);
    program_remove_local_method(entity, local_spec);
    ast_free_unattached(local_spec);
    local_spec = NULL;
  }

  for(size_t i = 0; i < prov_count; i++)
    per_trait_free(&results[i]);

  if(results != stack_results)
    ponyint_pool_free_size(prov_count * sizeof(per_trait_result_t), results);

  if(ok && (rebuilt != NULL))
  {
    stamp_pass_recursive(rebuilt, PASS_TRAITS);

    if((ast_id(entity) == TK_TRAIT) || (ast_id(entity) == TK_INTERFACE))
    {
      make_member_templates(entity, rebuilt, opt);
      mark_provided_member(entity, rebuilt, opt);
      unbind_provided_member_defaults(rebuilt, opt);
    }

    if(is_trait_literal_class(entity, opt) || is_concrete_entity(entity))
    {
      mark_provided_member(entity, rebuilt, opt);
      strip_provided_member_bodies(entity, rebuilt);
    }
  }

  program_member_simplify_end(entity, name);
  program_set_member_simplify_status(entity, name, ok);

  if(!ok)
  {
    program_set_simplify_failed(entity, true);
    return SIMPLIFY_ERROR;
  }

  return SIMPLIFY_OK;
}

static bool simplify_entity(ast_t* entity, pass_opt_t* opt)
{
  if(!is_simplifiable_entity(entity))
    return true;

  if(ast_checkflag(entity, AST_FLAG_ERROR_1))
    return false;

  if(program_entity_simplified(entity))
    return true;

  ast_t* members = ast_childidx(entity, 4);
  size_t count = ast_childcount(members);
  const char* stack_names[32];
  const char** names = (count <= 32) ? stack_names :
    (const char**)ponyint_pool_alloc_size(count * sizeof(const char*));
  size_t name_count = 0;

  for(ast_t* p = ast_child(members); p != NULL; p = ast_sibling(p))
  {
    ast_t* m = (ast_id(p) == TK_METHODGROUP) ? ast_child(p) : p;

    if((m != NULL) && is_method(m))
      names[name_count++] = ast_name(ast_childidx(m, 1));
  }

  bool all_ok = true;

  for(size_t i = 0; i < name_count; i++)
  {
    if(traits_simplify_member_if_needed(entity, names[i], opt) != SIMPLIFY_OK)
      all_ok = false;
  }

  if(names != stack_names)
    ponyint_pool_free_size(count * sizeof(const char*), names);

  if(all_ok && (ast_id(entity) == TK_PRIMITIVE))
  {
    bool m_ok = true;

    if((program_member_simplify_status(entity, stringtab(opt->strtab, "eq"),
        &m_ok) && !m_ok) ||
      (program_member_simplify_status(entity, stringtab(opt->strtab, "ne"),
        &m_ok) && !m_ok))
      all_ok = false;
  }

  if(all_ok && !check_member_shadowing(entity, opt))
    all_ok = false;

  if(all_ok)
    program_set_entity_simplified(entity);

  return all_ok;
}

bool simplify_inherited_methodgroups(ast_t* ast, pass_opt_t* opt)
{
  if(ast == NULL)
    return true;

  if(ast_id(ast) == TK_PROGRAM)
  {
    program_set_simplify_failed(ast, false);
    bool ok = true;

    for(ast_t* pkg = ast_child(ast); pkg != NULL; pkg = ast_sibling(pkg))
    {
      for(ast_t* mod = ast_child(pkg); mod != NULL; mod = ast_sibling(mod))
      {
        for(ast_t* entity = ast_child(mod); entity != NULL;
          entity = ast_sibling(entity))
        {
          if(is_simplifiable_entity(entity) && !simplify_entity(entity, opt))
            ok = false;
        }
      }
    }

    if(program_simplify_failed(ast))
      ok = false;

    return ok;
  }

  if(is_simplifiable_entity(ast))
  {
    bool prev_failed = program_simplify_failed(ast);
    program_set_simplify_failed(ast, false);
    bool ok = simplify_entity(ast, opt);
    bool cur_failed = program_simplify_failed(ast);
    program_set_simplify_failed(ast, prev_failed || cur_failed);

    if(cur_failed)
      ok = false;

    return ok;
  }

  return true;
}

typedef struct topo_entity_t
{
  ast_t* entity;
  uint8_t state;
} topo_entity_t;

static size_t topo_entity_hash(topo_entity_t* e)
{
  return ponyint_hash_ptr(e->entity);
}

static bool topo_entity_cmp(topo_entity_t* a, topo_entity_t* b)
{
  return a->entity == b->entity;
}

static void topo_entity_free(topo_entity_t* e)
{
  POOL_FREE(topo_entity_t, e);
}

DECLARE_HASHMAP(topo_entity_map, topo_entity_map_t, topo_entity_t);
DEFINE_HASHMAP(topo_entity_map, topo_entity_map_t, topo_entity_t,
  topo_entity_hash, topo_entity_cmp, topo_entity_free);

static bool is_canonicalizable_entity(ast_t* ast)
{
  if(ast == NULL)
    return false;

  switch(ast_id(ast))
  {
    case TK_TYPE:
    case TK_INTERFACE:
    case TK_TRAIT:
    case TK_PRIMITIVE:
    case TK_STRUCT:
    case TK_CLASS:
    case TK_ACTOR:
      return true;

    default:
      return false;
  }
}

static void append_entity_vec(ast_t*** vec, size_t* count, size_t* cap,
  ast_t* entity)
{
  if(*count == *cap)
  {
    size_t new_cap = (*cap == 0) ? 16 : (*cap * 2);
    ast_t** next = (ast_t**)ponyint_pool_alloc_size(
      new_cap * sizeof(ast_t*));

    if(*vec != NULL)
    {
      memcpy(next, *vec, *count * sizeof(ast_t*));
      ponyint_pool_free_size(*cap * sizeof(ast_t*), *vec);
    }

    *vec = next;
    *cap = new_cap;
  }

  (*vec)[(*count)++] = entity;
}

static void collect_raw_entities(ast_t* ast, ast_t*** raw, size_t* raw_count,
  size_t* raw_cap, topo_entity_map_t* map)
{
  if((ast == NULL) || ast_checkflag(ast, AST_FLAG_PRESERVE))
    return;

  if(is_canonicalizable_entity(ast))
  {
    topo_entity_t key = {ast, 0};
    size_t idx = HASHMAP_UNKNOWN;

    if(topo_entity_map_get(map, &key, &idx) == NULL)
    {
      topo_entity_t* entry = POOL_ALLOC(topo_entity_t);
      entry->entity = ast;
      entry->state = 0;
      topo_entity_map_putindex(map, entry, idx);
      append_entity_vec(raw, raw_count, raw_cap, ast);
    }

    return;
  }

  switch(ast_id(ast))
  {
    case TK_PROGRAM:
    case TK_MODULE:
    case TK_FILE:
    {
      for(ast_t* child = ast_child(ast); child != NULL;
        child = ast_sibling(child))
        collect_raw_entities(child, raw, raw_count, raw_cap, map);
      break;
    }

    default:
      break;
  }
}

static void topo_visit_entity(ast_t* entity, topo_entity_map_t* map,
  ast_t*** out, size_t* count, size_t* cap)
{
  topo_entity_t key = {entity, 0};
  size_t idx = HASHMAP_UNKNOWN;
  topo_entity_t* entry = topo_entity_map_get(map, &key, &idx);

  if((entry == NULL) || (entry->state != 0))
    return;

  entry->state = 1;

  if(ast_id(entity) != TK_TYPE)
  {
    ast_t* provides = ast_childidx(entity, 3);

    if(provides != NULL)
    {
      for(ast_t* trait_ref = ast_child(provides); trait_ref != NULL;
        trait_ref = ast_sibling(trait_ref))
      {
        ast_t* trait = (ast_t*)ast_data(trait_ref);

        if(trait != NULL)
          topo_visit_entity(trait, map, out, count, cap);
      }
    }
  }

  entry->state = 2;
  append_entity_vec(out, count, cap, entity);
}

static void collect_entities_topo(ast_t* ast, ast_t*** out_entities,
  size_t* out_count, size_t* out_cap)
{
  *out_entities = NULL;
  *out_count = 0;
  *out_cap = 0;

  if(ast == NULL)
    return;

  topo_entity_map_t map;
  topo_entity_map_init(&map, 32);

  ast_t** raw = NULL;
  size_t raw_count = 0;
  size_t raw_cap = 0;
  collect_raw_entities(ast, &raw, &raw_count, &raw_cap, &map);

  for(size_t i = 0; i < raw_count; i++)
    topo_visit_entity(raw[i], &map, out_entities, out_count, out_cap);

  if(raw != NULL)
    ponyint_pool_free_size(raw_cap * sizeof(ast_t*), raw);

  topo_entity_map_destroy(&map);
}

static bool direct_sources_exact_agree(ast_t* entity, ast_t* method,
  pass_opt_t* opt)
{
  method_source_t* sources = program_method_sources(entity, method);

  if((sources == NULL) || (sources->next == NULL))
    return true;

  program_push_suppress_cap_canon(entity);

  ast_t* first_r = reify_provides_type(entity,
    provided_template(sources->member), sources->entry, false, opt);
  bool agree = (first_r != NULL);

  for(method_source_t* s = sources->next; agree && (s != NULL); s = s->next)
  {
    ast_t* r = reify_provides_type(entity, provided_template(s->member),
      s->entry, false, opt);

    if((r == NULL) || !same_inherited_signature(first_r, r,
      COMPARE_EXACT_CAP_CHANGES, true, opt))
      agree = false;

    ast_free_unattached(r);
  }

  ast_free_unattached(first_r);
  program_pop_suppress_cap_canon(entity);
  return agree;
}

static ast_t* resolve_effective_decl(ast_t* entity, ast_t* method,
  astlist_t** seen, pass_opt_t* opt)
{
  if((entity == NULL) || (method == NULL))
    return NULL;

  ast_t* cached = program_effective_decl(entity, method);

  if(cached != NULL)
    return cached;

  if(astlist_find(*seen, method) != NULL)
    return NULL;

  if(!is_provided_method(method, opt))
  {
    program_set_effective_decl(entity, method, method);
    return method;
  }

  method_source_t* sources = program_method_sources(entity, method);

  if((sources == NULL) || !direct_sources_exact_agree(entity, method, opt))
  {
    program_set_effective_decl(entity, method, method);
    return method;
  }

  *seen = astlist_push(*seen, method);
  ast_t* unique = NULL;
  bool multiple = false;

  for(method_source_t* s = sources; s != NULL; s = s->next)
  {
    ast_t* trait = (ast_t*)ast_data(s->entry);
    ast_t* sub = resolve_effective_decl(trait, s->member, seen, opt);

    if(sub == NULL)
      continue;

    if(unique == NULL)
    {
      unique = sub;
    } else if(unique != sub) {
      multiple = true;
      break;
    }
  }

  ast_t* popped = NULL;
  *seen = astlist_pop(*seen, &popped);

  ast_t* res = (!multiple && (unique != NULL)) ? unique : method;
  program_set_effective_decl(entity, method, res);
  return res;
}

static bool is_single_decl_generic_provided(ast_t* entity, ast_t* method,
  pass_opt_t* opt)
{
  if((entity == NULL) || (method == NULL))
    return false;

  if(ast_id(ast_childidx(entity, 1)) == TK_NONE)
    return false;

  if(!is_provided_method(method, opt))
    return false;

  astlist_t* seen = NULL;
  ast_t* eff = resolve_effective_decl(entity, method, &seen, opt);
  astlist_free(seen);
  return (eff != NULL) && (eff != method);
}

static bool find_effective_path(ast_t* entity, ast_t* method, ast_t* target,
  ast_t* type, astlist_t** seen, ast_t** out_ref, pass_opt_t* opt)
{
  if((entity == NULL) || (method == NULL) ||
    (astlist_find(*seen, method) != NULL))
    return false;

  *seen = astlist_push(*seen, method);
  method_source_t* sources = program_method_sources(entity, method);

  for(ast_t* e = ast_child(ast_childidx(entity, 3)); e != NULL;
    e = ast_sibling(e))
  {
    ast_t* trait = (ast_t*)ast_data(e);

    for(method_source_t* s = sources; s != NULL; s = s->next)
    {
      if(s->entry != e)
        continue;

      ast_t* composed = (type == NULL) ? e :
        reify(e, ast_childidx(entity, 1), ast_childidx(type, 2), opt, true);

      if(composed == NULL)
        continue;

      if(s->member == target)
      {
        *out_ref = ast_dup(composed);

        if(composed != e)
          ast_free_unattached(composed);

        return true;
      }

      bool found = find_effective_path(trait, s->member, target, composed,
        seen, out_ref, opt);

      if(composed != e)
        ast_free_unattached(composed);

      if(found)
        return true;
    }
  }

  return false;
}

static ast_t* resolve_effective_source(ast_t* entity, ast_t* method,
  pass_opt_t* opt)
{
  if((entity == NULL) || (method == NULL) || !is_provided_method(method, opt))
    return NULL;

  astlist_t* seen = NULL;
  ast_t* eff = resolve_effective_decl(entity, method, &seen, opt);
  astlist_free(seen);

  if((eff == NULL) || (eff == method))
    return NULL;

  return eff;
}

static bool find_effective_source_ref(ast_t* entity, ast_t* method,
  ast_t* eff_member, ast_t** out_trait_ref, pass_opt_t* opt)
{
  pony_assert(out_trait_ref != NULL);
  *out_trait_ref = NULL;

  if((entity == NULL) || (method == NULL) || (eff_member == NULL))
    return false;

  astlist_t* path_seen = NULL;
  bool found = find_effective_path(entity, method, eff_member, NULL, &path_seen,
    out_trait_ref, opt);
  astlist_free(path_seen);
  return found;
}

static void cache_typeparams_if_needed(ast_t* tps, pass_opt_t* opt)
{
  if((tps == NULL) || (ast_id(tps) != TK_TYPEPARAMS))
    return;

  for(ast_t* tp = ast_child(tps); tp != NULL; tp = ast_sibling(tp))
  {
    if(!ast_checkflag(tp, AST_FLAG_ALIAS_TYPEPARAM) &&
      (typeparam_origin(tp) == NULL) &&
      !program_get_typeparam_canon(tp, NULL))
      typeparam_cache_canon(tp, opt);
  }
}

static void canonicalize_ast_and_types(ast_t* ast, bool* changed)
{
  if((ast == NULL) || ast_checkflag(ast, AST_FLAG_PRESERVE))
    return;

  if(ast_id(ast) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(ast);

    if((def != NULL) && !is_alias_body_typeparam(ast, def))
    {
      if(typeparam_canonicalize_explicit_cap(ast, ast) && (changed != NULL))
        *changed = true;
    }
  }

  ast_t* type = ast_type(ast);

  if((type != NULL) && (type != ast) && (ast_parent(type) == NULL))
    canonicalize_ast_and_types(type, changed);

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
    canonicalize_ast_and_types(child, changed);
}

static void remap_reified_method_typeparams(ast_t* node, ast_t* r_tps,
  ast_t* m_tps, pass_opt_t* opt)
{
  remap_method_typeparams_ex(node, r_tps, m_tps, true, opt);
}

static void install_guard_method_narrowings(ast_t* method, ast_t* guard,
  pass_opt_t* opt)
{
  if((guard == NULL) || (ast_id(guard) == TK_NONE))
    return;

  if(ast_id(guard) != TK_IFTYPEGUARD)
  {
    for(ast_t* c = ast_child(guard); c != NULL; c = ast_sibling(c))
      install_guard_method_narrowings(method, c, opt);
    return;
  }

  ast_t* store = typeparam_narrowing_store(guard);

  if((store == NULL) || (ast_id(store) != TK_TYPEPARAMS))
    return;

  ast_t* method_tps = ast_childidx(method, 2);
  symtab_t* symtab = ast_get_symtab(method);

  for(ast_t* narrowed = ast_child(store); narrowed != NULL;
    narrowed = ast_sibling(narrowed))
  {
    ast_t* root = typeparam_root(narrowed);

    if((root == NULL) || (ast_parent(root) != method_tps))
      continue;

    const char* name = ast_name(ast_child(root));
    ast_set_name(ast_child(narrowed), name, opt->strtab);

    if((symtab == NULL) || !symtab_replace(symtab, name, narrowed, opt->strtab))
      ast_set(method, name, narrowed, SYM_DEFINED, false, opt->strtab);
  }
}

// Whether `type` is in the interface of a lambda type, where the lambda type
// checks it.
static bool in_lambda_interface(ast_t* type)
{
  return is_generic_lambda_type_def(ast_nearest(type, TK_INTERFACE));
}

// Check the viewpoints, the constraints and the capabilities in `type`, if it's
// a lambda type that is checked here.
static bool check_lambda_type_caps(ast_t* type, pass_opt_t* opt)
{
  return !lambda_type_checked_here(type, opt) ||
    (flatten_check_lambda_parts(opt, type, type) &&
      !type_report_refused_cap(opt, type, type));
}

// Check the lambda types in `type`, the body of an alias. What depends on a
// type parameter of the alias is checked at each use of the alias.
static bool check_alias_body_lambda_caps(ast_t* type, pass_opt_t* opt)
{
  bool ok = true;

  if((ast_id(type) == TK_NOMINAL) && lambda_type_checked_here(type, opt))
  {
    // The type parameters of the interface stand for those of the alias, and
    // have AST_FLAG_ALIAS_TYPEPARAM.
    ast_t* def = (ast_t*)ast_data(type);
    ast_t* open = type_for_class(opt, def, type, TK_NONE, TK_NONE, false);
    ast_setdata(open, def);
    ok = flatten_check_lambda_parts(opt, open, type) &&
      !type_report_refused_cap(opt, type, open);
    ast_free_unattached(open);
  }

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if(!check_alias_body_lambda_caps(child, opt))
      ok = false;
  }

  return ok;
}

static bool canonicalize_and_check_caps_ex(ast_t* ast,
  bool do_canonicalize, bool* changed, pass_opt_t* opt)
{
  if((ast == NULL) || ast_checkflag(ast, AST_FLAG_PRESERVE))
    return true;

  if(ast_id(ast) == TK_TYPE)
    return true;

  bool ok = true;

  if(do_canonicalize && (ast_id(ast) == TK_TYPEPARAMS))
    cache_typeparams_if_needed(ast, opt);

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    if(!canonicalize_and_check_caps_ex(child, do_canonicalize, changed,
      opt))
      ok = false;
  }

  ast_t* type = ast_type(ast);

  if((type != NULL) && (type != ast) && (ast_parent(type) == NULL))
  {
    if(!canonicalize_and_check_caps_ex(type, do_canonicalize, changed,
      opt))
      ok = false;
  }

  if(ast_id(ast) == TK_TYPEPARAMREF)
  {
    ast_t* def = (ast_t*)ast_data(ast);

    if((def != NULL) && !is_alias_body_typeparam(ast, def))
    {
      if(do_canonicalize &&
        typeparam_canonicalize_explicit_cap(ast, ast) && (changed != NULL))
        *changed = true;

      if(type_report_refused_cap(opt, ast, ast))
        ok = false;
    }
  }
  else if(ok && (ast_id(ast) == TK_TYPEALIASREF))
  {
    if((!in_lambda_interface(ast) && typealias_ref_needs_cap_unfold(ast) &&
      type_report_refused_cap(opt, ast, ast)) ||
      !flatten_check_lambda_parts(opt, ast, ast))
      ok = false;
  }
  else if(ok && (ast_id(ast) == TK_NOMINAL))
  {
    ok = check_lambda_type_caps(ast, opt);
  }

  return ok;
}

static bool canonicalize_and_check_caps(ast_t* ast, bool* changed,
  pass_opt_t* opt)
{
  return canonicalize_and_check_caps_ex(ast, true, changed, opt);
}

static bool ast_has_explicit_cap_typeparamref(ast_t* ast)
{
  if((ast == NULL) || ast_checkflag(ast, AST_FLAG_PRESERVE) ||
    (ast_id(ast) == TK_TYPE))
    return false;

  if((ast_id(ast) == TK_TYPEPARAMREF) && !cap_series_empty(ast) &&
    cap_series_has_conversion(ast))
    return true;

  ast_t* type = ast_type(ast);

  if((type != NULL) && (type != ast) &&
    ast_has_explicit_cap_typeparamref(type))
    return true;

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    if(ast_has_explicit_cap_typeparamref(child))
      return true;
  }

  return false;
}

static bool method_sig_has_explicit_cap_typeparamref(ast_t* method)
{
  for(size_t i = 2; i <= 5; i++)
  {
    if(ast_has_explicit_cap_typeparamref(ast_childidx(method, i)))
      return true;
  }

  return false;
}

static size_t canon_source_hash(ast_t* a)
{
  return ponyint_hash_ptr(a);
}

static bool canon_source_cmp(ast_t* a, ast_t* b)
{
  return a == b;
}

DECLARE_HASHMAP(canon_source_set, canon_source_set_t, ast_t);
DEFINE_HASHMAP(canon_source_set, canon_source_set_t, ast_t, canon_source_hash,
  canon_source_cmp, NULL);

static bool canon_source_set_has(canon_source_set_t* set, ast_t* member)
{
  size_t idx = HASHMAP_UNKNOWN;
  return canon_source_set_get(set, member, &idx) != NULL;
}

static void canon_source_set_add(canon_source_set_t* set, ast_t* member)
{
  size_t idx = HASHMAP_UNKNOWN;

  if(canon_source_set_get(set, member, &idx) == NULL)
    canon_source_set_putindex(set, member, idx);
}

static bool check_multisource_agreement(ast_t* entity, ast_t* method,
  bool single_decl_gen, bool need_reify, pass_opt_t* opt)
{
  method_source_t* sources = program_method_sources(entity, method);

  if((sources == NULL) || (sources->next == NULL))
    return true;

  ast_t* m_tps = ast_childidx(method, 2);

  if(!need_reify && !program_method_has_deferred_clash(entity, method))
    return true;

  cache_typeparams_if_needed(m_tps, opt);

  ast_t* first_r = NULL;
  method_source_t* first_s = sources;
  ast_t* undecided_r = NULL;
  method_source_t* undecided_s = NULL;
  bool ok = true;

  for(method_source_t* s = sources; s != NULL; s = s->next)
  {
    program_push_suppress_cap_canon(entity);
    ast_t* r = reify_provides_type(entity, provided_template(s->member),
      s->entry, false, opt);
    program_pop_suppress_cap_canon(entity);

    if(r == NULL)
    {
      ok = false;
      break;
    }

    ast_t* r_tps = ast_childidx(r, 2);
    ast_t* r_guard = ast_childidx(r, 5);
    bool keep_guard = (ast_id(ast_childidx(method, 5)) != TK_NONE);

    if(ast_id(r_guard) != TK_NONE)
    {
      guard_drop_narrowed_refs(r_tps, r_guard);

      if(keep_guard)
      {
        narrow_signature(r);
        graft_body_typeparams(r_guard, r_tps, m_tps, opt);
      } else {
        guard_drop_narrowed_refs(ast_childidx(r, 3), r_guard);
        guard_drop_narrowed_refs(ast_childidx(r, 4), r_guard);
      }
    }

    for(ast_t* tp = ast_child(r_tps); tp != NULL; tp = ast_sibling(tp))
    {
      remap_reified_method_typeparams(ast_childidx(tp, 1), r_tps, m_tps, opt);
      remap_reified_method_typeparams(ast_childidx(tp, 2), r_tps, m_tps, opt);
    }

    remap_reified_method_typeparams(ast_childidx(r, 3), r_tps, m_tps, opt);
    remap_reified_method_typeparams(ast_childidx(r, 4), r_tps, m_tps, opt);

    if(ast_id(m_tps) == TK_TYPEPARAMS)
    {
      guard_refresh_method_typeparam_caps(r_tps, m_tps);
      guard_refresh_method_typeparam_caps(ast_childidx(r, 3), m_tps);
      guard_refresh_method_typeparam_caps(ast_childidx(r, 4), m_tps);
    }

    if(!single_decl_gen)
    {
      canonicalize_ast_and_types(r_tps, NULL);
      canonicalize_ast_and_types(ast_childidx(r, 3), NULL);
      canonicalize_ast_and_types(ast_childidx(r, 4), NULL);
    }

    if(first_r == NULL)
    {
      first_r = r;
    } else {
      guard_rel_t agree = inherited_signatures_agree(first_r, m_tps, r, m_tps,
        true, opt);

      // Another definition can still clash for sure.
      if((agree == GUARD_REL_INDETERMINATE) && (undecided_r == NULL))
      {
        undecided_r = r;
        undecided_s = s;
        continue;
      }

      if(agree == GUARD_REL_NO)
      {
        bool constructable_only = differ_in_constructability(first_r, m_tps, r,
          m_tps, opt);
        report_inherited_signature_clash(s->entry, r, first_s->entry, first_r,
          constructable_only, opt);
        ok = false;
        ast_free_unattached(r);
        break;
      }

      ast_free_unattached(r);
    }
  }

  if(ok && (undecided_r != NULL))
  {
    report_undecided_signature_clash(undecided_s->entry, undecided_r,
      first_s->entry, first_r, opt);
    ok = false;
  }

  ast_free_unattached(undecided_r);
  ast_free_unattached(first_r);
  return ok;
}

static bool check_deferred_concrete_body(ast_t* entity, ast_t* method,
  bool check_all_bodies, pass_opt_t* opt)
{
  if((!check_all_bodies &&
      !program_method_has_deferred_clash(entity, method)) ||
    !is_concrete_entity(entity) || can_lack_body(method))
    return true;

  method_source_t* sources = program_method_sources(entity, method);

  if(sources == NULL)
    return true;

  if(ast_checkflag(method, AST_FLAG_AMBIGUOUS))
    return check_ambiguous_concrete_body(entity, method, opt);

  method_source_t* d = deciding_source(entity, method);

  if((d != NULL) && !d->body)
  {
    ast_error(opt->check.errors, d->entry,
      "no body found for method '%s'", ast_name(ast_childidx(method, 1)));
    return false;
  }

  return true;
}

static bool update_provided_method_in_place(ast_t* entity, ast_t* method,
  bool single_decl_gen, bool entity_changed,
  canon_source_set_t* changed_sources, bool any_source_changed,
  bool* updated_from_parent, bool* method_changed, pass_opt_t* opt)
{
  *updated_from_parent = false;
  *method_changed = false;

  method_source_t* src = deciding_source(entity, method);
  bool need_reify = (src != NULL) &&
    (entity_changed || canon_source_set_has(changed_sources, src->member));
  any_source_changed = any_source_changed || need_reify;

  bool ok = true;

  if(need_reify)
  {
    program_push_suppress_cap_canon(entity);
    ast_t* reified = reify_provides_type(entity, provided_template(src->member),
      src->entry, false, opt);
    program_pop_suppress_cap_canon(entity);

    if(reified == NULL)
      return false;

    ast_t* m_tps = ast_childidx(method, 2);
    ast_t* r_tps = ast_childidx(reified, 2);
    ast_t* m_guard = ast_childidx(method, 5);
    ast_t* r_guard = ast_childidx(reified, 5);
    bool is_guarded = (ast_id(m_guard) != TK_NONE) &&
      (ast_id(r_guard) != TK_NONE);

    if(is_guarded)
    {
      guard_clear_on_method(method, opt);

      ast_t* new_guard = ast_childidx(reified, 5);
      graft_body_typeparams(new_guard, r_tps, m_tps, opt);
      ast_swap(new_guard, ast_from(new_guard, TK_NONE));
      m_guard = ast_childidx(method, 5);
      ast_replace(&m_guard, new_guard);
    } else if(ast_id(r_guard) != TK_NONE) {
      guard_drop_narrowed_refs(r_tps, r_guard);
      guard_drop_narrowed_refs(ast_childidx(reified, 3), r_guard);
      guard_drop_narrowed_refs(ast_childidx(reified, 4), r_guard);
    }

    ast_t* m_tp = ast_child(m_tps);
    ast_t* r_tp = ast_child(r_tps);

    while((m_tp != NULL) && (r_tp != NULL))
    {
      program_clear_typeparam_canon(m_tp);

      for(size_t i = 1; i <= 2; i++)
      {
        ast_t* from = ast_childidx(r_tp, i);
        ast_t* to = ast_childidx(m_tp, i);
        remap_reified_method_typeparams(from, r_tps, m_tps, opt);
        ast_swap(from, ast_from(from, TK_NONE));
        ast_replace(&to, from);
      }

      m_tp = ast_sibling(m_tp);
      r_tp = ast_sibling(r_tp);
    }

    ast_t* m_param = ast_child(ast_childidx(method, 3));
    ast_t* r_param = ast_child(ast_childidx(reified, 3));

    while((m_param != NULL) && (r_param != NULL))
    {
      ast_t* from_type = ast_childidx(r_param, 1);
      ast_t* to_type = ast_childidx(m_param, 1);
      remap_reified_method_typeparams(from_type, r_tps, m_tps, opt);
      ast_swap(from_type, ast_from(from_type, TK_NONE));
      ast_replace(&to_type, from_type);

      ast_t* from_def = ast_childidx(r_param, 2);

      if(ast_id(from_def) != TK_NONE)
      {
        ast_t* to_def = ast_childidx(m_param, 2);
        remap_reified_method_typeparams(from_def, r_tps, m_tps, opt);
        ast_swap(from_def, ast_from(from_def, TK_NONE));
        ast_replace(&to_def, from_def);
      }

      m_param = ast_sibling(m_param);
      r_param = ast_sibling(r_param);
    }

    ast_t* from_ret = ast_childidx(reified, 4);
    ast_t* to_ret = ast_childidx(method, 4);
    remap_reified_method_typeparams(from_ret, r_tps, m_tps, opt);
    ast_swap(from_ret, ast_from(from_ret, TK_NONE));
    ast_replace(&to_ret, from_ret);

    ast_free_unattached(reified);

    // Refresh start capabilities only on un-narrowed method type parameter
    // refs so kept guard-narrowed refs in default arguments stay intact.
    if(ast_id(m_tps) == TK_TYPEPARAMS)
    {
      guard_refresh_method_typeparam_caps(m_tps, m_tps);
      guard_refresh_method_typeparam_caps(ast_childidx(method, 3), m_tps);
      guard_refresh_method_typeparam_caps(ast_childidx(method, 4), m_tps);
    }

    if(is_guarded)
    {
      ast_t* cur_guard = ast_childidx(method, 5);
      rescope_guard(method, cur_guard, opt);
      install_guard_method_narrowings(method, cur_guard, opt);
      narrow_signature(method);

      if(!resimplify_inherited_guard(method, opt))
        ok = false;
    }

    *updated_from_parent = true;
  } else if(ast_id(ast_childidx(method, 2)) == TK_TYPEPARAMS) {
    // Reification during PASS_TRAITS can narrow a provided method's type
    // parameter constraints without refreshing start caps on references to
    // those method type parameters. Refresh un-narrowed refs before
    // canonicalization even when the parent template did not change.
    ast_t* m_tps = ast_childidx(method, 2);
    guard_refresh_method_typeparam_caps(m_tps, m_tps);
    guard_refresh_method_typeparam_caps(ast_childidx(method, 3), m_tps);
    guard_refresh_method_typeparam_caps(ast_childidx(method, 4), m_tps);
  }

  // Check and canonicalize only signature children (typeparams, params, return
  // type, guard), skipping child 7 (the unchecked provided body on traits and
  // interfaces, which is checked on the donor trait and re-attached later).
  for(size_t ci = 2; ci <= 5; ci++)
  {
    if(!canonicalize_and_check_caps_ex(ast_childidx(method, ci),
      !single_decl_gen, method_changed, opt))
      ok = false;
  }

  if(!check_multisource_agreement(entity, method, single_decl_gen,
    any_source_changed || *method_changed, opt))
    ok = false;

  return ok;
}

static bool canonicalize_entity_declared_caps(ast_t* entity,
  canon_source_set_t* changed_sources, canon_source_set_t* failed_sources,
  pass_opt_t* opt)
{
  bool ok = true;

  if(ast_id(entity) == TK_TYPE)
  {
    ast_t* alias_tps = ast_childidx(entity, 1);

    if(ast_id(alias_tps) == TK_TYPEPARAMS)
    {
      cache_typeparams_if_needed(alias_tps, opt);

      for(ast_t* tp = ast_child(alias_tps); tp != NULL; tp = ast_sibling(tp))
      {
        if(!canonicalize_and_check_caps_ex(ast_childidx(tp, 1), true,
          NULL, opt))
          ok = false;
      }
    }

    if(!check_alias_body_lambda_caps(typealias_body(entity), opt))
      ok = false;

    return ok;
  }

  bool entity_changed = false;

  ast_t* entity_tps = ast_childidx(entity, 1);
  cache_typeparams_if_needed(entity_tps, opt);

  if(!canonicalize_and_check_caps(entity_tps, &entity_changed, opt))
    ok = false;

  if(!canonicalize_and_check_caps(ast_childidx(entity, 3),
    &entity_changed, opt))
    ok = false;

  // Cache local method type parameter capsets before rewriting members so
  // canonicalization reads their declared bounds.
  ast_t* members = ast_childidx(entity, 4);

  for(ast_t* p = ast_child(members); p != NULL; p = ast_sibling(p))
  {
    if(ast_checkflag(p, AST_FLAG_PRESERVE) || (ast_id(p) == TK_TYPE))
      continue;

    ast_t* m = (ast_id(p) == TK_METHODGROUP) ? ast_child(p) : p;

    for(; m != NULL; m = (ast_id(p) == TK_METHODGROUP) ? ast_sibling(m) : NULL)
    {
      if(!is_method(m) || ast_checkflag(m, AST_FLAG_PRESERVE) ||
        is_provided_method(m, opt))
        continue;

      cache_typeparams_if_needed(ast_childidx(m, 2), opt);
    }
  }

  bool is_trait_or_iface = (ast_id(entity) == TK_TRAIT) ||
    (ast_id(entity) == TK_INTERFACE);
  bool check_all_bodies = is_concrete_entity(entity) &&
    (program_entity_bodies_deferred(entity) ||
      entity_has_deferred_clash(entity));

  for(ast_t* p = ast_child(members); p != NULL; p = ast_sibling(p))
  {
    if(ast_checkflag(p, AST_FLAG_PRESERVE) || (ast_id(p) == TK_TYPE))
      continue;

    if(!is_method(p) && (ast_id(p) != TK_METHODGROUP))
    {
      if(!canonicalize_and_check_caps(p, NULL, opt))
        ok = false;

      continue;
    }

    ast_t* m = (ast_id(p) == TK_METHODGROUP) ? ast_child(p) : p;
    bool member_ok = true;

    for(; m != NULL; m = (ast_id(p) == TK_METHODGROUP) ? ast_sibling(m) : NULL)
    {
      if(!is_method(m) || ast_checkflag(m, AST_FLAG_PRESERVE))
        continue;

      if(is_provided_method(m, opt))
      {
        bool source_failed = false;
        bool any_source_changed = false;

        for(method_source_t* s = program_method_sources(entity, m);
          s != NULL; s = s->next)
        {
          if(canon_source_set_has(failed_sources, s->member))
          {
            source_failed = true;
            break;
          }

          if(!any_source_changed &&
            canon_source_set_has(changed_sources, s->member))
            any_source_changed = true;
        }

        if(source_failed)
        {
          canon_source_set_add(failed_sources, m);
          member_ok = false;
          continue;
        }

        bool is_generic_entity = (ast_id(ast_childidx(entity, 1)) != TK_NONE);
        bool need_single_decl = is_generic_entity && (entity_changed ||
          any_source_changed || program_method_has_deferred_clash(entity, m) ||
          (ast_id(ast_childidx(m, 2)) == TK_TYPEPARAMS) ||
          method_sig_has_explicit_cap_typeparamref(m));
        bool single_decl_gen = need_single_decl &&
          is_single_decl_generic_provided(entity, m, opt);
        bool updated_from_parent = false;
        bool method_changed = false;

        if(!update_provided_method_in_place(entity, m, single_decl_gen,
          entity_changed, changed_sources, any_source_changed,
          &updated_from_parent, &method_changed, opt))
        {
          canon_source_set_add(failed_sources, m);
          member_ok = false;
          ok = false;
        }

        if(updated_from_parent || method_changed)
        {
          if(is_trait_or_iface)
          {
            program_set_template(entity, m, ast_dup_closed(m));
            canon_source_set_add(changed_sources, m);
          }

          if(updated_from_parent)
            unbind_unchecked_defaults(ast_childidx(m, 3));
        }
      } else {
        bool method_changed = false;

        if(!canonicalize_and_check_caps(m, &method_changed, opt))
        {
          if(is_trait_or_iface)
            canon_source_set_add(failed_sources, m);

          member_ok = false;
          ok = false;
        }

        if(is_trait_or_iface && program_is_local_method(entity, m) &&
          (entity_changed || method_changed))
        {
          make_member_templates(entity, m, opt);
          canon_source_set_add(changed_sources, m);
        }
      }
    }

    if(member_ok)
    {
      ast_t* cm = (ast_id(p) == TK_METHODGROUP) ? ast_child(p) : p;

      for(; cm != NULL;
        cm = (ast_id(p) == TK_METHODGROUP) ? ast_sibling(cm) : NULL)
      {
        if(is_method(cm) && !ast_checkflag(cm, AST_FLAG_PRESERVE) &&
          is_provided_method(cm, opt) &&
          !check_deferred_concrete_body(entity, cm, check_all_bodies, opt))
          ok = false;
      }
    }
  }

  return ok;
}

bool canonicalize_declared_caps(ast_t* ast, pass_opt_t* opt)
{
  if(ast == NULL)
    return true;

  ast_t** entities = NULL;
  size_t count = 0;
  size_t cap = 0;
  collect_entities_topo(ast, &entities, &count, &cap);

  canon_source_set_t changed_sources;
  canon_source_set_init(&changed_sources, 32);
  canon_source_set_t failed_sources;
  canon_source_set_init(&failed_sources, 8);
  bool ok = true;

  for(size_t i = 0; i < count; i++)
  {
    entity_frame_t ef = push_entity_frame(entities[i], opt);
    unfold_scope_begin();

    if(!canonicalize_entity_declared_caps(entities[i], &changed_sources,
      &failed_sources, opt))
      ok = false;

    unfold_scope_end();
    pop_entity_frame(ef, opt);
  }

  canon_source_set_destroy(&failed_sources);
  canon_source_set_destroy(&changed_sources);

  if(entities != NULL)
    ponyint_pool_free_size(cap * sizeof(ast_t*), entities);

  return ok;
}
