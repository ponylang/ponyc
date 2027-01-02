#include "typealias_recursion.h"
#include "../ast/error.h"
#include "../ast/id.h"
#include "../ast/printbuf.h"
#include "../pkg/package.h"
#include "../pkg/program.h"
#include "../type/alias.h"
#include "../type/assemble.h"
#include "../type/cap.h"
#include "../type/isect.h"
#include "../type/reify.h"
#include "../type/subtype.h"
#include "../type/typealias.h"
#include "../type/typeparam.h"
#include "../type/viewpoint.h"
#include "../../libponyrt/ds/fun.h"
#include "../../libponyrt/ds/hash.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"

#include <stdlib.h>
#include <string.h>


typedef struct alias_node_t alias_node_t;

struct alias_node_t
{
  ast_t* def;             // TK_TYPE, or any definition in an isect_node_t

  // Adjacency in the alias-reference graph: every alias that 'def's body
  // refers to, with every alias in the body expanded (collect_edges). A
  // reference in a type argument that the referenced alias doesn't use is
  // not an edge.
  alias_node_t** all_edges;
  size_t all_edge_count;
  size_t all_edge_cap;

  // The edges with a path from the body to the reference that crosses a
  // class's type argument: the referenced value lives behind a pointer, so
  // recursion through this edge has a finite layout.
  alias_node_t** constructive_edges;
  size_t constructive_edge_count;
  size_t constructive_edge_cap;

  // The edges with a path that crosses no class's type argument (see
  // collect_edges). An edge can be in both lists, as in
  // `type X is (X | None | Array[X])`. check_groups rejects a cycle made only
  // of edges from this list.
  alias_node_t** non_constructive_edges;
  size_t non_constructive_edge_count;
  size_t non_constructive_edge_cap;

  // Tarjan's SCC state.
  ssize_t tarjan_index;
  ssize_t tarjan_lowlink;
  bool on_stack;
  ssize_t scc_id;

  // Position within the per-SCC member array (groups[scc_id] in
  // check_groups). Populated in the grouping loop, used by the
  // intra-SCC inner scans in check_groups and find_cycle_path
  // to look up a target's index without an O(scc_size) search per
  // edge. Valid only after check_groups's grouping loop runs;
  // initialized to SIZE_MAX so a pre-grouping read trips the
  // `target_idx < scc_size` assertion at every consumer (and in
  // release builds, indexes wildly out of bounds rather than
  // silently aliasing scc_members[0]).
  size_t scc_pos;

  // Per-list dedup tokens used by add_edge. Each field records the
  // most recent value of alias_graph_t::add_edge_gen at which this
  // node was inserted into the named list of some source's edges.
  // The graph's gen counter is bumped before each source's edge
  // collection, so when a node already shows the current gen on its
  // matching list field, the prospective insertion is a duplicate
  // within the same source's edge collection and is skipped. This
  // replaces a previous linear scan over the existing edges list per
  // insertion; the scan was O(deg^2) and an O(deg) hotspot on
  // synthetic 5000-arm union bodies. The three lists need
  // independent tracking because a target can legitimately appear in
  // all_edges and constructive_edges (or all_edges and
  // non_constructive_edges) for the same source.
  size_t add_edge_gen_all;
  size_t add_edge_gen_cons;
  size_t add_edge_gen_ncons;
};


// Hash a node by its def pointer. Two nodes with the same def hash
// alike; different defs hash to different slots with overwhelming
// probability for pointer values. Used by alias_index, the
// def → alias_node_t* map.
static size_t alias_node_hash(alias_node_t* n)
{
  return ponyint_hash_ptr(n->def);
}

// Equality on the def pointer only. Sufficient because every
// alias_node_t in the graph is keyed by a unique def — the
// graph is built one node per def. Probe lookups construct a stack
// alias_node_t with only the def field set; any other field a future
// reader might add must NOT be referenced from this comparator.
static bool alias_node_cmp(alias_node_t* a, alias_node_t* b)
{
  return a->def == b->def;
}

DECLARE_HASHMAP(alias_index, alias_index_t, alias_node_t);
DEFINE_HASHMAP(alias_index, alias_index_t, alias_node_t,
  alias_node_hash, alias_node_cmp, NULL);


typedef struct alias_graph_t
{
  alias_node_t* nodes;
  size_t count;
  // Map from a def to its alias_node_t. Built once at graph
  // init in pass_typealias_recursion, queried throughout edge
  // collection and base-case scanning. Replaces a previous linear
  // scan that gave O(M*N) graph construction; a 100k illegal SCC
  // spent ~62% of its wall time in that scan (perf record on the
  // ring shape from gen_illegal_huge.sh). Lifetime is the pass:
  // initialized just after g->nodes is allocated, destroyed just
  // before free_graph.
  alias_index_t index;
  // Generation counter for add_edge dedup. Bumped before each
  // source's edge collection; compared against each target's
  // add_edge_gen_{all,cons,ncons} fields to detect duplicates.
  // Monotonically increasing across all sources, never reset.
  size_t add_edge_gen;
} alias_graph_t;


static void alias_node_init(alias_node_t* node, ast_t* def)
{
  memset(node, 0, sizeof(alias_node_t));
  node->def = def;
  node->tarjan_index = -1;
  node->tarjan_lowlink = -1;
  node->scc_id = -1;
  node->scc_pos = SIZE_MAX;
}

// Find the alias_node_t for a given def, or NULL if not found.
// O(1) hashmap lookup against alias_graph_t::index, populated once at
// graph init. The probe key is a stack alias_node_t with only its def
// field set; alias_node_cmp reads only def. The index out-parameter
// is required by the underlying hashmap API even when unused.
static alias_node_t* node_for_def(alias_graph_t* g, ast_t* def)
{
  alias_node_t key;
  key.def = def;
  size_t index;
  return alias_index_get(&g->index, &key, &index);
}


// Walk the program AST collecting every TK_TYPE alias definition.
static void collect_aliases(ast_t* node, ast_t*** out_array,
  size_t* out_count, size_t* out_cap)
{
  if(node == NULL)
    return;

  if(ast_id(node) == TK_TYPE)
  {
    if(*out_count == *out_cap)
    {
      size_t new_cap = (*out_cap == 0) ? 16 : (*out_cap * 2);
      ast_t** new_arr = (ast_t**)ponyint_pool_alloc_size(
        new_cap * sizeof(ast_t*));
      if(*out_array != NULL)
      {
        memcpy(new_arr, *out_array, *out_count * sizeof(ast_t*));
        ponyint_pool_free_size(*out_cap * sizeof(ast_t*), *out_array);
      }
      *out_array = new_arr;
      *out_cap = new_cap;
    }
    (*out_array)[(*out_count)++] = node;
    return;
  }

  for(ast_t* child = ast_child(node); child != NULL;
    child = ast_sibling(child))
  {
    collect_aliases(child, out_array, out_count, out_cap);
  }
}


// Add an edge to a node's adjacency list, growing the array as
// needed. Skips duplicate edges — an alias mentioned twice in a body
// still contributes a single edge. Dedup is O(1) per insertion via
// the per-target/per-list gen field: 'target_seen_field' is the
// target node's add_edge_gen_X field corresponding to the list this
// call is updating, and 'current_gen' is alias_graph_t::add_edge_gen,
// which the caller bumps once per source. When the field already
// holds current_gen, the target is already in this source's matching
// list and the insertion is a duplicate. Insertion order is
// preserved: the appended position is monotonic in arrival order,
// which keeps downstream DFS traversal stable across versions of
// this code (tests assert on specific cycle path renderings).
static void add_edge(alias_node_t*** edges, size_t* count, size_t* cap,
  alias_node_t* target, size_t* target_seen_field, size_t current_gen)
{
  if(*target_seen_field == current_gen)
    return;
  *target_seen_field = current_gen;

  if(*count == *cap)
  {
    size_t new_cap = (*cap == 0) ? 4 : (*cap * 2);
    alias_node_t** new_arr = (alias_node_t**)ponyint_pool_alloc_size(
      new_cap * sizeof(alias_node_t*));
    if(*edges != NULL)
    {
      memcpy(new_arr, *edges, *count * sizeof(alias_node_t*));
      ponyint_pool_free_size(*cap * sizeof(alias_node_t*), *edges);
    }
    *edges = new_arr;
    *cap = new_cap;
  }
  (*edges)[(*count)++] = target;
}


// The paths a base case can be reached through. The left side of `->` only
// contributes a capability, so a union there is never a base case.
static alias_paths_t base_case_paths(alias_paths_t paths)
{
  return alias_paths_without(paths, ALIAS_PATH_ARROW_LEFT);
}

// The paths on which a reference's type argument for `index` occurs once the
// reference is expanded, reached through `at`. Empty when the referenced alias
// doesn't use that type parameter, so the argument isn't in the expansion.
static alias_paths_t arg_paths(ast_t* def, size_t index, alias_paths_t at)
{
  if((def == NULL) || (ast_id(def) != TK_TYPE))
    return 0;

  return alias_paths_compose(at, typealias_param_paths(def, index));
}

// Collect the edges from an alias's body to the aliases it refers to, as if
// every alias in the body were expanded. `at` holds the paths from the body to
// `node`. An edge is constructive when a path to the reference crosses a
// class's type argument: the referenced value lives behind a pointer, so the
// recursion has a finite layout. An edge is non-constructive when a path
// crosses none: the reference sits in the alias's own layout, at the top, in
// a union or intersection, in a tuple element, or in a viewpoint, on either
// side of `->`. A reference can be both.
//
// A type argument of an alias reference is in the expansion wherever the
// referenced alias uses the type parameter, so it is walked with those paths
// composed onto `at`, and not at all when the type parameter is unused.
//
// `node` must lie within typealias_body(def): type parameter constraints and
// defaults aren't part of the body.
static void collect_edges(alias_graph_t* g, ast_t* node, alias_paths_t at,
  alias_node_t*** all_edges, size_t* all_count, size_t* all_cap,
  alias_node_t*** cons_edges, size_t* cons_count, size_t* cons_cap,
  alias_node_t*** ncons_edges, size_t* ncons_count, size_t* ncons_cap)
{
  if((node == NULL) || (at == 0))
    return;

  switch(ast_id(node))
  {
    case TK_TYPEALIASREF:
    {
      ast_t* def = (ast_t*)ast_data(node);
      alias_node_t* target = node_for_def(g, def);

      if(target != NULL)
      {
        add_edge(all_edges, all_count, all_cap, target,
          &target->add_edge_gen_all, g->add_edge_gen);

        if(alias_paths_with(at, ALIAS_PATH_NOMINAL) != 0)
          add_edge(cons_edges, cons_count, cons_cap, target,
            &target->add_edge_gen_cons, g->add_edge_gen);

        if(alias_paths_without(at, ALIAS_PATH_NOMINAL) != 0)
          add_edge(ncons_edges, ncons_count, ncons_cap, target,
            &target->add_edge_gen_ncons, g->add_edge_gen);
      }

      size_t i = 0;

      for(ast_t* arg = ast_child(ast_childidx(node, 1)); arg != NULL;
        arg = ast_sibling(arg), i++)
      {
        collect_edges(g, arg, arg_paths(def, i, at),
          all_edges, all_count, all_cap,
          cons_edges, cons_count, cons_cap,
          ncons_edges, ncons_count, ncons_cap);
      }
      return;
    }

    case TK_NOMINAL:
      collect_edges(g, ast_childidx(node, 2),
        alias_paths_cross(at, ALIAS_PATH_NOMINAL),
        all_edges, all_count, all_cap,
        cons_edges, cons_count, cons_cap,
        ncons_edges, ncons_count, ncons_cap);
      return;

    case TK_TUPLETYPE:
      at = alias_paths_cross(at, ALIAS_PATH_TUPLE);
      break;

    case TK_ARROW:
      collect_edges(g, ast_child(node),
        alias_paths_cross(at, ALIAS_PATH_ARROW_LEFT),
        all_edges, all_count, all_cap,
        cons_edges, cons_count, cons_cap,
        ncons_edges, ncons_count, ncons_cap);
      collect_edges(g, ast_childidx(node, 1), at,
        all_edges, all_count, all_cap,
        cons_edges, cons_count, cons_cap,
        ncons_edges, ncons_count, ncons_cap);
      return;

    default: {}
  }

  // Unions, intersections and tuples: each member is reached through `at`.
  for(ast_t* child = ast_child(node); child != NULL;
    child = ast_sibling(child))
  {
    collect_edges(g, child, at, all_edges, all_count, all_cap,
      cons_edges, cons_count, cons_cap,
      ncons_edges, ncons_count, ncons_cap);
  }
}


// Find a directed cycle through scc_members's intra-SCC edges,
// starting and ending at scc_members[0]. Writes node indices (within
// scc_members[0..scc_size]) in edge order to path_out, length to
// path_len_out. path[0] is always 0 and an implicit closing edge goes
// from path[path_len-1] back to path[0].
//
// Iterative 3-color DFS through all_edges; on the first edge that
// returns to scc_members[0], the current path is the cycle. on_path
// is the gray set (current DFS path); done is the black set (fully
// explored without reaching head). Skipping done nodes makes the
// search O(V+E): without the black set, dead-end subtrees get re-
// explored on every parent-side path that reaches them. Self-loops
// (single node referencing itself) produce path = [0].
//
// Caller contract: every member of scc_members has scc_pos == its
// index in the array, and scc_members[0]->scc_id is the SCC id
// shared by every member. This holds because find_cycle_path is
// called only from check_groups via render_cycle_path, after
// the per-SCC grouping loop populates scc_pos.
static void find_cycle_path(alias_node_t** scc_members, size_t scc_size,
  size_t* path_out, size_t* path_len_out)
{
  pony_assert(scc_size >= 1);

  bool* on_path = (bool*)ponyint_pool_alloc_size(scc_size * sizeof(bool));
  bool* done = (bool*)ponyint_pool_alloc_size(scc_size * sizeof(bool));
  memset(on_path, 0, scc_size * sizeof(bool));
  memset(done, 0, scc_size * sizeof(bool));
  size_t* edge_idx = (size_t*)ponyint_pool_alloc_size(
    scc_size * sizeof(size_t));

  ssize_t scc_id = scc_members[0]->scc_id;

  size_t depth = 0;
  path_out[depth] = 0;
  edge_idx[depth] = 0;
  on_path[0] = true;
  depth++;

  bool found = false;
  while(depth > 0 && !found)
  {
    size_t cur = path_out[depth - 1];
    alias_node_t* n = scc_members[cur];

    bool advanced = false;
    while(edge_idx[depth - 1] < n->all_edge_count)
    {
      alias_node_t* target = n->all_edges[edge_idx[depth - 1]++];

      // O(1) intra-SCC lookup via scc_pos; skip if not in SCC.
      if(target->scc_id != scc_id)
        continue;
      size_t target_idx = target->scc_pos;
      pony_assert(target_idx < scc_size);
      pony_assert(scc_members[target_idx] == target);

      if(target_idx == 0)
      {
        // Closing edge back to head — cycle found.
        found = true;
        break;
      }

      if(on_path[target_idx])
        continue;  // visited on this path, would form a sub-cycle

      if(done[target_idx])
        continue;  // already proven not to reach head

      // Push.
      path_out[depth] = target_idx;
      edge_idx[depth] = 0;
      on_path[target_idx] = true;
      depth++;
      advanced = true;
      break;
    }

    if(!advanced && !found)
    {
      // Pop. Mark done so other paths skip this subtree.
      on_path[cur] = false;
      done[cur] = true;
      depth--;
    }
  }

  ponyint_pool_free_size(scc_size * sizeof(bool), on_path);
  ponyint_pool_free_size(scc_size * sizeof(bool), done);
  ponyint_pool_free_size(scc_size * sizeof(size_t), edge_idx);

  if(found)
  {
    *path_len_out = depth;
  }
  else
  {
    // Fallback: SCC member order. Reaches here only for a "cycle"
    // SCC where DFS from member 0 can't find a back-edge — shouldn't
    // happen for a genuine SCC, but the fallback keeps us from
    // emitting an empty path.
    for(size_t i = 0; i < scc_size; i++)
      path_out[i] = i;
    *path_len_out = scc_size;
  }
}


