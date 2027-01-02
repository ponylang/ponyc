#include "type_growth.h"
#include "typealias.h"
#include "typeparam.h"
#include "../../libponyrt/ds/hash.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <string.h>

// The type arguments that signatures, guards, constraints, provides lists and
// type aliases pass on form a graph over the type parameters. `D[P]` is an edge
// from P to D's type parameter. `D[Wrap[P]]` is one too, and it's an expansive
// edge, because the type argument gets larger each time. A union with P as a
// member has a plain edge (see add_edges). Type arguments can grow forever only
// if a cycle in that graph has an expansive edge. The bounds that guards add
// can grow without one (see add_guard).

typedef enum
{
  GROWTH_DEF,
  GROWTH_TYPEPARAM,
  GROWTH_METHOD,
  GROWTH_NAME
} growth_kind_t;

typedef struct growth_edge_t growth_edge_t;

typedef struct growth_node_t
{
  // The definition, type parameter or method, or the name of a method.
  const void* key;
  growth_kind_t kind;
  // For a type parameter: the edges from it, and the last search that came to
  // it.
  growth_edge_t* edges;
  size_t searched;
  struct growth_node_t* next;
  // The next node to look at in a search.
  struct growth_node_t* pending;
} growth_node_t;

struct growth_edge_t
{
  growth_node_t* to;
  bool expansive;
  growth_edge_t* next;
};

static size_t growth_node_hash(growth_node_t* node)
{
  return ponyint_hash_ptr(node->key);
}

static bool growth_node_cmp(growth_node_t* a, growth_node_t* b)
{
  return a->key == b->key;
}

static void growth_node_free(growth_node_t* node)
{
  while(node->edges != NULL)
  {
    growth_edge_t* edge = node->edges;
    node->edges = edge->next;
    POOL_FREE(growth_edge_t, edge);
  }

  POOL_FREE(growth_node_t, node);
}

DECLARE_HASHMAP(growth_nodes, growth_nodes_t, growth_node_t);
DEFINE_HASHMAP(growth_nodes, growth_nodes_t, growth_node_t, growth_node_hash,
  growth_node_cmp, growth_node_free);

typedef struct growth_t
{
  growth_nodes_t map;
  // All nodes, in the order in which they were added.
  growth_node_t* first;
  growth_node_t* last;
  // Whether there's a guard, and whether one can add larger and larger bounds.
  bool has_guard;
  bool guard_bound_grows;
  // Whether a method has a type parameter with a constraint that names a type
  // parameter of the type around it.
  bool has_outer_bound;
} growth_t;

static growth_node_t* growth_find(growth_t* g, const void* key)
{
  growth_node_t k;
  memset(&k, 0, sizeof(growth_node_t));
  k.key = key;
  size_t index = HASHMAP_UNKNOWN;
  return growth_nodes_get(&g->map, &k, &index);
}

static growth_node_t* growth_find_or_add(growth_t* g, const void* key,
  growth_kind_t kind)
{
  growth_node_t* node = growth_find(g, key);

  if(node != NULL)
    return node;

  node = POOL_ALLOC(growth_node_t);
  memset(node, 0, sizeof(growth_node_t));
  node->key = key;
  node->kind = kind;
  growth_nodes_put(&g->map, node);

  if(g->last != NULL)
    g->last->next = node;
  else
    g->first = node;

  g->last = node;
  return node;
}

static void add_edge(growth_node_t* from, growth_node_t* to, bool expansive)
{
  for(growth_edge_t* e = from->edges; e != NULL; e = e->next)
  {
    if((e->to == to) && (e->expansive == expansive))
      return;
  }

  growth_edge_t* edge = POOL_ALLOC(growth_edge_t);
  edge->to = to;
  edge->expansive = expansive;
  edge->next = from->edges;
  from->edges = edge;
}

// The part of a type argument that the type parameter gets unchanged. A
// viewpoint gives its right side another capability. Views through `this`,
// `ref`, `val` and `box` don't pile up, because a check shortens them (see
// viewpoint_can_shorten_arrow). Any other one can get one longer at each step.
static ast_t* unmodified_part(ast_t* arg)
{
  while(true)
  {
    arg = typealias_follow_renamings(arg);

    if(ast_id(arg) != TK_ARROW)
      return arg;

    switch(ast_id(ast_child(arg)))
    {
      case TK_THISTYPE:
      case TK_REF:
      case TK_VAL:
      case TK_BOX:
        arg = ast_childidx(arg, 1);
        break;

      default:
        return arg;
    }
  }
}

