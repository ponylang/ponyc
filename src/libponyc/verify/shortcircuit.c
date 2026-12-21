#include "shortcircuit.h"
#include "../ast/astbuild.h"
#include "../ast/id.h"
#include "../ast/stringtab.h"
#include "../expr/call.h"
#include "../expr/control.h"
#include "../expr/match.h"
#include "../expr/operator.h"
#include "../pass/expr.h"
#include "../pass/refer.h"
#include "../pass/sugar.h"
#include "../pass/traits.h"
#include "../type/alias.h"
#include "../type/assemble.h"
#include "../type/subtype.h"
#include "../../libponyrt/mem/pool.h"
#include "ponyassert.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct sc_entry_t
{
  // Declaration node for local/param/capture, or NULL for a this-rooted field.
  ast_t* def;
  // NULL for a direct local/param/capture, or an interned field path.
  const char* path;
  sym_status_t status;
  // The first assignment to this key on some path that reaches this point, or
  // NULL. Set only for let and embed fields of this in a constructor.
  ast_t* assigned_at;
} sc_entry_t;

typedef struct sc_state_t
{
  // Kept sorted by (def, path) so lookup is O(log V) and meet is O(V).
  sc_entry_t* entries;
  size_t count;
  size_t cap;
  sym_status_t this_status;
  bool reachable;
  bool jumps_away;
} sc_state_t;

typedef enum sc_frame_kind_t
{
  SC_FRAME_TRY,
  SC_FRAME_DISPOSING,
  SC_FRAME_LOOP,
  SC_FRAME_VAR_SCOPE
} sc_frame_kind_t;

typedef struct sc_ast_set_t
{
  ast_t** items;
  size_t count;
  size_t cap;
} sc_ast_set_t;

// A return in a constructor, with a record of the statuses of the fields of
// `this` on its path.
typedef struct sc_return_site_t
{
  ast_t* site;
  sc_state_t fields;
} sc_return_site_t;

typedef struct sc_return_sites_t
{
  sc_return_site_t* items;
  size_t count;
  size_t cap;
} sc_return_sites_t;

typedef struct sc_exit_states_t
{
  sc_state_t error_state;
  sc_state_t cleanup_error_state;
  sc_state_t cleanup_explicit_error_state;
  sc_state_t return_state;
  sc_state_t break_value_state;
  sc_state_t break_novalue_state;
  sc_state_t continue_state;
  // Uninitialized TK_WHILE-owned TK_VAR nodes reached by live value breaks
  // after declaration (`seen`) and any left undefined at such a break
  // (`undef`). Dead exits leave these empty.
  sc_ast_set_t while_break_seen;
  sc_ast_set_t while_break_undef;
} sc_exit_states_t;

typedef struct sc_frame_t
{
  sc_frame_kind_t kind;
  ast_t* ast;
  // For SC_FRAME_VAR_SCOPE, optional subtree filter (e.g., a method body)
  // restricting which declarations owned by `ast` this frame tracks.
  ast_t* var_within;
  size_t loop_depth;
  bool in_body;
  // The live returns that leave this frame, in a constructor.
  sc_return_sites_t returns;
  // Uninitialized TK_VAR nodes owned by `ast` left undefined on any live
  // explicit jumping path leaving this scope after their declaration.
  sc_ast_set_t leaving_undef;
  sc_exit_states_t live;
  // Error, return, and loop-jump states routed from dead clauses to enclosing
  // frames below dead_frame_floor.
  sc_exit_states_t dead;
} sc_frame_t;

typedef struct sc_ctx_t
{
  pass_opt_t* opt;
  bool is_constructor;
  // Entity field decls (TK_FVAR/TK_FLET/TK_EMBED) when is_constructor.
  ast_t** fields;
  const char** field_names;
  size_t field_count;
  sc_frame_t* frames;
  size_t frame_count;
  size_t frame_cap;
  size_t loop_depth;
  bool in_dead_code;
  size_t dead_frame_floor;
  // Enclosing TK_WHILE during backedge condition re-walks; prevents resetting
  // TK_WHILE-owned TK_VAR declarations to SYM_UNDEFINED.
  ast_t* rewalk_while_scope;
  // Incomplete `this` nodes seen during sc_walk, checked once the walk ends so
  // sibling subexpressions know which `this` occurrences were incomplete.
  sc_ast_set_t incomplete_this;
  // TK_VAR nodes that already have a "not assigned in all code paths" error,
  // an undefined-read error or a "the left side is undefined" error. A scope
  // exit doesn't report a node in this set.
  sc_ast_set_t reported_undef_vars;
  // Nonzero while a walk's reports go to a scratch list (sc_quiet_begin).
  size_t quiet;
  // Assignments to a let or embed field already reported, so repeated walks
  // report each assignment at most once.
  sc_ast_set_t reported_reassigns;
  // Returns already reported as leaving a field of `this` undefined. A return
  // in a loop condition or a cleanup clause is walked more than once.
  sc_ast_set_t reported_returns;
  // Reads already reported as consumed or as undefined, so repeated cleanup
  // walks report each read at most once for each error.
  sc_ast_set_t reported_consumed_reads;
  sc_ast_set_t reported_undef_reads;
  // Assignment targets already reported as undefined where the assignment's
  // value is used.
  sc_ast_set_t reported_undef_targets;
} sc_ctx_t;

static sym_status_t default_status_for_key(ast_t* def, const char* path)
{
  // Direct declarations default to SYM_UNDEFINED; verify_short_circuit_fun
  // seeds parameters to SYM_DEFINED and constructor fields to SYM_UNDEFINED.
  if((def != NULL) && (path == NULL))
    return SYM_UNDEFINED;

  return SYM_DEFINED;
}

static sym_status_t status_meet(sym_status_t a, sym_status_t b)
{
  bool undefined = sym_status_is_undefined(a) || sym_status_is_undefined(b);
  bool consumed = sym_status_is_consumed(a) || sym_status_is_consumed(b);
  return sym_status_make(undefined,
    consumed ? SYM_CONSUME_FULL : SYM_CONSUME_NONE);
}

static int sc_key_cmp(const ast_t* def_a, const char* path_a,
  const ast_t* def_b, const char* path_b)
{
  if(def_a != def_b)
    return ((uintptr_t)def_a < (uintptr_t)def_b) ? -1 : 1;

  if(path_a != path_b)
    return ((uintptr_t)path_a < (uintptr_t)path_b) ? -1 : 1;

  return 0;
}

static sc_state_t sc_state_empty(bool reachable)
{
  sc_state_t s;
  s.entries = NULL;
  s.count = 0;
  s.cap = 0;
  s.this_status = SYM_DEFINED;
  s.reachable = reachable;
  s.jumps_away = !reachable;
  return s;
}

static void sc_state_free(sc_state_t* s)
{
  if(s->entries != NULL)
  {
    ponyint_pool_free_size(s->cap * sizeof(sc_entry_t), s->entries);
    s->entries = NULL;
  }

  s->count = 0;
  s->cap = 0;
}

static sc_state_t sc_state_clone(const sc_state_t* src)
{
  sc_state_t dst;
  dst.count = src->count;
  dst.cap = src->count;
  dst.this_status = src->this_status;
  dst.reachable = src->reachable;
  dst.jumps_away = src->jumps_away;

  if(src->count > 0)
  {
    size_t bytes = src->count * sizeof(sc_entry_t);
    dst.entries = (sc_entry_t*)ponyint_pool_alloc_size(bytes);
    memcpy(dst.entries, src->entries, bytes);
  }
  else
  {
    dst.entries = NULL;
  }

  return dst;
}

static void sc_state_reserve(sc_state_t* s, size_t needed)
{
  if(needed <= s->cap)
    return;

  size_t new_cap = (s->cap == 0) ? 8 : s->cap;

  while(new_cap < needed)
    new_cap *= 2;

  sc_entry_t* next = (sc_entry_t*)ponyint_pool_alloc_size(
    new_cap * sizeof(sc_entry_t));

  if(s->entries != NULL)
  {
    memcpy(next, s->entries, s->count * sizeof(sc_entry_t));
    ponyint_pool_free_size(s->cap * sizeof(sc_entry_t), s->entries);
  }

  s->entries = next;
  s->cap = new_cap;
}

static bool sc_state_find(const sc_state_t* s, ast_t* def, const char* path,
  size_t* out_idx)
{
  size_t lo = 0;
  size_t hi = s->count;

  while(lo < hi)
  {
    size_t mid = lo + (hi - lo) / 2;
    int cmp = sc_key_cmp(s->entries[mid].def, s->entries[mid].path, def, path);

    if(cmp < 0)
      lo = mid + 1;
    else if(cmp > 0)
      hi = mid;
    else
    {
      *out_idx = mid;
      return true;
    }
  }

  *out_idx = lo;
  return false;
}

static sym_status_t sc_state_get(const sc_state_t* s, ast_t* def,
  const char* path)
{
  size_t idx = 0;

  if(sc_state_find(s, def, path, &idx))
    return s->entries[idx].status;

  return default_status_for_key(def, path);
}

static size_t sc_state_set(sc_state_t* s, ast_t* def, const char* path,
  sym_status_t status)
{
  size_t idx = 0;

  if(sc_state_find(s, def, path, &idx))
  {
    s->entries[idx].status = status;
    return idx;
  }

  sc_state_reserve(s, s->count + 1);

  if(idx < s->count)
  {
    memmove(&s->entries[idx + 1], &s->entries[idx],
      (s->count - idx) * sizeof(sc_entry_t));
  }

  s->entries[idx].def = def;
  s->entries[idx].path = path;
  s->entries[idx].status = status;
  s->entries[idx].assigned_at = NULL;
  s->count++;
  return idx;
}

static ast_t* sc_state_assigned_at(const sc_state_t* s, ast_t* def,
  const char* path)
{
  size_t idx = 0;

  if(sc_state_find(s, def, path, &idx))
    return s->entries[idx].assigned_at;

  return NULL;
}

static void sc_state_set_assigned(sc_state_t* s, ast_t* def, const char* path,
  ast_t* assignment)
{
  size_t idx = sc_state_set(s, def, path, SYM_DEFINED);

  if(s->entries[idx].assigned_at == NULL)
    s->entries[idx].assigned_at = assignment;
}

// The state a walk from `cur` leaves, given that a walk of the same code from
// `prev_in`, equal to `cur`, left `prev_out`. Equal states can record different
// assignments for the same keys (sc_state_equal compares only whether a key
// has one), so where `prev_out` keeps the assignment it inherited from
// `prev_in`, the result takes the one from `cur`.
static sc_state_t sc_state_reuse(const sc_state_t* prev_out,
  const sc_state_t* prev_in, const sc_state_t* cur)
{
  sc_state_t result = sc_state_clone(prev_out);

  for(size_t i = 0; i < result.count; i++)
  {
    sc_entry_t* e = &result.entries[i];

    if((e->assigned_at != NULL) &&
      (sc_state_assigned_at(prev_in, e->def, e->path) == e->assigned_at))
      e->assigned_at = sc_state_assigned_at(cur, e->def, e->path);
  }

  return result;
}

static void sc_state_append_sorted(sc_state_t* s, ast_t* def, const char* path,
  sym_status_t status, ast_t* assigned_at)
{
  pony_assert((s->count == 0) ||
    (sc_key_cmp(s->entries[s->count - 1].def, s->entries[s->count - 1].path,
      def, path) < 0));
  sc_state_reserve(s, s->count + 1);
  s->entries[s->count].def = def;
  s->entries[s->count].path = path;
  s->entries[s->count].status = status;
  s->entries[s->count].assigned_at = assigned_at;
  s->count++;
}

static void sc_state_reset_subfields(sc_state_t* s, ast_t* def,
  const char* prefix)
{
  size_t prefix_len = (prefix != NULL) ? strlen(prefix) : 0;

  for(size_t i = 0; i < s->count; i++)
  {
    if((s->entries[i].def != def) || (s->entries[i].path == NULL))
      continue;

    if(prefix == NULL)
    {
      s->entries[i].status = SYM_DEFINED;
    }
    else if((strncmp(s->entries[i].path, prefix, prefix_len) == 0) &&
      (s->entries[i].path[prefix_len] == '.'))
    {
      s->entries[i].status = SYM_DEFINED;
    }
  }
}

static bool sc_state_equal(const sc_state_t* a, const sc_state_t* b)
{
  if((a->reachable != b->reachable) || (a->jumps_away != b->jumps_away) ||
    (a->this_status != b->this_status))
    return false;

  size_t i = 0;
  size_t j = 0;

  while((i < a->count) && (j < b->count))
  {
    const sc_entry_t* ea = &a->entries[i];
    const sc_entry_t* eb = &b->entries[j];
    int cmp = sc_key_cmp(ea->def, ea->path, eb->def, eb->path);

    if(cmp < 0)
    {
      if((ea->status != default_status_for_key(ea->def, ea->path)) ||
        (ea->assigned_at != NULL))
        return false;
      i++;
    }
    else if(cmp > 0)
    {
      if((eb->status != default_status_for_key(eb->def, eb->path)) ||
        (eb->assigned_at != NULL))
        return false;
      j++;
    }
    else
    {
      if((ea->status != eb->status) ||
        ((ea->assigned_at != NULL) != (eb->assigned_at != NULL)))
        return false;
      i++;
      j++;
    }
  }

  for(; i < a->count; i++)
  {
    if((a->entries[i].status !=
      default_status_for_key(a->entries[i].def, a->entries[i].path)) ||
      (a->entries[i].assigned_at != NULL))
      return false;
  }

  for(; j < b->count; j++)
  {
    if((b->entries[j].status !=
      default_status_for_key(b->entries[j].def, b->entries[j].path)) ||
      (b->entries[j].assigned_at != NULL))
      return false;
  }

  return true;
}

static sc_state_t sc_state_meet(const sc_state_t* a, const sc_state_t* b)
{
  bool a_live = a->reachable && !a->jumps_away;
  bool b_live = b->reachable && !b->jumps_away;

  if(!a_live && !b_live)
    return sc_state_empty(false);

  if(!a_live)
    return sc_state_clone(b);

  if(!b_live)
    return sc_state_clone(a);

  sc_state_t out = sc_state_empty(true);
  out.this_status = status_meet(a->this_status, b->this_status);

  if((a->count > 0) || (b->count > 0))
    sc_state_reserve(&out, a->count + b->count);

  size_t i = 0;
  size_t j = 0;

  while((i < a->count) && (j < b->count))
  {
    const sc_entry_t* ea = &a->entries[i];
    const sc_entry_t* eb = &b->entries[j];
    int cmp = sc_key_cmp(ea->def, ea->path, eb->def, eb->path);

    if(cmp < 0)
    {
      sym_status_t sb = default_status_for_key(ea->def, ea->path);
      sc_state_append_sorted(&out, ea->def, ea->path,
        status_meet(ea->status, sb), ea->assigned_at);
      i++;
    }
    else if(cmp > 0)
    {
      sym_status_t sa = default_status_for_key(eb->def, eb->path);
      sc_state_append_sorted(&out, eb->def, eb->path,
        status_meet(sa, eb->status), eb->assigned_at);
      j++;
    }
    else
    {
      sc_state_append_sorted(&out, ea->def, ea->path,
        status_meet(ea->status, eb->status),
        (ea->assigned_at != NULL) ? ea->assigned_at : eb->assigned_at);
      i++;
      j++;
    }
  }

  for(; i < a->count; i++)
  {
    const sc_entry_t* ea = &a->entries[i];
    sym_status_t sb = default_status_for_key(ea->def, ea->path);
    sc_state_append_sorted(&out, ea->def, ea->path,
      status_meet(ea->status, sb), ea->assigned_at);
  }

  for(; j < b->count; j++)
  {
    const sc_entry_t* eb = &b->entries[j];
    sym_status_t sa = default_status_for_key(eb->def, eb->path);
    sc_state_append_sorted(&out, eb->def, eb->path,
      status_meet(sa, eb->status), eb->assigned_at);
  }

  return out;
}

static void sc_accum_merge(sc_state_t* accum, const sc_state_t* snapshot)
{
  sc_state_t live = sc_state_clone(snapshot);
  live.reachable = true;
  live.jumps_away = false;

  if(!accum->reachable)
  {
    sc_state_free(accum);
    *accum = live;
    return;
  }

  sc_state_t merged = sc_state_meet(accum, &live);
  sc_state_free(&live);
  sc_state_free(accum);
  *accum = merged;
}

static void sc_state_mark_jumping(sc_state_t* dst, const sc_state_t* fallback)
{
  if(dst != fallback)
  {
    sc_state_free(dst);
    *dst = sc_state_clone(fallback);
  }

  dst->jumps_away = true;
}

static bool sc_ast_set_contains(const sc_ast_set_t* set, ast_t* node)
{
  for(size_t i = 0; i < set->count; i++)
  {
    if(set->items[i] == node)
      return true;
  }

  return false;
}

static bool sc_ast_set_insert(sc_ast_set_t* set, ast_t* node)
{
  if(sc_ast_set_contains(set, node))
    return false;

  if(set->count == set->cap)
  {
    size_t new_cap = (set->cap == 0) ? 4 : (set->cap * 2);
    ast_t** next = (ast_t**)ponyint_pool_alloc_size(new_cap * sizeof(ast_t*));

    if(set->count > 0)
      memcpy(next, set->items, set->count * sizeof(ast_t*));

    if(set->items != NULL)
      ponyint_pool_free_size(set->cap * sizeof(ast_t*), set->items);

    set->items = next;
    set->cap = new_cap;
  }

  set->items[set->count++] = node;
  return true;
}