static printbuf_t* render_alias_head(ast_t* def);


// Render a cycle path as a string for inclusion in an error message.
// Caller must free with ponyint_pool_free_size.
// Render N0 -> N1 -> ... -> Nk -> N0, where the path is computed by
// find_cycle_path: a real edge-following DFS from scc_members[0],
// terminating when an edge returns to it. Consecutive aliases in the
// rendered path actually reference each other directly. Each step is
// rendered with the alias's typeparams (`Bad[T] -> Bad[T]`) so the
// cycle headline matches the suggestion frame, which uses the same
// format. '*size_out' receives the alloc size so the caller can free
// with the matching pool size class.
static char* render_cycle_path(alias_node_t** scc_members, size_t scc_size,
  size_t* size_out)
{
  pony_assert(scc_size >= 1);

  size_t* path = (size_t*)ponyint_pool_alloc_size(scc_size * sizeof(size_t));
  size_t path_len = 0;
  find_cycle_path(scc_members, scc_size, path, &path_len);
  pony_assert(path_len >= 1);

  printbuf_t* buf = printbuf_new();
  for(size_t i = 0; i < path_len; i++)
  {
    if(i > 0)
      printbuf(buf, " -> ");
    printbuf_t* step = render_alias_head(scc_members[path[i]]->def);
    printbuf(buf, "%s", step->m);
    printbuf_free(step);
  }
  printbuf(buf, " -> ");
  printbuf_t* head_step = render_alias_head(scc_members[path[0]]->def);
  printbuf(buf, "%s", head_step->m);
  printbuf_free(head_step);

  size_t total = strlen(buf->m) + 1;
  char* out = (char*)ponyint_pool_alloc_size(total);
  memcpy(out, buf->m, total);
  printbuf_free(buf);

  ponyint_pool_free_size(scc_size * sizeof(size_t), path);

  *size_out = total;
  return out;
}


// Tarjan's SCC algorithm, iterative.
//
// Uses an explicit work stack so the C call stack stays bounded
// regardless of input size. Each work-stack frame holds the node
// being processed and the index of the next outgoing edge to
// consider; recursion descents become pushes, returns become pops
// with a low-link update on the parent. A 100k-deep alias chain
// (`type A1 is A2; ... type AN is U64`) made the recursive form
// blow the C stack at ~130k links on Linux with default 8 MB; the
// iterative form is bounded by g->count for both the work stack
// and the SCC stack.
//
// 'g' is the graph; 'start' is the unvisited root to begin from.
// 'index' is the running index counter (caller-shared across
// roots). 'scc_stack' is the SCC member stack (Tarjan's
// "S"); 'top' is its current top. 'scc_count' is the running
// SCC id (caller-shared). All arrays are pre-allocated to g->count
// by the caller.
static void tarjan_strongconnect_iterative(alias_node_t* start,
  ssize_t* index, alias_node_t** scc_stack, ssize_t* scc_top,
  ssize_t* scc_count, alias_node_t** work_node,
  size_t* work_edge_idx)
{
  size_t work_top = 0;

  // Initial push of 'start'.
  start->tarjan_index = *index;
  start->tarjan_lowlink = *index;
  (*index)++;
  scc_stack[(*scc_top)++] = start;
  start->on_stack = true;

  work_node[work_top] = start;
  work_edge_idx[work_top] = 0;
  work_top++;

  while(work_top > 0)
  {
    alias_node_t* v = work_node[work_top - 1];

    bool descended = false;
    while(work_edge_idx[work_top - 1] < v->all_edge_count)
    {
      alias_node_t* w = v->all_edges[work_edge_idx[work_top - 1]++];

      if(w->tarjan_index == -1)
      {
        // Descend: visit w. The lowlink update for v happens on
        // pop (post-order).
        w->tarjan_index = *index;
        w->tarjan_lowlink = *index;
        (*index)++;
        scc_stack[(*scc_top)++] = w;
        w->on_stack = true;

        work_node[work_top] = w;
        work_edge_idx[work_top] = 0;
        work_top++;
        descended = true;
        break;
      }
      else if(w->on_stack)
      {
        if(w->tarjan_index < v->tarjan_lowlink)
          v->tarjan_lowlink = w->tarjan_index;
      }
    }

    if(descended)
      continue;

    // All edges of v processed. Form an SCC if v is a root, then
    // pop and propagate lowlink to the parent (if any).
    if(v->tarjan_lowlink == v->tarjan_index)
    {
      alias_node_t* w;
      do
      {
        w = scc_stack[--(*scc_top)];
        w->on_stack = false;
        w->scc_id = *scc_count;
      } while(w != v);
      (*scc_count)++;
    }

    work_top--;
    if(work_top > 0)
    {
      alias_node_t* parent = work_node[work_top - 1];
      if(v->tarjan_lowlink < parent->tarjan_lowlink)
        parent->tarjan_lowlink = v->tarjan_lowlink;
    }
  }
}


// The type parameters in scope for a walk of a body: those of the alias whose
// body it is, and which of them stand for an argument that depends on the
// recursive group. A group member's own type parameters count as written
// (none of them depend on the group). A helper alias outside the group is
// expanded: its type parameter depends on the group when the argument passed
// for it does.
typedef struct base_ctx_t
{
  ast_t* typeparams;
  const bool* bound;
} base_ctx_t;

static bool ctx_bound(base_ctx_t* ctx, ast_t* typeparamref)
{
  if(ctx->bound == NULL)
    return false;

  size_t i = typealias_typeparam_index(ctx->typeparams, typeparamref);
  return (i != SIZE_MAX) && ctx->bound[i];
}

// Whether `node`, expanded, depends on the group `scc_id`. A type argument
// counts wherever the referenced alias uses its type parameter, including on
// the left side of `->`.
static bool depends_on_group(alias_graph_t* g, ast_t* node, ssize_t scc_id,
  base_ctx_t* ctx)
{
  switch(ast_id(node))
  {
    case TK_TYPEPARAMREF:
      return ctx_bound(ctx, node);

    case TK_TYPEALIASREF:
    {
      ast_t* def = (ast_t*)ast_data(node);
      alias_node_t* target = node_for_def(g, def);

      if((target != NULL) && (target->scc_id == scc_id))
        return true;

      size_t i = 0;

      for(ast_t* arg = ast_child(ast_childidx(node, 1)); arg != NULL;
        arg = ast_sibling(arg), i++)
      {
        if((arg_paths(def, i, 1) != 0) &&
          depends_on_group(g, arg, scc_id, ctx))
          return true;
      }

      return false;
    }

    default: {}
  }

  for(ast_t* child = ast_child(node); child != NULL;
    child = ast_sibling(child))
  {
    if(depends_on_group(g, child, scc_id, ctx))
      return true;
  }

  return false;
}

// A helper alias body to search for a base case: the alias outside the group
// and which of its type parameters stand for an argument that depends on the
// group.
typedef struct base_state_t
{
  ast_t* def;
  bool* bound;
  size_t count;
} base_state_t;

static size_t base_state_hash(base_state_t* s)
{
  size_t h = ponyint_hash_ptr(s->def);

  for(size_t i = 0; i < s->count; i++)
    h = (h * 31) + (s->bound[i] ? 1 : 0);

  return h;
}

static bool base_state_cmp(base_state_t* a, base_state_t* b)
{
  return (a->def == b->def) &&
    (memcmp(a->bound, b->bound, a->count * sizeof(bool)) == 0);
}

static void base_state_free(base_state_t* s)
{
  ponyint_pool_free_size(s->count * sizeof(bool), s->bound);
  POOL_FREE(base_state_t, s);
}

DECLARE_HASHMAP(base_states, base_states_t, base_state_t);
DEFINE_HASHMAP(base_states, base_states_t, base_state_t, base_state_hash,
  base_state_cmp, base_state_free);

// The helper bodies found so far in one group's search, and those not yet
// scanned.
typedef struct base_search_t
{
  alias_graph_t* g;
  ssize_t scc_id;
  base_states_t seen;
  base_state_t** pending;
  size_t pending_count;
  size_t pending_cap;
} base_search_t;

static void search_add(base_search_t* s, ast_t* def, bool* bound,
  size_t count)
{
  base_state_t key;
  key.def = def;
  key.bound = bound;
  key.count = count;
  size_t index = HASHMAP_UNKNOWN;

  if(base_states_get(&s->seen, &key, &index) != NULL)
  {
    ponyint_pool_free_size(count * sizeof(bool), bound);
    return;
  }

  base_state_t* state = POOL_ALLOC(base_state_t);
  *state = key;
  base_states_putindex(&s->seen, state, index);

  if(s->pending_count == s->pending_cap)
  {
    size_t new_cap = (s->pending_cap == 0) ? 8 : (s->pending_cap * 2);
    base_state_t** grown = (base_state_t**)ponyint_pool_alloc_size(
      new_cap * sizeof(base_state_t*));

    if(s->pending_cap > 0)
    {
      memcpy(grown, s->pending, s->pending_count * sizeof(base_state_t*));
      ponyint_pool_free_size(s->pending_cap * sizeof(base_state_t*),
        s->pending);
    }

    s->pending = grown;
    s->pending_cap = new_cap;
  }

  s->pending[s->pending_count++] = state;
}

// Whether `node`, as part of an expanded body of the group, is or contains a
// base case: a union with a member that depends on the group and a member
// that doesn't. A helper alias body that an argument depending on the group
// passes through is added to the search instead of scanned here. A helper
// reached with no such argument has no member that depends on the group, so
// it can't hold a base case.
static bool scan_base_case(base_search_t* s, ast_t* node, alias_paths_t at,
  base_ctx_t* ctx)
{
  if((node == NULL) || (base_case_paths(at) == 0))
    return false;

  switch(ast_id(node))
  {
    case TK_UNIONTYPE:
    {
      bool dependent = false;
      bool independent = false;

      for(ast_t* m = ast_child(node); m != NULL; m = ast_sibling(m))
      {
        if(depends_on_group(s->g, m, s->scc_id, ctx))
          dependent = true;
        else
          independent = true;
      }

      if(dependent && independent)
        return true;

      break;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* def = (ast_t*)ast_data(node);
      alias_node_t* target = node_for_def(s->g, def);
      ast_t* typeargs = ast_childidx(node, 1);

      if((target != NULL) && (target->scc_id != s->scc_id) &&
        (ast_id(typeargs) == TK_TYPEARGS))
      {
        size_t count = ast_childcount(ast_childidx(def, 1));
        bool* bound = (bool*)ponyint_pool_alloc_size(count * sizeof(bool));
        memset(bound, 0, count * sizeof(bool));
        bool any = false;
        size_t i = 0;

        for(ast_t* arg = ast_child(typeargs); arg != NULL;
          arg = ast_sibling(arg), i++)
        {
          bound[i] = (arg_paths(def, i, 1) != 0) &&
            depends_on_group(s->g, arg, s->scc_id, ctx);
          any |= bound[i];
        }

        if(any)
          search_add(s, def, bound, count);
        else
          ponyint_pool_free_size(count * sizeof(bool), bound);
      }

      // A union in a type argument is in the expansion wherever the alias
      // uses the type parameter.
      size_t i = 0;

      for(ast_t* arg = ast_child(typeargs); arg != NULL;
        arg = ast_sibling(arg), i++)
      {
        if(scan_base_case(s, arg, arg_paths(def, i, at), ctx))
          return true;
      }

      return false;
    }

    case TK_NOMINAL:
      return scan_base_case(s, ast_childidx(node, 2),
        alias_paths_cross(at, ALIAS_PATH_NOMINAL), ctx);

    case TK_ARROW:
      return scan_base_case(s, ast_childidx(node, 1),
        at, ctx);

    case TK_TYPEPARAMREF:
      // A union in the argument is scanned where the argument is written.
      return false;

    default: {}
  }

  for(ast_t* child = ast_child(node); child != NULL;
    child = ast_sibling(child))
  {
    if(scan_base_case(s, child, at, ctx))
      return true;
  }

  return false;
}

// Whether the group's bodies, with every helper alias outside the group
// expanded, hold a base case. Each distinct (helper, dependent type
// parameters) pair is a helper body to scan.
static bool group_has_base_case(alias_graph_t* g, alias_node_t** members,
  size_t count, ssize_t scc_id)
{
  base_search_t s;
  s.g = g;
  s.scc_id = scc_id;
  base_states_init(&s.seen, 8);
  s.pending = NULL;
  s.pending_count = 0;
  s.pending_cap = 0;

  bool found = false;

  for(size_t i = 0; (i < count) && !found; i++)
  {
    base_ctx_t ctx = {ast_childidx(members[i]->def, 1), NULL};
    found = scan_base_case(&s, typealias_body(members[i]->def), 1, &ctx);
  }

  while(!found && (s.pending_count > 0))
  {
    base_state_t* state = s.pending[--s.pending_count];
    base_ctx_t ctx = {ast_childidx(state->def, 1), state->bound};
    found = scan_base_case(&s, typealias_body(state->def), 1, &ctx);
  }

  if(s.pending_cap > 0)
    ponyint_pool_free_size(s.pending_cap * sizeof(base_state_t*), s.pending);

  base_states_destroy(&s.seen);
  return found;
}


