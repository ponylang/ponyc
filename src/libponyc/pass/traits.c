#include "traits.h"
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
 *    compared using the declared type parameter capabilities.
 *    If exactly one default body is provided for M then T.M uses that.
 *    If multiple default bodies are provided for M then T.M is body ambiguous.
 *    If any types in T's provides list are body ambiguous for M then T.M is
 *    body ambiguous.
 * 4. Required body.
 *    If T is a concrete type then M must have a body. It is an error if it has
 *    no body or is body ambiguous.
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
 * arguments are checked there. Any other method with no body (only in traits
 * and interfaces) has the containing type.
 */

typedef struct method_t
{
  ast_t* body_donor;  // Type body was defined in. NULL if we have no body.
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
  ast_t* trait_ref, pass_opt_t* opt);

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
      setup_one_method(ast, p);
    }
    else if(ast_id(p) == TK_METHODGROUP)
    {
      for(ast_t* m = ast_child(p); m != NULL; m = ast_sibling(m))
        setup_one_method(ast, m);
    }
  }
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
  // give different bodies has no single place it is written.
  if((body_donor == NULL) && (info->written_in != NULL) &&
    ((ast_id(entity) == TK_TRAIT) || (ast_id(entity) == TK_INTERFACE)) &&
    !ast_checkflag(method, AST_FLAG_AMBIGUOUS))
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

    case TK_INT:     return lexint_cmp(ast_int(sig_a), ast_int(sig_b)) == 0;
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
      if((comparison == COMPARE_EXACT) && (root_a != root_b))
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
  ast_t* typeargs, pass_opt_t* opt)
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

      ast_t* target = typeparam_root((ast_t*)ast_data(arg));
      ast_set_name(ast_child(narrowed), ast_name(ast_child(target)),
        opt->strtab);
      ast_setdata(narrowed, target);
      break;
    }
  }

  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
    reify_narrowed_params(child, typeparams, typeargs, opt);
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
        // "Y narrowed" rather than an intersection with Y, which reach would
        // turn into an intersection with a machine word. When one Y stands
        // for several parameters, their narrowings can't all become Y's, and
        // the intersections stay.
        if(distinct_param_args(type_args))
          reify_narrowed_params(copy, type_params, type_args, opt);

        preserve_narrowed_types(copy, method);
      }

      bool has_narrowings = preserve_narrowed_constraints(copy, method);
      ast_t* reified = reify(copy, type_params, type_args, opt, false);
      if(has_narrowings)
        reify_narrowed_params(reified, type_params, type_args, opt);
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

  switch(ast_id(entity))
  {
    case TK_PRIMITIVE:
      ast_error(opt->check.errors, trait_ref,
        "cannot add a behaviour (%s) to a primitive", name);
      return false;

    case TK_STRUCT:
      ast_error(opt->check.errors, trait_ref,
        "cannot add a behaviour (%s) to a struct", name);
      return false;

    case TK_CLASS:
      ast_error(opt->check.errors, trait_ref,
        "cannot add a behaviour (%s) to a class", name);
      return false;

    default:
      return true;
  }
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


