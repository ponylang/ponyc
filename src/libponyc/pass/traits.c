#include "traits.h"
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
#include "../type/assemble.h"
#include "../type/guard.h"
#include "../type/subtype.h"
#include "../type/reify.h"
#include "../type/typeparam.h"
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
 *    All Ms from T's provides list must have identical signatures when
 *    compared using the declared type parameter capabilities, and the same
 *    annotations, except for nodoc.
 *    If exactly one default body is provided for M then T.M uses that.
 *    If multiple default bodies are provided for M then T.M is body ambiguous.
 *    If any types in T's provides list are body ambiguous for M then T.M is
 *    body ambiguous.
 *    An iftype specialization with AST_FLAG_COVERED_SHARED doesn't make one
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
 * When T is a trait or interface and takes an abstract method from another
 * one, and the method is not body ambiguous, the data field is set to the type
 * the method's signature is written in, so the signature and its default
 * arguments are checked there. The same goes for every method with no body and
 * AST_FLAG_COVERED_SHARED, and for one with AST_FLAG_OVERRIDDEN_DEFAULT that is
 * not body ambiguous. Any other method with no body has the containing type.
 * After the expr pass, a trait or interface also has no body for a method that
 * it takes under two sets of type arguments (attach_body). The data field still
 * has the donor of the body.
 */

typedef struct method_t
{
  ast_t* body_donor;  // Type body was defined in. NULL if we have no body.
  ast_t* body_origin; // Original written method providing the body.
  ast_t* written_in;  // Type the signature is written in. NULL if local.
  ast_t* trait_ref;
  bool local_define;
  bool failed;
} method_t;


static bool trait_entity(ast_t* entity, pass_opt_t* options);

static void local_types(ast_t* ast);
static ast_t* provided_template(ast_t* member);
static bool is_trait_literal_class(ast_t* entity, pass_opt_t* opt);
static bool is_concrete_entity(ast_t* entity);
static bool add_methodgroup_from_trait(ast_t* entity, ast_t* group,
  ast_t* trait_ref, ast_t** origins, size_t origin_count,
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


// Attach a new method_t structure to the given method.
static method_t* attach_method_t(ast_t* method)
{
  pony_assert(method != NULL);

  method_t* p = POOL_ALLOC(method_t);
  p->body_donor = NULL;
  p->body_origin = NULL;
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
    (ast_checkflag(method, AST_FLAG_COVERED_SHARED) != 0);
}

static bool finish_method(ast_t* entity, ast_t* method, pass_opt_t* opt,
  const mutation_type_policy_t* policy)
{
  method_t* info = (method_t*)ast_data(method);
  pony_assert(info != NULL);
  ast_t* body_donor = info->body_donor;

  // A trait or interface that takes an abstract method from another one
  // takes its signature, default arguments included, as written there. The
  // signature is checked once, where it is written. A method that two traits
  // give different bodies has no single place it is written. One with
  // AST_FLAG_COVERED_SHARED takes the signature from the first of them.
  if((body_donor == NULL) && (info->written_in != NULL) &&
    (ast_checkflag(method, AST_FLAG_COVERED_SHARED) ||
      (((ast_id(entity) == TK_TRAIT) || (ast_id(entity) == TK_INTERFACE) ||
        ast_checkflag(method, AST_FLAG_OVERRIDDEN_DEFAULT)) &&
      !ast_checkflag(method, AST_FLAG_AMBIGUOUS))))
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
  COMPARE_INHERITED_SIGNATURE
} signature_comparison_t;

// A pair of type aliases being compared, so that comparing recursive aliases
// ends: a pair met again while it is being compared is taken as equal.
typedef struct alias_pair_t
{
  ast_t* a;
  ast_t* b;
  struct alias_pair_t* outer;
} alias_pair_t;

static bool compare_nodes(alias_pair_t* pairs, ast_t* sig_a, ast_t* sig_b,
  signature_comparison_t comparison);

typedef struct compare_env_t
{
  alias_pair_t* pairs;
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
static bool compare_unordered_children(alias_pair_t* pairs, ast_t* a,
  ast_t* b,
  signature_comparison_t comparison)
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

// Append to `to` copies of the members of the union or intersection `type`,
// taking the members of a member of the same kind instead of it, including
// one an alias names. A member equal to one already appended is left out.
static void append_guard_members(alias_pair_t* pairs, ast_t* to, ast_t* type)
{
  for(ast_t* m = ast_child(type); m != NULL; m = ast_sibling(m))
  {
    if(ast_id(m) == ast_id(to))
    {
      append_guard_members(pairs, to, m);
      continue;
    }

    if(ast_id(m) == TK_TYPEALIASREF)
    {
      ast_t* unfolded = typealias_unfold(m);

      if((unfolded != NULL) && (ast_id(unfolded) == ast_id(to)))
      {
        append_guard_members(pairs, to, unfolded);
        ast_free_unattached(unfolded);
        continue;
      }

      if(unfolded != NULL)
        ast_free_unattached(unfolded);
    }

    bool repeated = false;

    for(ast_t* prev = ast_child(to); !repeated && (prev != NULL);
      prev = ast_sibling(prev))
      repeated = compare_nodes(pairs, prev, m, COMPARE_GUARDS);

    if(!repeated)
      ast_append(to, ast_dup(m));
  }
}

static bool compare_nodes(alias_pair_t* pairs, ast_t* sig_a, ast_t* sig_b,
  signature_comparison_t comparison)
{
  if(sig_a == NULL && sig_b == NULL)
    return true;

  if(sig_a == NULL || sig_b == NULL)
    return false;

  // A guard tests types, not how they are spelled: a type alias in a guard
  // matches the type it names. Two references to the same alias compare as
  // written.
  bool a_alias = ast_id(sig_a) == TK_TYPEALIASREF;
  bool b_alias = ast_id(sig_b) == TK_TYPEALIASREF;

  if((comparison == COMPARE_GUARDS) && (a_alias || b_alias) &&
    !(a_alias && b_alias && (ast_data(sig_a) == ast_data(sig_b))))
  {
    ast_t* def_a = a_alias ? (ast_t*)ast_data(sig_a) : sig_a;
    ast_t* def_b = b_alias ? (ast_t*)ast_data(sig_b) : sig_b;

    for(alias_pair_t* p = pairs; p != NULL; p = p->outer)
    {
      if((p->a == def_a) && (p->b == def_b))
        return true;
    }

    alias_pair_t pair = {def_a, def_b, pairs};
    ast_t* a = a_alias ? typealias_unfold(sig_a) : sig_a;
    ast_t* b = b_alias ? typealias_unfold(sig_b) : sig_b;
    bool r = (a != NULL) && (b != NULL) &&
      compare_nodes(&pair, a, b, comparison);

    if((a != sig_a) && (a != NULL))
      ast_free_unattached(a);
    if((b != sig_b) && (b != NULL))
      ast_free_unattached(b);

    return r;
  }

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
      // In a guard, the members of a union or an intersection can be written
      // in any order, and nested in one of the same kind, directly or through
      // an alias.
      if(comparison == COMPARE_GUARDS)
      {
        ast_t* flat_a = ast_from(sig_a, a_id);
        ast_t* flat_b = ast_from(sig_b, a_id);
        append_guard_members(pairs, flat_a, sig_a);
        append_guard_members(pairs, flat_b, sig_b);
        bool r = compare_unordered_children(pairs, flat_a, flat_b, comparison);
        ast_free_unattached(flat_a);
        ast_free_unattached(flat_b);
        return r;
      }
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
      {
        // An inherited guard can refine a reference's capability without
        // changing its declaration or ephemerality, and two guards on one
        // parameter differ by what they test it against.
        if((comparison == COMPARE_INHERITED_SIGNATURE) ||
          (comparison == COMPARE_GUARDS))
          return ast_id(ast_childidx(sig_a, 2)) ==
            ast_id(ast_childidx(sig_b, 2));

        // Two references to one parameter. The name each was written with
        // can differ once a narrowing of it has been substituted.
        return compare_nodes(pairs, ast_childidx(sig_a, 1),
            ast_childidx(sig_b, 1), comparison) &&
          compare_nodes(pairs, ast_childidx(sig_a, 2),
            ast_childidx(sig_b, 2), comparison);
      }

      if(root_a != root_b)
      {
        // References to the two methods' own type parameters match by
        // position.
        typeparam_match_t match = typeparam_method_refs_compare(sig_a, sig_b);
        if(match != TYPEPARAM_MATCH_NEITHER_METHOD)
        {
          return (match == TYPEPARAM_MATCH_SAME) &&
            compare_nodes(pairs, ast_childidx(sig_a, 1),
              ast_childidx(sig_b, 1), comparison) &&
            compare_nodes(pairs, ast_childidx(sig_a, 2),
              ast_childidx(sig_b, 2), comparison);
        }
      }
      break;
    }

    case TK_NOMINAL:
    case TK_TYPEALIASREF:
      if(ast_data(sig_a) != ast_data(sig_b))
        return false;

      if(comparison == COMPARE_GUARDS && a_id == TK_NOMINAL)
      {
        // The resolved definition identifies the nominal type. The written
        // module qualifier is only used in diagnostics. A concrete type's
        // capability is the one its recorded changes give.
        return compare_nodes(pairs, ast_childidx(sig_a, 2),
            ast_childidx(sig_b, 2), COMPARE_GUARDS) &&
          (type_cap(sig_a) == type_cap(sig_b)) &&
          (type_eph(sig_a) == type_eph(sig_b));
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
      return false;

    a_child = ast_sibling(a_child);
    b_child = ast_sibling(b_child);
  }

  if(a_child != NULL || b_child != NULL)
    return false;

  return true;
}

static bool compare_signature_nodes(ast_t* sig_a, ast_t* sig_b,
  signature_comparison_t comparison)
{
  return compare_nodes(NULL, sig_a, sig_b, comparison);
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

      if(bare_only && ((type_eph(arg) != TK_NONE) || !cap_series_empty(arg)))
        continue;

      ast_t* target = typeparam_root((ast_t*)ast_data(arg));
      ast_set_name(ast_child(narrowed), ast_name(ast_child(target)),
        opt->strtab);
      ast_setdata(narrowed, target);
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
        // In a provided body, a narrowing of a parameter whose argument is
        // a type parameter Y becomes Y's narrowing, so its checked types say
        // "Y narrowed" rather than an intersection with Y. When one Y stands
        // for several parameters, their narrowings can't all become Y's, and
        // the intersections stay. deferred_reify replaces them unless
        // Y's type argument is a trait, an interface or an intersection.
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

      return reified;
    }
  }

  return reify(copy, type_params, type_args, opt, false);
}