// The type arguments that aliases pass to each other form a graph over their
// type parameters. An argument that is a type parameter P of the referring
// alias, with or without a capability or `^`/`!`, passes P on:
// a plain edge from P to the type parameter it fills. Capabilities and
// modifiers can't grow a type without end. An unmodified reference to a
// renaming alias of P, such as `Id[P]`, is a plain edge too: reification
// replaces it by P (typealias_unrename). A larger argument that contains P
// passes on more than P: an expansive edge. A cycle with an expansive edge
// makes the arguments grow at each level of the recursion.
//
// check_regular_recursion looks at the arguments that stay when the aliases of
// a recursive group are expanded. If those grow, the alias stands for
// infinitely many distinct types. record_growth looks at the arguments as
// they're written, for all aliases. Those can also grow in a part that no alias
// uses.
typedef struct param_edge_t
{
  size_t from;
  size_t to;
  bool expansive;
  ast_t* arg;
  ast_t* ref;
  bool from_default;
} param_edge_t;

typedef struct param_graph_t
{
  alias_graph_t* g;
  ssize_t scc_id;
  alias_node_t** members;
  size_t* first_param;

  // Whether this is for the type arguments as they're written, of all aliases.
  // Otherwise it's for the ones that stay when the aliases that aren't in the
  // group are expanded.
  bool as_written;
  param_edge_t* edges;
  size_t edge_count;
  size_t edge_cap;
} param_graph_t;

static void param_edge_add(param_graph_t* pg, size_t from, size_t to,
  bool expansive, ast_t* arg, ast_t* ref, bool from_default)
{
  if(pg->edge_count == pg->edge_cap)
  {
    size_t new_cap = (pg->edge_cap == 0) ? 8 : (pg->edge_cap * 2);
    param_edge_t* grown = (param_edge_t*)ponyint_pool_alloc_size(
      new_cap * sizeof(param_edge_t));

    if(pg->edge_cap > 0)
    {
      memcpy(grown, pg->edges, pg->edge_count * sizeof(param_edge_t));
      ponyint_pool_free_size(pg->edge_cap * sizeof(param_edge_t), pg->edges);
    }

    pg->edges = grown;
    pg->edge_cap = new_cap;
  }

  param_edge_t* e = &pg->edges[pg->edge_count++];
  e->from = from;
  e->to = to;
  e->expansive = expansive;
  e->arg = arg;
  e->ref = ref;
  e->from_default = from_default;
}

static bool is_member(param_graph_t* pg, ast_t* def)
{
  alias_node_t* target = node_for_def(pg->g, def);
  return (target != NULL) &&
    (pg->as_written || (target->scc_id == pg->scc_id));
}

// What `node` stands for if it's a renaming reference and this is for the type
// arguments as they're written. Reification replaces such a reference, so its
// other type arguments go away. Otherwise arg_paths leaves those out.
static ast_t* node_to_look_at(param_graph_t* pg, ast_t* node)
{
  return pg->as_written ? typealias_follow_renamings(node) : node;
}

// Whether `arg` passes on the type parameter at `index` of `typeparams`
// unchanged, up to a capability or `^`/`!`: the type parameter itself, once
// unmodified references to renaming aliases are replaced by the type argument
// they rename, as reification replaces them (typealias_unrename). A group
// member is never a renaming: its recursion would be a cycle of alias
// references.
static bool is_exactly_param(ast_t* arg, ast_t* typeparams, size_t index)
{
  arg = typealias_follow_renamings(arg);
  return (ast_id(arg) == TK_TYPEPARAMREF) &&
    (typealias_typeparam_index(typeparams, arg) == index);
}

// Add an edge, for the argument `arg` of the reference `ref`, for each type
// parameter of the referring alias (the member at `from_pos`) that `node`,
// expanded, contains.
static void add_param_edges(param_graph_t* pg, ast_t* node, size_t from_pos,
  size_t to, ast_t* arg, ast_t* ref, bool from_default)
{
  ast_t* typeparams = ast_childidx(pg->members[from_pos]->def, 1);
  node = node_to_look_at(pg, node);

  switch(ast_id(node))
  {
    case TK_TYPEPARAMREF:
    {
      size_t i = typealias_typeparam_index(typeparams, node);

      if(i != SIZE_MAX)
        param_edge_add(pg, pg->first_param[from_pos] + i, to,
          !is_exactly_param(arg, typeparams, i), arg, ref, from_default);

      return;
    }

    case TK_TYPEALIASREF:
    {
      ast_t* def = (ast_t*)ast_data(node);
      bool member = is_member(pg, def);
      size_t j = 0;

      for(ast_t* a = ast_child(ast_childidx(node, 1)); a != NULL;
        a = ast_sibling(a), j++)
      {
        if(member || (arg_paths(def, j, 1) != 0))
          add_param_edges(pg, a, from_pos, to, arg, ref, from_default);
      }

      return;
    }

    default: {}
  }

  for(ast_t* child = ast_child(node); child != NULL;
    child = ast_sibling(child))
    add_param_edges(pg, child, from_pos, to, arg, ref, from_default);
}

// Collect the edges for each reference to a group member in the expanded body
// of the member at `pos`.
static void collect_param_edges(param_graph_t* pg, ast_t* node, size_t pos)
{
  node = node_to_look_at(pg, node);

  if(ast_id(node) == TK_TYPEALIASREF)
  {
    ast_t* def = (ast_t*)ast_data(node);
    alias_node_t* target = node_for_def(pg->g, def);
    bool member = is_member(pg, def);
    size_t first = 0;
    size_t j = 0;

    if(member)
      first = pg->first_param[pg->as_written ?
        (size_t)(target - pg->g->nodes) : target->scc_pos];

    for(ast_t* arg = ast_child(ast_childidx(node, 1)); arg != NULL;
      arg = ast_sibling(arg), j++)
    {
      // A helper's unused type argument isn't in the expansion. A group
      // member isn't expanded, so each of its type arguments stays as
      // written, used or not.
      if(!member && (arg_paths(def, j, 1) == 0))
        continue;

      if(member)
      {
        // Name resolution copies a default type argument into the
        // reference, keeping the default's source position.
        ast_t* defarg = ast_childidx(
          ast_childidx(ast_childidx(def, 1), j), 2);
        bool from_default = (ast_id(defarg) != TK_NONE) &&
          (ast_source(defarg) == ast_source(arg)) &&
          (ast_line(defarg) == ast_line(arg)) &&
          (ast_pos(defarg) == ast_pos(arg));

        add_param_edges(pg, arg, pos, first + j, arg, node, from_default);
      }

      collect_param_edges(pg, arg, pos);
    }

    return;
  }

  for(ast_t* child = ast_child(node); child != NULL;
    child = ast_sibling(child))
    collect_param_edges(pg, child, pos);
}

// Number each type parameter by its strongly connected component in the
// parameter graph, with Tarjan's algorithm on an explicit stack. An expansive
// edge between two type parameters of one component is on a cycle.
static void param_components(param_graph_t* pg, size_t param_count,
  size_t* component)
{
  // Edges grouped by their source: the edges from `p` are
  // order[start[p]] .. order[start[p + 1] - 1].
  size_t* start = (size_t*)ponyint_pool_alloc_size(
    (param_count + 1) * sizeof(size_t));
  memset(start, 0, (param_count + 1) * sizeof(size_t));

  for(size_t e = 0; e < pg->edge_count; e++)
    start[pg->edges[e].from + 1]++;

  for(size_t p = 0; p < param_count; p++)
    start[p + 1] += start[p];

  size_t edge_size = (pg->edge_count > 0) ? pg->edge_count : 1;
  size_t* order = (size_t*)ponyint_pool_alloc_size(edge_size * sizeof(size_t));
  size_t* fill = (size_t*)ponyint_pool_alloc_size(
    param_count * sizeof(size_t));
  memcpy(fill, start, param_count * sizeof(size_t));

  for(size_t e = 0; e < pg->edge_count; e++)
    order[fill[pg->edges[e].from]++] = pg->edges[e].to;

  size_t* index = (size_t*)ponyint_pool_alloc_size(
    param_count * sizeof(size_t));
  size_t* low = (size_t*)ponyint_pool_alloc_size(param_count * sizeof(size_t));
  bool* on_stack = (bool*)ponyint_pool_alloc_size(param_count * sizeof(bool));
  size_t* stack = (size_t*)ponyint_pool_alloc_size(
    param_count * sizeof(size_t));
  size_t* work = (size_t*)ponyint_pool_alloc_size(
    param_count * sizeof(size_t));
  size_t* next_edge = (size_t*)ponyint_pool_alloc_size(
    param_count * sizeof(size_t));

  for(size_t p = 0; p < param_count; p++)
  {
    index[p] = SIZE_MAX;
    on_stack[p] = false;
  }

  size_t counter = 0;
  size_t components = 0;
  size_t stack_top = 0;

  for(size_t root = 0; root < param_count; root++)
  {
    if(index[root] != SIZE_MAX)
      continue;

    size_t work_top = 0;
    index[root] = low[root] = counter++;
    stack[stack_top++] = root;
    on_stack[root] = true;
    work[work_top] = root;
    next_edge[work_top] = start[root];
    work_top++;

    while(work_top > 0)
    {
      size_t v = work[work_top - 1];
      bool descended = false;

      while(next_edge[work_top - 1] < start[v + 1])
      {
        size_t w = order[next_edge[work_top - 1]++];

        if(index[w] == SIZE_MAX)
        {
          index[w] = low[w] = counter++;
          stack[stack_top++] = w;
          on_stack[w] = true;
          work[work_top] = w;
          next_edge[work_top] = start[w];
          work_top++;
          descended = true;
          break;
        } else if(on_stack[w] && (index[w] < low[v])) {
          low[v] = index[w];
        }
      }

      if(descended)
        continue;

      if(low[v] == index[v])
      {
        size_t w;

        do
        {
          w = stack[--stack_top];
          on_stack[w] = false;
          component[w] = components;
        } while(w != v);

        components++;
      }

      work_top--;

      if((work_top > 0) && (low[v] < low[work[work_top - 1]]))
        low[work[work_top - 1]] = low[v];
    }
  }

  ponyint_pool_free_size((param_count + 1) * sizeof(size_t), start);
  ponyint_pool_free_size(edge_size * sizeof(size_t), order);
  ponyint_pool_free_size(param_count * sizeof(size_t), fill);
  ponyint_pool_free_size(param_count * sizeof(size_t), index);
  ponyint_pool_free_size(param_count * sizeof(size_t), low);
  ponyint_pool_free_size(param_count * sizeof(bool), on_stack);
  ponyint_pool_free_size(param_count * sizeof(size_t), stack);
  ponyint_pool_free_size(param_count * sizeof(size_t), work);
  ponyint_pool_free_size(param_count * sizeof(size_t), next_edge);
}

// Whether `edge` is on a cycle that gives larger type arguments each time.
static bool edge_grows(param_edge_t* edge, size_t* component)
{
  return edge->expansive && (component[edge->from] == component[edge->to]);
}

// Set up a graph without edges for the type parameters of `members`. Returns
// the number of type parameters.
static size_t param_graph_init(param_graph_t* pg, alias_graph_t* g,
  alias_node_t** members, size_t count, ssize_t scc_id, bool as_written)
{
  pg->g = g;
  pg->scc_id = scc_id;
  pg->as_written = as_written;
  pg->members = members;
  pg->edges = NULL;
  pg->edge_count = 0;
  pg->edge_cap = 0;
  pg->first_param = (size_t*)ponyint_pool_alloc_size(
    (count + 1) * sizeof(size_t));
  size_t param_count = 0;

  for(size_t i = 0; i < count; i++)
  {
    pg->first_param[i] = param_count;
    param_count += ast_childcount(ast_childidx(members[i]->def, 1));
  }

  pg->first_param[count] = param_count;
  return param_count;
}

static void param_graph_free(param_graph_t* pg, size_t count)
{
  if(pg->edge_cap > 0)
    ponyint_pool_free_size(pg->edge_cap * sizeof(param_edge_t), pg->edges);

  ponyint_pool_free_size((count + 1) * sizeof(size_t), pg->first_param);
}

static const char* param_name(param_graph_t* pg, size_t count, size_t param)
{
  size_t pos = 0;

  while(((pos + 1) < count) && (pg->first_param[pos + 1] <= param))
    pos++;

  ast_t* tp = ast_childidx(ast_childidx(pg->members[pos]->def, 1),
    param - pg->first_param[pos]);
  return ast_name(ast_child(tp));
}

// Report a group whose recursion passes type arguments that grow without
// end. Returns whether the group is free of such cycles.
static bool check_regular_recursion(pass_opt_t* opt, alias_graph_t* g,
  alias_node_t** members, size_t count, ssize_t scc_id)
{
  param_graph_t pg;
  size_t param_count = param_graph_init(&pg, g, members, count, scc_id,
    false);
  bool ok = true;

  if(param_count > 0)
  {
    for(size_t i = 0; i < count; i++)
    {
      collect_param_edges(&pg, typealias_body(members[i]->def), i);

      for(const alias_step_precheck_t* p =
        program_alias_step_prechecks(members[i]->def); p != NULL; p = p->next)
      {
        collect_param_edges(&pg, p->type, i);

        if(p->owned_temps != NULL)
          collect_param_edges(&pg, p->owned_temps, i);
      }
    }

    size_t* component = (size_t*)ponyint_pool_alloc_size(
      param_count * sizeof(size_t));
    param_components(&pg, param_count, component);

    for(size_t e = 0; (e < pg.edge_count) && ok; e++)
    {
      param_edge_t* edge = &pg.edges[e];

      if(!edge_grows(edge, component))
        continue;

      ast_t* def = members[0]->def;
      const char* name = param_name(&pg, count, edge->from);
      errorframe_t frame = NULL;
      ast_error_frame(&frame, def,
        "type alias '%s' can't be infinitely recursive: its type arguments "
        "grow at each level of the recursion",
        ast_name(ast_child(def)));
      ast_error_frame(&frame, edge->arg,
        "this type argument contains '%s', and the recursion passes it back "
        "as '%s'", name, name);

      if(edge->from_default)
        ast_error_frame(&frame, edge->ref,
          "this reference uses that type argument as a default");

      ast_error_frame(&frame, edge->arg,
        "pass a type parameter unchanged, or a type that doesn't contain "
        "one");
      errorframe_report(&frame, opt->check.errors);
      ok = false;
    }

    ponyint_pool_free_size(param_count * sizeof(size_t), component);
  }

  param_graph_free(&pg, count);
  return ok;
}