static void sc_ast_set_init(sc_ast_set_t* set)
{
  set->items = NULL;
  set->count = 0;
  set->cap = 0;
}

static void sc_ast_set_merge(sc_ast_set_t* dst, const sc_ast_set_t* src)
{
  for(size_t i = 0; i < src->count; i++)
    sc_ast_set_insert(dst, src->items[i]);
}

static void sc_ast_set_free(sc_ast_set_t* set)
{
  if(set->items != NULL)
  {
    ponyint_pool_free_size(set->cap * sizeof(ast_t*), set->items);
    set->items = NULL;
  }

  set->count = 0;
  set->cap = 0;
}

static void sc_ctx_free(sc_ctx_t* ctx)
{
  sc_ast_set_free(&ctx->reported_undef_vars);
  sc_ast_set_free(&ctx->reported_reassigns);
  sc_ast_set_free(&ctx->reported_returns);
  sc_ast_set_free(&ctx->reported_consumed_reads);
  sc_ast_set_free(&ctx->reported_undef_reads);
  sc_ast_set_free(&ctx->reported_undef_targets);
  sc_ast_set_free(&ctx->incomplete_this);

  if(ctx->frames != NULL)
  {
    ponyint_pool_free_size(ctx->frame_cap * sizeof(sc_frame_t), ctx->frames);
    ctx->frames = NULL;
    ctx->frame_count = 0;
    ctx->frame_cap = 0;
  }

  if(ctx->fields != NULL)
  {
    ponyint_pool_free_size(ctx->field_count * sizeof(ast_t*), ctx->fields);
    ponyint_pool_free_size(ctx->field_count * sizeof(const char*),
      ctx->field_names);
    ctx->fields = NULL;
    ctx->field_names = NULL;
    ctx->field_count = 0;
  }
}

static void sc_return_sites_init(sc_return_sites_t* r)
{
  r->items = NULL;
  r->count = 0;
  r->cap = 0;
}

static void sc_return_sites_free(sc_return_sites_t* r)
{
  for(size_t i = 0; i < r->count; i++)
    sc_state_free(&r->items[i].fields);

  if(r->items != NULL)
    ponyint_pool_free_size(r->cap * sizeof(sc_return_site_t), r->items);

  sc_return_sites_init(r);
}

static void sc_return_sites_reserve(sc_return_sites_t* r, size_t count)
{
  if(count <= r->cap)
    return;

  size_t new_cap = (r->cap == 0) ? 4 : (r->cap * 2);

  while(new_cap < count)
    new_cap *= 2;

  sc_return_site_t* next = (sc_return_site_t*)ponyint_pool_alloc_size(
    new_cap * sizeof(sc_return_site_t));

  if(r->count > 0)
    memcpy(next, r->items, r->count * sizeof(sc_return_site_t));

  if(r->items != NULL)
    ponyint_pool_free_size(r->cap * sizeof(sc_return_site_t), r->items);

  r->items = next;
  r->cap = new_cap;
}

static void sc_return_sites_push(sc_return_sites_t* r, ast_t* site,
  sc_state_t fields)
{
  sc_return_sites_reserve(r, r->count + 1);
  r->items[r->count].site = site;
  r->items[r->count].fields = fields;
  r->count++;
}

// Move every return in `from` to the end of `to`, leaving `from` empty.
static void sc_return_sites_move(sc_return_sites_t* to, sc_return_sites_t* from)
{
  sc_return_sites_reserve(to, to->count + from->count);

  if(from->count > 0)
  {
    memcpy(&to->items[to->count], from->items,
      from->count * sizeof(sc_return_site_t));
    to->count += from->count;
  }

  if(from->items != NULL)
    ponyint_pool_free_size(from->cap * sizeof(sc_return_site_t), from->items);

  sc_return_sites_init(from);
}

static void sc_exit_states_init(sc_exit_states_t* e)
{
  e->error_state = sc_state_empty(false);
  e->cleanup_error_state = sc_state_empty(false);
  e->cleanup_explicit_error_state = sc_state_empty(false);
  e->return_state = sc_state_empty(false);
  e->break_value_state = sc_state_empty(false);
  e->break_novalue_state = sc_state_empty(false);
  e->continue_state = sc_state_empty(false);
  sc_ast_set_init(&e->while_break_seen);
  sc_ast_set_init(&e->while_break_undef);
}

static void sc_exit_states_free(sc_exit_states_t* e)
{
  sc_state_free(&e->error_state);
  sc_state_free(&e->cleanup_error_state);
  sc_state_free(&e->cleanup_explicit_error_state);
  sc_state_free(&e->return_state);
  sc_state_free(&e->break_value_state);
  sc_state_free(&e->break_novalue_state);
  sc_state_free(&e->continue_state);
  sc_ast_set_free(&e->while_break_seen);
  sc_ast_set_free(&e->while_break_undef);
}

static void sc_frame_init(sc_frame_t* f, sc_frame_kind_t kind, ast_t* ast,
  size_t loop_depth)
{
  f->kind = kind;
  f->ast = ast;
  f->var_within = NULL;
  f->loop_depth = loop_depth;
  f->in_body = true;
  sc_return_sites_init(&f->returns);
  sc_ast_set_init(&f->leaving_undef);
  sc_exit_states_init(&f->live);
  sc_exit_states_init(&f->dead);
}

static void sc_frame_free(sc_frame_t* f)
{
  sc_return_sites_free(&f->returns);
  sc_ast_set_free(&f->leaving_undef);
  sc_exit_states_free(&f->live);
  sc_exit_states_free(&f->dead);
}

static size_t sc_push_frame(sc_ctx_t* ctx, sc_frame_kind_t kind, ast_t* ast,
  size_t loop_depth)
{
  if(ctx->frame_count == ctx->frame_cap)
  {
    size_t new_cap = (ctx->frame_cap == 0) ? 8 : (ctx->frame_cap * 2);
    sc_frame_t* next = (sc_frame_t*)ponyint_pool_alloc_size(
      new_cap * sizeof(sc_frame_t));

    if(ctx->frames != NULL)
    {
      memcpy(next, ctx->frames, ctx->frame_count * sizeof(sc_frame_t));
      ponyint_pool_free_size(ctx->frame_cap * sizeof(sc_frame_t), ctx->frames);
    }

    ctx->frames = next;
    ctx->frame_cap = new_cap;
  }

  size_t idx = ctx->frame_count++;
  sc_frame_init(&ctx->frames[idx], kind, ast, loop_depth);
  return idx;
}

static sc_frame_t sc_pop_frame(sc_ctx_t* ctx)
{
  pony_assert(ctx->frame_count > 0);
  return ctx->frames[--ctx->frame_count];
}

static bool sc_all_fields_defined(sc_ctx_t* ctx, const sc_state_t* state)
{
  for(size_t i = 0; i < ctx->field_count; i++)
  {
    if(sc_state_get(state, NULL, ctx->field_names[i]) != SYM_DEFINED)
      return false;
  }

  return true;
}

static bool sc_first_report(sc_ctx_t* ctx, sc_ast_set_t* reported, ast_t* ast);

static void sc_report_incomplete_return(sc_ctx_t* ctx, ast_t* site)
{
  if(sc_first_report(ctx, &ctx->reported_returns, site))
    ast_error(ctx->opt->check.errors, site,
      "all fields must be defined before constructor returns");
}

// Report each return in `returns` whose path leaves a field undefined, and
// free `returns`. `state` is the returns' joined state. A field that a cleanup
// clause consumes is not defined in `state`, but a record keeps the field's
// status from before the clause. So if `state` has a field that isn't defined
// and no record does, report the first return.
static bool sc_check_constructor_returns(sc_ctx_t* ctx,
  const sc_state_t* state, sc_return_sites_t* returns)
{
  bool ok = true;

  for(size_t i = 0; i < returns->count; i++)
  {
    if(!sc_all_fields_defined(ctx, &returns->items[i].fields))
    {
      sc_report_incomplete_return(ctx, returns->items[i].site);
      ok = false;
    }
  }

  if(ok && (returns->count > 0) && !sc_all_fields_defined(ctx, state))
  {
    sc_report_incomplete_return(ctx, returns->items[0].site);
    ok = false;
  }

  sc_return_sites_free(returns);
  return ok;
}

// The statuses of the fields of `this` in `state`.
static sc_state_t sc_field_statuses(sc_ctx_t* ctx, const sc_state_t* state)
{
  sc_state_t fields = sc_state_empty(true);

  for(size_t i = 0; i < ctx->field_count; i++)
  {
    sc_state_set(&fields, NULL, ctx->field_names[i],
      sc_state_get(state, NULL, ctx->field_names[i]));
  }

  return fields;
}

// Set each field that `out`, the joined return state after a cleanup clause,
// has defined to defined in the record of each return in `returns`. A cleanup
// clause assigns, consumes or keeps each field whatever the other
// fields are, so a field that it leaves defined on the joined state is defined
// after it on each return's path.
static void sc_define_return_fields(sc_ctx_t* ctx, sc_return_sites_t* returns,
  const sc_state_t* out)
{
  for(size_t i = 0; i < ctx->field_count; i++)
  {
    if(sc_state_get(out, NULL, ctx->field_names[i]) != SYM_DEFINED)
      continue;

    for(size_t j = 0; j < returns->count; j++)
    {
      sc_state_set(&returns->items[j].fields, NULL, ctx->field_names[i],
        SYM_DEFINED);
    }
  }
}

static bool sc_check_constructor_fields(sc_ctx_t* ctx, const sc_state_t* state,
  ast_t* site)
{
  if(!ctx->is_constructor)
    return true;

  bool ok = true;

  for(size_t i = 0; i < ctx->field_count; i++)
  {
    sym_status_t st = sc_state_get(state, NULL, ctx->field_names[i]);

    if(st != SYM_DEFINED)
    {
      ast_error(ctx->opt->check.errors, ctx->fields[i],
        "field left undefined in constructor");
      ast_error_continue(ctx->opt->check.errors, site,
        "constructor with undefined fields is here");
      ok = false;
    }
  }

  return ok;
}

static sc_exit_states_t* sc_frame_exits(sc_ctx_t* ctx, size_t frame_idx)
{
  sc_frame_t* f = &ctx->frames[frame_idx];

  if(ctx->in_dead_code && (frame_idx < ctx->dead_frame_floor))
    return &f->dead;

  return &f->live;
}

static bool sc_is_uninit_var_sym(const symbol_t* sym);
static void sc_push_var_scope_frame(sc_ctx_t* ctx, ast_t* scope_ast,
  ast_t* within_ast)
{
  size_t idx = sc_push_frame(ctx, SC_FRAME_VAR_SCOPE, scope_ast,
    ctx->loop_depth);
  ctx->frames[idx].var_within = within_ast;
}

// Whether `def`, a local declared without a value and not as an assignment's
// target, comes after `jump` in evaluation order. Such a declaration can't be
// an operand (expr_local), and a parenthesised operand sequence has its own
// scope, so when it shares a scope with the jump it is a statement of that
// scope's sequence, or the jump's value. Source order is evaluation order for
// a statement.
static bool sc_declared_after_jump(ast_t* def, ast_t* jump)
{
  if(ast_is_within(def, jump))
    return false;

  return (ast_line(def) > ast_line(jump)) ||
    ((ast_line(def) == ast_line(jump)) && (ast_pos(def) > ast_pos(jump)));
}

static void sc_record_var_scope_jump(sc_ctx_t* ctx, size_t frame_idx,
  const sc_state_t* state, ast_t* jump_site)
{
  pony_assert(jump_site != NULL);

  if(ctx->in_dead_code && (frame_idx < ctx->dead_frame_floor))
    return;

  sc_frame_t* f = &ctx->frames[frame_idx];
  pony_assert(f->kind == SC_FRAME_VAR_SCOPE);
  symtab_t* symtab = ast_get_symtab(f->ast);

  if(symtab == NULL)
    return;

  size_t i = HASHMAP_BEGIN;
  symbol_t* sym;

  while((sym = symtab_next(symtab, &i)) != NULL)
  {
    if(!sc_is_uninit_var_sym(sym))
      continue;

    if((f->var_within != NULL) && !ast_is_within(sym->def, f->var_within))
      continue;

    if(sc_declared_after_jump(sym->def, jump_site))
      continue;

    if(sym_status_is_undefined(sc_state_get(state, sym->def, NULL)))
      sc_ast_set_insert(&f->leaving_undef, sym->def);
  }
}

static void sc_route_error_to_frame(sc_frame_t* f, sc_exit_states_t* exits,
  const sc_state_t* state, bool is_explicit)
{
  if((f->kind == SC_FRAME_TRY) && f->in_body)
  {
    sc_accum_merge(&exits->error_state, state);
    return;
  }

  pony_assert((f->kind == SC_FRAME_TRY) || (f->kind == SC_FRAME_DISPOSING));

  if(is_explicit)
    sc_accum_merge(&exits->cleanup_explicit_error_state, state);
  else
    sc_accum_merge(&exits->cleanup_error_state, state);
}

static void sc_route_error(sc_ctx_t* ctx, const sc_state_t* state,
  bool is_explicit, ast_t* jump_site)
{
  pony_assert(is_explicit == (jump_site != NULL));

  for(size_t i = ctx->frame_count; i > 0; i--)
  {
    sc_frame_t* f = &ctx->frames[i - 1];

    if(f->kind == SC_FRAME_VAR_SCOPE)
    {
      if(is_explicit)
        sc_record_var_scope_jump(ctx, i - 1, state, jump_site);

      continue;
    }

    if((f->kind == SC_FRAME_TRY) || (f->kind == SC_FRAME_DISPOSING))
    {
      sc_route_error_to_frame(f, sc_frame_exits(ctx, i - 1), state,
        is_explicit);
      return;
    }
  }
}

// Route the returns in `returns`, whose joined state is `state`, to the
// innermost `try` or `with`, or check them if there is none. Takes ownership of
// `returns`.
static bool sc_route_return(sc_ctx_t* ctx, const sc_state_t* state,
  sc_return_sites_t* returns, ast_t* order_site)
{
  for(size_t i = ctx->frame_count; i > 0; i--)
  {
    sc_frame_t* f = &ctx->frames[i - 1];

    if(f->kind == SC_FRAME_VAR_SCOPE)
    {
      sc_record_var_scope_jump(ctx, i - 1, state, order_site);
      continue;
    }

    if((f->kind == SC_FRAME_TRY) || (f->kind == SC_FRAME_DISPOSING))
    {
      sc_exit_states_t* exits = sc_frame_exits(ctx, i - 1);
      sc_accum_merge(&exits->return_state, state);

      if(exits == &f->live)
        sc_return_sites_move(&f->returns, returns);
      else
        sc_return_sites_free(returns);

      return true;
    }
  }

  if(ctx->in_dead_code)
  {
    sc_return_sites_free(returns);
    return true;
  }

  return sc_check_constructor_returns(ctx, state, returns);
}

static bool sc_is_assign_left(ast_t* ast)
{
  ast_t* child = ast;
  ast_t* p = ast_parent(child);

  while((p != NULL) && ((ast_id(p) == TK_TUPLE) ||
    ((ast_id(p) == TK_SEQ) && (ast_childcount(p) == 1))))
  {
    child = p;
    p = ast_parent(child);
  }

  return (p != NULL) && (ast_id(p) == TK_ASSIGN) && (ast_child(p) == child);
}

static bool sc_is_uninit_var_sym(const symbol_t* sym)
{
  return (sym->def != NULL) && (ast_id(sym->def) == TK_VAR) &&
    !sc_is_assign_left(sym->def);
}

static void sc_report_undef_var(sc_ctx_t* ctx, ast_t* def, const char* name)
{
  if((ctx->quiet > 0) || !sc_ast_set_insert(&ctx->reported_undef_vars, def))
    return;

  ast_error(ctx->opt->check.errors, def,
    "Local variable %s is not assigned a value in all code paths", name);
}

static bool sc_has_uninit_var_within(ast_t* scope_ast, ast_t* within_ast)
{
  symtab_t* symtab = ast_get_symtab(scope_ast);

  if(symtab == NULL)
    return false;

  size_t i = HASHMAP_BEGIN;
  symbol_t* sym;

  while((sym = symtab_next(symtab, &i)) != NULL)
  {
    if(sc_is_uninit_var_sym(sym) && ast_is_within(sym->def, within_ast))
      return true;
  }

  return false;
}

static bool sc_check_scope_vars_defined_within(sc_ctx_t* ctx, ast_t* scope_ast,
  ast_t* within_ast, const sc_state_t* state)
{
  symtab_t* symtab = ast_get_symtab(scope_ast);

  if(symtab == NULL)
    return true;

  bool ok = true;
  size_t i = HASHMAP_BEGIN;
  symbol_t* sym;

  while((sym = symtab_next(symtab, &i)) != NULL)
  {
    if(!sc_is_uninit_var_sym(sym) ||
      ((within_ast != NULL) && !ast_is_within(sym->def, within_ast)))
      continue;

    if(sym_status_is_undefined(sc_state_get(state, sym->def, NULL)))
    {
      sc_report_undef_var(ctx, sym->def, sym->name);
      ok = false;
    }
  }

  return ok;
}

