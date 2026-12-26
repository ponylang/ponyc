#include "typealias.h"
#include "viewpoint.h"
#include "alias.h"
#include "cap.h"
#include "reify.h"
#include "typeparam.h"
#include "../ast/id.h"
#include "../ast/source.h"
#include "../ast/token.h"
#include "../pkg/program.h"
#include "../../libponyrt/ds/fun.h"
#include "../../libponyrt/ds/hash.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <stdio.h>
#include <string.h>

// typealias_cap_typeparam_name must reach every position this writes a
// capability to, directly and through the `blocking` path kinds it reads for
// nested alias references. If it misses one, the flatten pass accepts a
// capability set on an alias to a type parameter, which can't be recorded as
// a change. flatten.c's in_enclosing_arrow_or_alias must also cover the
// positions this descends into: the flatten pass keeps a viewpoint there
// unreduced, so that the capability applies under it.
static void apply_cap_to_type(ast_t** astp, token_id tcap, token_id teph,
  ast_t* pos, ast_t* typeparams, ast_t* typeargs)
{
  pony_assert(tcap != TK_NONE);
  ast_t* type = *astp;

  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      ast_t* child = ast_child(type);

      while(child != NULL)
      {
        ast_t* next = ast_sibling(child);
        apply_cap_to_type(&child, tcap, teph, pos, typeparams, typeargs);
        child = next;
      }
      return;
    }

    case TK_TUPLETYPE:
      // A capability doesn't reach the elements of a tuple written in the
      // alias body, so a ! or ^ applies to each element as it does without a
      // capability: to the element with the type arguments in place. A tuple
      // type argument gets the capability on each element, when reification
      // replays it on the type parameter.
      if(teph != TK_NONE)
      {
        ast_t* child = ast_child(type);

        while(child != NULL)
        {
          ast_t* next = ast_sibling(child);
          // Reduce arrows before apply_modifier so `!`/`^` applies to the
          // adapted capability rather than leaving the arrow left side intact.
          ast_t* r_child = reify(child, typeparams, typeargs, NULL, true);
          ast_t* m_child = apply_modifier(r_child, teph, NULL);

          if(m_child != r_child)
            ast_free_unattached(r_child);

          ast_replace(&child, m_child);
          child = next;
        }
      }
      return;

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
      // The alias's capability is a change to the type it names.
      type_convert(type, CAPENTRY_ALIAS, tcap, tcap, TK_NONE, type_eph(type),
        pos);

      if(teph != TK_NONE)
        type_set_eph(type, teph);

      return;

    case TK_TYPEALIASREF:
    {
      // An alias reference never holds recorded changes: it is unfolded
      // before any change is made to it. Its capability is where it starts.
      AST_GET_CHILDREN(type, ref_id, ref_typeargs, ref_cap, ref_eph);
      token_id kept = ast_id(ref_eph);

      if((teph != TK_NONE) || (ast_id(ref_cap) != TK_NONE) ||
        (kept == TK_NONE))
      {
        type_set_start_cap(type, tcap);

        if(teph != TK_NONE)
          type_set_eph(type, teph);

        return;
      }

      // The body keeps a `^` or `!` written without a capability on this
      // reference. As on a type parameter, the capability applies first, and
      // the kept modifier then applies to the result (apply_modifier). This
      // needs the type arguments in place, with arrows reduced before
      // apply_modifier runs.
      ast_t* r_ref = reify(type, typeparams, typeargs, NULL, true);
      type_set_start_cap(r_ref, tcap);
      type_set_eph(r_ref, TK_NONE);
      ast_t* unfolded = typealias_unfold(r_ref);
      ast_free_unattached(r_ref);

      if(unfolded == NULL)
      {
        type_set_start_cap(type, tcap);
        return;
      }

      ast_t* modified = apply_modifier(unfolded, kept, NULL);

      if(modified != unfolded)
        ast_free_unattached(unfolded);

      ast_replace(astp, modified);
      return;
    }

    case TK_ARROW:
      // A viewpoint written in the alias body applies on top of the
      // capability, as it does on a type parameter with a written
      // capability, so the result doesn't depend on what a type argument
      // makes the viewpoint's left side. A viewpoint in a type argument is
      // reduced first, and the capability replaces what it gives
      // (typeparam_apply_series).
    {
      ast_t* right = ast_childidx(type, 1);
      apply_cap_to_type(&right, tcap, teph, pos, typeparams, typeargs);
      return;
    }

    default: {}
  }
}

// Whether a union or intersection in `type` is directly in another one of the
// same kind.
static bool has_nested_members(ast_t* type)
{
  token_id id = ast_id(type);

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    if((((id == TK_UNIONTYPE) || (id == TK_ISECTTYPE)) &&
      (ast_id(child) == id)) || has_nested_members(child))
      return true;
  }

  return false;
}

// Puts the members of each union or intersection that is directly in another
// one of the same kind into the outer one, as the flatten pass does.
static void merge_nested_members(ast_t* type)
{
  token_id id = ast_id(type);
  bool merges = (id == TK_UNIONTYPE) || (id == TK_ISECTTYPE);
  ast_t* child = ast_child(type);

  while(child != NULL)
  {
    if(!merges || (ast_id(child) != id))
    {
      merge_nested_members(child);
      child = ast_sibling(child);
      continue;
    }

    ast_t* first = ast_pop(child);
    ast_t* last = child;
    ast_t* member;

    while((member = ast_pop(child)) != NULL)
      last = ast_add_sibling(last, member);

    // `first` can hold nested members too, so go on with it.
    ast_replace(&child, first);
  }
}

