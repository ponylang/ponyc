#include "typealias.h"
#include "cap.h"
#include "reify.h"
#include "typeparam.h"
#include "../ast/id.h"
#include "../ast/source.h"
#include "../ast/token.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <stdio.h>
#include <string.h>

// typealias_cap_typeparam_name must visit every position this writes a
// capability to. If it misses one, the flatten pass accepts a capability set
// on an alias to a type parameter, which can't be recorded as a change.
static void apply_cap_to_type(ast_t* type, token_id tcap, token_id teph,
  ast_t* pos)
{
  switch(ast_id(type))
  {
    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
        apply_cap_to_type(child, tcap, teph, pos);
      return;

    case TK_TUPLETYPE:
      // A tuple written in the alias body keeps its elements' capabilities.
      // A tuple type argument gets the capability on each element, when
      // reification replays it on the type parameter.
      return;

    case TK_NOMINAL:
    case TK_TYPEPARAMREF:
      // The alias's capability is a change to the type it names.
      if(tcap != TK_NONE)
        type_convert(type, CAPENTRY_ALIAS, tcap, tcap, TK_NONE,
          type_eph(type), pos);

      if(teph != TK_NONE)
        type_set_eph(type, teph);

      return;

    case TK_TYPEALIASREF:
      // An alias reference never holds recorded changes: it is unfolded
      // before any change is made to it. Its capability is where it starts.
      if(tcap != TK_NONE)
        type_set_start_cap(type, tcap);

      if(teph != TK_NONE)
        type_set_eph(type, teph);

      return;

    case TK_ARROW:
      // A viewpoint written in the alias body applies on top of the
      // capability, as it does on a type parameter with a written
      // capability, so the result doesn't depend on what a type argument
      // makes the viewpoint's left side. A viewpoint in a type argument is
      // reduced first, and the capability replaces what it gives
      // (typeparam_apply_series).
      apply_cap_to_type(ast_childidx(type, 1), tcap, teph, pos);
      return;

    default: {}
  }
}

static ast_t* unfold_one(ast_t* typealiasref)
{
  ast_t* def = (ast_t*)ast_data(typealiasref);
  pony_assert(def != NULL);
  pony_assert(ast_id(def) == TK_TYPE);

  AST_GET_CHILDREN(typealiasref, id, typeargs, cap, eph);
  AST_GET_CHILDREN(def, alias_id, typeparams, def_cap, provides);

  ast_t* alias = ast_child(provides);
  pony_assert(alias != NULL);

  token_id tcap = ast_id(cap);
  token_id teph = ast_id(eph);

  // The capability applies to the alias body before reification. A type
  // parameter in the body records it as a change, and reification replays
  // the change on the type argument, applying it to each element when the
  // type argument is a tuple, as it does for any other change. A tuple
  // written in the body keeps its elements' capabilities.
  ast_t* body = alias;

  if((tcap != TK_NONE) || (teph != TK_NONE))
  {
    body = ast_dup(alias);
    apply_cap_to_type(body, tcap, teph, cap);
  }

  ast_t* r_alias = reify(body, typeparams, typeargs, NULL, true);

  if(body != alias)
    ast_free_unattached(body);

  return r_alias;
}

// Defensive cycle detection for chained-alias unfold. Termination is
// guaranteed by PASS_TYPEALIAS_RECURSION (which rejects bare alias-only
// cycles), but if the legality pass has a bug that lets such a cycle
// through, the unfold loop would spin forever. The visited set tracks
// the alias defs already encountered on this unfold; revisiting a def
// means we'd loop, so we abort with the offending source position.
//
// Bounded by chain depth, not capped at any constant: a 100,000-link
// non-recursive chain unfolds without issue, only true cycles trip
// the check. Realistic chains are 1-3 hops deep, so the initial
// buffer is small and grows on demand.
#define VISITED_INITIAL_CAP 8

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