static bool sc_check_scope_vars_defined(sc_ctx_t* ctx, ast_t* scope_ast,
  const sc_state_t* state)
{
  return sc_check_scope_vars_defined_within(ctx, scope_ast, NULL, state);
}

// For a scope with no reachable normal exit, an uninitialized `var` local must
// be assigned on every live explicit jump leaving the scope after its
// declaration (including crossed `try ... then` clauses).
static bool sc_check_var_scope_jumps(sc_ctx_t* ctx, ast_t* scope_ast,
  ast_t* within_ast, const sc_ast_set_t* leaving_undef)
{
  symtab_t* symtab = ast_get_symtab(scope_ast);

  if(symtab == NULL)
    return true;

  bool ok = true;
  size_t i = HASHMAP_BEGIN;
  symbol_t* sym;

  while((sym = symtab_next(symtab, &i)) != NULL)
  {
    if(!sc_is_uninit_var_sym(sym) ||
      ((within_ast != NULL) && !ast_is_within(sym->def, within_ast)))
      continue;

    if(sc_ast_set_contains(leaving_undef, sym->def))
    {
      sc_report_undef_var(ctx, sym->def, sym->name);
      ok = false;
    }
  }

  return ok;
}

static bool sc_check_var_scope_part(sc_ctx_t* ctx, ast_t* scope_ast,
  ast_t* within_ast, const sc_state_t* state,
  const sc_ast_set_t* leaving_undef)
{
  if(state->jumps_away)
  {
    return (leaving_undef == NULL) || sc_check_var_scope_jumps(ctx, scope_ast,
      within_ast, leaving_undef);
  }

  return sc_check_scope_vars_defined_within(ctx, scope_ast, within_ast, state);
}

static bool sc_finish_var_scope(sc_ctx_t* ctx, ast_t* scope_ast,
  ast_t* within_ast, bool track_vars, const sc_state_t* state, bool ok)
{
  sc_frame_t var_frame;

  if(track_vars)
  {
    var_frame = sc_pop_frame(ctx);
    pony_assert(var_frame.kind == SC_FRAME_VAR_SCOPE);
  }

  if(ast_has_scope(scope_ast) &&
    !sc_check_var_scope_part(ctx, scope_ast, within_ast, state,
      track_vars ? &var_frame.leaving_undef : NULL))
    ok = false;

  if(track_vars)
    sc_frame_free(&var_frame);

  return ok;
}

static bool sc_is_rewalk_while_var(const sc_ctx_t* ctx, ast_t* decl)
{
  if((ctx->rewalk_while_scope == NULL) || (ast_id(decl) != TK_VAR))
    return false;

  symtab_t* tab = ast_get_symtab(ctx->rewalk_while_scope);

  if(tab == NULL)
    return false;

  ast_t* id = ast_child(decl);

  if((id == NULL) || (ast_id(id) != TK_ID))
    return false;

  return symtab_find(tab, ast_name(id), NULL) == decl;
}

// Check definite assignment for uninitialized TK_WHILE-owned vars: every live
// body/else exit and every live value break after the variable's declaration
// must assign it; when neither body nor else exits normally and no live value
// break follows the declaration, every live explicit jump leaving the loop
// after the declaration must assign it.
static bool sc_check_while_vars_defined(sc_ctx_t* ctx, ast_t* while_ast,
  const sc_state_t* body_then_cond, const sc_state_t* else_exit,
  const sc_exit_states_t* live_exits, const sc_ast_set_t* leaving_undef)
{
  symtab_t* symtab = ast_get_symtab(while_ast);

  if(symtab == NULL)
    return true;

  bool body_live = body_then_cond->reachable && !body_then_cond->jumps_away;
  bool else_live = else_exit->reachable && !else_exit->jumps_away;

  bool ok = true;
  size_t i = HASHMAP_BEGIN;
  symbol_t* sym;

  while((sym = symtab_next(symtab, &i)) != NULL)
  {
    if(!sc_is_uninit_var_sym(sym))
      continue;

    bool has_live_break =
      sc_ast_set_contains(&live_exits->while_break_seen, sym->def);
    bool break_undef =
      sc_ast_set_contains(&live_exits->while_break_undef, sym->def);
    bool undef = false;

    if(!body_live && !else_live && !has_live_break)
    {
      if((leaving_undef != NULL) &&
        sc_ast_set_contains(leaving_undef, sym->def))
        undef = true;
    }
    else
    {
      if(body_live &&
        sym_status_is_undefined(sc_state_get(body_then_cond, sym->def, NULL)))
        undef = true;

      if(!undef && else_live &&
        sym_status_is_undefined(sc_state_get(else_exit, sym->def, NULL)))
        undef = true;

      if(!undef && break_undef)
        undef = true;
    }

    if(undef)
    {
      sc_report_undef_var(ctx, sym->def, sym->name);
      ok = false;
    }
  }

  return ok;
}

static void sc_record_while_value_break(sc_frame_t* f,
  sc_exit_states_t* exits, const sc_state_t* state, ast_t* jump_site)
{
  if((f->kind != SC_FRAME_LOOP) || (ast_id(f->ast) != TK_WHILE) ||
    !ast_has_scope(f->ast) || (jump_site == NULL) || (exits != &f->live))
    return;

  symtab_t* symtab = ast_get_symtab(f->ast);

  if(symtab == NULL)
    return;

  size_t i = HASHMAP_BEGIN;
  symbol_t* sym;

  while((sym = symtab_next(symtab, &i)) != NULL)
  {
    if(!sc_is_uninit_var_sym(sym) ||
      sc_declared_after_jump(sym->def, jump_site))
      continue;

    sc_ast_set_insert(&exits->while_break_seen, sym->def);

    if(sym_status_is_undefined(sc_state_get(state, sym->def, NULL)))
      sc_ast_set_insert(&exits->while_break_undef, sym->def);
  }
}

static void sc_route_loop_jump_to_frame(sc_frame_t* f, sc_exit_states_t* exits,
  const sc_state_t* state, bool is_continue, bool has_break_value,
  ast_t* jump_site)
{
  pony_assert((f->kind == SC_FRAME_TRY) ||
    (f->kind == SC_FRAME_DISPOSING) || (f->kind == SC_FRAME_LOOP));

  if(is_continue)
  {
    sc_accum_merge(&exits->continue_state, state);
  }
  else if(has_break_value)
  {
    sc_accum_merge(&exits->break_value_state, state);
    sc_record_while_value_break(f, exits, state, jump_site);
  }
  else
  {
    sc_accum_merge(&exits->break_novalue_state, state);
  }
}

static void sc_route_loop_jump(sc_ctx_t* ctx, const sc_state_t* state,
  bool is_continue, bool has_break_value, size_t target_loop_depth,
  ast_t* jump_site)
{
  for(size_t i = ctx->frame_count; i > 0; i--)
  {
    sc_frame_t* f = &ctx->frames[i - 1];

    if(f->kind == SC_FRAME_VAR_SCOPE)
    {
      sc_record_var_scope_jump(ctx, i - 1, state, jump_site);
      continue;
    }

    if(f->loop_depth == target_loop_depth)
    {
      sc_route_loop_jump_to_frame(f, sc_frame_exits(ctx, i - 1), state,
        is_continue, has_break_value, jump_site);
      return;
    }
  }
}

// Resolve a static field chain (this.f, this.a.b, local.a.b) into (def, path).
// Returns false when the root is a dynamic expression (e.g. foo().f).
static bool sc_field_key(pass_opt_t* opt, ast_t* ast, ast_t** out_def,
  const char** out_path)
{
  size_t depth = 0;
  size_t total = 0;
  const char* single_seg = NULL;
  ast_t* cur = ast;

  while((cur != NULL) && ((ast_id(cur) == TK_FVARREF) ||
    (ast_id(cur) == TK_FLETREF) || (ast_id(cur) == TK_EMBEDREF)))
  {
    const char* seg = ast_name(ast_childidx(cur, 1));
    single_seg = seg;
    total += strlen(seg) + 1;
    depth++;
    cur = unwrap_single_seq_expr(ast_child(cur));
  }

  if((cur == NULL) || (depth == 0))
    return false;

  ast_t* root_def = NULL;

  switch(ast_id(cur))
  {
    case TK_THIS:
      root_def = NULL;
      break;

    case TK_VARREF:
    case TK_LETREF:
    case TK_PARAMREF:
      root_def = (ast_t*)ast_data(cur);

      if(root_def == NULL)
        return false;
      break;

    default:
      return false;
  }

  if(depth == 1)
  {
    *out_def = root_def;
    *out_path = single_seg;
    return true;
  }

  char* buf = (char*)ponyint_pool_alloc_size(total);
  size_t pos = total;
  buf[--pos] = '\0';
  cur = ast;

  for(size_t i = 0; i < depth; i++)
  {
    const char* seg = ast_name(ast_childidx(cur, 1));
    size_t len = strlen(seg);
    pos -= len;
    memcpy(buf + pos, seg, len);

    if(i + 1 < depth)
      buf[--pos] = '.';

    cur = unwrap_single_seq_expr(ast_child(cur));
  }

  pony_assert(pos == 0);
  *out_def = root_def;
  *out_path = stringtab(opt->strtab, buf);
  ponyint_pool_free_size(total, buf);
  return true;
}

static bool sc_walk(sc_ctx_t* ctx, ast_t* ast, sc_state_t* state);
static bool sc_walk_dead_clause_state(sc_ctx_t* ctx, ast_t* clause,
  sc_state_t* state);
static bool sc_walk_dead_clause(sc_ctx_t* ctx, ast_t* clause,
  const sc_state_t* seed);

// A type, or a local or field that refer_def_names_constructor accepts, only
// names the type to construct, and codegen/gencall.c (receiver_has_no_effects)
// doesn't read it. The walker still checks the base of such a field receiver
// (`this` in `this.f.create()`). `(x).create()` evaluates `(x)` at runtime, so
// a TK_SEQ receiver is read.
static bool sc_walk_ctor_receiver(sc_ctx_t* ctx, ast_t* receiver,
  sc_state_t* state)
{
  if(receiver == NULL)
    return true;

  switch(ast_id(receiver))
  {
    case TK_TYPEREF:
      return true;

    case TK_VARREF:
    case TK_LETREF:
      if(refer_def_names_constructor((ast_t*)ast_data(receiver),
        ast_sibling(receiver)))
        return true;
      break;

    case TK_FVARREF:
    case TK_FLETREF:
    case TK_EMBEDREF:
      if(refer_def_names_constructor((ast_t*)ast_data(receiver),
        ast_sibling(receiver)))
        return sc_walk(ctx, ast_child(receiver), state);
      break;

    default: {}
  }

  return sc_walk(ctx, receiver, state);
}

static bool sc_is_noop_clause(ast_t* clause)
{
  if((clause == NULL) || (ast_id(clause) == TK_NONE))
    return true;

  ast_t* child = unwrap_single_seq_expr(clause);

  if(child == NULL)
    return true;

  switch(ast_id(child))
  {
    case TK_NONE:
    case TK_TYPEREF:
    case TK_TRUE:
    case TK_FALSE:
    case TK_INT:
    case TK_FLOAT:
    case TK_STRING:
      return true;

    case TK_CALL:
    {
      AST_GET_CHILDREN(child, lhs, positional, named, question);

      if((ast_id(lhs) == TK_NEWREF) && (ast_id(question) == TK_NONE) &&
        (ast_child(positional) == NULL) && (ast_id(named) == TK_NONE) &&
        (ast_id(ast_child(lhs)) == TK_TYPEREF))
        return true;

      return false;
    }

    default:
      return false;
  }
}

// Forwarded cleanup exit kinds: cleanup_error, cleanup_explicit_error, return,
// break_value, break_novalue, continue (live and dead, plus normal exit).
enum
{
  SC_CLEANUP_JUMP_EXITS = 6,
  SC_CLEANUP_EXITS = SC_CLEANUP_JUMP_EXITS * 2 + 1
};

typedef struct sc_cleanup_cache_t
{
  sc_state_t in[SC_CLEANUP_EXITS];
  sc_state_t out[SC_CLEANUP_EXITS];
  bool ok[SC_CLEANUP_EXITS];
  size_t count;
} sc_cleanup_cache_t;

static void sc_cleanup_cache_free(sc_cleanup_cache_t* cache)
{
  for(size_t i = 0; i < cache->count; i++)
  {
    sc_state_free(&cache->in[i]);
    sc_state_free(&cache->out[i]);
  }

  cache->count = 0;
}

static bool sc_run_cleanup_cached(sc_ctx_t* ctx, ast_t* cleanup,
  sc_state_t* state, sc_cleanup_cache_t* cache, bool* still_live)
{
  *still_live = false;

  if(!state->reachable || state->jumps_away)
    return true;

  if(sc_is_noop_clause(cleanup))
  {
    *still_live = true;
    return true;
  }

  for(size_t i = 0; i < cache->count; i++)
  {
    if(sc_state_equal(&cache->in[i], state))
    {
      sc_state_t out = sc_state_reuse(&cache->out[i], &cache->in[i], state);
      sc_state_free(state);
      *state = out;
      *still_live = !state->jumps_away;
      return cache->ok[i];
    }
  }

  pony_assert(cache->count < SC_CLEANUP_EXITS);
  size_t slot = cache->count++;
  cache->in[slot] = sc_state_clone(state);
  bool ok = sc_walk(ctx, cleanup, state);
  cache->out[slot] = sc_state_clone(state);
  cache->ok[slot] = ok;
  *still_live = !state->jumps_away;
  return ok;
}

static bool sc_exit_is_live(const sc_state_t* s)
{
  return s->reachable && !s->jumps_away;
}

static bool sc_has_cleanup_jump(const sc_exit_states_t* exits)
{
  return sc_exit_is_live(&exits->cleanup_error_state) ||
    sc_exit_is_live(&exits->cleanup_explicit_error_state) ||
    sc_exit_is_live(&exits->return_state) ||
    sc_exit_is_live(&exits->break_value_state) ||
    sc_exit_is_live(&exits->break_novalue_state) ||
    sc_exit_is_live(&exits->continue_state);
}

static bool sc_forward_cleanup_exits(sc_ctx_t* ctx, sc_frame_t* saved,
  ast_t* cleanup, sc_cleanup_cache_t* cache, bool is_live)
{
  pony_assert(is_live ||
    (ctx->in_dead_code && (ctx->dead_frame_floor == ctx->frame_count)));
  sc_exit_states_t* exits = is_live ? &saved->live : &saved->dead;
  bool ok = true;
  bool live = false;

  // A compile error reported in the cleanup doesn't stop the exits through it:
  // the walk still applies every assignment in the cleanup.
  if(!sc_run_cleanup_cached(ctx, cleanup, &exits->cleanup_error_state, cache,
    &live))
    ok = false;

  if(live)
    sc_route_error(ctx, &exits->cleanup_error_state, false, NULL);

  if(!sc_run_cleanup_cached(ctx, cleanup, &exits->cleanup_explicit_error_state,
    cache, &live))
    ok = false;

  if(live)
    sc_route_error(ctx, &exits->cleanup_explicit_error_state, true, saved->ast);

  if(!sc_run_cleanup_cached(ctx, cleanup, &exits->return_state, cache, &live))
    ok = false;

  if(live)
  {
    sc_return_sites_t returns;
    sc_return_sites_init(&returns);

    if(is_live)
    {
      sc_define_return_fields(ctx, &saved->returns, &exits->return_state);
      sc_return_sites_move(&returns, &saved->returns);
    }

    if(!sc_route_return(ctx, &exits->return_state, &returns, saved->ast))
      ok = false;
  }

  if(!sc_run_cleanup_cached(ctx, cleanup, &exits->break_value_state, cache,
    &live))
    ok = false;

  if(live)
    sc_route_loop_jump(ctx, &exits->break_value_state, false, true,
      saved->loop_depth, saved->ast);

  if(!sc_run_cleanup_cached(ctx, cleanup, &exits->break_novalue_state, cache,
    &live))
    ok = false;

  if(live)
    sc_route_loop_jump(ctx, &exits->break_novalue_state, false, false,
      saved->loop_depth, saved->ast);

  if(!sc_run_cleanup_cached(ctx, cleanup, &exits->continue_state, cache, &live))
    ok = false;

  if(live)
    sc_route_loop_jump(ctx, &exits->continue_state, true, false,
      saved->loop_depth, saved->ast);

  return ok;
}