// One step of an unfold. A capability, and a `^` or `!` written with it,
// apply to the alias body before reification. A type parameter in the body
// records the capability as a change, and reification replays the change on
// the type argument, applying it to each element when the type argument is a
// tuple, as it does for any other change. A `^` or `!` written without a
// capability applies to the whole expansion (apply_modifier), so this leaves
// it for typealias_unfold, which applies it once the chain reaches a type
// that isn't an alias. When the body is itself a reference that keeps such a
// modifier, the capability goes on that reference and its modifier is
// returned in `kept`, for typealias_unfold to apply in the same way.
// If the flatten pass hasn't visited the body, (A & B & C) is still
// ((A & B) & C). The result has one list of members, because a member that is
// an intersection itself counts as one member, such as an unfolded alias.
static ast_t* unfold_one(ast_t* typealiasref, token_id* kept,
  bool defer_arrows)
{
  ast_t* def = (ast_t*)ast_data(typealiasref);
  pony_assert(def != NULL);
  pony_assert(ast_id(def) == TK_TYPE);

  AST_GET_CHILDREN(typealiasref, id, typeargs, cap, eph);
  AST_GET_CHILDREN(def, alias_id, typeparams, def_cap, provides);

  ast_t* alias_body = ast_child(provides);
  pony_assert(alias_body != NULL);
  *kept = TK_NONE;

  ast_t* merged = NULL;

  if(has_nested_members(alias_body))
  {
    merged = ast_dup(alias_body);
    merge_nested_members(merged);
    alias_body = merged;
  }

  if(ast_id(cap) == TK_NONE)
  {
    ast_t* r_alias = defer_arrows ?
      reify_defer_arrows(alias_body, typeparams, typeargs, NULL, true) :
      reify(alias_body, typeparams, typeargs, NULL, true);
    ast_free_unattached(merged);
    return r_alias;
  }

  if((ast_id(eph) == TK_NONE) && (ast_id(alias_body) == TK_TYPEALIASREF))
  {
    AST_GET_CHILDREN(alias_body, body_id, body_typeargs, body_cap, body_eph);

    if((ast_id(body_cap) == TK_NONE) && (ast_id(body_eph) != TK_NONE))
    {
      ast_t* r_ref = defer_arrows ?
        reify_defer_arrows(alias_body, typeparams, typeargs, NULL, true) :
        reify(alias_body, typeparams, typeargs, NULL, true);
      *kept = ast_id(body_eph);
      type_set_start_cap(r_ref, ast_id(cap));
      type_set_eph(r_ref, TK_NONE);
      ast_free_unattached(merged);
      return r_ref;
    }
  }

  ast_t* body = (merged != NULL) ? merged : ast_dup(alias_body);
  apply_cap_to_type(&body, ast_id(cap), ast_id(eph), cap, typeparams,
    typeargs);
  ast_t* r_alias = defer_arrows ?
    reify_defer_arrows(body, typeparams, typeargs, NULL, true) :
    reify(body, typeparams, typeargs, NULL, true);
  ast_free_unattached(body);
  return r_alias;
}

// The `^` or `!` that typealias_unfold applies to a reference's expansion.
static token_id bare_modifier(ast_t* typealiasref)
{
  AST_GET_CHILDREN(typealiasref, id, typeargs, cap, eph);

  if(ast_id(cap) != TK_NONE)
    return TK_NONE;

  return ast_id(eph);
}

// The alias references (links) that the unfolds in progress on this thread
// have reached, grouped by definition, each with the chain that reached it.
// typealias_unfold uses them to find a cycle in its own chain, and
// typealias_unfolding to find a reference whose unfold is in progress.
// Grouping by definition keeps both lookups proportional to the links that
// share a definition, so a long chain of distinct aliases unfolds in linear
// time.
typedef struct unfold_def_t
{
  ast_t* def;
  // Copies, because typealias_unfold frees each reference in its chain when
  // it moves to the next one.
  ast_t** links;
  size_t* chains;
  size_t count;
  size_t cap;
} unfold_def_t;

static size_t unfold_def_hash(unfold_def_t* u)
{
  return ponyint_hash_ptr(u->def);
}

static bool unfold_def_cmp(unfold_def_t* a, unfold_def_t* b)
{
  return a->def == b->def;
}

static void unfold_def_free(unfold_def_t* u)
{
  pony_assert(u->count == 0);

  if(u->cap > 0)
  {
    ponyint_pool_free_size(u->cap * sizeof(ast_t*), u->links);
    ponyint_pool_free_size(u->cap * sizeof(size_t), u->chains);
  }

  POOL_FREE(unfold_def_t, u);
}

DECLARE_HASHMAP(unfold_defs, unfold_defs_t, unfold_def_t);
DEFINE_HASHMAP(unfold_defs, unfold_defs_t, unfold_def_t, unfold_def_hash,
  unfold_def_cmp, unfold_def_free);

static __pony_thread_local unfold_defs_t unfolding;
static __pony_thread_local size_t unfold_depth;

typedef struct same_tree_env_t
{
  const type_tree_hook_t* hook;
} same_tree_env_t;

static bool same_tree_type(ast_t* a, ast_t* b, void* env)
{
  same_tree_env_t* e = (same_tree_env_t*)env;
  return type_same_tree_hooked(a, b, e->hook);
}

bool type_same_tree_hooked(ast_t* a, ast_t* b, const type_tree_hook_t* hook)
{
  if(ast_id(a) != ast_id(b))
    return false;

  if((ast_id(a) == TK_ID) && (ast_name(a) != ast_name(b)))
    return false;

  // The same name can refer to different definitions in different packages.
  switch(ast_id(a))
  {
    case TK_TYPEPARAMREF:
    {
      bool same;

      if((hook != NULL) && hook->same(a, b, &same, hook->env))
        return same;

      if(ast_data(a) != ast_data(b))
        return false;
      break;
    }

    case TK_NOMINAL:
    case TK_TYPEALIASREF:
      if(ast_data(a) != ast_data(b))
        return false;
      break;

    case TK_ARROW:
    {
      same_tree_env_t env = {hook};

      if(!viewpoint_arrow_same_marks(a, b, same_tree_type, &env))
        return false;
      break;
    }

    case TK_CAPENTRY:
      // A recorded capability change keeps its value in the node itself.
      if(!cap_entry_same(a, b))
        return false;
      break;

    default: {}
  }

  ast_t* ca = ast_child(a);
  ast_t* cb = ast_child(b);

  while((ca != NULL) && (cb != NULL))
  {
    if(!type_same_tree_hooked(ca, cb, hook))
      return false;

    ca = ast_sibling(ca);
    cb = ast_sibling(cb);
  }

  return (ca == NULL) && (cb == NULL);
}

bool type_same_tree(ast_t* a, ast_t* b)
{
  return type_same_tree_hooked(a, b, NULL);
}

static unfold_def_t* unfolding_get(ast_t* def)
{
  if(unfold_depth == 0)
    return NULL;

  unfold_def_t key;
  key.def = def;
  size_t index = HASHMAP_UNKNOWN;
  return unfold_defs_get(&unfolding, &key, &index);
}