// Whether the body of the type alias that `ref` names contains its type
// argument at `index`. Also true if `ref` doesn't name a type alias.
static bool uses_typearg(ast_t* ref, size_t index)
{
  return (ast_id(ref) != TK_TYPEALIASREF) ||
    (typealias_param_paths((ast_t*)ast_data(ref), index) != 0);
}

static ast_t* typeargs_of(ast_t* ref)
{
  return ast_childidx(ref, (ast_id(ref) == TK_TYPEALIASREF) ? 1 : 2);
}

// Add an edge to `to` from each type parameter in `type`. `whole` is whether
// `type` is the whole type argument or a member of a union that is. Then a type
// parameter has a plain edge: a union drops the members that it has already, so
// adding the same ones at each step doesn't make it larger. A member that gets
// larger itself has an expansive edge.
static void add_edges(growth_t* g, ast_t* type, bool whole, growth_node_t* to)
{
  if(whole)
    type = unmodified_part(type);

  if(ast_id(type) == TK_TYPEPARAMREF)
  {
    ast_t* root = typeparam_root((ast_t*)ast_data(type));

    if(root != NULL)
      add_edge(growth_find_or_add(g, root, GROWTH_TYPEPARAM), to, !whole);

    return;
  }

  size_t index = 0;
  bool alias = ast_id(type) == TK_TYPEALIASREF;
  whole = whole && (ast_id(type) == TK_UNIONTYPE);

  for(ast_t* child = ast_child(alias ? typeargs_of(type) : type);
    child != NULL; child = ast_sibling(child))
  {
    if(!alias || uses_typearg(type, index++))
      add_edges(g, child, whole, to);
  }
}

// Add the definitions, type parameters and edges of a type, or of any tree with
// types in it.
static void add_type(growth_t* g, ast_t* type)
{
  type = typealias_follow_renamings(type);

  switch(ast_id(type))
  {
    case TK_NOMINAL:
    case TK_TYPEALIASREF:
    {
      ast_t* def = (ast_t*)ast_data(type);

      if(def == NULL)
        return;

      growth_find_or_add(g, def, GROWTH_DEF);
      ast_t* param = ast_child(ast_childidx(def, 1));
      ast_t* arg = ast_child(typeargs_of(type));
      size_t index = 0;

      while((param != NULL) && (arg != NULL))
      {
        if(uses_typearg(type, index++))
        {
          growth_node_t* to = growth_find_or_add(g, typeparam_root(param),
            GROWTH_TYPEPARAM);
          add_edges(g, arg, true, to);
          add_type(g, arg);
        }

        param = ast_sibling(param);
        arg = ast_sibling(arg);
      }

      return;
    }

    case TK_TYPEPARAMREF:
    {
      ast_t* def = (ast_t*)ast_data(type);

      if(def == NULL)
        return;

      growth_find_or_add(g, typeparam_root(def), GROWTH_TYPEPARAM);
      // An iftype gives the type parameter another constraint.
      growth_find_or_add(g, def, GROWTH_TYPEPARAM);
      return;
    }

    default: {}
  }

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
    add_type(g, child);
}

// A guard adds a bound to a type parameter. If that bound names a type
// parameter, each step of a check can add a larger one, although the type
// arguments stay as small as they are.
static void add_guard(growth_t* g, ast_t* guard)
{
  if(ast_id(guard) == TK_IFTYPEGUARD)
  {
    AST_GET_CHILDREN(guard, left, right);
    add_type(g, left);
    add_type(g, right);
    g->has_guard = true;

    if(type_has_typeparamref(right))
      g->guard_bound_grows = true;

    return;
  }

  for(ast_t* child = ast_child(guard); child != NULL;
    child = ast_sibling(child))
    add_guard(g, child);
}

// Whether a type names a type parameter that isn't a method's.
static bool names_outer_typeparam(ast_t* type)
{
  if(ast_id(type) == TK_TYPEPARAMREF)
    return typeparam_method((ast_t*)ast_data(type)) == NULL;

  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if(names_outer_typeparam(child))
      return true;
  }

  return false;
}