// Add a new method to the given entity, based on the specified method from
// the specified type.
// The trait_ref is the entry in the provides list that causes this
// method inclusion. Needed for error reporting.
// The basis_method is the reified method in the trait to add.
// Return the newly added method or NULL on error.
static ast_t* add_method(ast_t* entity, ast_t* trait_ref, ast_t* basis_method,
  pass_opt_t* opt)
{
  pony_assert(entity != NULL);
  pony_assert(trait_ref != NULL);
  pony_assert(basis_method != NULL);

  const char* name = ast_name(ast_childidx(basis_method, 1));

  if(!check_add_method(entity, trait_ref, basis_method, name, opt))
    return NULL;

  AST_GET_CHILDREN(basis_method, cap, id, typeparams, params, result,
    guard, can_error, body, doc);

  // Ignore docstring.
  if(ast_id(doc) == TK_STRING)
  {
    ast_set_name(doc, "", opt->strtab);
    ast_setid(doc, TK_NONE);
    ast_settype(doc, NULL);
  }

  ast_t* local = ast_append(ast_childidx(entity, 4), basis_method);
  bool set = ast_set(entity, name, local, SYM_DEFINED, false, opt->strtab);
  (void)set;
  pony_assert(set);
  ast_t* body_donor = (ast_t*)ast_data(basis_method);
  method_t* info = attach_method_t(local);
  info->written_in = body_donor;
  info->trait_ref = trait_ref;

  if(ast_id(body) != TK_NONE)
    info->body_donor = body_donor;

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

// The provided method must already be reified.
static bool merge_inherited_method(ast_t* entity, ast_t* existing_method,
  ast_t* method, ast_t* trait_ref, pass_opt_t* opt)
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

  if(!compare_signature_nodes(existing_method, method,
    COMPARE_INHERITED_SIGNATURE))
  {
    pony_assert(info->trait_ref != NULL);

    ast_error(opt->check.errors, trait_ref,
      "clashing definitions for method '%s' provided, local disambiguation "
      "required",
      method_name);
    ast_error_continue(opt->check.errors, trait_ref,
      "provided here, type: %s",
      ast_print_type(method, opt->strtab));
    ast_error_continue(opt->check.errors, info->trait_ref,
      "and here, type: %s",
      ast_print_type(existing_method, opt->strtab));

    info->failed = true;
    return false;
  }

  // Resolve bodies, if any.
  ast_t* existing_body = ast_childidx(existing_method, 7);

  bool multiple_bodies =
    (info->body_donor != NULL) &&
    (ast_id(method_body) != TK_NONE) &&
    (info->body_donor != (ast_t*)ast_data(method));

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

  // No new body to resolve.
  if((ast_id(method_body) == TK_NONE) ||
    (info->body_donor == (ast_t*)ast_data(method)))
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
  mutation_inherit_body_selector(method, existing_body);

  rescope_copied_method(&existing_method, entity, opt);

  info->body_donor = (ast_t*)ast_data(method);
  info->trait_ref = trait_ref;
  return true;
}


// Record where a method copied into one of the type's groups came from.
static void adopt_group_member(ast_t* entity, ast_t** method,
  ast_t* trait_ref, pass_opt_t* opt)
{
  ast_t* m = *method;
  ast_t* donor = (ast_t*)ast_data(m);
  method_t* info = attach_method_t(m);
  info->written_in = donor;
  info->trait_ref = trait_ref;

  if(ast_id(ast_childidx(m, 7)) != TK_NONE)
    info->body_donor = donor;

  ast_t* doc = ast_childidx(m, 8);
  if(ast_id(doc) == TK_STRING)
  {
    ast_set_name(doc, "", opt->strtab);
    ast_setid(doc, TK_NONE);
    ast_settype(doc, NULL);
  }

  rescope_copied_method(method, entity, opt);
}


// A type that writes its default and its own specializations overrides
// every inherited specialization.
static bool group_overrides_inherited(ast_t* group)
{
  ast_t* default_method = ast_child(group);

  if(!((method_t*)ast_data(default_method))->local_define)
    return false;

  for(ast_t* m = ast_sibling(default_method); m != NULL; m = ast_sibling(m))
  {
    if(((method_t*)ast_data(m))->local_define)
      return true;
  }

  return false;
}


// An inherited specialization merges into the group's specialization with
// the same guard, or joins the group after its other specializations.
static bool add_specialization_to_group(ast_t* entity, ast_t* group,
  ast_t* method, ast_t* trait_ref, pass_opt_t* opt)
{
  ast_t* default_method = ast_child(group);

  if(group_overrides_inherited(group))
    return merge_inherited_method(entity, default_method, method, trait_ref,
      opt);

  ast_t* guard = ast_childidx(method, 5);

  for(ast_t* m = ast_sibling(default_method); m != NULL; m = ast_sibling(m))
  {
    if(compare_signature_nodes(ast_childidx(m, 5), guard, COMPARE_GUARDS))
      return merge_inherited_method(entity, m, method, trait_ref, opt);
  }

  const char* name = ast_name(ast_childidx(method, 1));

  if(!check_behaviour_allowed(entity, trait_ref, method, name, opt))
    return false;

  ast_t* member = ast_append(group, method);
  adopt_group_member(entity, &member, trait_ref, opt);
  return true;
}