// Whether a link reached by the unfold `chain` (or by any unfold, for
// SIZE_MAX) names the same definition with the same type arguments as
// `typealiasref`.
static bool unfolding_contains(ast_t* typealiasref, size_t chain)
{
  unfold_def_t* u = unfolding_get((ast_t*)ast_data(typealiasref));

  if(u == NULL)
    return false;

  ast_t* typeargs = ast_childidx(typealiasref, 1);

  for(size_t i = 0; i < u->count; i++)
  {
    if(((chain == SIZE_MAX) || (u->chains[i] == chain)) &&
      type_same_tree(ast_childidx(u->links[i], 1), typeargs))
      return true;
  }

  return false;
}

static unfold_def_t* unfolding_push(ast_t* typealiasref, size_t chain)
{
  ast_t* def = (ast_t*)ast_data(typealiasref);
  unfold_def_t* u = unfolding_get(def);

  if(u == NULL)
  {
    u = POOL_ALLOC(unfold_def_t);
    memset(u, 0, sizeof(unfold_def_t));
    u->def = def;
    unfold_defs_put(&unfolding, u);
  }

  if(u->count == u->cap)
  {
    size_t new_cap = (u->cap == 0) ? 4 : (u->cap * 2);
    ast_t** links = (ast_t**)ponyint_pool_alloc_size(new_cap * sizeof(ast_t*));
    size_t* chains = (size_t*)ponyint_pool_alloc_size(
      new_cap * sizeof(size_t));

    if(u->cap > 0)
    {
      memcpy(links, u->links, u->count * sizeof(ast_t*));
      memcpy(chains, u->chains, u->count * sizeof(size_t));
      ponyint_pool_free_size(u->cap * sizeof(ast_t*), u->links);
      ponyint_pool_free_size(u->cap * sizeof(size_t), u->chains);
    }

    u->links = links;
    u->chains = chains;
    u->cap = new_cap;
  }

  u->links[u->count] = ast_dup(typealiasref);
  u->chains[u->count] = chain;
  u->count++;
  return u;
}

// Mark each private type an alias unfolds to with the position of the alias
// reference: the text that named it, through the alias. The mark is the
// nominal's optional seventh child, kept from an earlier mark if there is one.
static void stamp_private_types(ast_t* type, ast_t* typealiasref)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
    {
      if(!is_name_private(ast_name(ast_childidx(type, 1))) ||
        (ast_childcount(type) >= 7))
        return;

      if(ast_childcount(type) == 5)
        ast_append(type, ast_from(typealiasref, TK_NONE));

      ast_append(type, ast_from(typealiasref, TK_NONE));
      return;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
        stamp_private_types(c, typealiasref);
      return;

    default: {}
  }
}

size_t type_tree_hash_hooked(ast_t* ast, const type_tree_hook_t* hook)
{
  size_t h = ponyint_hash_size((size_t)ast_id(ast));

  switch(ast_id(ast))
  {
    case TK_ID:
      h ^= ponyint_hash_ptr(ast_name(ast));
      break;

    case TK_TYPEPARAMREF:
    {
      size_t ref_hash;

      if((hook != NULL) && hook->hash(ast, &ref_hash, hook->env))
        return h ^ ref_hash;

      h ^= ponyint_hash_ptr(ast_data(ast));
      break;
    }

    case TK_NOMINAL:
    case TK_TYPEALIASREF:
      h ^= ponyint_hash_ptr(ast_data(ast));
      break;

    default: {}
  }

  for(ast_t* c = ast_child(ast); c != NULL; c = ast_sibling(c))
    h = (h * 31) + type_tree_hash_hooked(c, hook);

  return h;
}

size_t type_tree_hash(ast_t* ast)
{
  return type_tree_hash_hooked(ast, NULL);
}

// The unfolds that the outermost unfold in progress on this thread has
// produced for non-deferred unfolds (`typealias_unfold`), keyed by reference.
// A non-deferred unfold's result depends only on the reference: a reification
// inside it compares a union member whose unfold is in progress as written,
// and that gives the same answer as comparing its unfold (same_member in
// reify.c). `typealias_unfold_defer_arrows` bypasses this memo so deferred
// arrow ASTs are never cached for normal callers.
typedef struct unfold_memo_entry_t
{
  ast_t* ref;
  size_t hash;
  ast_t* unfolded;
} unfold_memo_entry_t;

static size_t unfold_memo_hash(unfold_memo_entry_t* e)
{
  return e->hash;
}

static bool unfold_memo_cmp(unfold_memo_entry_t* a, unfold_memo_entry_t* b)
{
  return (a->hash == b->hash) && type_same_tree(a->ref, b->ref);
}

static void unfold_memo_free(unfold_memo_entry_t* e)
{
  ast_free(e->ref);

  if(e->unfolded != NULL)
    ast_free_unattached(e->unfolded);

  POOL_FREE(unfold_memo_entry_t, e);
}

DECLARE_HASHMAP(unfold_memo_map, unfold_memo_map_t, unfold_memo_entry_t);
DEFINE_HASHMAP(unfold_memo_map, unfold_memo_map_t, unfold_memo_entry_t,
  unfold_memo_hash, unfold_memo_cmp, unfold_memo_free);

static __pony_thread_local unfold_memo_map_t unfold_memo;

bool is_lambda_type_def(ast_t* def)
{
  return (def != NULL) && (ast_id(def) == TK_INTERFACE) &&
    (ast_name(ast_child(def))[0] == '$');
}

static size_t reached_hash(ast_t* def)
{
  return ponyint_hash_ptr(def);
}

static bool reached_cmp(ast_t* a, ast_t* b)
{
  return a == b;
}

// A set of definitions, which the program owns.
DECLARE_HASHMAP(reached_defs, reached_defs_t, ast_t);
DEFINE_HASHMAP(reached_defs, reached_defs_t, ast_t, reached_hash, reached_cmp,
  NULL);