static bool sc_finish_cleanup_frame(sc_ctx_t* ctx, sc_frame_t* saved,
  ast_t* cleanup, sc_state_t* normal_exit, const sc_state_t* fallback)
{
  bool ok = true;
  bool live = false;
  bool had_normal_exit = normal_exit->reachable && !normal_exit->jumps_away;
  bool any_jump = sc_has_cleanup_jump(&saved->live) ||
    sc_has_cleanup_jump(&saved->dead);

  sc_cleanup_cache_t cache;
  cache.count = 0;

  if(!sc_run_cleanup_cached(ctx, cleanup, normal_exit, &cache, &live))
    ok = false;

  if(!sc_forward_cleanup_exits(ctx, saved, cleanup, &cache, true))
    ok = false;

  // Forward dead-clause errors, returns, and loop jumps through cleanup with
  // `in_dead_code` set so outer frames record cleanup effects without
  // modifying live paths. Share `cache` only when `in_dead_code` is already
  // true with the same `dead_frame_floor`. When that holds, the earlier cached
  // walk routed exits to the same `live` or `dead` buckets on outer frames.
  bool prev_dead = ctx->in_dead_code;
  size_t prev_floor = ctx->dead_frame_floor;
  bool share_cache = prev_dead && (prev_floor == ctx->frame_count);
  sc_cleanup_cache_t dead_cache;
  dead_cache.count = 0;

  ctx->in_dead_code = true;
  ctx->dead_frame_floor = ctx->frame_count;

  if(!sc_forward_cleanup_exits(ctx, saved, cleanup,
    share_cache ? &cache : &dead_cache, false))
    ok = false;

  ctx->in_dead_code = prev_dead;
  ctx->dead_frame_floor = prev_floor;
  sc_cleanup_cache_free(&dead_cache);

  if(!had_normal_exit)
  {
    if(saved->kind == SC_FRAME_DISPOSING)
    {
      // Match pass/refer.c (refer_seq + refer_disposing_block): on an
      // all-jumping `with` block, propagate direct top-level consumes from
      // `body` without promoting top-level definitions; diverging drops direct
      // top-level consumes or leaks definitions from `body`.
      sc_state_t cons_only = sc_state_empty(false);
      bool has_cons_only = false;

      if(normal_exit->reachable)
      {
        sc_state_t live_norm = sc_state_clone(normal_exit);
        live_norm.jumps_away = false;
        cons_only = sc_state_meet(fallback, &live_norm);
        sc_state_free(&live_norm);
        cons_only.reachable = fallback->reachable;
        cons_only.jumps_away = true;
        has_cons_only = true;
      }

      if(!any_jump && !sc_is_noop_clause(cleanup))
      {
        const sc_state_t* dead_seed = has_cons_only ? &cons_only : fallback;
        sc_state_t dead = sc_state_clone(dead_seed);
        dead.reachable = true;
        dead.jumps_away = false;

        if(!sc_walk_dead_clause_state(ctx, cleanup, &dead))
          ok = false;

        dead.reachable = fallback->reachable;
        dead.jumps_away = true;
        sc_state_free(normal_exit);
        *normal_exit = dead;
        sc_state_free(&cons_only);
      }
      else if(has_cons_only)
      {
        sc_state_free(normal_exit);
        *normal_exit = cons_only;
      }
      else
      {
        sc_state_free(&cons_only);
        sc_state_mark_jumping(normal_exit, fallback);
      }
    }
    else
    {
      // Match pass/refer.c (refer_try_statuses): jumping paths carry crossed
      // `then` effects to their targets, not into the post-`try` normal state;
      // diverging leaks jump consumes or definitions past an all-jumping `try`.
      if(!any_jump && !sc_is_noop_clause(cleanup))
      {
        if(!sc_walk_dead_clause(ctx, cleanup, fallback))
          ok = false;
      }

      sc_state_mark_jumping(normal_exit, fallback);
    }
  }

  sc_cleanup_cache_free(&cache);
  return ok;
}

static ast_t* sc_unwrap_parent_seq(ast_t* expr, ast_t** out_cur)
{
  ast_t* cur = expr;
  ast_t* parent = ast_parent(cur);

  while((parent != NULL) && (ast_id(parent) == TK_SEQ) &&
    (ast_childcount(parent) == 1))
  {
    cur = parent;
    parent = ast_parent(cur);
  }

  *out_cur = cur;
  return parent;
}

static bool sc_is_incomplete_this(const sc_ctx_t* ctx, ast_t* ast)
{
  return sc_ast_set_contains(&ctx->incomplete_this, ast);
}

static void sc_record_incomplete_this(sc_ctx_t* ctx, ast_t* ast)
{
  sc_ast_set_insert(&ctx->incomplete_this, ast);
}

static ast_t* sc_eval_expr_type_with_tag_this(const sc_ctx_t* ctx, ast_t* expr,
  ast_t* tag_this, bool* changed);

static ast_t* sc_union_owned(pass_opt_t* opt, ast_t* acc, ast_t* next)
{
  if((next == NULL) || is_typecheck_error(next))
  {
    ast_free_unattached(next);
    return acc;
  }

  ast_t* u = type_union(opt, acc, next);

  if(u != acc)
    ast_free_unattached(acc);

  if(u != next)
    ast_free_unattached(next);

  return u;
}

static bool sc_eval_branch_with_tag_this(const sc_ctx_t* ctx, ast_t* branch,
  ast_t* tag_this, ast_t** acc, bool* any_changed)
{
  if((branch == NULL) || (ast_id(branch) == TK_NONE) ||
    ast_checkflag(branch, AST_FLAG_JUMPS_AWAY))
    return true;

  bool b_changed = false;
  ast_t* bt = sc_eval_expr_type_with_tag_this(ctx, branch, tag_this,
    &b_changed);

  if(b_changed)
    *any_changed = true;

  if(bt == NULL)
    return false;

  *acc = sc_union_owned(ctx->opt, *acc, bt);
  return true;
}

static bool sc_eval_loop_breaks_with_tag_this(const sc_ctx_t* ctx, ast_t* node,
  ast_t* tag_this, ast_t** acc, bool* any_changed)
{
  if(node == NULL)
    return true;

  switch(ast_id(node))
  {
    case TK_BREAK:
    {
      ast_t* val = ast_child(node);

      if((val != NULL) && (ast_id(val) != TK_NONE))
      {
        if(!sc_eval_branch_with_tag_this(ctx, val, tag_this, acc, any_changed))
          return false;

        return sc_eval_loop_breaks_with_tag_this(ctx, val, tag_this, acc,
          any_changed);
      }

      return true;
    }

    case TK_WHILE:
    case TK_REPEAT:
      // Breaks in a nested loop's else clause target the enclosing loop.
      return sc_eval_loop_breaks_with_tag_this(ctx, ast_childidx(node, 2),
        tag_this, acc, any_changed);

    case TK_OBJECT:
    case TK_LAMBDA:
    case TK_BARELAMBDA:
    case TK_FUN:
    case TK_NEW:
    case TK_BE:
      return true;

    default:
      break;
  }

  for(ast_t* child = ast_child(node); child != NULL; child = ast_sibling(child))
  {
    if(!sc_eval_loop_breaks_with_tag_this(ctx, child, tag_this, acc,
      any_changed))
      return false;
  }

  return true;
}

// Recompute `expr`'s type with every recorded incomplete `this` replaced by
// `tag_this`. Sets `*changed` when any subexpression was substituted; when
// unchanged, returns a copy of `ast_type(expr)` to preserve PASS_EXPR type
// refinements. Returns NULL if a substituted `recover` fails recovery.
static ast_t* sc_eval_expr_type_with_tag_this(const sc_ctx_t* ctx, ast_t* expr,
  ast_t* tag_this, bool* changed)
{
  *changed = false;

  if(expr == NULL)
    return NULL;

  ast_t* orig = ast_type(expr);

  switch(ast_id(expr))
  {
    case TK_THIS:
      if(sc_is_incomplete_this(ctx, expr))
      {
        *changed = true;
        return ast_dup(tag_this);
      }
      return (orig != NULL) ? ast_dup(orig) : NULL;

    case TK_SEQ:
    {
      ast_t* last = ast_childlast(expr);

      if(last == NULL)
        return (orig != NULL) ? ast_dup(orig) : NULL;

      ast_t* lt = sc_eval_expr_type_with_tag_this(ctx, last, tag_this,
        changed);

      if(*changed)
        return lt;

      ast_free_unattached(lt);
      return (orig != NULL) ? ast_dup(orig) : NULL;
    }

    case TK_TUPLE:
    {
      ast_t* out = ast_from(expr, TK_TUPLETYPE);
      bool any_changed = false;

      for(ast_t* elem = ast_child(expr); elem != NULL;
        elem = ast_sibling(elem))
      {
        bool e_changed = false;
        ast_t* et = sc_eval_expr_type_with_tag_this(ctx, elem, tag_this,
          &e_changed);

        if(e_changed)
          any_changed = true;

        if(et == NULL)
        {
          *changed = any_changed;
          ast_free_unattached(out);
          return NULL;
        }

        ast_append(out, et);
      }

      if(any_changed)
      {
        *changed = true;
        return out;
      }

      ast_free_unattached(out);
      return (orig != NULL) ? ast_dup(orig) : NULL;
    }

    case TK_IF:
    case TK_IFDEF:
    {
      ast_t* acc = NULL;
      bool any_changed = false;
      bool ok = sc_eval_branch_with_tag_this(ctx, ast_childidx(expr, 1),
        tag_this, &acc, &any_changed) &&
        sc_eval_branch_with_tag_this(ctx, ast_childidx(expr, 2),
          tag_this, &acc, &any_changed);

      if(!ok)
      {
        *changed = any_changed;
        ast_free_unattached(acc);
        return NULL;
      }

      if(any_changed && (acc != NULL))
      {
        *changed = true;
        return acc;
      }

      ast_free_unattached(acc);
      return (orig != NULL) ? ast_dup(orig) : NULL;
    }

    case TK_IFTYPE_SET:
    {
      ast_t* acc = NULL;
      bool any_changed = false;
      bool ok = sc_eval_branch_with_tag_this(ctx,
        ast_childidx(ast_child(expr), 2), tag_this, &acc, &any_changed) &&
        sc_eval_branch_with_tag_this(ctx, ast_childidx(expr, 1),
          tag_this, &acc, &any_changed);

      if(!ok)
      {
        *changed = any_changed;
        ast_free_unattached(acc);
        return NULL;
      }

      if(any_changed && (acc != NULL))
      {
        *changed = true;
        return acc;
      }

      ast_free_unattached(acc);
      return (orig != NULL) ? ast_dup(orig) : NULL;
    }

    case TK_MATCH:
    {
      AST_GET_CHILDREN(expr, operand, cases, else_clause);
      (void)operand;
      ast_t* acc = NULL;
      bool any_changed = false;
      bool ok = sc_eval_branch_with_tag_this(ctx, else_clause, tag_this, &acc,
        &any_changed);

      if(ok && (ast_id(cases) != TK_NONE))
      {
        for(ast_t* c = ast_child(cases); ok && (c != NULL); c = ast_sibling(c))
        {
          ok = sc_eval_branch_with_tag_this(ctx, ast_childidx(c, 2), tag_this,
            &acc, &any_changed);
        }
      }

      if(!ok)
      {
        *changed = any_changed;
        ast_free_unattached(acc);
        return NULL;
      }

      if(any_changed && (acc != NULL))
      {
        *changed = true;
        return acc;
      }

      ast_free_unattached(acc);
      return (orig != NULL) ? ast_dup(orig) : NULL;
    }

    case TK_TRY:
    case TK_TRY_NO_CHECK:
    {
      ast_t* acc = NULL;
      bool any_changed = false;
      bool ok = sc_eval_branch_with_tag_this(ctx, ast_child(expr), tag_this,
        &acc, &any_changed) &&
        sc_eval_branch_with_tag_this(ctx, ast_childidx(expr, 1), tag_this,
          &acc, &any_changed);

      if(!ok)
      {
        *changed = any_changed;
        ast_free_unattached(acc);
        return NULL;
      }

      if(any_changed && (acc != NULL))
      {
        *changed = true;
        return acc;
      }

      ast_free_unattached(acc);
      return (orig != NULL) ? ast_dup(orig) : NULL;
    }

    case TK_DISPOSING_BLOCK:
    {
      ast_t* bt = sc_eval_expr_type_with_tag_this(ctx, ast_child(expr),
        tag_this, changed);

      if(*changed)
        return bt;

      ast_free_unattached(bt);
      return (orig != NULL) ? ast_dup(orig) : NULL;
    }

    case TK_WHILE:
    case TK_REPEAT:
    {
      ast_t* c0 = ast_child(expr);
      ast_t* c1 = ast_childidx(expr, 1);
      ast_t* else_clause = ast_childidx(expr, 2);
      ast_t* body = (ast_id(expr) == TK_WHILE) ? c1 : c0;
      bool check_else = (ast_id(expr) != TK_REPEAT) ||
        repeat_has_else(expr);
      ast_t* acc = NULL;
      bool any_changed = false;
      bool ok = sc_eval_branch_with_tag_this(ctx, body, tag_this, &acc,
        &any_changed) &&
        (!check_else || sc_eval_branch_with_tag_this(ctx, else_clause,
          tag_this, &acc, &any_changed)) &&
        sc_eval_loop_breaks_with_tag_this(ctx, c0, tag_this, &acc,
          &any_changed) &&
        sc_eval_loop_breaks_with_tag_this(ctx, c1, tag_this, &acc,
          &any_changed);

      if(!ok)
      {
        *changed = any_changed;
        ast_free_unattached(acc);
        return NULL;
      }

      if(any_changed && (acc != NULL))
      {
        *changed = true;
        return acc;
      }

      ast_free_unattached(acc);
      return (orig != NULL) ? ast_dup(orig) : NULL;
    }

    case TK_RECOVER:
    {
      bool inner_changed = false;
      ast_t* inner = sc_eval_expr_type_with_tag_this(ctx,
        ast_childidx(expr, 1), tag_this, &inner_changed);

      if(!inner_changed)
      {
        ast_free_unattached(inner);
        return (orig != NULL) ? ast_dup(orig) : NULL;
      }

      *changed = true;

      if(inner == NULL)
        return NULL;

      ast_t* r_type = recover_type(inner, ast_id(ast_child(expr)), expr,
        ctx->opt);

      if(r_type != inner)
        ast_free_unattached(inner);

      return r_type;
    }

    case TK_CONSUME:
    {
      bool inner_changed = false;
      ast_t* inner = sc_eval_expr_type_with_tag_this(ctx,
        ast_childidx(expr, 1), tag_this, &inner_changed);

      if(!inner_changed)
      {
        ast_free_unattached(inner);
        return (orig != NULL) ? ast_dup(orig) : NULL;
      }

      *changed = true;

      if(inner == NULL)
        return NULL;

      ast_t* c_type = consume_type(inner, ast_id(ast_child(expr)), false,
        expr, ctx->opt);

      if(c_type != inner)
        ast_free_unattached(inner);

      return c_type;
    }

    case TK_TUPLEELEMREF:
    {
      AST_GET_CHILDREN(expr, left, right);
      size_t idx = (size_t)ast_int(right)->low;
      ast_t* tuple = unwrap_single_seq_expr(left);

      if((tuple != NULL) && (ast_id(tuple) == TK_TUPLE))
      {
        ast_t* elem = ast_childidx(tuple, idx);
        ast_t* et = sc_eval_expr_type_with_tag_this(ctx, elem, tag_this,
          changed);

        if(*changed)
          return et;

        ast_free_unattached(et);
        return (orig != NULL) ? ast_dup(orig) : NULL;
      }

      bool inner_changed = false;
      ast_t* inner = sc_eval_expr_type_with_tag_this(ctx, left, tag_this,
        &inner_changed);

      if(!inner_changed)
      {
        ast_free_unattached(inner);
        return (orig != NULL) ? ast_dup(orig) : NULL;
      }

      if(inner == NULL)
      {
        *changed = true;
        return NULL;
      }

      ast_t* orig_left = ast_type(left);
      ast_t* elem_type = NULL;

      if((orig_left != NULL) && (ast_id(orig_left) == TK_TUPLETYPE) &&
        (type_destructure_check(inner, ast_childcount(orig_left)) ==
          TK_TUPLETYPE))
        elem_type = type_destructure_elem(ctx->opt, inner, idx);

      ast_free_unattached(inner);

      if((elem_type != NULL) && (orig != NULL) && !is_typecheck_error(orig) &&
        is_subtype(elem_type, orig, NULL, ctx->opt))
      {
        ast_free_unattached(elem_type);
        return ast_dup(orig);
      }

      *changed = true;
      return elem_type;
    }

    case TK_CALL:
    {
      ast_t* lhs = ast_child(expr);

      if((ast_id(lhs) == TK_FUNCHAIN) || (ast_id(lhs) == TK_BECHAIN))
      {
        ast_t* recv = ast_child(method_ref_unqualified(lhs));
        ast_t* rt = sc_eval_expr_type_with_tag_this(ctx, recv, tag_this,
          changed);

        if(*changed)
          return rt;

        ast_free_unattached(rt);
      }

      return (orig != NULL) ? ast_dup(orig) : NULL;
    }

    default:
      return (orig != NULL) ? ast_dup(orig) : NULL;
  }
}

static ast_t* sc_eval_sink_type(const sc_ctx_t* ctx, ast_t* this_ast,
  ast_t* expr)
{
  ast_t* tag_this = replace_cap_and_ephemeral(ast_type(this_ast), TK_TAG,
    TK_NONE);
  bool changed = false;
  ast_t* result = sc_eval_expr_type_with_tag_this(ctx, expr, tag_this,
    &changed);
  ast_free_unattached(tag_this);
  return result;
}

static bool sc_incomplete_this_expr_ok(const sc_ctx_t* ctx, ast_t* this_ast,
  ast_t* expr, bool is_direct_this);