typedef enum
{
  CYCLE_NO_CONSTRUCTIVE_EDGE,
  CYCLE_NO_BASE_CASE
} cycle_failure_t;


// Render a TK_TYPE def's head as it would appear at a use site:
// `Name` when the alias takes no typeparams, `Name[T1, T2, ...]` when
// it does. Used in single-alias cycle hints so a suggestion like
// `Array[Wrap[T]]` or `type Wrap[T] is (None | <body>)` is paste-able
// — the bare alias name doesn't compile in either spot for parametric
// aliases. Caller frees with printbuf_free.
//
// Typeparam constraints (e.g., `T: Constraint`) are intentionally not
// rendered: the hint is "thread through a class's typearg" or "add a
// base case" — bare `[T, U]` is the right level of detail, and the
// user picks the concrete shape.
static printbuf_t* render_alias_head(ast_t* def)
{
  AST_GET_CHILDREN(def, head_id, typeparams);
  printbuf_t* buf = printbuf_new();
  printbuf(buf, "%s", ast_name(head_id));

  if(ast_id(typeparams) == TK_TYPEPARAMS)
  {
    printbuf(buf, "[");
    bool first = true;
    for(ast_t* tp = ast_child(typeparams); tp != NULL;
      tp = ast_sibling(tp))
    {
      ast_t* tp_id = ast_child(tp);
      if(!first)
        printbuf(buf, ", ");
      printbuf(buf, "%s", ast_name(tp_id));
      first = false;
    }
    printbuf(buf, "]");
  }

  return buf;
}


static void report_illegal_cycle(pass_opt_t* opt, alias_node_t** scc_members,
  size_t scc_size, cycle_failure_t failure)
{
  pony_assert(scc_size >= 1);
  AST_GET_CHILDREN(scc_members[0]->def, head_id);
  const char* head_name = ast_name(head_id);
  size_t path_size = 0;
  char* path = render_cycle_path(scc_members, scc_size, &path_size);

  errorframe_t frame = NULL;

  ast_error_frame(&frame, scc_members[0]->def,
    "type alias '%s' can't be infinitely recursive (cycle: %s)",
    head_name, path);
  // Cap the per-alias fan-out at a handful of frames. The cycle path
  // in the headline names every alias in order; the per-alias frames
  // just give source pointers, which stop being useful past the first
  // few.
  const size_t MAX_CYCLE_FAN_OUT_FRAMES = 3;
  size_t shown = scc_size - 1;
  if(shown > MAX_CYCLE_FAN_OUT_FRAMES)
    shown = MAX_CYCLE_FAN_OUT_FRAMES;
  for(size_t i = 1; i <= shown; i++)
  {
    AST_GET_CHILDREN(scc_members[i]->def, id);
    ast_error_frame(&frame, scc_members[i]->def,
      "alias '%s' is part of the same cycle", ast_name(id));
  }
  size_t hidden = scc_size - 1 - shown;
  if(hidden == 1)
  {
    ast_error_frame(&frame, scc_members[0]->def,
      "(and 1 more alias is part of this cycle)");
  }
  else if(hidden > 1)
  {
    ast_error_frame(&frame, scc_members[0]->def,
      "(and %zu more aliases are part of this cycle)", hidden);
  }

  // Hint the user toward a finite shape. Single-alias cycles get a
  // concrete suggestion; multi-alias cycles get the rule only because
  // the right place to add a class wrapper or base case isn't local
  // to one alias. The single-alias rendering includes the alias's
  // typeparams (`Wrap[T]` rather than bare `Wrap`) so the suggestion
  // is paste-able for parametric aliases.
  printbuf_t* head_buf = NULL;
  if(scc_size == 1)
    head_buf = render_alias_head(scc_members[0]->def);

  if(failure == CYCLE_NO_CONSTRUCTIVE_EDGE)
  {
    if(scc_size == 1)
      ast_error_frame(&frame, scc_members[0]->def,
        "the recursion must thread through a class's type argument, "
        "e.g., 'Array[%s]'", head_buf->m);
    else
      ast_error_frame(&frame, scc_members[0]->def,
        "the recursion must thread through a class's type argument "
        "(e.g., 'Array[<typearg>]'); recursion that never passes through "
        "one has no finite layout");
  }
  else
  {
    if(scc_size == 1)
      ast_error_frame(&frame, scc_members[0]->def,
        "add a non-recursive alternative in a union, e.g., "
        "'type %s is (None | <body>)'", head_buf->m);
    else
      ast_error_frame(&frame, scc_members[0]->def,
        "add a non-recursive alternative in a union somewhere in the "
        "cycle (e.g., '(None | ...)') so the type has a base case");
  }

  errorframe_report(&frame, opt->check.errors);

  ponyint_pool_free_size(path_size, path);
  if(head_buf != NULL)
    printbuf_free(head_buf);
}


static bool check_groups(pass_opt_t* opt, alias_graph_t* g)
{
  // Group nodes by SCC. Each SCC of size >= 2, or a self-loop SCC (size 1
  // with a self-edge), is a recursive group. Check that every cycle passes
  // through a class's type argument and that the group has a base case. Then,
  // when every group passes those checks, that no group's type arguments
  // grow.
  bool ok = true;

  // Find max scc_id to size the grouping arrays.
  ssize_t max_scc = -1;
  for(size_t i = 0; i < g->count; i++)
  {
    if(g->nodes[i].scc_id > max_scc)
      max_scc = g->nodes[i].scc_id;
  }

  if(max_scc < 0)
    return true;

  size_t group_count = (size_t)(max_scc + 1);
  size_t* sizes = (size_t*)ponyint_pool_alloc_size(
    group_count * sizeof(size_t));
  memset(sizes, 0, group_count * sizeof(size_t));

  for(size_t i = 0; i < g->count; i++)
    sizes[g->nodes[i].scc_id]++;

  alias_node_t*** groups = (alias_node_t***)ponyint_pool_alloc_size(
    group_count * sizeof(alias_node_t**));
  for(size_t i = 0; i < group_count; i++)
  {
    groups[i] = (alias_node_t**)ponyint_pool_alloc_size(
      sizes[i] * sizeof(alias_node_t*));
  }

  size_t* fill = (size_t*)ponyint_pool_alloc_size(
    group_count * sizeof(size_t));
  memset(fill, 0, group_count * sizeof(size_t));

  for(size_t i = 0; i < g->count; i++)
  {
    ssize_t s = g->nodes[i].scc_id;
    g->nodes[i].scc_pos = fill[s];
    groups[s][fill[s]++] = &g->nodes[i];
  }

  bool* cyclic = (bool*)ponyint_pool_alloc_size(group_count * sizeof(bool));
  memset(cyclic, 0, group_count * sizeof(bool));

  for(size_t s = 0; s < group_count; s++)
  {
    bool is_cycle_scc = (sizes[s] >= 2);
    if(!is_cycle_scc && sizes[s] == 1)
    {
      // A singleton SCC is a cycle only if the node has a self-edge.
      alias_node_t* n = groups[s][0];
      for(size_t e = 0; e < n->all_edge_count; e++)
      {
        if(n->all_edges[e] == n)
        {
          is_cycle_scc = true;
          break;
        }
      }
    }

    if(!is_cycle_scc)
      continue;

    cyclic[s] = true;

    // Productivity check: in the subgraph of intra-SCC edges
    // restricted to NON-CONSTRUCTIVE references, there must be no
    // cycle. A cycle in that subgraph would mean a recursive branch
    // can be taken without ever crossing a heap-pointer boundary
    // (typealias_unfold loops, codegen has no finite layout).
    //
    // The "at least one constructive edge" version of this check
    // accepted 'type X is (X | None | Array[X])' because the
    // Array[X] arm gave a constructive edge — but the bare X arm
    // forms a non-constructive self-loop and downstream unfolding
    // loops on it. The "every intra-SCC edge is constructive"
    // version was too strict: it rejected the canonical wrap shape
    // 'type JsonValue is (String | ... | JsonArray); type JsonArray
    // is Array[JsonValue]' because JsonValue → JsonArray is non-
    // constructive — even though JsonArray's body is Array[...],
    // which heap-breaks back to JsonValue. The cycle JsonValue →
    // JsonArray → JsonValue traverses one constructive edge, so the
    // non-constructive-only subgraph (which only has JsonValue →
    // JsonArray) has no cycle. That program unfolds finitely.
    //
    // So: reject when the non-constructive intra-SCC subgraph has a
    // cycle. Equivalently, every cycle through this SCC must include
    // at least one constructive edge.
    //
    // Detection: 3-color DFS from each SCC node through non-
    // constructive intra-SCC edges. on_path is the gray set (current
    // DFS path); done is the black set (fully explored, no cycle
    // reachable). Hitting an on_path node = back-edge = cycle.
    // Skipping done nodes makes the pass O(V+E) per SCC: a forward
    // DAG of non-cons edges (dense bag of related sum-type aliases)
    // is acyclic, but without the black set every start re-explores
    // every path from itself, giving 2^V time.
    bool non_cons_cycle = false;
    {
      bool* on_path = (bool*)ponyint_pool_alloc_size(
        sizes[s] * sizeof(bool));
      bool* done = (bool*)ponyint_pool_alloc_size(
        sizes[s] * sizeof(bool));
      memset(on_path, 0, sizes[s] * sizeof(bool));
      memset(done, 0, sizes[s] * sizeof(bool));

      // Iterative DFS: stack of (node_idx, next_edge_to_consider).
      // Use sizes[s] as max depth (SCC size bounds path length).
      size_t* stack_node = (size_t*)ponyint_pool_alloc_size(
        sizes[s] * sizeof(size_t));
      size_t* stack_edge = (size_t*)ponyint_pool_alloc_size(
        sizes[s] * sizeof(size_t));

      for(size_t start = 0; start < sizes[s] && !non_cons_cycle; start++)
      {
        if(done[start])
          continue;

        size_t depth = 0;
        stack_node[depth] = start;
        stack_edge[depth] = 0;
        on_path[start] = true;
        depth++;

        while(depth > 0)
        {
          size_t cur = stack_node[depth - 1];
          alias_node_t* n = groups[s][cur];

          bool advanced = false;
          while(stack_edge[depth - 1] < n->non_constructive_edge_count)
          {
            alias_node_t* target = n->non_constructive_edges[
              stack_edge[depth - 1]++];
            if(target->scc_id != (ssize_t)s)
              continue;

            // O(1) intra-SCC lookup via scc_pos, populated above.
            size_t target_idx = target->scc_pos;
            pony_assert(target_idx < sizes[s]);
            pony_assert(groups[s][target_idx] == target);

            if(on_path[target_idx])
            {
              non_cons_cycle = true;
              break;
            }

            if(done[target_idx])
              continue;

            // Push.
            stack_node[depth] = target_idx;
            stack_edge[depth] = 0;
            on_path[target_idx] = true;
            depth++;
            advanced = true;
            break;
          }

          if(non_cons_cycle)
            break;

          if(!advanced)
          {
            // Pop. Mark done so future starts and other paths skip
            // this subtree.
            on_path[cur] = false;
            done[cur] = true;
            depth--;
          }
        }
      }

      ponyint_pool_free_size(sizes[s] * sizeof(size_t), stack_node);
      ponyint_pool_free_size(sizes[s] * sizeof(size_t), stack_edge);
      ponyint_pool_free_size(sizes[s] * sizeof(bool), on_path);
      ponyint_pool_free_size(sizes[s] * sizeof(bool), done);
    }

    // Also require at least one constructive intra-SCC edge — the
    // cycle has some productive arm. Without one, 'type A is A'
    // would pass: it has no non-constructive arm only because it has
    // no arms at all, but the cycle is degenerate.
    bool has_intra_constructive = false;
    for(size_t i = 0; i < sizes[s] && !has_intra_constructive; i++)
    {
      alias_node_t* n = groups[s][i];
      for(size_t e = 0; e < n->constructive_edge_count; e++)
      {
        if(n->constructive_edges[e]->scc_id == (ssize_t)s)
        {
          has_intra_constructive = true;
          break;
        }
      }
    }

    bool has_constructive_edge = !non_cons_cycle && has_intra_constructive;

    // Base-case check: some union in the group's bodies, with every helper
    // alias outside the group expanded, must have a member that depends on
    // the group and a member that doesn't.
    bool has_base_case = has_constructive_edge &&
      group_has_base_case(g, groups[s], sizes[s], (ssize_t)s);

    if(!has_constructive_edge)
    {
      report_illegal_cycle(opt, groups[s], sizes[s],
        CYCLE_NO_CONSTRUCTIVE_EDGE);
      ok = false;
    }
    else if(!has_base_case)
    {
      report_illegal_cycle(opt, groups[s], sizes[s],
        CYCLE_NO_BASE_CASE);
      ok = false;
    }
  }

  // A group with a cycle that passes through no class's type argument, or
  // without a base case, is already an error, and its type arguments needn't
  // be reported as well.
  for(size_t s = 0; ok && (s < group_count); s++)
  {
    if(cyclic[s] &&
      !check_regular_recursion(opt, g, groups[s], sizes[s], (ssize_t)s))
      ok = false;
  }

  ponyint_pool_free_size(group_count * sizeof(bool), cyclic);

  for(size_t i = 0; i < group_count; i++)
    ponyint_pool_free_size(sizes[i] * sizeof(alias_node_t*), groups[i]);
  ponyint_pool_free_size(group_count * sizeof(alias_node_t**), groups);
  ponyint_pool_free_size(group_count * sizeof(size_t), sizes);
  ponyint_pool_free_size(group_count * sizeof(size_t), fill);

  return ok;
}


// Set `cycle` for each type parameter as in alias_param_growth_t. Returns
// whether one is on a cycle that grows.
static bool find_growing_cycles(param_graph_t* pg, size_t param_count,
  size_t* cycle)
{
  for(size_t i = 0; i < pg->g->count; i++)
  {
    ast_t* body = typealias_body(pg->g->nodes[i].def);

    if(body != NULL)
      collect_param_edges(pg, body, i);

    for(const alias_step_precheck_t* p =
      program_alias_step_prechecks(pg->g->nodes[i].def); p != NULL; p = p->next)
    {
      collect_param_edges(pg, p->type, i);

      if(p->owned_temps != NULL)
        collect_param_edges(pg, p->owned_temps, i);
    }
  }

  size_t* component = (size_t*)ponyint_pool_alloc_size(
    param_count * sizeof(size_t));
  bool* grows = (bool*)ponyint_pool_alloc_size(param_count * sizeof(bool));
  memset(grows, 0, param_count * sizeof(bool));
  param_components(pg, param_count, component);
  bool any = false;

  for(size_t e = 0; e < pg->edge_count; e++)
  {
    if(edge_grows(&pg->edges[e], component))
    {
      grows[component[pg->edges[e].from]] = true;
      any = true;
    }
  }

  for(size_t p = 0; p < param_count; p++)
    cycle[p] = grows[component[p]] ? (component[p] + 1) : 0;

  ponyint_pool_free_size(param_count * sizeof(size_t), component);
  ponyint_pool_free_size(param_count * sizeof(bool), grows);
  return any;
}