// Add the type aliases and lambda types that `node` names to `reached`, and the
// new ones to `work`.
static void reach_defs(ast_t* node, reached_defs_t* reached, astlist_t** work)
{
  if((ast_id(node) == TK_TYPEALIASREF) || (ast_id(node) == TK_NOMINAL))
  {
    ast_t* def = (ast_t*)ast_data(node);
    size_t index = HASHMAP_UNKNOWN;

    if(((ast_id(node) == TK_TYPEALIASREF) || is_lambda_type_def(def)) &&
      (reached_defs_get(reached, def, &index) == NULL))
    {
      reached_defs_put(reached, def);
      *work = astlist_push(*work, def);
    }
  }

  for(ast_t* child = ast_child(node); child != NULL; child = ast_sibling(child))
    reach_defs(child, reached, work);
}

bool typealias_is_recursive(ast_t* def)
{
  pony_assert(ast_id(def) == TK_TYPE);

  reached_defs_t reached;
  reached_defs_init(&reached, 8);
  astlist_t* work = NULL;
  size_t index = HASHMAP_UNKNOWN;
  reach_defs(ast_childidx(def, 3), &reached, &work);

  while((work != NULL) && (reached_defs_get(&reached, def, &index) == NULL))
  {
    ast_t* next;
    work = astlist_pop(work, &next);
    // The body of an alias, or the members of a lambda type's interface. The
    // interface also has a copy of the type parameters around the lambda type,
    // and their constraints aren't part of an alias's body.
    reach_defs(ast_childidx(next, (ast_id(next) == TK_TYPE) ? 3 : 4),
      &reached, &work);
    index = HASHMAP_UNKNOWN;
  }

  index = HASHMAP_UNKNOWN;
  bool recursive = reached_defs_get(&reached, def, &index) != NULL;
  astlist_free(work);
  reached_defs_destroy(&reached);
  return recursive;
}

// Whether an unfold that keeps recursive aliases stops at `type`.
static bool is_recursive_ref(ast_t* type)
{
  return (ast_id(type) == TK_TYPEALIASREF) &&
    typealias_is_recursive((ast_t*)ast_data(type));
}

// Apply a `^` or `!` written without a capability to a reference that an unfold
// stops at. Returns false if the reference can't be written with it.
static bool modify_ref(ast_t* typealiasref, token_id modifier)
{
  if(modifier == TK_NONE)
    return true;

  AST_GET_CHILDREN(typealiasref, id, typeargs, cap, eph);

  if((ast_id(cap) != TK_NONE) || (ast_id(eph) != TK_NONE))
    return false;

  type_set_eph(typealiasref, modifier);
  return true;
}

static ast_t* typealias_unfold_impl(ast_t* typealiasref, bool defer_arrows,
  bool keep_recursive)
{
  pony_assert(ast_id(typealiasref) == TK_TYPEALIASREF);
  pony_assert(!defer_arrows || !keep_recursive);

  // Bare `!`/`^` modifiers must apply to reduced types so arrow viewpoints are
  // resolved before aliasing or consuming.
  if(defer_arrows && (bare_modifier(typealiasref) != TK_NONE))
    defer_arrows = false;

  // A chain that reaches the same definition with the same type arguments
  // twice is a cycle. A nested use of the same alias, as in `Id[Id[A]]`,
  // reaches it with other type arguments.
  if(unfold_depth == 0)
  {
    unfold_defs_init(&unfolding, 8);
    unfold_memo_map_init(&unfold_memo, 8);
  }

  unfold_memo_entry_t key;
  key.ref = typealiasref;
  key.hash = 0;
  bool use_memo = !defer_arrows && !keep_recursive;

  if(use_memo)
  {
    key.hash = type_tree_hash(typealiasref);
    size_t memo_index = HASHMAP_UNKNOWN;
    unfold_memo_entry_t* known = unfold_memo_map_get(&unfold_memo, &key,
      &memo_index);

    if(known != NULL)
    {
      ast_t* r = (known->unfolded != NULL) ? ast_dup(known->unfolded) : NULL;

      if(unfold_depth == 0)
      {
        unfold_defs_destroy(&unfolding);
        unfold_memo_map_destroy(&unfold_memo);
      }

      if(r != NULL)
        stamp_private_types(r, typealiasref);

      return r;
    }
  }

  size_t chain = unfold_depth++;

  // The definitions whose links this chain pushed, in order, so that the
  // links can be popped when the chain ends. Bounded by chain length.
  size_t cap = 8;
  size_t count = 0;
  unfold_def_t** pushed = (unfold_def_t**)ponyint_pool_alloc_size(
    cap * sizeof(unfold_def_t*));
  pushed[count++] = unfolding_push(typealiasref, chain);

  // The bare `^` and `!` of the chain's references, outermost first. They
  // apply to the expansion once the chain reaches a type that isn't an
  // alias, innermost first.
  size_t mod_cap = 8;
  size_t mod_count = 0;
  token_id* mods = (token_id*)ponyint_pool_alloc_size(
    mod_cap * sizeof(token_id));
  mods[mod_count++] = bare_modifier(typealiasref);

  token_id kept;
  ast_t* r_alias = unfold_one(typealiasref, &kept, defer_arrows);

  // If the head is itself a TK_TYPEALIASREF (chained alias like
  // `type A is B; type B is (U64, U64)`), unfold transitively until
  // the head is a non-alias. Termination: PASS_TYPEALIAS_RECURSION
  // rejects bare alias-only cycles, and any constructive recursion
  // threads through a TK_NOMINAL typearg position whose head isn't
  // itself an alias — so the loop reaches a non-alias head in
  // finitely many steps for any input that passed legality.
  while((r_alias != NULL) && (ast_id(r_alias) == TK_TYPEALIASREF) &&
    !(keep_recursive && is_recursive_ref(r_alias)))
  {
    // Have we seen this reference before on this chain? If so, an alias-
    // only cycle escaped PASS_TYPEALIAS_RECURSION — a compiler bug.
    if(unfolding_contains(r_alias, chain))
    {
      // Report the offending source position before aborting so the
      // diagnostic isn't routed through LLVM's signal handler with
      // no language-level context.
      source_t* src = ast_source(typealiasref);
      const char* file = (src != NULL && src->file != NULL) ? src->file
                                                            : "<unknown>";
      fprintf(stderr,
        "%s:%zu:%zu: compiler internal error: PASS_TYPEALIAS_RECURSION let "
        "an alias-only cycle through; typealias_unfold cannot terminate\n",
        file, ast_line(typealiasref), ast_pos(typealiasref));
      pony_assert(false);
      // Unreachable: PONY_ALWAYS_ASSERT is defined for libponyc, so
      // pony_assert(false) always aborts.
    }

    if(count == cap)
    {
      unfold_def_t** grown = (unfold_def_t**)ponyint_pool_alloc_size(
        cap * 2 * sizeof(unfold_def_t*));
      memcpy(grown, pushed, count * sizeof(unfold_def_t*));
      ponyint_pool_free_size(cap * sizeof(unfold_def_t*), pushed);
      pushed = grown;
      cap *= 2;
    }

    pushed[count++] = unfolding_push(r_alias, chain);

    if(mod_count + 2 > mod_cap)
    {
      token_id* grown = (token_id*)ponyint_pool_alloc_size(
        mod_cap * 2 * sizeof(token_id));
      memcpy(grown, mods, mod_count * sizeof(token_id));
      ponyint_pool_free_size(mod_cap * sizeof(token_id), mods);
      mods = grown;
      mod_cap *= 2;
    }

    mods[mod_count++] = kept;
    mods[mod_count++] = bare_modifier(r_alias);

    ast_t* next = unfold_one(r_alias, &kept, defer_arrows);
    ast_free_unattached(r_alias);
    r_alias = next;
  }

  mods[mod_count++] = kept;

  if((r_alias != NULL) && (ast_id(r_alias) == TK_TYPEALIASREF))
  {
    while((mod_count > 0) && modify_ref(r_alias, mods[mod_count - 1]))
      mod_count--;

    if(mod_count > 0)
    {
      ast_free_unattached(r_alias);
      r_alias = NULL;
    }
  }

  bool retry_reduced = false;

  if(defer_arrows && (r_alias != NULL))
  {
    for(size_t i = 0; i < mod_count; i++)
    {
      if(mods[i] != TK_NONE)
      {
        retry_reduced = true;
        break;
      }
    }
  }

  if(retry_reduced)
  {
    ast_free_unattached(r_alias);
    r_alias = NULL;
  } else {
    while((mod_count > 0) && (r_alias != NULL))
    {
      ast_t* modified = apply_modifier(r_alias, mods[--mod_count], NULL);

      if(modified != r_alias)
      {
        ast_free_unattached(r_alias);
        r_alias = modified;
      }
    }
  }

  ponyint_pool_free_size(mod_cap * sizeof(token_id), mods);

  // Each definition's links are a stack: a nested unfold pops its own links
  // before this one does.
  while(count > 0)
  {
    unfold_def_t* u = pushed[--count];
    ast_free(u->links[--u->count]);
  }

  ponyint_pool_free_size(cap * sizeof(unfold_def_t*), pushed);

  // Recorded before the position stamps, which belong to this reference.
  if(use_memo)
  {
    unfold_memo_entry_t* e = POOL_ALLOC(unfold_memo_entry_t);
    e->ref = ast_dup(typealiasref);
    e->hash = key.hash;
    e->unfolded = (r_alias != NULL) ? ast_dup(r_alias) : NULL;
    unfold_memo_map_put(&unfold_memo, e);
  }

  if(--unfold_depth == 0)
  {
    unfold_defs_destroy(&unfolding);
    unfold_memo_map_destroy(&unfold_memo);
  }

  if(retry_reduced)
    return typealias_unfold_impl(typealiasref, false, false);

  if(r_alias != NULL)
    stamp_private_types(r_alias, typealiasref);

  return r_alias;
}