static void add_signature(growth_t* g, ast_t* method)
{
  AST_GET_CHILDREN(method, cap, id, typeparams, params, result, guard);

  for(ast_t* p = ast_child(typeparams); p != NULL; p = ast_sibling(p))
  {
    growth_find_or_add(g, p, GROWTH_TYPEPARAM);

    if(names_outer_typeparam(ast_childidx(p, 1)))
      g->has_outer_bound = true;
  }

  for(ast_t* p = ast_child(params); p != NULL; p = ast_sibling(p))
  {
    if(ast_id(p) == TK_PARAM)
      add_type(g, ast_childidx(p, 1));
  }

  add_type(g, result);
  add_guard(g, guard);
}

// Add the signature of a method if a check can compare it: if an interface or
// trait that the check can get to has a method with that name. `abstract` is
// whether the method is in such an interface or trait itself.
static void add_method(growth_t* g, ast_t* method, bool abstract)
{
  if(ast_id(method) == TK_METHODGROUP)
  {
    for(ast_t* m = ast_child(method); m != NULL; m = ast_sibling(m))
      add_method(g, m, abstract);

    return;
  }

  if((ast_id(method) != TK_FUN) && (ast_id(method) != TK_BE) &&
    (ast_id(method) != TK_NEW))
    return;

  const char* name = ast_name(ast_childidx(method, 1));

  if(abstract)
    growth_find_or_add(g, name, GROWTH_NAME);
  else if(growth_find(g, name) == NULL)
    return;

  if(growth_find(g, method) != NULL)
    return;

  growth_find_or_add(g, method, GROWTH_METHOD);
  add_signature(g, method);
}

static void add_node_types(growth_t* g, growth_node_t* node)
{
  switch(node->kind)
  {
    case GROWTH_DEF:
    {
      ast_t* def = (ast_t*)node->key;
      // The types after `is`, or what a type alias stands for.
      add_type(g, ast_childidx(def, 3));
      ast_t* members = ast_childidx(def, 4);
      bool abstract = (ast_id(def) == TK_INTERFACE) ||
        (ast_id(def) == TK_TRAIT);

      for(ast_t* m = ast_child(members); m != NULL; m = ast_sibling(m))
        add_method(g, m, abstract);

      return;
    }

    case GROWTH_TYPEPARAM:
      add_type(g, ast_childidx((ast_t*)node->key, 1));
      return;

    default: {}
  }
}

static bool leads_to(growth_node_t* from, growth_node_t* to, size_t search)
{
  growth_node_t* pending = from;
  from->pending = NULL;
  from->searched = search;

  while(pending != NULL)
  {
    growth_node_t* node = pending;
    pending = node->pending;

    if(node == to)
      return true;

    for(growth_edge_t* e = node->edges; e != NULL; e = e->next)
    {
      if(e->to->searched == search)
        continue;

      e->to->searched = search;
      e->to->pending = pending;
      pending = e->to;
    }
  }

  return false;
}

static bool has_expansive_cycle(growth_t* g)
{
  size_t search = 0;

  for(growth_node_t* node = g->first; node != NULL; node = node->next)
  {
    for(growth_edge_t* e = node->edges; e != NULL; e = e->next)
    {
      if(e->expansive && leads_to(e->to, node, ++search))
        return true;
    }
  }

  return false;
}

type_growth_t types_growth(ast_t* sub, ast_t* super)
{
  pony_assert((sub != NULL) && (super != NULL));

  growth_t g;
  memset(&g, 0, sizeof(growth_t));
  add_type(&g, sub);
  add_type(&g, super);

  // A new name can add methods of the definitions that came before it.
  growth_node_t* last = NULL;

  while(g.last != last)
  {
    last = g.last;

    for(growth_node_t* node = g.first; node != NULL; node = node->next)
      add_node_types(&g, node);
  }

  type_growth_t growth = g.has_guard ? TYPE_GROWTH_FINITE_GUARDED :
    TYPE_GROWTH_FINITE;

  // Constraints don't grow by themselves (see bound_growing_constraints in
  // reify.c). But to compare methods with guards, a check also tries
  // constraints as type arguments (see guard_conj_find_typeargs).
  if(g.guard_bound_grows || (g.has_guard && g.has_outer_bound) ||
    has_expansive_cycle(&g))
    growth = TYPE_GROWTH_FOREVER;

  growth_nodes_destroy(&g.map);
  return growth;
}