static bool sc_incomplete_this_result_ok(const sc_ctx_t* ctx, ast_t* this_ast,
  ast_t* expr)
{
  if(!is_result_needed(expr, ctx->opt))
    return true;

  return sc_incomplete_this_expr_ok(ctx, this_ast, expr, false);
}

static bool sc_incomplete_this_chain_ok(const sc_ctx_t* ctx, ast_t* this_ast,
  ast_t* ref, token_id chain_tk, bool* handled)
{
  *handled = false;

  while((ast_parent(ref) != NULL) && (ast_id(ast_parent(ref)) == chain_tk))
    ref = ast_parent(ref);

  ast_t* call = ast_parent(ref);

  if((call != NULL) && (ast_id(call) == TK_CALL) && (ast_child(call) == ref))
  {
    *handled = true;
    return sc_incomplete_this_result_ok(ctx, this_ast, call);
  }

  return false;
}

static bool sc_incomplete_this_expr_ok(const sc_ctx_t* ctx, ast_t* this_ast,
  ast_t* expr, bool is_direct_this)
{
  ast_t* cur = NULL;
  ast_t* parent = sc_unwrap_parent_seq(expr, &cur);

  if(parent == NULL)
    return true;

  switch(ast_id(parent))
  {
    case TK_FVARREF:
    case TK_FLETREF:
    case TK_EMBEDREF:
      if(is_direct_this && (ast_child(parent) == cur))
        return true;
      break;

    case TK_NEWREF:
    case TK_NEWBEREF:
    case TK_BEREF:
      if(ast_child(parent) == cur)
        return true;
      break;

    case TK_BECHAIN:
      if(ast_child(parent) == cur)
      {
        bool handled = false;
        bool ok = sc_incomplete_this_chain_ok(ctx, this_ast, parent,
          TK_BECHAIN, &handled);

        if(handled)
          return ok;
      }
      break;

    case TK_FUNREF:
    case TK_FUNCHAIN:
      if(ast_child(parent) == cur)
      {
        ast_t* ftype = ast_type(parent);

        if((ftype != NULL) && (ast_id(ftype) == TK_FUNTYPE))
        {
          token_id cap = ast_id(ast_child(ftype));

          if((cap == TK_TAG) || (cap == TK_AT))
          {
            if(ast_id(parent) == TK_FUNREF)
              return true;

            bool handled = false;
            bool ok = sc_incomplete_this_chain_ok(ctx, this_ast, parent,
              TK_FUNCHAIN, &handled);

            if(handled)
              return ok;

            break;
          }
        }

        ast_error(ctx->opt->check.errors, parent,
          "receiver type is not a subtype of target type");
        ast_error_continue(ctx->opt->check.errors, this_ast,
          "this might be possible if all fields were already defined");
        return false;
      }
      break;

    case TK_IS:
    case TK_ISNT:
    case TK_DIGESTOF:
      return true;

    case TK_RETURN:
      if(is_direct_this)
        return true;
      break;

    case TK_SEQ:
      if(!is_result_needed(cur, ctx->opt))
        return true;

      if(ast_sibling(cur) == NULL)
        return sc_incomplete_this_expr_ok(ctx, this_ast, parent, false);
      break;

    case TK_IF:
    case TK_IFDEF:
    {
      AST_GET_CHILDREN(parent, cond, then_clause, else_clause);
      (void)cond;

      if((cur == then_clause) || (cur == else_clause))
        return sc_incomplete_this_result_ok(ctx, this_ast, parent);
      break;
    }

    case TK_IFTYPE:
    {
      AST_GET_CHILDREN(parent, sub, super, then_clause);
      (void)sub;
      (void)super;
      ast_t* set = ast_parent(parent);

      if((cur == then_clause) && (set != NULL) &&
        (ast_id(set) == TK_IFTYPE_SET))
        return sc_incomplete_this_result_ok(ctx, this_ast, set);
      break;
    }

    case TK_IFTYPE_SET:
    {
      AST_GET_CHILDREN(parent, left_clause, else_clause);
      (void)left_clause;

      if(cur == else_clause)
        return sc_incomplete_this_result_ok(ctx, this_ast, parent);
      break;
    }

    case TK_CASE:
    {
      AST_GET_CHILDREN(parent, pattern, guard, body);
      (void)pattern;
      (void)guard;
      ast_t* cases = ast_parent(parent);
      ast_t* match = (cases != NULL) ? ast_parent(cases) : NULL;

      if((cur == body) && (match != NULL) && (ast_id(match) == TK_MATCH))
        return sc_incomplete_this_result_ok(ctx, this_ast, match);
      break;
    }

    case TK_MATCH:
    {
      AST_GET_CHILDREN(parent, operand, cases, else_clause);
      (void)operand;
      (void)cases;

      if(cur == else_clause)
        return sc_incomplete_this_result_ok(ctx, this_ast, parent);
      break;
    }

    case TK_TRY:
    case TK_TRY_NO_CHECK:
    {
      AST_GET_CHILDREN(parent, body, else_clause, then_clause);

      if(cur == then_clause)
        return true;

      if((cur == body) || (cur == else_clause))
        return sc_incomplete_this_result_ok(ctx, this_ast, parent);
      break;
    }

    case TK_DISPOSING_BLOCK:
    {
      AST_GET_CHILDREN(parent, body, dispose);

      if(cur == dispose)
        return true;

      if(cur == body)
        return sc_incomplete_this_result_ok(ctx, this_ast, parent);
      break;
    }

    case TK_WHILE:
    {
      AST_GET_CHILDREN(parent, cond, body, else_clause);
      (void)cond;

      if((cur == body) || (cur == else_clause))
        return sc_incomplete_this_result_ok(ctx, this_ast, parent);
      break;
    }

    case TK_REPEAT:
    {
      AST_GET_CHILDREN(parent, body, cond, else_clause);
      (void)cond;

      if((cur == body) || (cur == else_clause))
        return sc_incomplete_this_result_ok(ctx, this_ast, parent);
      break;
    }

    case TK_BREAK:
    {
      ast_t* loop = break_target_loop(parent);

      if(loop != NULL)
        return sc_incomplete_this_result_ok(ctx, this_ast, loop);
      break;
    }

    case TK_RECOVER:
      if(cur == ast_childidx(parent, 1))
      {
        ast_t* r_type = sc_eval_sink_type(ctx, this_ast, parent);

        if(r_type == NULL)
          break;

        ast_free_unattached(r_type);
        return sc_incomplete_this_result_ok(ctx, this_ast, parent);
      }
      break;

    case TK_CONSUME:
      if(cur == ast_childidx(parent, 1))
      {
        ast_t* c_type = sc_eval_sink_type(ctx, this_ast, parent);

        if(c_type == NULL)
          break;

        ast_free_unattached(c_type);
        return sc_incomplete_this_result_ok(ctx, this_ast, parent);
      }
      break;

    case TK_TUPLEELEMREF:
      if(cur == ast_child(parent))
      {
        ast_t* tag_this = replace_cap_and_ephemeral(ast_type(this_ast), TK_TAG,
          TK_NONE);
        bool changed = false;
        ast_t* et = sc_eval_expr_type_with_tag_this(ctx, parent, tag_this,
          &changed);
        ast_free_unattached(tag_this);
        ast_free_unattached(et);

        if(!changed)
          return true;

        return sc_incomplete_this_result_ok(ctx, this_ast, parent);
      }
      break;

    case TK_TUPLE:
      return sc_incomplete_this_result_ok(ctx, this_ast, parent);

    case TK_ASSIGN:
    {
      AST_GET_CHILDREN(parent, left, right);

      if(right == cur)
      {
        ast_t* lhs = unwrap_single_seq_expr(left);

        if((lhs != NULL) && ((ast_id(lhs) == TK_DONTCARE) ||
          (ast_id(lhs) == TK_DONTCAREREF)))
          return true;

        ast_t* target = ast_type(left);
        ast_t* rtype = sc_eval_sink_type(ctx, this_ast, right);
        bool ok = (rtype != NULL) && (target != NULL) &&
          !is_typecheck_error(target) &&
          is_subtype(rtype, target, NULL, ctx->opt);
        ast_free_unattached(rtype);

        if(ok)
          return true;
      }
      break;
    }

    case TK_POSITIONALARGS:
    {
      ast_t* call = ast_parent(parent);

      if((call != NULL) && (ast_id(call) == TK_CALL))
      {
        ast_t* ftype = ast_type(ast_child(call));

        if((ftype != NULL) && (ast_id(ftype) == TK_FUNTYPE))
        {
          size_t idx = 0;

          for(ast_t* a = ast_child(parent); (a != NULL) && (a != cur);
            a = ast_sibling(a))
            idx++;

          ast_t* param = ast_childidx(ast_childidx(ftype, 2), idx);
          ast_t* target = (param != NULL) ? ast_childidx(param, 1) : NULL;
          ast_t* atype = sc_eval_sink_type(ctx, this_ast, cur);
          bool ok = (atype != NULL) && (target != NULL) &&
            !is_typecheck_error(target) &&
            is_subtype(atype, target, NULL, ctx->opt);
          ast_free_unattached(atype);

          if(ok)
            return true;
        }
      }
      break;
    }

    default:
      break;
  }

  ast_error(ctx->opt->check.errors, this_ast,
    "can't use 'this' before all fields are defined");
  return false;
}

static bool sc_check_this_use(sc_ctx_t* ctx, ast_t* ast,
  const sc_state_t* state)
{
  if(sym_status_is_consumed(state->this_status))
  {
    ast_error(ctx->opt->check.errors, ast,
      "can't use a consumed 'this' in an expression");
    return false;
  }

  if(!ctx->is_constructor || sc_all_fields_defined(ctx, state))
    return true;

  ast_t* this_type = ast_type(ast);

  // PASS_REFER already marks `this` incomplete (tag) when it finds undefined
  // fields, and `recover` already types outer `this` as tag; only check uses
  // that PASS_REFER treated as complete, such as one after a field assignment
  // in a short-circuit right operand.
  if((this_type != NULL) &&
    (ast_checkflag(this_type, AST_FLAG_INCOMPLETE) ||
      (!is_typecheck_error(this_type) && (type_cap(this_type) == TK_TAG))))
    return true;

  if((this_type == NULL) || is_typecheck_error(this_type))
    return true;

  sc_record_incomplete_this(ctx, ast);
  return true;
}

// True when this error isn't yet reported for `ast`; records `ast` in
// `reported`. A quiet walk reports to its scratch list, so it always returns
// true and records nothing.
static bool sc_first_report(sc_ctx_t* ctx, sc_ast_set_t* reported, ast_t* ast)
{
  return (ctx->quiet > 0) || sc_ast_set_insert(reported, ast);
}

static bool sc_check_status_read(sc_ctx_t* ctx, ast_t* ast, sym_status_t st)
{
  if(sym_status_is_consumed(st))
  {
    if(sc_first_report(ctx, &ctx->reported_consumed_reads, ast))
      ast_error(ctx->opt->check.errors, ast,
        "can't use a consumed local or field in an expression");

    return false;
  }

  if(sym_status_is_undefined(st))
  {
    if(sc_first_report(ctx, &ctx->reported_undef_reads, ast))
      ast_error(ctx->opt->check.errors, ast,
        "can't use an undefined variable in an expression");

    return false;
  }

  return true;
}

// Records that a use of the local `def` in status `st` got an error, so that
// the scope exit doesn't report an unassigned local again.
static void sc_note_local_reported(sc_ctx_t* ctx, ast_t* def, sym_status_t st)
{
  if(sym_status_is_undefined(st) && (ctx->quiet == 0))
    sc_ast_set_insert(&ctx->reported_undef_vars, def);
}

static bool sc_check_local_read(sc_ctx_t* ctx, ast_t* ast, ast_t* def,
  sym_status_t st)
{
  if(sc_check_status_read(ctx, ast, st))
    return true;

  sc_note_local_reported(ctx, def, st);
  return false;
}

static void sc_preregister_assign_decls(const sc_ctx_t* ctx, ast_t* node,
  sc_state_t* state)
{
  if(node == NULL)
    return;

  switch(ast_id(node))
  {
    case TK_VAR:
    case TK_LET:
      if(!sc_is_rewalk_while_var(ctx, node))
        sc_state_set(state, node, NULL, SYM_UNDEFINED);
      return;

    case TK_SEQ:
    case TK_TUPLE:
      for(ast_t* child = ast_child(node); child != NULL;
        child = ast_sibling(child))
        sc_preregister_assign_decls(ctx, child, state);
      return;

    default:
      return;
  }
}

// Whether node is a let or embed field of `this` itself. Any other receiver,
// including a parenthesized `(this)`, is left to verify_assign_lvalue
// (pass/verify.c), which rejects it.
static bool sc_is_single_assignment_key(ast_t* node, ast_t* root_def,
  const char* path)
{
  return (root_def == NULL) && (strchr(path, '.') == NULL) &&
    ((ast_id(node) == TK_FLETREF) || (ast_id(node) == TK_EMBEDREF)) &&
    (ast_id(ast_child(node)) == TK_THIS);
}

// A let or embed field of this is assigned at most once on every path, and
// only during construction. Outside a constructor the field is already
// assigned. A loop's condition and body can run more than once, so no
// assignment there is allowed, whatever the path.
static bool sc_check_single_assignment(sc_ctx_t* ctx, ast_t* node,
  ast_t* root_def, const char* path, const sc_state_t* state)
{
  ast_t* earlier = NULL;

  if(ctx->is_constructor && (ctx->loop_depth == 0))
  {
    earlier = sc_state_assigned_at(state, root_def, path);

    if(earlier == NULL)
      return true;
  }

  if(!sc_first_report(ctx, &ctx->reported_reassigns, node))
    return false;

  ast_t* id = ast_childidx(node, 1);
  const char* name = ast_name(id);
  const char* kind = (ast_id(node) == TK_EMBEDREF) ? "embed" : "let";

  if(!ctx->is_constructor)
  {
    ast_error(ctx->opt->check.errors, id,
      "can't assign to %s field '%s' outside a constructor", kind, name);
  }
  else if(ctx->loop_depth > 0)
  {
    ast_error(ctx->opt->check.errors, id,
      "can't assign to %s field '%s' in a loop", kind, name);
  }
  else
  {
    errorframe_t frame = NULL;
    ast_error_frame(&frame, id, "can't assign to %s field '%s' more than once",
      kind, name);
    ast_error_frame(&frame, ast_childidx(earlier, 1),
      "'%s' may already be assigned here", name);
    errorframe_report(&frame, ctx->opt->check.errors);
  }

  return false;
}

// The value of an assignment is the target's previous value, so the target of
// an assignment whose value is used must already be assigned. `node` is the
// target. The error for an unassigned target is reported at `report_at`. A
// target in any other state gets the read check at `node`. `decl` is the var
// or let that declares the target, or NULL when the target is not a
// declaration.
static bool sc_check_target_value(sc_ctx_t* ctx, ast_t* node,
  ast_t* report_at, ast_t* decl, sym_status_t st)
{
  if(sym_status_is_consumed(st) || !sym_status_is_undefined(st))
    return sc_check_status_read(ctx, node, st);

  if(!sc_first_report(ctx, &ctx->reported_undef_targets, report_at))
    return false;

  errorframe_t frame = NULL;
  ast_error_frame(&frame, report_at,
    "the left side is undefined but its value is used");

  if(decl != NULL)
  {
    ast_error_frame(&frame, decl,
      "the previous value of '%s' is used because you are trying to use the "
      "resulting value of this %s declaration", ast_name(ast_child(decl)),
      (ast_id(decl) == TK_VAR) ? "var" : "let");
  }

  errorframe_report(&frame, ctx->opt->check.errors);
  return false;
}

static bool sc_walk_assign_lhs(sc_ctx_t* ctx, ast_t* node, bool need_value,
  sc_state_t* state)
{
  if(node == NULL)
    return true;

  switch(ast_id(node))
  {
    case TK_DONTCARE:
    case TK_DONTCAREREF:
      return true;

    case TK_SEQ:
      if(ast_childcount(node) == 1)
        return sc_walk_assign_lhs(ctx, ast_child(node), need_value, state);
      return sc_walk(ctx, node, state);

    case TK_TUPLE:
    {
      bool ok = true;

      for(ast_t* child = ast_child(node); child != NULL;
        child = ast_sibling(child))
      {
        if(!sc_walk_assign_lhs(ctx, child, need_value, state))
          ok = false;

        if(state->jumps_away)
          break;
      }

      return ok;
    }

    case TK_VAR:
    case TK_LET:
    {
      bool ok = true;

      if(need_value)
        ok = sc_check_target_value(ctx, node, ast_child(node), node,
          SYM_UNDEFINED);

      sc_state_set(state, node, NULL, SYM_DEFINED);
      sc_state_reset_subfields(state, node, NULL);
      return ok;
    }

    case TK_VARREF:
    {
      ast_t* def = (ast_t*)ast_data(node);

      if(def == NULL)
        return true;

      bool ok = true;

      if(need_value)
      {
        sym_status_t st = sc_state_get(state, def, NULL);
        ok = sc_check_target_value(ctx, node, node, NULL, st);

        if(!ok)
          sc_note_local_reported(ctx, def, st);
      }

      sc_state_set(state, def, NULL, SYM_DEFINED);
      sc_state_reset_subfields(state, def, NULL);
      return ok;
    }

    case TK_FVARREF:
    case TK_FLETREF:
    case TK_EMBEDREF:
    {
      ast_t* recv = ast_child(node);
      bool ok = sc_walk(ctx, recv, state);

      if(state->jumps_away)
        return ok;

      ast_t* root_def = NULL;
      const char* path = NULL;

      if(sc_field_key(ctx->opt, node, &root_def, &path))
      {
        if(need_value)
        {
          if(!sc_check_target_value(ctx, node, ast_childidx(node, 1), NULL,
            sc_state_get(state, root_def, path)))
            ok = false;
        }

        if(sc_is_single_assignment_key(node, root_def, path))
        {
          if(!sc_check_single_assignment(ctx, node, root_def, path, state))
            ok = false;

          if(ctx->is_constructor)
            sc_state_set_assigned(state, root_def, path, node);
          else
            sc_state_set(state, root_def, path, SYM_DEFINED);
        }
        else
        {
          sc_state_set(state, root_def, path, SYM_DEFINED);
        }

        sc_state_reset_subfields(state, root_def, path);
      }

      return ok;
    }

    default:
      return sc_walk(ctx, node, state);
  }
}