ast_t* typealias_unfold(ast_t* typealiasref)
{
  return typealias_unfold_impl(typealiasref, false, false);
}

ast_t* typealias_unfold_keep_recursive(ast_t* typealiasref)
{
  pony_assert(!is_recursive_ref(typealiasref));
  return typealias_unfold_impl(typealiasref, false, true);
}

static __pony_thread_local bool keeping_isects;

ast_t* typealias_unfold_keep_isects(ast_t* typealiasref)
{
  // An unfold in progress can already have replaced an intersection with its
  // only member.
  pony_assert(unfold_depth == 0);
  keeping_isects = true;
  ast_t* unfolded = typealias_unfold(typealiasref);
  keeping_isects = false;
  return unfolded;
}

bool typealias_keeping_isects()
{
  return keeping_isects;
}

ast_t* typealias_unfold_defer_arrows(ast_t* typealiasref)
{
  return typealias_unfold_impl(typealiasref, true, false);
}

ast_t* typealias_nominal_def(ast_t* type)
{
  ast_t* unfolded = NULL;

  if(ast_id(type) == TK_TYPEALIASREF)
  {
    unfolded = typealias_unfold(type);

    if(unfolded == NULL)
      return NULL;

    type = unfolded;
  }

  ast_t* def = NULL;

  if(ast_id(type) == TK_NOMINAL)
    def = (ast_t*)ast_data(type);

  ast_free_unattached(unfolded);
  return def;
}

// Whether `type` is written with no capability and no `^`/`!`.
static bool unmodified(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_TYPEPARAMREF:
      return (ast_id(ast_childidx(type, 1)) == TK_NONE) &&
        (ast_id(ast_childidx(type, 2)) == TK_NONE);

    case TK_TYPEALIASREF:
      return (ast_id(ast_childidx(type, 2)) == TK_NONE) &&
        (ast_id(ast_childidx(type, 3)) == TK_NONE);

    default: {}
  }

  return false;
}

size_t typealias_typeparam_index(ast_t* typeparams, ast_t* typeparamref)
{
  ast_t* tp_def = (ast_t*)ast_data(typeparamref);
  size_t i = 0;

  for(ast_t* tp = ast_child(typeparams); tp != NULL;
    tp = ast_sibling(tp), i++)
  {
    if(tp == tp_def)
      return i;
  }

  return SIZE_MAX;
}

ast_t* typealias_body(ast_t* def)
{
  pony_assert(ast_id(def) == TK_TYPE);
  ast_t* provides = ast_childidx(def, 3);
  return (ast_id(provides) == TK_PROVIDES) ? ast_child(provides) : NULL;
}

ast_t* typealias_body_under_viewpoint(ast_t* def)
{
  ast_t* body = typealias_body(def);

  while((body != NULL) && (ast_id(body) == TK_ARROW))
    body = ast_childidx(body, 1);

  return body;
}