// The first capability among the members of the intersection `type` that isn't
// a capability set, or val if there is none.
static token_id isect_cap(ast_t* type)
{
  for(ast_t* child = ast_child(type); child != NULL;
    child = ast_sibling(child))
  {
    if((ast_id(child) == TK_NOMINAL) || (ast_id(child) == TK_TYPEALIASREF))
    {
      token_id cap = type_cap(child);

      if((cap != TK_NONE) && !is_cap_set(cap))
        return cap;
    }
  }

  return TK_VAL;
}

// Replace the capability set of `type`, or of each member of a union, by `cap`.
// The members of an intersection get what isect_cap gives. Type arguments stay
// as they are.
static void replace_cap_sets(ast_t* type, token_id cap)
{
  switch(ast_id(type))
  {
    case TK_NOMINAL:
    case TK_TYPEALIASREF:
      if(is_cap_set(type_cap(type)))
        type_replace_cap_eph(type, cap, TK_NONE);
      break;

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
      if(ast_id(type) == TK_ISECTTYPE)
        cap = isect_cap(type);

      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
        replace_cap_sets(child, cap);
      break;

    default: {}
  }
}

// Choose the type for a type argument for `typeparam` that no alias uses.
//
// It's a subtype of the constraint, unless that depends on a type parameter.
// The compiler can still reject it as a type argument: only a concrete type
// fits a constraint with a constructor or can be a viewpoint.
static void choose_unused_type(pass_opt_t* opt, ast_t* typeparam,
  alias_param_growth_t* param)
{
  ast_t* constraint = ast_childidx(typeparam, 1);
  bool own = is_own_constraint(constraint, typeparam);
  token_id cap = TK_VAL;

  if((ast_id(constraint) != TK_NONE) && !own &&
    !type_has_typeparamref(constraint))
  {
    ast_t* type = ast_dup(constraint);

    // val is in every capability set.
    replace_cap_sets(type, TK_VAL);

    if((ast_id(type) != TK_NOMINAL) || !is_top_type(type, true, opt))
    {
      param->unused_type = type;
      return;
    }

    cap = type_cap(type);
    ast_free_unattached(type);
  }

  if(own && (type_cap(constraint) != TK_NONE) &&
    !is_cap_set(type_cap(constraint)))
    cap = type_cap(constraint);

  param->none_fits = own || !type_has_typeparamref(constraint);
  param->unused_type = type_builtin(opt, typeparam, "None");

  if(param->unused_type != NULL)
    type_replace_cap_eph(param->unused_type, cap, TK_NONE);
}

// Record which type parameters would get larger type arguments each time an
// alias is unfolded, and replacement types for unused type parameters.
// check_regular_recursion has rejected the growth that stays when the aliases
// are expanded, so the rest is in type arguments that no alias uses.
// replace_growing_args in type/typealias.c has to look at the same type
// arguments.
static void record_growth(pass_opt_t* opt, alias_graph_t* g)
{
  alias_node_t** members = (alias_node_t**)ponyint_pool_alloc_size(
    g->count * sizeof(alias_node_t*));

  for(size_t i = 0; i < g->count; i++)
    members[i] = &g->nodes[i];

  param_graph_t pg;
  size_t param_count = param_graph_init(&pg, g, members, g->count, -1,
    true);

  if(param_count > 0)
  {
    size_t size = param_count * sizeof(size_t);
    size_t* cycle = (size_t*)ponyint_pool_alloc_size(size);

    bool any_growing = find_growing_cycles(&pg, param_count, cycle);

    for(size_t i = 0; i < g->count; i++)
    {
      ast_t* def = g->nodes[i].def;
      size_t first = pg.first_param[i];
      size_t count = pg.first_param[i + 1] - first;

      if(count == 0)
        continue;

      bool has_unused = false;

      for(size_t j = 0; j < count; j++)
      {
        if(typealias_param_paths(def, j) == 0)
        {
          has_unused = true;
          break;
        }
      }

      if(!any_growing && !has_unused)
        continue;

      alias_param_growth_t* params = (alias_param_growth_t*)
        ponyint_pool_alloc_size(count * sizeof(alias_param_growth_t));
      memset(params, 0, count * sizeof(alias_param_growth_t));
      bool grows = false;

      for(size_t j = 0; j < count; j++)
      {
        params[j].cycle = any_growing ? cycle[first + j] : 0;
        grows = grows || (params[j].cycle != 0);

        if(typealias_param_paths(def, j) == 0)
          choose_unused_type(opt, ast_childidx(ast_childidx(def, 1), j),
            &params[j]);
      }

      program_set_alias_growth(def, params, count, grows);
    }

    ponyint_pool_free_size(size, cycle);
  }

  param_graph_free(&pg, g->count);
  ponyint_pool_free_size(g->count * sizeof(alias_node_t*), members);
}

static void free_graph(alias_graph_t* g)
{
  // Destroy the index first; it stores raw pointers into g->nodes,
  // so it must not outlive them. NULL free_elem keeps the destructor
  // from touching the entries themselves.
  alias_index_destroy(&g->index);

  for(size_t i = 0; i < g->count; i++)
  {
    alias_node_t* n = &g->nodes[i];
    if(n->constructive_edges != NULL)
    {
      ponyint_pool_free_size(
        n->constructive_edge_cap * sizeof(alias_node_t*),
        n->constructive_edges);
    }
    if(n->non_constructive_edges != NULL)
    {
      ponyint_pool_free_size(
        n->non_constructive_edge_cap * sizeof(alias_node_t*),
        n->non_constructive_edges);
    }
    if(n->all_edges != NULL)
    {
      ponyint_pool_free_size(
        n->all_edge_cap * sizeof(alias_node_t*), n->all_edges);
    }
  }
  ponyint_pool_free_size(g->count * sizeof(alias_node_t), g->nodes);
}

// If the names pass recorded steps for `type`, because it couldn't look into an
// alias yet, and that's possible now, the type with those steps. Otherwise
// NULL.
static ast_t* resolve_steps(ast_t* type, bool has_deferred, pass_opt_t* opt)
{
  if(ast_id(type) == TK_ARROW)
  {
    if(viewpoint_recorded_type(type) == NULL)
      return NULL;

    if(has_deferred && reify_type_hits_deferred_alias(type))
      return NULL;

    ast_t* result = viewpoint_only_steps(type, opt);

    // An `Id[X]!` with another `!` is still an `Id[X]!`. Resolve that one too,
    // because an alias around `X` in its own type arguments looks like growth.
    if((result != NULL) && (ast_id(result) == TK_TYPEALIASREF) &&
      (ast_id(ast_childidx(result, 2)) == TK_NONE) &&
      (ast_id(ast_childidx(result, 3)) != TK_NONE))
      ast_setflag(result, AST_FLAG_DEFERRED_MODIFIER);

    return result;
  }

  if((ast_id(type) != TK_TYPEALIASREF) ||
    !ast_checkflag(type, AST_FLAG_DEFERRED_MODIFIER))
    return NULL;

  if(has_deferred && reify_type_hits_deferred_alias(type))
    return NULL;

  cap_eph_op_t op = (ast_id(ast_childidx(type, 3)) == TK_ALIASED) ?
    CAP_EPH_ALIAS : CAP_EPH_CONSUME;

  if(!viewpoint_waits_for_aliases(type))
  {
    ast_t* plain = ast_dup(type);
    type_set_eph(plain, TK_NONE);
    ast_clearflag(plain, AST_FLAG_DEFERRED_MODIFIER);
    ast_t* result = add_steps(plain, &op, 1, opt);
    ast_free_unattached(plain);
    return result;
  }

  // The alias leads to a recursive one. A renaming gives its type argument, so
  // the step can move there.
  size_t renamed = typealias_renamed_param((ast_t*)ast_data(type));
  return (renamed == SIZE_MAX) ? NULL :
    add_steps(ast_childidx(ast_childidx(type, 1), renamed), &op, 1, opt);
}

// Resolve the steps in `*astp` that the names pass recorded. Otherwise, a
// default type argument such as `X!` would add a level around `X` each time
// that a recursive alias passes it on. A step stays if the alias leads to a
// recursive one and isn't a renaming, or if it's a renaming with a capability.
// Returns whether `*astp` changed.
static bool resolve_recorded_steps(ast_t** astp, ast_t* alias_def,
  alias_paths_t at, bool has_deferred, pass_opt_t* opt)
{
  bool changed = false;

  switch(ast_id(*astp))
  {
    case TK_TYPEALIASREF:
    {
      ast_t* def = (ast_t*)ast_data(*astp);
      size_t i = 0;

      for(ast_t* arg = ast_child(ast_childidx(*astp, 1)); arg != NULL;
        arg = ast_sibling(arg), i++)
      {
        if(resolve_recorded_steps(&arg, alias_def, arg_paths(def, i, at),
          has_deferred, opt))
          changed = true;
      }
      break;
    }

    case TK_NOMINAL:
    {
      ast_t* typeargs = ast_childidx(*astp, 2);

      if(resolve_recorded_steps(&typeargs, alias_def,
        alias_paths_cross(at, ALIAS_PATH_NOMINAL), has_deferred, opt))
        changed = true;
      break;
    }

    case TK_ARROW:
    {
      ast_t* left = ast_child(*astp);
      ast_t* right = ast_sibling(left);

      if(resolve_recorded_steps(&left, alias_def,
        alias_paths_cross(at, ALIAS_PATH_ARROW_LEFT), has_deferred, opt))
        changed = true;

      if(resolve_recorded_steps(&right, alias_def, at, has_deferred, opt))
        changed = true;
      break;
    }

    default:
    {
      alias_paths_t child_at = (ast_id(*astp) == TK_TUPLETYPE) ?
        alias_paths_cross(at, ALIAS_PATH_TUPLE) : at;

      for(ast_t* child = ast_child(*astp); child != NULL;
        child = ast_sibling(child))
      {
        if(resolve_recorded_steps(&child, alias_def, child_at, has_deferred,
          opt))
          changed = true;
      }
      break;
    }
  }

  bool recorded = false;
  ast_t* result;

  while((result = resolve_steps(*astp, has_deferred, opt)) != NULL)
  {
    if(!recorded && (at != 0))
    {
      ast_t* recorded_type = (ast_id(*astp) == TK_ARROW) ?
        viewpoint_recorded_type(*astp) : NULL;
      ast_t* inner = (recorded_type != NULL) ? recorded_type : *astp;

      if(isect_has_alias_isect_or_arrow(inner))
        program_add_alias_step_precheck(alias_def, *astp, at);

      recorded = true;
    }

    if(ast_checkflag(*astp, AST_FLAG_DEFAULT_TYPEARG))
      ast_setflag(result, AST_FLAG_DEFAULT_TYPEARG);

    if(ast_checkflag(*astp, AST_FLAG_BUILT_TYPE))
      ast_setflag(result, AST_FLAG_BUILT_TYPE);

    ast_replace(astp, result);
    changed = true;
  }

  return changed;
}

// Resolve the recorded steps in the definitions of the aliases. This opens
// aliases, so each new definition comes from the old ones. With the new ones, a
// definition could get larger with each alias that it goes through.
static void resolve_steps_in_bodies(pass_opt_t* opt, ast_t** alias_defs,
  size_t alias_count, bool has_deferred)
{
  size_t size = alias_count * sizeof(ast_t*);
  ast_t** bodies = (ast_t**)ponyint_pool_alloc_size(size);

  for(size_t i = 0; i < alias_count; i++)
  {
    bodies[i] = ast_dup(ast_childidx(alias_defs[i], 3));

    if(!resolve_recorded_steps(&bodies[i], alias_defs[i], 1, has_deferred, opt))
    {
      ast_free_unattached(bodies[i]);
      bodies[i] = NULL;
    }
  }

  bool changed = false;

  for(size_t i = 0; i < alias_count; i++)
  {
    if(bodies[i] == NULL)
      continue;

    ast_t* provides = ast_childidx(alias_defs[i], 3);
    ast_replace(&provides, bodies[i]);
    changed = true;
  }

  if(changed)
    program_alias_body_changed(alias_defs[0]);

  ponyint_pool_free_size(size, bodies);
}

// What a definition does with one of its type parameters.
enum
{
  // It's in the expanded definition.
  PARAM_USED = 1 << 0,
  // As PARAM_USED, or it's only in a type argument that a recursive alias
  // doesn't use. Recursive aliases aren't expanded, so those stay in place.
  PARAM_KEPT = 1 << 1,
  // It's inside a value-type intersection, also if that's only in a type
  // argument that another alias doesn't use.
  PARAM_IN_ISECT = 1 << 2,
  // As PARAM_IN_ISECT, where the reference to the alias is in the constraint
  // of a type parameter. An intersection is a type constraint there, not a
  // value type.
  PARAM_IN_ISECT_AS_CONSTRAINT = 1 << 3
};

typedef struct isect_node_t isect_node_t;

// Where a part of a definition is.
typedef struct isect_place_t
{
  // Whether an intersection is a type constraint here.
  bool constraint;
  // Whether this is in the expanded definition (see PARAM_USED).
  bool used;
  // Whether this is in what surrounds a reference to the definition (see
  // PARAM_KEPT).
  bool kept;
  // The value-type intersection that this is in, or the type argument that goes
  // into one. NULL if there is none in the definition.
  ast_t* at;
} isect_place_t;

// A reference from one definition to another one.
typedef struct isect_ref_t
{
  isect_node_t* to;
  isect_place_t place;
  struct isect_ref_t* next;
} isect_ref_t;

// The definition of a type alias, the interface of a lambda type, or the
// TK_TYPEPARAM of a type parameter with a default. The default is the
// definition there, and its type parameters are the ones in the same list. A
// type argument that the program leaves out is a reference to it. The check
// doesn't use the copy in its place, because that can have fewer intersections.
struct isect_node_t
{
  // `all_edges` has the references in the expanded definition, also those in
  // the signatures of lambda types. The other lists of edges aren't used.
  alias_node_t node;
  uint8_t* params;
  size_t param_count;