static bool add_method_from_trait(ast_t* entity, ast_t* method,
  ast_t* trait_ref, pass_opt_t* opt)
{
  const char* name = ast_name(ast_childidx(method, 1));
  ast_t* existing = find_method(entity, name);

  // A specialization and a default meet, one of them already in the type,
  // written or inherited, and the other from this trait: put the trait's
  // method in a group and add that group. The group takes the type's method
  // too, so a type's own default keeps a specialization it inherits.
  if((existing != NULL) && (ast_id(existing) != TK_METHODGROUP) &&
    ((ast_id(ast_childidx(existing, 5)) == TK_NONE) !=
      (ast_id(ast_childidx(method, 5)) == TK_NONE)))
  {
    ast_t* group = ast_from(method, TK_METHODGROUP);
    ast_append(group, method);
    bool ok = add_methodgroup_from_trait(entity, group, trait_ref, opt);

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
    {
      if(ast_id(ast_childidx(method, 5)) != TK_NONE)
        return add_specialization_to_group(entity, existing, method, trait_ref,
          opt);

      existing = ast_child(existing);
    }

    return merge_inherited_method(entity, existing, method, trait_ref, opt);
  }

  ast_t* local = add_method(entity, trait_ref, method, opt);

  if(local == NULL)
    return false;

  rescope_copied_method(&local, entity, opt);
  return true;
}


static bool add_methodgroup_from_trait(ast_t* entity, ast_t* group,
  ast_t* trait_ref, pass_opt_t* opt)
{
  pony_assert(ast_id(group) == TK_METHODGROUP);

  ast_t* default_method = ast_child(group);
  pony_assert(default_method != NULL);

  const char* method_name = ast_name(ast_childidx(default_method, 1));
  ast_t* existing = find_method(entity, method_name);

  if((existing != NULL) && (ast_id(existing) == TK_METHODGROUP))
  {
    // Semantic guard equality can require structural subtyping, which
    // depends on the completed traits pass.
    for(ast_t* m = default_method; m != NULL; m = ast_sibling(m))
    {
      if(!merge_inherited_method(entity, ast_child(existing), m, trait_ref,
        opt))
        return false;
    }

    return true;
  }


  for(ast_t* m = default_method; m != NULL; m = ast_sibling(m))
  {
    if(!check_behaviour_allowed(entity, trait_ref, m, method_name, opt))
      return false;
  }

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
    ast_t* match = default_method;
    ast_t* guard = ast_childidx(existing, 5);

    while((match != NULL) && !compare_signature_nodes(guard,
      ast_childidx(match, 5), COMPARE_GUARDS))
      match = ast_sibling(match);

    if((match != NULL) &&
      !merge_inherited_method(entity, existing, match, trait_ref, opt))
      return false;

    ast_swap(existing, group);
    symtab_replace(ast_get_symtab(entity), method_name, group, opt->strtab);

    if(match != NULL)
    {
      ast_swap(match, existing);
      ast_free_unattached(match);
    }
    else if(ast_id(guard) == TK_NONE)
    {
      // The type's default leads the group.
      ast_add(group, existing);
    }
    else
    {
      ast_add_sibling(default_method, existing);
    }
  }

  for(ast_t* m = ast_child(group); m != NULL; m = ast_sibling(m))
  {
    if(m != existing)
      adopt_group_member(entity, &m, trait_ref, opt);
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
      // names pass runs on a literal's methods only when the literal is
      // expanded, in whatever type the method was copied into, and on its
      // field initialisers when the refer pass reaches the literal. A name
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

          ast_append(reified_group, reified);
        }

        if(group_ok)
        {
          if(!add_methodgroup_from_trait(entity, reified_group, trait_ref, opt))
            r = false;
        }
        else
        {
          r = false;
        }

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
          if(!add_method_from_trait(entity, reified, trait_ref, opt))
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
static bool written_elsewhere(ast_t* method)
{
  method_t* info = (method_t*)ast_data(method);
  pony_assert(info != NULL);
  return !info->local_define;
}