// The definition `def`'s body refers to when the body is an unmodified alias
// reference, or NULL.
static ast_t* renaming_next(ast_t* def)
{
  ast_t* body = typealias_body(def);

  if((body == NULL) || (ast_id(body) != TK_TYPEALIASREF) || !unmodified(body))
    return NULL;

  ast_t* next = (ast_t*)ast_data(body);
  return ((next != NULL) && (ast_id(next) == TK_TYPE)) ? next : NULL;
}

// The type parameter `def` renames, or SIZE_MAX: its body, once the
// unmodified references to renaming aliases in it are replaced by the type
// they rename, must be one of its type parameters, written without a
// capability or `^`/`!`. The alias the body refers to must already be
// recorded.
static size_t renames_from_body(ast_t* def)
{
  ast_t* body = typealias_body(def);

  if(body == NULL)
    return SIZE_MAX;

  body = typealias_follow_renamings(body);

  if((ast_id(body) != TK_TYPEPARAMREF) || !unmodified(body))
    return SIZE_MAX;

  return typealias_typeparam_index(ast_childidx(def, 1), body);
}

void typealias_record_renames(ast_t* def)
{
  pony_assert(ast_id(def) == TK_TYPE);
  size_t index;

  if(program_alias_renames(def, &index))
    return;

  // Record the chain of bodies that are unmodified references to other
  // aliases from its end back. Each alias on the chain is recorded as not a
  // renaming until the chain resolves, so a chain that comes back to itself
  // ends. The recursion pass records renamings before it rejects such a
  // chain.
  size_t cap = 8;
  size_t count = 0;
  ast_t** chain = (ast_t**)ponyint_pool_alloc_size(cap * sizeof(ast_t*));

  for(ast_t* d = def; (d != NULL) && !program_alias_renames(d, &index);
    d = renaming_next(d))
  {
    if(count == cap)
    {
      ast_t** grown = (ast_t**)ponyint_pool_alloc_size(
        cap * 2 * sizeof(ast_t*));
      memcpy(grown, chain, count * sizeof(ast_t*));
      ponyint_pool_free_size(cap * sizeof(ast_t*), chain);
      chain = grown;
      cap *= 2;
    }

    chain[count++] = d;
    program_set_alias_renames(d, SIZE_MAX);
  }

  while(count > 0)
  {
    ast_t* d = chain[--count];
    program_set_alias_renames(d, renames_from_body(d));
  }

  ponyint_pool_free_size(cap * sizeof(ast_t*), chain);
}

size_t typealias_renamed_param(ast_t* def)
{
  size_t index;

  if((def == NULL) || (ast_id(def) != TK_TYPE) ||
    !program_alias_renames(def, &index))
    return SIZE_MAX;

  return index;
}

size_t typealias_ref_renames(ast_t* typealiasref)
{
  pony_assert(ast_id(typealiasref) == TK_TYPEALIASREF);

  // A capability or `^`/`!` on the reference changes the type it stands for,
  // so only an unmodified reference renames.
  if(!unmodified(typealiasref))
    return SIZE_MAX;

  return typealias_renamed_param((ast_t*)ast_data(typealiasref));
}

ast_t* typealias_follow_renamings(ast_t* type)
{
  while(ast_id(type) == TK_TYPEALIASREF)
  {
    ast_t* def = (ast_t*)ast_data(type);

    // A modified reference never renames. Checking first keeps a chain of
    // modified references from recording each alias on it in turn.
    if((def == NULL) || (ast_id(def) != TK_TYPE) || !unmodified(type))
      break;

    typealias_record_renames(def);
    size_t k = typealias_ref_renames(type);

    if(k == SIZE_MAX)
      break;

    type = ast_childidx(ast_childidx(type, 1), k);
  }

  return type;
}

ast_t* typealias_unrename(ast_t* typealiasref)
{
  size_t k = typealias_ref_renames(typealiasref);

  if(k == SIZE_MAX)
    return NULL;

  // An unmodified renaming reference stands for its type argument, as is.
  return ast_dup(ast_childidx(ast_childidx(typealiasref, 1), k));
}

typedef struct alias_memo_entry_t
{
  ast_t* type;
  size_t hash;
  const void* result;
} alias_memo_entry_t;

static size_t memo_entry_hash(alias_memo_entry_t* e)
{
  return e->hash;
}

static bool memo_entry_cmp(alias_memo_entry_t* a, alias_memo_entry_t* b)
{
  return (a->hash == b->hash) && type_same_tree(a->type, b->type);
}

static void memo_entry_free(alias_memo_entry_t* e)
{
  ast_free(e->type);
  POOL_FREE(alias_memo_entry_t, e);
}

DECLARE_HASHMAP(alias_memo_map, alias_memo_map_t, alias_memo_entry_t);
DEFINE_HASHMAP(alias_memo_map, alias_memo_map_t, alias_memo_entry_t,
  memo_entry_hash, memo_entry_cmp, memo_entry_free);

struct alias_memo_t
{
  alias_memo_map_t map;
};

alias_memo_t* alias_memo_create()
{
  alias_memo_t* memo = POOL_ALLOC(alias_memo_t);
  alias_memo_map_init(&memo->map, 8);
  return memo;
}

bool alias_memo_get(alias_memo_t* memo, ast_t* type, const void** result)
{
  if(memo == NULL)
    return false;

  alias_memo_entry_t key;
  key.type = type;
  key.hash = type_tree_hash(type);
  size_t index = HASHMAP_UNKNOWN;
  alias_memo_entry_t* e = alias_memo_map_get(&memo->map, &key, &index);

  if(e == NULL)
    return false;

  *result = e->result;
  return true;
}

void alias_memo_put(alias_memo_t* memo, ast_t* type, const void* result)
{
  alias_memo_entry_t* e = POOL_ALLOC(alias_memo_entry_t);
  e->type = ast_dup(type);
  e->hash = type_tree_hash(type);
  e->result = result;
  e = alias_memo_map_put(&memo->map, e);

  if(e != NULL)
    memo_entry_free(e);
}

void alias_memo_add(alias_memo_t** memo, ast_t* type, const void* result)
{
  if(*memo == NULL)
    *memo = alias_memo_create();

  alias_memo_put(*memo, type, result);
}