  // All references, also those in a type argument that isn't used. The second
  // list is for an alias in the constraint of a type parameter.
  isect_ref_t* refs[2];
  // The definitions that refer to this one.
  astlist_t* users;
  // Whether this is an alias whose expanded definition leads back to it.
  // typealias_is_recursive also counts type arguments that an alias doesn't
  // use.
  bool recursive;

  // The last group whose check got here, and a bit for each combination of
  // `constraint` and whether `at` is set that it got here with.
  ssize_t seen_group;
  uint8_t seen;

  bool queued;
  isect_node_t* next_queued;

  // For isect_enqueue_all: the users that it still has to look at, and the
  // definition that it came from.
  astlist_t* next_user;
  isect_node_t* came_from;
  isect_node_t* next;
};

// A definition that isect_check_group still has to look at. `constraint` and
// `at` are as in isect_place_t, for the whole definition.
typedef struct isect_visit_t
{
  isect_node_t* node;
  bool constraint;
  ast_t* at;
  struct isect_visit_t* next;
} isect_visit_t;

typedef struct isect_search_t
{
  // Only `index`, `count` and `add_edge_gen` are used. The nodes are in the
  // list.
  alias_graph_t graph;
  isect_node_t* first;
  isect_node_t* last;
  isect_node_t* queue;
  isect_node_t** queue_end;

  // The definition that the walk is in, and the flag for a type parameter that
  // is inside an intersection there.
  isect_node_t* from;
  uint8_t in_isect;

  // Whether the walk set a new flag in `params`.
  bool changed;
  // Where the walk adds to `refs`. It also adds to the edges then. NULL if it
  // only looks at type parameters.
  isect_ref_t** refs_end;
} isect_search_t;

static void isect_add_node(isect_search_t* s, ast_t* def);

static ast_t* isect_typeparams(ast_t* def)
{
  return (ast_id(def) == TK_TYPEPARAM) ? ast_parent(def) : ast_childidx(def, 1);
}

// Whether the program leaves out `arg`, the type argument for `typeparam` in
// the reference `ref`. It's NULL if its default isn't filled in yet.
static bool isect_is_default(ast_t* ref, ast_t* typeparam, ast_t* arg)
{
  uint32_t flag = (ast_id(ref) == TK_TYPEALIASREF) ?
    AST_FLAG_DEFAULT_TYPEARG : AST_FLAG_BUILT_TYPE;
  return (ast_id(ast_childidx(typeparam, 2)) != TK_NONE) &&
    ((arg == NULL) || ast_checkflag(arg, flag));
}

static ast_t* isect_typeargs(ast_t* ref)
{
  return ast_childidx(ref, (ast_id(ref) == TK_TYPEALIASREF) ? 1 : 2);
}

// Add `from` to the users of `def`, and add a node for `def` if it has none.
static void isect_add_user(isect_search_t* s, ast_t* def, ast_t* from)
{
  isect_add_node(s, def);
  isect_node_t* n = (isect_node_t*)node_for_def(&s->graph, def);

  // All references in one definition come together, so if `from` is already in
  // the list, it's the first one.
  if((n->users == NULL) || (astlist_data(n->users) != from))
    n->users = astlist_push(n->users, from);
}

// Add a node for each definition that `node`, a part of `from`, refers to.
static void isect_add_nodes(isect_search_t* s, ast_t* node, ast_t* from)
{
  if(node == NULL)
    return;

  if((ast_id(node) == TK_TYPEALIASREF) || (ast_id(node) == TK_NOMINAL))
  {
    ast_t* def = (ast_t*)ast_data(node);

    if((ast_id(node) == TK_TYPEALIASREF) || is_lambda_type_def(def))
      isect_add_user(s, def, from);

    ast_t* arg = ast_child(isect_typeargs(node));

    for(ast_t* tp = ast_child(ast_childidx(def, 1)); tp != NULL;
      tp = ast_sibling(tp))
    {
      if(isect_is_default(node, tp, arg))
        isect_add_user(s, tp, from);

      if(arg != NULL)
        arg = ast_sibling(arg);
    }
  }

  for(ast_t* child = ast_child(node); child != NULL; child = ast_sibling(child))
    isect_add_nodes(s, child, from);
}

static void isect_add_node(isect_search_t* s, ast_t* def)
{
  if(node_for_def(&s->graph, def) != NULL)
    return;

  isect_node_t* n = POOL_ALLOC(isect_node_t);
  memset(n, 0, sizeof(isect_node_t));
  alias_node_init(&n->node, def);
  n->param_count = ast_childcount(isect_typeparams(def));
  n->seen_group = -1;

  if(n->param_count > 0)
  {
    n->params = (uint8_t*)ponyint_pool_alloc_size(n->param_count);
    memset(n->params, 0, n->param_count);
  }

  if(s->last != NULL)
    s->last->next = n;
  else
    s->first = n;

  s->last = n;
  s->graph.count++;
  alias_index_put(&s->graph.index, &n->node);
}

static void isect_enqueue(isect_search_t* s, isect_node_t* n)
{
  if(n->queued)
    return;

  n->queued = true;
  n->next_queued = NULL;

  if(s->queue == NULL)
    s->queue_end = &s->queue;

  *s->queue_end = n;
  s->queue_end = &n->next_queued;
}

static isect_node_t* isect_dequeue(isect_search_t* s)
{
  isect_node_t* n = s->queue;
  s->queue = n->next_queued;
  n->queued = false;
  return n;
}

static void isect_walk(isect_search_t* s, ast_t* node, isect_place_t place);

static void isect_add_ref(isect_search_t* s, isect_node_t* to,
  isect_place_t place)
{
  if(s->refs_end == NULL)
    return;

  alias_node_t* from = &s->from->node;

  if(place.used)
    add_edge(&from->all_edges, &from->all_edge_count, &from->all_edge_cap,
      &to->node, &to->node.add_edge_gen_all, s->graph.add_edge_gen);

  isect_ref_t* ref = POOL_ALLOC(isect_ref_t);
  *ref = (isect_ref_t){to, place, NULL};
  *s->refs_end = ref;
  s->refs_end = &ref->next;
}

// The place of the type argument `arg` in a reference at `place`. `flags` are
// those of its type parameter. If the type argument isn't filled in yet, `arg`
// is the reference.
static isect_place_t isect_arg_place(ast_t* arg, uint8_t flags,
  isect_place_t place)
{
  bool kept = (flags & PARAM_KEPT) != 0;

  // A type argument is a value type, also in a constraint.
  place.constraint = false;
  place.used = place.used && ((flags & PARAM_USED) != 0);
  place.kept = place.kept && kept;

  if(!kept)
    place.at = NULL;

  if((place.at == NULL) && ((flags & PARAM_IN_ISECT) != 0))
    place.at = arg;

  return place;
}

// Walk `ref`, a reference to an alias, a lambda type, or a class or the like.
static void isect_walk_ref(isect_search_t* s, ast_t* ref, isect_place_t place)
{
  ast_t* def = (ast_t*)ast_data(ref);
  ast_t* typeargs = isect_typeargs(ref);
  isect_node_t* to = NULL;

  if(ast_id(ref) == TK_NOMINAL)
    place.constraint = false;

  if((ast_id(ref) == TK_TYPEALIASREF) || is_lambda_type_def(def))
  {
    to = (isect_node_t*)node_for_def(&s->graph, def);
    pony_assert(to != NULL);
    isect_add_ref(s, to, place);
  }

  ast_t* typeparams = ast_childidx(def, 1);
  size_t count = ast_childcount(typeparams);

  if(count == 0)
    return;

  uint8_t* flags = (uint8_t*)ponyint_pool_alloc_size(count);
  memset(flags, PARAM_USED | PARAM_KEPT, count);

  if(to != NULL)
  {
    // In the definition of a recursive alias, each intersection is a value
    // type, wherever the reference to the alias is.
    uint8_t in_isect = (place.constraint && !to->recursive) ?
      PARAM_IN_ISECT_AS_CONSTRAINT : PARAM_IN_ISECT;

    for(size_t i = 0; i < count; i++)
    {
      flags[i] = to->params[i] & (PARAM_USED | PARAM_KEPT);

      if(to->recursive)
        flags[i] |= PARAM_KEPT;

      if((to->params[i] & in_isect) != 0)
        flags[i] |= PARAM_IN_ISECT;
    }
  }

  // A default can only have type parameters that come before it, so start with
  // the last one. Add what it does with them to what `def` does with them.
  for(size_t i = count; i-- > 0;)
  {
    ast_t* tp = ast_childidx(typeparams, i);
    ast_t* arg = ast_childidx(typeargs, i);

    if(!isect_is_default(ref, tp, arg))
      continue;

    isect_node_t* d = (isect_node_t*)node_for_def(&s->graph, tp);
    pony_assert(d != NULL);
    isect_add_ref(s, d, isect_arg_place((arg != NULL) ? arg : ref, flags[i],
      place));

    for(size_t j = 0; j < i; j++)
    {
      flags[j] |= flags[i] & d->params[j] & (PARAM_USED | PARAM_KEPT);

      if(((d->params[j] & PARAM_IN_ISECT) != 0) ||
        (((d->params[j] & PARAM_KEPT) != 0) &&
        ((flags[i] & PARAM_IN_ISECT) != 0)))
        flags[j] |= PARAM_IN_ISECT;
    }
  }

  ast_t* tp = ast_child(typeparams);
  size_t i = 0;

  for(ast_t* arg = ast_child(typeargs); arg != NULL; arg = ast_sibling(arg))
  {
    if(!isect_is_default(ref, tp, arg))
      isect_walk(s, arg, isect_arg_place(arg, flags[i], place));

    tp = ast_sibling(tp);
    i++;
  }

  ponyint_pool_free_size(count, flags);
}

// Walk `node`, a part of the definition of `s->from`.
static void isect_walk(isect_search_t* s, ast_t* node, isect_place_t place)
{
  if(node == NULL)
    return;

  isect_place_t value = place;
  value.constraint = false;

  switch(ast_id(node))
  {
    case TK_TYPEALIASREF:
    case TK_NOMINAL:
      isect_walk_ref(s, node, place);
      return;

    case TK_TYPEPARAMREF:
    {
      uint8_t flags = (place.used ? PARAM_USED : 0) |
        (place.kept ? PARAM_KEPT : 0) |
        ((place.at != NULL) ? s->in_isect : 0);
      int i = typeparam_root_index(isect_typeparams(s->from->node.def),
        typeparam_root((ast_t*)ast_data(node)));

      // It can also be a type parameter of a lambda type's method.
      if((i >= 0) && ((s->from->params[i] & flags) != flags))
      {
        s->from->params[i] |= flags;
        s->changed = true;
      }

      return;
    }

    case TK_ISECTTYPE:
      if(!place.constraint && (place.at == NULL))
        place.at = node;
      break;

    case TK_UNIONTYPE:
      break;

    case TK_TYPEPARAM:
    {
      // Of the method of a lambda type.
      isect_place_t constraint = place;
      constraint.constraint = true;
      isect_walk(s, ast_childidx(node, 1), constraint);
      isect_walk(s, ast_childidx(node, 2), value);
      return;
    }

    default:
      place = value;
  }

  for(ast_t* child = ast_child(node); child != NULL; child = ast_sibling(child))
    isect_walk(s, child, place);
}

static ast_t* isect_body(ast_t* def)
{
  switch(ast_id(def))
  {
    case TK_TYPE:
      return typealias_body(def);

    case TK_TYPEPARAM:
      return ast_childidx(def, 2);

    default:
      return ast_childidx(def, 4);
  }
}

// Walk the whole definition of `n`. `constraint` is as in isect_place_t, and
// must be false if `n` isn't an alias.
static void isect_walk_def(isect_search_t* s, isect_node_t* n, bool constraint)
{
  isect_place_t place = {constraint, true, true, NULL};
  s->from = n;
  s->in_isect = constraint ? PARAM_IN_ISECT_AS_CONSTRAINT : PARAM_IN_ISECT;
  isect_walk(s, isect_body(n->node.def), place);
}

static void isect_free_refs(isect_node_t* n)
{
  for(size_t i = 0; i < 2; i++)
  {
    while(n->refs[i] != NULL)
    {
      isect_ref_t* next = n->refs[i]->next;
      POOL_FREE(isect_ref_t, n->refs[i]);
      n->refs[i] = next;
    }
  }

  n->node.all_edge_count = 0;
}

// Collect the references and the edges of each definition. They depend on
// `params`.
static void isect_collect(isect_search_t* s)
{
  for(isect_node_t* n = s->first; n != NULL; n = n->next)
  {
    isect_free_refs(n);
    s->graph.add_edge_gen++;
    s->refs_end = &n->refs[0];
    isect_walk_def(s, n, false);

    if(ast_id(n->node.def) == TK_TYPE)
    {
      s->refs_end = &n->refs[1];
      isect_walk_def(s, n, true);
    }
  }

  s->refs_end = NULL;
}

// Put all definitions in the empty queue, each one before its users, unless
// they refer to each other.
static void isect_enqueue_all(isect_search_t* s)
{
  for(isect_node_t* first = s->first; first != NULL; first = first->next)
  {
    if(first->queued)
      continue;

    isect_node_t* n = first;
    n->queued = true;
    n->next_user = n->users;
    n->came_from = NULL;

    while(n != NULL)
    {
      if(n->next_user != NULL)
      {
        isect_node_t* user = (isect_node_t*)node_for_def(&s->graph,
          (ast_t*)astlist_data(n->next_user));
        n->next_user = astlist_next(n->next_user);

        if(!user->queued)
        {
          user->queued = true;
          user->next_user = user->users;
          user->came_from = n;
          n = user;
        }
      } else {
        // All of its users are in the queue.
        n->next_queued = s->queue;

        if(s->queue == NULL)
          s->queue_end = &n->next_queued;

        s->queue = n;
        n = n->came_from;
      }
    }
  }
}

// Set `params` of each definition. They can depend on the definitions that it
// refers to, so a change puts its users back in the queue.
static void isect_find_params(isect_search_t* s)
{
  isect_enqueue_all(s);

  while(s->queue != NULL)
  {
    isect_node_t* n = isect_dequeue(s);

    if(n->param_count == 0)
      continue;

    s->changed = false;
    isect_walk_def(s, n, false);

    if(ast_id(n->node.def) == TK_TYPE)
      isect_walk_def(s, n, true);

    for(astlist_t* u = n->users; s->changed && (u != NULL);
      u = astlist_next(u))
      isect_enqueue(s,
        (isect_node_t*)node_for_def(&s->graph, (ast_t*)astlist_data(u)));
  }
}