static bool should_check_method_shadowing(ast_t* entity, ast_t* method,
  bool finished)
{
  if(ast_checkflag(method, AST_FLAG_SYNTHESIZED))
    return false;

  return finished ? (ast_data(method) == entity) : !written_elsewhere(method);
}

// Check the methods the entity declares for parameters and locals that shadow
// its members. Called after the entity's member table is complete (during
// trait_entity for non-primitives, and after add_comparable for primitives so
// synthesized eq/ne are included).
//
// set_scope (scope.c) suppresses method-vs-local conflicts during the scope
// pass and defers them here. Removing this check causes those conflicts to be
// silently accepted.
static bool check_member_shadowing(ast_t* entity, pass_opt_t* opt,
  bool finished)
{
  ast_t* members = ast_childidx(entity, 4);
  bool ok = true;

  for(ast_t* member = ast_child(members); member != NULL;
    member = ast_sibling(member))
  {
    if(is_method(member))
    {
      if(should_check_method_shadowing(entity, member, finished) &&
        !check_shadows_in_subtree(member, entity, false, true, opt))
        ok = false;
    }
    else if(ast_id(member) == TK_METHODGROUP)
    {
      for(ast_t* m = ast_child(member); m != NULL; m = ast_sibling(m))
      {
        if(should_check_method_shadowing(entity, m, finished) &&
          !check_shadows_in_subtree(m, entity, false, true, opt))
          ok = false;
      }
    }
  }

  return ok;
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
      for(ast_t* m = ast_child(p); m != NULL; m = ast_sibling(m))
      {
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

static astlist_t* carried_types(ast_t* entity, ast_t* trait, ast_t* method,
  astlist_t** entries, pass_opt_t* opt);
static void free_types(astlist_t* list);

// The provides entry of `entity` through which it takes `method` as written
// in `donor`.
static ast_t* provided_through(ast_t* entity, ast_t* method, ast_t* donor,
  pass_opt_t* opt)
{
  astlist_t* entries = NULL;
  astlist_t* types = carried_types(entity, donor, method, &entries, opt);
  ast_t* at = (entries != NULL) ?
    astlist_data(entries) : ast_child(ast_childidx(entity, 3));
  free_types(types);
  astlist_free(entries);
  return at;
}

ast_t* method_entity(ast_t* method)
{
  ast_t* members = ast_parent(method);

  if((members != NULL) && (ast_id(members) == TK_METHODGROUP))
    members = ast_parent(members);

  return (members != NULL) ? ast_parent(members) : NULL;
}

void note_provided_errors(ast_t* entity, ast_t* method, size_t since,
  pass_opt_t* opt)
{
  if(errors_get_count(opt->check.errors) == since)
    return;

  if(!method_written_in_trait(entity, method))
    return;

  ast_t* donor = (ast_t*)ast_data(method);
  ast_t* at = provided_through(entity, method, donor, opt);
  if(at == NULL)
    return;

  errors_add_provided_note(opt->check.errors, since, ast_source(at),
    ast_line(at), ast_pos(at),
    PROVIDED_NOTE_START "%s" PROVIDED_NOTE_INHERITED "%s from %s",
    ast_name(ast_childidx(method, 1)), provider_name(entity),
    ast_name(ast_child(donor)));
}

static bool is_trait_literal_class(ast_t* entity, pass_opt_t* opt)
{
  return ast_has_annotation(entity, ANON_TRAIT_ANNOTATION, opt->strtab);
}

// Mark each of `entity`'s methods that is written in another trait or
// interface: its signature and any body are checked there, and the checked
// method is attached after the expr pass.
static void mark_provided_methods(ast_t* entity, pass_opt_t* opt)
{
  ast_t* members = ast_childidx(entity, 4);

  for(ast_t* p = ast_child(members); p != NULL; p = ast_sibling(p))
  {
    if(is_method(p))
    {
      if(ast_data(p) != entity)
        ast_add_internal_annotation(p, PROVIDED_ANNOTATION, opt->strtab);
    } else if(ast_id(p) == TK_METHODGROUP) {
      for(ast_t* m = ast_child(p); m != NULL; m = ast_sibling(m))
      {
        if(ast_data(m) != entity)
          ast_add_internal_annotation(m, PROVIDED_ANNOTATION, opt->strtab);
      }
    }
  }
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

// A trait or interface keeps unchecked copies of the methods it is provided
// until the checked ones are attached. A call through it that supplies an
// argument can carry a copy's default in the method's type, with its
// references still bound. Clear them now.
static void unbind_provided_defaults(ast_t* entity, pass_opt_t* opt)
{
  ast_t* members = ast_childidx(entity, 4);

  for(ast_t* p = ast_child(members); p != NULL; p = ast_sibling(p))
  {
    ast_t* m = (ast_id(p) == TK_METHODGROUP) ? ast_child(p) : p;

    for(; m != NULL; m = (ast_id(p) == TK_METHODGROUP) ? ast_sibling(m) : NULL)
    {
      if(is_provided_method(m, opt))
        unbind_unchecked_defaults(ast_childidx(m, 3));
    }
  }
}

// A type holds its provided methods as signatures; their bodies are checked
// where they are written and attached after the expr pass. Drop the bodies
// the traits pass copied.
static void strip_provided_bodies(ast_t* entity)
{
  ast_t* members = ast_childidx(entity, 4);

  for(ast_t* p = ast_child(members); p != NULL; p = ast_sibling(p))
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

// The method of the trait or interface `ref` names that corresponds to
// `method`: the member with the same name and, in a method group, the same
// guard. NULL if there is none.
static ast_t* matching_member(ast_t* ref, ast_t* method, pass_opt_t* opt)
{
  ast_t* member = find_method((ast_t*)ast_data(ref),
    ast_name(ast_childidx(method, 1)));

  if((member == NULL) || (ast_id(member) != TK_METHODGROUP))
    return member;

  // The provider's guards are written with the provider's type arguments,
  // so compare each specialization's guard reified with them.
  for(ast_t* m = ast_child(member); m != NULL; m = ast_sibling(m))
  {
    ast_t* guard = reify_from_trait(ast_childidx(m, 5), ref, opt);
    bool same = (guard != NULL) &&
      compare_signature_nodes(guard, ast_childidx(method, 5), COMPARE_GUARDS);
    ast_free_unattached(guard);

    if(same)
      return m;
  }

  return NULL;
}

// The method of `trait_ref`'s trait that `method`, a provided method, is
// taken from: the corresponding member, written in the same type as `method`.
// That member can be abstract.
static ast_t* provided_member(ast_t* trait_ref, ast_t* method,
  pass_opt_t* opt)
{
  ast_t* member = matching_member(trait_ref, method, opt);

  if((member == NULL) || (ast_data(member) != ast_data(method)))
    return NULL;

  return member;
}

// The member provided_member finds, when it has a body.
static ast_t* provided_body_member(ast_t* trait_ref, ast_t* method,
  pass_opt_t* opt)
{
  ast_t* member = provided_member(trait_ref, method, opt);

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
  pass_opt_t* opt)
{
  ast_t* member = matching_member(ref, method, opt);
  return (member == NULL) || (ast_data(member) == trait);
}

// Add to `found` each type `trait` has as a provided type of `type`, with type
// arguments composed down the provides lists, once per set of type arguments,
// along the paths that carry `method` as written in `trait` to `type`. For each
// type added, `entry` is added to `entries`. `seen` holds the traits already
// walked, with their arguments, so a trait reached along several paths is
// walked once.
static void collect_carried(ast_t* type, ast_t* entry, ast_t* trait,
  ast_t* method, astlist_t** found, astlist_t** entries, astlist_t** seen,
  pass_opt_t* opt)
{
  ast_t* def = (ast_t*)ast_data(type);

  if(def == NULL)
    return;

  if(def == trait)
  {
    if(!holds_same_type(*found, type, opt))
    {
      *found = astlist_append(*found, ast_dup(type));
      *entries = astlist_append(*entries, entry);
    }

    return;
  }

  if(((ast_id(def) != TK_TRAIT) && (ast_id(def) != TK_INTERFACE)) ||
    !carries_method_of(type, trait, method, opt) ||
    holds_same_type(*seen, type, opt))
    return;

  *seen = astlist_push(*seen, ast_dup(type));

  for(ast_t* child = ast_child(ast_childidx(def, 3)); child != NULL;
    child = ast_sibling(child))
  {
    ast_t* composed = reify(child, ast_childidx(def, 1), ast_childidx(type, 2),
      opt, true);
    collect_carried(composed, entry, trait, method, found, entries, seen,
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

// The distinct types `trait` has as a provided type of `entity`, along the
// paths that carry `method` as written in `trait` to `entity`, in provides
// order. These are the sets of type arguments under which `entity` takes
// that method. When `entries` isn't NULL, it gets the entry of
// `entity`'s provides list each type was first found through, in the same
// order. The caller frees the types with free_types and the entries with
// astlist_free.
static astlist_t* carried_types(ast_t* entity, ast_t* trait, ast_t* method,
  astlist_t** entries, pass_opt_t* opt)
{
  astlist_t* found = NULL;
  astlist_t* found_entries = NULL;
  astlist_t* seen = NULL;

  for(ast_t* ref = ast_child(ast_childidx(entity, 3)); ref != NULL;
    ref = ast_sibling(ref))
    collect_carried(ref, ref, trait, method, &found, &found_entries, &seen,
      opt);

  free_types(seen);

  if(entries != NULL)
    *entries = found_entries;
  else
    astlist_free(found_entries);

  return found;
}

// The type `trait` has as a provided type of the type that `method` belongs to,
// along a path that carries `method` as written in `trait`, or NULL
// if there is none. When there is more than one, the first in provides order.
static ast_t* carried_type_of(ast_t* entity, ast_t* trait, ast_t* method,
  pass_opt_t* opt)
{
  astlist_t* types = carried_types(entity, trait, method, NULL, opt);
  ast_t* first = (types != NULL) ? ast_dup(astlist_data(types)) : NULL;
  free_types(types);
  return first;
}

// Whether a trait or interface `entity` provides itself takes `trait`'s body
// for `method` under more than one set of type arguments, and so gets the
// error about it.
static bool provided_differently_below(ast_t* entity, ast_t* trait,
  ast_t* method, pass_opt_t* opt)
{
  for(ast_t* ref = ast_child(ast_childidx(entity, 3)); ref != NULL;
    ref = ast_sibling(ref))
  {
    ast_t* def = (ast_t*)ast_data(ref);

    if((def == NULL) ||
      ((ast_id(def) != TK_TRAIT) && (ast_id(def) != TK_INTERFACE)) ||
      !carries_method_of(ref, trait, method, opt))
      continue;

    astlist_t* types = carried_types(def, trait, method, NULL, opt);
    bool differs = astlist_length(types) > 1;
    free_types(types);

    if(differs)
      return true;
  }

  return false;
}

// Whether `entity` itself gets the error for taking `trait`'s body for
// `method` under more than one set of type arguments.
static bool reports_two_sets(ast_t* entity, ast_t* trait, ast_t* method,
  pass_opt_t* opt)
{
  astlist_t* types = carried_types(entity, trait, method, NULL, opt);
  bool two = (astlist_length(types) > 1) &&
    (provided_body_member(astlist_data(types), method, opt) != NULL);
  free_types(types);
  return two && !provided_differently_below(entity, trait, method, opt);
}

// The number of `entity`'s methods other than `method` that also take a body
// from `trait` and get the error that `entity` takes it under more than one
// set of type arguments.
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
        (ast_id(ast_childidx(m, 7)) != TK_NONE))
        continue;

      if(reports_two_sets(entity, trait, m, opt))
        count++;
    }
  }

  return count;
}

// `reported` holds the traits for which `entity` has already had the error
// for taking a body under more than one set of type arguments, so each trait
// gets one such error at `entity`, however many of its methods `entity`
// takes.
static bool attach_body(ast_t* entity, ast_t* method, astlist_t** reported,
  pass_opt_t* opt)
{
  // The method is the one written in the trait it came from, checked there
  // once, with that trait's type arguments as this type provides it.
  ast_t* written_in = (ast_t*)ast_data(method);
  const char* name = ast_name(ast_childidx(method, 1));
  astlist_t* entries = NULL;
  astlist_t* types = (written_in != NULL) ?
    carried_types(entity, written_in, method, &entries, opt) : NULL;
  ast_t* trait_ref = (types != NULL) ? astlist_data(types) : NULL;

  // A trait or interface can take an abstract method, and then takes only its
  // checked signature. A concrete type defines each method whose trait method
  // is abstract, so every method it takes from a trait has a body there.
  ast_t* member = NULL;

  if(trait_ref != NULL)
    member = is_concrete_entity(entity) ?
      provided_body_member(trait_ref, method, opt) :
      provided_member(trait_ref, method, opt);

  if(member == NULL)
  {
    free_types(types);
    astlist_free(entries);

    if(is_concrete_entity(entity))
    {
      ast_error(opt->check.errors, method,
        "internal error: no body found for provided method '%s'", name);
      return false;
    }

    return true;
  }

  // The body was checked once, in its trait. Under two different sets of the
  // trait's type arguments it can mean two different things, and taking
  // either would depend on the order of the provides list, so the type has to
  // define the method itself. An abstract method has no body, and a trait or
  // interface takes its signature from the first set.
  if((astlist_length(types) > 1) &&
    (ast_id(ast_childidx(member, 7)) != TK_NONE))
  {
    // When a trait or interface this type provides is itself provided the
    // trait twice, the error is reported for that trait or interface only.
    if(!provided_differently_below(entity, written_in, method, opt) &&
      (astlist_find(*reported, written_in) == NULL))
    {
      *reported = astlist_push(*reported, written_in);
      ast_t* a = astlist_data(types);
      ast_t* b = astlist_data(astlist_next(types));
      ast_error(opt->check.errors, ast_childidx(entity, 3),
        "%s can't take %s's method '%s' under two sets of type arguments, "
        "%s and %s", provider_name(entity), ast_name(ast_child(written_in)),
        ast_name(ast_childidx(method, 1)),
        ast_print_type_no_cap(a, opt->strtab),
        ast_print_type_no_cap(b, opt->strtab));
      astlist_t* t = types;
      astlist_t* e = entries;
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

    free_types(types);
    astlist_free(entries);
    return false;
  }

  ast_t* reified = reify_provides_type(entity, member, trait_ref, true, opt);
  free_types(types);
  astlist_free(entries);

  if(reified == NULL)
    return false;

  // The signature the traits pass gave the type came from a method that
  // had not been checked. Take the checked method's parameters, result,
  // guard and body into the method node the type's own code already refers
  // to. Code checked against the signature also refers to the method's own
  // type parameters, so those stay, and the checked parts are pointed at
  // them in place of the checked method's.
  static const size_t taken[] = {3, 4, 5, 7};
  for(size_t i = 0; i < sizeof(taken) / sizeof(taken[0]); i++)
  {
    ast_t* from = ast_childidx(reified, taken[i]);
    ast_t* to = ast_childidx(method, taken[i]);
    graft_body_typeparams(from, ast_childidx(reified, 2),
      ast_childidx(method, 2), opt);
    ast_swap(from, ast_from(from, TK_NONE));
    ast_replace(&to, from);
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
      def = (index >= 0) ?
        ast_childidx(ast_childidx(method, 2), (size_t)index) : NULL;
    }

    if(def != NULL)
      ast_set(method, sym->name, def, sym->status, true, opt->strtab);
  }

  ast_free_unattached(reified);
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

static ast_t* provided_source_member(ast_t* method, bool need_body,
  pass_opt_t* opt)
{
  ast_t* entity = method_entity(method);
  ast_t* written_in = (ast_t*)ast_data(method);

  if((entity == NULL) || (written_in == NULL) || (written_in == entity) ||
    !is_provided_method(method, opt))
    return NULL;

  ast_t* trait_ref = carried_type_of(entity, written_in, method, opt);

  if(trait_ref == NULL)
    return NULL;

  ast_t* member = need_body ? provided_body_member(trait_ref, method, opt) :
    provided_member(trait_ref, method, opt);
  ast_free_unattached(trait_ref);
  return member;
}

ast_t* provided_source(ast_t* method, pass_opt_t* opt)
{
  return provided_source_member(method, true, opt);
}

ast_t* provided_signature_source(ast_t* method, pass_opt_t* opt)
{
  return provided_source_member(method, false, opt);
}

bool take_provided_default(ast_t* method, ast_t* param, pass_opt_t* opt)
{
  ast_t* member = provided_signature_source(method, opt);

  if(member == NULL)
    return false;

  ast_t* entity = method_entity(method);
  ast_t* trait_ref = carried_type_of(entity, (ast_t*)ast_data(method), method,
    opt);

  if(trait_ref == NULL)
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

  size_t before = errors_get_count(opt->check.errors);
  ast_error(opt->check.errors, value,
    "a struct can't inherit a method that uses 'this' as a value");
  note_provided_errors(entity, method, before, opt);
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

// Keep a closed copy of each method of a trait or interface, taken once its
// methods are complete and their names bound where written, before any check
// of them. Every type that provides the trait takes its signatures from
// these, so each compares the same text.
static void make_templates(ast_t* entity)
{
  ast_t* members = ast_childidx(entity, 4);

  for(ast_t* p = ast_child(members); p != NULL; p = ast_sibling(p))
  {
    ast_t* m = (ast_id(p) == TK_METHODGROUP) ? ast_child(p) : p;

    for(; m != NULL; m = (ast_id(p) == TK_METHODGROUP) ? ast_sibling(m) : NULL)
    {
      if(is_method(m))
        program_set_template(entity, m, ast_dup_closed(m));
    }
  }
}

// The trait method a provided method is copied from: its template, taken
// before any check of it, so every provider compares the same text. A trait
// whose methods are not complete has no templates.
static ast_t* provided_template(ast_t* member)
{
  ast_t* template_method = program_template(member, member);
  return (template_method != NULL) ? template_method : member;
}

// Add provided methods to the given entity.
static bool trait_entity(ast_t* entity, pass_opt_t* opt)
{
  pony_assert(entity != NULL);

  int state = ast_checkflag(entity,
    AST_FLAG_RECURSE_1 | AST_FLAG_DONE_1 | AST_FLAG_ERROR_1);

  // Check for recursive definitions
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
    ((ast_id(entity) == TK_PRIMITIVE) ||
      check_member_shadowing(entity, opt, false)) &&
    check_concrete_bodies(entity, opt);

  r = finish_methods(entity, opt, r);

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
      ast_t* def = (ast_t*)ast_data(f_type);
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
          ID("that")
          NODE(TK_NOMINAL, NONE TREE(id) TREE(typeargs) NONE NONE)
          NONE))
      NODE(TK_NOMINAL, NONE ID("Bool") NONE NONE NONE)
      NONE
      NONE
      NODE(TK_SEQ,
        NODE(cmp_op,
          NODE(TK_THIS)
          NODE(TK_REFERENCE, ID("that"))))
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


// Add eq() and ne() functions to the given primitive and check member
// shadowing now that its member table is complete.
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

  ast_result_t eq_res = add_comparable_method(ast, members, id, typeargs,
    "eq", TK_IS, opt);
  ast_result_t ne_res = AST_OK;

  if(eq_res != AST_FATAL)
    ne_res = add_comparable_method(ast, members, id, typeargs,
      "ne", TK_ISNT, opt);

  ast_free_unattached(typeargs);

  if((eq_res == AST_FATAL) || (ne_res == AST_FATAL))
    return AST_FATAL;

  ast_result_t res = ((eq_res == AST_ERROR) || (ne_res == AST_ERROR)) ?
    AST_ERROR : AST_OK;

  if(!check_member_shadowing(ast, opt, true))
    res = AST_ERROR;

  return res;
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