// Find the method with the specified name in the given entity.
// Find only methods, ignore fields.
// Return the method with the specified name or NULL if not found.
static ast_t* find_method(ast_t* entity, const char* name)
{
  pony_assert(entity != NULL);
  pony_assert(name != NULL);

  ast_t* method = ast_get(entity, name, NULL);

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

  ast_t* existing = ast_get(entity, name, NULL);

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

  ast_t* case_clash = ast_get_case(entity, name, NULL, opt->strtab);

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
// The basis_method is the reified method in the trait to add.
// Return the newly added method or NULL on error.
static ast_t* add_method(ast_t* entity, ast_t* trait_ref, ast_t* basis_method,
  ast_t* origin, pass_opt_t* opt)
{
  pony_assert(entity != NULL);
  pony_assert(trait_ref != NULL);
  pony_assert(basis_method != NULL);

  const char* name = ast_name(ast_childidx(basis_method, 1));

  if(!check_add_method(entity, trait_ref, basis_method, name, opt))
    return NULL;

  ast_t* body = ast_childidx(basis_method, 7);
  strip_local_docs(basis_method, opt);

  ast_t* local = ast_append(ast_childidx(entity, 4), basis_method);
  bool set = ast_set(entity, name, local, SYM_DEFINED, false, opt->strtab);
  (void)set;
  pony_assert(set);
  ast_t* body_donor = (ast_t*)ast_data(basis_method);
  method_t* info = attach_method_t(local);
  info->written_in = body_donor;
  info->trait_ref = trait_ref;

  if(ast_id(body) != TK_NONE)
  {
    info->body_donor = body_donor;
    info->body_origin = origin;
  }

  if(origin != NULL)
    program_set_provided_origin(entity, local, origin);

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
    ast_t* visible = ast_get_case(scope, name, NULL, opt->strtab);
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

    visible = ast_get(ast_parent(scope), name, NULL);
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
// give its local declarations their types. Everything else in the copy already
// refers to the copy's own nodes or to definitions bound where the method was
// written.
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

// A body taken from another trait's method declares its locals in that
// method's scope. Declare them in the scope of the method that receives the
// body.
static void move_body_symbols(ast_t* from_method, ast_t* body,
  ast_t* to_method, pass_opt_t* opt)
{
  symtab_t* symtab = ast_get_symtab(from_method);
  if(symtab == NULL)
    return;

  size_t i = HASHMAP_BEGIN;
  symbol_t* sym;

  // Adding a name also adds its case-insensitive entry, which marks the
  // names it clashes with. Copying that entry itself would make the name look
  // taken, so it is left to be made again.
  while((sym = symtab_next(symtab, &i)) != NULL)
  {
    if((sym->def != NULL) && ast_is_within(sym->def, body))
      ast_set(to_method, sym->name, sym->def, sym->status, true, opt->strtab);
  }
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

// A body taken from another trait's method refers to that method's own type
// parameters. Point those references, and the narrowings of those parameters
// that its iftypes declare, at the parameters in the same position of the
// method that receives the body.
static void graft_body_typeparams(ast_t* ast, ast_t* body_typeparams,
  ast_t* sig_typeparams, pass_opt_t* opt)
{
  if((ast == NULL) || (ast_id(body_typeparams) != TK_TYPEPARAMS) ||
    (ast_id(sig_typeparams) != TK_TYPEPARAMS))
    return;

  // A reference to the body method's parameter itself, as a type or as a
  // value, or a narrowing of it. A reference to a narrowing keeps pointing at
  // the narrowing, which this repoints.
  token_id id = ast_id(ast);
  ast_t* def = (ast_t*)ast_data(ast);
  if((def != NULL) && (def != ast) &&
    ((id == TK_TYPEPARAM) ||
      (((id == TK_TYPEPARAMREF) || (id == TK_REFERENCE)) &&
        (ast_parent(def) == body_typeparams))))
  {
    ast_t* root = typeparam_root(def);
    int index = typeparam_root_index(body_typeparams, root);

    if(index >= 0)
    {
      ast_t* sig_tp = ast_childidx(sig_typeparams, (size_t)index);

      if(sig_tp != NULL)
      {
        ast_setdata(ast, sig_tp);

        if(id == TK_TYPEPARAMREF)
          ast_set_name(ast_child(ast), ast_name(ast_child(sig_tp)),
            opt->strtab);
      }
    }
  }

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
    graft_body_typeparams(child, body_typeparams, sig_typeparams, opt);

  graft_body_typeparams(ast_type(ast), body_typeparams, sig_typeparams, opt);
}

// A body taken from another method refers to that method's parameters, which
// are freed with it. Point those references at the parameters in the same
// position of the method that receives the body.
static void graft_body_params(ast_t* ast, ast_t* body_params,
  ast_t* sig_params)
{
  if((ast == NULL) || (ast_id(body_params) != TK_PARAMS) ||
    (ast_id(sig_params) != TK_PARAMS))
    return;

  token_id id = ast_id(ast);
  if((id == TK_PARAMREF) || (id == TK_REFERENCE))
  {
    ast_t* def = (ast_t*)ast_data(ast);

    if((def != NULL) && (ast_parent(def) == body_params))
    {
      ast_t* sig_param = ast_childidx(sig_params, ast_index(def));

      if(sig_param != NULL)
        ast_setdata(ast, sig_param);
    }
  }

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
    graft_body_params(child, body_params, sig_params);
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
  ast_t* trait_ref, ast_t* origin, pass_opt_t* opt)
{
  ast_t* donor = (ast_t*)ast_data(method);
  method_t* info = attach_method_t(method);
  info->written_in = donor;
  info->trait_ref = trait_ref;

  if(ast_id(ast_childidx(method, 7)) != TK_NONE)
  {
    info->body_donor = donor;
    info->body_origin = origin;
  }

  if(origin != NULL)
    program_set_provided_origin(entity, method, origin);

  strip_local_docs(method, opt);
  rescope_copied_method(&method, entity, opt);
}

static bool method_is_true_spec(ast_t* method, pass_opt_t* opt)
{
  ast_t* g = ast_childidx(method, 5);
  return (g != NULL) && (ast_id(g) != TK_NONE) &&
    (guard_eval(g, method, opt) == IFTYPE_TRUE);
}

static ast_t* find_group_true_spec(ast_t* group, pass_opt_t* opt)
{
  if((group == NULL) || (ast_id(group) != TK_METHODGROUP))
    return NULL;

  ast_t* last = ast_childlast(group);

  if((last != NULL) && (last != ast_child(group)) &&
    method_is_true_spec(last, opt))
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
      method_is_true_spec(last, opt) && !method_is_true_spec(spec, opt))
    {
      ast_swap(last, spec);
      ast_add_sibling(spec, last);
      return;
    }
  }

  ast_append(group, spec);
}

static ast_t* find_matching_spec(ast_t* first_spec, size_t limit,
  ast_t* method, bool use_semantic_guard_match, bool* out_indet,
  pass_opt_t* opt)
{
  *out_indet = false;
  ast_t* m_guard = ast_childidx(method, 5);
  bool method_is_true = use_semantic_guard_match &&
    method_is_true_spec(method, opt);
  ast_t* matched = NULL;
  size_t seen = 0;

  for(ast_t* s = first_spec; (s != NULL) && (seen < limit);
    s = ast_sibling(s), seen++)
  {
    if(use_semantic_guard_match)
    {
      if(method_is_true && method_is_true_spec(s, opt))
      {
        if(matched == NULL)
          matched = s;

        continue;
      }

      guard_rel_t rel = guard_matches_3val(ast_childidx(s, 5), s,
        ast_childidx(s, 2), m_guard, method, ast_childidx(method, 2), opt);

      if(rel == GUARD_REL_INDETERMINATE)
      {
        *out_indet = true;
        return NULL;
      }

      if((rel == GUARD_REL_YES) && (matched == NULL))
        matched = s;
    } else if(compare_signature_nodes(ast_childidx(s, 5), m_guard,
      COMPARE_GUARDS)) {
      if(matched == NULL)
        matched = s;
    }
  }

  return matched;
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

// Two traits can provide one method with constraints that are equal only once
// the traits' type arguments are substituted. A type parameter of the merged
// method is constructable if the type parameter in either trait is, because the
// merged method can take its body from either.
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


// The provided method must already be reified.
static bool merge_inherited_method(ast_t* entity, ast_t* existing_method,
  ast_t* method, ast_t* trait_ref, ast_t* origin,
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

  bool same_signature = compare_signature_nodes(existing_method, method,
    COMPARE_INHERITED_SIGNATURE);
  const char* annotation = unmatched_annotation(existing_method, method);

  if(annotation == NULL)
    annotation = unmatched_annotation(method, existing_method);

  if(!same_signature || (annotation != NULL))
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

    ast_error(opt->check.errors, trait_ref,
      "clashing definitions for method '%s' provided, local disambiguation "
      "required",
      method_name);

    if(!same_signature)
    {
      ast_error_continue(opt->check.errors, trait_ref,
        "provided here, type: %s",
        ast_print_type(method, opt->strtab));
      ast_error_continue(opt->check.errors, info->trait_ref,
        "and here, type: %s",
        ast_print_type(existing_method, opt->strtab));
    } else {
      ast_error_continue(opt->check.errors, trait_ref, "provided here");
      ast_error_continue(opt->check.errors, info->trait_ref,
        "and here, where the '%s' annotation is different", annotation);
    }

    info->failed = true;
    return false;
  }

  merge_written_constraints(ast_childidx(existing_method, 2), t_params);

  // Resolve bodies, if any.
  ast_t* existing_body = ast_childidx(existing_method, 7);

  bool same_body_source =
    (info->body_donor == (ast_t*)ast_data(method)) &&
    ((info->body_origin == NULL) || (origin == NULL) ||
      (info->body_origin == origin));

  bool multiple_bodies =
    (info->body_donor != NULL) &&
    (ast_id(method_body) != TK_NONE) &&
    !same_body_source;

  // The guards before this specialization cover it, so its body isn't a second
  // candidate.
  if((multiple_bodies || ast_checkflag(method, AST_FLAG_AMBIGUOUS)) &&
    ast_checkflag(method, AST_FLAG_COVERED_SHARED) &&
    !ast_checkflag(existing_method, AST_FLAG_COVERED_SHARED))
    return true;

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
    info->body_origin = NULL;
    program_remove_provided_origin(entity, existing_method);
    return true;
  }

  // No new body to resolve.
  if((ast_id(method_body) == TK_NONE) || same_body_source)
    return true;

  // Trait provides default body. Use it and patch up symbol tables.
  pony_assert(ast_id(existing_body) == TK_NONE);
  // Take the body out of the provided method instead of copying it, so the
  // symbols that refer to its nodes stay valid.
  move_body_symbols(method, method_body, existing_method, opt);
  ast_swap(method_body, ast_from(method_body, TK_NONE));
  ast_replace(&existing_body, method_body);
  graft_body_typeparams(existing_body, ast_childidx(method, 2),
    ast_childidx(existing_method, 2), opt);
  graft_body_params(existing_body, ast_childidx(method, 3),
    ast_childidx(existing_method, 3));

  rescope_copied_method(&existing_method, entity, opt);

  info->body_donor = (ast_t*)ast_data(method);
  info->body_origin = origin;
  info->trait_ref = trait_ref;

  if(origin != NULL)
    program_set_provided_origin(entity, existing_method, origin);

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

    if(true_spec != NULL)
      return true_spec;
  }

  return ex_default;
}

static bool add_method_from_trait(ast_t* entity, ast_t* method,
  ast_t* trait_ref, ast_t* origin, bool use_semantic_guard_match,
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
    ast_t* origins[1] = { origin };
    bool ok = add_methodgroup_from_trait(entity, group, trait_ref, origins, 1,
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

    return merge_inherited_method(entity, existing, method, trait_ref, origin,
      use_semantic_guard_match, opt);
  }

  ast_t* local = add_method(entity, trait_ref, method, origin, opt);

  if(local == NULL)
    return false;

  rescope_copied_method(&local, entity, opt);
  return true;
}