static bool sc_walk_pattern(sc_ctx_t* ctx, ast_t* pattern, sc_state_t* state)
{
  if(pattern == NULL)
    return true;

  switch(ast_id(pattern))
  {
    case TK_NONE:
    case TK_MATCH_DONTCARE:
    case TK_DONTCAREREF:
      return true;

    case TK_MATCH_CAPTURE:
      sc_state_set(state, pattern, NULL, SYM_DEFINED);
      sc_state_reset_subfields(state, pattern, NULL);
      return true;

    case TK_TUPLE:
    {
      bool ok = true;

      for(ast_t* child = ast_child(pattern); child != NULL;
        child = ast_sibling(child))
      {
        if(!sc_walk_pattern(ctx, child, state))
          ok = false;

        if(state->jumps_away)
          break;
      }

      return ok;
    }

    case TK_SEQ:
    {
      if(ast_childcount(pattern) == 1)
      {
        ast_t* inner = ast_child(pattern);

        switch(ast_id(inner))
        {
          case TK_MATCH_CAPTURE:
          case TK_MATCH_DONTCARE:
          case TK_DONTCAREREF:
          case TK_TUPLE:
          case TK_SEQ:
            return sc_walk_pattern(ctx, inner, state);

          default:
            break;
        }
      }

      return sc_walk(ctx, pattern, state);
    }

    default:
      return sc_walk(ctx, pattern, state);
  }
}

// For a field path through a local, parameter, or capture, the name is
// `root.path`.
static const char* sc_entry_display_name(sc_ctx_t* ctx, ast_t* def,
  const char* path)
{
  const char* root = NULL;

  if(def != NULL)
  {
    ast_t* id = ast_child(def);

    if((id != NULL) && (ast_id(id) == TK_ID))
      root = ast_nice_name(id);
  }

  if(path == NULL)
    return (root != NULL) ? root : "variable";

  if(root == NULL)
    return path;

  size_t len = strlen(root) + 1 + strlen(path) + 1;
  char* buf = (char*)ponyint_pool_alloc_size(len);
  snprintf(buf, len, "%s.%s", root, path);
  return stringtab_consume(ctx->opt->strtab, buf, len);
}

static bool sc_check_loop_consumes(sc_ctx_t* ctx, ast_t* error_site,
  ast_t* scope_ast, const sc_state_t* pre_loop, const sc_state_t* exit_state)
{
  if(!exit_state->reachable || exit_state->jumps_away)
    return true;

  bool ok = true;

  if(sym_status_is_consumed(exit_state->this_status) &&
    !sym_status_is_consumed(pre_loop->this_status))
  {
    ast_error(ctx->opt->check.errors, error_site,
      "identifier 'this' is consumed when the loop exits");
    ok = false;
  }

  for(size_t i = 0; i < exit_state->count; i++)
  {
    const sc_entry_t* e = &exit_state->entries[i];

    if(!sym_status_is_consumed(e->status))
      continue;

    // A field path's object can outlive a loop that declares the path's root.
    // Keep in sync with pass/refer.c (all_consumes_in_scope): diverging
    // causes false positives or missed loop-exit errors.
    if((e->def != NULL) && (e->path == NULL) &&
      ast_is_within(e->def, scope_ast))
      continue;

    if(sym_status_is_consumed(sc_state_get(pre_loop, e->def, e->path)))
      continue;

    ast_error(ctx->opt->check.errors, error_site,
      "identifier '%s' is consumed when the loop exits",
      sc_entry_display_name(ctx, e->def, e->path));
    ok = false;
  }

  return ok;
}

static bool sc_outer_state_degraded(ast_t* scope_ast, const sc_state_t* base,
  const sc_state_t* next)
{
  if(!next->reachable || next->jumps_away)
    return false;

  if(status_meet(base->this_status, next->this_status) != base->this_status)
    return true;

  for(size_t i = 0; i < next->count; i++)
  {
    const sc_entry_t* e = &next->entries[i];

    if((e->def != NULL) && ast_is_within(e->def, scope_ast))
      continue;

    sym_status_t sb = sc_state_get(base, e->def, e->path);

    if(status_meet(sb, e->status) != sb)
      return true;
  }

  return false;
}

static void sc_reset_loop_locals(ast_t* scope_ast, sc_state_t* state)
{
  for(size_t i = 0; i < state->count; i++)
  {
    if((state->entries[i].def != NULL) &&
      ast_is_within(state->entries[i].def, scope_ast))
    {
      state->entries[i].status = default_status_for_key(
        state->entries[i].def, state->entries[i].path);
    }
  }
}

static bool sc_walk_positional_args(sc_ctx_t* ctx, ast_t* positional,
  sc_state_t* state)
{
  bool ok = true;

  for(ast_t* arg = ast_child(positional); arg != NULL; arg = ast_sibling(arg))
  {
    if(ast_has_annotation(arg, COPIED_DEFAULT_ANNOTATION, ctx->opt->strtab))
      continue;

    if(!sc_walk(ctx, arg, state))
      ok = false;

    if(state->jumps_away)
      break;
  }

  return ok;
}

static bool sc_walk_call(sc_ctx_t* ctx, ast_t* ast, sc_state_t* state)
{
  AST_GET_CHILDREN(ast, lhs, positional, named, question);
  bool is_short_circuit = ast_has_annotation(ast, SHORT_CIRCUIT_ANNOTATION,
    ctx->opt->strtab);
  bool is_infix = ast_has_annotation(ast, INFIX_BINOP_ANNOTATION,
    ctx->opt->strtab);

  ast_t* unqualified = method_ref_unqualified(lhs);
  ast_t* receiver = NULL;
  bool is_ctor_call = false;

  switch(ast_id(unqualified))
  {
    case TK_NEWREF:
    case TK_NEWBEREF:
      is_ctor_call = true;
      receiver = ast_child(unqualified);
      break;

    case TK_FUNREF:
    case TK_BEREF:
    case TK_FUNCHAIN:
    case TK_BECHAIN:
      receiver = ast_child(unqualified);
      break;

    default:
      receiver = lhs;
      break;
  }

  bool ok = true;

  // Call evaluation order must match pass/refer.c (refer_pre_call) and
  // codegen/gencall.c (gen_call_maybe_narrow and special_case_operator): infix
  // binary operators evaluate the receiver before the right operand; all other
  // calls evaluate arguments in written order before the receiver. If these
  // disagree, codegen can read a variable before it is assigned or after it is
  // consumed.
  if(is_short_circuit)
  {
    pony_assert(ast_id(named) == TK_NONE);

    if(!sc_walk(ctx, receiver, state))
      ok = false;

    if(!state->jumps_away)
    {
      sc_state_t pre_rhs = sc_state_clone(state);
      ast_t* right = ast_child(positional);

      if((right != NULL) && !sc_walk(ctx, right, state))
        ok = false;

      sc_state_t merged = sc_state_meet(&pre_rhs, state);
      sc_state_free(&pre_rhs);
      sc_state_free(state);
      *state = merged;
    }

    if(!state->jumps_away && (ast_id(question) == TK_QUESTION))
      sc_route_error(ctx, state, false, NULL);

    return ok;
  }

  if(is_infix)
  {
    pony_assert(ast_id(named) == TK_NONE);

    if(is_ctor_call)
    {
      if(!sc_walk_ctor_receiver(ctx, receiver, state))
        ok = false;
    }
    else if(!sc_walk(ctx, receiver, state))
    {
      ok = false;
    }

    if(!state->jumps_away && !sc_walk_positional_args(ctx, positional, state))
      ok = false;
  }
  else
  {
    if(ast_id(named) == TK_ARGORDER)
    {
      size_t count = ast_childcount(positional);
      ast_t** arg_nodes = NULL;

      if(count > 0)
      {
        arg_nodes = (ast_t**)ponyint_pool_alloc_size(count * sizeof(ast_t*));
        size_t idx = 0;

        for(ast_t* arg = ast_child(positional); arg != NULL;
          arg = ast_sibling(arg), idx++)
          arg_nodes[idx] = arg;
      }

      for(ast_t* ord = ast_child(named); ord != NULL; ord = ast_sibling(ord))
      {
        size_t idx = (size_t)ast_int(ord)->low;
        pony_assert(idx < count);

        if(!sc_walk(ctx, arg_nodes[idx], state))
          ok = false;

        if(state->jumps_away)
          break;
      }

      if(arg_nodes != NULL)
        ponyint_pool_free_size(count * sizeof(ast_t*), arg_nodes);
    }
    else
    {
      if(!sc_walk_positional_args(ctx, positional, state))
        ok = false;
    }

    if(!state->jumps_away)
    {
      if(is_ctor_call)
      {
        if(!sc_walk_ctor_receiver(ctx, receiver, state))
          ok = false;
      }
      else if(!sc_walk(ctx, receiver, state))
      {
        ok = false;
      }
    }
  }

  if(!state->jumps_away && (ast_id(question) == TK_QUESTION))
    sc_route_error(ctx, state, false, NULL);

  return ok;
}

static bool sc_walk_branch_pair(sc_ctx_t* ctx, ast_t* then_clause,
  ast_t* else_clause, sc_state_t* state)
{
  bool ok = true;
  sc_state_t then_state = sc_state_clone(state);
  sc_state_t else_state = sc_state_clone(state);

  if(!sc_walk(ctx, then_clause, &then_state))
    ok = false;

  if((ast_id(else_clause) != TK_NONE) &&
    !sc_walk(ctx, else_clause, &else_state))
    ok = false;

  sc_state_t merged = sc_state_meet(&then_state, &else_state);
  sc_state_free(&then_state);
  sc_state_free(&else_state);

  if(merged.reachable)
  {
    sc_state_free(state);
    *state = merged;
  }
  else
  {
    sc_state_free(&merged);
    state->jumps_away = true;
  }
  return ok;
}

static bool sc_walk_match(sc_ctx_t* ctx, ast_t* ast, sc_state_t* state)
{
  AST_GET_CHILDREN(ast, operand, cases, else_clause);
  bool ok = sc_walk(ctx, operand, state);

  if(!state->jumps_away)
  {
    sc_state_t fallthrough = sc_state_clone(state);
    sc_state_t acc = sc_state_empty(false);

    if(ast_id(cases) != TK_NONE)
    {
      for(ast_t* the_case = ast_child(cases); the_case != NULL;
        the_case = ast_sibling(the_case))
      {
        AST_GET_CHILDREN(the_case, pattern, guard, body);
        sc_state_t cs = sc_state_clone(&fallthrough);
        bool case_ok = true;
        bool track_case_vars = ast_has_scope(the_case) &&
          (((ast_id(pattern) != TK_NONE) &&
            sc_has_uninit_var_within(the_case, pattern)) ||
          ((ast_id(body) != TK_NONE) &&
            sc_has_uninit_var_within(the_case, body)));

        if(track_case_vars)
          sc_push_var_scope_frame(ctx, the_case, NULL);

        if(!sc_walk_pattern(ctx, pattern, &cs))
          case_ok = false;

        if(!cs.jumps_away && (ast_id(guard) != TK_NONE))
        {
          if(!sc_walk(ctx, guard, &cs))
            case_ok = false;
        }

        // Every non-jumping path through an unparenthesized match guard must
        // assign any `var` local declared directly in that guard, because a
        // false guard exits the case without running its body.
        sc_state_t after_guard = sc_state_empty(false);
        bool has_after_guard = false;

        if(!cs.jumps_away && (ast_id(guard) != TK_NONE) &&
          ast_has_scope(the_case) && sc_has_uninit_var_within(the_case, guard))
        {
          after_guard = sc_state_clone(&cs);
          has_after_guard = true;
        }

        // A failing pattern or guard falls through to later cases and
        // else_clause; meet propagates consumes without retaining definitions
        // from skipped subexpressions.
        sc_state_t next_ft = sc_state_meet(&fallthrough, &cs);
        sc_state_free(&fallthrough);
        fallthrough = next_ft;

        if(!cs.jumps_away && (ast_id(body) != TK_NONE))
        {
          if(!sc_walk(ctx, body, &cs))
            case_ok = false;
        }

        sc_frame_t case_var_frame;

        if(track_case_vars)
        {
          case_var_frame = sc_pop_frame(ctx);
          pony_assert(case_var_frame.kind == SC_FRAME_VAR_SCOPE);
        }

        bool guard_ok = !has_after_guard ||
          sc_check_scope_vars_defined_within(ctx, the_case, guard,
            &after_guard);

        if(ast_has_scope(the_case))
        {
          const sc_ast_set_t* leaving =
            track_case_vars ? &case_var_frame.leaving_undef : NULL;
          bool pattern_ok = (ast_id(pattern) == TK_NONE) ||
            sc_check_var_scope_part(ctx, the_case, pattern, &cs, leaving);
          bool body_ok = (ast_id(body) == TK_NONE) ||
            sc_check_var_scope_part(ctx, the_case, body, &cs, leaving);

          if(!pattern_ok || !body_ok)
            case_ok = false;
        }

        if(!guard_ok)
          case_ok = false;

        if(track_case_vars)
          sc_frame_free(&case_var_frame);

        sc_state_free(&after_guard);

        if(!case_ok)
          ok = false;

        if(!cs.jumps_away)
          sc_accum_merge(&acc, &cs);

        sc_state_free(&cs);
      }
    }

    if(match_has_else_path(ast))
    {
      sc_state_t es = sc_state_clone(&fallthrough);

      if(!sc_walk(ctx, else_clause, &es))
        ok = false;

      if(!es.jumps_away)
        sc_accum_merge(&acc, &es);

      sc_state_free(&es);
    }

    sc_state_free(&fallthrough);

    if(acc.reachable)
    {
      sc_state_free(state);
      *state = acc;
    }
    else
    {
      sc_state_free(&acc);
      state->jumps_away = true;
    }
  }

  if(ast_has_scope(ast) && !sc_check_scope_vars_defined(ctx, ast, state))
    ok = false;

  return ok;
}

static bool sc_walk_try(sc_ctx_t* ctx, ast_t* ast, sc_state_t* state)
{
  AST_GET_CHILDREN(ast, body, else_clause, then_clause);
  pony_assert(ast_id(else_clause) != TK_NONE);
  bool ok = true;

  size_t frame_idx = sc_push_frame(ctx, SC_FRAME_TRY, ast, ctx->loop_depth);

  sc_state_t body_exit = sc_state_clone(state);

  if(!sc_walk(ctx, body, &body_exit))
    ok = false;

  // Route errors raised in else_clause outward through then_clause rather than
  // re-entering else_clause.
  ctx->frames[frame_idx].in_body = false;
  sc_state_t err_entry = sc_state_clone(
    &ctx->frames[frame_idx].live.error_state);
  sc_state_t dead_err = sc_state_clone(
    &ctx->frames[frame_idx].dead.error_state);
  sc_state_t else_exit = sc_state_empty(false);

  if(err_entry.reachable)
  {
    else_exit = sc_state_clone(&err_entry);

    if(!sc_walk(ctx, else_clause, &else_exit))
      ok = false;
  }
  else
  {
    const sc_state_t* else_seed = dead_err.reachable ? &dead_err : state;

    if(!sc_is_noop_clause(else_clause))
    {
      if(!sc_walk_dead_clause(ctx, else_clause, else_seed))
        ok = false;
    }
  }

  sc_state_free(&dead_err);
  sc_state_free(&err_entry);

  sc_state_t normal_exit = sc_state_meet(&body_exit, &else_exit);
  sc_state_free(&body_exit);
  sc_state_free(&else_exit);

  // Pop the cleanup frame before running then_clause so errors and jumps
  // inside then_clause route directly to enclosing frames.
  sc_frame_t saved = sc_pop_frame(ctx);
  pony_assert(saved.kind == SC_FRAME_TRY);

  if(!sc_finish_cleanup_frame(ctx, &saved, then_clause, &normal_exit, state))
    ok = false;

  sc_frame_free(&saved);
  sc_state_free(state);
  *state = normal_exit;
  return ok;
}