void alias_memo_free(alias_memo_t* memo)
{
  if(memo == NULL)
    return;

  alias_memo_map_destroy(&memo->map);
  POOL_FREE(alias_memo_t, memo);
}

bool typealias_unfolding(ast_t* typealiasref)
{
  pony_assert(ast_id(typealiasref) == TK_TYPEALIASREF);
  return unfolding_contains(typealiasref, SIZE_MAX);
}

// Visits the positions apply_cap_to_type writes a capability to.
const char* typealias_cap_typeparam_name(ast_t* type)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    {
      for(ast_t* child = ast_child(type);
        child != NULL;
        child = ast_sibling(child))
      {
        const char* name = typealias_cap_typeparam_name(child);

        if(name != NULL)
          return name;
      }

      return NULL;
    }

    case TK_TYPEPARAMREF:
      return ast_name(ast_child(type));

    case TK_ARROW:
      return typealias_cap_typeparam_name(ast_childidx(type, 1));

    case TK_TYPEALIASREF:
    {
      // An alias body names only the alias's own type parameters, so a
      // capability reaches a type parameter only inside a type argument
      // that the alias uses where the capability applies: not inside a
      // nominal type's type arguments, a tuple, or the left side of an
      // arrow, the positions apply_cap_to_type stops at. Unfolding instead
      // would reach each nested alias once for every path to it.
      ast_t* def = (ast_t*)ast_data(type);
      const int blocking = ALIAS_PATH_NOMINAL | ALIAS_PATH_TUPLE |
        ALIAS_PATH_ARROW_LEFT;
      size_t i = 0;

      for(ast_t* arg = ast_child(ast_childidx(type, 1)); arg != NULL;
        arg = ast_sibling(arg), i++)
      {
        if(alias_paths_without(typealias_param_paths(def, i), blocking) == 0)
          continue;

        const char* name = typealias_cap_typeparam_name(arg);

        if(name != NULL)
          return name;
      }

      return NULL;
    }

    default: {}
  }

  return NULL;
}

pony_static_assert(sizeof(alias_paths_t) == sizeof(uint16_t),
  "program.h stores alias_paths_t as uint16_t");

alias_paths_t alias_paths_compose(alias_paths_t outer, alias_paths_t inner)
{
  alias_paths_t r = 0;

  for(int o = 0; o < ALIAS_PATH_KINDS; o++)
  {
    if((outer & (1 << o)) == 0)
      continue;

    for(int i = 0; i < ALIAS_PATH_KINDS; i++)
    {
      if((inner & (1 << i)) != 0)
        r |= (alias_paths_t)(1 << (o | i));
    }
  }

  return r;
}

alias_paths_t alias_paths_cross(alias_paths_t paths, int constructor)
{
  return alias_paths_compose(paths, (alias_paths_t)(1 << constructor));
}

alias_paths_t alias_paths_without(alias_paths_t paths, int avoid)
{
  alias_paths_t r = 0;

  for(int k = 0; k < ALIAS_PATH_KINDS; k++)
  {
    if((k & avoid) == 0)
      r |= (alias_paths_t)(paths & (1 << k));
  }

  return r;
}

alias_paths_t alias_paths_with(alias_paths_t paths, int need)
{
  alias_paths_t r = 0;

  for(int k = 0; k < ALIAS_PATH_KINDS; k++)
  {
    if((k & need) == need)
      r |= (alias_paths_t)(paths & (1 << k));
  }

  return r;
}

// An alias definition whose paths are being computed, with the paths found so
// far for its type parameters and the definitions whose bodies refer to it.
typedef struct paths_node_t
{
  ast_t* def;
  alias_paths_t* paths;
  size_t count;
  struct paths_node_t** users;
  size_t user_count;
  size_t user_cap;
  bool queued;
} paths_node_t;

static size_t paths_node_hash(paths_node_t* n)
{
  return ponyint_hash_ptr(n->def);
}

static bool paths_node_cmp(paths_node_t* a, paths_node_t* b)
{
  return a->def == b->def;
}

static void paths_node_free(paths_node_t* n)
{
  if(n->user_cap > 0)
    ponyint_pool_free_size(n->user_cap * sizeof(paths_node_t*), n->users);

  POOL_FREE(paths_node_t, n);
}

DECLARE_HASHMAP(paths_nodes, paths_nodes_t, paths_node_t);
DEFINE_HASHMAP(paths_nodes, paths_nodes_t, paths_node_t, paths_node_hash,
  paths_node_cmp, paths_node_free);

// A stack of nodes, for the collection walk and for the nodes left to walk.
typedef struct paths_stack_t
{
  paths_node_t** nodes;
  size_t count;
  size_t cap;
} paths_stack_t;

static void stack_push(paths_stack_t* s, paths_node_t* n)
{
  if(s->count == s->cap)
  {
    size_t new_cap = (s->cap == 0) ? 16 : (s->cap * 2);
    paths_node_t** grown = (paths_node_t**)ponyint_pool_alloc_size(
      new_cap * sizeof(paths_node_t*));

    if(s->cap > 0)
    {
      memcpy(grown, s->nodes, s->count * sizeof(paths_node_t*));
      ponyint_pool_free_size(s->cap * sizeof(paths_node_t*), s->nodes);
    }

    s->nodes = grown;
    s->cap = new_cap;
  }

  s->nodes[s->count++] = n;
}

static void stack_free(paths_stack_t* s)
{
  if(s->cap > 0)
    ponyint_pool_free_size(s->cap * sizeof(paths_node_t*), s->nodes);
}

static void add_user(paths_node_t* n, paths_node_t* user)
{
  if(n->user_count == n->user_cap)
  {
    size_t new_cap = (n->user_cap == 0) ? 4 : (n->user_cap * 2);
    paths_node_t** grown = (paths_node_t**)ponyint_pool_alloc_size(
      new_cap * sizeof(paths_node_t*));

    if(n->user_cap > 0)
    {
      memcpy(grown, n->users, n->user_count * sizeof(paths_node_t*));
      ponyint_pool_free_size(n->user_cap * sizeof(paths_node_t*), n->users);
    }

    n->users = grown;
    n->user_cap = new_cap;
  }

  n->users[n->user_count++] = user;
}

static paths_node_t* node_get(paths_nodes_t* nodes, ast_t* def)
{
  paths_node_t key;
  key.def = def;
  size_t index = HASHMAP_UNKNOWN;
  return paths_nodes_get(nodes, &key, &index);
}