static bool add_methodgroup_from_trait(ast_t* entity, ast_t* group,
  ast_t* trait_ref, ast_t** origins, size_t origin_count,
  bool use_semantic_guard_match, pass_opt_t* opt)
{
  pony_assert(ast_id(group) == TK_METHODGROUP);

  ast_t* default_method = ast_child(group);
  pony_assert(default_method != NULL);

  const char* method_name = ast_name(ast_childidx(default_method, 1));
  ast_t* existing = find_method(entity, method_name);

  if((existing != NULL) && (ast_id(existing) == TK_METHODGROUP))
  {
    if(is_local_methodgroup(existing))
      return true;

    ast_t* default_origin = (origin_count > 0) ? origins[0] : NULL;
    ast_t* merge_target = group_merge_target(existing, default_method,
      use_semantic_guard_match, opt);

    if(!merge_inherited_method(entity, merge_target, default_method,
      trait_ref, default_origin, use_semantic_guard_match, opt))
      return false;

    // Limit matching to specializations present before this trait's commit so
    // two specializations from the same trait do not merge into each other.
    size_t existing_spec_count = ast_childcount(existing) - 1;
    size_t idx = 1;
    ast_t* m = ast_sibling(default_method);

    while(m != NULL)
    {
      ast_t* next = ast_sibling(m);
      ast_t* m_origin = (idx < origin_count) ? origins[idx] : NULL;
      bool indet = false;
      ast_t* match = find_matching_spec(ast_sibling(ast_child(existing)),
        existing_spec_count, m, use_semantic_guard_match, &indet, opt);

      if(indet)
      {
        ast_error(opt->check.errors, ast_childidx(m, 5),
          "cannot decide iftype specialization guard for inherited method '%s'",
          method_name);
        return false;
      }

      if(match != NULL)
      {
        if(!merge_inherited_method(entity, match, m, trait_ref, m_origin,
          use_semantic_guard_match, opt))
          return false;
      } else {
        ast_t* ph = ast_from(m, TK_NONE);
        ast_swap(m, ph);
        ast_remove(ph);
        append_spec_to_methodgroup(existing, m, use_semantic_guard_match, opt);
        attach_inherited_method_meta(entity, m, trait_ref, m_origin, opt);
      }

      m = next;
      idx++;
    }

    return true;
  }

  size_t match_idx = (size_t)-1;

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
  else
  {
    ast_t* guard = ast_childidx(existing, 5);
    ast_t* match = NULL;

    if(ast_id(guard) == TK_NONE)
    {
      match = default_method;
      match_idx = 0;
    }

    if(match != NULL)
    {
      ast_t* m_origin = (match_idx < origin_count) ? origins[match_idx] : NULL;

      if(!merge_inherited_method(entity, existing, match, trait_ref, m_origin,
        use_semantic_guard_match, opt))
        return false;
    } else if(!check_behaviour_allowed(entity, trait_ref, default_method,
      method_name, opt)) {
      return false;
    }

    ast_swap(existing, group);
    symtab_replace(ast_get_symtab(entity), method_name, group, opt->strtab);

    if(match != NULL)
    {
      ast_swap(match, existing);
      ast_free_unattached(match);
    }
    else
    {
      ast_add_sibling(default_method, existing);
    }
  }

  size_t idx = 0;

  for(ast_t* m = ast_child(group); m != NULL; m = ast_sibling(m))
  {
    if(m == existing)
    {
      if(match_idx == idx)
        idx++;

      continue;
    }

    ast_t* m_origin = (idx < origin_count) ? origins[idx] : NULL;
    attach_inherited_method_meta(entity, m, trait_ref, m_origin, opt);
    idx++;
  }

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

typedef struct literal_names_t
{
  const char** names;
  size_t count;
  size_t size;
  struct literal_names_t* outer;
} literal_names_t;

static void add_literal_name(literal_names_t* scope, const char* name)
{
  if(scope->count == scope->size)
  {
    size_t size = (scope->size == 0) ? 8 : scope->size * 2;
    const char** names = (const char**)ponyint_pool_alloc_size(
      size * sizeof(const char*));

    if(scope->count > 0)
    {
      memcpy(names, scope->names, scope->count * sizeof(const char*));
      ponyint_pool_free_size(scope->size * sizeof(const char*), scope->names);
    }

    scope->names = names;
    scope->size = size;
  }

  scope->names[scope->count++] = name;
}

// The names declared anywhere in the text of an object literal or lambda.
static void collect_literal_names(ast_t* ast, literal_names_t* scope)
{
  switch(ast_id(ast))
  {
    case TK_LET:
    case TK_VAR:
    case TK_PARAM:
    case TK_FVAR:
    case TK_FLET:
    case TK_EMBED:
    case TK_TYPEPARAM:
    case TK_MATCH_CAPTURE:
    case TK_LAMBDACAPTURE:
      if(ast_id(ast_child(ast)) == TK_ID)
        add_literal_name(scope, ast_name(ast_child(ast)));
      break;

    case TK_FUN:
    case TK_BE:
    case TK_NEW:
      if(ast_id(ast_childidx(ast, 1)) == TK_ID)
        add_literal_name(scope, ast_name(ast_childidx(ast, 1)));
      break;

    default: {}
  }

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
    collect_literal_names(child, scope);
}

static bool is_literal_name(literal_names_t* scope, const char* name)
{
  for(; scope != NULL; scope = scope->outer)
  {
    for(size_t i = 0; i < scope->count; i++)
    {
      if(scope->names[i] == name)
        return true;
    }
  }

  return false;
}

static void bind_written_names_in(ast_t** astp, literal_names_t* literal,
  pass_opt_t* opt);

// Whether `type` names, anywhere in it, a type whose name is in `literal`.
static bool names_literal_name(ast_t* type, literal_names_t* literal)
{
  if((ast_id(type) == TK_NOMINAL) && (ast_id(ast_child(type)) == TK_NONE) &&
    is_literal_name(literal, ast_name(ast_childidx(type, 1))))
    return true;

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
  {
    if(names_literal_name(c, literal))
      return true;
  }

  return false;
}

// Whether every type named in an iftype's subject is a nominal declared
// outside the literal.
static bool written_iftype_subject(ast_t* subject, literal_names_t* literal)
{
  if(ast_id(subject) == TK_TUPLETYPE)
  {
    for(ast_t* p = ast_child(subject); p != NULL; p = ast_sibling(p))
    {
      if(!written_iftype_subject(p, literal))
        return false;
    }

    return true;
  }

  return (ast_id(subject) == TK_NOMINAL) &&
    (ast_id(ast_child(subject)) == TK_NONE) &&
    !is_literal_name(literal, ast_name(ast_childidx(subject, 1)));
}

// Adds to `scope` the name of each type written in `cond`, an iftype's
// subject or a method's guard.
static void add_subject_names(ast_t* cond, literal_names_t* scope)
{
  switch(ast_id(cond))
  {
    case TK_NOMINAL:
      if(ast_id(ast_child(cond)) == TK_NONE)
        add_literal_name(scope, ast_name(ast_childidx(cond, 1)));
      return;

    case TK_IFTYPEGUARD:
      add_subject_names(ast_child(cond), scope);
      return;

    case TK_TUPLETYPE:
    case TK_IFTYPEGUARD_AND:
    case TK_IFTYPEGUARD_OR:
      for(ast_t* c = ast_child(cond); c != NULL; c = ast_sibling(c))
        add_subject_names(c, scope);
      return;

    default: {}
  }
}

static void bind_written_children(ast_t* ast, literal_names_t* literal,
  pass_opt_t* opt);

// Binds the names in `ast`, an iftype or a method in a literal's text, except
// the names of the types that its subject or guard `cond` narrows.
static void bind_written_names_under_subject(ast_t* ast, ast_t* cond,
  literal_names_t* literal, pass_opt_t* opt)
{
  literal_names_t narrowed = {NULL, 0, 0, literal};
  add_subject_names(cond, &narrowed);
  bind_written_children(ast, &narrowed, opt);

  if(narrowed.size > 0)
    ponyint_pool_free_size(narrowed.size * sizeof(const char*),
      narrowed.names);
}

static void bind_written_children(ast_t* ast, literal_names_t* literal,
  pass_opt_t* opt)
{
  ast_t* child = ast_child(ast);

  while(child != NULL)
  {
    ast_t* next = ast_sibling(child);
    bind_written_names_in(&child, literal, opt);
    child = next;
  }
}

static void bind_written_names_in(ast_t** astp, literal_names_t* literal,
  pass_opt_t* opt)
{
  ast_t* ast = *astp;

  switch(ast_id(ast))
  {
    case TK_OBJECT:
    case TK_LAMBDA:
    case TK_BARELAMBDA:
    {
      literal_names_t inner = {NULL, 0, 0, literal};
      collect_literal_names(ast, &inner);
      bind_written_children(ast, &inner, opt);

      if(inner.size > 0)
        ponyint_pool_free_size(inner.size * sizeof(const char*), inner.names);
      return;
    }

    case TK_REFERENCE:
    {
      const char* name = ast_name(ast_child(ast));

      if((ast_data(ast) == NULL) && !is_name_dontcare(name) &&
        !is_literal_name(literal, name))
      {
        ast_t* def = ast_get(ast, name, NULL);

        if((def != NULL) && is_written_binding(def))
          ast_setdata(ast, def);
      }
      return;
    }

    case TK_IFTYPE:
    {
      // An iftype in literal text narrows a type parameter of the enclosing
      // method or type. Narrow it here, where it is written, so the names in
      // the iftype resolve to the narrowing before the method is copied.
      if((literal != NULL) &&
        (ast_id(ast_childidx(ast, 3)) == TK_NONE) &&
        written_iftype_subject(ast_child(ast), literal))
      {
        // A condition that can't be narrowed is left as written, names and
        // all: the scope pass narrows it again when the literal's class is
        // made, and reports the error there, once for each class.
        errors_t* errors = opt->check.errors;
        opt->check.errors = errors_alloc();
        bool narrowed = scope_written_iftype(opt, ast);
        errors_free(opt->check.errors);
        opt->check.errors = errors;

        if(!narrowed)
          return;
      }

      // The scope pass narrows an iftype not narrowed above when the
      // literal's class is made, and finds its type parameters by the names
      // written in its subject. Leave those names as written everywhere in
      // the iftype, as the literal's own names are, so the subject, the
      // supertype and the body all name the narrowing.
      if((literal != NULL) && (ast_id(ast_childidx(ast, 3)) == TK_NONE))
      {
        bind_written_names_under_subject(ast, ast_child(ast), literal, opt);
        return;
      }
      break;
    }

    case TK_FUN:
    case TK_BE:
    case TK_NEW:
    {
      // The scope pass narrows a guard's type parameters for the whole
      // method when the literal's class is made, and finds them by name.
      // Leave those names as written everywhere in the method.
      ast_t* guard = ast_childidx(ast, 5);

      if((literal != NULL) && (ast_id(guard) != TK_NONE))
      {
        bind_written_names_under_subject(ast, guard, literal, opt);
        return;
      }
      break;
    }

    case TK_NOMINAL:
    {
      // The names pass resolved the types written outside object literals and
      // lambdas. Resolve those inside them here, where they are written; the
      // names pass runs on a literal's methods, and on an actor literal's
      // field initialisers, only when the literal is expanded, in whatever
      // type they were copied into. It runs on a non-actor literal's field
      // initialisers when the refer pass reaches the literal. A name
      // declared in the literal itself, or narrowed by an iftype or guard in
      // it, is left for that pass, and so is a nominal whose type arguments
      // name one, because the names pass resolves a nominal's type arguments
      // with it.
      //
      // A name that doesn't resolve, or names a type its writer can't use,
      // is left as written, so the names pass reports it where it reports
      // the same error outside a literal.
      if((literal != NULL) && (ast_data(ast) == NULL) &&
        !is_literal_name(literal, ast_name(ast_childidx(ast, 1))) &&
        !names_literal_name(ast_childidx(ast, 2), literal))
      {
        ast_t* written = ast_dup(ast);
        errors_t* errors = opt->check.errors;
        opt->check.errors = errors_alloc();
        bool ok = names_nominal(opt, ast, astp, false);
        errors_free(opt->check.errors);
        opt->check.errors = errors;

        if(ok)
          ast_free(written);
        else
          ast_replace(astp, written);

        ast = *astp;
      }

      // The names pass resolves a nominal's type arguments with it.
      if(ast_id(ast) != TK_NOMINAL || ast_data(ast) != NULL)
        return;
      break;
    }

    default: {}
  }

  bind_written_children(ast, literal, opt);
}

// Bind the names in a trait's or interface's own methods that mean a type, a
// type alias, a package or a type parameter to the definition they have where
// the method is written. Copies of the method keep these bindings, so a name
// in a provided method's signature, default arguments included, means the
// same thing in every type that provides it, whatever that type's own file
// and package declare.
static void bind_written_names(ast_t* entity, pass_opt_t* opt)
{
  ast_t* members = ast_childidx(entity, 4);

  for(ast_t* p = ast_child(members); p != NULL; p = ast_sibling(p))
  {
    if(is_method(p) || (ast_id(p) == TK_METHODGROUP))
      bind_written_children(p, NULL, opt);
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
        ast_t* stack_origins[16];
        ast_t** origins = (count <= 16) ? stack_origins :
          (ast_t**)ponyint_pool_alloc_size(count * sizeof(ast_t*));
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

          ast_t* origin = program_provided_origin(trait, method);
          origins[idx++] = (origin != NULL) ? origin : method;
          ast_append(reified_group, reified);
        }

        if(group_ok)
        {
          if(!add_methodgroup_from_trait(entity, reified_group, trait_ref,
            origins, idx, false, opt))
            r = false;
        }
        else
        {
          r = false;
        }

        if(origins != stack_origins)
          ponyint_pool_free_size(count * sizeof(ast_t*), origins);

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
          ast_t* origin = program_provided_origin(trait, member);

          if(origin == NULL)
            origin = member;

          if(!add_method_from_trait(entity, reified, trait_ref, origin, false,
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

      sym_status_t member_status;
      ast_t* member = symtab_find(entity_symtab, sym->name, &member_status);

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
    method_t* info = (method_t*)ast_data(p);
    pony_assert(info != NULL);

    if(!info->failed)
    {
      const char* name = ast_name(ast_childidx(p, 1));

      if(ast_checkflag(p, AST_FLAG_AMBIGUOUS))
      {
        ast_error(opt->check.errors, entity, "multiple possible bodies for "
          "method %s, local disambiguation required", name);
        r = false;
      }
      else if(info->body_donor == NULL)
      {
        pony_assert(info->trait_ref != NULL);
        ast_error(opt->check.errors, info->trait_ref,
          "no body found for method '%s'", name);
        r = false;
      }
    }
  }
  else if(ast_id(p) == TK_METHODGROUP)
  {
    if(defer_guarded && !is_local_methodgroup(p))
      return true;

    for(ast_t* m = ast_child(p); m != NULL; m = ast_sibling(m))
    {
      if(!defer_guarded && can_lack_body(m))
        continue;

      method_t* info = (method_t*)ast_data(m);
      pony_assert(info != NULL);

      if(!info->failed)
      {
        const char* name = ast_name(ast_childidx(m, 1));

        if(ast_checkflag(m, AST_FLAG_AMBIGUOUS))
        {
          ast_error(opt->check.errors, entity,
            "multiple possible bodies for "
            "method %s, local disambiguation required", name);
          r = false;
        }
        else if(info->body_donor == NULL)
        {
          pony_assert(info->trait_ref != NULL);
          ast_error(opt->check.errors, info->trait_ref,
            "no body found for method '%s'", name);
          r = false;
        }
      }
    }
  }

  return r;
}

// Check that the given entity, if concrete, has bodies for all methods.
static bool check_concrete_bodies(ast_t* entity, pass_opt_t* opt)
{
  pony_assert(entity != NULL);

  token_id variety = ast_id(entity);
  if((variety != TK_PRIMITIVE) && (variety != TK_STRUCT) &&
    (variety != TK_CLASS) && (variety != TK_ACTOR))
    return true;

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

// How to tell which method of a trait corresponds to a provided method with a
// recorded origin. The origin always has to be the same.
typedef enum
{
  // The guards also have to match.
  MATCH_GUARD,

  // The guards can differ. Two guards of one method can differ after
  // simplification, so this finds the methods that MATCH_GUARD misses. If a
  // trait has several methods with the same origin, it can find the wrong one,
  // so use it only when MATCH_GUARD finds none.
  MATCH_ORIGIN
} match_by_t;

// Where `entity` takes a provided method from.
typedef struct body_source_t
{
  // The trait's types and provides entries, as carried_types gives them.
  astlist_t* types;
  astlist_t* entries;

  // The trait's method, or NULL if there is none.
  ast_t* member;

  // Whether `entity` takes only the signature of `member`.
  bool signature_only;

  // How the last lookup matched, also when it found no member.
  match_by_t by;
} body_source_t;

static body_source_t find_source(ast_t* entity, ast_t* method, pass_opt_t* opt);
static void free_source(body_source_t* source);

// The provides entry of `entity` through which it takes `method` as written in
// a trait or interface.
static ast_t* provided_through(ast_t* entity, ast_t* method, pass_opt_t* opt)
{
  body_source_t source = find_source(entity, method, opt);
  ast_t* at = (source.entries != NULL) ?
    astlist_data(source.entries) : ast_child(ast_childidx(entity, 3));
  free_source(&source);
  return at;
}

ast_t* method_entity(ast_t* method)
{
  ast_t* members = ast_parent(method);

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
static ast_t* reify_from_trait_impl(ast_t* ast, ast_t* trait_ref, bool closed,
  pass_opt_t* opt)
{
  ast_t* trait = (ast_t*)ast_data(trait_ref);
  ast_t* typeparams = ast_childidx(trait, 1);
  ast_t* typeargs = ast_childidx(trait_ref, 2);

  if(!reify_defaults(typeparams, typeargs, true, opt))
    return NULL;

  if(closed)
    return reify(ast_dup_closed(ast), typeparams, typeargs, opt, false);

  return reify(ast, typeparams, typeargs, opt, true);
}

static ast_t* reify_from_trait(ast_t* ast, ast_t* trait_ref, pass_opt_t* opt)
{
  return reify_from_trait_impl(ast, trait_ref, false, opt);
}

static bool trait_ref_retains_method(ast_t* trait_ref, ast_t* trait,
  ast_t* method, ast_t* target_origin, match_by_t by, pass_opt_t* opt);
static bool trait_refs_give_same_guard(ast_t* a, ast_t* b, ast_t* trait,
  ast_t* origin, pass_opt_t* opt);

// Whether to look for the source of `method` with MATCH_ORIGIN when MATCH_GUARD
// finds none. Only a concrete type needs the body. A trait or interface keeps
// the signature it has.
static bool can_match_origin(ast_t* entity, ast_t* trait, ast_t* method)
{
  return is_concrete_entity(entity) && (trait != NULL) &&
    (program_provided_origin(trait, method) != NULL);
}

// Whether `m` on `ref`'s trait simplifies under `ref`'s type arguments to a
// guard matching `method`'s guard (including promotion to TK_NONE).
static bool guard_matches_method(ast_t* ref, ast_t* m, ast_t* method,
  pass_opt_t* opt)
{
  ast_t* m_guard = ast_childidx(m, 5);
  ast_t* method_guard = ast_childidx(method, 5);

  if(ast_id(m_guard) == TK_NONE)
    return (ast_id(method_guard) == TK_NONE) ||
      method_is_true_spec(method, opt);

  ast_t* r_guard = reify_from_trait(m_guard, ref, opt);

  if(r_guard == NULL)
    return false;

  subtype_temp_typeparam_enter();
  iftype_eval_t ev = IFTYPE_UNDECIDED;
  ast_t* simp = guard_simplify_copy(r_guard, m, ast_childidx(m, 2),
    ast_childidx(method, 2), &ev, opt);
  ast_free_unattached(r_guard);

  bool same = false;

  if(ast_id(method_guard) == TK_NONE)
  {
    same = (ev == IFTYPE_TRUE);
  }
  else if(ev == IFTYPE_TRUE)
  {
    same = (guard_eval(method_guard, method, opt) == IFTYPE_TRUE);
  }
  else if((ev == IFTYPE_UNDECIDED) && (simp != NULL))
  {
    ast_t* dst_tps = (ast_childcount(ast_childidx(m, 2)) ==
      ast_childcount(ast_childidx(method, 2))) ?
      ast_childidx(method, 2) : ast_childidx(m, 2);
    guard_rel_t rel = guard_matches_3val(simp, method, dst_tps, method_guard,
      method, ast_childidx(method, 2), opt);
    same = (rel == GUARD_REL_YES);
  }

  subtype_temp_typeparam_leave();
  ast_free_unattached(simp);
  return same;
}

// The method of the trait or interface `ref` names that corresponds to
// `method`: when `method` has a transitive provided_origin, matches by
// provided_origin and by guard as `by` says (NULL if none); otherwise returns a
// non-methodgroup member directly, or matches a TK_METHODGROUP child by guard
// (NULL if none).
static ast_t* matching_member(ast_t* ref, ast_t* method, match_by_t by,
  pass_opt_t* opt)
{
  ast_t* trait = (ast_t*)ast_data(ref);
  ast_t* member = find_method(trait, ast_name(ast_childidx(method, 1)));

  if(member == NULL)
    return NULL;

  ast_t* target_origin = program_provided_origin(trait, method);

  if(target_origin != NULL)
  {
    if(ast_id(member) == TK_METHODGROUP)
    {
      for(ast_t* m = ast_child(member); m != NULL; m = ast_sibling(m))
      {
        if(((m == target_origin) ||
            (program_provided_origin(trait, m) == target_origin)) &&
          ((by == MATCH_ORIGIN) || guard_matches_method(ref, m, method, opt)))
          return m;
      }

      return NULL;
    }

    if(((member == target_origin) ||
        (program_provided_origin(trait, member) == target_origin)) &&
      ((by == MATCH_ORIGIN) || guard_matches_method(ref, member, method, opt)))
      return member;

    return NULL;
  }

  if(ast_id(member) != TK_METHODGROUP)
    return member;

  // The provider's guards are written with the provider's type arguments,
  // so compare each specialization's guard reified with them. When `method`
  // carries a guard, check guarded specializations before falling back to
  // child 0 so an unguarded default never shadows a matching trailing
  // IFTYPE_TRUE specialization.
  ast_t* first = ast_child(member);

  if(ast_id(ast_childidx(method, 5)) != TK_NONE)
  {
    for(ast_t* m = ast_sibling(first); m != NULL; m = ast_sibling(m))
    {
      if(guard_matches_method(ref, m, method, opt))
        return m;
    }

    if((first != NULL) && guard_matches_method(ref, first, method, opt))
      return first;

    return NULL;
  }

  for(ast_t* m = first; m != NULL; m = ast_sibling(m))
  {
    if(guard_matches_method(ref, m, method, opt))
      return m;
  }

  return NULL;
}

// The method of `trait_ref`'s trait that `method`, a provided method, is
// taken from: the corresponding member, written in the same type as `method`.
// That member can be abstract.
static ast_t* provided_member(ast_t* trait_ref, ast_t* method,
  match_by_t by, pass_opt_t* opt)
{
  ast_t* member = matching_member(trait_ref, method, by, opt);

  if((member == NULL) || (ast_data(member) != ast_data(method)))
    return NULL;

  return member;
}

// The member provided_member finds, when it has a body.
static ast_t* provided_body_member(ast_t* trait_ref, ast_t* method,
  match_by_t by, pass_opt_t* opt)
{
  ast_t* member = provided_member(trait_ref, method, by, opt);

  if((member == NULL) || (ast_id(ast_childidx(member, 7)) == TK_NONE))
    return NULL;

  return member;
}

// Whether two provided types of one trait have different type arguments.
static bool typeargs_differ(ast_t* a, ast_t* b, pass_opt_t* opt)
{
  ast_t* a_arg = ast_child(ast_childidx(a, 2));
  ast_t* b_arg = ast_child(ast_childidx(b, 2));

  while((a_arg != NULL) && (b_arg != NULL))
  {
    if(!is_eqtype(a_arg, b_arg, NULL, opt))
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

// Whether the trait or interface `ref` names takes its method corresponding
// to `method` from `trait`, or has no such method: a path through it carries
// `method` as written in `trait` on. One that declares the method itself
// stops it there.
static bool carries_method_of(ast_t* ref, ast_t* trait, ast_t* method,
  match_by_t by, pass_opt_t* opt)
{
  ast_t* member = matching_member(ref, method, by, opt);

  if(program_provided_origin(trait, method) != NULL)
    return (member != NULL) && (ast_data(member) == trait);

  return (member == NULL) || (ast_data(member) == trait);
}

// Add to `found` each type `trait` has as a provided type of `type`, with type
// arguments composed down the provides lists, once per set of type arguments,
// along the paths that carry `method` as written in `trait` to `type`. For each
// type added, `entry` is added to `entries`. `seen` holds the traits already
// walked, with their arguments, so a trait reached along several paths is
// walked once.
static void collect_carried(ast_t* type, ast_t* entry, ast_t* trait,
  ast_t* method, match_by_t by, astlist_t** found, astlist_t** entries,
  astlist_t** seen, pass_opt_t* opt)
{
  ast_t* def = (ast_t*)ast_data(type);

  if(def == NULL)
    return;

  if(def == trait)
  {
    ast_t* target_origin = program_provided_origin(trait, method);
    const char* name = ast_name(ast_childidx(method, 1));

    if((target_origin != NULL) && (by == MATCH_GUARD))
    {
      ast_t* member = find_method(trait, name);

      if((member != NULL) && (ast_id(member) == TK_METHODGROUP))
      {
        if(!trait_ref_retains_method(type, trait, method, target_origin,
          MATCH_GUARD, opt))
          return;
      }
    }

    if(!holds_same_type(*found, type, opt))
    {
      *found = astlist_append(*found, ast_dup(type));
      *entries = astlist_append(*entries, entry);
    }

    return;
  }

  if(((ast_id(def) != TK_TRAIT) && (ast_id(def) != TK_INTERFACE)) ||
    !carries_method_of(type, trait, method, by, opt) ||
    holds_same_type(*seen, type, opt))
    return;

  *seen = astlist_push(*seen, ast_dup(type));

  for(ast_t* child = ast_child(ast_childidx(def, 3)); child != NULL;
    child = ast_sibling(child))
  {
    ast_t* composed = reify(child, ast_childidx(def, 1), ast_childidx(type, 2),
      opt, true);
    collect_carried(composed, entry, trait, method, by, found, entries, seen,
      opt);

    if(composed != child)
      ast_free_unattached(composed);
  }
}

static void free_types(astlist_t* list)
{
  for(astlist_t* p = list; p != NULL; p = astlist_next(p))
    ast_free_unattached(astlist_data(p));

  astlist_free(list);
}

// Keep the types in `types`, and their entries in `entries`, for which `keep`
// is true. If it's true for none, keep them all and return false.
static bool keep_types(astlist_t** types, astlist_t** entries, const bool* keep)
{
  astlist_t* kept = NULL;
  astlist_t* kept_entries = NULL;
  astlist_t* e = *entries;
  size_t i = 0;

  for(astlist_t* t = *types; t != NULL; t = astlist_next(t))
  {
    if(keep[i++])
    {
      kept = astlist_append(kept, ast_dup(astlist_data(t)));
      kept_entries = astlist_append(kept_entries, astlist_data(e));
    }

    e = astlist_next(e);
  }

  if(kept == NULL)
    return false;

  free_types(*types);
  astlist_free(*entries);
  *types = kept;
  *entries = kept_entries;
  return true;
}

// Keep only the types in `types`, and their entries in `entries`, whose type
// arguments give `trait`'s method the guard that `method` has. If there are
// none, keep those whose type arguments don't remove `trait`'s method. If that
// finds none either, the lists stay as they are.
//
// If no guard matches, `method` can be from any of the types that are left. In
// a trait or interface, it's under two sets of type arguments only if two of
// them give it the same guard, so keep those that do, or else one type. In a
// concrete type, keep them all: nothing shows which one has the right body, so
// the caller reports an error.
static void prefer_matching_types(ast_t* entity, ast_t* trait, ast_t* method,
  astlist_t** types, astlist_t** entries, pass_opt_t* opt)
{
  ast_t* origin = program_provided_origin(trait, method);
  size_t size = astlist_length(*types) * sizeof(bool);
  bool* keep = (bool*)ponyint_pool_alloc_size(size);

  for(match_by_t by = MATCH_GUARD; by <= MATCH_ORIGIN;
    by = (match_by_t)(by + 1))
  {
    size_t i = 0;

    for(astlist_t* t = *types; t != NULL; t = astlist_next(t))
      keep[i++] = trait_ref_retains_method(astlist_data(t), trait, method,
        origin, by, opt);

    if(keep_types(types, entries, keep))
      break;
  }

  if(!is_concrete_entity(entity))
  {
    bool same = false;

    for(astlist_t* a = *types; !same && (a != NULL); a = astlist_next(a))
    {
      size_t i = 0;

      for(astlist_t* b = *types; b != NULL; b = astlist_next(b))
      {
        keep[i] = (a == b) || trait_refs_give_same_guard(astlist_data(a),
          astlist_data(b), trait, origin, opt);
        same = same || (keep[i] && (a != b));
        i++;
      }
    }

    keep_types(types, entries, keep);
  }

  ponyint_pool_free_size(size, keep);
}

// The distinct types `trait` has as a provided type of `entity`, along the
// paths that carry `method` as written in `trait` to `entity`, in provides
// order. These are the sets of type arguments under which `entity` takes
// that method. With MATCH_ORIGIN, prefer_matching_types picks from them if
// there are several, and one that doesn't give `entity` the method can remain.
// When `entries` isn't NULL, it gets the entry of `entity`'s provides list each
// type was first found through, in the same order. The caller frees the types
// with free_types and the entries with astlist_free.
static astlist_t* carried_types(ast_t* entity, ast_t* trait, ast_t* method,
  match_by_t by, astlist_t** entries, pass_opt_t* opt)
{
  astlist_t* found = NULL;
  astlist_t* found_entries = NULL;
  astlist_t* seen = NULL;

  for(ast_t* ref = ast_child(ast_childidx(entity, 3)); ref != NULL;
    ref = ast_sibling(ref))
    collect_carried(ref, ref, trait, method, by, &found, &found_entries, &seen,
      opt);

  free_types(seen);

  if((by == MATCH_ORIGIN) && (astlist_length(found) > 1))
    prefer_matching_types(entity, trait, method, &found, &found_entries, opt);

  if(entries != NULL)
    *entries = found_entries;
  else
    astlist_free(found_entries);

  return found;
}

// A type, and the method that its provides list gives it under two sets of type
// arguments of the trait that wrote the method.
typedef struct two_sets_t
{
  ast_t* provider;
  ast_t* method;
} two_sets_t;

// Find where `method`, which `entity` takes from `trait`, is under two sets of
// type arguments: in a trait or interface that `entity` provides, directly or
// not, or else in `entity`. Returns false if it isn't. `seen` has the methods
// already searched.
//
// A trait's own terms decide, not the type arguments it is provided with. Those
// can make its two sets the same, but the method is still ambiguous in it. They
// can also decide the method's guard, so search with the trait's own method.
// They can make several guards in the trait the same, so search each of them.
// With MATCH_ORIGIN, `entity` can take any method with the same origin that the
// trait in between has, so search them all. The result is true if one of them
// is under two sets, even if `entity` takes another.
static bool find_two_sets(ast_t* entity, ast_t* trait, ast_t* method,
  match_by_t by, astlist_t** seen, two_sets_t* found, pass_opt_t* opt)
{
  const char* name = ast_name(ast_childidx(method, 1));
  ast_t* origin = program_provided_origin(trait, method);

  for(ast_t* ref = ast_child(ast_childidx(entity, 3)); ref != NULL;
    ref = ast_sibling(ref))
  {
    ast_t* def = (ast_t*)ast_data(ref);

    if((def == NULL) || (def == trait) ||
      ((ast_id(def) != TK_TRAIT) && (ast_id(def) != TK_INTERFACE)) ||
      !carries_method_of(ref, trait, method, by, opt))
      continue;

    ast_t* member = find_method(def, name);
    bool group = (member != NULL) && (ast_id(member) == TK_METHODGROUP);
    ast_t* m = group ? ast_child(member) : member;

    for(; m != NULL; m = group ? ast_sibling(m) : NULL)
    {
      if((ast_data(m) != trait) || (astlist_find(*seen, m) != NULL) ||
        ((by == MATCH_ORIGIN) ? (program_provided_origin(def, m) != origin) :
          !guard_matches_method(ref, m, method, opt)))
        continue;

      *seen = astlist_push(*seen, m);

      if(find_two_sets(def, trait, m, by, seen, found, opt))
        return true;
    }
  }

  astlist_t* types = carried_types(entity, trait, method, by, NULL, opt);
  bool two_sets = astlist_length(types) > 1;
  free_types(types);

  if(two_sets)
  {
    found->provider = entity;
    found->method = method;
  }

  return two_sets;
}

static bool has_two_sets(ast_t* entity, ast_t* trait, ast_t* method,
  match_by_t by, two_sets_t* found, pass_opt_t* opt)
{
  if(ast_id(ast_childidx(trait, 1)) == TK_NONE)
    return false;

  astlist_t* seen = NULL;
  bool two_sets = find_two_sets(entity, trait, method, by, &seen, found, opt);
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

      body_source_t source = find_source(entity, m, opt);
      free_source(&source);
      two_sets_t found;

      if(has_two_sets(entity, trait, m, source.by, &found, opt))
        count++;
    }
  }

  return count;
}

// Give each of `method`'s type parameters the constraint and default argument
// that it has in `reified`.
static void take_typeparam_types(ast_t* method, ast_t* reified, pass_opt_t* opt)
{
  ast_t* m_tps = ast_childidx(method, 2);
  ast_t* r_tps = ast_childidx(reified, 2);
  ast_t* r_tp = ast_child(r_tps);

  for(ast_t* m_tp = ast_child(m_tps); m_tp != NULL; m_tp = ast_sibling(m_tp))
  {
    for(size_t i = 1; i <= 2; i++)
    {
      ast_t* from = ast_childidx(r_tp, i);
      ast_t* to = ast_childidx(m_tp, i);
      graft_body_typeparams(from, r_tps, m_tps, opt);
      ast_swap(from, ast_from(from, TK_NONE));
      ast_replace(&to, from);
    }

    r_tp = ast_sibling(r_tp);
  }
}

static void free_source(body_source_t* source)
{
  free_types(source->types);
  astlist_free(source->entries);
}

static body_source_t find_source_by(ast_t* entity, ast_t* method,
  match_by_t by, pass_opt_t* opt)
{
  ast_t* written_in = (ast_t*)ast_data(method);
  body_source_t s = {NULL, NULL, NULL, false, by};

  if(written_in != NULL)
    s.types = carried_types(entity, written_in, method, by, &s.entries, opt);

  // A trait or interface can take an abstract method, and then takes only its
  // checked signature. A concrete type defines each reachable method whose
  // trait method is abstract, so its trait methods have bodies except for
  // those that can_lack_body accepts. An overridden child-0 default never keeps
  // its body. In a concrete type, a specialization with AST_FLAG_COVERED_SHARED
  // has no body if its traits don't give it exactly one.
  bool concrete = is_concrete_entity(entity);
  bool covered = ast_checkflag(method, AST_FLAG_COVERED_SHARED) != 0;
  s.signature_only =
    (ast_checkflag(method, AST_FLAG_OVERRIDDEN_DEFAULT) != 0) ||
    (covered && ((ast_checkflag(method, AST_FLAG_AMBIGUOUS) != 0) ||
      (astlist_length(s.types) > 1)));

  if(s.types == NULL)
    return s;

  ast_t* trait_ref = astlist_data(s.types);

  if(concrete && !s.signature_only)
    s.member = provided_body_member(trait_ref, method, by, opt);

  if(concrete && (s.member == NULL) && covered)
    s.signature_only = true;

  if((s.member == NULL) && (s.signature_only || !concrete))
    s.member = provided_member(trait_ref, method, by, opt);

  return s;
}

// The caller frees the result with free_source.
static body_source_t find_source(ast_t* entity, ast_t* method, pass_opt_t* opt)
{
  body_source_t s = find_source_by(entity, method, MATCH_GUARD, opt);

  if((s.member == NULL) &&
    can_match_origin(entity, (ast_t*)ast_data(method), method))
  {
    free_source(&s);
    s = find_source_by(entity, method, MATCH_ORIGIN, opt);
  }

  return s;
}

// `reported` holds the traits for which `entity` has already had the error for
// a method under two sets of type arguments, so each trait gets one such error
// at `entity`, however many of its methods `entity` takes.
static bool attach_body(ast_t* entity, ast_t* method, astlist_t** reported,
  pass_opt_t* opt)
{
  // The method is the one written in the trait it came from, checked there
  // once, with that trait's type arguments as this type provides it.
  ast_t* written_in = (ast_t*)ast_data(method);
  const char* name = ast_name(ast_childidx(method, 1));
  body_source_t source = find_source(entity, method, opt);
  bool covered = ast_checkflag(method, AST_FLAG_COVERED_SHARED) != 0;
  bool signature_only = source.signature_only;
  ast_t* member = source.member;

  if(member == NULL)
  {
    free_source(&source);

    if(is_concrete_entity(entity))
    {
      ast_error(opt->check.errors, method,
        "internal error: no body found for provided method '%s'", name);
      return false;
    }

    // A trait or interface keeps the signature it has. Code generation reads
    // the type of each parameter when a call goes through the trait, and the
    // expr pass sets it only on methods that it checks.
    ast_t* params = ast_childidx(method, 3);

    for(ast_t* param = ast_child(params); param != NULL;
      param = ast_sibling(param))
    {
      if(ast_type(param) == NULL)
        ast_settype(param, ast_childidx(param, 1));
    }

    return true;
  }

  // The body was checked once, in its trait. Under two different sets of the
  // trait's type arguments it can mean two different things, and taking
  // either would depend on the order of the provides list, so a concrete type
  // has to define the method itself. A trait or interface takes only the
  // signature. So does an entity that takes an abstract method, or one that
  // keeps only its signature. The signature is the same for each set, so use
  // the first.
  two_sets_t found;
  bool two_sets = !signature_only &&
    (ast_id(ast_childidx(member, 7)) != TK_NONE) &&
    has_two_sets(entity, written_in, method, source.by, &found, opt);

  if(two_sets && !covered && is_concrete_entity(entity))
  {
    if(astlist_find(*reported, written_in) == NULL)
    {
      *reported = astlist_push(*reported, written_in);

      if(found.provider != entity)
      {
        free_source(&source);
        source.entries = NULL;
        source.types = carried_types(found.provider, written_in, found.method,
          source.by, &source.entries, opt);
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

    free_source(&source);
    return false;
  }

  ast_t* reified = reify_provides_type(entity, member,
    astlist_data(source.types), true, opt);
  free_source(&source);

  if(reified == NULL)
    return false;

  // The signature the traits pass gave the type came from a method that
  // had not been checked. Take the checked method's parameters, result,
  // guard and body into the method node the type's own code already refers
  // to. Code checked against the signature also refers to the method's own
  // type parameters, so those stay, and the checked parts are pointed at
  // them in place of the checked method's. With a guard, they take the
  // checked constraints and default arguments.
  static const size_t taken[] = {3, 4, 5, 7};
  signature_only = signature_only || two_sets;
  size_t take_count = signature_only ? 3 :
    (sizeof(taken) / sizeof(taken[0]));

  for(size_t i = 0; i < take_count; i++)
  {
    ast_t* from = ast_childidx(reified, taken[i]);
    ast_t* to = ast_childidx(method, taken[i]);

    // When a retained IFTYPE_TRUE specialization inside a TK_METHODGROUP
    // takes its body from another trait's unguarded default, keep its guard.
    if((taken[i] == 5) && (ast_id(from) == TK_NONE) && (ast_id(to) != TK_NONE))
      continue;

    graft_body_typeparams(from, ast_childidx(reified, 2),
      ast_childidx(method, 2), opt);
    ast_swap(from, ast_from(from, TK_NONE));
    ast_replace(&to, from);

    // A type parameter's constraint and default argument can refer to a type
    // parameter that the guard narrows. The narrowed type parameter belongs to
    // the guard, so take the constraints and default arguments that refer to
    // the new guard's.
    if((taken[i] == 5) && (ast_id(from) != TK_NONE))
      take_typeparam_types(method, reified, opt);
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
  bool keep_true_spec = (ast_parent(method) != NULL) &&
    (ast_id(ast_parent(method)) == TK_METHODGROUP) &&
    (ast_child(ast_parent(method)) != method) &&
    method_is_true_spec(method, opt);

  if((ast_id(ast_childidx(method, 5)) != TK_NONE) && !keep_true_spec)
  {
    iftype_eval_t e = guard_simplify_on_method(method, opt);

    if(e == IFTYPE_INDETERMINATE)
    {
      ast_error(opt->check.errors, ast_childidx(method, 5),
        "cannot decide iftype specialization guard for inherited method '%s'",
        ast_name(ast_childidx(method, 1)));
      return false;
    }

    // The guard can be IFTYPE_FALSE here. simplify_per_trait_member drops a
    // specialization with a false guard, but it evaluates the guard before the
    // method has the trait's checked constraints, and can get IFTYPE_UNDECIDED.
    // No call selects the specialization, so it can stay.

    // A method in the place of the unguarded method, on its own or first in
    // a group, has a guard here only if it is a specialization that replaced
    // the unguarded method because its guard always holds. Its guard must
    // still hold: the subtype checks read the method as unguarded.
    ast_t* parent = ast_parent(method);
    pony_assert(((parent != NULL) && (ast_id(parent) == TK_METHODGROUP) &&
      (ast_child(parent) != method)) || (e == IFTYPE_TRUE));
  }

  return true;
}

// `type`, the trait's type that `this` has in a provided body, with the
// trait replaced by `entity` and the capability, ephemerality and arrow kept;
// in a primitive, `this` is always val. NULL when `type` is not the type of a
// value of the trait.
static ast_t* entity_typed(ast_t* type, ast_t* entity, ast_t* at,
  pass_opt_t* opt)
{
  if(type == NULL)
    return NULL;

  ast_t* nominal = (ast_id(type) == TK_ARROW) ? ast_childidx(type, 1) : type;

  if(ast_id(nominal) != TK_NOMINAL)
    return NULL;

  if(ast_id(entity) == TK_PRIMITIVE)
    return type_for_class(opt, entity, at, TK_VAL, TK_NONE, true);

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
// A local bound to `this` keeps the trait's type: a `var` can be assigned
// any value of the trait, and a `let` has the type a `var` would.
static void retype_holders(ast_t* node)
{
  for(;;)
  {
    ast_t* parent = ast_parent(node);

    if(parent == NULL)
      return;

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
      return;

    ast_settype(holder, ast_dup(ast_type(node)));
    node = holder;
  }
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
      retype_holders(ast);
    }
  }

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
    retype_this(child, entity, opt);
}

// The trait's method that the provided method `method` is taken from, or NULL
// if there is none. With `need_body`, also NULL if that method has no body. If
// the result isn't NULL and `trait_ref` isn't NULL, `trait_ref` gets the type
// that the trait has as a provided type, which the caller frees.
static ast_t* provided_source_member(ast_t* method, bool need_body,
  ast_t** trait_ref, pass_opt_t* opt)
{
  ast_t* entity = method_entity(method);
  ast_t* written_in = (ast_t*)ast_data(method);

  if((entity == NULL) || (written_in == NULL) || (written_in == entity) ||
    !is_provided_method(method, opt))
    return NULL;

  match_by_t last = can_match_origin(entity, written_in, method) ?
    MATCH_ORIGIN : MATCH_GUARD;

  for(match_by_t by = MATCH_GUARD; by <= last; by = (match_by_t)(by + 1))
  {
    astlist_t* types = carried_types(entity, written_in, method, by, NULL, opt);
    ast_t* member = NULL;

    if(types != NULL)
    {
      ast_t* type = astlist_data(types);
      member = need_body ? provided_body_member(type, method, by, opt) :
        provided_member(type, method, by, opt);

      if((member != NULL) && (trait_ref != NULL))
        *trait_ref = ast_dup(type);
    }

    free_types(types);

    if(member != NULL)
      return member;
  }

  return NULL;
}

ast_t* provided_source(ast_t* method, pass_opt_t* opt)
{
  return provided_source_member(method, true, NULL, opt);
}

ast_t* provided_signature_source(ast_t* method, pass_opt_t* opt)
{
  return provided_source_member(method, false, NULL, opt);
}

bool take_provided_default(ast_t* method, ast_t* param, pass_opt_t* opt)
{
  ast_t* trait_ref = NULL;
  ast_t* member = provided_source_member(method, false, &trait_ref, opt);

  if(member == NULL)
    return false;

  // The default as the trait checked it, with the trait's method type
  // parameters replaced by the provider method's, by position. Close the copy
  // so internal local references stay paired with declarations in `from`.
  ast_t* source = ast_childidx(ast_childidx(ast_childidx(member, 3),
    ast_index(param)), 2);
  ast_t* from = reify_from_trait_impl(source, trait_ref, true, opt);
  ast_free_unattached(trait_ref);

  if(from == NULL)
    return false;

  // A default of a specialization can refer to a type parameter as its guard
  // narrows it. That one belongs to the trait's guard, which isn't in the copy.
  guard_drop_narrowed_refs(from, ast_childidx(member, 5));
  graft_body_typeparams(from, ast_childidx(member, 2), ast_childidx(method, 2),
    opt);

  ast_t* to = ast_childidx(param, 2);
  ast_replace(&to, from);
  return true;
}

// A struct is not a subtype of the traits it provides, so in a body it is
// provided, a value that is `this` can be used only where a struct value can
// stand in for the trait's: as the receiver of a call, or compared with `is`,
// `isnt` or `digestof`. It can also be the value of a chain that is itself
// used only in those ways. Whether `node`, whose value is `this`, is used only
// in those ways.
static bool struct_value_ok(ast_t* node, pass_opt_t* opt)
{
  // Parentheses around a value make a sequence holding only it.
  ast_t* parent = ast_parent(node);

  while((ast_id(parent) == TK_SEQ) && (ast_childcount(parent) == 1) &&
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
      return ast_child(parent) == node;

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

  for(ast_t* package = ast_child(program); package != NULL;
    package = ast_sibling(package))
  {
    for(ast_t* module = ast_child(package); module != NULL;
      module = ast_sibling(module))
    {
      for(ast_t* entity = ast_child(module); entity != NULL;
        entity = ast_sibling(entity))
      {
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
    }
  }

  program_set_attach_state(program, ok ? ATTACH_SUCCEEDED : ATTACH_FAILED);
  return ok;
}

static void make_member_templates(ast_t* entity, ast_t* p)
{
  ast_t* m = (ast_id(p) == TK_METHODGROUP) ? ast_child(p) : p;

  for(; m != NULL; m = (ast_id(p) == TK_METHODGROUP) ? ast_sibling(m) : NULL)
  {
    if(is_method(m))
      program_set_template(entity, m, ast_dup_closed(m));
  }
}

// Keep a closed copy of each method of a trait or interface, taken once its
// methods are complete and their names bound where written, before any check
// of them. Every type that provides the trait takes its signatures from
// these, so each compares the same text.
static void make_templates(ast_t* entity)
{
  ast_t* members = ast_childidx(entity, 4);

  for(ast_t* p = ast_child(members); p != NULL; p = ast_sibling(p))
    make_member_templates(entity, p);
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

  if((ast_id(entity) == TK_TRAIT) || (ast_id(entity) == TK_INTERFACE))
    bind_written_names(entity, opt);

  bool r =
    provided_methods(entity, opt) &&
    check_concrete_bodies(entity, opt);

  r = finish_methods(entity, opt, r);

  if(r)
    r = check_unguarded_declarations(entity, opt);

  if(r && ((ast_id(entity) == TK_TRAIT) || (ast_id(entity) == TK_INTERFACE)))
  {
    make_templates(entity);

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
      pony_assert(def != NULL);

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
  ast_t* existing = ast_get_case(ast, name_str, NULL, opt->strtab);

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
  ast_t* default_method;  // NULL if the provider doesn't have the method
  ast_t* default_origin;
  ast_t** specs;
  ast_t** spec_origins;
  size_t spec_count;
  size_t spec_cap;
  bool attached;          // true once ownership moved into entity
} per_trait_result_t;

static void per_trait_free(per_trait_result_t* r)
{
  if(r == NULL)
    return;

  if(!r->attached)
  {
    if(r->default_method != NULL)
      ast_free_unattached(r->default_method);

    for(size_t i = 0; i < r->spec_count; i++)
    {
      if(r->specs[i] != NULL)
        ast_free_unattached(r->specs[i]);
    }
  }

  if(r->specs != NULL)
    ponyint_pool_free_size(r->spec_cap * sizeof(ast_t*), r->specs);

  if(r->spec_origins != NULL)
    ponyint_pool_free_size(r->spec_cap * sizeof(ast_t*), r->spec_origins);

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

    ast_t* origin = program_provided_origin(trait, member);
    out->default_method = reified;
    out->default_origin = (origin != NULL) ? origin : member;
    return PER_TRAIT_OK;
  }

  ast_t* raw_default = ast_child(member);
  ast_t* r_default = reify_provides_type(entity,
    provided_template(raw_default), trait_ref, false, opt);

  if(r_default == NULL)
    return PER_TRAIT_ERROR;

  ast_t* d_origin = program_provided_origin(trait, raw_default);
  out->default_method = r_default;
  out->default_origin = (d_origin != NULL) ? d_origin : raw_default;
  ast_t* first_spec = ast_sibling(raw_default);
  size_t raw_spec_count = ast_childcount(member) - 1;

  if(raw_spec_count > 0)
  {
    out->spec_cap = raw_spec_count;
    out->specs = (ast_t**)ponyint_pool_alloc_size(
      raw_spec_count * sizeof(ast_t*));
    out->spec_origins = (ast_t**)ponyint_pool_alloc_size(
      raw_spec_count * sizeof(ast_t*));
    memset(out->specs, 0, raw_spec_count * sizeof(ast_t*));
    memset(out->spec_origins, 0, raw_spec_count * sizeof(ast_t*));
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

    ast_t* m_origin = program_provided_origin(trait, m);

    if(m_origin == NULL)
      m_origin = m;

    // The trait's type arguments can differ here, so clear the flag and compare
    // again.
    ast_clearflag(r_spec, AST_FLAG_COVERED_SHARED);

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
      // The earlier specializations together can shadow this one.
      // simplify_reified_methodgroup (type/subtype.c) drops a specialization
      // only by GUARD_TYPEARGS_SEPARATE. This has to drop the same ones, or the
      // check of the provides list reports a missing method. One that only
      // GUARD_TYPEARGS_SHARED finds covered stays and is marked. When the
      // comparison with GUARD_TYPEARGS_SHARED stops, the specialization may be
      // able to run, so it isn't marked.
      size_t size = out->spec_count * sizeof(ast_t*);
      ast_t** e_guards = (ast_t**)ponyint_pool_alloc_size(size);
      ast_t** e_tps = (ast_t**)ponyint_pool_alloc_size(size);

      for(size_t prev = 0; prev < out->spec_count; prev++)
      {
        e_guards[prev] = ast_childidx(out->specs[prev], 5);
        e_tps[prev] = ast_childidx(out->specs[prev], 2);
      }

      ast_t* r_tps = ast_childidx(r_spec, 2);
      guard_rel_t rel = guard_set_shadows_3val(e_guards, out->specs, e_tps,
        out->spec_count, guard, r_spec, r_tps, GUARD_TYPEARGS_SHARED, NULL,
        NULL, opt);

      // GUARD_TYPEARGS_SHARED finds everything that GUARD_TYPEARGS_SEPARATE
      // does.
      if(rel != GUARD_REL_NO)
      {
        guard_rel_t separate = guard_set_shadows_3val(e_guards, out->specs,
          e_tps, out->spec_count, guard, r_spec, r_tps,
          GUARD_TYPEARGS_SEPARATE, NULL, NULL, opt);
        covered = (rel == GUARD_REL_YES) && (separate == GUARD_REL_NO);
        rel = separate;
      }

      ponyint_pool_free_size(size, e_guards);
      ponyint_pool_free_size(size, e_tps);

      shadowed = (rel == GUARD_REL_YES);
      shadow_indet = (rel == GUARD_REL_INDETERMINATE);
    }

    if(shadowed)
    {
      ast_free_unattached(r_spec);
      continue;
    }

    if(shadow_indet)
    {
      *out_indet_node = ast_childidx(m, 5);
      ast_free_unattached(r_spec);
      per_trait_free(out);
      return PER_TRAIT_INDET;
    }

    if(covered)
      ast_setflag(r_spec, AST_FLAG_COVERED_SHARED);

    // A specialization with AST_FLAG_COVERED_SHARED and no body doesn't take
    // the unguarded method's place, because the type would then have no default
    // that can run.
    if((e == IFTYPE_TRUE) &&
      !(covered && (ast_id(ast_childidx(r_spec, 7)) == TK_NONE)))
    {
      // Promote r_spec to child 0 only if every earlier specialization stays
      // compatible with it; otherwise keep out->default_method for its
      // signature only and leave r_spec as the trailing fallback.
      bool can_promote = true;
      bool compat_indet = false;

      for(size_t prev = 0; prev < out->spec_count; prev++)
      {
        spec_compat_t compat = guard_spec_compat_with_default(
          out->specs[prev], r_spec, false, opt);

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
        ast_clearflag(r_spec, AST_FLAG_COVERED_SHARED);

        if(out->default_method != NULL)
          ast_free_unattached(out->default_method);

        out->default_method = r_spec;
        out->default_origin = m_origin;
      } else {
        if(out->default_method != NULL)
        {
          ast_setflag(out->default_method, AST_FLAG_OVERRIDDEN_DEFAULT);
          ast_t* d_body = ast_childidx(out->default_method, 7);

          if(ast_id(d_body) != TK_NONE)
          {
            remove_body_symbols(out->default_method, d_body);
            ast_replace(&d_body, ast_from(out->default_method, TK_NONE));
          }
        }

        out->specs[out->spec_count] = r_spec;
        out->spec_origins[out->spec_count] = m_origin;
        out->spec_count++;
      }

      break;
    }

    out->specs[out->spec_count] = r_spec;
    out->spec_origins[out->spec_count] = m_origin;
    out->spec_count++;

    // Nothing after a guard that always holds can run.
    if(e == IFTYPE_TRUE)
      break;
  }

  return PER_TRAIT_OK;
}

static bool trait_ref_retains_method(ast_t* trait_ref, ast_t* trait,
  ast_t* method, ast_t* target_origin, match_by_t by, pass_opt_t* opt)
{
  const char* name = ast_name(ast_childidx(method, 1));
  ast_t* owner = method_entity(method);

  if(owner == NULL)
    owner = trait;

  subtype_temp_typeparam_enter();
  per_trait_result_t res;
  ast_t* indet_node = NULL;
  per_trait_status_t st = simplify_per_trait_member(owner, trait_ref, trait,
    name, &res, &indet_node, opt);

  if(st != PER_TRAIT_OK)
  {
    subtype_temp_typeparam_leave();
    per_trait_free(&res);
    return true;
  }

  ast_t* method_guard = ast_childidx(method, 5);
  bool retained = false;

  if(by == MATCH_ORIGIN)
  {
    retained = (res.default_method != NULL) &&
      (res.default_origin == target_origin);

    for(size_t i = 0; !retained && (i < res.spec_count); i++)
      retained = (res.spec_origins[i] == target_origin);
  }
  else if(ast_id(method_guard) == TK_NONE)
  {
    if(ast_checkflag(method, AST_FLAG_OVERRIDDEN_DEFAULT))
      retained = (res.default_method != NULL) &&
        (res.default_origin == target_origin);
    else
      retained = (res.default_method != NULL) &&
        !ast_checkflag(res.default_method, AST_FLAG_OVERRIDDEN_DEFAULT) &&
        (res.default_origin == target_origin);
  }
  else if(method_is_true_spec(method, opt))
  {
    retained = (res.default_method != NULL) &&
      !ast_checkflag(res.default_method, AST_FLAG_OVERRIDDEN_DEFAULT) &&
      (res.default_origin == target_origin);

    for(size_t i = 0; !retained && (i < res.spec_count); i++)
    {
      if((res.spec_origins[i] == target_origin) &&
        method_is_true_spec(res.specs[i], opt))
        retained = true;
    }
  }
  else
  {
    for(size_t i = 0; !retained && (i < res.spec_count); i++)
    {
      if(res.spec_origins[i] != target_origin)
        continue;

      guard_rel_t rel = guard_matches_3val(ast_childidx(res.specs[i], 5),
        res.specs[i], ast_childidx(res.specs[i], 2), method_guard, method,
        ast_childidx(method, 2), opt);

      if(rel == GUARD_REL_YES)
        retained = true;
    }
  }

  subtype_temp_typeparam_leave();
  per_trait_free(&res);
  return retained;
}

// Whether the type arguments of `a` and `b`, two types of `trait`, give its
// method with the origin `origin` the same guard. Both guards are simplified in
// the same way, so they can be compared.
static bool trait_refs_give_same_guard(ast_t* a, ast_t* b, ast_t* trait,
  ast_t* origin, pass_opt_t* opt)
{
  const char* name = ast_name(ast_childidx(origin, 1));
  subtype_temp_typeparam_enter();
  per_trait_result_t res;
  ast_t* indet_node = NULL;
  ast_t* method = NULL;

  if(simplify_per_trait_member(trait, b, trait, name, &res, &indet_node,
    opt) == PER_TRAIT_OK)
  {
    for(size_t i = 0; (method == NULL) && (i < res.spec_count); i++)
    {
      if(res.spec_origins[i] == origin)
        method = res.specs[i];
    }

    if((method == NULL) && (res.default_origin == origin))
      method = res.default_method;
  }

  bool same = (method != NULL) &&
    trait_ref_retains_method(a, trait, method, origin, MATCH_GUARD, opt);
  subtype_temp_typeparam_leave();
  per_trait_free(&res);
  return same;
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
  program_remove_provided_origin(entity, m);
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
  if(r->attached || ((r->default_method == NULL) && (r->spec_count == 0)))
    return true;

  r->attached = true;

  if((r->default_method != NULL) && (r->spec_count == 0))
  {
    ast_t* m = r->default_method;
    r->default_method = NULL;
    bool ok = add_method_from_trait(entity, m, r->trait_ref, r->default_origin,
      true, opt);

    if(ast_parent(m) == NULL)
      ast_free_unattached(m);

    return ok;
  }

  ast_t* group = ast_from(r->default_method, TK_METHODGROUP);
  size_t total = 1 + r->spec_count;
  ast_t* stack_origins[16];
  ast_t** origins = (total <= 16) ? stack_origins :
    (ast_t**)ponyint_pool_alloc_size(total * sizeof(ast_t*));

  ast_append(group, r->default_method);
  origins[0] = r->default_origin;
  r->default_method = NULL;

  for(size_t i = 0; i < r->spec_count; i++)
  {
    ast_append(group, r->specs[i]);
    origins[1 + i] = r->spec_origins[i];
    r->specs[i] = NULL;
  }

  bool ok = add_methodgroup_from_trait(entity, group, r->trait_ref, origins,
    total, true, opt);

  if(origins != stack_origins)
    ponyint_pool_free_size(total * sizeof(ast_t*), origins);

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

// Drop the specializations that `local_spec` replaces from the provided types
// that aren't merged yet. The merge compares guards clause by clause, so it
// can't match one that holds for the same types but is written differently.
static void drop_replaced_specs(per_trait_result_t* results, size_t count,
  ast_t* local_spec, pass_opt_t* opt)
{
  ast_t* l_guard = ast_childidx(local_spec, 5);
  ast_t* l_tps = ast_childidx(local_spec, 2);

  for(size_t i = 0; i < count; i++)
  {
    per_trait_result_t* r = &results[i];

    if(r->attached)
      continue;

    for(size_t k = 0; k < r->spec_count; k++)
    {
      ast_t* spec = r->specs[k];

      if(method_is_true_spec(spec, opt) ||
        (guard_same_types_3val(l_guard, local_spec, l_tps,
          ast_childidx(spec, 5), spec, ast_childidx(spec, 2), opt) !=
          GUARD_REL_YES))
        continue;

      ast_free_unattached(spec);
      r->spec_count--;

      for(size_t n = k; n < r->spec_count; n++)
      {
        r->specs[n] = r->specs[n + 1];
        r->spec_origins[n] = r->spec_origins[n + 1];
      }

      break;
    }
  }
}

// Install `*local_spec_ptr` in place as soon as a trait introduces a matching
// specialization so merging a later clashing trait checks
// `local_define == true`.
static bool try_install_local_spec_match(ast_t* entity, const char* name,
  ast_t** local_spec_ptr, per_trait_result_t* results, size_t count,
  pass_opt_t* opt)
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
      // The inherited guards before this one cover it, so a local
      // specialization in its place couldn't run.
      if(ast_checkflag(s, AST_FLAG_COVERED_SHARED))
        continue;

      guard_rel_t rel = guard_same_types_3val(l_guard, local_spec, l_tps,
        ast_childidx(s, 5), s, ast_childidx(s, 2), opt);

      // A match puts the local specialization in this one's place, behind the
      // inherited ones before it. If nothing matches, it goes in front of them
      // all. So which method runs depends on the result, and this is an error
      // even if only the comparison with GUARD_TYPEARGS_SHARED stops.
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
        program_remove_provided_origin(entity, s);
        POOL_FREE(method_t, ast_data(s));
        ast_free_unattached(s);
        *local_spec_ptr = NULL;
        drop_replaced_specs(results, count, local_spec, opt);
        return true;
      }
    }
  }

  return true;
}

// The next of a provided type's specializations, from `*index`, that can run
// and has an undecided guard, or NULL. Moves `*index` past it. One whose guard
// always holds stands in for the unguarded method.
static ast_t* next_undecided_spec(per_trait_result_t* r, size_t* index,
  pass_opt_t* opt)
{
  while(*index < r->spec_count)
  {
    ast_t* spec = r->specs[(*index)++];

    if(!ast_checkflag(spec, AST_FLAG_COVERED_SHARED) &&
      !method_is_true_spec(spec, opt))
      return spec;
  }

  return NULL;
}

// Whether a provided type gives only a signature for the method: no body, no
// specializations, and no conflict between bodies that it got from its own
// provided types.
static bool provides_only_signature(per_trait_result_t* r)
{
  return (r->spec_count == 0) &&
    (ast_id(ast_childidx(r->default_method, 7)) == TK_NONE) &&
    !ast_checkflag(r->default_method, AST_FLAG_AMBIGUOUS);
}

// Two provided types that have the same method must have the same undecided
// specializations of it that can run, in the same order. The first
// specialization whose guard holds is the one that runs, so without this rule
// the order of the provides list would select the body. Only a local unguarded
// method with a local specialization replaces all of them. A provided type that
// gives only a signature can't change which body runs. The caller reports
// guards that can't be compared.
static bool check_provided_specs_agree(ast_t* entity, const char* name,
  per_trait_result_t* results, size_t count, pass_opt_t* opt)
{
  for(size_t i = 0; i < count; i++)
  {
    if((results[i].default_method == NULL) ||
      provides_only_signature(&results[i]))
      continue;

    for(size_t j = i + 1; j < count; j++)
    {
      if((results[j].default_method == NULL) ||
        provides_only_signature(&results[j]))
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
          agree = guard_matches_3val(ast_childidx(a, 5), a, ast_childidx(a, 2),
            ast_childidx(b, 5), b, ast_childidx(b, 2), opt) != GUARD_REL_NO;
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
    program_member_simplify_end(entity, name);
    program_set_member_simplify_status(entity, name, true);
    return SIMPLIFY_OK;
  }

  subtype_isolated_state_t saved_iso = subtype_isolate_begin(opt);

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
  size_t r_idx = 0;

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

  if(compute_ok &&
    !check_provided_specs_agree(entity, name, results, prov_count, opt))
    compute_ok = false;

  for(size_t i = 0; compute_ok && (i < prov_count); i++)
  {
    for(size_t a = 0; compute_ok && (a < results[i].spec_count); a++)
    {
      ast_t* ma = results[i].specs[a];

      for(size_t j = i + 1; compute_ok && (j < prov_count); j++)
      {
        for(size_t b = 0; compute_ok && (b < results[j].spec_count); b++)
        {
          ast_t* mb = results[j].specs[b];

          guard_rel_t rel = guard_matches_3val(ast_childidx(ma, 5), ma,
            ast_childidx(ma, 2), ast_childidx(mb, 5), mb,
            ast_childidx(mb, 2), opt);

          if(rel == GUARD_REL_INDETERMINATE)
          {
            compute_ok = false;
            compute_indet = true;
            indet_node = ast_childidx(mb, 5);
          }
        }
      }
    }
  }

  if(compute_ok && (local_decl != NULL) && local_is_spec)
  {
    ast_t* l_guard = ast_childidx(local_decl, 5);
    ast_t* l_tps = ast_childidx(local_decl, 2);

    for(size_t i = 0; compute_ok && (i < prov_count); i++)
    {
      for(size_t a = 0; compute_ok && (a < results[i].spec_count); a++)
      {
        ast_t* ma = results[i].specs[a];

        // try_install_local_spec_match doesn't compare with this one.
        if(ast_checkflag(ma, AST_FLAG_COVERED_SHARED))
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

  if(!compute_ok)
  {
    subtype_temp_typeparam_leave();
    subtype_isolate_end(saved_iso, opt);
    bool frame_hit_in_progress = program_member_simplify_end(entity, name);
    bool defer_in_progress = compute_indet && (depth_before > 0) &&
      frame_hit_in_progress;

    if(compute_indet && !defer_in_progress)
    {
      ast_error(opt->check.errors, (indet_node != NULL) ? indet_node : entity,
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
        ast_t* last = results[i].specs[last_idx];

        if((last != NULL) && method_is_true_spec(last, opt))
        {
          ast_free_unattached(last);
          results[i].specs[last_idx] = NULL;
          results[i].spec_origins[last_idx] = NULL;
          results[i].spec_count--;

          if(results[i].default_method != NULL)
            ast_clearflag(results[i].default_method,
              AST_FLAG_OVERRIDDEN_DEFAULT);
        }
      }
    }
  }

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

  // Merge overridden-default groups before other defaults so another trait's
  // default merges against the trailing IFTYPE_TRUE specialization regardless
  // of provides order.
  for(size_t i = 0; ok && (i < prov_count); i++)
  {
    if((results[i].default_method != NULL) &&
      ast_checkflag(results[i].default_method, AST_FLAG_OVERRIDDEN_DEFAULT))
    {
      if(!merge_per_trait_into_entity(entity, &results[i], opt) ||
        !try_install_local_spec_match(entity, name, &local_spec, results,
          prov_count, opt))
        ok = false;
    }
  }

  for(size_t i = 0; ok && (i < prov_count); i++)
  {
    if((results[i].default_method != NULL) &&
      !ast_checkflag(results[i].default_method, AST_FLAG_OVERRIDDEN_DEFAULT))
    {
      if(!merge_per_trait_into_entity(entity, &results[i], opt) ||
        !try_install_local_spec_match(entity, name, &local_spec, results,
          prov_count, opt))
        ok = false;
    }
  }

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
  subtype_isolate_end(saved_iso, opt);

  // Always run finish_rebuilt_member so no dangling method_t* remains.
  ast_t* rebuilt = find_method(entity, name);

  if(ok && (rebuilt != NULL) &&
    !check_inherited_behaviours(entity, rebuilt, name, opt))
    ok = false;

  if(ok && (rebuilt != NULL) &&
    !check_concrete_bodies_member(entity, rebuilt, false, opt))
    ok = false;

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
      make_member_templates(entity, rebuilt);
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