static bool sc_walk_disposing(sc_ctx_t* ctx, ast_t* ast, sc_state_t* state)
{
  AST_GET_CHILDREN(ast, body, dispose);
  bool ok = true;

  sc_push_frame(ctx, SC_FRAME_DISPOSING, ast, ctx->loop_depth);

  sc_state_t normal_exit = sc_state_clone(state);

  if(!sc_walk(ctx, body, &normal_exit))
    ok = false;

  // Pop the cleanup frame before running dispose so errors and jumps inside
  // dispose route directly to enclosing frames.
  sc_frame_t saved = sc_pop_frame(ctx);
  pony_assert(saved.kind == SC_FRAME_DISPOSING);

  if(!sc_finish_cleanup_frame(ctx, &saved, dispose, &normal_exit, state))
    ok = false;

  sc_frame_free(&saved);
  sc_state_free(state);
  *state = normal_exit;
  return ok;
}

static bool sc_walk_loop_backedge_cond(sc_ctx_t* ctx, ast_t* loop_ast,
  ast_t* cond, sc_state_t* state)
{
  ast_t* prev = ctx->rewalk_while_scope;
  ctx->rewalk_while_scope = (ast_id(loop_ast) == TK_WHILE) ? loop_ast : NULL;
  bool ok = sc_walk(ctx, cond, state);
  ctx->rewalk_while_scope = prev;
  return ok;
}

static sc_exit_states_t sc_loop_exits_take(sc_exit_states_t* src)
{
  sc_exit_states_t out;
  sc_exit_states_init(&out);
  out.continue_state = src->continue_state;
  out.break_value_state = src->break_value_state;
  out.break_novalue_state = src->break_novalue_state;
  out.while_break_seen = src->while_break_seen;
  out.while_break_undef = src->while_break_undef;
  src->continue_state = sc_state_empty(false);
  src->break_value_state = sc_state_empty(false);
  src->break_novalue_state = sc_state_empty(false);
  sc_ast_set_init(&src->while_break_seen);
  sc_ast_set_init(&src->while_break_undef);
  return out;
}

static void sc_loop_exits_merge(sc_exit_states_t* dst,
  const sc_exit_states_t* src)
{
  if(src->continue_state.reachable)
    sc_accum_merge(&dst->continue_state, &src->continue_state);

  if(src->break_value_state.reachable)
    sc_accum_merge(&dst->break_value_state, &src->break_value_state);

  if(src->break_novalue_state.reachable)
    sc_accum_merge(&dst->break_novalue_state, &src->break_novalue_state);

  sc_ast_set_merge(&dst->while_break_seen, &src->while_break_seen);
  sc_ast_set_merge(&dst->while_break_undef, &src->while_break_undef);
}

static bool sc_check_loop_exit_consumes(sc_ctx_t* ctx, ast_t* error_site,
  ast_t* scope_ast, const sc_state_t* entry, const sc_state_t* primary,
  const sc_exit_states_t* exits)
{
  sc_state_t e1 = (primary != NULL) ?
    sc_state_meet(primary, &exits->continue_state) :
    sc_state_clone(&exits->continue_state);
  sc_state_t e2 = sc_state_meet(&e1, &exits->break_value_state);
  sc_state_t merged = sc_state_meet(&e2, &exits->break_novalue_state);
  sc_state_free(&e1);
  sc_state_free(&e2);

  bool ok = sc_check_loop_consumes(ctx, error_site, scope_ast, entry, &merged);
  sc_state_free(&merged);
  return ok;
}

// Walk a TK_REPEAT condition from `entry`, isolating its live and dead jumps
// from prior body jumps so all condition exits are checked against `entry` in
// `cond` scope before merging back into the loop frame.
static void sc_walk_repeat_cond_entry(sc_ctx_t* ctx, ast_t* loop_ast,
  ast_t* cond, size_t frame_idx, const sc_state_t* entry,
  sc_state_t* out_cond_exit, bool* ok)
{
  sc_state_t entry_copy = sc_state_clone(entry);
  sc_exit_states_t saved_live = sc_loop_exits_take(
    &ctx->frames[frame_idx].live);
  sc_exit_states_t saved_dead = sc_loop_exits_take(
    &ctx->frames[frame_idx].dead);

  *out_cond_exit = sc_state_clone(&entry_copy);

  if(!sc_walk_loop_backedge_cond(ctx, loop_ast, cond, out_cond_exit))
    *ok = false;

  if(*ok && !sc_check_loop_exit_consumes(ctx, loop_ast, cond, &entry_copy,
    out_cond_exit, &ctx->frames[frame_idx].live))
    *ok = false;

  if(*ok && !sc_check_loop_exit_consumes(ctx, loop_ast, cond, &entry_copy, NULL,
    &ctx->frames[frame_idx].dead))
    *ok = false;

  sc_loop_exits_merge(&ctx->frames[frame_idx].live, &saved_live);
  sc_loop_exits_merge(&ctx->frames[frame_idx].dead, &saved_dead);
  sc_exit_states_free(&saved_live);
  sc_exit_states_free(&saved_dead);
  sc_state_free(&entry_copy);
}

// A walk that repeats code the loop's first walk already checked still runs
// after the loop has reported an error, so the loop's exit state includes every
// path. Its reports would repeat or follow from that error, so they go to a
// scratch list, and the walk records nothing as reported.
static void sc_quiet_begin(sc_ctx_t* ctx, errors_t** saved, bool quiet)
{
  *saved = NULL;

  if(!quiet)
    return;

  *saved = ctx->opt->check.errors;
  ctx->opt->check.errors = errors_alloc();
  ctx->quiet++;
}

static void sc_quiet_end(sc_ctx_t* ctx, errors_t* saved)
{
  if(saved == NULL)
    return;

  errors_free(ctx->opt->check.errors);
  ctx->opt->check.errors = saved;
  ctx->quiet--;
}

// Walk the loop's back edges: the condition after the body ends and after a
// continue, and the body and condition again when the back edge degrades an
// outer key. A walk of the condition from a state equal to one it was already
// walked from ends the same way and reports nothing new, so its result is
// reused instead. `cond_entry` and `cond_exit` are the entry and exit states of
// a while condition's first walk, which doesn't run with `rewalk_while_scope`
// set to this loop while the back-edge walks do; or both NULL when the first
// walk can't be reused: for a repeat, which has no earlier walk, and for a
// while whose condition declares a var without a value in the loop's own
// scope, where that difference can change the result.
static void sc_walk_loop_backedge(sc_ctx_t* ctx, ast_t* loop_ast, ast_t* body,
  ast_t* cond, ast_t* body_scope, size_t frame_idx, const sc_state_t* pre_loop,
  const sc_state_t* body_entry, const sc_state_t* body_exit,
  const sc_state_t* cond_entry, const sc_state_t* cond_exit,
  sc_state_t* out_body_then_cond, sc_state_t* out_continue_then_cond, bool* ok)
{
  bool is_repeat = (ast_id(loop_ast) == TK_REPEAT);
  pony_assert((cond_entry == NULL) == (cond_exit == NULL));
  // A while's condition is walked before its body; a repeat's is first walked
  // here.
  bool cond_walked = !is_repeat;
  errors_t* saved = NULL;

  // Normal exit from body runs cond (skips else_clause on loop exit).
  sc_state_t body_then_cond = sc_state_empty(false);

  if(body_exit->reachable && !body_exit->jumps_away)
  {
    sc_quiet_begin(ctx, &saved, cond_walked && !*ok);

    if(is_repeat)
    {
      sc_walk_repeat_cond_entry(ctx, loop_ast, cond, frame_idx, body_exit,
        &body_then_cond, ok);
    }
    else if((cond_entry != NULL) && sc_state_equal(cond_entry, body_exit))
    {
      body_then_cond = sc_state_reuse(cond_exit, cond_entry, body_exit);
    }
    else
    {
      body_then_cond = sc_state_clone(body_exit);

      if(!sc_walk_loop_backedge_cond(ctx, loop_ast, cond, &body_then_cond))
        *ok = false;
    }

    sc_quiet_end(ctx, saved);
    cond_walked = true;
  }

  // continue path runs cond (enters else_clause on loop exit).
  sc_state_t continue_then_cond = sc_state_empty(false);

  if(ctx->frames[frame_idx].live.continue_state.reachable)
  {
    const sc_state_t* cont = &ctx->frames[frame_idx].live.continue_state;
    sc_quiet_begin(ctx, &saved, cond_walked && !*ok);

    // A continue state is always live, so a body end state equal to it is
    // live too, and `body_then_cond` holds the condition's exit from it.
    if(sc_state_equal(body_exit, cont))
    {
      continue_then_cond = sc_state_reuse(&body_then_cond, body_exit, cont);
    }
    else if(is_repeat)
    {
      sc_walk_repeat_cond_entry(ctx, loop_ast, cond, frame_idx, cont,
        &continue_then_cond, ok);
    }
    else if((cond_entry != NULL) && sc_state_equal(cond_entry, cont))
    {
      continue_then_cond = sc_state_reuse(cond_exit, cond_entry, cont);
    }
    else
    {
      continue_then_cond = sc_state_clone(cont);

      if(!sc_walk_loop_backedge_cond(ctx, loop_ast, cond, &continue_then_cond))
        *ok = false;
    }

    sc_quiet_end(ctx, saved);
  }

  sc_state_t b1 = sc_state_meet(&body_then_cond, &continue_then_cond);

  if(*ok && !sc_check_loop_exit_consumes(ctx, loop_ast, loop_ast, pre_loop,
    &b1, &ctx->frames[frame_idx].live))
    *ok = false;

  if(sc_outer_state_degraded(body_scope, body_entry, &b1))
  {
    sc_quiet_begin(ctx, &saved, !*ok);
    sc_state_t pass2 = sc_state_meet(body_entry, &b1);
    sc_reset_loop_locals(body_scope, &pass2);

    if(!sc_walk(ctx, body, &pass2))
      *ok = false;

    if(!pass2.jumps_away)
    {
      sc_state_t p2_cond = sc_state_clone(&pass2);

      if(!sc_walk_loop_backedge_cond(ctx, loop_ast, cond, &p2_cond))
        *ok = false;

      if(!p2_cond.jumps_away)
        sc_accum_merge(&body_then_cond, &p2_cond);

      sc_state_free(&p2_cond);
    }

    sc_state_free(&pass2);
    sc_quiet_end(ctx, saved);
  }

  sc_state_free(&b1);
  *out_body_then_cond = body_then_cond;
  *out_continue_then_cond = continue_then_cond;
}

static bool sc_walk_dead_clause_state(sc_ctx_t* ctx, ast_t* clause,
  sc_state_t* state)
{
  bool prev_dead = ctx->in_dead_code;
  size_t prev_floor = ctx->dead_frame_floor;
  ctx->in_dead_code = true;
  ctx->dead_frame_floor = ctx->frame_count;

  bool ok = sc_walk(ctx, clause, state);

  ctx->in_dead_code = prev_dead;
  ctx->dead_frame_floor = prev_floor;
  return ok;
}

static bool sc_walk_dead_clause(sc_ctx_t* ctx, ast_t* clause,
  const sc_state_t* seed)
{
  sc_state_t dead = sc_state_clone(seed);
  dead.reachable = true;
  dead.jumps_away = false;

  bool ok = sc_walk_dead_clause_state(ctx, clause, &dead);
  sc_state_free(&dead);
  return ok;
}

// When no live path leaves the loop, the loop jumps away.
static void sc_finish_loop_exit(const sc_state_t* fallback,
  sc_state_t* final_exit)
{
  if(final_exit->reachable)
    return;

  sc_state_mark_jumping(final_exit, fallback);
}

static bool sc_walk_while(sc_ctx_t* ctx, ast_t* ast, sc_state_t* state)
{
  AST_GET_CHILDREN(ast, cond, body, else_clause);
  bool ok = true;

  bool track_vars = ast_has_scope(ast) && sc_has_uninit_var_within(ast, ast);

  if(track_vars)
    sc_push_var_scope_frame(ctx, ast, NULL);

  sc_state_t pre_loop = sc_state_clone(state);
  ctx->loop_depth++;
  size_t frame_idx = sc_push_frame(ctx, SC_FRAME_LOOP, ast, ctx->loop_depth);

  sc_state_t after_cond = sc_state_clone(&pre_loop);

  if(!sc_walk(ctx, cond, &after_cond))
    ok = false;

  // Separate condition-originated jumps (live and dead) from body jumps so
  // condition jumps are checked against `pre_loop` in `TK_WHILE` scope while
  // body exits and jumps are checked against `after_cond` in `body` scope.
  sc_exit_states_t cond_live = sc_loop_exits_take(&ctx->frames[frame_idx].live);
  sc_exit_states_t cond_dead = sc_loop_exits_take(&ctx->frames[frame_idx].dead);

  if(!sc_check_loop_exit_consumes(ctx, ast, ast, &pre_loop, &after_cond,
    &cond_live))
    ok = false;

  if(ok && !sc_check_loop_exit_consumes(ctx, ast, ast, &pre_loop, NULL,
    &cond_dead))
    ok = false;

  sc_state_t body_exit = sc_state_clone(&after_cond);

  if(!body_exit.jumps_away && !sc_walk(ctx, body, &body_exit))
    ok = false;

  if(!sc_check_loop_exit_consumes(ctx, ast, body, &after_cond, &body_exit,
    &ctx->frames[frame_idx].live))
    ok = false;

  if(ok && !sc_check_loop_exit_consumes(ctx, ast, body, &after_cond, NULL,
    &ctx->frames[frame_idx].dead))
    ok = false;

  sc_loop_exits_merge(&ctx->frames[frame_idx].live, &cond_live);
  sc_loop_exits_merge(&ctx->frames[frame_idx].dead, &cond_dead);
  sc_exit_states_free(&cond_live);
  sc_exit_states_free(&cond_dead);

  sc_state_t body_then_cond;
  sc_state_t continue_then_cond;
  // A walk of the condition from the back edge doesn't reset a var declared in
  // the loop's own scope to undefined (sc_is_rewalk_while_var). For a var
  // declared without a value, that walk can end differently from the first one
  // even from an equal state. A var declared with a value is assigned before
  // the condition reads it. A jump inside its initialiser can carry a
  // different state for it, but of the places that jump reaches, only the
  // loop's else clause can read the var, and the first walk already leaves it
  // undefined there.
  bool reuse_cond = !sc_has_uninit_var_within(ast, cond);
  sc_walk_loop_backedge(ctx, ast, body, cond, body, frame_idx, &pre_loop,
    &after_cond, &body_exit, reuse_cond ? &pre_loop : NULL,
    reuse_cond ? &after_cond : NULL, &body_then_cond, &continue_then_cond, &ok);

  // Pop the loop frame before walking else_clause so break/continue inside
  // else_clause targets an enclosing loop.
  sc_frame_t saved = sc_pop_frame(ctx);
  pony_assert(saved.kind == SC_FRAME_LOOP);
  ctx->loop_depth--;

  // else_clause runs on initial cond==false, continue->cond==false, or
  // valueless break (not body->cond==false or value break).
  sc_state_t else_cond_entry = sc_state_meet(&after_cond, &continue_then_cond);
  sc_state_t else_entry = sc_state_meet(&else_cond_entry,
    &saved.live.break_novalue_state);
  sc_state_free(&else_cond_entry);

  sc_state_t else_exit = sc_state_empty(false);

  if(else_entry.reachable && !else_entry.jumps_away)
  {
    else_exit = sc_state_clone(&else_entry);

    if((ast_id(else_clause) != TK_NONE) &&
      !sc_walk(ctx, else_clause, &else_exit))
      ok = false;
  }
  else if(ast_id(else_clause) != TK_NONE)
  {
    if(!sc_walk_dead_clause(ctx, else_clause, &after_cond))
      ok = false;
  }

  sc_state_t exit1 = sc_state_meet(&body_then_cond, &else_exit);
  sc_state_t final_exit = sc_state_meet(&exit1, &saved.live.break_value_state);

  sc_finish_loop_exit(&after_cond, &final_exit);
  sc_state_free(state);
  *state = final_exit;

  sc_frame_t var_frame;

  if(track_vars)
  {
    var_frame = sc_pop_frame(ctx);
    pony_assert(var_frame.kind == SC_FRAME_VAR_SCOPE);
  }

  if(ast_has_scope(ast) && !sc_check_while_vars_defined(ctx, ast,
    &body_then_cond, &else_exit, &saved.live,
    track_vars ? &var_frame.leaving_undef : NULL))
    ok = false;

  if(track_vars)
    sc_frame_free(&var_frame);

  sc_state_free(&exit1);
  sc_state_free(&else_exit);
  sc_state_free(&else_entry);
  sc_state_free(&continue_then_cond);
  sc_state_free(&body_then_cond);
  sc_state_free(&body_exit);
  sc_state_free(&after_cond);
  sc_state_free(&pre_loop);
  sc_frame_free(&saved);
  return ok;
}