// Find the groups of definitions that lead to each other, and set `recursive`.
// Returns the number of groups.
static size_t isect_find_groups(isect_search_t* s)
{
  ssize_t index = 0;
  ssize_t scc_top = 0;
  ssize_t scc_count = 0;
  size_t ptrs = s->graph.count * sizeof(alias_node_t*);
  size_t sizes = s->graph.count * sizeof(size_t);
  alias_node_t** scc_stack = (alias_node_t**)ponyint_pool_alloc_size(ptrs);
  alias_node_t** work_node = (alias_node_t**)ponyint_pool_alloc_size(ptrs);
  size_t* work_edge_idx = (size_t*)ponyint_pool_alloc_size(sizes);

  for(isect_node_t* n = s->first; n != NULL; n = n->next)
  {
    if(n->node.tarjan_index == -1)
      tarjan_strongconnect_iterative(&n->node, &index, scc_stack, &scc_top,
        &scc_count, work_node, work_edge_idx);
  }

  ponyint_pool_free_size(ptrs, scc_stack);
  ponyint_pool_free_size(ptrs, work_node);
  ponyint_pool_free_size(sizes, work_edge_idx);

  for(isect_node_t* n = s->first; n != NULL; n = n->next)
  {
    if(ast_id(n->node.def) != TK_TYPE)
      continue;

    // With more than one member, each one has an edge to another one.
    for(size_t e = 0; !n->recursive && (e < n->node.all_edge_count); e++)
      n->recursive = n->node.all_edges[e]->scc_id == n->node.scc_id;
  }

  return (size_t)scc_count;
}

static void isect_report(pass_opt_t* opt, isect_node_t* alias, ast_t* at)
{
  errorframe_t frame = NULL;
  ast_error_frame(&frame, alias->node.def,
    "type alias '%s' can't contain itself inside an intersection type",
    ast_name(ast_child(alias->node.def)));

  // The alias that has `at` in one of its type arguments, or the class if it's
  // a type argument itself.
  ast_t* user = ast_parent(at);

  while((user != NULL) && (ast_id(user) != TK_TYPEALIASREF) &&
    ((ast_id(user) != TK_NOMINAL) || (ast_id(at) == TK_ISECTTYPE)))
    user = ast_parent(user);

  const char* name = NULL;

  if(user != NULL)
    name = ast_name(ast_childidx(user, (ast_id(user) == TK_NOMINAL) ? 1 : 0));

  if(ast_id(at) == TK_ISECTTYPE)
  {
    ast_error_frame(&frame, at, "this is the intersection type");

    if(name != NULL)
      ast_error_frame(&frame, user,
        "it's in a type argument of '%s', so it counts even in a constraint, "
        "and even if '%s' doesn't use the argument", name, name);
  } else if(name != NULL) {
    ast_error_frame(&frame, at,
      "'%s' uses this type argument in an intersection type", name);
  } else {
    ast_error_frame(&frame, at,
      "this type argument is used in an intersection type");
  }

  errorframe_report(&frame, opt->check.errors);
}

// Add a visit at `end`, if the check of `group` didn't come to `n` in this way
// before. Returns the new end.
static isect_visit_t** isect_visit(isect_visit_t** end, isect_node_t* n,
  ssize_t group, bool constraint, ast_t* at)
{
  uint8_t way = constraint ? 2 : 1;

  if(at != NULL)
    way = (uint8_t)(way << 2);

  if(n->seen_group != group)
  {
    n->seen_group = group;
    n->seen = 0;
  }

  if((n->seen & way) != 0)
    return end;

  n->seen |= way;
  isect_visit_t* v = POOL_ALLOC(isect_visit_t);
  *v = (isect_visit_t){n, constraint, at, NULL};
  *end = v;
  return &v->next;
}

// Check the group of the recursive alias `alias`. A definition that isn't a
// recursive alias is part of each one that refers to it. A recursive alias
// isn't expanded. Reports an error and returns false if a
// reference to an alias of the group is in an intersection.
static bool isect_check_group(pass_opt_t* opt, isect_node_t* alias)
{
  ssize_t group = alias->node.scc_id;
  isect_visit_t* first = NULL;
  isect_visit_t** end = isect_visit(&first, alias, group, false, NULL);
  bool ok = true;

  while(first != NULL)
  {
    isect_visit_t* v = first;

    for(isect_ref_t* ref = v->node->refs[v->constraint ? 1 : 0];
      ok && (ref != NULL); ref = ref->next)
    {
      ast_t* at = ref->place.at;

      if((at == NULL) && ref->place.kept)
        at = v->at;

      if(!ref->to->recursive)
      {
        end = isect_visit(end, ref->to, group, ref->place.constraint, at);
      } else if(ref->to->node.scc_id == group) {
        if(at != NULL)
        {
          isect_report(opt, alias, at);
          ok = false;
        } else {
          end = isect_visit(end, ref->to, group, false, NULL);
        }
      }
    }

    first = v->next;
    POOL_FREE(isect_visit_t, v);
  }

  return ok;
}

// Check that no recursive alias contains itself inside a value-type
// intersection. Reports an error for each group of aliases that does.
static bool check_isect_cycles(pass_opt_t* opt, ast_t** alias_defs,
  size_t alias_count)
{
  isect_search_t s;
  memset(&s, 0, sizeof(isect_search_t));
  alias_index_init(&s.graph.index, alias_count);

  for(size_t i = 0; i < alias_count; i++)
    isect_add_node(&s, alias_defs[i]);

  // This also gets to the nodes that it adds.
  for(isect_node_t* n = s.first; n != NULL; n = n->next)
    isect_add_nodes(&s, isect_body(n->node.def), n->node.def);

  // The groups depend on which type arguments are used. Which ones are kept,
  // and whether an intersection in a constraint is a value type, depends on the
  // groups. So find the parameters again after the groups.
  isect_find_params(&s);
  isect_collect(&s);
  size_t size = isect_find_groups(&s) * sizeof(bool);
  isect_find_params(&s);
  isect_collect(&s);

  bool* checked = (bool*)ponyint_pool_alloc_size(size);
  memset(checked, 0, size);
  bool ok = true;

  for(isect_node_t* n = s.first; n != NULL; n = n->next)
  {
    if(!n->recursive || checked[n->node.scc_id])
      continue;

    checked[n->node.scc_id] = true;
    ok = isect_check_group(opt, n) && ok;
  }

  ponyint_pool_free_size(size, checked);
  alias_index_destroy(&s.graph.index);

  while(s.first != NULL)
  {
    isect_node_t* n = s.first;
    s.first = n->next;
    isect_free_refs(n);
    astlist_free(n->users);

    if(n->node.all_edges != NULL)
      ponyint_pool_free_size(n->node.all_edge_cap * sizeof(alias_node_t*),
        n->node.all_edges);

    if(n->params != NULL)
      ponyint_pool_free_size(n->param_count, n->params);

    POOL_FREE(isect_node_t, n);
  }

  return ok;
}

// Check every recursive group of the aliases in `alias_defs`, which must have
// each alias that one of them refers to.
// `whole_program` is whether `alias_defs` has all aliases of the program.
static bool check_aliases(pass_opt_t* opt, ast_t** alias_defs,
  size_t alias_count, bool whole_program, bool resolve_steps,
  bool has_deferred)
{
  alias_graph_t g;
  g.count = alias_count;
  g.nodes = (alias_node_t*)ponyint_pool_alloc_size(
    alias_count * sizeof(alias_node_t));

  // Pre-size the index for the known node count to avoid rehash
  // churn during insertion. ponyint_hashmap_init takes a slot
  // hint, not an exact size.
  alias_index_init(&g.index, alias_count);

  for(size_t i = 0; i < alias_count; i++)
  {
    alias_node_init(&g.nodes[i], alias_defs[i]);
    alias_index_put(&g.index, &g.nodes[i]);
  }
  g.add_edge_gen = 0;

  if(whole_program && resolve_steps && (alias_count > 0))
    reify_finalize_pending_default_prechecks(opt, alias_defs[0]);

  // Compute reference-graph edges, classifying each by whether
  // it's reached through a constructor (productive recursion) or not.
  for(size_t i = 0; i < g.count; i++)
  {
    ast_t* body = typealias_body(g.nodes[i].def);
    if(body == NULL)
      continue;

    // Bump the dedup gen before each source's collection. add_edge
    // skips a target whose matching gen field already equals this
    // value, eliminating the prior O(deg) linear scan per insertion.
    g.add_edge_gen++;

    // The body itself is the top of the alias's value structure;
    // anything reached without crossing into a nominal typearg is
    // non-constructive.
    collect_edges(&g, body, 1,
      &g.nodes[i].all_edges, &g.nodes[i].all_edge_count,
      &g.nodes[i].all_edge_cap,
      &g.nodes[i].constructive_edges, &g.nodes[i].constructive_edge_count,
      &g.nodes[i].constructive_edge_cap,
      &g.nodes[i].non_constructive_edges,
      &g.nodes[i].non_constructive_edge_count,
      &g.nodes[i].non_constructive_edge_cap);

    for(const alias_step_precheck_t* p =
      program_alias_step_prechecks(g.nodes[i].def); p != NULL; p = p->next)
    {
      collect_edges(&g, p->type, p->paths,
        &g.nodes[i].all_edges, &g.nodes[i].all_edge_count,
        &g.nodes[i].all_edge_cap,
        &g.nodes[i].constructive_edges, &g.nodes[i].constructive_edge_count,
        &g.nodes[i].constructive_edge_cap,
        &g.nodes[i].non_constructive_edges,
        &g.nodes[i].non_constructive_edge_count,
        &g.nodes[i].non_constructive_edge_cap);

      if(p->owned_temps != NULL)
      {
        collect_edges(&g, p->owned_temps, p->paths,
          &g.nodes[i].all_edges, &g.nodes[i].all_edge_count,
          &g.nodes[i].all_edge_cap,
          &g.nodes[i].constructive_edges, &g.nodes[i].constructive_edge_count,
          &g.nodes[i].constructive_edge_cap,
          &g.nodes[i].non_constructive_edges,
          &g.nodes[i].non_constructive_edge_count,
          &g.nodes[i].non_constructive_edge_cap);
      }
    }
  }

  // Tarjan's SCC over the reference graph.
  // Iterative implementation; both the SCC stack and the explicit
  // work stack are bounded by g.count, so a deep alias chain
  // (`type A1 is A2; ...`) won't blow the C stack.
  ssize_t index = 0;
  ssize_t scc_top = 0;
  ssize_t scc_count = 0;
  alias_node_t** scc_stack = (alias_node_t**)ponyint_pool_alloc_size(
    g.count * sizeof(alias_node_t*));
  alias_node_t** work_node = (alias_node_t**)ponyint_pool_alloc_size(
    g.count * sizeof(alias_node_t*));
  size_t* work_edge_idx = (size_t*)ponyint_pool_alloc_size(
    g.count * sizeof(size_t));

  for(size_t i = 0; i < g.count; i++)
  {
    if(g.nodes[i].tarjan_index == -1)
      tarjan_strongconnect_iterative(&g.nodes[i], &index,
        scc_stack, &scc_top, &scc_count, work_node, work_edge_idx);
  }

  ponyint_pool_free_size(g.count * sizeof(alias_node_t*), scc_stack);
  ponyint_pool_free_size(g.count * sizeof(alias_node_t*), work_node);
  ponyint_pool_free_size(g.count * sizeof(size_t), work_edge_idx);

  // Per-group checks: a class's type argument on every cycle, a base case, no
  // growing type arguments, and no cycle through an intersection. The check for
  // growing type arguments needs to know which aliases are renamings.
  for(size_t i = 0; i < g.count; i++)
    typealias_record_renames(g.nodes[i].def);

  if(resolve_steps)
    resolve_steps_in_bodies(opt, alias_defs, alias_count, has_deferred);

  bool groups_ok = check_groups(opt, &g) && (!whole_program ||
    check_isect_cycles(opt, alias_defs, alias_count));

  if(groups_ok && whole_program)
    record_growth(opt, &g);

  free_graph(&g);
  return groups_ok;
}

// Keep a copy of each alias, and of the interface of each lambda type that has
// an alias's type parameters, before the flatten pass reduces the viewpoints in
// them.
static void keep_written_defs(ast_t* ast)
{
  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    switch(ast_id(child))
    {
      case TK_MODULE:
      case TK_FILE:
        keep_written_defs(child);
        break;

      case TK_TYPE:
        program_keep_written_def(child);
        break;

      case TK_INTERFACE:
        if(typealias_has_alias_typeparam(child))
          program_keep_written_def(child);
        break;

      default: {}
    }
  }
}

static void collect_lambda_ifaces(ast_t* ast, ast_t*** out, size_t* count,
  size_t* cap)
{
  for(ast_t* child = ast_child(ast); child != NULL; child = ast_sibling(child))
  {
    switch(ast_id(child))
    {
      case TK_MODULE:
      case TK_FILE:
        collect_lambda_ifaces(child, out, count, cap);
        break;

      case TK_INTERFACE:
        if(is_lambda_type_def(child))
        {
          if(*count == *cap)
          {
            size_t new_cap = (*cap == 0) ? 16 : (*cap * 2);
            ast_t** grown = (ast_t**)ponyint_pool_alloc_size(
              new_cap * sizeof(ast_t*));

            if(*out != NULL)
            {
              memcpy(grown, *out, *count * sizeof(ast_t*));
              ponyint_pool_free_size(*cap * sizeof(ast_t*), *out);
            }

            *out = grown;
            *cap = new_cap;
          }

          (*out)[(*count)++] = child;
        }
        break;

      default: {}
    }
  }
}