// Whether two types are written the same: the same tokens, names,
// definitions and children.
static bool same_tree(ast_t* a, ast_t* b)
{
  if(ast_id(a) != ast_id(b))
    return false;

  if((ast_id(a) == TK_ID) && (ast_name(a) != ast_name(b)))
    return false;

  // The same name can refer to different definitions in different packages.
  switch(ast_id(a))
  {
    case TK_NOMINAL:
    case TK_TYPEALIASREF:
    case TK_TYPEPARAMREF:
      if(ast_data(a) != ast_data(b))
        return false;
      break;

    default: {}
  }

  ast_t* ca = ast_child(a);
  ast_t* cb = ast_child(b);

  while((ca != NULL) && (cb != NULL))
  {
    if(!same_tree(ca, cb))
      return false;

    ca = ast_sibling(ca);
    cb = ast_sibling(cb);
  }

  return (ca == NULL) && (cb == NULL);
}

ast_t* typealias_unfold(ast_t* typealiasref)
{
  pony_assert(ast_id(typealiasref) == TK_TYPEALIASREF);

  // Each alias reference this unfold has reached. A cycle reaches the same
  // definition with the same type arguments. A nested use of the same alias,
  // as in `Id[Id[A]]`, reaches it with other type arguments.
  size_t v_cap = VISITED_INITIAL_CAP;
  size_t v_count = 0;
  ast_t** visited = (ast_t**)ponyint_pool_alloc_size(v_cap * sizeof(ast_t*));

  // Seed the visited set with the input so a self-cycle is caught on the
  // first re-encounter.
  visited[v_count++] = ast_dup(typealiasref);

  ast_t* r_alias = unfold_one(typealiasref);

  // If the head is itself a TK_TYPEALIASREF (chained alias like
  // `type A is B; type B is (U64, U64)`), unfold transitively until
  // the head is a non-alias. Termination: PASS_TYPEALIAS_RECURSION
  // rejects bare alias-only cycles, and any constructive recursion
  // threads through a TK_NOMINAL typearg position whose head isn't
  // itself an alias — so the loop reaches a non-alias head in
  // finitely many steps for any input that passed legality.
  while(r_alias != NULL && ast_id(r_alias) == TK_TYPEALIASREF)
  {
    ast_t* def = (ast_t*)ast_data(r_alias);

    // Have we seen this reference before on this unfold? If so, an alias-
    // only cycle escaped PASS_TYPEALIAS_RECURSION — a compiler bug.
    bool cycle = false;
    for(size_t i = 0; i < v_count; i++)
    {
      if((ast_data(visited[i]) == def) &&
        same_tree(ast_childidx(visited[i], 1), ast_childidx(r_alias, 1)))
      {
        cycle = true;
        break;
      }
    }

    if(cycle)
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

    if(v_count >= v_cap)
    {
      size_t new_cap = v_cap * 2;
      ast_t** new_visited = (ast_t**)ponyint_pool_alloc_size(
        new_cap * sizeof(ast_t*));
      memcpy(new_visited, visited, v_count * sizeof(ast_t*));
      ponyint_pool_free_size(v_cap * sizeof(ast_t*), visited);
      visited = new_visited;
      v_cap = new_cap;
    }
    visited[v_count++] = ast_dup(r_alias);

    ast_t* next = unfold_one(r_alias);
    ast_free_unattached(r_alias);
    r_alias = next;
  }

  for(size_t i = 0; i < v_count; i++)
    ast_free(visited[i]);

  ponyint_pool_free_size(v_cap * sizeof(ast_t*), visited);

  if(r_alias != NULL)
    stamp_private_types(r_alias, typealiasref);

  return r_alias;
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
      // An alias body names only the alias's own type parameters, so the
      // unfolded type has a type parameter only if a type argument does.
      if(!type_has_typeparamref(ast_childidx(type, 1)))
        return NULL;

      ast_t* unfolded = typealias_unfold(type);

      if(unfolded == NULL)
        return NULL;

      const char* name = typealias_cap_typeparam_name(unfolded);
      ast_free_unattached(unfolded);
      return name;
    }

    default: {}
  }

  return NULL;
}