static bool sc_walk_repeat(sc_ctx_t* ctx, ast_t* ast, sc_state_t* state)
{
  AST_GET_CHILDREN(ast, body, cond, else_clause);
  bool ok = true;

  sc_state_t pre_loop = sc_state_clone(state);
  ctx->loop_depth++;
  size_t frame_idx = sc_push_frame(ctx, SC_FRAME_LOOP, ast, ctx->loop_depth);

  sc_state_t body_exit = sc_state_clone(&pre_loop);

  if(!sc_walk(ctx, body, &body_exit))
    ok = false;

  if(!sc_check_loop_exit_consumes(ctx, ast, ast, &pre_loop, &body_exit,
    &ctx->frames[frame_idx].live))
    ok = false;

  sc_state_t normal_exit;
  sc_state_t continue_then_cond;
  sc_walk_loop_backedge(ctx, ast, body, cond, ast, frame_idx, &pre_loop,
    &pre_loop, &body_exit, NULL, NULL, &normal_exit, &continue_then_cond, &ok);

  // When no live path reaches `cond`, walk it as dead code inside a temporary
  // loop frame, so its breaks and continues target this loop without entering
  // this loop frame's exits.
  sc_state_t dead_cond_exit = sc_state_empty(false);

  if((!body_exit.reachable || body_exit.jumps_away) &&
    !ctx->frames[frame_idx].live.continue_state.reachable)
  {
    dead_cond_exit = sc_state_clone(&body_exit);
    dead_cond_exit.reachable = true;
    dead_cond_exit.jumps_away = false;

    sc_push_frame(ctx, SC_FRAME_LOOP, ast, ctx->loop_depth);

    if(!sc_walk_dead_clause_state(ctx, cond, &dead_cond_exit))
      ok = false;

    sc_frame_t absorb = sc_pop_frame(ctx);

    if(ok && !sc_check_loop_exit_consumes(ctx, ast, cond, &body_exit,
      &dead_cond_exit, &absorb.dead))
      ok = false;

    if(ok && !sc_check_loop_exit_consumes(ctx, ast, ast, &pre_loop, NULL,
      &absorb.dead))
      ok = false;

    sc_frame_free(&absorb);
  }

  // Pop the loop frame before walking else_clause so break/continue inside
  // else_clause targets an enclosing loop.
  sc_frame_t saved = sc_pop_frame(ctx);
  pony_assert(saved.kind == SC_FRAME_LOOP);
  ctx->loop_depth--;

  if(ok && !sc_check_loop_exit_consumes(ctx, ast, ast, &pre_loop,
    &dead_cond_exit, &saved.dead))
    ok = false;

  sc_state_t else_entry = sc_state_meet(&continue_then_cond,
    &saved.live.break_novalue_state);
  sc_state_t reachable_else_exit = sc_state_empty(false);

  if(else_entry.reachable && !else_entry.jumps_away)
  {
    reachable_else_exit = sc_state_clone(&else_entry);

    if((ast_id(else_clause) != TK_NONE) &&
      !sc_walk(ctx, else_clause, &reachable_else_exit))
      ok = false;
  }
  else if(ast_id(else_clause) != TK_NONE)
  {
    sc_state_t dead_else_seed = sc_state_empty(false);

    if(saved.dead.continue_state.reachable)
    {
      const sc_state_t* cond_state = dead_cond_exit.reachable ?
        &dead_cond_exit : &normal_exit;
      sc_state_t dead_cont_else = sc_state_meet(&pre_loop, cond_state);
      dead_else_seed = sc_state_meet(&dead_cont_else,
        &saved.dead.break_novalue_state);
      sc_state_free(&dead_cont_else);
    }
    else if(saved.dead.break_novalue_state.reachable)
    {
      dead_else_seed = sc_state_clone(&saved.dead.break_novalue_state);
    }

    const sc_state_t* else_seed = dead_else_seed.reachable ?
      &dead_else_seed : &pre_loop;

    if(!sc_walk_dead_clause(ctx, else_clause, else_seed))
      ok = false;

    sc_state_free(&dead_else_seed);
  }

  sc_state_t exit1 = sc_state_meet(&normal_exit, &reachable_else_exit);
  sc_state_t final_exit = sc_state_meet(&exit1, &saved.live.break_value_state);

  sc_finish_loop_exit(&pre_loop, &final_exit);
  sc_state_free(state);
  *state = final_exit;

  if(ast_has_scope(ast) && !sc_check_scope_vars_defined(ctx, ast, state))
    ok = false;

  sc_state_free(&exit1);
  sc_state_free(&reachable_else_exit);
  sc_state_free(&else_entry);
  sc_state_free(&dead_cond_exit);
  sc_state_free(&continue_then_cond);
  sc_state_free(&normal_exit);
  sc_state_free(&body_exit);
  sc_state_free(&pre_loop);
  sc_frame_free(&saved);
  return ok;
}

static bool sc_walk_local(sc_ctx_t* ctx, ast_t* ref, sc_state_t* state,
  bool consume)
{
  ast_t* def = (ast_t*)ast_data(ref);

  if(def == NULL)
    return true;

  sym_status_t prev = sc_state_get(state, def, NULL);
  bool ok = sc_check_local_read(ctx, ref, def, prev);

  if(consume)
    sc_state_set(state, def, NULL, status_meet(prev, SYM_CONSUMED));

  return ok;
}

static bool sc_walk(sc_ctx_t* ctx, ast_t* ast, sc_state_t* state)
{
  if((ast == NULL) || state->jumps_away)
    return true;

  if(ast_has_annotation(ast, COPIED_DEFAULT_ANNOTATION, ctx->opt->strtab))
    return true;

  switch(ast_id(ast))
  {
    case TK_NONE:
    case TK_TRUE:
    case TK_FALSE:
    case TK_INT:
    case TK_FLOAT:
    case TK_STRING:
    case TK_TYPEREF:
    case TK_DONTCARE:
    case TK_DONTCAREREF:
    case TK_COMPILE_INTRINSIC:
      return true;

    case TK_COMPILE_ERROR:
      state->jumps_away = true;
      return true;

    case TK_THIS:
      return sc_check_this_use(ctx, ast, state);

    case TK_VAR:
    case TK_LET:
      if(!sc_is_rewalk_while_var(ctx, ast))
      {
        sc_state_set(state, ast, NULL, SYM_UNDEFINED);
        sc_state_reset_subfields(state, ast, NULL);
      }
      return true;

    case TK_VARREF:
    case TK_LETREF:
    case TK_PARAMREF:
      return sc_walk_local(ctx, ast, state,
        ast_checkflag(ast, AST_FLAG_AUTO_CONSUMED));

    case TK_FVARREF:
    case TK_FLETREF:
    case TK_EMBEDREF:
    {
      bool ok = sc_walk(ctx, ast_child(ast), state);

      if(state->jumps_away)
        return ok;

      ast_t* root_def = NULL;
      const char* path = NULL;

      if(sc_field_key(ctx->opt, ast, &root_def, &path))
      {
        if(!sc_check_status_read(ctx, ast, sc_state_get(state, root_def, path)))
          ok = false;
      }

      return ok;
    }

    case TK_CONSUME:
    {
      ast_t* term = unwrap_single_seq_expr(ast_childidx(ast, 1));

      if(term == NULL)
        return true;

      if(ast_id(term) == TK_THIS)
      {
        bool ok = sc_check_this_use(ctx, term, state);
        state->this_status = SYM_CONSUMED;
        return ok;
      }

      if((ast_id(term) == TK_VARREF) || (ast_id(term) == TK_LETREF) ||
        (ast_id(term) == TK_PARAMREF))
        return sc_walk_local(ctx, term, state, true);

      if(ast_id(term) == TK_FVARREF)
      {
        bool ok = sc_walk(ctx, ast_child(term), state);

        if(state->jumps_away)
          return ok;

        ast_t* root_def = NULL;
        const char* path = NULL;

        if(sc_field_key(ctx->opt, term, &root_def, &path))
        {
          sym_status_t prev = sc_state_get(state, root_def, path);

          if(!sc_check_status_read(ctx, term, prev))
            ok = false;

          sc_state_set(state, root_def, path, status_meet(prev, SYM_CONSUMED));
        }

        return ok;
      }

      return sc_walk(ctx, term, state);
    }

    case TK_ASSIGN:
    {
      // Evaluate RHS before LHS, matching pass/refer.c (refer_pre_assign): if
      // the two orders differ, consume and definite-assignment tracking go
      // wrong.
      AST_GET_CHILDREN(ast, left, right);
      sc_preregister_assign_decls(ctx, left, state);

      bool ok = sc_walk(ctx, right, state);

      if(state->jumps_away)
        return ok;

      bool need_value = is_result_needed(ast, ctx->opt);

      if(!sc_walk_assign_lhs(ctx, left, need_value, state))
        ok = false;

      return ok;
    }

    case TK_CALL:
      return sc_walk_call(ctx, ast, state);

    case TK_FFICALL:
    {
      AST_GET_CHILDREN(ast, name, typeargs, positional, named, question);
      (void)name;
      (void)typeargs;
      bool ok = true;

      for(ast_t* arg = ast_child(positional); arg != NULL;
        arg = ast_sibling(arg))
      {
        if(!sc_walk(ctx, arg, state))
          ok = false;

        if(state->jumps_away)
          break;
      }

      if(!state->jumps_away)
      {
        for(ast_t* arg = ast_child(named); arg != NULL; arg = ast_sibling(arg))
        {
          if(!sc_walk(ctx, arg, state))
            ok = false;

          if(state->jumps_away)
            break;
        }
      }

      if(!state->jumps_away && (ast_id(question) == TK_QUESTION))
        sc_route_error(ctx, state, false, NULL);

      return ok;
    }

    case TK_ERROR:
    {
      bool ok = sc_walk(ctx, ast_child(ast), state);

      if(!state->jumps_away)
      {
        bool is_explicit = !ast_has_annotation(ast,
          SYNTHETIC_AS_ERROR_ANNOTATION, ctx->opt->strtab);
        sc_route_error(ctx, state, is_explicit, is_explicit ? ast : NULL);
        state->jumps_away = true;
      }

      return ok;
    }

    case TK_RETURN:
    {
      bool ok = sc_walk(ctx, ast_child(ast), state);

      if(!state->jumps_away)
      {
        sc_return_sites_t returns;
        sc_return_sites_init(&returns);

        if(ctx->is_constructor)
          sc_return_sites_push(&returns, ast, sc_field_statuses(ctx, state));

        if(!sc_route_return(ctx, state, &returns, ast))
          ok = false;

        state->jumps_away = true;
      }

      return ok;
    }

    case TK_BREAK:
    {
      ast_t* val = ast_child(ast);
      bool has_value = (val != NULL) && (ast_id(val) != TK_NONE);
      bool ok = has_value ? sc_walk(ctx, val, state) : true;

      if(!state->jumps_away)
      {
        sc_route_loop_jump(ctx, state, false, has_value, ctx->loop_depth, ast);
        state->jumps_away = true;
      }

      return ok;
    }

    case TK_CONTINUE:
    {
      sc_route_loop_jump(ctx, state, true, false, ctx->loop_depth, ast);
      state->jumps_away = true;
      return true;
    }

    case TK_SEQ:
    {
      bool ok = true;
      bool track_vars = ast_has_scope(ast) &&
        sc_has_uninit_var_within(ast, ast);

      if(track_vars)
        sc_push_var_scope_frame(ctx, ast, NULL);

      for(ast_t* child = ast_child(ast); child != NULL;
        child = ast_sibling(child))
      {
        if(!sc_walk(ctx, child, state))
          ok = false;

        if(state->jumps_away)
          break;
      }

      return sc_finish_var_scope(ctx, ast, NULL, track_vars, state, ok);
    }

    case TK_IF:
    {
      AST_GET_CHILDREN(ast, cond, then_clause, else_clause);
      bool track_vars = ast_has_scope(ast) &&
        sc_has_uninit_var_within(ast, ast);

      if(track_vars)
        sc_push_var_scope_frame(ctx, ast, NULL);

      bool ok = sc_walk(ctx, cond, state);

      if(!state->jumps_away)
      {
        if(!sc_walk_branch_pair(ctx, then_clause, else_clause, state))
          ok = false;
      }

      return sc_finish_var_scope(ctx, ast, NULL, track_vars, state, ok);
    }

    case TK_IFDEF:
    {
      AST_GET_CHILDREN(ast, then_cond, then_clause, else_clause, else_cond);
      (void)then_cond;
      (void)else_cond;
      bool ok = sc_walk_branch_pair(ctx, then_clause, else_clause, state);

      if(ast_has_scope(ast) && !sc_check_scope_vars_defined(ctx, ast, state))
        ok = false;

      return ok;
    }

    case TK_IFTYPE_SET:
    {
      AST_GET_CHILDREN(ast, left_clause, else_clause);
      AST_GET_CHILDREN(left_clause, sub, super, then_clause);
      (void)sub;
      (void)super;
      bool ok = sc_walk_branch_pair(ctx, then_clause, else_clause, state);

      if(ast_has_scope(ast) && !sc_check_scope_vars_defined(ctx, ast, state))
        ok = false;

      return ok;
    }

    case TK_MATCH:
      return sc_walk_match(ctx, ast, state);

    case TK_TRY:
    case TK_TRY_NO_CHECK:
      return sc_walk_try(ctx, ast, state);

    case TK_DISPOSING_BLOCK:
      return sc_walk_disposing(ctx, ast, state);

    case TK_WHILE:
      return sc_walk_while(ctx, ast, state);

    case TK_REPEAT:
      return sc_walk_repeat(ctx, ast, state);

    case TK_RECOVER:
      return sc_walk(ctx, ast_childidx(ast, 1), state);

    case TK_ADDRESS:
      return sc_walk(ctx, ast_child(ast), state);

    case TK_FUNREF:
    case TK_BEREF:
    case TK_NEWREF:
    case TK_NEWBEREF:
    case TK_FUNCHAIN:
    case TK_BECHAIN:
    case TK_TUPLEELEMREF:
      return sc_walk(ctx, ast_child(ast), state);

    default:
    {
      bool ok = true;

      for(ast_t* child = ast_child(ast); child != NULL;
        child = ast_sibling(child))
      {
        if(!sc_walk(ctx, child, state))
          ok = false;

        if(state->jumps_away)
          break;
      }

      return ok;
    }
  }
}

bool verify_short_circuit_fun(pass_opt_t* opt, ast_t* ast)
{
  pony_assert((ast_id(ast) == TK_FUN) || (ast_id(ast) == TK_BE) ||
    (ast_id(ast) == TK_NEW));
  AST_GET_CHILDREN(ast, cap, id, typeparams, params, type, guard, can_error,
    body);
  (void)cap;
  (void)id;
  (void)typeparams;
  (void)type;
  (void)guard;
  (void)can_error;

  sc_ctx_t ctx;
  memset(&ctx, 0, sizeof(ctx));
  ctx.opt = opt;
  ctx.is_constructor = (ast_id(ast) == TK_NEW);

  sc_state_t state = sc_state_empty(true);

  for(ast_t* param = ast_child(params); param != NULL;
    param = ast_sibling(param))
  {
    sc_state_set(&state, param, NULL, SYM_DEFINED);
  }

  if(ctx.is_constructor && (opt->check.frame->type != NULL))
  {
    ast_t* members = ast_childidx(opt->check.frame->type, 4);
    size_t count = 0;

    for(ast_t* m = ast_child(members); m != NULL; m = ast_sibling(m))
    {
      if((ast_id(m) == TK_FVAR) || (ast_id(m) == TK_FLET) ||
        (ast_id(m) == TK_EMBED))
        count++;
    }

    if(count > 0)
    {
      ctx.fields = (ast_t**)ponyint_pool_alloc_size(count * sizeof(ast_t*));
      ctx.field_names = (const char**)ponyint_pool_alloc_size(
        count * sizeof(const char*));
      ctx.field_count = count;

      size_t idx = 0;

      for(ast_t* m = ast_child(members); m != NULL; m = ast_sibling(m))
      {
        if((ast_id(m) == TK_FVAR) || (ast_id(m) == TK_FLET) ||
          (ast_id(m) == TK_EMBED))
        {
          const char* fname = ast_name(ast_child(m));
          ctx.fields[idx] = m;
          ctx.field_names[idx] = fname;
          sc_state_set(&state, NULL, fname, SYM_UNDEFINED);
          idx++;
        }
      }
    }
  }

  bool track_vars = ast_has_scope(ast) && (ast_id(body) != TK_NONE) &&
    sc_has_uninit_var_within(ast, body);

  if(track_vars)
    sc_push_var_scope_frame(&ctx, ast, body);

  bool ok = sc_walk(&ctx, body, &state);
  ok = sc_finish_var_scope(&ctx, ast, body, track_vars, &state, ok);

  for(size_t i = 0; i < ctx.incomplete_this.count; i++)
  {
    if(!sc_incomplete_this_expr_ok(&ctx, ctx.incomplete_this.items[i],
      ctx.incomplete_this.items[i], true))
      ok = false;
  }

  if(ok && !state.jumps_away)
  {
    if(!sc_check_constructor_fields(&ctx, &state, ast))
      ok = false;
  }

  pony_assert(ctx.frame_count == 0);
  pony_assert(ctx.loop_depth == 0);

  sc_ctx_free(&ctx);
  sc_state_free(&state);
  return ok;
}

bool verify_short_circuit_param(pass_opt_t* opt, ast_t* def_arg)
{
  if((def_arg == NULL) || (ast_id(def_arg) == TK_NONE))
    return true;

  sc_ctx_t ctx;
  memset(&ctx, 0, sizeof(ctx));
  ctx.opt = opt;

  sc_state_t state = sc_state_empty(true);
  bool ok = sc_walk(&ctx, def_arg, &state);

  pony_assert(ctx.frame_count == 0);
  pony_assert(ctx.loop_depth == 0);

  sc_ctx_free(&ctx);
  sc_state_free(&state);
  return ok;
}