ast_result_t pass_typealias_recursion(ast_t** astp, pass_opt_t* opt)
{
  ast_t* ast = *astp;
  // Pre-visitor invocation: this fires for every node in the AST
  // (TK_MODULE, TK_FILE, TK_TYPE, TK_CLASS, TK_ACTOR, ...) during
  // both the initial program-level walk and any sub-AST catch-up
  // walks invoked by sugar/lambda's synthesizers. Run the analysis
  // once when we see TK_PROGRAM; skip for every other node.
  //
  // A sub-AST catch-up call CAN reach here with a non-TK_PROGRAM
  // root that contains TK_TYPE definitions — but only if the
  // synthesizer produced new typealiases. Today no synthesizer does
  // (sugar/lambda only produce TK_CLASS / TK_PRIMITIVE), so the
  // skip is correct. An assertion that catches the regression is
  // not feasible from this pre-visitor — the same callback receives
  // both the initial program walk's TK_MODULE/TK_FILE nodes
  // (which legitimately contain TK_TYPE children) and any future
  // catch-up call (which shouldn't). If a synthesizer ever starts
  // producing typealiases, that synthesizer needs to either run
  // this pass at program scope on the synthesized output or call
  // the legality check directly on the new TK_TYPE nodes.
  if(ast_id(ast) != TK_PROGRAM)
    return AST_OK;

  ast_t** alias_defs = NULL;
  size_t alias_count = 0;
  size_t alias_cap = 0;
  collect_aliases(ast, &alias_defs, &alias_count, &alias_cap);

  if(alias_count == 0)
  {
    if(alias_defs != NULL)
      ponyint_pool_free_size(alias_cap * sizeof(ast_t*), alias_defs);
    return AST_OK;
  }

  // An answer about an alias from an earlier pass can be wrong.
  program_set_aliases_resolved(ast);
  program_reset_alias_recursion_caches(ast);

  bool has_deferred = program_has_deferred_defaults(ast);
  size_t deferred_cap = 0;
  ast_t** deferred_roots = NULL;
  size_t deferred_count = 0;

  if(has_deferred)
  {
    ast_t** lambda_ifaces = NULL;
    size_t iface_count = 0;
    size_t iface_cap = 0;
    collect_lambda_ifaces(ast, &lambda_ifaces, &iface_count, &iface_cap);
    deferred_cap = alias_count + iface_count;
    deferred_roots = (ast_t**)ponyint_pool_alloc_size(
      deferred_cap * sizeof(ast_t*));

    for(size_t i = 0; i < alias_count; i++)
    {
      if(reify_has_deferred_default(alias_defs[i]))
        deferred_roots[deferred_count++] = alias_defs[i];
    }

    for(size_t i = 0; i < iface_count; i++)
    {
      if(reify_has_deferred_default(lambda_ifaces[i]))
        deferred_roots[deferred_count++] = lambda_ifaces[i];
    }

    if(lambda_ifaces != NULL)
      ponyint_pool_free_size(iface_cap * sizeof(ast_t*), lambda_ifaces);

    bool step_changed = (deferred_count > 0);

    while(step_changed)
    {
      reify_deferred_stats_t stats = {false, false, false};

      if(!reify_resolve_deferred_defaults_list(deferred_roots, deferred_count,
        REIFY_DEFERRED_NONREC_ALIASES | REIFY_DEFERRED_ALLOW_WAIT, &stats, opt))
      {
        ponyint_pool_free_size(deferred_cap * sizeof(ast_t*), deferred_roots);
        ponyint_pool_free_size(alias_cap * sizeof(ast_t*), alias_defs);
        return AST_FATAL;
      }

      size_t remaining = 0;

      for(size_t i = 0; i < deferred_count; i++)
      {
        if(reify_has_deferred_default(deferred_roots[i]))
          deferred_roots[remaining++] = deferred_roots[i];
      }

      deferred_count = remaining;
      step_changed = stats.changed && (deferred_count > 0);

      if(stats.alias_body_changed)
        program_reset_alias_recursion_caches(ast);
    }
  }

  bool ok = check_aliases(opt, alias_defs, alias_count, true,
    deferred_count == 0, deferred_count > 0);

  if(!ok)
  {
    if(deferred_roots != NULL)
      ponyint_pool_free_size(deferred_cap * sizeof(ast_t*), deferred_roots);

    ponyint_pool_free_size(alias_cap * sizeof(ast_t*), alias_defs);
    return AST_FATAL;
  }

  program_set_aliases_checked(ast);

  if(!has_deferred)
  {
    reify_freeze_typeparam_default_prechecks(ast);
    ponyint_pool_free_size(alias_cap * sizeof(ast_t*), alias_defs);
    keep_written_defs(ast);
    return AST_OK;
  }

  bool needed_deferred_pass = (deferred_count > 0);
  bool steps_resolved = !needed_deferred_pass;
  bool allow_wait = true;

  // Re-validate every alias after each wave of alias-body or lambda-interface
  // changes so program_aliases_checked holds only when every alias passed
  // check_aliases in its current form.
  while(deferred_count > 0)
  {
    reify_deferred_stats_t stats = {false, false, false};
    reify_deferred_flags_t flags = REIFY_DEFERRED_WAVE_ALIAS_BODY |
      (allow_wait ? REIFY_DEFERRED_ALLOW_WAIT : REIFY_DEFERRED_NONE);

    if(!reify_resolve_deferred_defaults_list(deferred_roots, deferred_count,
      flags, &stats, opt))
    {
      program_clear_aliases_checked(ast);
      ponyint_pool_free_size(deferred_cap * sizeof(ast_t*), deferred_roots);
      ponyint_pool_free_size(alias_cap * sizeof(ast_t*), alias_defs);
      return AST_FATAL;
    }

    size_t remaining = 0;

    for(size_t i = 0; i < deferred_count; i++)
    {
      if(reify_has_deferred_default(deferred_roots[i]))
        deferred_roots[remaining++] = deferred_roots[i];
    }

    deferred_count = remaining;

    if(!stats.changed)
    {
      if(allow_wait && (stats.waited || (deferred_count > 0)))
      {
        allow_wait = false;
        continue;
      }

      break;
    }

    if(stats.alias_body_changed)
    {
      bool resolve_final_steps = (deferred_count == 0);
      program_clear_aliases_checked(ast);
      program_reset_alias_recursion_caches(ast);
      ok = check_aliases(opt, alias_defs, alias_count, true,
        resolve_final_steps, deferred_count > 0);

      if(!ok)
      {
        ponyint_pool_free_size(deferred_cap * sizeof(ast_t*), deferred_roots);
        ponyint_pool_free_size(alias_cap * sizeof(ast_t*), alias_defs);
        return AST_FATAL;
      }

      program_set_aliases_checked(ast);

      if(resolve_final_steps)
        steps_resolved = true;
    }

    allow_wait = true;
  }

  if(needed_deferred_pass && !steps_resolved)
  {
    program_clear_aliases_checked(ast);
    program_reset_alias_recursion_caches(ast);
    ok = check_aliases(opt, alias_defs, alias_count, true, true,
      deferred_count > 0);

    if(!ok)
    {
      ponyint_pool_free_size(deferred_cap * sizeof(ast_t*), deferred_roots);
      ponyint_pool_free_size(alias_cap * sizeof(ast_t*), alias_defs);
      return AST_FATAL;
    }

    program_set_aliases_checked(ast);
  }

  reify_freeze_typeparam_default_prechecks(ast);
  ponyint_pool_free_size(deferred_cap * sizeof(ast_t*), deferred_roots);
  ponyint_pool_free_size(alias_cap * sizeof(ast_t*), alias_defs);

  keep_written_defs(ast);
  return AST_OK;
}


// An alias that find_illegal_alias looks at.
typedef struct early_alias_t
{
  ast_t* def;
  // Whether find_layout_cycle is in the body of this alias, and whether it's
  // finished with it.
  bool entered;
  bool done;
} early_alias_t;

static size_t early_alias_hash(early_alias_t* a)
{
  return ponyint_hash_ptr(a->def);
}

static bool early_alias_cmp(early_alias_t* a, early_alias_t* b)
{
  return a->def == b->def;
}

static void early_alias_free(early_alias_t* a)
{
  POOL_FREE(early_alias_t, a);
}

DECLARE_HASHMAP(early_aliases, early_aliases_t, early_alias_t);
DEFINE_HASHMAP(early_aliases, early_aliases_t, early_alias_t, early_alias_hash,
  early_alias_cmp, early_alias_free);

typedef struct early_search_t
{
  early_aliases_t known;
  // The aliases in `known`, in the order they were found.
  ast_t** defs;
  size_t count;
  size_t cap;
} early_search_t;

static early_alias_t* early_alias_get(early_search_t* s, ast_t* def)
{
  early_alias_t key;
  memset(&key, 0, sizeof(early_alias_t));
  key.def = def;
  size_t index = HASHMAP_UNKNOWN;
  return early_aliases_get(&s->known, &key, &index);
}

static void early_alias_add(early_search_t* s, ast_t* def)
{
  if(early_alias_get(s, def) != NULL)
    return;

  early_alias_t* a = POOL_ALLOC(early_alias_t);
  memset(a, 0, sizeof(early_alias_t));
  a->def = def;
  early_aliases_put(&s->known, a);

  if(s->count == s->cap)
  {
    size_t new_cap = (s->cap == 0) ? 16 : (s->cap * 2);
    ast_t** grown = (ast_t**)ponyint_pool_alloc_size(new_cap * sizeof(ast_t*));

    if(s->defs != NULL)
    {
      memcpy(grown, s->defs, s->count * sizeof(ast_t*));
      ponyint_pool_free_size(s->cap * sizeof(ast_t*), s->defs);
    }

    s->defs = grown;
    s->cap = new_cap;
  }

  s->defs[s->count++] = def;
}

static void early_aliases_in(early_search_t* s, ast_t* type)
{
  if(ast_id(type) == TK_TYPEALIASREF)
    early_alias_add(s, (ast_t*)ast_data(type));

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
    early_aliases_in(s, child);
}

// How deep find_layout_cycle looks. It calls itself for each alias in a chain,
// and a chain in a valid program can be too long for that.
#define LAYOUT_CYCLE_DEPTH 1024

// How many types has_param looks at for one type argument.
#define PARAM_SEARCH_STEPS 1024

// Whether `type` has a reference to the type parameter `index` of the alias
// `def` that isn't in a class's type argument. An alias argument counts if that
// alias has such a reference to its own type parameter. `steps` limits the
// search, and the answer is false when it runs out.
static bool has_param(ast_t* type, ast_t* def, size_t index, size_t* steps)
{
  if(*steps == 0)
    return false;

  (*steps)--;

  switch(ast_id(type))
  {
    case TK_TYPEPARAMREF:
      return typealias_typeparam_index(ast_childidx(def, 1), type) == index;

    case TK_TYPEALIASREF:
    {
      ast_t* inner = (ast_t*)ast_data(type);
      ast_t* body = typealias_body(inner);
      size_t i = 0;

      for(ast_t* arg = ast_child(ast_childidx(type, 1)); arg != NULL;
        arg = ast_sibling(arg), i++)
      {
        if((body != NULL) && has_param(arg, def, index, steps) &&
          has_param(body, inner, i, steps))
          return true;
      }

      return false;
    }

    case TK_ARROW:
      return has_param(ast_childidx(type, 1), def, index, steps);

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(has_param(child, def, index, steps))
          return true;
      }

      return false;

    default: {}
  }

  return false;
}

// Whether an alias in `type` contains itself without a class's type argument in
// between. An argument of an alias counts only if has_param finds that the
// alias has it in such a place.
static bool find_layout_cycle(early_search_t* s, ast_t* type, size_t depth)
{
  if(depth == LAYOUT_CYCLE_DEPTH)
    return false;

  switch(ast_id(type))
  {
    case TK_TYPEALIASREF:
    {
      early_alias_t* a = early_alias_get(s, (ast_t*)ast_data(type));

      if(a->entered)
        return true;

      ast_t* body = typealias_body(a->def);

      if(body == NULL)
        return false;

      if(!a->done)
      {
        a->entered = true;
        bool found = find_layout_cycle(s, body, depth + 1);
        a->entered = false;
        a->done = true;

        if(found)
          return true;
      }

      size_t i = 0;

      for(ast_t* arg = ast_child(ast_childidx(type, 1)); arg != NULL;
        arg = ast_sibling(arg), i++)
      {
        size_t steps = PARAM_SEARCH_STEPS;

        if(has_param(body, a->def, i, &steps) &&
          find_layout_cycle(s, arg, depth + 1))
          return true;
      }

      return false;
    }

    case TK_UNIONTYPE:
    case TK_ISECTTYPE:
    case TK_TUPLETYPE:
    case TK_ARROW:
      for(ast_t* child = ast_child(type); child != NULL;
        child = ast_sibling(child))
      {
        if(find_layout_cycle(s, child, depth + 1))
          return true;
      }

      return false;

    default: {}
  }

  return false;
}

// Whether the alias that `ref` refers to is illegal, or refers to one that is.
static bool refers_to_illegal(pass_opt_t* opt, ast_t* ref)
{
  ast_t* def = (ast_t*)ast_data(ref);

  if(ast_checkflag(def, AST_FLAG_RECURSION_CHECKED) ||
    program_alias_early_checked(def))
    return false;

  early_search_t s;
  memset(&s, 0, sizeof(early_search_t));
  early_aliases_init(&s.known, 8);
  early_aliases_in(&s, ref);
  bool resolved = true;

  for(size_t i = 0; i < s.count; i++)
  {
    ast_t* provides = ast_childidx(s.defs[i], 3);

    if((pass_id)ast_checkflag(provides, AST_FLAG_PASS_MASK) <
      PASS_NAME_RESOLUTION)
      resolved = false;

    early_aliases_in(&s, provides);
  }

  bool illegal;

  if(resolved)
  {
    bool any_deferred = (s.count > 0) &&
      program_has_deferred_defaults(s.defs[0]) &&
      reify_alias_defs_hit_deferred(s.defs, s.count);
    bool any_pending = (s.count > 0) &&
      program_has_pending_default_prechecks(s.defs[0]);

    // The pass itself reports the errors. Skip step resolution while any alias
    // in the set still has deferred defaults or pending default prechecks so
    // alias bodies are not mutated before whole-program finalization.
    errors_t* errors = opt->check.errors;
    opt->check.errors = errors_alloc();
    illegal = !check_aliases(opt, s.defs, s.count, false,
      !any_deferred && !any_pending, any_deferred);
    errors_free(opt->check.errors);
    opt->check.errors = errors;

    for(size_t i = 0; !illegal && (i < s.count); i++)
    {
      if(!any_deferred)
        ast_setflag(s.defs[i], AST_FLAG_RECURSION_CHECKED);
      else
        program_set_alias_early_checked(s.defs[i]);
    }
  } else {
    // The check needs the whole body of each alias, and it records what it
    // finds for the later passes. So look only for a cycle that is already
    // there.
    illegal = find_layout_cycle(&s, ref, 0);
  }

  early_aliases_destroy(&s.known);
  ponyint_pool_free_size(s.cap * sizeof(ast_t*), s.defs);
  return illegal;
}

ast_t* find_illegal_alias(pass_opt_t* opt, ast_t* type)
{
  if(type == NULL)
    return NULL;

  if((ast_id(type) == TK_TYPEALIASREF) && refers_to_illegal(opt, type))
    return type;

  for(ast_t* child = ast_child(type); child != NULL; child = ast_sibling(child))
  {
    ast_t* found = find_illegal_alias(opt, child);

    if(found != NULL)
      return found;
  }

  return NULL;
}