// The definition of an alias reference whose paths the program doesn't
// record yet, or NULL. An alias without type parameters has no paths.
static ast_t* unrecorded_def(ast_t* type)
{
  ast_t* def = (ast_t*)ast_data(type);

  if((def == NULL) || (ast_id(def) != TK_TYPE) ||
    (ast_id(ast_childidx(def, 1)) != TK_TYPEPARAMS) ||
    (program_alias_param_paths(def) != NULL))
    return NULL;

  return def;
}

static paths_node_t* node_add(paths_nodes_t* nodes, paths_stack_t* pending,
  ast_t* def)
{
  paths_node_t* n = POOL_ALLOC(paths_node_t);
  memset(n, 0, sizeof(paths_node_t));
  n->def = def;
  n->count = ast_childcount(ast_childidx(def, 1));
  n->paths = (alias_paths_t*)ponyint_pool_alloc_size(
    n->count * sizeof(alias_paths_t));
  memset(n->paths, 0, n->count * sizeof(alias_paths_t));
  paths_nodes_put(nodes, n);
  stack_push(pending, n);
  return n;
}

// Record `user` as a user of every unrecorded alias that `type` refers to,
// adding a node for each new one to `pending`.
static void collect_refs(paths_nodes_t* nodes, paths_stack_t* pending,
  paths_node_t* user, ast_t* type)
{
  if(ast_id(type) == TK_TYPEALIASREF)
  {
    ast_t* def = unrecorded_def(type);

    if(def != NULL)
    {
      paths_node_t* n = node_get(nodes, def);

      if(n == NULL)
        n = node_add(nodes, pending, def);

      add_user(n, user);
    }
  }

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
    collect_refs(nodes, pending, user, c);
}

static alias_paths_t paths_of(paths_nodes_t* nodes, ast_t* def, size_t index)
{
  paths_node_t* n = node_get(nodes, def);

  if(n != NULL)
    return n->paths[index];

  const uint16_t* known = program_alias_param_paths(def);

  if(known != NULL)
    return known[index];

  // An alias without type parameters, or a reference that name resolution
  // didn't bind to an alias.
  return 0;
}

// Add to `paths`, for each of `typeparams`, the paths in `at` on which it
// occurs in `type`. Returns whether `paths` changed.
static bool walk_paths(paths_nodes_t* nodes, ast_t* type, alias_paths_t at,
  ast_t* typeparams, alias_paths_t* paths)
{
  if((type == NULL) || (at == 0))
    return false;

  switch(ast_id(type))
  {
    case TK_TYPEPARAMREF:
    {
      size_t i = typealias_typeparam_index(typeparams, type);

      if(i == SIZE_MAX)
        return false;

      alias_paths_t before = paths[i];
      paths[i] |= at;
      return paths[i] != before;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* def = (ast_t*)ast_data(type);
      bool changed = false;
      size_t j = 0;

      for(ast_t* arg = ast_child(ast_childidx(type, 1)); arg != NULL;
        arg = ast_sibling(arg), j++)
      {
        alias_paths_t through = alias_paths_compose(at,
          paths_of(nodes, def, j));
        changed |= walk_paths(nodes, arg, through, typeparams, paths);
      }

      return changed;
    }

    case TK_NOMINAL:
      return walk_paths(nodes, ast_childidx(type, 2),
        alias_paths_cross(at, ALIAS_PATH_NOMINAL), typeparams, paths);

    case TK_TUPLETYPE:
      at = alias_paths_cross(at, ALIAS_PATH_TUPLE);
      break;

    case TK_ARROW:
    {
      bool l = walk_paths(nodes, ast_child(type),
        alias_paths_cross(at, ALIAS_PATH_ARROW_LEFT), typeparams, paths);
      bool r = walk_paths(nodes, ast_childidx(type, 1), at, typeparams,
        paths);
      return l || r;
    }

    default: {}
  }

  bool changed = false;

  for(ast_t* c = ast_child(type); c != NULL; c = ast_sibling(c))
    changed |= walk_paths(nodes, c, at, typeparams, paths);

  return changed;
}

alias_paths_t typealias_param_paths(ast_t* def, size_t index)
{
  pony_assert(ast_id(def) == TK_TYPE);
  const uint16_t* known = program_alias_param_paths(def);

  if(known != NULL)
    return known[index];

  // The aliases with type parameters that this one reaches and whose paths
  // the program doesn't record yet. A recorded alias reaches only recorded
  // aliases, so its paths are final. The walks below only add paths, and
  // there are finitely many, so walking each body again whenever the paths
  // of an alias it refers to change ends with the least paths that every
  // body supports.
  paths_nodes_t nodes;
  paths_nodes_init(&nodes, 8);
  paths_stack_t pending = {NULL, 0, 0};
  paths_stack_t all = {NULL, 0, 0};
  node_add(&nodes, &pending, def);

  while(pending.count > 0)
  {
    paths_node_t* n = pending.nodes[--pending.count];
    stack_push(&all, n);
    ast_t* body = typealias_body(n->def);

    if(body != NULL)
      collect_refs(&nodes, &pending, n, body);
  }

  // Walk each body once, the aliases found last first, so that most paths
  // are known when a body is walked. Then walk again the users of each alias
  // whose paths change.
  for(size_t i = 0; i < all.count; i++)
  {
    all.nodes[i]->queued = true;
    stack_push(&pending, all.nodes[i]);
  }

  while(pending.count > 0)
  {
    paths_node_t* n = pending.nodes[--pending.count];
    n->queued = false;

    if(walk_paths(&nodes, typealias_body(n->def), 1, ast_childidx(n->def, 1),
      n->paths))
    {
      for(size_t i = 0; i < n->user_count; i++)
      {
        paths_node_t* user = n->users[i];

        if(!user->queued)
        {
          user->queued = true;
          stack_push(&pending, user);
        }
      }
    }
  }

  alias_paths_t r = node_get(&nodes, def)->paths[index];

  for(size_t i = 0; i < all.count; i++)
    program_set_alias_param_paths(all.nodes[i]->def, all.nodes[i]->paths,
      all.nodes[i]->count);

  stack_free(&pending);
  stack_free(&all);
  paths_nodes_destroy(&nodes);
  return r;
}
